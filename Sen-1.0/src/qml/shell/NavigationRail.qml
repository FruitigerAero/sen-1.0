pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Rectangle {
    id: root
    color: Theme.surface

    readonly property string currentTab: ZaloClient.currentNavigationTab
    readonly property bool compact: width < Theme.railWidth
    readonly property int buttonSize: compact ? 40 : 48
    readonly property int iconSize: compact ? 22 : 24
    readonly property bool foldersShown: ZaloClient.showLabelFolders && ZaloClient.labels.labels.length > 0

    // M3 navigation rail: a pill-shaped active indicator behind the icon.
    component RailButton: Item {
        id: btn
        property string icon: ""
        property string tip: ""
        property bool active: false
        property int badge: 0
        signal clicked()

        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: 56
        Layout.preferredHeight: 56

        Rectangle {
            id: indicator
            anchors.centerIn: parent
            width: 40
            height: 36
            radius: Theme.shapeControl
            color: btn.active ? Theme.surfaceHigh
                              : (btnMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                                        : "transparent")
            Behavior on color { ColorAnimation { duration: Theme.motionShort3 } }
        }

        // One bookmark rule marks the current section.
        Rectangle {
            visible: btn.active
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: 20
            radius: 1.5
            color: Theme.zaloBlue
        }

        ZIcon {
            anchors.centerIn: parent
            name: btn.icon
            size: root.iconSize
            color: btn.active ? Theme.surfaceText : Theme.surfaceVariantText
        }

        Rectangle {
            visible: btn.badge > 0
            opacity: btn.badge > 0 ? 1.0 : 0.0
            Behavior on opacity { NumberAnimation { duration: Theme.motionShort3; easing.type: Theme.easingExpressive } }
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 8
            anchors.rightMargin: 4
            height: 18
            width: Math.max(18, badgeText.implicitWidth + 9)
            radius: height / 2
            color: Theme.error

            Text {
                id: badgeText
                anchors.centerIn: parent
                text: btn.badge > 99 ? "99+" : btn.badge
                color: Theme.errorText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.typeLabelSmall
                font.weight: Font.DemiBold
            }
        }

        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: btn.clicked()
        }

        ToolTip.visible: btnMouse.containsMouse && btn.tip.length > 0
        ToolTip.delay: 400
        ToolTip.text: btn.tip
    }

    component LabelFolder: Item {
        id: folder
        property int labelId: 0
        property string labelName: ""
        property color dot: "transparent"
        property bool active: false
        signal clicked()

        function initials(text: string): string {
            var t = (text || "").trim();
            if (typeof t.normalize === "function") t = t.normalize("NFC");
            if (t.length === 0) return "#";
            var words = t.split(/\s+/);
            if (words.length === 1) {
                return Array.from(words[0]).slice(0, 2).join("").toUpperCase();
            }
            var first = Array.from(words[0])[0] || "";
            var last = Array.from(words[words.length - 1])[0] || "";
            return (first + last).toUpperCase();
        }

        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: root.compact ? 40 : 44
        Layout.preferredHeight: root.compact ? 40 : 44

        Rectangle {
            id: folderDisc
            anchors.centerIn: parent
            width: root.compact ? 40 : 44
            height: width
            radius: width / 2
            color: folderMouse.containsMouse ? Theme.surfaceHighest : Theme.raised
            border.color: folder.active ? Theme.bloom : Theme.outlineVariant
            border.width: folder.active ? 2 : 1
            Behavior on color { ColorAnimation { duration: 140 } }

            Text {
                anchors.centerIn: parent
                width: folderDisc.width - 6
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: folder.initials(folder.labelName)
                textFormat: Text.PlainText
                color: Theme.surfaceText
                font.family: Theme.fontFamily
                font.pixelSize: Math.max(11, Math.floor(folderDisc.width * 0.34))
                font.weight: Font.Medium
            }

            Rectangle {
                anchors.bottom: parent.bottom
                anchors.bottomMargin: -2
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.horizontalCenterOffset: 10
                width: 10
                height: 10
                radius: 5
                color: Qt.rgba(folder.dot.r, folder.dot.g, folder.dot.b, 0.8)
                border.color: Theme.surface
                border.width: 2
            }
        }

        MouseArea {
            id: folderMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: folder.clicked()
        }

        ToolTip.visible: folderMouse.containsMouse
        ToolTip.delay: 400
        ToolTip.text: folder.labelName
    }

    component MenuRow: Rectangle {
        id: row
        property string icon: ""
        property string label: ""
        property bool danger: false
        property bool hasSubmenu: false
        signal triggered()

        Layout.fillWidth: true
        Layout.preferredHeight: 40
        radius: Theme.shapeControl
        color: rowMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : "transparent"
        Behavior on color { ColorAnimation { duration: 140 } }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 8
            spacing: 8

            ZIcon {
                visible: row.icon.length > 0
                name: row.icon
                size: 18
                color: row.danger ? Theme.error : Theme.surfaceVariantText
            }
            Text {
                Layout.fillWidth: true
                text: row.label
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: Theme.typeLabelLarge
                color: row.danger ? Theme.error : Theme.surfaceText
            }
            ZIcon {
                visible: row.hasSubmenu
                name: "chevron_right_small"
                size: 18
                color: Theme.surfaceVariantText
            }
        }

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: row.triggered()
        }
    }

    component MenuDivider: Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        Layout.topMargin: 4
        Layout.bottomMargin: 4
        color: Theme.outlineVariant
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 16
        anchors.bottomMargin: 16
        spacing: 2

        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.buttonSize
            Layout.preferredHeight: root.buttonSize
            Layout.bottomMargin: 16

            ZAvatar {
                anchors.centerIn: parent
                size: root.compact ? 36 : 44
                avatarUrl: ZaloClient.currentUserAvatar
                name: ZaloClient.currentUserName
                isOnline: ZaloClient.isConnected
                showStatusDot: true
            }

            MouseArea {
                id: avatarMouse
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                hoverEnabled: true
                onClicked: accountMenu.visible ? accountMenu.close() : accountMenu.open()
                onContainsMouseChanged: {
                    if (containsMouse) {
                        accountOpenTimer.restart();
                    } else {
                        accountOpenTimer.stop();
                        accountLeaveTimer.restart();
                    }
                }
            }
            Timer {
                id: accountOpenTimer
                interval: 180
                onTriggered: if (avatarMouse.containsMouse && !accountMenu.visible) accountMenu.open()
            }
            Timer {
                id: accountLeaveTimer
                interval: 220
                onTriggered: if (!avatarMouse.containsMouse && !accountMenuHover.hovered) accountMenu.close()
            }
            ToolTip.visible: avatarMouse.containsMouse && !accountMenu.visible && ZaloClient.currentUserName.length > 0
            ToolTip.delay: 400
            ToolTip.text: ZaloClient.currentUserName
        }

        RailButton {
            icon: "chat"
            tip: I18n.t("Tin nhắn", "Messages")
            active: root.currentTab === "messages" && (!root.foldersShown || ZaloClient.conversationModel.labelFilter === 0)
                    && !(ZaloClient.currentConversationId !== "" && ZaloClient.currentConversationId === ZaloClient.myCloudId)
            badge: ZaloClient.conversationModel.totalUnreadCount
            onClicked: {
                ZaloClient.openMessagesTab();
                if (root.foldersShown) ZaloClient.conversationModel.setLabelFilter(0);
            }
        }

        RailButton {
            icon: "my_docs"
            tip: I18n.t("My Documents", "My Documents")
            active: root.currentTab === "cloud" || (root.currentTab === "messages" && ZaloClient.currentConversationId !== "" && ZaloClient.currentConversationId === ZaloClient.myCloudId)
            onClicked: {
                ZaloClient.openMyCloud();
            }
        }

        RailButton {
            icon: "contacts"
            tip: I18n.t("Danh bạ", "Contacts")
            active: root.currentTab === "contacts"
            onClicked: {
                ZaloClient.setCurrentNavigationTab("contacts");
                ZaloClient.contactModel.setCategoryFilter("friends");
            }
        }

        RailButton {
            id: snipButton
            icon: "screenshot"
            tip: I18n.t("Chụp màn hình (Ctrl+Alt+S)", "Capture screenshot (Ctrl+Alt+S)")
            active: snipMenu.visible
            onClicked: {
                if (snipMenu.visible) {
                    snipMenu.close();
                } else {
                    snipMenu.open();
                }
            }
        }

        MenuDivider { visible: root.foldersShown; Layout.leftMargin: 12; Layout.rightMargin: 12 }

        Flickable {
            id: folderFlick
            visible: root.foldersShown
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: folderColumn.implicitHeight + 8
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickDeceleration: 6000
            maximumFlickVelocity: 2500
            ScrollBar.vertical: ScrollBar {
                id: folderScroll
                policy: ScrollBar.AsNeeded
                width: 4
                contentItem: Rectangle {
                    radius: 2
                    color: ThemeManager.railSelectedColor
                    opacity: folderScroll.pressed ? 0.9 : 0.5
                }
            }

            ColumnLayout {
                id: folderColumn
                y: 4
                width: parent.width
                spacing: 4
                Repeater {
                    model: ZaloClient.labels.labels
                    LabelFolder {
                        required property int id
                        required property string text
                        required property string color
                        labelId: id
                        labelName: text
                        dot: color
                        active: ZaloClient.currentNavigationTab === "messages" && ZaloClient.conversationModel.labelFilter === labelId
                        onClicked: {
                            ZaloClient.setCurrentNavigationTab("messages");
                            ZaloClient.conversationModel.setLabelFilter(labelId);
                        }
                    }
                }
            }
        }

        Item { visible: !root.foldersShown; Layout.fillHeight: true }

    }

    ZPopup {
        id: accountMenu
        objectName: "accountMenu"
        x: root.width + 6
        y: 12
        width: 260
        padding: 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.surfaceHigh
            radius: Theme.shapeLarge
            border.color: Theme.outlineVariant
            border.width: 1
        }

        contentItem: ColumnLayout {
            spacing: 2
            HoverHandler {
                id: accountMenuHover
                onHoveredChanged: if (!hovered) accountLeaveTimer.restart()
            }

                Text {
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    Layout.topMargin: 8
                    Layout.bottomMargin: 8
                    text: ZaloClient.currentUserName
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.typeTitleMedium
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                }

                MenuDivider {}

                MenuRow {
                    icon: "user"
                    label: I18n.t("Hồ sơ của bạn", "Profile")
                    onTriggered: { accountMenu.close(); ZaloClient.openUserProfile(); }
                }
                MenuRow {
                    icon: "refresh"
                    label: I18n.t("Đồng bộ từ điện thoại", "Sync from phone")
                    onTriggered: { accountMenu.close(); ZaloClient.openSettings("sync"); }
                }
                MenuRow {
                    icon: "settings"
                    label: I18n.t("Cài đặt", "Settings")
                    onTriggered: { accountMenu.close(); ZaloClient.openSettings("general"); }
                }
                MenuRow {
                    icon: "help"
                    label: I18n.t("Hỗ trợ", "Help")
                    onTriggered: { accountMenu.close(); ZaloClient.openExternalUrl(ApiConfig.value("url.help")); }
                }

                MenuDivider {}

                MenuRow {
                    icon: "logout"
                    label: I18n.t("Đăng xuất", "Log out")
                    danger: true
                    onTriggered: { accountMenu.close(); ZaloClient.logout(); }
                }
        }
    }

    ZPopup {
        id: snipMenu
        objectName: "snipMenu"
        x: root.width + 6
        y: Math.min(root.height - height - 12, Math.max(12, snipButton.y))
        width: 250
        padding: 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.surfaceHigh
            radius: Theme.shapeLarge
            border.color: Theme.outlineVariant
            border.width: 1
        }

        contentItem: ColumnLayout {
            spacing: 2

                Text {
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    Layout.topMargin: 4
                    Layout.bottomMargin: 4
                    text: I18n.t("Chụp màn hình", "Capture Screenshot")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.typeLabelLarge
                    font.weight: Font.Medium
                    color: Theme.surfaceVariantText
                }

                MenuDivider {}

                MenuRow {
                    icon: "snip"
                    label: I18n.t("Chụp kèm cửa sổ Zalo", "Capture with Zalo window")
                    onTriggered: {
                        snipMenu.close();
                        ZaloClient.requestScreenshot(false);
                    }
                }

                MenuRow {
                    icon: "snip"
                    label: I18n.t("Chụp không kèm Zalo (ẩn app)", "Capture without Zalo (hide app)")
                    onTriggered: {
                        snipMenu.close();
                        ZaloClient.requestScreenshot(true);
                    }
                }
        }
    }

}
