#include "app_icon.h"

#include <QDir>
#include <QFile>
#include <QPainter>
#include <QStandardPaths>
#include <QSvgRenderer>

namespace Sen::Core::Platform {

namespace {

QColor fallbackAccent() {
    return QColor(0x67, 0x50, 0xA4);
}

QColor mixColor(const QColor& a, const QColor& b, qreal t) {
    const qreal u = 1.0 - t;
    return QColor(qRound(a.red() * u + b.red() * t),
                  qRound(a.green() * u + b.green() * t),
                  qRound(a.blue() * u + b.blue() * t));
}

QByteArray adaptedSvg(const QColor& accent) {
    static const QByteArray source = []() {
        QFile file(QStringLiteral(":/Sen/assets/icons/sen-icon.svg"));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }();
    if (source.isEmpty() || !accent.isValid()) return source;

    // Follow the Linux theme accent through the backdrop tile only; the
    // pink lotus petals are the brand mark and stay fixed.
    QByteArray svg = source;
    svg.replace("#24564C", mixColor(accent, Qt::black, 0.55).name().toUpper().toLatin1());
    return svg;
}

QByteArray monoSvg(const QColor& accent) {
    static const QByteArray source = []() {
        QFile file(QStringLiteral(":/Sen/assets/icons/sen-icon-mono.svg"));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }();
    if (source.isEmpty()) return source;
    // Qt's SVG renderer cannot resolve currentColor, so substitute the
    // theme accent before rendering instead of relying on it.
    return QByteArray(source).replace("currentColor", accent.name().toLatin1());
}

} // namespace

QImage AppIcon::render(const QColor& accent, int size) {
    if (size <= 0) return {};
    const QColor effective = accent.isValid() ? accent : fallbackAccent();
    QSvgRenderer renderer(adaptedSvg(effective));
    if (!renderer.isValid()) return {};

    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    painter.end();
    return image;
}

QImage AppIcon::renderMono(const QColor& accent, int size) {
    if (size <= 0) return {};
    const QColor effective = accent.isValid() ? accent : fallbackAccent();
    QSvgRenderer renderer(monoSvg(effective));
    if (!renderer.isValid()) return {};

    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter);
    painter.end();
    return image;
}

QIcon AppIcon::icon(const QColor& accent) {
    QIcon result;
    for (const int size : {16, 24, 32, 48, 64, 128, 256, 512}) {
        const QImage image = render(accent, size);
        if (!image.isNull()) result.addPixmap(QPixmap::fromImage(image));
    }
    return result;
}

void AppIcon::installThemeIcon(const QColor& accent) {
    const QColor effective = accent.isValid() ? accent : fallbackAccent();
    static QColor lastAccent;
    if (lastAccent.isValid() && lastAccent == effective) return;

    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (dataHome.isEmpty()) return;

    const QString svgDir = dataHome + QStringLiteral("/icons/hicolor/scalable/apps");
    if (QDir().mkpath(svgDir)) {
        QFile file(svgDir + QStringLiteral("/sen.svg"));
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(adaptedSvg(effective));
        }
    }

    for (const int size : {16, 24, 32, 48, 64, 128, 256, 512}) {
        const QString dir = dataHome + QStringLiteral("/icons/hicolor/%1x%1/apps").arg(size);
        if (!QDir().mkpath(dir)) continue;
        const QImage image = render(effective, size);
        if (!image.isNull()) image.save(dir + QStringLiteral("/sen.png"), "PNG");
    }

    lastAccent = effective;
}

} // namespace Sen::Core::Platform
