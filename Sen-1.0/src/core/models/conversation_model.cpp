#include "conversation_model.h"
#include "text_fold.h"
#include <algorithm>

namespace Sen::Core::Models {

ConversationModel::ConversationModel(QObject* parent)
    : QAbstractListModel(parent) {
    clearAll();
}

int ConversationModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return m_filteredItems.size();
}

QVariant ConversationModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filteredItems.size()) {
        return {};
    }

    const auto& item = m_filteredItems.at(index.row());
    switch (role) {
        case IdRole: return item.id;
        case NameRole: return item.name;
        case LastMessageRole: return item.lastMessage;
        case TimestampRole: return item.timestampStr;
        case UnreadCountRole: return item.unreadCount;
        case IsOnlineRole: return item.isOnline;
        case IsPinnedRole: return item.isPinned;
        case IsMutedRole: return item.isMuted;
        case AvatarUrlRole: return item.avatarUrl;
        case CategoryRole: return item.category;
        case SenderPrefixRole: return item.senderPrefix;
        case MemberCountRole: return item.memberCount;
        case TagRole: return item.tag;
        case TagColorRole: return item.tagColor;
        case LabelIdRole: return item.labelId;
        case IsGroupRole: return item.isGroup;
        case LastTsRole: return item.lastTs;
        case IsTypingRole: return item.isTyping;
        case DraftRole: return m_drafts.value(item.id);
        case MemberAvatarsRole: return m_memberAvatars.value(item.id);
        case HasUnreadMentionRole: return item.hasUnreadMention;
        case IsHiddenRole: return m_hiddenIds.contains(item.id);
        case IsOfficialRole: {
            if (item.isGroup || item.id.isEmpty()) return false;
            if (m_officialIds.contains(item.id)) return true;
            const QString key = !item.foldedName.isEmpty() ? item.foldedName : foldForSearch(item.name).simplified();
            return !key.isEmpty() && isOfficialTitle(item, key);
        }
        default: return {};
    }
}

QHash<int, QByteArray> ConversationModel::roleNames() const {
    return {
        {IdRole, "id"},
        {NameRole, "name"},
        {LastMessageRole, "lastMessage"},
        {TimestampRole, "timestamp"},
        {UnreadCountRole, "unreadCount"},
        {IsOnlineRole, "isOnline"},
        {IsPinnedRole, "isPinned"},
        {IsMutedRole, "isMuted"},
        {AvatarUrlRole, "avatarUrl"},
        {CategoryRole, "category"},
        {SenderPrefixRole, "senderPrefix"},
        {MemberCountRole, "memberCount"},
        {TagRole, "tag"},
        {TagColorRole, "tagColor"},
        {LabelIdRole, "labelId"},
        {IsGroupRole, "isGroup"},
        {LastTsRole, "lastTs"},
        {IsTypingRole, "isTyping"},
        {DraftRole, "draft"},
        {MemberAvatarsRole, "memberAvatars"},
        {HasUnreadMentionRole, "hasUnreadMention"},
        {IsHiddenRole, "isHidden"},
        {IsOfficialRole, "isOfficial"}
    };
}

void ConversationModel::setCategoryFilter(const QString& category) {
    if (m_activeCategory != category) {
        m_activeCategory = category;
        refilter();
        emit filterChanged();
    }
}

void ConversationModel::setSearchFilter(const QString& query) {
    if (m_searchQuery != query) {
        m_searchQuery = query;
        refilter();
        emit filterChanged();
    }
}

void ConversationModel::beginBatch() {
    ++m_batchDepth;
}

void ConversationModel::endBatch() {
    if (m_batchDepth == 0 || --m_batchDepth > 0) return;
    if (m_filterDirty) applyFilter();
    if (m_unreadDirty) emitUnreadChanged();
}

void ConversationModel::emitUnreadChanged() {
    if (m_batchDepth > 0) {
        m_unreadDirty = true;
        return;
    }
    m_unreadDirty = false;
    emit unreadCountChanged(totalUnreadCount(), hasAnyUnreadMention(), allUnreadMuted());
}

