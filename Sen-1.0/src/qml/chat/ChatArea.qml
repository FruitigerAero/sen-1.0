pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Templates as T
import Sen
import "../widgets/MediaSource.js" as MediaSource

Rectangle {
    id: root
    readonly property bool compactWindow: (Window.window ? Window.window.width : 1000) < 720
    readonly property bool shortWindow: (Window.window ? Window.window.height : 800) < 600
    readonly property bool windowShowing: UiWindow.showing
    objectName: "chatArea"
    color: Theme.panel
    radius: Theme.shapeExtraLarge
    border.color: Theme.pondBorder
    border.width: 1
    clip: true

    property bool showInChatSearch: false
    property alias msgInput: chatComposer.msgInput
    property alias emojiPickerOpen: chatOverlays.emojiPickerOpen
    property alias emojiPickerTab: chatOverlays.emojiPickerTab
    readonly property Item chatColumnItem: chatColumn
    readonly property Item composerItem: chatComposer
    property bool isFormattingActive: false
    property bool composerExtrasOpen: false
    property bool isEditorExpanded: false
    onIsFormattingActiveChanged: {
        if (chatMessageList.list.stickToBottom || chatMessageList.list.distanceToEnd < 48) {
            Qt.callLater(root.followEnd);
        }
    }
    onIsEditorExpandedChanged: {
        if (chatMessageList.list.stickToBottom || chatMessageList.list.distanceToEnd < 48) {
            Qt.callLater(root.followEnd);
        }
    }
    function followEnd(): void {
        if (chatMessageList.list && typeof chatMessageList.list.scrollToEnd === "function") chatMessageList.list.scrollToEnd();
    }
    function followEndIfSticky(): void {
        if (chatMessageList.list && chatMessageList.list.stickToBottom) root.followEnd();
    }
    function stageDroppedFiles(urls: var): void {
        chatMessageList.stageDroppedFiles(urls);
    }
    function focusComposer(): void {
        msgInput.forceActiveFocus();
    }
    function formatFileSize(bytes: real): string {
        if (!bytes || bytes <= 0) return "0 B";
        if (bytes < 1048576) return (bytes / 1024).toFixed(1) + " KB";
        if (bytes < 1073741824) return (bytes / 1048576).toFixed(1) + " MB";
        return (bytes / 1073741824).toFixed(2) + " GB";
    }
    readonly property int infoPanelWidth: root.compactWindow ? width : Math.min(280, width)
    // The info/Shared panel docks only on wide chat areas; below this it
    // overlays the chat instead of squeezing the message list.
    readonly property bool infoOverlay: ZaloClient.showConversationInfo && (root.compactWindow || width < 620)
    readonly property bool headerOverflow: root.compactWindow
    readonly property bool headerSearchOverflow: width < 420
    readonly property bool composerOverflow: width < 480
    readonly property int composerLineHeight: Math.ceil(composerMetrics.height)
    readonly property real composerMinTextHeight: composerLineHeight * (root.shortWindow ? 1 : 3) + 16
    readonly property real composerMaxTextHeight: composerLineHeight * (root.shortWindow ? 4 : 8) + 16
    FontMetrics { id: composerMetrics; font.family: Theme.fontFamily; font.pixelSize: 14 }
    property list<string> searchHits: []
    property var searchHitDetails: []
    property int searchCursor: -1
    readonly property string searchFocusId: root.searchCursor >= 0 && root.searchCursor < root.searchHits.length
                                            ? root.searchHits[root.searchCursor] : ""

    function showSearchHit(): void {
        const id = root.searchFocusId;
        if (id.length === 0 || !ZaloClient.revealMessage(id)) return;
        chatMessageList.list.stickToBottom = false;
        root.revealMessageAtRow(ZaloClient.messageModel.rowOfMessage(id));
        root.flashMessage(id);
    }

    function runSearch(): void {
        const pre = chatHeader.searchInput.preeditText;
        const pos = Math.max(0, Math.min(chatHeader.searchInput.cursorPosition, chatHeader.searchInput.text.length));
        const q = (pre && pre.length > 0)
                  ? chatHeader.searchInput.text.substring(0, pos) + pre + chatHeader.searchInput.text.substring(pos)
                  : chatHeader.searchInput.text;
        const details = ZaloClient.searchConversationHits(q);
        const ids = [];
        for (let i = 0; i < details.length; ++i) ids.push(details[i].msgId);
        root.searchHitDetails = details;
        root.searchHits = ids;
        root.searchCursor = root.searchHits.length > 0 ? root.searchHits.length - 1 : -1;
        if (root.searchHits.length === 0) chatHeader.closeSearchResults();
        root.showSearchHit();
    }

    function searchHitDate(ts: real): string {
        if (ts < 946684800000) return "";
        const when = new Date(ts);
        return when.toDateString() === new Date().toDateString() ? Qt.formatTime(when, "HH:mm")
                                                                 : Qt.formatDate(when, "dd/MM/yy");
    }

    function openSearchHitAt(listIndex: int): void {
        const cursor = root.searchHits.length - 1 - listIndex;
        if (cursor < 0 || cursor >= root.searchHits.length) return;
        root.searchCursor = cursor;
        chatHeader.closeSearchResults();
        root.showSearchHit();
    }

    function stepSearch(delta: int): void {
        if (root.searchHits.length === 0) return;
        root.searchCursor = (root.searchCursor + delta + root.searchHits.length) % root.searchHits.length;
        root.showSearchHit();
    }

    function openSearch(): void {
        root.foundMsgId = "";
        root.showInChatSearch = true;
        chatHeader.searchInput.forceActiveFocus();
        chatHeader.searchInput.selectAll();
    }

    function closeSearch(): void {
        chatHeader.closeSearchResults();
        chatHeader.searchInput.text = "";
        root.searchHitDetails = [];
        root.searchHits = [];
        root.searchCursor = -1;
        root.showInChatSearch = false;
    }

    function handleEscape(): bool {
        if (root.selectionMode) { root.exitSelection(); return true; }
        if (chatHeader.searchPopupOpen) { chatHeader.closeSearchResults(); return true; }
        if (root.showInChatSearch) { root.closeSearch(); return true; }
        if (ZaloClient.replyTarget.id !== undefined) { ZaloClient.clearReplyTarget(); return true; }
        return false;
    }

    function compactBack(): bool {
        if (!mainWindow.isChatFocused || mainWindow.anyModalOpen || ZaloClient.appLock.locked || ImageViewerState.open) return false;
        if (ZaloClient.showConversationInfo) {
            ZaloClient.showConversationInfo = false;
            return true;
        }
        ZaloClient.openWelcomeScreen();
        return true;
    }

    Keys.onEscapePressed: (event) => { event.accepted = root.compactBack(); }

    function openEmojiPicker(tab) {
        chatOverlays.openEmojiPicker(tab);
    }
    function openReactionDetails(msgId: string, anchor: Item): void {
        chatOverlays.openReactionDetails(msgId, anchor);
    }

    function openReactionPicker(msgId: string): void {
        chatOverlays.openReactionPicker(msgId);
    }
    function openSeenDetails(uids: list<string>): void {
        chatOverlays.openSeenDetails(uids);
    }
    function openMessageMenu(item: Item, msg: var, mx: real, my: real): void {
        const info = ZaloClient.messageModel.getMessageById(msg.id || "");
        if (info.hasMenu !== true) return;
        chatOverlays.menuCanReact = info.canReact === true;
        chatOverlays.menuCanReply = info.canReply === true;
        chatOverlays.menuCanForward = info.canForward === true;
        chatOverlays.menuCanCopy = info.canCopy === true;
        chatOverlays.menuCanModerate = ZaloClient.canModerateCurrent();
        chatOverlays.openMessageMenu(item, msg, mx, my);
    }
    function openPinDetail(topicId: string): void {
        chatOverlays.openPinDetail(topicId);
    }
    function openPinMenu(topic: var, index: int, anchorItem: Item): void {
        chatOverlays.openPinMenu(topic, index, anchorItem);
    }
    function collapsePinBar(): void {
        chatMessageList.pinBarItem.expanded = false;
    }


    function openHeaderTarget(): void {
        if (!ZaloClient.currentConversationIsGroup) ZaloClient.viewProfile(ZaloClient.currentConversationId);
        else ZaloClient.toggleConversationInfo();
    }


    property string draftConvId: ""
    property double convSwitchAt: 0
    property bool selectionMode: false
    property list<string> selectedIds: []

    function enterSelection(msgId: string): void {
        root.selectedIds = msgId.length > 0 ? [msgId] : [];
        root.selectionMode = true;
    }
    function exitSelection(): void {
        root.selectionMode = false;
        root.selectedIds = [];
    }
    function toggleSelected(msgId: string): void {
        const next = root.selectedIds.slice();
        const at = next.indexOf(msgId);
        if (at >= 0) next.splice(at, 1);
        else if (next.length < 100) next.push(msgId);
        root.selectedIds = next;
    }

    Timer {
        id: scrollAnchorTimer
        interval: 400
        onTriggered: {
            const convId = ZaloClient.currentConversationId;
            if (convId.length === 0 || Date.now() - root.convSwitchAt < 1000) return;
            const ml = chatMessageList.list;
            if (ml.stickToBottom || ml.distanceToEnd < 48) {
                ZaloClient.setScrollAnchor(convId, "");
                return;
            }
            const idx = ml.indexAt(20, ml.contentY + ml.topMargin + 4);
            const item = idx >= 0 ? ml.itemAtIndex(idx) : null;
            if (item && item.msgId) ZaloClient.setScrollAnchor(convId, item.msgId);
        }
    }
    Connections {
        target: chatMessageList.list
        function onContentYChanged(): void { scrollAnchorTimer.restart(); }
    }
    property bool loadingDraft: false
    property int newBelow: 0

    Timer {
        id: draftSaveTimer
        interval: 400
        onTriggered: if (root.draftConvId.length > 0) ZaloClient.saveComposerDraft(root.draftConvId, msgInput.text)
    }

    function parkAttachments(convId: string): void {
        if (convId.length === 0) return;
        const rows = [];
        for (let i = 0; i < draftAttachmentsModel.count; ++i) {
            const row = draftAttachmentsModel.get(i);
            rows.push({ url: row.url, name: row.name, isImage: row.isImage, isVideo: row.isVideo,
                        size: row.fileSize });
        }
        ZaloClient.parkDraftAttachments(convId, rows);
    }

    function restoreAttachments(convId: string): void {
        draftAttachmentsModel.clear();
        if (convId.length === 0) return;
        const rows = ZaloClient.takeParkedAttachments(convId);
        for (let i = 0; i < rows.length; ++i) {
            const row = rows[i];
            if (!row || !row.url) continue;
            draftAttachmentsModel.append({
                url: "" + row.url,
                name: "" + (row.name || ""),
                isImage: !!row.isImage,
                isVideo: !!row.isVideo,
                fileSize: Number(row.size || 0)
            });
        }
    }

    function swapDraft(): void {
        draftSaveTimer.stop();
        if (root.draftConvId.length > 0) ZaloClient.saveComposerDraft(root.draftConvId, msgInput.text);
        root.parkAttachments(root.draftConvId);
        root.draftConvId = ZaloClient.currentConversationId;
        root.restoreAttachments(root.draftConvId);
        root.loadingDraft = true;
        ZaloClient.composer.resetPreedit();
        msgInput.text = root.draftConvId.length > 0 ? ZaloClient.draftFor(root.draftConvId) : "";
        msgInput.cursorPosition = msgInput.text.length;
        ZaloClient.composer.clearFormatting(0, 0);
        ZaloClient.restoreDraftMentions(root.draftConvId);
        root.loadingDraft = false;
    }

    property string flashMsgId: ""
    property string pendingJumpMsgId: ""
    function jumpToMessage(msgId: string, cliMsgId: string): bool {
        ZaloClient.revealMessage(msgId);
        let row = ZaloClient.messageModel.rowOfMessage(msgId);
        if (row < 0 && cliMsgId.length > 0) {
            ZaloClient.revealMessage(cliMsgId);
            row = ZaloClient.messageModel.rowOfMessage(cliMsgId);
        }
        if (row < 0) {
            // Not cached locally (e.g. missed while offline) — ask Zalo's
            // servers for that message and retry the jump when it arrives.
            if (msgId.length > 0 && root.pendingJumpMsgId !== msgId) {
                root.pendingJumpMsgId = msgId;
                ZaloClient.fetchMessageById(msgId, ZaloClient.currentConversationId);
                ZaloClient.showNotice(I18n.t("Đang tải tin nhắn từ máy chủ Zalo…",
                                             "Fetching the message from Zalo's servers…"));
            }
            return false;
        }
        root.pendingJumpMsgId = "";
        chatMessageList.list.stickToBottom = false;
        root.revealMessageAtRow(row);
        root.flashMessage(ZaloClient.messageModel.messageIdAt(row) || msgId);
        return true;
    }
    function flashMessage(msgId: string): void {
        root.flashMsgId = "";
        root.flashMsgId = msgId;
        flashTimer.restart();
    }
    Timer { id: flashTimer; interval: 900; onTriggered: root.flashMsgId = "" }
    property string foundMsgId: ""
    function revealSearchResult(msgId: string): void {
        if (root.jumpToMessage(msgId, "")) root.foundMsgId = ZaloClient.messageModel.messageIdAt(ZaloClient.messageModel.rowOfMessage(msgId)) || msgId;
    }

    function revealMessageAtRow(row: int): void {
        root.revealMessageAttempt(row, 0);
    }
    function revealMessageAttempt(row: int, attempt: int): void {
        if (row < 0 || row >= chatMessageList.list.count) return;
        const item = chatMessageList.list.itemAtIndex(row);
        if (!item) {
            if (attempt >= 5) return;
            chatMessageList.list.positionViewAtIndex(row, ListView.Center);
            Qt.callLater(() => root.revealMessageAttempt(row, attempt + 1));
            return;
        }
        const overlayTop = (chatMessageList.pinBarItem.visible ? chatMessageList.pinBarItem.height + 12 : 0) + (root.showInChatSearch ? 42 + 12 : 0) + 12;
        const visibleHeight = Math.max(0, chatMessageList.list.height - overlayTop - chatMessageList.list.bottomMargin);
        const offset = Math.min(Math.max(0, (visibleHeight - item.height) / 2), visibleHeight / 3);
        const minY = chatMessageList.list.originY - chatMessageList.list.topMargin;
        const maxY = Math.max(minY, chatMessageList.list.originY + chatMessageList.list.contentHeight + chatMessageList.list.bottomMargin
                                    - chatMessageList.list.height);
        chatMessageList.list.contentY = Math.max(minY, Math.min(item.y - overlayTop - offset, maxY));
        if (attempt < 2) Qt.callLater(() => root.revealMessageAttempt(row, attempt + 1));
    }

    function revealReactionTarget(msgId: string): bool {
        ZaloClient.revealMessage(msgId);
        const row = ZaloClient.messageModel.rowOfMessage(msgId);
        ZaloClient.markReactionsSeen(msgId);
        if (row < 0) return false;
        chatMessageList.list.stickToBottom = false;
        root.revealMessageAtRow(row);
        root.flashMessage(msgId);
        return true;
    }
    function goToNextUnreadReaction(): void {
        for (let attempt = 0; attempt < 20; ++attempt) {
            const id = ZaloClient.nextUnreadReactionMsgId();
            if (id.length === 0 || root.revealReactionTarget(id)) return;
        }
    }
    Connections {
        target: ZaloClient.messageSearch
        function onCountChanged(): void {
            if (ZaloClient.messageSearch.count === 0) root.foundMsgId = "";
        }
    }
    Connections {
        target: ZaloClient
        function onReactionJumpRequested(msgId: string): void {
            root.revealReactionTarget(msgId);
        }
    }

    function jumpToBottom(): void {
        chatMessageList.list.stickToBottom = true;
        chatMessageList.list.scrollToEnd();
        root.newBelow = 0;
    }

    Component.onDestruction: {
        if (draftSaveTimer.running && root.draftConvId.length > 0) ZaloClient.saveComposerDraft(root.draftConvId, msgInput.text);
        root.parkAttachments(root.draftConvId);
    }

    ListModel {
        id: draftModel
    }
    readonly property var draftAttachmentsModel: draftModel

    function addDraftAttachment(item: var): void {
        if (!item || !item.url) return;
        const targetUrl = "" + item.url;
        for (let i = 0; i < draftAttachmentsModel.count; ++i) {
            if (draftAttachmentsModel.get(i).url === targetUrl) return;
        }
        draftAttachmentsModel.append({
            "url": targetUrl,
            "name": "" + (item.name || ""),
            "isImage": !!item.isImage,
            "isVideo": !!item.isVideo,
            "fileSize": Number(item.size || 0)
        });
    }

    function addDraftFile(fileUrlOrPath: string): void {
        if (!fileUrlOrPath || fileUrlOrPath.length === 0) return;
        const info = ZaloClient.fileInfoForUrl(fileUrlOrPath);
        if (info && info.url) root.addDraftAttachment(info);
    }

    function removeDraftAttachment(idx: int): void {
        if (idx >= 0 && idx < draftAttachmentsModel.count) {
            draftAttachmentsModel.remove(idx);
        }
    }

    function composerComposedText(): string {
        const t = msgInput.text;
        const pre = msgInput.preeditText;
        if (!pre || pre.length === 0) return t;
        const pos = Math.max(0, Math.min(msgInput.cursorPosition, t.length));
        return t.substring(0, pos) + pre + t.substring(pos);
    }

    function handleComposerSubmit(): void {
        if (root.suggestItems.length > 0) {
            root.acceptSuggestion(root.suggestIndex);
            return;
        }
        root.sendComposer();
    }

    function handleComposerReturn(event: var): void {
        event.accepted = true;
        ZaloClient.composer.flushPreedit();
        if (event.modifiers & Qt.ShiftModifier) {
            msgInput.insert(msgInput.cursorPosition, "\n");
            return;
        }
        root.handleComposerSubmit();
    }

    function sendComposer(): void {
        ZaloClient.composer.flushPreedit();
        const text = msgInput.text;
        const trimmed = text.trim();
        const attCount = draftAttachmentsModel.count;
        if (trimmed === "" && attCount === 0) return;

        const mentions = ZaloClient.currentConversationIsGroup
            ? ZaloClient.currentMembersOnly(ZaloClient.currentConversationId, ZaloClient.composer.mentionsFor(text)) : [];
        if (attCount > 0) {
            const urls = [];
            for (let i = 0; i < attCount; ++i) urls.push(draftAttachmentsModel.get(i).url);
            if (!ZaloClient.canSendFiles(urls)) return;
            const hasText = trimmed.length > 0;
            if (attCount === 1 && hasText && draftAttachmentsModel.get(0).isImage) {
                ZaloClient.sendFile(draftAttachmentsModel.get(0).url, text, mentions);
            } else {
                if (hasText) {
                    ZaloClient.sendComposedMessage(text, mentions, ZaloClient.composer.styles());
                }
                const urls = [];
                for (let i = 0; i < attCount; ++i) urls.push(draftAttachmentsModel.get(i).url);
                ZaloClient.sendPhotoAlbum(urls);
            }
            draftAttachmentsModel.clear();
        } else {
            ZaloClient.sendComposedMessage(text, mentions, ZaloClient.composer.styles());
        }
        ZaloClient.composer.resetPreedit();
        msgInput.text = "";
        ZaloClient.composer.clearMentions();
        ZaloClient.composer.clearFormatting(0, 0);
        root.closeSuggestions();
    }
    // First members for the header face stack (mock-up: faces + "+N").
    property var headerMembers: []
    function refreshHeaderMembers(): void {
        root.headerMembers = ZaloClient.currentConversationIsGroup
            ? ZaloClient.groupMembers(ZaloClient.currentConversationId) : [];
    }
    Component.onCompleted: {
        root.refreshHeaderMembers();
        if (ZaloClient.currentConversationId !== "") root.swapDraft();
    }
    property string suggestMode: ""
    property int suggestStart: -1
    property var suggestItems: []
    property int suggestIndex: 0
    property string lastSuggestText: ""
    property int lastSuggestCursor: -1

    function foldText(t: string): string {
        return t.toLowerCase().normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/đ/g, "d");
    }

    function closeSuggestions(): void {
        if (root.suggestMode === "" && root.suggestItems.length === 0 && root.suggestStart < 0) return;
        root.suggestMode = "";
        root.suggestItems = [];
        root.suggestStart = -1;
        root.suggestIndex = 0;
        root.lastSuggestText = "";
        root.lastSuggestCursor = -1;
    }

    function updateSuggestions(): void {
        const composed = root.composerComposedText();
        const curPos = msgInput.cursorPosition + (msgInput.preeditText ? msgInput.preeditText.length : 0);
        if (composed === root.lastSuggestText && curPos === root.lastSuggestCursor) return;
        root.lastSuggestText = composed;
        root.lastSuggestCursor = curPos;
        const before = composed.substring(0, curPos);
        const mention = ZaloClient.currentConversationIsGroup ? before.match(/(^|\s)@([^\s@]{0,30})$/) : null;
        if (mention) {
            const q = root.foldText(mention[2]);
            const items = [];
            if (q.length === 0 || root.foldText("all").startsWith(q) || root.foldText("tất cả").startsWith(q)) {
                items.push({ uid: "-1", name: "All", insertName: "All", avatar: "",
                             hint: I18n.t("Báo cho cả nhóm", "Notify everyone") });
            }
            const members = ZaloClient.groupMembers(ZaloClient.currentConversationId);
            for (let i = 0; i < members.length && items.length < 50; ++i) {
                const m = members[i];
                // Never fall back to the private alias as the inserted mention
                // text: the label is sent on the wire and would leak the alias.
                const realName = (m.realName !== undefined && m.realName !== null) ? m.realName : "";
                if (m.isMe || !m.name || m.name.length === 0 || realName.length === 0) continue;
                const memberFolded = (m.foldedName !== undefined && m.foldedName !== null) ? m.foldedName : root.foldText(m.name);
                if (q.length > 0 && memberFolded.indexOf(q) < 0
                        && (realName === m.name || root.foldText(realName).indexOf(q) < 0)) continue;
                items.push({ uid: m.id, name: m.name, insertName: realName, avatar: m.avatar,
                             hint: realName === m.name ? "" : realName });
            }
            root.suggestMode = "mention";
            root.suggestStart = before.length - mention[2].length - 1;
            root.suggestItems = items;
            root.suggestIndex = 0;
            return;
        }
        // Discord-style :shortcode autocomplete (typing ":" then letters).
        const emoji = before.match(/(^|\s):([A-Za-z0-9_+\-]{1,30})$/);
        if (emoji) {
            const items = ZaloClient.emojis.suggest(emoji[2], 8, ZaloClient.appLanguage);
            if (items.length > 0) {
                root.suggestMode = "emoji";
                root.suggestStart = before.length - emoji[2].length - 1;
                root.suggestItems = items;
                root.suggestIndex = 0;
                return;
            }
        }
        const quick = before.match(/^\/(\S{0,30})$/);
        if (quick && ZaloClient.quickMessages.length > 0) {
            const q = root.foldText(quick[1]);
            const list = ZaloClient.quickMessages;
            const items = [];
            for (let i = 0; i < list.length && items.length < 8; ++i) {
                if (q.length === 0 || root.foldText(list[i].keyword).startsWith(q))
                    items.push({ keyword: list[i].keyword, text: list[i].text, preview: String(list[i].text).replace(/\s+/g, " ").trim() });
            }
            root.suggestMode = "quick";
            root.suggestStart = 0;
            root.suggestItems = items;
            root.suggestIndex = 0;
            return;
        }
        root.closeSuggestions();
    }

    function acceptSuggestion(index: int): void {
        if (index < 0 || index >= root.suggestItems.length) return;
        const item = root.suggestItems[index];
        const t = root.composerComposedText();
        const cursor = msgInput.cursorPosition + (msgInput.preeditText ? msgInput.preeditText.length : 0);
        const mode = root.suggestMode;
        const start = root.suggestStart;
        ZaloClient.composer.resetPreedit();
        const end = cursor - Math.max(0, t.length - ZaloClient.composer.plainLength());
        if (mode === "mention") {
            const insertName = item.insertName || item.name || "";
            const name = insertName.trim().replace(/\s+/g, " ");
            if (!ZaloClient.composer.insertMention(item.uid, name, start, end)) {
                root.closeSuggestions();
                return;
            }
            const newPos = start + 1 + name.length + 1;
            Qt.callLater(() => {
                msgInput.cursorPosition = newPos;
            });
        } else if (mode === "quick") {
            ZaloClient.composer.replaceRange(0, ZaloClient.composer.plainLength(), item.text);
            msgInput.cursorPosition = msgInput.text.length;
        } else if (mode === "emoji") {
            const glyph = item.glyph || "";
            ZaloClient.composer.replaceRange(start, end, glyph + " ");
            const newPos = start + glyph.length + 1;
            Qt.callLater(() => { msgInput.cursorPosition = newPos; });
        }
        root.closeSuggestions();
    }

    function openViewer(msgId: string): void {
        const list = ZaloClient.messageModel.mediaItems();
        let start = 0;
        for (let i = 0; i < list.length; ++i) {
            if (list[i].msgId === msgId) { start = i; break; }
        }
        ImageViewerState.show(list, start);
    }

    function dateLabel(ts: real): string {
        if (!ts || ts < 946684800000) return "";
        const d = new Date(ts);
        const today = new Date();
        today.setHours(0, 0, 0, 0);
        const day = new Date(d);
        day.setHours(0, 0, 0, 0);
        const diff = Math.round((today - day) / 86400000);
        const hm = Qt.formatTime(d, "HH:mm");
        if (diff === 0) return hm + " " + I18n.t("Hôm nay", "Today");
        if (diff === 1) return hm + " " + I18n.t("Hôm qua", "Yesterday");
        return hm + " " + Qt.formatDate(d, "dd/MM/yyyy");
    }

    function fullTimestamp(ts: real, fallback: string): string {
        if (ts && ts >= 946684800000) {
            const d = new Date(ts);
            return Qt.formatTime(d, "HH:mm:ss") + " " + Qt.formatDate(d, "dd/MM/yyyy");
        }
        return fallback || "";
    }

    function fileSizeText(bytes: real): string {
        if (!bytes || bytes <= 0) return I18n.t("Tệp đính kèm", "Attachment");
        if (bytes < 1024) return bytes + " B";
        if (bytes < 1048576) return (bytes / 1024).toFixed(1) + " KB";
        if (bytes < 1073741824) return (bytes / 1048576).toFixed(1) + " MB";
        return (bytes / 1073741824).toFixed(2) + " GB";
    }

    function fileColor(ext: string): color {
        if (["doc", "docx"].indexOf(ext) >= 0) return "#2B579A";
        if (["xls", "xlsx", "csv"].indexOf(ext) >= 0) return "#217346";
        if (["ppt", "pptx"].indexOf(ext) >= 0) return "#D24726";
        if (ext === "pdf") return "#E2574C";
        if (["gif", "jpg", "jpeg", "png", "svg", "webp"].indexOf(ext) >= 0) return "#2E9E6B";
        if (["zip", "rar", "7z", "tar", "gz"].indexOf(ext) >= 0) return "#8E6E53";
        if (["m4a", "mp4", "mov", "avi", "mkv"].indexOf(ext) >= 0) return "#7E57C2";
        if (["mp3", "mpg", "wav", "flac"].indexOf(ext) >= 0) return "#EC407A";
        if (["txt", "log", "md"].indexOf(ext) >= 0) return "#607D8B";
        return "#8A94A6";
    }

    function statusLabel(status: string): string {
        if (status === "sending") return I18n.t("Đang gửi", "Sending");
        if (status === "seen") return I18n.t("Đã xem", "Seen");
        if (status === "failed") return I18n.t("Gửi lỗi", "Failed");
        return I18n.t("Đã gửi", "Sent");
    }

    function seenTooltipText(seenUids: var): string {
        if (!seenUids || seenUids.length === 0) return "";
        const names = [];
        for (let i = 0; i < seenUids.length; ++i) {
            const uid = seenUids[i];
            const name = ZaloClient.displayNameOf(uid);
            names.push(name && name.length > 0 ? name : uid);
        }
        return I18n.t("Đã xem: ", "Seen by: ") + names.join(", ");
    }

    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("chat.find")
        enabled: root.visible
        onActivated: root.openSearch()
    }
    function stepReply(direction: int): void {
        const id = ZaloClient.stepReplyTarget(direction);
        if (id.length > 0) {
            const row = ZaloClient.messageModel.rowOfMessage(id);
            if (row >= 0) {
                chatMessageList.list.stickToBottom = false;
                root.revealMessageAtRow(row);
                root.flashMsgId = ZaloClient.messageModel.data(ZaloClient.messageModel.index(row, 0), 257) || id;
                flashTimer.restart();
            }
        } else if (direction > 0) {
            chatMessageList.list.scrollToEnd();
        }
        msgInput.forceActiveFocus();
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("composer.replyPrevious")
        enabled: root.visible && chatComposer.visible && !mainWindow.anyModalOpen
        onActivated: root.stepReply(-1)
    }
    Shortcut {
        sequences: ZaloClient.shortcuts.keySequences("composer.replyNext")
        enabled: root.visible && chatComposer.visible && !mainWindow.anyModalOpen && ZaloClient.replyTarget.id !== undefined
        onActivated: root.stepReply(1)
    }
    Shortcut {
        sequence: "Esc"
        enabled: root.visible && !mainWindow.anyModalOpen && !ImageViewerState.open
                 && (root.selectionMode || root.showInChatSearch || ZaloClient.replyTarget.id !== undefined)
        onActivated: root.handleEscape()
    }
    Connections {
        target: ZaloClient
        function onRevealRequested(msgId: string): void { Qt.callLater(root.revealSearchResult, msgId); }
        function onSwipeBackRequested(): void { root.compactBack(); }
        function onMessageFetchFinished(msgId: string, ok: bool): void {
            if (msgId !== root.pendingJumpMsgId) return;
            root.pendingJumpMsgId = "";
            if (ok) Qt.callLater(() => root.jumpToMessage(msgId, ""));
            else ZaloClient.showNotice(I18n.t("Không tìm thấy tin nhắn này trên máy chủ Zalo.",
                                              "This message could not be found on Zalo's servers."));
        }
        function onCurrentConversationChanged(): void {
            root.refreshHeaderMembers();
            root.foundMsgId = "";
            if (ZaloClient.currentConversationId.length > 0 && ZaloClient.currentConversationId === root.draftConvId) return;
            root.closeSearch();
            root.exitSelection();
            root.closeSuggestions();
            root.swapDraft();
            root.newBelow = 0;
            chatMessageList.pinBarItem.expanded = false;
            root.convSwitchAt = Date.now();
            const markerRow = ZaloClient.messageModel.unreadMarkerRow();
            const anchorId = markerRow < 0 ? ZaloClient.scrollAnchor(ZaloClient.currentConversationId) : "";
            const anchorRow = anchorId.length > 0 ? ZaloClient.messageModel.rowOfMessage(anchorId) : -1;
            const ml = chatMessageList.list;
            ml.stickToBottom = markerRow < 0 && anchorRow < 0;
            ml.endReached = false;
            if (markerRow >= 0) Qt.callLater(() => ml.positionViewAtIndex(markerRow, ListView.Beginning));
            else if (anchorRow >= 0) Qt.callLater(() => ml.positionViewAtIndex(anchorRow, ListView.Beginning));
            else Qt.callLater(root.followEnd);
        }
        function onNavigationTabChanged(): void {
            if (ZaloClient.currentNavigationTab !== "messages" || root.draftConvId.length === 0) return;
            const d = ZaloClient.draftFor(root.draftConvId);
            if (d !== msgInput.text) {
                root.loadingDraft = true;
                msgInput.text = d;
                msgInput.cursorPosition = msgInput.text.length;
                ZaloClient.composer.clearFormatting(0, 0);
                ZaloClient.restoreDraftMentions(root.draftConvId);
                root.loadingDraft = false;
            }
        }
        function onGroupMembersChanged(groupId: string) {
            if (groupId === ZaloClient.currentConversationId) root.refreshHeaderMembers();
            if (root.suggestMode === "mention" && groupId === ZaloClient.currentConversationId) {
                root.lastSuggestText = "";
                root.lastSuggestCursor = -1;
                root.updateSuggestions();
            }
        }
        function onClipboardAttachmentsReady(items: var): void {
            if (!items) return;
            for (let i = 0; i < items.length; ++i) root.addDraftAttachment(items[i]);
        }
    }

    Connections {
        target: ZaloClient.composer
        function onSubmitRequested() { root.handleComposerSubmit(); }
    }

    function insertAtSelection(text: string): void {
        const start = Math.min(msgInput.selectionStart, msgInput.selectionEnd);
        const end = Math.max(msgInput.selectionStart, msgInput.selectionEnd);
        if (end > start) msgInput.remove(start, end);
        msgInput.insert(start, text);
        msgInput.cursorPosition = start + text.length;
        msgInput.forceActiveFocus();
    }

    function insertEmojiAtSelection(emoji: string): void {
        const start = Math.min(msgInput.selectionStart, msgInput.selectionEnd);
        const end = Math.max(msgInput.selectionStart, msgInput.selectionEnd);
        if (end > start) msgInput.remove(start, end);
        let text = emoji;
        // Zalo's ASCII emoticon codes need spaces so they render as emoji.
        if (/^[\x21-\x7e]+$/.test(emoji)) {
            const before = start > 0 ? msgInput.getText(start - 1, start) : "";
            const after = msgInput.getText(start, start + 1);
            if (before.length > 0 && !/\s/.test(before)) text = " " + text;
            if (after.length === 0 || !/\s/.test(after)) text = text + " ";
        }
        msgInput.insert(start, text);
        msgInput.cursorPosition = start + text.length;
        msgInput.forceActiveFocus();
    }

    function applyStyle(st: string): void {
        if (!ZaloClient.composer.apply(st, msgInput.selectionStart, msgInput.selectionEnd))
            ZaloClient.showNotice(I18n.t("Chọn đoạn chữ cần định dạng", "Select the text to format"));
        msgInput.forceActiveFocus();
    }

    function toggleList(st: string): void {
        ZaloClient.composer.toggleList(st, msgInput.selectionStart, msgInput.selectionEnd);
        msgInput.forceActiveFocus();
    }

    function changeIndent(delta: int): void {
        ZaloClient.composer.changeIndent(delta, msgInput.selectionStart, msgInput.selectionEnd);
        msgInput.forceActiveFocus();
    }

    function clearFormatting(): void {
        ZaloClient.composer.clearFormatting(msgInput.selectionStart, msgInput.selectionEnd);
        msgInput.forceActiveFocus();
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        ColumnLayout {
            id: chatColumn
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            ChatHeader {
                id: chatHeader
                Layout.fillWidth: true
                chat: root
            }

            ChatMessageList {
                id: chatMessageList
                Layout.fillWidth: true
                Layout.fillHeight: true
                chat: root
            }

        Rectangle {
            Layout.fillWidth: true
            visible: ZaloClient.scheduledMessages.length > 0
            implicitHeight: schedCol.implicitHeight + 12
            color: Theme.surface
            ColumnLayout {
                id: schedCol
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: 14
                spacing: 2
                Repeater {
                    model: ZaloClient.scheduledMessages
                    RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 8
                        ZIcon { name: "reminder"; size: 14; color: modelData.state === "failed" ? Theme.badgeRed : Theme.zaloBlue }
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.Normal
                            color: Theme.surfaceText
                            textFormat: Text.PlainText
                            text: (modelData.state === "failed" ? I18n.t("Gửi lỗi · ", "Failed · ")
                                   : modelData.state === "sending" ? I18n.t("Đang gửi · ", "Sending · ")
                                   : modelData.state === "waiting" ? I18n.t("Đang chờ mạng · ", "Waiting for network · ") : "")
                                  + Qt.formatDateTime(new Date(modelData.sendAt), "HH:mm dd/MM") + " — " + modelData.text
                        }
                        Text {
                            textFormat: Text.PlainText
                            visible: modelData.state === "failed"
                            text: I18n.t("Gửi lại", "Resend")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.zaloBlue
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.retryScheduledMessage(modelData.id)
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            visible: modelData.state !== "sending"
                            text: I18n.t("Huỷ", "Cancel")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.zaloBlue
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.cancelScheduledMessage(modelData.id)
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            visible: ZaloClient.replyTarget.id !== undefined
            implicitHeight: 48
            color: Theme.surface
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 12
                spacing: 8
                Rectangle { Layout.preferredWidth: 3; Layout.fillHeight: true; Layout.topMargin: 8; Layout.bottomMargin: 8; color: Theme.zaloBlue }
                ZIcon { name: "reply"; size: 16; color: Theme.zaloBlue }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                            text: I18n.t("Trả lời ", "Replying to ") + (ZaloClient.replyTarget.senderName || "")
                        }
                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            color: Theme.surfaceVariantText
                            textFormat: Text.PlainText
                            text: ZaloClient.replyTarget.text || ""
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (ZaloClient.replyTarget.id)
                                root.jumpToMessage(ZaloClient.replyTarget.id, "");
                        }
                    }
                }
                Rectangle {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    radius: Theme.shapeLarge
                    color: cancelReplyMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                    ZIcon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.surfaceVariantText }
                    MouseArea {
                        id: cancelReplyMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: I18n.t("Hủy trả lời", "Cancel reply")
                        onClicked: ZaloClient.clearReplyTarget()
                    }
                }
            }
        }

        Rectangle {
            id: draftAttachmentsBar
            Layout.fillWidth: true
            visible: draftAttachmentsModel.count > 0 && ZaloClient.composerLockReason.length === 0
            implicitHeight: 76
            color: Theme.surface

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 8

                Text {
                    textFormat: Text.PlainText
                    text: I18n.t("Đính kèm:", "Attachments:") + " (" + draftAttachmentsModel.count + ")"
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    color: Theme.surfaceVariantText
                }

                ListView {
                    id: draftList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    orientation: ListView.Horizontal
                    spacing: 8
                    clip: true
                    model: draftAttachmentsModel
                    delegate: Rectangle {
                        id: draftChip
                        required property string url
                        required property string name
                        required property bool isImage
                        required property bool isVideo
                        required property int index
                        width: draftChip.isImage ? 56 : Math.min(180, draftNameText.implicitWidth + 48)
                        height: 56
                        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                        radius: Theme.shapeSmall
                        color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)
                        border.color: Theme.outlineVariant
                        border.width: 1
                        clip: true

                        Image {
                            visible: draftChip.isImage
                            anchors.fill: parent
                            source: draftChip.isImage ? draftChip.url : ""
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            sourceSize.width: 112
                            sourceSize.height: 112
                        }

                        RowLayout {
                            visible: !draftChip.isImage
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 24
                            spacing: 8
                            ZIcon {
                                name: draftChip.isVideo ? "camera" : "file"
                                size: 18
                                color: Theme.zaloBlue
                            }
                            Text {
                                id: draftNameText
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: draftChip.name
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                color: Theme.surfaceText
                                elide: Text.ElideMiddle
                            }
                        }

                        Rectangle {
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: 2
                            width: 18
                            height: 18
                            radius: 9
                            color: removeDraftMouse.containsMouse ? "#D32F2F" : "#99000000"
                            ZIcon { anchors.centerIn: parent; name: "close"; size: 10; color: "#FFFFFF" }
                            MouseArea {
                                id: removeDraftMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Xóa tệp đính kèm", "Remove attachment")
                                onClicked: root.removeDraftAttachment(draftChip.index)
                            }
                        }
                    }
                }

                ZButton {
                    variant: "danger"
                    text: I18n.t("Xóa hết", "Clear all")
                    onClicked: draftAttachmentsModel.clear()
                }
            }
        }

        Rectangle {
            id: blockedBanner
            objectName: "blockedBanner"
            visible: ZaloClient.currentConversationBlocked && ZaloClient.composerLockReason.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: blockedRow.implicitHeight + 16
            color: Theme.stateLayer(Theme.surfaceText, Theme.stateHover)

            RowLayout {
                id: blockedRow
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12
                ZIcon { name: "lock"; size: 16; color: Theme.surfaceVariantText }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: I18n.t("Bạn đã chặn người này. Người này sẽ không thể trả lời tin nhắn của bạn",
                                 "You blocked this person. They can't reply to your messages")
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    color: Theme.surfaceText
                }
                ZButton {
                    variant: "secondary"
                    text: I18n.t("Bỏ chặn", "Unblock")
                    onClicked: ZaloClient.unblockUser(ZaloClient.currentConversationId)
                }
            }
        }

        Rectangle {
            id: composerLockBar
            objectName: "composerLockBar"
            visible: ZaloClient.composerLockReason.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 64
            color: Theme.surface

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12
                ZIcon { name: "lock"; size: 16; color: Theme.surfaceVariantText }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: ZaloClient.composerLockReason
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    color: Theme.surfaceVariantText
                }
                ZButton {
                    visible: ZaloClient.composerLockDeletable
                    variant: "danger"
                    text: I18n.t("Xoá trò chuyện", "Delete conversation")
                    onClicked: ZaloClient.deleteConversationWithUndo(ZaloClient.currentConversationId)
                }
            }
        }

        Rectangle {
            id: selectionBar
            objectName: "selectionBar"
            visible: root.selectionMode
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            color: ThemeManager.surfaceColor
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 1; color: ThemeManager.dividerColor }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8
                ZIconButton {
                    iconName: "close"
                    iconSize: 16
                    tooltip: I18n.t("Thoát chế độ chọn", "Exit selection")
                    onClicked: root.exitSelection()
                }
                Text {
                    Layout.fillWidth: true
                    text: I18n.t("Đã chọn %1", "%1 selected").arg(root.selectedIds.length)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBodyLarge
                    font.weight: Font.DemiBold
                    color: ThemeManager.textColor
                }
                ZIconButton {
                    objectName: "selectionCopyButton"
                    enabled: root.selectedIds.length > 0
                    iconName: "copy"
                    tooltip: I18n.t("Sao chép", "Copy")
                    onClicked: {
                        if (ZaloClient.copyMessages(root.selectedIds).length > 0) ZaloClient.showNotice(I18n.t("Đã sao chép", "Copied"));
                        root.exitSelection();
                    }
                }
                ZIconButton {
                    objectName: "selectionForwardButton"
                    enabled: root.selectedIds.length > 0
                    iconName: "forward"
                    tooltip: I18n.t("Chuyển tiếp", "Forward")
                    onClicked: {
                        ZaloClient.openForwardModalMulti(root.selectedIds);
                        root.exitSelection();
                    }
                }
                ZIconButton {
                    objectName: "selectionDeleteButton"
                    enabled: root.selectedIds.length > 0
                    iconName: "trash"
                    tooltip: I18n.t("Xóa ở phía tôi", "Delete for me")
                    onClicked: deleteSelectedDialog.open()
                }
            }
        }

        ChatComposer {
            id: chatComposer
            chat: root
            visible: !root.selectionMode
        }
    }

    Item {
        objectName: "conversationInfoSlot"
        visible: ZaloClient.showConversationInfo && !root.infoOverlay
        Layout.fillHeight: true
        Layout.preferredWidth: visible ? root.infoPanelWidth : 0
    }
    }

    ChatOverlays {
        id: chatOverlays
        anchors.fill: parent
        chat: root
    }

    ZConfirmDialog {
        id: deleteSelectedDialog
        objectName: "deleteSelectedDialog"
        danger: true
        title: I18n.t("Xóa %1 tin nhắn ở phía bạn?", "Delete %1 messages for you?").arg(root.selectedIds.length)
        okText: I18n.t("Xóa", "Delete")
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: I18n.t("Người khác vẫn thấy các tin nhắn này.", "Other people still see these messages.")
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            color: ThemeManager.textColor
        }
        onAccepted: {
            ZaloClient.deleteMessagesForMe(root.selectedIds);
            root.exitSelection();
        }
    }

    MouseArea {
        objectName: "compactBackArea"
        anchors.fill: parent
        z: 100
        acceptedButtons: Qt.BackButton
        onClicked: root.compactBack()
    }
}
