import QtQuick
import QtQuick.Effects
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen
import "../widgets/MediaSource.js" as MediaSource

Item {

    required property real listWidth
    required property string searchFocusId
    required property string flashMsgId
    required property int index
    required property bool fresh

    signal focusComposerRequested()
    signal openMessageMenuRequested(Item item, var msg, real mx, real my)
    signal openReactionDetailsRequested(string msgId, Item anchor)
    signal openReactionPickerRequested(string msgId)
    signal openSeenDetailsRequested(var uids)
    signal openViewerRequested(string msgId)
    signal jumpToMessageRequested(string msgId, string cliMsgId)
    signal selectionToggled(string msgId)
    property bool selectionMode: false
    property bool selected: false

    function dateLabel(ts: real): string {
        if (!ts || ts < 946684800000) return "";
        const d = new Date(ts);
        const today = new Date();
        today.setHours(0, 0, 0, 0);
        const day = new Date(d);
        day.setHours(0, 0, 0, 0);
        const diff = Math.round((today - day) / 86400000);
        const hm = Qt.formatTime(d, "HH:mm");
        if (diff === 0) return hm + " " + I18n.t("Hôm nay", "Today");
        if (diff === 1) return hm + " " + I18n.t("Hôm qua", "Yesterday");
        return hm + " " + Qt.formatDate(d, "dd/MM/yyyy");
    }

    function fullTimestamp(ts: real, fallback: string): string {
        if (ts && ts >= 946684800000) {
            const d = new Date(ts);
            return Qt.formatTime(d, "HH:mm:ss") + " " + Qt.formatDate(d, "dd/MM/yyyy");
        }
        return fallback || "";
    }

    function fileSizeText(bytes: real): string {
        if (!bytes || bytes <= 0) return I18n.t("Tệp đính kèm", "Attachment");
        if (bytes < 1024) return bytes + " B";
        if (bytes < 1048576) return (bytes / 1024).toFixed(1) + " KB";
        if (bytes < 1073741824) return (bytes / 1048576).toFixed(1) + " MB";
        return (bytes / 1073741824).toFixed(2) + " GB";
    }

    function fileColor(ext: string): color {
        if (ext === "doc" || ext === "docx") return "#2B579A";
        if (ext === "xls" || ext === "xlsx" || ext === "csv") return "#217346";
        if (ext === "ppt" || ext === "pptx") return "#D24726";
        if (ext === "pdf") return "#E2574C";
        if (ext === "gif" || ext === "jpg" || ext === "jpeg" || ext === "png" || ext === "svg" || ext === "webp") return "#2E9E6B";
        if (ext === "zip" || ext === "rar" || ext === "7z" || ext === "tar" || ext === "gz") return "#8E6E53";
        if (ext === "m4a" || ext === "mp4" || ext === "mov" || ext === "avi" || ext === "mkv") return "#7E57C2";
        if (ext === "mp3" || ext === "mpg" || ext === "wav" || ext === "flac") return "#EC407A";
        if (ext === "txt" || ext === "log" || ext === "md") return "#607D8B";
        return "#8A94A6";
    }

    function isSingleEmojiText(t: string): bool {
        return ZaloClient.emojis.isSingleEmojiText(t || "");
    }

    function statusLabel(status: string): string {
        if (status === "sending") return I18n.t("Đang gửi", "Sending");
        if (status === "seen") return I18n.t("Đã xem", "Seen");
        if (status === "failed") return I18n.t("Gửi lỗi", "Failed");
        return I18n.t("Đã gửi", "Sent");
    }

    function seenTooltipText(seenUids: var): string {
        if (!seenUids || seenUids.length === 0) return "";
        const names = [];
        for (let i = 0; i < seenUids.length; ++i) {
            const uid = seenUids[i];
            const name = ZaloClient.displayNameOf(uid);
            names.push(name && name.length > 0 ? name : uid);
        }
        return I18n.t("Đã xem: ", "Seen by: ") + names.join(", ");
    }
    id: msgRow
    objectName: "messageRow"
    width: msgRow.listWidth
    visible: !msgRow.inMediaRun
    opacity: 1
    property bool _risePlayed: false
    property bool quickReactBarOpen: false
    transform: Translate { id: riseTranslate; y: 0 }

    function playRise(): void {
        if (!fresh || _risePlayed) return;
        _risePlayed = true;
        if (Theme.reduceMotion) {
            riseTranslate.y = 0;
            msgRow.opacity = 1;
            return;
        }
        riseTranslate.y = 10;
        msgRow.opacity = 0;
        riseAnim.restart();
    }
    function resetRise(): void {
        riseAnim.stop();
        _risePlayed = false;
        riseTranslate.y = 0;
        msgRow.opacity = 1;
    }
    onFreshChanged: {
        if (fresh) playRise();
        else resetRise();
    }
    Component.onCompleted: if (fresh) playRise()
    ParallelAnimation {
        id: riseAnim
        NumberAnimation {
            target: riseTranslate; property: "y"; from: 10; to: 0
            duration: Theme.motionStandard; easing.type: Theme.easingStandard
        }
        NumberAnimation {
            target: msgRow; property: "opacity"; from: 0; to: 1
            duration: Theme.motionFast; easing.type: Theme.easingStandard
        }
    }
    // Tight spacing inside a group (the list itself has no spacing); the
    // avatar slot above is always reserved, so grouped bubbles keep one indent.
    height: msgRow.inMediaRun ? 0 : rowCol.implicitHeight + (msgRow.lastInGroup ? 20 : 4)
    readonly property bool inViewport: {
        const lv = msgRow.ListView.view;
        return !lv || (msgRow.y + msgRow.height >= lv.contentY && msgRow.y <= lv.contentY + lv.height);
    }
    readonly property bool unseenReactionShown: msgRow.isMine && msgRow.visible && msgRow.inViewport
                                               && msgRow.Window.active
                                               && ZaloClient.currentUnreadReactionIds.indexOf(msgRow.msgId) >= 0
    onUnseenReactionShownChanged: {
        if (!unseenReactionShown) return;
        const seenId = msgRow.msgId;
        Qt.callLater(function() { ZaloClient.markReactionsSeen(seenId); });
    }

    required property string messageType
    required property bool isMine
    required property string text
    required property string quoteText
    required property string msgId
    required property string href
    required property string mediaUrl
    required property var mediaRun
    required property bool dateSeparator
    required property bool firstInGroup
    required property bool inMediaRun
    required property bool isRecalled
    required property bool lastInGroup
    required property bool showStatus
    required property bool unreadMarker
    required property string quoteMsgId
    required property string quoteSender
    required property string reaction
    required property string richText
    required property int jumboEmojiSize
    required property string senderAvatar
    required property string senderId
    required property string senderName
    required property string status
    required property string time
    required property real fileSize
    required property real ts
    required property list<string> seenUids
    required property var extra
    required property var pollData
    required property bool pollCard
    required property bool canReact
    required property bool canReply
    required property bool canForward
    required property bool hasMenu

    property bool reusing: false
    readonly property bool isLocal: msgRow.msgId.startsWith("local-")
    ListView.onPooled: msgRow.reusing = true
    ListView.onReused: {
        msgRow.reusing = false;
        msgText.deselect();
        riseAnim.stop();
        _risePlayed = false;
        riseTranslate.y = 0;
        msgRow.opacity = 1;
        msgRow.quickReactBarOpen = false;
        flashRect.opacity = 0;
        if (flashRect.flashing) flashBlink.restart();
    }

    readonly property bool mine: isMine
    readonly property bool isPhoto: messageType === "image" || messageType === "video"
    readonly property bool isSticker: messageType === "sticker"
    readonly property bool runHead: mediaRun.length > 1
    readonly property bool isFile: messageType === "file"
    readonly property bool isSystem: messageType === "system"
    readonly property bool isEcard: messageType === "ecard"
    readonly property bool isLink: messageType === "link"
    readonly property bool isVoice: messageType === "voice"
    readonly property bool isCall: messageType === "call"
    readonly property bool isPoll: messageType === "poll"
    readonly property bool isContactCard: messageType === "card"
    readonly property bool isLocation: messageType === "location"
    readonly property bool isBankCard: messageType === "bankcard"
    readonly property bool hasCard: isFile || isLink || isVoice || isCall || isContactCard || isLocation
                                    || isBankCard
    // A caption that is purely a device file path (e.g. /storage/emulated/...)
    // is picker noise, not a message — hide it; real captions stay.
    readonly property bool captionIsDevicePath: isPhoto && /^\/storage\/emulated\/\S+$/.test(text.trim())
    readonly property bool isSingleEmoji: !hasCard && !isPhoto && !isSticker && !isRecalled && isSingleEmojiText(text)
    readonly property bool isJumboEmoji: jumboEmojiSize > 0 && !hasCard && !isRecalled && quoteMsgId.length === 0 && quoteText.length === 0
    readonly property bool bubbleless: (isPhoto && (text.length === 0 || captionIsDevicePath) && quoteText.length === 0) || isSticker || isSingleEmoji || isJumboEmoji
    readonly property bool bareText: !hasCard
    readonly property real maxBubble: Math.min(560, Math.max(msgRow.listWidth * 0.7, Math.min(msgRow.listWidth - 112, 420)))
    readonly property bool isSearchHit: msgRow.searchFocusId.length > 0 && msgId === msgRow.searchFocusId
    readonly property var menuInfo: ({ id: msgRow.msgId, text: msgRow.text, isMine: msgRow.isMine,
                                       messageType: msgRow.messageType,
                                       url: msgRow.href.length > 0 ? msgRow.href : msgRow.mediaUrl })

    HoverHandler { id: rowHover }

    Rectangle {
        anchors.fill: parent
        z: -1
        radius: Theme.shapeSmall
        visible: msgRow.selectionMode && msgRow.selected
        color: ThemeManager.selectedColor
    }

    MouseArea {
        objectName: "selectionOverlay"
        anchors.fill: parent
        z: 50
        visible: msgRow.selectionMode && msgRow.hasMenu && !msgRow.isLocal
        cursorShape: Qt.PointingHandCursor
        onClicked: msgRow.selectionToggled(msgRow.msgId)
        Rectangle {
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            height: 18
            radius: 9
            color: msgRow.selected ? Theme.zaloBlue : ThemeManager.surfaceColor
            border.color: msgRow.selected ? Theme.zaloBlue : ThemeManager.borderColor
            border.width: 1
            ZIcon { anchors.centerIn: parent; visible: msgRow.selected; name: "check"; size: 12; color: "#FFFFFF" }
        }
    }

    Rectangle {
        id: flashRect
        objectName: "messageFlash"
        readonly property bool flashing: msgRow.flashMsgId.length > 0 && msgRow.msgId === msgRow.flashMsgId
        anchors.fill: parent
        z: -1
        radius: Theme.shapeSmall
        color: Theme.zaloBlueLight
        opacity: 0
        onFlashingChanged: if (flashRect.flashing && !msgRow.reusing) flashBlink.restart()
        Component.onCompleted: if (flashRect.flashing) flashBlink.restart()
        SequentialAnimation {
            id: flashBlink
            NumberAnimation { target: flashRect; property: "opacity"; to: 0.75; duration: 180; easing.type: Easing.OutQuad }
            PauseAnimation { duration: 180 }
            NumberAnimation { target: flashRect; property: "opacity"; to: 0; duration: 420; easing.type: Easing.InQuad }
        }
    }

    ColumnLayout {
        id: rowCol
        width: parent.width
        spacing: 4

        Loader {
            active: msgRow.dateSeparator
            visible: active
            Layout.fillWidth: true
            Layout.topMargin: 8
            sourceComponent: Item {
                implicitHeight: 22
                Text {
                    id: dateText
                    objectName: "dateDividerText"
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: msgRow.dateLabel(msgRow.ts)
                    color: Theme.surfaceVariantText
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                }
            }
        }

        Loader {
            active: msgRow.unreadMarker
            visible: active
            Layout.fillWidth: true
            Layout.topMargin: 4
            sourceComponent: ChatUnreadBar {
            }
        }

        Text {
            id: systemNoticeText
            visible: msgRow.isSystem
            Layout.fillWidth: true
            Layout.leftMargin: 40
            Layout.rightMargin: 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: systemLinkMouse.enabled ? msgRow.text : ZaloClient.linkifyText(msgRow.text)
            textFormat: systemLinkMouse.enabled ? Text.PlainText : Text.StyledText
            linkColor: Theme.linkColor
            onLinkActivated: function(link) { ZaloClient.openLink(link); }
            HoverHandler { cursorShape: systemNoticeText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
            font.family: Theme.fontFamily
            font.pixelSize: 12
            font.underline: systemLinkMouse.enabled && systemLinkMouse.containsMouse
            color: systemLinkMouse.enabled ? Theme.linkColor : Theme.surfaceVariantText

            MouseArea {
                id: systemLinkMouse
                anchors.fill: parent
                enabled: msgRow.isSystem && !!msgRow.extra.reminderEventId
                hoverEnabled: true
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: ZaloClient.showConversationInfo = true
            }
        }

        Loader {
            active: msgRow.isEcard
            visible: active
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            sourceComponent: Rectangle {
                id: ecardCard
                readonly property bool suggest: msgRow.extra.suggestStickers === true
                readonly property var stickers: (msgRow.extra.stickers && msgRow.extra.stickers.length > 0)
                                                ? msgRow.extra.stickers
                                                : (ecardCard.suggest ? ZaloClient.stickers.birthdayStickers : [])
                readonly property string desc: ecardCard.suggest && ecardCard.stickers.length === 0 ? "" : (msgRow.extra.desc || "")
                implicitWidth: Math.min(340, msgRow.listWidth - 48)
                implicitHeight: ecardCol.implicitHeight + 24
                radius: Theme.shapeLarge
                color: Theme.surface
                border.color: Theme.outlineVariant
                border.width: 1
                function prefetch(): void {
                    if (ecardCard.suggest) ZaloClient.stickers.loadBirthdayStickers();
                    else if (ecardCard.stickers.length > 0) ZaloClient.prefetchStickers(ecardCard.stickers);
                }
                Component.onCompleted: ecardCard.prefetch()
                onStickersChanged: if (!ecardCard.suggest && ecardCard.stickers.length > 0) ZaloClient.prefetchStickers(ecardCard.stickers)

                ColumnLayout {
                    id: ecardCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    spacing: 8

                    ZAvatar {
                        Layout.alignment: Qt.AlignHCenter
                        size: 56
                        avatarUrl: msgRow.senderAvatar
                        name: msgRow.senderName
                        isOnline: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserOnline(msgRow.senderId)
                            isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(msgRow.senderId)
                        presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(msgRow.senderId) : ""
                        showStatusDot: msgRow.senderId.length > 0
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: msgRow.text
                        textFormat: Text.PlainText
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                    }

                    Text {
                        id: ecardDescText
                        visible: ecardCard.desc.length > 0
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: ZaloClient.linkifyText(ecardCard.desc)
                        textFormat: Text.StyledText
                        linkColor: Theme.linkColor
                        onLinkActivated: function(link) { ZaloClient.openLink(link); }
                        HoverHandler { cursorShape: ecardDescText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }

                    ListView {
                        id: ecardStickers
                        visible: ecardCard.stickers.length > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: 64
                        orientation: ListView.Horizontal
                        spacing: 8
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: ecardCard.stickers
                        delegate: Rectangle {
                            id: ecardSticker
                            required property var modelData
                            width: 64
                            height: 64
                            radius: Theme.shapeMedium
                            color: ecardStickerMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            Image {
                                anchors.fill: parent
                                anchors.margins: 4
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                source: ZaloClient.stickerRevision >= 0 ? ZaloClient.stickerThumb(ecardSticker.modelData.id) : ""
                            }
                            MouseArea {
                                id: ecardStickerMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.sendStickerItem(Number(ecardSticker.modelData.id), Number(ecardSticker.modelData.cateId),
                                                                      Number(ecardSticker.modelData.type))
                            }
                        }
                    }
                }
            }
        }

        Loader {
            active: msgRow.isPoll && !msgRow.isRecalled
            visible: active
            Layout.fillWidth: true
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            sourceComponent: ChatPollBlock {
                isMine: msgRow.isMine
                senderName: msgRow.senderName
                pollData: msgRow.pollData
                extra: msgRow.extra
                showCard: msgRow.pollCard
                question: msgRow.text
                availableWidth: msgRow.listWidth
            }
        }

        RowLayout {
            id: bubbleRow
            visible: !msgRow.isSystem && !msgRow.isEcard && !msgRow.isPoll
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.leftMargin: 16
                Layout.alignment: Qt.AlignTop
                implicitWidth: 32
                // Width is always reserved (same indent for grouped bubbles);
                // height collapses when no avatar is shown so it does not
                // pad grouped rows taller than their content.
                implicitHeight: msgRow.firstInGroup ? 32 : 0
                Loader {
                    anchors.fill: parent
                    active: msgRow.firstInGroup
                    sourceComponent: Item {
                        ZAvatar {
                            anchors.fill: parent
                            size: 32
                            avatarUrl: (msgRow.senderAvatar && msgRow.senderAvatar.length > 0)
                                       ? msgRow.senderAvatar
                                       : (msgRow.mine ? ZaloClient.currentUserAvatar
                                                      : (ZaloClient.currentConversationIsGroup ? "" : ZaloClient.currentConversationAvatar))
                            name: (msgRow.senderName && msgRow.senderName.length > 0) ? msgRow.senderName
                                  : (msgRow.mine ? ZaloClient.currentUserName
                                                 : (ZaloClient.currentConversationIsGroup ? "" : ZaloClient.currentConversationName))
                            isOnline: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserOnline(msgRow.senderId)
                            isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(msgRow.senderId)
                            presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(msgRow.senderId) : ""
                            showStatusDot: msgRow.senderId.length > 0
                        }
                        MouseArea {
                            visible: msgRow.senderId.length > 0
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.viewProfile(msgRow.senderId)
                        }
                    }
                }
            }

            ColumnLayout {
                id: contentCol
                Layout.alignment: Qt.AlignTop
                Layout.maximumWidth: msgRow.maxBubble
                // Anti-peeking blurs and dims the bubble; it is only readable
                // while the cursor is directly over the message/attachment.
                // Shader blur needs a hardware renderer; near-invisible on software.
                HoverHandler { id: bubbleHover }
                readonly property bool peekHidden: ZaloClient.antiPeeking && !bubbleHover.hovered
                opacity: (peekHidden && ZaloClient.rendererBackend === "software") ? 0.03 : 1.0
                Behavior on opacity { NumberAnimation { duration: 120 } }
                layer.enabled: peekHidden && ZaloClient.rendererBackend !== "software"
                layer.effect: MultiEffect {
                    blurEnabled: true
                    blur: 1.0
                    blurMax: 64
                    brightness: -0.48
                }
                spacing: 0

                Rectangle {
                    objectName: "urgencyLabel"
                    readonly property int urgency: msgRow.extra.urgency ? msgRow.extra.urgency : 0
                    visible: urgency > 0
                    Layout.alignment: msgRow.mine ? Qt.AlignRight : Qt.AlignLeft
                    Layout.bottomMargin: 4
                    implicitWidth: urgencyText.implicitWidth + 12
                    implicitHeight: 18
                    radius: 9
                    color: urgency === 2 ? Theme.badgeRed : "#F59E0B"
                    Text {
                        id: urgencyText
                        anchors.centerIn: parent
                        text: parent.urgency === 2 ? I18n.t("Khẩn cấp", "Urgent") : I18n.t("Quan trọng", "Important")
                        font.family: Theme.fontFamily
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        color: "#FFFFFF"
                    }
                }

                RowLayout {
                    id: senderNameText
                    visible: msgRow.firstInGroup
                             && (msgRow.mine || msgRow.senderName.length > 0 || (msgRow.senderId.length > 0 && msgRow.senderId !== "system")
                                 || !ZaloClient.currentConversationIsGroup)
                    Layout.bottomMargin: 4
                    spacing: 6

                    Text {
                        text: msgRow.mine ? I18n.t("Bạn", "You")
                              : (msgRow.senderName.length > 0 ? msgRow.senderName
                              : (ZaloClient.currentConversationIsGroup ? I18n.t("Người dùng Zalo", "Zalo user")
                                                                       : ZaloClient.currentConversationName))
                        textFormat: Text.PlainText
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: msgRow.mine ? Theme.bloom
                             : (senderNameMouse.containsMouse ? Theme.linkColor : Theme.surfaceText)
                        elide: Text.ElideRight

                        MouseArea {
                            id: senderNameMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: { if (msgRow.senderId.length > 0) ZaloClient.viewProfile(msgRow.senderId); }
                        }
                    }

                    Text {
                        visible: msgRow.ts >= 946684800000
                        text: Qt.formatTime(new Date(msgRow.ts), "HH:mm")
                        textFormat: Text.PlainText
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                        MouseArea {
                            id: timeHoverArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.ArrowCursor
                        }
                        ToolTip.visible: timeHoverArea.containsMouse
                        ToolTip.delay: 300
                        ToolTip.text: msgRow.fullTimestamp(msgRow.ts, Qt.formatTime(new Date(msgRow.ts), "HH:mm"))
                    }
                }

                Loader {
                    id: emojiLoader
                    active: msgRow.isSingleEmoji
                    visible: active
                    Layout.alignment: Qt.AlignLeft
                    sourceComponent: Text {
                        objectName: "singleEmojiText"
                        text: msgRow.text.trim()
                        textFormat: Text.PlainText
                        font.family: Theme.fontFamily
                        font.pixelSize: msgRow.jumboEmojiSize > 0 ? msgRow.jumboEmojiSize : 44
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.RightButton
                            onClicked: function(mouse) {
                                msgRow.openMessageMenuRequested(parent, msgRow.menuInfo, mouse.x, mouse.y);
                            }
                        }
                    }
                }

                Loader {
                    id: mediaLoader
                    active: msgRow.isPhoto && msgRow.mediaUrl.length > 0 && !msgRow.runHead
                    visible: active
                    Layout.alignment: Qt.AlignLeft
                    sourceComponent: Item {
                        id: mediaBox
                        property real imgW: 0
                        property real imgH: 0
                        readonly property string sizeKey: msgRow.mediaUrl
                        onSizeKeyChanged: {
                            imgW = 0;
                            imgH = 0;
                            captureSize();
                        }
                        function captureSize(): void {
                            if (imgW > 0 || mediaImg.status !== Image.Ready) return;
                            if (mediaImg.implicitImageWidth > 0 && mediaImg.implicitImageHeight > 0) {
                                imgW = mediaImg.implicitImageWidth;
                                imgH = mediaImg.implicitImageHeight;
                            }
                        }
                        readonly property real declW: msgRow.extra.mediaW ? msgRow.extra.mediaW : 0
                        readonly property real declH: msgRow.extra.mediaH ? msgRow.extra.mediaH : 0
                        readonly property bool useDeclared: declW > 0 && declH > 0
                            && (imgW <= 0 || imgH <= 0 || Math.abs(declW / declH - imgW / imgH) <= 0.03 * (imgW / imgH))
                        readonly property real srcW: useDeclared ? declW : (imgW > 0 ? imgW : 240)
                        readonly property real srcH: useDeclared ? declH : (imgH > 0 ? imgH : 180)
                        readonly property real maxW: Math.max(150, Math.min(msgRow.maxBubble, msgRow.listWidth - 110))
                        readonly property real fit: Math.min(maxW / srcW, 380 / srcH, 1.0)
                        implicitWidth: Math.max(120, Math.round(srcW * fit))
                        implicitHeight: Math.max(48, Math.round(srcH * fit))

                        ZRoundedImage {
                            id: mediaImg
                            anchors.fill: parent
                            cache: false
                            errorGlyph: false
                            source: msgRow.mediaUrl
                            animatedSource: msgRow.extra.animatedUrl ? msgRow.extra.animatedUrl : ""
                            fillMode: Image.PreserveAspectFit
                            sourceSize.width: 640
                            sourceSize.height: 480
                            onStatusChanged: mediaBox.captureSize()
                            Component.onCompleted: mediaBox.captureSize()
                        }
                        ColumnLayout {
                            objectName: "mediaExpiredHint"
                            visible: mediaImg.status === Image.Error
                            anchors.centerIn: parent
                            spacing: 8
                            ZIcon {
                                Layout.alignment: Qt.AlignHCenter
                                name: msgRow.messageType === "video" ? "video" : "image"
                                size: 24
                                color: Theme.surfaceVariantText
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                textFormat: Text.PlainText
                                text: mediaImg.status === Image.Error && ZaloClient.isMediaTooLarge(msgRow.mediaUrl)
                                      ? I18n.t("Ảnh quá lớn để hiển thị", "Photo too large to display")
                                      : (msgRow.messageType === "video" ? I18n.t("Không mở được video", "Couldn't open this video")
                                                                        : I18n.t("Không mở được ảnh", "Couldn't open this photo"))
                                font.family: Theme.fontFamily
                                font.pixelSize: 12
                                color: ThemeManager.textColor
                            }
                        }
                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.shapeMedium
                            color: Theme.mediaHover
                            visible: mediaMouse.containsMouse
                        }
                        Rectangle {
                            visible: msgRow.messageType === "video" && mediaImg.status !== Image.Error
                            anchors.centerIn: parent
                            width: 44
                            height: 44
                            radius: Theme.shapeFull
                            color: "#8C000000"
                            ZIcon { anchors.centerIn: parent; name: "play"; size: 26; color: "#FFFFFF" }
                        }
                        MouseArea {
                            id: mediaMouse
                            objectName: "mediaClickArea"
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            ToolTip.visible: containsMouse && msgRow.messageType === "video"
                            ToolTip.delay: 600
                            ToolTip.text: I18n.t("Xem video", "Watch video")
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    msgRow.openMessageMenuRequested(mediaMouse, msgRow.menuInfo, mouse.x, mouse.y);
                                } else {
                                    msgRow.openViewerRequested(msgRow.msgId);
                                }
                            }
                        }
                    }
                }

                Loader {
                    id: stickerLoader
                    active: msgRow.isSticker && !msgRow.runHead
                    visible: active
                    Layout.alignment: Qt.AlignLeft
                    sourceComponent: Item {
                        id: stickerBox
                        implicitWidth: 130
                        implicitHeight: 130
                        ZSticker {
                            id: stickerImage
                            anchors.fill: parent
                            info: msgRow.extra.sticker ? msgRow.extra.sticker : ({})
                            fallbackUrl: msgRow.mediaUrl
                            playing: msgRow.visible && msgRow.inViewport
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: stickerImage.status !== Image.Ready
                            radius: Theme.shapeLarge
                            color: Theme.mediaPlaceholder
                            Column {
                                anchors.centerIn: parent
                                spacing: 8
                                ZIcon { anchors.horizontalCenter: parent.horizontalCenter; name: "sticker"; size: 32; color: Theme.surfaceVariantText }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    textFormat: Text.PlainText
                                    text: stickerImage.status === Image.Loading ? I18n.t("Đang tải…", "Loading…")
                                          : stickerImage.status === Image.Error ? I18n.t("Không tải được", "Couldn't load")
                                          : I18n.t("Sticker", "Sticker")
                                    color: Theme.surfaceVariantText
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 11
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: stickerImage.status === Image.Ready ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton) {
                                    msgRow.openMessageMenuRequested(stickerBox, msgRow.menuInfo, mouse.x, mouse.y);
                                } else if (stickerImage.status === Image.Ready) {
                                    ImageViewerState.show([{ msgId: msgRow.msgId, url: msgRow.mediaUrl, thumb: msgRow.mediaUrl,
                                                             senderName: msgRow.senderName, isMine: msgRow.isMine, ts: msgRow.ts }], 0);
                                }
                            }
                        }
                    }
                }

                Loader {
                    id: runLoader
                    active: msgRow.runHead
                    visible: active
                    Layout.alignment: Qt.AlignLeft
                    sourceComponent: Item {
                        implicitWidth: Math.min(runFlow.maxW, runFlow.naturalW)
                        implicitHeight: runFlow.implicitHeight
                    Flow {
                        id: runFlow
                        width: parent.width
                        spacing: 4
                        layoutDirection: Qt.LeftToRight
                        readonly property real maxW: Math.max(150, Math.min(msgRow.maxBubble, msgRow.listWidth - 140))
                        // Runs longer than three show two tiles plus a "+N" tile.
                        readonly property bool overflow: msgRow.mediaRun.length > 3
                        readonly property real naturalW: {
                            let w = 0;
                            const shown = runFlow.overflow ? 2 : msgRow.mediaRun.length;
                            for (let i = 0; i < shown; ++i)
                                w += (msgRow.mediaRun[i].messageType === "sticker" ? 130 : 150) + (i > 0 ? spacing : 0);
                            if (runFlow.overflow)
                                w += (msgRow.mediaRun[2].messageType === "sticker" ? 130 : 150) + (shown > 0 ? spacing : 0);
                            return w;
                        }
                        Repeater {
                            model: runFlow.overflow ? msgRow.mediaRun.slice(0, 2) : msgRow.mediaRun
                            delegate: Item {
                                id: tile
                                objectName: "mediaRunTile"
                                required property var modelData
                                readonly property bool sticker: tile.modelData.messageType === "sticker"
                                width: tile.sticker ? 130 : 150
                                height: tile.sticker ? 130 : 150
                                ZRoundedImage {
                                    id: tileImage
                                    visible: !tile.sticker
                                    anchors.fill: parent
                                    cache: false
                                    source: tile.sticker ? "" : tile.modelData.mediaUrl
                                    animatedSource: !tile.sticker && tile.modelData.animatedUrl ? tile.modelData.animatedUrl : ""
                                    errorGlyph: false
                                    sourceSize.width: 320
                                }
                                ColumnLayout {
                                    objectName: "mediaRunExpiredHint"
                                    visible: !tile.sticker && tileImage.status === Image.Error
                                    anchors.centerIn: parent
                                    spacing: 8
                                    ZIcon {
                                        Layout.alignment: Qt.AlignHCenter
                                        name: tile.modelData.messageType === "video" ? "video" : "image"
                                        size: 24
                                        color: Theme.surfaceVariantText
                                    }
                                    Text {
                                        Layout.alignment: Qt.AlignHCenter
                                        textFormat: Text.PlainText
                                        text: tile.modelData.messageType === "video" ? I18n.t("Không mở được video", "Couldn't open this video")
                                                                                     : I18n.t("Không mở được ảnh", "Couldn't open this photo")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceVariantText
                                    }
                                }
                                ZSticker {
                                    id: tileSticker
                                    visible: tile.sticker
                                    anchors.fill: parent
                                    info: tile.sticker && tile.modelData.sticker ? tile.modelData.sticker : ({})
                                    fallbackUrl: tile.sticker ? tile.modelData.mediaUrl : ""
                                    playing: visible && msgRow.inViewport
                                }
                                Rectangle {
                                    anchors.fill: parent
                                    visible: tile.sticker && tileSticker.status !== Image.Ready
                                    radius: Theme.shapeLarge
                                    color: Theme.mediaPlaceholder
                                    ZIcon { anchors.centerIn: parent; name: "sticker"; size: 28; color: Theme.surfaceVariantText }
                                }
                                Rectangle {
                                    anchors.fill: parent
                                    radius: Theme.shapeMedium
                                    color: Theme.mediaHover
                                    visible: tileMouse.containsMouse && !tile.sticker
                                }
                                MouseArea {
                                    id: tileMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    onClicked: function(mouse) {
                                        const t = tile.modelData;
                                        if (mouse.button === Qt.RightButton) {
                                            msgRow.openMessageMenuRequested(tile, { id: t.msgId, text: "", isMine: t.isMine, messageType: t.messageType,
                                                                         url: t.href.length > 0 ? t.href : t.mediaUrl }, mouse.x, mouse.y);
                                        } else if (tile.sticker) {
                                            if (tileSticker.status === Image.Ready)
                                                ImageViewerState.show([{ msgId: t.msgId, url: t.mediaUrl, thumb: t.mediaUrl,
                                                                         senderName: t.senderName, isMine: t.isMine, ts: t.ts }], 0);
                                        } else {
                                            msgRow.openViewerRequested(t.msgId);
                                        }
                                    }
                                }
                            }
                        }
                        Item {
                            visible: runFlow.overflow
                            width: msgRow.mediaRun.length > 2 && msgRow.mediaRun[2].messageType === "sticker" ? 130 : 150
                            height: width
                            Rectangle {
                                anchors.fill: parent
                                radius: Theme.shapeMedium
                                color: Theme.surfaceHigh
                            }
                            Text {
                                objectName: "mediaRunMoreText"
                                anchors.centerIn: parent
                                textFormat: Text.PlainText
                                text: "+" + (msgRow.mediaRun.length - 2)
                                font.family: Theme.fontFamily
                                font.pixelSize: 20
                                font.weight: Font.Medium
                                color: Theme.surfaceText
                            }
                            MouseArea {
                                id: runMoreMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    const t = msgRow.mediaRun[2];
                                    if (t.messageType === "sticker")
                                        ImageViewerState.show([{ msgId: t.msgId, url: t.mediaUrl, thumb: t.mediaUrl,
                                                                 senderName: t.senderName, isMine: t.isMine, ts: t.ts }], 0);
                                    else
                                        msgRow.openViewerRequested(t.msgId);
                                }
                            }
                        }
                    }
}
                }

                Rectangle {
                    id: bubbleRect
                    objectName: "messageBubble"
                    visible: !msgRow.bubbleless
                    readonly property real innerMax: msgRow.maxBubble - 24
                    implicitWidth: msgRow.isPhoto ? mediaLoader.implicitWidth
                                                  : Math.min(bubbleInner.implicitWidth + (msgRow.bareText ? 0 : 24), msgRow.maxBubble)
                    implicitHeight: bubbleInner.implicitHeight + (msgRow.bareText ? 0 : (msgRow.isPhoto ? 17 : 16))
                    Layout.preferredWidth: implicitWidth
                    Layout.preferredHeight: implicitHeight
                    Layout.alignment: Qt.AlignLeft
                    // Uniform corners (no notch, no top strip). Photo captions
                    // render chromeless under the image like plain text.
                    radius: 16
                    topLeftRadius: 16
                    topRightRadius: 16
                    bottomLeftRadius: 16
                    bottomRightRadius: 16
                    color: msgRow.bareText ? "transparent"
                         : (msgRow.mine ? Theme.primaryContainer : Theme.surfaceHigh)
                    border.color: msgRow.isSearchHit ? Theme.primary : "transparent"
                    border.width: msgRow.isSearchHit ? 2 : 0

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        onClicked: function(mouse) {
                            if (!msgRow.isRecalled) msgRow.openMessageMenuRequested(bubbleRect, msgRow.menuInfo, mouse.x, mouse.y);
                        }
                    }

                    ColumnLayout {
                        id: bubbleInner
                        x: msgRow.bareText ? 0 : 12
                        y: msgRow.bareText ? 0 : (msgRow.isPhoto ? 7 : 8)
                        width: bubbleRect.width - (msgRow.bareText ? 0 : 24)
                        spacing: 4

                        Loader {
                            active: msgRow.quoteMsgId.length > 0 || msgRow.quoteText.length > 0
                            visible: active
                            Layout.fillWidth: true
                            Layout.minimumWidth: 160
                            sourceComponent: Rectangle {
                                implicitHeight: quoteCol.implicitHeight + 10
                                implicitWidth: Math.min(quoteCol.implicitWidth + 18, bubbleRect.innerMax)
                                radius: 4
                                color: quoteMouse.containsMouse ? Theme.secondaryContainer : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                Rectangle { width: 3; height: parent.height; radius: 1.5; color: Theme.zaloBlue }
                                ColumnLayout {
                                    id: quoteCol
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 8
                                    anchors.topMargin: 4
                                    anchors.bottomMargin: 4
                                    spacing: 1
                                    Text {
                                        Layout.fillWidth: true
                                        text: msgRow.quoteSender
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        color: Theme.surfaceText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: I18n.localizeNotice(msgRow.quoteText)
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        maximumLineCount: 2
                                        wrapMode: Text.Wrap
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceVariantText
                                    }
                                }
                                MouseArea {
                                    id: quoteMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { if (msgRow.quoteMsgId.length > 0) msgRow.jumpToMessageRequested(msgRow.quoteMsgId, ZaloClient.quoteFallbackId(msgRow.msgId, msgRow.quoteMsgId)); }
                                }
                            }
                        }

                        Loader {
                            active: msgRow.isFile
                            visible: active
                            sourceComponent: Item {
                                id: fileCardBox
                                implicitWidth: Math.min(352, bubbleRect.innerMax)
                                implicitHeight: fileCard.implicitHeight
                                readonly property string fileUrl: msgRow.href.length > 0 ? msgRow.href : msgRow.mediaUrl
                                readonly property var fileState: (ZaloClient.fileStateRevision, ZaloClient.fileState(fileUrl))
                                readonly property bool isVideoFile: fileCard.ext === "mp4" || fileCard.ext === "mov" || fileCard.ext === "webm" || fileCard.ext === "mkv" || fileCard.ext === "m4v"
                                MouseArea {
                                    id: fileOpenMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse && !(fileCardBox.isVideoFile && fileDownloadMouse.containsMouse)
                                    ToolTip.delay: 500
                                    ToolTip.text: fileCardBox.isVideoFile
                                        ? I18n.t("Xem video", "Watch video")
                                        : I18n.t("Tải về và mở (lưu trong Tải xuống/Sen)", "Download and open (saved in Downloads/Sen)")
                                    onClicked: {
                                        if (fileCardBox.isVideoFile && fileCardBox.fileUrl.length > 0) {
                                            msgRow.openViewerRequested(msgRow.msgId);
                                        } else {
                                            ZaloClient.openFileMessage(fileCardBox.fileUrl, msgRow.text);
                                        }
                                    }
                                }
                            RowLayout {
                                id: fileCard
                                anchors.fill: parent
                                spacing: 12
                                readonly property string ext: {
                                    const n = msgRow.text || "";
                                    const dot = n.lastIndexOf(".");
                                    return dot > 0 ? n.substring(dot + 1).toLowerCase() : "";
                                }
                                Rectangle {
                                    Layout.preferredWidth: 38
                                    Layout.preferredHeight: 48
                                    radius: Theme.shapeSmall
                                    color: msgRow.fileColor(fileCard.ext)
                                    Text {
                                        anchors.centerIn: parent
                                        width: parent.width - 4
                                        horizontalAlignment: Text.AlignHCenter
                                        textFormat: Text.PlainText
                                        text: (fileCard.ext || "file").toUpperCase().substring(0, 4)
                                        color: "#FFFFFF"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        Layout.fillWidth: true
                                        text: msgRow.text
                                        textFormat: Text.PlainText
                                        maximumLineCount: 1
                                        elide: Text.ElideMiddle
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                        color: Theme.surfaceText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: fileCardBox.fileState.downloading
                                              ? I18n.t("Đang tải %1%", "Downloading %1%").arg(Math.round((fileCardBox.fileState.progress || 0) * 100))
                                              : (fileCardBox.fileState.path ? msgRow.fileSizeText(msgRow.fileSize) + I18n.t(" · Đã tải", " · Downloaded")
                                                                     : msgRow.fileSizeText(msgRow.fileSize))
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceVariantText
                                    }
                                    Rectangle {
                                        objectName: "fileProgressBar"
                                        visible: fileCardBox.fileState.downloading === true
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 3
                                        radius: 1.5
                                        color: ThemeManager.dividerColor
                                        Rectangle {
                                            width: parent.width * (fileCardBox.fileState.progress || 0)
                                            height: parent.height
                                            radius: 1.5
                                            color: Theme.zaloBlue
                                        }
                                    }
                                }
                                Rectangle {
                                    objectName: "fileRevealButton"
                                    visible: !!fileCardBox.fileState.path
                                    Layout.preferredWidth: 32
                                    Layout.preferredHeight: 32
                                    radius: 4
                                    z: 2
                                    color: fileRevealMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                                    ZIcon { anchors.centerIn: parent; name: "open_external"; size: 18; color: ThemeManager.secondaryTextColor }
                                    MouseArea {
                                        id: fileRevealMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.delay: 500
                                        ToolTip.text: I18n.t("Mở thư mục chứa tệp", "Show in folder")
                                        onClicked: ZaloClient.revealFile(fileCardBox.fileState.path)
                                    }
                                }
                                Rectangle {
                                    visible: fileCardBox.isVideoFile
                                    Layout.preferredWidth: 32
                                    Layout.preferredHeight: 32
                                    radius: 4
                                    color: fileOpenMouse.containsMouse && !fileDownloadMouse.containsMouse
                                        ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                                    ZIcon { anchors.centerIn: parent; name: "play"; size: 20; color: Theme.primary }
                                }
                                Rectangle {
                                    Layout.preferredWidth: fileDownloadLabel.implicitWidth + 20
                                    Layout.preferredHeight: 32
                                    radius: Theme.shapeSmall
                                    z: 2
                                    color: ThemeManager.accentTonalColor
                                    Text {
                                        textFormat: Text.PlainText
                                        id: fileDownloadLabel
                                        objectName: "fileDownloadLabel"
                                        anchors.centerIn: parent
                                        text: I18n.t("Tải xuống", "Download")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        color: ThemeManager.accentTonalTextColor
                                    }
                                    MouseArea {
                                        id: fileDownloadMouse
                                        anchors.fill: parent
                                        enabled: fileCardBox.isVideoFile
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.delay: 500
                                        ToolTip.text: I18n.t("Tải video về (lưu trong Tải xuống/Sen)", "Download video (saved in Downloads/Sen)")
                                        onClicked: ZaloClient.saveMediaTo(fileCardBox.fileUrl, ZaloClient.suggestedMediaSaveUrl(fileCardBox.fileUrl))
                                    }
                                }
                            }
                            }
                        }

                        Loader {
                            active: msgRow.isContactCard && !msgRow.isRecalled
                            visible: active
                            Layout.preferredWidth: Math.min(280, bubbleRect.innerMax)
                            sourceComponent: ColumnLayout {
                                id: contactCard
                                readonly property string uid: msgRow.extra.uid || ""
                                readonly property string phone: msgRow.extra.phone || ""
                                property bool expanded: false
                                spacing: 8
                                Item {
                                    Layout.fillWidth: true
                                    implicitHeight: contactHeaderRow.implicitHeight
                                    RowLayout {
                                        id: contactHeaderRow
                                        anchors.fill: parent
                                        spacing: 8
                                        ZAvatar {
                                            size: 48
                                            avatarUrl: msgRow.mediaUrl
                                            name: msgRow.text
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2
                                            Text {
                                                Layout.fillWidth: true
                                                text: msgRow.text
                                                textFormat: Text.PlainText
                                                elide: Text.ElideRight
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 14
                                                font.weight: Font.Medium
                                                color: contactHeaderMouse.containsMouse && contactCard.uid.length > 0
                                                       ? Theme.zaloBlue : Theme.surfaceText
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: contactCard.phone.length > 0 ? contactCard.phone
                                                      : (msgRow.extra.official ? I18n.t("Official Account", "Official Account")
                                                                              : I18n.t("Danh thiếp Zalo", "Zalo contact card"))
                                                textFormat: Text.PlainText
                                                elide: Text.ElideRight
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 12
                                                color: Theme.surfaceVariantText
                                            }
                                        }
                                    }
                                    MouseArea {
                                        id: contactHeaderMouse
                                        anchors.fill: parent
                                        enabled: contactCard.uid.length > 0
                                        hoverEnabled: true
                                        cursorShape: contactCard.uid.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: if (contactCard.uid.length > 0) ZaloClient.viewProfile(contactCard.uid)
                                    }
                                }
                                Item {
                                    Layout.fillWidth: true
                                    implicitHeight: cardMoreRow.implicitHeight
                                    RowLayout {
                                        id: cardMoreRow
                                        anchors.fill: parent
                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: contactCard.expanded
                                                  ? I18n.t("Thu gọn", "Show less")
                                                  : I18n.t("Xem thêm", "Read more")
                                            font.family: Theme.fontFamily
                                            font.weight: Font.Medium
                                            font.pixelSize: 12
                                            color: Theme.primary
                                        }
                                        ZIcon {
                                            name: contactCard.expanded ? "expand_less" : "expand_more"
                                            size: 15
                                            color: Theme.primary
                                        }
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: contactCard.expanded = !contactCard.expanded
                                    }
                                }
                                Rectangle {
                                    visible: contactCard.expanded
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.outlineVariant
                                }
                                RowLayout {
                                    visible: contactCard.expanded
                                    Layout.fillWidth: true
                                    spacing: 8
                                    ZButton {
                                        Layout.fillWidth: true
                                        variant: "primary"
                                        enabled: contactCard.uid.length > 0 && contactCard.uid !== ZaloClient.myUid
                                        text: I18n.t("Nhắn tin", "Message")
                                        onClicked: ZaloClient.openConversationWithContact(contactCard.uid, msgRow.text, msgRow.mediaUrl)
                                    }
                                    ZButton {
                                        Layout.fillWidth: true
                                        variant: "secondary"
                                        enabled: contactCard.uid.length > 0
                                        text: I18n.t("Xem hồ sơ", "View profile")
                                        onClicked: ZaloClient.viewProfile(contactCard.uid)
                                    }
                                }
                            }
                        }

                        Loader {
                            active: msgRow.isLink && !msgRow.isRecalled
                            visible: active
                            Layout.preferredWidth: Math.min(320, bubbleRect.innerMax)
                            sourceComponent: RowLayout {
                                id: linkCardRow
                                spacing: 10
                                readonly property string linkTitle: (msgRow.extra && msgRow.extra.linkTitle) ? String(msgRow.extra.linkTitle) : ""
                                readonly property bool hasLinkNote: msgRow.href.length > 0 && linkTitle.length > 0
                                Rectangle {
                                    objectName: "linkCardAccent"
                                    Layout.preferredWidth: 3
                                    Layout.fillHeight: true
                                    Layout.alignment: Qt.AlignVCenter
                                    radius: 2
                                    color: Theme.bloom
                                }
                                ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                Text {
                                    id: linkCardNote
                                    visible: linkCardRow.hasLinkNote
                                    Layout.fillWidth: true
                                    Layout.bottomMargin: 4
                                    text: linkCardRow.hasLinkNote ? ZaloClient.linkifyText(msgRow.text) : ""
                                    textFormat: Text.StyledText
                                    linkColor: Theme.linkColor
                                    onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                    HoverHandler { cursorShape: linkCardNote.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                    wrapMode: Text.Wrap
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 14
                                    color: Theme.surfaceText
                                }
                                Image {
                                    visible: msgRow.mediaUrl.length > 0 && status !== Image.Error
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: visible ? 150 : 0
                                    source: msgRow.isLink ? MediaSource.toSource(msgRow.mediaUrl) : ""
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectCrop
                                    sourceSize.width: 320
                                    clip: true
                                }
                                Text {
                                    id: linkCardTitle
                                    Layout.fillWidth: true
                                    text: linkCardRow.hasLinkNote ? linkCardRow.linkTitle : (msgRow.href.length > 0 ? msgRow.text : ZaloClient.linkifyText(msgRow.text))
                                    textFormat: msgRow.href.length > 0 ? Text.PlainText : Text.StyledText
                                    linkColor: Theme.linkColor
                                    onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                    HoverHandler { cursorShape: linkCardTitle.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                    color: Theme.surfaceText
                                }
                                Text {
                                    id: linkCardDesc
                                    visible: msgRow.isLink && (msgRow.extra.desc || "").length > 0
                                    Layout.fillWidth: true
                                    text: !msgRow.isLink ? "" : (msgRow.href.length > 0 ? (msgRow.extra.desc || "") : ZaloClient.linkifyText(msgRow.extra.desc || ""))
                                    textFormat: msgRow.href.length > 0 ? Text.PlainText : Text.StyledText
                                    linkColor: Theme.linkColor
                                    onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                    HoverHandler { cursorShape: linkCardDesc.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                    wrapMode: Text.Wrap
                                    maximumLineCount: msgRow.href.length > 0 ? 2 : 8
                                    elide: Text.ElideRight
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.surfaceVariantText
                                }
                                Text {
                                    visible: msgRow.href.length > 0
                                    Layout.fillWidth: true
                                    text: msgRow.isLink ? (msgRow.extra.domain || msgRow.href) : ""
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.linkColor
                                }
                                TapHandler {
                                    enabled: msgRow.href.length > 0 && linkCardNote.hoveredLink.length === 0
                                    onTapped: ZaloClient.openLink(msgRow.href, linkCardRow.hasLinkNote ? linkCardRow.linkTitle : msgRow.text, msgRow.mediaUrl)
                                }
                                HoverHandler { cursorShape: msgRow.href.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                }
                            }
                        }

                        Loader {
                            id: bankCardLoader
                            active: msgRow.isBankCard && !msgRow.isRecalled
                            visible: active
                            Layout.preferredWidth: Math.min(bubbleRect.innerMax, Math.max(300, bankCardLoader.item ? bankCardLoader.item.implicitWidth : 300))
                            sourceComponent: ColumnLayout {
                                id: bankCardBox
                                spacing: 8
                                readonly property string bankName: (msgRow.isBankCard && msgRow.extra.bankName) ? String(msgRow.extra.bankName) : ""
                                readonly property int binBank: (msgRow.isBankCard && msgRow.extra.binBank) ? Number(msgRow.extra.binBank) : 0
                                readonly property string accNum: (msgRow.isBankCard && msgRow.extra.accountNumber) ? String(msgRow.extra.accountNumber) : ""
                                readonly property string accHolder: (msgRow.isBankCard && msgRow.extra.accountHolder) ? String(msgRow.extra.accountHolder) : ""
                                readonly property bool hasDetails: accNum.length > 0
                                readonly property string headerLabel: {
                                    const base = bankName.length > 0 ? bankName : I18n.t("Thông tin chuyển khoản", "Bank transfer details");
                                    return (hasDetails && accHolder.length > 0) ? (base + " (" + accHolder + ")") : base;
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Rectangle {
                                        Layout.preferredWidth: 40
                                        Layout.preferredHeight: 40
                                        radius: Theme.shapeControl
                                        color: Theme.zaloBlueLight
                                        ZIcon { anchors.centerIn: parent; name: "bank"; size: 20; color: Theme.zaloBlueTonalText }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8
                                            Text {
                                                Layout.fillWidth: true
                                                textFormat: Text.PlainText
                                                text: bankCardBox.headerLabel
                                                elide: Text.ElideRight
                                                font.family: Theme.fontFamily
                                                font.pixelSize: 14
                                                font.weight: Font.Medium
                                                color: Theme.surfaceText
                                            }
                                            Rectangle {
                                                visible: bankCardBox.binBank > 0
                                                radius: 4
                                                color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                                implicitWidth: binLbl.implicitWidth + 8
                                                implicitHeight: binLbl.implicitHeight + 4
                                                Text {
                                                    id: binLbl
                                                    anchors.centerIn: parent
                                                    textFormat: Text.PlainText
                                                    text: "BIN " + bankCardBox.binBank
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 11
                                                    color: Theme.surfaceVariantText
                                                }
                                            }
                                        }
                                        Text {
                                            visible: bankCardBox.hasDetails
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: bankCardBox.accNum
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 14
                                            font.weight: Font.DemiBold
                                            color: Theme.zaloBlueTonalText
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            visible: !bankCardBox.hasDetails && msgRow.text !== I18n.t("Thông tin chuyển khoản", "Bank transfer details")
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: msgRow.text
                                            wrapMode: Text.Wrap
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 13
                                            color: Theme.surfaceText
                                        }
                                        Text {
                                            visible: !bankCardBox.hasDetails && bankCardBox.accHolder.length > 0
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: bankCardBox.accHolder
                                            wrapMode: Text.Wrap
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            color: Theme.surfaceVariantText
                                        }
                                    }
                                }

                                Rectangle {
                                    visible: bankCardBox.hasDetails
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 30
                                    radius: Theme.shapeSmall
                                    color: copyBankMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlueLight
                                    RowLayout {
                                        anchors.centerIn: parent
                                        spacing: 8
                                        ZIcon {
                                            name: "copy"
                                            size: 14
                                            color: copyBankMouse.containsMouse ? "#FFFFFF" : Theme.zaloBlueTonalText
                                        }
                                        Text {
                                            textFormat: Text.PlainText
                                            text: I18n.t("Sao chép số tài khoản", "Copy account number")
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                            color: copyBankMouse.containsMouse ? "#FFFFFF" : Theme.zaloBlueTonalText
                                        }
                                    }
                                    MouseArea {
                                        id: copyBankMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            ZaloClient.copyText(bankCardBox.accNum);
                                            ZaloClient.showNotice(I18n.t("Đã sao chép số tài khoản", "Account number copied"));
                                        }
                                    }
                                }
                            }
                        }

                        Loader {
                            active: msgRow.isLocation && !msgRow.isRecalled
                            visible: active
                            Layout.preferredWidth: Math.min(300, bubbleRect.innerMax)
                            sourceComponent: ColumnLayout {
                                id: locCard
                                spacing: 8
                                readonly property bool hasCoords: !!(msgRow.extra && msgRow.extra.hasCoords)
                                readonly property real lat: locCard.hasCoords ? Number(msgRow.extra.lat || 0) : 0
                                readonly property real lng: locCard.hasCoords ? Number(msgRow.extra.lng || 0) : 0
                                readonly property bool hasThumb: msgRow.mediaUrl.length > 0
                                property bool thumbFailed: false
                                readonly property string thumbKey: msgRow.mediaUrl
                                onThumbKeyChanged: locCard.thumbFailed = false
                                readonly property bool thumbOk: locCard.hasThumb && !(locCard.thumbFailed && locCard.hasCoords)
                                readonly property bool hasMap: locCard.hasThumb || locCard.hasCoords
                                readonly property string markerAvatar: (msgRow.senderAvatar && msgRow.senderAvatar.length > 0)
                                                                       ? msgRow.senderAvatar
                                                                       : (msgRow.mine ? ZaloClient.currentUserAvatar
                                                                                      : (ZaloClient.currentConversationIsGroup ? "" : ZaloClient.currentConversationAvatar))
                                readonly property string markerName: (msgRow.senderName && msgRow.senderName.length > 0)
                                                                     ? msgRow.senderName
                                                                     : (msgRow.mine ? ZaloClient.currentUserName
                                                                                    : (ZaloClient.currentConversationIsGroup ? "" : ZaloClient.currentConversationName))
                                function osmTileXf(lon: real): real {
                                    return (lon + 180.0) / 360.0 * 32768.0;
                                }
                                function osmTileYf(latitude: real): real {
                                    const clamped = Math.max(-85.0511, Math.min(85.0511, latitude));
                                    const rad = clamped * Math.PI / 180.0;
                                    return (1.0 - Math.log(Math.tan(rad) + 1.0 / Math.cos(rad)) / Math.PI) / 2.0 * 32768.0;
                                }

                                Rectangle {
                                    id: mapBox
                                    visible: locCard.hasMap
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 156
                                    radius: Theme.shapeMedium
                                    clip: true
                                    color: Theme.surfaceLow
                                    border.color: Theme.outlineVariant
                                    border.width: 1

                                    ZRoundedImage {
                                        visible: locCard.thumbOk
                                        anchors.fill: parent
                                        radius: Theme.shapeMedium
                                        source: locCard.thumbOk ? msgRow.mediaUrl : ""
                                        onStatusChanged: if (status === Image.Error) locCard.thumbFailed = true
                                    }

                                    Item {
                                        id: osmGrid
                                        visible: !locCard.thumbOk && locCard.hasCoords
                                        anchors.fill: parent
                                        readonly property real xf: locCard.osmTileXf(locCard.lng)
                                        readonly property real yf: locCard.osmTileYf(locCard.lat)
                                        readonly property int tx: Math.floor(osmGrid.xf)
                                        readonly property int ty: Math.floor(osmGrid.yf)
                                        readonly property real fx: osmGrid.xf - osmGrid.tx
                                        readonly property real fy: osmGrid.yf - osmGrid.ty
                                        Repeater {
                                            model: !locCard.thumbOk && locCard.hasCoords ? 9 : 0
                                            Image {
                                                required property int index
                                                readonly property int dx: (index % 3) - 1
                                                readonly property int dy: Math.floor(index / 3) - 1
                                                readonly property int tileX: (osmGrid.tx + dx + 32768) % 32768
                                                readonly property int tileY: Math.max(0, Math.min(32767, osmGrid.ty + dy))
                                                x: Math.round(mapBox.width / 2 - osmGrid.fx * 256 + dx * 256)
                                                y: Math.round(mapBox.height / 2 - osmGrid.fy * 256 + dy * 256)
                                                width: 256
                                                height: 256
                                                asynchronous: true
                                                cache: true
                                                source: "image://media/" + encodeURIComponent(
                                                    ApiConfig.value("url.osm.tiles") + tileX + "/" + tileY + ".png")
                                            }
                                        }
                                    }

                                    Column {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        anchors.bottom: parent.verticalCenter
                                        anchors.bottomMargin: -4
                                        spacing: 0
                                        Rectangle {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: 36
                                            height: 36
                                            radius: Theme.shapeFull
                                            color: Theme.zaloBlue
                                            border.color: "#FFFFFF"
                                            border.width: 2
                                            ZAvatar {
                                                visible: locCard.markerAvatar.length > 0 || locCard.markerName.length > 0
                                                anchors.centerIn: parent
                                                size: 30
                                                avatarUrl: locCard.markerAvatar
                                                name: locCard.markerName
                                            }
                                            ZIcon {
                                                visible: locCard.markerAvatar.length === 0 && locCard.markerName.length === 0
                                                anchors.centerIn: parent
                                                name: "location"
                                                size: 18
                                                color: "#FFFFFF"
                                            }
                                        }
                                        Rectangle {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: 8
                                            height: 8
                                            radius: 4
                                            color: Theme.zaloBlue
                                            border.color: "#FFFFFF"
                                            border.width: 1.5
                                        }
                                    }

                                    Rectangle {
                                        visible: !locCard.thumbOk && locCard.hasCoords
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 4
                                        width: osmAttrText.implicitWidth + 8
                                        height: osmAttrText.implicitHeight + 4
                                        radius: 4
                                        color: Qt.rgba(0, 0, 0, 0.55)
                                        Text {
                                            textFormat: Text.PlainText
                                            id: osmAttrText
                                            anchors.centerIn: parent
                                            text: "© OSM"
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 11
                                            color: "#FFFFFF"
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Rectangle {
                                        visible: !locCard.hasMap
                                        Layout.preferredWidth: 40
                                        Layout.preferredHeight: 40
                                        radius: Theme.shapeExtraLarge
                                        color: Theme.zaloBlueLight
                                        ZIcon { anchors.centerIn: parent; name: "location"; size: 20; color: Theme.zaloBlueTonalText }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text {
                                            Layout.fillWidth: true
                                            text: msgRow.text
                                            textFormat: Text.PlainText
                                            wrapMode: Text.Wrap
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 14
                                            font.weight: Font.Medium
                                            color: Theme.surfaceText
                                        }
                                        Text {
                                            visible: text.length > 0
                                            Layout.fillWidth: true
                                            text: msgRow.isLocation ? (msgRow.extra.desc || msgRow.extra.coords || "") : ""
                                            textFormat: Text.PlainText
                                            wrapMode: Text.Wrap
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            color: Theme.surfaceVariantText
                                        }
                                        Text {
                                            textFormat: Text.PlainText
                                            visible: msgRow.href.length > 0
                                            text: I18n.t("Mở bản đồ", "Open map")
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            color: Theme.linkColor
                                        }
                                    }
                                }

                                TapHandler {
                                    onTapped: if (msgRow.href.length > 0) ZaloClient.openLink(msgRow.href)
                                }
                                HoverHandler { cursorShape: msgRow.href.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                            }
                        }

                        Loader {
                            active: msgRow.isVoice && !msgRow.isRecalled
                            visible: active
                            sourceComponent: RowLayout {
                                id: voiceRow
                                spacing: 8
                                readonly property bool playing: ZaloClient.playingVoiceId === msgRow.msgId
                                Rectangle {
                                    Layout.preferredWidth: 32
                                    Layout.preferredHeight: 32
                                    radius: Theme.shapeLarge
                                    color: Theme.zaloBlue
                                    ZIcon { anchors.centerIn: parent; name: voiceRow.playing && !ZaloClient.voicePaused ? "pause" : "play"; size: 18; color: "#FFFFFF" }
                                    MouseArea {
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.delay: 500
                                        ToolTip.text: I18n.t("Phát / dừng tin nhắn thoại", "Play / stop voice message")
                                        onClicked: ZaloClient.toggleVoice(msgRow.msgId, msgRow.href)
                                    }
                                }
                                Item {
                                    objectName: "voiceSeekBar"
                                    Layout.preferredWidth: 140
                                    Layout.preferredHeight: 24
                                    readonly property real progress: voiceRow.playing && ZaloClient.voiceDuration > 0
                                        ? Math.min(1, ZaloClient.voicePosition / ZaloClient.voiceDuration) : 0
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width
                                        height: 4
                                        radius: 2
                                        color: ThemeManager.dividerColor
                                        Rectangle {
                                            width: parent.width * parent.parent.progress
                                            height: parent.height
                                            radius: 2
                                            color: Theme.zaloBlue
                                        }
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: voiceRow.playing && ZaloClient.voiceDuration > 0
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: (mouse) => ZaloClient.seekVoice(Math.round(mouse.x / width * ZaloClient.voiceDuration))
                                    }
                                }
                                Text {
                                    readonly property int secs: voiceRow.playing && ZaloClient.voiceDuration > 0
                                        ? Math.round(ZaloClient.voicePosition / 1000)
                                        : (msgRow.isVoice ? Math.round((msgRow.extra.durationMs || 0) / 1000) : 0)
                                    visible: secs > 0 || voiceRow.playing
                                    textFormat: Text.PlainText
                                    text: Math.floor(secs / 60) + ":" + ("0" + (secs % 60)).slice(-2)
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.surfaceVariantText
                                }
                                Rectangle {
                                    objectName: "voiceSpeedChip"
                                    visible: voiceRow.playing
                                    Layout.preferredHeight: 20
                                    Layout.preferredWidth: speedLabel.implicitWidth + 14
                                    radius: 10
                                    color: speedMouse.containsMouse ? ThemeManager.hoverColor : ThemeManager.inputFillColor
                                    Text {
                                        id: speedLabel
                                        anchors.centerIn: parent
                                        text: ZaloClient.voicePlaybackRate + "×"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: ThemeManager.textColor
                                    }
                                    MouseArea {
                                        id: speedMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.delay: 500
                                        ToolTip.text: I18n.t("Đổi tốc độ phát", "Change playback speed")
                                        onClicked: {
                                            const r = ZaloClient.voicePlaybackRate;
                                            ZaloClient.setVoicePlaybackRate(r < 1.25 ? 1.5 : (r < 1.75 ? 2 : 1));
                                        }
                                    }
                                }
                            }
                        }

                        Loader {
                            active: msgRow.isCall
                            visible: active
                            sourceComponent: RowLayout {
                                spacing: 8
                                Rectangle {
                                    Layout.preferredWidth: 32
                                    Layout.preferredHeight: 32
                                    radius: Theme.shapeLarge
                                    color: msgRow.isCall && msgRow.extra.missed ? Theme.badgeRed : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                    ZIcon {
                                        anchors.centerIn: parent
                                        name: msgRow.isCall && msgRow.extra.video ? "video" : "phone"
                                        size: 16
                                        color: msgRow.isCall && msgRow.extra.missed ? "#FFFFFF" : Theme.surfaceText
                                    }
                                }
                                ColumnLayout {
                                    spacing: 0
                                    Text {
                                        textFormat: Text.PlainText
                                        text: msgRow.text
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                        color: msgRow.isCall && msgRow.extra.missed ? Theme.badgeRed : Theme.surfaceText
                                    }
                                    Text {
                                        visible: text.length > 0
                                        textFormat: Text.PlainText
                                        text: msgRow.isCall ? (msgRow.extra.duration || "") : ""
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.surfaceVariantText
                                    }
                                }
                                Rectangle {
                                    visible: !ZaloClient.currentConversationIsGroup
                                    Layout.leftMargin: 8
                                    Layout.preferredHeight: 28
                                    Layout.preferredWidth: callBackText.implicitWidth + 20
                                    radius: Theme.shapeLarge
                                    color: callBackMouse.containsMouse ? Theme.zaloBlueLight : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                    Text {
                                        textFormat: Text.PlainText
                                        id: callBackText
                                        anchors.centerIn: parent
                                        text: I18n.t("Gọi lại", "Call back")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        color: Theme.zaloBlueTonalText
                                    }
                                    MouseArea {
                                        id: callBackMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (msgRow.extra.video) ZaloClient.startVideoCall();
                                            else ZaloClient.startVoiceCall();
                                        }
                                    }
                                }
                            }
                        }

                        TextEdit {
                            id: msgText
                            visible: !msgRow.hasCard && msgRow.text.length > 0 && !msgRow.isRecalled
                            Layout.preferredWidth: Math.min(implicitWidth, bubbleRect.innerMax)
                            Layout.fillWidth: msgRow.isPhoto
                            readOnly: true
                            selectByMouse: true
                            persistentSelection: false
                            textFormat: TextEdit.RichText
                            wrapMode: TextEdit.Wrap
                            text: Theme.linkStyle + msgRow.richText
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeBodyLarge
                            color: Theme.surfaceText
                            selectionColor: Theme.primary
                            selectedTextColor: Theme.primaryText
                            onLinkActivated: function(link) {
                                if (link.startsWith("sen-mention:")) {
                                    const uid = link.substring(14);
                                    if (uid !== "-1") ZaloClient.viewProfile(uid);
                                } else {
                                    ZaloClient.openLink(link);
                                }
                            }
                            HoverHandler { cursorShape: msgText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor }
                        }
                        Text {
                            visible: msgRow.isRecalled
                            textFormat: Text.PlainText
                            text: msgRow.extra.recall === "delete"
                                  ? I18n.t("Tin nhắn đã bị xóa", "Message deleted")
                                  : (msgRow.extra.recall === "undo"
                                     ? I18n.t("Tin nhắn đã thu hồi", "Message recalled")
                                     : I18n.localizeNotice(msgRow.text))
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            font.italic: true
                            color: Theme.surfaceVariantText
                        }
                    }
                }

                Item {
                    id: reactionRow
                    readonly property bool canReact: msgRow.canReact && ZaloClient.isLoggedIn
                    readonly property real contentEdge: Math.max(
                        bubbleRect.visible ? bubbleRect.x + bubbleRect.width : 0,
                        mediaLoader.visible ? mediaLoader.x + mediaLoader.width : 0,
                        stickerLoader.visible ? stickerLoader.x + stickerLoader.width : 0,
                        runLoader.visible ? runLoader.x + runLoader.width : 0,
                        emojiLoader.visible ? emojiLoader.x + emojiLoader.width : 0)
                    readonly property real contentLeft: Math.min(
                        bubbleRect.visible ? bubbleRect.x : 1e6,
                        mediaLoader.visible ? mediaLoader.x : 1e6,
                        stickerLoader.visible ? stickerLoader.x : 1e6,
                        runLoader.visible ? runLoader.x : 1e6,
                        emojiLoader.visible ? emojiLoader.x : 1e6)
                    Layout.fillWidth: true
                    // Reactions sit below the bubble in their own reserved row,
                    // never straddling (and covering) the message text.
                    implicitHeight: msgRow.reaction.length > 0 ? 24 : 0
                    z: 2
                    Row {
                        id: reactionPills
                        x: Math.max(0, reactionRow.contentEdge - width - 6)
                        y: 2
                        spacing: 4
                        Loader {
                            active: msgRow.reaction.length > 0
                            visible: active
                            sourceComponent: Rectangle {
                                objectName: "reactionPill"
                                implicitHeight: 22
                                implicitWidth: reactionText.implicitWidth + 14
                                radius: 11
                                color: Theme.reactionBackground
                                border.color: Theme.outlineVariant
                                border.width: 1
                                Text {
                                    id: reactionText
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: msgRow.reaction
                                    font.pixelSize: 12
                                    color: Theme.surfaceText
                                }
                                MouseArea {
                                    id: reactionPillMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: msgRow.openReactionDetailsRequested(msgRow.msgId, parent)
                                }
                                ToolTip.visible: reactionPillMouse.containsMouse
                                ToolTip.delay: 400
                                ToolTip.text: I18n.t("Xem ai đã thả cảm xúc", "See who reacted")
                            }
                        }
                        Loader {
                            active: reactionRow.canReact && rowHover.hovered
                            visible: active
                            sourceComponent: Rectangle {
                                objectName: "quickReactPill"
                                implicitWidth: 22
                                implicitHeight: 22
                                radius: 11
                                color: quickLikeMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : Theme.reactionBackground
                                border.color: Theme.outlineVariant
                                border.width: 1
                                Text {
                                    objectName: "quickReactEmoji"
                                    anchors.centerIn: parent
                                    visible: !quickLikeIcon.visible
                                    opacity: quickLikeMouse.containsMouse ? 1.0 : 0.45
                                    text: ZaloClient.defaultReactionEmoji
                                    textFormat: Text.PlainText
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.fontCaption
                                    renderType: Text.NativeRendering
                                }
                                ZIcon {
                                    id: quickLikeIcon
                                    objectName: "quickReactIdleIcon"
                                    anchors.centerIn: parent
                                    visible: ZaloClient.defaultReaction === "like" && !quickLikeMouse.containsMouse
                                    name: "thumbs_up"
                                    size: 13
                                    color: Theme.surfaceVariantText
                                }
                                MouseArea {
                                    id: quickLikeMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: ZaloClient.reactToMessage(msgRow.msgId, ZaloClient.defaultReaction)
                                }
                                ToolTip.visible: quickLikeMouse.containsMouse
                                ToolTip.delay: 400
                                ToolTip.text: I18n.t("Thả nhanh cảm xúc", "Quick react") + " " + ZaloClient.defaultReactionEmoji
                            }
                        }
                    }
                }

                Loader {
                    active: msgRow.showStatus
                    visible: active
                    Layout.alignment: Qt.AlignLeft
                    Layout.topMargin: 4
                    sourceComponent: RowLayout {
                        spacing: 8
                        Row {
                            id: groupSeenRow
                            readonly property var rawUids: msgRow.seenUids ? msgRow.seenUids : []
                            readonly property var uids: rawUids.slice().reverse()
                            visible: msgRow.mine && ZaloClient.currentConversationIsGroup && groupSeenRow.uids.length > 0
                            spacing: -6
                            Layout.alignment: Qt.AlignVCenter
                            height: 16

                            Repeater {
                                model: groupSeenRow.uids.slice(0, 4)
                                delegate: Rectangle {
                                    id: seenAvatarItem
                                    required property string modelData
                                    required property int index
                                    readonly property string avatarUrl: ZaloClient.avatarOf(seenAvatarItem.modelData)
                                    z: 10 - index
                                    width: 16
                                    height: 16
                                    radius: Theme.shapeMedium
                                    color: ThemeManager.chatBubbleMine
                                    border.color: Theme.surface
                                    border.width: 1
                                    clip: true
                                    Image {
                                        anchors.fill: parent
                                        source: seenAvatarItem.avatarUrl.length > 0
                                            ? "image://avatar/" + encodeURIComponent(seenAvatarItem.avatarUrl) : ""
                                        sourceSize.width: 16
                                        sourceSize.height: 16
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                    }
                                    ZIcon {
                                        anchors.centerIn: parent
                                        visible: seenAvatarItem.avatarUrl.length === 0
                                        name: "user"
                                        size: 10
                                        color: Theme.surfaceText
                                    }
                                }
                            }

                            Rectangle {
                                visible: groupSeenRow.uids.length > 4
                                z: 20
                                width: 16
                                height: 16
                                radius: Theme.shapeMedium
                                color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                border.color: Theme.surface
                                border.width: 1
                                Text {
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: "+" + Math.max(0, groupSeenRow.uids.length - 4)
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                    color: Theme.surfaceText
                                }
                            }

                            HoverHandler {
                                id: groupSeenHover
                                cursorShape: Qt.PointingHandCursor
                            }

                            TapHandler {
                                onTapped: msgRow.openSeenDetailsRequested(groupSeenRow.uids)
                            }

                            ToolTip.visible: groupSeenHover.hovered
                            ToolTip.delay: 200
                            ToolTip.text: msgRow.seenTooltipText(groupSeenRow.uids)
                        }
                        LotusBloom {
                            visible: msgRow.showStatus && msgRow.status === "sending"
                            width: 14
                            height: 14
                            running: visible
                        }
                        Text {
                            visible: msgRow.showStatus && (!ZaloClient.currentConversationIsGroup || !msgRow.seenUids || msgRow.seenUids.length === 0)
                            textFormat: Text.PlainText
                            text: msgRow.statusLabel(msgRow.status)
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: msgRow.status === "failed" ? Theme.badgeRed
                                   : msgRow.status === "seen" ? Theme.zaloBlue : Theme.surfaceVariantText
                        }
                    }
                }

            }

            Item { visible: !msgRow.mine; Layout.fillWidth: true }
        }
    }

    Loader {
        objectName: "messageActions"
        active: (rowHover.hovered || msgRow.quickReactBarOpen) && msgRow.hasMenu && !msgRow.isLocal
        y: bubbleRow.y + (senderNameText.visible ? (senderNameText.height + 4) : 0) + 2
        x: Math.max(8, Math.min(msgRow.width - width - 8,
                                contentCol.x + Math.max(reactionRow.contentEdge, 0) + 8))
        sourceComponent: Rectangle {
            width: actionRow.implicitWidth + 8
            height: 28
            radius: Theme.shapeSmall
            color: Theme.reactionBackground
            border.color: Theme.outlineVariant
            border.width: 1
            Row {
                id: actionRow
                anchors.centerIn: parent
                spacing: 2
                Repeater {
                    // Quick-like lives here, beside the message, so it never
                    // has to straddle (and cover) the message text.
                    model: [ { icon: "like", vi: "Thích", en: "Like", act: "like" },
                             { icon: "reply", vi: "Trả lời", en: "Reply", act: "reply" },
                             { icon: "clock", vi: "Trả lời sau", en: "Reply later", act: "later" },
                             { icon: "more_horiz", vi: "Thêm", en: "More", act: "more" } ]
                    Rectangle {
                        id: actionBtn
                        required property var modelData
                        visible: (modelData.act !== "like" || reactionRow.canReact)
                                 && (modelData.act !== "reply" || msgRow.canReply)
                        width: 26
                        height: 24
                        radius: 4
                        color: actMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                        ZIcon { anchors.centerIn: parent; visible: actionBtn.modelData.act !== "like"; name: actionBtn.modelData.icon; size: 16; color: Theme.surfaceVariantText }
                        Text {
                            anchors.centerIn: parent
                            visible: actionBtn.modelData.act === "like"
                                     && !(ZaloClient.defaultReaction === "like" && !actMouse.containsMouse)
                            text: ZaloClient.defaultReactionEmoji
                            textFormat: Text.PlainText
                            font.family: ThemeManager.emojiFontFamily !== "" ? ThemeManager.emojiFontFamily : Theme.fontFamily
                            font.pixelSize: 13
                        }
                        ZIcon {
                            anchors.centerIn: parent
                            visible: actionBtn.modelData.act === "like"
                                     && ZaloClient.defaultReaction === "like" && !actMouse.containsMouse
                            name: "thumbs_up"
                            size: 13
                            color: Theme.surfaceVariantText
                        }
                        MouseArea {
                            id: actMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse && !(actionBtn.modelData.act === "like" && msgRow.quickReactBarOpen)
                            ToolTip.delay: 400
                            ToolTip.text: I18n.t(actionBtn.modelData.vi, actionBtn.modelData.en)
                            onClicked: function(mouse) {
                                if (actionBtn.modelData.act === "like") {
                                    ZaloClient.reactToMessage(msgRow.msgId, ZaloClient.defaultReaction);
                                    quickReactBar.close();
                                } else if (actionBtn.modelData.act === "reply") {
                                    ZaloClient.setReplyTarget(msgRow.msgId);
                                    msgRow.focusComposerRequested();
                                } else if (actionBtn.modelData.act === "later") {
                                    if (ZaloClient.isReplyLater(msgRow.msgId)) ZaloClient.removeReplyLater(msgRow.msgId);
                                    else ZaloClient.saveReplyLater(msgRow.msgId);
                                } else {
                                    msgRow.openMessageMenuRequested(actMouse, msgRow.menuInfo, mouse.x, mouse.y);
                                }
                            }
                        }
                        Timer {
                            id: quickReactOpenTimer
                            interval: 350
                            running: actionBtn.modelData.act === "like" && actMouse.containsMouse && !quickReactBar.visible
                            onTriggered: quickReactBar.open()
                        }
                        Timer {
                            id: quickReactCloseTimer
                            interval: 250
                            running: actionBtn.modelData.act === "like" && quickReactBar.visible
                                     && !actMouse.containsMouse && !quickReactBarHover.hovered
                            onTriggered: quickReactBar.close()
                        }
                        ZPopup {
                            id: quickReactBar
                            objectName: "quickReactBar"
                            originItem: actionBtn
                            x: Math.round((actionBtn.width - width) / 2)
                            y: -height - 6
                            padding: 4
                            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                            onOpened: msgRow.quickReactBarOpen = true
                            onClosed: msgRow.quickReactBarOpen = false
                            background: Rectangle {
                                color: Theme.surface
                                border.color: Theme.outlineVariant
                                border.width: 1
                                radius: height / 2
                            }
                            contentItem: Row {
                                spacing: 2
                                HoverHandler { id: quickReactBarHover }
                                Repeater {
                                    model: quickReactBar.visible ? ZaloClient.reactionList().slice(0, 6) : []
                                    delegate: Rectangle {
                                        id: quickReactItem
                                        required property var modelData
                                        objectName: "quickReactOption"
                                        width: 32
                                        height: 32
                                        radius: 16
                                        color: quickReactItemMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                                        Text {
                                            anchors.centerIn: parent
                                            text: quickReactItem.modelData.emoji
                                            textFormat: Text.PlainText
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 16
                                            scale: quickReactItemMouse.containsMouse ? 1.2 : 1.0
                                            Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }
                                        }
                                        MouseArea {
                                            id: quickReactItemMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                ZaloClient.reactToMessage(msgRow.msgId, quickReactItem.modelData.key);
                                                quickReactBar.close();
                                            }
                                        }
                                    }
                                }
                                Rectangle {
                                    objectName: "quickReactMore"
                                    width: 32
                                    height: 32
                                    radius: 16
                                    color: quickReactMoreMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                                    ZIcon { anchors.centerIn: parent; name: "plus"; size: 16; color: Theme.surfaceVariantText }
                                    MouseArea {
                                        id: quickReactMoreMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            quickReactBar.close();
                                            msgRow.openReactionPickerRequested(msgRow.msgId);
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

