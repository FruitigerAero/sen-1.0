#include "theme_manager.h"

#include <QJSEngine>
#include <QGuiApplication>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QRawFont>
#include <QProcessEnvironment>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDBusArgument>
#include <QPointer>
#include <QPalette>
#include <QSettings>
#include <QFile>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFileInfo>
#include <QCoreApplication>
#include <QStandardPaths>
#include <QDebug>
#include <QRegularExpression>
#include <QHash>
#include <QSet>
#include <cmath>

namespace Sen::Core::Platform {

namespace {
bool isKdeSession();
}

struct ZaloPalette {
    QRgb accent, accentHover, accentTonal, accentTonalText, rail, chat;
    QRgb surface, card, text, secondaryText, border, bubbleMine;
    QRgb bubbleTheir, hover, selected, pinned, inputFill, inputFillHover;
    QRgb controlFill, controlFillHover, controlBorder, mediaPlaceholder, divider, placeholder;
    QRgb icon, link, railHover, railSelected, timestamp, uiAccent;
    QRgb activeness, uiLink, reactionSurface, inactiveSubtle, inactiveDisabled, activeDisabled;
    QRgb dropOverlay, badge, success, errorBackground, warningBackground;
};

namespace {

constexpr ZaloPalette kLightStandard{
    .accent = 0xFF0068FF, .accentHover = 0xFF0045AD, .accentTonal = 0xFFE5F1FF, .accentTonalText = 0xFF0045AD,
    .rail = 0xFF005AE0, .chat = 0xFFEBECF0, .surface = 0xFFFFFFFF, .card = 0xFFEBECF0,
    .text = 0xFF081B3A, .secondaryText = 0xFF5A6981, .border = 0x1A000000, .bubbleMine = 0xFFE5F1FF,
    .bubbleTheir = 0xFFFFFFFF, .hover = 0xFFF1F2F4, .selected = 0xFFE5F1FF, .pinned = 0xFFF7F8F9,
    .inputFill = 0xFFEBECF0, .inputFillHover = 0xFFE5E7EB, .controlFill = 0xFFFFFFFF, .controlFillHover = 0xFFF3F4F6,
    .controlBorder = 0x2E000000, .mediaPlaceholder = 0xFFDCDFE4, .divider = 0x18000000, .placeholder = 0xFF5C697D,
    .icon = 0xFF5A6981, .link = 0xFF005AE0, .railHover = 0x26000000, .railSelected = 0x40000000,
    .timestamp = 0x33000000, .uiAccent = 0xFF0068FF, .activeness = 0xFF0068FF, .uiLink = 0xFF0068FF,
    .reactionSurface = 0xFFFFFFFF, .inactiveSubtle = 0xFF8A929B, .inactiveDisabled = 0xFFDBDBDB, .activeDisabled = 0xFFADD1FF,
    .dropOverlay = 0xFFF0F7FF, .badge = 0xFFC31818, .success = 0xFF37B361, .errorBackground = 0xFFFBE4E4,
    .warningBackground = 0xFFFFF7E0
};

constexpr ZaloPalette kLightSoft{
    .accent = 0xFF0A64E8, .accentHover = 0xFF0047B0, .accentTonal = 0xFFE1EAF7, .accentTonalText = 0xFF0B4AA6,
    .rail = 0xFF1E5CC0, .chat = 0xFFEDE7DC, .surface = 0xFFFAF7F1, .card = 0xFFEDE7DC,
    .text = 0xFF2A2621, .secondaryText = 0xFF6A6257, .border = 0x1A3A2A10, .bubbleMine = 0xFFDDE8F6,
    .bubbleTheir = 0xFFFBF9F5, .hover = 0xFFF1ECE3, .selected = 0xFFDDE8F6, .pinned = 0xFFF4F0E8,
    .inputFill = 0xFFEDE7DC, .inputFillHover = 0xFFE6DFD2, .controlFill = 0xFFFAF7F1, .controlFillHover = 0xFFF2EEE6,
    .controlBorder = 0x2E3A2A10, .mediaPlaceholder = 0xFFDFD7C8, .divider = 0x183A2A10, .placeholder = 0xFF6A6257,
    .icon = 0xFF6A6257, .link = 0xFF0B4AA6, .railHover = 0x26000000, .railSelected = 0x40000000,
    .timestamp = 0x33000000, .uiAccent = 0xFF0A64E8, .activeness = 0xFF0A64E8, .uiLink = 0xFF0A5AD0,
    .reactionSurface = 0xFFFAF7F1, .inactiveSubtle = 0xFF8E867A, .inactiveDisabled = 0xFFDCD5C9, .activeDisabled = 0xFFB2CBEF,
    .dropOverlay = 0xFFEEF2F8, .badge = 0xFFB8261C, .success = 0xFF3A9E5A, .errorBackground = 0xFFF7E2DA,
    .warningBackground = 0xFFFAF0D8
};

constexpr ZaloPalette kLightHighContrast{
    .accent = 0xFF0050C8, .accentHover = 0xFF003A94, .accentTonal = 0xFFD6E6FF, .accentTonalText = 0xFF002A6B,
    .rail = 0xFF003C99, .chat = 0xFFE2E5EA, .surface = 0xFFFFFFFF, .card = 0xFFE2E5EA,
    .text = 0xFF000000, .secondaryText = 0xFF2E3A48, .border = 0x73000000, .bubbleMine = 0xFFD6E6FF,
    .bubbleTheir = 0xFFFFFFFF, .hover = 0xFFE2E5EA, .selected = 0xFFD6E6FF, .pinned = 0xFFF0F2F5,
    .inputFill = 0xFFE2E5EA, .inputFillHover = 0xFFD5D9E0, .controlFill = 0xFFFFFFFF, .controlFillHover = 0xFFEEF0F3,
    .controlBorder = 0x99000000, .mediaPlaceholder = 0xFFC8CDD5, .divider = 0x59000000, .placeholder = 0xFF36424F,
    .icon = 0xFF1F2A37, .link = 0xFF0040A8, .railHover = 0x40000000, .railSelected = 0x66000000,
    .timestamp = 0x80000000, .uiAccent = 0xFF0050C8, .activeness = 0xFF0050C8, .uiLink = 0xFF0040A8,
    .reactionSurface = 0xFFFFFFFF, .inactiveSubtle = 0xFF56606C, .inactiveDisabled = 0xFFC2C7CE, .activeDisabled = 0xFF8FB2E8,
    .dropOverlay = 0xFFE0ECFF, .badge = 0xFFA80F0F, .success = 0xFF1E7A3D, .errorBackground = 0xFFF9D4D4,
    .warningBackground = 0xFFFCEDC2
};

constexpr ZaloPalette kDarkStandard{
    .accent = 0xFF005AE0, .accentHover = 0xFF3384FF, .accentTonal = 0xFF00378A, .accentTonalText = 0xFF8FBFFF,
    .rail = 0xFF121416, .chat = 0xFF16191D, .surface = 0xFF22262B, .card = 0xFF1D2025,
    .text = 0xFFDFE2E7, .secondaryText = 0xFF9FACBC, .border = 0x1AFFFFFF, .bubbleMine = 0xFF1F344D,
    .bubbleTheir = 0xFF282D33, .hover = 0x0DFFFFFF, .selected = 0xFF1F344D, .pinned = 0x26000000,
    .inputFill = 0xFF16191D, .inputFillHover = 0xFF1D2025, .controlFill = 0xFF16191D, .controlFillHover = 0xFF1D2025,
    .controlBorder = 0x1AFFFFFF, .mediaPlaceholder = 0xFF1D2025, .divider = 0x1AFFFFFF, .placeholder = 0xFF8B98A8,
    .icon = 0xFF9FACBC, .link = 0xFF66A6FF, .railHover = 0x1AFFFFFF, .railSelected = 0x0DFFFFFF,
    .timestamp = 0x0DFFFFFF, .uiAccent = 0xFF0068FF, .activeness = 0xFF66A6FF, .uiLink = 0xFF66A6FF,
    .reactionSurface = 0xFF1D2025, .inactiveSubtle = 0xFF6F7883, .inactiveDisabled = 0xFF333333, .activeDisabled = 0xFF00378A,
    .dropOverlay = 0xFF001029, .badge = 0xFFD63636, .success = 0xFF6ACD8B, .errorBackground = 0xFF3D1515,
    .warningBackground = 0xFF3A2F0A
};

constexpr ZaloPalette kDarkBlack{
    .accent = 0xFF005AE0, .accentHover = 0xFF3384FF, .accentTonal = 0xFF002C6E, .accentTonalText = 0xFF8FBFFF,
    .rail = 0xFF000000, .chat = 0xFF000000, .surface = 0xFF0C0D0F, .card = 0xFF121417,
    .text = 0xFFE4E6EB, .secondaryText = 0xFF9AA4B1, .border = 0x1FFFFFFF, .bubbleMine = 0xFF10294A,
    .bubbleTheir = 0xFF17191C, .hover = 0x12FFFFFF, .selected = 0xFF10294A, .pinned = 0x0AFFFFFF,
    .inputFill = 0xFF1C1F23, .inputFillHover = 0xFF24282D, .controlFill = 0xFF1C1F23, .controlFillHover = 0xFF24282D,
    .controlBorder = 0x1FFFFFFF, .mediaPlaceholder = 0xFF121417, .divider = 0x1AFFFFFF, .placeholder = 0xFF8D97A5,
    .icon = 0xFF9AA4B1, .link = 0xFF66A6FF, .railHover = 0x1AFFFFFF, .railSelected = 0x0DFFFFFF,
    .timestamp = 0x14FFFFFF, .uiAccent = 0xFF0068FF, .activeness = 0xFF66A6FF, .uiLink = 0xFF66A6FF,
    .reactionSurface = 0xFF121417, .inactiveSubtle = 0xFF6B7480, .inactiveDisabled = 0xFF2A2D31, .activeDisabled = 0xFF00306F,
    .dropOverlay = 0xFF000C20, .badge = 0xFFD63636, .success = 0xFF6ACD8B, .errorBackground = 0xFF2E0D0D,
    .warningBackground = 0xFF2B2306
};

constexpr ZaloPalette kDarkHighContrast{
    .accent = 0xFF0A5FE8, .accentHover = 0xFF3D85FF, .accentTonal = 0xFF0B3A80, .accentTonalText = 0xFFCFE2FF,
    .rail = 0xFF0A0B0D, .chat = 0xFF0E1013, .surface = 0xFF1A1D21, .card = 0xFF121418,
    .text = 0xFFFFFFFF, .secondaryText = 0xFFD0D7E0, .border = 0x59FFFFFF, .bubbleMine = 0xFF173A66,
    .bubbleTheir = 0xFF262B31, .hover = 0x1AFFFFFF, .selected = 0xFF173A66, .pinned = 0x14FFFFFF,
    .inputFill = 0xFF262A30, .inputFillHover = 0xFF2E333A, .controlFill = 0xFF262A30, .controlFillHover = 0xFF2E333A,
    .controlBorder = 0x80FFFFFF, .mediaPlaceholder = 0xFF2A2F35, .divider = 0x40FFFFFF, .placeholder = 0xFFBAC4D0,
    .icon = 0xFFD8DEE6, .link = 0xFF9CC7FF, .railHover = 0x26FFFFFF, .railSelected = 0x1AFFFFFF,
    .timestamp = 0x1AFFFFFF, .uiAccent = 0xFF2F7BFF, .activeness = 0xFF9CC7FF, .uiLink = 0xFF9CC7FF,
    .reactionSurface = 0xFF262A30, .inactiveSubtle = 0xFF98A3B0, .inactiveDisabled = 0xFF3D434A, .activeDisabled = 0xFF0B3A80,
    .dropOverlay = 0xFF04193D, .badge = 0xFFC92A2A, .success = 0xFF7DDB9C, .errorBackground = 0xFF4A1717,
    .warningBackground = 0xFF47390C
};

const ZaloPalette* paletteFor(int mode, int variant) {
    const int v = ThemeManager::normalizeVariant(variant);
    if (mode == ThemeManager::ZaloLight) {
        switch (v) {
        case ThemeManager::LightSoft: return &kLightSoft;
        case ThemeManager::LightHighContrast: return &kLightHighContrast;
        default: return &kLightStandard;
        }
    }
    if (mode == ThemeManager::ZaloDark) {
        switch (v) {
        case ThemeManager::DarkBlack: return &kDarkBlack;
        case ThemeManager::DarkHighContrast: return &kDarkHighContrast;
        default: return &kDarkStandard;
        }
    }
    return nullptr;
}

} // namespace

ThemeManager::ThemeManager(QObject* parent)
    : QObject(parent) {
    s_instance = this;
    QObject::connect(this, &QObject::destroyed, [](QObject* gone) {
        if (static_cast<QObject*>(s_instance) == gone) s_instance = nullptr;
    });
    QSettings settings;
    m_themeMode = settings.value("appearance/themeMode", 2).toInt();
    if (m_themeMode < ZaloLight || m_themeMode > LotusPond) {
        m_themeMode = SystemTheme;
        settings.setValue("appearance/themeMode", m_themeMode);
    }
    m_lightVariant = normalizeVariant(settings.value("appearance/lightVariant", LightStandard).toInt());
    m_darkVariant = normalizeVariant(settings.value("appearance/darkVariant", DarkStandard).toInt());
    m_uiScale = clampUiScale(settings.value("appearance/uiScale", 100).toInt());
    if (settings.value("appearance/uiScale").toInt() != m_uiScale)
        settings.setValue("appearance/uiScale", m_uiScale);
    m_materialIcons = settings.value("appearance/materialIcons", true).toBool();
    m_materialShapes = settings.value("appearance/materialShapes", true).toBool();
    m_reduceMotion = settings.value("appearance/reduceMotion", false).toBool()
                     || qEnvironmentVariable("SEN_REDUCE_MOTION") == QLatin1String("1");
    m_systemIsDark = settings.value("appearance/cachedSystemDark", false).toBool();
    m_isGtkEnv = isGtkDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP"));
    m_systemPalette = QGuiApplication::palette();
    if (paletteIsDark(m_systemPalette)) {
        m_systemIsDark = true;
    }
    const QString cachedAccent = settings.value("appearance/cachedAccentColor").toString();
    if (!cachedAccent.isEmpty()) {
        const QColor c(cachedAccent);
        if (c.isValid()) m_systemAccentColor = c;
    }
    settings.remove("appearance/cachedSystemFont");
    const QString cachedFont = installedFamilyName(settings.value("appearance/cachedDesktopFont").toString());
    if (isUsableUiFamily(cachedFont)) {
        setSystemFontFamily(cachedFont);
    }

    initSystemThemeDetection();
    detectSystemFont();

    if (m_themeMode == 0) {
        setDarkMode(false);
    } else if (m_themeMode == 1 || m_themeMode == LotusPond) {
        setDarkMode(true);
    } else {
        setDarkMode(m_systemIsDark);
    }
    syncApplicationPalette();
    connect(this, &ThemeManager::themeColorsChanged, this, &ThemeManager::refreshSystemPreview);
    connect(this, &ThemeManager::systemAccentColorChanged, this, &ThemeManager::refreshSystemPreview);
}

void ThemeManager::setThemeMode(int mode) {
    if (mode < ZaloLight || mode > LotusPond) mode = SystemTheme;
    m_themeMode = mode;
    m_m3CacheValid = false;
    QSettings settings;
    settings.setValue("appearance/themeMode", m_themeMode);
    emit themeModeChanged(m_themeMode);

    if (m_themeMode == 0) {
        setDarkMode(false);
    } else if (m_themeMode == 1 || m_themeMode == LotusPond) {
        setDarkMode(true);
    } else {
        detectGnomeOrPortalTheme();
        detectGtkTheme();
        detectKdeTheme();
        if (m_themeMode == MaterialYou) detectSystemAccentColor();
        setDarkMode(m_systemIsDark);
    }
    syncApplicationPalette();
    emit themeColorsChanged();
}

int ThemeManager::normalizeVariant(int variant) {
    return variant >= 0 && variant <= 2 ? variant : 0;
}

void ThemeManager::setLightVariant(int variant) {
    if (variant != normalizeVariant(variant) || variant == m_lightVariant) return;
    m_lightVariant = variant;
    QSettings().setValue("appearance/lightVariant", m_lightVariant);
    emit themeVariantChanged();
    m_m3CacheValid = false;
    if (m_themeMode == ZaloLight) {
        syncApplicationPalette();
        emit themeColorsChanged();
    }
}

void ThemeManager::setDarkVariant(int variant) {
    if (variant != normalizeVariant(variant) || variant == m_darkVariant) return;
    m_darkVariant = variant;
    QSettings().setValue("appearance/darkVariant", m_darkVariant);
    emit themeVariantChanged();
    m_m3CacheValid = false;
    if (m_themeMode == ZaloDark) {
        syncApplicationPalette();
        emit themeColorsChanged();
    }
}

int ThemeManager::normalizeScalePercent(int pct) {
    if (pct < kMinInterfaceScale || pct > kMaxInterfaceScale) return 100;
    return qBound(kMinInterfaceScale,
                  ((pct + kInterfaceScaleStep / 2) / kInterfaceScaleStep) * kInterfaceScaleStep,
                  kMaxInterfaceScale);
}

void ThemeManager::setUiScale(int percent) {
    percent = clampUiScale(percent);
    if (m_uiScale == percent) return;
    m_uiScale = percent;
    QSettings settings;
    settings.setValue("appearance/uiScale", m_uiScale);
    emit uiScaleChanged(m_uiScale);
}

QByteArray ThemeManager::uiScaleFactor(int percent) {
    // percent is clamped to 80..150, so at most two decimal places.
    const int p = clampUiScale(percent);
    if (p == 100) return QByteArrayLiteral("1");
    if (p % 100 == 0) return QByteArray::number(p / 100);
    const int frac = p % 100;
    if (frac % 10 == 0) return QStringLiteral("%1.%2").arg(p / 100).arg(frac / 10).toLatin1();
    return QStringLiteral("%1.%2").arg(p / 100).arg(frac, 2, 10, QLatin1Char('0')).toLatin1();
}

void ThemeManager::setDarkMode(bool dark) {
    if (m_isDarkMode != dark) {
        m_isDarkMode = dark;
        m_m3CacheValid = false;
        syncApplicationPalette();
        emit darkModeChanged(m_isDarkMode);
        emit themeColorsChanged();
    }
}

void ThemeManager::setMaterialIcons(bool on) {
    if (m_materialIcons == on) return;
    m_materialIcons = on;
    QSettings().setValue("appearance/materialIcons", on);
    emit materialStyleChanged();
}

void ThemeManager::setMaterialShapes(bool on) {
    if (m_materialShapes == on) return;
    m_materialShapes = on;
    QSettings().setValue("appearance/materialShapes", on);
    emit materialStyleChanged();
}

void ThemeManager::setReduceMotion(bool on) {
    if (m_reduceMotion == on) return;
    m_reduceMotion = on;
    QSettings().setValue("appearance/reduceMotion", on);
    emit reduceMotionChanged();
}

void ThemeManager::setSystemFontFamily(const QString& family) {
    if (m_systemFontFamily != family && !family.isEmpty()) {
        m_systemFontFamily = family;
        applyEmojiFallbackToFamily(m_systemFontFamily);
        QFont font = QGuiApplication::font();
        const QString fallback = fallbackUiFamily();
        QStringList families{m_systemFontFamily};
        if (!fallback.isEmpty() && fallback.compare(m_systemFontFamily, Qt::CaseInsensitive) != 0) families << fallback;
        font.setFamilies(families);
        QGuiApplication::setFont(font);
        emit systemFontFamilyChanged(m_systemFontFamily);
    }
}

QStringList ThemeManager::availableFontFamilies() const {
    QStringList families;
    const QStringList all = QFontDatabase::families();
    const QString preferred = uiFontFamily();
    QString preferredName;
    for (const QString& entry : all) {
        QString name = entry;
        const int bracket = name.indexOf(QLatin1String(" ["));
        if (bracket > 0) name.truncate(bracket);
        if (name.compare(preferred, Qt::CaseInsensitive) == 0) preferredName = name;
        if (!name.isEmpty() && !families.contains(name, Qt::CaseInsensitive) && !isEmojiOrSymbolFamily(name))
            families << name;
    }
    families.sort(Qt::CaseInsensitive);
    if (!preferredName.isEmpty()) families.removeAll(preferredName);
    families.prepend(preferredName.isEmpty() ? preferred : preferredName);
    return families;
}

void ThemeManager::setUserFontFamily(const QString& family) {
    const QString name = installedFamilyName(family);
    if (name.isEmpty()) return;
    QSettings().setValue("appearance/fontFamily", name);
    applyDetectedFont(name);
    resetUiFontFamilyCache();
    emit uiFontFamilyChanged();
}

namespace {

QString& cachedEmojiFallbackFamily() {
    static QString family;
    return family;
}

QString findBundledFontPath(const QString& fileName) {
    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList candidates{
        appDir + QStringLiteral("/../share/sen/fonts/") + fileName,
        appDir + QStringLiteral("/assets/fonts/") + fileName,
        appDir + QStringLiteral("/../assets/fonts/") + fileName,
    };
    const QString located = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                   QStringLiteral("sen/fonts/") + fileName);
    if (!located.isEmpty()) candidates << located;
#ifdef SEN_SOURCE_DIR
    candidates << QStringLiteral(SEN_SOURCE_DIR "/assets/fonts/") + fileName;
#endif
    for (const QString& path : candidates) {
        if (!path.isEmpty() && QFileInfo::exists(path)) return path;
    }
    return {};
}

QString findBundledEmojiFontPath() {
    return findBundledFontPath(QStringLiteral("SenEmoji-CBDT.ttf"));
}

}