bool ConversationModel::passesFilter(const ConversationItem& item, const QStringList& terms) const {
    const bool searching = !terms.isEmpty();
    const bool isArchived = m_splitPriorityInbox && m_archivedIds.contains(item.id);
    const bool isHidden = m_hiddenIds.contains(item.id);
    if (isHidden && (!searching || m_hiddenPinReveal)) return false;
    auto typeFiltered = [&]() {
        if (m_labelFilter > 0 && item.labelId != m_labelFilter) return true;
        if (m_typeFilter == QLatin1String("group") && !item.isGroup) return true;
        if (m_typeFilter == QLatin1String("direct") && item.isGroup) return true;
        if (m_typeFilter == QLatin1String("friend") && (item.isGroup || !m_friendIds.contains(item.id))) return true;
        return m_typeFilter == QLatin1String("stranger")
            && (!strangerId(item.id, item.isGroup) || isSystemOrOfficial(item));
    };
    if (m_viewMode == QLatin1String("archived")) {
        if (!isArchived) return false;
    } else if (m_viewMode == QLatin1String("direct")) {
        if (isArchived) return false;
        if (item.isGroup && (!item.hasUnreadMention || item.unreadCount <= 0)) return false;
        if (!searching && typeFiltered()) return false;
    } else if (!searching) {
        if (isArchived || typeFiltered()) return false;
        if (!(m_activeCategory.isEmpty() ||
              (m_activeCategory == "unread" ? item.unreadCount > 0 : item.category == m_activeCategory)))
            return false;
    }
    if (!searching) return true;
    const QString shownName = !item.name.isEmpty() ? item.name
                              : (item.isGroup ? QStringLiteral("Nhóm chưa đặt tên Unnamed group")
                                              : QStringLiteral("Người dùng Zalo Zalo user"));
    if (containsAllTerms(folded(shownName), terms)) return true;
    if (isHidden) return false;
    return containsAllTerms(folded(shownName) + QLatin1Char(' ') + folded(item.lastMessage), terms);
}

void ConversationModel::applyFilter() {
    if (m_batchDepth > 0) {
        m_filterDirty = true;
        return;
    }
    m_filterDirty = false;
    QVector<ConversationItem> next;
    next.reserve(m_allItems.size());

    const QStringList terms = foldTerms(m_searchQuery);
    for (const auto& item : m_allItems) {
        if (passesFilter(item, terms)) next.append(item);
    }

    std::stable_sort(next.begin(), next.end(), [](const ConversationItem& a, const ConversationItem& b) {
        if (a.isPinned != b.isPinned) {
            return a.isPinned > b.isPinned;
        }
        return a.lastTs > b.lastTs;
    });

    if (m_resetPending) {
        m_resetPending = false;
        beginResetModel();
        m_filteredItems = std::move(next);
        endResetModel();
        return;
    }
    publishFiltered(std::move(next));
}

void ConversationModel::refilter() {
    m_resetPending = true;
    applyFilter();
}

QString ConversationModel::folded(const QString& text) const {
    auto it = m_foldCache.constFind(text);
    if (it != m_foldCache.constEnd()) return it.value();
    if (m_foldCache.size() > 8192) m_foldCache.clear();
    return m_foldCache.insert(text, foldForSearch(text)).value();
}

