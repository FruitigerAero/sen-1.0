#pragma once

#include <QColor>
#include <QIcon>
#include <QImage>

namespace Sen::Core::Platform {

// Renders the bundled Sen lotus icons at any size. render() draws the
// full-colour sen-icon.svg with its backdrop recoloured to follow the
// Linux theme accent; renderMono() draws sen-icon-mono.svg tinted with
// the accent (used for the tray and in-app marks, where a flat silhouette
// reads better than the full-colour badge).
class AppIcon {
public:
    static QImage render(const QColor& accent, int size);
    static QImage renderMono(const QColor& accent, int size);
    static QIcon icon(const QColor& accent);
    // Writes accent-coloured sen.svg/png into the user's hicolor theme so
    // launchers, notifications and the tray follow the current theme colour.
    static void installThemeIcon(const QColor& accent);
};

} // namespace Sen::Core::Platform