QString ThemeManager::registerEmojiFallbackFont() {
    QString& family = cachedEmojiFallbackFamily();
    if (family.isEmpty()) {
        const QString path = findBundledEmojiFontPath();
        if (!path.isEmpty()) {
            const int id = QFontDatabase::addApplicationFont(path);
            if (id >= 0) {
                const QStringList families = QFontDatabase::applicationFontFamilies(id);
                if (!families.isEmpty()) family = families.first();
            }
        }
    }
    if (!family.isEmpty()) {
        const QStringList bases{
            QGuiApplication::font().family(),
            QStringLiteral("Sans Serif"),
            QStringLiteral("sans-serif"),
            QStringLiteral("Inter"),
            QStringLiteral("Noto Sans"),
            QStringLiteral("Cantarell"),
            QStringLiteral("Ubuntu"),
            QStringLiteral("Liberation Sans"),
            QStringLiteral("DejaVu Sans"),
        };
        for (const QString& base : bases) {
            applyEmojiFallbackToFamily(base);
        }
    }
    return family;
}

QString ThemeManager::installedFamilyName(const QString& family) {
    const QString wanted = family.trimmed();
    if (wanted.isEmpty()) return {};
    for (const QString& entry : QFontDatabase::families()) {
        QString name = entry;
        const int bracket = name.indexOf(QLatin1String(" ["));
        if (bracket > 0) name.truncate(bracket);
        if (name.compare(wanted, Qt::CaseInsensitive) == 0) return name;
    }
    return {};
}

