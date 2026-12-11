import QtQuick
import Sen

// CPU-painted video frame surface.  Keeps the same `videoSink` API the call
// overlay uses for peer/self video and that the image viewer uses for playback.
VideoSurface {
    id: root
    // Kept for call-site compatibility; the surface always preserves aspect.
    property int fillMode: 0
    anchors.fill: parent
}
