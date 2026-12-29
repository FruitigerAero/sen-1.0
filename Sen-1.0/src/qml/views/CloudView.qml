pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen
import "../widgets/MediaSource.js" as MediaSource

Rectangle {
    id: root
    color: Theme.panel
    radius: Theme.shapeExtraLarge
    border.color: Theme.pondBorder
    border.width: 1
    clip: true

    property int activeTab: 0
    readonly property var tabs: [
        I18n.t("Tất cả", "All"),
        I18n.t("Tài liệu", "Documents"),
        I18n.t("Ảnh & Video", "Photos & Videos"),
        I18n.t("Liên kết", "Links")
    ]

    property var cloudItems: []

    function tabKind(idx: int): string {
        if (idx === 1) return "file";
        if (idx === 2) return "media";
        if (idx === 3) return "link";
        return "all";
    }

    function refresh(): void {
        root.cloudItems = ZaloClient.cloudSharedItems(root.tabKind(root.activeTab));
    }

    function formatFileSize(bytes: real): string {
        if (!bytes || bytes <= 0) return "";
        if (bytes < 1024) return bytes + " B";
        if (bytes < 1024 * 1024) return (bytes / 1024).toFixed(1) + " KB";
        if (bytes < 1024 * 1024 * 1024) return (bytes / (1024 * 1024)).toFixed(1) + " MB";
        return (bytes / (1024 * 1024 * 1024)).toFixed(2) + " GB";
    }

    function formatItemTime(ts: real, timeStr: string): string {
        if (timeStr && timeStr.length > 0) return timeStr;
        if (!ts || ts <= 0) return "";
        var d = new Date(ts);
        return Qt.formatDateTime(d, "dd/MM/yyyy HH:mm");
    }

    onActiveTabChanged: refresh()
    Component.onCompleted: refresh()

    Connections {
        target: ZaloClient
        function onNavigationTabChanged(): void {
            if (ZaloClient.currentNavigationTab === "cloud") root.refresh();
        }
        function onCurrentConversationChanged(): void {
            if (ZaloClient.currentNavigationTab === "cloud") root.refresh();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            color: Theme.surface
            border.color: Theme.outlineVariant
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                spacing: 12

                Rectangle {
                    width: 36
                    height: 36
                    radius: Theme.shapeControl
                    color: ThemeManager.accentTonalColor

                    ZIcon {
                        anchors.centerIn: parent
                        name: "cloud"
                        size: 20
                        color: Theme.zaloBlue
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
                        text: I18n.t("My Documents", "My Documents")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                    }
                    Text {
                        Layout.fillWidth: true
                        text: I18n.t("Hiển thị tài liệu, ảnh và liên kết đã tải từ Cloud của tôi",
                                     "Displays documents, photos, and links loaded from My Documents")
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                    }
                }

                Item { Layout.preferredWidth: 1 }

                Rectangle {
                    height: 34
                    width: openCloudChatBtn.implicitWidth + 24
                    radius: Theme.shapeControl
                    color: Theme.zaloBlue

                    RowLayout {
                        id: openCloudChatBtn
                        anchors.centerIn: parent
                        spacing: 8

                        ZIcon {
                            name: "file_transfer"
                            size: 16
                            color: Theme.primaryText
                        }

                        Text {
                            text: I18n.t("Mở cuộc hội thoại Cloud", "Open Cloud Chat")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: Theme.primaryText
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: ZaloClient.openMyCloud()
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            color: Theme.surface
            border.color: Theme.outlineVariant
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                spacing: 8

                Repeater {
                    model: root.tabs

                    Rectangle {
                        id: tabChip
                        required property string modelData
                        required property int index

                        height: 28
                        width: tabChipText.implicitWidth + 18
                        radius: Theme.shapeLarge
                        color: root.activeTab === index
                               ? ThemeManager.accentTonalColor
                               : (tabMouse.containsMouse ? (Theme.stateLayer(Theme.surfaceText, Theme.stateHover)) : ThemeManager.hoverClearColor)

                        Text {
                            id: tabChipText
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: tabChip.modelData
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            font.weight: (root.activeTab === tabChip.index) ? Font.Medium : Font.Normal
                            color: root.activeTab === tabChip.index
                                   ? ThemeManager.accentTonalTextColor
                                   : Theme.surfaceVariantText
                        }

                        MouseArea {
                            id: tabMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.activeTab = tabChip.index
                        }
                    }
                }

                Item { Layout.fillWidth: true }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.margins: 20
            Layout.bottomMargin: 8
            height: 64
            radius: Theme.shapeLarge
            color: Theme.surface
            border.color: Theme.outlineVariant
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 16

                Rectangle {
                    width: 38
                    height: 38
                    radius: 19
                    color: ThemeManager.accentTonalColor

                    ZIcon {
                        anchors.centerIn: parent
                        name: "cloud"
                        size: 20
                        color: Theme.zaloBlue
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            text: I18n.t("Kho lưu trữ My Documents", "My Documents Storage")
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: I18n.t("Hiển thị tệp, ảnh và liên kết từ các tin nhắn Cloud đã tải về máy.",
                                     "Shows files, photos, and links from loaded Cloud messages.")
                        elide: Text.ElideRight
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                    }
                }

                Rectangle {
                    height: 28
                    width: countBadgeText.implicitWidth + 18
                    radius: Theme.shapeLarge
                    color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)

                    Text {
                        id: countBadgeText
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: root.cloudItems.length + " " + I18n.t("mục", "items")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: cloudList
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                anchors.bottomMargin: 16
                anchors.topMargin: 4
                clip: true
                spacing: 8
                visible: root.cloudItems.length > 0

                model: root.cloudItems

                delegate: Rectangle {
                    id: itemCard
                    required property string itemType
                    required property string url
                    required property string title
                    required property string thumb
                    required property real fileSize
                    required property real ts
                    required property string timeStr
                    required property bool isVideo
                    required property int index

                    width: cloudList.width
                    height: 62
                    radius: Theme.shapeMedium
                    color: itemMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : Theme.surface
                    border.color: Theme.outlineVariant
                    border.width: 1
                    Behavior on color { ColorAnimation { duration: 120 } }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 12

                        Rectangle {
                            width: 42
                            height: 42
                            radius: Theme.shapeMedium
                            color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                            clip: true

                            Image {
                                id: cloudThumb
                                anchors.fill: parent
                                readonly property bool shown: status === Image.Ready && source.toString().length > 0
                                visible: shown
                                source: itemCard.itemType === "media" && !!itemCard.thumb
                                        ? MediaSource.toSource(itemCard.thumb) : ""
                                sourceSize.width: 84
                                sourceSize.height: 84
                                asynchronous: true
                                fillMode: Image.PreserveAspectCrop
                            }

                            ZIcon {
                                anchors.centerIn: parent
                                visible: !cloudThumb.shown
                                name: itemCard.itemType === "file" ? "file"
                                      : (itemCard.itemType === "link" ? "link" : "image")
                                size: 20
                                color: Theme.zaloBlue
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: 22
                                height: 22
                                radius: 11
                                color: "#99000000"
                                visible: itemCard.itemType === "media" && !!itemCard.isVideo

                                ZIcon {
                                    anchors.centerIn: parent
                                    name: "play"
                                    size: 12
                                    color: "#FFFFFF"
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Text {
                                Layout.fillWidth: true
                                text: itemCard.title || itemCard.url || ""
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                elide: Text.ElideMiddle
                                color: Theme.surfaceText
                            }

                            RowLayout {
                                spacing: 8
                                Text {
                                    textFormat: Text.PlainText
                                    text: root.formatItemTime(itemCard.ts, itemCard.timeStr)
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 11
                                    color: Theme.surfaceVariantText
                                }
                                Text {
                                    visible: itemCard.fileSize > 0
                                    textFormat: Text.PlainText
                                    text: "• " + root.formatFileSize(itemCard.fileSize)
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 11
                                    color: Theme.surfaceVariantText
                                }
                            }
                        }

                        Rectangle {
                            width: 32
                            height: 32
                            radius: Theme.shapeLarge
                            color: actionMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor

                            ZIcon {
                                anchors.centerIn: parent
                                name: itemCard.itemType === "link" ? "link" : "file"
                                size: 16
                                color: Theme.surfaceVariantText
                            }

                            MouseArea {
                                id: actionMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: itemCard.itemType === "link" ? I18n.t("Mở liên kết", "Open link") : I18n.t("Mở tệp", "Open file")
                                onClicked: {
                                    if (itemCard.itemType === "link") {
                                        ZaloClient.openLink(itemCard.url, itemCard.title);
                                    } else {
                                        ZaloClient.openFileMessage(itemCard.url, itemCard.title);
                                    }
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: itemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (itemCard.itemType === "link") {
                                ZaloClient.openLink(itemCard.url, itemCard.title);
                            } else {
                                ZaloClient.openFileMessage(itemCard.url, itemCard.title);
                            }
                        }
                    }
                }
            }

            Item {
                anchors.centerIn: parent
                width: parent.width - 40
                height: 220
                visible: root.cloudItems.length === 0

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 12

                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        width: 56
                        height: 56
                        radius: 28
                        color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)

                        ZIcon {
                            anchors.centerIn: parent
                            name: "cloud"
                            size: 28
                            color: Theme.surfaceVariantText
                        }
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: I18n.t("Chưa có dữ liệu trong My Documents", "My Documents is empty")
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                    }

                    Text {
                        textFormat: Text.PlainText
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: I18n.t("Gửi hình ảnh, tài liệu hoặc liên kết vào My Documents để lưu trữ và truy cập mọi lúc.",
                                     "Send photos, files, or links to My Documents to access them anytime.")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }

                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 4
                        height: 34
                        width: sendToCloudBtn.implicitWidth + 24
                        radius: Theme.shapeControl
                        color: Theme.zaloBlue

                        Text {
                            id: sendToCloudBtn
                            anchors.centerIn: parent
                            text: I18n.t("Mở cuộc hội thoại My Documents", "Open My Documents Chat")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: Theme.primaryText
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.openMyCloud()
                        }
                    }
                }
            }
        }
    }
}