bool ThemeManager::isEmojiOrSymbolFamily(const QString& family) {
    const QString f = family.trimmed();
    if (f.isEmpty()) return false;
    if (f.contains(QLatin1String("emoji"), Qt::CaseInsensitive)) return true;
    const QString& bundledEmoji = cachedEmojiFallbackFamily();
    if (!bundledEmoji.isEmpty() && f.compare(bundledEmoji, Qt::CaseInsensitive) == 0) return true;
    static const QStringList kSymbolFamilies{
        QStringLiteral("Symbol"), QStringLiteral("Standard Symbols PS"), QStringLiteral("Standard Symbols L"),
        QStringLiteral("OpenSymbol"), QStringLiteral("Webdings"), QStringLiteral("Wingdings"),
        QStringLiteral("Noto Sans Symbols"), QStringLiteral("Noto Sans Symbols 2"), QStringLiteral("Noto Sans Math"),
        QStringLiteral("Noto Music")};
    for (const QString& s : kSymbolFamilies) {
        if (f.compare(s, Qt::CaseInsensitive) == 0) return true;
    }
    const QList<QFontDatabase::WritingSystem> systems = QFontDatabase::writingSystems(f);
    return systems.size() == 1 && systems.first() == QFontDatabase::Symbol;
}

bool ThemeManager::isUsableUiFamily(const QString& family) {
    const QString name = installedFamilyName(family);
    if (name.isEmpty() || isEmojiOrSymbolFamily(name)) return false;
    QFont probe(name);
    probe.setStyleStrategy(QFont::NoFontMerging);
    const QRawFont raw = QRawFont::fromFont(probe);
    if (!raw.isValid()) return false;
    // Monospaced faces make a poor Material UI; only accept proportional faces.
    if (QFontInfo(probe).fixedPitch()) return false;
    for (const char16_t c : {u'a', u'\u1EA1', u'\u01B0', u'\u01A1', u'\u0111', u'\u1EC5'}) {
        if (!raw.supportsCharacter(QChar(c))) return false;
    }
    return true;
}

QString ThemeManager::chooseUiFont(const QStringList& specs, const std::function<bool(const QString&)>& usable,
                                   const QString& fallback) {
    for (const QString& spec : specs) {
        const QString family = familyFromFontSpec(spec);
        if (!family.isEmpty() && usable && usable(family)) return family;
    }
    return fallback;
}

namespace {
QString s_cachedUiFontFamily;
}

void ThemeManager::resetUiFontFamilyCache() {
    s_cachedUiFontFamily.clear();
}

QString ThemeManager::uiFontFamily() {
    QString& family = s_cachedUiFontFamily;
    if (!family.isEmpty()) return family;
    // A user-chosen system font wins; bundled Be Vietnam Pro is the default.
    const QString chosen = installedFamilyName(
        QSettings().value("appearance/fontFamily").toString());
    if (!chosen.isEmpty() && isUsableUiFamily(chosen)) {
        family = chosen;
        return family;
    }
    QString bundledFamily;
    for (const char* file : {"BeVietnamPro-Regular.ttf", "BeVietnamPro-Medium.ttf", "BeVietnamPro-SemiBold.ttf"}) {
        const QString path = findBundledFontPath(QString::fromLatin1(file));
        if (path.isEmpty()) continue;
        const int id = QFontDatabase::addApplicationFont(path);
        if (id < 0 || !bundledFamily.isEmpty()) continue;
        const QStringList fams = QFontDatabase::applicationFontFamilies(id);
        if (!fams.isEmpty()) bundledFamily = fams.first();
    }
    if (!bundledFamily.isEmpty()) {
        family = bundledFamily;
        return family;
    }
    for (const QString& preferred : {QStringLiteral("Google Sans"), QStringLiteral("Roboto")}) {
        const QString installed = installedFamilyName(preferred);
        if (!installed.isEmpty()) {
            family = installed;
            return family;
        }
    }
    for (const char* file : {"GoogleSans-VF.ttf", "Roboto-VF.ttf", "Roboto-Italic-VF.ttf"}) {
        const QString path = findBundledFontPath(QString::fromLatin1(file));
        if (path.isEmpty()) continue;
        const int id = QFontDatabase::addApplicationFont(path);
        const QStringList families = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
        if (!families.isEmpty()) {
            family = families.first();
            return family;
        }
    }
    family = fallbackUiFamily();
    return family;
}

QString ThemeManager::fallbackUiFamily() {
    static QString family;
    if (!family.isEmpty()) return family;
    const QString noto = QStringLiteral("Noto Sans");
    const QString installed = installedFamilyName(noto);
    if (!installed.isEmpty()) {
        family = installed;
        return family;
    }
    const QString path = findBundledFontPath(QStringLiteral("NotoSans-VF.ttf"));
    if (!path.isEmpty()) {
        const int id = QFontDatabase::addApplicationFont(path);
        const QStringList families = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
        if (!families.isEmpty()) {
            family = families.first();
            return family;
        }
    }
    return QGuiApplication::font().family();
}

void ThemeManager::applyEmojiFallbackToFamily(const QString& family) {
    const QString& emojiFamily = cachedEmojiFallbackFamily();
    if (emojiFamily.isEmpty() || family.isEmpty() || family == emojiFamily) return;
    QStringList subs = QFont::substitutes(family);
    if (!subs.contains(emojiFamily)) {
        QFont::insertSubstitution(family, emojiFamily);
    }
}

void ThemeManager::syncApplicationPalette() {
    QPalette pal;
    const QColor bg = backgroundColor();
    const QColor txt = textColor();
    const QColor base = inputFillColor();
    const QColor card = cardBackgroundColor();
    const QColor accent = accentColor();
    const QColor placeholder = placeholderColor();

    pal.setColor(QPalette::Window, bg);
    pal.setColor(QPalette::WindowText, txt);
    pal.setColor(QPalette::Base, base);
    pal.setColor(QPalette::AlternateBase, card);
    pal.setColor(QPalette::Text, txt);
    pal.setColor(QPalette::Button, card);
    pal.setColor(QPalette::ButtonText, txt);
    pal.setColor(QPalette::PlaceholderText, placeholder);
    pal.setColor(QPalette::Highlight, accent);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::ToolTipBase,
                 m_themeMode == LotusPond ? m3().surfaceContainerLow : (m_isDarkMode ? QColor("#25272A") : QColor("#FFFFFF")));
    pal.setColor(QPalette::ToolTipText, txt);
    pal.setColor(QPalette::Mid, borderColor());

    const QColor disabledTxt = m_isDarkMode ? QColor("#6E7176") : QColor("#9A9CA0");
    pal.setColor(QPalette::Disabled, QPalette::WindowText, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::Text, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, disabledTxt);
    pal.setColor(QPalette::Disabled, QPalette::Highlight,
                 m_themeMode == LotusPond ? m3().surfaceContainerHigh : (m_isDarkMode ? QColor("#2A313A") : QColor("#DCE8FF")));

    QGuiApplication::setPalette(pal);
}

void ThemeManager::toggleTheme() {
    setThemeMode(m_isDarkMode ? 0 : 1);
}

bool ThemeManager::isWayland() const {
    const QString platformName = QGuiApplication::platformName();
    if (platformName.contains("wayland", Qt::CaseInsensitive)) {
        return true;
    }
    const auto env = QProcessEnvironment::systemEnvironment();
    return env.value("XDG_SESSION_TYPE").compare("wayland", Qt::CaseInsensitive) == 0;
}

bool ThemeManager::isGtkDesktop(const QString& desktopEnv) {
    const QString desktop = desktopEnv.toLower();
    return desktop.contains(QLatin1String("gnome")) || desktop.contains(QLatin1String("ubuntu"))
           || desktop.contains(QLatin1String("unity")) || desktop.contains(QLatin1String("cinnamon"))
           || desktop.contains(QLatin1String("xfce")) || desktop.contains(QLatin1String("mate"))
           || desktop.contains(QLatin1String("budgie")) || desktop.contains(QLatin1String("pantheon"));
}

bool ThemeManager::isGtkEnvironment() const {
    return m_isGtkEnv;
}

bool ThemeManager::paletteIsDark(const QPalette& pal) {
    const QColor win = pal.color(QPalette::Window);
    if (!win.isValid()) return false;
    return 0.299 * win.red() + 0.587 * win.green() + 0.114 * win.blue() < 128.0;
}

QPalette ThemeManager::adwaitaPalette(bool dark) {
    static const QPalette cachedDark = buildAdwaitaPalette(true);
    static const QPalette cachedLight = buildAdwaitaPalette(false);
    return dark ? cachedDark : cachedLight;
}

QPalette ThemeManager::buildAdwaitaPalette(bool dark) {
    QPalette pal;
    if (dark) {
        pal.setColor(QPalette::Window, QColor("#242424"));
        pal.setColor(QPalette::Base, QColor("#1E1E1E"));
        pal.setColor(QPalette::AlternateBase, QColor("#303030"));
        pal.setColor(QPalette::WindowText, QColor("#FFFFFF"));
        pal.setColor(QPalette::Text, QColor("#FFFFFF"));
        pal.setColor(QPalette::PlaceholderText, QColor("#9A9996"));
    } else {
        pal.setColor(QPalette::Window, QColor("#FAFAFA"));
        pal.setColor(QPalette::Base, QColor("#FFFFFF"));
        pal.setColor(QPalette::AlternateBase, QColor("#EBEBEB"));
        pal.setColor(QPalette::WindowText, QColor("#323232"));
        pal.setColor(QPalette::Text, QColor("#323232"));
        pal.setColor(QPalette::PlaceholderText, QColor("#636363"));
    }
    return pal;
}

QColor ThemeManager::systemPaletteColor(QPalette::ColorRole role) const {
    if (m_gtkCssRoles.valid && m_gtkCssRoles.dark == m_isDarkMode) {
        switch (role) {
        case QPalette::Window:
            return m_gtkCssRoles.window;
        case QPalette::WindowText:
        case QPalette::Text:
            return m_gtkCssRoles.windowText;
        case QPalette::Base:
            return m_gtkCssRoles.base;
        case QPalette::AlternateBase:
            return m_gtkCssRoles.alternateBase;
        default:
            return {};
        }
    }
    if (m_hasExplicitSystemPalette) {
        const QColor win = m_systemPalette.color(QPalette::Window);
        if (win.isValid() && paletteIsDark(m_systemPalette) == m_isDarkMode) {
            return m_systemPalette.color(role);
        }
    }
    if (m_isGtkEnv) {
        if (!isKdeSession()) {
            switch (role) {
            case QPalette::Window:
            case QPalette::WindowText:
            case QPalette::Text:
            case QPalette::Base:
            case QPalette::AlternateBase:
            case QPalette::PlaceholderText:
                return adwaitaPalette(m_isDarkMode).color(role);
            default:
                return {};
            }
        }
    }
    const QColor win = m_systemPalette.color(QPalette::Window);
    if (!win.isValid() || paletteIsDark(m_systemPalette) != m_isDarkMode) return QColor();
    return m_systemPalette.color(role);
}