namespace {
QVector<int> diffConversationRoles(const ConversationItem& a, const ConversationItem& b) {
    QVector<int> roles;
    if (a.id != b.id) roles << ConversationModel::IdRole;
    if (a.name != b.name) roles << ConversationModel::NameRole;
    if (a.lastMessage != b.lastMessage) roles << ConversationModel::LastMessageRole;
    if (a.timestampStr != b.timestampStr) roles << ConversationModel::TimestampRole;
    if (a.unreadCount != b.unreadCount) roles << ConversationModel::UnreadCountRole;
    if (a.isOnline != b.isOnline) roles << ConversationModel::IsOnlineRole;
    if (a.isPinned != b.isPinned) roles << ConversationModel::IsPinnedRole;
    if (a.avatarUrl != b.avatarUrl) roles << ConversationModel::AvatarUrlRole;
    if (a.category != b.category) roles << ConversationModel::CategoryRole;
    if (a.senderPrefix != b.senderPrefix) roles << ConversationModel::SenderPrefixRole;
    if (a.isMuted != b.isMuted) roles << ConversationModel::IsMutedRole;
    if (a.tag != b.tag) roles << ConversationModel::TagRole;
    if (a.tagColor != b.tagColor) roles << ConversationModel::TagColorRole;
    if (a.labelId != b.labelId) roles << ConversationModel::LabelIdRole;
    if (a.memberCount != b.memberCount) roles << ConversationModel::MemberCountRole;
    if (a.isGroup != b.isGroup) roles << ConversationModel::IsGroupRole;
    if (a.lastTs != b.lastTs) roles << ConversationModel::LastTsRole;
    if (a.isTyping != b.isTyping) roles << ConversationModel::IsTypingRole;
    if (a.hasUnreadMention != b.hasUnreadMention) roles << ConversationModel::HasUnreadMentionRole;
    return roles;
}
}

void ConversationModel::publishFiltered(QVector<ConversationItem> next) {
    QVector<ConversationItem>& cur = m_filteredItems;
    if (cur.isEmpty() || next.isEmpty()) {
        beginResetModel();
        cur = std::move(next);
        endResetModel();
        return;
    }
    QSet<QString> curIds;
    curIds.reserve(cur.size());
    for (const auto& item : cur) {
        if (item.id.isEmpty() || curIds.contains(item.id)) {
            beginResetModel();
            cur = std::move(next);
            endResetModel();
            return;
        }
        curIds.insert(item.id);
    }
    QSet<QString> nextIds;
    nextIds.reserve(next.size());
    for (const auto& item : next) {
        if (item.id.isEmpty() || nextIds.contains(item.id)) {
            beginResetModel();
            cur = std::move(next);
            endResetModel();
            return;
        }
        nextIds.insert(item.id);
    }

    int i = cur.size() - 1;
    while (i >= 0) {
        if (nextIds.contains(cur[i].id)) {
            --i;
            continue;
        }
        const int end = i;
        while (i > 0 && !nextIds.contains(cur[i - 1].id)) --i;
        beginRemoveRows(QModelIndex(), i, end);
        cur.remove(i, end - i + 1);
        endRemoveRows();
        --i;
    }

    QSet<QString> remainingIds;
    remainingIds.reserve(cur.size());
    for (const auto& item : cur) remainingIds.insert(item.id);

    for (int pos = 0; pos < next.size();) {
        if (pos < cur.size() && cur[pos].id == next[pos].id) {
            const QVector<int> roles = diffConversationRoles(cur[pos], next[pos]);
            cur[pos] = std::move(next[pos]);
            if (!roles.isEmpty()) emit dataChanged(index(pos), index(pos), roles);
            ++pos;
            continue;
        }
        int found = -1;
        for (int j = pos + 1; j < cur.size(); ++j) {
            if (cur[j].id == next[pos].id) {
                found = j;
                break;
            }
        }
        if (found >= 0) {
            beginMoveRows(QModelIndex(), found, found, QModelIndex(), pos);
            cur.move(found, pos);
            endMoveRows();
            const QVector<int> roles = diffConversationRoles(cur[pos], next[pos]);
            cur[pos] = std::move(next[pos]);
            if (!roles.isEmpty()) emit dataChanged(index(pos), index(pos), roles);
            ++pos;
            continue;
        }
        int insertEnd = pos + 1;
        while (insertEnd < next.size() && !remainingIds.contains(next[insertEnd].id)) ++insertEnd;
        const int count = insertEnd - pos;
        beginInsertRows(QModelIndex(), pos, insertEnd - 1);
        cur.insert(pos, count, ConversationItem{});
        for (int k = 0; k < count; ++k) cur[pos + k] = std::move(next[pos + k]);
        endInsertRows();
        pos = insertEnd;
    }
}

