pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import Sen

// Material 3 Expressive empty state for "no conversation selected".
// Deliberately promo-free: no carousels, no zBusiness upsells.
Rectangle {
    id: root
    readonly property bool windowShowing: Window.window
                                           ? (Window.window.visible && Window.window.visibility !== Window.Minimized)
                                           : true
    color: Theme.surface

    readonly property int sideMargin: width >= 560 ? 64 : 20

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
            width: Math.max(0, Math.min(flick.width - 2 * root.sideMargin, 560))
            x: Math.floor((flick.width - width) / 2)
            y: Math.max(24, Math.floor((flick.contentHeight - implicitHeight) / 2))
            spacing: Theme.spacingExtraLarge

            // Expressive tonal illustration built from M3 shapes.
            Item {
                visible: Theme.materialShapes
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 220
                Layout.preferredHeight: 180

                Rectangle {
                    width: 160; height: 160; radius: Theme.shapeFull
                    anchors.centerIn: parent
                    color: Theme.primaryContainer
                    opacity: 0.55
                    scale: 1.0
                }
                Rectangle {
                    width: 116; height: 116; radius: Theme.shapeFull
                    anchors.centerIn: parent
                    color: Theme.secondaryContainer
                }
                Rectangle {
                    width: 72; height: 72; radius: Theme.shapeExtraLarge
                    anchors.centerIn: parent
                    color: Theme.primary
                    rotation: 12
                }
                ZIcon {
                    anchors.centerIn: parent
                    name: "chat"
                    size: 34
                    color: Theme.primaryText
                    decorative: true
                }
                Rectangle {
                    width: 44; height: 44; radius: Theme.shapeFull
                    x: parent.width - 64; y: 8
                    color: Theme.tertiaryContainer
                }
                Rectangle {
                    width: 24; height: 24; radius: Theme.shapeFull
                    x: 12; y: parent.height - 48
                    color: Theme.tertiary
                    opacity: 0.85
                }
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: I18n.t("Chào mừng đến với Sen", "Welcome to Sen")
                color: Theme.surfaceText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.typeHeadlineLarge
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }

            Text {
                Layout.fillWidth: true
                Layout.maximumWidth: 440
                Layout.alignment: Qt.AlignHCenter
                horizontalAlignment: Text.AlignHCenter
                text: I18n.t("Chọn một cuộc trò chuyện để bắt đầu, hoặc tìm ai đó trong danh bạ.",
                             "Pick a conversation to start, or find someone in your contacts.")
                color: Theme.surfaceVariantText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.typeBodyLarge
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: Theme.spacingMedium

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
                Layout.maximumWidth: 460
                Layout.preferredHeight: 88
                radius: Theme.shapeExtraLarge
                color: Theme.surfaceLow
                border.color: Theme.outlineVariant
                border.width: 1
                visible: ZaloClient.mobileSyncState !== 4

                Rectangle {
                    id: syncIconBox
                    width: 44
                    height: 44
                    radius: Theme.shapeFull
                    color: Theme.primaryContainer
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter

                    ZIcon {
                        anchors.centerIn: parent
                        name: "refresh"
                        size: 22
                        color: Theme.primaryContainerText
                    }
                }

                ZButton {
                    id: syncAction
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: I18n.t("Đồng bộ", "Sync")
                    variant: "tonal"
                    small: true
                    onClicked: ZaloClient.openSettings("sync")
                }

                Column {
                    anchors.left: syncIconBox.right
                    anchors.leftMargin: 14
                    anchors.right: syncAction.left
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        width: parent.width
                        text: I18n.t("Đồng bộ tin nhắn từ điện thoại", "Sync messages from your phone")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeTitleSmall
                        font.weight: Font.DemiBold
                        color: Theme.surfaceText
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: I18n.t("Lấy lịch sử trò chuyện cũ từ Zalo trên điện thoại.",
                                     "Bring your older chat history over from Zalo on your phone.")
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.typeBodySmall
                        color: Theme.surfaceVariantText
                        wrapMode: Text.WordWrap
                    }
                }
            }

            Item { Layout.preferredHeight: 4 }
        }
    }
}
