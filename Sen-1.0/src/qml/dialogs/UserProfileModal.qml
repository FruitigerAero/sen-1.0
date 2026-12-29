pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen
import "../widgets/MediaSource.js" as MediaSource

Item {
    id: root
    anchors.fill: parent
    z: 999

    property bool presented: true
    property bool interactive: true
    property point overlayOrigin: Qt.point(width / 2, height / 2)
    enabled: interactive

    property bool isEditing: false
    property bool detailsExpanded: false
    property int editGender: ZaloClient.profileGender
    property string avatarShownThumb: ""
    property string avatarShownUser: ""
    property bool friendRequestPending: false
    property string friendRequestTarget: ""
    property string friendRequestSentTo: ""

    Connections {
        target: ZaloClient
        function onFriendRequestFinished(ok: bool, message: string): void {
            if (!root.friendRequestPending) return;
            root.friendRequestPending = false;
            if (ok) root.friendRequestSentTo = root.friendRequestTarget;
            ZaloClient.showNotice(message);
        }
    }

    function cancelEditing(): bool {
        if (!statusCard.editingStatus) return false;
        statusCard.editingStatus = false;
        return true;
    }

    // Bento profile state: only details Sen actually has are shown below.
    property var sharedMedia: []
    property var sharedFiles: []
    property bool chatHidden: false
    property bool chatCanHide: false
    property bool chatPinned: false
    property bool chatMuted: false
    readonly property bool hasDirectChat: ZaloClient.profileUserId.length > 0
        && !ZaloClient.profileIsSelf && !ZaloClient.profileIsOfficial
        && ZaloClient.profileUserId !== ZaloClient.myCloudId
        && ZaloClient.conversationModel.contains(ZaloClient.profileUserId)
    readonly property bool showShared: root.hasDirectChat && !root.chatHidden
    readonly property bool canCallProfile: ZaloClient.profileUserId.length > 0
        && !ZaloClient.profileIsSelf && !ZaloClient.profileIsOfficial
        && ZaloClient.profileUserId !== ZaloClient.myCloudId

    function refreshChatState(): void {
        root.chatHidden = ZaloClient.isConversationHidden(ZaloClient.profileUserId);
        root.chatCanHide = ZaloClient.canHideConversation(ZaloClient.profileUserId);
        root.chatPinned = ZaloClient.conversationPinned(ZaloClient.profileUserId);
        root.chatMuted = ZaloClient.conversationMuted(ZaloClient.profileUserId);
    }
    function refreshShared(): void {
        if (!root.showShared) {
            root.sharedMedia = [];
            root.sharedFiles = [];
            return;
        }
        root.sharedMedia = ZaloClient.sharedItemsForConversation(ZaloClient.profileUserId, "media", 6);
        root.sharedFiles = ZaloClient.sharedItemsForConversation(ZaloClient.profileUserId, "file", 5);
    }
    function refreshProfileExtras(): void {
        root.refreshChatState();
        root.refreshShared();
        if (root.showShared) ZaloClient.fetchConversationSharedMedia(ZaloClient.profileUserId);
    }
    function presenceText(): string {
        if (ZaloClient.profileIsInactive)
            return I18n.t("Tài khoản đã ngừng hoạt động", "Account no longer active");
        if (ZaloClient.presenceRevision >= 0 && ZaloClient.isUserOnline(ZaloClient.profileUserId))
            return I18n.t("Đang hoạt động", "Active now");
        return "";
    }
    function birthdayText(): string {
        var raw = (ZaloClient.profileDob || "").trim();
        var parts = raw.split("/");
        if (parts.length === 3) {
            var day = parseInt(parts[0]);
            var month = parseInt(parts[1]);
            if (day >= 1 && day <= 31 && month >= 1 && month <= 12) {
                var monthsEn = ["January", "February", "March", "April", "May", "June",
                                "July", "August", "September", "October", "November", "December"];
                if (ZaloClient.appLanguage === "vi")
                    return day + " tháng " + month;
                return day + " " + monthsEn[month - 1];
            }
        }
        return raw;
    }
    function openProfileAvatar(): void {
        const avatar = ZaloClient.profileAvatar;
        if ((avatar || "").length === 0) return;
        const full = ZaloClient.profileFullAvatar;
        const url = full.length > 0 ? full : avatar;
        root.avatarShownThumb = full.length > 0 ? "" : avatar;
        root.avatarShownUser = ZaloClient.profileUserId;
        ImageViewerState.show([{
            url: url,
            thumb: avatar,
            senderName: ZaloClient.profileDisplayName,
            isVideo: false
        }], 0);
    }
    function upgradeProfileAvatar(threadId: string): void {
        if (root.avatarShownThumb.length === 0 || threadId !== root.avatarShownUser
                || threadId !== ZaloClient.profileUserId) return;
        const full = ZaloClient.profileFullAvatar;
        if (full.length === 0) return;
        const shown = root.avatarShownThumb;
        root.avatarShownThumb = "";
        if (full === shown) return;
        ImageViewerState.replaceShown(shown, [{
            url: full,
            thumb: ZaloClient.profileAvatar,
            senderName: ZaloClient.profileDisplayName,
            isVideo: false
        }]);
    }
    function callProfile(video: bool): void {
        const uid = ZaloClient.profileUserId;
        const name = ZaloClient.profileDisplayName;
        const avatar = ZaloClient.profileAvatar;
        ZaloClient.closeUserProfile();
        ZaloClient.openConversationWithContact(uid, name, avatar);
        if (video) ZaloClient.startVideoCall(); else ZaloClient.startVoiceCall();
    }
    function openSharedViewer(msgId: string): void {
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
        if (root.sharedMedia.length > 0) ImageViewerState.show(root.sharedMedia, Math.max(0, sharedIdx));
    }

    function formatPhone(raw: string): string {
        var digits = "";
        for (var i = 0; i < raw.length; i++) {
            var c = raw.charAt(i);
            if (c >= "0" && c <= "9") digits += c;
        }
        if (digits.length === 0) return raw;
        var national = digits;
        var prefix = "";
        if (digits.substring(0, 2) === "84") {
            prefix = "+84 ";
            national = digits.substring(2);
        } else if (digits.charAt(0) === "0") {
            national = digits.substring(1);
            prefix = "0";
        }
        var grouped = "";
        for (var j = 0; j < national.length; j++) {
            if (j > 0 && (national.length - j) % 3 === 0) grouped += " ";
            grouped += national.charAt(j);
        }
        return prefix + grouped;
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (!visible) {
            isEditing = false;
            detailsExpanded = false;
            avatarShownThumb = "";
            avatarShownUser = "";
        } else {
            editGender = ZaloClient.profileGender;
            if (nameEdit) nameEdit.text = ZaloClient.profileDisplayName;
            if (dobEdit) dobEdit.text = ZaloClient.profileDob;
            if (bioEdit) bioEdit.text = ZaloClient.profileBio;
            if (ZaloClient.profileIsSelf) ZaloClient.loadMyAvatarHistory();
            root.refreshProfileExtras();
        }
    }

    Connections {
        target: ZaloClient
        function onCurrentProfileChanged() {
            if (root.avatarShownUser.length > 0 && root.avatarShownUser !== ZaloClient.profileUserId) {
                root.avatarShownThumb = "";
                root.avatarShownUser = "";
            }
            if (!root.isEditing) {
                root.editGender = ZaloClient.profileGender;
                if (nameEdit) nameEdit.text = ZaloClient.profileDisplayName;
                if (dobEdit) dobEdit.text = ZaloClient.profileDob;
                if (bioEdit) bioEdit.text = ZaloClient.profileBio;
            }
            root.refreshProfileExtras();
        }
        function onFullAvatarChanged(threadId: string) {
            root.upgradeProfileAvatar(threadId);
        }
        function onSharedMediaUpdated(convId: string) {
            if (convId === ZaloClient.profileUserId) root.refreshShared();
        }
        function onConversationFlagsChanged() { root.refreshChatState(); }
        function onCurrentConversationChanged() { root.refreshChatState(); }
    }

    Rectangle {
        anchors.fill: parent
        color: "#000000"
        opacity: root.presented ? 0.5 : 0.0
        Behavior on opacity {
            enabled: !Theme.reduceMotion
            NumberAnimation { duration: Theme.motionFast; easing.type: Theme.easingStandard }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onClicked: (mouse) => { if (mouse.button === Qt.LeftButton) ZaloClient.closeUserProfile(); }
        }
    }

    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.max(0, Math.min(parent.width - 32, 740))
        height: Math.max(0, Math.min(parent.height - 40, 680))
        readonly property real originX: Math.max(0, Math.min(width, root.overlayOrigin.x - x))
        readonly property real originY: Math.max(0, Math.min(height, root.overlayOrigin.y - y))
        readonly property real dirX: Math.max(-1, Math.min(1,
            (root.overlayOrigin.x - (x + width / 2)) / Math.max(1, width / 2)))
        readonly property real dirY: Math.max(-1, Math.min(1,
            (root.overlayOrigin.y - (y + height / 2)) / Math.max(1, height / 2)))
        opacity: root.presented ? 1.0 : 0.0
        Behavior on opacity {
            NumberAnimation { duration: Theme.motionFast; easing.type: Theme.easingStandard }
        }
        transform: [
            Scale {
                origin.x: card.originX
                origin.y: card.originY
                xScale: (root.presented || Theme.reduceMotion) ? 1.0 : 0.94
                yScale: (root.presented || Theme.reduceMotion) ? 1.0 : 0.94
                Behavior on xScale {
                    enabled: !Theme.reduceMotion
                    NumberAnimation {
                        duration: root.presented ? Theme.motionStandard : Theme.motionFast
                        easing.type: Theme.easingSpring
                        easing.overshoot: Theme.springOvershoot
                    }
                }
                Behavior on yScale {
                    enabled: !Theme.reduceMotion
                    NumberAnimation {
                        duration: root.presented ? Theme.motionStandard : Theme.motionFast
                        easing.type: Theme.easingSpring
                        easing.overshoot: Theme.springOvershoot
                    }
                }
            },
            Translate {
                x: (root.presented || Theme.reduceMotion) ? 0 : card.dirX * 12
                y: (root.presented || Theme.reduceMotion) ? 0 : card.dirY * 12
                Behavior on x {
                    enabled: !Theme.reduceMotion
                    NumberAnimation { duration: root.presented ? Theme.motionStandard : Theme.motionFast; easing.type: Theme.easingStandard }
                }
                Behavior on y {
                    enabled: !Theme.reduceMotion
                    NumberAnimation { duration: root.presented ? Theme.motionStandard : Theme.motionFast; easing.type: Theme.easingStandard }
                }
            }
        ]
        radius: Theme.shapeLarge
        color: Theme.surface
        border.color: Theme.outlineVariant
        border.width: 1
        clip: true

        MouseArea { anchors.fill: parent }

        Item {
            id: coverArea
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: heroCol.implicitHeight + 44
            clip: true

            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop { position: 0.0; color: Theme.tertiaryContainer }
                    GradientStop { position: 1.0; color: Theme.surfaceContainer }
                }
            }

            Image {
                anchors.fill: parent
                visible: (ZaloClient.profileCover || "").length > 0
                source: ZaloClient.profileCover
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                smooth: true
            }


            MouseArea {
                anchors.fill: parent
                enabled: (ZaloClient.profileCover || "").length > 0
                hoverEnabled: true
                cursorShape: (ZaloClient.profileCover || "").length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: {
                    if ((ZaloClient.profileCover || "").length > 0) {
                        ImageViewerState.show([{
                            url: ZaloClient.profileCover,
                            thumb: ZaloClient.profileCover,
                            senderName: ZaloClient.profileDisplayName,
                            isVideo: false
                        }], 0);
                    }
                }
                ToolTip.visible: containsMouse && (ZaloClient.profileCover || "").length > 0
                ToolTip.delay: 600
                ToolTip.text: I18n.t("Xem ảnh bìa", "View cover photo")
            }

            ColumnLayout {
                id: heroCol
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 48
                anchors.rightMargin: 48
                anchors.topMargin: 22
                spacing: 8

                Item {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 96
                    Layout.preferredHeight: 96

                    Image {
                        anchors.fill: parent
                        source: profileAvatar.shapeSource(profileAvatar.shapeVariant, 96, Theme.surface)
                        sourceSize.width: 96
                        sourceSize.height: 96
                        fillMode: Image.PreserveAspectFit
                        cache: true
                        asynchronous: false
                    }

                    ZAvatar {
                        id: profileAvatar
                        anchors.centerIn: parent
                        size: 88
                        avatarUrl: ZaloClient.profileAvatar
                        name: ZaloClient.profileDisplayName
                        isVerified: ZaloClient.profileIsOfficial || ZaloClient.profileUserId === ZaloClient.myCloudId
                        showStatusDot: !ZaloClient.profileIsSelf && !ZaloClient.profileIsOfficial && ZaloClient.profileUserId !== ZaloClient.myCloudId
                        isOnline: ZaloClient.profileUserId !== "" && ZaloClient.profileIsOnline
                        isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(ZaloClient.profileUserId)
                        presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(ZaloClient.profileUserId) : ""
                    }

                    MouseArea {
                        anchors.fill: parent
                        enabled: (ZaloClient.profileAvatar || "").length > 0
                        hoverEnabled: true
                        cursorShape: (ZaloClient.profileAvatar || "").length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: root.openProfileAvatar()
                        ToolTip.visible: containsMouse && (ZaloClient.profileAvatar || "").length > 0
                        ToolTip.delay: 600
                        ToolTip.text: I18n.t("Xem ảnh đại diện", "View avatar")
                    }

                    Rectangle {
                        visible: ZaloClient.profileIsSelf
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        width: 28
                        height: 28
                        radius: Theme.shapeControl
                        color: avatarEditMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh
                        border.color: Theme.surface
                        border.width: 2
                        ZIcon { anchors.centerIn: parent; name: "photo_camera"; size: 15; color: Theme.surfaceText }
                        MouseArea {
                            id: avatarEditMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: avatarDialog.open()
                            ToolTip.visible: containsMouse
                            ToolTip.text: I18n.t("Đổi ảnh đại diện", "Change avatar")
                        }
                    }
                }

                TextEdit {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    text: ZaloClient.profileDisplayName.length > 0
                          ? ZaloClient.profileDisplayName
                          : I18n.t("Người dùng Zalo", "Zalo User")
                    font.family: Theme.fontFamily
                    font.weight: Font.DemiBold
                    font.pixelSize: 20
                    color: Theme.surfaceText
                    selectionColor: Theme.zaloBlueLight
                    wrapMode: TextEdit.Wrap
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 8

                    Text {
                        objectName: "profilePresenceText"
                        visible: root.presenceText().length > 0
                        textFormat: Text.PlainText
                        text: root.presenceText()
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodySmall
                        color: Theme.surfaceVariantText
                    }

                    Rectangle {
                        Layout.preferredHeight: 22
                        Layout.preferredWidth: badgeTxt.implicitWidth + 12
                        radius: 11
                        color: ZaloClient.profileIsSelf
                               ? Theme.zaloBlueLight
                               : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)

                        Text {
                            id: badgeTxt
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: ZaloClient.profileIsSelf
                                  ? I18n.t("Bạn", "You")
                                  : ZaloClient.profileIsInactive ? I18n.t("Tài khoản đã ngừng hoạt động", "Account no longer active")
                                  : (ZaloClient.profileIsOfficial ? I18n.t("Tài khoản chính thức", "Official account")
                                     : (ZaloClient.profileIsFriend ? I18n.t("Bạn bè", "Friend") : I18n.t("Người lạ", "Stranger")))
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            color: ZaloClient.profileIsSelf ? Theme.zaloBlueTonalText : Theme.surfaceVariantText
                        }
                    }
                }

                TextEdit {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    visible: ZaloClient.profileZaloName.length > 0 && ZaloClient.profileZaloName !== ZaloClient.profileDisplayName
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    text: I18n.t("Tên Zalo: ", "Zalo Name: ") + ZaloClient.profileZaloName
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                    selectionColor: Theme.zaloBlueLight
                    wrapMode: TextEdit.Wrap
                }

                RowLayout {
                    objectName: "profileActionPills"
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4
                    visible: !root.isEditing
                    spacing: 8

                    ZButton {
                        objectName: "profileEditBtn"
                        visible: ZaloClient.profileIsSelf
                        variant: "tonal"
                        iconName: "edit"
                        text: I18n.t("Chỉnh sửa thông tin", "Edit profile")
                        onClicked: {
                            nameEdit.text = ZaloClient.profileDisplayName
                            dobEdit.text = ZaloClient.profileDob
                            bioEdit.text = ZaloClient.profileBio
                            root.editGender = ZaloClient.profileGender
                            root.isEditing = true
                        }
                    }

                    ZButton {
                        objectName: "profileMessageBtn"
                        variant: "primary"
                        iconName: "chat"
                        text: I18n.t("Nhắn tin", "Message")
                        onClicked: {
                            ZaloClient.openConversationWithContact(ZaloClient.profileUserId, ZaloClient.profileDisplayName, ZaloClient.profileAvatar)
                            ZaloClient.closeUserProfile()
                        }
                    }

                    ZButton {
                        objectName: "profileAddFriend"
                        visible: ZaloClient.isLoggedIn && ZaloClient.profileUserId.length > 0 && !ZaloClient.profileIsSelf
                                 && !ZaloClient.profileIsFriend && !ZaloClient.profileIsOfficial
                                 && ZaloClient.profileUserId !== ZaloClient.myCloudId
                        variant: "tonal"
                        iconName: root.friendRequestSentTo === ZaloClient.profileUserId ? "user_check" : "user_add"
                        enabled: !root.friendRequestPending && root.friendRequestSentTo !== ZaloClient.profileUserId
                        text: root.friendRequestSentTo === ZaloClient.profileUserId
                              ? I18n.t("Đã gửi lời mời", "Request sent")
                              : I18n.t("Kết bạn", "Add friend")
                        onClicked: {
                            root.friendRequestTarget = ZaloClient.profileUserId;
                            root.friendRequestPending = true;
                            ZaloClient.sendFriendRequest(ZaloClient.profileUserId,
                                I18n.t("Xin chào, kết bạn với mình nhé!", "Hi, let's connect on Zalo!"));
                        }
                    }

                    ZButton {
                        objectName: "profileCallBtn"
                        variant: "tonal"
                        iconName: "phone"
                        text: I18n.t("Gọi thoại", "Call")
                        visible: root.canCallProfile
                        onClicked: root.callProfile(false)
                    }

                    ZButton {
                        objectName: "profileVideoBtn"
                        variant: "tonal"
                        iconName: "video"
                        text: I18n.t("Gọi video", "Video")
                        visible: root.canCallProfile
                        onClicked: root.callProfile(true)
                    }

                    ZButton {
                        objectName: "profileHideBtn"
                        variant: "tonal"
                        iconName: "eye_off"
                        text: root.chatHidden
                              ? I18n.t("Bỏ ẩn trò chuyện", "Unhide chat")
                              : I18n.t("Ẩn bằng PIN", "Hide with PIN")
                        visible: root.hasDirectChat && (root.chatCanHide || root.chatHidden)
                        onClicked: ZaloClient.requestHiddenFlow(root.chatHidden ? "unhide" : "hide",
                                                                 ZaloClient.profileUserId, true)
                    }
                }
            }

            Rectangle {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 12
                width: 30
                height: 30
                radius: Theme.shapeControl
                color: closeMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh
                border.color: Theme.outlineVariant
                border.width: 1

                ZIcon {
                    anchors.centerIn: parent
                    name: "close"
                    size: 14
                    color: Theme.surfaceText
                }

                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    hoverEnabled: true
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 350
                    ToolTip.text: I18n.t("Đóng", "Close")
                    onClicked: ZaloClient.closeUserProfile()
                }
            }
        }

        Rectangle {
            visible: ZaloClient.profileIsSelf
            anchors.right: coverArea.right
            anchors.bottom: coverArea.bottom
            anchors.margins: 12
            z: 3
            width: 28
            height: 28
            radius: Theme.shapeControl
            color: Qt.rgba(0, 0, 0, coverInfoMouse.containsMouse ? 0.55 : 0.4)
            ZIcon { anchors.centerIn: parent; name: "photo_camera"; size: 15; color: "#FFFFFF" }
            MouseArea {
                id: coverInfoMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: I18n.t("Ảnh bìa chỉ đổi được trong ứng dụng Zalo trên điện thoại",
                                     "The cover photo can only be changed in the Zalo phone app")
                onClicked: ToolTip.show(ToolTip.text, 3000)
            }
        }

        ZFilePicker {
            id: avatarDialog
            title: I18n.t("Chọn ảnh đại diện", "Choose your avatar")
            nameFilters: [I18n.t("Hình ảnh (*.jpg *.jpeg *.png *.webp)", "Images (*.jpg *.jpeg *.png *.webp)")]
            onAccepted: ZaloClient.changeMyAvatar(selectedFile.toString())
        }

        ZFilePicker {
            id: sendFilePicker
            title: I18n.t("Chọn tệp để gửi", "Choose a file to send")
            fileMode: ZFilePicker.OpenFile
            nameFilters: [I18n.t("Tất cả các tệp (*.*)", "All files (*.*)")]
            onAccepted: {
                const uid = ZaloClient.profileUserId;
                if (ZaloClient.currentConversationId !== uid) {
                    ZaloClient.openConversationWithContact(uid, ZaloClient.profileDisplayName, ZaloClient.profileAvatar);
                }
                ZaloClient.sendFile(selectedFile.toString());
                ZaloClient.closeUserProfile();
            }
        }

        ScrollView {
            id: bodyScroll
            anchors.top: coverArea.bottom
            anchors.topMargin: 12
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            anchors.bottomMargin: 16
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                id: bodyColumn
                width: bodyScroll.availableWidth
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Rectangle {
                        id: statusCard
                        property bool editingStatus: false
                        readonly property bool hasStatus: ZaloClient.profileBio.length > 0
                        visible: !root.isEditing && (ZaloClient.profileIsSelf || statusCard.hasStatus)
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        implicitHeight: statusRow.implicitHeight + 16
                        radius: Theme.shapeMedium
                        color: Theme.surfaceHigh

                        function startEdit(): void {
                            statusField.text = ZaloClient.profileBio;
                            statusCard.editingStatus = true;
                            statusField.forceActiveFocus();
                        }
                        function save(): void {
                            ZaloClient.updateMyStatus(statusField.text);
                            statusCard.editingStatus = false;
                        }

                        Connections {
                            target: ZaloClient
                            function onCurrentProfileChanged() { statusCard.editingStatus = false; }
                        }

                        RowLayout {
                            id: statusRow
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 8
                            anchors.topMargin: 8
                            anchors.bottomMargin: 8
                            spacing: 8

                            ZIcon {
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 2
                                name: "chat"
                                size: 14
                                color: Theme.zaloBlue
                            }

                            TextEdit {
                                id: profileBioText
                                visible: !statusCard.editingStatus
                                Layout.fillWidth: true
                                readOnly: true
                                selectByMouse: statusCard.hasStatus
                                textFormat: statusCard.hasStatus ? TextEdit.RichText : TextEdit.PlainText
                                text: statusCard.hasStatus
                                      ? "<style>a{color:" + Theme.linkColor + ";text-decoration:none}</style>" + ZaloClient.linkifyText(ZaloClient.profileBio)
                                      : I18n.t("Thêm trạng thái để bạn bè biết bạn đang thế nào…",
                                               "Add a status so friends know how you're doing…")
                                onLinkActivated: function(link) { ZaloClient.openLink(link); }
                                HoverHandler { cursorShape: profileBioText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor }
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.italic: !statusCard.hasStatus
                                color: statusCard.hasStatus ? Theme.surfaceText : ThemeManager.placeholderColor
                                selectionColor: Theme.zaloBlueLight
                                wrapMode: TextEdit.Wrap

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: ZaloClient.profileIsSelf && !statusCard.hasStatus
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: statusCard.startEdit()
                                }
                            }

                            ZTextField {
                                id: statusField
                                visible: statusCard.editingStatus
                                Layout.fillWidth: true
                                maximumLength: 140
                                placeholderText: I18n.t("Trạng thái của bạn", "Your status")
                                onAccepted: statusCard.save()
                                Keys.onEscapePressed: statusCard.editingStatus = false
                            }

                            Rectangle {
                                visible: ZaloClient.profileIsSelf && !statusCard.editingStatus
                                Layout.alignment: Qt.AlignTop
                                Layout.preferredWidth: 24
                                Layout.preferredHeight: 24
                                radius: Theme.shapeLarge
                                color: statusEditMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh
                                ZIcon { anchors.centerIn: parent; name: "edit"; size: 13; color: Theme.surfaceVariantText }
                                MouseArea {
                                    id: statusEditMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: statusCard.startEdit()
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: I18n.t("Sửa trạng thái", "Edit status")
                                }
                            }

                            Rectangle {
                                visible: statusCard.editingStatus
                                Layout.preferredWidth: 28
                                Layout.preferredHeight: 28
                                radius: Theme.shapeLarge
                                color: statusSaveMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlue
                                ZIcon { anchors.centerIn: parent; name: "check"; size: 14; color: "#FFFFFF" }
                                MouseArea {
                                    id: statusSaveMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse
                                    ToolTip.delay: 350
                                    ToolTip.text: I18n.t("Lưu trạng thái", "Save status")
                                    onClicked: statusCard.save()
                                }
                            }

                            Rectangle {
                                visible: statusCard.editingStatus
                                Layout.preferredWidth: 28
                                Layout.preferredHeight: 28
                                radius: Theme.shapeLarge
                                color: statusCancelMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh
                                ZIcon { anchors.centerIn: parent; name: "close"; size: 12; color: Theme.surfaceVariantText }
                                MouseArea {
                                    id: statusCancelMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse
                                    ToolTip.delay: 350
                                    ToolTip.text: I18n.t("Hủy", "Cancel")
                                    onClicked: statusCard.editingStatus = false
                                }
                            }
                        }
                    }
                }

                GridLayout {
                    visible: !root.isEditing
                    Layout.fillWidth: true
                    columns: bodyScroll.availableWidth > 560 ? 2 : 1
                    columnSpacing: 12
                    rowSpacing: 12

                    // About: only rows Sen actually has data for.
                    Rectangle {
                        objectName: "profileAboutTile"
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: aboutCol.implicitHeight + 32
                        radius: Theme.shapeLarge
                        color: Theme.surfaceLow
                        border.color: Theme.outlineVariant
                        border.width: 1

                        ColumnLayout {
                            id: aboutCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 10

                            Text {
                                textFormat: Text.PlainText
                                text: I18n.t("Giới thiệu", "About")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.typeBodySmall
                                color: Theme.surfaceVariantText
                            }

                            RowLayout {
                                objectName: "profilePhoneRow"
                                visible: (ZaloClient.profilePhone || "").length > 0
                                Layout.fillWidth: true
                                spacing: 12
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Điện thoại", "Phone")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodyMedium
                                    color: Theme.surfaceVariantText
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    text: root.formatPhone(ZaloClient.profilePhone || "")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodyMedium
                                    color: Theme.surfaceText
                                }
                            }

                            RowLayout {
                                objectName: "profileBirthdayRow"
                                visible: (ZaloClient.profileDob || "").length > 0
                                Layout.fillWidth: true
                                spacing: 12
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Ngày sinh", "Birthday")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodyMedium
                                    color: Theme.surfaceVariantText
                                }
                                Text {
                                    objectName: "profileBirthdayValue"
                                    textFormat: Text.PlainText
                                    text: root.birthdayText()
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodyMedium
                                    color: Theme.surfaceText
                                }
                            }

                            RowLayout {
                                objectName: "profileGroupsRow"
                                visible: !ZaloClient.profileIsSelf && ZaloClient.profileRelatedGroups.length > 0
                                Layout.fillWidth: true
                                spacing: 12
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Nhóm chung", "Groups in common")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodyMedium
                                    color: Theme.surfaceVariantText
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    text: String(ZaloClient.profileRelatedGroups.length)
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodyMedium
                                    color: Theme.surfaceText
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.detailsExpanded = true
                                }
                            }

                            Text {
                                textFormat: Text.PlainText
                                objectName: "profileAboutEmpty"
                                visible: (ZaloClient.profilePhone || "").length === 0
                                         && (ZaloClient.profileDob || "").length === 0
                                         && (ZaloClient.profileIsSelf || ZaloClient.profileRelatedGroups.length === 0)
                                Layout.fillWidth: true
                                text: I18n.t("Chưa công khai thông tin nào", "No public details yet")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.typeBodySmall
                                color: Theme.surfaceVariantText
                            }
                        }
                    }

                    // Chat settings for the 1-1 conversation with this person.
                    Rectangle {
                        objectName: "profileChatSettingsTile"
                        visible: root.hasDirectChat && !root.chatHidden
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: chatSettingsCol.implicitHeight + 32
                        radius: Theme.shapeLarge
                        color: Theme.surfaceLow
                        border.color: Theme.outlineVariant
                        border.width: 1

                        ColumnLayout {
                            id: chatSettingsCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 10

                            Text {
                                textFormat: Text.PlainText
                                text: I18n.t("Cài đặt trò chuyện", "Chat settings")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.typeBodySmall
                                color: Theme.surfaceVariantText
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Tắt thông báo", "Mute")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodyMedium
                                    color: Theme.surfaceText
                                }
                                ZSwitch {
                                    objectName: "profileMuteSwitch"
                                    checked: root.chatMuted
                                    onToggled: (value) => ZaloClient.muteConversation(ZaloClient.profileUserId)
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 12
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: I18n.t("Ghim lên đầu", "Pin to top")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodyMedium
                                    color: Theme.surfaceText
                                }
                                ZSwitch {
                                    objectName: "profilePinSwitch"
                                    checked: root.chatPinned
                                    onToggled: (value) => ZaloClient.pinConversation(ZaloClient.profileUserId)
                                }
                            }
                        }
                    }

                    // Shared photos in the 1-1 conversation.
                    Rectangle {
                        objectName: "profileSharedPhotosTile"
                        visible: root.showShared
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: sharedPhotosCol.implicitHeight + 32
                        radius: Theme.shapeLarge
                        color: Theme.surfaceLow
                        border.color: Theme.outlineVariant
                        border.width: 1

                        ColumnLayout {
                            id: sharedPhotosCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 10

                            Text {
                                textFormat: Text.PlainText
                                text: I18n.t("Ảnh đã chia sẻ", "Shared photos")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.typeBodySmall
                                color: Theme.surfaceVariantText
                            }

                            Flow {
                                id: sharedPhotosRow
                                visible: root.sharedMedia.length > 0
                                Layout.fillWidth: true
                                spacing: 8
                                Repeater {
                                    model: root.sharedMedia.slice(0, 6)
                                    delegate: Item {
                                        id: mediaCell
                                        objectName: "profileSharedPhotoCell"
                                        required property string thumb
                                        required property bool isVideo
                                        required property string msgId
                                        width: Math.max(0, (sharedPhotosRow.width - 16) / 3)
                                        height: width * 0.72
                                        Rectangle {
                                            anchors.fill: parent
                                            radius: Theme.shapeMedium
                                            color: Theme.mediaPlaceholder
                                            ZIcon {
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
                                            onClicked: root.openSharedViewer(mediaCell.msgId)
                                        }
                                    }
                                }
                            }

                            Text {
                                textFormat: Text.PlainText
                                visible: root.sharedMedia.length === 0
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: I18n.t("Chưa có ảnh nào được chia sẻ", "No shared photos yet")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.typeBodySmall
                                color: Theme.surfaceVariantText
                            }
                        }
                    }

                    // Shared files in the 1-1 conversation.
                    Rectangle {
                        objectName: "profileFilesTile"
                        visible: root.showShared
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: filesCol.implicitHeight + 32
                        radius: Theme.shapeLarge
                        color: Theme.surfaceLow
                        border.color: Theme.outlineVariant
                        border.width: 1

                        ColumnLayout {
                            id: filesCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 16
                            spacing: 10

                            Text {
                                textFormat: Text.PlainText
                                text: I18n.t("Tệp", "Files")
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.typeBodySmall
                                color: Theme.surfaceVariantText
                            }

                            Repeater {
                                model: root.sharedFiles.slice(0, 5)
                                delegate: Rectangle {
                                    id: fileLine
                                    objectName: "profileSharedFileRow"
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

                            ColumnLayout {
                                visible: root.sharedFiles.length === 0
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignHCenter
                                spacing: 8

                                LotusBloom {
                                    Layout.alignment: Qt.AlignHCenter
                                    width: 30
                                    height: 30
                                    running: false
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.alignment: Qt.AlignHCenter
                                    text: I18n.t("Chưa có tệp nào được chia sẻ", "No shared files yet")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.typeBodySmall
                                    color: Theme.surfaceVariantText
                                }
                                ZButton {
                                    objectName: "profileSendFileBtn"
                                    Layout.alignment: Qt.AlignHCenter
                                    variant: "tonal"
                                    small: true
                                    text: I18n.t("Gửi tệp", "Send a file")
                                    onClicked: sendFilePicker.open()
                                }
                            }

                            RowLayout {
                                visible: root.sharedFiles.length > 0
                                Layout.fillWidth: true
                                Item { Layout.fillWidth: true }
                                ZButton {
                                    objectName: "profileSendFileBtn2"
                                    variant: "text"
                                    small: true
                                    iconName: "add"
                                    text: I18n.t("Gửi tệp", "Send a file")
                                    onClicked: sendFilePicker.open()
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    visible: !root.isEditing
                    Layout.fillWidth: true
                    Layout.preferredHeight: 38
                    radius: Theme.shapeControl
                    color: readMoreMouse.containsMouse
                           ? Theme.stateLayer(Theme.primary, Theme.stateHover)
                           : Theme.surfaceHigh

                    RowLayout {
                        anchors.centerIn: parent
                        spacing: 8
                        Text {
                            textFormat: Text.PlainText
                            text: root.detailsExpanded
                                  ? I18n.t("Thu gọn", "Show less")
                                  : I18n.t("Xem thêm", "Read more")
                            font.family: Theme.fontFamily
                            font.weight: Font.Medium
                            font.pixelSize: 13
                            color: Theme.primary
                        }
                        ZIcon {
                            name: root.detailsExpanded ? "expand_less" : "expand_more"
                            size: 16
                            color: Theme.primary
                        }
                    }

                    MouseArea {
                        id: readMoreMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.detailsExpanded = !root.detailsExpanded
                    }
                }

                Rectangle {
                    visible: !root.isEditing
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.outlineVariant
                }

                ColumnLayout {
                    visible: !root.isEditing && root.detailsExpanded
                    Layout.fillWidth: true
                    spacing: 12

                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Thông tin cá nhân", "Personal Information")
                        font.family: Theme.fontFamily
                        font.weight: Font.Medium
                        font.pixelSize: 13
                        color: Theme.surfaceText
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        ZIcon { name: "phone"; size: 16; color: Theme.surfaceVariantText }

                        Text {
                            textFormat: Text.PlainText
                            text: I18n.t("Điện thoại", "Phone")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceVariantText
                            Layout.preferredWidth: 80
                        }

                        TextEdit {
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            textFormat: TextEdit.PlainText
                            text: (ZaloClient.profilePhone || "").length > 0
                                  ? root.formatPhone(ZaloClient.profilePhone)
                                  : I18n.t("Không công khai", "Private")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                            selectionColor: Theme.zaloBlueLight
                            wrapMode: TextEdit.Wrap
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        ZIcon { name: "user"; size: 16; color: Theme.surfaceVariantText }

                        Text {
                            textFormat: Text.PlainText
                            text: I18n.t("Giới tính", "Gender")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceVariantText
                            Layout.preferredWidth: 80
                        }

                        TextEdit {
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            textFormat: TextEdit.PlainText
                            text: ZaloClient.profileGender === 1
                                  ? I18n.t("Nữ", "Female")
                                  : I18n.t("Nam", "Male")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                            selectionColor: Theme.zaloBlueLight
                            wrapMode: TextEdit.Wrap
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        ZIcon { name: "clock"; size: 16; color: Theme.surfaceVariantText }

                        Text {
                            textFormat: Text.PlainText
                            text: I18n.t("Ngày sinh", "Birthday")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceVariantText
                            Layout.preferredWidth: 80
                        }

                        TextEdit {
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            textFormat: TextEdit.PlainText
                            text: (ZaloClient.profileDob || "").length > 0
                                  ? ZaloClient.profileDob
                                  : I18n.t("Chưa cập nhật", "Not updated")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                            selectionColor: Theme.zaloBlueLight
                            wrapMode: TextEdit.Wrap
                        }
                    }

                    Item { Layout.preferredHeight: 8 }

                    ColumnLayout {
                        visible: ZaloClient.profileIsSelf && ZaloClient.myAvatarHistory.length > 0
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            visible: ZaloClient.myAvatarHistory.length > 0
                            textFormat: Text.PlainText
                            text: I18n.t("Ảnh đại diện trước đây", "Previous avatars")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                            Layout.topMargin: 4
                        }

                        ListView {
                            visible: ZaloClient.myAvatarHistory.length > 0
                            Layout.fillWidth: true
                            Layout.preferredHeight: 64
                            orientation: ListView.Horizontal
                            spacing: 8
                            clip: true
                            model: ZaloClient.myAvatarHistory
                            delegate: Item {
                                id: avatarCell
                                required property string thumb
                                required property string url
                                required property string photoId
                                readonly property string photoThumb: avatarCell.thumb || ""
                                readonly property string photoUrl: avatarCell.url || ""
                                readonly property string photoIdStr: avatarCell.photoId || ""
                                width: 60
                                height: 60
                                ZRoundedImage {
                                    anchors.fill: parent
                                    radius: Theme.shapeMedium
                                    source: avatarCell.photoThumb.length > 0 ? avatarCell.photoThumb : avatarCell.photoUrl
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: ZaloClient.reuseMyAvatar(avatarCell.photoIdStr)
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: I18n.t("Dùng lại ảnh này", "Use this avatar again")
                                }
                                Rectangle {
                                    anchors.top: parent.top
                                    anchors.right: parent.right
                                    width: 18
                                    height: 18
                                    radius: 9
                                    color: "#99000000"
                                    ZIcon { anchors.centerIn: parent; name: "close"; size: 10; color: "#FFFFFF" }
                                    MouseArea {
                                        id: avatarDeleteMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.delay: 350
                                        ToolTip.text: I18n.t("Xóa ảnh đại diện", "Delete avatar")
                                        onClicked: ZaloClient.deleteMyAvatar(avatarCell.photoIdStr)
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        visible: !ZaloClient.profileIsSelf
                        Layout.fillWidth: true
                        spacing: 8

                        ColumnLayout {
                            id: mutualGroupsBox
                            objectName: "mutualGroupsBox"
                            visible: ZaloClient.profileRelatedGroups.length > 0 && !ZaloClient.profileIsSelf
                            Layout.fillWidth: true
                            spacing: 8
                            property bool mutualExpanded: false
                            readonly property int totalCount: ZaloClient.profileRelatedGroups.length
                            readonly property int collapsedRows: 3
                            readonly property int expandedRows: 5
                            readonly property int rowHeight: Theme.dp(36)
                            readonly property int rowGap: Theme.dp(4)
                            readonly property var shownGroups: (mutualExpanded || totalCount <= collapsedRows)
                                                               ? ZaloClient.profileRelatedGroups
                                                               : ZaloClient.profileRelatedGroups.slice(0, collapsedRows)
                            onVisibleChanged: if (!visible) mutualExpanded = false
                            Connections {
                                target: ZaloClient
                                function onCurrentProfileChanged(): void {
                                    mutualGroupsBox.mutualExpanded = false;
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: I18n.t("Nhóm chung", "Mutual groups") + " (" + mutualGroupsBox.totalCount + ")"
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 12
                                    color: Theme.surfaceVariantText
                                }
                                Text {
                                    visible: mutualGroupsBox.totalCount > 3
                                    textFormat: Text.PlainText
                                    text: mutualGroupsBox.mutualExpanded
                                          ? I18n.t("Thu gọn", "Collapse")
                                          : I18n.t("Xem thêm (+%1)", "Show all (+%1)").arg(mutualGroupsBox.totalCount - 3)
                                    font.family: Theme.fontFamily
                                    font.weight: Font.Medium
                                    font.pixelSize: 12
                                    color: Theme.zaloBlue
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: mutualGroupsBox.mutualExpanded = !mutualGroupsBox.mutualExpanded
                                    }
                                }
                            }

                            ListView {
                                id: mutGrpList
                                objectName: "mutualGroupsList"
                                Layout.fillWidth: true
                                readonly property int visibleRows: Math.min(mutualGroupsBox.shownGroups.length,
                                                                            mutualGroupsBox.mutualExpanded ? mutualGroupsBox.expandedRows : mutualGroupsBox.collapsedRows)
                                Layout.preferredHeight: visibleRows > 0
                                                        ? visibleRows * mutualGroupsBox.rowHeight + (visibleRows - 1) * mutualGroupsBox.rowGap
                                                        : 0
                                clip: true
                                spacing: mutualGroupsBox.rowGap
                                boundsBehavior: Flickable.StopAtBounds
                                interactive: mutualGroupsBox.mutualExpanded && mutualGroupsBox.totalCount > 3
                                model: mutualGroupsBox.shownGroups
                                ScrollBar.vertical: ScrollBar {
                                    policy: mutualGroupsBox.mutualExpanded && mutualGroupsBox.totalCount > 3
                                            ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                                }
                                delegate: Rectangle {
                                    id: mutGrpRow
                                    objectName: "mutualGroupRow"
                                    required property string id
                                    required property string name
                                    required property string avatar
                                    required property int memberCount
                                    width: mutGrpList.width - (mutualGroupsBox.mutualExpanded && mutualGroupsBox.totalCount > 3 ? 8 : 0)
                                    height: 36
                                    radius: Theme.shapeSmall
                                    color: mutGrpMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : Theme.surfaceHigh

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 12
                                        spacing: 8
                                        ZAvatar {
                                            size: 24
                                            avatarUrl: mutGrpRow.avatar || ""
                                            name: mutGrpRow.name || ""
                                            isGroup: true
                                            memberCount: mutGrpRow.memberCount || 0
                                            memberAvatars: ZaloClient.groupComposite(mutGrpRow.id || "")
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: mutGrpRow.name || mutGrpRow.id
                                            elide: Text.ElideRight
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 12
                                            color: Theme.surfaceText
                                        }
                                    }

                                    MouseArea {
                                        id: mutGrpMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            ZaloClient.closeUserProfile();
                                            ZaloClient.selectConversation(mutGrpRow.id, mutGrpRow.name || "", mutGrpRow.avatar || "");
                                        }
                                    }
                                }
                            }
                        }

                        ZButton {
                            objectName: ZaloClient.profileIsSelf ? "profileSelfShareContact" : "profileShareContact"
                            visible: ZaloClient.isLoggedIn && ZaloClient.profileUserId.length > 0
                            Layout.fillWidth: true
                            variant: "secondary"
                            iconName: "contact_card"
                            text: ZaloClient.profileIsSelf ? I18n.t("Chia sẻ danh thiếp của tôi", "Share my contact card")
                                                           : I18n.t("Chia sẻ danh thiếp", "Share contact card")
                            onClicked: {
                                const uid = ZaloClient.profileUserId;
                                const name = ZaloClient.profileDisplayName;
                                ZaloClient.closeUserProfile();
                                ZaloClient.openShareCard(uid, name);
                            }
                        }

                        ZButton {
                            objectName: "profileAddToGroups"
                            visible: ZaloClient.isLoggedIn && !ZaloClient.profileIsSelf && !ZaloClient.profileIsOfficial
                                     && ZaloClient.profileUserId !== ZaloClient.myCloudId
                            Layout.fillWidth: true
                            variant: "secondary"
                            iconName: "group_add"
                            text: I18n.t("Thêm vào nhóm", "Add to groups")
                            onClicked: groupPicker.open()
                        }

                        ZButton {
                            objectName: "profileReportAbuse"
                            visible: ZaloClient.isLoggedIn && !ZaloClient.profileIsSelf && !ZaloClient.profileIsOfficial
                                     && ZaloClient.profileUserId !== ZaloClient.myCloudId
                            Layout.fillWidth: true
                            variant: "secondary"
                            iconName: "shield"
                            text: I18n.t("Báo cáo vi phạm", "Report abuse")
                            onClicked: reportConfirm.open()
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Rectangle {
                                objectName: "profileRemoveFriend"
                                visible: ZaloClient.profileIsFriend
                                Layout.fillWidth: true
                                Layout.preferredHeight: 32
                                radius: Theme.shapeSmall
                                color: "transparent"
                                border.color: Theme.outlineVariant
                                border.width: 1

                                Text {
                                    textFormat: Text.PlainText
                                    anchors.centerIn: parent
                                    text: I18n.t("Xóa bạn", "Remove friend")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.badgeRed
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: unfriendConfirm.open()
                                }
                            }

                            Rectangle {
                                objectName: "profileBlockUser"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 32
                                radius: Theme.shapeSmall
                                color: "transparent"
                                border.color: Theme.outlineVariant
                                border.width: 1

                                Text {
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: ZaloClient.profileIsBlocked
                                          ? I18n.t("Bỏ chặn", "Unblock")
                                          : I18n.t("Chặn người này", "Block user")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: ZaloClient.profileIsBlocked ? Theme.onlineGreen : Theme.surfaceVariantText
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (ZaloClient.profileIsBlocked) ZaloClient.unblockUser(ZaloClient.profileUserId)
                                        else blockConfirm.open()
                                    }
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    visible: root.isEditing
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        textFormat: Text.PlainText
                        text: I18n.t("Chỉnh sửa thông tin tài khoản", "Edit Profile")
                        font.family: Theme.fontFamily
                        font.weight: Font.Medium
                        font.pixelSize: 13
                        color: Theme.surfaceText
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            textFormat: Text.PlainText
                            text: I18n.t("Tên hiển thị", "Display name")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                        }
                        TextField {
                            id: nameEdit
                            Layout.fillWidth: true
                            Layout.preferredHeight: 36
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                            background: Rectangle {
                                radius: Theme.shapeSmall
                                color: Theme.surfaceHigh
                                border.color: nameEdit.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                                border.width: 1
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            textFormat: Text.PlainText
                            text: I18n.t("Giới tính", "Gender")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                radius: Theme.shapeSmall
                                color: root.editGender === 0 ? Theme.zaloBlueLight : Theme.surfaceHigh
                                border.color: root.editGender === 0 ? Theme.zaloBlue : Theme.outlineVariant
                                border.width: 1

                                Text {
                                    textFormat: Text.PlainText
                                    anchors.centerIn: parent
                                    text: I18n.t("Nam", "Male")
                                    font.family: Theme.fontFamily
                                    font.weight: (root.editGender === 0) ? Font.Medium : Font.Normal
                                    font.pixelSize: 13
                                    color: root.editGender === 0 ? Theme.zaloBlue : Theme.surfaceText
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.editGender = 0
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                radius: Theme.shapeSmall
                                color: root.editGender === 1 ? Theme.zaloBlueLight : Theme.surfaceHigh
                                border.color: root.editGender === 1 ? Theme.zaloBlue : Theme.outlineVariant
                                border.width: 1

                                Text {
                                    textFormat: Text.PlainText
                                    anchors.centerIn: parent
                                    text: I18n.t("Nữ", "Female")
                                    font.family: Theme.fontFamily
                                    font.weight: (root.editGender === 1) ? Font.Medium : Font.Normal
                                    font.pixelSize: 13
                                    color: root.editGender === 1 ? Theme.zaloBlue : Theme.surfaceText
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.editGender = 1
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            textFormat: Text.PlainText
                            text: I18n.t("Ngày sinh (dd/MM/yyyy)", "Birthday (dd/MM/yyyy)")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                        }
                        TextField {
                            id: dobEdit
                            Layout.fillWidth: true
                            Layout.preferredHeight: 36
                            placeholderText: "dd/MM/yyyy"
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                            background: Rectangle {
                                radius: Theme.shapeSmall
                                color: Theme.surfaceHigh
                                border.color: dobEdit.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                                border.width: 1
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            textFormat: Text.PlainText
                            text: I18n.t("Tiểu sử / Giới thiệu", "Bio / Status")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                        }
                        TextField {
                            id: bioEdit
                            Layout.fillWidth: true
                            Layout.preferredHeight: 36
                            placeholderText: I18n.t("Nhập trạng thái hoặc câu nói yêu thích...", "Enter bio or status...")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                            background: Rectangle {
                                radius: Theme.shapeSmall
                                color: Theme.surfaceHigh
                                border.color: bioEdit.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                                border.width: 1
                            }
                        }
                    }

                    Item { Layout.preferredHeight: 6 }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 38
                            radius: Theme.shapeSmall
                            color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)

                            Text {
                                textFormat: Text.PlainText
                                anchors.centerIn: parent
                                text: I18n.t("Hủy", "Cancel")
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: Theme.surfaceText
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.isEditing = false
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 38
                            radius: Theme.shapeSmall
                            color: Theme.zaloBlue

                            Text {
                                textFormat: Text.PlainText
                                anchors.centerIn: parent
                                text: I18n.t("Lưu thay đổi", "Save")
                                font.family: Theme.fontFamily
                                font.weight: Font.Medium
                                font.pixelSize: 13
                                color: "#FFFFFF"
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    ZaloClient.updateMyProfile(nameEdit.text, root.editGender, dobEdit.text, bioEdit.text)
                                    root.isEditing = false
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    ZPopup {
        id: groupPicker
        parent: root
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 380)
        height: Math.min(root.height - 40, 520)
        modal: true
        padding: 16
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        property var groups: []
        property var picked: ({})
        property int pickedCount: 0
        onAboutToShow: {
            groups = ZaloClient.groupsForInvite(ZaloClient.profileUserId);
            picked = ({});
            pickedCount = 0;
            groupSearch.text = "";
        }
        background: Rectangle {
            color: Theme.surface
            radius: Theme.shapeLarge
            border.color: Theme.outlineVariant
        }
        contentItem: ColumnLayout {
            spacing: 8
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: I18n.t("Thêm %1 vào nhóm", "Add %1 to groups").arg(ZaloClient.profileDisplayName)
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: 14
                font.weight: Font.Medium
                color: Theme.surfaceText
            }
            ZTextField {
                id: groupSearch
                objectName: "groupPickerSearch"
                Layout.fillWidth: true
                placeholderText: I18n.t("Tìm nhóm", "Search groups")
                rightPadding: groupSearchClear.visible ? groupSearchClear.width + 8 : 12
                Keys.onEscapePressed: event => {
                    if (groupSearch.text.length > 0) {
                        groupSearch.text = "";
                        event.accepted = true;
                    } else {
                        event.accepted = false;
                    }
                }

                Rectangle {
                    id: groupSearchClear
                    objectName: "groupPickerSearchClear"
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    width: 28
                    height: 28
                    radius: width / 2
                    visible: groupSearch.text.length > 0
                    color: groupClearMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : "transparent"

                    ZIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 14
                        color: Theme.surfaceVariantText
                    }

                    MouseArea {
                        id: groupClearMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 400
                        ToolTip.text: I18n.t("Xóa tìm kiếm", "Clear search")
                        onClicked: {
                            groupSearch.text = "";
                            groupSearch.forceActiveFocus();
                        }
                    }
                }
            }
            ListView {
                id: groupList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: {
                    const q = groupSearch.text.trim().toLowerCase();
                    return q.length === 0 ? groupPicker.groups
                                          : groupPicker.groups.filter(g => g.name.toLowerCase().indexOf(q) >= 0);
                }
                delegate: Rectangle {
                    id: groupRow
                    required property string id
                    required property string name
                    required property string avatar
                    required property int memberCount
                    required property bool isMember
                    readonly property string groupId: groupRow.id || ""
                    readonly property string groupName: groupRow.name || ""
                    readonly property string groupAvatar: groupRow.avatar || ""
                    readonly property bool groupIsMember: !!groupRow.isMember
                    readonly property bool chosen: groupPicker.picked[groupRow.groupId] === true
                    width: groupList.width
                    height: 44
                    radius: Theme.shapeSmall
                    color: groupRowMouse.containsMouse && !groupRow.groupIsMember ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    opacity: groupRow.groupIsMember ? 0.6 : 1.0
                    function flip(): void {
                        if (groupRow.groupIsMember) return;
                        const next = Object.assign({}, groupPicker.picked);
                        if (next[groupRow.groupId]) delete next[groupRow.groupId];
                        else next[groupRow.groupId] = true;
                        groupPicker.picked = next;
                        groupPicker.pickedCount = Object.keys(next).length;
                    }
                    MouseArea {
                        id: groupRowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: groupRow.groupIsMember ? Qt.ArrowCursor : Qt.PointingHandCursor
                        onClicked: groupRow.flip()
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8
                        ZCheckBox {
                            round: true
                            enabled: !groupRow.groupIsMember
                            checked: groupRow.groupIsMember || groupRow.chosen
                            onToggled: groupRow.flip()
                        }
                        ZAvatar {
                            size: 32
                            avatarUrl: groupRow.groupAvatar
                            name: groupRow.groupName
                            isGroup: true
                            memberCount: groupRow.memberCount || 0
                            memberAvatars: ZaloClient.groupComposite(groupRow.groupId)
                            showStatusDot: false
                        }
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: groupRow.groupName
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                        }
                        Text {
                            textFormat: Text.PlainText
                            visible: groupRow.groupIsMember
                            text: I18n.t("Đã tham gia", "Member")
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            color: Theme.surfaceVariantText
                        }
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: groupList.count === 0
                    textFormat: Text.PlainText
                    text: groupPicker.groups.length === 0 ? I18n.t("Chưa có nhóm nào", "No groups yet")
                                                          : I18n.t("Không tìm thấy nhóm", "No matching groups")
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                ZButton {
                    variant: "secondary"
                    text: I18n.t("Hủy", "Cancel")
                    onClicked: groupPicker.close()
                }
                ZButton {
                    enabled: groupPicker.pickedCount > 0
                    text: groupPicker.pickedCount > 0 ? I18n.t("Thêm (%1)", "Add (%1)").arg(groupPicker.pickedCount)
                                                      : I18n.t("Thêm", "Add")
                    onClicked: {
                        ZaloClient.groupAdmin.inviteToGroups(ZaloClient.profileUserId, Object.keys(groupPicker.picked));
                        groupPicker.close();
                    }
                }
            }
        }
    }

    ZConfirmDialog {
        id: unfriendConfirm
        danger: true
        title: I18n.t("Xóa bạn này?", "Unfriend this person?")
        message: I18n.t("Người này sẽ bị xóa khỏi danh sách bạn bè của bạn. Bạn có thể gửi lời mời lại sau.",
                        "This person will be removed from your friends. You can send a new request later.")
        okText: I18n.t("Xóa bạn", "Unfriend")
        onAccepted: ZaloClient.removeFriend(ZaloClient.profileUserId)
    }

    ZConfirmDialog {
        id: blockConfirm
        danger: true
        title: I18n.t("Chặn người này?", "Block this person?")
        message: I18n.t("Người này sẽ không gửi được tin nhắn hay gọi cho bạn. Bạn có thể bỏ chặn bất cứ lúc nào.",
                        "This person will not be able to message or call you. You can unblock them at any time.")
        okText: I18n.t("Chặn", "Block")
        onAccepted: ZaloClient.blockUser(ZaloClient.profileUserId)
    }

    ZConfirmDialog {
        id: reportConfirm
        danger: true
        title: I18n.t("Báo cáo người này?", "Report this person?")
        message: I18n.t("Báo cáo sẽ được gửi tới Zalo để xem xét. Bạn có thể chặn người này ngay bây giờ.",
                        "The report will be sent to Zalo for review. You can block this person right away.")
        okText: I18n.t("Báo cáo", "Report")
        onAccepted: ZaloClient.reportAbuse(ZaloClient.profileUserId, false, 0, "")
    }
}
