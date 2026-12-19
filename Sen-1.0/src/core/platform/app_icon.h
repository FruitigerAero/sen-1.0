#pragma once

#include <QColor>
#include <QIcon>
#include <QImage>

namespace Sen::Core::Platform {

// Renders the bundled Sen lotus icon (assets/icons/sen.svg) at any size.
// The artwork has fixed colours, so the accent argument is ignored; it is
// kept only so existing callers do not change.
class AppIcon {
public:
    static QImage render(const QColor& accent, int size);
    static QIcon icon(const QColor& accent);
    // Writes sen.svg/png into the user's hicolor theme so launchers,
    // notifications and the tray show the icon even without an install.
    static void installThemeIcon(const QColor& accent);
};

} // namespace Sen::Core::Platform