void ConversationModel::applyFilterFor(const QString& convId) {
    if (m_batchDepth > 0 || m_resetPending || m_filterDirty) {
        applyFilter();
        return;
    }
    const int src = indexOf(convId);
    if (src < 0) {
        applyFilter();
        return;
    }
    const ConversationItem& item = m_allItems[src];
    const bool keep = passesFilter(item, foldTerms(m_searchQuery));
    int from = -1;
    for (int row = 0; row < m_filteredItems.size(); ++row) {
        if (m_filteredItems[row].id == convId) {
            from = row;
            break;
        }
    }
    if (!keep) {
        if (from < 0) return;
        beginRemoveRows(QModelIndex(), from, from);
        m_filteredItems.removeAt(from);
        endRemoveRows();
        return;
    }
    int to = 0;
    for (int row = 0; row < m_filteredItems.size(); ++row) {
        if (row == from) continue;
        const ConversationItem& other = m_filteredItems[row];
        const bool before = other.isPinned != item.isPinned ? other.isPinned
                          : other.lastTs != item.lastTs     ? other.lastTs > item.lastTs
                                                            : indexOf(other.id) < src;
        if (before) ++to;
    }
    if (from < 0) {
        beginInsertRows(QModelIndex(), to, to);
        m_filteredItems.insert(to, item);
        endInsertRows();
        return;
    }
    if (to != from) {
        beginMoveRows(QModelIndex(), from, from, QModelIndex(), to > from ? to + 1 : to);
        m_filteredItems.move(from, to);
        endMoveRows();
    }
    const QVector<int> roles = diffConversationRoles(m_filteredItems[to], item);
    m_filteredItems[to] = item;
    if (!roles.isEmpty()) emit dataChanged(index(to), index(to), roles);
}

void ConversationModel::reindex() {
    m_index.clear();
    m_index.reserve(m_allItems.size());
    for (int i = 0; i < m_allItems.size(); ++i) m_index.insert(m_allItems[i].id, i);
}

int ConversationModel::indexOf(const QString& convId) const {
    return m_index.value(convId, -1);
}

void ConversationModel::stampFolded(ConversationItem& item) {
    item.foldedName = foldForSearch(item.name).simplified();
}

void ConversationModel::stampLabel(ConversationItem& item) const {
    const auto it = m_labels.constFind(item.id);
    if (it == m_labels.cend()) return;
    item.labelId = it->value("id").toInt();
    item.tag = it->value("text").toString();
    item.tagColor = it->value("color").toString();
}

void ConversationModel::addConversation(const ConversationItem& item) {
    m_allItems.append(item);
    m_index.insert(item.id, m_allItems.size() - 1);
    stampLabel(m_allItems.last());
    stampFolded(m_allItems.last());
    applyFilterFor(item.id);
    emitUnreadChanged();
}

void ConversationModel::upsertConversation(const ConversationItem& item) {
    const int i = indexOf(item.id);
    if (i < 0) {
        addConversation(item);
        return;
    }
    m_allItems[i] = item;
    stampLabel(m_allItems[i]);
    stampFolded(m_allItems[i]);
    applyFilterFor(item.id);
    emitUnreadChanged();
}

void ConversationModel::setConversations(const QVector<ConversationItem>& items) {
    m_allItems = items;
    for (auto& item : m_allItems) {
        stampLabel(item);
        stampFolded(item);
    }
    reindex();
    m_resetPending = true;
    applyFilter();
    emitUnreadChanged();
}

bool ConversationModel::contains(const QString& convId) const {
    return indexOf(convId) >= 0;
}

ConversationItem ConversationModel::conversation(const QString& convId) const {
    const int i = indexOf(convId);
    return i >= 0 ? m_allItems[i] : ConversationItem{};
}

QVariantMap ConversationModel::menuState(const QString& convId) const {
    const ConversationItem item = conversation(convId);
    return {{QStringLiteral("pinned"), item.isPinned},
            {QStringLiteral("muted"), item.isMuted},
            {QStringLiteral("unread"), item.unreadCount > 0},
            {QStringLiteral("labelId"), item.labelId}};
}

