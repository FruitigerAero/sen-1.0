#include "icon_image_provider.h"

#include "app_icon.h"

#include <QColor>
#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QMutexLocker>
#include <QPainter>
#include <QSvgRenderer>
#include <QUrl>

#include <cmath>

namespace Sen::Core::Platform {

namespace {
QMutex& emoticonCacheMutex() {
    static QMutex mutex;
    return mutex;
}
QCache<QString, QImage>& emoticonCache() {
    static QCache<QString, QImage> cache(512);
    return cache;
}
} // namespace

IconImageProvider::IconImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QByteArray IconImageProvider::svgFor(bool filled, const QColor& color, const QString& pathData) {
    const QString rgb = color.name(QColor::HexRgb);
    const QString alpha = QString::number(color.alphaF(), 'f', 3);
    const QString paint = filled
        ? QStringLiteral("fill=\"%1\" fill-opacity=\"%2\"").arg(rgb, alpha)
        : QStringLiteral("fill=\"none\" stroke=\"%1\" stroke-opacity=\"%2\" stroke-width=\"1.5\" "
                         "stroke-linejoin=\"round\" stroke-linecap=\"round\"").arg(rgb, alpha);
    QString escaped = pathData;
    escaped.replace('&', "&amp;").replace('<', "&lt;").replace('"', "&quot;");
    return QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" width=\"24\" height=\"24\">"
                          "<path d=\"%1\" %2/></svg>").arg(escaped, paint).toUtf8();
}

QImage IconImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
    if (id.startsWith(QLatin1String("dot/"))) {
        const QStringList parts = id.split(QLatin1Char('/'));
        const QColor ring = parts.size() > 1 ? QColor(QUrl::fromPercentEncoding(parts[1].toUtf8())) : QColor(Qt::transparent);
        const QColor fill = parts.size() > 2 ? QColor(QUrl::fromPercentEncoding(parts[2].toUtf8())) : QColor(Qt::green);
        const int ratioPermille = parts.size() > 3 ? qBound(300, parts[3].toInt(), 1000) : 1000;
        const qreal ratio = ratioPermille / 1000.0;
        const QSize target = requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize : QSize(14, 14);
        if (size) *size = target;
        QImage image(target, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        const QPointF center(target.width() / 2.0, target.height() / 2.0);
        const qreal outerR = (qMin(target.width(), target.height()) - 1.0) / 2.0;
        if (ring.isValid() && ring.alpha() > 0 && ratio < 0.999) {
            painter.setBrush(ring);
            painter.drawEllipse(center, outerR, outerR);
        }
        painter.setBrush(fill.isValid() ? fill : QColor(Qt::green));
        const qreal innerR = outerR * ratio;
        painter.drawEllipse(center, innerR, innerR);
        return image;
    }
    const qsizetype nameEnd = id.indexOf(QLatin1Char('/'));
    if (nameEnd > 1) {
        const QString name = id.left(nameEnd);
        const QString svgPath = QStringLiteral(":/Sen/assets/emoticons/%1.svg").arg(name);
        if (QFile::exists(svgPath)) {
            const int logicalPx = qBound(8, id.mid(nameEnd + 1).toInt(), 128);
            qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
            if (dpr <= 1.0) {
                bool ok = false;
                const qreal scale = qEnvironmentVariable("QT_SCALE_FACTOR").toDouble(&ok);
                if (ok && scale > 0.25 && scale < 1.0) dpr = scale;
            }
            if (dpr <= 0.0) dpr = 1.0;
            const int phys = qMax(8, int(std::lround(logicalPx * dpr)));
            const QSize target = requestedSize.isValid() && !requestedSize.isEmpty()
                ? requestedSize : QSize(phys, phys);
            const QString key = name + QLatin1Char('@') + QString::number(target.width())
                                + QLatin1Char('x') + QString::number(target.height());
            {
                QMutexLocker lock(&emoticonCacheMutex());
                if (const QImage* cached = emoticonCache().object(key)) {
                    if (size) *size = cached->size();
                    return *cached;
                }
            }
            QImage image(target, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QSvgRenderer renderer(svgPath);
            if (renderer.isValid()) {
                QPainter painter(&image);
                painter.setRenderHint(QPainter::Antialiasing, true);
                painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
                renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(target)));
            }
            if (size) *size = image.size();
            {
                QMutexLocker lock(&emoticonCacheMutex());
                emoticonCache().insert(key, new QImage(image));
            }
            return image;
        }
    }
    const int first = id.indexOf('/');
    const int second = first < 0 ? -1 : id.indexOf('/', first + 1);
    const QSize target = requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize : QSize(24, 24);
    QImage image(target, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    if (size) *size = target;
    if (first < 0 || second < 0) return image;
    const bool filled = id.left(first) != QLatin1String("s");
    const QColor color(QUrl::fromPercentEncoding(id.mid(first + 1, second - first - 1).toUtf8()));
    const QString path = QUrl::fromPercentEncoding(id.mid(second + 1).toUtf8());
    if (path.isEmpty()) return image;
    QSvgRenderer renderer(svgFor(filled, color.isValid() ? color : QColor(Qt::black), path));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(target)));
    return image;
}

AppIconImageProvider::AppIconImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage AppIconImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
    // id is the colour without the leading '#' (or a percent-encoded colour).
    QString colorText = QUrl::fromPercentEncoding(id.toUtf8()).trimmed();
    if (!colorText.startsWith('#')) colorText.prepend(QLatin1Char('#'));
    const QColor color(colorText);
    int px = requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize.width() : 64;
    px = qBound(8, px, 2048);
    const QString key = (color.isValid() ? color.name() : QStringLiteral("fallback")) + QLatin1Char('/')
                        + QString::number(px);
    {
        QMutexLocker locker(&m_mutex);
        if (const QImage* cached = m_cache.object(key)) {
            if (size) *size = cached->size();
            return *cached;
        }
    }
    const QImage image = AppIcon::renderMono(color, px);
    if (size) *size = image.size();
    if (!image.isNull()) {
        QMutexLocker locker(&m_mutex);
        m_cache.insert(key, new QImage(image));
    }
    return image;
}

}
