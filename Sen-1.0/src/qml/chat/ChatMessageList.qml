import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Item {
    id: listRoot
    property var chat: null
    property alias list: messageList
    property alias pinBarItem: pinBar
    // Dropped files wait here until the user confirms sending them.
    property var dropPendingUrls: []
    function stageDroppedFiles(urls: var): void {
        const list = [];
        for (let i = 0; i < urls.length; ++i) list.push(String(urls[i]));
        if (list.length === 0) return;
        listRoot.dropPendingUrls = list;
        dropConfirmDialog.open();
    }
    function dropFileName(urlText: string): string {
        let p = urlText.replace(/^file:\/\//, "");
        try { p = decodeURIComponent(p); } catch (e) { }
        const parts = p.split("/");
        return parts.length > 0 ? parts[parts.length - 1] : p;
    }

    function dayLabel(ts: real): string {
        if (!ts || ts < 946684800000) return "";
        const d = new Date(ts);
        const today = new Date();
        today.setHours(0, 0, 0, 0);
        const day = new Date(d);
        day.setHours(0, 0, 0, 0);
        const diff = Math.round((today - day) / 86400000);
        if (diff === 0) return I18n.t("Hôm nay", "Today");
        if (diff === 1) return I18n.t("Hôm qua", "Yesterday");
        return Qt.formatDate(d, "dd/MM/yyyy");
    }

    property real floatingDateTs: -1
    function updateFloatingDate(distance: real): void {
        if (distance <= 48 || messageList.count === 0) {
            floatingDatePill.shown = false;
            return;
        }
        const viewTop = messageList.contentY + floatingDatePill.anchors.topMargin;
        const row = messageList.itemAt(messageList.width / 2, viewTop + floatingDatePill.height + 4);
        if (!row) return;
        const ts = row.ts || 0;
        if (ts !== listRoot.floatingDateTs) {
            const label = listRoot.dayLabel(ts);
            if (label.length === 0) return;
            listRoot.floatingDateTs = ts;
            floatingDatePill.label = label;
        }
        const separatorAtTop = row.dateSeparator && row.y >= viewTop - 8;
        floatingDatePill.shown = !separatorAtTop;
        floatingDateTimer.restart();
    }
    readonly property string rootSearchFocus: chat.searchFocusId.length > 0 ? chat.searchFocusId : ""
    Layout.fillWidth: true
    Layout.fillHeight: true
    clip: true

    Item {
        anchors.centerIn: parent
        visible: messageList.count === 0 && !ZaloClient.isLoadingHistory
        width: Math.min(parent.width - 40, 360)
        height: emptyCol.implicitHeight

        ColumnLayout {
            id: emptyCol
            anchors.centerIn: parent
            spacing: 12

            ZAvatar {
                Layout.alignment: Qt.AlignHCenter
                size: 72
                avatarUrl: ZaloClient.currentConversationAvatar
                name: ZaloClient.currentConversationName
                isOnline: ZaloClient.currentConversationIsOnline
                isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(ZaloClient.currentConversationId)
                presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(ZaloClient.currentConversationId) : ""
                isGroup: ZaloClient.currentConversationIsGroup
                memberCount: ZaloClient.currentConversationMemberCount
                memberAvatars: ZaloClient.currentConversationIsGroup ? ZaloClient.groupComposite(ZaloClient.currentConversationId, ZaloClient.currentConversationMemberCount) : []
                showStatusDot: false
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                textFormat: Text.PlainText
                text: ZaloClient.currentConversationName
                font.family: Theme.fontFamily
                font.weight: Font.Medium
                font.pixelSize: 16
                color: Theme.surfaceText
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                textFormat: Text.PlainText
                text: I18n.t("Chưa có tin nhắn nào trong cuộc trò chuyện này.", "No messages in this conversation yet.")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceVariantText
            }

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                width: Math.max(140, helloLabel.implicitWidth + 28)
                height: 36
                radius: Theme.shapeControl
                color: helloBtnMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlue

                Text {
                    id: helloLabel
                    anchors.centerIn: parent
                    text: I18n.t("Gửi lời chào", "Say hello")
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    color: Theme.primaryText
                }

                MouseArea {
                    id: helloBtnMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        ZaloClient.sendMessage("👋 Xin chào!");
                    }
                }
            }

        }
    }

    DropArea {
        id: dropArea
        anchors.fill: parent
        z: 50
        keys: ["text/uri-list", "text/plain"]
        onDropped: function(drop) {
            if (drop.hasUrls && drop.urls.length > 0) {
                const urls = [];
                for (let i = 0; i < drop.urls.length; ++i) urls.push(drop.urls[i].toString());
                listRoot.stageDroppedFiles(urls);
            } else if (drop.hasText && drop.text.length > 0) {
                chat.msgInput.insert(chat.msgInput.cursorPosition, drop.text);
                chat.focusComposer();
            }
            drop.acceptProposedAction();
        }
        Rectangle {
            visible: dropArea.containsDrag
            anchors.fill: parent
            anchors.margins: 8
            radius: Theme.shapeMedium
            color: Theme.dropOverlay
            opacity: 0.95
            border.width: 2
            border.color: Theme.zaloBlue
            Text {
                anchors.centerIn: parent
                text: I18n.t("Thả tệp, ảnh hoặc chữ vào đây để thêm vào tin nhắn", "Drop files, photos or text here to add them to your message")
                font.family: Theme.fontFamily
                font.pixelSize: 16
                font.weight: Font.Medium
                color: Theme.zaloBlue
            }
        }
    }

    ZConfirmDialog {
        id: dropConfirmDialog
        objectName: "dropConfirmDialog"
        title: I18n.t("Gửi tệp đã thả?", "Send dropped files?")
        okText: I18n.t("Gửi", "Send")
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: I18n.t("Các tệp sau sẽ được gửi trong cuộc trò chuyện này.",
                             "These files will be sent in this conversation.")
                font.family: Theme.fontFamily
                font.pixelSize: 13
                color: Theme.surfaceVariantText
            }
            Repeater {
                model: listRoot.dropPendingUrls
                delegate: Text {
                    required property var modelData
                    Layout.fillWidth: true
                    text: "•  " + listRoot.dropFileName(String(modelData))
                    elide: Text.ElideMiddle
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    color: Theme.surfaceText
                }
            }
        }
        onAccepted: {
            const urls = listRoot.dropPendingUrls;
            listRoot.dropPendingUrls = [];
            for (let i = 0; i < urls.length; ++i) ZaloClient.sendFile(String(urls[i]));
        }
        onRejected: listRoot.dropPendingUrls = []
        // No onClosed clear: accept() closes before emitting accepted().
    }

    Image {
        id: bgImage
        parent: messageList.parent
        z: -1
        anchors.fill: messageList
        clip: true
        visible: status === Image.Ready && ZaloClient.currentConversationBackground.length > 0
        opacity: ZaloClient.chatBackgroundOpacity
        source: ZaloClient.currentConversationBackground.length > 0
                ? "image://cover/" + encodeURIComponent(ZaloClient.currentConversationBackground) : ""
        sourceSize.width: 96
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        smooth: true
    }

    ChatJumpDownButton {
        id: jumpDownButton
        parent: messageList.parent
        z: 10
        anchors.right: messageList.right
        anchors.bottom: messageList.bottom
        anchors.rightMargin: 16
        anchors.bottomMargin: 14
        newCount: chat.newBelow
        shown: messageList.count > 0 && messageList.distanceToEnd > Math.max(160, messageList.height * 0.35)
        onClicked: chat.jumpToBottom()
    }

    ChatReactionJumpButton {
        id: reactionJumpButton
        parent: messageList.parent
        z: 10
        anchors.right: messageList.right
        anchors.bottom: messageList.bottom
        anchors.rightMargin: 16
        anchors.bottomMargin: jumpDownButton.shown ? 14 + jumpDownButton.height + 18 : 14
        count: ZaloClient.currentUnreadReactionCount
        emoji: ZaloClient.currentUnreadReactionIcon
        shown: messageList.count > 0 && ZaloClient.currentUnreadReactionCount > 0
        onClicked: chat.goToNextUnreadReaction()
    }

    ChatReactionJumpButton {
        id: mentionJumpButton
        objectName: "mentionJumpButton"
        parent: messageList.parent
        z: 10
        anchors.right: messageList.right
        anchors.bottom: messageList.bottom
        anchors.rightMargin: 16
        anchors.bottomMargin: (jumpDownButton.shown ? 14 + jumpDownButton.height + 18 : 14)
                              + (reactionJumpButton.shown ? reactionJumpButton.height + 12 : 0)
        count: ZaloClient.currentMentionIds.length
        emoji: "@"
        shown: messageList.count > 0 && ZaloClient.currentMentionIds.length > 0
        tipText: I18n.t("Tới tin nhắn có nhắc đến bạn", "Go to mentions of you")
        onClicked: {
            const id = ZaloClient.currentMentionIds[0];
            chat.jumpToMessage(id, "");
            ZaloClient.consumeMention(id);
        }
    }

    Rectangle {
        id: floatingDatePill
        objectName: "floatingDatePill"
        property string label: ""
        property bool shown: false
        parent: messageList.parent
        z: 5
        anchors.top: messageList.top
        anchors.topMargin: pinBar.visible ? 56 + 8 : 8
        anchors.horizontalCenter: messageList.horizontalCenter
        width: floatingDateText.implicitWidth + 20
        height: 22
        radius: 10
        color: Theme.timestampPill
        opacity: shown ? 1 : 0
        visible: opacity > 0 && label.length > 0
        Behavior on opacity { NumberAnimation { duration: 180 } }

        Text {
            id: floatingDateText
            anchors.centerIn: parent
            text: floatingDatePill.label
            textFormat: Text.PlainText
            color: "#FFFFFF"
            font.family: Theme.fontFamily
            font.pixelSize: 11
            font.weight: Font.Medium
        }

        Timer {
            id: floatingDateTimer
            interval: 1200
            onTriggered: floatingDatePill.shown = false
        }
    }

    Rectangle {
        id: pinBar
        objectName: "pinBar"
        parent: messageList.parent
        z: 11
        visible: ZaloClient.pins.pins.length > 0
        property bool expanded: false
        readonly property var topPin: ZaloClient.pins.pins.length > 0 ? ZaloClient.pins.pins[0] : ({})
        anchors.top: messageList.top
        anchors.topMargin: 12
        anchors.left: messageList.left
        anchors.leftMargin: 12
        anchors.right: messageList.right
        anchors.rightMargin: 12
        height: 44
        radius: Theme.shapeMedium
        color: Theme.raised
        onVisibleChanged: if (!visible) expanded = false
        PinTopicRow {
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.right: pinBarActions.left
            anchors.top: parent.top
            anchors.topMargin: 2
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 2
            topic: pinBar.topPin
            hoverable: false
            showMore: false
            onActivated: chat.openPinDetail(pinBar.topPin.id || "")
        }
        RowLayout {
            id: pinBarActions
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Rectangle {
                visible: ZaloClient.pins.pins.length > 1
                Layout.preferredHeight: 26
                Layout.preferredWidth: pinMoreLabel.implicitWidth + 34
                radius: 4
                border.color: Theme.outlineVariant
                color: pinMoreMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                Text {
                    id: pinMoreLabel
                    anchors.left: parent.left
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: I18n.t("+%1 ghim", "+%1 pins").arg(ZaloClient.pins.pins.length - 1)
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    font.weight: Font.Normal
                    color: Theme.surfaceText
                }
                ZIcon {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron_down"
                    size: 16
                    color: Theme.surfaceVariantText
                }
                MouseArea {
                    id: pinMoreMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: pinBar.expanded = true
                }
            }
            PinMoreButton {
                id: pinBarMore
                tip: I18n.t("Tùy chọn ghim", "Pinned options")
                onClicked: chat.openPinMenu(pinBar.topPin, 0, pinBarMore)
            }
        }
    }

    Rectangle {
        id: pinOverlay
        parent: messageList.parent
        z: 12
        anchors.fill: messageList
        visible: pinBar.visible && pinBar.expanded
        color: Qt.rgba(0, 0, 0, ThemeManager.isDarkMode ? 0.5 : 0.3)
        focus: visible
        onVisibleChanged: if (visible) forceActiveFocus()
        Keys.onEscapePressed: pinBar.expanded = false
        MouseArea {
            anchors.fill: parent
            onClicked: pinBar.expanded = false
            onWheel: function(wheel) { wheel.accepted = true }
        }
        Rectangle {
            id: pinPanel
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: Math.min(44 + pinPanelList.contentHeight + 8, parent.height * 0.7)
            color: Theme.surface
            MouseArea { anchors.fill: parent }
            ColumnLayout {
                anchors.fill: parent
                anchors.bottomMargin: 8
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    Layout.leftMargin: 16
                    Layout.rightMargin: 12
                    Text {
                        Layout.fillWidth: true
                        text: I18n.t("Danh sách ghim (%1)", "Pinboard (%1)").arg(ZaloClient.pins.pins.length)
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                    }
                    Rectangle {
                        Layout.preferredHeight: 28
                        Layout.preferredWidth: pinCollapseLabel.implicitWidth + 36
                        radius: 4
                        color: pinCollapseMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                        Text {
                            id: pinCollapseLabel
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: I18n.t("Thu gọn", "Collapse")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Normal
                            color: Theme.surfaceText
                        }
                        ZIcon {
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            name: "chevron_down"
                            rotation: 180
                            size: 16
                            color: Theme.surfaceVariantText
                        }
                        MouseArea {
                            id: pinCollapseMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: pinBar.expanded = false
                        }
                    }
                }
                ListView {
                    id: pinPanelList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    boundsBehavior: Flickable.StopAtBounds
                    model: ZaloClient.pins.pins
                    delegate: PinTopicRow {
                        id: pinPanelRow
                        required property var modelData
                        required property int index
                        width: pinPanelList.width
                        height: 56
                        topic: pinPanelRow.modelData
                        onActivated: chat.openPinDetail(pinPanelRow.modelData.id || "")
                        onMoreClicked: function(anchorItem) {
                            chat.openPinMenu(pinPanelRow.modelData, pinPanelRow.index, anchorItem);
                        }
                    }
                }
            }
        }
    }

    ListView {
        id: messageList
        objectName: "messageList"
        anchors.fill: parent
        clip: true
        model: ZaloClient.messageModel
        reuseItems: false
        highlightFollowsCurrentItem: false
        cacheBuffer: Math.round(Math.max(Theme.dp(600), height))
        // No list spacing: each row carries its own top/bottom padding
        // so grouped messages can sit tight (see ChatMessageRow height).
        spacing: 0
        topMargin: pinBar.visible ? 16 + 56 : 16
        bottomMargin: 20

        ScrollBar.vertical: ScrollBar {
            id: verticalScrollBar
            objectName: "messageScrollBar"
            policy: ScrollBar.AsNeeded
        }

        property bool autoScrolling: false
        property int lastCount: 0
        property int freshFrom: -1
        property int freshTo: -1
        property int freshRevision: 0
        function isFreshRow(i): bool {
            return freshRevision > 0 && freshFrom >= 0 && i >= freshFrom && i <= freshTo;
        }
        function clearFresh(): void {
            freshFrom = -1;
            freshTo = -1;
            freshRevision++;
        }
        function scrollToEnd(): void {
            messageList.autoScrolling = true;
            messageList.positionViewAtEnd();
            const end = messageList.originY + messageList.contentHeight + messageList.bottomMargin - messageList.height;
            if (end > messageList.contentY) messageList.contentY = end;
            messageList.autoScrolling = false;
            messageList.stickToBottom = true;
            messageList.endReached = true;
        }

        property bool stickToBottom: true
        property bool endReached: false
        property int countBeforeReset: 0
        readonly property real distanceToEnd: Math.max(0, originY + contentHeight + bottomMargin - height - contentY)
        property real lastContentY: 0
        property bool resetting: false
        onContentYChanged: {
            const previous = lastContentY;
            lastContentY = contentY;
            if (autoScrolling || resetting || count === 0) return;
            const distance = Math.max(0, originY + contentHeight + bottomMargin - height - contentY);
            listRoot.updateFloatingDate(distance);
            if (distance <= 2) endReached = true;
            if (contentY < previous - 0.5 && distance > 2 && endReached) stickToBottom = false;
            else if (distance <= 2 || (contentY > previous + 0.5 && distance < 48)) stickToBottom = true;
        }
        onAtYEndChanged: if (atYEnd) chat.newBelow = 0
        onCountChanged: {
            const now = count;
            const previous = lastCount;
            lastCount = now;
            if (now < previous) clearFresh();
            else if (!resetting && previous > 0 && now > previous && stickToBottom && now - previous <= 24) {
                freshFrom = previous;
                freshTo = now - 1;
                freshRevision++;
                freshTimer.restart();
            }
            if (stickToBottom) Qt.callLater(chat.followEndIfSticky);
        }
        Timer {
            id: freshTimer
            interval: Theme.motionStandard + 140
            repeat: false
            onTriggered: messageList.clearFresh()
        }
        onContentHeightChanged: {
            if (stickToBottom && !moving) Qt.callLater(chat.followEndIfSticky);
        }
        onHeightChanged: {
            if (stickToBottom || distanceToEnd < 48) {
                messageList.scrollToEnd();
            }
        }
        onAtYBeginningChanged: {
            if (atYBeginning && count > 0 && !stickToBottom && !ZaloClient.isLoadingHistory
                    && !ZaloClient.historyExhausted) {
                ZaloClient.loadOlderMessages();
            }
        }
        Connections {
            target: ZaloClient.messageModel
            function onIncomingAppended(count: int) {
                if (!messageList.stickToBottom) chat.newBelow += count;
            }
            function onModelAboutToBeReset() {
                messageList.countBeforeReset = messageList.count;
                messageList.resetting = true;
            }
            function onModelReset() {
                Qt.callLater(() => { messageList.resetting = false; });
                const added = messageList.count - messageList.countBeforeReset;
                if (!messageList.stickToBottom && added > 0 && messageList.countBeforeReset > 0) {
                    Qt.callLater(() => {
                        if (!messageList.stickToBottom) messageList.positionViewAtIndex(added, ListView.Beginning);
                    });
                }
            }
        }

        header: Item {
            width: messageList.width
            height: ZaloClient.isLoadingHistory ? Math.max(36, historyPlaceholder.implicitHeight) : 0
            LotusBloom {
                anchors.centerIn: parent
                width: 24
                height: 24
                visible: ZaloClient.isLoadingHistory && !historyPlaceholder.slow
                running: visible && chat.visible && chat.windowShowing
            }
            ZDelayedLoading {
                id: historyPlaceholder
                objectName: "historyPlaceholder"
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width - 48, 560)
                loading: ZaloClient.isLoadingHistory
                skeletonRows: 3
            }
        }

        delegate: ChatMessageRow {
            listWidth: messageList.width
            searchFocusId: rootSearchFocus.length > 0 ? rootSearchFocus : chat.foundMsgId
            flashMsgId: chat.flashMsgId
            fresh: messageList.freshRevision > 0 && messageList.isFreshRow(index)
            selectionMode: chat.selectionMode
            selected: chat.selectionMode && chat.selectedIds.indexOf(msgId) >= 0
            onSelectionToggled: (id) => chat.toggleSelected(id)
            onFocusComposerRequested: chat.focusComposer()
            onOpenMessageMenuRequested: (item, msg, mx, my) => chat.openMessageMenu(item, msg, mx, my)
            onOpenReactionDetailsRequested: (msgId, anchor) => chat.openReactionDetails(msgId, anchor)
            onOpenReactionPickerRequested: (msgId) => chat.openReactionPicker(msgId)
            onOpenSeenDetailsRequested: (uids) => chat.openSeenDetails(uids)
            onOpenViewerRequested: (msgId) => chat.openViewer(msgId)
            onJumpToMessageRequested: (msgId, cliMsgId) => chat.jumpToMessage(msgId, cliMsgId)
        }
    }

    Rectangle {
        id: typingIndicatorPill
        objectName: "typingPill"
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.leftMargin: 16
        anchors.bottomMargin: 3
        implicitWidth: typingRow.implicitWidth + 20
        width: implicitWidth
        height: 22
        radius: 11
        color: Theme.surface
        border.color: Theme.outlineVariant
        border.width: 1
        z: 10

        readonly property bool isPartnerTyping: ZaloClient.currentConversationIsTyping
        visible: opacity > 0
        opacity: isPartnerTyping ? 1.0 : 0.0
        Behavior on opacity { NumberAnimation { duration: 180 } }

        RowLayout {
            id: typingRow
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 12
            spacing: 4

            Row {
                spacing: 4
                Layout.alignment: Qt.AlignVCenter

                Repeater {
                    model: 3
                    Rectangle {
                        id: dot
                        required property int index
                        readonly property int dotIndex: index
                        width: 4
                        height: 4
                        radius: 2
                        color: Theme.zaloBlue

                    }
                }
            }

            Text {
                textFormat: Text.PlainText
                text: ZaloClient.currentConversationStatus.length > 0 ? ZaloClient.currentConversationStatus : I18n.t("Đang soạn tin...", "Typing...")
                font.family: Theme.fontFamily
                font.pixelSize: 11
                font.italic: true
                color: Theme.zaloBlue
            }
        }
    }

}