bool ConversationModel::updateProfile(const QString& convId, const QString& name, const QString& avatarUrl, int memberCount) {
    bool changed = false;
    bool nameChanged = false;
    const int i = indexOf(convId);
    if (i >= 0) {
        auto& item = m_allItems[i];
        if (!name.isEmpty() && item.name != name) {
            item.name = name;
            stampFolded(item);
            changed = true;
            nameChanged = true;
        }
        if (!avatarUrl.isEmpty() && item.avatarUrl != avatarUrl) { item.avatarUrl = avatarUrl; changed = true; }
        if (memberCount >= 0 && item.memberCount != memberCount) { item.memberCount = memberCount; changed = true; }
    }
    if (!changed) return false;
    for (int row = 0; row < m_filteredItems.size(); ++row) {
        if (m_filteredItems[row].id != convId) continue;
        m_filteredItems[row] = conversation(convId);
        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx, {NameRole, AvatarUrlRole, MemberCountRole, IsOfficialRole});
        break;
    }
    if (nameChanged && (!m_searchQuery.isEmpty() || m_typeFilter == QLatin1String("stranger")))
        applyFilterFor(convId);
    return true;
}

void ConversationModel::setSenderPrefix(const QString& convId, const QString& senderPrefix) {
    const int i = indexOf(convId);
    if (i < 0 || m_allItems[i].senderPrefix == senderPrefix) return;
    m_allItems[i].senderPrefix = senderPrefix;
    for (int row = 0; row < m_filteredItems.size(); ++row) {
        if (m_filteredItems[row].id != convId) continue;
        m_filteredItems[row].senderPrefix = senderPrefix;
        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx, {SenderPrefixRole});
        break;
    }
}

void ConversationModel::recordMessage(const QString& convId, const QString& preview, const QString& senderPrefix,
                                      qint64 ts, bool incrementUnread, bool hasMention) {
    const int i = indexOf(convId);
    if (i < 0) return;
    auto& item = m_allItems[i];
    if (ts >= item.lastTs) {
        item.lastMessage = preview;
        item.senderPrefix = senderPrefix;
        item.lastTs = ts;
    }
    if (incrementUnread) {
        item.unreadCount++;
        if (hasMention) item.hasUnreadMention = true;
    }
    applyFilterFor(convId);
    if (incrementUnread) emitUnreadChanged();
}

void ConversationModel::setPinned(const QString& convId, bool pinned) {
    const int i = indexOf(convId);
    if (i < 0 || m_allItems[i].isPinned == pinned) return;
    m_allItems[i].isPinned = pinned;
    applyFilterFor(convId);
}

void ConversationModel::setMuted(const QString& convId, bool muted) {
    const int i = indexOf(convId);
    if (i < 0 || m_allItems[i].isMuted == muted) return;
    m_allItems[i].isMuted = muted;
    for (int row = 0; row < m_filteredItems.size(); ++row) {
        if (m_filteredItems[row].id != convId) continue;
        m_filteredItems[row].isMuted = muted;
        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx, {IsMutedRole});
        break;
    }
    emit unreadCountChanged(totalUnreadCount(), hasAnyUnreadMention(), allUnreadMuted());
}

namespace {
template <typename Fn>
void patchRows(QVector<ConversationItem>& all, QVector<ConversationItem>& filtered, ConversationModel* model,
               const QList<int>& roles, Fn fn) {
    for (auto& item : all) fn(item);
    for (int row = 0; row < filtered.size(); ++row) {
        ConversationItem& item = filtered[row];
        const QString tag = item.tag;
        const QString tagColor = item.tagColor;
        const int labelId = item.labelId;
        const bool online = item.isOnline;
        const bool typing = item.isTyping;
        fn(item);
        if (tag != item.tag || tagColor != item.tagColor || labelId != item.labelId || online != item.isOnline
            || typing != item.isTyping) {
            emit model->dataChanged(model->index(row), model->index(row), roles);
        }
    }
}
}

void ConversationModel::setTag(const QString& convId, const QString& tag, const QString& color) {
    patchRows(m_allItems, m_filteredItems, this, {TagRole, TagColorRole}, [&](ConversationItem& item) {
        if (item.id == convId) { item.tag = tag; item.tagColor = color; }
    });
}

void ConversationModel::setLabelFilter(int labelId) {
    if (labelId == m_labelFilter) return;
    m_labelFilter = labelId;
    refilter();
    emit filterChanged();
}

