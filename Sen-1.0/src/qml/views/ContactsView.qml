pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import Sen

Rectangle {
    id: root
    color: Theme.panel
    radius: Theme.shapeExtraLarge
    border.color: Theme.pondBorder
    border.width: 1
    clip: true

    readonly property string activeCategory: ZaloClient.contactModel.activeCategory
    readonly property bool compact: width < 620
    property string invitesTab: "received"
    readonly property bool showingSentRequests: root.activeCategory === "invites" && root.invitesTab === "sent"
    function listTitle(): string {
        if (root.activeCategory === "groups") return I18n.t("Nhóm", "Groups");
        if (root.activeCategory !== "invites") return I18n.t("Bạn bè", "Friends");
        if (root.invitesTab === "sent") return I18n.t("Đã gửi", "Sent");
        if (root.invitesTab === "group_invites") return I18n.t("Lời mời nhóm", "Group invites");
        if (root.invitesTab === "recommended") return I18n.t("Gợi ý kết bạn", "Recommended");
        return I18n.t("Lời mời đã nhận", "Received");
    }
    function listCount(): int {
        if (root.activeCategory === "invites") {
            if (root.invitesTab === "sent") return ZaloClient.sentFriendRequests.length;
            if (root.invitesTab === "group_invites") return ZaloClient.groupInvites.length;
            if (root.invitesTab === "recommended") return ZaloClient.friendRecommendations.length;
        }
        return ZaloClient.contactModel.count;
    }

    function hoverColor(): color {
        return (Theme.stateLayer(Theme.surfaceText, Theme.stateHover));
    }

    function subTabCount(k: string): int {
        if (k === "received") return ZaloClient.contactModel.inviteCount;
        if (k === "sent") return ZaloClient.sentFriendRequests.length;
        if (k === "group_invites") return ZaloClient.groupInvites.length;
        if (k === "recommended") return ZaloClient.friendRecommendations.length;
        return 0;
    }

    Connections {
        target: ZaloClient
        function onFriendRequestsOpened(): void {
            root.invitesTab = "received";
            ZaloClient.markFriendRequestsSeen();
        }
    }

    Component.onCompleted: {
        if (root.visible && root.activeCategory === "invites" && root.invitesTab === "received") {
            ZaloClient.markFriendRequestsSeen();
        }
    }

    onVisibleChanged: {
        if (root.visible && root.activeCategory === "invites" && root.invitesTab === "received") {
            ZaloClient.markFriendRequestsSeen();
        }
    }

    component CategoryItem: Rectangle {
        id: cat
        property string key: ""
        property string icon: ""
        property string label: ""
        property int count: 0
        property bool highlightBadge: false
        readonly property bool selected: root.activeCategory === key

        Layout.fillWidth: true
        implicitHeight: Math.max(Theme.dp(48), categoryRow.implicitHeight + Theme.dp(12))
        radius: Theme.shapeControl
        color: "transparent"

        Rectangle {
            anchors.fill: parent
            radius: cat.radius
            color: root.hoverColor()
            opacity: catMouse.containsMouse && !cat.selected ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 140 } }
        }
        Rectangle {
            anchors.fill: parent
            radius: cat.radius
            color: Theme.surfaceHigh
            opacity: cat.selected ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: 140 } }
        }

        Rectangle {
            visible: cat.selected
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: 22
            radius: 1.5
            color: Theme.zaloBlue
        }

        RowLayout {
            id: categoryRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 12

            ZIcon {
                name: cat.icon
                size: 20
                color: cat.selected ? Theme.surfaceText : Theme.surfaceVariantText
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: cat.label
                wrapMode: Text.WordWrap
                font.family: Theme.fontFamily
                font.pixelSize: 14
                font.weight: cat.selected ? Font.Medium : Font.Normal
                color: Theme.surfaceText
            }
            Text {
                textFormat: Text.PlainText
                text: cat.count
                visible: cat.count > 0 && !cat.highlightBadge
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceVariantText
            }
            Rectangle {
                visible: cat.count > 0 && cat.highlightBadge
                height: 20
                Layout.preferredWidth: Math.max(20, inviteCatBadgeText.implicitWidth + 10)
                Layout.preferredHeight: 20
                radius: height / 2
                color: Theme.badgeRed
                Text {
                    id: inviteCatBadgeText
                    textFormat: Text.PlainText
                    anchors.centerIn: parent
                    text: cat.count > 99 ? "99+" : String(cat.count)
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    color: Theme.textOnColor
                }
            }
        }

        MouseArea {
            id: catMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                ZaloClient.contactModel.setCategoryFilter(cat.key);
                if (cat.key === "invites") {
                    ZaloClient.markFriendRequestsSeen();
                    ZaloClient.refreshFriendRequests();
                }
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            visible: !root.compact
            Layout.preferredWidth: Theme.sidebarWidth
            Layout.minimumWidth: 260
            Layout.maximumWidth: 360
            Layout.fillHeight: true
            color: Theme.surface

            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: Theme.outlineVariant
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.rightMargin: 1
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 60
                    Layout.leftMargin: 12
                    Layout.rightMargin: 12
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 32
                        radius: Theme.shapeMedium
                        color: (Theme.stateLayer(Theme.surfaceText, Theme.stateHover))

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8

                            ZIcon { name: "search"; size: 14; color: Theme.surfaceVariantText }

                            Timer {
                                id: contactSearchDebounce
                                interval: 150
                                property string targetText: ""
                                onTriggered: ZaloClient.contactModel.setSearchFilter(contactSearchDebounce.targetText)
                            }

                            TextField {
                                id: contactSearch
                                Layout.fillWidth: true
                                background: null
                                padding: 0
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: Theme.surfaceText
                                placeholderText: I18n.t("Tìm kiếm", "Search")
                                placeholderTextColor: Theme.surfaceVariantText
                                onTextChanged: {
                                    contactSearchDebounce.targetText = text;
                                    if (text.length === 0) {
                                        contactSearchDebounce.stop()
                                        ZaloClient.contactModel.setSearchFilter("")
                                    } else {
                                        contactSearchDebounce.restart()
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 32
                        radius: Theme.shapeLarge
                        color: addMouse.containsMouse ? root.hoverColor() : ThemeManager.hoverClearColor
                        ZIcon { anchors.centerIn: parent; name: "user_add"; size: 18; color: Theme.surfaceText }
                        MouseArea {
                            id: addMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.openAddFriend()
                        }
                        ToolTip.visible: addMouse.containsMouse
                        ToolTip.delay: 400
                        ToolTip.text: I18n.t("Thêm bạn", "Add friend")
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    spacing: 2

                    CategoryItem {
                        key: "friends"
                        icon: "user"
                        label: I18n.t("Danh sách bạn bè", "Friends list")
                        count: ZaloClient.contactModel.friendCount
                    }
                    CategoryItem {
                        key: "groups"
                        icon: "contacts"
                        label: I18n.t("Danh sách nhóm và cộng đồng", "Joined groups and communities")
                        count: ZaloClient.contactModel.groupCount
                    }
                    CategoryItem {
                        key: "invites"
                        icon: "user_check"
                        label: I18n.t("Lời mời kết bạn", "Friend requests")
                        count: ZaloClient.contactModel.inviteCount
                        highlightBadge: ZaloClient.unreadFriendRequestCount > 0
                    }
                }

                Item { Layout.fillHeight: true }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: ThemeManager.chatBackgroundColor

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: Math.max(Theme.dp(64), headerRow.implicitHeight + Theme.dp(12))
                    color: Theme.surface

                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.outlineVariant
                    }

                    RowLayout {
                        id: headerRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 20
                        anchors.rightMargin: 12
                        spacing: 10

                        ZIcon {
                            name: root.activeCategory === "groups" ? "contacts" : "user"
                            size: 22
                            color: Theme.surfaceText
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: root.activeCategory === "groups" ? I18n.t("Danh sách nhóm và cộng đồng", "Joined groups and communities")
                                  : root.activeCategory === "invites" ? I18n.t("Lời mời kết bạn", "Friend requests")
                                  : I18n.t("Danh sách bạn bè", "Friends list")
                            wrapMode: Text.WordWrap
                            Layout.minimumWidth: Theme.dp(72)
                            font.family: Theme.fontFamily
                            font.pixelSize: 16
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }

                        Flow {
                            visible: root.compact
                            Layout.fillWidth: true
                            spacing: Theme.dp(4)
                            ListModel {
                                id: categoryChipModel
                                ListElement { key: "friends"; vi: "Bạn bè"; en: "Friends" }
                                ListElement { key: "groups"; vi: "Nhóm"; en: "Groups" }
                                ListElement { key: "invites"; vi: "Lời mời"; en: "Requests" }
                            }
                            Repeater {
                                model: categoryChipModel
                                Rectangle {
                                    id: chipItem
                                    required property string key
                                    required property string vi
                                    required property string en
                                    readonly property bool selected: root.activeCategory === chipItem.key
                                    readonly property bool showBadge: chipItem.key === "invites" && ZaloClient.unreadFriendRequestCount > 0
                                    width: chipRow.implicitWidth + Theme.dp(20)
                                    height: Theme.dp(28)
                                    radius: Theme.shapeSmall
                                    color: chipItem.selected ? Theme.surfaceHigh : root.hoverColor()
                                    Row {
                                        id: chipRow
                                        anchors.centerIn: parent
                                        spacing: 5
                                        Text {
                                            id: chipText
                                            anchors.verticalCenter: parent.verticalCenter
                                            textFormat: Text.PlainText
                                            text: chipItem.key === "invites" && !chipItem.showBadge && ZaloClient.contactModel.inviteCount > 0
                                                  ? I18n.t(chipItem.vi, chipItem.en) + " (" + ZaloClient.contactModel.inviteCount + ")"
                                                  : I18n.t(chipItem.vi, chipItem.en)
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            font.weight: chipItem.selected ? Font.Medium : Font.Normal
                                            color: Theme.surfaceText
                                        }
                                        Rectangle {
                                            visible: chipItem.showBadge
                                            anchors.verticalCenter: parent.verticalCenter
                                            height: 16
                                            width: Math.max(16, chipBadgeText.implicitWidth + 8)
                                            radius: 8
                                            color: Theme.badgeRed
                                            Text {
                                                id: chipBadgeText
                                                textFormat: Text.PlainText
                                                anchors.centerIn: parent
                                                text: ZaloClient.contactModel.inviteCount > 99 ? "99+" : String(ZaloClient.contactModel.inviteCount)
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 10
                                                font.weight: Font.DemiBold
                                                color: Theme.textOnColor
                                            }
                                        }
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            ZaloClient.contactModel.setCategoryFilter(chipItem.key);
                                            if (chipItem.key === "invites") {
                                                ZaloClient.markFriendRequestsSeen();
                                                ZaloClient.refreshFriendRequests();
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    Layout.leftMargin: 20
                    Layout.rightMargin: 20
                    spacing: 12

                    Text {
                        visible: root.activeCategory !== "invites"
                        textFormat: Text.PlainText
                        text: root.listTitle() + " (" + root.listCount() + ")"
                        Layout.maximumWidth: Theme.dp(140)
                        wrapMode: Text.WordWrap
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                    }

                    Flickable {
                        visible: root.activeCategory === "invites"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 30
                        clip: true
                        contentWidth: subTabsRow.implicitWidth
                        contentHeight: 30
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        interactive: contentWidth > width

                        Row {
                            id: subTabsRow
                            height: 28
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Repeater {
                                model: ListModel {
                                    ListElement { k: "received"; vi: "Đã nhận"; en: "Received" }
                                    ListElement { k: "sent"; vi: "Đã gửi"; en: "Sent" }
                                    ListElement { k: "group_invites"; vi: "Lời mời nhóm"; en: "Group invites" }
                                    ListElement { k: "recommended"; vi: "Gợi ý kết bạn"; en: "Recommended" }
                                }
                                Rectangle {
                                    id: subTabChip
                                    required property string k
                                    required property string vi
                                    required property string en
                                    readonly property bool on: root.invitesTab === subTabChip.k
                                    height: 28
                                    width: subTabText.implicitWidth + 20
                                    radius: Theme.shapeSmall
                                    color: subTabChip.on ? Theme.surfaceHigh : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                    Text {
                                        id: subTabText
                                        textFormat: Text.PlainText
                                        anchors.centerIn: parent
                                        text: I18n.t(subTabChip.vi, subTabChip.en) + " (" + root.subTabCount(subTabChip.k) + ")"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        font.weight: subTabChip.on ? Font.Medium : Font.Normal
                                        color: Theme.surfaceText
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.invitesTab = subTabChip.k;
                                            if (subTabChip.k === "received") {
                                                ZaloClient.markFriendRequestsSeen();
                                                ZaloClient.refreshFriendRequests();
                                            } else if (subTabChip.k === "sent") ZaloClient.refreshSentFriendRequests();
                                            else if (subTabChip.k === "group_invites") ZaloClient.refreshGroupInvites();
                                            else if (subTabChip.k === "recommended") ZaloClient.refreshFriendRecommendations();
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: root.activeCategory !== "invites" && !root.compact }
                    TextField {
                        visible: root.compact
                        Layout.preferredWidth: Math.min(200, root.width * 0.45)
                        Layout.preferredHeight: 32
                        placeholderText: I18n.t("Tìm kiếm", "Search")
                        placeholderTextColor: ThemeManager.placeholderColor
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        verticalAlignment: TextInput.AlignVCenter
                        leftPadding: 8
                        rightPadding: 8
                        background: Rectangle {
                            radius: Theme.shapeSmall
                            color: Theme.surfaceHigh
                            border.color: parent.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                            border.width: 1
                        }
                        onTextChanged: {
                            contactSearchDebounce.targetText = text;
                            if (text.length === 0) {
                                contactSearchDebounce.stop();
                                ZaloClient.contactModel.setSearchFilter("");
                            } else {
                                contactSearchDebounce.restart();
                            }
                        }
                    }
                }

                Rectangle {
                    id: pendingInvitesBanner
                    objectName: "pendingInvitesBanner"
                    visible: root.activeCategory === "friends" && ZaloClient.unreadFriendRequestCount > 0
                    Layout.fillWidth: true
                    Layout.leftMargin: 20
                    Layout.rightMargin: 20
                    Layout.bottomMargin: 8
                    implicitHeight: Math.max(44, pendingBannerRow.implicitHeight + 14)
                    radius: Theme.shapeMedium
                    color: Theme.zaloBlueLight

                    RowLayout {
                        id: pendingBannerRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 14
                        anchors.rightMargin: 10
                        spacing: 10

                        ZIcon {
                            name: "user_check"
                            size: 18
                            color: Theme.zaloBlueTonalText
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Bạn có %1 lời mời kết bạn đang chờ", "You have %1 pending friend request(s)").arg(ZaloClient.contactModel.inviteCount)
                            wrapMode: Text.WordWrap
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeBodyMedium
                            font.weight: Font.Medium
                            color: Theme.zaloBlueTonalText
                        }
                        ZButton {
                            variant: "tonal"
                            small: true
                            text: I18n.t("Xem lời mời", "View requests")
                            onClicked: {
                                root.invitesTab = "received";
                                ZaloClient.markFriendRequestsSeen();
                                ZaloClient.contactModel.setCategoryFilter("invites");
                                ZaloClient.refreshFriendRequests();
                            }
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    ListView {
                        id: sentList
                        visible: root.showingSentRequests
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        clip: true
                        spacing: 4
                        model: ZaloClient.sentFriendRequests
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Rectangle {
                            id: sentRow
                            required property string uid
                            required property string id
                            required property string name
                            required property string avatar
                            required property string message
                            width: sentList.width
                            height: 60
                            radius: Theme.shapeMedium
                            color: sentRowMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            MouseArea {
                                id: sentRowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if ((sentRow.uid || "").length > 0)
                                        ZaloClient.viewProfile(sentRow.uid);
                                }
                            }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 8
                                ZAvatar {
                                    Layout.preferredWidth: 40
                                    Layout.preferredHeight: 40
                                    size: 40
                                    avatarUrl: sentRow.avatar
                                    name: sentRow.name
                                    isOnline: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserOnline(sentRow.id || "")
                                    isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(sentRow.id || "")
                                    presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(sentRow.id || "") : ""
                                    showStatusDot: (sentRow.id || "").length > 0
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: sentRow.name
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                        color: Theme.surfaceText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: sentRow.message.length > 0
                                        id: sentMsgText
                                        text: ZaloClient.antiPeeking ? "" : ZaloClient.linkifyText(sentRow.message)
                                        textFormat: Text.StyledText
                                        linkColor: Theme.linkColor
                                        onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                        HoverHandler { cursorShape: sentMsgText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceVariantText
                                    }
                                }
                                Rectangle {
                                    Layout.preferredWidth: cancelReqText.implicitWidth + 20
                                    Layout.preferredHeight: 30
                                    radius: Theme.shapeSmall
                                    color: "transparent"
                                    border.color: Theme.outlineVariant
                                    border.width: 1
                                    Text {
                                        id: cancelReqText
                                        anchors.centerIn: parent
                                        text: I18n.t("Thu hồi", "Cancel")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.badgeRed
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: ZaloClient.cancelSentFriendRequest(sentRow.uid)
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 360)
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        visible: root.showingSentRequests && sentList.count === 0
                        text: I18n.t("Bạn chưa gửi lời mời kết bạn nào", "You haven't sent any friend requests")
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        color: Theme.surfaceVariantText
                    }

                    ListView {
                        id: contactsList
                        visible: !root.showingSentRequests && !(root.activeCategory === "invites" && (root.invitesTab === "group_invites" || root.invitesTab === "recommended"))
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        clip: true
                        model: ZaloClient.contactModel
                        boundsBehavior: Flickable.StopAtBounds

                        Connections {
                            target: ZaloClient.contactModel
                            function onFilterChanged(): void { contactsList.positionViewAtBeginning(); }
                        }
                        ScrollBar.vertical: ScrollBar {}
                        reuseItems: true
                        cacheBuffer: 160

                        section.property: "name"
                        section.criteria: ViewSection.FirstCharacter
                        section.delegate: Item {
                            id: sectionHost
                            required property string section
                            width: contactsList.width
                            height: root.activeCategory !== "invites" ? 32 : 0
                            clip: true

                            Text {
                                textFormat: Text.PlainText
                                visible: root.activeCategory !== "invites"
                                width: sectionHost.width
                                height: visible ? 32 : 0
                                leftPadding: 8
                                verticalAlignment: Text.AlignVCenter
                                text: visible ? sectionHost.section.toUpperCase() : ""
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: Theme.surfaceText
                            }
                        }

                        delegate: Rectangle {
                            id: contactRow
                            required property string id
                            required property string name
                            required property string avatarUrl
                            required property bool isGroup
                            required property int memberCount
                            required property bool isOnline
                            required property string category
                            required property string subtitle
                            property bool reusing: false
                            ListView.onPooled: contactRow.reusing = true
                            ListView.onReused: contactRow.reusing = false

                            width: contactsList.width
                            radius: Theme.shapeMedium
                            color: rowMouse.containsMouse ? root.hoverColor() : ThemeManager.hoverClearColor
                            Behavior on color { enabled: !contactRow.reusing; ColorAnimation { duration: 140 } }

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl)
                            }
                            readonly property bool isInvite: contactRow.category === "invites"
                            height: isInvite ? Math.max(76, contactRowLayout.implicitHeight + 16) : 64

                            RowLayout {
                                id: contactRowLayout
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 12

                                Item {
                                    Layout.preferredWidth: 44
                                    Layout.preferredHeight: 44

                                    ZAvatar {
                                        anchors.fill: parent
                                        size: 44
                                        avatarUrl: contactRow.avatarUrl || ""
                                        name: contactRow.name
                                        isGroup: contactRow.isGroup
                                        memberCount: contactRow.memberCount
                                        memberAvatars: contactRow.isGroup ? ZaloClient.groupComposite(contactRow.id, contactRow.memberCount) : []
                                        isOnline: contactRow.isOnline
                                        isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(contactRow.id)
                                        presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(contactRow.id) : ""
                                        showStatusDot: true
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: !contactRow.isGroup ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            if (!contactRow.isGroup) {
                                                ZaloClient.viewProfile(contactRow.id);
                                            } else {
                                                ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl);
                                            }
                                        }
                                        ToolTip.visible: containsMouse && !contactRow.isGroup
                                        ToolTip.text: I18n.t("Xem thông tin", "View profile")
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        Layout.fillWidth: true
                                        text: contactRow.name
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 14
                                        color: Theme.surfaceText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: contactRow.isInvite && (contactRow.subtitle || "").length > 0
                                        text: contactRow.subtitle || ""
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        maximumLineCount: 2
                                        wrapMode: Text.Wrap
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceVariantText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: contactRow.isGroup && contactRow.memberCount > 0
                                        textFormat: Text.PlainText
                                        text: contactRow.memberCount + I18n.t(" thành viên", " members")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceVariantText
                                    }
                                }

                                Row {
                                    visible: contactRow.isInvite
                                    spacing: 8
                                    Repeater {
                                        model: [ { accept: false, vi: "Từ chối", en: "Decline" },
                                                 { accept: true, vi: "Đồng ý", en: "Accept" } ]
                                        Rectangle {
                                            required property bool accept
                                            required property string vi
                                            required property string en
                                            width: inviteLabel.implicitWidth + 24
                                            height: 32
                                            radius: Theme.shapeControl
                                            color: accept ? (inviteMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlue)
                                                                    : (inviteMouse.containsMouse ? root.hoverColor() : (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)))
                                            Text {
                                                id: inviteLabel
                                                anchors.centerIn: parent
                                                text: I18n.t(vi, en)
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 12
                                                font.weight: Font.Medium
                                                color: accept ? "#FFFFFF" : Theme.surfaceText
                                            }
                                            MouseArea {
                                                id: inviteMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: accept ? ZaloClient.acceptFriendRequest(contactRow.id)
                                                                            : ZaloClient.rejectFriendRequest(contactRow.id)
                                            }
                                        }
                                    }
                                }

                                Row {
                                    visible: !contactRow.reusing && (rowMouse.containsMouse || actVoiceMouse.containsMouse || actVideoMouse.containsMouse || actChatMouse.containsMouse) && !contactRow.isInvite
                                    spacing: 4

                                    Rectangle {
                                        visible: contactRow.id !== ZaloClient.myCloudId
                                        width: 32
                                        height: 32
                                        radius: Theme.shapeControl
                                        color: actVoiceMouse.pressed ? Theme.secondaryContainer :
                                               (actVoiceMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                                        scale: actVoiceMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                                        ZIcon {
                                            anchors.centerIn: parent
                                            name: "phone"
                                            size: 16
                                            color: Theme.surfaceText
                                        }

                                        MouseArea {
                                            id: actVoiceMouse
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            hoverEnabled: true
                                            ToolTip.visible: containsMouse
                                            ToolTip.delay: 350
                                            ToolTip.text: contactRow.isGroup
                                                          ? I18n.t("Cuộc gọi thoại nhóm", "Group voice call")
                                                          : I18n.t("Cuộc gọi thoại", "Voice call")
                                            onClicked: {
                                                ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl);
                                                if (contactRow.isGroup) ZaloClient.startGroupCall(false);
                                                else ZaloClient.startVoiceCall();
                                            }
                                        }
                                    }

                                    Rectangle {
                                        visible: contactRow.id !== ZaloClient.myCloudId
                                        width: 32
                                        height: 32
                                        radius: Theme.shapeControl
                                        color: actVideoMouse.pressed ? Theme.secondaryContainer :
                                               (actVideoMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                                        scale: actVideoMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                                        ZIcon {
                                            anchors.centerIn: parent
                                            name: "video"
                                            size: 16
                                            color: Theme.surfaceText
                                        }

                                        MouseArea {
                                            id: actVideoMouse
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            hoverEnabled: true
                                            ToolTip.visible: containsMouse
                                            ToolTip.delay: 350
                                            ToolTip.text: contactRow.isGroup
                                                          ? I18n.t("Cuộc gọi video nhóm", "Group video call")
                                                          : I18n.t("Cuộc gọi video", "Video call")
                                            onClicked: {
                                                ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl);
                                                if (contactRow.isGroup) ZaloClient.startGroupCall(true);
                                                else ZaloClient.startVideoCall();
                                            }
                                        }
                                    }

                                    Rectangle {
                                        width: 32
                                        height: 32
                                        radius: Theme.shapeControl
                                        color: actChatMouse.pressed ? Theme.secondaryContainer :
                                               (actChatMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                                        scale: actChatMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                                        ZIcon {
                                            anchors.centerIn: parent
                                            name: "chat"
                                            size: 16
                                            color: Theme.surfaceText
                                        }

                                        MouseArea {
                                            id: actChatMouse
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            hoverEnabled: true
                                            ToolTip.visible: containsMouse
                                            ToolTip.delay: 350
                                            ToolTip.text: I18n.t("Nhắn tin", "Chat")
                                            onClicked: ZaloClient.openConversationWithContact(contactRow.id, contactRow.name, contactRow.avatarUrl)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    ListView {
                        id: groupInviteList
                        anchors.fill: parent
                        clip: true
                        visible: root.activeCategory === "invites" && root.invitesTab === "group_invites"
                        model: ZaloClient.groupInvites
                        delegate: Item {
                            id: grpInvRow
                            required property string groupId
                            required property string name
                            required property string avatar
                            required property string inviterName
                            required property int memberCount
                            readonly property string grpId: groupId || ""
                            readonly property string grpName: name || grpInvRow.grpId
                            readonly property string grpAvatar: avatar || ""
                            readonly property string inviterNameText: inviterName || ""
                            readonly property int grpMemberCount: memberCount || 0
                            width: groupInviteList.width
                            height: 68
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12
                                ZAvatar {
                                    size: 40
                                    avatarUrl: grpInvRow.grpAvatar
                                    name: grpInvRow.grpName
                                    isGroup: true
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: grpInvRow.grpName
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.weight: Font.Medium
                                        font.pixelSize: 13
                                        color: Theme.surfaceText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: (grpInvRow.inviterNameText.length > 0 ? I18n.t("Người mời: ", "Invited by: ") + grpInvRow.inviterNameText + " · " : "")
                                              + grpInvRow.grpMemberCount + " " + I18n.t("thành viên", "members")
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        color: Theme.surfaceVariantText
                                    }
                                }
                                ZButton {
                                    variant: "primary"
                                    text: I18n.t("Tham gia", "Join")
                                    onClicked: ZaloClient.joinGroupInvite(grpInvRow.grpId)
                                }
                                ZButton {
                                    variant: "danger"
                                    text: I18n.t("Xóa", "Delete")
                                    onClicked: ZaloClient.deleteGroupInvite(grpInvRow.grpId, false)
                                }
                            }
                        }
                    }

                    ListView {
                        id: recommList
                        anchors.fill: parent
                        clip: true
                        visible: root.activeCategory === "invites" && root.invitesTab === "recommended"
                        model: ZaloClient.friendRecommendations
                        delegate: Item {
                            id: recRow
                            required property string id
                            required property string name
                            required property string avatar
                            required property string message
                            required property bool isSent
                            readonly property string uid: id || ""
                            readonly property string userName: name || recRow.uid
                            readonly property string userAvatar: avatar || ""
                            readonly property string recMsg: message || ""
                            readonly property bool reqSent: !!isSent
                            width: recommList.width
                            height: 68
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 16
                                anchors.rightMargin: 16
                                spacing: 12
                                ZAvatar {
                                    size: 40
                                    avatarUrl: recRow.userAvatar
                                    name: recRow.userName
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: recRow.userName
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.weight: Font.Medium
                                        font.pixelSize: 13
                                        color: Theme.surfaceText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: recRow.recMsg.length > 0
                                        id: recMsgText
                                        text: ZaloClient.antiPeeking ? "" : ZaloClient.linkifyText(recRow.recMsg)
                                        textFormat: Text.StyledText
                                        linkColor: Theme.linkColor
                                        onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                        HoverHandler { cursorShape: recMsgText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        color: Theme.surfaceVariantText
                                    }
                                }
                                ZButton {
                                    variant: "primary"
                                    enabled: !recRow.reqSent
                                    text: recRow.reqSent ? I18n.t("Đã gửi", "Sent") : I18n.t("Kết bạn", "Add friend")
                                    onClicked: ZaloClient.sendFriendRequest(recRow.uid, I18n.t("Xin chào, kết bạn với mình nhé.", "Hi, let's connect on Zalo."))
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        id: inviteEmpty
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 360)
                        spacing: 8
                        readonly property bool groupTab: root.invitesTab === "group_invites"
                        visible: root.activeCategory === "invites"
                                 && ((inviteEmpty.groupTab && ZaloClient.groupInvites.length === 0)
                                     || (root.invitesTab === "recommended" && ZaloClient.friendRecommendations.length === 0))
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: inviteEmpty.groupTab ? I18n.t("Không có lời mời vào nhóm nào", "No group invitations")
                                                       : I18n.t("Chưa có gợi ý kết bạn", "No friend suggestions yet")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceVariantText
                        }
                        ZButton {
                            Layout.alignment: Qt.AlignHCenter
                            visible: ZaloClient.isLoggedIn
                            variant: "secondary"
                            text: I18n.t("Tải lại", "Reload")
                            onClicked: {
                                if (inviteEmpty.groupTab) ZaloClient.refreshGroupInvites();
                                else ZaloClient.refreshFriendRecommendations();
                            }
                        }
                    }

                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 360)
                        visible: !root.showingSentRequests && contactsList.count === 0 && !(root.activeCategory === "invites" && (root.invitesTab === "group_invites" || root.invitesTab === "recommended"))
                        spacing: 8

                        ZDelayedLoading {
                            id: syncLoader
                            Layout.alignment: Qt.AlignHCenter
                            loading: ZaloClient.isSyncing
                        }
                        Text {
                            visible: !ZaloClient.isSyncing || syncLoader.slow
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: ZaloClient.isSyncing ? I18n.t("Đang tải danh bạ...", "Loading contacts...")
                                : ZaloClient.contactModel.searchQuery.length > 0 ? I18n.t("Không tìm thấy kết quả phù hợp", "No matching results")
                                : root.activeCategory === "groups" ? I18n.t("Bạn chưa tham gia nhóm nào", "You haven't joined any groups")
                                : root.activeCategory === "invites" ? I18n.t("Không có lời mời kết bạn nào", "No friend requests")
                                : I18n.t("Danh bạ chưa có bạn bè", "No friends yet")
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            color: Theme.surfaceVariantText
                        }
                        Button {
                            id: reloadContactsBtn
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredHeight: 34
                            Layout.preferredWidth: 90
                            visible: !ZaloClient.isSyncing && ZaloClient.isLoggedIn && root.activeCategory !== "invites"
                            background: Rectangle {
                                radius: Theme.shapeSmall
                                color: reloadContactsBtn.pressed ? Theme.zaloBlueHover : (reloadContactsBtn.hovered ? Theme.zaloBlueHover : Theme.zaloBlue)
                                Behavior on color { ColorAnimation { duration: 120 } }
                            }
                            contentItem: Text {
                                text: I18n.t("Tải lại", "Reload")
                                color: "#FFFFFF"
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: {
                                ZaloClient.refreshContacts();
                                ZaloClient.refreshFriendRequests();
                            }
                        }
                    }
                }
            }
        }
    }
}
