#pragma once

#include <QtQml/qqmlregistration.h>

#include <QObject>
#include <QString>
#include <QHash>
#include <QStringList>
#include <QSet>
#include <QFuture>
#include <QJsonObject>
#include <QPair>
#include <functional>
#include <QVector>
#include <QSqlDatabase>
#include <QSqlQuery>

#include <limits>
#include <memory>

#include "models/conversation_model.h"
#include "models/message_model.h"

namespace Sen::Core::Offline {

class ZaloOfflineStore : public QObject {
    Q_OBJECT
    QML_ANONYMOUS

public:
    explicit ZaloOfflineStore(QObject* parent = nullptr);
    ~ZaloOfflineStore();

    bool isOfflineActive() const { return m_isOfflineActive; }
    QString syncState() const { return m_syncState; }
    bool isDegraded() const { return !m_db.isOpen() && !m_databaseError.isEmpty(); }
    QString databaseError() const { return m_databaseError; }

    struct CachedProfile {
        QString id;
        QString name;
        QString avatar;
        bool isGroup{false};
        int memberCount{0};
        bool isFriend{false};
        bool isOfficial{false};
    };

    Q_INVOKABLE bool initializeDatabase(const QString& customPath = QString());
    void migrateStorage();
    bool isDatabaseOpen() const { return m_db.isOpen(); }
    QString databasePath() const { return m_dbPath; }
    QString connectionNameForTesting() const { return m_db.connectionName(); }

    // cli_msg_id lookups. The redundant "cli_msg_id <> ''" lets SQLite use the partial cli indexes; without
    // it the bound :cli can't be proven non-empty and SQLite falls back to a scan. Public for plan tests.
    static constexpr const char* kSqlFindCliDuplicates =
        "SELECT id, sender_id FROM messages WHERE conv_id = :conv AND cli_msg_id = :cli AND cli_msg_id <> '' "
        "AND id <> :id;";
    static constexpr const char* kSqlTsByCliId =
        "SELECT ts, conv_id FROM messages WHERE cli_msg_id = :cli AND cli_msg_id <> '' LIMIT 1;";
    static constexpr const char* kSqlIdByCliId =
        "SELECT id FROM messages WHERE cli_msg_id = :cli AND cli_msg_id <> '' LIMIT 1;";
    static constexpr const char* kSqlIdByConvAndCliId =
        "SELECT id FROM messages WHERE conv_id = :c AND cli_msg_id = :cli AND cli_msg_id <> '' LIMIT 1;";
    static constexpr const char* kSqlNextExpiry =
        "SELECT MIN(expire_on) FROM messages WHERE expire_on > 0 AND expire_on > :now;";
    QString ownerUid() const;
    bool bindOwner(const QString& uid);
    void clearCache();
    qint64 storageBytes() const;
    qint64 clearMessages();
    bool saveConversation(const Models::ConversationItem& item);
    QHash<QString, QString> loadReadPoints();
    bool saveReadPoint(const QString& convId, const QString& msgId);
    QVector<Models::ConversationItem> loadConversations();
    bool saveMessage(const QString& convId, const Models::MessageItem& item, const QJsonObject& raw = {},
                     bool isGroup = false);
    struct SaveStats {
        int inserted{0};
        int updated{0};
        int deduped{0};
        int failed{0};
    };
    SaveStats saveStats() const { return m_saveStats; }
    bool recordGroupSeen(const QString& msgId, const QString& userId);
    QVector<Models::MessageItem> loadMessages(const QString& convId, QHash<QString, QJsonObject>* raws = nullptr,
                                              int limit = 2000, qint64 beforeTs = 0,
                                              qint64 beforeRowid = std::numeric_limits<qint64>::max());
    QHash<QString, Models::MessageItem> loadLatestMessages(const QStringList& convIds);
    QHash<QString, qint64> latestMessageTimestamps() const;
    QJsonObject rawMessage(const QString& msgId) const;

