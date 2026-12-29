import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Item {
    id: root
    readonly property bool compactWindow: (Window.window ? Window.window.width : 1000) < 720
    readonly property bool shortWindow: (Window.window ? Window.window.height : 800) < 600
    anchors.fill: parent
    visible: ZaloClient.showSettingsModal
    z: 998

    readonly property var systemSounds: ZaloClient.cachedSystemSounds
    readonly property list<string> tabKeys: ["general", "language", "appearance", "notifications", "privacy", "security", "storage", "sync", "about"]
    property string currentTab: normalizeTab(ZaloClient.settingsInitialTab)

    readonly property bool compact: dialogCard.width < 560
    readonly property string quitShortcut: ZaloClient.shortcuts.primaryText("app.quit") || "Ctrl+Q"

    function normalizeTab(key: string): string {
        return tabKeys.indexOf(key) >= 0 ? key : "general";
    }

    function stepUiScale(delta: int): void {
        ThemeManager.setUiScale(ThemeManager.uiScale + delta * 5);
    }

    function applyUiScale(pct: int): void {
        ThemeManager.setUiScale(pct);
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (visible) {
            currentTab = normalizeTab(ZaloClient.settingsInitialTab);
            ZaloClient.loadSystemSoundsAsync();
        }
    }

    Connections {
        target: ZaloClient
        function onSettingsModalChanged() {
            if (ZaloClient.showSettingsModal)
                root.currentTab = root.normalizeTab(ZaloClient.settingsInitialTab);
        }
    }

    component SectionTitle: Text {
        Layout.fillWidth: true
        font.family: Theme.fontFamily
        font.weight: Font.Medium
        font.pixelSize: 14
        color: Theme.surfaceText
        wrapMode: Text.WordWrap
    }

    component SectionHint: Text {
        Layout.fillWidth: true
        font.family: Theme.fontFamily
        font.pixelSize: 12
        color: Theme.surfaceVariantText
        wrapMode: Text.WordWrap
    }

    component ToggleRow: Rectangle {
        id: toggleRow
        property string title: ""
        property string subtitle: ""
        property bool checked: false
        signal toggled(bool value)

        Layout.fillWidth: true
        implicitHeight: Math.max(48, toggleLayout.implicitHeight + 20)
        radius: Theme.radiusMedium
        color: Theme.surfaceLow

        RowLayout {
            id: toggleLayout
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    textFormat: Text.PlainText
                    text: toggleRow.title
                    font.family: Theme.fontFamily
                    font.weight: (toggleRow.subtitle.length > 0) ? Font.Medium : Font.Normal
                    font.pixelSize: 13
                    color: Theme.surfaceText
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: toggleRow.subtitle.length > 0
                    textFormat: Text.PlainText
                    text: toggleRow.subtitle
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    color: Theme.surfaceVariantText
                    wrapMode: Text.WordWrap
                }
            }

            ZSwitch {
                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                Layout.leftMargin: 12
                checked: toggleRow.checked
                onToggled: function(value) { toggleRow.toggled(value); }
            }
        }
    }

    component SegmentedOption: Rectangle {
        id: segmentedOption
        property string label: ""
        property bool selected: false
        signal chosen()

        Layout.fillWidth: true
        implicitHeight: Math.max(Theme.dp(34), segmentLabel.implicitHeight + Theme.dp(10))
        radius: Theme.shapeControl
        Accessible.role: Accessible.RadioButton
        Accessible.name: segmentedOption.label
        Accessible.checkable: true
        Accessible.checked: segmentedOption.selected
        Accessible.onPressAction: segmentedOption.chosen()
        color: selected ? Theme.surfaceHigh
                        : (segmentMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)

        Text {
            id: segmentLabel
            anchors.centerIn: parent
            width: Math.max(0, parent.width - Theme.dp(8))
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: segmentedOption.label
            font.family: Theme.fontFamily
            font.pixelSize: 13
            font.weight: segmentedOption.selected ? Font.Medium : Font.Normal
            color: Theme.surfaceText
            wrapMode: Text.WordWrap
        }

        MouseArea {
            id: segmentMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: segmentedOption.chosen()
        }
    }

    component PreviewOption: ColumnLayout {
        id: previewOption
        property bool selected: false
        property string label: ""
        property color previewColor: "transparent"
        default property alias preview: previewHost.data
        signal chosen()

        Layout.fillWidth: true
        Layout.preferredWidth: 140
        Layout.maximumWidth: 180
        spacing: 8

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 90
            radius: Theme.radiusMedium
            color: previewOption.previewColor
            border.color: previewOption.selected ? Theme.zaloBlue : Theme.outlineVariant
            border.width: previewOption.selected ? 2 : 1
            clip: true

            Item {
                id: previewHost
                anchors.fill: parent
                anchors.margins: 2
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: previewOption.chosen()
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: previewOption.width
            spacing: 4

            ZRadio {
                checked: previewOption.selected
                onClicked: previewOption.chosen()
            }

            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: previewOption.label
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceText
                elide: Text.ElideRight
            }
        }
    }

    component LabelDotPreview: Item {
        id: pItem
        property string styleMode: "classic"
        property color dotColor: "#E5484D"
        property string initials: "CV"
        property int badgeCount: 0
        property bool active: false

        width: 24
        height: 24

        Rectangle {
            visible: pItem.styleMode === "squircle" && pItem.active
            anchors.left: parent.left
            anchors.leftMargin: -5
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: 12
            radius: width / 2
            color: ThemeManager.railForegroundColor
        }

        Rectangle {
            id: pDisc
            anchors.centerIn: parent
            width: 22
            height: 22
            radius: pItem.styleMode === "squircle" ? 6 : width / 2
            color: {
                if (pItem.styleMode === "outline")
                    return pItem.active ? ThemeManager.railSurfaceActiveTint : ThemeManager.railHoverClearColor;
                if (pItem.styleMode === "glass")
                    return pItem.active ? ThemeManager.railSurfaceActiveTint : ThemeManager.railSurfaceTint;
                if (pItem.styleMode === "squircle")
                    return pItem.active ? pItem.dotColor : ThemeManager.railSurfaceTint;
                return pItem.dotColor;
            }
            border.width: pItem.styleMode === "outline" ? 2 : (pItem.active ? 1.5 : 1)
            border.color: {
                if (pItem.styleMode === "outline")
                    return ThemeManager.railIsLight ? pItem.dotColor : Qt.lighter(pItem.dotColor, 1.25);
                if (pItem.styleMode === "glass")
                    return pItem.active ? ThemeManager.railForegroundColor : ThemeManager.railSurfaceActiveTint;
                return pItem.active ? ThemeManager.railForegroundColor : "#40FFFFFF";
            }

            Text {
                visible: ZaloClient.labelFolderBadge === "initials"
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: pItem.initials
                font.family: Theme.fontFamily
                font.pixelSize: 10
                font.weight: Font.DemiBold
                color: (pItem.styleMode === "classic" || (pItem.styleMode === "squircle" && pItem.active))
                       ? "#FFFFFF" : ThemeManager.railForegroundColor
            }

            ZIcon {
                visible: ZaloClient.labelFolderBadge !== "initials"
                anchors.centerIn: parent
                name: ZaloClient.labelFolderBadge === "folder" ? "folder" : "label"
                size: 11
                color: (pItem.styleMode === "classic" || (pItem.styleMode === "squircle" && pItem.active))
                       ? "#FFFFFF"
                       : (pItem.styleMode === "outline"
                          ? (ThemeManager.railIsLight ? pItem.dotColor : Qt.lighter(pItem.dotColor, 1.25))
                          : ThemeManager.railForegroundColor)
            }
        }

        Rectangle {
            visible: pItem.styleMode === "glass"
            anchors.right: pDisc.right
            anchors.bottom: pDisc.bottom
            anchors.rightMargin: -1
            anchors.bottomMargin: -1
            width: 7
            height: 7
            radius: width / 2
            color: pItem.dotColor
            border.width: 1
            border.color: ThemeManager.railBackgroundColor
        }

        Rectangle {
            visible: ZaloClient.labelFolderShowCount && pItem.badgeCount > 0
            anchors.top: pDisc.top
            anchors.right: pDisc.right
            anchors.topMargin: -2
            anchors.rightMargin: -3
            width: 10
            height: 10
            radius: width / 2
            color: ThemeManager.surfaceColor
            border.width: 1
            border.color: ThemeManager.railBackgroundColor

            Text {
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: String(pItem.badgeCount)
                font.family: Theme.fontFamily
                font.pixelSize: 8
                font.weight: Font.Bold
                color: ThemeManager.textColor
            }
        }
    }

    component LabelStyleTile: ColumnLayout {
        id: tile
        property string styleMode: "classic"
        property string label: ""
        readonly property bool selected: ZaloClient.labelFolderStyle === tile.styleMode

        Layout.fillWidth: true
        spacing: 6

        Rectangle {
            id: tileBox
            Layout.fillWidth: true
            Layout.preferredHeight: 50
            radius: Theme.radiusMedium
            color: ThemeManager.railBackgroundColor
            clip: true

            Row {
                anchors.centerIn: parent
                spacing: 10
                LabelDotPreview { styleMode: tile.styleMode; dotColor: "#E5484D"; initials: "CV"; badgeCount: 3; active: true }
                LabelDotPreview { styleMode: tile.styleMode; dotColor: "#2B974F"; initials: "KH"; badgeCount: 2; active: false }
            }

            Rectangle {
                anchors.fill: parent
                radius: tileBox.radius
                color: "transparent"
                border.color: tile.selected ? Theme.zaloBlue : Theme.borderColor
                border.width: tile.selected ? 2 : 1
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: ZaloClient.labelFolderStyle = tile.styleMode
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: tile.width
            spacing: 4

            ZRadio {
                checked: tile.selected
                onClicked: ZaloClient.labelFolderStyle = tile.styleMode
            }

            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: tile.label
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: tile.selected ? Font.DemiBold : Font.Normal
                color: Theme.surfaceText
                wrapMode: Text.WordWrap
            }
        }
    }

    component SoundPicker: Rectangle {
        id: soundPicker
        property string title: ""
        property string subtitle: ""
        property string soundType: ""
        property var options: []
        property string selectedKey: ""
        signal picked(string key)

        readonly property bool previewing: ZaloClient.isPreviewPlaying
                                           && ZaloClient.currentPreviewType === soundPicker.soundType
                                           && ZaloClient.currentPreviewSound === soundPicker.selectedKey

        function indexOfKey(key: string): int {
            for (var i = 0; i < options.length; ++i)
                if (options[i].key === key)
                    return i;
            return 0;
        }

        Layout.fillWidth: true
        implicitHeight: soundLayout.implicitHeight + 24
        radius: Theme.radiusMedium
        color: Theme.surfaceLow

        ColumnLayout {
            id: soundLayout
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 12
            anchors.leftMargin: 16
            spacing: 8

            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                textFormat: Text.PlainText
                text: soundPicker.title
                font.family: Theme.fontFamily
                font.weight: Font.Medium
                font.pixelSize: 13
                color: Theme.surfaceText
                wrapMode: Text.WordWrap
            }

            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: soundPicker.subtitle.length > 0
                textFormat: Text.PlainText
                text: soundPicker.subtitle
                font.family: Theme.fontFamily
                font.pixelSize: 11
                color: Theme.surfaceVariantText
                wrapMode: Text.WordWrap
            }

            Flow {
                id: soundRow
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: Theme.dp(8)

                ComboBox {
                    id: soundCombo
                    width: Math.min(soundRow.width, Theme.dp(320), implicitWidth)
                    height: Math.max(Theme.dp(34), implicitHeight)
                    model: soundPicker.options
                    textRole: "label"
                    currentIndex: soundPicker.indexOfKey(soundPicker.selectedKey)
                    onActivated: (index) => soundPicker.picked(soundPicker.options[index].key)
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    background: Rectangle {
                        radius: Theme.shapeSmall
                        color: Theme.surfaceHigh
                        border.color: soundCombo.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                        border.width: 1
                    }
                    contentItem: Text {
                        textFormat: Text.PlainText
                        leftPadding: 12
                        rightPadding: 24
                        width: soundCombo.availableWidth
                        text: soundCombo.displayText
                        font: soundCombo.font
                        color: Theme.surfaceText
                        verticalAlignment: Text.AlignVCenter
                        wrapMode: Text.WordWrap
                    }
                    indicator: ZIcon {
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        name: "arrow_down"
                        size: 14
                        color: Theme.surfaceVariantText
                    }
                    popup: ZPopup {
                        y: soundCombo.height + 4
                        width: soundCombo.width
                        padding: 4
                        contentItem: ListView {
                            clip: true
                            implicitHeight: Math.min(200, contentHeight)
                            model: soundCombo.popup.visible ? soundCombo.delegateModel : null
                            currentIndex: soundCombo.highlightedIndex
                            ScrollIndicator.vertical: ScrollIndicator { }
                        }
                        background: Rectangle {
                            radius: Theme.shapeSmall
                            color: Theme.surface
                            border.color: Theme.outlineVariant
                            border.width: 1
                        }
                    }
                    delegate: ItemDelegate {
                        id: soundDel
                        required property string label
                        width: soundCombo.width - 8
                        height: 32
                        contentItem: Text {
                            textFormat: Text.PlainText
                            text: soundDel.label
                            color: Theme.surfaceText
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 4
                            color: soundDel.highlighted ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                        }
                    }
                }

                Rectangle {
                    id: previewBtn
                    width: 34
                    height: 34
                    radius: Theme.shapeControl
                    color: previewMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : "transparent"

                    ZIcon {
                        anchors.centerIn: parent
                        name: soundPicker.previewing ? "volume_off" : "volume"
                        size: 18
                        color: soundPicker.previewing ? Theme.badgeRed : Theme.surfaceVariantText
                    }
                    MouseArea {
                        id: previewMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: soundPicker.previewing ? I18n.t("Dừng", "Stop") : I18n.t("Nghe thử", "Preview")
                        onClicked: {
                            if (soundPicker.previewing)
                                ZaloClient.stopSoundPreview();
                            else
                                ZaloClient.playSoundPreview(soundPicker.soundType, soundPicker.selectedKey);
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "#000000"
        opacity: root.visible ? 0.55 : 0.0
        Behavior on opacity { NumberAnimation { duration: 160 } }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onClicked: (mouse) => { if (mouse.button === Qt.LeftButton) ZaloClient.closeSettings(); }
        }
    }

    Rectangle {
        id: dialogCard
        anchors.centerIn: parent
        readonly property bool fullWindow: root.compactWindow || root.shortWindow
        width: fullWindow ? parent.width : Math.max(0, Math.min(parent.width - 32, 820))
        height: fullWindow ? parent.height : Math.max(0, Math.min(parent.height - 32,
                                     Math.max(520, 53 + contentContainer.implicitHeight + 8)))
        scale: root.visible ? 1.0 : 0.96
        opacity: root.visible ? 1.0 : 0.0
        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionStandard; easing.type: Theme.easingStandard } }
        Behavior on opacity { NumberAnimation { duration: 150; easing.type: Theme.easingExpressive } }
        radius: fullWindow ? 0 : Theme.shapeLarge
        color: Theme.surface
        border.color: Theme.outlineVariant
        border.width: fullWindow ? 0 : 1
        clip: true

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onWheel: (wheel) => wheel.accepted = true
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 52

                Text {
                    textFormat: Text.PlainText
                    anchors.left: parent.left
                    anchors.leftMargin: 20
                    anchors.right: closeButton.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: I18n.t("Cài đặt", "Settings")
                    font.family: Theme.fontFamily
                    font.weight: Font.Medium
                    font.pixelSize: 16
                    color: Theme.surfaceText
                    elide: Text.ElideRight
                }

                Rectangle {
                    id: closeButton
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32
                    height: 32
                    radius: Theme.shapeControl
                    color: closeMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor

                    ZIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 14
                        color: Theme.surfaceVariantText
                    }

                    MouseArea {
                        id: closeMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        onClicked: ZaloClient.closeSettings()
                    }

                    ToolTip.visible: closeMouse.containsMouse
                    ToolTip.delay: 600
                    ToolTip.text: I18n.t("Đóng", "Close")
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.outlineVariant
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                Rectangle {
                    Layout.fillHeight: true
                    Layout.preferredWidth: root.compact ? 56 : 196
                    color: (Theme.surfaceLow)

                    Rectangle {
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: 1
                        color: Theme.outlineVariant
                    }

                    Flickable {
                        anchors.fill: parent
                        anchors.topMargin: 12
                        anchors.bottomMargin: 12
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        contentHeight: tabColumn.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        clip: true

                        ColumnLayout {
                            id: tabColumn
                            width: parent.width
                            spacing: 2

                            Repeater {
                                model: [
                                    { key: "general", label: I18n.t("Cài đặt chung", "General"), icon: "settings" },
                                    { key: "language", label: I18n.t("Ngôn ngữ", "Language"), icon: "globe" },
                                    { key: "appearance", label: I18n.t("Giao diện", "Appearance"), icon: "palette" },
                                    { key: "notifications", label: I18n.t("Thông báo", "Notifications"), icon: "bell" },
                                    { key: "privacy", label: I18n.t("Quyền riêng tư", "Privacy"), icon: "lock" },
                                    { key: "security", label: I18n.t("Bảo mật", "Security"), icon: "shield" },
                                    { key: "storage", label: I18n.t("Dữ liệu & bộ nhớ", "Data & storage"), icon: "download" },
                                    { key: "sync", label: I18n.t("Đồng bộ tin nhắn", "Sync messages"), icon: "refresh" },
                                    { key: "about", label: I18n.t("Về ứng dụng", "About"), icon: "info" }
                                ]

                                Rectangle {
                                    id: tabItem
                                    required property string key
                                    required property string icon
                                    required property string label
                                    readonly property string tabKey: key || ""
                                    readonly property string tabIconName: icon || ""
                                    readonly property string tabLabel: label || ""
                                    readonly property bool active: root.currentTab === tabItem.tabKey

                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 40
                                    radius: Theme.shapeControl
                                    color: active ? Theme.surfaceHigh
                                                  : (tabMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor)

                                    Rectangle {
                                        visible: tabItem.active
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 3
                                        height: 18
                                        radius: 1.5
                                        color: Theme.zaloBlue
                                    }

                                    ZIcon {
                                        id: tabIcon
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: root.compact ? undefined : parent.left
                                        anchors.leftMargin: 12
                                        anchors.horizontalCenter: root.compact ? parent.horizontalCenter : undefined
                                        name: tabItem.tabIconName
                                        size: 18
                                        color: tabItem.active ? Theme.surfaceText : Theme.surfaceVariantText
                                    }

                                    Text {
                                        visible: !root.compact
                                        anchors.left: tabIcon.right
                                        anchors.leftMargin: 12
                                        anchors.right: parent.right
                                        anchors.rightMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        textFormat: Text.PlainText
                                        text: tabItem.tabLabel
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        font.weight: tabItem.active ? Font.Medium : Font.Normal
                                        color: tabItem.active ? Theme.surfaceText : Theme.surfaceVariantText
                                        elide: Text.ElideRight
                                    }

                                    MouseArea {
                                        id: tabMouse
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        hoverEnabled: true
                                        onClicked: root.currentTab = tabItem.key
                                    }

                                    ToolTip.visible: root.compact && tabMouse.containsMouse
                                    ToolTip.delay: 400
                                    ToolTip.text: tabItem.label
                                }
                            }
                        }
                    }
                }

                ScrollView {
                    id: settingsScroll
                    objectName: "settingsScroll"
                    ScrollBar.vertical.objectName: "settingsScrollBar"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    Item {
                        id: contentContainer
                        width: settingsScroll.availableWidth
                        implicitHeight: activeTabHeight() + 2 * contentPadding

                        readonly property int contentPadding: root.compact ? 14 : 20

                        function activeTabHeight(): real {
                            switch (root.currentTab) {
                            case "language": return languageTabLoader.implicitHeight;
                            case "appearance": return appearanceTabLoader.implicitHeight;
                            case "notifications": return notificationsTabLoader.implicitHeight;
                            case "privacy": return privacyTabLoader.implicitHeight;
                            case "security": return securityTabLoader.implicitHeight;
                            case "storage": return storageTabLoader.implicitHeight;
                            case "sync": return syncTabLoader.implicitHeight;
                            case "about": return aboutTabLoader.implicitHeight;
                            default: return generalTabLoader.implicitHeight;
                            }
                        }

                        Loader {
                            id: generalTabLoader
                            active: root.currentTab === "general"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
                            sourceComponent: ColumnLayout {
                                id: generalTab
                                width: parent.width
                                spacing: 16

                                SectionTitle { text: I18n.t("Cài đặt chung", "General settings") }

                                ToggleRow {
                                    title: I18n.t("Khởi động cùng hệ thống", "Start with the system")
                                    subtitle: I18n.t("Tự mở Sen khi bạn đăng nhập vào máy tính",
                                                     "Open Sen automatically when you sign in to the computer")
                                    checked: ZaloClient.startWithSystem
                                    onToggled: (value) => ZaloClient.startWithSystem = value
                                }

                                ToggleRow {
                                    title: I18n.t("Biểu tượng khay hệ thống", "System tray icon")
                                    subtitle: I18n.t("Hiện Sen trong khay hệ thống để nhận tin nhắn khi cửa sổ đóng",
                                                     "Show Sen in the system tray so it can keep receiving messages while hidden")
                                    checked: TrayController.enabled
                                    onToggled: (value) => TrayController.setEnabled(value)
                                }

                                ToggleRow {
                                    visible: ZaloClient.trayAvailable
                                    title: I18n.t("Khởi động thu nhỏ vào khay hệ thống", "Start minimized to the system tray")
                                    subtitle: I18n.t("Khi khởi động cùng hệ thống, Sen chạy nền ở khay hệ thống, không hiện cửa sổ",
                                                     "When started with the system, Sen runs in the tray without showing its window")
                                    checked: ZaloClient.startHiddenInTray
                                    onToggled: (value) => ZaloClient.startHiddenInTray = value
                                }

                                ToggleRow {
                                    visible: ZaloClient.trayAvailable
                                    title: I18n.t("Đóng cửa sổ thì thu nhỏ vào khay", "Closing the window keeps it in the tray")
                                    subtitle: I18n.t("Nút đóng chỉ ẩn cửa sổ, Sen vẫn nhận tin nhắn; thoát hẳn bằng " + root.quitShortcut + " hoặc menu khay hệ thống",
                                                     "The close button only hides the window and Sen keeps receiving messages; quit with " + root.quitShortcut + " or the tray menu")
                                    checked: ZaloClient.closeToTray
                                    onToggled: (value) => ZaloClient.closeToTray = value
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.outlineVariant
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("GIF (KLIPY)", "GIF (KLIPY)")
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }

                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: I18n.t("Dán khoá KLIPY API để tìm và gửi GIF. Tạo khoá miễn phí tại klipy.com.",
                                                 "Paste a KLIPY API key to search and send GIFs. Create a free key at klipy.com.")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 11
                                    color: Theme.surfaceVariantText
                                    wrapMode: Text.WordWrap
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    ZTextField {
                                        id: klipyKeyField
                                        Layout.fillWidth: true
                                        text: ZaloClient.gifs.apiKey
                                        placeholderText: I18n.t("Khoá KLIPY API", "KLIPY API key")
                                        onAccepted: ZaloClient.gifs.apiKey = text
                                    }

                                    ZButton {
                                        text: I18n.t("Lưu", "Save")
                                        variant: "tonal"
                                        small: true
                                        onClicked: ZaloClient.gifs.apiKey = klipyKeyField.text
                                    }
                                }

                                ToggleRow {
                                    title: I18n.t("Tăng tốc phần cứng (GPU)", "Hardware acceleration (GPU)")
                                    subtitle: I18n.t("Mặc định tắt để chạy ổn định trên mọi máy. Nếu bật mà card đồ họa gặp lỗi, Sen sẽ tự chuyển về chế độ thường (cần khởi động lại Sen)",
                                                     "Off by default so Sen runs reliably on every machine. If the graphics card fails after you turn it on, Sen switches back automatically (requires restarting Sen)")
                                    checked: ZaloClient.hardwareAcceleration
                                    onToggled: (value) => ZaloClient.hardwareAcceleration = value
                                }

                                Rectangle {
                                    objectName: "renderBackendRow"
                                    readonly property bool wantProbe: ZaloClient.hardwareAcceleration
                                    onWantProbeChanged: if (wantProbe) ZaloClient.probeVulkanSupport()
                                    Component.onCompleted: if (wantProbe) ZaloClient.probeVulkanSupport()
                                    visible: ZaloClient.hardwareAcceleration && ZaloClient.vulkanSupport === 1
                                    Layout.fillWidth: true
                                    implicitHeight: renderBackendCol.implicitHeight + 24
                                    radius: Theme.radiusMedium
                                    color: Theme.surfaceLow
                                    border.color: Theme.outlineVariant
                                    border.width: 1

                                    ColumnLayout {
                                        id: renderBackendCol
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 12
                                        spacing: 8

                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: I18n.t("Cách vẽ giao diện", "Rendering method")
                                            font.family: Theme.fontFamily
                                            font.weight: Font.Medium
                                            font.pixelSize: 13
                                            color: Theme.surfaceText
                                            wrapMode: Text.WordWrap
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: I18n.t("Tự động là lựa chọn ổn định nhất. Vulkan có thể mượt hơn trên một số card đồ họa; nếu Sen gặp sự cố khi vẽ bằng Vulkan, lần mở sau sẽ tự quay về OpenGL (cần khởi động lại Sen)",
                                                         "Automatic is the most stable choice. Vulkan can be smoother on some graphics cards; if Sen runs into a problem drawing with Vulkan, it switches back to OpenGL next time (requires restarting Sen)")
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 11
                                            color: Theme.surfaceVariantText
                                            wrapMode: Text.WordWrap
                                        }
                                        ZComboBox {
                                            id: renderBackendBox
                                            objectName: "renderBackendBox"
                                            readonly property list<string> keys: ["auto", "opengl", "vulkan"]
                                            model: [I18n.t("Tự động", "Automatic"), "OpenGL", "Vulkan"]
                                            currentIndex: Math.max(0, keys.indexOf(ZaloClient.renderBackendChoice))
                                            onActivated: (index) => ZaloClient.renderBackendChoice = renderBackendBox.keys[index]
                                        }
                                    }
                                }

                                Rectangle {
                                    visible: ZaloClient.hardwareAccelerationFailed
                                    Layout.fillWidth: true
                                    implicitHeight: gpuFailedText.implicitHeight + 16
                                    radius: Theme.radiusMedium
                                    color: Theme.surfaceLow
                                    border.color: Theme.outlineVariant
                                    border.width: 1

                                    Text {
                                        id: gpuFailedText
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 12
                                        wrapMode: Text.WordWrap
                                        textFormat: Text.PlainText
                                        text: I18n.t("Tăng tốc phần cứng không chạy được trên máy này ở lần mở trước nên Sen đã tự tắt và chuyển về chế độ thường. Bạn có thể bật lại để thử.",
                                                     "Hardware acceleration did not work on this machine last time, so Sen turned it off and switched back to normal mode. You can turn it on again to retry.")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceText
                                    }
                                }

                                Rectangle {
                                    visible: ZaloClient.hardwareAccelerationRestartRequired
                                    Layout.fillWidth: true
                                    implicitHeight: gpuRestartRow.implicitHeight + 16
                                    radius: Theme.radiusMedium
                                    color: Theme.zaloBlueLight
                                    border.color: Theme.zaloBlue
                                    border.width: 1

                                    RowLayout {
                                        id: gpuRestartRow
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 12
                                        spacing: 8

                                        Text {
                                            Layout.fillWidth: true
                                            wrapMode: Text.WordWrap
                                            textFormat: Text.PlainText
                                            text: I18n.t("Cần khởi động lại Sen để áp dụng thay đổi về đồ họa.",
                                                         "Restart Sen to apply the graphics change.")
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            color: Theme.surfaceText
                                        }

                                        ZButton {
                                            variant: "primary"
                                            text: I18n.t("Khởi động lại ngay", "Restart now")
                                            onClicked: ZaloClient.restartApp()
                                        }
                                    }
                                }

                                Text {
                                    visible: !ZaloClient.trayAvailable
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    text: I18n.t("Môi trường desktop này không có khay hệ thống nên không thể thu nhỏ Sen vào khay.",
                                                 "This desktop has no system tray, so Sen can't be minimized to it.")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.surfaceVariantText
                                }
                            }
                        }

                        Loader {
                            id: languageTabLoader
                            active: root.currentTab === "language"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
                            sourceComponent: ColumnLayout {
                                id: languageTab
                                width: parent.width
                                spacing: 16

                                function chooseLanguage(code: string): void {
                                    ZaloClient.setAppLanguage(code);
                                    I18n.setLanguage(code);
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    SectionTitle { text: I18n.t("Ngôn ngữ", "Language") }
                                    SectionHint {
                                        text: I18n.t("Chọn ngôn ngữ hiển thị cho ứng dụng",
                                                     "Choose the display language for the app")
                                    }
                                }

                                GridLayout {
                                    objectName: "languageOptions"
                                    Layout.fillWidth: true
                                    columns: root.compact ? 1 : 2
                                    columnSpacing: 8
                                    rowSpacing: 8

                                    SegmentedOption {
                                        objectName: "languageOptionVi"
                                        label: "Tiếng Việt"
                                        selected: I18n.currentLanguage === "vi"
                                        onChosen: languageTab.chooseLanguage("vi")
                                    }

                                    SegmentedOption {
                                        objectName: "languageOptionEn"
                                        label: "English"
                                        selected: I18n.currentLanguage === "en"
                                        onChosen: languageTab.chooseLanguage("en")
                                    }
                                }
                            }
                        }

                        Loader {
                            id: appearanceTabLoader
                            active: root.currentTab === "appearance"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
                            sourceComponent: ColumnLayout {
                                id: appearanceTab
                                width: parent.width
                                spacing: 16

                                SectionTitle { text: I18n.t("Giao diện", "Appearance") }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    PreviewOption {
                                        objectName: "lightThemeOption"
                                        label: I18n.t("Zalo Sáng", "Zalo Light")
                                        selected: ThemeManager.themeMode === 0
                                        previewColor: ThemeManager.previewColor(0, ThemeManager.lightVariant, "surface")
                                        onChosen: ThemeManager.setThemeMode(0)

                                        Rectangle {
                                            x: 4; y: 4
                                            width: 22
                                            height: parent.height - 8
                                            radius: 4
                                            color: ThemeManager.previewColor(0, ThemeManager.lightVariant, "rail")

                                            Rectangle {
                                                width: 3; height: 14; radius: 1.5
                                                color: ThemeManager.previewColor(0, ThemeManager.lightVariant, "bubbleMine")
                                                anchors.top: parent.top
                                                anchors.topMargin: 4
                                                anchors.horizontalCenter: parent.horizontalCenter
                                            }
                                        }

                                        Rectangle {
                                            x: 30; y: 4
                                            width: parent.width - 34
                                            height: parent.height - 8
                                            radius: 4
                                            color: ThemeManager.previewColor(0, ThemeManager.lightVariant, "chat")

                                            Rectangle {
                                                width: Math.min(44, parent.width - 16); height: 18; radius: 8
                                                color: ThemeManager.previewColor(0, ThemeManager.lightVariant, "bubbleMine")
                                                anchors.bottom: parent.bottom
                                                anchors.bottomMargin: 8
                                                anchors.right: parent.right
                                                anchors.rightMargin: 8
                                            }
                                        }
                                    }

                                    PreviewOption {
                                        objectName: "darkThemeOption"
                                        label: I18n.t("Zalo Tối", "Zalo Dark")
                                        selected: ThemeManager.themeMode === 1
                                        previewColor: ThemeManager.previewColor(1, ThemeManager.darkVariant, "surface")
                                        onChosen: ThemeManager.setThemeMode(1)

                                        Rectangle {
                                            x: 4; y: 4
                                            width: 22
                                            height: parent.height - 8
                                            radius: 4
                                            color: ThemeManager.previewColor(1, ThemeManager.darkVariant, "rail")

                                            Rectangle {
                                                width: 3; height: 14; radius: 1.5
                                                color: ThemeManager.previewColor(1, ThemeManager.darkVariant, "bubbleMine")
                                                anchors.top: parent.top
                                                anchors.topMargin: 4
                                                anchors.horizontalCenter: parent.horizontalCenter
                                            }
                                        }

                                        Rectangle {
                                            x: 30; y: 4
                                            width: parent.width - 34
                                            height: parent.height - 8
                                            radius: 4
                                            color: ThemeManager.previewColor(1, ThemeManager.darkVariant, "chat")

                                            Rectangle {
                                                width: Math.min(44, parent.width - 16); height: 18; radius: 8
                                                color: ThemeManager.previewColor(1, ThemeManager.darkVariant, "bubbleMine")
                                                anchors.bottom: parent.bottom
                                                anchors.bottomMargin: 8
                                                anchors.right: parent.right
                                                anchors.rightMargin: 8
                                            }
                                        }
                                    }

                                    PreviewOption {
                                        id: systemOption
                                        readonly property var sample: ThemeManager.systemPreview
                                        objectName: "systemThemeOption"
                                        label: I18n.t("Theo hệ thống", "System Theme")
                                        selected: ThemeManager.themeMode === 2
                                        previewColor: systemOption.sample.surface || Theme.surface
                                        onChosen: ThemeManager.setThemeMode(2)

                                        Rectangle {
                                            x: 4; y: 4
                                            width: 22
                                            height: parent.height - 8
                                            radius: 4
                                            color: systemOption.sample.rail || Theme.surfaceContainer

                                            Rectangle {
                                                width: 10; height: 10; radius: 5
                                                color: systemOption.sample.dark ? "#64748B" : "#FFFFFF"
                                                anchors.top: parent.top
                                                anchors.topMargin: 4
                                                anchors.horizontalCenter: parent.horizontalCenter
                                            }
                                        }

                                        Rectangle {
                                            x: 30; y: 4
                                            width: parent.width - 34
                                            height: parent.height - 8
                                            radius: 4
                                            color: systemOption.sample.chat || Theme.surface

                                            Rectangle {
                                                width: Math.min(44, parent.width - 16); height: 18; radius: 4
                                                color: systemOption.sample.bubbleMine || Theme.primary
                                                anchors.bottom: parent.bottom
                                                anchors.bottomMargin: 8
                                                anchors.right: parent.right
                                                anchors.rightMargin: 8
                                            }
                                        }
                                    }

                                    PreviewOption {
                                        label: I18n.t("Material You", "Material You")
                                        selected: ThemeManager.themeMode === 3
                                        previewColor: ThemeManager.m3SurfaceContainer
                                        onChosen: ThemeManager.setThemeMode(3)

                                        Rectangle {
                                            x: 4; y: 4
                                            width: 22
                                            height: parent.height - 8
                                            radius: 4
                                            color: ThemeManager.m3PrimaryContainer
                                        }
                                        Rectangle {
                                            x: 30; y: 4
                                            width: parent.width - 34
                                            height: (parent.height - 12) / 2
                                            radius: 4
                                            color: ThemeManager.m3SecondaryContainer
                                        }
                                        Rectangle {
                                            x: 30; y: 4 + (parent.height - 12) / 2 + 4
                                            width: parent.width - 34
                                            height: (parent.height - 12) / 2
                                            radius: 4
                                            color: ThemeManager.m3TertiaryContainer
                                        }
                                    }

                                    PreviewOption {
                                        label: I18n.t("Lotus Pond", "Lotus Pond")
                                        selected: ThemeManager.themeMode === 4
                                        previewColor: "#15201F"
                                        onChosen: ThemeManager.setThemeMode(4)

                                        Rectangle {
                                            x: 4; y: 4
                                            width: 22
                                            height: parent.height - 8
                                            radius: 4
                                            color: "#1C2A28"

                                            Rectangle {
                                                width: 3; height: 14; radius: 1.5
                                                color: "#D6A1AD"
                                                anchors.top: parent.top
                                                anchors.topMargin: 4
                                                anchors.horizontalCenter: parent.horizontalCenter
                                            }
                                        }
                                        Rectangle {
                                            x: 30; y: 4
                                            width: parent.width - 34
                                            height: parent.height - 8
                                            radius: 4
                                            color: "#0E1615"

                                            Rectangle {
                                                width: Math.min(44, parent.width - 16); height: 18; radius: 8
                                                color: "#24564C"
                                                anchors.bottom: parent.bottom
                                                anchors.bottomMargin: 8
                                                anchors.right: parent.right
                                                anchors.rightMargin: 8
                                            }
                                        }
                                    }

                                    Item { Layout.fillWidth: true }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: ThemeManager.themeMode === 4
                                        ? I18n.t("Đang áp dụng Lotus Pond: xanh ao sâu với điểm nhấn hồng sen.",
                                                 "Applying Lotus Pond: deep pond green with a soft lotus pink accent.")
                                        : (ThemeManager.themeMode === 3
                                        ? I18n.t("Đang áp dụng Material You: bảng màu sinh tự động từ màu nhấn (accent) của hệ thống.",
                                                 "Applying Material You: the palette is generated from your system accent colour.")
                                        : (ThemeManager.themeMode === 2
                                        ? I18n.t("Đang theo chế độ sáng/tối của hệ thống, với bảng màu giấy mực của Sen.",
                                                 "Following the system light/dark preference with Sen's paper-and-ink palette.")
                                        : (ThemeManager.themeMode === 1
                                           ? I18n.t("Đang áp dụng giao diện tối giấy mực của Sen (độc lập với theme hệ thống).",
                                                    "Applying Sen's dark paper theme (independent of system theme).")
                                           : I18n.t("Đang áp dụng giao diện sáng giấy mực của Sen (độc lập với theme hệ thống).",
                                                    "Applying Sen's light paper theme (independent of system theme)."))))
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.surfaceVariantText
                                    wrapMode: Text.WordWrap
                                }

                                ColumnLayout {
                                    id: variantSection
                                    objectName: "themeVariantSection"
                                    readonly property bool dark: ThemeManager.themeMode === 1
                                    readonly property int current: dark ? ThemeManager.darkVariant : ThemeManager.lightVariant
                                    function choose(variant: int): void {
                                        if (variantSection.dark) ThemeManager.setDarkVariant(variant);
                                        else ThemeManager.setLightVariant(variant);
                                    }
                                    visible: ThemeManager.themeMode === 0 || ThemeManager.themeMode === 1
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: variantSection.dark
                                              ? I18n.t("Kiểu Zalo Tối", "Zalo Dark style")
                                              : I18n.t("Kiểu Zalo Sáng", "Zalo Light style")
                                        font.family: Theme.fontFamily
                                        font.weight: Font.DemiBold
                                        font.pixelSize: 13
                                        color: Theme.surfaceText
                                    }

                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: root.compact ? 1 : 3
                                        columnSpacing: 6
                                        rowSpacing: 6

                                        SegmentedOption {
                                            objectName: "themeVariantStandard"
                                            label: I18n.t("Chuẩn", "Standard")
                                            selected: variantSection.current === 0
                                            onChosen: variantSection.choose(0)
                                        }

                                        SegmentedOption {
                                            objectName: "themeVariantAlternate"
                                            label: variantSection.dark
                                                   ? I18n.t("Siêu tối", "Pitch black")
                                                   : I18n.t("Dịu mắt", "Soft")
                                            selected: variantSection.current === 1
                                            onChosen: variantSection.choose(1)
                                        }

                                        SegmentedOption {
                                            objectName: "themeVariantHighContrast"
                                            label: I18n.t("Tương phản cao", "High contrast")
                                            selected: variantSection.current === 2
                                            onChosen: variantSection.choose(2)
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: variantSection.current === 2
                                              ? I18n.t("Chữ và đường viền đậm hơn để dễ đọc hơn.",
                                                       "Bolder text and outlines for easier reading.")
                                              : (variantSection.current === 1
                                                 ? (variantSection.dark
                                                    ? I18n.t("Nền đen tuyệt đối, dịu mắt ban đêm và tiết kiệm pin trên một số màn hình.",
                                                             "True black background, easy on the eyes at night and saves battery on some screens.")
                                                    : I18n.t("Nền trắng ngà, tông màu ấm, đỡ chói khi dùng lâu.",
                                                             "Warm ivory background that is gentler on the eyes over long sessions."))
                                                 : (variantSection.dark
                                                    ? I18n.t("Màu Zalo Tối nguyên bản.", "The original Zalo Dark colors.")
                                                    : I18n.t("Màu Zalo Sáng nguyên bản.", "The original Zalo Light colors.")))
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        color: Theme.surfaceVariantText
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                ColumnLayout {
                                    id: scaleCard
                                    objectName: "interfaceScaleRow"
                                    Layout.fillWidth: true
                                    spacing: 6
                                    activeFocusOnTab: true
                                    readonly property bool cardFocused: scaleCard.activeFocus || uiScaleSlider.activeFocus
                                    property real wheelDeltaAccum: 0

                                    HoverHandler { id: scaleHover }

                                    WheelHandler {
                                        enabled: scaleCard.cardFocused || scaleHover.hovered
                                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                        onWheel: function(event) {
                                            scaleCard.wheelDeltaAccum += event.angleDelta.y;
                                            if (Math.abs(scaleCard.wheelDeltaAccum) >= 120) {
                                                const steps = scaleCard.wheelDeltaAccum > 0 ? 1 : -1;
                                                scaleCard.wheelDeltaAccum = 0;
                                                root.stepUiScale(steps);
                                            }
                                            event.accepted = true;
                                        }
                                    }

                                    Keys.onUpPressed: function(event) { root.stepUiScale(1); event.accepted = true; }
                                    Keys.onRightPressed: function(event) { root.stepUiScale(1); event.accepted = true; }
                                    Keys.onDownPressed: function(event) { root.stepUiScale(-1); event.accepted = true; }
                                    Keys.onLeftPressed: function(event) { root.stepUiScale(-1); event.accepted = true; }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8
                                        Text {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            text: I18n.t("Tỷ lệ giao diện", "Interface scale")
                                            font.family: Theme.fontFamily
                                            font.weight: Font.DemiBold
                                            font.pixelSize: 13
                                            color: Theme.surfaceText
                                        }
                                        Rectangle {
                                            Layout.preferredWidth: scalePillText.implicitWidth + 16
                                            Layout.preferredHeight: 24
                                            radius: 12
                                            color: Theme.zaloBlueLight
                                            Text {
                                                id: scalePillText
                                                anchors.centerIn: parent
                                                textFormat: Text.PlainText
                                                text: ThemeManager.uiScale + "%"
                                                font.family: Theme.fontFamily
                                                font.weight: Font.DemiBold
                                                font.pixelSize: 11
                                                color: Theme.zaloBlueTonalText
                                            }
                                        }
                                        ZButton {
                                            objectName: "interfaceScaleResetButton"
                                            variant: "tonal"
                                            small: true
                                            visible: ThemeManager.uiScale !== 100
                                            enabled: ThemeManager.uiScale !== 100
                                            text: I18n.t("Đặt lại", "Reset")
                                            onClicked: root.applyUiScale(100)
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8

                                        ZButton {
                                            objectName: "interfaceScaleZoomOut"
                                            variant: "secondary"
                                            small: true
                                            iconName: "zoom_out"
                                            enabled: ThemeManager.uiScale > 80
                                            opacity: enabled ? 1.0 : 0.4
                                            text: ""
                                            implicitWidth: 36
                                            onClicked: {
                                                uiScaleSlider.forceActiveFocus();
                                                root.stepUiScale(-1);
                                            }
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2

                                            Slider {
                                                id: uiScaleSlider
                                                objectName: "interfaceScaleSlider"
                                                Layout.fillWidth: true
                                                from: 80
                                                to: 150
                                                stepSize: 5
                                                snapMode: Slider.SnapAlways
                                                value: ThemeManager.uiScale
                                                onMoved: root.applyUiScale(Math.round(value))
                                                Keys.onUpPressed: function(event) { root.stepUiScale(1); event.accepted = true; }
                                                Keys.onRightPressed: function(event) { root.stepUiScale(1); event.accepted = true; }
                                                Keys.onDownPressed: function(event) { root.stepUiScale(-1); event.accepted = true; }
                                                Keys.onLeftPressed: function(event) { root.stepUiScale(-1); event.accepted = true; }
                                                background: Item {
                                                    x: uiScaleSlider.leftPadding
                                                    y: uiScaleSlider.topPadding + uiScaleSlider.availableHeight / 2 - height / 2
                                                    width: uiScaleSlider.availableWidth
                                                    height: 12
                                                    Rectangle {
                                                        anchors.verticalCenter: parent.verticalCenter
                                                        width: parent.width
                                                        height: 4
                                                        radius: 2
                                                        color: Theme.outlineVariant
                                                        Rectangle {
                                                            width: uiScaleSlider.visualPosition * parent.width
                                                            height: parent.height
                                                            radius: 2
                                                            color: Theme.zaloBlue
                                                        }
                                                    }
                                                    Repeater {
                                                        model: 15
                                                        Rectangle {
                                                            required property int index
                                                            readonly property real ratio: index / 14.0
                                                            x: Math.round(ratio * (parent.width - width))
                                                            anchors.verticalCenter: parent.verticalCenter
                                                            width: index % 5 === 0 ? 3 : 2
                                                            height: index % 5 === 0 ? 10 : 6
                                                            radius: width / 2
                                                            color: ratio <= uiScaleSlider.visualPosition ? Theme.zaloBlue : Theme.surfaceVariantText
                                                            opacity: ratio <= uiScaleSlider.visualPosition ? 0.9 : 0.45
                                                        }
                                                    }
                                                }
                                            }

                                            Item {
                                                Layout.fillWidth: true
                                                implicitHeight: 18
                                                Repeater {
                                                    model: [80, 100, 125, 150]
                                                    Item {
                                                        id: milestoneItem
                                                        required property int modelData
                                                        readonly property real posRatio: (modelData - 80) / 70.0
                                                        readonly property bool isCurrent: ThemeManager.uiScale === modelData
                                                        x: Math.max(0, Math.min(parent.width - width, posRatio * parent.width - width / 2))
                                                        width: milestoneLabel.implicitWidth + 8
                                                        height: parent.height
                                                        Text {
                                                            id: milestoneLabel
                                                            anchors.centerIn: parent
                                                            textFormat: Text.PlainText
                                                            text: milestoneItem.modelData + "%"
                                                            font.family: Theme.fontFamily
                                                            font.pixelSize: 11
                                                            font.weight: milestoneItem.isCurrent ? Font.DemiBold : Font.Normal
                                                            color: milestoneItem.isCurrent ? Theme.linkColor : Theme.surfaceVariantText
                                                        }
                                                        MouseArea {
                                                            anchors.fill: parent
                                                            cursorShape: Qt.PointingHandCursor
                                                            onClicked: {
                                                                uiScaleSlider.forceActiveFocus();
                                                                root.applyUiScale(milestoneItem.modelData);
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }

                                        ZButton {
                                            objectName: "interfaceScaleZoomIn"
                                            variant: "secondary"
                                            small: true
                                            iconName: "zoom_in"
                                            enabled: ThemeManager.uiScale < 150
                                            opacity: enabled ? 1.0 : 0.4
                                            text: ""
                                            implicitWidth: 36
                                            onClicked: {
                                                uiScaleSlider.forceActiveFocus();
                                                root.stepUiScale(1);
                                            }
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: I18n.t("Áp dụng khi khởi động lại Sen.",
                                                 "Takes effect when Sen is restarted.")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceVariantText
                                        wrapMode: Text.WordWrap
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.outlineVariant
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Biểu tượng & hình khối", "Icons & shapes")
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }

                                ToggleRow {
                                    title: I18n.t("Biểu tượng Material", "Material icons")
                                    subtitle: I18n.t("Dùng bộ biểu tượng Material cho minh hoạ và trang trí.",
                                                     "Use the Material icon set for illustrations and decoration.")
                                    checked: ThemeManager.materialIcons
                                    onToggled: function(value) { ThemeManager.setMaterialIcons(value) }
                                }

                                ToggleRow {
                                    title: I18n.t("Hình khối Material", "Material shapes")
                                    subtitle: I18n.t("Dùng hình khối biểu cảm cho ảnh đại diện.",
                                                     "Use expressive shapes for avatars.")
                                    checked: ThemeManager.materialShapes
                                    onToggled: function(value) { ThemeManager.setMaterialShapes(value) }
                                }

                                ToggleRow {
                                    title: I18n.t("Giảm chuyển động", "Reduce motion")
                                    subtitle: I18n.t("Tắt trượt, phóng to và hiệu ứng chuyển động; giữ chuyển màu nhẹ.",
                                                     "Turn off slides, scaling and movement; keep quiet colour fades.")
                                    checked: ThemeManager.reduceMotion
                                    onToggled: function(value) { ThemeManager.setReduceMotion(value) }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.outlineVariant
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Phông chữ", "Font")
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }

                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: I18n.t("Chọn phông chữ đã cài đặt trên máy. Be Vietnam Pro là mặc định.",
                                                 "Choose a font installed on your system. Be Vietnam Pro is the default.")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.surfaceVariantText
                                    wrapMode: Text.WordWrap
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Text {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        text: I18n.t("Phông chữ giao diện", "Interface font")
                                        color: Theme.surfaceText
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                    }
                                    ZComboBox {
                                        id: uiFontBox
                                        readonly property list<string> fonts: ThemeManager.availableFontFamilies()
                                        model: uiFontBox.fonts
                                        currentIndex: Math.max(0, uiFontBox.fonts.indexOf(ThemeManager.uiFontFamily))
                                        onActivated: (index) => ThemeManager.setUserFontFamily(uiFontBox.fonts[index])
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.outlineVariant
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Hình nền trò chuyện", "Chat background")
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    SegmentedOption {
                                        label: I18n.t("Không", "None")
                                        selected: ZaloClient.chatBackgroundMode === "none"
                                        onChosen: ZaloClient.chatBackgroundMode = "none"
                                    }

                                    SegmentedOption {
                                        label: I18n.t("Ảnh đại diện", "Avatar")
                                        selected: ZaloClient.chatBackgroundMode === "avatar"
                                        onChosen: ZaloClient.chatBackgroundMode = "avatar"
                                    }

                                    SegmentedOption {
                                        label: I18n.t("Ảnh tùy chọn", "Custom image")
                                        selected: ZaloClient.chatBackgroundMode === "custom"
                                        onChosen: ZaloClient.chatBackgroundMode = "custom"
                                    }
                                }

                                SectionHint {
                                    text: ZaloClient.chatBackgroundMode === "custom"
                                        ? I18n.t("Ảnh bạn chọn được làm mờ phía sau tin nhắn ở mọi cuộc trò chuyện.",
                                                 "Your chosen image is dimmed behind the messages in every conversation.")
                                        : (ZaloClient.chatBackgroundMode === "avatar"
                                           ? I18n.t("Ảnh đại diện được làm mờ phía sau tin nhắn.",
                                                    "The avatar is dimmed behind the messages.")
                                           : I18n.t("Khung chat dùng màu nền mặc định của giao diện.",
                                                    "The chat area uses the theme's default colour."))
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    visible: ZaloClient.chatBackgroundMode !== "none"

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            textFormat: Text.PlainText
                                            text: I18n.t("Độ mờ đục hình nền", "Background opacity")
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 13
                                            color: Theme.surfaceText
                                        }
                                        Item { Layout.fillWidth: true }
                                        Text {
                                            textFormat: Text.PlainText
                                            text: Math.round(ZaloClient.chatBackgroundOpacity * 100) + "%"
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 13
                                            color: Theme.surfaceVariantText
                                        }
                                    }

                                    Slider {
                                        id: opacitySlider
                                        Layout.fillWidth: true
                                        from: 0.05
                                        to: 0.80
                                        stepSize: 0.05
                                        value: ZaloClient.chatBackgroundOpacity
                                        onMoved: ZaloClient.chatBackgroundOpacity = value
                                        background: Rectangle {
                                            x: opacitySlider.leftPadding
                                            y: opacitySlider.topPadding + opacitySlider.availableHeight / 2 - height / 2
                                            implicitWidth: 200
                                            implicitHeight: 4
                                            width: opacitySlider.availableWidth
                                            height: implicitHeight
                                            radius: 2
                                            color: Theme.outlineVariant
                                            Rectangle {
                                                width: opacitySlider.visualPosition * parent.width
                                                height: parent.height
                                                color: Theme.zaloBlue
                                                radius: 2
                                            }
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    visible: ZaloClient.chatBackgroundMode === "custom"

                                    Rectangle {
                                        Layout.preferredWidth: 60
                                        Layout.preferredHeight: 60
                                        Layout.alignment: Qt.AlignVCenter
                                        visible: ZaloClient.chatBackgroundImage.length > 0
                                        radius: Theme.radiusSmall
                                        color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                        clip: true
                                        Image {
                                            anchors.fill: parent
                                            anchors.margins: 2
                                            source: ZaloClient.currentConversationBackground.length > 0
                                                    ? "image://cover/" + encodeURIComponent(ZaloClient.currentConversationBackground) : ""
                                            sourceSize.width: 160
                                            fillMode: Image.PreserveAspectCrop
                                            asynchronous: true
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: ZaloClient.currentConversationBackground.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                                            onClicked: {
                                                if (ZaloClient.currentConversationBackground.length > 0) {
                                                    ImageViewerState.show([{
                                                        url: ZaloClient.currentConversationBackground,
                                                        thumb: ZaloClient.currentConversationBackground,
                                                        senderName: I18n.t("Hình nền trò chuyện", "Chat background"),
                                                        isVideo: false
                                                    }], 0);
                                                }
                                            }
                                            ToolTip.visible: containsMouse && ZaloClient.currentConversationBackground.length > 0
                                            ToolTip.delay: 600
                                            ToolTip.text: I18n.t("Xem hình nền", "View background")
                                        }
                                    }

                                    ZButton {
                                        text: ZaloClient.chatBackgroundImage.length > 0
                                              ? I18n.t("Đổi ảnh…", "Change image…")
                                              : I18n.t("Chọn ảnh…", "Choose image…")
                                        onClicked: chatBackgroundDialog.open()
                                    }

                                    ZButton {
                                        visible: ZaloClient.chatBackgroundImage.length > 0
                                        variant: "danger"
                                        text: I18n.t("Bỏ ảnh", "Remove image")
                                        onClicked: ZaloClient.clearChatBackgroundImage()
                                    }

                                    Item { Layout.fillWidth: true }

                                    ZFilePicker {
                                        id: chatBackgroundDialog
                                        title: I18n.t("Chọn ảnh nền trò chuyện", "Choose chat background image")
                                        nameFilters: [I18n.t("Hình ảnh (*.jpg *.jpeg *.png *.webp)", "Images (*.jpg *.jpeg *.png *.webp)")]
                                        onAccepted: ZaloClient.setChatBackgroundImage(selectedFile.toString())
                                    }
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Biểu tượng cảm xúc mặc định", "Default quick emoji")
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }

                                SectionHint {
                                    text: I18n.t("Dùng cho nút gửi nhanh cạnh ô nhập và nút thả nhanh trên mỗi tin nhắn",
                                                 "Used for the composer quick-send button and quick-react button on each message")
                                }

                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Repeater {
                                        model: ZaloClient.defaultReactionOptions()
                                        delegate: Rectangle {
                                            id: reactionOption
                                            required property var modelData
                                            readonly property string reactionKey: String(reactionOption.modelData.key || "")
                                            readonly property string reactionEmoji: String(reactionOption.modelData.emoji || "")
                                            readonly property bool selected: ZaloClient.defaultReaction === reactionKey
                                            width: 40
                                            height: 40
                                            radius: width / 2
                                            color: selected ? Theme.primaryContainer
                                                            : (reactionOptMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                                                                              : Theme.surfaceHigh)
                                            border.width: selected ? 2 : 1
                                            border.color: selected ? Theme.primary : Theme.outlineVariant

                                            Text {
                                                objectName: "defaultReactionEmojiText"
                                                anchors.centerIn: parent
                                                text: reactionOption.reactionEmoji
                                                textFormat: Text.PlainText
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 20
                                                color: Theme.surfaceText
                                            }

                                            MouseArea {
                                                id: reactionOptMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: ZaloClient.defaultReaction = reactionOption.reactionKey
                                            }
                                        }
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.outlineVariant
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Thanh điều hướng", "Navigation bar")
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }

                                ToggleRow {
                                    title: I18n.t("Hiển thị phân loại như thư mục", "Show labels as folders")
                                    checked: ZaloClient.showLabelFolders
                                    onToggled: (value) => ZaloClient.showLabelFolders = value
                                }

                                ColumnLayout {
                                    visible: ZaloClient.showLabelFolders
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Text {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        text: I18n.t("Giao diện thẻ phân loại", "Label style")
                                        font.family: Theme.fontFamily
                                        font.weight: Font.DemiBold
                                        font.pixelSize: 13
                                        color: Theme.surfaceText
                                    }

                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: root.compact ? 2 : 4
                                        columnSpacing: 8
                                        rowSpacing: 8

                                        LabelStyleTile {
                                            objectName: "folderStyleClassicOption"
                                            styleMode: "classic"
                                            label: I18n.t("Cổ điển", "Classic")
                                        }
                                        LabelStyleTile {
                                            objectName: "folderStyleSquircleOption"
                                            styleMode: "squircle"
                                            label: I18n.t("Bo góc", "Squircle")
                                        }
                                        LabelStyleTile {
                                            objectName: "folderStyleOutlineOption"
                                            styleMode: "outline"
                                            label: I18n.t("Viền màu", "Ring")
                                        }
                                        LabelStyleTile {
                                            objectName: "folderStyleGlassOption"
                                            styleMode: "glass"
                                            label: I18n.t("Kính mờ", "Frosted")
                                        }
                                    }

                                    Text {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        text: I18n.t("Hiển thị bên trong thẻ", "Inside each label")
                                        font.family: Theme.fontFamily
                                        font.weight: Font.DemiBold
                                        font.pixelSize: 12
                                        color: Theme.surfaceText
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        SegmentedOption {
                                            objectName: "folderBadgeInitialsOption"
                                            label: I18n.t("Chữ viết tắt", "Initials")
                                            selected: ZaloClient.labelFolderBadge === "initials"
                                            onChosen: ZaloClient.labelFolderBadge = "initials"
                                        }
                                        SegmentedOption {
                                            objectName: "folderBadgeTagOption"
                                            label: I18n.t("Biểu tượng thẻ", "Tag icon")
                                            selected: ZaloClient.labelFolderBadge === "tag"
                                            onChosen: ZaloClient.labelFolderBadge = "tag"
                                        }
                                        SegmentedOption {
                                            objectName: "folderBadgeFolderOption"
                                            label: I18n.t("Biểu tượng ngăn", "Category icon")
                                            selected: ZaloClient.labelFolderBadge === "folder"
                                            onChosen: ZaloClient.labelFolderBadge = "folder"
                                        }
                                    }

                                    ToggleRow {
                                        objectName: "labelFolderCountRow"
                                        title: I18n.t("Hiện số hội thoại trên mỗi thẻ", "Show chat count on each label")
                                        checked: ZaloClient.labelFolderShowCount
                                        onToggled: (value) => ZaloClient.labelFolderShowCount = value
                                    }
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    Layout.topMargin: 8
                                    text: I18n.t("Soạn tin nhắn", "Composer")
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }

                                ToggleRow {
                                    title: I18n.t("Chuyển :) và :)) thành emoji", "Convert :) and :)) to emoji")
                                    checked: ZaloClient.convertEmoticons
                                    onToggled: (value) => ZaloClient.convertEmoticons = value
                                }

                                ToggleRow {
                                    objectName: "splitPriorityInboxToggle"
                                    visible: ZaloClient.isLoggedIn
                                    title: I18n.t("Phân loại hộp thư Ưu tiên / Khác", "Split Priority & Other inbox")
                                    subtitle: I18n.t("Đồng bộ với điện thoại để tách các hội thoại ít quan trọng sang mục Khác",
                                                     "Syncs with your phone to separate lower-priority chats into Other")
                                    checked: ZaloClient.splitPriorityInbox
                                    onToggled: (v) => ZaloClient.splitPriorityInbox = v
                                }
                            }
                        }

                        Loader {
                            id: notificationsTabLoader
                            active: root.currentTab === "notifications"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
                            sourceComponent: ColumnLayout {
                                id: notificationsTab
                                width: parent.width
                                spacing: 16

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4
                                    SectionTitle { text: I18n.t("Thông báo", "Notifications") }
                                    SectionHint {
                                        text: I18n.t("Nhận thông báo mỗi khi có tin nhắn mới",
                                                     "Get notified whenever a new message arrives")
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 12

                                    PreviewOption {
                                        label: I18n.t("Bật", "On")
                                        selected: ZaloClient.notifyNewMessage
                                        previewColor: Theme.surfaceLow
                                        onChosen: ZaloClient.notifyNewMessage = true

                                        Item {
                                            anchors.centerIn: parent
                                            width: Math.min(96, parent.width - 8)
                                            height: 60

                                            Rectangle {
                                                anchors.top: parent.top
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                width: parent.width * 0.84
                                                height: 50
                                                radius: 4
                                                color: (Theme.surfaceLow)
                                                border.color: ZaloClient.notifyNewMessage ? Theme.zaloBlue : (Theme.outlineVariant)
                                                border.width: 1.5

                                                Rectangle {
                                                    anchors.top: parent.top
                                                    anchors.topMargin: 4
                                                    anchors.right: parent.right
                                                    anchors.rightMargin: 4
                                                    width: Math.min(38, parent.width - 8)
                                                    height: 16
                                                    radius: 3
                                                    color: "#FFFFFF"
                                                    border.color: Theme.zaloBlue
                                                    border.width: 1

                                                    RowLayout {
                                                        anchors.fill: parent
                                                        anchors.margins: 2
                                                        spacing: 2
                                                        Rectangle { Layout.preferredWidth: 4; Layout.preferredHeight: 4; radius: 2; color: Theme.zaloBlue }
                                                        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 2; color: Theme.outline }
                                                    }
                                                }
                                            }

                                            Rectangle {
                                                anchors.bottom: parent.bottom
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                width: parent.width
                                                height: 6
                                                radius: 3
                                                color: ZaloClient.notifyNewMessage ? Theme.zaloBlue : (Theme.outlineVariant)
                                            }
                                        }
                                    }

                                    PreviewOption {
                                        label: I18n.t("Tắt", "Off")
                                        selected: !ZaloClient.notifyNewMessage
                                        previewColor: Theme.surfaceLow
                                        onChosen: ZaloClient.notifyNewMessage = false

                                        Item {
                                            anchors.centerIn: parent
                                            width: Math.min(96, parent.width - 8)
                                            height: 60

                                            Rectangle {
                                                anchors.top: parent.top
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                width: parent.width * 0.84
                                                height: 50
                                                radius: 4
                                                color: (Theme.surfaceLow)
                                                border.color: !ZaloClient.notifyNewMessage ? Theme.zaloBlue : (Theme.outlineVariant)
                                                border.width: 1.5
                                            }

                                            Rectangle {
                                                anchors.bottom: parent.bottom
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                width: parent.width
                                                height: 6
                                                radius: 3
                                                color: !ZaloClient.notifyNewMessage ? Theme.zaloBlue : (Theme.outlineVariant)
                                            }
                                        }
                                    }

                                    Item { Layout.fillWidth: true }
                                }

                                ToggleRow {
                                    title: I18n.t("Thông báo khi có người bày tỏ cảm xúc với tin nhắn của bạn",
                                                  "Notify me when someone reacts to my messages")
                                    checked: ZaloClient.notifyReactions
                                    onToggled: function(value) { ZaloClient.setNotifyReactions(value); }
                                }

                                ToggleRow {
                                    title: I18n.t("Thông báo khi có lời mời kết bạn mới",
                                                  "Notify me about new friend requests")
                                    subtitle: I18n.t("Hiện thông báo và huy hiệu khi có người gửi lời mời kết bạn",
                                                     "Show a toast and badge when someone sends you a friend request")
                                    checked: ZaloClient.notifyFriendRequests
                                    onToggled: function(value) { ZaloClient.notifyFriendRequests = value; }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.outlineVariant
                                }

                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Âm thanh", "Sounds")
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }

                                ToggleRow {
                                    title: I18n.t("Phát âm thanh khi có tin nhắn và thông báo mới",
                                                  "Play a sound for new messages and notifications")
                                    checked: ZaloClient.notifySound
                                    onToggled: (value) => ZaloClient.notifySound = value
                                }

                                GridLayout {
                                    Layout.fillWidth: true
                                    columns: notificationsTab.width >= 480 ? 2 : 1
                                    columnSpacing: 12
                                    rowSpacing: 12

                                    SoundPicker {
                                        title: I18n.t("Âm báo tin nhắn", "Message sound")
                                        subtitle: I18n.t("Âm thanh phát khi có tin nhắn mới",
                                                         "Sound played when a new message arrives")
                                        soundType: "noti"
                                        selectedKey: ZaloClient.selectedNotiSound
                                        onPicked: (key) => ZaloClient.selectedNotiSound = key
                                        options: [
                                            { key: "pop", label: I18n.t("Bong bóng pop", "Pop") },
                                            { key: "bubble", label: I18n.t("Bọt nước", "Bubble") },
                                            { key: "chime", label: I18n.t("Chuông thanh", "Chime") },
                                            { key: "bell", label: I18n.t("Chuông ngân", "Bell") },
                                            { key: "digital", label: I18n.t("Kỹ thuật số", "Digital") },
                                            { key: "positive", label: I18n.t("Tích cực", "Positive") },
                                            { key: "confirm", label: I18n.t("Xác nhận", "Confirm") },
                                            { key: "magic", label: I18n.t("Phép thuật", "Magic") }
                                        ].concat(root.systemSounds)
                                    }

                                    SoundPicker {
                                        title: I18n.t("Nhạc chuông cuộc gọi đến", "Incoming call ringtone")
                                        subtitle: I18n.t("Giai điệu phát khi có người gọi tới",
                                                         "Tune played when someone calls you")
                                        soundType: "ringtone"
                                        selectedKey: ZaloClient.selectedRingtone
                                        onPicked: (key) => ZaloClient.selectedRingtone = key
                                        options: [
                                            { key: "classic", label: I18n.t("Điện thoại văn phòng (mặc định)", "Classic (default)") },
                                            { key: "marimba", label: I18n.t("Marimba du dương", "Marimba") },
                                            { key: "digital_ring", label: I18n.t("Chuông kỹ thuật số", "Digital Ring") },
                                            { key: "soft", label: I18n.t("Giai điệu nhẹ nhàng", "Soft") }
                                        ].concat(root.systemSounds)
                                    }
                                }
                            }
                        }

                        Loader {
                            id: privacyTabLoader
                            active: root.currentTab === "privacy"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
                            sourceComponent: ColumnLayout {
                                id: privacyTab
                                width: parent.width
                                spacing: 12

                                SectionTitle { text: I18n.t("Quyền riêng tư", "Privacy") }

                                ToggleRow {
                                    title: I18n.t("Ẩn trạng thái đang soạn tin", "Hide typing status")
                                    subtitle: I18n.t("Người khác sẽ không thấy “Đang soạn tin...” khi bạn gõ phím",
                                                     "Others won't see “typing...” while you type")
                                    checked: ZaloClient.blockTyping
                                    onToggled: (value) => ZaloClient.blockTyping = value
                                }

                                ToggleRow {
                                    title: I18n.t("Ẩn trạng thái đã nhận", "Hide delivered status")
                                    subtitle: I18n.t("Người gửi sẽ không biết tin nhắn đã đến máy bạn",
                                                     "Senders won't know their message reached you")
                                    checked: ZaloClient.blockDelivered
                                    onToggled: (value) => ZaloClient.blockDelivered = value
                                }

                                ToggleRow {
                                    title: I18n.t("Ẩn trạng thái đã xem", "Hide seen status")
                                    subtitle: I18n.t("Đọc tin nhắn mà không hiện “Đã xem” cho người gửi",
                                                     "Read messages without showing “Seen” to the sender")
                                    checked: ZaloClient.blockSeen
                                    onToggled: (value) => ZaloClient.blockSeen = value
                                }

                                ToggleRow {
                                    title: I18n.t("Chống nhìn lén", "Anti-peeking")
                                    readonly property string hideShortcut: ZaloClient.shortcuts.keys("privacy.antiPeeking")[0] || "Ctrl+Shift+H"
                                    subtitle: I18n.t("Làm mờ tin nhắn cho tới khi rê chuột vào, ẩn nội dung trong thông báo. Bật/tắt nhanh: %1 hoặc menu biểu tượng ở khay hệ thống",
                                                     "Dims messages until hovered and hides notification content. Quick switch: %1 or the tray icon menu").arg(hideShortcut)
                                    checked: ZaloClient.antiPeeking
                                    onToggled: (value) => ZaloClient.setAntiPeeking(value)
                                }

                                SectionTitle { text: I18n.t("Quyền riêng tư (đồng bộ máy chủ)", "Privacy (synced with server)") }
                                SectionHint {
                                    text: I18n.t("Các thiết lập này được lưu trên máy chủ Zalo và áp dụng cho mọi thiết bị của bạn.",
                                                 "These are stored on Zalo's servers and apply across all your devices.")
                                }

                                ToggleRow {
                                    title: I18n.t("Hiển thị trạng thái hoạt động", "Show active status")
                                    subtitle: I18n.t("Cho bạn bè thấy khi bạn đang hoạt động", "Let friends see when you're active")
                                    checked: ZaloClient.showOnlineStatus
                                    onToggled: (value) => ZaloClient.setServerSetting("show_online_status", value ? 1 : 0)
                                }
                                ToggleRow {
                                    title: I18n.t("Hiển thị trạng thái đã xem", "Show seen status")
                                    subtitle: I18n.t("Người gửi thấy “Đã xem” khi bạn đọc tin nhắn", "Senders see “Seen” when you read their message")
                                    checked: ZaloClient.displaySeenStatus
                                    onToggled: (value) => ZaloClient.setServerSetting("display_seen_status", value ? 1 : 0)
                                }
                                ToggleRow {
                                    title: I18n.t("Nhận tin nhắn từ người lạ", "Receive messages from strangers")
                                    subtitle: I18n.t("Tắt để chỉ bạn bè mới nhắn được cho bạn", "Off: only friends can message you")
                                    checked: ZaloClient.receiveStrangerMessage
                                    onToggled: (value) => ZaloClient.setServerSetting("receive_message", value ? 1 : 2)
                                }
                                ToggleRow {
                                    title: I18n.t("Nhận cuộc gọi từ người lạ", "Accept calls from strangers")
                                    subtitle: I18n.t("Tắt để chỉ bạn bè mới gọi được cho bạn", "Off: only friends can call you")
                                    checked: ZaloClient.acceptStrangerCall
                                    onToggled: (value) => ZaloClient.setServerSetting("accept_stranger_call", value ? 3 : 2)
                                }
                                ToggleRow {
                                    title: I18n.t("Hiện tôi trong gợi ý kết bạn", "Show me in friend suggestions")
                                    checked: ZaloClient.displayOnRecommendFriend
                                    onToggled: (value) => ZaloClient.setServerSetting("display_on_recommend_friend", value ? 1 : 0)
                                }
                                ToggleRow {
                                    title: I18n.t("Cho phép kết bạn qua số điện thoại", "Allow friend requests via phone number")
                                    checked: ZaloClient.addFriendViaPhone
                                    onToggled: (value) => ZaloClient.setServerSetting("add_friend_via_phone", value ? 1 : 0)
                                }
                                ToggleRow {
                                    title: I18n.t("Cho phép kết bạn qua mã QR", "Allow friend requests via QR code")
                                    checked: ZaloClient.addFriendViaQr
                                    onToggled: (value) => ZaloClient.setServerSetting("add_friend_via_qr", value ? 1 : 0)
                                }
                                ToggleRow {
                                    title: I18n.t("Cho phép kết bạn qua nhóm chung", "Allow friend requests via common groups")
                                    checked: ZaloClient.addFriendViaGroup
                                    onToggled: (value) => ZaloClient.setServerSetting("add_friend_via_group", value ? 1 : 0)
                                }
                            }
                        }

                        Loader {
                            id: securityTabLoader
                            active: root.currentTab === "security"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
                            sourceComponent: ColumnLayout {
                                id: securityTab
                                width: parent.width
                                spacing: 12

                                SectionTitle { text: I18n.t("Khóa ứng dụng bằng mã", "App passcode lock") }
                                SectionHint {
                                    readonly property string lockShortcut: ZaloClient.shortcuts.keys("app.lock")[0] || "Ctrl+L"
                                    text: I18n.t("Khi đã đặt mã, Sen tự khóa lúc mở, khi bạn nhấn %1 và sau thời gian không dùng; thông báo sẽ ẩn nội dung khi đang khóa. Mã chỉ khóa giao diện: tin nhắn lưu trên máy không được mã hóa thêm.",
                                                 "With a passcode, Sen locks on start, on %1 and after a period of inactivity; notifications hide their content while locked. It only locks the window: messages stored on this computer are not additionally encrypted.").arg(lockShortcut)
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: lockCol.implicitHeight + 32
                                    radius: Theme.shapeMedium
                                    color: Theme.surfaceLow
                                    border.color: Theme.outlineVariant
                                    border.width: 1
                                    property string feedback: ""
                                    property bool feedbackOk: false
                                    id: lockCard

                                    ColumnLayout {
                                        id: lockCol
                                        anchors.fill: parent
                                        anchors.margins: 16
                                        spacing: 8

                                        ZTextField {
                                            id: currentPasscode
                                            Layout.fillWidth: true
                                            visible: ZaloClient.appLock.hasPasscode
                                            echoMode: TextInput.Password
                                            placeholderText: I18n.t("Mã hiện tại", "Current passcode")
                                        }
                                        ZTextField {
                                            id: newPasscode
                                            Layout.fillWidth: true
                                            echoMode: TextInput.Password
                                            placeholderText: I18n.t("Mã mới", "New passcode")
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            wrapMode: Text.WordWrap
                                            text: I18n.t("Ít nhất 6 ký tự", "At least 6 characters")
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 11
                                            color: Theme.surfaceVariantText
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            ZButton {
                                                text: ZaloClient.appLock.hasPasscode ? I18n.t("Đổi mã", "Change passcode") : I18n.t("Đặt mã", "Set passcode")
                                                enabled: newPasscode.text.length >= 6
                                                onClicked: {
                                                    const ok = ZaloClient.appLock.setPasscode(currentPasscode.text, newPasscode.text);
                                                    lockCard.feedbackOk = ok;
                                                    lockCard.feedback = ok ? I18n.t("Đã lưu mã khóa.", "Passcode saved.")
                                                                           : I18n.t("Mã hiện tại không đúng.", "The current passcode is wrong.");
                                                    currentPasscode.text = "";
                                                    newPasscode.text = "";
                                                }
                                            }
                                            ZButton {
                                                visible: ZaloClient.appLock.hasPasscode
                                                variant: "danger"
                                                text: I18n.t("Xóa mã", "Remove passcode")
                                                enabled: currentPasscode.text.length > 0
                                                onClicked: {
                                                    const ok = ZaloClient.appLock.removePasscode(currentPasscode.text);
                                                    lockCard.feedbackOk = ok;
                                                    lockCard.feedback = ok ? I18n.t("Đã xóa mã khóa.", "Passcode removed.")
                                                                           : I18n.t("Mã hiện tại không đúng.", "The current passcode is wrong.");
                                                    currentPasscode.text = "";
                                                }
                                            }
                                            Item { Layout.fillWidth: true }
                                        }
                                        Text {
                                            visible: lockCard.feedback.length > 0
                                            textFormat: Text.PlainText
                                            text: lockCard.feedback
                                            color: lockCard.feedbackOk ? Theme.onlineGreen : Theme.badgeRed
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            visible: ZaloClient.appLock.hasPasscode
                                            spacing: 8
                                            Text {
                                                textFormat: Text.PlainText
                                                Layout.fillWidth: true
                                                text: I18n.t("Tự khóa khi không dùng", "Auto-lock when idle")
                                                color: Theme.surfaceText
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 13
                                            }
                                            ZComboBox {
                                                id: autoLockBox
                                                readonly property list<int> minutes: [0, 1, 5, 15, 60]
                                                model: [I18n.t("Tắt", "Off"), I18n.t("1 phút", "1 minute"), I18n.t("5 phút", "5 minutes"),
                                                        I18n.t("15 phút", "15 minutes"), I18n.t("1 giờ", "1 hour")]
                                                currentIndex: Math.max(0, minutes.indexOf(ZaloClient.appLock.autoLockMinutes))
                                                onActivated: (index) => ZaloClient.appLock.autoLockMinutes = autoLockBox.minutes[index]
                                            }
                                        }
                                    }
                                }

                                SectionTitle {
                                    Layout.topMargin: 12
                                    text: I18n.t("Thiết lập ẩn trò chuyện", "Hidden conversations")
                                }
                                SectionHint {
                                    text: ZaloClient.hasHiddenPin
                                          ? I18n.t("Mã PIN dùng để ẩn trò chuyện và mở lại chúng bằng cách nhập mã PIN hoặc tên trò chuyện tại khung tìm kiếm. Mã PIN được đồng bộ với Zalo trên điện thoại.",
                                                   "The PIN hides conversations; type it, or a hidden conversation's name, in the search box to open them again. It is shared with Zalo on your phone.")
                                          : I18n.t("Chưa có mã PIN. Đặt mã PIN để ẩn các trò chuyện khỏi danh sách tin nhắn.",
                                                   "No PIN yet. Set one to hide conversations from your message list.")
                                }
                                RowLayout {
                                    objectName: "hiddenPinSettings"
                                    spacing: 8
                                    ZButton {
                                        visible: !ZaloClient.hasHiddenPin
                                        text: I18n.t("Đặt mã PIN", "Set PIN")
                                        onClicked: ZaloClient.requestHiddenFlow("setPin", "", false)
                                    }
                                    ZButton {
                                        visible: ZaloClient.hasHiddenPin
                                        variant: "secondary"
                                        text: I18n.t("Đổi mã PIN", "Change PIN")
                                        onClicked: ZaloClient.requestHiddenFlow("changePin", "", false)
                                    }
                                    ZButton {
                                        visible: ZaloClient.hasHiddenPin
                                        variant: "danger"
                                        text: I18n.t("Xóa mã PIN", "Remove PIN")
                                        onClicked: ZaloClient.requestHiddenFlow("resetPin", "", false)
                                    }
                                }
                            }
                        }

                        Loader {
                            id: storageTabLoader
                            active: root.currentTab === "storage"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
                            sourceComponent: ColumnLayout {
                                id: storageTab
                                width: parent.width
                                spacing: 12
                                property var usage: []
                                function refresh(): void { ZaloClient.storage.usage(); }
                                function sizeText(bytes: real): string {
                                    if (bytes >= 1073741824) return (bytes / 1073741824).toFixed(1) + " GB";
                                    if (bytes >= 1048576) return (bytes / 1048576).toFixed(1) + " MB";
                                    if (bytes >= 1024) return Math.round(bytes / 1024) + " KB";
                                    return Math.round(bytes) + " B";
                                }
                                function labelFor(key: string): string {
                                    switch (key) {
                                    case "avatars": return I18n.t("Ảnh đại diện (bộ nhớ đệm)", "Avatars (cache)");
                                    case "voice": return I18n.t("Bản ghi âm tạm", "Temporary voice recordings");
                                    case "sounds": return I18n.t("Âm thanh thông báo", "Notification sounds");
                                    case "qmlcache": return I18n.t("Bộ nhớ đệm giao diện", "Interface cache");
                                    case "videos": return I18n.t("Video đã xem (bộ nhớ đệm)", "Watched videos (cache)");
                                    case "downloads": return I18n.t("File đã tải (thư mục Downloads/Sen)", "Downloaded files (Downloads/Sen)");
                                    case "offline": return I18n.t("Tin nhắn ngoại tuyến", "Offline messages");
                                    }
                                    return key;
                                }
                                onVisibleChanged: if (visible) refresh()
                                Component.onCompleted: if (visible) refresh()
                                Connections {
                                    target: ZaloClient.storage
                                    function onUsageChanged() { if (storageTab.visible) storageTab.refresh(); }
                                    function onUsageReady(list) { if (storageTab.visible) storageTab.usage = list; }
                                }

                                SectionTitle { text: I18n.t("Dữ liệu & bộ nhớ", "Data & storage") }
                                Rectangle {
                                    objectName: "downloadFolderRow"
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 54
                                    radius: Theme.shapeMedium
                                    color: Theme.surfaceLow
                                    border.color: Theme.outlineVariant
                                    border.width: 1
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 14
                                        anchors.rightMargin: 12
                                        spacing: 8
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 0
                                            Text {
                                                Layout.fillWidth: true
                                                textFormat: Text.PlainText
                                                text: I18n.t("Thư mục lưu tệp tải về", "Folder for downloaded files")
                                                color: Theme.surfaceText
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 13
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                textFormat: Text.PlainText
                                                elide: Text.ElideMiddle
                                                text: ZaloClient.downloadDirectory
                                                color: Theme.surfaceVariantText
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 11
                                            }
                                        }
                                        ZButton {
                                            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                                            variant: "secondary"
                                            text: I18n.t("Đổi…", "Change…")
                                            onClicked: downloadFolderPicker.open()
                                        }
                                    }
                                }
                                ZFilePicker {
                                    id: downloadFolderPicker
                                    title: I18n.t("Chọn thư mục lưu tệp", "Choose a folder for downloads")
                                    fileMode: ZFilePicker.SelectFolder
                                    currentFile: "file://" + ZaloClient.downloadDirectory
                                    onAccepted: ZaloClient.setDownloadDirectory(selectedFile.toString())
                                }
                                SectionHint {
                                    text: I18n.t("Dung lượng Sen dùng trên máy. Xóa bộ nhớ đệm không xóa tin nhắn; tin nhắn ngoại tuyến có thể xóa riêng và có thể cần đồng bộ lại từ điện thoại. File đã tải là của bạn, Sen không tự xóa.",
                                                 "Space Sen uses on this computer. Clearing caches never deletes messages; offline messages can be cleared separately and may need a phone sync to return. Downloaded files are yours and are never deleted by Sen.")
                                }
                                Repeater {
                                    model: storageTab.usage
                                    delegate: Rectangle {
                                        id: usageRow
                                        required property string key
                                        required property real bytes
                                        required property int files
                                        required property bool clearable
                                        readonly property string itemKey: key || ""
                                        readonly property real itemBytes: bytes || 0
                                        readonly property int itemFiles: files || 0
                                        readonly property bool itemClearable: !!clearable
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 52
                                        radius: Theme.shapeMedium
                                        color: Theme.surfaceLow
                                        border.color: Theme.outlineVariant
                                        border.width: 1
                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 14
                                            anchors.rightMargin: 12
                                            spacing: 8
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Layout.alignment: Qt.AlignVCenter
                                                spacing: 0
                                                Text {
                                                    Layout.fillWidth: true
                                                    elide: Text.ElideRight
                                                    textFormat: Text.PlainText
                                                    text: storageTab.labelFor(usageRow.itemKey)
                                                    color: Theme.surfaceText
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 13
                                                }
                                                Text {
                                                    Layout.fillWidth: true
                                                    elide: Text.ElideRight
                                                    textFormat: Text.PlainText
                                                    text: storageTab.sizeText(usageRow.itemBytes) + " · " + usageRow.itemFiles
                                                          + I18n.t(" tệp", " files")
                                                    color: Theme.surfaceVariantText
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 11
                                                }
                                            }
                                            ZButton {
                                                Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                                                variant: usageRow.itemClearable ? "danger" : "secondary"
                                                text: usageRow.itemClearable ? I18n.t("Xóa", "Clear") : I18n.t("Mở thư mục", "Open folder")
                                                enabled: !usageRow.itemClearable || usageRow.itemBytes > 0
                                                onClicked: {
                                                    if (!usageRow.itemClearable) {
                                                        if (!ZaloClient.storage.openDownloadsFolder())
                                                            ZaloClient.showNotice(I18n.t("Không mở được thư mục tải về.", "Couldn't open the downloads folder."));
                                                    } else if (usageRow.itemKey === "offline") {
                                                        offlineClearConfirm.open();
                                                    } else {
                                                        ZaloClient.storage.clear(usageRow.itemKey);
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Text {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        text: I18n.t("Giới hạn bộ nhớ đệm ảnh đại diện", "Avatar cache limit")
                                        color: Theme.surfaceText
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                    }
                                    ZComboBox {
                                        id: avatarLimitBox
                                        readonly property list<int> sizes: [100, 300, 500, 1000, 2000]
                                        model: ["100 MB", "300 MB", "500 MB", "1 GB", "2 GB"]
                                        currentIndex: Math.max(0, sizes.indexOf(ZaloClient.storage.avatarLimitMb))
                                        onActivated: (index) => ZaloClient.storage.avatarLimitMb = avatarLimitBox.sizes[index]
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Text {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        text: I18n.t("Xóa ảnh đại diện không dùng sau", "Remove avatars unused for")
                                        color: Theme.surfaceText
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                    }
                                    ZComboBox {
                                        id: ageBox
                                        readonly property list<int> days: [7, 31, 90, 365]
                                        model: [I18n.t("7 ngày", "7 days"), I18n.t("1 tháng", "1 month"), I18n.t("3 tháng", "3 months"), I18n.t("1 năm", "1 year")]
                                        currentIndex: Math.max(0, days.indexOf(ZaloClient.storage.maxAgeDays))
                                        onActivated: (index) => ZaloClient.storage.maxAgeDays = ageBox.days[index]
                                    }
                                }
                            }
                        }

                        Loader {
                            id: syncTabLoader
                            active: root.currentTab === "sync"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
                            sourceComponent: ColumnLayout {
                                id: syncTab
                                width: parent.width
                                spacing: 16

                                SectionTitle { text: I18n.t("Đồng bộ tin nhắn từ điện thoại", "Sync messages from your phone") }
                                SectionHint {
                                    text: I18n.t("Chuyển lịch sử trò chuyện từ Zalo trên điện thoại sang máy tính này. Điện thoại sẽ hỏi bạn xác nhận; tin nhắn được lưu trên máy này và hiển thị cả khi không có mạng. Tính năng đang ở mức thử nghiệm (beta), hỗ trợ đồng bộ v1 (Android) và tự động fallback sang v2 (iPhone).",
                                                 "Transfer your chat history from Zalo on your phone to this computer. Your phone asks you to confirm; messages are kept on this computer and shown even offline. This feature is in beta and supports sync v1 (Android) with automatic fallback to v2 (iPhone).")
                                }

                                ToggleRow {
                                    title: I18n.t("Tự động đồng bộ khi khởi động", "Auto sync on startup")
                                    subtitle: I18n.t("Tự động yêu cầu đồng bộ tăng dần sau khi đăng nhập",
                                                     "Automatically request an incremental sync after sign-in")
                                    checked: ZaloClient.autoSyncOnStartup
                                    onToggled: (value) => ZaloClient.autoSyncOnStartup = value
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: syncContentCol.implicitHeight + 32
                                    radius: Theme.shapeMedium
                                    color: Theme.surfaceLow
                                    border.color: Theme.outlineVariant
                                    border.width: 1

                                    ColumnLayout {
                                        id: syncContentCol
                                        anchors.fill: parent
                                        anchors.margins: 16
                                        spacing: 12

                                        Flow {
                                            id: syncHead
                                            Layout.fillWidth: true
                                            spacing: 16
                                            readonly property real iconWidth: 40
                                            readonly property bool buttonVisible: ZaloClient.mobileSyncState === 0 || ZaloClient.mobileSyncState === 4
                                                                                    || ZaloClient.mobileSyncState === 5 || ZaloClient.mobileSyncState === 6
                                            readonly property real buttonWidth: buttonVisible ? syncBtn.implicitWidth : 0
                                            readonly property bool sideBySide: width >= iconWidth + spacing * 2 + 180 + buttonWidth

                                            Rectangle {
                                                width: syncHead.iconWidth
                                                height: 40
                                                radius: Theme.shapeControl
                                                color: Theme.surfaceHigh

                                                ZIcon {
                                                    anchors.centerIn: parent
                                                    name: ZaloClient.mobileSyncState === 4 ? "check" : (ZaloClient.mobileSyncState === 5 ? "close" : "refresh")
                                                    size: 20
                                                    color: ZaloClient.mobileSyncState === 4 ? Theme.onlineGreen
                                                           : (ZaloClient.mobileSyncState === 5 ? Theme.error : Theme.surfaceVariantText)
                                                }
                                            }

                                            ColumnLayout {
                                                id: syncTextCol
                                                width: Math.max(0, syncHead.sideBySide
                                                                    ? syncHead.width - syncHead.iconWidth - syncHead.spacing * 2 - syncHead.buttonWidth
                                                                    : syncHead.width - syncHead.iconWidth - syncHead.spacing)
                                                spacing: 4

                                                Text {
                                                    Layout.fillWidth: true
                                                    textFormat: Text.PlainText
                                                    text: ZaloClient.mobileSyncState === 0
                                                          ? I18n.t("Đồng bộ tin nhắn từ điện thoại", "Sync messages from phone")
                                                          : (ZaloClient.mobileSyncState === 4
                                                             ? I18n.t("Đã đồng bộ thành công", "Synced successfully")
                                                             : (ZaloClient.mobileSyncState === 5
                                                                ? I18n.t("Đồng bộ chưa thành công", "Sync didn't complete")
                                                                : (ZaloClient.mobileSyncState === 6
                                                                   ? I18n.t("Đồng bộ chưa hoàn tất", "Sync incomplete")
                                                                   : I18n.t("Đang đồng bộ...", "Syncing in progress..."))))
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 14
                                                    font.weight: Font.Medium
                                                    color: Theme.surfaceText
                                                }

                                                Text {
                                                    Layout.fillWidth: true
                                                    textFormat: Text.PlainText
                                                    text: ZaloClient.mobileSyncStatus.length > 0
                                                          ? ZaloClient.mobileSyncStatus
                                                          : I18n.t("Chuyển lịch sử tin nhắn từ điện thoại sang máy tính này mà không làm mất dữ liệu hiện tại.",
                                                                   "Transfer message history from phone without losing current data.")
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 12
                                                    color: Theme.surfaceVariantText
                                                    wrapMode: Text.WordWrap
                                                }
                                            }

                                            Item {
                                                visible: syncHead.buttonVisible
                                                width: syncHead.buttonWidth
                                                height: syncHead.sideBySide ? syncTextCol.implicitHeight : syncBtn.implicitHeight

                                                ZButton {
                                                    id: syncBtn
                                                    anchors.verticalCenter: parent.verticalCenter
                                                    text: ZaloClient.mobileSyncState === 4
                                                          ? I18n.t("Đồng bộ lại", "Sync again")
                                                          : ((ZaloClient.mobileSyncState === 5 || ZaloClient.mobileSyncState === 6)
                                                             ? I18n.t("Thử lại", "Retry")
                                                             : I18n.t("Bắt đầu đồng bộ", "Start sync"))
                                                    onClicked: ZaloClient.requestMobileSync()
                                                }
                                            }
                                        }

                                        ProgressBar {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 6
                                            visible: ZaloClient.mobileSyncState >= 1 && ZaloClient.mobileSyncState <= 3
                                            value: ZaloClient.mobileSyncProgress / 100.0
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8

                                            Item { Layout.fillWidth: true }

                                            ZButton {
                                                visible: ZaloClient.mobileSyncState === 1 || ZaloClient.mobileSyncState === 2
                                                variant: "secondary"
                                                text: I18n.t("Hủy", "Cancel")
                                                onClicked: ZaloClient.cancelMobileSync()
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Loader {
                            id: aboutTabLoader
                            active: root.currentTab === "about"
                            x: contentContainer.contentPadding
                            y: contentContainer.contentPadding
                            width: contentContainer.width - 2 * contentContainer.contentPadding
sourceComponent: ColumnLayout {
                                id: aboutTab
                                width: parent.width
                                spacing: 16

                                SectionTitle { text: I18n.t("Về ứng dụng", "About Sen") }

                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: aboutHeaderRow.implicitHeight + 28
                                    radius: Theme.shapeLarge
                                    color: Theme.surfaceLow
                                    border.color: Theme.outlineVariant
                                    border.width: 1

                                    RowLayout {
                                        id: aboutHeaderRow
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.margins: 14
                                        spacing: 16

                                        Image {
                                            Layout.preferredWidth: 48
                                            Layout.preferredHeight: 48
                                            source: "image://appicon/" + Theme.accent.toString().replace("#", "")
                                            sourceSize.width: Math.ceil(48 * Screen.devicePixelRatio)
                                            sourceSize.height: Math.ceil(48 * Screen.devicePixelRatio)
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4

                                            Text {
                                                textFormat: Text.PlainText
                                                text: "Sen 1.0"
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 16
                                                font.weight: Font.Medium
                                                color: Theme.surfaceText
                                            }

                                            Text {
                                                Layout.fillWidth: true
                                                wrapMode: Text.WordWrap
                                                textFormat: Text.PlainText
                                                text: I18n.t("Ứng dụng Zalo Desktop native cho Linux, nhẹ và tùy biến.",
                                                             "A light, customizable native Zalo client for Linux.")
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 12
                                                color: Theme.surfaceVariantText
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    ZConfirmDialog {
        id: offlineClearConfirm
        title: I18n.t("Xóa tin nhắn ngoại tuyến?", "Clear offline messages?")
        danger: true
        okText: I18n.t("Xóa", "Delete")
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: I18n.t("Tin nhắn ngoại tuyến sẽ bị xóa khỏi máy này và có thể cần đồng bộ lại từ điện thoại để trở lại.",
                         "Offline messages will be deleted from this computer and may need a phone sync to return.")
            color: Theme.surfaceText
            font.family: Theme.fontFamily
            font.pixelSize: 13
        }
        onAccepted: ZaloClient.storage.clear("offline")
    }
}
