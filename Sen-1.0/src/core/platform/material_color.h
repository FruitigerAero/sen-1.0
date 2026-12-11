#pragma once

// Material 3 colour system for Sen.
//
// Generates a full light/dark Material 3 role scheme from a single seed colour.
// Tonal palettes are built in OKLCH (perceptually uniform, analytic, no solver)
// instead of HCT so the generator stays small and dependency-free. Tone values
// follow the Material 3 spec (tone = CIE L*), so role assignments are identical
// to material-color-utilities.

#include <QColor>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>
#include "core/network/rust_config.h"
#include <algorithm>
#include <cmath>

namespace Sen::Core::Platform::Material {

struct Rgb {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

inline double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

inline double srgbToLinear(double c) {
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

inline double linearToSrgb(double c) {
    const double v = clamp01(c);
    return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}

inline Rgb oklabToLinearRgb(double L, double a, double b) {
    const double l_ = L + 0.3963377774 * a + 0.2158037573 * b;
    const double m_ = L - 0.1055613458 * a - 0.0638541728 * b;
    const double s_ = L - 0.0894841775 * a - 1.2914855480 * b;
    const double l = l_ * l_ * l_;
    const double m = m_ * m_ * m_;
    const double s = s_ * s_ * s_;
    return Rgb{
        4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
        -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
        -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s,
    };
}

inline void linearRgbToOklab(const Rgb& c, double& L, double& a, double& b) {
    const double l = 0.4122214708 * c.r + 0.5363325363 * c.g + 0.0514459929 * c.b;
    const double m = 0.2119034982 * c.r + 0.6806995451 * c.g + 0.1073969566 * c.b;
    const double s = 0.0883024619 * c.r + 0.2817188376 * c.g + 0.6299787005 * c.b;
    const double l_ = std::cbrt(l);
    const double m_ = std::cbrt(m);
    const double s_ = std::cbrt(s);
    L = 0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_;
    a = 1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_;
    b = 0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_;
}

inline bool inGamut(const Rgb& c) {
    constexpr double kEps = 1e-4;
    return c.r >= -kEps && c.r <= 1.0 + kEps && c.g >= -kEps && c.g <= 1.0 + kEps &&
           c.b >= -kEps && c.b <= 1.0 + kEps;
}

// Map an OKLCH triple into sRGB by reducing chroma until it fits.
inline Rgb oklchToRgb(double L, double chroma, double hueDeg) {
    const double hue = hueDeg * M_PI / 180.0;
    double lo = 0.0;
    double hi = chroma;
    Rgb best = oklabToLinearRgb(L, 0.0, 0.0);
    if (inGamut(best) && chroma > 0.0) {
        for (int i = 0; i < 24; ++i) {
            const double mid = (lo + hi) * 0.5;
            const Rgb c = oklabToLinearRgb(L, mid * std::cos(hue), mid * std::sin(hue));
            if (inGamut(c)) {
                best = c;
                lo = mid;
            } else {
                hi = mid;
            }
        }
    }
    return Rgb{linearToSrgb(best.r), linearToSrgb(best.g), linearToSrgb(best.b)};
}

// CIE L* (Material tone) -> relative luminance -> OKLab lightness.
inline double toneToOklabL(double tone) {
    const double lstar = std::clamp(tone, 0.0, 100.0);
    double y;
    if (lstar <= 8.0) {
        y = lstar / 903.3;
    } else {
        const double f = (lstar + 16.0) / 116.0;
        y = f * f * f;
    }
    return std::cbrt(y);
}

struct TonalPalette {
    double hue = 0.0;
    double chroma = 0.0;

    QColor tone(double t) const {
        const double L = toneToOklabL(t);
        const Rgb c = oklchToRgb(L, chroma, hue);
        return QColor::fromRgbF(clamp01(c.r), clamp01(c.g), clamp01(c.b));
    }
};

inline TonalPalette paletteFromSeed(const QColor& seed, double chromaScale = 1.0) {
    Rgb lin{srgbToLinear(seed.redF()), srgbToLinear(seed.greenF()), srgbToLinear(seed.blueF())};
    double L = 0.0, a = 0.0, b = 0.0;
    linearRgbToOklab(lin, L, a, b);
    TonalPalette p;
    p.hue = std::atan2(b, a) * 180.0 / M_PI;
    if (p.hue < 0.0) p.hue += 360.0;
    p.chroma = std::hypot(a, b) * chromaScale;
    return p;
}

// Material 3 role scheme.
struct Scheme {
    QColor primary, onPrimary, primaryContainer, onPrimaryContainer;
    QColor secondary, onSecondary, secondaryContainer, onSecondaryContainer;
    QColor tertiary, onTertiary, tertiaryContainer, onTertiaryContainer;
    QColor error, onError, errorContainer, onErrorContainer;
    QColor background, onBackground;
    QColor surface, onSurface, surfaceVariant, onSurfaceVariant;
    QColor outline, outlineVariant;
    QColor surfaceDim, surfaceBright;
    QColor surfaceContainerLowest, surfaceContainerLow, surfaceContainer;
    QColor surfaceContainerHigh, surfaceContainerHighest;
    QColor inverseSurface, inverseOnSurface, inversePrimary;
    QColor scrim, shadow;
};

inline Scheme buildScheme(const QColor& seed, bool dark) {
    // Rust core owns the M3 color math when available.
    const QJsonObject request{{QStringLiteral("seed"), seed.name()}, {QStringLiteral("dark"), dark}};
    const QByteArray response = Sen::Core::Network::RustConfig::instance().callJson(
        QStringLiteral("cp_material_scheme"), QJsonDocument(request).toJson(QJsonDocument::Compact));
    const QJsonObject schemeJson = QJsonDocument::fromJson(response).object();
    if (!schemeJson.isEmpty()) {
        if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG"))
            fprintf(stderr, "[rust-core] M3 scheme from Rust\n");
        Scheme s;
        const auto set = [&schemeJson](QColor& field, const char* key) {
            field = QColor(schemeJson.value(QString::fromLatin1(key)).toString());
        };
        set(s.primary, "primary");
        set(s.onPrimary, "onPrimary");
        set(s.primaryContainer, "primaryContainer");
        set(s.onPrimaryContainer, "onPrimaryContainer");
        set(s.secondary, "secondary");
        set(s.onSecondary, "onSecondary");
        set(s.secondaryContainer, "secondaryContainer");
        set(s.onSecondaryContainer, "onSecondaryContainer");
        set(s.tertiary, "tertiary");
        set(s.onTertiary, "onTertiary");
        set(s.tertiaryContainer, "tertiaryContainer");
        set(s.onTertiaryContainer, "onTertiaryContainer");
        set(s.error, "error");
        set(s.onError, "onError");
        set(s.errorContainer, "errorContainer");
        set(s.onErrorContainer, "onErrorContainer");
        set(s.background, "background");
        set(s.onBackground, "onBackground");
        set(s.surface, "surface");
        set(s.onSurface, "onSurface");
        set(s.surfaceVariant, "surfaceVariant");
        set(s.onSurfaceVariant, "onSurfaceVariant");
        set(s.outline, "outline");
        set(s.outlineVariant, "outlineVariant");
        set(s.surfaceDim, "surfaceDim");
        set(s.surfaceBright, "surfaceBright");
        set(s.surfaceContainerLowest, "surfaceContainerLowest");
        set(s.surfaceContainerLow, "surfaceContainerLow");
        set(s.surfaceContainer, "surfaceContainer");
        set(s.surfaceContainerHigh, "surfaceContainerHigh");
        set(s.surfaceContainerHighest, "surfaceContainerHighest");
        set(s.inverseSurface, "inverseSurface");
        set(s.inverseOnSurface, "inverseOnSurface");
        set(s.inversePrimary, "inversePrimary");
        set(s.scrim, "scrim");
        set(s.shadow, "shadow");
        return s;
    }

    const TonalPalette primary = paletteFromSeed(seed, 1.0);
    TonalPalette secondary = primary;
    secondary.chroma = std::min(primary.chroma, 0.055);
    TonalPalette tertiary = primary;
    tertiary.hue = std::fmod(primary.hue + 60.0, 360.0);
    tertiary.chroma = std::min(primary.chroma, 0.11);
    TonalPalette neutral = primary;
    neutral.chroma = 0.006;
    TonalPalette neutralVariant = primary;
    neutralVariant.chroma = 0.016;
    TonalPalette error = primary;
    error.hue = 25.0;
    error.chroma = 0.16;

    Scheme s;
    if (!dark) {
        s.primary = primary.tone(40);
        s.onPrimary = primary.tone(100);
        s.primaryContainer = primary.tone(90);
        s.onPrimaryContainer = primary.tone(10);
        s.secondary = secondary.tone(40);
        s.onSecondary = secondary.tone(100);
        s.secondaryContainer = secondary.tone(90);
        s.onSecondaryContainer = secondary.tone(10);
        s.tertiary = tertiary.tone(40);
        s.onTertiary = tertiary.tone(100);
        s.tertiaryContainer = tertiary.tone(90);
        s.onTertiaryContainer = tertiary.tone(10);
        s.error = error.tone(40);
        s.onError = error.tone(100);
        s.errorContainer = error.tone(90);
        s.onErrorContainer = error.tone(10);
        s.background = neutral.tone(99);
        s.onBackground = neutral.tone(10);
        s.surface = neutral.tone(98);
        s.onSurface = neutral.tone(10);
        s.surfaceVariant = neutralVariant.tone(90);
        s.onSurfaceVariant = neutralVariant.tone(30);
        s.outline = neutralVariant.tone(50);
        s.outlineVariant = neutralVariant.tone(80);
        s.surfaceDim = neutral.tone(87);
        s.surfaceBright = neutral.tone(98);
        s.surfaceContainerLowest = neutral.tone(100);
        s.surfaceContainerLow = neutral.tone(96);
        s.surfaceContainer = neutral.tone(94);
        s.surfaceContainerHigh = neutral.tone(92);
        s.surfaceContainerHighest = neutral.tone(90);
        s.inverseSurface = neutral.tone(20);
        s.inverseOnSurface = neutral.tone(95);
        s.inversePrimary = primary.tone(80);
        s.scrim = QColor(0, 0, 0);
        s.shadow = QColor(0, 0, 0);
    } else {
        s.primary = primary.tone(80);
        s.onPrimary = primary.tone(20);
        s.primaryContainer = primary.tone(30);
        s.onPrimaryContainer = primary.tone(90);
        s.secondary = secondary.tone(80);
        s.onSecondary = secondary.tone(20);
        s.secondaryContainer = secondary.tone(30);
        s.onSecondaryContainer = secondary.tone(90);
        s.tertiary = tertiary.tone(80);
        s.onTertiary = tertiary.tone(20);
        s.tertiaryContainer = tertiary.tone(30);
        s.onTertiaryContainer = tertiary.tone(90);
        s.error = error.tone(80);
        s.onError = error.tone(20);
        s.errorContainer = error.tone(30);
        s.onErrorContainer = error.tone(90);
        s.background = neutral.tone(6);
        s.onBackground = neutral.tone(90);
        s.surface = neutral.tone(6);
        s.onSurface = neutral.tone(90);
        s.surfaceVariant = neutralVariant.tone(30);
        s.onSurfaceVariant = neutralVariant.tone(80);
        s.outline = neutralVariant.tone(60);
        s.outlineVariant = neutralVariant.tone(30);
        s.surfaceDim = neutral.tone(6);
        s.surfaceBright = neutral.tone(24);
        s.surfaceContainerLowest = neutral.tone(4);
        s.surfaceContainerLow = neutral.tone(10);
        s.surfaceContainer = neutral.tone(12);
        s.surfaceContainerHigh = neutral.tone(17);
        s.surfaceContainerHighest = neutral.tone(22);
        s.inverseSurface = neutral.tone(90);
        s.inverseOnSurface = neutral.tone(20);
        s.inversePrimary = primary.tone(40);
        s.scrim = QColor(0, 0, 0);
        s.shadow = QColor(0, 0, 0);
    }
    return s;
}

// Blend two colours in sRGB (Material state layers).
inline QColor withAlpha(const QColor& c, double alpha) {
    QColor out = c;
    out.setAlphaF(clamp01(alpha));
    return out;
}

inline QColor blend(const QColor& base, const QColor& overlay, double alpha) {
    const double a = clamp01(alpha);
    return QColor::fromRgbF(
        base.redF() * (1.0 - a) + overlay.redF() * a,
        base.greenF() * (1.0 - a) + overlay.greenF() * a,
        base.blueF() * (1.0 - a) + overlay.blueF() * a,
        base.alphaF());
}

} // namespace Sen::Core::Platform::Material