    struct SearchHit {
        QString msgId;
        QString convId;
        QString senderName;
        QString text;
        qint64 ts{0};
        QString senderId;
        QString senderAvatar;
        bool isMine{false};
    };
    QVector<SearchHit> searchMessages(const QString& query, const QString& convId = QString(), int limit = 200) const;
    QVector<SearchHit> searchFiles(const QString& query, int limit = 30) const;
    QFuture<QVector<SearchHit>> searchFilesAsync(const QString& query, int limit = 30) const;
    static QString ftsQuery(const QString& input);
    bool ftsAvailable() const { return m_ftsAvailable; }
#ifdef SEN_TESTING
    void setFtsAvailableForTesting(bool available) { m_ftsAvailable = available; }
#endif
    qint64 messageTs(const QString& msgId, QString* convId = nullptr) const;
    QString latestOwnMessageIdAtOrBefore(const QString& convId, qint64 ts) const;
    qint64 messageRowid(const QString& msgId) const;
    int countMessagesBetween(const QString& convId, qint64 fromTs, qint64 toTs) const;
    using RawMatcher = std::function<bool(const QJsonObject& raw)>;
    QSet<QString> conversationsWithUnreadMatching(const RawMatcher& matches) const;
    bool hasAnyMessages() const;
    int countMessagesUpTo(int limit) const;
    static QByteArray encodeRaw(const QJsonObject& raw);
    static QJsonObject decodeRaw(const QVariant& stored);
    static QJsonObject recalledRaw(const QJsonObject& raw);
    void maintenance();
    bool markRecalled(const QString& convId, const QString& msgId, const QString& placeholder);
    bool deleteMessage(const QString& msgId);
    static qint64 expiryOf(const QJsonObject& raw, qint64 ts);
    static bool isAnimatedImageHref(const QString& msgType, const QString& href);
    QVector<QPair<QString, QString>> purgeExpired(qint64 now);
    qint64 nextExpiry(qint64 now) const;
    QString metaValue(const QString& key) const;
    // Newest stored message id per thread type — used as the realtime replay
    // cursor so Zalo resends messages missed while the app was closed.
    QString newestMessageId(bool group) const;
    void setMetaValue(const QString& key, const QString& value);
    QSet<QString> existingMessageIds(const QStringList& ids);
    QHash<QString, qint64> syncCheckpoints();
    bool saveSyncCheckpoints(const QHash<QString, qint64>& checkpoints);
    using StoredReparseFn = std::function<bool(const QJsonObject& raw, bool isGroup, Models::MessageItem* out)>;
    QSet<QString> reparseStored(const StoredReparseFn& fn);
    bool reparseStoredChunk(const StoredReparseFn& fn, qint64& afterRowId, int limit, QSet<QString>& touched);
    bool deleteMessagesUpTo(const QString& convId, const QString& lastMsgId);
    int countIncomingAfter(const QString& convId, qulonglong readPoint) const;
    bool dropEmptyConversation(const QString& convId);
    bool saveProfile(const CachedProfile& profile);
    QString pragmaForTesting(const QString& name) const;
    struct ReactionEvent {
        QString uid;
        QString icon;
        QString eventId;
        qint64 ts{0};
    };
    bool addReactionEvent(const QString& msgId, const QString& uid, const QString& icon, const QString& eventId, qint64 ts);
    bool removeReactionEvent(const QString& msgId, const QString& eventId);
    bool clearReactions(const QString& msgId, const QString& uid);
    QVector<ReactionEvent> reactionEventsOf(const QString& msgId) const;
    QSet<QString> reactedMessageIds() const;
    struct UnreadReaction {
        QString msgId;
        QString eventId;
        QString uid;
        QString icon;
        qint64 ts{0};
        qint64 msgTs{0};
    };
    bool addUnreadReaction(const QString& convId, const QString& msgId, const QString& eventId, const QString& uid,
                           const QString& icon, qint64 ts);
    bool removeUnreadReactions(const QString& msgId, const QString& uid = QString());
    QVector<UnreadReaction> unreadReactionsOf(const QString& convId) const;
    int isMineMessage(const QString& msgId) const;
    QString resolveMessageIdByCliId(const QString& convId, const QString& cliMsgId) const;
    QString messageText(const QString& msgId) const;
    QHash<QString, QString> savedMessageSenders(const QStringList& ids) const;
    int correctMessageSenders(const QHash<QString, QString>& senders);
    QString serverCopyOf(const QString& convId, const QString& cliMsgId, const QString& senderId, bool mine);
    bool setMessageReaction(const QString& msgId, const QString& summary);
    QVector<CachedProfile> loadProfiles();
    bool beginBatch();
    void endBatch();
    bool deleteConversation(const QString& convId);

    Q_INVOKABLE void setOfflineActive(bool active);
    Q_INVOKABLE void startSyncRecovery();

signals:
    void offlineStateChanged(bool active);
    void syncStateChanged(const QString& state);
    void databaseStateChanged();
    void recoveryCompleted(bool success);

private:
    bool m_isOfflineActive{false};
    QString m_syncState{"CONNECTED"};
    QString m_databaseError;
    QString m_dbPath;
    QSqlDatabase m_db;
    std::unique_ptr<QSqlQuery> m_saveMessageQuery;
    std::unique_ptr<QSqlQuery> m_messageExistsQuery;
    SaveStats m_saveStats;
    std::unique_ptr<QSqlQuery> m_checkCliMsgQuery;
    std::unique_ptr<QSqlQuery> m_deleteMessageByIdQuery;
    std::unique_ptr<QSqlQuery> m_ftsRowidQuery;
    std::unique_ptr<QSqlQuery> m_ftsCheckQuery;
    std::unique_ptr<QSqlQuery> m_ftsDeleteQuery;
    std::unique_ptr<QSqlQuery> m_ftsInsertQuery;
    mutable QString m_ownerUid;
    mutable bool m_ownerUidLoaded{false};
    bool m_ftsAvailable{false};
    int m_batchDepth{0};
    void resetCachedQueries();
    void indexMessage(const QString& msgId, const Models::MessageItem& item, qint64 newRowid = -1);
    void scrubRecalled(const QString& msgId);
};

}
