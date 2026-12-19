#pragma once

#include <QColor>
#include <QIcon>
#include <QImage>

namespace Sen::Core::Platform {

// Renders the bundled Sen lotus icon (assets/icons/sen.svg) at any size,
// recoloured to follow the Linux theme accent colour.
class AppIcon {
public:
    static QImage render(const QColor& accent, int size);
    static QIcon icon(const QColor& accent);
    // Writes accent-coloured sen.svg/png into the user's hicolor theme so
    // launchers, notifications and the tray follow the current theme colour.
    static void installThemeIcon(const QColor& accent);
};

} // namespace Sen::Core::Platform
