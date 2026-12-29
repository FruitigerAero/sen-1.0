pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Templates as T
import QtQuick.Layouts
import Sen
import "../widgets/MediaSource.js" as MediaSource

Rectangle {
    id: root
    readonly property bool compactWindow: (Window.window ? Window.window.width : 1000) < 720
    readonly property bool shortWindow: (Window.window ? Window.window.height : 800) < 600
    clip: true
    color: Theme.surface
    border.color: Theme.outlineVariant
    border.width: 1

    property bool presented: true
    property bool interactive: true
    property point overlayOrigin: Qt.point(width / 2, height / 2)
    enabled: interactive
    opacity: presented ? 1.0 : 0.0
    Behavior on opacity {
        NumberAnimation {
            duration: Theme.reduceMotion ? 0 : Theme.motionFast
            easing.type: Theme.easingStandard
        }
    }
    transform: Translate {
        x: (root.presented || Theme.reduceMotion) ? 0 : root.width
        Behavior on x {
            enabled: !Theme.reduceMotion
            NumberAnimation {
                duration: root.presented ? Theme.motionStandard : Theme.motionFast
                easing.type: Theme.easingStandard
            }
        }
    }

    readonly property bool isPinned: ZaloClient.currentConversationPinned
    readonly property bool isMuted: ZaloClient.currentConversationMuted
    readonly property bool hasConversation: ZaloClient.currentConversationId.length > 0
    readonly property int quickActionCount: 2 + (ZaloClient.currentConversationIsGroup ? 1 : 0)
        + (ZaloClient.currentConversationCanShareContact ? 1 : 0) + (ZaloClient.currentConversationCanCreateGroup ? 1 : 0)
    readonly property int quickActionWidth: Math.max(48, Math.min(76, Math.floor((width - 24 - 4 * Math.max(0, quickActionCount - 1)) / Math.max(1, quickActionCount))))

    property var members: []
    property string myRole: ""
    property bool showAllMembers: false
    readonly property int memberLimit: 5
    property var sharedMedia: []
    property var sharedFiles: []
    property var sharedLinks: []
    property bool sharedExpanded: true
    property string shownAvatarThumb: ""
    property string trackedConvId: ""

    function openMemberMenu(memberId: string, memberName: string, memberRole: string, anchorItem: Item): void {
        memberMenu.targetMemberId = memberId;
        memberMenu.targetMemberName = memberName;
        memberMenu.targetMemberRole = memberRole;
        const p = anchorItem.mapToItem(root, anchorItem.width, anchorItem.height);
        const w = memberMenu.width;
        const h = Math.max(memberMenu.height, memberMenu.implicitHeight);
        let mx = p.x - w;
        let my = p.y + 4;
        if (my + h > root.height - 8) my = Math.max(8, p.y - anchorItem.height - h);
        memberMenu.x = Math.max(8, Math.min(mx, root.width - w - 8));
        memberMenu.y = Math.max(8, Math.min(my, root.height - h - 8));
        memberMenu.open();
    }

    function refreshMembers(): void {
        if (!root.visible || !ZaloClient.currentConversationIsGroup) {
            root.members = [];
            root.myRole = "";
            return;
        }
        root.members = ZaloClient.groupMembers(ZaloClient.currentConversationId);
        root.myRole = ZaloClient.myGroupRole(ZaloClient.currentConversationId);
    }

    function refreshShared(): void {
        if (!root.visible) return;
        const cid = ZaloClient.currentConversationId;
        root.sharedMedia = ZaloClient.sharedItemsForConversation(cid, "media", 60);
        root.sharedFiles = ZaloClient.sharedItemsForConversation(cid, "file", 30);
        root.sharedLinks = ZaloClient.sharedItemsForConversation(cid, "link", 30);
    }

    function requestServerShared(): void {
        if (!root.visible || ZaloClient.currentConversationId.length === 0) return;
        ZaloClient.fetchConversationSharedMedia(ZaloClient.currentConversationId);
    }

    function prefetchAvatar(): void {
        if (!root.visible || !root.presented) return;
        if (ZaloClient.currentConversationAvatar.length > 0)
            ZaloClient.requestFullAvatar(ZaloClient.currentConversationId);
    }

    function openAvatar(): void {
        if (!ZaloClient.currentConversationIsGroup) {
            ZaloClient.viewProfile(ZaloClient.currentConversationId);
            return;
        }
        const avatar = ZaloClient.currentConversationAvatar;
        if (avatar.length === 0) return;
        const full = ZaloClient.fullAvatarOf(ZaloClient.currentConversationId);
        root.shownAvatarThumb = full.length > 0 ? "" : avatar;
        if (full.length === 0) root.prefetchAvatar();
        ImageViewerState.show([{
            url: full.length > 0 ? full : avatar,
            thumb: avatar,
            senderName: ZaloClient.currentConversationName,
            isVideo: false
        }], 0);
    }

    function upgradeShownAvatar(threadId: string): void {
        if (root.shownAvatarThumb.length === 0 || threadId !== ZaloClient.currentConversationId) return;
        const full = ZaloClient.fullAvatarOf(threadId);
        if (full.length === 0) return;
        const shown = root.shownAvatarThumb;
        root.shownAvatarThumb = "";
        if (full === shown) return;
        ImageViewerState.replaceShown(shown, [{
            url: full,
            thumb: ZaloClient.currentConversationAvatar,
            senderName: ZaloClient.currentConversationName,
            isVideo: false
        }]);
    }

    function openViewer(msgId: string): void {
        const list = ZaloClient.messageModel.mediaItems();
        let found = -1;
        for (let i = 0; i < list.length; ++i) {
            if (list[i].msgId === msgId) { found = i; break; }
        }
        if (found >= 0) {
            ImageViewerState.show(list, found);
            return;
        }
        let sharedIdx = -1;
        for (let i = 0; i < root.sharedMedia.length; ++i) {
            if (root.sharedMedia[i].msgId === msgId) { sharedIdx = i; break; }
        }
        if (root.sharedMedia.length > 0) {
            ImageViewerState.show(root.sharedMedia, Math.max(0, sharedIdx));
        }
    }

    property string confirmAction: ""
    property string confirmTarget: ""
    property string confirmName: ""
    function askConfirm(action: string, target: string, name: string): void {
        root.confirmAction = action;
        root.confirmTarget = target;
        root.confirmName = name;
        confirmDialog.open();
    }

    function dueLabel(ms: real): string {
        if (!ms || ms <= 0) return "";
        var d = new Date(ms);
        var p = (n) => ("0" + n).slice(-2);
        var text = p(d.getDate()) + "/" + p(d.getMonth() + 1) + " " + p(d.getHours()) + ":" + p(d.getMinutes());
        return (ms < Date.now() ? I18n.t("Quá hạn ", "Overdue ") : I18n.t("Hạn ", "Due ")) + text;
    }

    Component.onCompleted: { root.trackedConvId = ZaloClient.currentConversationId; root.refreshMembers(); root.refreshShared(); root.requestServerShared(); root.prefetchAvatar(); }
    onVisibleChanged: { root.refreshMembers(); root.refreshShared(); root.requestServerShared(); root.prefetchAvatar(); }
    onPresentedChanged: if (root.presented) root.prefetchAvatar()
    Connections {
        target: ZaloClient
        function onCurrentConversationChanged() {
            const cid = ZaloClient.currentConversationId;
            const switched = cid !== root.trackedConvId;
            root.trackedConvId = cid;
            if (switched) root.shownAvatarThumb = "";
            nameEditRow.isEditingName = false;
            nameEditRow.editingConvId = "";
            root.showAllMembers = false;
            root.refreshMembers();
            root.refreshShared();
            root.requestServerShared();
            root.prefetchAvatar();
        }
        function onFullAvatarChanged(threadId: string) {
            root.upgradeShownAvatar(threadId);
        }
        function onGroupMembersChanged(groupId: string) {
            if (groupId === ZaloClient.currentConversationId) root.refreshMembers();
        }
        function onSharedMediaUpdated(convId: string) {
            if (convId === ZaloClient.currentConversationId) root.refreshShared();
        }
    }
    Connections {
        target: ZaloClient.messageModel
        function onRowsInserted() { sharedTimer.restart(); }
        function onModelReset() { sharedTimer.restart(); }
    }
    Timer { id: sharedTimer; interval: 400; onTriggered: root.refreshShared() }

    ZConfirmDialog {
        id: confirmDialog
        maxWidth: 340
        danger: root.confirmAction !== "owner"
        okText: root.confirmAction === "disperse" ? I18n.t("Giải tán", "Disband")
              : root.confirmAction === "owner" ? I18n.t("Chuyển quyền", "Transfer")
              : root.confirmAction === "block" ? I18n.t("Chặn", "Block")
              : root.confirmAction === "leave" ? I18n.t("Rời nhóm", "Leave")
              : I18n.t("Xóa khỏi nhóm", "Remove")
        onAboutToShow: leaveSilentCheck.checked = false
        title: root.confirmAction === "disperse" ? I18n.t("Giải tán nhóm?", "Disband group?")
             : root.confirmAction === "owner" ? I18n.t("Chuyển quyền trưởng nhóm?", "Transfer ownership?")
             : root.confirmAction === "block" ? I18n.t("Chặn khỏi nhóm?", "Block from group?")
             : root.confirmAction === "leave" ? I18n.t("Rời nhóm?", "Leave group?")
             : I18n.t("Xóa thành viên?", "Remove member?")

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 12

            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.surfaceText
                font.family: Theme.fontFamily
                font.pixelSize: 13
                textFormat: Text.PlainText
                text: root.confirmAction === "disperse"
                      ? I18n.t("Tất cả thành viên sẽ bị xóa khỏi nhóm và tin nhắn nhóm sẽ không còn. Không thể hoàn tác.",
                               "Everyone is removed and the group's messages are gone. This cannot be undone.")
                      : root.confirmAction === "owner"
                        ? I18n.t("%1 sẽ trở thành trưởng nhóm, bạn trở thành thành viên.", "%1 becomes the owner; you become a member.").arg(root.confirmName)
                        : root.confirmAction === "block"
                          ? I18n.t("%1 sẽ bị xóa khỏi nhóm và không thể tự tham gia lại cho đến khi được bỏ chặn.",
                                   "%1 is removed and cannot join again until unblocked.").arg(root.confirmName)
                          : root.confirmAction === "leave"
                            ? I18n.t("Bạn sẽ rời khỏi nhóm này và không còn nhận được tin nhắn của nhóm.",
                                     "You will leave this group and stop receiving its messages.")
                            : I18n.t("Xóa %1 khỏi nhóm?", "Remove %1 from the group?").arg(root.confirmName)
            }

            ZCheckBox {
                id: leaveSilentCheck
                visible: root.confirmAction === "leave"
                Layout.fillWidth: true
                checked: false
                text: I18n.t("Rời nhóm trong im lặng (không thông báo cho thành viên khác)",
                             "Leave quietly (don't notify other members)")
                onToggled: (value) => leaveSilentCheck.checked = value
            }
        }

        onAccepted: {
            const gid = ZaloClient.currentConversationId;
            if (root.confirmAction === "disperse") ZaloClient.disperseGroup(gid);
            else if (root.confirmAction === "owner") ZaloClient.transferGroupOwner(gid, root.confirmTarget);
            else if (root.confirmAction === "kick") ZaloClient.removeMemberFromGroup(gid, root.confirmTarget);
            else if (root.confirmAction === "block") ZaloClient.groupAdmin.setBlocked(gid, root.confirmTarget, true);
            else if (root.confirmAction === "leave") ZaloClient.leaveGroup(gid, leaveSilentCheck.checked);
        }
    }

    function reminderMs(): real {
        const dm = /^(\d{1,2})\/(\d{1,2})\/(\d{4})$/.exec(remDate.text.trim());
        const tm = /^(\d{1,2}):(\d{2})$/.exec(remTime.text.trim());
        if (!dm || !tm) return -1;
        const day = parseInt(dm[1]), month = parseInt(dm[2]), year = parseInt(dm[3]);
        const hour = parseInt(tm[1]), minute = parseInt(tm[2]);
        if (month < 1 || month > 12 || hour > 23 || minute > 59) return -1;
        const dd = new Date(year, month - 1, day, hour, minute);
        if (dd.getDate() !== day || dd.getMonth() !== month - 1) return -1;
        return dd.getTime() > Date.now() ? dd.getTime() : -1;
    }

    ZConfirmDialog {
        id: reminderDialog
        maxWidth: 320
        title: I18n.t("Thêm nhắc hẹn", "Add reminder")
        okEnabled: remTitle.text.trim().length > 0 && root.reminderMs() > 0
        okText: I18n.t("Thêm", "Add")
        onAboutToShow: {
            const d = new Date(Date.now() + 3600000);
            const p = (n) => ("0" + n).slice(-2);
            remTitle.text = "";
            remEmoji.text = "⏰";
            remDate.text = p(d.getDate()) + "/" + p(d.getMonth() + 1) + "/" + d.getFullYear();
            remTime.text = p(d.getHours()) + ":" + p(d.getMinutes());
            remRepeat.currentIndex = 0;
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8
            ZTextField {
                id: remTitle
                Layout.fillWidth: true
                placeholderText: I18n.t("Nội dung nhắc hẹn", "Reminder title")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ZTextField { id: remDate; Layout.fillWidth: true; placeholderText: "dd/MM/yyyy" }
                ZTextField { id: remTime; Layout.preferredWidth: 90; placeholderText: "HH:mm" }
            }
            Text {
                textFormat: Text.PlainText
                visible: (remDate.text.length > 0 || remTime.text.length > 0) && root.reminderMs() < 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: I18n.t("Nhập ngày dd/MM/yyyy và giờ HH:mm trong tương lai.", "Enter a future date as dd/MM/yyyy and time as HH:mm.")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
                color: Theme.badgeRed
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ZTextField { id: remEmoji; Layout.preferredWidth: 70; placeholderText: "⏰" }
                ZComboBox {
                    id: remRepeat
                    Layout.fillWidth: true
                    model: [I18n.t("Không lặp", "No repeat"), I18n.t("Hàng ngày", "Daily"),
                            I18n.t("Hàng tuần", "Weekly"), I18n.t("Hàng tháng", "Monthly")]
                }
            }
        }
        onAccepted: {
            const t = remTitle.text.trim();
            if (t.length === 0) return;
            const ms = root.reminderMs();
            if (ms <= 0) return;
            ZaloClient.createReminder(t, ms, remEmoji.text.trim(), remRepeat.currentIndex);
        }
    }

    component QuickAction: ColumnLayout {
        id: qa
        property string iconName: ""
        property string caption: ""
        property bool active: false
        property bool actionEnabled: true
        readonly property int circleSize: Math.min(36, Math.max(28, root.quickActionWidth - 6))
        signal triggered()

        spacing: 8
        Layout.preferredWidth: root.quickActionWidth
        Layout.alignment: Qt.AlignTop
        Accessible.role: Accessible.Button
        Accessible.name: qa.caption
        Accessible.onPressAction: if (qa.actionEnabled) qa.triggered()

        Rectangle {
            objectName: "quickActionCircle"
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: qa.circleSize
            Layout.preferredHeight: qa.circleSize
            radius: Theme.shapeControl
            opacity: qa.actionEnabled ? 1.0 : 0.5
            color: qa.active ? ThemeManager.accentTonalColor
                             : (qaMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh)

            ZIcon {
                anchors.centerIn: parent
                name: qa.iconName
                size: 18
                color: qa.active ? ThemeManager.accentTonalTextColor : Theme.surfaceText
            }

            MouseArea {
                id: qaMouse
                anchors.fill: parent
                enabled: qa.actionEnabled
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: qa.triggered()
            }
        }

        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: qa.caption
            font.family: Theme.fontFamily
            font.pixelSize: 11
            color: Theme.surfaceVariantText
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            Layout.preferredHeight: Math.ceil(font.pixelSize * 2.8)
            verticalAlignment: Text.AlignTop
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 56

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: root.compactWindow ? 8 : 16
                anchors.rightMargin: 12
                spacing: 8

                ZIconButton {
                    objectName: "infoBackButton"
                    visible: root.compactWindow
                    iconName: "arrow_left"
                    iconSize: 16
                    tooltip: I18n.t("Quay lại cuộc trò chuyện", "Back to the chat")
                    onClicked: ZaloClient.toggleConversationInfo()
                }

                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: I18n.t("Thông tin hội thoại", "Conversation info")
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                    elide: Text.ElideRight
                }

                Rectangle {
                    visible: !root.compactWindow
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    radius: Theme.shapeLarge
                    color: closeInfoMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor

                    ZIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 16
                        color: Theme.surfaceVariantText
                    }

                    MouseArea {
                        id: closeInfoMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Đóng", "Close")
                        onClicked: ZaloClient.toggleConversationInfo()
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.outlineVariant
            }
        }

        ScrollView {
            id: bodyScroll
            objectName: "infoScroll"
            ScrollBar.vertical.objectName: "infoScrollBar"
            Layout.fillWidth: true
            Layout.fillHeight: true
            leftPadding: 8
            rightPadding: 8
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                width: bodyScroll.availableWidth
                spacing: 16

                Item { Layout.preferredHeight: 4 }
                ColumnLayout {
                    objectName: "sharedSection"
                    visible: root.hasConversation
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Đã chia sẻ", "Shared")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            objectName: "sharedCollapseBtn"
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            radius: Theme.shapeLarge
                            color: sharedCollapseMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon {
                                anchors.centerIn: parent
                                name: "chevron_down"
                                size: 14
                                color: Theme.surfaceVariantText
                                rotation: root.sharedExpanded ? 0 : -90
                            }
                            MouseArea {
                                id: sharedCollapseMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: root.sharedExpanded ? I18n.t("Thu gọn", "Collapse") : I18n.t("Mở rộng", "Expand")
                                onClicked: root.sharedExpanded = !root.sharedExpanded
                            }
                        }
                    }

                    ColumnLayout {
                    visible: root.sharedExpanded
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        textFormat: Text.PlainText
                        objectName: "sharedPhotosLabel"
                        visible: root.sharedMedia.length > 0
                        text: I18n.t("Ảnh", "Photos")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    GridLayout {
                        visible: root.sharedMedia.length > 0
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 8
                        Repeater {
                            model: root.sharedMedia.slice(0, 6)
                            delegate: Item {
                                id: mediaCell
                                required property string thumb
                                required property bool isVideo
                                Layout.fillWidth: true
                                Layout.preferredHeight: width
                                Rectangle {
                                    anchors.fill: parent
                                    radius: Theme.shapeMedium
                                    color: Theme.mediaPlaceholder
                                    ZIcon {
                                        objectName: "sharedMediaGlyph"
                                        anchors.centerIn: parent
                                        visible: !(mediaThumb.status === Image.Ready && mediaThumb.source.toString().length > 0)
                                                 && !mediaCell.isVideo
                                        name: "image"
                                        size: 20
                                        color: Theme.surfaceVariantText
                                    }
                                }
                                Image {
                                    id: mediaThumb
                                    anchors.fill: parent
                                    source: (mediaCell.thumb || "").length > 0 ? MediaSource.toSource(mediaCell.thumb) : ""
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectCrop
                                    sourceSize.width: 160
                                    clip: true
                                }
                                ZIcon {
                                    visible: mediaCell.isVideo
                                    anchors.centerIn: parent
                                    name: "play"
                                    size: 20
                                    color: "#FFFFFF"
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.openViewer(mediaCell.msgId)
                                }
                            }
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: root.sharedMedia.length === 0
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: I18n.t("Chưa có ảnh/video trong các tin nhắn đã tải", "No photos or videos in the loaded messages")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                    }

                    Text {
                        textFormat: Text.PlainText
                        Layout.topMargin: 8
                        text: I18n.t("Tệp", "Files")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    Repeater {
                        model: root.sharedFiles.slice(0, 5)
                        delegate: Rectangle {
                            id: fileLine
                            objectName: "sharedFileRow"
                            required property string title
                            required property string url
                            Layout.fillWidth: true
                            implicitHeight: 36
                            radius: Theme.shapeSmall
                            color: fileRowMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : Theme.surfaceHigh
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                anchors.right: parent.right
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: fileLine.title
                                elide: Text.ElideMiddle
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: Theme.surfaceText
                            }
                            MouseArea {
                                id: fileRowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.openFileMessage(fileLine.url, fileLine.title)
                            }
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: root.sharedFiles.length === 0
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: I18n.t("Chưa có file trong các tin nhắn đã tải", "No files in the loaded messages")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                    }

                    Text {
                        textFormat: Text.PlainText
                        Layout.topMargin: 8
                        text: I18n.t("Liên kết", "Links")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    Repeater {
                        model: root.sharedLinks.slice(0, 5)
                        delegate: Rectangle {
                            id: linkLine
                            required property string title
                            required property string url
                            Layout.fillWidth: true
                            implicitHeight: 36
                            radius: Theme.shapeSmall
                            color: linkRowMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : Theme.surfaceHigh
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                anchors.right: parent.right
                                anchors.rightMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: linkLine.title
                                elide: Text.ElideRight
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: Theme.linkColor
                            }
                            MouseArea {
                                id: linkRowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.openLink(linkLine.url)
                            }
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: root.sharedLinks.length === 0
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: I18n.t("Chưa có link trong các tin nhắn đã tải", "No links in the loaded messages")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                    }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    spacing: 8

                    Item {
                        objectName: "infoAvatarBox"
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 64
                        Layout.preferredHeight: 64

                        ZAvatar {
                            anchors.fill: parent
                            size: 64
                            avatarUrl: ZaloClient.currentConversationAvatar
                            name: ZaloClient.currentConversationName
                            isGroup: ZaloClient.currentConversationIsGroup
                            isVerified: ZaloClient.currentConversationIsOfficial || ZaloClient.currentConversationIsCloud
                            memberCount: ZaloClient.currentConversationMemberCount
                            memberAvatars: ZaloClient.currentConversationIsGroup ? ZaloClient.groupComposite(ZaloClient.currentConversationId, ZaloClient.currentConversationMemberCount) : []
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: (!ZaloClient.currentConversationIsGroup || ZaloClient.currentConversationAvatar.length > 0)
                                         ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: root.openAvatar()
                            ToolTip.visible: containsMouse && (!ZaloClient.currentConversationIsGroup || ZaloClient.currentConversationAvatar.length > 0)
                            ToolTip.text: !ZaloClient.currentConversationIsGroup
                                          ? I18n.t("Xem thông tin cá nhân", "View profile")
                                          : I18n.t("Xem ảnh đại diện nhóm", "View group avatar")
                        }

                        Rectangle {
                            visible: ZaloClient.currentConversationIsGroup && (root.myRole === "owner" || root.myRole === "admin")
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.rightMargin: -4
                            anchors.bottomMargin: -4
                            width: 26
                            height: 26
                            radius: Theme.shapeLarge
                            color: groupPhotoMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh
                            border.color: Theme.surface
                            border.width: 2
                            ZIcon { anchors.centerIn: parent; name: "photo_camera"; size: 14; color: Theme.surfaceText }
                            MouseArea {
                                id: groupPhotoMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: groupPhotoDialog.open()
                                ToolTip.visible: containsMouse
                                ToolTip.text: I18n.t("Đổi ảnh nhóm", "Change group photo")
                            }
                        }
                        ZFilePicker {
                            id: groupPhotoDialog
                            title: I18n.t("Chọn ảnh nhóm", "Choose the group photo")
                            nameFilters: [I18n.t("Hình ảnh (*.jpg *.jpeg *.png *.webp)", "Images (*.jpg *.jpeg *.png *.webp)")]
                            onAccepted: ZaloClient.changeGroupAvatar(ZaloClient.currentConversationId, selectedFile.toString())
                        }
                    }

                    RowLayout {
                        id: nameEditRow
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        spacing: 8

                        property bool isEditingName: false
                        property string editingConvId: ""

                        function commitRename(): void {
                            const cid = nameEditRow.editingConvId;
                            if (cid.length > 0 && cid === ZaloClient.currentConversationId) {
                                const trimmed = nameEditField.text.trim();
                                if (trimmed.length > 0 || !ZaloClient.currentConversationIsGroup) {
                                    if (ZaloClient.currentConversationIsGroup) {
                                        ZaloClient.changeGroupName(cid, trimmed);
                                    } else {
                                        ZaloClient.changeFriendAlias(cid, trimmed);
                                    }
                                }
                            }
                            nameEditRow.isEditingName = false;
                            nameEditRow.editingConvId = "";
                        }

                        Item {
                            visible: renameButton.visible
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                        }

                        Text {
                            visible: !nameEditRow.isEditingName
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: ZaloClient.currentConversationName
                            textFormat: Text.PlainText
                            font.family: Theme.fontFamily
                            font.weight: Font.Medium
                            font.pixelSize: 16
                            color: Theme.surfaceText
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                        }

                        Rectangle {
                            id: renameButton
                            visible: !nameEditRow.isEditingName && root.hasConversation && !ZaloClient.currentConversationIsCloud && !ZaloClient.currentConversationIsOfficial
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            radius: Theme.shapeLarge
                            color: renameHover.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "edit"; size: 14; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: renameHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    nameEditRow.editingConvId = ZaloClient.currentConversationId
                                    nameEditRow.isEditingName = true
                                    nameEditField.text = ZaloClient.currentConversationName
                                    nameEditField.forceActiveFocus()
                                }
                            }
                            ToolTip.visible: renameHover.containsMouse
                            ToolTip.text: ZaloClient.currentConversationIsGroup ? I18n.t("Đổi tên nhóm", "Rename group") : I18n.t("Đổi biệt danh", "Edit alias")
                        }

                        TextField {
                            id: nameEditField
                            visible: nameEditRow.isEditingName
                            Layout.fillWidth: true
                            color: Theme.surfaceText
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            background: Rectangle {
                                color: Theme.surfaceHigh
                                radius: 4
                                border.color: Theme.zaloBlue
                                border.width: 1
                            }
                            onAccepted: nameEditRow.commitRename()
                        }

                        Rectangle {
                            visible: nameEditRow.isEditingName
                            width: 24
                            height: 24
                            radius: Theme.shapeLarge
                            color: Theme.zaloBlue
                            ZIcon { anchors.centerIn: parent; name: "check"; size: 14; color: "#FFFFFF" }
                            MouseArea {
                                id: nameEditSaveMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Lưu", "Save")
                                onClicked: nameEditRow.commitRename()
                            }
                        }
                    }
                }

                RowLayout {
                    objectName: "infoQuickActions"
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 4

                    QuickAction {
                        actionEnabled: root.hasConversation
                        iconName: root.isMuted ? "bell_off" : "bell"
                        active: root.isMuted
                        caption: root.isMuted ? I18n.t("Bật thông báo", "Unmute") : I18n.t("Tắt thông báo", "Mute")
                        onTriggered: ZaloClient.muteConversation(ZaloClient.currentConversationId)
                    }

                    QuickAction {
                        actionEnabled: root.hasConversation
                        iconName: "pin"
                        active: root.isPinned
                        caption: root.isPinned ? I18n.t("Bỏ ghim", "Unpin") : I18n.t("Ghim hội thoại", "Pin chat")
                        onTriggered: ZaloClient.pinConversation(ZaloClient.currentConversationId)
                    }

                    QuickAction {
                        visible: ZaloClient.currentConversationIsGroup
                        actionEnabled: root.hasConversation
                        iconName: "poll"
                        caption: I18n.t("Bình chọn", "Poll")
                        onTriggered: ZaloClient.openCreatePollModal()
                    }

                    QuickAction {
                        visible: ZaloClient.currentConversationCanShareContact
                        actionEnabled: root.hasConversation
                        iconName: "contact_card"
                        caption: I18n.t("Chia sẻ danh thiếp", "Share card")
                        onTriggered: ZaloClient.openShareCard(ZaloClient.currentConversationId, ZaloClient.currentConversationName)
                    }

                    QuickAction {
                        visible: ZaloClient.currentConversationCanCreateGroup
                        actionEnabled: root.hasConversation
                        iconName: "group_add"
                        caption: ZaloClient.currentConversationIsGroup ? I18n.t("Thêm thành viên", "Add member") : I18n.t("Tạo nhóm", "Create group")
                        onTriggered: ZaloClient.currentConversationIsGroup ? ZaloClient.groupAdmin.openManage(ZaloClient.currentConversationId) : ZaloClient.openCreateGroup()
                    }
                }

                ColumnLayout {
                    visible: ZaloClient.currentConversationIsGroup
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: Theme.outlineVariant
                    }

                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Cài đặt nhóm", "Group settings")
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        radius: Theme.shapeSmall
                        color: manageHover.containsMouse ? Theme.secondaryContainer : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8
                            ZIcon { name: "settings"; size: 16; color: Theme.surfaceVariantText }
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: I18n.t("Quản lý nhóm", "Manage group")
                                elide: Text.ElideRight
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: Theme.surfaceText
                            }
                            ZIcon { name: "chevron_right"; size: 14; color: Theme.surfaceVariantText }
                        }
                        MouseArea {
                            id: manageHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.groupAdmin.openManage(ZaloClient.currentConversationId)
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        radius: Theme.shapeSmall
                        color: leaveHover.containsMouse ? ThemeManager.errorBackgroundColor : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8

                            ZIcon {
                                name: "leave"
                                size: 16
                                color: Theme.badgeRed
                            }

                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: I18n.t("Rời nhóm", "Leave group")
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: Theme.badgeRed
                            }
                        }

                        MouseArea {
                            id: leaveHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.askConfirm("leave", "", "")
                        }
                    }

                    Rectangle {
                        visible: root.myRole === "owner"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        radius: Theme.shapeSmall
                        color: disperseHover.containsMouse ? ThemeManager.errorBackgroundColor : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 8
                            ZIcon { name: "trash"; size: 16; color: Theme.badgeRed }
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: I18n.t("Giải tán nhóm", "Disband group")
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: Theme.badgeRed
                            }
                        }
                        MouseArea {
                            id: disperseHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.askConfirm("disperse", "", "")
                        }
                    }
                }

                Rectangle {
                    visible: ZaloClient.currentConversationIsGroup
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.outlineVariant
                }

                ColumnLayout {
                    id: autoDeleteSection
                    visible: root.hasConversation && !ZaloClient.currentConversationIsCloud && !ZaloClient.currentConversationIsOfficial
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    spacing: 8

                    property double curTtl: 0
                    readonly property list<int> ttlOptions: [0, 86400000, 604800000, 1209600000]
                    function refreshTtl(): void {
                        autoDeleteSection.curTtl = ZaloClient.conversationAutoDelete(ZaloClient.currentConversationId);
                    }
                    function ttlIndex(): int {
                        if (autoDeleteSection.curTtl <= 0) return 0;
                        if (autoDeleteSection.curTtl < 604800000) return 1;
                        if (autoDeleteSection.curTtl < 1209600000) return 2;
                        return 3;
                    }
                    Component.onCompleted: autoDeleteSection.refreshTtl()
                    Connections {
                        target: ZaloClient
                        function onConversationFlagsChanged() { autoDeleteSection.refreshTtl(); }
                        function onCurrentConversationChanged() { autoDeleteSection.refreshTtl(); }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ZIcon { name: "clock"; size: 16; color: ThemeManager.accentTonalTextColor }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Tin nhắn tự xóa", "Disappearing messages")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                            wrapMode: Text.WordWrap
                            Layout.minimumWidth: Theme.dp(90)
                        }
                        ZComboBox {
                            id: ttlCombo
                            chromeMinimumWidth: Theme.dp(72)
                            implicitHeight: 28
                            font.pixelSize: 12
                            model: [
                                I18n.t("Tắt", "Off"),
                                I18n.t("1 ngày", "1 day"),
                                I18n.t("7 ngày", "7 days"),
                                I18n.t("14 ngày", "14 days")
                            ]
                            currentIndex: autoDeleteSection.ttlIndex()
                            onActivated: function(idx) {
                                ZaloClient.setConversationAutoDelete(ZaloClient.currentConversationId,
                                                                     autoDeleteSection.ttlOptions[idx] || 0);
                            }
                        }
                    }
                }

                Rectangle {
                    id: hideRow
                    objectName: "infoHideRow"
                    property bool hiddenNow: false
                    property bool canHide: false
                    function refresh(): void {
                        hideRow.hiddenNow = ZaloClient.isConversationHidden(ZaloClient.currentConversationId);
                        hideRow.canHide = ZaloClient.canHideConversation(ZaloClient.currentConversationId);
                    }
                    visible: root.hasConversation && !ZaloClient.currentConversationIsCloud && (hideRow.hiddenNow || hideRow.canHide)
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.preferredHeight: 36
                    radius: Theme.shapeSmall
                    color: hideRowMouse.containsMouse ? Theme.surfaceHighest : ThemeManager.hoverClearColor
                    Component.onCompleted: hideRow.refresh()
                    Connections {
                        target: ZaloClient
                        function onConversationFlagsChanged() { hideRow.refresh(); }
                        function onCurrentConversationChanged() { hideRow.refresh(); }
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        spacing: 8
                        ZIcon { name: "eye_off"; size: 16; color: Theme.surfaceVariantText }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: hideRow.hiddenNow ? I18n.t("Bỏ ẩn trò chuyện", "Unhide conversation")
                                                    : I18n.t("Ẩn trò chuyện", "Hide conversation")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                        }
                    }
                    MouseArea {
                        id: hideRowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: ZaloClient.requestHiddenFlow(hideRow.hiddenNow ? "unhide" : "hide",
                                                                ZaloClient.currentConversationId, true)
                    }
                }

                Rectangle {
                    visible: root.hasConversation
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.outlineVariant
                }

                ColumnLayout {
                    visible: root.hasConversation
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ZIcon { name: "reminder"; size: 16; color: Theme.zaloBlue }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Nhắc hẹn", "Reminders")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Rectangle {
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26
                            radius: Theme.shapeLarge
                            color: addReminderMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "plus"; size: 15; color: Theme.zaloBlue }
                            MouseArea {
                                id: addReminderMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: reminderDialog.open()
                                ToolTip.visible: containsMouse
                                ToolTip.text: I18n.t("Thêm nhắc hẹn", "Add reminder")
                            }
                        }
                    }

                    Text {
                        visible: ZaloClient.reminders.length === 0
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: ZaloClient.isLoadingReminders ? I18n.t("Đang tải…", "Loading…")
                                                            : I18n.t("Chưa có nhắc hẹn nào", "No reminders yet")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }

                    Repeater {
                        model: ZaloClient.reminders
                        delegate: Rectangle {
                            id: remRow
                            required property string emoji
                            required property string title
                            required property double startTime
                            required property string id
                            readonly property string remEmoji: emoji || ""
                            readonly property string remTitle: title || ""
                            readonly property double remStartTime: startTime || 0
                            readonly property string remId: id || ""
                            Layout.fillWidth: true
                            implicitHeight: Math.max(42, remRowLayout.implicitHeight + 8)
                            radius: Theme.shapeSmall
                            color: remRowMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            MouseArea { id: remRowMouse; anchors.fill: parent; hoverEnabled: true }
                            ToolTip.visible: remRowMouse.containsMouse && remRow.remTitle.length > 0
                            ToolTip.delay: 400
                            ToolTip.text: remRow.remTitle + "\n" + root.dueLabel(remRow.remStartTime)
                            RowLayout {
                                id: remRowLayout
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 4
                                spacing: 8
                                Text {
                                    textFormat: Text.PlainText
                                    text: remRow.remEmoji.length > 0 ? remRow.remEmoji : "⏰"
                                    font.pixelSize: 16
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Text {
                                        id: remTitleText
                                        Layout.fillWidth: true
                                        text: ZaloClient.linkifyText(remRow.remTitle)
                                        textFormat: Text.StyledText
                                        linkColor: Theme.linkColor
                                        onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                        HoverHandler { cursorShape: remTitleText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                                        wrapMode: Text.WordWrap
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        color: Theme.surfaceText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: text.length > 0
                                        textFormat: Text.PlainText
                                        text: root.dueLabel(remRow.remStartTime)
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        color: Theme.surfaceVariantText
                                    }
                                }
                                Rectangle {
                                    Layout.preferredWidth: 26
                                    Layout.preferredHeight: 26
                                    radius: Theme.shapeLarge
                                    color: remDelMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                                    ZIcon { anchors.centerIn: parent; name: "trash"; size: 14; color: Theme.badgeRed }
                                    MouseArea {
                                        id: remDelMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.delay: 350
                                        ToolTip.text: I18n.t("Xóa nhắc hẹn", "Delete reminder")
                                        onClicked: ZaloClient.removeReminder(remRow.remId)
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.outlineVariant
                }

                ColumnLayout {
                    visible: ZaloClient.currentConversationIsGroup && root.hasConversation
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ZIcon { name: "contacts"; size: 16; color: Theme.zaloBlue }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: {
                                let label = I18n.t("Thành viên", "Members") + " ("
                                            + Math.max(ZaloClient.currentConversationMemberCount, root.members.length) + ")";
                                const online = ZaloClient.presenceRevision >= 0
                                               ? ZaloClient.onlineMemberCount(ZaloClient.currentConversationId) : 0;
                                if (online > 0) label += I18n.t(" · %1 đang hoạt động", " · %1 online").arg(online);
                                return label;
                            }
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Text {
                            visible: root.members.length > root.memberLimit
                            textFormat: Text.PlainText
                            text: root.showAllMembers ? I18n.t("Thu gọn", "Collapse") : I18n.t("Xem tất cả", "Show all")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.zaloBlue
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.showAllMembers = !root.showAllMembers
                            }
                        }
                    }

                    ZDelayedLoading {
                        id: membersLoader
                        Layout.fillWidth: true
                        loading: root.members.length === 0 && ZaloClient.isLoggedIn
                        skeletonRows: 3
                    }
                    Text {
                        visible: root.members.length === 0 && (!ZaloClient.isLoggedIn || membersLoader.slow)
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: ZaloClient.isLoggedIn ? I18n.t("Đang tải danh sách thành viên…", "Loading members…")
                                                    : I18n.t("Cần kết nối để xem thành viên", "Connect to see members")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }

                    ListView {
                        id: membersList
                        Layout.fillWidth: true
                        Layout.preferredHeight: root.showAllMembers ? Math.min(contentHeight, 360) : contentHeight
                        clip: true
                        interactive: root.showAllMembers && contentHeight > height
                        boundsBehavior: Flickable.StopAtBounds
                        cacheBuffer: 160
                        reuseItems: true
                        model: root.showAllMembers ? root.members : root.members.slice(0, root.memberLimit)
                        ScrollBar.vertical: ScrollBar { policy: root.showAllMembers && membersList.contentHeight > membersList.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                        delegate: Rectangle {
                            id: memberRow
                            objectName: "infoMemberRow"
                            required property string id
                            required property string name
                            required property string avatar
                            required property string role
                            required property bool isMe
                            readonly property string memberId: id || ""
                            readonly property string memberName: name || ""
                            readonly property string memberAvatar: avatar || ""
                            readonly property string memberRole: role || "member"
                            readonly property bool memberIsMe: !!isMe
                            readonly property bool canManage: !memberRow.memberIsMe
                                && (root.myRole === "owner" || (root.myRole === "admin" && memberRow.memberRole === "member"))
                            width: membersList.width
                            height: Math.max(44, memberRowLayout.implicitHeight + 8)
                            radius: Theme.shapeSmall
                            color: memberHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            HoverHandler { id: memberHover }

                            RowLayout {
                                id: memberRowLayout
                                anchors.fill: parent
                                anchors.leftMargin: 4
                                anchors.rightMargin: 4
                                spacing: 8
                                ZAvatar {
                                    objectName: "infoMemberAvatar"
                                    size: 32
                                    avatarUrl: memberRow.memberAvatar
                                    name: memberRow.memberName
                                    isOnline: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserOnline(memberRow.memberId)
                                    isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(memberRow.memberId)
                                    presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(memberRow.memberId) : ""
                                    showStatusDot: !memberRow.memberIsMe
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Text {
                                        Layout.fillWidth: true
                                        text: (memberRow.memberName.length > 0 ? memberRow.memberName : I18n.t("Đang tải tên…", "Loading name…"))
                                              + (memberRow.memberIsMe ? I18n.t(" (Bạn)", " (You)") : "")
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        color: memberRow.memberName.length > 0 ? Theme.surfaceText : Theme.surfaceVariantText
                                    }
                                    Text {
                                        visible: memberRow.memberRole !== "member"
                                        textFormat: Text.PlainText
                                        text: memberRow.memberRole === "owner" ? I18n.t("Trưởng nhóm", "Owner") : I18n.t("Phó nhóm", "Deputy")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        color: Theme.zaloBlue
                                    }
                                }
                                Rectangle {
                                    id: moreBtn
                                    visible: memberRow.canManage && (memberHover.hovered || (memberMenu.visible && memberMenu.targetMemberId === memberRow.memberId))
                                    Layout.preferredWidth: 26
                                    Layout.preferredHeight: 26
                                    radius: Theme.shapeLarge
                                    color: moreMouse.containsMouse ? Theme.secondaryContainer : ThemeManager.hoverClearColor
                                    ZIcon { anchors.centerIn: parent; name: "more_horiz"; size: 16; color: Theme.surfaceVariantText }
                                    MouseArea {
                                        id: moreMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.delay: 350
                                        ToolTip.text: I18n.t("Tùy chọn thành viên", "Member options")
                                        onClicked: root.openMemberMenu(memberRow.memberId, memberRow.memberName,
                                                                       memberRow.memberRole, moreBtn)
                                    }
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                z: -1
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (!memberRow.memberIsMe) ZaloClient.viewProfile(memberRow.memberId)
                            }
                        }
                    }

                }


                Item { Layout.preferredHeight: 12 }
            }
        }
    }

    ZPopup {
        id: memberMenu
        property string targetMemberId: ""
        property string targetMemberName: ""
        property string targetMemberRole: "member"
        width: 220
        padding: 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { color: Theme.surface; radius: Theme.shapeMedium; border.color: Theme.outlineVariant; border.width: 1 }
        contentItem: ColumnLayout {
            spacing: 2
            ZMenuRow {
                visible: root.myRole === "owner"
                label: memberMenu.targetMemberRole === "admin" ? I18n.t("Gỡ quyền phó nhóm", "Remove as deputy")
                                                               : I18n.t("Thêm làm phó nhóm", "Make deputy")
                onTriggered: {
                    memberMenu.close();
                    ZaloClient.setGroupDeputy(ZaloClient.currentConversationId, memberMenu.targetMemberId,
                                              memberMenu.targetMemberRole !== "admin");
                }
            }
            ZMenuRow {
                visible: root.myRole === "owner"
                label: I18n.t("Chuyển quyền trưởng nhóm", "Transfer ownership")
                onTriggered: {
                    memberMenu.close();
                    root.askConfirm("owner", memberMenu.targetMemberId, memberMenu.targetMemberName);
                }
            }
            ZMenuRow {
                label: I18n.t("Xóa khỏi nhóm", "Remove from group")
                onTriggered: {
                    memberMenu.close();
                    root.askConfirm("kick", memberMenu.targetMemberId, memberMenu.targetMemberName);
                }
            }
            ZMenuRow {
                label: I18n.t("Chặn khỏi nhóm", "Block from group")
                onTriggered: {
                    memberMenu.close();
                    root.askConfirm("block", memberMenu.targetMemberId, memberMenu.targetMemberName);
                }
            }
        }
    }
}