QColor ThemeManager::resolveColor(const QString& lightZalo, const QString& darkZalo, const QColor& systemColor) const {
    if (m_themeMode == 0) {
        return QColor(lightZalo);
    }
    if (m_themeMode == 1) {
        return QColor(darkZalo);
    }
    if (systemColor.isValid()) {
        return systemColor;
    }
    return m_isDarkMode ? QColor(darkZalo) : QColor(lightZalo);
}

QColor ThemeManager::seedColor() const {
    if (m_themeMode == 3 && m_systemAccentColor.isValid()) {
        return m_systemAccentColor;
    }
    return QColor("#0068FF");
}

namespace {

// Sen's paper-and-ink palette: warm paper neutrals with Zalo blue kept as a stamp.
// Used for the Zalo Light, Zalo Dark and System modes.
Material::Scheme zaloScheme(bool dark) {
    Material::Scheme s;
    if (!dark) {
        s.primary = QColor("#0068FF");
        s.onPrimary = QColor("#FFFFFF");
        s.primaryContainer = QColor("#DCE8FF");
        s.onPrimaryContainer = QColor("#0B2E66");
        s.secondary = QColor("#4E5A6B");
        s.onSecondary = QColor("#FFFFFF");
        s.secondaryContainer = QColor("#E7EAEE");
        s.onSecondaryContainer = QColor("#242C36");
        s.tertiary = QColor("#5B6770");
        s.onTertiary = QColor("#FFFFFF");
        s.tertiaryContainer = QColor("#E9E7E1");
        s.onTertiaryContainer = QColor("#2B2F2E");
        s.error = QColor("#B3261E");
        s.onError = QColor("#FFFFFF");
        s.errorContainer = QColor("#F9DEDC");
        s.onErrorContainer = QColor("#410E0B");
        s.background = QColor("#FBFAF8");
        s.onBackground = QColor("#1F2328");
        s.surface = QColor("#FBFAF8");
        s.onSurface = QColor("#1F2328");
        s.surfaceVariant = QColor("#EFEDE8");
        s.onSurfaceVariant = QColor("#5D636B");
        s.outline = QColor("#8B8F96");
        s.outlineVariant = QColor("#D8D5CF");
        s.surfaceDim = QColor("#DCD9D3");
        s.surfaceBright = QColor("#FFFFFF");
        s.surfaceContainerLowest = QColor("#FFFFFF");
        s.surfaceContainerLow = QColor("#F5F3EF");
        s.surfaceContainer = QColor("#F0EEEA");
        s.surfaceContainerHigh = QColor("#E9E6E1");
        s.surfaceContainerHighest = QColor("#E2DFD9");
        s.inverseSurface = QColor("#2F3338");
        s.inverseOnSurface = QColor("#F3F1EC");
        s.inversePrimary = QColor("#A9C7FF");
    } else {
        s.primary = QColor("#9EC3FF");
        s.onPrimary = QColor("#002E66");
        s.primaryContainer = QColor("#163B6B");
        s.onPrimaryContainer = QColor("#D8E6FF");
        s.secondary = QColor("#BCC4CF");
        s.onSecondary = QColor("#17202B");
        s.secondaryContainer = QColor("#2A313A");
        s.onSecondaryContainer = QColor("#DEE3EA");
        s.tertiary = QColor("#C3C8C4");
        s.onTertiary = QColor("#2D3230");
        s.tertiaryContainer = QColor("#353A37");
        s.onTertiaryContainer = QColor("#E3E7E3");
        s.error = QColor("#FFB4AB");
        s.onError = QColor("#690005");
        s.errorContainer = QColor("#93000A");
        s.onErrorContainer = QColor("#FFDAD6");
        s.background = QColor("#151618");
        s.onBackground = QColor("#E9E7E2");
        s.surface = QColor("#151618");
        s.onSurface = QColor("#E9E7E2");
        s.surfaceVariant = QColor("#26282C");
        s.onSurfaceVariant = QColor("#B1B5BC");
        s.outline = QColor("#8B9097");
        s.outlineVariant = QColor("#33363A");
        s.surfaceDim = QColor("#101112");
        s.surfaceBright = QColor("#3B3D41");
        s.surfaceContainerLowest = QColor("#0F1011");
        s.surfaceContainerLow = QColor("#1A1B1D");
        s.surfaceContainer = QColor("#1E2022");
        s.surfaceContainerHigh = QColor("#25272A");
        s.surfaceContainerHighest = QColor("#2C2E32");
        s.inverseSurface = QColor("#E9E7E2");
        s.inverseOnSurface = QColor("#2B2E32");
        s.inversePrimary = QColor("#0068FF");
    }
    s.scrim = QColor("#000000");
    s.shadow = QColor("#000000");
    return s;
}

Material::Scheme zaloVariantScheme(bool dark, int variant) {
    const int v = ThemeManager::normalizeVariant(variant);
    if (v == 0) return zaloScheme(dark);
    const ZaloPalette* pal = dark
        ? (v == ThemeManager::DarkHighContrast ? &kDarkHighContrast : &kDarkBlack)
        : (v == ThemeManager::LightHighContrast ? &kLightHighContrast : &kLightSoft);
    const ZaloPalette& p = *pal;
    Material::Scheme s;
    s.primary = QColor::fromRgba(p.accent);
    s.onPrimary = QColor("#FFFFFF");
    s.primaryContainer = QColor::fromRgba(p.accentTonal);
    s.onPrimaryContainer = QColor::fromRgba(p.accentTonalText);
    s.secondary = QColor::fromRgba(p.secondaryText);
    s.onSecondary = QColor::fromRgba(p.surface);
    s.secondaryContainer = QColor::fromRgba(p.selected);
    s.onSecondaryContainer = QColor::fromRgba(p.text);
    s.tertiary = QColor::fromRgba(p.link);
    s.onTertiary = QColor::fromRgba(p.surface);
    s.tertiaryContainer = QColor::fromRgba(p.controlFill);
    s.onTertiaryContainer = QColor::fromRgba(p.text);
    s.error = QColor::fromRgba(p.badge);
    s.onError = QColor("#FFFFFF");
    s.errorContainer = QColor::fromRgba(p.errorBackground);
    s.onErrorContainer = QColor::fromRgba(p.badge);
    s.background = QColor::fromRgba(p.chat);
    s.onBackground = QColor::fromRgba(p.text);
    s.surface = QColor::fromRgba(p.surface);
    s.onSurface = QColor::fromRgba(p.text);
    s.surfaceVariant = QColor::fromRgba(p.chat);
    s.onSurfaceVariant = QColor::fromRgba(p.secondaryText);
    s.outline = QColor::fromRgba(p.inactiveSubtle);
    s.outlineVariant = QColor::fromRgba(p.divider);
    s.surfaceDim = QColor::fromRgba(p.chat);
    s.surfaceBright = QColor::fromRgba(p.controlFill);
    s.surfaceContainerLowest = QColor::fromRgba(p.controlFill);
    s.surfaceContainerLow = QColor::fromRgba(p.card);
    s.surfaceContainer = QColor::fromRgba(p.chat);
    s.surfaceContainerHigh = QColor::fromRgba(p.inputFill);
    s.surfaceContainerHighest = QColor::fromRgba(p.inputFillHover);
    s.inverseSurface = dark ? QColor("#E9E7E2") : QColor("#2F3338");
    s.inverseOnSurface = dark ? QColor("#2B2E32") : QColor("#F3F1EC");
    s.inversePrimary = QColor::fromRgba(p.accentTonalText);
    s.scrim = QColor("#000000");
    s.shadow = QColor("#000000");
    return s;
}

// Lotus Pond: deep pond greens with a soft pink bloom as the single accent.
// Every role is one of the eight palette colours; nothing is brightened.
Material::Scheme lotusScheme() {
    const QColor bg("#0E1615");
    const QColor panel("#15201F");
    const QColor raised("#1C2A28");
    const QColor border("#283835");
    const QColor pond("#24564C");
    const QColor pink("#D6A1AD");
    const QColor text("#E5ECEA");
    const QColor muted("#94A7A2");
    Material::Scheme s;
    s.primary = pond;
    s.onPrimary = text;
    s.primaryContainer = pond;
    s.onPrimaryContainer = text;
    s.secondary = pink;
    s.onSecondary = bg;
    s.secondaryContainer = pond;
    s.onSecondaryContainer = text;
    s.tertiary = pink;
    s.onTertiary = bg;
    s.tertiaryContainer = raised;
    s.onTertiaryContainer = pink;
    s.error = pink;
    s.onError = bg;
    s.errorContainer = panel;
    s.onErrorContainer = pink;
    s.background = bg;
    s.onBackground = text;
    s.surface = bg;
    s.onSurface = text;
    s.surfaceVariant = panel;
    s.onSurfaceVariant = muted;
    s.outline = border;
    s.outlineVariant = border;
    s.surfaceDim = bg;
    s.surfaceBright = raised;
    s.surfaceContainerLowest = bg;
    s.surfaceContainerLow = panel;
    s.surfaceContainer = panel;
    s.surfaceContainerHigh = raised;
    s.surfaceContainerHighest = raised;
    s.inverseSurface = text;
    s.inverseOnSurface = bg;
    s.inversePrimary = pond;
    s.scrim = bg;
    s.shadow = bg;
    return s;
}

}

const Material::Scheme& ThemeManager::m3() const {
    if (!m_m3CacheValid) {
        if (m_themeMode == LotusPond) {
            m_m3Cache = lotusScheme();
        } else if (m_themeMode == MaterialYou) {
            m_m3Cache = Material::buildScheme(seedColor(), m_isDarkMode);
        } else if (m_themeMode == ZaloLight) {
            m_m3Cache = zaloVariantScheme(false, m_lightVariant);
        } else if (m_themeMode == ZaloDark) {
            m_m3Cache = zaloVariantScheme(true, m_darkVariant);
        } else {
            m_m3Cache = zaloScheme(m_isDarkMode);
        }
        m_m3CacheValid = true;
    }
    return m_m3Cache;
}

#define ZM3_ROLE(NAME, FIELD)                       \
    QColor ThemeManager::NAME() const {             \
        return m3().FIELD;                          \
    }

