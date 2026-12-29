#include "print_portal.h"

#include "fs/file_utils.h"
#include "private_temp.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QStandardPaths>
#include <QtGlobal>

namespace Sen::Core::Platform {

namespace {

const QString kService = QStringLiteral("org.freedesktop.portal.Desktop");
const QString kObjectPath = QStringLiteral("/org/freedesktop/portal/desktop");
const QString kPrintInterface = QStringLiteral("org.freedesktop.portal.Print");
const QString kRequestInterface = QStringLiteral("org.freedesktop.portal.Request");

QVariantMap toMap(const QVariant& value) {
    if (value.canConvert<QDBusArgument>()) return qdbus_cast<QVariantMap>(value.value<QDBusArgument>());
    return value.toMap();
}

double marginMm(const QVariantMap& setup, const char* key) {
    bool ok = false;
    const double v = setup.value(QString::fromLatin1(key)).toDouble(&ok);
    return ok && v >= 0.0 && v < 100.0 ? v : 10.0;
}

}

PrintPortal::PrintPortal(QObject* parent) : QObject(parent) {}

PrintPortal::~PrintPortal() {
    clearRequest();
    if (!m_pdfPath.isEmpty()) QFile::remove(m_pdfPath);
}

QString PrintPortal::newPdfPath() const {
    return privateTempFilePath(QStringLiteral("sen_print"), QStringLiteral(".pdf"));
}

bool PrintPortal::writePdf(const QImage& image, const QString& path, const QString& title, const QVariantMap& pageSetup) {
    if (image.isNull() || path.isEmpty()) return false;
    const double width = pageSetup.value(QStringLiteral("Width")).toDouble();
    const double height = pageSetup.value(QStringLiteral("Height")).toDouble();
    const QPageSize size = width > 0.0 && height > 0.0 ? QPageSize(QSizeF(width, height), QPageSize::Millimeter)
                                                       : QPageSize(QPageSize::A4);
    const QString orientation = pageSetup.value(QStringLiteral("Orientation")).toString();
    QPageLayout::Orientation layoutOrientation = image.width() > image.height() ? QPageLayout::Landscape
                                                                                : QPageLayout::Portrait;
    if (!orientation.isEmpty())
        layoutOrientation = orientation.contains(QLatin1String("landscape")) ? QPageLayout::Landscape
                                                                             : QPageLayout::Portrait;
    const QMarginsF margins(marginMm(pageSetup, "MarginLeft"), marginMm(pageSetup, "MarginTop"),
                            marginMm(pageSetup, "MarginRight"), marginMm(pageSetup, "MarginBottom"));

    QPdfWriter writer(path);
    writer.setCreator(QStringLiteral("Sen"));
    writer.setTitle(title);
    writer.setResolution(300);
    if (!writer.setPageLayout(QPageLayout(size, layoutOrientation, margins, QPageLayout::Millimeter))) return false;

    QPainter painter;
    if (!painter.begin(&writer)) return false;
    const QSize area = writer.pageLayout().paintRectPixels(writer.resolution()).size();
    const QSize target = image.size().scaled(area, Qt::KeepAspectRatio);
    const QRect rect(QPoint((area.width() - target.width()) / 2, (area.height() - target.height()) / 2), target);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.fillRect(rect, Qt::white);
    painter.drawImage(rect, image);
    return painter.end();
}

PrintPortal::Result PrintPortal::classifyLpFailure(const QString& stderrText) {
    const QString text = stderrText.toLower();
    if (text.contains(QLatin1String("destination")) || text.contains(QLatin1String("no such printer"))
        || text.contains(QLatin1String("scheduler")) || text.contains(QLatin1String("not running")))
        return Result::NoPrinter;
    return Result::Failed;
}

void PrintPortal::print(const QImage& image, const QString& title) {
    if (busy() || image.isNull()) return;
    m_image = image;
    m_title = title;
    ++m_seq;

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        printWithLp();
        return;
    }
    const QString token = beginRequest(SLOT(onPrepareResponse(uint,QVariantMap)));
    QDBusMessage msg = QDBusMessage::createMethodCall(kService, kObjectPath, kPrintInterface,
                                                      QStringLiteral("PreparePrint"));
    msg << QString() << m_title << QVariantMap() << QVariantMap()
        << QVariantMap{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}};
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (QDBusPendingReply<QDBusObjectPath>(*w).isError()) {
            clearRequest();
            printWithLp();
        }
    });
}