void ConversationModel::setTypeFilter(const QString& filter) {
    const QString next = (filter == QLatin1String("group")
                          || filter == QLatin1String("direct")
                          || filter == QLatin1String("friend")
                          || filter == QLatin1String("stranger"))
                         ? filter : QStringLiteral("all");
    if (next == m_typeFilter) return;
    m_typeFilter = next;
    refilter();
    emit filterChanged();
}

void ConversationModel::setViewMode(const QString& mode) {
    const QString next = mode.isEmpty() ? QStringLiteral("normal") : mode;
    if (next == m_viewMode) return;
    m_viewMode = next;
    refilter();
    emit filterChanged();
}

void ConversationModel::setHiddenThreads(const QSet<QString>& ids) {
    if (ids == m_hiddenIds) return;
    m_hiddenIds = ids;
    refilter();
    emitUnreadChanged();
    emit filterChanged();
}

void ConversationModel::setHiddenPinReveal(bool reveal) {
    if (reveal == m_hiddenPinReveal) return;
    m_hiddenPinReveal = reveal;
    refilter();
}

void ConversationModel::setArchivedThreads(const QSet<QString>& ids) {
    if (ids == m_archivedIds) return;
    m_archivedIds = ids;
    refilter();
    emitUnreadChanged();
    emit filterChanged();
}

void ConversationModel::setSplitPriorityInbox(bool enabled) {
    if (enabled == m_splitPriorityInbox) return;
    m_splitPriorityInbox = enabled;
    if (!m_splitPriorityInbox && m_viewMode == QLatin1String("archived")) {
        m_viewMode = QStringLiteral("normal");
    }
    refilter();
    emitUnreadChanged();
    emit filterChanged();
}

void ConversationModel::setFriendContext(const QSet<QString>& friends, const QSet<QString>& officials,
                                         const QString& myUid, bool known) {
    if (friends == m_friendIds && officials == m_officialIds && myUid == m_myUid && known == m_friendsKnown) return;
    m_friendIds = friends;
    m_officialIds = officials;
    m_myUid = myUid;
    m_friendsKnown = known;
    if (m_typeFilter == QLatin1String("stranger") || m_typeFilter == QLatin1String("friend")) {
        refilter();
    } else if (!m_filteredItems.isEmpty()) {
        emit dataChanged(index(0), index(m_filteredItems.size() - 1), {IsOfficialRole});
    }
    emit filterChanged();
}

bool ConversationModel::isOfficialTitle(const ConversationItem& item, const QString& key) const {
    if (!m_friendIds.contains(item.id) && (key == QLatin1String("zalo") || key.startsWith(QLatin1String("zalo ")))) {
        return true;
    }
    return key == QLatin1String("zbusiness") || key == QLatin1String("zcloud") || key == QLatin1String("zalopay")
        || key == QLatin1String("thoi tiet") || key.contains(QLatin1String("medlatec"));
}

bool ConversationModel::isSystemOrOfficial(const ConversationItem& item) const {
    if (item.isGroup || item.id.isEmpty()) return false;
    if (m_officialIds.contains(item.id)) return true;
    const QString key = !item.foldedName.isEmpty() ? item.foldedName : foldForSearch(item.name).simplified();
    if (key.isEmpty()) return false;
    if (key == QLatin1String("my documents") || key == QLatin1String("cloud cua toi") || key == QLatin1String("truyen file"))
        return true;
    return isOfficialTitle(item, key);
}

bool ConversationModel::strangerId(const QString& convId, bool isGroup) const {
    return m_friendsKnown && !isGroup && !convId.isEmpty() && !convId.startsWith(QLatin1Char('g'))
           && convId != QLatin1String("0") && convId != m_myUid && !m_friendIds.contains(convId)
           && !m_officialIds.contains(convId);
}

bool ConversationModel::isStranger(const QString& convId) const {
    const int i = indexOf(convId);
    return strangerId(convId, i >= 0 && m_allItems[i].isGroup);
}