ZM3_ROLE(m3Primary, primary)
ZM3_ROLE(m3OnPrimary, onPrimary)
ZM3_ROLE(m3PrimaryContainer, primaryContainer)
ZM3_ROLE(m3OnPrimaryContainer, onPrimaryContainer)
ZM3_ROLE(m3Secondary, secondary)
ZM3_ROLE(m3OnSecondary, onSecondary)
ZM3_ROLE(m3SecondaryContainer, secondaryContainer)
ZM3_ROLE(m3OnSecondaryContainer, onSecondaryContainer)
ZM3_ROLE(m3Tertiary, tertiary)
ZM3_ROLE(m3OnTertiary, onTertiary)
ZM3_ROLE(m3TertiaryContainer, tertiaryContainer)
ZM3_ROLE(m3OnTertiaryContainer, onTertiaryContainer)
ZM3_ROLE(m3Error, error)
ZM3_ROLE(m3OnError, onError)
ZM3_ROLE(m3ErrorContainer, errorContainer)
ZM3_ROLE(m3OnErrorContainer, onErrorContainer)
ZM3_ROLE(m3Surface, surface)
ZM3_ROLE(m3OnSurface, onSurface)
ZM3_ROLE(m3SurfaceVariant, surfaceVariant)
ZM3_ROLE(m3OnSurfaceVariant, onSurfaceVariant)
ZM3_ROLE(m3Outline, outline)
ZM3_ROLE(m3OutlineVariant, outlineVariant)
ZM3_ROLE(m3SurfaceDim, surfaceDim)
ZM3_ROLE(m3SurfaceBright, surfaceBright)
ZM3_ROLE(m3SurfaceContainerLowest, surfaceContainerLowest)
ZM3_ROLE(m3SurfaceContainerLow, surfaceContainerLow)
ZM3_ROLE(m3SurfaceContainer, surfaceContainer)
ZM3_ROLE(m3SurfaceContainerHigh, surfaceContainerHigh)
ZM3_ROLE(m3SurfaceContainerHighest, surfaceContainerHighest)
ZM3_ROLE(m3InverseSurface, inverseSurface)
ZM3_ROLE(m3InverseOnSurface, inverseOnSurface)
ZM3_ROLE(m3InversePrimary, inversePrimary)
ZM3_ROLE(m3Scrim, scrim)

#undef ZM3_ROLE

QVariantMap ThemeManager::computeSystemPreview() const {
    auto* self = const_cast<ThemeManager*>(this);
    const int mode = m_themeMode;
    const bool dark = m_isDarkMode;
    self->m_themeMode = SystemTheme;
    self->m_isDarkMode = m_systemIsDark;
    self->m_m3CacheValid = false;
    const QVariantMap out{
        {QStringLiteral("dark"), m_systemIsDark},
        {QStringLiteral("surface"), surfaceColor()},
        {QStringLiteral("rail"), railBackgroundColor()},
        {QStringLiteral("chat"), chatBackgroundColor()},
        {QStringLiteral("bubbleMine"), chatBubbleMine()},
    };
    self->m_themeMode = mode;
    self->m_isDarkMode = dark;
    self->m_m3CacheValid = false;
    return out;
}

QVariantMap ThemeManager::systemPreview() const {
    if (m_systemPreview.isEmpty()) m_systemPreview = computeSystemPreview();
    return m_systemPreview;
}

void ThemeManager::refreshSystemPreview() {
    QVariantMap next = computeSystemPreview();
    if (next == m_systemPreview) return;
    m_systemPreview = std::move(next);
    emit systemPreviewChanged();
}

const ZaloPalette* ThemeManager::variantPalette() const {
    if (m_themeMode != ZaloLight && m_themeMode != ZaloDark) return nullptr;
    const int variant = m_themeMode == ZaloDark ? m_darkVariant : m_lightVariant;
    if (variant == 0) return nullptr;
    return paletteFor(m_themeMode, variant);
}

QColor ThemeManager::previewColor(int mode, int variant, const QString& role) const {
    if (mode != ZaloLight && mode != ZaloDark) return {};
    const Material::Scheme scheme = zaloVariantScheme(mode == ZaloDark, variant);
    if (role == QLatin1String("surface")) return scheme.surface;
    if (role == QLatin1String("rail")) return scheme.surfaceContainer;
    if (role == QLatin1String("chat")) return scheme.surfaceContainerLow;
    if (role == QLatin1String("bubbleMine")) return scheme.primaryContainer;
    return {};
}

QColor ThemeManager::primaryColor() const {
    return m3().primary;
}

QColor ThemeManager::accentColor() const {
    return m_themeMode == LotusPond ? m3().tertiary : m3().primary;
}

QColor ThemeManager::accentHoverColor() const {
    if (m_themeMode == LotusPond) return Material::blend(m3().tertiary, m3().onTertiary, 0.16);
    return Material::blend(m3().primary, m3().onPrimary, m_isDarkMode ? 0.16 : 0.10);
}

QColor ThemeManager::accentTonalColor() const {
    return m3().primaryContainer;
}

QColor ThemeManager::accentTonalTextColor() const {
    return m3().onPrimaryContainer;
}

namespace {
double relativeLuminanceOf(const QColor& c) {
    auto lin = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}
double contrastRatioOf(const QColor& a, const QColor& b) {
    const double la = relativeLuminanceOf(a);
    const double lb = relativeLuminanceOf(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}
}

QColor ThemeManager::selectionTextColor() const {
    const QColor bg = accentColor();
    const QColor white(QStringLiteral("#FFFFFF"));
    const QColor dark(QStringLiteral("#111827"));
    return contrastRatioOf(white, bg) >= contrastRatioOf(dark, bg) ? white : dark;
}

QColor ThemeManager::railBackgroundColor() const {
    return m3().surfaceContainer;
}

bool ThemeManager::railIsLight() const {
    return relativeLuminanceOf(railBackgroundColor()) > 0.45;
}

QColor ThemeManager::railForegroundColor() const {
    return railIsLight() ? QColor(QStringLiteral("#1F2937")) : QColor(QStringLiteral("#FFFFFF"));
}

QColor ThemeManager::railSurfaceTint() const {
    QColor c = railForegroundColor();
    c.setAlphaF(0.16f);
    return c;
}

QColor ThemeManager::railSurfaceActiveTint() const {
    QColor c = railForegroundColor();
    c.setAlphaF(0.28f);
    return c;
}

QColor ThemeManager::chatBackgroundColor() const {
    return m3().surface;
}

QColor ThemeManager::backgroundColor() const {
    return m3().surface;
}

QColor ThemeManager::surfaceColor() const {
    return m3().surface;
}

QColor ThemeManager::cardBackgroundColor() const {
    return m3().surfaceContainerLow;
}

QColor ThemeManager::textColor() const {
    return m3().onSurface;
}

QColor ThemeManager::secondaryTextColor() const {
    return m3().onSurfaceVariant;
}

QColor ThemeManager::borderColor() const {
    return m3().outlineVariant;
}

QColor ThemeManager::chatBubbleMine() const {
    return m3().primaryContainer;
}

QColor ThemeManager::chatBubbleTheir() const {
    return m3().surfaceContainerHigh;
}

QColor ThemeManager::hoverColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->hover);
    return Material::withAlpha(m3().onSurface, m_isDarkMode ? 0.08 : 0.06);
}

QColor ThemeManager::selectedColor() const {
    return m3().secondaryContainer;
}

QColor ThemeManager::pinnedColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->pinned);
    return Material::withAlpha(m3().onSurface, 0.04);
}

QColor ThemeManager::inputFillColor() const {
    return m3().surfaceContainerHigh;
}

QColor ThemeManager::inputFillHoverColor() const {
    return m3().surfaceContainerHighest;
}

QColor ThemeManager::controlFillColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->controlFill);
    if (m_themeMode == ZaloDark || (m_themeMode != ZaloLight && m_isDarkMode)) return inputFillColor();
    return surfaceColor();
}

QColor ThemeManager::controlFillHoverColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->controlFillHover);
    if (m_themeMode == ZaloDark || (m_themeMode != ZaloLight && m_isDarkMode)) return inputFillHoverColor();
    if (m_themeMode == ZaloLight) return QColor("#F3F4F6");
    return Material::blend(surfaceColor(), m3().onSurface, 0.06);
}

QColor ThemeManager::controlBorderColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->controlBorder);
    if (m_themeMode == ZaloDark || (m_themeMode != ZaloLight && m_isDarkMode)) return borderColor();
    return QColor(0, 0, 0, 46);
}

QColor ThemeManager::mediaPlaceholderColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->mediaPlaceholder);
    if (m_themeMode == ZaloLight) return QColor("#DCDFE4");
    if (m_themeMode == ZaloDark || m_isDarkMode) return cardBackgroundColor();
    return Material::blend(chatBackgroundColor(), m3().onSurface, 0.10);
}

QColor ThemeManager::dividerColor() const {
    return Material::withAlpha(m3().outlineVariant, 0.6);
}

QColor ThemeManager::placeholderColor() const {
    return Material::withAlpha(m3().onSurfaceVariant, 0.70);
}

QColor ThemeManager::iconColor() const {
    return m3().onSurfaceVariant;
}

QColor ThemeManager::linkColor() const {
    return m_themeMode == LotusPond ? m3().tertiary : m3().primary;
}

QColor ThemeManager::badgeColor() const {
    return m3().error;
}

QColor ThemeManager::successColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->success);
    return m_isDarkMode ? QColor("#7ADB9B") : QColor("#1E7B43");
}

QColor ThemeManager::errorBackgroundColor() const {
    return m3().errorContainer;
}

QColor ThemeManager::warningBackgroundColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->warningBackground);
    return m_isDarkMode ? QColor("#3A2F0A") : QColor("#FFF7E0");
}

QColor ThemeManager::infoBackgroundColor() const {
    return m3().secondaryContainer;
}

QColor ThemeManager::railHoverColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->railHover);
    return Material::withAlpha(m3().onSurface, 0.10);
}

QColor ThemeManager::railSelectedColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->railSelected);
    return Material::withAlpha(m3().primary, 0.20);
}

QColor ThemeManager::timestampColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->timestamp);
    return Material::withAlpha(m3().onSurfaceVariant, 0.75);
}

QColor ThemeManager::reactionBackgroundColor() const {
    return m3().surfaceContainerHigh;
}

QColor ThemeManager::uiAccentColor() const {
    return m_themeMode == LotusPond ? m3().tertiary : m3().primary;
}

QColor ThemeManager::activenessColor() const {
    return m_themeMode == LotusPond ? m3().tertiary : m3().primary;
}

QColor ThemeManager::uiLinkColor() const {
    return m_themeMode == LotusPond ? m3().tertiary : m3().primary;
}

QColor ThemeManager::reactionSurfaceColor() const {
    return m3().surfaceContainerHigh;
}

QColor ThemeManager::inactiveSubtleColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->inactiveSubtle);
    return Material::withAlpha(m3().onSurface, 0.38);
}

QColor ThemeManager::inactiveDisabledColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->inactiveDisabled);
    return Material::withAlpha(m3().onSurface, 0.20);
}

QColor ThemeManager::activeDisabledColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->activeDisabled);
    return Material::withAlpha(m_themeMode == LotusPond ? m3().tertiary : m3().primary, 0.55);
}

QColor ThemeManager::dropOverlayColor() const {
    if (const ZaloPalette* p = variantPalette()) return QColor::fromRgba(p->dropOverlay);
    return Material::withAlpha(m3().primaryContainer, 0.85);
}

namespace {

QString stripCssComments(const QString& input) {
    QString out;
    out.reserve(input.size());
    int i = 0;
    const int n = input.size();
    while (i < n) {
        if (i + 1 < n && input[i] == QLatin1Char('/') && input[i + 1] == QLatin1Char('*')) {
            const int end = input.indexOf(QLatin1String("*/"), i + 2);
            if (end < 0) break;
            i = end + 2;
            continue;
        }
        out.append(input[i]);
        ++i;
    }
    return out;
}

int parseCssColorChannel(const QString& token) {
    const QString t = token.trimmed();
    if (t.endsWith(QLatin1Char('%'))) {
        bool ok = false;
        const double pct = t.left(t.size() - 1).trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(pct)) return -1;
        return std::clamp(int(std::lround(pct * 2.55)), 0, 255);
    }
    bool ok = false;
    const double val = t.toDouble(&ok);
    if (!ok || !std::isfinite(val)) return -1;
    return std::clamp(int(std::lround(val)), 0, 255);
}