QString PrintPortal::beginRequest(const char* slot) {
    clearRequest();
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString token = QStringLiteral("sen_print_%1_%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(++m_seq);
    QString sender = bus.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    m_requestPath = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    m_requestSlot = slot;
    bus.connect(kService, m_requestPath, kRequestInterface, QStringLiteral("Response"), this, slot);
    return token;
}

void PrintPortal::clearRequest() {
    if (m_requestPath.isEmpty() || !m_requestSlot) return;
    QDBusConnection::sessionBus().disconnect(kService, m_requestPath, kRequestInterface, QStringLiteral("Response"),
                                             this, m_requestSlot);
    m_requestPath.clear();
    m_requestSlot = nullptr;
}

void PrintPortal::onPrepareResponse(uint response, const QVariantMap& results) {
    clearRequest();
    if (response == 1) {
        finish(Result::Cancelled);
        return;
    }
    if (response != 0) {
        finish(Result::Failed);
        return;
    }
    const uint printToken = results.value(QStringLiteral("token")).toUInt();
    m_pdfPath = newPdfPath();
    if (!writePdf(m_image, m_pdfPath, m_title, toMap(results.value(QStringLiteral("page-setup"))))) {
        finish(Result::Failed);
        return;
    }
    QFile pdf(m_pdfPath);
    if (!pdf.open(QIODevice::ReadOnly)) {
        finish(Result::Failed);
        return;
    }
    const QDBusUnixFileDescriptor fd(pdf.handle());
    pdf.close();
    if (!fd.isValid()) {
        finish(Result::Failed);
        return;
    }

    const QString token = beginRequest(SLOT(onPrintResponse(uint,QVariantMap)));
    QDBusMessage msg = QDBusMessage::createMethodCall(kService, kObjectPath, kPrintInterface, QStringLiteral("Print"));
    msg << QString() << m_title << QVariant::fromValue(fd)
        << QVariantMap{{QStringLiteral("handle_token"), token},
                       {QStringLiteral("token"), printToken},
                       {QStringLiteral("modal"), true}};
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (QDBusPendingReply<QDBusObjectPath>(*w).isError()) {
            clearRequest();
            finish(Result::Failed);
        }
    });
}

void PrintPortal::onPrintResponse(uint response, const QVariantMap&) {
    clearRequest();
    finish(response == 0 ? Result::Sent : response == 1 ? Result::Cancelled : Result::Failed);
}

void PrintPortal::printWithLp() {
    const QString lp = QStandardPaths::findExecutable(QStringLiteral("lp"));
    if (lp.isEmpty()) {
        finish(Result::NoPrinter);
        return;
    }
    m_pdfPath = newPdfPath();
    if (!writePdf(m_image, m_pdfPath, m_title, {})) {
        finish(Result::Failed);
        return;
    }
    m_lp = new QProcess(this);
    m_lp->setProgram(lp);
    m_lp->setArguments({QStringLiteral("-t"), m_title, QStringLiteral("--"), m_pdfPath});
    m_lp->setProcessEnvironment(Fs::FileUtils::launchEnvironment(QProcessEnvironment::systemEnvironment()));
    m_lp->setStandardInputFile(QProcess::nullDevice());
    connect(m_lp, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        const QString err = QString::fromLocal8Bit(m_lp->readAllStandardError()).trimmed();
        m_lp->deleteLater();
        m_lp = nullptr;
        if (status == QProcess::NormalExit && exitCode == 0) {
            finish(Result::Sent);
            return;
        }
        qWarning().noquote() << "[sen] lp failed:" << err.left(300);
        finish(classifyLpFailure(err));
    });
    connect(m_lp, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_lp) return;
        m_lp->deleteLater();
        m_lp = nullptr;
        finish(Result::NoPrinter);
    });
    m_lp->start();
}

void PrintPortal::finish(Result result) {
    m_image = QImage();
    if (!m_pdfPath.isEmpty()) {
        QFile::remove(m_pdfPath);
        m_pdfPath.clear();
    }
    emit finished(result);
}

}
