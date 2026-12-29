import QtQuick
import QtQuick.Layouts
import Sen

Rectangle {
    id: row
    property string icon: ""
    property string label: ""
    property bool danger: false
    property bool hasSubmenu: false
    property string shortcut: ""
    signal triggered()

    Layout.fillWidth: true
    Layout.preferredHeight: 34
    implicitWidth: 200
    radius: Theme.shapeSmall
    color: rowMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
    Behavior on color { ColorAnimation { duration: Theme.motionFast } }
    scale: rowMouse.pressed && !Theme.reduceMotion ? 0.98 : 1.0
    Behavior on scale {
        enabled: !Theme.reduceMotion
        NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard }
    }

    Accessible.role: Accessible.MenuItem
    Accessible.name: row.label
    Accessible.onPressAction: row.triggered()

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 8

        ZIcon {
            visible: row.icon.length > 0
            name: row.icon
            size: 16
            color: row.danger ? Theme.badgeRed : Theme.surfaceVariantText
        }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: row.label
            elide: Text.ElideRight
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            color: row.danger ? Theme.badgeRed : Theme.surfaceText
        }
        Text {
            visible: row.shortcut.length > 0
            textFormat: Text.PlainText
            text: row.shortcut
            font.family: Theme.fontFamily
            font.pixelSize: 11
            color: ThemeManager.secondaryTextColor
        }
        ZIcon {
            visible: row.hasSubmenu
            name: "chevron_right_small"
            size: 16
            color: Theme.surfaceVariantText
        }
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.triggered()
    }
}