int parseCssAlpha(const QString& token) {
    const QString t = token.trimmed();
    if (t.endsWith(QLatin1Char('%'))) {
        bool ok = false;
        const double pct = t.left(t.size() - 1).trimmed().toDouble(&ok);
        if (!ok || !std::isfinite(pct)) return -1;
        return std::clamp(int(std::lround(pct * 2.55)), 0, 255);
    }
    bool ok = false;
    const double val = t.toDouble(&ok);
    if (!ok || !std::isfinite(val)) return -1;
    return std::clamp(int(std::lround(val * 255.0)), 0, 255);
}

QColor parseCssColorValue(const QString& rawValue) {
    const QString v = rawValue.trimmed();
    if (v.isEmpty()) return {};
    if (v.startsWith(QLatin1Char('#'))) {
        const QString hex = v.mid(1);
        auto parseHexByte = [](const QString& s, int pos, bool* ok) -> int {
            return s.mid(pos, 2).toInt(ok, 16);
        };
        auto parseHexNibble = [](const QChar ch, bool* ok) -> int {
            const int n = QString(ch).toInt(ok, 16);
            return n * 17;
        };
        if (hex.size() == 3 || hex.size() == 4) {
            bool okR = false, okG = false, okB = false, okA = true;
            const int r = parseHexNibble(hex[0], &okR);
            const int g = parseHexNibble(hex[1], &okG);
            const int b = parseHexNibble(hex[2], &okB);
            const int a = hex.size() == 4 ? parseHexNibble(hex[3], &okA) : 255;
            if (okR && okG && okB && okA) return QColor(r, g, b, a);
            return {};
        }
        if (hex.size() == 6 || hex.size() == 8) {
            bool okR = false, okG = false, okB = false, okA = true;
            const int r = parseHexByte(hex, 0, &okR);
            const int g = parseHexByte(hex, 2, &okG);
            const int b = parseHexByte(hex, 4, &okB);
            const int a = hex.size() == 8 ? parseHexByte(hex, 6, &okA) : 255;
            if (okR && okG && okB && okA) return QColor(r, g, b, a);
            return {};
        }
        return {};
    }

    const QString lower = v.toLower();
    const bool isRgba = lower.startsWith(QLatin1String("rgba("));
    const bool isRgb = lower.startsWith(QLatin1String("rgb("));
    if ((isRgb || isRgba) && v.endsWith(QLatin1Char(')'))) {
        const int open = v.indexOf(QLatin1Char('('));
        const QString inner = v.mid(open + 1, v.size() - open - 2).trimmed();
        QStringList parts;
        QString alphaStr;
        if (inner.contains(QLatin1Char(','))) {
            parts = inner.split(QLatin1Char(','), Qt::SkipEmptyParts);
            if (parts.size() == 4) alphaStr = parts.takeLast();
        } else {
            const int slash = inner.indexOf(QLatin1Char('/'));
            const QString rgbPart = slash >= 0 ? inner.left(slash) : inner;
            if (slash >= 0) alphaStr = inner.mid(slash + 1);
            parts = rgbPart.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        }
        if (parts.size() != 3) return {};
        const int r = parseCssColorChannel(parts[0]);
        const int g = parseCssColorChannel(parts[1]);
        const int b = parseCssColorChannel(parts[2]);
        const int a = alphaStr.isEmpty() ? 255 : parseCssAlpha(alphaStr);
        if (r < 0 || g < 0 || b < 0 || a < 0) return {};
        return QColor(r, g, b, a);
    }
    return {};
}

QColor resolveCssDefineColor(const QHash<QString, QString>& defs, const QString& key) {
    QString val = defs.value(key);
    for (int hop = 0; hop < 4 && val.startsWith(QLatin1Char('@')); ++hop) {
        val = defs.value(val.mid(1).trimmed().toLower());
    }
    return parseCssColorValue(val);
}

QColor firstValidCssColor(const QHash<QString, QString>& defs, std::initializer_list<const char*> keys) {
    for (const char* k : keys) {
        const QColor c = resolveCssDefineColor(defs, QString::fromLatin1(k));
        if (c.isValid()) return c;
    }
    return {};
}

QString stripMatchingQuotes(QString val) {
    val = val.trimmed();
    if (val.size() >= 2) {
        const QChar first = val.front();
        const QChar last = val.back();
        if ((first == QLatin1Char('"') && last == QLatin1Char('"'))
            || (first == QLatin1Char('\'') && last == QLatin1Char('\''))) {
            return val.mid(1, val.size() - 2).trimmed();
        }
    }
    return val;
}

QColor compositeOver(QColor fg, const QColor& bg) {
    const double a = fg.alphaF();
    const double r = fg.redF() * a + bg.redF() * (1.0 - a);
    const double g = fg.greenF() * a + bg.greenF() * (1.0 - a);
    const double b = fg.blueF() * a + bg.blueF() * (1.0 - a);
    return QColor::fromRgbF(r, g, b);
}

double oklabLightnessOf(const QColor& c) {
    auto lin = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    const double r = lin(c.redF());
    const double g = lin(c.greenF());
    const double b = lin(c.blueF());
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
}

QByteArray readBoundedFile(const QString& path, qint64 maxBytes) {
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return file.read(maxBytes);
}

QString gtkSettingsIniValue(const QByteArray& content, const QString& targetKey) {
    const QStringList lines = QString::fromUtf8(content).split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';'))
            || line.startsWith(QLatin1Char('['))) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        if (line.left(eq).trimmed() == targetKey) return stripMatchingQuotes(line.mid(eq + 1));
    }
    return {};
}

QStringList gtkConfigDirs() {
    return {
        QDir::homePath() + QStringLiteral("/.config/gtk-4.0"),
        QDir::homePath() + QStringLiteral("/.config/gtk-3.0")
    };
}

bool isKdeSession() {
    static const bool kde = []() {
        const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();
        return desktop.contains(QLatin1String("kde")) || desktop.contains(QLatin1String("plasma"))
               || !qEnvironmentVariableIsEmpty("KDE_FULL_SESSION");
    }();
    return kde;
}

QString readGtkIniValue(const QString& key) {
    for (const QString& dir : gtkConfigDirs()) {
        const QByteArray raw = readBoundedFile(dir + QStringLiteral("/settings.ini"), 64 * 1024);
        if (raw.isEmpty()) continue;
        const QString val = gtkSettingsIniValue(raw, key);
        if (!val.isEmpty()) return val;
    }
    return {};
}

}

void ThemeManager::initSystemThemeDetection() {
    detectGnomeOrPortalTheme();
    detectGtkTheme();
    detectKdeTheme();
    detectSystemAccentColor();

    QDBusConnection::sessionBus().connect(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "SettingChanged",
        this,
        SLOT(onPortalSettingChanged(QString, QString, QDBusVariant))
    );

    watchKdeGlobals();
    if (m_isGtkEnv && !isKdeSession()) watchGtkConfigs();
}

namespace {

QString kdeGlobalsPath() {
    return QDir::homePath() + QStringLiteral("/.config/kdeglobals");
}

QString kdeValue(const QByteArray& content, const QString& group, const QString& key) {
    QString current;
    const QStringList lines = QString::fromUtf8(content).split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            current = line.mid(1, line.size() - 2);
            continue;
        }
        if (current != group) continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        if (line.left(eq).trimmed() == key) return line.mid(eq + 1).trimmed();
    }
    return QString();
}

QColor kdeRgb(const QString& value) {
    const QStringList parts = value.split(QLatin1Char(','));
    if (parts.size() < 3) return QColor();
    bool okR = false, okG = false, okB = false;
    const int r = parts[0].trimmed().toInt(&okR);
    const int g = parts[1].trimmed().toInt(&okG);
    const int b = parts[2].trimmed().toInt(&okB);
    if (!okR || !okG || !okB) return QColor();
    return QColor(r, g, b);
}

}

bool ThemeManager::kdeDarkFromGlobals(const QByteArray& content, bool* known) {
    if (known) *known = false;
    const QColor bg = kdeRgb(kdeValue(content, QStringLiteral("Colors:Window"), QStringLiteral("BackgroundNormal")));
    if (bg.isValid()) {
        if (known) *known = true;
        return 0.299 * bg.red() + 0.587 * bg.green() + 0.114 * bg.blue() < 128.0;
    }
    QString scheme = kdeValue(content, QStringLiteral("General"), QStringLiteral("ColorScheme"));
    if (scheme.isEmpty()) scheme = kdeValue(content, QStringLiteral("KDE"), QStringLiteral("LookAndFeelPackage"));
    if (scheme.isEmpty()) return false;
    if (known) *known = true;
    return scheme.contains(QLatin1String("dark"), Qt::CaseInsensitive);
}

QColor ThemeManager::kdeAccentFromGlobals(const QByteArray& content) {
    const QColor accent = kdeRgb(kdeValue(content, QStringLiteral("General"), QStringLiteral("AccentColor")));
    if (accent.isValid()) return accent;
    return kdeRgb(kdeValue(content, QStringLiteral("Colors:Selection"), QStringLiteral("BackgroundNormal")));
}

void ThemeManager::watchKdeGlobals() {
    const QString path = kdeGlobalsPath();
    const QString dir = QFileInfo(path).absolutePath();
    if (!QFile::exists(path) && !QDir(dir).exists()) return;
    if (!m_kdeWatcher) {
        m_kdeWatcher = new QFileSystemWatcher(this);
        m_kdeDebounce.setSingleShot(true);
        m_kdeDebounce.setInterval(150);
        connect(&m_kdeDebounce, &QTimer::timeout, this, [this]() {
            const QString file = kdeGlobalsPath();
            if (QFile::exists(file) && !m_kdeWatcher->files().contains(file)) m_kdeWatcher->addPath(file);
            detectKdeTheme();
            detectSystemAccentColor();
            detectSystemFont();
        });
        connect(m_kdeWatcher, &QFileSystemWatcher::fileChanged, &m_kdeDebounce, qOverload<>(&QTimer::start));
        connect(m_kdeWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
            const QString file = kdeGlobalsPath();
            if (QFile::exists(file) && !m_kdeWatcher->files().contains(file)) m_kdeDebounce.start();
        });
    }
    if (QFile::exists(path)) m_kdeWatcher->addPath(path);
    if (QDir(dir).exists()) m_kdeWatcher->addPath(dir);
}

void ThemeManager::applySystemAccentColor(const QColor& detectedAccent) {
    QColor next = detectedAccent;
    bool fromGtkCss = false;
    if (!next.isValid() && (m_isGtkEnv || m_gtkCssRoles.valid) && !isKdeSession() && m_gtkCssAccent.isValid()) {
        next = m_gtkCssAccent;
        fromGtkCss = true;
    }
    if (!next.isValid()) {
        QFile kdeGlobals(kdeGlobalsPath());
        if (kdeGlobals.open(QIODevice::ReadOnly)) next = kdeAccentFromGlobals(kdeGlobals.readAll());
    }
    if (!next.isValid()) {
        QColor highlight = m_systemPalette.color(QPalette::Highlight);
        if (highlight.isValid() && highlight != Qt::black && highlight != Qt::white) {
            next = highlight;
        }
    }
    if (next.isValid()) {
        m_accentFromGtkCss = fromGtkCss;
        if (next != m_systemAccentColor) {
            m_systemAccentColor = next;
            m_m3CacheValid = false;
            refreshSystemPreview();
            emit systemAccentColorChanged(m_systemAccentColor);
            if ((m_themeMode == 2 || m_themeMode == MaterialYou)) {
                emit themeColorsChanged();
            }
        }
    } else if (m_accentFromGtkCss) {
        m_accentFromGtkCss = false;
        if (m_systemAccentColor.isValid()) {
            m_systemAccentColor = QColor();
            m_m3CacheValid = false;
            refreshSystemPreview();
            emit systemAccentColorChanged(m_systemAccentColor);
            if ((m_themeMode == 2 || m_themeMode == MaterialYou)) {
                emit themeColorsChanged();
            }
        }
    }
}

