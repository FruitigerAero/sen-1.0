#pragma once

#include <QColor>
#include <QIcon>
#include <QImage>

namespace Sen::Core::Platform {

// Recolours the Zalo speech-bubble mark with the Material You accent colour.
// The source icon is a flat blue/white PNG; every blue pixel becomes the
// accent, while the bubble stays white so the mark keeps its shape.
class AppIcon {
public:
    static QImage render(const QColor& accent, int size);
    static QIcon icon(const QColor& accent);
    // Writes sen.svg/png into the user's hicolor theme so launchers,
    // notifications and the tray pick up the current device colour.
    static void installThemeIcon(const QColor& accent);
};

} // namespace Sen::Core::Platform
