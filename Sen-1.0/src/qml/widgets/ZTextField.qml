import QtQuick
import QtQuick.Controls.Basic
import Sen

TextField {
    id: control
    property color placeholderColor: ThemeManager.placeholderColor

    implicitHeight: 36
    leftPadding: 12
    rightPadding: 12
    color: Theme.surfaceText
    placeholderTextColor: "transparent"
    selectionColor: Theme.zaloBlue
    selectedTextColor: ThemeManager.selectionTextColor
    font.family: Theme.fontFamily
    font.pixelSize: Theme.fontBody
    background: Rectangle {
        radius: Theme.shapeSmall
        color: Theme.surfaceHigh
        border.color: control.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
        border.width: 1
    }

    Text {
        anchors.verticalCenter: parent.verticalCenter
        x: control.leftPadding
        width: Math.max(0, control.width - control.leftPadding - control.rightPadding)
        visible: control.length === 0 && control.preeditText.length === 0 && control.placeholderText.length > 0
        text: control.placeholderText
        color: control.placeholderColor
        font: control.font
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }

    ZEditMenu {
        id: editMenu
        target: control
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (point) => editMenu.openAt(point.position)
    }
}
