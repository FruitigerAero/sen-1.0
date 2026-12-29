#pragma once

#include <functional>

#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

#include <QObject>
#include <QColor>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>
#include <QDBusVariant>
#include <QFileSystemWatcher>
#include <QTimer>

#include "material_color.h"

namespace Sen::Core::Platform {

struct ZaloPalette;

class ThemeManager : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool isDarkMode READ isDarkMode WRITE setDarkMode NOTIFY darkModeChanged FINAL)
    Q_PROPERTY(int themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged FINAL)
    Q_PROPERTY(int lightVariant READ lightVariant WRITE setLightVariant NOTIFY themeVariantChanged FINAL)
    Q_PROPERTY(int darkVariant READ darkVariant WRITE setDarkVariant NOTIFY themeVariantChanged FINAL)
    Q_PROPERTY(int uiScale READ uiScale WRITE setUiScale NOTIFY uiScaleChanged FINAL)
    Q_PROPERTY(bool materialIcons READ materialIcons WRITE setMaterialIcons NOTIFY materialStyleChanged FINAL)
    Q_PROPERTY(bool materialShapes READ materialShapes WRITE setMaterialShapes NOTIFY materialStyleChanged FINAL)
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY reduceMotionChanged FINAL)
    Q_PROPERTY(QString systemFontFamily READ systemFontFamily WRITE setSystemFontFamily NOTIFY systemFontFamilyChanged FINAL)
    Q_PROPERTY(QString uiFontFamily READ uiFontFamily NOTIFY uiFontFamilyChanged FINAL)
    Q_PROPERTY(QString emojiFontFamily READ emojiFontFamily CONSTANT FINAL)
    Q_PROPERTY(QColor systemAccentColor READ systemAccentColor NOTIFY systemAccentColorChanged FINAL)
    Q_PROPERTY(bool isWayland READ isWayland CONSTANT FINAL)
    Q_PROPERTY(bool isGtkEnvironment READ isGtkEnvironment CONSTANT FINAL)
    Q_PROPERTY(QColor primaryColor READ primaryColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railBackgroundColor READ railBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(bool railIsLight READ railIsLight NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railForegroundColor READ railForegroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railSurfaceTint READ railSurfaceTint NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railSurfaceActiveTint READ railSurfaceActiveTint NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor chatBackgroundColor READ chatBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor surfaceColor READ surfaceColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor cardBackgroundColor READ cardBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor secondaryTextColor READ secondaryTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor borderColor READ borderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor chatBubbleMine READ chatBubbleMine NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor chatBubbleTheir READ chatBubbleTheir NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor hoverColor READ hoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor hoverClearColor READ hoverClearColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor controlFillColor READ controlFillColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor controlFillHoverColor READ controlFillHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor controlBorderColor READ controlBorderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor mediaPlaceholderColor READ mediaPlaceholderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railHoverClearColor READ railHoverClearColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor selectedColor READ selectedColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor pinnedColor READ pinnedColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor inputFillColor READ inputFillColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor inputFillHoverColor READ inputFillHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor dividerColor READ dividerColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor placeholderColor READ placeholderColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor iconColor READ iconColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor accentColor READ accentColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor accentHoverColor READ accentHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor accentTonalColor READ accentTonalColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor accentTonalTextColor READ accentTonalTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor selectionTextColor READ selectionTextColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor linkColor READ linkColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor badgeColor READ badgeColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor successColor READ successColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor errorBackgroundColor READ errorBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor warningBackgroundColor READ warningBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor infoBackgroundColor READ infoBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railHoverColor READ railHoverColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor railSelectedColor READ railSelectedColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QVariantMap systemPreview READ systemPreview NOTIFY systemPreviewChanged FINAL)
    Q_PROPERTY(QColor timestampColor READ timestampColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor reactionBackgroundColor READ reactionBackgroundColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor uiAccentColor READ uiAccentColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor activenessColor READ activenessColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor uiLinkColor READ uiLinkColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor reactionSurfaceColor READ reactionSurfaceColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor inactiveSubtleColor READ inactiveSubtleColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor inactiveDisabledColor READ inactiveDisabledColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor activeDisabledColor READ activeDisabledColor NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor dropOverlayColor READ dropOverlayColor NOTIFY themeColorsChanged FINAL)

    // Material 3 Expressive role scheme (generated from the seed colour).
    Q_PROPERTY(QColor m3Primary READ m3Primary NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnPrimary READ m3OnPrimary NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3PrimaryContainer READ m3PrimaryContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnPrimaryContainer READ m3OnPrimaryContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3Secondary READ m3Secondary NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnSecondary READ m3OnSecondary NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SecondaryContainer READ m3SecondaryContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnSecondaryContainer READ m3OnSecondaryContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3Tertiary READ m3Tertiary NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnTertiary READ m3OnTertiary NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3TertiaryContainer READ m3TertiaryContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnTertiaryContainer READ m3OnTertiaryContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3Error READ m3Error NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnError READ m3OnError NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3ErrorContainer READ m3ErrorContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnErrorContainer READ m3OnErrorContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3Surface READ m3Surface NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnSurface READ m3OnSurface NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SurfaceVariant READ m3SurfaceVariant NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OnSurfaceVariant READ m3OnSurfaceVariant NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3Outline READ m3Outline NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3OutlineVariant READ m3OutlineVariant NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SurfaceDim READ m3SurfaceDim NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SurfaceBright READ m3SurfaceBright NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SurfaceContainerLowest READ m3SurfaceContainerLowest NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SurfaceContainerLow READ m3SurfaceContainerLow NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SurfaceContainer READ m3SurfaceContainer NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SurfaceContainerHigh READ m3SurfaceContainerHigh NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3SurfaceContainerHighest READ m3SurfaceContainerHighest NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3InverseSurface READ m3InverseSurface NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3InverseOnSurface READ m3InverseOnSurface NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3InversePrimary READ m3InversePrimary NOTIFY themeColorsChanged FINAL)
    Q_PROPERTY(QColor m3Scrim READ m3Scrim NOTIFY themeColorsChanged FINAL)

public:
    struct GtkCssColors {
        QColor windowBg;
        QColor windowFg;
        QColor viewBg;
        QColor cardBg;
        QColor headerbarBg;
        QColor accentBg;
        bool hasAny() const {
            return windowBg.isValid() || windowFg.isValid() || viewBg.isValid()
                   || cardBg.isValid() || headerbarBg.isValid() || accentBg.isValid();
        }
    };

    static inline ThemeManager* s_instance = nullptr;
    enum ThemeMode {
        ZaloLight = 0,
        ZaloDark = 1,
        SystemTheme = 2,
        MaterialYou = 3,
        LotusPond = 4
    };
    Q_ENUM(ThemeMode)
    enum LightVariant {
        LightStandard = 0,
        LightSoft = 1,
        LightHighContrast = 2
    };
    Q_ENUM(LightVariant)
    enum DarkVariant {
        DarkStandard = 0,
        DarkBlack = 1,
        DarkHighContrast = 2
    };
    Q_ENUM(DarkVariant)

    explicit ThemeManager(QObject* parent = nullptr);

    bool isDarkMode() const { return m_isDarkMode; }
    Q_INVOKABLE void setDarkMode(bool dark);

    int themeMode() const { return m_themeMode; }
    Q_INVOKABLE void setThemeMode(int mode);
    QVariantMap systemPreview() const;

    int lightVariant() const { return m_lightVariant; }
    int darkVariant() const { return m_darkVariant; }
    Q_INVOKABLE void setLightVariant(int variant);
    Q_INVOKABLE void setDarkVariant(int variant);
    static int normalizeVariant(int variant);
    Q_INVOKABLE QColor previewColor(int mode, int variant, const QString& role) const;

    int uiScale() const { return m_uiScale; }
    Q_INVOKABLE void setUiScale(int percent);
    static constexpr int kMinInterfaceScale = 80;
    static constexpr int kMaxInterfaceScale = 150;
    static constexpr int kInterfaceScaleStep = 5;
    static int normalizeScalePercent(int pct);
    static int clampUiScale(int percent) { return normalizeScalePercent(percent); }
    // QT_SCALE_FACTOR value for a percent, e.g. 125 -> "1.25" (read at startup).
    static QByteArray uiScaleFactor(int percent);

    bool materialIcons() const { return m_materialIcons; }
    Q_INVOKABLE void setMaterialIcons(bool on);
    bool materialShapes() const { return m_materialShapes; }
    Q_INVOKABLE void setMaterialShapes(bool on);
    bool reduceMotion() const { return m_reduceMotion; }
    Q_INVOKABLE void setReduceMotion(bool on);

    QString emojiFontFamily() const { return registerEmojiFallbackFont(); }
    QString systemFontFamily() const { return m_systemFontFamily; }
    Q_INVOKABLE void setSystemFontFamily(const QString& family);
    Q_INVOKABLE void setUserFontFamily(const QString& family);
    Q_INVOKABLE QStringList availableFontFamilies() const;
    static void resetUiFontFamilyCache();
    static QString familyFromFontSpec(const QString& spec);
    static QString registerEmojiFallbackFont();
    static QString fallbackUiFamily();
    // Material 3's Google font (Roboto), bundled for offline use.
    static QString uiFontFamily();
    static QString installedFamilyName(const QString& family);
    static bool isEmojiOrSymbolFamily(const QString& family);
    static bool isUsableUiFamily(const QString& family);
    static QString chooseUiFont(const QStringList& specs, const std::function<bool(const QString&)>& usable,
                                const QString& fallback);
    static void applyEmojiFallbackToFamily(const QString& family);

    QColor systemAccentColor() const { return m_systemAccentColor; }

    bool isWayland() const;
    bool isGtkEnvironment() const;

    QColor primaryColor() const;
    QColor railBackgroundColor() const;
    bool railIsLight() const;
    QColor railForegroundColor() const;
    QColor railSurfaceTint() const;
    QColor railSurfaceActiveTint() const;
    QColor chatBackgroundColor() const;
    QColor backgroundColor() const;
    QColor surfaceColor() const;
    QColor cardBackgroundColor() const;
    QColor textColor() const;
    QColor secondaryTextColor() const;
    QColor borderColor() const;
    QColor chatBubbleMine() const;
    QColor chatBubbleTheir() const;
    QColor hoverColor() const;
    QColor hoverClearColor() const { QColor c = hoverColor(); c.setAlpha(0); return c; }
    QColor railHoverClearColor() const { QColor c = railHoverColor(); c.setAlpha(0); return c; }
    QColor selectedColor() const;
    QColor pinnedColor() const;
    QColor inputFillColor() const;
    QColor inputFillHoverColor() const;
    QColor controlFillColor() const;
    QColor controlFillHoverColor() const;
    QColor controlBorderColor() const;
    QColor mediaPlaceholderColor() const;
    QColor dividerColor() const;
    QColor placeholderColor() const;
    QColor iconColor() const;
    QColor accentColor() const;
    QColor accentHoverColor() const;
    QColor accentTonalColor() const;
    QColor accentTonalTextColor() const;
    QColor selectionTextColor() const;
    QColor linkColor() const;
    QColor badgeColor() const;
    QColor successColor() const;
    QColor errorBackgroundColor() const;
    QColor warningBackgroundColor() const;
    QColor infoBackgroundColor() const;
    QColor railHoverColor() const;
    QColor railSelectedColor() const;
    QColor timestampColor() const;
    QColor reactionBackgroundColor() const;

    QColor uiAccentColor() const;
    QColor activenessColor() const;
    QColor uiLinkColor() const;
    QColor reactionSurfaceColor() const;
    QColor inactiveSubtleColor() const;
    QColor inactiveDisabledColor() const;
    QColor activeDisabledColor() const;
    QColor dropOverlayColor() const;

    // Material 3 Expressive roles.
    QColor m3Primary() const;
    QColor m3OnPrimary() const;
    QColor m3PrimaryContainer() const;
    QColor m3OnPrimaryContainer() const;
    QColor m3Secondary() const;
    QColor m3OnSecondary() const;
    QColor m3SecondaryContainer() const;
    QColor m3OnSecondaryContainer() const;
    QColor m3Tertiary() const;
    QColor m3OnTertiary() const;
    QColor m3TertiaryContainer() const;
    QColor m3OnTertiaryContainer() const;
    QColor m3Error() const;
    QColor m3OnError() const;
    QColor m3ErrorContainer() const;
    QColor m3OnErrorContainer() const;
    QColor m3Surface() const;
    QColor m3OnSurface() const;
    QColor m3SurfaceVariant() const;
    QColor m3OnSurfaceVariant() const;
    QColor m3Outline() const;
    QColor m3OutlineVariant() const;
    QColor m3SurfaceDim() const;
    QColor m3SurfaceBright() const;
    QColor m3SurfaceContainerLowest() const;
    QColor m3SurfaceContainerLow() const;
    QColor m3SurfaceContainer() const;
    QColor m3SurfaceContainerHigh() const;
    QColor m3SurfaceContainerHighest() const;
    QColor m3InverseSurface() const;
    QColor m3InverseOnSurface() const;
    QColor m3InversePrimary() const;
    QColor m3Scrim() const;

    Q_INVOKABLE void toggleTheme();

    static bool isGtkDesktop(const QString& desktopEnv);
    static GtkCssColors gtkColorsFromCss(const QByteArray& content);
    static QPalette adwaitaPalette(bool dark);
    static QPalette buildAdwaitaPalette(bool dark);
    static QString gtkFontFromSettingsIni(const QByteArray& content);
    static bool kdeDarkFromGlobals(const QByteArray& content, bool* known);
    static QColor kdeAccentFromGlobals(const QByteArray& content);
    static bool gtkDarkFromSettingsIni(const QByteArray& content, bool* known);
    static bool portalColorSchemeFromVariant(const QVariant& raw, bool* known);
    static QColor portalAccentFromVariant(const QVariant& raw);
    static bool paletteIsDark(const QPalette& pal);
#ifdef SEN_TESTING
    static QString resolveFontSpecForTesting(const QString& spec);
    void setSystemPaletteForTesting(const QPalette& pal) {
        m_systemPalette = pal;
        m_hasExplicitSystemPalette = true;
        m_gtkCssRoles = {};
        m_systemIsDark = paletteIsDark(pal);
        if (m_themeMode == 2) {
            m_isDarkMode = m_systemIsDark;
            syncApplicationPalette();
            emit themeColorsChanged();
        }
        refreshSystemPreview();
    }
    void setGtkEnvironmentForTesting(bool on) {
        if (m_isGtkEnv == on) return;
        m_isGtkEnv = on;
        if (m_themeMode == 2) {
            syncApplicationPalette();
            emit themeColorsChanged();
        }
    }
    void setGtkCssForTesting(const QByteArray& css);
#endif

signals:
    void darkModeChanged(bool isDark);
    void themeModeChanged(int mode);
    void themeVariantChanged();
    void uiScaleChanged(int percent);
    void materialStyleChanged();
    void reduceMotionChanged();
    void themeColorsChanged();
    void systemPreviewChanged();
    void systemFontFamilyChanged(const QString& family);
    void uiFontFamilyChanged();
    void systemAccentColorChanged(const QColor& color);

public slots:
    void detectGnomeOrPortalTheme();
    void detectSystemAccentColor();
    void onPortalSettingChanged(const QString& ns, const QString& key);
    void onPortalSettingChanged(const QString& ns, const QString& key, const QDBusVariant& value);

private:
    void initSystemThemeDetection();
    void detectKdeTheme();
    void detectGtkTheme();
    void applyGtkCssColors(const GtkCssColors& colors);
    void watchKdeGlobals();
    void watchGtkConfigs();
    void detectSystemFont();
    void applyDetectedFont(const QString& family);
    void applySystemAccentColor(const QColor& detectedAccent);
    void applyPortalDarkMode(bool dark);
    bool fallbackLocalDarkMode();
    void syncApplicationPalette();
    QVariantMap computeSystemPreview() const;
    void refreshSystemPreview();
    QColor systemPaletteColor(QPalette::ColorRole role) const;
    QColor resolveColor(const QString& lightZalo, const QString& darkZalo, const QColor& systemColor = QColor()) const;
    const ZaloPalette* variantPalette() const;

    struct GtkPaletteRoles {
        QColor window;
        QColor windowText;
        QColor base;
        QColor alternateBase;
        bool dark{false};
        bool valid{false};
    };

    QColor seedColor() const;
    const Material::Scheme& m3() const;

    mutable Material::Scheme m_m3Cache;
    mutable bool m_m3CacheValid{false};

    int m_themeMode{2};
    int m_lightVariant{LightStandard};
    int m_darkVariant{DarkStandard};
    int m_uiScale{100};
    bool m_isDarkMode{false};
    bool m_materialIcons{true};
    bool m_materialShapes{true};
    bool m_reduceMotion{false};
    bool m_systemIsDark{false};
    bool m_isGtkEnv{false};
    bool m_hasExplicitSystemPalette{false};
    bool m_accentFromGtkCss{false};
    mutable QVariantMap m_systemPreview;
    QColor m_systemAccentColor;
    QColor m_gtkCssAccent;
    QPalette m_systemPalette;
    GtkPaletteRoles m_gtkCssRoles;
    QString m_systemFontFamily;
    QFileSystemWatcher* m_kdeWatcher{nullptr};
    QTimer m_kdeDebounce;
    QFileSystemWatcher* m_gtkWatcher{nullptr};
    QTimer m_gtkDebounce;
};

}
