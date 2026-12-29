pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen
import "../widgets/MediaSource.js" as MediaSource

Rectangle {
    id: root
    width: parent ? parent.width : 380
    height: parent ? parent.height : 420
    radius: Theme.shapeLarge
    color: Theme.surface
    border.color: Theme.outlineVariant
    border.width: 1
    clip: true

    readonly property bool windowShowing: UiWindow.showing

    signal emojiSelected(string emoji)
    signal stickerSelected(var sticker)
    signal gifSelected()
    signal customEmojiSelected(string id)
    signal addCustomEmojiRequested()

    property int tab: 0

    property bool reactionMode: false
    signal reactionSelected(string emoji)

    onVisibleChanged: {
        if (visible) root.activateTab();
        else root.stopSearchTimers();
    }
    onTabChanged: root.activateTab()

    // The expanded emoji table is only needed while this popup exists.
    Component.onDestruction: ZaloClient.emojis.releaseCaches()

    Component.onCompleted: {
        if (ZaloClient.emojis.searchQuery.length > 0) ZaloClient.emojis.search("");
        if (ZaloClient.stickers.searchQuery.length > 0) ZaloClient.stickers.search("");
        if (!root.reactionMode) ZaloClient.gifs.loadTrending();
    }

    Connections {
        target: ZaloClient
        function onAppLanguageChanged(): void {
            if (root.visible && root.tab === 0)
                ZaloClient.emojis.search(emojiSearch.text, ZaloClient.appLanguage);
        }
    }

    function stopSearchTimers(): void {
        emojiSearchTimer.stop();
        stickerSearchTimer.stop();
        gifSearchTimer.stop();
    }

    function activateTab(): void {
        stopSearchTimers();
        if (!visible) return;
        if (root.tab === 0) {
            emojiSectionList.positionViewAtBeginning();
            if (emojiSearch.text.length > 0)
                ZaloClient.emojis.search(emojiSearch.text, ZaloClient.appLanguage);
        } else if (root.tab === 1) {
            ZaloClient.stickers.load();
            stickerSearch.forceActiveFocus();
        } else if (root.tab === 2) {
            ZaloClient.gifs.loadTrending();
        } else if (root.tab === 3) {
            ZaloClient.stickers.loadPersonal();
        } else if (root.tab === 4) {
            ZaloClient.customEmojis.refresh();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Repeater {
                model: [I18n.t("Emoji", "Emoji"), I18n.t("Sticker", "Sticker"),
                        I18n.t("GIF", "GIF"), I18n.t("Của tôi", "Mine"), I18n.t("Tự tạo", "Custom")]
                Item {
                    id: tabItem
                    required property int index
                    required property string modelData
                    readonly property bool current: root.tab === tabItem.index
                    visible: !root.reactionMode || tabItem.index === 0
                    implicitWidth: tabLabel.implicitWidth
                    implicitHeight: 28

                    Text {
                        id: tabLabel
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: tabItem.modelData
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.weight: tabItem.current ? Font.Medium : Font.Normal
                        color: tabItem.current ? Theme.zaloBlue : Theme.surfaceVariantText
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 2
                        color: tabItem.current ? Theme.zaloBlue : "transparent"
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.tab = tabItem.index
                    }
                }
            }
            Item { Layout.fillWidth: true }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.outlineVariant
        }

        Timer {
            id: emojiSearchTimer
            interval: 150
            onTriggered: ZaloClient.emojis.search(emojiSearch.text, ZaloClient.appLanguage)
        }

        ZTextField {
            id: emojiSearch
            visible: root.tab === 0
            Layout.fillWidth: true
            placeholderText: I18n.t("Tìm biểu tượng (ví dụ: cười, tim, :), cà phê)", "Search emoji (e.g. smile, heart, :), coffee)")
            onTextChanged: {
                if (text.length === 0) {
                    emojiSearchTimer.stop();
                    ZaloClient.emojis.search("", ZaloClient.appLanguage);
                } else {
                    emojiSearchTimer.restart();
                }
            }
        }

        Item {
            id: emojiListContainer
            visible: root.tab === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            readonly property int columns: Math.max(6, Math.floor((width - 8) / 42))
            readonly property int cellSize: Math.floor((width - 8) / columns)

            ListView {
                id: emojiSectionList
                anchors.fill: parent
                clip: true
                spacing: 0
                cacheBuffer: 80
                reuseItems: true
                model: ZaloClient.emojis.flatRows(emojiListContainer.columns, ZaloClient.emojis.revision)
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                property string hoveredCode: ""
                ToolTip.visible: hoveredCode.length > 0
                ToolTip.text: hoveredCode

                delegate: Item {
                    id: rowDelegate
                    required property bool isHeader
                    required property string nameVi
                    required property string nameEn
                    required property var items
                    readonly property var rowItems: items || []
                    width: ListView.view ? ListView.view.width - 8 : emojiListContainer.width - 8
                    height: isHeader ? 24 : 40

                    Text {
                        textFormat: Text.PlainText
                        visible: rowDelegate.isHeader
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 2 }
                        text: I18n.t(rowDelegate.nameVi, rowDelegate.nameEn)
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        color: Theme.surfaceVariantText
                        elide: Text.ElideRight
                    }

                    Row {
                        visible: !rowDelegate.isHeader
                        anchors.fill: parent

                        Repeater {
                            model: rowDelegate.isHeader ? [] : rowDelegate.rowItems
                            delegate: Rectangle {
                                id: emojiCell
                                required property string glyph
                                required property string code
                                required property string icon
                                required property string insert
                                readonly property string insertText: emojiCell.insert || emojiCell.glyph
                                width: emojiListContainer.cellSize
                                height: 40
                                radius: Theme.shapeMedium
                                color: emojiMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor

                                Image {
                                    anchors.centerIn: parent
                                    visible: emojiCell.icon.length > 0
                                    source: emojiCell.icon.length > 0 ? "image://icon/" + emojiCell.icon + "/20" : ""
                                    sourceSize.width: 20
                                    sourceSize.height: 20
                                    smooth: true
                                }
                                Text {
                                    anchors.centerIn: parent
                                    visible: emojiCell.icon.length === 0
                                    textFormat: Text.PlainText
                                    text: emojiCell.glyph
                                    font.pixelSize: 20
                                }
                                MouseArea {
                                    id: emojiMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onEntered: emojiSectionList.hoveredCode = emojiCell.code
                                    onExited: if (emojiSectionList.hoveredCode === emojiCell.code) emojiSectionList.hoveredCode = ""
                                    onClicked: {
                                        if (root.reactionMode) {
                                            ZaloClient.emojis.recordRecent(emojiCell.glyph);
                                            root.reactionSelected(emojiCell.glyph);
                                        } else {
                                            ZaloClient.emojis.recordRecent(emojiCell.insertText);
                                            root.emojiSelected(emojiCell.insertText);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                width: parent.width - 24
                visible: ZaloClient.emojis.sections.length === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: I18n.t("Không tìm thấy biểu tượng phù hợp.", "No matching emoji.")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceVariantText
            }
        }

        ZTextField {
            id: stickerSearch
            visible: root.tab === 1
            Layout.fillWidth: true
            placeholderText: I18n.t("Tìm sticker (ví dụ: chào, cảm ơn, haha)", "Search stickers (e.g. hello, thanks)")
            onAccepted: {
                stickerSearchTimer.stop()
                ZaloClient.stickers.search(text.trim())
            }
            onTextChanged: {
                if (text.trim().length === 0) {
                    stickerSearchTimer.stop()
                    if (ZaloClient.stickers.searchQuery.length > 0)
                        ZaloClient.stickers.search("")
                } else {
                    stickerSearchTimer.restart()
                }
            }
            Timer {
                id: stickerSearchTimer
                interval: 300
                onTriggered: ZaloClient.stickers.search(stickerSearch.text.trim())
            }
        }

        Item {
            visible: root.tab === 1 || root.tab === 3
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text {
                id: stickerHeader
                anchors { left: parent.left; right: parent.right; top: parent.top }
                visible: text.length > 0
                textFormat: Text.PlainText
                text: root.tab === 3
                      ? I18n.t("Sticker cá nhân của bạn", "Your personal stickers")
                      : ZaloClient.stickers.searchQuery.length > 0
                        ? I18n.t("Kết quả tìm kiếm", "Search results")
                        : ZaloClient.stickers.currentCategoryName
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.weight: Font.Medium
                color: Theme.surfaceVariantText
                elide: Text.ElideRight
            }

            GridView {
                id: stickerGrid
                anchors {
                    left: parent.left
                    right: parent.right
                    top: stickerHeader.visible ? stickerHeader.bottom : parent.top
                    topMargin: stickerHeader.visible ? 4 : 0
                    bottom: parent.bottom
                }
                clip: true
                cacheBuffer: 120
                cellWidth: Math.floor(width / Math.max(3, Math.floor(width / 84)))
                cellHeight: cellWidth
                model: ZaloClient.stickers.stickers
                delegate: Rectangle {
                    id: cell
                    required property var modelData
                    width: GridView.view.cellWidth
                    height: GridView.view.cellHeight
                    radius: Theme.shapeMedium
                    color: stickerMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    ZSticker {
                        anchors.fill: parent
                        anchors.margins: 8
                        info: cell.modelData
                        playing: stickerMouse.containsMouse
                    }
                    MouseArea {
                        id: stickerMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.stickerSelected(cell.modelData)
                    }
                }
            }

            BusyIndicator {
                anchors.centerIn: parent
                visible: ZaloClient.stickers.loading && ZaloClient.stickers.stickers.length === 0
                running: visible && root.windowShowing
            }
            Text {
                anchors.centerIn: parent
                width: parent.width - 24
                visible: !ZaloClient.stickers.loading && ZaloClient.stickers.stickers.length === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: !ZaloClient.isLoggedIn ? I18n.t("Cần kết nối tới Zalo để dùng sticker.", "Connect to Zalo to use stickers.")
                      : root.tab === 3 ? I18n.t("Chưa có sticker cá nhân. Tạo bộ sticker trong ứng dụng Zalo trên điện thoại; chúng sẽ xuất hiện ở đây và được gửi dưới dạng sticker cho mọi người.",
                                               "No personal stickers yet. Create a sticker pack in the Zalo mobile app; it will appear here and be sent as a real sticker to everyone.")
                      : ZaloClient.stickers.searchQuery.length > 0 ? I18n.t("Không tìm thấy sticker phù hợp.", "No matching stickers.")
                      : ZaloClient.stickers.categories.length === 0 ? I18n.t("Nhập từ khóa rồi nhấn Enter để tìm sticker.", "Type a keyword and press Enter.")
                      : I18n.t("Bộ sticker này chưa có gì.", "This pack is empty.")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceVariantText
            }
        }

        ZTextField {
            id: gifSearch
            visible: root.tab === 2
            Layout.fillWidth: true
            placeholderText: I18n.t("Tìm KLIPY", "Search KLIPY")
            onAccepted: {
                gifSearchTimer.stop()
                ZaloClient.gifs.search(text.trim())
            }
            onTextChanged: {
                if (text.trim().length === 0) {
                    gifSearchTimer.stop()
                    ZaloClient.gifs.search("")
                } else {
                    gifSearchTimer.restart()
                }
            }
            Timer {
                id: gifSearchTimer
                interval: 350
                onTriggered: ZaloClient.gifs.search(gifSearch.text.trim())
            }
        }

        Item {
            visible: root.tab === 2
            Layout.fillWidth: true
            Layout.fillHeight: true

            GridView {
                id: gifGrid
                anchors.fill: parent
                clip: true
                cacheBuffer: 160
                cellWidth: Math.floor(width / Math.max(2, Math.floor(width / 120)))
                cellHeight: Math.floor(cellWidth * 0.78)
                model: ZaloClient.gifs.results
                delegate: Rectangle {
                    id: gifCell
                    required property var modelData
                    required property string preview
                    required property string url
                    required property string title
                    width: GridView.view.cellWidth
                    height: GridView.view.cellHeight
                    radius: Theme.shapeMedium
                    color: gifMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                                  : ThemeManager.hoverClearColor

                    Image {
                        anchors.fill: parent
                        anchors.margins: 4
                        visible: !gifMouse.containsMouse
                        source: gifCell.preview || gifCell.url || ""
                        asynchronous: true
                        fillMode: Image.PreserveAspectCrop
                        sourceSize.width: 240
                        cache: true
                    }

                    AnimatedImage {
                        anchors.fill: parent
                        anchors.margins: 4
                        visible: gifMouse.containsMouse
                        playing: gifMouse.containsMouse
                        source: gifMouse.containsMouse ? (gifCell.preview || gifCell.url || "") : ""
                        asynchronous: true
                        fillMode: Image.PreserveAspectCrop
                        cache: true
                    }

                    MouseArea {
                        id: gifMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            ZaloClient.gifs.send(gifCell.modelData);
                            root.gifSelected();
                        }
                    }
                    ToolTip.visible: gifMouse.containsMouse && (gifCell.title || "").length > 0
                    ToolTip.text: gifCell.title || ""
                }
            }

            BusyIndicator {
                anchors.centerIn: parent
                visible: ZaloClient.gifs.loading && ZaloClient.gifs.results.length === 0
                running: visible && root.windowShowing
            }

            Rectangle {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 8
                width: klipyCredit.implicitWidth + 12
                height: klipyCredit.implicitHeight + 5
                radius: height / 2
                color: Theme.surfaceHighest
                border.color: Theme.outlineVariant
                border.width: 1
                opacity: 0.92
                z: 2

                Text {
                    textFormat: Text.PlainText
                    id: klipyCredit
                    anchors.centerIn: parent
                    text: "Powered by KLIPY"
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    color: Theme.surfaceVariantText
                }
            }

            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width - 32
                spacing: 8
                visible: !ZaloClient.gifs.loading && ZaloClient.gifs.results.length === 0
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: !ZaloClient.gifs.hasKey
                          ? I18n.t("Thêm khoá KLIPY API trong Cài đặt để tìm và gửi GIF.",
                                   "Add a KLIPY API key in Settings to search and send GIFs.")
                          : ZaloClient.gifs.error === "invalid_key"
                            ? I18n.t("Khoá KLIPY API không hợp lệ. Kiểm tra lại trong Cài đặt.",
                                     "The KLIPY API key is invalid. Check it in Settings.")
                            : ZaloClient.gifs.error === "rate_limited"
                              ? I18n.t("KLIPY đang tạm giới hạn lượt gọi. Thử lại sau ít phút.",
                                       "KLIPY's temporary rate limit was reached. Try again in a few minutes.")
                              : ZaloClient.gifs.error === "empty"
                                ? I18n.t("Không tìm thấy GIF phù hợp.", "No matching GIFs.")
                                : ZaloClient.gifs.error === "network"
                                  ? I18n.t("Không kết nối được tới KLIPY.", "Couldn't reach KLIPY.")
                                  : I18n.t("Nhập từ khoá để tìm GIF.", "Type a keyword to find GIFs.")
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.surfaceVariantText
                }
                ZButton {
                    Layout.alignment: Qt.AlignHCenter
                    visible: !ZaloClient.gifs.hasKey || ZaloClient.gifs.error === "invalid_key"
                    variant: "tonal"
                    small: true
                    text: I18n.t("Mở cài đặt", "Open settings")
                    onClicked: ZaloClient.openSettings("general")
                }
            }
        }

        Item {
            visible: root.tab === 4
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                spacing: 8

                ZButton {
                    Layout.fillWidth: true
                    variant: "tonal"
                    small: true
                    text: I18n.t("+ Thêm emoji từ máy", "+ Add emoji from this device")
                    onClicked: root.addCustomEmojiRequested()
                }

                Text {
                    Layout.fillWidth: true
                    visible: ZaloClient.customEmojis.items.length > 0
                    textFormat: Text.PlainText
                    text: I18n.t("Emoji tự tạo sẽ được gửi dưới dạng sticker thật cho cả người dùng Zalo thường.",
                                 "Custom emojis are sent as real stickers to normal Zalo users too.")
                    font.family: Theme.fontFamily
                    font.pixelSize: 11
                    color: Theme.surfaceVariantText
                    wrapMode: Text.Wrap
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    GridView {
                        id: customGrid
                        anchors.fill: parent
                        clip: true
                        cacheBuffer: 120
                        cellWidth: Math.floor(width / Math.max(3, Math.floor(width / 84)))
                        cellHeight: cellWidth
                        model: ZaloClient.customEmojis.items
                        delegate: Item {
                            id: customCell
                            required property var id
                            required property string name
                            required property string staticUrl
                            required property string webpUrl
                            required property int index
                            width: GridView.view.cellWidth
                            height: GridView.view.cellHeight

                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 2
                                radius: Theme.shapeMedium
                                color: customMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                                                                 : ThemeManager.hoverClearColor
                            }
                            ZSticker {
                                anchors.fill: parent
                                anchors.margins: 8
                                info: ({ url: customCell.staticUrl || "",
                                         animatedUrl: customCell.webpUrl || "" })
                                playing: customMouse.containsMouse
                            }
                            MouseArea {
                                id: customMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.customEmojiSelected(customCell.id)
                                ToolTip.visible: containsMouse
                                ToolTip.text: customCell.name || ""
                            }
                            Rectangle {
                                visible: customMouse.containsMouse
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 4
                                width: 18
                                height: 18
                                radius: 9
                                color: Theme.surfaceHighest
                                border.color: Theme.outlineVariant
                                border.width: 1
                                z: 2
                                ZIcon {
                                    anchors.centerIn: parent
                                    name: "close"
                                    size: 10
                                    color: Theme.surfaceVariantText
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    ToolTip.visible: containsMouse
                                    ToolTip.delay: 350
                                    ToolTip.text: I18n.t("Xóa emoji", "Remove emoji")
                                    onClicked: ZaloClient.customEmojis.remove(customCell.id)
                                }
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 32
                        visible: ZaloClient.customEmojis.items.length === 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: I18n.t("Chưa có emoji tự tạo. Chọn một ảnh PNG, JPG, GIF hoặc WebP, rồi gửi nó như sticker Zalo thật.",
                                     "No custom emojis yet. Pick a PNG, JPG, GIF or WebP image, then send it as a real Zalo sticker.")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                }
            }

        }

        ListView {
            id: packBar
            visible: (root.tab === 1 && ZaloClient.stickers.categories.length > 0)
                     || (root.tab === 3 && ZaloClient.stickers.personalCategories.length > 0)
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            orientation: ListView.Horizontal
            spacing: 4
            clip: true
            model: root.tab === 3 ? ZaloClient.stickers.personalCategories
                                  : ZaloClient.stickers.categories
            delegate: Rectangle {
                id: pack
                required property var id
                required property string iconUrl
                required property string name
                readonly property int packId: pack.id !== undefined ? pack.id : -1
                readonly property string packIconUrl: pack.iconUrl || ""
                readonly property string packName: pack.name || ""
                readonly property bool active: ZaloClient.stickers.searchQuery.length === 0 && ZaloClient.stickers.currentCategory === pack.packId
                width: 40
                height: 40
                radius: Theme.shapeMedium
                color: pack.active ? Theme.secondaryContainer : (packMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                ZIcon {
                    visible: pack.packId === -1
                    anchors.centerIn: parent
                    name: "clock"
                    size: 20
                    color: pack.active ? Theme.zaloBlue : Theme.surfaceVariantText
                }
                Image {
                    visible: pack.packId !== -1
                    anchors.fill: parent
                    anchors.margins: 4
                    source: MediaSource.toSource(pack.packIconUrl)
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                    sourceSize.width: 64
                }
                MouseArea {
                    id: packMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        stickerSearch.text = "";
                        ZaloClient.stickers.selectCategory(pack.packId);
                    }
                }
                ToolTip.visible: packMouse.containsMouse && (pack.packName.length > 0 || pack.packId === -1)
                ToolTip.text: pack.packId === -1 ? I18n.t("Gần đây", "Recent") : pack.packName
            }
        }
    }
}
