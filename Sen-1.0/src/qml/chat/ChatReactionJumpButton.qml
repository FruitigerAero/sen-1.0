import QtQuick
import QtQuick.Controls.Basic
import Sen

Rectangle {
    id: root
    property int count: 0
    property string emoji: ""
    property bool shown: false
    property string tipText: I18n.t("Tới tin nhắn có cảm xúc chưa xem", "Go to unseen reactions")
    signal clicked()

    width: content.implicitWidth + 20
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

    Row {
        id: content
        anchors.centerIn: parent
        spacing: 8
        ZIcon { anchors.verticalCenter: parent.verticalCenter; name: "arrow_up"; size: 16; color: Theme.zaloBlue }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: 18
            color: Theme.outlineVariant
        }
        Item {
            id: glyphBox
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            readonly property bool isMentionGlyph: root.emoji === "@"
            Text {
                anchors.centerIn: parent
                text: root.emoji.length > 0 ? root.emoji : "❤️"
                textFormat: Text.PlainText
                font.family: glyphBox.isMentionGlyph
                             ? Theme.fontFamily
                             : (ThemeManager.emojiFontFamily !== "" ? ThemeManager.emojiFontFamily : Theme.fontFamily)
                font.pixelSize: glyphBox.isMentionGlyph ? 14 : 36
                font.weight: glyphBox.isMentionGlyph ? Font.Bold : Font.Normal
                color: glyphBox.isMentionGlyph ? Theme.zaloBlue : Theme.surfaceText
                renderType: glyphBox.isMentionGlyph ? Text.NativeRendering : Text.QtRendering
                scale: glyphBox.isMentionGlyph ? 1.0 : (glyphBox.width / 36)
                smooth: true
                antialiasing: true
            }
        }
    }

    Rectangle {
        visible: root.count > 1
        anchors.right: parent.right
        anchors.rightMargin: -4
        anchors.bottom: parent.top
        anchors.bottomMargin: -10
        height: 18
        width: Math.max(18, countText.implicitWidth + 10)
        radius: 9
        color: Theme.badgeRed
        Text {
            id: countText
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: root.count > 99 ? "99+" : String(root.count)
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
        ToolTip.text: root.tipText
        onClicked: root.clicked()
    }
}
