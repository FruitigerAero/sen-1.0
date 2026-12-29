#include "api_config.h"
#include "zalo_client_internal.h"

#include <QScopeGuard>

namespace Sen::Core::Network {

using namespace Detail;

namespace {
bool mentionsSelfOrAll(const QJsonObject& raw, const QString& myUid) {
    for (const QJsonValue& v : raw.value(QLatin1String("mentions")).toArray()) {
        const QString uid = idOf(v.toObject().value(QLatin1String("uid")));
        if (!uid.isEmpty() && (uid == myUid || uid == QLatin1String("-1"))) return true;
    }
    return false;
}
}

qint64 ZaloClient::clearOfflineMessages() {
    if (!m_offlineStore) return 0;
    // A running phone sync would re-save imported chunks into the cleared
    // database; cancel it first, like logout does.
    if (m_historySync) m_historySync->cancel();
    setMobileSyncState(0, QString(), 0);
    const qint64 freed = m_offlineStore->clearMessages();
    m_messageModel->clearAll();
    m_rawMessages.clear();
    m_messageThread.clear();
    m_cacheMerged.clear();
    m_residentThreads.clear();
    m_historyLoaded.clear();
    m_historyExhausted.clear();
    m_cloudPageState.clear();
    m_reactions.clear();
    m_reactedIds.clear();
    m_reactionClearedTs.clear();
    m_reactedIdsLoaded = false;
    resetReadPoints();
    refreshUnreadReactions();
    if (!m_currentConvId.isEmpty()) m_messageModel->loadConversation(m_currentConvId);
    emit currentConversationChanged();
    emit conversationStatusChanged();
    return freed;
}

bool ZaloClient::loadOfflineCache() {
    if (!m_offlineStore || m_cachedUid.isEmpty() || m_offlineStore->ownerUid() != m_cachedUid) return false;
    if (m_myUid.isEmpty()) m_myUid = m_cachedUid;
    m_draftAndReplyLaterStore->loadDrafts();
    for (const auto& p : m_offlineStore->loadProfiles()) {
        if (p.isGroup) {
            m_groups[p.id] = {p.name, p.avatar, p.memberCount};
            m_groupIds.insert(p.id);
        } else {
            if (!m_users.contains(p.id)) m_users[p.id] = {p.name, p.avatar, 0};
            if (p.isFriend) {
                m_friendIds.insert(p.id);
                m_friendsKnown = true;
            }
            if (p.isOfficial && !p.isFriend) m_officialIds.insert(p.id);
        }
    }
    const auto convs = m_offlineStore->loadConversations();
    QStringList needPrefix;
    for (const auto& c : convs)
        if (c.isGroup && c.senderPrefix.isEmpty() && !c.lastMessage.isEmpty()) needPrefix.append(c.id);
    const auto latestByConv = m_offlineStore->loadLatestMessages(needPrefix);
    const QString myUid = m_myUid;
    const QSet<QString> mentioned = m_offlineStore->conversationsWithUnreadMatching(
        [&myUid](const QJsonObject& raw) { return mentionsSelfOrAll(raw, myUid); });
    m_conversationModel->beginBatch();
    struct BatchGuard {
        Models::ConversationModel* model;
        ~BatchGuard() { model->endBatch(); }
    } batchGuard{m_conversationModel};
    for (const auto& c : convs) {
        Models::ConversationItem item = c;
        if (item.name.compare(QLatin1String("Cloud của tôi"), Qt::CaseInsensitive) == 0
            || item.name.compare(QLatin1String("My Cloud"), Qt::CaseInsensitive) == 0
            || item.name.compare(QLatin1String("Truyền File"), Qt::CaseInsensitive) == 0) {
            item.name = L("My Documents", "My Documents");
        }
        item.isOnline = false;
        item.hasUnreadMention = item.unreadCount > 0 && mentioned.contains(item.id);
        if (item.isMuted) m_mutedIds.insert(item.id);
        if (item.isGroup) m_groupIds.insert(item.id);
        if (item.isGroup && item.senderPrefix.isEmpty() && !item.lastMessage.isEmpty()) {
            const auto latest = latestByConv.constFind(item.id);
            if (latest != latestByConv.cend()) {
                const auto& last = *latest;
                item.senderPrefix = previewPrefixFor(last, true);
                if (!last.isMine && last.messageType != QLatin1String("system") && !last.senderId.isEmpty()) {
                    m_lastGroupSender.insert(item.id, {last.senderId, item.lastTs});
                    if (item.senderPrefix.isEmpty() && !m_users.contains(last.senderId)) {
                        m_pendingUserLookups.insert(last.senderId);
                        if (m_userLookupTimer) m_userLookupTimer->start();
                    }
                }
                if (!item.senderPrefix.isEmpty()) m_offlineStore->saveConversation(item);
            }
        }
        m_conversationModel->upsertConversation(item);
    }
    if (m_labelManager && !m_labelManager->loaded() && m_offlineStore) {
        const QString cachedLabels = m_offlineStore->metaValue(QStringLiteral("labels_cache"));
        if (!cachedLabels.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(cachedLabels.toUtf8());
            if (doc.isObject()) m_labelManager->applyCached(doc.object());
        }
    }
    rebuildContacts();
    purgeExpiredMessages();
    migrateCachedParses();
    return !convs.isEmpty();
}

void ZaloClient::migrateCachedParses() {
    if (!m_offlineStore) return;
    const QString version = QString::number(kCacheParseVersion);
    if (m_offlineStore->metaValue(QStringLiteral("parse_version")) == version) return;
    const QSet<QString> touched = m_offlineStore->reparseStored(
        [this](const QJsonObject& raw, bool isGroup, Models::MessageItem* out) {
            const QString msgType = raw.value("msgType").toString();
            const QJsonValue content = raw.value("content");
            const bool webchatNotice = msgType == QLatin1String("webchat")
                && (content.isObject() || (content.isString() && (content.toString().trimmed().startsWith(QLatin1Char('{'))
                                                                  || isFriendSystemNoticeText(content.toString()))));
            if (!isReparsedOnLoad(msgType) && !webchatNotice && !raw.contains("quote")
                && !raw.contains("mentions")) return false;
            QString thread, preview;
            *out = toMessageItem(raw, isGroup, &thread, &preview);
            return out->messageType != QLatin1String("poll_update");
        });
    m_conversationModel->beginBatch();
    m_offlineStore->beginBatch();
    const auto batch = qScopeGuard([this]() {
        m_offlineStore->endBatch();
        m_conversationModel->endBatch();
    });
    for (const QString& convId : touched) {
        const auto latest = m_offlineStore->loadMessages(convId, nullptr, 1, 0);
        if (!latest.isEmpty()) {
            const QString prefix = previewPrefixFor(latest.first(), isGroupThread(convId));
            m_conversationModel->updateLastMessage(convId, latest.first().text, latest.first().timeStr, prefix, true);
            m_offlineStore->saveConversation(m_conversationModel->conversation(convId));
        }
    }
    m_offlineStore->setMetaValue(QStringLiteral("parse_version"), version);
}

void ZaloClient::purgeExpiredMessages() {
    if (!m_offlineStore) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QSet<QString> touched;
    for (const auto& [convId, msgId] : m_offlineStore->purgeExpired(now)) {
        m_messageModel->removeMessage(convId, msgId);
        m_rawMessages.remove(msgId);
        touched.insert(convId);
    }
    revalidateReplyTarget();
    if (!touched.isEmpty()) refreshUnreadReactions();
    for (const QString& convId : std::as_const(touched)) {
        const auto latest = m_offlineStore->loadMessages(convId, nullptr, 1, 0);
        const QString prefix = latest.isEmpty() ? QString() : previewPrefixFor(latest.first(), isGroupThread(convId));
        m_conversationModel->updateLastMessage(convId, latest.isEmpty() ? QString() : latest.first().text,
                                               latest.isEmpty() ? QString() : latest.first().timeStr, prefix, true);
        m_offlineStore->saveConversation(m_conversationModel->conversation(convId));
    }
    scheduleExpiry();
}

QJsonArray ZaloClient::withoutServerCopies(const QJsonArray& messages, bool isGroup, int* dropped) {
    if (!m_offlineStore) return messages;
    QHash<QString, QString> serverIds;
    QJsonArray out;
    for (const QJsonValue& v : messages) {
        QJsonObject msg = v.toObject();
        const QString id = msg.value("msgId").toString();
        if (Sync::MobileHistorySync::isPhoneLocalId(id)) {
            const QString from = idOf(msg.value("uidFrom"));
            const bool mine = from == QLatin1String("0") || from == m_myUid;
            const QString thread = (isGroup || mine) ? idOf(msg.value("idTo")) : from;
            const QString serverId =
                m_offlineStore->serverCopyOf(thread, msg.value("cliMsgId").toVariant().toString(), from, mine);
            if (!serverId.isEmpty()) {
                serverIds.insert(id, serverId);
                if (dropped) ++*dropped;
                continue;
            }
        }
        if (msg.value("msgType").toString() == QLatin1String("chat.undo")) {
            QJsonObject content = msg.value("content").toObject();
            const QString serverId = serverIds.value(content.value("globalMsgId").toString());
            if (!serverId.isEmpty()) {
                content["globalMsgId"] = serverId;
                msg["content"] = content;
                msg["msgId"] = QStringLiteral("undo:%1").arg(serverId);
                out.append(msg);
                continue;
            }
        }
        out.append(v);
    }
    return out;
}

int ZaloClient::applyCorrectedSenders(const QHash<QString, QString>& senders) {
    if (senders.isEmpty() || !m_offlineStore) return 0;
    const int changed = m_offlineStore->correctMessageSenders(senders);
    for (auto it = senders.cbegin(); it != senders.cend(); ++it) {
        const QString thread = m_messageThread.value(it.key());
        if (thread.isEmpty()) continue;
        const Models::MessageItem shown = m_messageModel->message(thread, it.key());
        if (shown.id.isEmpty() || shown.isMine || shown.senderId == it.value()) continue;
        m_messageModel->setSender(thread, it.key(), it.value());
        auto raw = m_rawMessages.find(it.key());
        if (raw != m_rawMessages.end()) raw->insert(QStringLiteral("uidFrom"), it.value());
    }
    return changed;
}

void ZaloClient::scheduleExpiry() {
    if (!m_offlineStore) return;
    if (!m_expiryTimer) {
        m_expiryTimer = new QTimer(this);
        m_expiryTimer->setSingleShot(true);
        connect(m_expiryTimer, &QTimer::timeout, this, &ZaloClient::purgeExpiredMessages);
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 next = m_offlineStore->nextExpiry(now);
    if (next <= 0) {
        m_expiryTimer->stop();
        return;
    }
    m_expiryTimer->start(int(qBound<qint64>(1000, next - now + 500, 6LL * 60 * 60 * 1000)));
}

void ZaloClient::refreshPhoneImportedThreads() {
    const QSet<QString> threads = m_phoneImportedResident;
    m_phoneImportedResident.clear();
    for (const QString& thread : threads) {
        m_cacheMerged.remove(thread);
        if (thread != m_currentConvId) continue;
        mergeCachedThread(thread);
        m_messageModel->loadConversation(thread);
    }
}

void ZaloClient::mergeCachedThread(const QString& convId) {
    if (!m_offlineStore || convId.isEmpty() || m_cacheMerged.contains(convId)) return;
    if (m_offlineStore->ownerUid().isEmpty() || m_offlineStore->ownerUid() != (m_myUid.isEmpty() ? m_cachedUid : m_myUid)) {
        return;
    }
    m_cacheMerged.insert(convId);
    QHash<QString, QJsonObject> raws;
    const auto cached = m_offlineStore->loadMessages(convId, &raws, kCachePageRows);
    if (cached.isEmpty()) m_cacheFloor.remove(convId);
    else m_cacheFloor.insert(convId, cached.first().ts);
    mergeCacheRows(convId, cached, raws);
}

qint64 ZaloClient::oldestCacheRowid(const QString& convId, qint64 oldestTs) {
    qint64 rowid = m_messageModel->oldestRowid(convId);
    if (rowid > 0) return rowid;
    // The oldest model row may have arrived live/from network history and
    // never carried a cache rowid; resolve its DB rowid by message id.
    for (const auto& m : m_messageModel->threadOf(convId)) {
        if (m.ts == oldestTs && !m.id.isEmpty()) {
            rowid = m_offlineStore->messageRowid(m.id);
            if (rowid > 0) return rowid;
        }
    }
    return std::numeric_limits<qint64>::max();
}

bool ZaloClient::loadOlderFromCache(const QString& convId) {
    if (!cacheUsable() || !m_cacheMerged.contains(convId)) return false;
    qint64 floor = qMax(m_cacheFloor.value(convId), m_messageModel->oldestTimestamp(convId));
    if (floor <= 0) return false;
    const int before = m_messageModel->threadSize(convId);
    while (true) {
        const qint64 oldest = m_messageModel->oldestTimestamp(convId);
        const qint64 beforeRowid = oldest == floor ? oldestCacheRowid(convId, floor)
                                                   : std::numeric_limits<qint64>::max();
        QHash<QString, QJsonObject> raws;
        const auto rows = m_offlineStore->loadMessages(convId, &raws, kCachePageRows + 1, floor, beforeRowid);
        if (rows.isEmpty()) break;
        const qint64 next = rows.first().ts;
        mergeCacheRows(convId, rows, raws);
        const bool stuck = next >= floor || rows.size() <= kCachePageRows;
        floor = qMin(floor, next);
        if (stuck || m_messageModel->threadSize(convId) > before) break;
    }
    m_cacheFloor.insert(convId, floor);
    return m_messageModel->threadSize(convId) > before;
}

QJsonObject ZaloClient::rawMessage(const QString& msgId) const {
    if (msgId.isEmpty()) return {};
    const auto it = m_rawMessages.constFind(msgId);
    if (it != m_rawMessages.constEnd()) return it.value();
    if (!m_messageThread.contains(msgId) || !cacheUsable()) return {};
    return m_offlineStore->rawMessage(msgId);
}

void ZaloClient::mergeCacheRows(const QString& convId, QVector<Models::MessageItem> rows,
                                const QHash<QString, QJsonObject>& raws) {
    for (const auto& row : rows) m_messageThread.insert(row.id, convId);
    if (rows.isEmpty()) return;
    const bool isGroup = isGroupThread(convId);
    for (Models::MessageItem& row : rows) {
        const QJsonObject raw = raws.value(row.id);
        if (!raw.isEmpty() && !row.isRecalled) {
            const QJsonArray seenUids = raw.value(QLatin1String("seenUids")).toArray();
            for (const QJsonValue& v : seenUids) {
                const QString u = idOf(v);
                if (!u.isEmpty() && u != QLatin1String("0") && !row.seenUids.contains(u)) row.seenUids.append(u);
            }
            const QString type = raw.value("msgType").toString();
            if (raw.contains("mentions") || raw.contains("quote") || raw.contains(QStringLiteral("textProperties"))
                || raw.contains(QStringLiteral("propertyExt")) || isReparsedOnLoad(type)) {
                QString thread, preview;
                Models::MessageItem rebuilt = toMessageItem(raw, isGroup, &thread, &preview);
                if (rebuilt.messageType == QLatin1String("poll_update")) continue;
                rebuilt.id = row.id;
                rebuilt.rowid = row.rowid;
                rebuilt.status = row.status;
                rebuilt.reaction = row.reaction;
                for (const QString& u : row.seenUids) {
                    if (!rebuilt.seenUids.contains(u)) rebuilt.seenUids.append(u);
                }
                row = rebuilt;
            }
        }
        if (!row.seenUids.isEmpty() && row.isMine && row.status.isEmpty()) row.status = QStringLiteral("seen");
    }
    m_messageModel->mergeMessages(convId, rows);
    if (m_offlineStore) m_offlineStore->beginBatch();
    const auto reactionBatch = qScopeGuard([this]() {
        if (m_offlineStore) m_offlineStore->endBatch();
    });
    for (const auto& item : rows) {
        if (hasReactions(item.id)) refreshReactionSummary(convId, item.id);
        if (item.messageType == "sticker" && !item.extra.contains("sticker")) {
            const qint64 stickerId = raws.value(item.id).value("content").toObject().value("id").toVariant().toLongLong();
            if (stickerId > 0) resolveSticker(convId, item.id, stickerId);
        } else if (item.messageType == "bankcard" && item.extra.value("accountNumber").toString().isEmpty()) {
            const QString dataUrl = item.extra.value("dataUrl").toString();
            if (!dataUrl.isEmpty()) resolveZInstantBankCard(convId, item.id, dataUrl);
        }
    }
}

bool ZaloClient::storeOnlyIngest(bool resident, bool cacheUsable, bool phoneImport) {
    return cacheUsable && (!resident || phoneImport);
}

bool ZaloClient::cacheUsable() const {
    if (!m_offlineStore) return false;
    const QString owner = m_offlineStore->ownerUid();
    return !owner.isEmpty() && owner == (m_myUid.isEmpty() ? m_cachedUid : m_myUid);
}

bool ZaloClient::isThreadResident(const QString& convId) const {
    return convId == m_currentConvId || m_cacheMerged.contains(convId) || m_messageModel->threadSize(convId) > 0;
}

void ZaloClient::touchResidentThread(const QString& convId) {
    if (convId.isEmpty()) return;
    m_residentThreads.removeAll(convId);
    m_residentThreads.append(convId);
}

void ZaloClient::evictColdThreads(int maxResident) {
    if (!cacheUsable()) return;
    constexpr int kResidentMessageBudget = 400;
    constexpr int kInactiveThreadWindow = 100;
    constexpr int kMinResidentThreads = 1;
    for (const QString& t : m_residentThreads) {
        if (t != m_currentConvId && !m_messageModel->hasLocalEcho(t)) {
            m_messageModel->trimThreadWindow(t, kInactiveThreadWindow);
        }
    }
    int residentMessages = 0;
    const QStringList& residentThreads = m_residentThreads;
    for (const QString& t : residentThreads) residentMessages += m_messageModel->threadSize(t);
    if (m_residentThreads.size() <= maxResident && residentMessages <= kResidentMessageBudget) return;
    QSet<QString> evicted;
    const auto stillOver = [&]() {
        const int remaining = m_residentThreads.size() - int(evicted.size());
        return remaining > maxResident || (residentMessages > kResidentMessageBudget && remaining > kMinResidentThreads);
    };
    for (int i = 0; i < m_residentThreads.size() && stillOver(); ++i) {
        const QString t = m_residentThreads.at(i);
        if (t == m_currentConvId || m_messageModel->hasLocalEcho(t)) continue;
        evicted.insert(t);
        residentMessages -= m_messageModel->threadSize(t);
    }
    if (evicted.isEmpty()) return;
    for (auto it = m_messageThread.begin(); it != m_messageThread.end();) {
        if (evicted.contains(it.value())) {
            m_rawMessages.remove(it.key());
            m_reactions.remove(it.key());
            m_seenSent.remove(it.key());
            it = m_messageThread.erase(it);
        } else {
            ++it;
        }
    }
    for (const QString& t : evicted) {
        m_messageModel->clearThread(t);
        m_serverSharedMedia.remove(t);
        m_cacheMerged.remove(t);
        m_residentThreads.removeAll(t);
    }
    releaseFreedMemory();
}

void ZaloClient::requestMemoryTrim() {
    if (m_memoryTrimTimer) m_memoryTrimTimer->start();
}

void ZaloClient::trimMemoryForBackground() {
    if (cacheUsable()) {
        m_rawMessages.clear();
        m_rawMessages.squeeze();
        evictColdThreads(m_currentConvId.isEmpty() ? 0 : 1);
    }
    m_groupMembersCache.clear();
    const bool compositesPending = m_compositeLookupInFlight || !m_compositeLookups.isEmpty();
    for (auto it = m_groupRosters.begin(); it != m_groupRosters.end(); ++it) {
        if (it.key() == m_currentConvId || (compositesPending && m_groups.value(it.key()).avatar.isEmpty())) continue;
        it->members = QStringList();
    }
    if (m_messageModel) m_messageModel->clearRichTextCache();
    if (m_stickerStore) m_stickerStore->releaseInfo();
    m_serverSharedMedia.clear();
    m_bankCardFetching.clear();
    if (m_storage) {
        m_storage->cleanAvatarMemory();
        Platform::StorageManager::cleanTemporaryFiles();
    }
    const bool wasTyping = !m_typingUntil.isEmpty();
    for (auto it = m_typingUntil.cbegin(); it != m_typingUntil.cend(); ++it) {
        m_conversationModel->setTyping(it.key(), false);
    }
    if (m_typingTimer) m_typingTimer->stop();
    m_typingUser.clear();
    m_typingUntil.clear();
    if (wasTyping) emit conversationStatusChanged();
    if (m_seenSent.size() > 5000) {
        m_seenSent.clear();
        m_seenSent.squeeze();
    }
    releaseFreedMemory();
}

void ZaloClient::setWindowVisible(bool visible) {
    if (m_windowVisible == visible) return;
    m_windowVisible = visible;
    if (!m_presenceTimer) return;
    if (visible && m_isLoggedIn) {
        if (!m_currentConvId.isEmpty()) sendSeenForCurrent();
        scheduleReadPointSync(1000);
        refreshPresence();
        if (!m_presenceTimer->isActive()) m_presenceTimer->start();
    } else {
        m_presenceTimer->stop();
    }
}

void ZaloClient::setWindowViewing(bool viewing) {
    if (m_windowViewing == viewing) return;
    m_windowViewing = viewing;
    if (!viewing || !m_isLoggedIn || m_currentConvId.isEmpty()) return;
    if (m_markedUnread.contains(m_currentConvId)) return;
    if (m_conversationModel->conversation(m_currentConvId).unreadCount > 0) {
        markThreadRead(m_currentConvId);
        emit conversationStatusChanged();
    } else {
        sendSeenForCurrent();
    }
}

void ZaloClient::rememberMessageId(const QString& msgId) {
    constexpr int kMaxRecentIds = 5000;
    if (msgId.isEmpty() || m_recentIds.contains(msgId)) return;
    m_recentIds.insert(msgId);
    m_recentIdOrder.append(msgId);
    while (m_recentIdOrder.size() > kMaxRecentIds) m_recentIds.remove(m_recentIdOrder.takeFirst());
}

namespace {

void returnFreedHeap() {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

}

void ZaloClient::releaseFreedMemory() {
    if (!m_trimTimer) {
        m_trimTimer = new QTimer(this);
        m_trimTimer->setSingleShot(true);
        m_trimTimer->setInterval(2000);
        connect(m_trimTimer, &QTimer::timeout, this, [this]() {
            if (!m_windowVisible) returnFreedHeap();
        });
    }
    m_trimTimer->start();
}

void ZaloClient::startIdleMemoryTrim() {
    if (m_idleTrimTimer) return;
    m_idleTrimTimer = new QTimer(this);
    m_idleTrimTimer->setInterval(5 * 60 * 1000);
    connect(m_idleTrimTimer, &QTimer::timeout, this, [this]() {
        if (!m_windowVisible) returnFreedHeap();
    });
    m_idleTrimTimer->start();
}

void ZaloClient::persistMessage(const QString& convId, const QString& msgId) {
    if (!m_offlineStore || convId.isEmpty() || msgId.isEmpty()) return;
    const Models::MessageItem item = m_messageModel->message(convId, msgId);
    if (item.id.isEmpty()) return;
    if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG")) {
        fprintf(stderr, "[attach] persistMessage conv=%s msgId=%s cliMsgId=%s type=%s mediaUrl=%s href=%s\n",
                qPrintable(convId), qPrintable(item.id), qPrintable(item.cliMsgId),
                qPrintable(item.messageType), qPrintable(stripUrlQueryForDebug(item.mediaUrl)),
                qPrintable(stripUrlQueryForDebug(item.href)));
    }
    m_offlineStore->saveMessage(convId, item, m_rawMessages.value(msgId), isGroupThread(convId));
}

void ZaloClient::persistProfile(const QString& id, bool isGroup) {
    if (!m_offlineStore || id.isEmpty() || m_myUid.isEmpty()) return;
    const Profile p = isGroup ? m_groups.value(id) : m_users.value(id);
    m_offlineStore->saveProfile({id, p.name, p.avatar, isGroup, p.memberCount, !isGroup && m_friendIds.contains(id),
                                 !isGroup && m_officialIds.contains(id)});
}


} // namespace Sen::Core::Network
