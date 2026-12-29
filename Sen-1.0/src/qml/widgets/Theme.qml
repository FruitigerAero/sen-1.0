pragma Singleton
import QtQuick
import Sen

// Paper-and-ink design tokens for Sen.
//
// Colours come from ThemeManager's role scheme (paper neutrals, Zalo blue as
// the single accent; Material You mode still generates from the system seed).
// Shape, type, elevation and motion share one quiet desktop language.
QtObject {
    id: root

    // ---------------------------------------------------------------- colour
    readonly property bool dark: ThemeManager.isDarkMode
    readonly property bool materialIcons: ThemeManager.materialIcons
    readonly property bool materialShapes: ThemeManager.materialShapes
    readonly property bool reduceMotion: ThemeManager.reduceMotion

    readonly property color primary: ThemeManager.m3Primary
    readonly property color primaryText: ThemeManager.m3OnPrimary
    readonly property color primaryContainer: ThemeManager.m3PrimaryContainer
    readonly property color primaryContainerText: ThemeManager.m3OnPrimaryContainer
    readonly property color secondary: ThemeManager.m3Secondary
    readonly property color secondaryText: ThemeManager.m3OnSecondary
    readonly property color secondaryContainer: ThemeManager.m3SecondaryContainer
    readonly property color secondaryContainerText: ThemeManager.m3OnSecondaryContainer
    readonly property color tertiary: ThemeManager.m3Tertiary
    readonly property color tertiaryText: ThemeManager.m3OnTertiary
    readonly property color tertiaryContainer: ThemeManager.m3TertiaryContainer
    readonly property color tertiaryContainerText: ThemeManager.m3OnTertiaryContainer
    readonly property color error: ThemeManager.m3Error
    readonly property color errorText: ThemeManager.m3OnError
    readonly property color errorContainer: ThemeManager.m3ErrorContainer
    readonly property color errorContainerText: ThemeManager.m3OnErrorContainer

    readonly property color surface: ThemeManager.m3Surface
    readonly property color surfaceText: ThemeManager.m3OnSurface
    readonly property color surfaceVariant: ThemeManager.m3SurfaceVariant
    readonly property color surfaceVariantText: ThemeManager.m3OnSurfaceVariant
    readonly property color outline: ThemeManager.m3Outline
    readonly property color outlineVariant: ThemeManager.m3OutlineVariant
    readonly property color surfaceDim: ThemeManager.m3SurfaceDim
    readonly property color surfaceBright: ThemeManager.m3SurfaceBright
    readonly property color surfaceLowest: ThemeManager.m3SurfaceContainerLowest
    readonly property color surfaceLow: ThemeManager.m3SurfaceContainerLow
    readonly property color surfaceContainer: ThemeManager.m3SurfaceContainer
    readonly property color surfaceHigh: ThemeManager.m3SurfaceContainerHigh
    readonly property color surfaceHighest: ThemeManager.m3SurfaceContainerHighest
    readonly property color inverseSurface: ThemeManager.m3InverseSurface
    readonly property color inverseSurfaceText: ThemeManager.m3InverseOnSurface
    readonly property color inversePrimary: ThemeManager.m3InversePrimary
    readonly property color scrim: ThemeManager.m3Scrim

    // Lotus Pond palette roles (exact colours live in ThemeManager::lotusScheme).
    readonly property bool lotusPond: ThemeManager.themeMode === 4
    readonly property color appBackground: surface
    readonly property color panel: surfaceLow
    readonly property color raised: surfaceHigh
    readonly property color pondBorder: outlineVariant
    readonly property color pond: primary
    readonly property color bloom: lotusPond ? tertiary : primary
    readonly property color focusRing: bloom

    // State layer opacities (M3).
    readonly property real stateHover: 0.08
    readonly property real stateFocus: 0.10
    readonly property real statePressed: 0.12
    readonly property real stateDragged: 0.16

    // ------------------------------------------------------- legacy aliases
    // Kept so the existing components keep working while they are migrated.
    readonly property color zaloBlue: primary
    readonly property color zaloBlueHover: ThemeManager.accentHoverColor
    readonly property color zaloBlueLight: primaryContainer
    readonly property color zaloBlueTonalText: primaryContainerText
    readonly property color onlineGreen: ThemeManager.successColor
    readonly property color badgeRed: error
    readonly property color goldStar: "#F5A623"

    readonly property color accent: lotusPond ? tertiary : primary
    readonly property color activeness: accent
    readonly property color inactiveSubtle: ThemeManager.inactiveSubtleColor
    readonly property color inactiveDisabled: ThemeManager.inactiveDisabledColor
    readonly property color activeDisabled: ThemeManager.activeDisabledColor
    readonly property color textOnColor: primaryText
    readonly property color linkColor: lotusPond ? tertiary : primary
    readonly property string linkStyle: "<style>a{color:" + ThemeManager.uiLinkColor + ";text-decoration:none}</style>"
    readonly property color mediaPlaceholder: ThemeManager.mediaPlaceholderColor
    readonly property color mediaHover: Qt.rgba(0, 0, 0, 0.2)
    readonly property color timestampPill: dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.5)
    readonly property color reactionBackground: surfaceHigh
    readonly property color dropOverlay: ThemeManager.dropOverlayColor
    readonly property color downloadedGreen: "#2B974F"
    readonly property color borderColor: outlineVariant

    // ------------------------------------------------------------ typography
    readonly property string fontFamily: ThemeManager.uiFontFamily
    readonly property string displayFamily: fontFamily
    // Sen applies its interface scale once at startup via QT_SCALE_FACTOR.
    readonly property real uiScale: 1.0

    function dp(px: int): int {
        return px <= 0 ? 0 : Math.max(1, Math.round(px * root.uiScale));
    }

    function emojiPx(px: int): int {
        return Math.max(12, Math.round(px * root.uiScale));
    }

    readonly property int fontMicro: 9
    readonly property int fontTiny: 10
    readonly property int fontCaption: 11
    readonly property int fontSmall: 12
    readonly property int fontBody: 13
    readonly property int fontBodyLarge: 14
    readonly property int fontSubtitle: 15
    readonly property int fontTitle: 16
    readonly property int fontTitleLarge: 18
    readonly property int fontHeadline: 20
    readonly property int fontEmojiPicker: 22
    readonly property int fontHero: 24
    readonly property int fontDisplay: 28
    readonly property int fontEmojiStrike: 36

    readonly property int typeDisplayLarge: 28
    readonly property int typeDisplayMedium: 28
    readonly property int typeDisplaySmall: 28
    readonly property int typeHeadlineLarge: 20
    readonly property int typeHeadlineMedium: 20
    readonly property int typeHeadlineSmall: 20
    readonly property int typeTitleLarge: 20
    readonly property int typeTitleMedium: 16
    readonly property int typeTitleSmall: 14
    readonly property int typeBodyLarge: 14
    readonly property int typeBodyMedium: 13
    readonly property int typeBodySmall: 12
    readonly property int typeLabelLarge: 13
    readonly property int typeLabelMedium: 12
    readonly property int typeLabelSmall: 11

    // ---------------------------------------------------------------- shape
    readonly property int shapeNone: 0
    readonly property int shapeExtraSmall: 4
    readonly property int shapeSmall: 8
    readonly property int shapeControl: 10
    readonly property int shapeMedium: 12
    readonly property int shapeLarge: 16
    readonly property int shapeExtraLarge: 20
    readonly property int shapeFull: 999

    // Legacy shape names.
    readonly property int radiusSmall: shapeSmall
    readonly property int radiusMedium: shapeMedium
    readonly property int radiusLarge: shapeLarge
    readonly property int radiusRound: shapeSmall

    // ------------------------------------------------------------ elevation
    // Tonal elevation: surfaces instead of drop shadows (M3).
    readonly property int elevation0: 0
    readonly property int elevation1: 1
    readonly property int elevation2: 3
    readonly property int elevation3: 6
    readonly property int elevation4: 8
    readonly property int elevation5: 12

    // --------------------------------------------------------------- layout
    readonly property int railWidth: 56
    readonly property int sidebarWidth: 300
    readonly property int titleBarHeight: 40

    readonly property int spacingTiny: 4
    readonly property int spacingSmall: 8
    readonly property int spacingMedium: 12
    readonly property int spacingLarge: 16
    readonly property int spacingExtraLarge: 24
    readonly property int spacingHuge: 32

    // --------------------------------------------------------------- motion
    // One quiet motion vocabulary: short fades, soft springs, small overshoot.
    readonly property int motionPress: 140
    readonly property int motionFast: 180
    readonly property int motionStandard: 240
    readonly property int motionSlow: 300

    readonly property int motionShort1: 50
    readonly property int motionShort2: 100
    readonly property int motionShort3: motionFast
    readonly property int motionShort4: motionFast
    readonly property int motionMedium1: motionStandard
    readonly property int motionMedium2: motionSlow
    readonly property int motionLong1: 450
    readonly property int motionLong2: 500

    readonly property int easingExpressive: Easing.OutCubic
    readonly property int easingStandard: Easing.OutCubic
    readonly property int easingSpring: Easing.OutBack
    readonly property real springOvershoot: 1.06

    function stateLayer(base: color, opacity: real): color {
        return Qt.rgba(base.r, base.g, base.b, opacity);
    }

    function elevatedSurface(level: int): color {
        switch (level) {
        case 1: return surfaceLow;
        case 2: return surfaceContainer;
        case 3: return surfaceHigh;
        case 4: return surfaceHighest;
        default: return surface;
        }
    }
}
