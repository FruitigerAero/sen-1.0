#pragma once

#include <QImage>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class QVideoSink;
class QVideoFrame;

namespace Sen::Core::Platform {

// A video surface that paints frames on the CPU.  QtMultimedia's VideoOutput
// relies on scene-graph textures and stays black with Qt Quick's software
// renderer (Sen's default), even though the audio track plays fine.  This
// item exposes a plain QVideoSink and paints each frame with QPainter, so
// playback works in both software and hardware modes.
class VideoSurface : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVideoSink* videoSink READ videoSink CONSTANT FINAL)
    Q_PROPERTY(int maxFrameHeight READ maxFrameHeight WRITE setMaxFrameHeight NOTIFY maxFrameHeightChanged FINAL)
public:
    explicit VideoSurface(QQuickItem* parent = nullptr);
    ~VideoSurface() override;

    QVideoSink* videoSink() const { return m_sink; }
    // Render cap chosen in the player: 0 = native/source height.
    int maxFrameHeight() const { return m_maxFrameHeight; }
    void setMaxFrameHeight(int value) { m_maxFrameHeight = value; update(); }

    void paint(QPainter* painter) override;

signals:
    void maxFrameHeightChanged();

private:
    void onFrameChanged(const QVideoFrame& frame);

    QVideoSink* m_sink{nullptr};
    int m_maxFrameHeight{0};
    QImage m_frame;
};

} // namespace Sen::Core::Platform
