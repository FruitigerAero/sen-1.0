import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Templates as T
import Sen

ZPopup {
    id: root
    objectName: "appLinkPopup"
    parent: T.Overlay.overlay
    anchors.centerIn: parent
    margins: 8
    width: Math.min(360, parent ? parent.width - 32 : 360)
    height: Math.min(appLinkCol.implicitHeight + 40, parent ? parent.height - 24 : 485)
    modal: true
    padding: 20
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property string url: ""
    property string title: ""
    property string thumb: ""
    property int qrSize: 0
    property list<bool> qrBits: []

    function show(link: string, caption: string, image: string): void {
        root.url = link;
        root.title = caption;
        root.thumb = image;
        const qr = ZaloClient.qrModules(link);
        root.qrSize = qr.size;
        root.qrBits = qr.modules;
        root.open();
        qrCanvas.requestPaint();
    }

    background: Rectangle {
        color: Theme.surface
        radius: Theme.shapeLarge
        border.color: Theme.outlineVariant
    }

    contentItem: Flickable {
        clip: true
        contentWidth: width
        contentHeight: appLinkCol.implicitHeight
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: appLinkCol
            width: parent.width
            spacing: 12

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: I18n.t("Nội dung chỉ mở được trong ứng dụng Zalo", "This content opens only in the Zalo app")
            wrapMode: Text.Wrap
            font.family: Theme.fontFamily
            font.pixelSize: 14
            font.weight: Font.Medium
            color: Theme.surfaceText
        }

        RowLayout {
            visible: root.title.length > 0 || root.thumb.length > 0
            Layout.fillWidth: true
            spacing: 8

            Image {
                visible: root.thumb.length > 0
                Layout.preferredWidth: 64
                Layout.preferredHeight: 64
                source: root.thumb
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                smooth: true
                mipmap: true
                sourceSize.width: 128
                sourceSize.height: 128
            }

            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: root.title
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: 13
                color: Theme.surfaceText
            }
        }

        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 200
            Layout.preferredHeight: 200
            radius: Theme.shapeMedium
            color: "#FFFFFF"

            Canvas {
                id: qrCanvas
                anchors.fill: parent
                anchors.margins: 8
                onPaint: {
                    const ctx = getContext("2d");
                    ctx.reset();
                    ctx.fillStyle = "#FFFFFF";
                    ctx.fillRect(0, 0, width, height);
                    const size = root.qrSize;
                    if (size <= 0 || root.qrBits.length < size * size) return;
                    const cell = Math.floor(Math.min(width, height) / size);
                    const offset = Math.floor((Math.min(width, height) - cell * size) / 2);
                    ctx.fillStyle = "#000000";
                    for (let y = 0; y < size; ++y)
                        for (let x = 0; x < size; ++x)
                            if (root.qrBits[y * size + x]) ctx.fillRect(offset + x * cell, offset + y * cell, cell, cell);
                }
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: I18n.t("Quét bằng Zalo trên điện thoại để xem", "Scan with Zalo on your phone to view")
            wrapMode: Text.Wrap
            font.family: Theme.fontFamily
            font.pixelSize: 13
            color: Theme.surfaceVariantText
        }

        TextEdit {
            Layout.fillWidth: true
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.PlainText
            text: root.url
            wrapMode: TextEdit.WrapAnywhere
            font.family: Theme.fontFamily
            font.pixelSize: 11
            color: Theme.surfaceVariantText
            selectionColor: Theme.zaloBlueLight
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item { Layout.fillWidth: true }

            ZButton {
                variant: "secondary"
                text: I18n.t("Mở trong trình duyệt", "Open in browser")
                onClicked: { ZaloClient.openExternalUrl(root.url); root.close(); }
            }

            ZButton {
                text: I18n.t("Đóng", "Close")
                onClicked: root.close()
            }
        }
        }
    }
}
