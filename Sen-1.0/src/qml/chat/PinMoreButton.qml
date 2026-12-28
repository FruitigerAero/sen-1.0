import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

Rectangle {
    id: pinMoreBtn
    property string tip: ""
    signal clicked()
    implicitWidth: 28
    implicitHeight: 28
    Layout.preferredWidth: 28
    Layout.preferredHeight: 28
    radius: Theme.shapeLarge
    color: pinMoreBtnMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
    ZIcon { anchors.centerIn: parent; name: "more_horiz"; size: 18; color: Theme.surfaceVariantText }
    MouseArea {
        id: pinMoreBtnMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        ToolTip.visible: containsMouse && pinMoreBtn.tip.length > 0
        ToolTip.delay: 350
        ToolTip.text: pinMoreBtn.tip
        onClicked: pinMoreBtn.clicked()
    }
}

