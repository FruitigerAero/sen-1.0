import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Templates as T
import QtQuick.Layouts
import Sen

ApplicationWindow {
    id: mainWindow
    visible: !ZaloClient.launchHidden
    width: 1040
    height: 680
    minimumWidth: 360
    minimumHeight: 420
    title: "Sen"
    color: Theme.appBackground
    font.family: Theme.fontFamily

    readonly property bool isCompactMode: width < 720
    readonly property bool isShortMode: height < 600
    readonly property bool isChatFocused: isCompactMode && ZaloClient.currentNavigationTab === "messages"
                                          && ZaloClient.currentConversationId !== ""
    property bool shortcutsHelpOpen: false
    readonly property bool anyModalOpen: mainWindow.shortcutsHelpOpen
                                      || ZaloClient.showUserProfileModal
                                      || ZaloClient.pollDialogId > 0
                                      || ZaloClient.showSettingsModal
                                      || ZaloClient.showAddFriendModal
                                      || ZaloClient.showCreateGroupModal
                                      || ZaloClient.showForwardModal
                                      || ZaloClient.showCreatePollModal
                                      || ZaloClient.groupAdmin.manageOpen
                                      || ZaloClient.groupAdmin.joinOpen
                                      || ZaloClient.labels.manageOpen
    readonly property real callBarInset: callOverlayLoader.item && !callOverlayLoader.item.minimized ? callOverlayLoader.item.controlBarHeight : 0
    readonly property bool wheelZoomSuppressed: ImageViewerState.open || ZaloClient.appLock.locked
    function showScaleNotice(pct: int): void {
        noticeText.text = I18n.t("Tỉ lệ giao diện: %1% (khởi động lại để áp dụng)",
                                 "Interface scale: %1% (restart to apply)").arg(pct);
        noticeBox.visible = true;
        noticeTimer.interval = 1600;
        noticeTimer.restart();
    }
    function applyZoomStep(delta: int): void {
        if (mainWindow.wheelZoomSuppressed) return;
        const target = delta === 0 ? 100 : ThemeManager.uiScale + delta * 5;
        ThemeManager.setUiScale(target);
        mainWindow.showScaleNotice(ThemeManager.uiScale);
    }
    function closeTopModal(): void {
        if (mainWindow.shortcutsHelpOpen) mainWindow.shortcutsHelpOpen = false;
        else if (ZaloClient.showUserProfileModal) {
            if (!(profileOverlay.loader.item && profileOverlay.loader.item.cancelEditing())) ZaloClient.closeUserProfile();
        }
        else if (ZaloClient.pollDialogId > 0) {
            if (pollOverlay.item) pollOverlay.item.requestClose();
            else ZaloClient.closePollDialog();
        }
        else if (ZaloClient.showSettingsModal) ZaloClient.closeSettings();
        else if (ZaloClient.showAddFriendModal) ZaloClient.closeAddFriend();
        else if (ZaloClient.showCreateGroupModal) ZaloClient.closeCreateGroup();
        else if (ZaloClient.showForwardModal) ZaloClient.closeForwardModal();
        else if (ZaloClient.showCreatePollModal) ZaloClient.closeCreatePollModal();
        else if (ZaloClient.groupAdmin.manageOpen) ZaloClient.groupAdmin.closeManage();
        else if (ZaloClient.groupAdmin.joinOpen) ZaloClient.groupAdmin.closeJoin();
        else if (ZaloClient.labels.manageOpen) ZaloClient.labels.manageOpen = false;
    }
    readonly property bool inActiveCall: !!(ZaloClient.calls && ZaloClient.calls.phase.length > 0 && ZaloClient.calls.phase !== "ended")
    property bool forceQuit: false
    property int preHideVisibility: Window.AutomaticVisibility
    property int preScreenshotVisibility: Window.AutomaticVisibility
    property int lastShownVisibility: Window.Windowed

    flags: Qt.Window

    Component.onCompleted: {
        UiWindow.window = mainWindow
        I18n.setLanguage(ZaloClient.appLanguage)
        var geom = ZaloClient.windowGeometry()
        if (geom.width && geom.width >= minimumWidth) mainWindow.width = geom.width
        if (geom.height && geom.height >= minimumHeight) mainWindow.height = geom.height
        if (geom.hasPosition) {
            mainWindow.x = geom.x
            mainWindow.y = geom.y
        }
        if (geom.maximized) {
            if (ZaloClient.launchHidden) mainWindow.preHideVisibility = Window.Maximized
            else mainWindow.visibility = Window.Maximized
        }
        ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)
        mainWindow.ensureLoginWindowHeight()
    }

    function ensureLoginWindowHeight(): void {
        if (!loginLoader.active || !loginLoader.item) return;
        if (mainWindow.visibility !== Window.Windowed && mainWindow.visibility !== Window.AutomaticVisibility) return;
        var needed = loginLoader.item.requiredContentHeight || 0;
        var avail = Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight - 40 : needed;
        var target = Math.min(needed, avail);
        if (target > mainWindow.height) {
            mainWindow.height = target;
        }
    }

    function recordGeometry(): void {
        if (mainWindow.visibility === Window.Maximized) {
            ZaloClient.saveWindowGeometry(mainWindow.x, mainWindow.y, mainWindow.width, mainWindow.height, true)
        } else if (mainWindow.visibility === Window.Windowed || mainWindow.visibility === Window.AutomaticVisibility) {
            ZaloClient.saveWindowGeometry(mainWindow.x, mainWindow.y, mainWindow.width, mainWindow.height, false)
        }
    }

    onXChanged: geomSaveTimer.restart()
    onYChanged: geomSaveTimer.restart()
    onWidthChanged: geomSaveTimer.restart()
    onHeightChanged: geomSaveTimer.restart()
    onVisibilityChanged: {
        recordGeometry()
        if (visibility === Window.Windowed || visibility === Window.Maximized || visibility === Window.FullScreen)
            lastShownVisibility = visibility
        ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)
    }
    onVisibleChanged: {
        ZaloClient.notifyWindowVisibility(mainWindow.visible && mainWindow.visibility !== Window.Hidden)
    }

    Timer {
        id: geomSaveTimer
        interval: 400
        repeat: false
        onTriggered: mainWindow.recordGeometry()
    }

    Connections {
        target: ZaloClient
        function onAppLanguageChanged(): void {
            if (I18n.currentLanguage !== ZaloClient.appLanguage) I18n.setLanguage(ZaloClient.appLanguage);
        }
        function onRequestHideForScreenshot() {
            if (mainWindow.visibility === Window.FullScreen
                    || mainWindow.visibility === Window.Maximized
                    || mainWindow.visibility === Window.Windowed) {
                mainWindow.preScreenshotVisibility = mainWindow.visibility;
            } else {
                mainWindow.preScreenshotVisibility = mainWindow.lastShownVisibility;
            }
            mainWindow.hide();
        }
        function onHideWindowRequested(): void {
            mainWindow.minimizeOrHideForCall();
        }
        function onRequestRestoreAfterScreenshot() {
            var target = mainWindow.preScreenshotVisibility;
            mainWindow.preScreenshotVisibility = Window.AutomaticVisibility;
            if (target === Window.AutomaticVisibility) {
                if (!mainWindow.visible
                        || mainWindow.visibility === Window.Hidden
                        || mainWindow.visibility === Window.Minimized) {
                    target = mainWindow.lastShownVisibility;
                }
            }
            if (target === Window.FullScreen) {
                if (!mainWindow.visible || mainWindow.visibility !== Window.FullScreen)
                    mainWindow.showFullScreen();
            } else if (target === Window.Maximized) {
                if (!mainWindow.visible || mainWindow.visibility !== Window.Maximized)
                    mainWindow.showMaximized();
            } else if (target !== Window.AutomaticVisibility) {
                if (!mainWindow.visible || mainWindow.visibility !== Window.Windowed)
                    mainWindow.showNormal();
            }
            mainWindow.raise();
            mainWindow.requestActivate();
        }
    }
    Connections {
        target: I18n
        function onLanguageChanged(lang: string): void {
            if (ZaloClient.appLanguage !== lang) ZaloClient.setAppLanguage(lang);
        }
    }

    function hideToTray(): void {
        mainWindow.recordGeometry();
        if (mainWindow.visibility === Window.Maximized || mainWindow.visibility === Window.FullScreen) {
            mainWindow.preHideVisibility = mainWindow.visibility;
        } else {
            mainWindow.preHideVisibility = Window.AutomaticVisibility;
        }
        mainWindow.hide();
    }

    function minimizeOrHideForCall(): void {
        if (ZaloClient.trayAvailable) {
            mainWindow.hideToTray();
        } else {
            mainWindow.recordGeometry();
            if (callOverlayLoader.item) callOverlayLoader.item.minimized = true;
            mainWindow.showMinimized();
        }
    }

    function toggleVisibility(): void {
        if (mainWindow.visible && mainWindow.visibility !== Window.Minimized) {
            mainWindow.hideToTray();
        } else {
            mainWindow.showAndActivate();
        }
    }

    onClosing: (close) => {
        if (mainWindow.forceQuit) return;
        mainWindow.recordGeometry();
        if (mainWindow.inActiveCall) {
            close.accepted = false;
            mainWindow.minimizeOrHideForCall();
        } else if (ZaloClient.closeToTray && ZaloClient.trayAvailable) {
            close.accepted = false;
            mainWindow.hideToTray();
        }
    }

    function showAndActivate(): void {
        if (mainWindow.preHideVisibility === Window.FullScreen) {
            mainWindow.showFullScreen();
        } else if (mainWindow.preHideVisibility === Window.Maximized) {
            mainWindow.showMaximized();
        } else if (mainWindow.visibility === Window.Minimized) {
            mainWindow.showNormal();
        } else {
            mainWindow.show();
        }
        mainWindow.preHideVisibility = Window.AutomaticVisibility;
        mainWindow.raise();
        mainWindow.requestActivate();
    }

    function toggleTheme(): void {
        ThemeManager.toggleTheme();
    }

    Rectangle {
        id: startupSplash
        anchors.fill: parent
        color: Theme.surface
        visible: ZaloClient.isRestoringSession && !ZaloClient.isLoggedIn && !ZaloClient.isOfflineMode
        z: 999

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 16

            Image {
                Layout.alignment: Qt.AlignHCenter
                source: "qrc:/Sen/assets/icons/sen-icon.svg"
                sourceSize.width: Math.ceil(80 * Screen.devicePixelRatio)
                sourceSize.height: Math.ceil(80 * Screen.devicePixelRatio)
                width: 80
                height: 80
                smooth: true
                mipmap: true

            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "Sen"
                font.family: Theme.fontFamily
                font.pixelSize: 24
                font.weight: Font.DemiBold
                color: Theme.surfaceText
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 8

                Text {
                    textFormat: Text.PlainText
                    text: ZaloClient.loginStatusMessage.length > 0 ? ZaloClient.loginStatusMessage
                                                                 : I18n.t("Đang kết nối tới máy chủ...", "Connecting to server...")
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    color: Theme.surfaceVariantText
                }
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                visible: ZaloClient.hasLoginError
                text: I18n.t("Đăng nhập bằng tài khoản khác", "Sign in with another account")
                font.family: Theme.fontFamily
                font.pixelSize: 13
                font.underline: switchAccountMouse.containsMouse
                color: Theme.zaloBlue
                MouseArea {
                    id: switchAccountMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: ZaloClient.logout()
                }
            }
        }
    }

    Loader {
        id: loginLoader
        active: !ZaloClient.isLoggedIn && !ZaloClient.isRestoringSession && !ZaloClient.isOfflineMode
        anchors.fill: parent
        sourceComponent: LoginView {}
        onLoaded: mainWindow.ensureLoginWindowHeight()
    }

    RowLayout {
        visible: ZaloClient.isLoggedIn || ZaloClient.isOfflineMode
        anchors.fill: parent
        spacing: 10

        NavigationRail {
            id: navigationRail
            objectName: "navigationRail"
            onShortcutsRequested: mainWindow.shortcutsHelpOpen = true
            visible: !mainWindow.isChatFocused
            Layout.preferredWidth: Theme.railWidth
            z: 10
            Layout.minimumWidth: Theme.railWidth
            Layout.maximumWidth: Theme.railWidth
            Layout.fillHeight: true
        }

        RowLayout {
            visible: ZaloClient.currentNavigationTab === "messages"
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            Sidebar {
                id: sidebar
                visible: !mainWindow.isCompactMode || ZaloClient.currentConversationId === ""
                Layout.preferredWidth: mainWindow.isCompactMode
                                       ? -1
                                       : Math.max(260, Math.min(Theme.sidebarWidth, Math.round(mainWindow.width * 0.34)))
                Layout.fillWidth: mainWindow.isCompactMode
                Layout.minimumWidth: mainWindow.isCompactMode ? 200 : 260
                Layout.maximumWidth: mainWindow.isCompactMode ? -1 : 390
                Layout.fillHeight: true
                Layout.topMargin: 10
                Layout.bottomMargin: 10
                Layout.rightMargin: mainWindow.isCompactMode ? 10 : 0
            }

            Loader {
                id: welcomeLoader
                active: !mainWindow.isCompactMode && ZaloClient.currentConversationId === ""
                visible: active
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 260
                Layout.topMargin: 10
                Layout.bottomMargin: 10
                Layout.rightMargin: 10
                sourceComponent: WelcomeArea {}
                onLoaded: item.searchRequested.connect(function() { sidebar.focusSearch(); })
            }

            Loader {
                id: chatAreaLoader
                active: ZaloClient.currentConversationId !== ""
                visible: active
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 260
                Layout.topMargin: 10
                Layout.bottomMargin: 10
                Layout.rightMargin: 10
                sourceComponent: ChatArea {}
            }
        }

        Loader {
            active: ZaloClient.currentNavigationTab === "contacts"
            visible: active
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 10
            Layout.bottomMargin: 10
            Layout.rightMargin: 10
            sourceComponent: ContactsView {}
        }

        Loader {
            active: ZaloClient.currentNavigationTab === "cloud"
            visible: active
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 10
            Layout.bottomMargin: 10
            Layout.rightMargin: 10
            sourceComponent: CloudView {}
        }

    }

    onAnyModalOpenChanged: if (mainWindow.anyModalOpen) UiWindow.dismissMenusRequested()
    Connections {
        target: ImageViewerState
        function onOpenChanged(): void {
            if (ImageViewerState.open) UiWindow.dismissMenusRequested();
        }
    }

    readonly property bool shortcutsLive: (ZaloClient.isLoggedIn || ZaloClient.isOfflineMode)
                                       && !ZaloClient.appLock.locked
                                       && !mainWindow.anyModalOpen

    Shortcut {
        sequence: "Esc"
        enabled: mainWindow.anyModalOpen && !ZaloClient.appLock.locked && !ImageViewerState.open
        onActivated: mainWindow.closeTopModal()
    }

    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("privacy.antiPeeking")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.setAntiPeeking(!ZaloClient.antiPeeking)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.next")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.selectAdjacentConversation(1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.previous")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.selectAdjacentConversation(-1)
    }
    Repeater {
        model: 5
        delegate: Item {
            id: pinnedShortcut
            required property int index
            Shortcut {
                sequences: ZaloClient.shortcuts.keySequences("chat.pinned" + (pinnedShortcut.index + 1))
                enabled: mainWindow.shortcutsLive
                onActivated: ZaloClient.openPinnedConversation(pinnedShortcut.index + 1)
            }
        }
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("composer.voice")
        enabled: mainWindow.shortcutsLive && ZaloClient.currentConversationId.length > 0
        onActivated: {
            if (ZaloClient.voiceRecorder.recording) ZaloClient.voiceRecorder.stop();
            else ZaloClient.voiceRecorder.start();
        }
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.zoomIn")
        enabled: !mainWindow.wheelZoomSuppressed
        onActivated: mainWindow.applyZoomStep(1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.zoomOut")
        enabled: !mainWindow.wheelZoomSuppressed
        onActivated: mainWindow.applyZoomStep(-1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.zoomReset")
        enabled: !mainWindow.wheelZoomSuppressed
        onActivated: mainWindow.applyZoomStep(0)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.lock")
        enabled: ZaloClient.appLock.hasPasscode && !ZaloClient.appLock.locked
        onActivated: ZaloClient.appLock.lock()
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.hide")
        onActivated: {
            if (ZaloClient.trayAvailable) mainWindow.hide();
            else mainWindow.showMinimized();
        }
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.screenshot")
        enabled: mainWindow.shortcutsLive
        onActivated: ZaloClient.requestScreenshot(false)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.shortcuts")
        enabled: !ZaloClient.appLock.locked && (mainWindow.shortcutsLive || mainWindow.shortcutsHelpOpen)
        onActivated: mainWindow.shortcutsHelpOpen = !mainWindow.shortcutsHelpOpen
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("app.quit")
        onActivated: {
            mainWindow.forceQuit = true;
            Qt.quit();
        }
    }

    Connections {
        target: ZaloClient
        function onNotice(message) {
            noticeText.text = message;
            noticeBox.visible = true;
            noticeTimer.restart();
        }
        function onFriendRequestArrived(uid: string, name: string, avatar: string, message: string): void {
            friendToast.senderName = name;
            friendToast.requestMessage = message;
            friendToast.visible = true;
            friendToastTimer.restart();
        }
    }

    Item {
        anchors.fill: parent
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            enabled: !mainWindow.wheelZoomSuppressed
            onWheel: function(event) {
                if (event.angleDelta.y === 0) return;
                mainWindow.applyZoomStep(event.angleDelta.y > 0 ? 1 : -1);
                event.accepted = true;
            }
        }
    }

    Rectangle {
        id: friendToast
        objectName: "friendRequestToast"
        property string senderName: ""
        property string requestMessage: ""
        visible: false
        z: 2502
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.top: parent.top
        anchors.topMargin: 16
        width: Math.min(parent.width - 32, 360)
        height: friendToastRow.implicitHeight + 18
        radius: Theme.shapeMedium
        color: ThemeManager.surfaceColor
        border.color: Theme.zaloBlue
        border.width: 1

        RowLayout {
            id: friendToastRow
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 10
            spacing: 10

            ZIcon {
                name: "user_add"
                size: 20
                color: Theme.zaloBlueTonalText
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: friendToast.senderName.length > 0
                          ? I18n.t("%1 đã gửi lời mời kết bạn", "%1 sent you a friend request").arg(friendToast.senderName)
                          : I18n.t("Có lời mời kết bạn mới", "New friend request")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.typeLabelMedium
                    font.weight: Font.DemiBold
                    color: ThemeManager.textColor
                    elide: Text.ElideRight
                }
                Text {
                    textFormat: Text.PlainText
                    visible: friendToast.requestMessage.length > 0
                    Layout.fillWidth: true
                    text: friendToast.requestMessage
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.typeLabelSmall
                    color: ThemeManager.secondaryTextColor
                    elide: Text.ElideRight
                }
            }
            ZButton {
                objectName: "friendToastViewButton"
                variant: "tonal"
                small: true
                text: I18n.t("Xem", "View")
                onClicked: {
                    friendToast.visible = false;
                    friendToastTimer.stop();
                    ZaloClient.openFriendRequests();
                }
            }
            Rectangle {
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                radius: 12
                color: friendToastClose.containsMouse ? ThemeManager.hoverColor : ThemeManager.hoverClearColor
                ZIcon {
                    anchors.centerIn: parent
                    name: "close"
                    size: 14
                    color: ThemeManager.secondaryTextColor
                }
                MouseArea {
                    id: friendToastClose
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        friendToast.visible = false;
                        friendToastTimer.stop();
                    }
                }
            }
        }
        Timer {
            id: friendToastTimer
            interval: 6000
            onTriggered: friendToast.visible = false
        }
    }

    Rectangle {
        id: undoDeleteBar
        objectName: "undoDeleteBar"
        visible: ZaloClient.pendingDeleteConversation.length > 0
        z: 2501
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24 + mainWindow.callBarInset + (noticeBox.visible ? noticeBox.height + 8 : 0)
        width: Math.min(parent.width - 32, undoRow.implicitWidth + 24)
        height: 44
        radius: Theme.shapeMedium
        color: Theme.inverseSurface

        RowLayout {
            id: undoRow
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 8
            spacing: 12
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: I18n.t("Đã xóa hội thoại", "Conversation deleted")
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                color: Theme.inverseSurfaceText
            }
            ZButton {
                objectName: "undoDeleteButton"
                variant: "tonal"
                text: I18n.t("Hoàn tác", "Undo")
                onClicked: ZaloClient.undoDeleteConversation()
            }
        }
    }

    Rectangle {
        id: noticeBox
        visible: false
        z: 2500
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        width: Math.min(parent.width - 32, noticeText.implicitWidth + 32)
        height: noticeText.implicitHeight + 20
        radius: Theme.shapeMedium
        color: ThemeManager.surfaceColor
        border.color: ThemeManager.borderColor
        border.width: 1

        Text {
            id: noticeText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 32)
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            font.family: Theme.fontFamily
            font.pixelSize: 12
            color: ThemeManager.textColor
        }
        Timer {
            id: noticeTimer
            interval: 4000
            onTriggered: noticeBox.visible = false
        }
    }

    component LazyOverlay: Loader {
        anchors.fill: parent
        z: 900
    }
    LazyOverlay { active: ZaloClient.showSettingsModal; sourceComponent: SettingsModal {} }
    ZOverlay {
        id: profileOverlay
        z: 920
        anchors.fill: parent
        open: ZaloClient.showUserProfileModal
        scrimVisible: false
        sourceComponent: UserProfileModal {}
        origin: {
            const x = ZaloClient.profileOriginGlobalX - mainWindow.x;
            const y = ZaloClient.profileOriginGlobalY - mainWindow.y;
            if (ZaloClient.profileOriginGlobalX < 0 || x < 0 || y < 0 || x > width || y > height)
                return Qt.point(width / 2, height / 2);
            return Qt.point(x, y);
        }
    }
    LazyOverlay { active: ZaloClient.showAddFriendModal; sourceComponent: AddFriendModal {} }
    LazyOverlay { active: ZaloClient.showCreateGroupModal; sourceComponent: CreateGroupModal {} }
    LazyOverlay { active: ZaloClient.showForwardModal; sourceComponent: ForwardMessageModal {} }
    LazyOverlay { active: ZaloClient.showCreatePollModal; sourceComponent: CreatePollModal {} }
    LazyOverlay { id: pollOverlay; z: 905; active: ZaloClient.pollDialogId > 0; sourceComponent: PollVoteDialog {} }
    LazyOverlay { active: ZaloClient.groupAdmin.manageOpen; sourceComponent: GroupManageModal {} }
    LazyOverlay { active: ZaloClient.groupAdmin.joinOpen; sourceComponent: GroupJoinModal {} }
    LazyOverlay { active: ZaloClient.labels.manageOpen; sourceComponent: LabelManageModal {} }
    LazyOverlay {
        id: shortcutsHelpLoader
        z: 930
        active: mainWindow.shortcutsHelpOpen
        sourceComponent: ShortcutsDialog {}
    }
    Connections {
        target: UiWindow
        function onShortcutsRequested(): void { mainWindow.shortcutsHelpOpen = true; }
    }
    Connections {
        target: shortcutsHelpLoader.item
        ignoreUnknownSignals: true
        function onCloseRequested(): void { mainWindow.shortcutsHelpOpen = false; }
    }

    Loader {
        id: appLinkPopupLoader
        active: false
        sourceComponent: AppLinkPopup {}
    }
    Loader {
        id: hiddenPinPopupLoader
        active: false
        sourceComponent: HiddenPinPopup {}
    }
    ZConfirmDialog {
        id: dangerousFileDialog
        property string filePath: ""
        danger: true
        title: I18n.t("Mở tệp thực thi?", "Open executable file?")
        okText: I18n.t("Mở", "Open")
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: I18n.t("Tệp này có thể là chương trình thực thi. Chỉ mở khi bạn chắc chắn nó an toàn.\n",
                         "This file may be an executable program. Open it only if you're sure it's safe.\n")
                  + dangerousFileDialog.filePath
            font.family: Theme.fontFamily
            font.pixelSize: 13
            color: Theme.surfaceText
        }
        onAccepted: ZaloClient.confirmOpenLocalFile(dangerousFileDialog.filePath)
    }
    Connections {
        target: ZaloClient
        function onAppOnlyLinkRequested(url: string, title: string, thumb: string) {
            appLinkPopupLoader.active = true;
            appLinkPopupLoader.item.show(url, title, thumb);
        }
        function onHiddenFlowRequested(flow: string, convId: string, convName: string, bypass: bool) {
            hiddenPinPopupLoader.active = true;
            hiddenPinPopupLoader.item.start(flow, convId, convName, bypass);
        }
        function onDangerousFileOpenRequested(path: string) {
            dangerousFileDialog.filePath = path;
            dangerousFileDialog.open();
        }
    }

    LazyOverlay {
        z: 1500
        active: ImageViewerState.open
        source: active ? Qt.resolvedUrl("../chat/ImageViewer.qml") : ""
        onActiveChanged: if (!active) ZaloClient.requestMemoryTrim()
    }

    LazyOverlay {
        id: callOverlayLoader
        z: 2000
        active: !!(ZaloClient.calls && ZaloClient.calls.phase.length > 0)
        source: active ? Qt.resolvedUrl("../call/CallOverlay.qml") : ""
    }

    LazyOverlay {
        z: 950
        active: ZaloClient.showSyncPrompt && !ZaloClient.appLock.locked
        sourceComponent: SyncPromptDialog {}
    }

    Connections {
        target: ZaloClient.appLock
        function onLockedChanged(): void {
            if (!ZaloClient.appLock.locked) return;
            if (appLinkPopupLoader.item && typeof appLinkPopupLoader.item.close === "function") appLinkPopupLoader.item.close();
            if (hiddenPinPopupLoader.item && typeof hiddenPinPopupLoader.item.close === "function") hiddenPinPopupLoader.item.close();
            const overlay = mainWindow.overlay;
            if (overlay) {
                for (let i = 0; i < overlay.children.length; ++i) {
                    const ch = overlay.children[i];
                    if (ch && typeof ch.close === "function") ch.close();
                }
            }
        }
    }

    LazyOverlay {
        z: 3000
        active: ZaloClient.appLock.locked
        sourceComponent: LockScreen {}
    }
}
