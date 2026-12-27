#pragma once

#include <QCache>
#include <QMutex>
#include <QQuickImageProvider>

namespace Sen::Core::Platform {

class IconImageProvider : public QQuickImageProvider {
public:
    IconImageProvider();
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

    static QByteArray svgFor(bool filled, const QColor& color, const QString& pathData);
};

// image://appicon/<percent-encoded colour>: the mono Sen lotus mark rendered
// in that colour. QML cannot resolve the mono master's currentColor (and
// layer-effect tinting is invisible on the software renderer), so the
// substitution happens here, before QSvgRenderer sees the artwork.
class AppIconImageProvider : public QQuickImageProvider {
public:
    AppIconImageProvider();
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

private:
    QCache<QString, QImage> m_cache;
    QMutex m_mutex;
};

}
