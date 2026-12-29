import QtQuick
import QtQuick.Controls.Basic
import Sen

// Popup with the shared, origin-aware enter/exit motion. Set originPoint
// (parent coordinates) or originItem for an exact anchor; otherwise the
// nearest corner is used.
Popup {
    id: root
    property Item originItem: null
    property point originPoint: Qt.point(NaN, NaN)

    function toggle(): void {
        if (opened) close();
        else open();
    }

    function syncOrigin(): void {
        var ox = NaN;
        var oy = NaN;
        if (originItem) {
            const p = originItem.mapToItem(root.parent, originItem.width / 2, originItem.height / 2);
            ox = p.x;
            oy = p.y;
        } else if (!isNaN(originPoint.x)) {
            ox = originPoint.x;
            oy = originPoint.y;
        }
        if (isNaN(ox)) {
            if (!root.parent) {
                root.transformOrigin = Popup.Center;
                return;
            }
            const pw = root.parent.width;
            const ph = root.parent.height;
            const left = root.x + root.width / 2 < pw / 2;
            const top = root.y + root.height / 2 < ph / 2;
            if (left && top) root.transformOrigin = Popup.TopLeft;
            else if (!left && top) root.transformOrigin = Popup.TopRight;
            else if (left && !top) root.transformOrigin = Popup.BottomLeft;
            else root.transformOrigin = Popup.BottomRight;
            return;
        }
        const dx = ox - root.x;
        const dy = oy - root.y;
        const left = dx < root.width / 2;
        const top = dy < root.height / 2;
        if (left && top) root.transformOrigin = Popup.TopLeft;
        else if (!left && top) root.transformOrigin = Popup.TopRight;
        else if (left && !top) root.transformOrigin = Popup.BottomLeft;
        else root.transformOrigin = Popup.BottomRight;
    }

    Connections {
        target: UiWindow
        function onDismissMenusRequested(): void {
            if (!root.modal && root.visible) root.close();
        }
    }

    onAboutToShow: syncOrigin()

    enter: Transition {
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1
                duration: Theme.reduceMotion ? 90 : Theme.motionFast
                easing.type: Theme.easingStandard
            }
            NumberAnimation {
                property: "scale"; from: Theme.reduceMotion ? 1 : 0.96; to: 1
                duration: Theme.reduceMotion ? 0 : Theme.motionStandard
                easing.type: Theme.easingSpring
                easing.overshoot: Theme.springOvershoot
            }
        }
    }
    exit: Transition {
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"; from: 1; to: 0
                duration: Theme.reduceMotion ? 60 : Theme.motionFast
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                property: "scale"; from: 1; to: Theme.reduceMotion ? 1 : 0.97
                duration: Theme.reduceMotion ? 0 : Theme.motionFast
                easing.type: Easing.InCubic
            }
        }
    }
}
