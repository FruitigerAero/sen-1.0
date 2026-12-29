import QtQuick
import QtQuick.Controls.Basic
import Sen

Rectangle {
    id: root
    property int newCount: 0
    property bool shown: false
    signal clicked()

    width: 38
    height: 38
    radius: Theme.shapeControl
    color: Theme.surface
    border.color: Theme.outlineVariant
    border.width: 1
    visible: opacity > 0
    opacity: shown ? 1.0 : 0.0
    scale: shown ? (mouse.pressed ? 0.96 : 1.0) : 0.96
    Behavior on opacity { NumberAnimation { duration: 160; easing.type: Theme.easingExpressive } }
    Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionStandard; easing.type: Theme.easingStandard } }

    ZIcon { anchors.centerIn: parent; name: "arrow_down"; size: 16; color: Theme.zaloBlue }

    Rectangle {
        visible: root.newCount > 0
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.top
        anchors.bottomMargin: -8
        height: 18
        width: Math.max(18, countText.implicitWidth + 10)
        radius: 9
        color: Theme.badgeRed
        Text {
            id: countText
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: root.newCount > 99 ? "99+" : String(root.newCount)
            color: "#FFFFFF"
            font.family: Theme.fontFamily
            font.pixelSize: 11
            font.weight: Font.Medium
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        ToolTip.visible: containsMouse
        ToolTip.delay: 400
        ToolTip.text: I18n.t("Tin nhắn mới nhất", "Latest messages")
        onClicked: root.clicked()
    }
}
