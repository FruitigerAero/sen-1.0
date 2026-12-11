// Material 3 Expressive color engine (OKLCH tonal palettes) — ported from Qt.
use std::collections::BTreeMap;

#[derive(Clone, Copy)]
struct Rgb {
    r: f64,
    g: f64,
    b: f64,
}

fn clamp01(v: f64) -> f64 {
    v.clamp(0.0, 1.0)
}

fn srgb_to_linear(c: f64) -> f64 {
    if c <= 0.04045 {
        c / 12.92
    } else {
        ((c + 0.055) / 1.055).powf(2.4)
    }
}

fn linear_to_srgb(c: f64) -> f64 {
    let v = clamp01(c);
    if v <= 0.0031308 {
        v * 12.92
    } else {
        1.055 * v.powf(1.0 / 2.4) - 0.055
    }
}

fn oklab_to_linear_rgb(l: f64, a: f64, b: f64) -> Rgb {
    let l_ = l + 0.3963377774 * a + 0.2158037573 * b;
    let m_ = l - 0.1055613458 * a - 0.0638541728 * b;
    let s_ = l - 0.0894841775 * a - 1.2914855480 * b;
    let l = l_ * l_ * l_;
    let m = m_ * m_ * m_;
    let s = s_ * s_ * s_;
    Rgb {
        r: 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
        g: -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
        b: -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s,
    }
}

fn linear_rgb_to_oklab(c: Rgb) -> (f64, f64, f64) {
    let l = 0.4122214708 * c.r + 0.5363325363 * c.g + 0.0514459929 * c.b;
    let m = 0.2119034982 * c.r + 0.6806995451 * c.g + 0.1073969566 * c.b;
    let s = 0.0883024619 * c.r + 0.2817188376 * c.g + 0.6299787005 * c.b;
    let l_ = l.cbrt();
    let m_ = m.cbrt();
    let s_ = s.cbrt();
    (
        0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_,
        1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_,
        0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_,
    )
}

fn in_gamut(c: Rgb) -> bool {
    const EPS: f64 = 1e-4;
    c.r >= -EPS && c.r <= 1.0 + EPS && c.g >= -EPS && c.g <= 1.0 + EPS && c.b >= -EPS && c.b <= 1.0 + EPS
}

fn oklch_to_rgb(l: f64, chroma: f64, hue_deg: f64) -> Rgb {
    let hue = hue_deg * std::f64::consts::PI / 180.0;
    let mut lo = 0.0;
    let mut hi = chroma;
    let mut best = oklab_to_linear_rgb(l, 0.0, 0.0);
    if in_gamut(best) && chroma > 0.0 {
        for _ in 0..24 {
            let mid = (lo + hi) * 0.5;
            let c = oklab_to_linear_rgb(l, mid * hue.cos(), mid * hue.sin());
            if in_gamut(c) {
                best = c;
                lo = mid;
            } else {
                hi = mid;
            }
        }
    }
    Rgb {
        r: linear_to_srgb(best.r),
        g: linear_to_srgb(best.g),
        b: linear_to_srgb(best.b),
    }
}

fn tone_to_oklab_l(tone: f64) -> f64 {
    let lstar = tone.clamp(0.0, 100.0);
    let y = if lstar <= 8.0 {
        lstar / 903.3
    } else {
        let f = (lstar + 16.0) / 116.0;
        f * f * f
    };
    y.cbrt()
}

#[derive(Clone, Copy)]
struct TonalPalette {
    hue: f64,
    chroma: f64,
}

impl TonalPalette {
    fn tone(&self, t: f64) -> String {
        let c = oklch_to_rgb(tone_to_oklab_l(t), self.chroma, self.hue);
        hex(clamp01(c.r), clamp01(c.g), clamp01(c.b))
    }
}

fn hex(r: f64, g: f64, b: f64) -> String {
    format!("#{:02X}{:02X}{:02X}", (r * 255.0).round() as u8, (g * 255.0).round() as u8, (b * 255.0).round() as u8)
}

fn palette_from_seed(seed: (f64, f64, f64), chroma_scale: f64) -> TonalPalette {
    let lin = Rgb {
        r: srgb_to_linear(seed.0),
        g: srgb_to_linear(seed.1),
        b: srgb_to_linear(seed.2),
    };
    let (l, a, b) = linear_rgb_to_oklab(lin);
    let mut hue = b.atan2(a) * 180.0 / std::f64::consts::PI;
    if hue < 0.0 {
        hue += 360.0;
    }
    TonalPalette {
        hue,
        chroma: a.hypot(b) * chroma_scale,
    }
}

