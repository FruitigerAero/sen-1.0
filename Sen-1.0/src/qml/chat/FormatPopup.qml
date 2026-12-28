import QtQuick
import QtQuick.Controls.Basic
import Sen

Popup {
    margins: 8
    padding: 8
    modal: false
    focus: false
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle {
        color: Theme.surface
        border.color: Theme.outlineVariant
        border.width: 1
        radius: Theme.shapeMedium
    }
}

