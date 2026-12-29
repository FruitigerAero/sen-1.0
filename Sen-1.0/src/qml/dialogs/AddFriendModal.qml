pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Item {
    id: root
    visible: ZaloClient.showAddFriendModal
    anchors.fill: parent
    z: 200

    readonly property bool windowShowing: UiWindow.showing
    property bool searching: false
    property string searchMode: "auto"
    property bool hasResult: false
    property var foundProfile: ({})
    readonly property string foundUid: root.foundProfile.uid || ""
    readonly property string foundAvatar: root.foundProfile.avatar || ""
    readonly property string foundName: root.foundProfile.name || ""
    readonly property bool foundIsFriend: root.foundProfile.isFriend === true
    readonly property string foundSubtitle: root.foundProfile.subtitle || ""
    property string searchError: ""
    property bool requestPending: false
    property string requestMessage: ""
    property bool requestOk: false

    ListModel {
        id: localMatchesModel
    }

    function refreshLocalMatches(): void {
        localMatchesModel.clear();
        const q = phoneInput.text.trim();
        if (q.length === 0 || root.searchMode === "phone") return;
        if (root.searchMode === "auto" && (ZaloClient.looksLikePhone(q) || q.startsWith("@"))) return;
        const hits = ZaloClient.searchLocalPeople(q);
        for (let i = 0; i < hits.length; ++i) {
            localMatchesModel.append({
                uid: String(hits[i].uid || ""),
                name: String(hits[i].name || ""),
                avatar: String(hits[i].avatar || ""),
                isFriend: !!hits[i].isFriend,
                subtitle: String(hits[i].subtitle || "")
            });
        }
    }

    function resetState(): void {
        root.searching = false;
        root.hasResult = false;
        root.foundProfile = ({});
        root.searchError = "";
        root.requestPending = false;
        root.requestMessage = "";
        root.requestOk = false;
        phoneInput.text = "";
        greetingInput.text = "";
        localMatchesModel.clear();
    }

    function closeModal(): void {
        root.resetState();
        ZaloClient.closeAddFriend();
    }

    function defaultGreeting(): string {
        return I18n.t("Xin chào, mình là ", "Hi, I'm ") + ZaloClient.currentUserName;
    }

    function searchByUsernameNow(rawText: string): void {
        const uname = ZaloClient.normalizeUsernameQuery(rawText);
        if (uname.length === 0) {
            root.searchError = I18n.t("Vui lòng nhập tên người dùng để tìm kiếm.",
                                      "Please enter a username to search.");
            return;
        }
        root.hasResult = false;
        root.requestMessage = "";
        root.requestPending = false;
        root.requestOk = false;
        root.searchError = "";
        root.searching = true;
        ZaloClient.findUserByUsername(uname);
    }

    function triggerSearch(): void {
        root.hasResult = false;
        root.requestMessage = "";
        root.requestPending = false;
        root.requestOk = false;
        const inputText = phoneInput.text.trim();
        if (inputText.length === 0) {
            root.searchError = root.searchMode === "phone"
                               ? I18n.t("Vui lòng nhập số điện thoại để tìm kiếm.", "Please enter a phone number to search.")
                               : (root.searchMode === "username"
                                  ? I18n.t("Vui lòng nhập tên người dùng để tìm kiếm.", "Please enter a username to search.")
                                  : I18n.t("Nhập tên, số điện thoại hoặc @username để tìm.", "Enter a name, phone number, or @username to search."));
            return;
        }

        if (root.searchMode === "username") {
            root.searchByUsernameNow(inputText);
            return;
        }

        if (root.searchMode === "phone" || ZaloClient.looksLikePhone(inputText)) {
            const digits = ZaloClient.phoneDigits(inputText);
            if (ZaloClient.phoneDigitCount(digits) < 9) {
                root.searchError = I18n.t("Số điện thoại không hợp lệ (cần ít nhất 9 số).",
                                          "Invalid phone number (at least 9 digits required).");
                return;
            }
            root.searchError = "";
            root.searching = true;
            ZaloClient.findUserByPhone(digits);
            return;
        }

        if (inputText.startsWith("@")) {
            root.searchByUsernameNow(inputText);
            return;
        }

        root.refreshLocalMatches();
        if (localMatchesModel.count === 0) {
            root.searchByUsernameNow(inputText);
        } else {
            root.searchError = "";
        }
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (visible) {
            root.resetState();
            phoneInput.forceActiveFocus();
        }
    }

    Connections {
        target: ZaloClient
        function onUserSearchFinished(ok: bool, profile: var, message: string): void {
            if (!root.searching)
                return;
            root.searching = false;
            if (ok && profile && profile.uid) {
                root.foundProfile = profile;
                root.hasResult = true;
                root.searchError = "";
                root.requestMessage = "";
                root.requestPending = false;
                root.requestOk = false;
                greetingInput.text = root.defaultGreeting();
            } else {
                root.hasResult = false;
                root.searchError = (message && message.length > 0)
                        ? message
                        : I18n.t("Không tìm thấy người dùng phù hợp.", "No matching user found.");
            }
        }
        function onFriendRequestFinished(ok: bool, message: string): void {
            if (!root.requestPending)
                return;
            root.requestPending = false;
            root.requestOk = ok;
            root.requestMessage = (message && message.length > 0)
                    ? message
                    : (ok ? I18n.t("Đã gửi lời mời kết bạn.", "Friend request sent.")
                          : I18n.t("Không thể gửi lời mời kết bạn.", "Could not send friend request."));
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "#000000"
        opacity: root.visible ? 0.5 : 0
        Behavior on opacity { NumberAnimation { duration: 150 } }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onClicked: (mouse) => { if (mouse.button === Qt.LeftButton) root.closeModal(); }
        }
    }

    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 440)
        height: Math.min(root.height - 32, cardLayout.implicitHeight + 40)
        scale: root.visible ? 1.0 : 0.96
        opacity: root.visible ? 1.0 : 0.0
        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionStandard; easing.type: Theme.easingStandard } }
        Behavior on opacity { NumberAnimation { duration: 150 } }
        radius: Theme.shapeLarge
        color: Theme.surface
        border.color: Theme.outlineVariant
        border.width: 1

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: cardLayout
            anchors.fill: parent
            anchors.margins: 20
            spacing: 16

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: I18n.t("Tìm & thêm bạn", "Find & add people")
                        font.family: Theme.fontFamily
                        font.pixelSize: 16
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: I18n.t("Tìm theo tên trong danh bạ, hoặc số điện thoại / @username trên Zalo.",
                                     "Search contacts by name, or find anyone on Zalo by phone or @username.")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                        wrapMode: Text.WordWrap
                    }
                }

                Rectangle {
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    width: 28
                    height: 28
                    radius: Theme.shapeLarge
                    color: closeHover.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor

                    ZIcon {
                        anchors.centerIn: parent
                        name: "close"
                        size: 16
                        color: Theme.surfaceVariantText
                    }

                    MouseArea {
                        id: closeHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Đóng", "Close")
                        onClicked: root.closeModal()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.outlineVariant
            }

            ScrollView {
                id: bodyScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: bodyLayout.implicitHeight
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    id: bodyLayout
                    width: bodyScroll.availableWidth
                    spacing: 16

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Repeater {
                            model: [
                                { key: "auto", vi: "Tự động", en: "Auto" },
                                { key: "phone", vi: "Số điện thoại", en: "Phone" },
                                { key: "username", vi: "Tên người dùng", en: "Username" }
                            ]
                            Rectangle {
                                id: modePill
                                required property string key
                                required property string vi
                                required property string en
                                readonly property string modeKey: modePill.key || ""
                                readonly property string modeVi: modePill.vi || ""
                                readonly property string modeEn: modePill.en || ""
                                readonly property bool on: root.searchMode === modePill.modeKey
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                radius: Theme.shapeMedium
                                color: modePill.on ? Theme.zaloBlueLight : Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                border.color: modePill.on ? Theme.zaloBlue : Theme.outlineVariant
                                border.width: 1
                                Text {
                                    textFormat: Text.PlainText
                                    anchors.centerIn: parent
                                    text: I18n.t(modePill.modeVi, modePill.modeEn)
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 13
                                    font.weight: modePill.on ? Font.Medium : Font.Normal
                                    color: modePill.on ? Theme.zaloBlueTonalText : Theme.surfaceText
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.searchMode = modePill.modeKey;
                                        root.hasResult = false;
                                        root.searchError = "";
                                        root.refreshLocalMatches();
                                        phoneInput.forceActiveFocus();
                                    }
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Rectangle {
                            visible: root.searchMode === "phone"
                            Layout.preferredWidth: root.searchMode === "phone" ? 64 : 0
                            Layout.preferredHeight: 38
                            radius: Theme.shapeMedium
                            color: (Theme.stateLayer(Theme.surfaceText, Theme.stateHover))
                            border.color: Theme.outlineVariant
                            border.width: 1

                            Text {
                                textFormat: Text.PlainText
                                anchors.centerIn: parent
                                text: "+84"
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: Theme.surfaceText
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 80
                            Layout.preferredHeight: 38
                            radius: Theme.shapeMedium
                            color: (Theme.stateLayer(Theme.surfaceText, Theme.stateHover))
                            border.color: phoneInput.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                            border.width: phoneInput.activeFocus ? 2 : 1

                            TextInput {
                                id: phoneInput
                                ZEditMenu {
                                    id: phoneInputEditMenu
                                    target: phoneInput
                                }
                                TapHandler {
                                    acceptedButtons: Qt.RightButton
                                    onTapped: (point) => phoneInputEditMenu.openAt(point.position)
                                }
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                color: Theme.surfaceText
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                verticalAlignment: TextInput.AlignVCenter
                                inputMethodHints: root.searchMode === "phone" ? Qt.ImhDialableCharactersOnly : Qt.ImhNone
                                selectByMouse: true
                                clip: true
                                enabled: !root.searching
                                onTextChanged: {
                                    root.searchError = "";
                                    root.refreshLocalMatches();
                                }

                                Text {
                                    anchors.fill: parent
                                    verticalAlignment: Text.AlignVCenter
                                    textFormat: Text.PlainText
                                    text: root.searchMode === "phone"
                                          ? I18n.t("Nhập số điện thoại (vd: 0901234567 hoặc 901234567)", "Enter phone number")
                                          : (root.searchMode === "username"
                                             ? I18n.t("Nhập tên người dùng (@username)", "Enter username (@username)")
                                             : I18n.t("Tên, số điện thoại hoặc @username", "Name, phone number, or @username"))
                                    color: Theme.surfaceVariantText
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 13
                                    elide: Text.ElideRight
                                    visible: !phoneInput.text && !phoneInput.activeFocus
                                }

                                Keys.onReturnPressed: root.triggerSearch()
                                Keys.onEnterPressed: root.triggerSearch()
                            }
                        }

                        Rectangle {
                            Layout.preferredWidth: searchLabel.implicitWidth + 28
                            Layout.preferredHeight: 38
                            radius: Theme.shapeMedium
                            opacity: root.searching ? 0.7 : 1.0
                            color: btnSearchMouse.containsMouse && !root.searching ? Theme.zaloBlueHover : Theme.zaloBlue

                            Text {
                                id: searchLabel
                                anchors.centerIn: parent
                                textFormat: Text.PlainText
                                text: root.searching ? I18n.t("Đang tìm...", "Searching...")
                                                     : I18n.t("Tìm kiếm", "Search")
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: "#FFFFFF"
                            }

                            MouseArea {
                                id: btnSearchMouse
                                anchors.fill: parent
                                enabled: !root.searching
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.triggerSearch()
                            }
                        }
                    }

                    RowLayout {
                        visible: root.searching
                        Layout.fillWidth: true
                        spacing: 8

                        BusyIndicator {
                            Layout.preferredWidth: 22
                            Layout.preferredHeight: 22
                            running: root.searching && root.windowShowing
                        }

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Đang tìm người dùng...", "Looking up user...")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                            wrapMode: Text.WordWrap
                        }
                    }

                    Rectangle {
                        visible: root.searchError.length > 0 && !root.searching
                        Layout.fillWidth: true
                        Layout.preferredHeight: errorText.implicitHeight + 16
                        radius: Theme.shapeSmall
                        color: (ThemeManager.errorBackgroundColor)
                        border.color: Theme.badgeRed
                        border.width: 1

                        Text {
                            id: errorText
                            anchors.fill: parent
                            anchors.margins: 8
                            verticalAlignment: Text.AlignVCenter
                            textFormat: Text.PlainText
                            text: root.searchError
                            color: Theme.badgeRed
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                    }

                    ColumnLayout {
                        visible: localMatchesModel.count > 0
                        Layout.fillWidth: true
                        spacing: 6

                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: I18n.t("Trong danh bạ & nhóm chung (%1)", "In contacts & shared groups (%1)").arg(localMatchesModel.count)
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: Theme.surfaceVariantText
                        }

                        Repeater {
                            model: localMatchesModel
                            delegate: Rectangle {
                                id: localRow
                                objectName: "addFriendLocalRow"
                                required property string uid
                                required property string name
                                required property string avatar
                                required property bool isFriend
                                required property string subtitle

                                Layout.fillWidth: true
                                implicitHeight: localRowLayout.implicitHeight + 14
                                radius: Theme.shapeMedium
                                color: localHover.containsMouse ? ThemeManager.hoverColor : ThemeManager.cardBackgroundColor
                                border.color: ThemeManager.borderColor
                                border.width: 1

                                MouseArea {
                                    id: localHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: ZaloClient.viewProfile(localRow.uid)
                                }

                                RowLayout {
                                    id: localRowLayout
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.margins: 10
                                    spacing: 10

                                    ZAvatar {
                                        size: 38
                                        avatarUrl: localRow.avatar
                                        name: localRow.name
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        Text {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                            text: localRow.name
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            color: Theme.surfaceText
                                        }

                                        Text {
                                            textFormat: Text.PlainText
                                            Layout.fillWidth: true
                                            elide: Text.ElideRight
                                            text: localRow.subtitle
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 11
                                            color: Theme.surfaceVariantText
                                        }
                                    }

                                    ZButton {
                                        variant: "tonal"
                                        small: true
                                        implicitHeight: 28
                                        text: I18n.t("Nhắn tin", "Chat")
                                        onClicked: {
                                            ZaloClient.openConversationWithContact(localRow.uid, localRow.name, localRow.avatar);
                                            root.closeModal();
                                        }
                                    }
                                }
                            }
                        }

                        ZButton {
                            visible: root.searchMode === "auto" && phoneInput.text.trim().length > 0 && !root.searching
                            Layout.fillWidth: true
                            variant: "secondary"
                            iconName: "search"
                            text: I18n.t("Tìm tên người dùng «%1» trên Zalo", "Search username \"%1\" on Zalo")
                                  .arg(ZaloClient.normalizeUsernameQuery(phoneInput.text))
                            onClicked: root.searchByUsernameNow(phoneInput.text)
                        }
                    }

                    Rectangle {
                        visible: root.hasResult
                        Layout.fillWidth: true
                        Layout.preferredHeight: resultLayout.implicitHeight + 24
                        radius: Theme.shapeMedium
                        color: (Theme.surfaceLow)
                        border.color: Theme.outlineVariant
                        border.width: 1

                        ColumnLayout {
                            id: resultLayout
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 12

                            Item {
                                Layout.fillWidth: true
                                implicitHeight: foundProfileRow.implicitHeight
                                RowLayout {
                                    id: foundProfileRow
                                    anchors.fill: parent
                                    spacing: 12

                                    ZAvatar {
                                        size: 48
                                        avatarUrl: root.foundAvatar
                                        name: root.foundName
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: root.foundName
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 14
                                            font.weight: Font.Medium
                                            color: foundProfileMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceText
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            text: root.foundIsFriend
                                                  ? I18n.t("Đã là bạn bè", "Already friends")
                                                  : (root.foundSubtitle.length > 0
                                                     ? root.foundSubtitle
                                                     : I18n.t("Người dùng Zalo", "Zalo user"))
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 11
                                            color: root.foundIsFriend ? Theme.onlineGreen : Theme.surfaceVariantText
                                            elide: Text.ElideRight
                                        }
                                    }
                                }
                                MouseArea {
                                    id: foundProfileMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        if (root.foundUid.length > 0)
                                            ZaloClient.viewProfile(root.foundUid);
                                    }
                                }
                            }

                            Rectangle {
                                visible: !root.foundIsFriend
                                Layout.fillWidth: true
                                Layout.preferredHeight: 38
                                radius: Theme.shapeMedium
                                color: (Theme.surface)
                                border.color: greetingInput.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                                border.width: greetingInput.activeFocus ? 2 : 1

                                TextInput {
                                    id: greetingInput
                                    ZEditMenu {
                                        id: greetingInputEditMenu
                                        target: greetingInput
                                    }
                                    TapHandler {
                                        acceptedButtons: Qt.RightButton
                                        onTapped: (point) => greetingInputEditMenu.openAt(point.position)
                                    }
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    color: Theme.surfaceText
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    verticalAlignment: TextInput.AlignVCenter
                                    selectByMouse: true
                                    clip: true

                                    Text {
                                        textFormat: Text.PlainText
                                        anchors.fill: parent
                                        verticalAlignment: Text.AlignVCenter
                                        text: I18n.t("Lời chào", "Greeting message")
                                        color: Theme.surfaceVariantText
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 12
                                        visible: !greetingInput.text && !greetingInput.activeFocus
                                    }
                                }
                            }

                            Text {
                                visible: root.requestMessage.length > 0
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: root.requestMessage
                                font.family: Theme.fontFamily
                                font.pixelSize: 12
                                color: root.requestOk ? Theme.onlineGreen : Theme.badgeRed
                                wrapMode: Text.WordWrap
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Item { Layout.fillWidth: true }

                                Rectangle {
                                    Layout.preferredWidth: msgLabel.implicitWidth + 28
                                    Layout.preferredHeight: 34
                                    radius: Theme.shapeMedium
                                    color: btnMsgMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor
                                    border.color: Theme.outlineVariant
                                    border.width: 1

                                    Text {
                                        textFormat: Text.PlainText
                                        id: msgLabel
                                        anchors.centerIn: parent
                                        text: I18n.t("Nhắn tin", "Chat")
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        color: Theme.surfaceText
                                    }

                                    MouseArea {
                                        id: btnMsgMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            ZaloClient.openConversationWithContact(root.foundUid, root.foundName, root.foundAvatar);
                                            root.closeModal();
                                        }
                                    }
                                }

                                Rectangle {
                                    visible: !root.foundIsFriend
                                    Layout.preferredWidth: addLabel.implicitWidth + 28
                                    Layout.preferredHeight: 34
                                    radius: Theme.shapeMedium
                                    opacity: (root.requestPending || root.requestOk) ? 0.7 : 1.0
                                    color: btnAddMouse.containsMouse && btnAddMouse.enabled ? Theme.zaloBlueHover : Theme.zaloBlue

                                    Text {
                                        id: addLabel
                                        anchors.centerIn: parent
                                        textFormat: Text.PlainText
                                        text: root.requestPending ? I18n.t("Đang gửi...", "Sending...")
                                              : (root.requestOk ? I18n.t("Đã gửi lời mời", "Request sent")
                                                                : I18n.t("Kết bạn", "Add friend"))
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                        color: "#FFFFFF"
                                    }

                                    MouseArea {
                                        id: btnAddMouse
                                        anchors.fill: parent
                                        enabled: !root.requestPending && !root.requestOk
                                        hoverEnabled: true
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: {
                                            root.requestMessage = "";
                                            root.requestPending = true;
                                            ZaloClient.sendFriendRequest(root.foundProfile.uid, greetingInput.text);
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: searchTipRow.implicitHeight + 14
                        radius: Theme.shapeSmall
                        color: ThemeManager.infoBackgroundColor

                        RowLayout {
                            id: searchTipRow
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.margins: 10
                            spacing: 8

                            ZIcon {
                                Layout.alignment: Qt.AlignTop
                                name: "info"
                                size: 15
                                color: Theme.zaloBlueTonalText
                            }

                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: I18n.t("Tìm theo tên sẽ lọc bạn bè và người quen trong nhóm chung. Để tìm người lạ trên Zalo, nhập số điện thoại hoặc @username.",
                                             "Name search covers friends and people in shared groups. To find new people on Zalo, enter a phone number or @username.")
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                color: Theme.surfaceText
                            }
                        }
                    }
                }
            }
        }
    }
}
