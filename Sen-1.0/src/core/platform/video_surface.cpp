#include "video_surface.h"

#include <QVideoFrame>
#include <QVideoSink>
#include <QPainter>

namespace Sen::Core::Platform {

VideoSurface::VideoSurface(QQuickItem* parent) : QQuickPaintedItem(parent) {
    m_sink = new QVideoSink(this);
    connect(m_sink, &QVideoSink::videoFrameChanged, this, &VideoSurface::onFrameChanged);
    setFlag(QQuickItem::ItemHasContents, true);
}

VideoSurface::~VideoSurface() = default;

void VideoSurface::onFrameChanged(const QVideoFrame& frame) {
    QImage image;
    if (frame.isValid()) image = frame.toImage();
    if (image.isNull()) {
        m_frame = QImage();
    } else {
        m_frame = image;
    }
    update();
}

void VideoSurface::paint(QPainter* painter) {
    if (m_frame.isNull()) return;
    const QRectF bounds = contentsBoundingRect();
    if (bounds.isEmpty()) return;
    qreal scale = qMin(bounds.width() / qreal(m_frame.width()),
                       bounds.height() / qreal(m_frame.height()));
    if (m_maxFrameHeight > 0) scale = qMin(scale, qreal(m_maxFrameHeight) / qreal(m_frame.height()));
    const QSizeF scaled(m_frame.width() * scale, m_frame.height() * scale);
    const QRectF target(bounds.x() + (bounds.width() - scaled.width()) / 2.0,
                        bounds.y() + (bounds.height() - scaled.height()) / 2.0,
                        scaled.width(), scaled.height());
    painter->drawImage(target, m_frame);
}

} // namespace Sen::Core::Platform
