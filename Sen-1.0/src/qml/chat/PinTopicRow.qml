import QtQuick
import QtQuick.Layouts
import Sen
import "../widgets/MediaSource.js" as MediaSource

Rectangle {
    id: topicRow
    property var topic: ({})
    property bool hoverable: true
    property bool showMore: true
    signal activated()
    signal moreClicked(Item anchorItem)

    readonly property int topicType: topicRow.topic.type || 2
    readonly property var thumbUrls: ZaloClient.pins.pins.length >= 0 ? ZaloClient.pins.previewUrls(topicRow.topic.id || "") : []
    readonly property string thumb: ZaloClient.brokenMediaRevision >= 0 ? topicRow.firstUsable(topicRow.thumbUrls) : ""
    readonly property bool thumbShown: topicThumb.status === Image.Ready && topicThumb.source.toString().length > 0

    function firstUsable(urls: var): string {
        for (let i = 0; i < urls.length; ++i) {
            if (!ZaloClient.isMediaBroken(urls[i])) return urls[i];
        }
        return "";
    }
    function typeTitle(): string {
        if (topicRow.topicType === 1) return I18n.t("Ghi chú", "Note");
        if (topicRow.topicType === 3) return I18n.t("Bình chọn", "Poll");
        return I18n.t("Đã ghim", "Pinned");
    }
    function typeColor(): color {
        if (topicRow.topicType === 1) return Theme.goldStar;
        if (topicRow.topicType === 3) return Theme.onlineGreen;
        return Theme.bloom;
    }
    function contentText(): string {
        const title = topicRow.topic.title || "";
        let tag = "";
        switch (topicRow.topic.msgType || 0) {
        case 31: tag = I18n.t("[Tin nhắn thoại]", "[Voice message]"); break;
        case 32: tag = I18n.t("[Hình ảnh]", "[Photo]"); break;
        case 36: tag = I18n.t("[Sticker]", "[Sticker]"); break;
        case 37: tag = I18n.t("[Hình vẽ]", "[Doodle]"); break;
        case 43: tag = I18n.t("[Vị trí]", "[Location]"); break;
        case 44: tag = I18n.t("[Video]", "[Video]"); break;
        case 46: tag = I18n.t("[File]", "[File]"); break;
        case 49: tag = I18n.t("[GIF]", "[GIF]"); break;
        default: break;
        }
        if (tag.length === 0) return title.length > 0 ? title : I18n.t("[Tin nhắn]", "[Message]");
        return title.length > 0 ? tag + " " + title : tag;
    }

    color: topicRow.hoverable && topicRowHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
    HoverHandler { id: topicRowHover }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: topicRow.activated()
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 12
        spacing: 12
        ZIcon {
            name: topicRow.topicType === 3 ? "poll" : (topicRow.topicType === 1 ? "file" : "chat")
            size: 20
            color: topicRow.typeColor()
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: topicRow.typeTitle()
                elide: Text.ElideRight
                font.family: Theme.fontFamily
                font.pixelSize: 13
                font.weight: Font.Medium
                color: topicRow.topicType === 2 ? Theme.bloom : Theme.surfaceText
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    visible: text.length > 0
                    Layout.maximumWidth: 160
                    text: topicRow.topic.senderName ? topicRow.topic.senderName + ":" : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                }
                Rectangle {
                    objectName: "pinTopicThumb"
                    visible: topicRow.thumbUrls.length > 0
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    radius: 4
                    clip: true
                    color: Theme.mediaPlaceholder
                    ZIcon {
                        objectName: "pinTopicThumbGlyph"
                        anchors.centerIn: parent
                        visible: !topicRow.thumbShown
                        name: "image"
                        size: 12
                        color: Theme.surfaceVariantText
                    }
                    Image {
                        id: topicThumb
                        anchors.fill: parent
                        source: topicRow.thumb.length > 0 ? MediaSource.toSource(topicRow.thumb) : ""
                        sourceSize.width: 36
                        sourceSize.height: 36
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        visible: topicRow.thumbShown
                        onStatusChanged: {
                            if (status !== Image.Error) return;
                            const failed = topicRow.thumb;
                            Qt.callLater(() => ZaloClient.markMediaBroken(failed));
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: topicRow.contentText()
                    textFormat: Text.PlainText
                    maximumLineCount: 1
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                }
            }
        }
        PinMoreButton {
            id: topicRowMore
            visible: topicRow.showMore
            tip: I18n.t("Tùy chọn", "Options")
            onClicked: topicRow.moreClicked(topicRowMore)
        }
    }
}

