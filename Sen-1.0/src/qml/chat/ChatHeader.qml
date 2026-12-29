import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

ColumnLayout {
    id: chatHeader
    property var chat: null
    property alias searchInput: inChatSearchInput
    readonly property bool searchPopupOpen: searchResultsPopup.visible
    function closeSearchResults(): void { searchResultsPopup.close(); }
    Layout.fillWidth: true
    spacing: 0

    Rectangle {
        objectName: "chatHeaderBar"
        Layout.fillWidth: true
        Layout.preferredHeight: Theme.dp(56)
        color: Theme.panel

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 16
            spacing: 8

            Rectangle {
                visible: mainWindow.isCompactMode
                width: 32
                height: 32
                radius: Theme.shapeLarge
                color: btnBackMouse.pressed ? Theme.secondaryContainer :
                       (btnBackMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                scale: btnBackMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                ZIcon {
                    anchors.centerIn: parent
                    name: "arrow_left"
                    size: 16
                    color: Theme.surfaceText
                }

                MouseArea {
                    id: btnBackMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (chat && chat.compactBack) {
                            if (!chat.compactBack()) ZaloClient.openWelcomeScreen();
                        } else {
                            ZaloClient.openWelcomeScreen();
                        }
                    }
                    ToolTip.visible: containsMouse
                    ToolTip.text: I18n.t("Quay lại danh sách hội thoại", "Back to conversations")
                }
            }

            ZAvatar {
                id: headerAvatar
                objectName: "chatHeaderAvatar"
                size: 40
                avatarUrl: ZaloClient.currentConversationAvatar
                name: ZaloClient.currentConversationName
                isOnline: ZaloClient.currentConversationIsOnline
                isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(ZaloClient.currentConversationId)
                presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(ZaloClient.currentConversationId) : ""
                isGroup: ZaloClient.currentConversationIsGroup
                isVerified: ZaloClient.currentConversationIsOfficial || ZaloClient.currentConversationIsCloud
                memberCount: ZaloClient.currentConversationMemberCount
                memberAvatars: ZaloClient.currentConversationIsGroup ? ZaloClient.groupComposite(ZaloClient.currentConversationId, ZaloClient.currentConversationMemberCount) : []
                showStatusDot: !ZaloClient.currentConversationIsGroup && !ZaloClient.currentConversationIsOfficial && !ZaloClient.currentConversationIsCloud

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    hoverEnabled: true
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 350
                    ToolTip.text: I18n.t("Xem thông tin hội thoại", "View conversation info")
                    onClicked: chat.openHeaderTarget()
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.maximumWidth: Number.POSITIVE_INFINITY
                spacing: 2

                Text {
                    text: ZaloClient.currentConversationName.length > 0
                          ? ZaloClient.currentConversationName
                          : I18n.t("Người dùng Zalo", "Zalo user")
                    textFormat: Text.PlainText
                    font.family: Theme.fontFamily
                    font.weight: Font.Medium
                    font.pixelSize: 14
                    color: Theme.surfaceText
                    font.underline: headerNameMouse.containsMouse
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth

                    MouseArea {
                        id: headerNameMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: chat.openHeaderTarget()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: !ZaloClient.currentConversationIsCloud && (ZaloClient.currentConversationIsGroup || ZaloClient.currentConversationIsOnline
                             || ZaloClient.currentConversationStatus.length > 0 || ZaloClient.currentConversationHasPresence)

                    Rectangle {
                        visible: !ZaloClient.currentConversationIsGroup && ZaloClient.currentConversationIsOnline
                        width: 7
                        height: 7
                        radius: 3.5
                        color: Theme.onlineGreen
                    }

                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: {
                            if (ZaloClient.currentConversationIsCloud) return "";
                            if (ZaloClient.currentConversationIsGroup) {
                                if (ZaloClient.currentConversationMemberCount <= 0) return I18n.t("Nhóm", "Group");
                                let label = ZaloClient.currentConversationMemberCount + I18n.t(" thành viên", " members");
                                const online = ZaloClient.presenceRevision >= 0
                                               ? ZaloClient.onlineMemberCount(ZaloClient.currentConversationId) : 0;
                                if (online > 0) label += I18n.t(" · %1 đang hoạt động", " · %1 online").arg(online);
                                return label;
                            }
                            if (ZaloClient.currentConversationIsOnline) {
                                return I18n.t("Đang hoạt động", "Active now");
                            }
                            if (ZaloClient.currentConversationStatus.length > 0) return ZaloClient.currentConversationStatus;
                            return ZaloClient.currentConversationHasPresence ? I18n.t("Truy cập gần đây", "Recently active") : "";
                        }
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: (!ZaloClient.currentConversationIsGroup && ZaloClient.currentConversationIsOnline)
                               ? Theme.onlineGreen
                               : Theme.surfaceVariantText
                        font.underline: ZaloClient.currentConversationIsGroup && memberCountMouse.containsMouse
                        MouseArea {
                            id: memberCountMouse
                            anchors.fill: parent
                            enabled: ZaloClient.currentConversationIsGroup
                            hoverEnabled: true
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: ZaloClient.showConversationInfo = true
                        }
                    }
                }
            }

            RowLayout {
                objectName: "memberFaces"
                visible: ZaloClient.currentConversationIsGroup && chat.headerMembers.length > 0
                spacing: 4

                Repeater {
                    model: chat.headerMembers.slice(0, 3)
                    delegate: ZAvatar {
                        required property var modelData
                        size: 28
                        avatarUrl: modelData.avatar || ""
                        name: modelData.name || ""
                        isOnline: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserOnline(modelData.id || "")
                        isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(modelData.id || "")
                        showStatusDot: false
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.showConversationInfo = true
                        }
                    }
                }

                Rectangle {
                    visible: Math.max(ZaloClient.currentConversationMemberCount, chat.headerMembers.length) > 3
                    width: 28
                    height: 28
                    radius: Theme.shapeSmall
                    color: Theme.surfaceHigh
                    Text {
                        objectName: "memberFacesMore"
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: "+" + (Math.max(ZaloClient.currentConversationMemberCount, chat.headerMembers.length) - 3)
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: ZaloClient.showConversationInfo = true
                    }
                }

            }

            RowLayout {
                spacing: 4

                Rectangle {
                    visible: ZaloClient.currentConversationCanCreateGroup && !chat.headerOverflow
                    width: 32
                    height: 32
                    radius: Theme.shapeLarge
                    color: addMemMouse.pressed ? Theme.secondaryContainer :
                           (addMemMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                    scale: addMemMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                    Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "user_add"
                        size: 20
                        color: Theme.surfaceText
                    }

                    MouseArea {
                        id: addMemMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: ZaloClient.currentConversationIsGroup
                                      ? I18n.t("Thêm thành viên vào nhóm", "Add member to group")
                                      : I18n.t("Tạo nhóm với người này", "Create group with this person")
                        onClicked: ZaloClient.currentConversationIsGroup ? ZaloClient.groupAdmin.openManage(ZaloClient.currentConversationId) : ZaloClient.openCreateGroup()
                    }
                }

                Rectangle {
                    visible: !chat.headerSearchOverflow
                    width: 32
                    height: 32
                    radius: Theme.shapeLarge
                    color: (chat.showInChatSearch || searchMouse.containsMouse) ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    scale: searchMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                    Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "search"
                        size: 18
                        color: chat.showInChatSearch ? Theme.zaloBlue : Theme.surfaceText
                    }

                    MouseArea {
                        id: searchMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Tìm kiếm trong tin nhắn", "Search messages")
                        onClicked: chat.showInChatSearch ? chat.closeSearch() : chat.openSearch()
                    }
                }

                Rectangle {
                    visible: ZaloClient.currentConversationCanCall
                    width: 32
                    height: 32
                    radius: Theme.shapeLarge
                    color: voiceMouse.pressed ? Theme.secondaryContainer :
                           (voiceMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                    scale: voiceMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                    Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "phone"
                        size: 18
                        color: Theme.surfaceText
                    }

                    MouseArea {
                        id: voiceMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: ZaloClient.currentConversationIsGroup
                                      ? I18n.t("Cuộc gọi thoại nhóm", "Group voice call")
                                      : I18n.t("Cuộc gọi thoại", "Voice call")
                        onClicked: {
                            if (ZaloClient.currentConversationIsGroup) ZaloClient.startGroupCall(false);
                            else ZaloClient.startVoiceCall();
                        }
                    }
                }

                Rectangle {
                    visible: ZaloClient.currentConversationCanCall
                    width: 32
                    height: 32
                    radius: Theme.shapeLarge
                    color: videoMouse.pressed ? Theme.secondaryContainer :
                           (videoMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                    scale: videoMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                    Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "video"
                        size: 18
                        color: Theme.surfaceText
                    }

                    MouseArea {
                        id: videoMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: ZaloClient.currentConversationIsGroup
                                      ? I18n.t("Cuộc gọi video nhóm", "Group video call")
                                      : I18n.t("Cuộc gọi video", "Video call")
                        onClicked: {
                            if (ZaloClient.currentConversationIsGroup) ZaloClient.startGroupCall(true);
                            else ZaloClient.startVideoCall();
                        }
                    }
                }

                Rectangle {
                    visible: !chat.headerOverflow
                    width: 32
                    height: 32
                    radius: Theme.shapeLarge
                    color: (ZaloClient.showConversationInfo || infoMouse.containsMouse) ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    scale: infoMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                    Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                    ZIcon {
                        anchors.centerIn: parent
                        name: "sidebar_panel"
                        size: 18
                        color: ZaloClient.showConversationInfo ? Theme.zaloBlue : Theme.surfaceText
                    }

                    MouseArea {
                        id: infoMouse
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        hoverEnabled: true
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Thông tin hội thoại", "Conversation info")
                        onClicked: ZaloClient.toggleConversationInfo()
                    }
                }

                ZIconButton {
                    id: headerMoreButton
                    objectName: "headerMoreButton"
                    visible: chat.headerOverflow
                    iconName: "more_horiz"
                    tooltip: I18n.t("Thêm", "More")
                    onClicked: {
                        headerMoreMenu.x = Math.max(8, chatHeader.width - headerMoreMenu.width - 8);
                        headerMoreMenu.y = Theme.dp(56);
                        headerMoreMenu.open();
                    }
                }
            }
        }
    }

    Rectangle {
        objectName: "inChatSearchBar"
        visible: chat.showInChatSearch
        Layout.fillWidth: true
        Layout.preferredHeight: Theme.dp(42)
        color: Theme.surface

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 8

            ZIcon { name: "search"; size: 16; color: Theme.zaloBlue }

            TextInput {
                id: inChatSearchInput
                ZEditMenu {
                    id: inChatSearchInputEditMenu
                    target: inChatSearchInput
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: (point) => inChatSearchInputEditMenu.openAt(point.position)
                }
                Layout.fillWidth: true
                color: Theme.surfaceText
                font.family: Theme.fontFamily
                font.pixelSize: 13
                clip: true

                onTextChanged: searchDebounce.restart()
                onPreeditTextChanged: searchDebounce.restart()
                Keys.onReturnPressed: function(event) {
                    event.accepted = true;
                    Qt.inputMethod.commit();
                    chat.stepSearch((event.modifiers & Qt.ShiftModifier) ? 1 : -1);
                }
                Keys.onEnterPressed: function(event) {
                    event.accepted = true;
                    Qt.inputMethod.commit();
                    chat.stepSearch((event.modifiers & Qt.ShiftModifier) ? 1 : -1);
                }
                Keys.onEscapePressed: {
                    if (searchResultsPopup.visible) searchResultsPopup.close();
                    else chat.closeSearch();
                }
                Timer { id: searchDebounce; interval: 200; onTriggered: chat.runSearch() }

                Text {
                    textFormat: Text.PlainText
                    text: I18n.t("Tìm tin nhắn trong cuộc trò chuyện (không cần dấu)...",
                                 "Search messages in this conversation...")
                    color: Theme.surfaceVariantText
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    visible: !inChatSearchInput.text && !inChatSearchInput.preeditText && !inChatSearchInput.activeFocus
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Text {
                visible: inChatSearchInput.text.trim().length > 0 || inChatSearchInput.preeditText.trim().length > 0
                textFormat: Text.PlainText
                text: chat.searchHits.length === 0
                      ? I18n.t("Không có kết quả trong tin đã tải", "No results in loaded messages")
                      : (chat.searchHits.length - chat.searchCursor) + "/" + chat.searchHits.length
                font.family: Theme.fontFamily
                font.pixelSize: 11
                color: chat.searchHits.length === 0 ? Theme.surfaceVariantText : Theme.zaloBlue
            }

            Repeater {
                model: [ { icon: "arrow_up", step: -1, vi: "Kết quả trước", en: "Previous result" },
                         { icon: "arrow_down", step: 1, vi: "Kết quả sau", en: "Next result" } ]
                Rectangle {
                    id: searchStepBtn
                    required property var modelData
                    visible: chat.searchHits.length > 1
                    width: 24
                    height: 24
                    radius: Theme.shapeLarge
                    color: stepMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: searchStepBtn.modelData.icon; size: 14; color: Theme.surfaceVariantText }
                    MouseArea {
                        id: stepMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 400
                        ToolTip.text: I18n.t(searchStepBtn.modelData.vi, searchStepBtn.modelData.en)
                        onClicked: chat.stepSearch(searchStepBtn.modelData.step)
                    }
                }
            }

            ZIconButton {
                objectName: "searchResultsButton"
                visible: chat.searchHits.length > 0
                width: 24
                height: 24
                radius: 12
                iconName: "eye"
                iconSize: 16
                tooltip: searchResultsPopup.visible ? I18n.t("Ẩn danh sách kết quả", "Hide result list")
                                                    : I18n.t("Xem danh sách kết quả", "Show result list")
                onClicked: {
                    if (searchResultsPopup.visible) searchResultsPopup.close();
                    else {
                        searchResultsPopup.x = 0;
                        searchResultsPopup.y = chatHeader.width > 0 ? inChatSearchBar.y + inChatSearchBar.height : 0;
                        searchResultsPopup.width = chatHeader.width;
                        searchResultsPopup.open();
                    }
                }
            }

            Rectangle {
                width: 24
                height: 24
                radius: Theme.shapeLarge
                color: closeSearchMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor

                ZIcon {
                    anchors.centerIn: parent
                    name: "close"
                    size: 14
                    color: Theme.surfaceVariantText
                }

                MouseArea {
                    id: closeSearchMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 350
                    ToolTip.text: I18n.t("Đóng tìm kiếm", "Close search")
                    onClicked: chat.closeSearch()
                }
            }
        }
    }

    Popup {
        id: searchResultsPopup
        objectName: "searchResultsPopup"
        parent: chatHeader
        width: chatHeader.width
        height: Math.min(resultsHeader.implicitHeight + searchResultsList.contentHeight + 12,
                         Math.max(160, chat.height * 0.55))
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        background: Rectangle {
            color: ThemeManager.surfaceColor
            border.color: ThemeManager.borderColor
            border.width: 1
        }
        onOpened: searchResultsList.positionViewAtIndex(Math.max(0, chat.searchHits.length - 1 - chat.searchCursor),
                                                        ListView.Contain)

        contentItem: ColumnLayout {
            spacing: 0

            Text {
                id: resultsHeader
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.topMargin: 8
                Layout.bottomMargin: 4
                text: I18n.t("%1 kết quả trong cuộc trò chuyện", "%1 results in this conversation").arg(chat.searchHits.length)
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
                color: ThemeManager.secondaryTextColor
            }

            ListView {
                id: searchResultsList
                objectName: "searchResultsList"
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: searchResultsPopup.visible ? chat.searchHitDetails.length : 0
                delegate: Rectangle {
                    id: resultRow
                    required property int index
                    readonly property var hit: chat.searchHitDetails[chat.searchHitDetails.length - 1 - resultRow.index] || ({})
                    readonly property bool current: chat.searchHits.length - 1 - chat.searchCursor === resultRow.index
                    width: ListView.view.width
                    height: 60
                    color: resultRow.current ? ThemeManager.selectedColor
                           : (resultHover.hovered ? ThemeManager.hoverColor : ThemeManager.hoverClearColor)
                    HoverHandler { id: resultHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: chat.openSearchHitAt(resultRow.index) }
                    SearchHitRow {
                        anchors.fill: parent
                        avatarUrl: resultRow.hit.avatar || ""
                        title: resultRow.hit.senderName || ""
                        subtitle: resultRow.hit.text || ""
                        dateText: chat.searchHitDate(resultRow.hit.ts || 0)
                    }
                }
            }
        }
    }

    Popup {
        id: headerMoreMenu
        objectName: "headerMoreMenu"
        parent: chatHeader
        width: 220
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { color: ThemeManager.surfaceColor; radius: 8; border.color: ThemeManager.borderColor }
        contentItem: ColumnLayout {
            spacing: 2
            ZMenuRow {
                visible: chat.headerSearchOverflow
                icon: "search"
                label: I18n.t("Tìm kiếm trong tin nhắn", "Search messages")
                onTriggered: {
                    headerMoreMenu.close();
                    chat.openSearch();
                }
            }
            ZMenuRow {
                visible: ZaloClient.currentConversationCanCreateGroup
                icon: "user_add"
                label: ZaloClient.currentConversationIsGroup
                    ? I18n.t("Thêm thành viên vào nhóm", "Add member to group")
                    : I18n.t("Tạo nhóm với người này", "Create group with this person")
                onTriggered: {
                    headerMoreMenu.close();
                    if (ZaloClient.currentConversationIsGroup) ZaloClient.groupAdmin.openManage(ZaloClient.currentConversationId);
                    else ZaloClient.openCreateGroup();
                }
            }
            ZMenuRow {
                icon: "sidebar_panel"
                label: I18n.t("Thông tin hội thoại", "Conversation info")
                onTriggered: {
                    headerMoreMenu.close();
                    ZaloClient.toggleConversationInfo();
                }
            }
        }
    }

    Connections {
        target: chat
        ignoreUnknownSignals: true
        function onShowInChatSearchChanged(): void {
            if (chat && !chat.showInChatSearch) searchResultsPopup.close();
        }
    }

    Rectangle {
        visible: ZaloClient.antiPeeking
        Layout.fillWidth: true
        implicitHeight: 32
        color: Theme.zaloBlueLight
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            spacing: 8
            ZIcon { name: "eye_off"; size: 16; color: Theme.zaloBlueTonalText }
            Text {
                Layout.fillWidth: true
                readonly property string shortcutKey: ZaloClient.shortcuts.keys("privacy.antiPeeking")[0] || "Ctrl+Shift+H"
                textFormat: Text.PlainText
                text: I18n.t("Đang bật chống nhìn lén · rê chuột vào tin nhắn để xem (%1 để tắt)",
                             "Anti-peeking is on · hover a message to read it (%1 to turn off)").arg(shortcutKey)
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.zaloBlueTonalText
            }
            Text {
                text: I18n.t("Tắt", "Turn off")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
                font.underline: offMouse.containsMouse
                color: Theme.zaloBlueTonalText
                MouseArea {
                    id: offMouse
                    anchors.fill: parent
                    anchors.margins: -6
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: ZaloClient.setAntiPeeking(false)
                }
            }
        }
    }
}
