pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import Sen

// Quiet empty state for "no conversation selected".
// No illustration or promotion: just a clear next step.
Rectangle {
    id: root
    readonly property bool windowShowing: Window.window
                                           ? (Window.window.visible && Window.window.visibility !== Window.Minimized)
                                           : true
    color: Theme.panel
    radius: Theme.shapeExtraLarge
    border.color: Theme.pondBorder
    border.width: 1
    clip: true

    readonly property int sideMargin: width >= 640 ? 48 : 20

    Flickable {
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, mainCol.implicitHeight + 48)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: contentHeight > height

        ColumnLayout {
            id: mainCol
            width: Math.max(0, Math.min(flick.width - 2 * root.sideMargin, 420))
            x: root.sideMargin
            y: Math.max(24, Math.floor((flick.height - implicitHeight) / 2))
            spacing: 12

            Text {
                Layout.fillWidth: true
                text: I18n.t("Tin nhắn", "Messages")
                color: Theme.surfaceText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.typeHeadlineLarge
                font.weight: Font.Medium
                wrapMode: Text.WordWrap
            }

            Text {
                Layout.fillWidth: true
                text: I18n.t("Chọn một cuộc trò chuyện để bắt đầu, hoặc tìm ai đó trong danh bạ.",
                             "Pick a conversation to start, or find someone in your contacts.")
                color: Theme.surfaceVariantText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.typeBodyLarge
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: Theme.spacingSmall

                ZButton {
                    text: I18n.t("Danh bạ", "Contacts")
                    iconName: "contacts"
                    variant: "tonal"
                    onClicked: {
                        ZaloClient.setCurrentNavigationTab("contacts");
                        ZaloClient.contactModel.setCategoryFilter("friends");
                    }
                }

                ZButton {
                    text: I18n.t("Kết bạn", "Add friend")
                    iconName: "user_add"
                    variant: "secondary"
                    onClicked: ZaloClient.openAddFriend()
                }
            }

            // Phone -> PC history sync entry (always reachable, not just on first run).
            Rectangle {
                id: syncCard
                Layout.fillWidth: true
                Layout.topMargin: 12
                implicitHeight: syncRow.implicitHeight + 28
                radius: Theme.shapeMedium
                color: Theme.surfaceLow
                border.color: Theme.outlineVariant
                border.width: 1
                visible: ZaloClient.mobileSyncState !== 4

                RowLayout {
                    id: syncRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 12

                    Rectangle {
                        id: syncIconBox
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        radius: Theme.shapeControl
                        color: Theme.surfaceHigh

                        ZIcon {
                            anchors.centerIn: parent
                            name: "refresh"
                            size: 18
                            color: Theme.surfaceText
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: I18n.t("Đồng bộ tin nhắn từ điện thoại", "Sync messages from your phone")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeTitleSmall
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: I18n.t("Lấy lịch sử trò chuyện cũ từ Zalo trên điện thoại.",
                                         "Bring your older chat history over from Zalo on your phone.")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.typeBodySmall
                            color: Theme.surfaceVariantText
                            wrapMode: Text.WordWrap
                        }
                    }

                    ZButton {
                        id: syncAction
                        Layout.alignment: Qt.AlignVCenter
                        text: I18n.t("Đồng bộ", "Sync")
                        variant: "tonal"
                        small: true
                        onClicked: ZaloClient.openSettings("sync")
                    }
                }
            }
        }
    }
}