namespace {

QVariant unwrapDbusVariant(QVariant v) {
    for (int i = 0; i < 4 && v.canConvert<QDBusVariant>(); ++i) {
        v = v.value<QDBusVariant>().variant();
    }
    return v;
}

}

bool ThemeManager::gtkDarkFromSettingsIni(const QByteArray& content, bool* known) {
    if (known) *known = false;
    bool hasSetting = false;
    bool preferDark = false;
    bool hasPreferDark = false;
    bool themeDark = false;
    const QStringList lines = QString::fromUtf8(content).split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';'))
            || line.startsWith(QLatin1Char('['))) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString val = stripMatchingQuotes(line.mid(eq + 1)).toLower();
        if (key == QLatin1String("gtk-application-prefer-dark-theme")) {
            hasSetting = true;
            hasPreferDark = true;
            preferDark = (val == QLatin1String("1") || val == QLatin1String("true") || val == QLatin1String("yes"));
        } else if (key == QLatin1String("gtk-theme-name")) {
            hasSetting = true;
            themeDark = val.contains(QLatin1String("dark"));
        }
    }
    if (!hasSetting) return false;
    if (known) *known = true;
    return (hasPreferDark && preferDark) || themeDark;
}

bool ThemeManager::portalColorSchemeFromVariant(const QVariant& raw, bool* known) {
    if (known) *known = false;
    const QVariant v = unwrapDbusVariant(raw);
    if (v.typeId() == QMetaType::QString) {
        const QString s = v.toString().trimmed();
        if (s.isEmpty()) return false;
        if (s.contains(QLatin1String("dark"), Qt::CaseInsensitive)) {
            if (known) *known = true;
            return true;
        }
        if (s.compare(QLatin1String("default"), Qt::CaseInsensitive) == 0
            || s.contains(QLatin1String("light"), Qt::CaseInsensitive)) {
            if (known) *known = true;
            return false;
        }
        return false;
    }
    bool ok = false;
    const uint value = v.toUInt(&ok);
    if (!ok) return false;
    if (value == 1) {
        if (known) *known = true;
        return true;
    }
    if (value == 2) {
        if (known) *known = true;
        return false;
    }
    return false;
}

QColor ThemeManager::portalAccentFromVariant(const QVariant& raw) {
    auto colorFromRgb = [](double r, double g, double b) -> QColor {
        if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) return QColor();
        if (r < 0.0 || r > 1.0 || g < 0.0 || g > 1.0 || b < 0.0 || b > 1.0) return QColor();
        return QColor::fromRgbF(r, g, b);
    };
    const QVariant v = unwrapDbusVariant(raw);
    if (v.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        if (arg.currentType() != QDBusArgument::StructureType) return QColor();
        double r = -1.0, g = -1.0, b = -1.0;
        arg.beginStructure();
        arg >> r >> g >> b;
        arg.endStructure();
        return colorFromRgb(r, g, b);
    }
    if (v.typeId() == QMetaType::QVariantList) {
        const QVariantList list = v.toList();
        if (list.size() < 3) return QColor();
        bool okR = false, okG = false, okB = false;
        const double r = list.at(0).toDouble(&okR);
        const double g = list.at(1).toDouble(&okG);
        const double b = list.at(2).toDouble(&okB);
        if (!okR || !okG || !okB) return QColor();
        return colorFromRgb(r, g, b);
    }
    return QColor();
}

void ThemeManager::detectSystemAccentColor() {
    if (!m_systemAccentColor.isValid()) {
        applySystemAccentColor(QColor());
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "Read"
    );
    msg << "org.freedesktop.appearance" << "accent-color";

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg, 3000);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    QPointer<ThemeManager> self(this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher]() {
        watcher->deleteLater();
        if (!self) return;
        QColor detectedAccent;
        QDBusPendingReply<QDBusVariant> reply = *watcher;
        if (reply.isValid()) {
            detectedAccent = portalAccentFromVariant(reply.value().variant());
        }
        if (detectedAccent.isValid()) {
            QSettings().setValue("appearance/cachedAccentColor", detectedAccent.name());
            self->applySystemAccentColor(detectedAccent);
        } else {
            self->applySystemAccentColor(QColor());
        }
    });
}

void ThemeManager::detectKdeTheme() {
    QFile file(kdeGlobalsPath());
    if (!file.open(QIODevice::ReadOnly)) return;
    const QByteArray raw = file.readAll();
    bool known = false;
    const bool dark = kdeDarkFromGlobals(raw, &known);
    const QColor winBg = kdeRgb(kdeValue(raw, QStringLiteral("Colors:Window"), QStringLiteral("BackgroundNormal")));
    const QColor winFg = kdeRgb(kdeValue(raw, QStringLiteral("Colors:Window"), QStringLiteral("ForegroundNormal")));
    const QColor viewBg = kdeRgb(kdeValue(raw, QStringLiteral("Colors:View"), QStringLiteral("BackgroundNormal")));
    const QColor viewAlt = kdeRgb(kdeValue(raw, QStringLiteral("Colors:View"), QStringLiteral("BackgroundAlternate")));
    const QColor viewMuted = kdeRgb(kdeValue(raw, QStringLiteral("Colors:View"), QStringLiteral("ForegroundInactive")));
    if (winBg.isValid()) m_systemPalette.setColor(QPalette::Window, winBg);
    if (winFg.isValid()) m_systemPalette.setColor(QPalette::WindowText, winFg);
    if (viewBg.isValid()) m_systemPalette.setColor(QPalette::Base, viewBg);
    if (viewAlt.isValid()) m_systemPalette.setColor(QPalette::AlternateBase, viewAlt);
    if (viewMuted.isValid()) m_systemPalette.setColor(QPalette::PlaceholderText, viewMuted);
    if (winBg.isValid() || winFg.isValid() || viewBg.isValid() || viewAlt.isValid() || viewMuted.isValid()) {
        m_hasExplicitSystemPalette = true;
    }
    if (known) {
        m_systemIsDark = dark;
        QSettings().setValue("appearance/cachedSystemDark", m_systemIsDark);
        if ((m_themeMode == 2 || m_themeMode == MaterialYou)) setDarkMode(m_systemIsDark);
    }
    if ((m_themeMode == 2 || m_themeMode == MaterialYou)) {
        syncApplicationPalette();
        emit themeColorsChanged();
    }
    refreshSystemPreview();
}

void ThemeManager::applyPortalDarkMode(bool dark) {
    m_systemIsDark = dark;
    QSettings().setValue("appearance/cachedSystemDark", m_systemIsDark);
    if ((m_themeMode == 2 || m_themeMode == MaterialYou)) setDarkMode(m_systemIsDark);
    refreshSystemPreview();
}

bool ThemeManager::fallbackLocalDarkMode() {
    const QString gtkTheme = qEnvironmentVariable("GTK_THEME");
    if (!gtkTheme.isEmpty()) {
        applyPortalDarkMode(gtkTheme.contains("dark", Qt::CaseInsensitive));
        return true;
    }
    const QStringList gtkFiles{
        QDir::homePath() + QStringLiteral("/.config/gtk-4.0/settings.ini"),
        QDir::homePath() + QStringLiteral("/.config/gtk-3.0/settings.ini")
    };
    for (const QString& path : gtkFiles) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) continue;
        bool known = false;
        const bool dark = gtkDarkFromSettingsIni(file.readAll(), &known);
        if (known) {
            applyPortalDarkMode(dark);
            return true;
        }
    }
    QFile kdeFile(kdeGlobalsPath());
    if (kdeFile.open(QIODevice::ReadOnly)) {
        bool known = false;
        const bool dark = kdeDarkFromGlobals(kdeFile.readAll(), &known);
        if (known) {
            applyPortalDarkMode(dark);
            return true;
        }
    }
    return false;
}

void ThemeManager::detectGnomeOrPortalTheme() {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "Read"
    );
    msg << "org.freedesktop.appearance" << "color-scheme";

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg, 3000);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    QPointer<ThemeManager> self(this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher]() {
        watcher->deleteLater();
        if (!self) return;
        QDBusPendingReply<QDBusVariant> reply = *watcher;
        const bool portalReplied = reply.isValid();
        if (portalReplied) {
            bool known = false;
            const bool dark = portalColorSchemeFromVariant(reply.value().variant(), &known);
            if (known) {
                self->applyPortalDarkMode(dark);
                return;
            }
        }

        QDBusMessage gnomePortalMsg = QDBusMessage::createMethodCall(
            "org.freedesktop.portal.Desktop",
            "/org/freedesktop/portal/desktop",
            "org.freedesktop.portal.Settings",
            "Read"
        );
        gnomePortalMsg << "org.gnome.desktop.interface" << "color-scheme";

        QDBusPendingCall gnomePending = QDBusConnection::sessionBus().asyncCall(gnomePortalMsg, 3000);
        auto* gnomeWatcher = new QDBusPendingCallWatcher(gnomePending, self);
        connect(gnomeWatcher, &QDBusPendingCallWatcher::finished, self, [self, gnomeWatcher, portalReplied]() {
            gnomeWatcher->deleteLater();
            if (!self) return;
            QDBusPendingReply<QDBusVariant> gnomeReply = *gnomeWatcher;
            if (gnomeReply.isValid()) {
                bool known = false;
                const bool dark = portalColorSchemeFromVariant(gnomeReply.value().variant(), &known);
                if (known) {
                    self->applyPortalDarkMode(dark);
                    return;
                }
            }
            if (!self->fallbackLocalDarkMode() && portalReplied) {
                self->applyPortalDarkMode(false);
            }
        });
    });
}

QString ThemeManager::familyFromFontSpec(const QString& spec) {
    QString s = spec.trimmed();
    if (s.contains(',')) s = s.section(',', 0, 0).trimmed();
    QStringList words = s.split(' ', Qt::SkipEmptyParts);
    if (!words.isEmpty()) {
        QString sizeToken = words.last();
        if (sizeToken.endsWith(QLatin1String("pt"), Qt::CaseInsensitive)
            || sizeToken.endsWith(QLatin1String("px"), Qt::CaseInsensitive)) {
            sizeToken.chop(2);
        }
        bool sizeOk = false;
        sizeToken.toDouble(&sizeOk);
        if (sizeOk) words.removeLast();
    }
    static const QStringList kStyleWords{
        "thin", "hairline", "extralight", "ultralight", "light", "semilight", "book", "regular", "normal", "medium",
        "semibold", "demibold", "bold", "extrabold", "ultrabold", "heavy", "black", "italic", "oblique",
        "condensed", "semicondensed", "extracondensed", "expanded"};
    while (words.size() > 1 && kStyleWords.contains(words.last().toLower())) words.removeLast();
    return words.join(' ');
}

