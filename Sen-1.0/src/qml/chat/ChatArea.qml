pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Templates as T
import Sen
import "../widgets/MediaSource.js" as MediaSource

Rectangle {
    id: root
    readonly property bool windowShowing: Window.window ? (Window.window.visible && Window.window.visibility !== Window.Minimized) : true
    objectName: "chatArea"
    color: Theme.panel
    radius: Theme.shapeExtraLarge
    border.color: Theme.pondBorder
    border.width: 1
    clip: true

    property bool showInChatSearch: false
    property bool isFormattingActive: false
    property bool composerExtrasOpen: false
    property bool isEditorExpanded: false
    onIsFormattingActiveChanged: {
        if (messageList.stickToBottom || messageList.distanceToEnd < 48) {
            Qt.callLater(root.followEnd);
        }
    }
    onIsEditorExpandedChanged: {
        if (messageList.stickToBottom || messageList.distanceToEnd < 48) {
            Qt.callLater(root.followEnd);
        }
    }
    function followEnd(): void {
        if (messageList && typeof messageList.scrollToEnd === "function") messageList.scrollToEnd();
    }
    function followEndIfSticky(): void {
        if (messageList && messageList.stickToBottom) root.followEnd();
    }
    // Dropped files wait here until the user confirms sending them.
    property var dropPendingUrls: []
    function stageDroppedFiles(urls: var): void {
        const list = [];
        for (let i = 0; i < urls.length; ++i) list.push(String(urls[i]));
        if (list.length === 0) return;
        root.dropPendingUrls = list;
        dropConfirmDialog.open();
    }
    function dropFileName(urlText: string): string {
        let p = urlText.replace(/^file:\/\//, "");
        try { p = decodeURIComponent(p); } catch (e) { }
        const parts = p.split("/");
        return parts.length > 0 ? parts[parts.length - 1] : p;
    }
    function formatFileSize(bytes: real): string {
        if (!bytes || bytes <= 0) return "0 B";
        if (bytes < 1048576) return (bytes / 1024).toFixed(1) + " KB";
        if (bytes < 1073741824) return (bytes / 1048576).toFixed(1) + " MB";
        return (bytes / 1073741824).toFixed(2) + " GB";
    }
    readonly property int infoPanelWidth: Math.min(280, width)
    // The info/Shared panel docks only on wide chat areas; below this it
    // overlays the chat instead of squeezing the message list.
    readonly property bool infoOverlay: ZaloClient.showConversationInfo && width < 760
    readonly property int composerLineHeight: Math.ceil(composerMetrics.height)
    readonly property real composerMinTextHeight: composerLineHeight * 3 + 16
    readonly property real composerMaxTextHeight: composerLineHeight * 8 + 16
    FontMetrics { id: composerMetrics; font.family: Theme.fontFamily; font.pixelSize: 14 }
    property list<string> searchHits: []
    property int searchCursor: -1
    readonly property string searchFocusId: root.searchCursor >= 0 && root.searchCursor < root.searchHits.length
                                            ? root.searchHits[root.searchCursor] : ""

    function showSearchHit(): void {
        const id = root.searchFocusId;
        if (id.length === 0 || !ZaloClient.revealMessage(id)) return;
        messageList.stickToBottom = false;
        root.revealMessageAtRow(ZaloClient.messageModel.rowOfMessage(id));
    }
    property var menuMessage: ({})

    function runSearch(): void {
        const pre = inChatSearchInput.preeditText;
        const pos = Math.max(0, Math.min(inChatSearchInput.cursorPosition, inChatSearchInput.text.length));
        const q = (pre && pre.length > 0)
                  ? inChatSearchInput.text.substring(0, pos) + pre + inChatSearchInput.text.substring(pos)
                  : inChatSearchInput.text;
        root.searchHits = ZaloClient.searchConversationMessages(q);
        root.searchCursor = root.searchHits.length > 0 ? root.searchHits.length - 1 : -1;
        root.showSearchHit();
    }

    function stepSearch(delta: int): void {
        if (root.searchHits.length === 0) return;
        root.searchCursor = (root.searchCursor + delta + root.searchHits.length) % root.searchHits.length;
        root.showSearchHit();
    }

    function openSearch(): void {
        root.showInChatSearch = true;
        inChatSearchInput.forceActiveFocus();
        inChatSearchInput.selectAll();
    }

    function closeSearch(): void {
        inChatSearchInput.text = "";
        root.searchHits = [];
        root.searchCursor = -1;
        root.showInChatSearch = false;
    }

    function handleEscape(): bool {
        if (root.showInChatSearch) { root.closeSearch(); return true; }
        if (ZaloClient.replyTarget.id !== undefined) { ZaloClient.clearReplyTarget(); return true; }
        return false;
    }

    property string reactionMsgId: ""
    property var reactionInfo: ({ total: 0, known: false, groups: [], people: [] })
    property string reactionTab: ""
    function openReactionDetails(msgId: string, anchor: Item): void {
        root.reactionMsgId = msgId;
        root.reactionTab = "";
        root.reactionInfo = ZaloClient.reactionDetails(msgId);
        reactionPopup.originItem = anchor;
        reactionPopup.open();
    }

    property list<string> seenDetailsUids: []
    function openSeenDetails(uids: list<string>): void {
        root.seenDetailsUids = uids || [];
        seenPopup.open();
    }

    function openHeaderTarget(): void {
        if (!ZaloClient.currentConversationIsGroup) ZaloClient.viewProfile(ZaloClient.currentConversationId);
        else ZaloClient.toggleConversationInfo();
    }

    function placePopup(menu: Popup, px: real, py: real): void {
        const w = Math.max(menu.width, menu.implicitWidth);
        const h = Math.max(menu.height, menu.implicitHeight);
        const x = px + w > root.width - 8 ? px - w : px;
        const y = py + h > root.height - 8 ? py - h : py;
        menu.x = Math.max(8, Math.min(x, root.width - w - 8));
        menu.y = Math.max(8, Math.min(y, root.height - h - 8));
        menu.originPoint = Qt.point(px, py);
    }

    function openMessageMenu(item: Item, msg: var, mx: real, my: real): void {
        root.menuMessage = msg;
        const p = root.mapFromItem(item, mx, my);
        root.placePopup(messageMenu, p.x, p.y);
        messageMenu.open();
    }

    property string draftConvId: ""
    property bool loadingDraft: false
    property int newBelow: 0

    Timer {
        id: draftSaveTimer
        interval: 400
        onTriggered: if (root.draftConvId.length > 0) ZaloClient.setDraft(root.draftConvId, msgInput.text)
    }

    function swapDraft(): void {
        draftSaveTimer.stop();
        if (root.draftConvId.length > 0) ZaloClient.setDraft(root.draftConvId, msgInput.text);
        root.draftConvId = ZaloClient.currentConversationId;
        root.loadingDraft = true;
        ZaloClient.composer.resetPreedit();
        msgInput.text = root.draftConvId.length > 0 ? ZaloClient.draftFor(root.draftConvId) : "";
        msgInput.cursorPosition = msgInput.text.length;
        ZaloClient.composer.clearFormatting(0, 0);
        root.loadingDraft = false;
    }

    property string flashMsgId: ""
    property string pendingJumpMsgId: ""
    function jumpToMessage(msgId: string, cliMsgId: string): bool {
        ZaloClient.revealMessage(msgId);
        let row = ZaloClient.messageModel.rowOfMessage(msgId);
        if (row < 0 && cliMsgId.length > 0) row = ZaloClient.messageModel.rowOfMessage(cliMsgId);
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
        messageList.stickToBottom = false;
        root.revealMessageAtRow(row);
        root.flashMsgId = ZaloClient.messageModel.data(ZaloClient.messageModel.index(row, 0), 257) || msgId;
        flashTimer.restart();
        return true;
    }
    Timer { id: flashTimer; interval: 1600; onTriggered: root.flashMsgId = "" }

    function revealMessageAtRow(row: int): void {
        root.revealMessageAttempt(row, 0);
    }
    function revealMessageAttempt(row: int, attempt: int): void {
        if (row < 0 || row >= messageList.count) return;
        const item = messageList.itemAtIndex(row);
        if (!item) {
            if (attempt >= 5) return;
            messageList.positionViewAtIndex(row, ListView.Center);
            Qt.callLater(() => root.revealMessageAttempt(row, attempt + 1));
            return;
        }
        const overlayTop = (pinBar.visible ? pinBar.height + 12 : 0) + (root.showInChatSearch ? 42 + 12 : 0) + 12;
        const visibleHeight = Math.max(0, messageList.height - overlayTop - messageList.bottomMargin);
        const offset = Math.min(Math.max(0, (visibleHeight - item.height) / 2), visibleHeight / 3);
        const minY = messageList.originY - messageList.topMargin;
        const maxY = Math.max(minY, messageList.originY + messageList.contentHeight + messageList.bottomMargin
                                    - messageList.height);
        messageList.contentY = Math.max(minY, Math.min(item.y - overlayTop - offset, maxY));
        if (attempt < 2) Qt.callLater(() => root.revealMessageAttempt(row, attempt + 1));
    }

    function revealReactionTarget(msgId: string): bool {
        ZaloClient.revealMessage(msgId);
        const row = ZaloClient.messageModel.rowOfMessage(msgId);
        ZaloClient.markReactionsSeen(msgId);
        if (row < 0) return false;
        messageList.stickToBottom = false;
        root.revealMessageAtRow(row);
        root.flashMsgId = msgId;
        flashTimer.restart();
        return true;
    }
    function goToNextUnreadReaction(): void {
        for (let attempt = 0; attempt < 20; ++attempt) {
            const id = ZaloClient.nextUnreadReactionMsgId();
            if (id.length === 0 || root.revealReactionTarget(id)) return;
        }
    }
    Connections {
        target: ZaloClient
        function onReactionJumpRequested(msgId: string): void {
            root.revealReactionTarget(msgId);
        }
    }

    function jumpToBottom(): void {
        messageList.stickToBottom = true;
        messageList.scrollToEnd();
        root.newBelow = 0;
    }

    Component.onDestruction: {
        if (draftSaveTimer.running && root.draftConvId.length > 0) ZaloClient.setDraft(root.draftConvId, msgInput.text);
    }

    ListModel {
        id: draftAttachmentsModel
    }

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

        if (attCount > 0) {
            const hasText = trimmed.length > 0;
            if (attCount === 1 && hasText && draftAttachmentsModel.get(0).isImage) {
                ZaloClient.sendFile(draftAttachmentsModel.get(0).url, trimmed);
            } else {
                if (hasText) {
                    const mentions = ZaloClient.currentConversationIsGroup ? root.collectMentions(text) : [];
                    ZaloClient.sendComposedMessage(text, mentions, ZaloClient.composer.styles());
                }
                for (let i = 0; i < attCount; ++i) {
                    ZaloClient.sendFile(draftAttachmentsModel.get(i).url, "");
                }
            }
            draftAttachmentsModel.clear();
        } else {
            const mentions = ZaloClient.currentConversationIsGroup ? root.collectMentions(text) : [];
            ZaloClient.sendComposedMessage(text, mentions, ZaloClient.composer.styles());
        }
        ZaloClient.composer.resetPreedit();
        msgInput.text = "";
        ZaloClient.composer.clearFormatting(0, 0);
        root.mentionPicks = [];
        root.closeSuggestions();
    }

    property var mentionPicks: []
    // First members for the header face stack (mock-up: faces + "+N").
    property var headerMembers: []
    function refreshHeaderMembers(): void {
        root.headerMembers = ZaloClient.currentConversationIsGroup
            ? ZaloClient.groupMembers(ZaloClient.currentConversationId) : [];
    }
    Component.onCompleted: root.refreshHeaderMembers()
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
                items.push({ uid: "-1", name: "All", avatar: "", hint: I18n.t("Báo cho cả nhóm", "Notify everyone") });
            }
            const members = ZaloClient.groupMembers(ZaloClient.currentConversationId);
            for (let i = 0; i < members.length && items.length < 8; ++i) {
                const m = members[i];
                if (m.isMe || m.name.length === 0) continue;
                const memberFolded = (m.foldedName !== undefined && m.foldedName !== null) ? m.foldedName : root.foldText(m.name);
                if (q.length === 0 || memberFolded.indexOf(q) >= 0) {
                    items.push({ uid: m.id, name: m.name, avatar: m.avatar, hint: "" });
                }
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
                if (q.length === 0 || root.foldText(list[i].keyword).startsWith(q)) items.push(list[i]);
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
        ZaloClient.composer.resetPreedit();
        if (root.suggestMode === "mention") {
            const label = "@" + item.name;
            const newPos = root.suggestStart + label.length + 1;
            msgInput.text = t.substring(0, root.suggestStart) + label + " " + t.substring(cursor);
            Qt.callLater(() => {
                msgInput.cursorPosition = newPos;
            });
            const picks = root.mentionPicks.slice();
            picks.push({ uid: item.uid, label: label });
            root.mentionPicks = picks;
        } else if (root.suggestMode === "quick") {
            msgInput.text = item.text;
            msgInput.cursorPosition = msgInput.text.length;
        } else if (root.suggestMode === "emoji") {
            const glyph = item.glyph || "";
            const newPos = root.suggestStart + glyph.length + 1;
            msgInput.text = t.substring(0, root.suggestStart) + glyph + " " + t.substring(cursor);
            Qt.callLater(() => { msgInput.cursorPosition = newPos; });
        }
        root.closeSuggestions();
    }

    function collectMentions(text: string): var {
        const out = [];
        const used = {};
        for (let i = 0; i < root.mentionPicks.length; ++i) {
            const pick = root.mentionPicks[i];
            let from = 0;
            while (true) {
                const pos = text.indexOf(pick.label, from);
                if (pos < 0) break;
                if (!used[pos]) {
                    used[pos] = true;
                    out.push({ uid: pick.uid, pos: pos, len: pick.label.length });
                    break;
                }
                from = pos + 1;
            }
        }
        return out;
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
    Shortcut {
        sequence: "Esc"
        enabled: root.visible && (root.showInChatSearch || ZaloClient.replyTarget.id !== undefined)
        onActivated: root.handleEscape()
    }
    Connections {
        target: ZaloClient
        function onRevealRequested(msgId: string): void { Qt.callLater(() => root.jumpToMessage(msgId, "")); }
        function onMessageFetchFinished(msgId: string, ok: bool): void {
            if (msgId !== root.pendingJumpMsgId) return;
            root.pendingJumpMsgId = "";
            if (ok) Qt.callLater(() => root.jumpToMessage(msgId, ""));
            else ZaloClient.showNotice(I18n.t("Không tìm thấy tin nhắn này trên máy chủ Zalo.",
                                              "This message could not be found on Zalo's servers."));
        }
        function onCurrentConversationChanged(): void {
            root.refreshHeaderMembers();
            if (ZaloClient.currentConversationId.length > 0 && ZaloClient.currentConversationId === root.draftConvId) return;
            root.closeSearch();
            root.mentionPicks = [];
            root.closeSuggestions();
            draftAttachmentsModel.clear();
            root.swapDraft();
            root.newBelow = 0;
            pinBar.expanded = false;
            const markerRow = ZaloClient.messageModel.unreadMarkerRow();
            messageList.stickToBottom = markerRow < 0;
            messageList.endReached = false;
            if (markerRow >= 0) Qt.callLater(() => messageList.positionViewAtIndex(markerRow, ListView.Beginning));
        }
        function onNavigationTabChanged(): void {
            if (ZaloClient.currentNavigationTab !== "messages" || root.draftConvId.length === 0) return;
            const d = ZaloClient.draftFor(root.draftConvId);
            if (d !== msgInput.text) {
                root.loadingDraft = true;
                msgInput.text = d;
                msgInput.cursorPosition = msgInput.text.length;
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

            Rectangle {
                Layout.fillWidth: true
                height: 56
                color: Theme.panel

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 16
                    spacing: 8

                    Rectangle {
                        visible: mainWindow.isCompactMode
                        width: 32
                        height: 32
                        radius: Theme.shapeLarge
                        color: btnBackMouse.pressed ? Theme.secondaryContainer :
                               (btnBackMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                        scale: btnBackMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                        Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                        ZIcon {
                            anchors.centerIn: parent
                            name: "arrow_left"
                            size: 16
                            color: Theme.surfaceText
                        }

                        MouseArea {
                            id: btnBackMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.openWelcomeScreen()
                            ToolTip.visible: containsMouse
                            ToolTip.text: I18n.t("Quay lại danh sách hội thoại", "Back to conversations")
                        }
                    }

                    ZAvatar {
                        id: headerAvatar
                        size: 40
                        avatarUrl: ZaloClient.currentConversationAvatar
                        name: ZaloClient.currentConversationName
                        isOnline: ZaloClient.currentConversationIsOnline
                        isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(ZaloClient.currentConversationId)
                        presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(ZaloClient.currentConversationId) : ""
                        isGroup: ZaloClient.currentConversationIsGroup
                        isVerified: ZaloClient.currentConversationIsOfficial || ZaloClient.currentConversationIsCloud
                        memberCount: ZaloClient.currentConversationMemberCount
                        memberAvatars: ZaloClient.currentConversationIsGroup ? ZaloClient.groupComposite(ZaloClient.currentConversationId, ZaloClient.currentConversationMemberCount) : []
                        showStatusDot: !ZaloClient.currentConversationIsGroup && !ZaloClient.currentConversationIsOfficial && !ZaloClient.currentConversationIsCloud

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Xem thông tin hội thoại", "View conversation info")
                            onClicked: root.openHeaderTarget()
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.maximumWidth: Number.POSITIVE_INFINITY
                        spacing: 2

                        Text {
                            text: ZaloClient.currentConversationName.length > 0
                                  ? ZaloClient.currentConversationName
                                  : I18n.t("Người dùng Zalo", "Zalo user")
                            textFormat: Text.PlainText
                            font.family: Theme.fontFamily
                            font.weight: Font.Medium
                            font.pixelSize: 14
                            color: Theme.surfaceText
                            font.underline: headerNameMouse.containsMouse
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            Layout.maximumWidth: implicitWidth

                            MouseArea {
                                id: headerNameMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.openHeaderTarget()
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            visible: !ZaloClient.currentConversationIsCloud && (ZaloClient.currentConversationIsGroup || ZaloClient.currentConversationIsOnline
                                     || ZaloClient.currentConversationStatus.length > 0 || ZaloClient.currentConversationHasPresence)

                            Rectangle {
                                visible: !ZaloClient.currentConversationIsGroup && ZaloClient.currentConversationIsOnline
                                width: 7
                                height: 7
                                radius: 3.5
                                color: Theme.onlineGreen
                            }

                            Text {
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: {
                                    if (ZaloClient.currentConversationIsCloud) return "";
                                    if (ZaloClient.currentConversationIsGroup) {
                                        if (ZaloClient.currentConversationMemberCount <= 0) return I18n.t("Nhóm", "Group");
                                        let label = ZaloClient.currentConversationMemberCount + I18n.t(" thành viên", " members");
                                        const online = ZaloClient.presenceRevision >= 0
                                                       ? ZaloClient.onlineMemberCount(ZaloClient.currentConversationId) : 0;
                                        if (online > 0) label += I18n.t(" · %1 đang hoạt động", " · %1 online").arg(online);
                                        return label;
                                    }
                                    if (ZaloClient.currentConversationIsOnline) {
                                        return I18n.t("Đang hoạt động", "Active now");
                                    }
                                    if (ZaloClient.currentConversationStatus.length > 0) return ZaloClient.currentConversationStatus;
                                    return ZaloClient.currentConversationHasPresence ? I18n.t("Truy cập gần đây", "Recently active") : "";
                                }
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                color: (!ZaloClient.currentConversationIsGroup && ZaloClient.currentConversationIsOnline)
                                       ? Theme.onlineGreen
                                       : Theme.surfaceVariantText
                                font.underline: ZaloClient.currentConversationIsGroup && memberCountMouse.containsMouse
                                MouseArea {
                                    id: memberCountMouse
                                    anchors.fill: parent
                                    enabled: ZaloClient.currentConversationIsGroup
                                    hoverEnabled: true
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: ZaloClient.showConversationInfo = true
                                }
                            }
                        }
                    }

                    RowLayout {
                        objectName: "memberFaces"
                        visible: ZaloClient.currentConversationIsGroup && root.headerMembers.length > 0
                        spacing: 4

                        Repeater {
                            model: root.headerMembers.slice(0, 3)
                            delegate: ZAvatar {
                                required property var modelData
                                size: 28
                                avatarUrl: modelData.avatar || ""
                                name: modelData.name || ""
                                isOnline: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserOnline(modelData.id || "")
                                isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(modelData.id || "")
                                showStatusDot: false
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: ZaloClient.showConversationInfo = true
                                }
                            }
                        }

                        Rectangle {
                            visible: Math.max(ZaloClient.currentConversationMemberCount, root.headerMembers.length) > 3
                            width: 28
                            height: 28
                            radius: Theme.shapeSmall
                            color: Theme.surfaceHigh
                            Text {
                                objectName: "memberFacesMore"
                                anchors.centerIn: parent
                                text: "+" + (Math.max(ZaloClient.currentConversationMemberCount, root.headerMembers.length) - 3)
                                font.family: Theme.fontFamily
                                font.pixelSize: 11
                                color: Theme.surfaceVariantText
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: ZaloClient.showConversationInfo = true
                            }
                        }

                    }

                    RowLayout {
                        spacing: 4

                        Rectangle {
                            visible: ZaloClient.currentConversationCanCreateGroup
                            width: 32
                            height: 32
                            radius: Theme.shapeLarge
                            color: addMemMouse.pressed ? Theme.secondaryContainer :
                                   (addMemMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                            scale: addMemMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                            ZIcon {
                                anchors.centerIn: parent
                                name: "user_add"
                                size: 20
                                color: Theme.surfaceText
                            }

                            MouseArea {
                                id: addMemMouse
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: ZaloClient.currentConversationIsGroup
                                              ? I18n.t("Thêm thành viên vào nhóm", "Add member to group")
                                              : I18n.t("Tạo nhóm với người này", "Create group with this person")
                                onClicked: ZaloClient.currentConversationIsGroup ? ZaloClient.groupAdmin.openManage(ZaloClient.currentConversationId) : ZaloClient.openCreateGroup()
                            }
                        }

                        Rectangle {
                            width: 32
                            height: 32
                            radius: Theme.shapeLarge
                            color: (root.showInChatSearch || searchMouse.containsMouse) ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            scale: searchMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                            ZIcon {
                                anchors.centerIn: parent
                                name: "search"
                                size: 18
                                color: root.showInChatSearch ? Theme.zaloBlue : Theme.surfaceText
                            }

                            MouseArea {
                                id: searchMouse
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Tìm kiếm trong tin nhắn", "Search messages")
                                onClicked: root.showInChatSearch ? root.closeSearch() : root.openSearch()
                            }
                        }

                        Rectangle {
                            visible: ZaloClient.currentConversationCanCall
                            width: 32
                            height: 32
                            radius: Theme.shapeLarge
                            color: voiceMouse.pressed ? Theme.secondaryContainer :
                                   (voiceMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                            scale: voiceMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                            ZIcon {
                                anchors.centerIn: parent
                                name: "phone"
                                size: 18
                                color: Theme.surfaceText
                            }

                            MouseArea {
                                id: voiceMouse
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: ZaloClient.currentConversationIsGroup
                                              ? I18n.t("Cuộc gọi thoại nhóm", "Group voice call")
                                              : I18n.t("Cuộc gọi thoại", "Voice call")
                                onClicked: {
                                    if (ZaloClient.currentConversationIsGroup) ZaloClient.startGroupCall(false);
                                    else ZaloClient.startVoiceCall();
                                }
                            }
                        }

                        Rectangle {
                            visible: ZaloClient.currentConversationCanCall
                            width: 32
                            height: 32
                            radius: Theme.shapeLarge
                            color: videoMouse.pressed ? Theme.secondaryContainer :
                                   (videoMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor)
                            scale: videoMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                            ZIcon {
                                anchors.centerIn: parent
                                name: "video"
                                size: 18
                                color: Theme.surfaceText
                            }

                            MouseArea {
                                id: videoMouse
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: ZaloClient.currentConversationIsGroup
                                              ? I18n.t("Cuộc gọi video nhóm", "Group video call")
                                              : I18n.t("Cuộc gọi video", "Video call")
                                onClicked: {
                                    if (ZaloClient.currentConversationIsGroup) ZaloClient.startGroupCall(true);
                                    else ZaloClient.startVideoCall();
                                }
                            }
                        }

                        Rectangle {
                            width: 32
                            height: 32
                            radius: Theme.shapeLarge
                            color: (ZaloClient.showConversationInfo || infoMouse.containsMouse) ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            scale: infoMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                            ZIcon {
                                anchors.centerIn: parent
                                name: "sidebar_panel"
                                size: 18
                                color: ZaloClient.showConversationInfo ? Theme.zaloBlue : Theme.surfaceText
                            }

                            MouseArea {
                                id: infoMouse
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Thông tin hội thoại", "Conversation info")
                                onClicked: ZaloClient.toggleConversationInfo()
                            }
                        }
                    }
                }
            }

            Rectangle {
                visible: root.showInChatSearch
                Layout.fillWidth: true
                height: 42
                color: Theme.surface

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 8

                    ZIcon { name: "search"; size: 16; color: Theme.zaloBlue }

                    TextInput {
                        id: inChatSearchInput
                        Layout.fillWidth: true
                        color: Theme.surfaceText
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        clip: true

                        onTextChanged: searchDebounce.restart()
                        onPreeditTextChanged: searchDebounce.restart()
                        Keys.onReturnPressed: function(event) {
                            event.accepted = true;
                            Qt.inputMethod.commit();
                            root.stepSearch((event.modifiers & Qt.ShiftModifier) ? 1 : -1);
                        }
                        Keys.onEnterPressed: function(event) {
                            event.accepted = true;
                            Qt.inputMethod.commit();
                            root.stepSearch((event.modifiers & Qt.ShiftModifier) ? 1 : -1);
                        }
                        Keys.onEscapePressed: root.closeSearch()
                        Timer { id: searchDebounce; interval: 200; onTriggered: root.runSearch() }

                        Text {
                            text: I18n.t("Tìm tin nhắn trong cuộc trò chuyện (không cần dấu)...",
                                         "Search messages in this conversation...")
                            color: Theme.surfaceVariantText
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            visible: !inChatSearchInput.text && !inChatSearchInput.preeditText && !inChatSearchInput.activeFocus
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    Text {
                        visible: inChatSearchInput.text.trim().length > 0 || inChatSearchInput.preeditText.trim().length > 0
                        text: root.searchHits.length === 0
                              ? I18n.t("Không có kết quả trong tin đã tải", "No results in loaded messages")
                              : (root.searchHits.length - root.searchCursor) + "/" + root.searchHits.length
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: root.searchHits.length === 0 ? Theme.surfaceVariantText : Theme.zaloBlue
                    }

                    Repeater {
                        model: [ { icon: "arrow_up", step: -1, vi: "Kết quả trước", en: "Previous result" },
                                 { icon: "arrow_down", step: 1, vi: "Kết quả sau", en: "Next result" } ]
                        Rectangle {
                            id: searchStepBtn
                            required property var modelData
                            visible: root.searchHits.length > 1
                            width: 24
                            height: 24
                            radius: Theme.shapeLarge
                            color: stepMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: searchStepBtn.modelData.icon; size: 14; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: stepMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 400
                                ToolTip.text: I18n.t(searchStepBtn.modelData.vi, searchStepBtn.modelData.en)
                                onClicked: root.stepSearch(searchStepBtn.modelData.step)
                            }
                        }
                    }

                    Rectangle {
                        width: 24
                        height: 24
                        radius: Theme.shapeLarge
                        color: closeSearchMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor

                        ZIcon {
                            anchors.centerIn: parent
                            name: "close"
                            size: 14
                            color: Theme.surfaceVariantText
                        }

                        MouseArea {
                            id: closeSearchMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: I18n.t("Đóng tìm kiếm", "Close search")
                            onClicked: root.closeSearch()
                        }
                    }
                }
            }

        Rectangle {
            visible: ZaloClient.antiPeeking
            Layout.fillWidth: true
            implicitHeight: 32
            color: Theme.zaloBlueLight
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 12
                spacing: 8
                ZIcon { name: "eye_off"; size: 16; color: Theme.zaloBlueTonalText }
                Text {
                    Layout.fillWidth: true
                    readonly property string shortcutKey: ZaloClient.shortcuts.keys("privacy.antiPeeking")[0] || "Ctrl+Shift+H"
                    text: I18n.t("Đang bật chống nhìn lén · rê chuột vào tin nhắn để xem (%1 để tắt)",
                                 "Anti-peeking is on · hover a message to read it (%1 to turn off)").arg(shortcutKey)
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    color: Theme.zaloBlueTonalText
                }
                Text {
                    text: I18n.t("Tắt", "Turn off")
                    font.family: Theme.fontFamily
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    font.underline: offMouse.containsMouse
                    color: Theme.zaloBlueTonalText
                    MouseArea {
                        id: offMouse
                        anchors.fill: parent
                        anchors.margins: -6
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: ZaloClient.setAntiPeeking(false)
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            Item {
                anchors.centerIn: parent
                visible: messageList.count === 0 && !ZaloClient.isLoadingHistory
                width: Math.min(parent.width - 40, 360)
                height: emptyCol.implicitHeight

                ColumnLayout {
                    id: emptyCol
                    anchors.centerIn: parent
                    spacing: 12

                    ZAvatar {
                        Layout.alignment: Qt.AlignHCenter
                        size: 72
                        avatarUrl: ZaloClient.currentConversationAvatar
                        name: ZaloClient.currentConversationName
                        isOnline: ZaloClient.currentConversationIsOnline
                        isInactive: ZaloClient.presenceRevision >= 0 && ZaloClient.isUserInactive(ZaloClient.currentConversationId)
                        presencePlatform: ZaloClient.presenceRevision >= 0 ? ZaloClient.onlinePlatform(ZaloClient.currentConversationId) : ""
                        isGroup: ZaloClient.currentConversationIsGroup
                        memberCount: ZaloClient.currentConversationMemberCount
                        memberAvatars: ZaloClient.currentConversationIsGroup ? ZaloClient.groupComposite(ZaloClient.currentConversationId, ZaloClient.currentConversationMemberCount) : []
                        showStatusDot: false
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: ZaloClient.currentConversationName
                        font.family: Theme.fontFamily
                        font.weight: Font.Medium
                        font.pixelSize: 16
                        color: Theme.surfaceText
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: "Chưa có tin nhắn nào trong cuộc trò chuyện này."
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }

                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        width: 140
                        height: 36
                        radius: Theme.shapeControl
                        color: helloBtnMouse.containsMouse ? Theme.zaloBlueHover : Theme.zaloBlue

                        Text {
                            anchors.centerIn: parent
                            text: I18n.t("Gửi lời chào", "Say hello")
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: Theme.primaryText
                        }

                        MouseArea {
                            id: helloBtnMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                ZaloClient.sendMessage("👋 Xin chào!");
                            }
                        }
                    }

                    ZButton {
                        Layout.alignment: Qt.AlignHCenter
                        visible: ZaloClient.currentConversationIsGroup
                                 && !ZaloClient.currentConversationIsCloud
                                 && !ZaloClient.isLoadingHistory
                                 && ZaloClient.mobileSyncState !== 4
                        variant: "tonal"
                        text: I18n.t("Đồng bộ tin nhắn từ điện thoại", "Sync messages from phone")
                        onClicked: ZaloClient.acceptSyncPrompt()
                    }
                }
            }

            DropArea {
                id: dropArea
                anchors.fill: parent
                z: 50
                keys: ["text/uri-list"]
                onDropped: function(drop) {
                    const urls = [];
                    for (let i = 0; i < drop.urls.length; ++i) urls.push(drop.urls[i].toString());
                    root.stageDroppedFiles(urls);
                    drop.acceptProposedAction();
                }
                Rectangle {
                    visible: dropArea.containsDrag
                    anchors.fill: parent
                    anchors.margins: 8
                    radius: Theme.shapeMedium
                    color: Theme.dropOverlay
                    opacity: 0.95
                    border.width: 2
                    border.color: Theme.zaloBlue
                    Text {
                        anchors.centerIn: parent
                        text: I18n.t("Thả tệp vào đây để xem lại trước khi gửi", "Drop files here to review before sending")
                        font.family: Theme.fontFamily
                        font.pixelSize: 16
                        font.weight: Font.Medium
                        color: Theme.zaloBlue
                    }
                }
            }

            ZConfirmDialog {
                id: dropConfirmDialog
                objectName: "dropConfirmDialog"
                title: I18n.t("Gửi tệp đã thả?", "Send dropped files?")
                okText: I18n.t("Gửi", "Send")
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: I18n.t("Các tệp sau sẽ được gửi trong cuộc trò chuyện này.",
                                     "These files will be sent in this conversation.")
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        color: Theme.surfaceVariantText
                    }
                    Repeater {
                        model: root.dropPendingUrls
                        delegate: Text {
                            required property var modelData
                            Layout.fillWidth: true
                            text: "•  " + root.dropFileName(String(modelData))
                            elide: Text.ElideMiddle
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            color: Theme.surfaceText
                        }
                    }
                }
                onAccepted: {
                    const urls = root.dropPendingUrls;
                    root.dropPendingUrls = [];
                    for (let i = 0; i < urls.length; ++i) ZaloClient.sendFile(String(urls[i]));
                }
                onRejected: root.dropPendingUrls = []
                // No onClosed clear: accept() closes before emitting accepted().
            }

            Image {
                id: bgImage
                parent: messageList.parent
                z: -1
                anchors.fill: messageList
                clip: true
                visible: status === Image.Ready && ZaloClient.currentConversationBackground.length > 0
                opacity: ZaloClient.chatBackgroundOpacity
                source: ZaloClient.currentConversationBackground.length > 0
                        ? "image://cover/" + encodeURIComponent(ZaloClient.currentConversationBackground) : ""
                sourceSize.width: 96
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                smooth: true
            }

            ChatJumpDownButton {
                id: jumpDownButton
                parent: messageList.parent
                z: 10
                anchors.right: messageList.right
                anchors.bottom: messageList.bottom
                anchors.rightMargin: 16
                anchors.bottomMargin: 14
                newCount: root.newBelow
                shown: messageList.count > 0 && messageList.distanceToEnd > Math.max(160, messageList.height * 0.35)
                onClicked: root.jumpToBottom()
            }

            ChatReactionJumpButton {
                parent: messageList.parent
                z: 10
                anchors.right: messageList.right
                anchors.bottom: messageList.bottom
                anchors.rightMargin: 16
                anchors.bottomMargin: jumpDownButton.shown ? 14 + jumpDownButton.height + 18 : 14
                count: ZaloClient.currentUnreadReactionCount
                emoji: ZaloClient.currentUnreadReactionIcon
                shown: messageList.count > 0 && ZaloClient.currentUnreadReactionCount > 0
                onClicked: root.goToNextUnreadReaction()
            }

            Rectangle {
                id: pinBar
                objectName: "pinBar"
                parent: messageList.parent
                z: 11
                visible: ZaloClient.pins.pins.length > 0
                property bool expanded: false
                readonly property var topPin: ZaloClient.pins.pins.length > 0 ? ZaloClient.pins.pins[0] : ({})
                anchors.top: messageList.top
                anchors.topMargin: 12
                anchors.left: messageList.left
                anchors.leftMargin: 12
                anchors.right: messageList.right
                anchors.rightMargin: 12
                height: 44
                radius: Theme.shapeMedium
                color: Theme.raised
                onVisibleChanged: if (!visible) expanded = false
                PinTopicRow {
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.right: pinBarActions.left
                    anchors.top: parent.top
                    anchors.topMargin: 2
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 2
                    topic: pinBar.topPin
                    hoverable: false
                    showMore: false
                    onActivated: root.openPinDetail(pinBar.topPin.id || "")
                }
                RowLayout {
                    id: pinBarActions
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Rectangle {
                        visible: ZaloClient.pins.pins.length > 1
                        Layout.preferredHeight: 26
                        Layout.preferredWidth: pinMoreLabel.implicitWidth + 34
                        radius: 4
                        border.color: Theme.outlineVariant
                        color: pinMoreMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                        Text {
                            id: pinMoreLabel
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: I18n.t("+%1 ghim", "+%1 pins").arg(ZaloClient.pins.pins.length - 1)
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.Normal
                            color: Theme.surfaceText
                        }
                        ZIcon {
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            name: "chevron_down"
                            size: 16
                            color: Theme.surfaceVariantText
                        }
                        MouseArea {
                            id: pinMoreMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: pinBar.expanded = true
                        }
                    }
                    PinMoreButton {
                        id: pinBarMore
                        tip: I18n.t("Tùy chọn ghim", "Pinned options")
                        onClicked: root.openPinMenu(pinBar.topPin, 0, pinBarMore)
                    }
                }
            }

            Rectangle {
                id: pinOverlay
                parent: messageList.parent
                z: 12
                anchors.fill: messageList
                visible: pinBar.visible && pinBar.expanded
                color: Qt.rgba(0, 0, 0, ThemeManager.isDarkMode ? 0.5 : 0.3)
                focus: visible
                onVisibleChanged: if (visible) forceActiveFocus()
                Keys.onEscapePressed: pinBar.expanded = false
                MouseArea {
                    anchors.fill: parent
                    onClicked: pinBar.expanded = false
                    onWheel: function(wheel) { wheel.accepted = true }
                }
                Rectangle {
                    id: pinPanel
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: Math.min(44 + pinPanelList.contentHeight + 8, parent.height * 0.7)
                    color: Theme.surface
                    MouseArea { anchors.fill: parent }
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.bottomMargin: 8
                        spacing: 0
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.leftMargin: 16
                            Layout.rightMargin: 12
                            Text {
                                Layout.fillWidth: true
                                text: I18n.t("Danh sách ghim (%1)", "Pinboard (%1)").arg(ZaloClient.pins.pins.length)
                                font.family: Theme.fontFamily
                                font.pixelSize: 14
                                font.weight: Font.Medium
                                color: Theme.surfaceText
                            }
                            Rectangle {
                                Layout.preferredHeight: 28
                                Layout.preferredWidth: pinCollapseLabel.implicitWidth + 36
                                radius: 4
                                color: pinCollapseMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                                Text {
                                    id: pinCollapseLabel
                                    anchors.left: parent.left
                                    anchors.leftMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: I18n.t("Thu gọn", "Collapse")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 13
                                    font.weight: Font.Normal
                                    color: Theme.surfaceText
                                }
                                ZIcon {
                                    anchors.right: parent.right
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "chevron_down"
                                    rotation: 180
                                    size: 16
                                    color: Theme.surfaceVariantText
                                }
                                MouseArea {
                                    id: pinCollapseMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: pinBar.expanded = false
                                }
                            }
                        }
                        ListView {
                            id: pinPanelList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: ZaloClient.pins.pins
                            delegate: PinTopicRow {
                                id: pinPanelRow
                                required property var modelData
                                required property int index
                                width: pinPanelList.width
                                height: 56
                                topic: pinPanelRow.modelData
                                onActivated: root.openPinDetail(pinPanelRow.modelData.id || "")
                                onMoreClicked: function(anchorItem) {
                                    root.openPinMenu(pinPanelRow.modelData, pinPanelRow.index, anchorItem);
                                }
                            }
                        }
                    }
                }
            }

            ListView {
                id: messageList
                objectName: "messageList"
                anchors.fill: parent
                clip: true
                model: ZaloClient.messageModel
                reuseItems: true
                cacheBuffer: 280
                // No list spacing: each row carries its own top/bottom padding
                // so grouped messages can sit tight (see ChatMessageRow height).
                spacing: 0
                topMargin: pinBar.visible ? 16 + 56 : 16
                bottomMargin: 20

                ScrollBar.vertical: ScrollBar {
                    id: verticalScrollBar
                    objectName: "messageScrollBar"
                    policy: ScrollBar.AsNeeded
                }

                property bool autoScrolling: false
                property int lastCount: 0
                property int freshFrom: -1
                property int freshTo: -1
                property int freshRevision: 0
                function isFreshRow(i): bool {
                    return freshRevision > 0 && freshFrom >= 0 && i >= freshFrom && i <= freshTo;
                }
                function clearFresh(): void {
                    freshFrom = -1;
                    freshTo = -1;
                    freshRevision++;
                }
                function scrollToEnd(): void {
                    messageList.autoScrolling = true;
                    messageList.positionViewAtEnd();
                    const end = messageList.originY + messageList.contentHeight + messageList.bottomMargin - messageList.height;
                    if (end > messageList.contentY) messageList.contentY = end;
                    messageList.autoScrolling = false;
                    messageList.stickToBottom = true;
                    messageList.endReached = true;
                }

                property bool stickToBottom: true
                property bool endReached: false
                property int countBeforeReset: 0
                readonly property real distanceToEnd: Math.max(0, originY + contentHeight + bottomMargin - height - contentY)
                property real lastContentY: 0
                property bool resetting: false
                onContentYChanged: {
                    const previous = lastContentY;
                    lastContentY = contentY;
                    if (autoScrolling || resetting || count === 0) return;
                    const distance = Math.max(0, originY + contentHeight + bottomMargin - height - contentY);
                    if (distance <= 2) endReached = true;
                    if (contentY < previous - 0.5 && distance > 2 && endReached) stickToBottom = false;
                    else if (distance <= 2 || (contentY > previous + 0.5 && distance < 48)) stickToBottom = true;
                }
                onAtYEndChanged: if (atYEnd) root.newBelow = 0
                onCountChanged: {
                    const now = count;
                    const previous = lastCount;
                    lastCount = now;
                    if (now < previous) clearFresh();
                    else if (!resetting && previous > 0 && now > previous && stickToBottom && now - previous <= 24) {
                        freshFrom = previous;
                        freshTo = now - 1;
                        freshRevision++;
                        freshTimer.restart();
                    }
                    if (stickToBottom) Qt.callLater(root.followEndIfSticky);
                }
                Timer {
                    id: freshTimer
                    interval: Theme.motionStandard + 140
                    repeat: false
                    onTriggered: messageList.clearFresh()
                }
                onContentHeightChanged: {
                    if (stickToBottom && !moving) Qt.callLater(root.followEndIfSticky);
                }
                onHeightChanged: {
                    if (stickToBottom || distanceToEnd < 48) {
                        messageList.scrollToEnd();
                    }
                }
                onAtYBeginningChanged: {
                    if (atYBeginning && count > 0 && !stickToBottom && !ZaloClient.isLoadingHistory
                            && !ZaloClient.historyExhausted) {
                        ZaloClient.loadOlderMessages();
                    }
                }
                Connections {
                    target: ZaloClient.messageModel
                    function onIncomingAppended(count: int) {
                        if (!messageList.stickToBottom) root.newBelow += count;
                    }
                    function onUnreadMarkerChanged(row: int) {
                        if (row < 0) return;
                        messageList.stickToBottom = false;
                        Qt.callLater(() => messageList.positionViewAtIndex(row, ListView.Beginning));
                    }
                    function onModelAboutToBeReset() {
                        messageList.countBeforeReset = messageList.count;
                        messageList.resetting = true;
                    }
                    function onModelReset() {
                        Qt.callLater(() => { messageList.resetting = false; });
                        const added = messageList.count - messageList.countBeforeReset;
                        if (!messageList.stickToBottom && added > 0 && messageList.countBeforeReset > 0) {
                            Qt.callLater(() => messageList.positionViewAtIndex(added, ListView.Beginning));
                        }
                    }
                }

                header: Item {
                    width: messageList.width
                    height: ZaloClient.isLoadingHistory ? Math.max(36, historyPlaceholder.implicitHeight) : 0
                    LotusBloom {
                        anchors.centerIn: parent
                        width: 24
                        height: 24
                        visible: ZaloClient.isLoadingHistory && !historyPlaceholder.slow
                        running: visible && root.visible && root.windowShowing
                    }
                    ZDelayedLoading {
                        id: historyPlaceholder
                        objectName: "historyPlaceholder"
                        anchors.top: parent.top
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(parent.width - 48, 560)
                        loading: ZaloClient.isLoadingHistory
                        skeletonRows: 3
                    }
                }

                delegate: ChatMessageRow {
                    listWidth: messageList.width
                    searchFocusId: root.searchFocusId
                    flashMsgId: root.flashMsgId
                    fresh: messageList.freshRevision > 0 && messageList.isFreshRow(index)
                    onFocusComposerRequested: msgInput.forceActiveFocus()
                    onOpenMessageMenuRequested: (item, msg, mx, my) => root.openMessageMenu(item, msg, mx, my)
                    onOpenReactionDetailsRequested: (msgId, anchor) => root.openReactionDetails(msgId, anchor)
                    onOpenSeenDetailsRequested: (uids) => root.openSeenDetails(uids)
                    onOpenViewerRequested: (msgId) => root.openViewer(msgId)
                    onJumpToMessageRequested: (msgId, cliMsgId) => root.jumpToMessage(msgId, cliMsgId)
                }
            }

            Rectangle {
                id: typingIndicatorPill
                objectName: "typingPill"
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.leftMargin: 16
                anchors.bottomMargin: 3
                implicitWidth: typingRow.implicitWidth + 20
                width: implicitWidth
                height: 22
                radius: 11
                color: Theme.surface
                border.color: Theme.outlineVariant
                border.width: 1
                z: 10

                readonly property bool isPartnerTyping: ZaloClient.currentConversationIsTyping
                visible: opacity > 0
                opacity: isPartnerTyping ? 1.0 : 0.0
                Behavior on opacity { NumberAnimation { duration: 180 } }

                RowLayout {
                    id: typingRow
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 12
                    spacing: 4

                    Row {
                        spacing: 4
                        Layout.alignment: Qt.AlignVCenter

                        Repeater {
                            model: 3
                            Rectangle {
                                id: dot
                                required property int index
                                readonly property int dotIndex: index
                                width: 4
                                height: 4
                                radius: 2
                                color: Theme.zaloBlue

                            }
                        }
                    }

                    Text {
                        text: ZaloClient.currentConversationStatus.length > 0 ? ZaloClient.currentConversationStatus : I18n.t("Đang soạn tin...", "Typing...")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        font.italic: true
                        color: Theme.zaloBlue
                    }
                }
            }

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
                            text: (modelData.state === "failed" ? I18n.t("Gửi lỗi · ", "Failed · ")
                                   : modelData.state === "sending" ? I18n.t("Đang gửi · ", "Sending · ") : "")
                                  + Qt.formatDateTime(new Date(modelData.sendAt), "HH:mm dd/MM") + " — " + modelData.text
                        }
                        Text {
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
                    variant: "secondary"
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
                    text: ZaloClient.composerLockReason
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: 13
                    color: Theme.surfaceVariantText
                }
                ZButton {
                    visible: ZaloClient.composerLockDeletable
                    variant: "secondary"
                    text: I18n.t("Xoá trò chuyện", "Delete conversation")
                    onClicked: ZaloClient.deleteConversation(ZaloClient.currentConversationId)
                }
            }
        }

        Item {
            id: composerSlot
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
            readonly property real textAreaHeight: root.isEditorExpanded
                ? Math.min(230, Math.max(110, Math.floor(root.height * 0.38)))
                : Math.max(root.composerMinTextHeight, Math.min(root.composerMaxTextHeight, msgInput.implicitHeight + 16))
            readonly property var activeUploads: ZaloClient.uploads.filter(function(u) { return u.convId === ZaloClient.currentConversationId; })
            readonly property real trayHeight: activeUploads.length > 0 ? activeUploads.length * 36 + 16 : 0
            readonly property real calculatedHeight: 44 + (root.isFormattingActive ? 34 : 0) + textAreaHeight + trayHeight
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
                                        text: modelData.name + "  " + root.formatFileSize(modelData.size)
                                        elide: Text.ElideMiddle
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        color: Theme.surfaceText
                                    }
                                    Text {
                                        objectName: "uploadPercentText"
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
                    id: rtfToolbar
                    objectName: "formatToolbar"
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.isFormattingActive ? 34 : 0
                    visible: root.isFormattingActive || Layout.preferredHeight > 0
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
                                { st: "undo", icon: "undo", vi: "Hoàn tác (Ctrl+Z)", en: "Undo (Ctrl+Z)" },
                                { st: "redo", icon: "redo", vi: "Làm lại (Ctrl+Y)", en: "Redo (Ctrl+Y)" },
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
                                    onClicked: {
                                        const st = fmtButton.modelData.st;
                                        if (st === "size") { fontSizePopup.parent = fmtButton; fontSizePopup.x = 0; fontSizePopup.y = -fontSizePopup.implicitHeight - 6; fontSizePopup.open(); }
                                        else if (st === "color") { textColorPopup.parent = fmtButton; textColorPopup.x = 0; textColorPopup.y = -textColorPopup.implicitHeight - 6; textColorPopup.open(); }
                                        else if (st === "lst_1" || st === "lst_2") root.toggleList(st);
                                        else if (st === "ind_inc") root.changeIndent(1);
                                        else if (st === "ind_dec") root.changeIndent(-1);
                                        else if (st === "undo") { msgInput.undo(); msgInput.forceActiveFocus(); }
                                        else if (st === "redo") { msgInput.redo(); msgInput.forceActiveFocus(); }
                                        else if (st === "clear") root.clearFormatting();
                                        else root.applyStyle(st);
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

                    Flickable {
                        id: flickArea
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        anchors.topMargin: 10
                        anchors.bottomMargin: 2
                        contentWidth: width
                        contentHeight: msgInput.implicitHeight
                        clip: true

                        TextArea.flickable: TextArea {
                            id: msgInput
                            objectName: "msgInput"
                            wrapMode: TextEdit.Wrap
                            color: Theme.surfaceText
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            persistentSelection: true
                            Component.onCompleted: ZaloClient.composer.attach(msgInput.textDocument, msgInput)
                            onCursorRectangleChanged: {
                                const r = msgInput.cursorRectangle;
                                if (r.y < flickArea.contentY) flickArea.contentY = r.y;
                                else if (r.y + r.height > flickArea.contentY + flickArea.height)
                                    flickArea.contentY = r.y + r.height - flickArea.height;
                            }
                            onSelectionStartChanged: ZaloClient.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd)
                            onSelectionEndChanged: ZaloClient.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd)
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
                                } else if (event.key === Qt.Key_Escape && draftAttachmentsModel.count > 0) {
                                    draftAttachmentsModel.clear();
                                    event.accepted = true;
                                    return;
                                } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_B) {
                                    event.accepted = true;
                                    root.applyStyle("b");
                                } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_I) {
                                    event.accepted = true;
                                    root.applyStyle("i");
                                } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_U) {
                                    event.accepted = true;
                                    root.applyStyle("u");
                                } else if ((event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_X) {
                                    event.accepted = true;
                                    root.applyStyle("s");
                                } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Z) {
                                    event.accepted = true;
                                    msgInput.undo();
                                } else if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Y) {
                                    event.accepted = true;
                                    msgInput.redo();
                                }
                            }

                            onTextChanged: {
                                root.updateSuggestions();
                                if (!root.loadingDraft) {
                                    draftSaveTimer.restart();
                                    if (msgInput.activeFocus && (msgInput.text.length > 0 || msgInput.preeditText.length > 0)) {
                                        ZaloClient.notifyTyping();
                                    }
                                }
                            }
                            onPreeditTextChanged: {
                                root.updateSuggestions();
                                if (!root.loadingDraft && msgInput.activeFocus && msgInput.preeditText.length > 0) {
                                    ZaloClient.notifyTyping();
                                }
                            }
                            onCursorPositionChanged: {
                                ZaloClient.composer.refresh(msgInput.selectionStart, msgInput.selectionEnd);
                                if (root.suggestMode !== "") root.updateSuggestions();
                            }
                            Keys.onUpPressed: function(event) {
                                if (root.suggestItems.length === 0) { event.accepted = false; return; }
                                root.suggestIndex = (root.suggestIndex + root.suggestItems.length - 1) % root.suggestItems.length;
                            }
                            Keys.onDownPressed: function(event) {
                                if (root.suggestItems.length === 0) { event.accepted = false; return; }
                                root.suggestIndex = (root.suggestIndex + 1) % root.suggestItems.length;
                            }
                            Keys.onTabPressed: function(event) {
                                if (root.suggestItems.length === 0) { event.accepted = false; return; }
                                root.acceptSuggestion(root.suggestIndex);
                            }

                            Keys.onReturnPressed: function(event) {
                                root.handleComposerReturn(event);
                            }
                            Keys.onEnterPressed: function(event) {
                                root.handleComposerReturn(event);
                            }
                            Keys.onEscapePressed: function(event) {
                                if (root.suggestItems.length > 0) {
                                    event.accepted = true;
                                    root.closeSuggestions();
                                    return;
                                }
                                event.accepted = root.handleEscape();
                            }
                        }
                    }

                    ZPopup {
                        id: suggestPopup
                        margins: 8
                        visible: root.suggestItems.length > 0 && msgInput.activeFocus
                        x: 12
                        y: Math.max(-composerSlot.y + 8, -height - 8)
                        width: Math.min(360, parent.width - 24)
                        height: Math.min(suggestList.contentHeight, Math.max(120, root.height - 96), 8 * 44) + 8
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
                            model: root.suggestItems
                            currentIndex: root.suggestIndex
                            delegate: Rectangle {
                                id: sugRow
                                required property var modelData
                                required property int index
                                width: suggestList.width
                                height: 44
                                radius: Theme.shapeSmall
                                color: sugRow.index === root.suggestIndex || sugMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 8
                                    ZAvatar {
                                        visible: root.suggestMode === "mention"
                                        Layout.preferredWidth: 28
                                        Layout.preferredHeight: 28
                                        size: 28
                                        avatarUrl: sugRow.modelData.avatar || ""
                                        name: sugRow.modelData.name || ""
                                        showStatusDot: false
                                    }
                                    ColumnLayout {
                                        spacing: 0
                                        Text {
                                            text: root.suggestMode === "mention" ? "@" + sugRow.modelData.name
                                                  : root.suggestMode === "emoji"
                                                    ? ((sugRow.modelData.glyph || "") + "  " + (sugRow.modelData.code || ""))
                                                    : "/" + sugRow.modelData.keyword
                                            textFormat: Text.PlainText
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 13
                                            font.weight: (root.suggestMode === "quick") ? Font.Medium : Font.Normal
                                            color: root.suggestMode === "quick" ? Theme.zaloBlue : Theme.surfaceText
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            visible: text.length > 0
                                            text: root.suggestMode === "mention" ? ((sugRow.modelData && sugRow.modelData.hint) || "")
                                                  : root.suggestMode === "emoji" ? ((sugRow.modelData && sugRow.modelData.label) || "")
                                                  : ((sugRow.modelData && sugRow.modelData.text) || "")
                                            textFormat: Text.PlainText
                                            font.family: Theme.fontFamily
                                            font.pixelSize: 11
                                            color: Theme.surfaceVariantText
                                            elide: Text.ElideRight
                                        }
                                    }
                                }
                                MouseArea {
                                    id: sugMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.acceptSuggestion(sugRow.index)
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
                                color: root.composerExtrasOpen ? Theme.bloom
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
                                onClicked: root.composerExtrasOpen = !root.composerExtrasOpen
                            }
                        }

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 4
                            color: "transparent"
                            scale: tbStickerMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                            ZIcon {
                                anchors.centerIn: parent
                                name: "sticker"
                                size: 18
                                color: (root.emojiPickerOpen && root.emojiPickerTab === 0) ? Theme.zaloBlue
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
                                ToolTip.text: I18n.t("Biểu tượng cảm xúc (Emoji/Stickers)", "Stickers & Emojis")
                                onClicked: {
                                    if (root.emojiPickerOpen && root.emojiPickerTab === 0)
                                        root.emojiPickerOpen = false;
                                    else
                                        root.openEmojiPicker(0);
                                }
                            }
                        }

                        Rectangle {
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
                                color: (root.emojiPickerOpen && root.emojiPickerTab === 2) ? Theme.zaloBlue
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
                                    if (root.emojiPickerOpen && root.emojiPickerTab === 2)
                                        root.emojiPickerOpen = false;
                                    else
                                        root.openEmojiPicker(2);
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
                            visible: root.composerExtrasOpen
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
                            visible: ZaloClient.currentConversationIsGroup && root.composerExtrasOpen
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
                                onClicked: root.insertAtSelection("@")
                            }
                        }

                        Rectangle {
                            visible: ZaloClient.currentConversationId.length > 0 && root.composerExtrasOpen
                            width: 28
                            height: 28
                            radius: 4
                            color: "transparent"
                            scale: tbCardMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                            ZIcon {
                                anchors.centerIn: parent
                                name: "contacts"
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
                            visible: ZaloClient.currentConversationIsGroup && root.composerExtrasOpen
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
                            visible: root.composerExtrasOpen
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
                            visible: root.composerExtrasOpen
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
                            visible: root.composerExtrasOpen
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
                                color: root.isFormattingActive ? Theme.zaloBlue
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
                                onClicked: root.isFormattingActive = !root.isFormattingActive
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Rectangle {
                            width: 28
                            height: 28
                            radius: 4
                            color: "transparent"
                            scale: tbExpandMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }

                            ZIcon {
                                anchors.centerIn: parent
                                name: root.isEditorExpanded ? "collapse" : "expand"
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
                                ToolTip.text: root.isEditorExpanded ? I18n.t("Thu gọn ô soạn thảo", "Collapse editor") : I18n.t("Mở rộng ô soạn thảo", "Expand editor")
                                onClicked: root.isEditorExpanded = !root.isEditorExpanded
                            }
                        }                    RowLayout {
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 8

                        Rectangle {
                            visible: msgInput.text.trim() === "" && msgInput.preeditText.trim() === "" && draftAttachmentsModel.count === 0
                            width: 68
                            height: 36
                            radius: Theme.shapeMedium
                            color: likeBtnMouse.containsMouse ? Theme.zaloBlueHover : Theme.primary
                            scale: likeBtnMouse.pressed && !Theme.reduceMotion ? 0.96 : 1.0
                            Behavior on scale { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.motionPress; easing.type: Theme.easingStandard } }
                            Behavior on color { ColorAnimation { duration: Theme.motionShort2 } }

                            Text {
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
                            visible: msgInput.text.trim() !== "" || msgInput.preeditText.trim() !== "" || draftAttachmentsModel.count > 0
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
                                onClicked: root.sendComposer()
                            }
                        }
                    }
                    }
                }
            }
                }
            }
        }
    }

    Item {
        objectName: "conversationInfoSlot"
        visible: ZaloClient.showConversationInfo && !root.infoOverlay
        Layout.fillHeight: true
        Layout.preferredWidth: visible ? root.infoPanelWidth : 0
    }
    }

    ZOverlay {
        id: conversationInfoOverlay
        anchors.fill: parent
        z: 41
        open: ZaloClient.showConversationInfo
        scrimVisible: root.infoOverlay
        scrimColor: "#000000"
        scrimOpacity: 0.25
        itemWidth: root.infoPanelWidth
        alignRight: true
        itemObjectName: "conversationInfoPanel"
        sourceComponent: Component { ConversationInfoPanel {} }
        onDismissed: ZaloClient.showConversationInfo = false
    }

    property bool emojiPickerOpen: false
    property int emojiPickerTab: 0
    function openEmojiPicker(tab) {
        root.emojiPickerTab = tab !== undefined ? Number(tab) : 0;
        if (root.emojiPickerOpen) {
            if (emojiPickerLoader.item) emojiPickerLoader.item.tab = root.emojiPickerTab;
        } else {
            root.emojiPickerOpen = true;
        }
    }
    onEmojiPickerOpenChanged: {
        if (emojiPickerOpen) {
            const p = composerSlot.mapToItem(root, 48, composerSlot.height);
            emojiPopup.originPoint = p;
            emojiPopup.open();
        } else {
            emojiPopup.close();
        }
    }
    readonly property real emojiPopupWidth: Math.min(380, Math.max(0, chatColumn.width - 24))
    readonly property real emojiPopupHeight: Math.min(420, Math.max(0, composerSlot.y - 24))
    ZPopup {
        id: emojiPopup
        parent: root
        x: chatColumn.x + 12
        y: Math.max(16, chatColumn.y + composerSlot.y - 8 - emojiPopupHeight)
        width: root.emojiPopupWidth
        height: root.emojiPopupHeight
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onClosed: root.emojiPickerOpen = false
        background: Item {}
        contentItem: Loader {
            id: emojiPickerLoader
            active: root.emojiPickerOpen
            anchors.fill: parent
            onLoaded: if (item) item.tab = root.emojiPickerTab
            source: active ? Qt.resolvedUrl("EmojiPickerPopup.qml") : ""
        }
    }
    Connections {
        target: emojiPickerLoader.item
        ignoreUnknownSignals: true
        function onEmojiSelected(emoji: string): void {
            root.insertAtSelection(emoji);
        }
        function onTabChanged(): void {
            if (root.emojiPickerTab !== emojiPickerLoader.item.tab)
                root.emojiPickerTab = emojiPickerLoader.item.tab;
        }
        function onStickerSelected(sticker: var): void {
            ZaloClient.stickers.send(sticker);
            root.emojiPickerOpen = false;
            msgInput.forceActiveFocus();
        }
        function onGifSelected(): void {
            root.emojiPickerOpen = false;
            msgInput.forceActiveFocus();
        }
        function onCustomEmojiSelected(id: string): void {
            ZaloClient.sendCustomEmoji(id);
            root.emojiPickerOpen = false;
            msgInput.forceActiveFocus();
        }
        function onAddCustomEmojiRequested(): void {
            customEmojiFileDialog.open();
        }
    }

    PinDetailHost {
            id: pinDetailHost
            popup: pinDetailPopup
            ZPopup {
                id: pinDetailPopup
                objectName: "pinDetailPopup"
                parent: T.Overlay.overlay
                onAboutToShow: {
                    pinDetailText.deselect();
                    pinDetailFlick.contentY = 0;
                }
                readonly property var detail: pinDetailHost.detail
                readonly property string fullText: pinDetailPopup.detail.text || ""
                readonly property var images: pinDetailPopup.detail.images || []
                readonly property string image: ZaloClient.brokenMediaRevision >= 0 ? pinDetailPopup.firstUsable(pinDetailPopup.images) : ""
                readonly property bool imageShown: pinDetailImage.status === Image.Ready && pinDetailImage.source.toString().length > 0
                function firstUsable(urls: var): string {
                    for (let i = 0; i < urls.length; ++i) {
                        if (!ZaloClient.isMediaBroken(urls[i])) return urls[i];
                    }
                    return "";
                }
                readonly property string href: pinDetailPopup.detail.href || ""
                focus: true
                anchors.centerIn: parent
                width: Math.min(root.width - 32, 520)
                height: Math.min(root.height - 60, pinDetailColumn.implicitHeight + 2 * padding)
                modal: true
                padding: 16
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle { color: Theme.surface; radius: Theme.shapeLarge; border.color: Theme.outlineVariant }
                contentItem: ColumnLayout {
                    id: pinDetailColumn
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ZIcon {
                            name: pinDetailPopup.detail.type === 3 ? "poll" : (pinDetailPopup.detail.type === 1 ? "file" : "chat")
                            size: 20
                            color: pinDetailPopup.detail.type === 3 ? Theme.onlineGreen
                                   : (pinDetailPopup.detail.type === 1 ? Theme.goldStar : Theme.zaloBlue)
                        }
                        Text {
                            Layout.fillWidth: true
                            text: pinDetailPopup.detail.type === 3 ? I18n.t("Bình chọn đã ghim", "Pinned poll")
                                  : (pinDetailPopup.detail.type === 1 ? I18n.t("Ghi chú đã ghim", "Pinned note")
                                                                      : I18n.t("Tin nhắn đã ghim", "Pinned message"))
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Rectangle {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            radius: Theme.shapeLarge
                            color: pinDetailClose.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "close"; size: 16; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: pinDetailClose
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Đóng", "Close")
                                onClicked: pinDetailPopup.close()
                            }
                        }
                    }
                    ZButton {
                        visible: pinDetailPopup.detail.type === 3 && Number(pinDetailPopup.detail.pollId || 0) > 0
                        Layout.fillWidth: true
                        variant: "tonal"
                        text: I18n.t("Xem bình chọn", "View poll")
                        onClicked: {
                            ZaloClient.openPollDialog(Number(pinDetailPopup.detail.pollId), ZaloClient.currentConversationId, false);
                            pinDetailPopup.close();
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: (pinDetailPopup.detail.senderName || "").length > 0
                        text: I18n.t("Người gửi: ", "From: ") + (pinDetailPopup.detail.senderName || "")
                        elide: Text.ElideRight
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    Item {
                        visible: pinDetailPopup.images.length > 0
                        Layout.preferredWidth: Math.min(pinDetailColumn.width, 360)
                        Layout.preferredHeight: pinDetailPopup.imageShown
                                                ? Math.min(240, pinDetailImage.implicitHeight * width / Math.max(1, pinDetailImage.implicitWidth))
                                                : 96
                        Rectangle {
                            anchors.fill: parent
                            visible: !pinDetailPopup.imageShown
                            radius: Theme.shapeMedium
                            color: Theme.mediaPlaceholder
                            Column {
                                anchors.centerIn: parent
                                spacing: 8
                                ZIcon {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    name: "image"
                                    size: 28
                                    color: Theme.surfaceVariantText
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: pinDetailImage.status === Image.Loading ? I18n.t("Đang tải ảnh…", "Loading picture…")
                                          : I18n.t("Ảnh không còn khả dụng · Bấm để thử lại", "Picture no longer available · Click to retry")
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    color: Theme.surfaceVariantText
                                }
                            }
                        }
                        Image {
                            id: pinDetailImage
                            anchors.fill: parent
                            visible: pinDetailPopup.imageShown
                            source: pinDetailPopup.image.length > 0 ? MediaSource.toSource(pinDetailPopup.image) : ""
                            sourceSize.width: 720
                            fillMode: Image.PreserveAspectFit
                            horizontalAlignment: Image.AlignLeft
                            asynchronous: true
                            onStatusChanged: {
                                if (status !== Image.Error) return;
                                const failed = pinDetailPopup.image;
                                Qt.callLater(() => ZaloClient.markMediaBroken(failed));
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: pinDetailImage.status === Image.Loading ? Qt.BusyCursor : Qt.PointingHandCursor
                            onClicked: {
                                if (pinDetailPopup.imageShown)
                                    ZaloClient.openLink(pinDetailPopup.href.length > 0 ? pinDetailPopup.href : pinDetailPopup.image);
                                else if (pinDetailImage.status !== Image.Loading)
                                    for (let i = 0; i < pinDetailPopup.images.length; ++i) ZaloClient.retryMedia(pinDetailPopup.images[i]);
                            }
                        }
                    }
                    Flickable {
                        id: pinDetailFlick
                        visible: pinDetailPopup.fullText.length > 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: Math.min(pinDetailText.implicitHeight, 360)
                        contentWidth: width
                        contentHeight: pinDetailText.implicitHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: pinDetailFlick.contentHeight > pinDetailFlick.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                        TextEdit {
                            id: pinDetailText
                            width: pinDetailFlick.width - 8
                            text: "<style>a{color:" + Theme.linkColor + ";text-decoration:none}</style>" + ZaloClient.linkifyText(pinDetailPopup.fullText)
                            textFormat: TextEdit.RichText
                            onLinkActivated: function(link) { ZaloClient.openLink(link); }
                            HoverHandler { cursorShape: pinDetailText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor }
                            readOnly: true
                            selectByMouse: true
                            persistentSelection: true
                            wrapMode: TextEdit.Wrap
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            color: Theme.surfaceText
                            selectionColor: Theme.zaloBlue
                            selectedTextColor: Theme.textOnColor
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: pinDetailPopup.href.length > 0 && pinDetailPopup.href !== pinDetailPopup.fullText
                        text: pinDetailPopup.href
                        elide: Text.ElideMiddle
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        font.underline: pinDetailLinkMouse.containsMouse
                        color: Theme.linkColor
                        MouseArea {
                            id: pinDetailLinkMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: ZaloClient.openLink(pinDetailPopup.href)
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: pinDetailPopup.detail.local === false && (pinDetailPopup.detail.msgId || "").length > 0
                        text: I18n.t("Tin nhắn gốc không có trong lịch sử đã tải; nội dung lấy từ danh sách ghim.",
                                     "The original message is not in the loaded history; the content comes from the pinboard.")
                        wrapMode: Text.Wrap
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        font.italic: true
                        color: Theme.surfaceVariantText
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ZButton {
                            variant: "secondary"
                            text: I18n.t("Bỏ ghim", "Unpin")
                            onClicked: { ZaloClient.pins.unpin(pinDetailPopup.detail.id); pinDetailPopup.close(); }
                        }
                        Item { Layout.fillWidth: true }
                        ZButton {
                            visible: pinDetailPopup.detail.local === true
                            variant: "secondary"
                            text: I18n.t("Xem trong đoạn chat", "Show in chat")
                            onClicked: {
                                if (root.jumpToMessage(pinDetailPopup.detail.msgId || "", pinDetailPopup.detail.cliMsgId || "")) {
                                    pinDetailPopup.close();
                                    pinBar.expanded = false;
                                }
                            }
                        }
                        ZButton {
                            visible: pinDetailPopup.fullText.length > 0
                            variant: "primary"
                            text: pinDetailText.selectedText.length > 0 ? I18n.t("Sao chép đoạn chọn", "Copy selection")
                                                                         : I18n.t("Sao chép", "Copy")
                            onClicked: root.copyPinText(pinDetailText.selectedText.length > 0 ? pinDetailText.selectedText
                                                                                              : pinDetailPopup.fullText)
                        }
                    }
                }
            }
        }

    function openPinDetail(topicId: string): void {
        if (topicId.length === 0) return;
        pinDetailHost.topicId = "";
        pinDetailHost.topicId = topicId;
        pinDetailPopup.open();
    }

    function copyPinText(text: string): void {
        ZaloClient.copyText(text);
        ZaloClient.showNotice(I18n.t("Đã sao chép", "Copied"));
    }

    PinMenuHost {
            id: pinMenuHost
            popup: pinItemMenu
            ZPopup {
                id: pinItemMenu
                margins: 8
                readonly property var topic: pinMenuHost.topic
                readonly property int topicIndex: pinMenuHost.topicIndex
                width: 200
                padding: 8
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle { color: Theme.surface; radius: Theme.shapeMedium; border.color: Theme.outlineVariant }
                contentItem: ColumnLayout {
                    spacing: 2
                    ZMenuRow {
                        visible: (pinItemMenu.topic.msgId || "").length > 0
                        icon: "forward"
                        label: I18n.t("Xem trong đoạn chat", "Show in chat")
                        onTriggered: {
                            pinItemMenu.close();
                            if (root.jumpToMessage(pinItemMenu.topic.msgId || "", pinItemMenu.topic.cliMsgId || ""))
                                pinBar.expanded = false;
                        }
                    }
                    ZMenuRow {
                        visible: (pinItemMenu.topic.title || "").length > 0
                        icon: "copy"
                        label: I18n.t("Sao chép", "Copy")
                        onTriggered: {
                            pinItemMenu.close();
                            root.copyPinText(ZaloClient.pins.detail(pinItemMenu.topic.id).text || pinItemMenu.topic.title);
                        }
                    }
                    ZMenuRow {
                        visible: pinItemMenu.topicIndex > 0
                        icon: "arrow_up"
                        label: I18n.t("Đưa lên đầu", "Pin to top")
                        onTriggered: { ZaloClient.pins.moveToTop(pinItemMenu.topic.id); pinItemMenu.close(); }
                    }
                    ZMenuRow {
                        icon: "pin"
                        danger: true
                        label: I18n.t("Bỏ ghim", "Unpin")
                        onTriggered: { ZaloClient.pins.unpin(pinItemMenu.topic.id); pinItemMenu.close(); }
                    }
                }
            }
        }

    function openPinMenu(topic: var, index: int, anchorItem: Item): void {
        pinMenuHost.topic = topic;
        pinMenuHost.topicIndex = index;
        const p = root.mapFromItem(anchorItem, anchorItem.width, anchorItem.height);
        root.placePopup(pinItemMenu, p.x - Math.max(pinItemMenu.width, pinItemMenu.implicitWidth), p.y + 4);
        pinItemMenu.open();
    }

            ZPopup {
                id: reactionPopup
                focus: true
                anchors.centerIn: parent
                width: Math.min(root.width - 32, 360)
                height: Math.min(root.height - 60, 420)
                modal: true
                padding: 14
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle { color: Theme.surface; radius: Theme.shapeLarge; border.color: Theme.outlineVariant }
                Connections {
                    target: ZaloClient.messageModel
                    enabled: reactionPopup.visible
                    function onDataChanged() { root.reactionInfo = ZaloClient.reactionDetails(root.reactionMsgId); }
                }
                contentItem: ColumnLayout {
                    spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: I18n.t("Cảm xúc", "Reactions")
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Rectangle {
                            width: 26
                            height: 26
                            radius: Theme.shapeLarge
                            color: reactionCloseMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: reactionCloseMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Đóng", "Close")
                                onClicked: reactionPopup.close()
                            }
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        visible: root.reactionInfo.known
                        Repeater {
                            model: [{ emoji: "", count: root.reactionInfo.total }].concat(root.reactionInfo.groups)
                            Rectangle {
                                required property var modelData
                                readonly property bool active: root.reactionTab === modelData.emoji
                                height: 28
                                width: tabText.implicitWidth + 20
                                radius: Theme.shapeLarge
                                color: active ? Theme.secondaryContainer : (tabMouse.containsMouse ? Theme.surfaceHighest : Theme.surfaceHigh)
                                Text {
                                    id: tabText
                                    anchors.centerIn: parent
                                    text: (parent.modelData.emoji.length > 0 ? parent.modelData.emoji : I18n.t("Tất cả", "All")) + " " + parent.modelData.count
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 12
                                    font.weight: parent.active ? Font.Medium : Font.Normal
                                    color: Theme.surfaceText
                                }
                                MouseArea { id: tabMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.reactionTab = parent.modelData.emoji }
                            }
                        }
                    }
                    Text {
                        visible: !root.reactionInfo.known
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: I18n.t("Chưa có danh sách người thả cảm xúc cho tin nhắn này (chỉ có với cảm xúc nhận được khi Sen đang chạy).",
                                     "Who reacted is not known for this message (only reactions received while Sen is running).")
                        font.family: Theme.fontFamily
                        font.pixelSize: 12
                        color: Theme.surfaceVariantText
                    }
                    ListView {
                        id: reactionList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: root.reactionInfo.people.filter(p => root.reactionTab.length === 0 || (p.perEmoji[root.reactionTab] || 0) > 0)
                        delegate: Rectangle {
                            id: personRow
                            required property var modelData
                            width: reactionList.width
                            height: 46
                            radius: Theme.shapeMedium
                            color: personHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            HoverHandler { id: personHover }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8
                                ZAvatar { size: 34; avatarUrl: personRow.modelData.avatar; name: personRow.modelData.name }
                                Text {
                                    Layout.fillWidth: true
                                    text: personRow.modelData.name + (personRow.modelData.isMe ? I18n.t(" (Bạn)", " (You)") : "")
                                    elide: Text.ElideRight
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 13
                                    font.weight: Font.Normal
                                    color: Theme.surfaceText
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: !personRow.modelData.isMe
                                        cursorShape: personRow.modelData.isMe ? Qt.ArrowCursor : Qt.PointingHandCursor
                                        onClicked: { reactionPopup.close(); ZaloClient.viewProfile(personRow.modelData.uid); }
                                    }
                                }
                                ZButton {
                                    visible: personRow.modelData.isMe
                                    variant: "secondary"
                                    text: I18n.t("Gỡ", "Remove")
                                    onClicked: ZaloClient.removeMyReaction(root.reactionMsgId)
                                }
                                Text {
                                    text: root.reactionTab.length > 0
                                          ? root.reactionTab + " " + (personRow.modelData.perEmoji[root.reactionTab] || 0)
                                          : personRow.modelData.emojis + (personRow.modelData.count > 1 ? " " + personRow.modelData.count : "")
                                    font.pixelSize: 14
                                    color: Theme.surfaceVariantText
                                }
                            }
                        }
                    }
                }
            }

            ZPopup {
                id: seenPopup
                focus: true
                anchors.centerIn: parent
                width: Math.min(root.width - 32, 340)
                height: Math.min(root.height - 60, 400)
                modal: true
                padding: 14
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle { color: Theme.surface; radius: Theme.shapeLarge; border.color: Theme.outlineVariant }
                contentItem: ColumnLayout {
                    spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: I18n.t("Người đã xem (%1)", "Seen by (%1)").arg(root.seenDetailsUids.length)
                            font.family: Theme.fontFamily
                            font.pixelSize: 14
                            font.weight: Font.Medium
                            color: Theme.surfaceText
                        }
                        Rectangle {
                            width: 26
                            height: 26
                            radius: Theme.shapeLarge
                            color: seenCloseMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            ZIcon { anchors.centerIn: parent; name: "close"; size: 14; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: seenCloseMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Đóng", "Close")
                                onClicked: seenPopup.close()
                            }
                        }
                    }
                    ListView {
                        id: seenList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: root.seenDetailsUids
                        delegate: Rectangle {
                            id: seenPersonRow
                            required property string modelData
                            readonly property string uid: seenPersonRow.modelData
                            readonly property string name: ZaloClient.displayNameOf(uid) || uid
                            readonly property string avatar: ZaloClient.avatarOf(uid)
                            width: seenList.width
                            height: 46
                            radius: Theme.shapeMedium
                            color: seenPersonHover.hovered ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            HoverHandler { id: seenPersonHover }
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 8
                                ZAvatar {
                                    size: 34
                                    avatarUrl: seenPersonRow.avatar
                                    name: seenPersonRow.name
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: seenPersonRow.name
                                    elide: Text.ElideRight
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 13
                                    font.weight: Font.Normal
                                    color: Theme.surfaceText
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    seenPopup.close();
                                    ZaloClient.viewProfile(seenPersonRow.uid);
                                }
                            }
                        }
                    }
                }
            }

    component PinMoreButton: Rectangle {
        id: pinMoreBtn
        property string tip: ""
        signal clicked()
        implicitWidth: 28
        implicitHeight: 28
        Layout.preferredWidth: 28
        Layout.preferredHeight: 28
        radius: Theme.shapeLarge
        color: pinMoreBtnMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
        ZIcon { anchors.centerIn: parent; name: "more_horiz"; size: 18; color: Theme.surfaceVariantText }
        MouseArea {
            id: pinMoreBtnMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            ToolTip.visible: containsMouse && pinMoreBtn.tip.length > 0
            ToolTip.delay: 350
            ToolTip.text: pinMoreBtn.tip
            onClicked: pinMoreBtn.clicked()
        }
    }

    component PinTopicRow: Rectangle {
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

    component FormatPopup: Popup {
        margins: 8
        padding: 8
        modal: false
        focus: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.surface
            border.color: Theme.outlineVariant
            border.width: 1
            radius: Theme.shapeMedium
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
                    onTriggered: { root.applyStyle(modelData.st); fontSizePopup.close(); }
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
                        onClicked: { root.applyStyle(swatch.modelData.st); textColorPopup.close(); }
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
                property string editKeyword: ""
                property string editText: ""
                onClosed: {
                    quickMsgPopup.formOpen = false;
                    quickMsgPopup.editId = 0;
                    qmKeywordField.text = "";
                    qmTextField.text = "";
                }
                margins: 8
                width: Math.min(320, root.width - 24)
                height: Math.min(quickMsgCol.implicitHeight + 16, Math.max(160, root.height - 40))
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
                                    msgInput.text = qmRow.modelData.text;
                                    msgInput.cursorPosition = msgInput.text.length;
                                    quickMsgPopup.close();
                                    msgInput.forceActiveFocus();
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
                                        onClicked: ZaloClient.deleteQuickMessage(qmRow.modelData.id)
                                    }
                                }
                            }
                        }
                    }
                    }
                }
            }

            ZPopup {
                id: reminderPopup
                onAboutToShow: scheduleContentInput.text = msgInput.text
                margins: 8
                width: Math.min(320, root.width - 24)
                height: Math.min(reminderCol.implicitHeight + 24, Math.max(180, root.height - 40))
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
                    var d = new Date();
                    d.setHours(hour, 0, 0, 0);
                    if (d.getTime() <= Date.now() + 60000) d.setDate(d.getDate() + 1);
                    return d.getTime();
                }

                function schedule(atMs: real): void {
                    if (ZaloClient.scheduleMessage(scheduleContentInput.text, atMs)) {
                        if (scheduleContentInput.text.trim() === msgInput.text.trim()) msgInput.text = "";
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
                        text: I18n.t("Hẹn giờ gửi tin nhắn", "Schedule message")
                        font.family: Theme.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: Theme.surfaceText
                    }

                    TextField {
                        id: scheduleContentInput
                        Layout.fillWidth: true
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
                                { vi: "18:00", en: "6:00 PM", offset: 0, hour: 18 },
                                { vi: "08:00 sáng", en: "8:00 AM", offset: 0, hour: 8 }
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
                                    text: I18n.t(modelData.vi, modelData.en)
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
                        text: I18n.t("Tin nhắn được gửi từ máy này, nên Sen cần đang mở và đăng nhập vào thời điểm đó.",
                                     "The message is sent from this computer, so Sen must be running and signed in at that time.")
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        color: Theme.surfaceVariantText
                    }
                    }
                }
            }

            ZPopup {
                id: messageMenu
                margins: 8
                width: Math.max(230, implicitContentWidth + leftPadding + rightPadding)
                padding: 8
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle {
                    color: Theme.surface
                    radius: Theme.shapeMedium
                    border.color: Theme.outlineVariant
                }

                readonly property string msgId: root.menuMessage.id || ""
                readonly property bool isServerMessage: msgId.length > 0 && !msgId.startsWith("local-")

                contentItem: ColumnLayout {
                    spacing: 2

                    RowLayout {
                        visible: messageMenu.isServerMessage
                        Layout.fillWidth: true
                        Layout.bottomMargin: 4
                        spacing: 0

                        Rectangle {
                            id: reactPrev
                            readonly property bool usable: !reactList.atXBeginning
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 32
                            radius: Theme.shapeMedium
                            color: reactPrevMouse.containsMouse && usable ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            opacity: usable ? 1.0 : 0.3
                            ZIcon { anchors.centerIn: parent; name: "chevron_left"; size: 16; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: reactPrevMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: reactPrev.usable
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse && reactPrev.usable
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Cảm xúc trước", "Previous reactions")
                                onClicked: reactList.scrollBy(-3)
                            }
                        }

                        ListView {
                            id: reactList
                            Layout.preferredWidth: 6 * 34
                            Layout.preferredHeight: 32
                            orientation: ListView.Horizontal
                            clip: true
                            spacing: 2
                            boundsBehavior: Flickable.StopAtBounds
                            model: ZaloClient.reactionList()
                            function scrollBy(items: int): void {
                                const target = Math.max(0, Math.min(reactList.contentWidth - reactList.width,
                                                                    reactList.contentX + items * 34));
                                reactScroll.to = target;
                                reactScroll.restart();
                            }
                            NumberAnimation { id: reactScroll; target: reactList; property: "contentX"; duration: 180; easing.type: Easing.OutCubic }
                            delegate: Rectangle {
                                id: reactItem
                                required property var modelData
                                width: 32
                                height: 32
                                radius: Theme.shapeLarge
                                color: reactMouse.containsMouse ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                                Text { anchors.centerIn: parent; text: reactItem.modelData.emoji; font.pixelSize: 16 }
                                MouseArea {
                                    id: reactMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: { ZaloClient.reactToMessage(messageMenu.msgId, reactItem.modelData.key); messageMenu.close(); }
                                }
                            }
                        }

                        Rectangle {
                            id: reactNext
                            readonly property bool usable: !reactList.atXEnd
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 32
                            radius: Theme.shapeMedium
                            color: reactNextMouse.containsMouse && usable ? Theme.stateLayer(Theme.surfaceText, Theme.stateHover) : ThemeManager.hoverClearColor
                            opacity: usable ? 1.0 : 0.3
                            ZIcon { anchors.centerIn: parent; name: "chevron_right"; size: 16; color: Theme.surfaceVariantText }
                            MouseArea {
                                id: reactNextMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: reactNext.usable
                                cursorShape: Qt.PointingHandCursor
                                ToolTip.visible: containsMouse && reactNext.usable
                                ToolTip.delay: 350
                                ToolTip.text: I18n.t("Cảm xúc tiếp theo", "More reactions")
                                onClicked: reactList.scrollBy(3)
                            }
                        }
                    }

                    ZMenuRow {
                        visible: root.menuMessage.messageType === "image" && (root.menuMessage.url || "").length > 0
                        icon: "zoom_in"
                        label: I18n.t("Xem ảnh", "View picture")
                        onTriggered: { root.openViewer(messageMenu.msgId); messageMenu.close(); }
                    }
                    ZMenuRow {
                        visible: (root.menuMessage.messageType === "video"
                                  || (root.menuMessage.messageType === "file"
                                      && ZaloClient.isVideoFileName(root.menuMessage.text || root.menuMessage.url || "")))
                                 && (root.menuMessage.url || "").length > 0
                        icon: "play"
                        label: I18n.t("Xem video", "Watch video")
                        onTriggered: { root.openViewer(messageMenu.msgId); messageMenu.close(); }
                    }
                    ZMenuRow {
                        visible: root.menuMessage.messageType === "image" && (root.menuMessage.url || "").length > 0
                        icon: "copy"
                        label: I18n.t("Sao chép ảnh", "Copy picture")
                        onTriggered: { ZaloClient.copyImage(root.menuMessage.url); messageMenu.close(); }
                    }
                    ZMenuRow {
                        visible: root.menuMessage.messageType === "image" && (root.menuMessage.url || "").length > 0
                        icon: "download"
                        label: I18n.t("Lưu ảnh về máy", "Save picture")
                        onTriggered: { saveImageDialog.open(); messageMenu.close(); }
                    }
                    ZMenuRow {
                        visible: messageMenu.isServerMessage
                        icon: "reply"
                        label: I18n.t("Trả lời", "Reply")
                        onTriggered: { ZaloClient.setReplyTarget(messageMenu.msgId); messageMenu.close(); msgInput.forceActiveFocus(); }
                    }
                    ZMenuRow {
                        visible: (root.menuMessage.text || "").length > 0
                        icon: "copy"
                        label: I18n.t("Sao chép", "Copy")
                        onTriggered: { ZaloClient.copyText(root.menuMessage.text); messageMenu.close(); }
                    }
                    ZMenuRow {
                        visible: messageMenu.isServerMessage
                        icon: "forward"
                        label: I18n.t("Chuyển tiếp", "Forward")
                        onTriggered: { ZaloClient.openForwardModal(messageMenu.msgId, root.menuMessage.text || ""); messageMenu.close(); }
                    }
                    ZMenuRow {
                        id: pinMenuRow
                        readonly property bool pinned: ZaloClient.pins.pins.length >= 0 && ZaloClient.pins.isPinned(messageMenu.msgId)
                        visible: messageMenu.isServerMessage
                        icon: "pin"
                        label: pinMenuRow.pinned ? I18n.t("Bỏ ghim tin nhắn", "Unpin message") : I18n.t("Ghim tin nhắn", "Pin message")
                        onTriggered: {
                            if (pinMenuRow.pinned) ZaloClient.pins.unpinMessage(messageMenu.msgId);
                            else ZaloClient.pins.pinMessage(messageMenu.msgId);
                            messageMenu.close();
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        Layout.topMargin: 3
                        Layout.bottomMargin: 3
                        color: Theme.outlineVariant
                        visible: messageMenu.isServerMessage
                    }
                    ZMenuRow {
                        visible: messageMenu.isServerMessage && root.menuMessage.isMine === true
                                 && ZaloClient.canRecall(messageMenu.msgId)
                        icon: "undo"
                        danger: true
                        label: I18n.t("Thu hồi", "Recall")
                        onTriggered: { ZaloClient.recallMessage(messageMenu.msgId); messageMenu.close(); }
                    }
                    ZMenuRow {
                        visible: messageMenu.isServerMessage && root.menuMessage.isMine !== true
                        icon: "shield"
                        danger: true
                        label: I18n.t("Báo cáo vi phạm", "Report abuse")
                        onTriggered: {
                            ZaloClient.reportAbuse(ZaloClient.currentConversationId, ZaloClient.currentConversationIsGroup, 0, root.menuMessage.text || "");
                            messageMenu.close();
                        }
                    }
                    ZMenuRow {
                        visible: messageMenu.isServerMessage
                        icon: "trash"
                        danger: true
                        label: I18n.t("Xoá chỉ ở phía tôi", "Delete for me")
                        onTriggered: { ZaloClient.deleteMessageForMe(messageMenu.msgId); messageMenu.close(); }
                    }
                }
            }

    ZFilePicker {
        id: saveImageDialog
        title: I18n.t("Lưu ảnh", "Save picture")
        fileMode: ZFilePicker.SaveFile
        currentFile: ZaloClient.suggestedMediaSaveUrl(root.menuMessage.url || "")
        onAccepted: ZaloClient.saveMediaTo(root.menuMessage.url, selectedFile.toString())
    }

    ZFilePicker {
        id: imageFileDialog
        title: I18n.t("Chọn hình ảnh để gửi", "Select photo to send")
        fileMode: ZFilePicker.OpenFiles
        nameFilters: ["Hình ảnh (*.png *.jpg *.jpeg *.gif *.webp *.bmp)", "Tất cả các tệp (*.*)"]
        onAccepted: {
            for (var i = 0; i < selectedFiles.length; i++) {
                root.addDraftFile(selectedFiles[i].toString());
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
                root.addDraftFile(selectedFiles[j].toString());
            }
        }
    }

    // Kept outside the emoji popup on purpose: the system file dialog can take
    // focus and tear the popup down before its picker delivers the selection.
    ZFilePicker {
        id: customEmojiFileDialog
        title: I18n.t("Chọn ảnh làm emoji", "Choose an image for your emoji")
        fileMode: ZFilePicker.OpenFile
        nameFilters: ["Hình ảnh (*.png *.jpg *.jpeg *.gif *.webp *.heic *.heif *.avif *.bmp)",
                      "Tất cả các tệp (*.*)"]
        onAccepted: {
            if (selectedFiles.length === 0) return;
            ZaloClient.customEmojis.addFromFile(selectedFiles[0].toString());
        }
        onRejected: root.openEmojiPicker(4)
    }

    Connections {
        target: ZaloClient.customEmojis
        function onImported(): void {
            ZaloClient.notice(I18n.t("Đã thêm emoji vào trang Tự tạo.",
                                     "Emoji added to the Custom tab."));
            root.openEmojiPicker(4);
        }
        function onImportFailed(reason: string): void {
            ZaloClient.notice(reason);
            root.openEmojiPicker(4);
        }
    }
}
