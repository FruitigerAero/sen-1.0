import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

// Placeholder for loads that take a while: nothing shows for the first
// delayMs (fast loads never flash), then either a spinner (skeletonRows == 0)
// or static skeleton rows. No pulsing/shimmer animation.
Item {
    id: root
    property bool loading: false
    property int delayMs: 300
    property int skeletonRows: 0
    property bool slow: false
    onLoadingChanged: {
        if (loading) slowTimer.restart();
        else { slow = false; slowTimer.stop(); }
    }
    Component.onCompleted: if (loading) slowTimer.start()

    visible: slow
    implicitWidth: skeletonRows > 0 ? skeletonColumn.implicitWidth : 36
    implicitHeight: slow ? (skeletonRows > 0 ? skeletonColumn.implicitHeight : 36) : 0

    Timer {
        id: slowTimer
        interval: root.delayMs
        repeat: false
        onTriggered: root.slow = true
    }

    BusyIndicator {
        anchors.centerIn: parent
        visible: root.slow && root.skeletonRows === 0
        running: visible && (Window.window ? (Window.window.visible && Window.window.visibility !== Window.Minimized) : true)
    }

    ColumnLayout {
        id: skeletonColumn
        visible: root.slow && root.skeletonRows > 0
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        width: parent.width
        spacing: 12

        Repeater {
            model: root.skeletonRows
            delegate: RowLayout {
                required property int index
                Layout.fillWidth: true
                spacing: 12
                Rectangle {
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 36
                    radius: 18
                    color: Theme.surfaceHigh
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Rectangle {
                        Layout.preferredWidth: [120, 180, 90][index % 3]
                        Layout.preferredHeight: 10
                        radius: 5
                        color: Theme.surfaceHigh
                    }
                    Rectangle {
                        Layout.preferredWidth: [210, 150, 240][index % 3]
                        Layout.preferredHeight: 10
                        radius: 5
                        color: Theme.surfaceHigh
                    }
                }
            }
        }
    }
}