/// Returns role -> #RRGGBB map.
pub fn build_scheme(seed: (f64, f64, f64), dark: bool) -> BTreeMap<String, String> {
    let p = palette_from_seed(seed, 1.0);
    let mut secondary = p;
    secondary.chroma = p.chroma.min(0.055);
    let mut tertiary = p;
    tertiary.hue = (p.hue + 60.0) % 360.0;
    tertiary.chroma = p.chroma.min(0.11);
    let mut neutral = p;
    neutral.chroma = 0.006;
    let mut neutral_variant = p;
    neutral_variant.chroma = 0.016;
    let mut error = p;
    error.hue = 25.0;
    error.chroma = 0.16;

    let tones: &[(&str, f64, f64)] = if dark {
        &[
            ("primary", 80.0, 0.0), ("onPrimary", 20.0, 0.0),
            ("primaryContainer", 30.0, 0.0), ("onPrimaryContainer", 90.0, 0.0),
            ("secondary", 80.0, 1.0), ("onSecondary", 20.0, 1.0),
            ("secondaryContainer", 30.0, 1.0), ("onSecondaryContainer", 90.0, 1.0),
            ("tertiary", 80.0, 2.0), ("onTertiary", 20.0, 2.0),
            ("tertiaryContainer", 30.0, 2.0), ("onTertiaryContainer", 90.0, 2.0),
            ("error", 80.0, 3.0), ("onError", 20.0, 3.0),
            ("errorContainer", 30.0, 3.0), ("onErrorContainer", 90.0, 3.0),
            ("background", 6.0, 4.0), ("onBackground", 90.0, 4.0),
            ("surface", 6.0, 4.0), ("onSurface", 90.0, 4.0),
            ("surfaceVariant", 30.0, 5.0), ("onSurfaceVariant", 80.0, 5.0),
            ("outline", 60.0, 5.0), ("outlineVariant", 30.0, 5.0),
            ("surfaceDim", 6.0, 4.0), ("surfaceBright", 24.0, 4.0),
            ("surfaceContainerLowest", 4.0, 4.0), ("surfaceContainerLow", 10.0, 4.0),
            ("surfaceContainer", 12.0, 4.0), ("surfaceContainerHigh", 17.0, 4.0),
            ("surfaceContainerHighest", 22.0, 4.0),
            ("inverseSurface", 90.0, 4.0), ("inverseOnSurface", 20.0, 4.0),
            ("inversePrimary", 40.0, 0.0),
        ]
    } else {
        &[
            ("primary", 40.0, 0.0), ("onPrimary", 100.0, 0.0),
            ("primaryContainer", 90.0, 0.0), ("onPrimaryContainer", 10.0, 0.0),
            ("secondary", 40.0, 1.0), ("onSecondary", 100.0, 1.0),
            ("secondaryContainer", 90.0, 1.0), ("onSecondaryContainer", 10.0, 1.0),
            ("tertiary", 40.0, 2.0), ("onTertiary", 100.0, 2.0),
            ("tertiaryContainer", 90.0, 2.0), ("onTertiaryContainer", 10.0, 2.0),
            ("error", 40.0, 3.0), ("onError", 100.0, 3.0),
            ("errorContainer", 90.0, 3.0), ("onErrorContainer", 10.0, 3.0),
            ("background", 99.0, 4.0), ("onBackground", 10.0, 4.0),
            ("surface", 98.0, 4.0), ("onSurface", 10.0, 4.0),
            ("surfaceVariant", 90.0, 5.0), ("onSurfaceVariant", 30.0, 5.0),
            ("outline", 50.0, 5.0), ("outlineVariant", 80.0, 5.0),
            ("surfaceDim", 87.0, 4.0), ("surfaceBright", 98.0, 4.0),
            ("surfaceContainerLowest", 100.0, 4.0), ("surfaceContainerLow", 96.0, 4.0),
            ("surfaceContainer", 94.0, 4.0), ("surfaceContainerHigh", 92.0, 4.0),
            ("surfaceContainerHighest", 90.0, 4.0),
            ("inverseSurface", 20.0, 4.0), ("inverseOnSurface", 95.0, 4.0),
            ("inversePrimary", 80.0, 0.0),
        ]
    };
    let palettes = [p, secondary, tertiary, error, neutral, neutral_variant];
    let mut out = BTreeMap::new();
    for (role, tone, palette_index) in tones {
        out.insert((*role).to_owned(), palettes[*palette_index as usize].tone(*tone));
    }
    out.insert("scrim".to_owned(), "#000000".to_owned());
    out.insert("shadow".to_owned(), "#000000".to_owned());
    out
}
