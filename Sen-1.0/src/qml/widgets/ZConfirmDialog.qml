import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Templates as T
import QtQuick.Layouts
import Sen

ZPopup {
    id: root
    property string title: ""
    property string message: ""
    property string okText: I18n.t("Đồng ý", "OK")
    property string cancelText: I18n.t("Huỷ", "Cancel")
    property bool danger: false
    property bool okEnabled: true
    property real maxWidth: 360
    default property alias content: body.data
    signal accepted()
    signal rejected()

    function accept(): void {
        root.close();
        root.accepted();
    }
    function reject(): void {
        root.close();
        root.rejected();
    }

    parent: T.Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    width: (T.Overlay.overlay && T.Overlay.overlay.width > 24)
           ? Math.min(T.Overlay.overlay.width - 24, Math.max(240, root.maxWidth))
           : root.maxWidth
    padding: 20
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    background: Rectangle {
        radius: Theme.shapeLarge
        color: Theme.surface
        border.color: Theme.outlineVariant
        border.width: 1
    }

    contentItem: ColumnLayout {
        spacing: 16
        focus: true
        Keys.onReturnPressed: function(event) {
            if (!root.okEnabled || (root.danger && (event.modifiers & Qt.ControlModifier) === 0)) return;
            event.accepted = true;
            root.accept();
        }
        Keys.onEnterPressed: function(event) {
            if (!root.okEnabled || (root.danger && (event.modifiers & Qt.ControlModifier) === 0)) return;
            event.accepted = true;
            root.accept();
        }

        Text {
            Layout.fillWidth: true
            visible: root.title.length > 0
            textFormat: Text.PlainText
            text: root.title
            wrapMode: Text.Wrap
            color: Theme.surfaceText
            font.family: Theme.fontFamily
            font.pixelSize: 16
            font.weight: Font.Medium
        }

        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                visible: root.message.length > 0
                textFormat: Text.PlainText
                text: root.message
                wrapMode: Text.Wrap
                color: Theme.surfaceText
                font.family: Theme.fontFamily
                font.pixelSize: 13
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            Item { Layout.fillWidth: true }
            ZButton {
                variant: "secondary"
                text: root.cancelText
                onClicked: root.reject()
            }
            ZButton {
                variant: root.danger ? "danger" : "primary"
                text: root.okText
                enabled: root.okEnabled
                onClicked: root.accept()
            }
        }
    }
}
