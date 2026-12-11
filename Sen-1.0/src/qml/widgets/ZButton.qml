import QtQuick
import QtQuick.Controls.Basic
import Sen

// Material 3 Expressive button.
//
// Variants: primary (filled), tonal (filled tonal), secondary (outlined),
// text, danger (error filled). All variants are pill-shaped per the M3
// expressive shape scale, with state layers instead of flat hover colours.
Button {
    id: control
    property string variant: "primary"
    property string iconName: ""
    property bool small: false
    readonly property bool filled: variant === "primary" || variant === "danger" || variant === "tonal"

    implicitHeight: small ? 32 : 40
    implicitWidth: Math.max(small ? 64 : 80,
                            label.implicitWidth + (iconName.length > 0 ? 24 : 0)
                            + (small ? 28 : 40))
    hoverEnabled: true
    font.family: Theme.fontFamily
    font.pixelSize: small ? Theme.typeLabelMedium : Theme.typeLabelLarge
    font.weight: Font.DemiBold
    opacity: enabled ? 1.0 : 0.38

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
        radius: Theme.shapeFull
        color: {
            if (control.variant === "secondary" || control.variant === "text") {
                if (control.pressed) return Theme.stateLayer(control._foreground, Theme.statePressed)
                if (control.hovered) return Theme.stateLayer(control._foreground, Theme.stateHover)
                return "transparent"
            }
            if (control.pressed) return Qt.darker(control._container, 1.08)
            if (control.hovered) return Qt.lighter(control._container, control._darkenHover ? 1.0 : 1.06)
            return control._container
        }
        border.width: control.variant === "secondary" ? 1 : 0
        border.color: Theme.outline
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

    readonly property bool _darkenHover: true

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
                text: control.text
                font: control.font
                color: control._foreground
            }
        }
    }
}
