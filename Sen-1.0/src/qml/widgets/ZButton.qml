import QtQuick
import QtQuick.Controls.Basic
import Sen

// Quiet paper-and-ink button.
//
// Variants: primary (filled), tonal (neutral fill), secondary (outlined),
// text, danger (error filled). Rounded controls with state layers.
Button {
    id: control
    property string variant: "primary"
    property string iconName: ""
    property bool small: false
    property bool active: false
    readonly property bool filled: variant === "primary" || variant === "danger" || variant === "tonal"

    implicitHeight: small ? 32 : 40
    implicitWidth: Math.max(small ? 64 : 80,
                            label.implicitWidth + (iconName.length > 0 ? 24 : 0)
                            + (small ? 28 : 40))
    hoverEnabled: true
    HoverHandler { cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor }
    font.family: Theme.fontFamily
    font.pixelSize: small ? Theme.typeLabelMedium : Theme.typeLabelLarge
    font.weight: Font.Medium
    opacity: enabled ? 1.0 : 0.38
    scale: pressed && !Theme.reduceMotion ? 0.97 : 1.0
    Behavior on scale {
        enabled: !Theme.reduceMotion
        NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard }
    }

    readonly property color _container: {
        switch (variant) {
        case "danger": return Theme.error
        case "tonal": return Theme.secondaryContainer
        case "secondary": return "transparent"
        case "text": return "transparent"
        }
        return Theme.primary
    }
    readonly property color _foreground: {
        switch (variant) {
        case "danger": return Theme.errorText
        case "tonal": return Theme.secondaryContainerText
        case "secondary": return Theme.primary
        case "text": return Theme.primary
        }
        return Theme.primaryText
    }

    background: Rectangle {
        radius: Theme.shapeControl
        color: {
            if (control.variant === "secondary" || control.variant === "text") {
                if (control.pressed) return Theme.stateLayer(control._foreground, Theme.statePressed)
                if (control.hovered) return Theme.stateLayer(control._foreground, Theme.stateHover)
                return "transparent"
            }
            return control._container
        }
        border.width: (control.active && control.variant === "tonal") || control.variant === "secondary" ? 1 : 0
        border.color: control.active && control.variant === "tonal" ? Theme.zaloBlue : Theme.outline
        Behavior on color { ColorAnimation { duration: Theme.motionShort3 } }

        // Tonal overlay for hover on filled buttons.
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            visible: control.hovered && (control.variant === "primary" || control.variant === "danger" || control.variant === "tonal")
            color: Theme.stateLayer(control._foreground, control.pressed ? Theme.statePressed : Theme.stateHover)
            Behavior on color { ColorAnimation { duration: Theme.motionShort2 } }
        }
    }


    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8
            ZIcon {
                visible: control.iconName.length > 0
                anchors.verticalCenter: parent.verticalCenter
                name: control.iconName
                size: control.small ? 16 : 18
                color: control._foreground
            }
            Text {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: control.text
                font: control.font
                color: control._foreground
            }
        }
    }
}
