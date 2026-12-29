pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Item {
    id: root
    anchors.fill: parent
    readonly property var preview: ZaloClient.groupAdmin.preview
    readonly property string previewGroupId: root.preview.groupId || ""
    readonly property string previewLink: root.preview.link || ""
    readonly property bool previewLoading: root.preview.loading === true
    readonly property string previewError: root.preview.error || ""
    readonly property string previewAvatar: root.preview.avatar || ""
    readonly property string previewName: root.preview.name || ""
    readonly property int previewTotalMember: root.preview.totalMember || 0
    readonly property string previewDesc: root.preview.desc || ""
    readonly property var previewMembers: root.preview.members || []
    readonly property bool previewNeedsApproval: root.preview.needsApproval === true
    readonly property bool previewIsMember: root.preview.isMember === true
    readonly property bool previewJoining: root.preview.joining === true
    readonly property bool hasGroup: root.previewGroupId.length > 0

    function close(): void { ZaloClient.groupAdmin.closeJoin(); }

    Component.onCompleted: {
        linkField.text = root.previewLink;
        if (linkField.text.length === 0) linkField.forceActiveFocus();
    }

    Rectangle {
        anchors.fill: parent
        color: "#000000"
        opacity: 0.5
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onClicked: (mouse) => { if (mouse.button === Qt.LeftButton) root.close(); }
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 420)
        height: Math.min(root.height - 40, content.implicitHeight + 40)
        radius: Theme.shapeLarge
        color: Theme.surface
        border.color: Theme.outlineVariant
        border.width: 1
        clip: true
        MouseArea { anchors.fill: parent }

        Flickable {
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            anchors.fill: parent
            anchors.margins: 20
            contentWidth: width
            contentHeight: content.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: content
                width: parent.width
                spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ZIcon { name: "link"; size: 20; color: Theme.zaloBlue }
                Text {
                    Layout.fillWidth: true
                    text: I18n.t("Tham gia nhóm bằng link", "Join a group by link")
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                }
                Rectangle {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    radius: Theme.shapeLarge
                    color: closeMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: "close"; size: 16; color: Theme.surfaceVariantText }
                    MouseArea {
                        id: closeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Đóng", "Close")
                        onClicked: root.close()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                ZTextField {
                    id: linkField
                    Layout.fillWidth: true
                    placeholderText: ApiConfig.value("url.group.placeholder")
                    onAccepted: ZaloClient.groupAdmin.previewLink(text)
                }
                ZButton {
                    variant: "secondary"
                    text: I18n.t("Xem", "Open")
                    enabled: linkField.text.trim().length > 0 && !root.previewLoading
                    onClicked: ZaloClient.groupAdmin.previewLink(linkField.text)
                }
            }

            Text {
                visible: root.previewLoading
                text: I18n.t("Đang tải thông tin nhóm…", "Loading the group…")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceVariantText
            }
            Text {
                visible: root.previewError.length > 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: root.previewError
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.badgeRed
            }

            ColumnLayout {
                visible: root.hasGroup
                Layout.fillWidth: true
                spacing: 8
                ZAvatar {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 72
                    Layout.preferredHeight: 72
                    size: 72
                    avatarUrl: root.previewAvatar
                    name: root.previewName
                    showStatusDot: false
                }
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: root.previewName
                    textFormat: Text.PlainText
                    font.family: Theme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                }
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: I18n.t("%1 thành viên", "%1 members").arg(root.previewTotalMember)
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                }
                Text {
                    visible: root.previewDesc.length > 0
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    elide: Text.ElideRight
                    id: previewDescText
                    text: ZaloClient.linkifyText(root.previewDesc)
                    textFormat: Text.StyledText
                    linkColor: Theme.linkColor
                    onLinkActivated: function(link) { ZaloClient.openLink(link); }
                    HoverHandler { cursorShape: previewDescText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    color: Theme.surfaceText
                }
                Row {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: -6
                    Repeater {
                        model: root.previewMembers
                        ZAvatar {
                            id: previewMemberAvatar
                            required property string avatar
                            required property string name
                            readonly property string mAvatar: previewMemberAvatar.avatar || ""
                            readonly property string mName: previewMemberAvatar.name || ""
                            width: 28
                            height: 28
                            size: 28
                            avatarUrl: previewMemberAvatar.mAvatar
                            name: previewMemberAvatar.mName
                            showStatusDot: false
                        }
                    }
                }
                Text {
                    visible: root.previewNeedsApproval && !root.previewIsMember
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: I18n.t("Nhóm cần trưởng hoặc phó nhóm duyệt trước khi bạn vào nhóm.",
                                 "The owner or a deputy must approve you before you join.")
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                }
                ZButton {
                    Layout.fillWidth: true
                    enabled: !root.previewJoining
                    text: root.previewIsMember ? I18n.t("Mở nhóm", "Open group")
                          : root.previewJoining ? I18n.t("Đang tham gia…", "Joining…")
                          : root.previewNeedsApproval ? I18n.t("Gửi yêu cầu tham gia", "Ask to join")
                          : I18n.t("Tham gia nhóm", "Join group")
                    onClicked: ZaloClient.groupAdmin.join()
                }
            }
            }
        }
    }
}
