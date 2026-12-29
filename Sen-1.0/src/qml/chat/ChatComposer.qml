pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Sen

    Item {
        id: composerSlot
        property var chat: null
        property alias msgInput: textInput
        visible: ZaloClient.composerLockReason.length === 0
        Layout.fillWidth: true
        Layout.leftMargin: 12
        Layout.rightMargin: 12
        Layout.bottomMargin: 12
        Layout.topMargin: 6
        Layout.preferredHeight: composerBox.calculatedHeight

    Rectangle {
        id: composerBox
        objectName: "composerBox"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        Behavior on height {
            enabled: !Theme.reduceMotion
            NumberAnimation { duration: Theme.motionFast; easing.type: Theme.easingStandard }
        }
        readonly property real textAreaHeight: chat.isEditorExpanded
            ? Math.min(230, Math.max(110, Math.floor(chat.height * 0.38)))
            : Math.max(chat.composerMinTextHeight, Math.min(chat.composerMaxTextHeight, textInput.implicitHeight + 16))
        readonly property var activeUploads: ZaloClient.uploads.filter(function(u) { return u.convId === ZaloClient.currentConversationId; })
        readonly property real trayHeight: activeUploads.length > 0 ? activeUploads.length * 36 + 16 : 0
        readonly property real calculatedHeight: 44 + (chat.isFormattingActive ? 34 : 0) + (ZaloClient.composerUrgency > 0 ? 26 : 0) + textAreaHeight + trayHeight
        height: calculatedHeight
        implicitHeight: calculatedHeight

        radius: Theme.shapeLarge
        color: Theme.surfaceHigh
        border.color: Theme.pondBorder
        border.width: 1
        clip: true

        Item {
            id: composerContent
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: composerBox.calculatedHeight

        Rectangle {
            anchors.fill: parent
            z: 50
            visible: ZaloClient.voiceRecorder.recording
            color: Theme.surface
            MouseArea { anchors.fill: parent }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12
                Rectangle {
                    width: 12
                    height: 12
                    radius: Theme.shapeSmall
                    color: Theme.badgeRed
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    readonly property int secs: Math.floor(ZaloClient.voiceRecorder.durationMs / 1000)
                    text: I18n.t("Đang ghi âm ", "Recording ") + Math.floor(secs / 60) + ":" + ("0" + (secs % 60)).slice(-2)
                          + I18n.t(" · tối đa 5 phút", " · up to 5 minutes")
                    color: Theme.surfaceText
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                }
                ZButton {
                    variant: "secondary"
                    text: I18n.t("Hủy", "Cancel")
                    onClicked: ZaloClient.voiceRecorder.cancel()
                }
                ZButton {
                    text: I18n.t("Gửi", "Send")
                    onClicked: ZaloClient.voiceRecorder.stop()
                }
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                id: uploadTray
                objectName: "uploadTray"
                Layout.fillWidth: true
                Layout.preferredHeight: composerBox.trayHeight
                visible: Layout.preferredHeight > 0
                clip: true
                color: Theme.surface

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 4

                    Repeater {
                        model: composerBox.activeUploads
                        delegate: ColumnLayout {
                            id: uploadDelegate
                            required property var modelData
                            readonly property int pct: modelData.size > 0 ? Math.round(100 * modelData.sent / modelData.size) : 0
                            Layout.fillWidth: true
                            spacing: 4

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text {
                                    objectName: "uploadNameText"
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: modelData.name + "  " + chat.formatFileSize(modelData.size)
                                    elide: Text.ElideMiddle
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 13
                                    color: Theme.surfaceText
                                }
                                Text {
                                    objectName: "uploadPercentText"
                                    textFormat: Text.PlainText
                                    text: uploadDelegate.pct + "%"
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 13
                                    color: Theme.surfaceVariantText
                                }
                                Rectangle {
                                    objectName: "uploadCancelBtn"
                                    Layout.preferredWidth: 24
                                    Layout.preferredHeight: 24
                                    radius: Theme.shapeLarge
                                    color: uploadCancelMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                                    ZIcon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.surfaceVariantText }
                                    MouseArea {
                                        id: uploadCancelMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.delay: 350
                                        ToolTip.text: I18n.t("Hủy tải lên", "Cancel upload")
                                        onClicked: ZaloClient.cancelUpload(modelData.localId)
                                    }
                                }
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 4
                                radius: 2
                                color: Theme.outlineVariant
                                Rectangle {
                                    height: parent.height
                                    radius: 2
                                    color: Theme.bloom
                                    width: parent.width * (modelData.size > 0 ? modelData.sent / modelData.size : 0)
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                objectName: "urgencyChip"
                visible: ZaloClient.composerUrgency > 0
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? 26 : 0
                color: "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 12
                    spacing: 6
                    Rectangle {
                        implicitWidth: urgencyChipText.implicitWidth + 12
                        implicitHeight: 20
                        radius: 10
                        color: ZaloClient.composerUrgency === 2 ? Theme.badgeRed : "#F59E0B"
                        Text {
                            id: urgencyChipText
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: ZaloClient.composerUrgency === 2 ? I18n.t("Tin nhắn Khẩn cấp", "Urgent message")
                                                                   : I18n.t("Tin nhắn Quan trọng", "Important message")
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontCaption
                            font.weight: Font.DemiBold
                            color: "#FFFFFF"
                        }
                    }
                    ZIconButton {
                        iconName: "close"
                        iconSize: 12
                        tooltip: I18n.t("Bỏ đánh dấu", "Remove mark")
                        onClicked: ZaloClient.setComposerUrgency(0)
                    }
                    Item { Layout.fillWidth: true }
                }
            }

            Rectangle {
                id: rtfToolbar
                objectName: "formatToolbar"
                Layout.fillWidth: true
                Layout.preferredHeight: chat.isFormattingActive ? 34 : 0
                visible: chat.isFormattingActive || Layout.preferredHeight > 0
                clip: true
                color: "transparent"


                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 4

                    Repeater {
                        model: [
                            { st: "b", icon: "format_bold", vi: "In đậm (Ctrl+B)", en: "Bold (Ctrl+B)" },
                            { st: "i", icon: "format_italic", vi: "In nghiêng (Ctrl+I)", en: "Italic (Ctrl+I)" },
                            { st: "u", icon: "format_underlined", vi: "Gạch chân (Ctrl+U)", en: "Underline (Ctrl+U)" },
                            { st: "s", icon: "format_strikethrough", vi: "Gạch ngang (Ctrl+Shift+X)", en: "Strikethrough (Ctrl+Shift+X)" },
                            { st: "size", icon: "format_size", vi: "Cỡ chữ", en: "Text size" },
                            { st: "color", icon: "palette", vi: "Màu chữ", en: "Text colour" },
                            { st: "lst_1", icon: "format_list_bulleted", vi: "Danh sách gạch đầu dòng", en: "Bulleted list" },
                            { st: "lst_2", icon: "format_list_numbered", vi: "Danh sách đánh số", en: "Numbered list" },
                            { st: "ind_inc", icon: "format_indent_increase", vi: "Tăng thụt lề", en: "Increase indent" },
                            { st: "ind_dec", icon: "format_indent_decrease", vi: "Giảm thụt lề", en: "Decrease indent" },
                            { st: "undo", icon: "undo", vi: "Hoàn tác", en: "Undo" },
                            { st: "redo", icon: "redo", vi: "Làm lại", en: "Redo" },
                            { st: "clear", icon: "format_clear", vi: "Xóa định dạng", en: "Clear formatting" }
                        ]
                        delegate: Rectangle {
                            id: fmtButton
                            required property var modelData
                            readonly property var state: ZaloClient.composer.active
                            readonly property bool on: fmtButton.modelData.st === "lst_1" || fmtButton.modelData.st === "lst_2"
                                                       ? fmtButton.state.list === fmtButton.modelData.st
                                                       : fmtButton.modelData.st === "ind_inc" ? Number(fmtButton.state.indent || 0) > 0
                                                       : fmtButton.modelData.st === "size" ? (fmtButton.state.size || "").length > 0
                                                       : fmtButton.modelData.st === "color" ? (fmtButton.state.color || "").length > 0
                                                       : fmtButton.state[fmtButton.modelData.st] === true
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26
                            radius: 4
                            color: fmtButton.on ? Theme.secondaryContainer
                                   : fmtMouse.pressed ? Theme.secondaryContainer
                                   : fmtMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon {
                                anchors.centerIn: parent
                                name: fmtButton.modelData.icon
                                size: 16
                                color: fmtButton.modelData.st === "color" && (fmtButton.state.color || "").length > 2
                                       ? "#" + fmtButton.state.color.substring(2)
                                       : (fmtButton.on ? Theme.surfaceText : Theme.surfaceVariantText)
                            }
                            MouseArea {
                                id: fmtMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 300
                                ToolTip.text: I18n.t(fmtButton.modelData.vi, fmtButton.modelData.en)
                                              + (fmtButton.modelData.st === "undo"
                                                 ? " (" + ZaloClient.shortcuts.primaryText("edit.undo") + ")"
                                                 : fmtButton.modelData.st === "redo"
                                                 ? " (" + ZaloClient.shortcuts.primaryText("edit.redo") + ")" : "")
                                onClicked: {
                                    const st = fmtButton.modelData.st;
                                    if (st === "size") { fontSizePopup.parent = fmtButton; fontSizePopup.x = 0; fontSizePopup.y = -fontSizePopup.implicitHeight - 6; fontSizePopup.open(); }
                                    else if (st === "color") { textColorPopup.parent = fmtButton; textColorPopup.x = 0; textColorPopup.y = -textColorPopup.implicitHeight - 6; textColorPopup.open(); }
                                    else if (st === "lst_1" || st === "lst_2") chat.toggleList(st);
                                    else if (st === "ind_inc") chat.changeIndent(1);
                                    else if (st === "ind_dec") chat.changeIndent(-1);
                                    else if (st === "undo") { textInput.undo(); textInput.forceActiveFocus(); }
                                    else if (st === "redo") { textInput.redo(); textInput.forceActiveFocus(); }
                                    else if (st === "clear") chat.clearFormatting();
                                    else chat.applyStyle(st);
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: 4
                Layout.rightMargin: 4
                Layout.topMargin: 2
                Layout.bottomMargin: 2

                MouseArea {
                    objectName: "msgInputPadding"
                    anchors.fill: parent
                    cursorShape: Qt.IBeamCursor
                    acceptedButtons: Qt.LeftButton
                    onPressed: {
                        if (!textInput.activeFocus) textInput.cursorPosition = textInput.length;
                        textInput.forceActiveFocus();
                    }
                }

                Flickable {
                    id: flickArea
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    anchors.topMargin: 10
                    anchors.bottomMargin: 2
                    contentWidth: width
                    contentHeight: textInput.implicitHeight
                    clip: true

                    TextArea.flickable: TextArea {
                        id: textInput
                        ZEditMenu {
                            id: msgInputEditMenu
                            target: textInput
                        }
                        TapHandler {
                            acceptedButtons: Qt.RightButton
                            onTapped: (point) => msgInputEditMenu.openAt(point.position)
                        }
                        objectName: "msgInput"
                        wrapMode: TextEdit.Wrap
                        color: Theme.surfaceText
                        selectionColor: ThemeManager.accentColor
                        selectedTextColor: ThemeManager.selectionTextColor
                        font.family: Theme.fontFamily
                        font.pixelSize: 14
                        persistentSelection: true
                        Component.onCompleted: ZaloClient.composer.attach(textInput.textDocument, textInput)
                        onCursorRectangleChanged: {
                            const r = textInput.cursorRectangle;
                            if (r.y < flickArea.contentY) flickArea.contentY = r.y;
                            else if (r.y + r.height > flickArea.contentY + flickArea.height)
                                flickArea.contentY = r.y + r.height - flickArea.height;
                        }
                        onSelectionStartChanged: ZaloClient.composer.refresh(textInput.selectionStart, textInput.selectionEnd)
                        onSelectionEndChanged: ZaloClient.composer.refresh(textInput.selectionStart, textInput.selectionEnd)
                        padding: 0
                        background: null
                        placeholderText: I18n.t("Nhập @, tin nhắn tới ", "Type @, message to ") + ZaloClient.currentConversationName
                        placeholderTextColor: ThemeManager.placeholderColor

                        Keys.onPressed: function(event) {
                            if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_V) {
                                if (ZaloClient.pasteClipboardToDraft()) {
                                    event.accepted = true;
                                    return;
                                }
                            } else if (event.key === Qt.Key_Escape && chat.draftAttachmentsModel.count > 0) {
                                chat.removeDraftAttachment(chat.draftAttachmentsModel.count - 1);
                                event.accepted = true;
                                return;
                            } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_B) {
                                event.accepted = true;
                                chat.applyStyle("b");
                            } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_I) {
                                event.accepted = true;
                                chat.applyStyle("i");
                            } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_U) {
                                event.accepted = true;
                                chat.applyStyle("u");
                            } else if ((event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_X) {
                                event.accepted = true;
                                chat.applyStyle("s");
                            } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Z) {
                                event.accepted = true;
                                textInput.undo();
                            } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Y) {
                                event.accepted = true;
                                textInput.redo();
                            }
                        }

                        onTextChanged: {
                            chat.updateSuggestions();
                            if (!chat.loadingDraft) {
                                draftSaveTimer.restart();
                                if (textInput.activeFocus && (textInput.text.length > 0 || textInput.preeditText.length > 0)) {
                                    ZaloClient.notifyTyping();
                                }
                            }
                        }
                        onPreeditTextChanged: {
                            chat.updateSuggestions();
                            if (!chat.loadingDraft && textInput.activeFocus && textInput.preeditText.length > 0) {
                                ZaloClient.notifyTyping();
                            }
                        }
                        onCursorPositionChanged: {
                            ZaloClient.composer.refresh(textInput.selectionStart, textInput.selectionEnd);
                            if (chat.suggestMode !== "") chat.updateSuggestions();
                        }
                        Keys.onUpPressed: function(event) {
                            if (chat.suggestItems.length === 0) { event.accepted = false; return; }
                            chat.suggestIndex = (chat.suggestIndex + chat.suggestItems.length - 1) % chat.suggestItems.length;
                        }
                        Keys.onDownPressed: function(event) {
                            if (chat.suggestItems.length === 0) { event.accepted = false; return; }
                            chat.suggestIndex = (chat.suggestIndex + 1) % chat.suggestItems.length;
                        }
                        Keys.onTabPressed: function(event) {
                            if (chat.suggestItems.length === 0) { event.accepted = false; return; }
                            chat.acceptSuggestion(chat.suggestIndex);
                        }

                        Keys.onReturnPressed: function(event) {
                            chat.handleComposerReturn(event);
                        }
                        Keys.onEnterPressed: function(event) {
                            chat.handleComposerReturn(event);
                        }
                        Keys.onEscapePressed: function(event) {
                            if (chat.suggestItems.length > 0) {
                                event.accepted = true;
                                chat.closeSuggestions();
                                return;
                            }
                            event.accepted = chat.handleEscape();
                        }
                    }
                }

                ZPopup {
                    id: suggestPopup
                    margins: 8
                    visible: chat.suggestItems.length > 0 && textInput.activeFocus
                    x: 12
                    y: Math.max(-composerSlot.y + 8, -height - 8)
                    width: Math.min(360, parent.width - 24)
                    height: Math.min(suggestList.contentHeight, Math.max(120, chat.height - 96), 8 * 44) + 8
                    padding: 4
                    focus: false
                    closePolicy: Popup.NoAutoClose
                    background: Rectangle {
                        color: Theme.surface
                        border.color: Theme.outlineVariant
                        border.width: 1
                        radius: Theme.shapeMedium
                    }
                    ListView {
                        id: suggestList
                        anchors.fill: parent
                        clip: true
                        interactive: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: chat.suggestItems
                        currentIndex: chat.suggestIndex
                        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
                        delegate: Rectangle {
                            id: sugRow
                            required property var modelData
                            required property int index
                            width: suggestList.width
                            height: 44
                            clip: true
                            radius: Theme.shapeSmall
                            color: sugRow.index === chat.suggestIndex || sugMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8
                                ZAvatar {
                                    visible: chat.suggestMode === "mention"
                                    Layout.preferredWidth: 28
                                    Layout.preferredHeight: 28
                                    size: 28
                                    avatarUrl: sugRow.modelData.avatar || ""
                                    name: sugRow.modelData.name || ""
                                    showStatusDot: false
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Text {
                                        Layout.fillWidth: true
                                        text: chat.suggestMode === "mention"
                                              ? "@" + String(sugRow.modelData.name || sugRow.modelData.insertName || "").replace(/\s+/g, " ").trim()
                                              : chat.suggestMode === "emoji"
                                                ? ((sugRow.modelData.glyph || "") + "  " + (sugRow.modelData.code || ""))
                                                : "/" + sugRow.modelData.keyword
                                        textFormat: Text.PlainText
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        font.weight: (chat.suggestMode === "quick") ? Font.Medium : Font.Normal
                                        color: chat.suggestMode === "quick" ? Theme.zaloBlue : Theme.surfaceText
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        visible: text.length > 0
                                        text: chat.suggestMode === "mention"
                                              ? String((sugRow.modelData && sugRow.modelData.hint) || "").replace(/\s+/g, " ").trim()
                                              : chat.suggestMode === "emoji" ? ((sugRow.modelData && sugRow.modelData.label) || "")
                                              : ((sugRow.modelData && sugRow.modelData.preview) || "")
                                        textFormat: Text.PlainText
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 11
                                        color: Theme.surfaceVariantText
                                        wrapMode: Text.NoWrap
                                        maximumLineCount: 1
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                            MouseArea {
                                id: sugMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: chat.acceptSuggestion(sugRow.index)
                            }
                        }
                    }
                }
            }


            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                color: "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    Rectangle {
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbPlusMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "plus"
                            size: 18
                            color: chat.composerExtrasOpen ? Theme.bloom
                                 : (tbPlusMouse.pressed ? Theme.zaloBlueHover
                                  : (tbPlusMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText))
                        }

                        MouseArea {
                            id: tbPlusMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Thêm công cụ", "More tools")
                            onClicked: chat.composerExtrasOpen = !chat.composerExtrasOpen
                        }
                    }

                    Rectangle {
                        objectName: "composerEmojiButton"
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbEmojiMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "sticker"
                            size: 18
                            color: (chat.emojiPickerOpen && chat.emojiPickerTab === 0) ? Theme.zaloBlue
                                 : (tbEmojiMouse.pressed ? Theme.zaloBlueHover
                                 : (tbEmojiMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText))
                        }

                        MouseArea {
                            id: tbEmojiMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Biểu tượng cảm xúc", "Emoji")
                            onClicked: {
                                if (chat.emojiPickerOpen && chat.emojiPickerTab === 0)
                                    chat.emojiPickerOpen = false;
                                else
                                    chat.openEmojiPicker(0);
                            }
                        }
                    }

                    Rectangle {
                        objectName: "composerStickerButton"
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbStickerMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "sticker_square"
                            size: 18
                            color: (chat.emojiPickerOpen && chat.emojiPickerTab === 1) ? Theme.zaloBlue
                                 : (tbStickerMouse.pressed ? Theme.zaloBlueHover
                                 : (tbStickerMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText))
                        }

                        MouseArea {
                            id: tbStickerMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Gửi sticker", "Send a sticker")
                            onClicked: {
                                if (chat.emojiPickerOpen && chat.emojiPickerTab === 1)
                                    chat.emojiPickerOpen = false;
                                else
                                    chat.openEmojiPicker(1);
                            }
                        }
                    }

                    Rectangle {
                        objectName: "composerGifButton"
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbGifMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "gif"
                            size: 18
                            color: (chat.emojiPickerOpen && chat.emojiPickerTab === 2) ? Theme.zaloBlue
                                 : (tbGifMouse.pressed ? Theme.zaloBlueHover
                                 : (tbGifMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText))
                        }

                        MouseArea {
                            id: tbGifMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Tìm và gửi GIF (KLIPY)", "Find and send a GIF (KLIPY)")
                            onClicked: {
                                if (chat.emojiPickerOpen && chat.emojiPickerTab === 2)
                                    chat.emojiPickerOpen = false;
                                else
                                    chat.openEmojiPicker(2);
                            }
                        }
                    }

                    Rectangle {
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbImageMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "image"
                            size: 18
                            color: tbImageMouse.pressed ? Theme.zaloBlueHover
                                 : (tbImageMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbImageMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Gửi hình ảnh", "Send image")
                            onClicked: imageFileDialog.open()
                        }
                    }

                    Rectangle {
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbClipMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "clip"
                            size: 18
                            color: tbClipMouse.pressed ? Theme.zaloBlueHover
                                 : (tbClipMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbClipMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Đính kèm tệp tin", "Attach file")
                            onClicked: documentFileDialog.open()
                        }
                    }

                    Rectangle {
                        visible: chat.composerExtrasOpen && !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbSnipMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "snip"
                            size: 18
                            color: tbSnipMouse.pressed ? Theme.zaloBlueHover
                                 : (tbSnipMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbSnipMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            readonly property string snipShortcut: ZaloClient.shortcuts.keys("app.screenshot")[0] || "Ctrl+Alt+S"
                            ToolTip.text: I18n.t("Chụp ảnh màn hình (%1)", "Capture screenshot (%1)").arg(snipShortcut)
                            onClicked: ZaloClient.requestScreenshot()
                        }
                    }

                    Rectangle {
                        visible: ZaloClient.currentConversationIsGroup && chat.composerExtrasOpen && !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbMentionMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "mention"
                            size: 18
                            color: tbMentionMouse.pressed ? Theme.zaloBlueHover
                                 : (tbMentionMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbMentionMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Nhắc tên thành viên (@)", "Mention a member (@)")
                            onClicked: chat.insertAtSelection("@")
                        }
                    }

                    Rectangle {
                        visible: ZaloClient.currentConversationId.length > 0 && chat.composerExtrasOpen && !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbCardMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "contact_card"
                            size: 18
                            color: tbCardMouse.pressed ? Theme.zaloBlueHover
                                 : (tbCardMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbCardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Gửi danh thiếp", "Send a contact card")
                            onClicked: ZaloClient.openSendCardPicker()
                        }
                    }

                    Rectangle {
                        visible: ZaloClient.currentConversationIsGroup && chat.composerExtrasOpen && !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbPollMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "poll"
                            size: 18
                            color: tbPollMouse.pressed ? Theme.zaloBlueHover
                                 : (tbPollMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbPollMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Tạo cuộc bình chọn", "Create poll")
                            onClicked: ZaloClient.openCreatePollModal()
                        }
                    }

                    Rectangle {
                        visible: chat.composerExtrasOpen && !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbReminderMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "reminder"
                            size: 18
                            color: tbReminderMouse.pressed ? Theme.zaloBlueHover
                                 : (tbReminderMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbReminderMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Hẹn giờ gửi tin nhắn", "Schedule message")
                            onClicked: reminderPopup.open()
                        }
                    }

                    Rectangle {
                        visible: chat.composerExtrasOpen && !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbQuickMsgMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "quick_message"
                            size: 18
                            color: tbQuickMsgMouse.pressed ? Theme.zaloBlueHover
                                 : (tbQuickMsgMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbQuickMsgMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Tin nhắn nhanh", "Quick message")
                            onClicked: quickMsgPopup.open()
                        }
                    }

                    Rectangle {
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbVoiceMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }
                        opacity: ZaloClient.voiceRecorder.available ? 1.0 : 0.45

                        ZIcon {
                            anchors.centerIn: parent
                            name: "mic"
                            size: 18
                            color: tbVoiceMouse.pressed ? Theme.zaloBlueHover
                                 : (tbVoiceMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbVoiceMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: ZaloClient.voiceRecorder.available
                                          ? I18n.t("Ghi âm tin nhắn thoại (Ctrl+Shift+V)", "Record a voice message (Ctrl+Shift+V)")
                                          : (ZaloClient.voiceRecorder.unavailableReason === "no_microphone"
                                             ? I18n.t("Không tìm thấy micro", "No microphone found")
                                             : (ZaloClient.voiceRecorder.unavailableReason === "no_multimedia"
                                                ? I18n.t("Máy thiếu thành phần ghi âm (Qt Multimedia)", "No Qt Multimedia recording components")
                                                : I18n.t("Thiếu bộ mã hóa AAC nên chưa ghi âm được", "No AAC encoder: recording unavailable")))
                            onClicked: ZaloClient.voiceRecorder.start()
                        }
                    }

                    Rectangle {
                        visible: chat.composerExtrasOpen && !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbFormatMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "format_text"
                            size: 18
                            color: chat.isFormattingActive ? Theme.zaloBlue
                                 : (tbFormatMouse.pressed ? Theme.zaloBlueHover
                                 : (tbFormatMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText))
                        }

                        MouseArea {
                            id: tbFormatMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Định dạng tin nhắn", "Format message")
                            onClicked: chat.isFormattingActive = !chat.isFormattingActive
                        }
                    }

                    ZIconButton {
                        objectName: "urgencyButton"
                        visible: !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        pressTint: false
                        iconName: "bell"
                        iconColor: ZaloClient.composerUrgency === 2 ? Theme.badgeRed
                                 : ZaloClient.composerUrgency === 1 ? "#F59E0B"
                                 : (hovered ? Theme.zaloBlue : Theme.surfaceVariantText)
                        tooltip: I18n.t("Đánh dấu tin Quan trọng / Khẩn cấp", "Mark as Important / Urgent")
                        onClicked: ZaloClient.setComposerUrgency((ZaloClient.composerUrgency + 1) % 3)
                    }

                    ZIconButton {
                        objectName: "composerMoreButton"
                        visible: chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        pressTint: false
                        iconName: "more_horiz"
                        iconColor: composerMoreMenu.opened ? Theme.zaloBlue : (hovered ? Theme.zaloBlue : Theme.surfaceVariantText)
                        tooltip: I18n.t("Thêm công cụ", "More tools")
                        onClicked: {
                            const p = composerSlot.mapFromItem(composerMoreButton, 0, 0);
                            composerMoreMenu.x = Math.max(8, Math.min(p.x, chat.width - composerMoreMenu.width - 8));
                            composerMoreMenu.y = Math.max(8, composerSlot.y + p.y - composerMoreMenu.height - 4);
                            composerMoreMenu.open();
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Rectangle {
                        visible: !chat.composerOverflow
                        width: 28
                        height: 28
                        radius: 4
                        color: "transparent"
                        scale: tbExpandMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: chat.isEditorExpanded ? "collapse" : "expand"
                            size: 18
                            color: tbExpandMouse.pressed ? Theme.zaloBlueHover
                                 : (tbExpandMouse.containsMouse ? Theme.zaloBlue : Theme.surfaceVariantText)
                        }

                        MouseArea {
                            id: tbExpandMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: chat.isEditorExpanded ? I18n.t("Thu gọn ô soạn thảo", "Collapse editor") : I18n.t("Mở rộng ô soạn thảo", "Expand editor")
                            onClicked: chat.isEditorExpanded = !chat.isEditorExpanded
                        }
                    }                    RowLayout {
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 8

                    Rectangle {
                        visible: textInput.text.trim() === "" && textInput.preeditText.trim() === "" && chat.draftAttachmentsModel.count === 0
                        width: 68
                        height: 36
                        radius: Theme.shapeMedium
                        color: likeBtnMouse.containsMouse ? Theme.zaloBlueHover : Theme.primary
                        scale: likeBtnMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }
                        Behavior on color { ColorAnimation { duration: Theme.motionShort2 } }

                        Text {
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            text: I18n.t("Thích", "Like")
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            color: Theme.primaryText
                        }

                        MouseArea {
                            id: likeBtnMouse
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Gửi nhanh biểu tượng thích", "Send quick thumbs up")
                            onClicked: ZaloClient.sendMessage("👍")
                        }
                    }

                    Rectangle {
                        visible: textInput.text.trim() !== "" || textInput.preeditText.trim() !== "" || chat.draftAttachmentsModel.count > 0
                        width: 36
                        height: 36
                        radius: Theme.shapeFull
                        color: sendBtnMouse.pressed ? Qt.darker(Theme.primary, 1.08) : Theme.primary
                        scale: sendBtnMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }
                        Behavior on color { ColorAnimation { duration: Theme.motionShort2 } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "send"
                            size: 20
                            color: Theme.primaryText
                        }

                        MouseArea {
                            id: sendBtnMouse
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Gửi tin nhắn", "Send message")
                            onClicked: chat.sendComposer()
                        }
                    }
                }
                }
            }
        }
            }
        }

    FormatPopup {
        id: fontSizePopup
        width: 170
        contentItem: ColumnLayout {
            spacing: 2
            Repeater {
                model: [
                    { label: I18n.t("Chữ nhỏ", "Small text"), st: "f_13", px: 12 },
                    { label: I18n.t("Chữ thường", "Normal text"), st: "f_", px: 14 },
                    { label: I18n.t("Chữ lớn", "Large text"), st: "f_18", px: 18 }
                ]
                ZMenuRow {
                    required property var modelData
                    readonly property bool current: (ZaloClient.composer.active.size || "f_") === modelData.st
                    label: modelData.label + (current ? "  ✓" : "")
                    onTriggered: { chat.applyStyle(modelData.st); fontSizePopup.close(); }
                }
            }
        }
    }

    FormatPopup {
        id: textColorPopup
        width: 196
        contentItem: RowLayout {
            spacing: 8
            Repeater {
                model: [ { st: "c_", color: Theme.surfaceText, tip: I18n.t("Mặc định", "Default") },
                         { st: "c_db342e", color: "#db342e", tip: I18n.t("Đỏ", "Red") },
                         { st: "c_f27806", color: "#f27806", tip: I18n.t("Cam", "Orange") },
                         { st: "c_f7b503", color: "#f7b503", tip: I18n.t("Vàng", "Yellow") },
                         { st: "c_15a85f", color: "#15a85f", tip: I18n.t("Xanh lá", "Green") } ]
                Rectangle {
                    id: swatch
                    required property var modelData
                    readonly property bool current: (ZaloClient.composer.active.color || "c_") === swatch.modelData.st
                    width: 28
                    height: 28
                    radius: Theme.shapeLarge
                    color: swatch.modelData.color
                    border.color: swatch.current ? Theme.zaloBlue : Theme.outlineVariant
                    border.width: swatch.current ? 2 : 1
                    MouseArea {
                        id: swatchMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { chat.applyStyle(swatch.modelData.st); textColorPopup.close(); }
                    }
                    ToolTip.visible: swatchMouse.containsMouse
                    ToolTip.text: swatch.modelData.tip
                }
            }
        }
    }

    ZPopup {
        id: quickMsgPopup
        property bool formOpen: false
        property real editId: 0
        property real deleteTargetId: 0
        function askDelete(id: real): void {
            quickMsgPopup.deleteTargetId = id;
            qmDeleteConfirm.open();
        }
        property string editKeyword: ""
        property string editText: ""
        onClosed: {
            quickMsgPopup.formOpen = false;
            quickMsgPopup.editId = 0;
            qmKeywordField.text = "";
            qmTextField.text = "";
        }
        margins: 8
        width: Math.min(320, chat.width - 24)
        height: Math.min(quickMsgCol.implicitHeight + 16, Math.max(160, chat.height - 40))
        padding: 8
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        anchors.centerIn: parent
        background: Rectangle {
            color: Theme.surface
            border.color: Theme.outlineVariant
            border.width: 1
            radius: Theme.shapeMedium
        }

        contentItem: Flickable {
            clip: true
            contentWidth: width
            contentHeight: quickMsgCol.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: quickMsgCol
                width: parent.width
                spacing: 8

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 4
                Layout.topMargin: 2
                spacing: 8
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: I18n.t("Tin nhắn nhanh", "Quick messages")
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    color: Theme.surfaceText
                }
                Rectangle {
                    width: 26
                    height: 26
                    radius: Theme.shapeLarge
                    color: qmAddMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: "plus"; size: 16; color: Theme.zaloBlue }
                    MouseArea {
                        id: qmAddMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: I18n.t("Tạo tin nhắn nhanh", "Create quick message")
                        onClicked: {
                            quickMsgPopup.editId = 0;
                            quickMsgPopup.editKeyword = "";
                            quickMsgPopup.editText = "";
                            quickMsgPopup.formOpen = !quickMsgPopup.formOpen;
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: Theme.outlineVariant
            }

            ColumnLayout {
                visible: quickMsgPopup.formOpen
                Layout.fillWidth: true
                Layout.leftMargin: 4
                Layout.rightMargin: 4
                spacing: 8
                ZTextField {
                    id: qmKeywordField
                    Layout.fillWidth: true
                    placeholderText: I18n.t("Từ khóa (vd: chao)", "Keyword (e.g. hi)")
                    text: quickMsgPopup.editKeyword
                }
                ZTextField {
                    id: qmTextField
                    Layout.fillWidth: true
                    placeholderText: I18n.t("Nội dung tin nhắn", "Message content")
                    text: quickMsgPopup.editText
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Item { Layout.fillWidth: true }
                    ZButton {
                        variant: "secondary"
                        text: I18n.t("Hủy", "Cancel")
                        onClicked: {
                            quickMsgPopup.formOpen = false;
                            quickMsgPopup.editId = 0;
                            qmKeywordField.text = "";
                            qmTextField.text = "";
                        }
                    }
                    ZButton {
                        enabled: qmKeywordField.text.trim().length > 0 && qmTextField.text.trim().length > 0
                        text: quickMsgPopup.editId > 0 ? I18n.t("Lưu", "Save") : I18n.t("Tạo", "Create")
                        onClicked: {
                            if (quickMsgPopup.editId > 0)
                                ZaloClient.updateQuickMessage(quickMsgPopup.editId, qmKeywordField.text, qmTextField.text);
                            else
                                ZaloClient.createQuickMessage(qmKeywordField.text, qmTextField.text);
                            quickMsgPopup.formOpen = false;
                            quickMsgPopup.editId = 0;
                            qmKeywordField.text = "";
                            qmTextField.text = "";
                        }
                    }
                }
            }

            Text {
                visible: ZaloClient.quickMessages.length === 0 && !quickMsgPopup.formOpen
                Layout.fillWidth: true
                Layout.margins: 4
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: I18n.t("Chưa có tin nhắn nhanh. Nhấn + để tạo, rồi gõ \"/\" + từ khóa trong ô soạn tin.",
                             "No quick messages yet. Tap + to create one, then type \"/\" + keyword in the composer.")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceVariantText
            }

            Repeater {
                model: ZaloClient.quickMessages
                delegate: Rectangle {
                    id: qmRow
                    required property var modelData
                    Layout.fillWidth: true
                    height: 40
                    radius: 4
                    color: qmMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor

                    MouseArea {
                        id: qmMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            textInput.text = qmRow.modelData.text;
                            textInput.cursorPosition = textInput.text.length;
                            quickMsgPopup.close();
                            textInput.forceActiveFocus();
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 4
                        spacing: 4
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                Layout.fillWidth: true
                                text: "/" + qmRow.modelData.keyword
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: Theme.zaloBlue
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qmRow.modelData.text + (qmRow.modelData.hasMedia ? I18n.t("  (kèm ảnh: chưa hỗ trợ gửi)", "  (with photo: not sent yet)") : "")
                                textFormat: Text.PlainText
                                font.family: Theme.fontFamily
                                font.pixelSize: 12
                                color: Theme.surfaceText
                                elide: Text.ElideRight
                            }
                        }
                        Rectangle {
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26
                            radius: Theme.shapeLarge
                            color: qmEditMouse.containsMouse ? Theme.secondaryContainer : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "edit"; size: 14; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: qmEditMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Sửa", "Edit")
                                onClicked: {
                                    quickMsgPopup.editId = qmRow.modelData.id;
                                    quickMsgPopup.editKeyword = qmRow.modelData.keyword;
                                    quickMsgPopup.editText = qmRow.modelData.text;
                                    quickMsgPopup.formOpen = true;
                                }
                            }
                        }
                        Rectangle {
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26
                            radius: Theme.shapeLarge
                            color: qmDelMouse.containsMouse ? Theme.secondaryContainer : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "trash"; size: 14; color: Theme.badgeRed }
                            MouseArea {
                                id: qmDelMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Xóa", "Delete")
                                onClicked: quickMsgPopup.askDelete(qmRow.modelData.id)
                            }
                        }
                    }
                }
            }
            }
        }
    }

    ZConfirmDialog {
        id: qmDeleteConfirm
        objectName: "qmDeleteConfirmDialog"
        maxWidth: 340
        danger: true
        title: I18n.t("Xóa tin nhắn nhanh này?", "Delete this quick message?")
        message: I18n.t("Tin nhắn nhanh sẽ bị xóa và không thể khôi phục.", "This quick message will be deleted and cannot be restored.")
        okText: I18n.t("Xóa", "Delete")
        onAccepted: ZaloClient.deleteQuickMessage(quickMsgPopup.deleteTargetId)
    }

    ZPopup {
        id: reminderPopup
        property real openedAt: Date.now()
        onAboutToShow: {
            openedAt = Date.now();
            scheduleContentInput.text = textInput.text;
            ZaloClient.composer.beginMentionCopy(scheduleContentInput.text);
        }
        margins: 8
        width: Math.min(320, chat.width - 24)
        height: Math.min(reminderCol.implicitHeight + 24, Math.max(180, chat.height - 40))
        padding: 12
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        anchors.centerIn: parent
        background: Rectangle {
            color: Theme.surface
            border.color: Theme.outlineVariant
            border.width: 1
            radius: Theme.shapeMedium
        }

        function nextAt(hour: int): real {
            var d = new Date(reminderPopup.openedAt);
            d.setHours(hour, 0, 0, 0);
            if (d.getTime() <= reminderPopup.openedAt) d.setDate(d.getDate() + 1);
            return d.getTime();
        }

        function hourLabel(hour: int): string {
            var now = new Date(reminderPopup.openedAt);
            var when = new Date(reminderPopup.openedAt);
            when.setHours(hour, 0, 0, 0);
            if (when.getTime() <= now.getTime()) when.setDate(when.getDate() + 1);
            var today = when.getFullYear() === now.getFullYear() && when.getMonth() === now.getMonth()
                        && when.getDate() === now.getDate();
            if (I18n.currentLanguage === "en") {
                var h12 = when.getHours() % 12;
                if (h12 === 0) h12 = 12;
                return h12 + ":00 " + (when.getHours() < 12 ? "AM" : "PM") + (today ? " today" : " tomorrow");
            }
            return ("0" + when.getHours()).slice(-2) + ":00" + (today ? " hôm nay" : " ngày mai");
        }

        function schedule(atMs: real): void {
            if (ZaloClient.scheduleMessage(scheduleContentInput.text, atMs)) {
                if (scheduleContentInput.text.trim() === textInput.text.trim()) textInput.text = "";
                scheduleContentInput.text = "";
                reminderPopup.close();
            }
        }

        contentItem: Flickable {
            clip: true
            contentWidth: width
            contentHeight: reminderCol.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            ColumnLayout {
                id: reminderCol
                width: parent.width
                spacing: 8

            Text {
                textFormat: Text.PlainText
                text: I18n.t("Hẹn giờ gửi tin nhắn", "Schedule message")
                font.family: Theme.fontFamily
                font.pixelSize: 13
                font.weight: Font.Medium
                color: Theme.surfaceText
            }

            TextField {
                id: scheduleContentInput
                Layout.fillWidth: true
                onTextChanged: ZaloClient.composer.followMentionCopy(scheduleContentInput.text, scheduleContentInput.cursorPosition)
                placeholderText: I18n.t("Nội dung tin nhắn...", "Message...")
                font.family: Theme.fontFamily
                font.pixelSize: 12
                color: Theme.surfaceText
                placeholderTextColor: Theme.surfaceVariantText
                background: Rectangle {
                    color: Theme.surfaceHigh
                    border.color: scheduleContentInput.activeFocus ? Theme.zaloBlue : Theme.outlineVariant
                    border.width: 1
                    radius: 4
                }
            }

            Text {
                textFormat: Text.PlainText
                text: I18n.t("Gửi lúc:", "Send at:")
                font.family: Theme.fontFamily
                font.pixelSize: 11
                color: Theme.surfaceVariantText
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 6
                rowSpacing: 6

                Repeater {
                    model: [
                        { vi: "Sau 15 phút", en: "In 15 minutes", offset: 15 * 60000, hour: -1 },
                        { vi: "Sau 1 giờ", en: "In 1 hour", offset: 3600000, hour: -1 },
                        { vi: "", en: "", offset: 0, hour: 18 },
                        { vi: "", en: "", offset: 0, hour: 8 }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        height: 28
                        radius: 4
                        enabled: scheduleContentInput.text.trim().length > 0
                        opacity: enabled ? 1 : 0.5
                        color: schedMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh
                        border.color: Theme.outlineVariant
                        border.width: 1

                        Text {
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: modelData.hour >= 0 ? reminderPopup.hourLabel(modelData.hour)
                                                      : I18n.t(modelData.vi, modelData.en)
                            font.family: Theme.fontFamily
                            font.pixelSize: 11
                            color: Theme.surfaceText
                        }

                        MouseArea {
                            id: schedMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: reminderPopup.schedule(modelData.hour >= 0 ? reminderPopup.nextAt(modelData.hour)
                                                                                  : Date.now() + modelData.offset)
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: I18n.t("Tin nhắn được gửi từ máy này, nên Sen cần đang mở và đăng nhập vào thời điểm đó.",
                             "The message is sent from this computer, so Sen must be running and signed in at that time.")
                font.family: Theme.fontFamily
                font.pixelSize: 11
                color: Theme.surfaceVariantText
            }
            }
        }
    }

    Popup {
        id: composerMoreMenu
        objectName: "composerMoreMenu"
        parent: chat
        width: 240
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle { color: ThemeManager.surfaceColor; radius: 8; border.color: ThemeManager.borderColor }
        contentItem: ColumnLayout {
            spacing: 2
            ZMenuRow {
                icon: "snip"
                label: I18n.t("Chụp ảnh màn hình", "Capture screenshot")
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.requestScreenshot();
                }
            }
            ZMenuRow {
                visible: ZaloClient.currentConversationIsGroup
                icon: "mention"
                label: I18n.t("Nhắc tên thành viên (@)", "Mention a member (@)")
                onTriggered: {
                    composerMoreMenu.close();
                    textInput.forceActiveFocus();
                    textInput.insert(textInput.cursorPosition, "@");
                }
            }
            ZMenuRow {
                visible: ZaloClient.currentConversationId.length > 0
                icon: "contacts"
                label: I18n.t("Gửi danh thiếp", "Send a contact card")
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.openSendCardPicker();
                }
            }
            ZMenuRow {
                visible: ZaloClient.currentConversationIsGroup
                icon: "poll"
                label: I18n.t("Tạo cuộc bình chọn", "Create poll")
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.openCreatePollModal();
                }
            }
            ZMenuRow {
                icon: "bell"
                label: ZaloClient.composerUrgency === 0 ? I18n.t("Đánh dấu tin Quan trọng", "Mark as Important")
                     : ZaloClient.composerUrgency === 1 ? I18n.t("Đánh dấu tin Khẩn cấp", "Mark as Urgent")
                     : I18n.t("Bỏ đánh dấu Khẩn cấp", "Remove Urgent mark")
                onTriggered: {
                    composerMoreMenu.close();
                    ZaloClient.setComposerUrgency((ZaloClient.composerUrgency + 1) % 3);
                }
            }
            ZMenuRow {
                icon: "reminder"
                label: I18n.t("Hẹn giờ gửi tin nhắn", "Schedule message")
                onTriggered: {
                    composerMoreMenu.close();
                    reminderPopup.open();
                }
            }
            ZMenuRow {
                icon: "quick_message"
                label: I18n.t("Tin nhắn nhanh", "Quick message")
                onTriggered: {
                    composerMoreMenu.close();
                    quickMsgPopup.open();
                }
            }
            ZMenuRow {
                icon: "format_text"
                label: chat.isFormattingActive ? I18n.t("Tắt định dạng tin nhắn", "Hide message formatting")
                                               : I18n.t("Định dạng tin nhắn", "Format message")
                onTriggered: {
                    composerMoreMenu.close();
                    chat.isFormattingActive = !chat.isFormattingActive;
                }
            }
            ZMenuRow {
                icon: chat.isEditorExpanded ? "collapse" : "expand"
                label: chat.isEditorExpanded ? I18n.t("Thu gọn ô soạn thảo", "Collapse editor")
                                             : I18n.t("Mở rộng ô soạn thảo", "Expand editor")
                onTriggered: {
                    composerMoreMenu.close();
                    chat.isEditorExpanded = !chat.isEditorExpanded;
                }
            }
        }
    }

    ZFilePicker {
        id: imageFileDialog
        title: I18n.t("Chọn hình ảnh để gửi", "Select photo to send")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: ["Hình ảnh (*.png *.jpg *.jpeg *.gif *.webp *.bmp)", "Tất cả các tệp (*.*)"]
        onAccepted: {
            for (var i = 0; i < selectedFiles.length; i++) {
                chat.addDraftFile(selectedFiles[i].toString());
            }
        }
    }

    ZFilePicker {
        id: documentFileDialog
        title: I18n.t("Chọn tệp tin đính kèm", "Select document to attach")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: ["Tất cả các tệp (*.*)"]
        onAccepted: {
            for (var j = 0; j < selectedFiles.length; j++) {
                chat.addDraftFile(selectedFiles[j].toString());
            }
        }
    }
}
