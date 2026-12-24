import QtQuick
import Sen

// Small lotus bloom for loading/sending: three petals open and settle in
// 500ms per bloom (under the 600ms budget), looping while running.
// With reduced motion it stays a still bloom and never animates.
Item {
    id: root
    property bool running: true
    implicitWidth: 24
    implicitHeight: 24
    readonly property bool animating: running && visible && !Theme.reduceMotion

    onAnimatingChanged: {
        if (!animating) {
            bloom.scale = 1;
            bloom.opacity = 1;
            bloom.rotation = 0;
        }
    }

    Item {
        id: bloom
        anchors.fill: parent

        Rectangle {
            width: root.width * 0.34
            height: root.height * 0.64
            radius: width / 2
            color: Theme.bloom
            opacity: 0.95
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -root.height * 0.08
            transformOrigin: Item.Bottom
            rotation: -38
        }
        Rectangle {
            width: root.width * 0.34
            height: root.height * 0.64
            radius: width / 2
            color: Theme.bloom
            opacity: 0.95
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -root.height * 0.08
            transformOrigin: Item.Bottom
            rotation: 38
        }
        Rectangle {
            width: root.width * 0.36
            height: root.height * 0.72
            radius: width / 2
            color: Theme.bloom
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -root.height * 0.1
            transformOrigin: Item.Bottom
        }
        Rectangle {
            width: root.width * 0.82
            height: root.height * 0.2
            radius: height / 2
            color: Theme.pond
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: root.height * 0.08
        }
    }

    SequentialAnimation {
        running: root.animating
        loops: Animation.Infinite
        ParallelAnimation {
            NumberAnimation { target: bloom; property: "scale"; from: 0.82; to: 1.06; duration: 250; easing.type: Easing.OutCubic }
            NumberAnimation { target: bloom; property: "opacity"; from: 0.6; to: 1.0; duration: 250; easing.type: Easing.OutCubic }
            NumberAnimation { target: bloom; property: "rotation"; from: -4; to: 3; duration: 250; easing.type: Easing.OutCubic }
        }
        ParallelAnimation {
            NumberAnimation { target: bloom; property: "scale"; from: 1.06; to: 0.82; duration: 250; easing.type: Easing.OutCubic }
            NumberAnimation { target: bloom; property: "opacity"; from: 1.0; to: 0.6; duration: 250; easing.type: Easing.OutCubic }
            NumberAnimation { target: bloom; property: "rotation"; from: 3; to: -4; duration: 250; easing.type: Easing.OutCubic }
        }
    }
}
