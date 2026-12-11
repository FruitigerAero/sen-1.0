#pragma once

#include <QCache>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>
#include <QString>

namespace Sen::Core::Platform {

// Renders a filled Material 3 Expressive silhouette.  QML uses it for the
// placeholder behind avatars so the background and the masked photo share the
// exact same path (and it works with the software renderer too).
class ShapeImageProvider : public QQuickImageProvider {
public:
    ShapeImageProvider();

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

private:
    QMutex m_mutex;
    QCache<QString, QImage> m_cache{64};
};

} // namespace Sen::Core::Platform
