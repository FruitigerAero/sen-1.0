import QtQuick
import Sen

// Small lotus bloom for loading/sending. Petals open with a soft spring and
// breathe while loading; reduced motion keeps the bloom still.
Item {
    id: root
    property bool running: true
    implicitWidth: 24
    implicitHeight: 24
    readonly property bool animating: running && visible && !Theme.reduceMotion
                                       && (Window.window ? (Window.window.visible
                                           && Window.window.visibility !== Window.Minimized
                                           && Window.window.active) : true)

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
            NumberAnimation {
                target: bloom; property: "scale"; from: 0.86; to: 1.04
                duration: Theme.motionSlow; easing.type: Theme.easingSpring
                easing.overshoot: Theme.springOvershoot
            }
            NumberAnimation {
                target: bloom; property: "opacity"; from: 0.55; to: 1.0
                duration: Theme.motionFast; easing.type: Theme.easingStandard
            }
            NumberAnimation {
                target: bloom; property: "rotation"; from: -4; to: 2
                duration: Theme.motionSlow; easing.type: Theme.easingStandard
            }
        }
        ParallelAnimation {
            NumberAnimation {
                target: bloom; property: "scale"; from: 1.04; to: 1.0
                duration: Theme.motionStandard; easing.type: Easing.InOutSine
            }
            NumberAnimation {
                target: bloom; property: "opacity"; from: 1.0; to: 0.88
                duration: Theme.motionStandard; easing.type: Easing.InOutSine
            }
            NumberAnimation {
                target: bloom; property: "rotation"; from: 2; to: 0
                duration: Theme.motionStandard; easing.type: Easing.InOutSine
            }
        }
        PauseAnimation { duration: 260 }
        ParallelAnimation {
            NumberAnimation {
                target: bloom; property: "scale"; from: 1.0; to: 0.86
                duration: Theme.motionFast; easing.type: Theme.easingStandard
            }
            NumberAnimation {
                target: bloom; property: "opacity"; from: 0.88; to: 0.55
                duration: Theme.motionFast; easing.type: Theme.easingStandard
            }
            NumberAnimation {
                target: bloom; property: "rotation"; from: 0; to: -4
                duration: Theme.motionFast; easing.type: Theme.easingStandard
            }
        }
        PauseAnimation { duration: 160 }
    }
}
