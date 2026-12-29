pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Item {
    id: root
    visible: ZaloClient.showCreateGroupModal
    anchors.fill: parent
    z: 200

    property var selectedMembers: ({})
    property int selectedCount: 0
    property string filterText: ""
    property var friendList: []
    property var filteredFriends: []
    property bool creating: false
    property string resultMessage: ""
    property bool resultOk: false
    readonly property int minMembers: 2
    readonly property bool canCreate: root.selectedCount >= root.minMembers && !root.creating

    function updateFilteredFriends(): void {
        var all = root.friendList || [];
        var q = root.filterText.trim().toLowerCase();
        if (q.length === 0) {
            root.filteredFriends = all;
            return;
        }
        var res = [];
        for (var i = 0; i < all.length; ++i) {
            var item = all[i];
            if (item && item.name && item.name.toLowerCase().indexOf(q) !== -1) {
                res.push(item);
            }
        }
        root.filteredFriends = res;
    }

    function isMemberSelected(id: string): bool {
        return Boolean(root.selectedMembers && root.selectedMembers[id]);
    }

    function toggleMember(id: string): void {
        var s = Object.assign({}, root.selectedMembers || {});
        if (s[id]) {
            delete s[id];
        } else {
            s[id] = true;
        }
        root.selectedMembers = s;
        root.selectedCount = Object.keys(s).length;
    }

    function resetState(): void {
        root.selectedMembers = ({});
        root.selectedCount = 0;
        root.filterText = "";
        root.creating = false;
        root.resultMessage = "";
        root.resultOk = false;
        groupNameInput.text = "";
        memberSearchInput.text = "";
        root.friendList = ZaloClient.friendsForCard();
        root.updateFilteredFriends();
    }

    function closeModal(): void {
        root.resetState();
        ZaloClient.closeCreateGroup();
    }

    function submit(): void {
        if (!root.canCreate)
            return;
        root.creating = true;
        root.resultMessage = "";
        ZaloClient.createGroup(groupNameInput.text.trim(), Object.keys(root.selectedMembers));
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (visible)
            root.resetState();
    }

    Connections {
        target: ZaloClient
        function onGroupCreateFinished(ok: bool, message: string): void {
            if (!root.creating)
                return;
            root.creating = false;
            root.resultOk = ok;
            if (ok) {
                root.closeModal();
            } else {
                root.resultMessage = (message && message.length > 0)
                        ? message
                        : I18n.t("Không thể tạo nhóm. Vui lòng thử lại.",
                                 "Could not create the group. Please try again.");
            }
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
        id: modalCard
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 480)
        height: Math.min(root.height - 32, 560)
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
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: I18n.t("Tạo nhóm", "Create group")
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                    elide: Text.ElideRight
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

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40
                    radius: Theme.shapeControl
                    color: (Theme.stateLayer(Theme.surfaceText, Theme.stateHover))
                    border.color: Theme.outlineVariant
                    border.width: 1

                    ZIcon {
                        anchors.centerIn: parent
                        name: "group_add"
                        size: 20
                        color: Theme.surfaceVariantText
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    radius: Theme.shapeMedium
                    color: (Theme.stateLayer(Theme.surfaceText, Theme.stateHover))
                    border.color: groupNameInput.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                    border.width: groupNameInput.activeFocus ? 2 : 1

                    TextInput {
                        id: groupNameInput
                        ZEditMenu {
                            id: groupNameInputEditMenu
                            target: groupNameInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (point) => groupNameInputEditMenu.openAt(point.position)
                        }
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        verticalAlignment: TextInput.AlignVCenter
                        selectByMouse: true
                        clip: true

                        Text {
                            textFormat: Text.PlainText
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: I18n.t("Đặt tên nhóm", "Group name")
                            color: Theme.surfaceVariantText
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            elide: Text.ElideRight
                            visible: !groupNameInput.text && !groupNameInput.activeFocus
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                radius: Theme.shapeMedium
                color: (Theme.stateLayer(Theme.surfaceText, Theme.stateHover))
                border.color: memberSearchInput.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    ZIcon {
                        name: "search"
                        size: 15
                        color: Theme.surfaceVariantText
                    }

                    Timer {
                        id: memberSearchDebounce
                        interval: 150
                        onTriggered: {
                            root.filterText = memberSearchInput.text;
                            root.updateFilteredFriends();
                        }
                    }

                    TextInput {
                        id: memberSearchInput
                        ZEditMenu {
                            id: memberSearchInputEditMenu
                            target: memberSearchInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (point) => memberSearchInputEditMenu.openAt(point.position)
                        }
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        verticalAlignment: TextInput.AlignVCenter
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        selectByMouse: true
                        clip: true
                        onTextChanged: {
                            if (text.length === 0) {
                                memberSearchDebounce.stop();
                                root.filterText = "";
                                root.updateFilteredFriends();
                            } else {
                                memberSearchDebounce.restart();
                            }
                        }

                        Text {
                            textFormat: Text.PlainText
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: I18n.t("Tìm bạn bè theo tên", "Search friends by name")
                            color: Theme.surfaceVariantText
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            visible: !memberSearchInput.text && !memberSearchInput.activeFocus
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80

                ListView {
                    id: memberListView
                    anchors.fill: parent
                    clip: true
                    spacing: 2
                    model: root.filteredFriends
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    delegate: Rectangle {
                        id: memberRow
                        required property string id
                        required property string name
                        required property string avatar
                        readonly property string memberId: id || ""
                        readonly property string memberName: name || ""
                        readonly property string memberAvatar: avatar || ""
                        readonly property bool selected: root.isMemberSelected(memberRow.memberId)
                        width: memberListView.width
                        height: Math.max(52, memberRowLayout.implicitHeight + 10)
                        radius: Theme.shapeMedium
                        color: itemMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor

                        RowLayout {
                            id: memberRowLayout
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 12

                            Rectangle {
                                Layout.preferredWidth: 20
                                Layout.preferredHeight: 20
                                radius: Theme.shapeMedium
                                border.color: memberRow.selected ? Theme.zaloBlue : Theme.outlineVariant
                                border.width: 2
                                color: memberRow.selected ? Theme.zaloBlue : "transparent"

                                ZIcon {
                                    visible: memberRow.selected
                                    anchors.centerIn: parent
                                    name: "check"
                                    size: 14
                                    color: "#FFFFFF"
                                }
                            }

                            ZAvatar {
                                size: 36
                                avatarUrl: memberRow.memberAvatar
                                name: memberRow.memberName
                            }

                            Text {
                                Layout.fillWidth: true
                                text: memberRow.memberName
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                color: Theme.surfaceText
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: itemMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.toggleMember(memberRow.memberId)
                        }
                    }
                }

                ColumnLayout {
                    visible: memberListView.count === 0
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 320)
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        textFormat: Text.PlainText
                        text: (root.friendList && root.friendList.length === 0)
                              ? I18n.t("Chưa có bạn bè nào", "No friends yet")
                              : I18n.t("Không tìm thấy bạn bè phù hợp", "No matching friends")
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                        wrapMode: Text.WordWrap
                    }

                    Text {
                        textFormat: Text.PlainText
                        visible: root.friendList && root.friendList.length === 0
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: I18n.t("Hãy kết bạn trước khi tạo nhóm.", "Add some friends before creating a group.")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                        wrapMode: Text.WordWrap
                    }
                }
            }

            Text {
                visible: root.resultMessage.length > 0
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: root.resultMessage
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: root.resultOk ? Theme.onlineGreen : Theme.badgeRed
                wrapMode: Text.WordWrap
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.outlineVariant
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: root.selectedCount >= root.minMembers
                          ? I18n.t("Đã chọn " + root.selectedCount + " bạn", root.selectedCount + " friends selected")
                          : I18n.t("Chọn ít nhất " + root.minMembers + " bạn", "Select at least " + root.minMembers + " friends")
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                    elide: Text.ElideRight
                }

                Rectangle {
                    Layout.preferredWidth: cancelLabel.implicitWidth + 28
                    Layout.preferredHeight: 36
                    radius: Theme.shapeMedium
                    color: btnCancelMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor
                    border.color: Theme.outlineVariant
                    border.width: 1

                    Text {
                        textFormat: Text.PlainText
                        id: cancelLabel
                        anchors.centerIn: parent
                        text: I18n.t("Hủy", "Cancel")
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        color: Theme.surfaceText
                    }

                    MouseArea {
                        id: btnCancelMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeModal()
                    }
                }

                Rectangle {
                    Layout.preferredWidth: submitLabel.implicitWidth + 28
                    Layout.preferredHeight: 36
                    radius: Theme.shapeMedium
                    color: root.canCreate ? (btnSubmitMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlue)
                                          : (Theme.outlineVariant)

                    Text {
                        id: submitLabel
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: root.creating ? I18n.t("Đang tạo...", "Creating...") : I18n.t("Tạo nhóm", "Create group")
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: root.canCreate ? Theme.primaryText : Theme.surfaceVariantText
                    }

                    MouseArea {
                        id: btnSubmitMouse
                        anchors.fill: parent
                        enabled: root.canCreate
                        hoverEnabled: true
                        cursorShape: root.canCreate ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: root.submit()
                    }
                }
            }
        }
    }
}
