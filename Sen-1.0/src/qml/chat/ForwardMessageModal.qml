pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Item {
    id: root
    visible: ZaloClient.showForwardModal
    anchors.fill: parent
    z: 220

    property string filterText: ""
    readonly property string mode: ZaloClient.forwardMode
    property var sentIds: ({})
    property var friends: []

    Timer {
        id: filterTimer
        interval: 150
        onTriggered: root.filterText = filterInput.text.trim().toLowerCase()
    }

    function closeModal(): void {
        ZaloClient.closeForwardModal()
        filterInput.text = ""
    }

    function matches(name: string): bool {
        return root.filterText.length === 0 || (name || "").toLowerCase().indexOf(root.filterText) !== -1;
    }

    function sendTo(id: string, name: string): void {
        if (id.length === 0 || root.sentIds[id]) return;
        if (root.mode === "card") ZaloClient.sendContactCard(id, ZaloClient.forwardCardUid, "");
        else if (root.mode === "pickContact") ZaloClient.sendContactCard(ZaloClient.currentConversationId, id, name);
        else ZaloClient.forwardMessage(id, ZaloClient.forwardSourceMsgId);
        const next = Object.assign({}, root.sentIds);
        next[id] = true;
        root.sentIds = next;
        if (root.mode === "pickContact") root.closeModal();
    }

    Component.onCompleted: visibleChanged()
    onVisibleChanged: {
        if (visible) {
            filterTimer.stop()
            filterInput.text = ""
            root.filterText = ""
            root.sentIds = ({})
            root.friends = root.mode === "pickContact" ? ZaloClient.friendsForCard() : []
            filterInput.forceActiveFocus()
        } else {
            filterTimer.stop()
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
        width: Math.min(root.width - 32, 480)
        height: Math.min(root.height - 40, 560)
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
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: root.mode === "card" ? I18n.t("Chia sẻ danh thiếp", "Share contact card")
                          : root.mode === "pickContact" ? I18n.t("Gửi danh thiếp", "Send a contact card")
                          : I18n.t("Chuyển tiếp tin nhắn", "Forward message")
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                    elide: Text.ElideRight
                }

                Rectangle {
                    width: 28
                    height: 28
                    radius: Theme.shapeLarge
                    color: closeHover.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor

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
                height: Math.min(68, previewCol.implicitHeight + 16)
                radius: Theme.shapeSmall
                color: Theme.surfaceLow
                border.color: Theme.outlineVariant
                border.width: 1

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 3
                    radius: 1.5
                    color: Theme.primary
                }

                ColumnLayout {
                    id: previewCol
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    anchors.topMargin: 8
                    anchors.bottomMargin: 8
                    spacing: 2

                    Text {
                        textFormat: Text.PlainText
                        text: root.mode === "message" || root.mode === "messages" ? I18n.t("Nội dung tin nhắn:", "Message content:")
                                                      : I18n.t("Danh thiếp:", "Contact card:")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                    }

                    Text {
                        Layout.fillWidth: true
                        text: ZaloClient.forwardSourcePreview.length > 0
                              ? ZaloClient.forwardSourcePreview
                              : I18n.t("[Tin nhắn / Tệp đính kèm]", "[Message / Attachment]")
                        textFormat: Text.PlainText
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        color: Theme.surfaceText
                        elide: Text.ElideRight
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                radius: Theme.shapeSmall
                color: Theme.surfaceHigh
                border.color: filterInput.activeFocus ? Theme.primary : Theme.outlineVariant
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    ZIcon {
                        name: "search"
                        size: 16
                        color: Theme.surfaceVariantText
                    }

                    TextInput {
                        id: filterInput
                        ZEditMenu {
                            id: filterInputEditMenu
                            target: filterInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (point) => filterInputEditMenu.openAt(point.position)
                        }
                        Layout.fillWidth: true
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        color: Theme.surfaceText
                        selectionColor: Theme.primary
                        selectByMouse: true
                        clip: true
                        onTextChanged: {
                            if (text.trim().length === 0) {
                                filterTimer.stop()
                                root.filterText = ""
                            } else {
                                filterTimer.restart()
                            }
                        }

                        Text {
                            anchors.fill: parent
                            textFormat: Text.PlainText
                            text: root.mode === "pickContact" ? I18n.t("Tìm bạn bè...", "Search friends...")
                                                              : I18n.t("Tìm kiếm hội thoại hoặc liên hệ...", "Search conversations or contacts...")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceVariantText
                            visible: !filterInput.text && !filterInput.activeFocus
                        }
                    }

                    Rectangle {
                        visible: filterInput.text.length > 0
                        width: 18
                        height: 18
                        radius: 9
                        color: clearHover.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor

                        ZIcon {
                            anchors.centerIn: parent
                            name: "close"
                            size: 12
                            color: Theme.surfaceVariantText
                        }

                        MouseArea {
                            id: clearHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Xóa tìm kiếm", "Clear search")
                            onClicked: filterInput.text = ""
                        }
                    }
                }
            }

            Text {
                textFormat: Text.PlainText
                text: root.mode === "pickContact" ? I18n.t("Bạn bè", "Friends") : I18n.t("Gần đây", "Recent")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
                color: Theme.surfaceVariantText
                Layout.topMargin: 4
            }

            component TargetRow: Rectangle {
                id: rowItem
                property string rowId: ""
                property string rowName: ""
                property string rowAvatar: ""
                property string rowSub: ""
                property bool rowIsGroup: false
                property var rowMembers: []
                property int rowMemberCount: 0
                property bool rowHidden: false
                readonly property bool sent: root.sentIds[rowItem.rowId] === true
                radius: Theme.shapeMedium
                color: rowHover.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                visible: !rowItem.rowHidden && root.matches(rowItem.rowName)
                height: visible ? 52 : 0

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8
                    ZAvatar {
                        size: 38
                        avatarUrl: rowItem.rowAvatar
                        name: rowItem.rowName
                        isGroup: rowItem.rowIsGroup
                        memberCount: rowItem.rowMemberCount
                        memberAvatars: rowItem.rowMembers
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: rowItem.rowName
                            textFormat: Text.PlainText
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                            elide: Text.ElideRight
                        }
                        Text {
                            visible: rowItem.rowSub.length > 0
                            Layout.fillWidth: true
                            text: rowItem.rowSub.replace(/[\r\n\u2028\u2029]+/g, " ")
                            textFormat: Text.PlainText
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            color: Theme.surfaceVariantText
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                            maximumLineCount: 1
                        }
                    }
                    ZButton {
                        variant: rowItem.sent ? "secondary" : "primary"
                        enabled: !rowItem.sent
                        text: rowItem.sent ? I18n.t("Đã gửi", "Sent") : I18n.t("Gửi", "Send")
                        onClicked: root.sendTo(rowItem.rowId, rowItem.rowName)
                    }
                }
                MouseArea {
                    id: rowHover
                    anchors.fill: parent
                    z: -1
                    hoverEnabled: true
                    onClicked: root.sendTo(rowItem.rowId, rowItem.rowName)
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ListView {
                    id: targetList
                    visible: root.mode !== "pickContact"
                    anchors.fill: parent
                    clip: true
                    model: (root.visible && root.mode !== "pickContact") ? ZaloClient.conversationsForForward(root.filterText) : null
                    spacing: 4
                    ScrollBar.vertical: ScrollBar { active: true; width: 6 }
                    delegate: TargetRow {
                        required property string id
                        required property string name
                        required property string avatarUrl
                        required property string lastMessage
                        required property bool isGroup
                        required property int memberCount
                        required property var memberAvatars
                        width: targetList.width
                        rowId: id || ""
                        rowName: name || (isGroup ? I18n.t("Nhóm", "Group") : I18n.t("Người dùng Zalo", "Zalo user"))
                        rowAvatar: avatarUrl || ""
                        rowIsGroup: !!isGroup
                        rowMemberCount: memberCount || 0
                        rowMembers: memberAvatars || []
                        rowSub: ZaloClient.antiPeeking ? "" : (lastMessage || (isGroup ? I18n.t("Nhóm", "Group") : I18n.t("Cá nhân", "Direct")))
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: root.mode !== "pickContact" && targetList.count === 0
                    width: parent.width - 32
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: I18n.t("Không tìm thấy hội thoại phù hợp", "No matching conversations")
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                }

                ListView {
                    id: friendList
                    visible: root.mode === "pickContact"
                    anchors.fill: parent
                    clip: true
                    model: root.friends
                    spacing: 4
                    ScrollBar.vertical: ScrollBar { active: true; width: 6 }
                    delegate: TargetRow {
                        required property string id
                        required property string name
                        required property string avatar
                        width: friendList.width
                        rowId: id
                        rowName: name
                        rowAvatar: avatar || ""
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: root.mode === "pickContact" && friendList.count === 0
                    width: parent.width - 32
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: I18n.t("Chưa có bạn bè nào", "No friends yet")
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 8

                Item { Layout.fillWidth: true }

                Rectangle {
                    width: 80
                    height: 32
                    radius: Theme.shapeSmall
                    color: closeBtnHover.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    border.color: Theme.outlineVariant
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: I18n.t("Đóng", "Close")
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        color: Theme.surfaceText
                    }

                    MouseArea {
                        id: closeBtnHover
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closeModal()
                    }
                }
            }
        }
    }
}
