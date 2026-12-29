pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import Sen

// Bento home for "no conversation selected": greeting with real counts,
// pinned people, Search and New chat. No message text is shown here, and
// hidden chats are never counted (unreadChatCount/replyLater already
// exclude them; pinnedPeople excludes them too). The sync tile only
// appears while a phone sync is actually running (states 1-3).
Rectangle {
    id: root
    readonly property bool windowShowing: Window.window
                                           ? (Window.window.visible && Window.window.visibility !== Window.Minimized)
                                           : true
    color: Theme.panel
    radius: Theme.shapeExtraLarge
    border.color: Theme.pondBorder
    border.width: 1
    clip: true

    signal searchRequested()

    readonly property bool wide: width >= 680
    readonly property bool syncing: ZaloClient.mobileSyncState >= 1 && ZaloClient.mobileSyncState <= 3
    readonly property int unreadChats: ZaloClient.conversationModel.unreadChatCount
    readonly property int replyLaterCount: {
        var n = 0;
        var list = ZaloClient.replyLater;
        for (var i = 0; i < list.length; i++) {
            if (!ZaloClient.isConversationHidden(list[i].convId || "")) n += 1;
        }
        return n;
    }
    property var pinnedPeople: []

    function refreshPinned(): void {
        root.pinnedPeople = ZaloClient.conversationModel.pinnedPeople();
    }
    // Vietnamese names list the family name first; greet with given + middle names.
    function firstName(full: string): string {
        var t = (full || "").trim();
        if (t.length === 0) return "";
        var parts = t.split(/\s+/);
        var vietnamese = ZaloClient.appLanguage === "vi" || /[ĐđĂăÂâÊêÔôƠơƯư]|[\u1EA0-\u1EF9]/.test(t);
        if (vietnamese && parts.length > 1) return parts.slice(1).join(" ");
        return parts[0];
    }
    function greetingWord(): string {
        var h = new Date().getHours();
        if (h < 12) return I18n.t("Chào buổi sáng", "Good morning");
        if (h < 18) return I18n.t("Chào buổi chiều", "Good afternoon");
        return I18n.t("Chào buổi tối", "Good evening");
    }
    function syncStepText(): string {
        var status = (ZaloClient.mobileSyncStatus || "").trim();
        if (status.length === 0) {
            if (ZaloClient.mobileSyncState === 1)
                status = I18n.t("Đang chờ xác nhận trên điện thoại", "Waiting for confirmation on your phone");
            else if (ZaloClient.mobileSyncState === 2)
                status = I18n.t("Điện thoại đang chuẩn bị tin nhắn", "Your phone is preparing messages");
            else
                status = I18n.t("Đang lưu tin nhắn", "Saving messages");
        }
        return I18n.t("Bước %1 trên 3: %2", "Step %1 of 3: %2")
            .arg(ZaloClient.mobileSyncState).arg(status);
    }
    function summaryText(): string {
        var parts = [];
        if (root.unreadChats > 0)
            parts.push(I18n.t("%1 chưa đọc", "%1 unread").arg(root.unreadChats));
        if (root.replyLaterCount > 0)
            parts.push(I18n.t("%1 cần trả lời", "%1 to reply to").arg(root.replyLaterCount));
        if (parts.length === 0)
            return I18n.t("Không có gì chưa đọc", "You're all caught up");
        return parts.join(", ");
    }

    Component.onCompleted: root.refreshPinned()
    Connections {
        target: ZaloClient.conversationModel
        function onRowsInserted() { root.refreshPinned(); }
        function onRowsRemoved() { root.refreshPinned(); }
        function onRowsMoved() { root.refreshPinned(); }
        function onModelReset() { root.refreshPinned(); }
        function onDataChanged() { root.refreshPinned(); }
        function onFilterChanged() { root.refreshPinned(); }
        function onUnreadCountChanged() { root.refreshPinned(); }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, grid.implicitHeight + 48)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: contentHeight > height

        GridLayout {
            id: grid
            width: Math.max(0, Math.min(flick.width - 40, 940))
            x: Math.max(20, Math.floor((flick.width - width) / 2))
            y: Math.max(24, Math.floor((flick.height - implicitHeight) / 2))
            columns: root.wide ? 4 : 2
            columnSpacing: 12
            rowSpacing: 12

            // Greeting ------------------------------------------------------
            Rectangle {
                objectName: "welcomeGreetingTile"
                Layout.columnSpan: root.wide ? 2 : 2
                Layout.fillWidth: true
                Layout.preferredHeight: 178
                radius: Theme.shapeLarge
                border.color: Theme.pondBorder
                border.width: 1
                clip: true

                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: Theme.tertiaryContainer }
                        GradientStop { position: 1.0; color: Theme.surfaceContainer }
                    }
                }

                ColumnLayout {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 24
                    anchors.rightMargin: 24
                    spacing: 10

                    LotusBloom {
                        width: 36
                        height: 36
                        running: false
                    }

                    Text {
                        objectName: "welcomeGreeting"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: root.firstName(ZaloClient.currentUserName).length > 0
                              ? root.greetingWord() + " " + root.firstName(ZaloClient.currentUserName)
                              : root.greetingWord()
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: 26
                        font.weight: Font.DemiBold
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }

                    Text {
                        objectName: "welcomeSummary"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: root.summaryText()
                        color: Theme.surfaceVariantText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodyMedium
                        elide: Text.ElideRight
                    }
                }
            }

            // Unread chats --------------------------------------------------
            Rectangle {
                objectName: "welcomeUnreadTile"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 178
                radius: Theme.shapeLarge
                color: Theme.surfaceContainer
                border.color: Theme.pondBorder
                border.width: 1

                ColumnLayout {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 20
                    anchors.bottomMargin: 18
                    spacing: 2

                    Text {
                        objectName: "welcomeUnreadCount"
                        textFormat: Text.PlainText
                        text: String(root.unreadChats)
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: 40
                        font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Trò chuyện chưa đọc", "Unread chats")
                        color: Theme.surfaceVariantText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodySmall
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    hoverEnabled: true
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 350
                    ToolTip.text: I18n.t("Xem tin chưa đọc", "View unread chats")
                    onClicked: {
                        ZaloClient.conversationModel.setViewMode("normal");
                        ZaloClient.conversationModel.setCategoryFilter("unread");
                    }
                }
            }

            // Reply later -----------------------------------------------------
            Rectangle {
                objectName: "welcomeReplyTile"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 178
                radius: Theme.shapeLarge
                color: Theme.surfaceContainer
                border.color: Theme.pondBorder
                border.width: 1

                ColumnLayout {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 20
                    anchors.bottomMargin: 18
                    spacing: 2

                    Text {
                        objectName: "welcomeReplyCount"
                        textFormat: Text.PlainText
                        text: String(root.replyLaterCount)
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: 40
                        font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Trả lời sau", "Reply later")
                        color: Theme.surfaceVariantText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodySmall
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: root.replyLaterCount > 0
                    cursorShape: Qt.PointingHandCursor
                    hoverEnabled: true
                    ToolTip.visible: containsMouse && root.replyLaterCount > 0
                    ToolTip.delay: 350
                    ToolTip.text: I18n.t("Mở tin đã lưu", "Open saved message")
                    onClicked: {
                        var list = ZaloClient.replyLater;
                        for (var i = 0; i < list.length; i++) {
                            if (!ZaloClient.isConversationHidden(list[i].convId || "")) {
                                ZaloClient.openMessageFromSearch(list[i].convId, list[i].msgId);
                                break;
                            }
                        }
                    }
                }
            }

            // Phone sync (only while syncing) --------------------------------
            Rectangle {
                objectName: "welcomeSyncTile"
                visible: root.syncing
                Layout.columnSpan: 2
                Layout.fillWidth: true
                Layout.preferredHeight: 104
                radius: Theme.shapeLarge
                color: Theme.surfaceContainer
                border.color: Theme.pondBorder
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 8

                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Đồng bộ điện thoại", "Phone sync")
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeTitleSmall
                        font.weight: Font.Medium
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 5
                        radius: 3
                        color: Theme.surfaceHighest

                        Rectangle {
                            objectName: "welcomeSyncProgress"
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * Math.max(0, Math.min(1, ZaloClient.mobileSyncProgress / 100))
                            height: 5
                            radius: 3
                            color: Theme.bloom
                        }
                    }

                    Text {
                        objectName: "welcomeSyncStep"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: root.syncStepText()
                        color: Theme.surfaceVariantText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodySmall
                        elide: Text.ElideRight
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    hoverEnabled: true
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 350
                    ToolTip.text: I18n.t("Xem tiến trình đồng bộ", "View sync progress")
                    onClicked: ZaloClient.openSettings("sync")
                }
            }

            // Pinned people ---------------------------------------------------
            Rectangle {
                objectName: "welcomePinnedTile"
                visible: root.pinnedPeople.length > 0
                Layout.columnSpan: root.syncing ? 2 : (root.wide ? 4 : 2)
                Layout.fillWidth: true
                Layout.preferredHeight: 118
                radius: Theme.shapeLarge
                color: Theme.surfaceContainer
                border.color: Theme.pondBorder
                border.width: 1

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 10

                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Người đã ghim", "Pinned people")
                        color: Theme.surfaceVariantText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodySmall
                    }

                    RowLayout {
                        spacing: 18

                        Repeater {
                            model: root.pinnedPeople.slice(0, 4)
                            delegate: Item {
                                id: personCell
                                objectName: "welcomePinnedPerson"
                                required property var modelData
                                implicitWidth: personCol.implicitWidth
                                implicitHeight: personCol.implicitHeight

                                ColumnLayout {
                                    id: personCol
                                    anchors.fill: parent
                                    spacing: 4

                                    ZAvatar {
                                        Layout.alignment: Qt.AlignHCenter
                                        size: 48
                                        avatarUrl: personCell.modelData.avatar || ""
                                        name: personCell.modelData.name || ""
                                    }
                                    Text {
                                        Layout.alignment: Qt.AlignHCenter
                                        Layout.maximumWidth: 72
                                        textFormat: Text.PlainText
                                        text: root.firstName(personCell.modelData.name || "")
                                        color: Theme.surfaceText
                                        font.family: Theme.fontFamily
                                        font.pixelSize: Theme.typeBodySmall
                                        elide: Text.ElideRight
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: ZaloClient.selectConversation(personCell.modelData.id,
                                                                             personCell.modelData.name || "",
                                                                             personCell.modelData.avatar || "")
                                }
                            }
                        }

                        Text {
                            textFormat: Text.PlainText
                            visible: root.pinnedPeople.length > 4
                            text: I18n.t("+%1 nữa", "+%1 more").arg(root.pinnedPeople.length - 4)
                            color: Theme.surfaceVariantText
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeBodySmall
                        }
                    }
                }
            }

            // Search ------------------------------------------------------------
            Rectangle {
                objectName: "welcomeSearchTile"
                Layout.columnSpan: root.wide ? 2 : 1
                Layout.fillWidth: true
                Layout.preferredHeight: 96
                radius: Theme.shapeLarge
                color: Theme.surfaceContainer
                border.color: Theme.pondBorder
                border.width: 1

                ColumnLayout {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 20
                    anchors.bottomMargin: 16
                    spacing: 2

                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Tìm kiếm", "Search")
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeTitleSmall
                        font.weight: Font.Medium
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: ((ZaloClient.shortcuts.keys("chat.search")[0] || "Ctrl+K").replace("+", " "))
                        color: Theme.surfaceVariantText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodySmall
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.searchRequested()
                }
            }

            // New chat ----------------------------------------------------------
            Rectangle {
                objectName: "welcomeNewChatTile"
                Layout.columnSpan: root.wide ? 2 : 1
                Layout.fillWidth: true
                Layout.preferredHeight: 96
                radius: Theme.shapeLarge
                color: Theme.surfaceContainer
                border.color: Theme.pondBorder
                border.width: 1

                ColumnLayout {
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: 20
                    anchors.bottomMargin: 16
                    spacing: 2

                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Trò chuyện mới", "New chat")
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeTitleSmall
                        font.weight: Font.Medium
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Nhắn tin cho ai đó", "Message someone")
                        color: Theme.surfaceVariantText
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodySmall
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        ZaloClient.setCurrentNavigationTab("contacts");
                        ZaloClient.contactModel.setCategoryFilter("friends");
                    }
                }
            }
        }
    }
}
