#include "shape_image_provider.h"

#include "shape_utils.h"

#include <QColor>
#include <QMutexLocker>
#include <QUrl>

namespace Sen::Core::Platform {

ShapeImageProvider::ShapeImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage ShapeImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
    // id format: <variant>/<logical size>/<percent-encoded colour>
    const int first = id.indexOf(QLatin1Char('/'));
    const int second = first >= 0 ? id.indexOf(QLatin1Char('/'), first + 1) : -1;
    if (first < 0 || second < 0) {
        if (size) *size = QSize();
        return QImage();
    }
    const QString variant = Shapes::normalize(id.left(first));
    const int logical = id.mid(first + 1, second - first - 1).toInt();
    const QString colorText = QUrl::fromPercentEncoding(id.mid(second + 1).toUtf8());
    const QColor color(colorText);
    if (!color.isValid()) {
        if (size) *size = QSize();
        return QImage();
    }
    int px = requestedSize.width() > 0 ? requestedSize.width() : logical;
    if (px <= 0) px = 48;
    px = qBound(8, px, 2048);

    const QString key = variant + QLatin1Char('/') + QString::number(px) + QLatin1Char('/')
                        + color.name(QColor::HexArgb);
    {
        QMutexLocker locker(&m_mutex);
        if (const QImage* cached = m_cache.object(key)) {
            if (size) *size = cached->size();
            return *cached;
        }
    }
    const QImage image = Shapes::filled(variant, px, color);
    {
        QMutexLocker locker(&m_mutex);
        m_cache.insert(key, new QImage(image));
    }
    if (size) *size = image.size();
    return image;
}

} // namespace Sen::Core::Platform
