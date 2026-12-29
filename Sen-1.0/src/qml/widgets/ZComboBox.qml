pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

ComboBox {
    id: control
    Item {
        visible: false
        Repeater {
            id: labelRepeater
            model: control.model
            Text {
                required property var modelData
                font: control.font
                text: control.labelOf(modelData)
            }
        }
    }
    readonly property real longestLabelWidth: {
        let widest = 0;
        for (let i = 0; i < labelRepeater.count; ++i)
            widest = Math.max(widest, labelRepeater.itemAt(i).implicitWidth);
        return widest;
    }
    implicitHeight: 34
    property real chromeMinimumWidth: Theme.dp(160)
    implicitWidth: Math.max(chromeMinimumWidth, Math.ceil(longestLabelWidth) + Theme.dp(10 + 26 + 8))
    Layout.minimumWidth: implicitWidth
    font.family: Theme.fontFamily
    font.pixelSize: Theme.fontBody

    function labelOf(item: var): string {
        return control.textRole.length > 0 && typeof item === "object" && item !== null
               ? String(item[control.textRole])
               : String(item);
    }

    background: Rectangle {
        radius: Theme.shapeSmall
        color: Theme.surfaceHigh
        border.color: control.activeFocus || control.popup.visible ? Theme.zaloBlue : Theme.outlineVariant
        border.width: 1
    }
    contentItem: Text {
        textFormat: Text.PlainText
        leftPadding: 12
        rightPadding: 28
        text: control.displayText
        font: control.font
        color: Theme.surfaceText
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: ZIcon {
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        name: "chevron_down"
        size: 14
        color: Theme.surfaceVariantText
    }
    popup: ZPopup {
        y: control.height + 4
        width: control.width
        padding: 4
        contentItem: ListView {
            clip: true
            implicitHeight: Math.min(240, contentHeight)
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator { }
        }
        background: Rectangle {
            radius: Theme.shapeSmall
            color: Theme.surface
            border.color: Theme.outlineVariant
            border.width: 1
        }
    }
    delegate: ItemDelegate {
        id: row
        required property var modelData
        required property int index
        width: control.width - 8
        height: 32
        highlighted: control.highlightedIndex === row.index
        contentItem: Text {
            textFormat: Text.PlainText
            text: control.labelOf(row.modelData)
            color: control.currentIndex === row.index ? Theme.zaloBlueTonalText : Theme.surfaceText
            font: control.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 4
            color: row.highlighted ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                 : (control.currentIndex === row.index ? ThemeManager.selectedColor : ThemeManager.hoverClearColor)
        }
    }
}
