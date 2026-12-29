pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Templates as T
import Sen

Item {
    id: root
    property var chat: null

    property var menuMessage: ({})
    property string pendingReportText: ""
    property bool menuCanReact: false
    property bool menuCanReply: false
    property bool menuCanForward: false
    property bool menuCanCopy: false
    property bool menuCanModerate: false

    property string reactionMsgId: ""
    property var reactionInfo: ({ total: 0, known: false, groups: [], people: [] })
    property string reactionTab: ""
    function openReactionDetails(msgId: string, anchor: Item): void {
        root.reactionMsgId = msgId;
        root.reactionTab = "";
        root.reactionInfo = ZaloClient.reactionDetails(msgId);
        reactionPopup.originItem = anchor;
        reactionPopup.open();
    }

    property bool reactionPickerOpen: false
    property string reactionPickerMsgId: ""
    function openReactionPicker(msgId: string): void {
        root.reactionPickerMsgId = msgId;
        messageMenu.close();
        root.reactionPickerOpen = true;
        reactionEmojiPopup.open();
    }

    property list<string> seenDetailsUids: []
    function openSeenDetails(uids: list<string>): void {
        root.seenDetailsUids = uids || [];
        seenPopup.open();
    }

    function placePopup(menu: Popup, px: real, py: real): void {
        const w = Math.max(menu.width, menu.implicitWidth);
        const h = Math.max(menu.height, menu.implicitHeight);
        const x = px + w > chat.width - 8 ? px - w : px;
        const y = py + h > chat.height - 8 ? py - h : py;
        menu.x = Math.max(8, Math.min(x, chat.width - w - 8));
        menu.y = Math.max(8, Math.min(y, chat.height - h - 8));
        menu.originPoint = Qt.point(px, py);
    }

    function openMessageMenu(item: Item, msg: var, mx: real, my: real): void {
        root.menuMessage = msg;
        const p = chat.mapFromItem(item, mx, my);
        root.placePopup(messageMenu, p.x, p.y);
        messageMenu.open();
    }

    ZOverlay {
        id: conversationInfoOverlay
        anchors.fill: parent
        z: 41
        open: ZaloClient.showConversationInfo
        scrimVisible: chat.infoOverlay
        scrimColor: "#000000"
        scrimOpacity: 0.25
        itemWidth: chat.infoPanelWidth
        alignRight: true
        itemObjectName: "conversationInfoPanel"
        sourceComponent: Component { ConversationInfoPanel {} }
        onDismissed: ZaloClient.showConversationInfo = false
    }

    property bool emojiPickerOpen: false
    property int emojiPickerTab: 0
    function openEmojiPicker(tab) {
        root.emojiPickerTab = tab !== undefined ? Number(tab) : 0;
        if (root.emojiPickerOpen) {
            if (emojiPickerLoader.item) emojiPickerLoader.item.tab = root.emojiPickerTab;
            root.preparePickerTab(root.emojiPickerTab);
        } else {
            root.emojiPickerOpen = true;
        }
    }
    function preparePickerTab(tab) {
        if (tab === 1) ZaloClient.stickers.load();
        else if (tab === 2 && ZaloClient.gifs.results.length === 0) ZaloClient.gifs.loadTrending();
    }
    onEmojiPickerOpenChanged: {
        if (emojiPickerOpen) {
            const p = chat.composerItem.mapToItem(chat, chat.composerItem.width - 48, chat.composerItem.height);
            emojiPopup.originPoint = p;
            emojiPopup.open();
        } else {
            emojiPopup.close();
        }
    }
    readonly property real emojiPopupWidth: Math.min(380, Math.max(0, chat.chatColumnItem.width - 32))
    readonly property real emojiPopupHeight: Math.min(420, Math.max(0, chat.composerItem.y - 24))
    ZPopup {
        id: emojiPopup
        parent: chat
        x: Math.max(10, chat.chatColumnItem.x + chat.chatColumnItem.width - emojiPopupWidth - 10)
        y: Math.max(16, chat.chatColumnItem.y + chat.composerItem.y - 10 - emojiPopupHeight)
        width: root.emojiPopupWidth
        height: root.emojiPopupHeight
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: root.emojiPickerOpen = false
        background: Item {}
        contentItem: Loader {
            id: emojiPickerLoader
            active: root.emojiPickerOpen
            anchors.fill: parent
            onLoaded: {
                if (item) item.tab = root.emojiPickerTab;
                root.preparePickerTab(root.emojiPickerTab);
            }
            source: active ? Qt.resolvedUrl("EmojiPickerPopup.qml") : ""
        }
    }
    Connections {
        target: emojiPickerLoader.item
        ignoreUnknownSignals: true
        function onEmojiSelected(emoji: string): void {
            chat.insertEmojiAtSelection(emoji);
        }
        function onTabChanged(): void {
            if (root.emojiPickerTab !== emojiPickerLoader.item.tab)
                root.emojiPickerTab = emojiPickerLoader.item.tab;
        }
        function onStickerSelected(sticker: var): void {
            ZaloClient.stickers.send(sticker);
            root.emojiPickerOpen = false;
            chat.focusComposer();
        }
        function onGifSelected(): void {
            root.emojiPickerOpen = false;
            chat.focusComposer();
        }
        function onCustomEmojiSelected(id: string): void {
            ZaloClient.sendCustomEmoji(id);
            root.emojiPickerOpen = false;
            chat.focusComposer();
        }
        function onAddCustomEmojiRequested(): void {
            customEmojiFileDialog.open();
        }
    }

    PinDetailHost {
            id: pinDetailHost
            popup: pinDetailPopup
            ZPopup {
                id: pinDetailPopup
                objectName: "pinDetailPopup"
                parent: T.Overlay.overlay
                onAboutToShow: {
                    pinDetailText.deselect();
                    pinDetailFlick.contentY = 0;
                }
                readonly property var detail: pinDetailHost.detail
                readonly property string fullText: pinDetailPopup.detail.text || ""
                readonly property var images: pinDetailPopup.detail.images || []
                readonly property string image: ZaloClient.brokenMediaRevision >= 0 ? pinDetailPopup.firstUsable(pinDetailPopup.images) : ""
                readonly property bool imageShown: pinDetailImage.status === Image.Ready && pinDetailImage.source.toString().length > 0
                function firstUsable(urls: var): string {
                    for (let i = 0; i < urls.length; ++i) {
                        if (!ZaloClient.isMediaBroken(urls[i])) return urls[i];
                    }
                    return "";
                }
                readonly property string href: pinDetailPopup.detail.href || ""
                focus: true
                anchors.centerIn: parent
                width: Math.min(chat.width - 32, 520)
                height: Math.min(chat.height - 60, pinDetailColumn.implicitHeight + 2 * padding)
                modal: true
                padding: 16
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle { color: Theme.surface; radius: Theme.shapeLarge; border.color: Theme.outlineVariant }
                contentItem: ColumnLayout {
                    id: pinDetailColumn
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ZIcon {
                            name: pinDetailPopup.detail.type === 3 ? "poll" : (pinDetailPopup.detail.type === 1 ? "file" : "chat")
                            size: 20
                            color: pinDetailPopup.detail.type === 3 ? Theme.onlineGreen
                                   : (pinDetailPopup.detail.type === 1 ? Theme.goldStar : Theme.zaloBlue)
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: pinDetailPopup.detail.type === 3 ? I18n.t("Bình chọn đã ghim", "Pinned poll")
                                  : (pinDetailPopup.detail.type === 1 ? I18n.t("Ghi chú đã ghim", "Pinned note")
                                                                      : I18n.t("Tin nhắn đã ghim", "Pinned message"))
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Rectangle {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            radius: Theme.shapeLarge
                            color: pinDetailClose.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "close"; size: 16; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: pinDetailClose
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Đóng", "Close")
                                onClicked: pinDetailPopup.close()
                            }
                        }
                    }
                    ZButton {
                        visible: pinDetailPopup.detail.type === 3 && Number(pinDetailPopup.detail.pollId || 0) > 0
                        Layout.fillWidth: true
                        variant: "tonal"
                        text: I18n.t("Xem bình chọn", "View poll")
                        onClicked: {
                            ZaloClient.openPollDialog(Number(pinDetailPopup.detail.pollId), ZaloClient.currentConversationId, false);
                            pinDetailPopup.close();
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: (pinDetailPopup.detail.senderName || "").length > 0
                        text: I18n.t("Người gửi: ", "From: ") + (pinDetailPopup.detail.senderName || "")
                        elide: Text.ElideRight
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    Item {
                        visible: pinDetailPopup.images.length > 0
                        Layout.preferredWidth: Math.min(pinDetailColumn.width, 360)
                        Layout.preferredHeight: pinDetailPopup.imageShown
                                                ? Math.min(240, pinDetailImage.implicitHeight * width / Math.max(1, pinDetailImage.implicitWidth))
                                                : 96
                        Rectangle {
                            anchors.fill: parent
                            visible: !pinDetailPopup.imageShown
                            radius: Theme.shapeMedium
                            color: Theme.mediaPlaceholder
                            Column {
                                anchors.centerIn: parent
                                spacing: 8
                                ZIcon {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    name: "image"
                                    size: 28
                                    color: Theme.surfaceVariantText
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    textFormat: Text.PlainText
                                    text: pinDetailImage.status === Image.Loading ? I18n.t("Đang tải ảnh…", "Loading picture…")
                                          : I18n.t("Ảnh không còn khả dụng · Bấm để thử lại", "Picture no longer available · Click to retry")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.surfaceVariantText
                                }
                            }
                        }
                        Image {
                            id: pinDetailImage
                            anchors.fill: parent
                            visible: pinDetailPopup.imageShown
                            source: pinDetailPopup.image.length > 0 ? MediaSource.toSource(pinDetailPopup.image) : ""
                            sourceSize.width: 720
                            fillMode: Image.PreserveAspectFit
                            horizontalAlignment: Image.AlignLeft
                            asynchronous: true
                            onStatusChanged: {
                                if (status !== Image.Error) return;
                                const failed = pinDetailPopup.image;
                                Qt.callLater(() => ZaloClient.markMediaBroken(failed));
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: pinDetailImage.status === Image.Loading ? Qt.BusyCursor : Qt.PointingHandCursor
                            onClicked: {
                                if (pinDetailPopup.imageShown)
                                    ZaloClient.openLink(pinDetailPopup.href.length > 0 ? pinDetailPopup.href : pinDetailPopup.image);
                                else if (pinDetailImage.status !== Image.Loading)
                                    for (let i = 0; i < pinDetailPopup.images.length; ++i) ZaloClient.retryMedia(pinDetailPopup.images[i]);
                            }
                        }
                    }
                    Flickable {
                        id: pinDetailFlick
                        visible: pinDetailPopup.fullText.length > 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: Math.min(pinDetailText.implicitHeight, 360)
                        contentWidth: width
                        contentHeight: pinDetailText.implicitHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: pinDetailFlick.contentHeight > pinDetailFlick.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                        TextEdit {
                            id: pinDetailText
                            width: pinDetailFlick.width - 8
                            text: "<style>a{color:" + Theme.linkColor + ";text-decoration:none}</style>" + ZaloClient.linkifyText(pinDetailPopup.fullText)
                            textFormat: TextEdit.RichText
                            onLinkActivated: function(link) { ZaloClient.openLink(link); }
                            HoverHandler { cursorShape: pinDetailText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor }
                            readOnly: true
                            selectByMouse: true
                            persistentSelection: true
                            wrapMode: TextEdit.Wrap
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            color: Theme.surfaceText
                            selectionColor: Theme.zaloBlue
                            selectedTextColor: Theme.textOnColor
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: pinDetailPopup.href.length > 0 && pinDetailPopup.href !== pinDetailPopup.fullText
                        textFormat: Text.PlainText
                        text: pinDetailPopup.href
                        elide: Text.ElideMiddle
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.underline: pinDetailLinkMouse.containsMouse
                        color: Theme.linkColor
                        MouseArea {
                            id: pinDetailLinkMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.openLink(pinDetailPopup.href)
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: pinDetailPopup.detail.local === false && (pinDetailPopup.detail.msgId || "").length > 0
                        textFormat: Text.PlainText
                        text: I18n.t("Tin nhắn gốc không có trong lịch sử đã tải; nội dung lấy từ danh sách ghim.",
                                     "The original message is not in the loaded history; the content comes from the pinboard.")
                        wrapMode: Text.Wrap
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        font.italic: true
                        color: Theme.surfaceVariantText
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ZButton {
                            variant: "secondary"
                            text: I18n.t("Bỏ ghim", "Unpin")
                            onClicked: { ZaloClient.pins.unpin(pinDetailPopup.detail.id); pinDetailPopup.close(); }
                        }
                        Item { Layout.fillWidth: true }
                        ZButton {
                            visible: pinDetailPopup.detail.local === true
                            variant: "secondary"
                            text: I18n.t("Xem trong chat", "Show in chat")
                            onClicked: {
                                if (chat.jumpToMessage(pinDetailPopup.detail.msgId || "", pinDetailPopup.detail.cliMsgId || "")) {
                                    pinDetailPopup.close();
                                    chat.collapsePinBar();
                                }
                            }
                        }
                        ZButton {
                            visible: pinDetailPopup.fullText.length > 0
                            variant: "primary"
                            text: pinDetailText.selectedText.length > 0 ? I18n.t("Sao chép đoạn chọn", "Copy selection")
                                                                         : I18n.t("Sao chép", "Copy")
                            onClicked: root.copyPinText(pinDetailText.selectedText.length > 0 ? pinDetailText.selectedText
                                                                                              : pinDetailPopup.fullText)
                        }
                    }
                }
            }
        }

    function openPinDetail(topicId: string): void {
        if (topicId.length === 0) return;
        pinDetailHost.topicId = "";
        pinDetailHost.topicId = topicId;
        pinDetailPopup.open();
    }

    function copyPinText(text: string): void {
        ZaloClient.copyText(text);
        ZaloClient.showNotice(I18n.t("Đã sao chép", "Copied"));
    }

    PinMenuHost {
            id: pinMenuHost
            popup: pinItemMenu
            ZPopup {
                id: pinItemMenu
                margins: 8
                readonly property var topic: pinMenuHost.topic
                readonly property int topicIndex: pinMenuHost.topicIndex
                width: 200
                padding: 8
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle { color: Theme.surface; radius: Theme.shapeMedium; border.color: Theme.outlineVariant }
                contentItem: ColumnLayout {
                    spacing: 2
                    ZMenuRow {
                        visible: (pinItemMenu.topic.msgId || "").length > 0
                        icon: "forward"
                        label: I18n.t("Xem trong chat", "Show in chat")
                        onTriggered: {
                            pinItemMenu.close();
                            if (chat.jumpToMessage(pinItemMenu.topic.msgId || "", pinItemMenu.topic.cliMsgId || ""))
                                chat.collapsePinBar();
                        }
                    }
                    ZMenuRow {
                        visible: (pinItemMenu.topic.title || "").length > 0
                        icon: "copy"
                        label: I18n.t("Sao chép", "Copy")
                        onTriggered: {
                            pinItemMenu.close();
                            root.copyPinText(ZaloClient.pins.detail(pinItemMenu.topic.id).text || pinItemMenu.topic.title);
                        }
                    }
                    ZMenuRow {
                        visible: pinItemMenu.topicIndex > 0
                        icon: "arrow_up"
                        label: I18n.t("Đưa lên đầu", "Pin to top")
                        onTriggered: { ZaloClient.pins.moveToTop(pinItemMenu.topic.id); pinItemMenu.close(); }
                    }
                    ZMenuRow {
                        icon: "pin"
                        danger: true
                        label: I18n.t("Bỏ ghim", "Unpin")
                        onTriggered: { ZaloClient.pins.unpin(pinItemMenu.topic.id); pinItemMenu.close(); }
                    }
                }
            }
        }

    function openPinMenu(topic: var, index: int, anchorItem: Item): void {
        pinMenuHost.topic = topic;
        pinMenuHost.topicIndex = index;
        const p = chat.mapFromItem(anchorItem, anchorItem.width, anchorItem.height);
        root.placePopup(pinItemMenu, p.x - Math.max(pinItemMenu.width, pinItemMenu.implicitWidth), p.y + 4);
        pinItemMenu.open();
    }

    ZPopup {
        id: reactionPopup
        focus: true
        anchors.centerIn: parent
        width: Math.min(chat.width - 32, 360)
        height: Math.min(chat.height - 60, 420)
        modal: true
        padding: 14
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { color: Theme.surface; radius: Theme.shapeLarge; border.color: Theme.outlineVariant }
        Connections {
            target: ZaloClient.messageModel
            enabled: reactionPopup.visible
            function onDataChanged() { root.reactionInfo = ZaloClient.reactionDetails(root.reactionMsgId); }
        }
        contentItem: ColumnLayout {
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: I18n.t("Cảm xúc", "Reactions")
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                }
                Rectangle {
                    width: 26
                    height: 26
                    radius: Theme.shapeLarge
                    color: reactionCloseMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.surfaceVariantText }
                    MouseArea {
                        id: reactionCloseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Đóng", "Close")
                        onClicked: reactionPopup.close()
                    }
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                visible: root.reactionInfo.known
                Repeater {
                    model: [{ emoji: "", count: root.reactionInfo.total }].concat(root.reactionInfo.groups)
                    Rectangle {
                        required property var modelData
                        readonly property bool active: root.reactionTab === modelData.emoji
                        height: 28
                        width: tabText.implicitWidth + 20
                        radius: Theme.shapeLarge
                        color: active ? Theme.secondaryContainer : (tabMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh)
                        Text {
                            id: tabText
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: (parent.modelData.emoji.length > 0 ? parent.modelData.emoji : I18n.t("Tất cả", "All")) + " " + parent.modelData.count
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: parent.active ? Font.Medium : Font.Normal
                            color: Theme.surfaceText
                        }
                        MouseArea { id: tabMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.reactionTab = parent.modelData.emoji }
                    }
                }
            }
            Text {
                visible: !root.reactionInfo.known
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: I18n.t("Chưa có danh sách người thả cảm xúc cho tin nhắn này (chỉ có với cảm xúc nhận được khi Sen đang chạy).",
                             "Who reacted is not known for this message (only reactions received while Sen is running).")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceVariantText
            }
            ListView {
                id: reactionList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: root.reactionInfo.people.filter(p => root.reactionTab.length === 0 || (p.perEmoji[root.reactionTab] || 0) > 0)
                delegate: Rectangle {
                    id: personRow
                    required property var modelData
                    width: reactionList.width
                    height: 46
                    radius: Theme.shapeMedium
                    color: personHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    HoverHandler { id: personHover }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8
                        ZAvatar { size: 34; avatarUrl: personRow.modelData.avatar; name: personRow.modelData.name }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: personRow.modelData.name + (personRow.modelData.isMe ? I18n.t(" (Bạn)", " (You)") : "")
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Normal
                            color: Theme.surfaceText
                            MouseArea {
                                anchors.fill: parent
                                enabled: !personRow.modelData.isMe
                                cursorShape: personRow.modelData.isMe ? Qt.ArrowCursor : Qt.PointingHandCursor
                                onClicked: { reactionPopup.close(); ZaloClient.viewProfile(personRow.modelData.uid); }
                            }
                        }
                        ZButton {
                            visible: personRow.modelData.isMe
                            variant: "secondary"
                            text: I18n.t("Gỡ", "Remove")
                            onClicked: ZaloClient.removeMyReaction(root.reactionMsgId)
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: root.reactionTab.length > 0
                                  ? root.reactionTab + " " + (personRow.modelData.perEmoji[root.reactionTab] || 0)
                                  : personRow.modelData.emojis + (personRow.modelData.count > 1 ? " " + personRow.modelData.count : "")
                            font.pixelSize: 14
                            color: Theme.surfaceVariantText
                        }
                    }
                }
            }
        }
    }

    ZPopup {
        id: seenPopup
        focus: true
        anchors.centerIn: parent
        width: Math.min(chat.width - 32, 340)
        height: Math.min(chat.height - 60, 400)
        modal: true
        padding: 14
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { color: Theme.surface; radius: Theme.shapeLarge; border.color: Theme.outlineVariant }
        contentItem: ColumnLayout {
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: I18n.t("Người đã xem (%1)", "Seen by (%1)").arg(root.seenDetailsUids.length)
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                }
                Rectangle {
                    width: 26
                    height: 26
                    radius: Theme.shapeLarge
                    color: seenCloseMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.surfaceVariantText }
                    MouseArea {
                        id: seenCloseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Đóng", "Close")
                        onClicked: seenPopup.close()
                    }
                }
            }
            ListView {
                id: seenList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: root.seenDetailsUids
                delegate: Rectangle {
                    id: seenPersonRow
                    required property string modelData
                    readonly property string uid: seenPersonRow.modelData
                    readonly property string name: ZaloClient.displayNameOf(uid) || uid
                    readonly property string avatar: ZaloClient.avatarOf(uid)
                    width: seenList.width
                    height: 46
                    radius: Theme.shapeMedium
                    color: seenPersonHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    HoverHandler { id: seenPersonHover }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8
                        ZAvatar {
                            size: 34
                            avatarUrl: seenPersonRow.avatar
                            name: seenPersonRow.name
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: seenPersonRow.name
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Normal
                            color: Theme.surfaceText
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            seenPopup.close();
                            ZaloClient.viewProfile(seenPersonRow.uid);
                        }
                    }
                }
            }
        }
    }

    ZPopup {
        id: messageMenu
        margins: 8
        width: Math.max(230, implicitContentWidth + leftPadding + rightPadding)
        padding: 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.surface
            radius: Theme.shapeMedium
            border.color: Theme.outlineVariant
        }

        readonly property string msgId: root.menuMessage.id || ""
        readonly property bool isServerMessage: ZaloClient.isServerMessageId(msgId)
        readonly property bool inMyDocs: ZaloClient.currentConversationId === ZaloClient.myCloudId
        readonly property bool canReact: root.menuCanReact
        readonly property bool canReply: root.menuCanReply
        readonly property bool canForward: root.menuCanForward
        readonly property bool canCopy: root.menuCanCopy
        readonly property bool canModerate: root.menuCanModerate

        contentItem: ColumnLayout {
            spacing: 2

            RowLayout {
                visible: messageMenu.isServerMessage && messageMenu.canReact
                Layout.fillWidth: true
                Layout.bottomMargin: 4
                spacing: 0

                Rectangle {
                    id: reactPrev
                    readonly property bool usable: !reactList.atXBeginning
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 32
                    radius: Theme.shapeMedium
                    color: reactPrevMouse.containsMouse && usable ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    opacity: usable ? 1.0 : 0.3
                    ZIcon { anchors.centerIn: parent; name: "chevron_left"; size: 16; color: Theme.surfaceVariantText }
                    MouseArea {
                        id: reactPrevMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: reactPrev.usable
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse && reactPrev.usable
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Cảm xúc trước", "Previous reactions")
                        onClicked: reactList.scrollBy(-3)
                    }
                }

                ListView {
                    id: reactList
                    Layout.preferredWidth: 6 * 34
                    Layout.preferredHeight: 32
                    orientation: ListView.Horizontal
                    clip: true
                    spacing: 2
                    boundsBehavior: Flickable.StopAtBounds
                    model: ZaloClient.reactionList()
                    function scrollBy(items: int): void {
                        const target = Math.max(0, Math.min(reactList.contentWidth - reactList.width,
                                                            reactList.contentX + items * 34));
                        reactScroll.to = target;
                        reactScroll.restart();
                    }
                    NumberAnimation { id: reactScroll; target: reactList; property: "contentX"; duration: 180; easing.type: Easing.OutCubic }
                    delegate: Rectangle {
                        id: reactItem
                        required property var modelData
                        width: 32
                        height: 32
                        radius: Theme.shapeLarge
                        color: reactMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                        Text { anchors.centerIn: parent; text: reactItem.modelData.emoji; font.pixelSize: 16 }
                        MouseArea {
                            id: reactMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { ZaloClient.reactToMessage(messageMenu.msgId, reactItem.modelData.key); messageMenu.close(); }
                        }
                    }
                }

                Rectangle {
                    id: reactMore
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    radius: Theme.shapeLarge
                    color: reactMoreMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: "plus"; size: 16; color: Theme.surfaceVariantText }
                    MouseArea {
                        id: reactMoreMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Thả cảm xúc khác", "React with another emoji")
                        onClicked: root.openReactionPicker(messageMenu.msgId)
                    }
                }

                Rectangle {
                    id: reactNext
                    readonly property bool usable: !reactList.atXEnd
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 32
                    radius: Theme.shapeMedium
                    color: reactNextMouse.containsMouse && usable ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    opacity: usable ? 1.0 : 0.3
                    ZIcon { anchors.centerIn: parent; name: "chevron_right"; size: 16; color: Theme.surfaceVariantText }
                    MouseArea {
                        id: reactNextMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: reactNext.usable
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse && reactNext.usable
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Cảm xúc tiếp theo", "More reactions")
                        onClicked: reactList.scrollBy(3)
                    }
                }
            }

            ZMenuRow {
                visible: root.menuMessage.messageType === "image" && (root.menuMessage.url || "").length > 0
                icon: "zoom_in"
                label: I18n.t("Xem ảnh", "View picture")
                onTriggered: { chat.openViewer(messageMenu.msgId); messageMenu.close(); }
            }
            ZMenuRow {
                visible: (root.menuMessage.messageType === "video"
                          || (root.menuMessage.messageType === "file"
                              && ZaloClient.isVideoFileName(root.menuMessage.text || root.menuMessage.url || "")))
                         && (root.menuMessage.url || "").length > 0
                icon: "play"
                label: I18n.t("Xem video", "Watch video")
                onTriggered: { chat.openViewer(messageMenu.msgId); messageMenu.close(); }
            }
            ZMenuRow {
                visible: root.menuMessage.messageType === "image" && (root.menuMessage.url || "").length > 0
                icon: "copy"
                label: I18n.t("Sao chép ảnh", "Copy picture")
                onTriggered: { ZaloClient.copyImage(root.menuMessage.url); messageMenu.close(); }
            }
            ZMenuRow {
                visible: root.menuMessage.messageType === "image" && (root.menuMessage.url || "").length > 0
                icon: "download"
                label: I18n.t("Lưu ảnh về máy", "Save picture")
                onTriggered: { saveImageDialog.open(); messageMenu.close(); }
            }
            ZMenuRow {
                objectName: "selectMessagesRow"
                visible: messageMenu.isServerMessage
                icon: "check"
                label: I18n.t("Chọn nhiều tin nhắn", "Select messages")
                onTriggered: { chat.enterSelection(messageMenu.msgId); messageMenu.close(); }
            }
            ZMenuRow {
                objectName: "saveFileAsRow"
                visible: (root.menuMessage.messageType === "file" || root.menuMessage.messageType === "video")
                         && (root.menuMessage.url || "").length > 0
                icon: "download"
                label: I18n.t("Lưu thành…", "Save as…")
                onTriggered: { saveFileDialog.open(); messageMenu.close(); }
            }
            ZMenuRow {
                objectName: "menuReplyRow"
                visible: messageMenu.canReply
                icon: "reply"
                label: I18n.t("Trả lời", "Reply")
                onTriggered: { ZaloClient.setReplyTarget(messageMenu.msgId); messageMenu.close(); chat.focusComposer(); }
            }
            ZMenuRow {
                visible: messageMenu.canCopy && (root.menuMessage.text || "").length > 0
                icon: "copy"
                label: I18n.t("Sao chép", "Copy")
                onTriggered: { ZaloClient.copyText(root.menuMessage.text); messageMenu.close(); }
            }
            ZMenuRow {
                objectName: "menuForwardRow"
                visible: messageMenu.canForward
                icon: "forward"
                label: I18n.t("Chuyển tiếp", "Forward")
                onTriggered: { ZaloClient.openForwardModal(messageMenu.msgId, root.menuMessage.text || ""); messageMenu.close(); }
            }
            ZMenuRow {
                id: pinMenuRow
                readonly property bool pinned: ZaloClient.pins.pins.length >= 0 && ZaloClient.pins.isPinned(messageMenu.msgId)
                visible: messageMenu.canReply || pinMenuRow.pinned
                icon: "pin"
                label: pinMenuRow.pinned ? I18n.t("Bỏ ghim tin nhắn", "Unpin message") : I18n.t("Ghim tin nhắn", "Pin message")
                onTriggered: {
                    if (pinMenuRow.pinned) ZaloClient.pins.unpinMessage(messageMenu.msgId);
                    else ZaloClient.pins.pinMessage(messageMenu.msgId);
                    messageMenu.close();
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                Layout.topMargin: 3
                Layout.bottomMargin: 3
                color: Theme.outlineVariant
                visible: messageMenu.isServerMessage
            }
            ZMenuRow {
                visible: messageMenu.isServerMessage && root.menuMessage.isMine === true && !messageMenu.inMyDocs
                         && ZaloClient.canRecall(messageMenu.msgId)
                icon: "undo"
                danger: true
                label: I18n.t("Thu hồi", "Recall")
                onTriggered: { ZaloClient.recallMessage(messageMenu.msgId); messageMenu.close(); }
            }
            ZMenuRow {
                visible: messageMenu.isServerMessage && root.menuMessage.isMine !== true
                icon: "shield"
                danger: true
                label: I18n.t("Báo cáo vi phạm", "Report abuse")
                onTriggered: {
                    root.pendingReportText = root.menuMessage.text || "";
                    messageMenu.close();
                    reportMessageConfirm.open();
                }
            }
            ZMenuRow {
                objectName: "deleteForEveryoneRow"
                visible: messageMenu.isServerMessage && messageMenu.canModerate && root.menuMessage.isMine !== true
                icon: "trash"
                danger: true
                label: I18n.t("Xóa với mọi người", "Delete for everyone")
                onTriggered: { deleteEveryoneDialog.msgId = messageMenu.msgId; messageMenu.close(); deleteEveryoneDialog.open(); }
            }
            ZMenuRow {
                visible: messageMenu.isServerMessage
                icon: "trash"
                danger: true
                label: messageMenu.inMyDocs ? I18n.t("Xóa tệp", "Delete file") : I18n.t("Xoá chỉ ở phía tôi", "Delete for me")
                onTriggered: { ZaloClient.deleteMessageForMe(messageMenu.msgId); messageMenu.close(); }
            }
        }
    }

    ZPopup {
        id: reactionEmojiPopup
        focus: true
        anchors.centerIn: parent
        width: Math.min(chat.width - 32, 340)
        height: Math.min(chat.height - 60, 400)
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: root.reactionPickerOpen = false
        background: Rectangle { color: Theme.surface; radius: Theme.shapeLarge; border.color: Theme.outlineVariant }
        contentItem: Loader {
            id: reactionEmojiLoader
            anchors.fill: parent
            active: root.reactionPickerOpen
            source: active ? Qt.resolvedUrl("EmojiPickerPopup.qml") : ""
            onLoaded: {
                if (item) {
                    item.reactionMode = true;
                    item.tab = 0;
                }
            }
        }
        Connections {
            target: reactionEmojiLoader.item
            ignoreUnknownSignals: true
            function onReactionSelected(emoji: string): void {
                ZaloClient.reactToMessage(root.reactionPickerMsgId, emoji);
                reactionEmojiPopup.close();
            }
        }
    }

    ZConfirmDialog {
        id: reportMessageConfirm
        danger: true
        title: I18n.t("Báo cáo tin nhắn này?", "Report this message?")
        message: I18n.t("Tin nhắn sẽ được gửi tới Zalo để xem xét.", "The message will be sent to Zalo for review.")
        okText: I18n.t("Báo cáo", "Report")
        onAccepted: ZaloClient.reportAbuse(ZaloClient.currentConversationId, ZaloClient.currentConversationIsGroup, 0, root.pendingReportText)
    }

    ZConfirmDialog {
        id: deleteEveryoneDialog
        objectName: "deleteEveryoneDialog"
        property string msgId: ""
        danger: true
        title: I18n.t("Xóa tin nhắn với mọi người?", "Delete for everyone?")
        okText: I18n.t("Xóa", "Delete")
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: I18n.t("Tin nhắn sẽ bị xóa khỏi nhóm với tất cả thành viên.", "The message is removed from the group for every member.")
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            color: ThemeManager.textColor
        }
        onAccepted: ZaloClient.deleteMessageForEveryone(deleteEveryoneDialog.msgId)
    }

    ZFilePicker {
        id: saveImageDialog
        title: I18n.t("Lưu ảnh", "Save picture")
        fileMode: ZFilePicker.SaveFile
        currentFile: ZaloClient.suggestedMediaSaveUrl(root.menuMessage.url || "")
        onAccepted: ZaloClient.saveMediaTo(root.menuMessage.url, selectedFile.toString())
    }

    ZFilePicker {
        id: saveFileDialog
        title: I18n.t("Lưu tệp", "Save file")
        fileMode: ZFilePicker.SaveFile
        currentFile: root.menuMessage.messageType === "file" && (root.menuMessage.text || "").length > 0
                     ? "file://" + ZaloClient.downloadDirectory + "/" + root.menuMessage.text
                     : ZaloClient.suggestedMediaSaveUrl(root.menuMessage.url || "")
        onAccepted: ZaloClient.saveMediaTo(root.menuMessage.url, selectedFile.toString())
    }

    // Kept outside the emoji popup on purpose: the system file dialog can take
    // focus and tear the popup down before its picker delivers the selection.
    ZFilePicker {
        id: customEmojiFileDialog
        title: I18n.t("Chọn ảnh làm emoji", "Choose an image for your emoji")
        fileMode: ZFilePicker.OpenFile
        nameFilters: ["Hình ảnh (*.png *.jpg *.jpeg *.gif *.webp *.heic *.heif *.avif *.bmp)",
                      "Tất cả các tệp (*.*)"]
        onAccepted: {
            if (selectedFiles.length === 0) return;
            ZaloClient.customEmojis.addFromFile(selectedFiles[0].toString());
        }
        onRejected: root.openEmojiPicker(4)
    }

    Connections {
        target: ZaloClient.customEmojis
        function onImported(): void {
            ZaloClient.notice(I18n.t("Đã thêm emoji vào trang Tự tạo.",
                                     "Emoji added to the Custom tab."));
            root.openEmojiPicker(4);
        }
        function onImportFailed(reason: string): void {
            ZaloClient.notice(reason);
            root.openEmojiPicker(4);
        }
    }
}
