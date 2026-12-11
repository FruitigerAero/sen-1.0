import QtQuick
import QtQuick.Controls.Basic
import Sen

TextField {
    id: control
    implicitHeight: 36
    leftPadding: 10
    rightPadding: 10
    color: Theme.surfaceText
    placeholderTextColor: ThemeManager.placeholderColor
    selectionColor: Theme.zaloBlue
    selectedTextColor: "#FFFFFF"
    font.family: Theme.fontFamily
    font.pixelSize: 13
    background: Rectangle {
        radius: Theme.shapeSmall
        color: Theme.surfaceHigh
        border.color: control.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
        border.width: 1
    }
}
