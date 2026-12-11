import QtQuick
import Sen

Item {
    id: root
    property bool checked: false
    signal toggled(bool checked)

    implicitWidth: 40
    implicitHeight: 24
    opacity: enabled ? 1.0 : 0.9
    activeFocusOnTab: enabled
    Keys.onSpacePressed: function(event) {
        if (!root.enabled) return;
        root.toggled(!root.checked);
        event.accepted = true;
    }
    Keys.onReturnPressed: function(event) {
        if (!root.enabled) return;
        root.toggled(!root.checked);
        event.accepted = true;
    }

    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        width: 40
        height: 20
        radius: Theme.shapeMedium
        border.width: root.activeFocus ? 2 : 0
        border.color: Theme.zaloBlue
        color: root.enabled ? (root.checked ? Theme.accent : Theme.inactiveSubtle)
                            : (root.checked ? Theme.activeDisabled : Theme.inactiveDisabled)
        Behavior on color { ColorAnimation { duration: 120 } }

        Rectangle {
            width: 16
            height: 16
            radius: Theme.shapeMedium
            y: 2
            x: root.checked ? track.width - width - 2 : 2
            color: "#FFFFFF"
            border.width: 1
            border.color: Qt.rgba(0, 0, 0, 0.08)
            Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.enabled
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ForbiddenCursor
        onClicked: root.toggled(!root.checked)
    }
    Accessible.role: Accessible.CheckBox
    Accessible.checked: checked
}
