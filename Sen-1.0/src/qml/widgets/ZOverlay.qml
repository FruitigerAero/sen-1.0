import QtQuick
import Sen

// Keeps an overlay alive through its exit transition while releasing input
// immediately on close. The loaded item opts in with `presented`,
// `interactive` and `overlayOrigin` properties.
Item {
    id: root
    property bool open: false
    property Component sourceComponent: null
    property bool scrimVisible: true
    property color scrimColor: "#000000"
    property real scrimOpacity: 0.5
    property point origin: Qt.point(width / 2, height / 2)
    property string itemObjectName: ""
    property real itemWidth: -1
    property bool alignRight: false
    property alias loader: loader
    property bool presented: false
    signal dismissed()

    onOpenChanged: {
        if (open) {
            closeTimer.stop();
            if (!loader.active) {
                presented = false;
                loader.active = true;
            } else {
                Qt.callLater(reveal);
            }
        } else {
            presented = false;
            if (loader.active) {
                if (Theme.reduceMotion) loader.active = false;
                else closeTimer.restart();
            }
        }
    }

    function reveal(): void {
        if (!open || !loader.item) return;
        presented = true;
    }

    Timer {
        id: closeTimer
        interval: Theme.motionFast + 20
        repeat: false
        onTriggered: if (!root.open) root.loader.active = false
    }

    Rectangle {
        anchors.fill: parent
        color: root.scrimColor
        opacity: root.scrimVisible && root.presented ? root.scrimOpacity : 0
        visible: opacity > 0
        Behavior on opacity {
            enabled: !Theme.reduceMotion
            NumberAnimation { duration: Theme.motionFast; easing.type: Theme.easingStandard }
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            enabled: root.open && root.presented && root.scrimVisible
            onClicked: (mouse) => { if (mouse.button === Qt.LeftButton) root.dismissed(); }
        }
    }

    Loader {
        id: loader
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: root.alignRight ? undefined : parent.left
        anchors.right: root.alignRight ? parent.right : undefined
        width: root.itemWidth > 0 ? root.itemWidth : root.width
        active: false
        sourceComponent: root.sourceComponent
        onLoaded: {
            if (!item) return;
            if (root.itemObjectName.length > 0) item.objectName = root.itemObjectName;
            item.presented = Qt.binding(function() { return root.presented; });
            item.interactive = Qt.binding(function() { return root.open && root.presented; });
            item.overlayOrigin = Qt.binding(function() { return root.origin; });
            if (root.open) Qt.callLater(root.reveal);
        }
    }
}