ThemeManager::GtkCssColors ThemeManager::gtkColorsFromCss(const QByteArray& content) {
    GtkCssColors out;
    if (content.isEmpty()) return out;
    const QString clean = stripCssComments(QString::fromUtf8(content));
    QHash<QString, QString> defs;
    static const QRegularExpression kDefineRe(
        QStringLiteral("@define-color\\s+([A-Za-z0-9_-]+)\\s+([^;]+);"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator it = kDefineRe.globalMatch(clean);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        defs.insert(m.captured(1).trimmed().toLower(), m.captured(2).trimmed());
    }
    if (defs.isEmpty()) return out;

    auto sanitizeSurface = [](QColor c) -> QColor {
        if (!c.isValid() || c.alpha() < 128) return {};
        c.setAlpha(255);
        return c;
    };

    out.windowBg = sanitizeSurface(firstValidCssColor(defs, {"window_bg_color", "theme_bg_color"}));
    out.viewBg = sanitizeSurface(firstValidCssColor(defs, {"view_bg_color", "theme_base_color"}));
    out.headerbarBg = sanitizeSurface(firstValidCssColor(defs, {"headerbar_bg_color"}));

    const QColor backdrop = out.windowBg.isValid() ? out.windowBg : out.headerbarBg;
    out.windowFg = firstValidCssColor(defs, {"window_fg_color", "theme_fg_color"});
    if (out.windowFg.isValid()) {
        if (out.windowFg.alpha() < 255) {
            if (backdrop.isValid()) out.windowFg = compositeOver(out.windowFg, backdrop);
            else if (out.windowFg.alpha() < 128) out.windowFg = QColor();
            else out.windowFg.setAlpha(255);
        }
    }

    out.cardBg = firstValidCssColor(defs, {"card_bg_color"});
    if (out.cardBg.isValid() && out.cardBg.alpha() < 255) {
        if (out.cardBg.alpha() >= 16 && backdrop.isValid()) {
            out.cardBg = compositeOver(out.cardBg, backdrop);
        } else if (out.cardBg.alpha() >= 128) {
            out.cardBg.setAlpha(255);
        } else {
            out.cardBg = QColor();
        }
    }

    out.accentBg = sanitizeSurface(firstValidCssColor(defs, {"accent_bg_color", "accent_color", "theme_selected_bg_color"}));
    if (out.accentBg.isValid()) {
        const double l = oklabLightnessOf(out.accentBg);
        if (l < 0.15 || l > 0.92) out.accentBg = QColor();
    }
    return out;
}

QString ThemeManager::gtkFontFromSettingsIni(const QByteArray& content) {
    return gtkSettingsIniValue(content, QStringLiteral("gtk-font-name"));
}

void ThemeManager::applyGtkCssColors(const GtkCssColors& colors) {
    m_gtkCssRoles = {};
    m_gtkCssAccent = colors.accentBg;

    const QColor win = colors.windowBg.isValid() ? colors.windowBg : colors.headerbarBg;
    if (win.isValid()) {
        m_gtkCssRoles.window = win;
        m_gtkCssRoles.windowText = colors.windowFg;
        m_gtkCssRoles.base = colors.viewBg.isValid() ? colors.viewBg : win;
        m_gtkCssRoles.alternateBase = colors.cardBg.isValid()
                                          ? colors.cardBg
                                          : (colors.headerbarBg.isValid() && colors.headerbarBg != win
                                                 ? colors.headerbarBg
                                                 : QColor());
        m_gtkCssRoles.dark = 0.299 * win.red() + 0.587 * win.green() + 0.114 * win.blue() < 128.0;
        m_gtkCssRoles.valid = true;
    }

    if (!colors.accentBg.isValid() && m_accentFromGtkCss) {
        m_accentFromGtkCss = false;
        if (m_systemAccentColor.isValid()) {
            m_systemAccentColor = QColor();
            m_m3CacheValid = false;
            refreshSystemPreview();
            emit systemAccentColorChanged(m_systemAccentColor);
        }
    }

    if (m_themeMode == 2) {
        syncApplicationPalette();
        emit themeColorsChanged();
    }
}

void ThemeManager::detectGtkTheme() {
    if (!m_isGtkEnv || isKdeSession()) return;
    GtkCssColors merged;
    for (const QString& dir : gtkConfigDirs()) {
        const QByteArray raw = readBoundedFile(dir + QStringLiteral("/gtk.css"), 256 * 1024);
        if (raw.isEmpty()) continue;
        const GtkCssColors parsed = gtkColorsFromCss(raw);
        if (!merged.windowBg.isValid() && parsed.windowBg.isValid()) merged.windowBg = parsed.windowBg;
        if (!merged.windowFg.isValid() && parsed.windowFg.isValid()) merged.windowFg = parsed.windowFg;
        if (!merged.viewBg.isValid() && parsed.viewBg.isValid()) merged.viewBg = parsed.viewBg;
        if (!merged.cardBg.isValid() && parsed.cardBg.isValid()) merged.cardBg = parsed.cardBg;
        if (!merged.headerbarBg.isValid() && parsed.headerbarBg.isValid()) merged.headerbarBg = parsed.headerbarBg;
        if (!merged.accentBg.isValid() && parsed.accentBg.isValid()) merged.accentBg = parsed.accentBg;
    }
    applyGtkCssColors(merged);
}

void ThemeManager::watchGtkConfigs() {
    const QStringList dirs = gtkConfigDirs();
    QStringList watchPaths;
    for (const QString& dir : dirs) {
        if (QDir(dir).exists()) watchPaths << dir;
        for (const QString& name : {QStringLiteral("/settings.ini"), QStringLiteral("/gtk.css")}) {
            const QString filePath = dir + name;
            if (QFile::exists(filePath)) watchPaths << filePath;
        }
    }
    if (watchPaths.isEmpty()) return;
    if (!m_gtkWatcher) {
        m_gtkWatcher = new QFileSystemWatcher(this);
        m_gtkDebounce.setSingleShot(true);
        m_gtkDebounce.setInterval(150);
        connect(&m_gtkDebounce, &QTimer::timeout, this, [this]() {
            for (const QString& dir : gtkConfigDirs()) {
                for (const QString& name : {QStringLiteral("/settings.ini"), QStringLiteral("/gtk.css")}) {
                    const QString filePath = dir + name;
                    if (QFile::exists(filePath) && !m_gtkWatcher->files().contains(filePath)) {
                        m_gtkWatcher->addPath(filePath);
                    }
                }
            }
            detectGtkTheme();
            detectGnomeOrPortalTheme();
            detectSystemAccentColor();
            detectSystemFont();
        });
        connect(m_gtkWatcher, &QFileSystemWatcher::fileChanged, &m_gtkDebounce, qOverload<>(&QTimer::start));
        connect(m_gtkWatcher, &QFileSystemWatcher::directoryChanged, &m_gtkDebounce, qOverload<>(&QTimer::start));
    }
    m_gtkWatcher->addPaths(watchPaths);
}

namespace {

QString readKdeFontSpec() {
    QFile kdeGlobals(kdeGlobalsPath());
    if (!kdeGlobals.open(QIODevice::ReadOnly)) return QString();
    return kdeValue(kdeGlobals.readAll(), QStringLiteral("General"), QStringLiteral("font"));
}

QString userFontChoice() {
    return QSettings().value("appearance/fontFamily").toString();
}

QString pickUiFont(const QStringList& specs) {
    const QString chosen = ThemeManager::chooseUiFont(specs, &ThemeManager::isUsableUiFamily,
                                                      ThemeManager::fallbackUiFamily());
    const QString installed = ThemeManager::installedFamilyName(chosen);
    return installed.isEmpty() ? chosen : installed;
}

}

#ifdef SEN_TESTING
QString ThemeManager::resolveFontSpecForTesting(const QString& spec) {
    return pickUiFont({spec});
}

void ThemeManager::setGtkCssForTesting(const QByteArray& css) {
    applyGtkCssColors(gtkColorsFromCss(css));
    applySystemAccentColor(QColor());
}
#endif

void ThemeManager::applyDetectedFont(const QString& family) {
    if (family.isEmpty()) return;
    QSettings settings;
    if (isUsableUiFamily(family)) settings.setValue("appearance/cachedDesktopFont", family);
    else settings.remove("appearance/cachedDesktopFont");
    setSystemFontFamily(family);
}

void ThemeManager::detectSystemFont() {
    const QString user = userFontChoice();
    const QString kdeSpec = readKdeFontSpec();
    if (isKdeSession()) {
        applyDetectedFont(pickUiFont({user, kdeSpec}));
        return;
    }
    const QString gtkSpec = readGtkIniValue(QStringLiteral("gtk-font-name"));
    if (m_systemFontFamily.isEmpty() || !isUsableUiFamily(m_systemFontFamily)) {
        applyDetectedFont(pickUiFont({user, gtkSpec, kdeSpec}));
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings",
        "Read"
    );
    msg << "org.gnome.desktop.interface" << "font-name";

    QDBusPendingCall pending = QDBusConnection::sessionBus().asyncCall(msg, 3000);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    QPointer<ThemeManager> self(this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [self, watcher, user, gtkSpec, kdeSpec]() {
        watcher->deleteLater();
        if (!self) return;
        QString portalSpec;
        QDBusPendingReply<QDBusVariant> reply = *watcher;
        if (reply.isValid()) portalSpec = unwrapDbusVariant(reply.value().variant()).toString();
        self->applyDetectedFont(pickUiFont({user, portalSpec, gtkSpec, kdeSpec}));
    });
}

void ThemeManager::onPortalSettingChanged(const QString& ns, const QString& key) {
    onPortalSettingChanged(ns, key, QDBusVariant());
}

void ThemeManager::onPortalSettingChanged(const QString& ns, const QString& key, const QDBusVariant& value) {
    const QVariant raw = value.variant();
    if (key == QLatin1String("color-scheme")) {
        if (raw.isValid()) {
            bool known = false;
            const bool dark = portalColorSchemeFromVariant(raw, &known);
            if (known) {
                applyPortalDarkMode(dark);
                return;
            }
        }
        detectGnomeOrPortalTheme();
    } else if (key == QLatin1String("accent-color")) {
        if (raw.isValid()) {
            const QColor detectedAccent = portalAccentFromVariant(raw);
            if (detectedAccent.isValid()) {
                QSettings().setValue("appearance/cachedAccentColor", detectedAccent.name());
                applySystemAccentColor(detectedAccent);
                return;
            }
        }
        detectSystemAccentColor();
    } else if (key == QLatin1String("font-name")) {
        if (raw.isValid() && !isKdeSession()) {
            applyDetectedFont(pickUiFont({userFontChoice(), unwrapDbusVariant(raw).toString(),
                                          readGtkIniValue(QStringLiteral("gtk-font-name"))}));
            return;
        }
        detectSystemFont();
    } else if (key == QLatin1String("reduced-motion")) {
        if (raw.isValid()) setReduceMotion(raw.toUInt() != 0);
    } else if (ns == QLatin1String("org.freedesktop.appearance")) {
        detectGnomeOrPortalTheme();
        detectSystemAccentColor();
    } else if (ns == QLatin1String("org.gnome.desktop.interface")) {
        detectGnomeOrPortalTheme();
        detectSystemFont();
    }
}

}