void ConversationModel::applyLabels(const QHash<QString, QVariantMap>& labels) {
    m_labels = labels;
    patchRows(m_allItems, m_filteredItems, this, {TagRole, TagColorRole, LabelIdRole}, [&](ConversationItem& item) {
        const QVariantMap l = labels.value(item.id);
        item.labelId = l.value("id").toInt();
        item.tag = l.value("text").toString();
        item.tagColor = l.value("color").toString();
    });
    if (m_labelFilter > 0) refilter();
}

void ConversationModel::setOnlineIds(const QSet<QString>& ids) {
    patchRows(m_allItems, m_filteredItems, this, {IsOnlineRole}, [&](ConversationItem& item) {
        item.isOnline = !item.isGroup && ids.contains(item.id);
    });
}

void ConversationModel::setTyping(const QString& convId, bool typing) {
    const int i = indexOf(convId);
    if (i < 0 || m_allItems[i].isTyping == typing) return;
    m_allItems[i].isTyping = typing;
    for (int row = 0; row < m_filteredItems.size(); ++row) {
        if (m_filteredItems[row].id != convId) continue;
        m_filteredItems[row].isTyping = typing;
        emit dataChanged(index(row), index(row), {IsTypingRole});
        break;
    }
}

QString ConversationModel::adjacentId(const QString& convId, int delta) const {
    if (m_filteredItems.isEmpty()) return {};
    int row = -1;
    for (int i = 0; i < m_filteredItems.size(); ++i) {
        if (m_filteredItems[i].id == convId) {
            row = i;
            break;
        }
    }
    if (row < 0) return m_filteredItems.first().id;
    const int target = row + delta;
    if (target < 0 || target >= m_filteredItems.size()) return {};
    return m_filteredItems[target].id;
}

QStringList ConversationModel::pinnedIds() const {
    QStringList ids;
    for (const auto& item : m_filteredItems) {
        if (item.isPinned) ids << item.id;
    }
    return ids;
}

void ConversationModel::setDraft(const QString& convId, const QString& text) {
    const QString clean = text.trimmed().isEmpty() ? QString() : text;
    if (m_drafts.value(convId) == clean) return;
    if (clean.isEmpty()) m_drafts.remove(convId);
    else m_drafts.insert(convId, clean);
    for (int row = 0; row < m_filteredItems.size(); ++row) {
        if (m_filteredItems[row].id != convId) continue;
        emit dataChanged(index(row), index(row), {DraftRole});
        break;
    }
}

void ConversationModel::setMemberAvatars(const QString& convId, const QVariantList& members) {
    if (m_memberAvatars.value(convId) == members) return;
    if (members.isEmpty()) m_memberAvatars.remove(convId);
    else m_memberAvatars.insert(convId, members);
    for (int row = 0; row < m_filteredItems.size(); ++row) {
        if (m_filteredItems[row].id != convId) continue;
        emit dataChanged(index(row), index(row), {MemberAvatarsRole});
        break;
    }
}

void ConversationModel::clearDrafts() {
    if (m_drafts.isEmpty()) return;
    m_drafts.clear();
    if (!m_filteredItems.isEmpty()) emit dataChanged(index(0), index(m_filteredItems.size() - 1), {DraftRole});
}

void ConversationModel::updateLastMessage(const QString& convId, const QString& message, const QString& timeStr,
                                          const QString& senderPrefix, bool updatePrefix) {
    const int i = indexOf(convId);
    if (i < 0) return;
    auto& item = m_allItems[i];
    const bool sameMsg = item.lastMessage == message && item.timestampStr == timeStr;
    const bool samePrefix = !updatePrefix || item.senderPrefix == senderPrefix;
    if (sameMsg && samePrefix) return;
    item.lastMessage = message;
    item.timestampStr = timeStr;
    if (updatePrefix) item.senderPrefix = senderPrefix;
    applyFilterFor(convId);
}

void ConversationModel::clearUnread(const QString& convId) {
    const int i = indexOf(convId);
    if (i < 0 || (m_allItems[i].unreadCount == 0 && !m_allItems[i].hasUnreadMention)) return;
    m_allItems[i].unreadCount = 0;
    m_allItems[i].hasUnreadMention = false;
    applyFilterFor(convId);
    emitUnreadChanged();
}

void ConversationModel::setUnreadCount(const QString& convId, int count) {
    const int i = indexOf(convId);
    if (i < 0) return;
    auto& item = m_allItems[i];
    const bool mentionCleared = count == 0 && item.hasUnreadMention;
    if (count == 0) item.hasUnreadMention = false;
    if (item.unreadCount == qMax(0, count) && !mentionCleared) return;
    item.unreadCount = qMax(0, count);
    applyFilterFor(convId);
    emitUnreadChanged();
}

qint64 ConversationModel::lastTsOf(const QString& convId) const {
    const int i = indexOf(convId);
    return i >= 0 ? m_allItems[i].lastTs : 0;
}

void ConversationModel::replaceLastTs(const QString& convId, qint64 from, qint64 to) {
    const int i = indexOf(convId);
    if (i < 0 || from <= 0 || from == to || m_allItems[i].lastTs != from) return;
    m_allItems[i].lastTs = to;
    applyFilterFor(convId);
}

void ConversationModel::removeConversation(const QString& convId) {
    const int i = indexOf(convId);
    if (i < 0) return;
    m_allItems.remove(i);
    m_drafts.remove(convId);
    m_memberAvatars.remove(convId);
    reindex();
    applyFilter();
    emitUnreadChanged();
}

int ConversationModel::totalUnreadCount() const {
    int total = 0;
    for (const auto& item : m_allItems) {
        if (!m_hiddenIds.contains(item.id)) total += item.unreadCount;
    }
    return total;
}

int ConversationModel::archivedUnreadCount() const {
    if (!m_splitPriorityInbox) return 0;
    int total = 0;
    for (const auto& item : m_allItems) {
        if (!m_hiddenIds.contains(item.id) && m_archivedIds.contains(item.id)) {
            total += item.unreadCount;
        }
    }
    return total;
}

int ConversationModel::unreadChatCount() const {
    int total = 0;
    for (const auto& item : m_allItems) {
        if (item.unreadCount > 0 && !m_hiddenIds.contains(item.id) && !m_archivedIds.contains(item.id)) total += 1;
    }
    return total;
}

QVariantList ConversationModel::pinnedPeople() const {
    QVariantList out;
    for (const auto& item : m_allItems) {
        if (!item.isPinned || item.isGroup) continue;
        if (m_hiddenIds.contains(item.id) || m_archivedIds.contains(item.id)) continue;
        if (isSystemOrOfficial(item)) continue;
        out.append(QVariantMap{{QStringLiteral("id"), item.id},
                               {QStringLiteral("name"), item.name},
                               {QStringLiteral("avatar"), item.avatarUrl}});
    }
    return out;
}

bool ConversationModel::hasAnyUnreadMention() const {
    for (const auto& item : m_allItems) {
        if (item.unreadCount > 0 && item.hasUnreadMention && !m_hiddenIds.contains(item.id)) return true;
    }
    return false;
}

bool ConversationModel::allUnreadMuted() const {
    bool anyUnread = false;
    for (const auto& item : m_allItems) {
        if (item.unreadCount <= 0 || m_hiddenIds.contains(item.id)) continue;
        if (!item.isMuted) return false;
        anyUnread = true;
    }
    return anyUnread;
}

void ConversationModel::clearAll() {
    beginResetModel();
    m_allItems.clear();
    m_filteredItems.clear();
    m_index.clear();
    m_foldCache.clear();
    m_drafts.clear();
    m_memberAvatars.clear();
    m_hiddenIds.clear();
    m_hiddenPinReveal = false;
    m_archivedIds.clear();
    m_splitPriorityInbox = true;
    m_friendsKnown = false;
    m_friendIds.clear();
    m_officialIds.clear();
    m_myUid.clear();
    m_labels.clear();
    m_activeCategory = QStringLiteral("priority");
    m_searchQuery.clear();
    m_labelFilter = 0;
    m_typeFilter = QStringLiteral("all");
    m_viewMode = QStringLiteral("normal");
    m_batchDepth = 0;
    m_filterDirty = false;
    m_resetPending = false;
    m_unreadDirty = false;
    endResetModel();
    emit filterChanged();
    emit unreadCountChanged(0, false, false);
}

}
