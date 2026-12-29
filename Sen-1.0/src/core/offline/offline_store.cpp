#include "offline_store.h"

#include "../models/text_fold.h"
#include "../network/url_policy.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QStandardPaths>
#include <QSqlQuery>
#include <QSqlError>
#include <QUrl>
#include <QUuid>
#include <QDebug>
#include <QtConcurrent>
#include <QtEndian>

namespace Sen::Core::Offline {

ZaloOfflineStore::ZaloOfflineStore(QObject* parent)
    : QObject(parent) {
    initializeDatabase();
}

ZaloOfflineStore::~ZaloOfflineStore() {
    resetCachedQueries();
    maintenance();
    QString connName = m_db.connectionName();
    if (m_db.isOpen()) {
        if (m_batchDepth > 0) {
            m_db.commit();
            m_batchDepth = 0;
        }
        QSqlQuery q(m_db);
        q.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE);"));
        m_db.close();
    }
    m_db = QSqlDatabase();
    if (!connName.isEmpty()) {
        QSqlDatabase::removeDatabase(connName);
    }
}

void ZaloOfflineStore::resetCachedQueries() {
    m_saveMessageQuery.reset();
    m_messageExistsQuery.reset();
    m_checkCliMsgQuery.reset();
    m_deleteMessageByIdQuery.reset();
    m_ftsRowidQuery.reset();
    m_ftsCheckQuery.reset();
    m_ftsDeleteQuery.reset();
    m_ftsInsertQuery.reset();
}

namespace {
void ensureColumn(QSqlDatabase& db, const QString& table, const QString& column, const QString& type) {
    QSqlQuery info(db);
    info.exec(QStringLiteral("PRAGMA table_info(%1);").arg(table));
    while (info.next()) {
        if (info.value(1).toString() == column) return;
    }
    QSqlQuery alter(db);
    alter.exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3;").arg(table, column, type));
}

// Savepoints work both standalone and inside beginBatch()'s transaction.
struct SqlSavepoint {
    QSqlDatabase& db;
    QString name;
    bool active{false};

    SqlSavepoint(QSqlDatabase& database, const QString& savepoint)
        : db(database), name(savepoint) {
        QSqlQuery q(db);
        active = q.exec(QStringLiteral("SAVEPOINT %1;").arg(name));
    }
    bool release() {
        if (!active) return false;
        QSqlQuery q(db);
        const bool ok = q.exec(QStringLiteral("RELEASE SAVEPOINT %1;").arg(name));
        if (ok) active = false;
        return ok;
    }
    void rollback() {
        if (!active) return;
        QSqlQuery q(db);
        q.exec(QStringLiteral("ROLLBACK TO SAVEPOINT %1;").arg(name));
        q.exec(QStringLiteral("RELEASE SAVEPOINT %1;").arg(name));
        active = false;
    }
    ~SqlSavepoint() { rollback(); }
};

}

bool ZaloOfflineStore::initializeDatabase(const QString& customPath) {
    const bool wasDegraded = isDegraded();
    const QString appDataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(appDataDir);
    QFile::setPermissions(appDataDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner);
    QString dbPath = customPath;
    if (dbPath.isEmpty()) {
        dbPath = QDir(appDataDir).filePath("offline.db");
    }
    m_dbPath = dbPath;

    if (m_db.isOpen()) {
        if (m_batchDepth > 0) { m_db.commit(); m_batchDepth = 0; }
        m_db.close();
    }
    const QString oldConn = m_db.connectionName();
    m_db = QSqlDatabase();
    if (!oldConn.isEmpty()) QSqlDatabase::removeDatabase(oldConn);
    QString connName = QString("offline_store_%1").arg(QUuid::createUuid().toString(QUuid::Id128));
    m_db = QSqlDatabase::addDatabase("QSQLITE", connName);
    m_db.setDatabaseName(dbPath);

    if (!m_db.open()) {
        m_dbPath.clear();
        m_databaseError = m_db.lastError().text();
        if (m_databaseError.isEmpty()) m_databaseError = QStringLiteral("Cannot open offline database: %1").arg(dbPath);
        qWarning() << "[offline] database open failed:" << m_databaseError;
        resetCachedQueries();
        emit databaseStateChanged();
        return false;
    }
    m_ownerUid.clear();
    m_ownerUidLoaded = false;
    resetCachedQueries();
    QFile::setPermissions(dbPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    QSqlQuery q(m_db);
    q.exec("PRAGMA journal_mode=WAL;");
    QFile::setPermissions(dbPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QFile::setPermissions(dbPath + QStringLiteral("-wal"), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QFile::setPermissions(dbPath + QStringLiteral("-shm"), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    q.exec("PRAGMA synchronous=NORMAL;");
    q.exec("PRAGMA cache_size=-2048;");
    q.exec("PRAGMA temp_store=MEMORY;");
    q.exec("PRAGMA mmap_size=0;");
    q.exec("CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);");
    q.exec("CREATE TABLE IF NOT EXISTS sync_checkpoints (partition TEXT PRIMARY KEY, synced_to INTEGER NOT NULL);");
    q.exec("CREATE TABLE IF NOT EXISTS conversations ("
           "id TEXT PRIMARY KEY, "
           "name TEXT, "
           "last_message TEXT, "
           "timestamp_str TEXT, "
           "unread_count INTEGER, "
           "is_online INTEGER, "
           "is_pinned INTEGER, "
           "avatar_url TEXT, "
           "category TEXT, "
           "sender_prefix TEXT"
           ");");
    for (const auto& [col, type] : {std::pair{"last_ts", "INTEGER DEFAULT 0"}, std::pair{"is_group", "INTEGER DEFAULT 0"},
                                     std::pair{"is_muted", "INTEGER DEFAULT 0"},
                                     std::pair{"member_count", "INTEGER DEFAULT 0"}}) {
        ensureColumn(m_db, "conversations", col, type);
    }

    q.exec("CREATE TABLE IF NOT EXISTS messages ("
           "id TEXT PRIMARY KEY, "
           "conv_id TEXT, "
           "sender_name TEXT, "
           "text TEXT, "
           "time_str TEXT, "
           "is_mine INTEGER, "
           "is_e2ee INTEGER, "
           "reaction TEXT, "
           "message_type TEXT, "
           "media_url TEXT"
           ");");
    for (const auto& [col, type] : {std::pair{"ts", "INTEGER DEFAULT 0"}, std::pair{"sender_id", "TEXT"},
                                     std::pair{"sender_avatar", "TEXT"}, std::pair{"status", "TEXT"},
                                     std::pair{"is_recalled", "INTEGER DEFAULT 0"}, std::pair{"cli_msg_id", "TEXT"},
                                     std::pair{"quote_msg_id", "TEXT"}, std::pair{"quote_sender", "TEXT"},
                                     std::pair{"quote_text", "TEXT"}, std::pair{"is_group", "INTEGER DEFAULT 0"},
                                     std::pair{"raw", "TEXT"}, std::pair{"href", "TEXT"},
                                     std::pair{"file_size", "INTEGER DEFAULT 0"}, std::pair{"expire_on", "INTEGER DEFAULT 0"},
                                     std::pair{"seen_uids", "TEXT DEFAULT ''"}}) {
        ensureColumn(m_db, "messages", col, type);
    }
    q.exec("CREATE INDEX IF NOT EXISTS idx_messages_conv_ts ON messages(conv_id, ts);");
    q.exec("CREATE INDEX IF NOT EXISTS idx_messages_conv_cli ON messages(conv_id, cli_msg_id) WHERE cli_msg_id <> '';");
    q.exec("CREATE INDEX IF NOT EXISTS idx_messages_cli ON messages(cli_msg_id) WHERE cli_msg_id <> '';");
    q.exec("CREATE INDEX IF NOT EXISTS idx_messages_expire ON messages(expire_on) WHERE expire_on > 0;");

    q.exec("CREATE TABLE IF NOT EXISTS reactions (msg_id TEXT, uid TEXT, icon TEXT, ts INTEGER DEFAULT 0, "
           "PRIMARY KEY (msg_id, uid));");
    q.exec("CREATE TABLE IF NOT EXISTS reaction_events (msg_id TEXT, uid TEXT, icon TEXT, event_id TEXT, "
           "ts INTEGER DEFAULT 0, PRIMARY KEY (msg_id, event_id));");
    q.exec("INSERT OR IGNORE INTO reaction_events (msg_id, uid, icon, event_id, ts) "
           "SELECT msg_id, uid, icon, 'legacy:' || uid, ts FROM reactions;");
    q.exec("DELETE FROM reactions;");

    q.exec("CREATE TABLE IF NOT EXISTS read_points (conv_id TEXT PRIMARY KEY, msg_id TEXT NOT NULL);");
    q.exec("CREATE TABLE IF NOT EXISTS unread_reactions (conv_id TEXT, msg_id TEXT, event_id TEXT, uid TEXT, "
           "icon TEXT, ts INTEGER DEFAULT 0, PRIMARY KEY (msg_id, event_id));");
    q.exec("CREATE INDEX IF NOT EXISTS idx_unread_reactions_conv ON unread_reactions(conv_id);");

    q.exec("CREATE TABLE IF NOT EXISTS profiles ("
           "id TEXT PRIMARY KEY, name TEXT, avatar TEXT, is_group INTEGER DEFAULT 0, "
           "member_count INTEGER DEFAULT 0, is_friend INTEGER DEFAULT 0);");
    ensureColumn(m_db, "profiles", "is_oa", "INTEGER DEFAULT 0");

    m_ftsAvailable = q.exec("CREATE VIRTUAL TABLE IF NOT EXISTS messages_fts USING fts5(body, tokenize = 'unicode61 remove_diacritics 2');");
    if (m_ftsAvailable) {
        q.exec("CREATE TRIGGER IF NOT EXISTS messages_fts_delete AFTER DELETE ON messages BEGIN "
               "DELETE FROM messages_fts WHERE rowid = old.rowid; END;");
        q.exec("CREATE TRIGGER IF NOT EXISTS messages_fts_recall AFTER UPDATE OF is_recalled ON messages "
               "WHEN new.is_recalled = 1 BEGIN DELETE FROM messages_fts WHERE rowid = old.rowid; END;");
    } else {
        qWarning() << "SQLite without FTS5: message search covers the loaded history only";
        q.exec("DROP TRIGGER IF EXISTS messages_fts_delete;");
        q.exec("DROP TRIGGER IF EXISTS messages_fts_recall;");
    }

    migrateStorage();
    m_databaseError.clear();
    if (wasDegraded) emit databaseStateChanged();
    return true;
}

void ZaloOfflineStore::migrateStorage() {
    if (!m_db.isOpen()) return;
    auto meta = [this](const QString& key) {
        QSqlQuery m(m_db);
        m.prepare("SELECT value FROM meta WHERE key = :k;");
        m.bindValue(":k", key);
        return (m.exec() && m.next()) ? m.value(0).toString() : QString();
    };
    auto setMeta = [this](const QString& key, const QString& value) {
        QSqlQuery m(m_db);
        m.prepare("INSERT INTO meta (key, value) VALUES (:k, :v) ON CONFLICT(key) DO UPDATE SET value = excluded.value;");
        m.bindValue(":k", key);
        m.bindValue(":v", value);
        return m.exec();
    };
    if (meta("media_label_cleanup") != QLatin1String("1")) {
        SqlSavepoint sp(m_db, "migrate_media_label");
        if (!sp.active) return;
        QSqlQuery u(m_db);
        if (!u.exec("UPDATE messages SET text = '' WHERE message_type IN ('image', 'sticker', 'video') "
                    "AND trim(text) LIKE '[%]' AND length(trim(text)) <= 26;")) return;
        if (!setMeta("media_label_cleanup", "1") || !sp.release()) return;
    }
    if (m_ftsAvailable && meta("fts_version") != QLatin1String("1")) {
        SqlSavepoint sp(m_db, "migrate_fts");
        if (!sp.active) return;
        QSqlQuery w(m_db);
        if (!w.exec("DELETE FROM messages_fts;")) return;
        QSqlQuery r(m_db);
        r.setForwardOnly(true);
        if (!r.exec("SELECT rowid, text FROM messages WHERE is_recalled = 0 AND message_type <> 'system' "
                    "AND length(text) > 0;")) return;
        if (!w.prepare("INSERT INTO messages_fts (rowid, body) VALUES (:rowid, :body);")) return;
        while (r.next()) {
            w.bindValue(":rowid", r.value(0));
            w.bindValue(":body", Models::foldForSearch(r.value(1).toString()));
            if (!w.exec()) return;
        }
        if (r.lastError().isValid()) return;
        if (!setMeta("fts_version", "1") || !sp.release()) return;
    }
    if (meta("ttl_version") != QLatin1String("2")) {
        SqlSavepoint sp(m_db, "migrate_ttl");
        if (!sp.active) return;
        QSqlQuery r(m_db);
        r.setForwardOnly(true);
        if (!r.exec("SELECT rowid, raw, ts, expire_on FROM messages WHERE raw IS NOT NULL AND length(raw) > 0;")) return;
        QSqlQuery w(m_db);
        if (!w.prepare("UPDATE messages SET expire_on = :e WHERE rowid = :rowid;")) return;
        while (r.next()) {
            const qint64 expireOn = expiryOf(decodeRaw(r.value(1)), r.value(2).toLongLong());
            if (expireOn == r.value(3).toLongLong()) continue;
            w.bindValue(":e", expireOn);
            w.bindValue(":rowid", r.value(0));
            if (!w.exec()) return;
        }
        if (r.lastError().isValid()) return;
        if (!setMeta("ttl_version", "2") || !sp.release()) return;
    }
    if (meta("dedup_cli_version") != QLatin1String("1")) {
        SqlSavepoint sp(m_db, "migrate_dedup_cli");
        if (!sp.active) return;
        QSqlQuery d(m_db);
        if (!d.exec("DELETE FROM messages WHERE rowid IN ("
                    "SELECT m1.rowid FROM messages m1 "
                    "JOIN messages m2 ON m1.conv_id = m2.conv_id "
                    "AND m1.cli_msg_id = m2.cli_msg_id "
                    "AND m1.cli_msg_id IS NOT NULL AND m1.cli_msg_id <> '' AND m1.cli_msg_id <> '0' "
                    "AND (m1.rowid < m2.rowid OR (m1.id LIKE 'local-%' AND m2.id NOT LIKE 'local-%')));")) return;
        if (!setMeta("dedup_cli_version", "1") || !sp.release()) return;
    }
    if (meta("raw_codec") != QLatin1String("z1")) {
        SqlSavepoint sp(m_db, "migrate_raw_codec");
        if (!sp.active) return;
        QSqlQuery r(m_db);
        r.setForwardOnly(true);
        if (!r.exec("SELECT rowid, raw FROM messages WHERE typeof(raw) = 'text' AND length(raw) > 0;")) return;
        QSqlQuery w(m_db);
        if (!w.prepare("UPDATE messages SET raw = :raw WHERE rowid = :rowid;")) return;
        while (r.next()) {
            const QJsonObject raw = decodeRaw(r.value(1));
            if (raw.isEmpty()) continue;
            w.bindValue(":raw", encodeRaw(raw));
            w.bindValue(":rowid", r.value(0));
            if (!w.exec()) return;
        }
        if (r.lastError().isValid() || !sp.release()) return;
        QSqlQuery v(m_db);
        if (!v.exec("PRAGMA auto_vacuum = INCREMENTAL;") || !v.exec("VACUUM;")) return;
        if (!setMeta("raw_codec", "z1")) return;
    }
    if (meta("recall_scrub_version") != QLatin1String("1")) {
        SqlSavepoint sp(m_db, "migrate_recall_scrub");
        if (!sp.active) return;
        QSqlQuery r(m_db);
        r.setForwardOnly(true);
        if (!r.exec("SELECT rowid, raw FROM messages WHERE is_recalled = 1 "
                    "AND (length(coalesce(raw, '')) > 0 OR coalesce(href, '') <> '' OR coalesce(file_size, 0) <> 0);")) return;
        QSqlQuery w(m_db);
        if (!w.prepare("UPDATE messages SET raw = :raw, href = '', file_size = 0 WHERE rowid = :rowid;")) return;
        while (r.next()) {
            const QByteArray scrubbed = encodeRaw(recalledRaw(decodeRaw(r.value(1))));
            w.bindValue(":raw", scrubbed.isEmpty() ? QVariant(QString()) : QVariant(scrubbed));
            w.bindValue(":rowid", r.value(0));
            if (!w.exec()) return;
        }
        if (r.lastError().isValid() || !setMeta("recall_scrub_version", "1") || !sp.release()) return;
        if (m_ftsAvailable) {
            QSqlQuery opt(m_db);
            if (!opt.exec("INSERT INTO messages_fts(messages_fts) VALUES('optimize');")) return;
        }
    }
}
QByteArray ZaloOfflineStore::encodeRaw(const QJsonObject& raw) {
    if (raw.isEmpty()) return {};
    return qCompress(QJsonDocument(raw).toJson(QJsonDocument::Compact), 6);
}

QJsonObject ZaloOfflineStore::recalledRaw(const QJsonObject& raw) {
    static const QLatin1String keys[] = {QLatin1String("msgId"), QLatin1String("cliMsgId"), QLatin1String("globalMsgId"),
                                         QLatin1String("uidFrom"), QLatin1String("idTo"), QLatin1String("ts"),
                                         QLatin1String("msgType")};
    QJsonObject out;
    for (const QLatin1String& key : keys) {
        const QJsonValue value = raw.value(key);
        if (!value.isUndefined() && !value.isNull()) out.insert(key, value);
    }
    return out;
}

void ZaloOfflineStore::scrubRecalled(const QString& msgId) {
    if (!m_db.isOpen() || msgId.isEmpty()) return;
    QSqlQuery r(m_db);
    r.prepare("SELECT raw FROM messages WHERE id = :id AND is_recalled = 1;");
    r.bindValue(":id", msgId);
    if (!r.exec() || !r.next()) return;
    const QByteArray scrubbed = encodeRaw(recalledRaw(decodeRaw(r.value(0))));
    r.finish();
    QSqlQuery w(m_db);
    w.prepare("UPDATE messages SET raw = :raw, href = '', file_size = 0 WHERE id = :id;");
    w.bindValue(":raw", scrubbed.isEmpty() ? QVariant(QString()) : QVariant(scrubbed));
    w.bindValue(":id", msgId);
    w.exec();
}

QJsonObject ZaloOfflineStore::decodeRaw(const QVariant& stored) {
    if (!stored.isValid() || stored.isNull()) return {};
    QByteArray bytes;
    if (stored.typeId() == QMetaType::QByteArray) {
        bytes = stored.toByteArray();
        if (!bytes.isEmpty() && bytes.at(0) != '{') {
            if (bytes.size() < 4) return {};
            const quint32 expectedSize = qFromBigEndian<quint32>(bytes.constData());
            if (expectedSize > 16u * 1024u * 1024u) return {};
            bytes = qUncompress(bytes);
        }
    } else {
        bytes = stored.toString().toUtf8();
    }
    return bytes.isEmpty() ? QJsonObject() : QJsonDocument::fromJson(bytes).object();
}

void ZaloOfflineStore::maintenance() {
    if (!m_db.isOpen()) return;
    QSqlQuery q(m_db);
    q.exec("PRAGMA optimize;");
    q.exec("PRAGMA incremental_vacuum;");
}

void ZaloOfflineStore::indexMessage(const QString& msgId, const Models::MessageItem& item, qint64 newRowid) {
    if (!m_ftsAvailable) return;
    if (newRowid > 0) {
        if (item.isRecalled || item.text.trimmed().isEmpty() || item.messageType == QLatin1String("system")) return;
        if (!m_ftsInsertQuery) {
            m_ftsInsertQuery = std::make_unique<QSqlQuery>(m_db);
            m_ftsInsertQuery->prepare("INSERT INTO messages_fts (rowid, body) VALUES (:rowid, :body);");
        }
        m_ftsInsertQuery->bindValue(":rowid", newRowid);
        m_ftsInsertQuery->bindValue(":body", Models::foldForSearch(item.text));
        if (m_ftsInsertQuery->exec()) return;
    }
    if (!m_ftsRowidQuery) {
        m_ftsRowidQuery = std::make_unique<QSqlQuery>(m_db);
        m_ftsRowidQuery->prepare("SELECT rowid, is_recalled FROM messages WHERE id = :id;");
    }
    m_ftsRowidQuery->bindValue(":id", msgId);
    if (!m_ftsRowidQuery->exec() || !m_ftsRowidQuery->next()) {
        m_ftsRowidQuery->finish();
        return;
    }
    const qint64 rowid = m_ftsRowidQuery->value(0).toLongLong();
    const bool recalled = item.isRecalled || m_ftsRowidQuery->value(1).toInt() == 1;
    m_ftsRowidQuery->finish();

    const bool shouldIndex = !(recalled || item.text.trimmed().isEmpty() || item.messageType == QLatin1String("system"));
    const QString body = shouldIndex ? Models::foldForSearch(item.text) : QString();

    if (!m_ftsCheckQuery) {
        m_ftsCheckQuery = std::make_unique<QSqlQuery>(m_db);
        m_ftsCheckQuery->prepare("SELECT body FROM messages_fts WHERE rowid = :rowid LIMIT 1;");
    }
    m_ftsCheckQuery->bindValue(":rowid", rowid);
    const bool hasExisting = m_ftsCheckQuery->exec() && m_ftsCheckQuery->next();
    const QString existingBody = hasExisting ? m_ftsCheckQuery->value(0).toString() : QString();
    m_ftsCheckQuery->finish();

    if (hasExisting && shouldIndex && existingBody == body) return;
    if (!hasExisting && !shouldIndex) return;

    if (hasExisting) {
        if (!m_ftsDeleteQuery) {
            m_ftsDeleteQuery = std::make_unique<QSqlQuery>(m_db);
            m_ftsDeleteQuery->prepare("DELETE FROM messages_fts WHERE rowid = :rowid;");
        }
        m_ftsDeleteQuery->bindValue(":rowid", rowid);
        m_ftsDeleteQuery->exec();
    }
    if (!shouldIndex) return;

    if (!m_ftsInsertQuery) {
        m_ftsInsertQuery = std::make_unique<QSqlQuery>(m_db);
        m_ftsInsertQuery->prepare("INSERT INTO messages_fts (rowid, body) VALUES (:rowid, :body);");
    }
    m_ftsInsertQuery->bindValue(":rowid", rowid);
    m_ftsInsertQuery->bindValue(":body", body);
    m_ftsInsertQuery->exec();
}

QString ZaloOfflineStore::ftsQuery(const QString& input) {
    const QString folded = Models::foldForSearch(input);
    QStringList terms;
    QString word;
    auto flush = [&]() {
        if (!word.isEmpty()) terms << QStringLiteral("\"%1\"*").arg(word);
        word.clear();
    };
    for (const QChar c : folded) {
        if (c.isLetterOrNumber()) word.append(c);
        else flush();
    }
    flush();
    return terms.join(QLatin1Char(' '));
}

QVector<ZaloOfflineStore::SearchHit> ZaloOfflineStore::searchMessages(const QString& query, const QString& convId,
                                                                      int limit) const {
    QVector<SearchHit> hits;
    const QString match = ftsQuery(query);
    if (!m_db.isOpen() || match.isEmpty()) return hits;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_ftsAvailable) {
        const QStringList terms = Models::foldTerms(query);
        QSqlQuery s(m_db);
        s.setForwardOnly(true);
        s.prepare(QStringLiteral("SELECT id, conv_id, sender_name, text, ts, sender_id, sender_avatar, is_mine FROM messages WHERE is_recalled = 0 "
                                 "AND message_type <> 'system' AND length(text) > 0 "
                                 "AND (expire_on = 0 OR expire_on > :now) %1 ORDER BY ts DESC LIMIT 20000;")
                      .arg(convId.isEmpty() ? QString() : QStringLiteral("AND conv_id = :conv")));
        s.bindValue(":now", now);
        if (!convId.isEmpty()) s.bindValue(":conv", convId);
        if (!s.exec()) return hits;
        while (s.next() && hits.size() < limit) {
            const QString text = s.value(3).toString();
            if (!Models::containsAllTerms(Models::foldForSearch(text), terms)) continue;
            hits.append({s.value(0).toString(), s.value(1).toString(), s.value(2).toString(), text,
                         s.value(4).toLongLong(), s.value(5).toString(), s.value(6).toString(), s.value(7).toBool()});
        }
        return hits;
    }
    QSqlQuery q(m_db);
    q.setForwardOnly(true);
    q.prepare(QStringLiteral("SELECT m.id, m.conv_id, m.sender_name, m.text, m.ts, m.sender_id, m.sender_avatar, m.is_mine FROM messages_fts f "
                             "CROSS JOIN messages m ON m.rowid = f.rowid WHERE messages_fts MATCH :match "
                             "AND (m.expire_on = 0 OR m.expire_on > :now) %1 "
                             "ORDER BY m.ts DESC LIMIT :limit;")
                  .arg(convId.isEmpty() ? QString() : QStringLiteral("AND m.conv_id = :conv")));
    q.bindValue(":match", match);
    q.bindValue(":now", now);
    if (!convId.isEmpty()) q.bindValue(":conv", convId);
    q.bindValue(":limit", limit);
    if (!q.exec()) return hits;
    while (q.next()) {
        hits.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(),
                     q.value(4).toLongLong(), q.value(5).toString(), q.value(6).toString(), q.value(7).toBool()});
    }
    return hits;
}

namespace {
QVector<ZaloOfflineStore::SearchHit> searchFilesOnDatabase(const QSqlDatabase& db, const QString& query, int limit) {
    QVector<ZaloOfflineStore::SearchHit> hits;
    if (!db.isOpen()) return hits;
    const QStringList terms = Models::foldTerms(query);
    if (terms.isEmpty()) return hits;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QSqlQuery q(db);
    q.setForwardOnly(true);
    q.prepare(QStringLiteral("SELECT id, conv_id, sender_name, text, ts, href, sender_id, is_mine FROM messages WHERE is_recalled = 0 "
                             "AND message_type = 'file' AND (expire_on = 0 OR expire_on > :now) "
                             "ORDER BY ts DESC LIMIT 20000;"));
    q.bindValue(":now", now);
    if (!q.exec()) return hits;
    while (q.next() && hits.size() < limit) {
        const QString text = q.value(3).toString();
        const QString hrefName = QUrl(q.value(5).toString()).fileName();
        if (!Models::containsAllTerms(Models::foldForSearch(text), terms)
            && !Models::containsAllTerms(Models::foldForSearch(hrefName), terms))
            continue;
        ZaloOfflineStore::SearchHit hit;
        hit.msgId = q.value(0).toString();
        hit.convId = q.value(1).toString();
        hit.senderName = q.value(2).toString();
        hit.text = text;
        hit.ts = q.value(4).toLongLong();
        hit.senderId = q.value(6).toString();
        hit.isMine = q.value(7).toBool();
        hits.append(hit);
    }
    return hits;
}
}

QVector<ZaloOfflineStore::SearchHit> ZaloOfflineStore::searchFiles(const QString& query, int limit) const {
    return searchFilesOnDatabase(m_db, query, limit);
}

QFuture<QVector<ZaloOfflineStore::SearchHit>> ZaloOfflineStore::searchFilesAsync(const QString& query, int limit) const {
    const QString dbPath = m_dbPath;
    return QtConcurrent::run([dbPath, query, limit]() -> QVector<ZaloOfflineStore::SearchHit> {
        if (dbPath.isEmpty()) return {};
        const QString connName = QStringLiteral("sen_file_search_%1").arg(QUuid::createUuid().toString(QUuid::Id128));
        QVector<ZaloOfflineStore::SearchHit> hits;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
            db.setDatabaseName(dbPath);
            if (db.open()) {
                hits = searchFilesOnDatabase(db, query, limit);
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(connName);
        return hits;
    });
}

qint64 ZaloOfflineStore::messageTs(const QString& msgId, QString* convId) const {
    if (!m_db.isOpen() || msgId.isEmpty()) return 0;
    QSqlQuery q(m_db);
    q.prepare("SELECT ts, conv_id FROM messages WHERE id = :id LIMIT 1;");
    q.bindValue(":id", msgId);
    if (q.exec() && q.next()) {
        if (convId) *convId = q.value(1).toString();
        return q.value(0).toLongLong();
    }
    q.prepare(kSqlTsByCliId);
    q.bindValue(":cli", msgId);
    if (!q.exec() || !q.next()) return 0;
    if (convId) *convId = q.value(1).toString();
    return q.value(0).toLongLong();
}

QString ZaloOfflineStore::latestOwnMessageIdAtOrBefore(const QString& convId, qint64 ts) const {
    if (!m_db.isOpen() || convId.isEmpty() || ts <= 0) return {};
    QSqlQuery q(m_db);
    if (!q.prepare("SELECT id FROM messages WHERE conv_id = :conv AND is_mine = 1 AND ts > 0 AND ts <= :ts "
                   "AND id NOT LIKE 'local-%' ORDER BY ts DESC, rowid DESC LIMIT 1;")) {
        return {};
    }
    q.bindValue(":conv", convId);
    q.bindValue(":ts", ts);
    return (q.exec() && q.next()) ? q.value(0).toString() : QString();
}

qint64 ZaloOfflineStore::messageRowid(const QString& msgId) const {
    if (!m_db.isOpen() || msgId.isEmpty()) return 0;
    QSqlQuery q(m_db);
    q.prepare("SELECT rowid FROM messages WHERE id = :id LIMIT 1;");
    q.bindValue(":id", msgId);
    return (q.exec() && q.next()) ? q.value(0).toLongLong() : 0;
}

int ZaloOfflineStore::countMessagesBetween(const QString& convId, qint64 fromTs, qint64 toTs) const {
    if (!m_db.isOpen()) return 0;
    QSqlQuery q(m_db);
    q.prepare("SELECT count(*) FROM messages WHERE conv_id = :conv AND ts >= :from AND ts <= :to;");
    q.bindValue(":conv", convId);
    q.bindValue(":from", fromTs);
    q.bindValue(":to", toTs);
    return (q.exec() && q.next()) ? q.value(0).toInt() : 0;
}

QSet<QString> ZaloOfflineStore::conversationsWithUnreadMatching(const RawMatcher& matches) const {
    QSet<QString> out;
    if (!m_db.isOpen() || !matches) return out;
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT m.conv_id, m.raw FROM conversations c "
                               "JOIN read_points r ON r.conv_id = c.id "
                               "JOIN messages m ON m.conv_id = c.id "
                               "WHERE c.unread_count > 0 "
                               "AND m.is_mine = 0 AND m.is_recalled = 0 AND m.raw IS NOT NULL "
                               "AND m.id <> '' AND m.id NOT GLOB '*[^0-9]*' "
                               "AND CAST(r.msg_id AS INTEGER) > 0 "
                               "AND CAST(m.id AS INTEGER) > CAST(r.msg_id AS INTEGER);"))) {
        return out;
    }
    while (q.next()) {
        const QString convId = q.value(0).toString();
        if (out.contains(convId)) continue;
        if (matches(decodeRaw(q.value(1)))) out.insert(convId);
    }
    return out;
}

bool ZaloOfflineStore::hasAnyMessages() const {
    if (!m_db.isOpen()) return false;
    QSqlQuery q(m_db);
    return q.exec("SELECT 1 FROM messages LIMIT 1;") && q.next();
}

int ZaloOfflineStore::countMessagesUpTo(int limit) const {
    if (!m_db.isOpen() || limit <= 0) return 0;
    QSqlQuery q(m_db);
    if (!q.prepare("SELECT COUNT(*) FROM (SELECT 1 FROM messages LIMIT :limit);")) return 0;
    q.bindValue(":limit", limit);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

bool ZaloOfflineStore::addReactionEvent(const QString& msgId, const QString& uid, const QString& icon,
                                         const QString& eventId, qint64 ts) {
    if (!m_db.isOpen() || msgId.isEmpty() || uid.isEmpty() || icon.isEmpty() || eventId.isEmpty()) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT OR IGNORE INTO reaction_events (msg_id, uid, icon, event_id, ts) VALUES (:m, :u, :i, :e, :t);");
    q.bindValue(":m", msgId);
    q.bindValue(":u", uid);
    q.bindValue(":i", icon);
    q.bindValue(":e", eventId);
    q.bindValue(":t", ts);
    return q.exec() && q.numRowsAffected() > 0;
}

bool ZaloOfflineStore::removeReactionEvent(const QString& msgId, const QString& eventId) {
    if (!m_db.isOpen()) return false;
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM reaction_events WHERE msg_id = :m AND event_id = :e;");
    q.bindValue(":m", msgId);
    q.bindValue(":e", eventId);
    return q.exec();
}

bool ZaloOfflineStore::clearReactions(const QString& msgId, const QString& uid) {
    if (!m_db.isOpen()) return false;
    QSqlQuery q(m_db);
    q.prepare("DELETE FROM reaction_events WHERE msg_id = :m AND uid = :u;");
    q.bindValue(":m", msgId);
    q.bindValue(":u", uid);
    return q.exec();
}

QVector<ZaloOfflineStore::ReactionEvent> ZaloOfflineStore::reactionEventsOf(const QString& msgId) const {
    QVector<ReactionEvent> out;
    if (!m_db.isOpen() || msgId.isEmpty()) return out;
    QSqlQuery q(m_db);
    q.prepare("SELECT uid, icon, event_id, ts FROM reaction_events WHERE msg_id = :m ORDER BY ts, rowid;");
    q.bindValue(":m", msgId);
    if (q.exec()) {
        while (q.next()) out.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toLongLong()});
    }
    return out;
}

bool ZaloOfflineStore::addUnreadReaction(const QString& convId, const QString& msgId, const QString& eventId,
                                         const QString& uid, const QString& icon, qint64 ts) {
    if (!m_db.isOpen() || convId.isEmpty() || msgId.isEmpty() || eventId.isEmpty()) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT OR IGNORE INTO unread_reactions (conv_id, msg_id, event_id, uid, icon, ts) "
              "VALUES (:c, :m, :e, :u, :i, :t);");
    q.bindValue(":c", convId);
    q.bindValue(":m", msgId);
    q.bindValue(":e", eventId);
    q.bindValue(":u", uid);
    q.bindValue(":i", icon);
    q.bindValue(":t", ts);
    return q.exec() && q.numRowsAffected() > 0;
}

bool ZaloOfflineStore::removeUnreadReactions(const QString& msgId, const QString& uid) {
    if (!m_db.isOpen() || msgId.isEmpty()) return false;
    QSqlQuery q(m_db);
    if (uid.isEmpty()) {
        q.prepare("DELETE FROM unread_reactions WHERE msg_id = :m;");
    } else {
        q.prepare("DELETE FROM unread_reactions WHERE msg_id = :m AND uid = :u;");
        q.bindValue(":u", uid);
    }
    q.bindValue(":m", msgId);
    return q.exec() && q.numRowsAffected() > 0;
}

QVector<ZaloOfflineStore::UnreadReaction> ZaloOfflineStore::unreadReactionsOf(const QString& convId) const {
    QVector<UnreadReaction> out;
    if (!m_db.isOpen() || convId.isEmpty()) return out;
    QSqlQuery q(m_db);
    q.setForwardOnly(true);
    q.prepare("SELECT u.msg_id, u.event_id, u.uid, u.icon, u.ts, COALESCE(m.ts, u.ts) AS msg_ts "
              "FROM unread_reactions u LEFT JOIN messages m ON m.id = u.msg_id "
              "WHERE u.conv_id = :c ORDER BY msg_ts ASC, u.ts ASC;");
    q.bindValue(":c", convId);
    if (q.exec()) {
        while (q.next()) {
            out.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(),
                        q.value(4).toLongLong(), q.value(5).toLongLong()});
        }
    }
    return out;
}

int ZaloOfflineStore::isMineMessage(const QString& msgId) const {
    if (!m_db.isOpen() || msgId.isEmpty()) return -1;
    QSqlQuery q(m_db);
    q.prepare("SELECT is_mine FROM messages WHERE id = :id;");
    q.bindValue(":id", msgId);
    if (!q.exec() || !q.next()) return -1;
    return q.value(0).toInt() != 0 ? 1 : 0;
}

QString ZaloOfflineStore::resolveMessageIdByCliId(const QString& convId, const QString& cliMsgId) const {
    if (!m_db.isOpen() || cliMsgId.isEmpty() || cliMsgId == QLatin1String("0")) return {};
    QSqlQuery q(m_db);
    if (convId.isEmpty()) {
        q.prepare(kSqlIdByCliId);
    } else {
        q.prepare(kSqlIdByConvAndCliId);
        q.bindValue(":c", convId);
    }
    q.bindValue(":cli", cliMsgId);
    if (!q.exec() || !q.next()) return {};
    return q.value(0).toString();
}

QString ZaloOfflineStore::messageText(const QString& msgId) const {
    if (!m_db.isOpen() || msgId.isEmpty()) return {};
    QSqlQuery q(m_db);
    q.prepare("SELECT text FROM messages WHERE id = :id;");
    q.bindValue(":id", msgId);
    if (!q.exec() || !q.next()) return {};
    return q.value(0).toString();
}

QHash<QString, QString> ZaloOfflineStore::savedMessageSenders(const QStringList& ids) const {
    QHash<QString, QString> out;
    if (!m_db.isOpen() || ids.isEmpty()) return out;
    QStringList marks;
    marks.reserve(ids.size());
    for (int i = 0; i < ids.size(); ++i) marks.append(QStringLiteral(":id%1").arg(i));
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id, sender_id FROM messages WHERE id IN (%1);").arg(marks.join(QLatin1Char(','))));
    for (int i = 0; i < ids.size(); ++i) q.bindValue(marks.at(i), ids.at(i));
    if (q.exec()) {
        while (q.next()) out.insert(q.value(0).toString(), q.value(1).toString());
    }
    return out;
}

int ZaloOfflineStore::correctMessageSenders(const QHash<QString, QString>& senders) {
    if (!m_db.isOpen() || senders.isEmpty()) return 0;
    int changed = 0;
    beginBatch();
    QSqlQuery q(m_db);
    q.prepare("UPDATE messages SET sender_id = :sender WHERE id = :id AND is_mine = 0 AND (sender_id IS NULL OR sender_id <> :sender);");
    QSqlQuery read(m_db);
    read.prepare("SELECT raw FROM messages WHERE id = :id;");
    QSqlQuery write(m_db);
    write.prepare("UPDATE messages SET raw = :raw WHERE id = :id;");
    for (auto it = senders.cbegin(); it != senders.cend(); ++it) {
        if (it.value().isEmpty()) continue;
        q.bindValue(":sender", it.value());
        q.bindValue(":id", it.key());
        if (!q.exec() || q.numRowsAffected() <= 0) continue;
        ++changed;
        read.bindValue(":id", it.key());
        if (!read.exec() || !read.next()) continue;
        QJsonObject raw = decodeRaw(read.value(0));
        read.finish();
        if (!raw.contains(QLatin1String("uidFrom"))) continue;
        raw.insert(QStringLiteral("uidFrom"), it.value());
        write.bindValue(":raw", encodeRaw(raw));
        write.bindValue(":id", it.key());
        write.exec();
    }
    endBatch();
    return changed;
}

QString ZaloOfflineStore::serverCopyOf(const QString& convId, const QString& cliMsgId, const QString& senderId,
                                       bool mine) {
    if (!m_db.isOpen() || convId.isEmpty() || cliMsgId.isEmpty()) return {};
    QSqlQuery q(m_db);
    q.prepare("SELECT id FROM messages WHERE conv_id = :conv AND cli_msg_id = :cli AND cli_msg_id <> '' "
              "AND instr(id, '_') = 0 AND ((:mine = 1 AND is_mine = 1) OR (:mine = 0 AND is_mine = 0 AND sender_id = :sender)) "
              "LIMIT 1;");
    q.bindValue(":conv", convId);
    q.bindValue(":cli", cliMsgId);
    q.bindValue(":mine", mine ? 1 : 0);
    q.bindValue(":sender", senderId);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

QSet<QString> ZaloOfflineStore::reactedMessageIds() const {
    QSet<QString> out;
    if (!m_db.isOpen()) return out;
    QSqlQuery q(m_db);
    if (q.exec("SELECT DISTINCT msg_id FROM reaction_events;")) {
        while (q.next()) out.insert(q.value(0).toString());
    }
    return out;
}

bool ZaloOfflineStore::setMessageReaction(const QString& msgId, const QString& summary) {
    if (!m_db.isOpen() || msgId.isEmpty()) return false;
    QSqlQuery q(m_db);
    q.prepare("UPDATE messages SET reaction = :r WHERE id = :id;");
    q.bindValue(":r", summary);
    q.bindValue(":id", msgId);
    return q.exec();
}

QString ZaloOfflineStore::pragmaForTesting(const QString& name) const {
    if (!m_db.isOpen()) return {};
    QSqlQuery q(m_db);
    return q.exec(QStringLiteral("PRAGMA %1;").arg(name)) && q.next() ? q.value(0).toString() : QString();
}

QString ZaloOfflineStore::ownerUid() const {
    if (!m_db.isOpen()) return {};
    if (m_ownerUidLoaded) return m_ownerUid;
    QSqlQuery q(m_db);
    q.prepare("SELECT value FROM meta WHERE key = 'owner_uid';");
    m_ownerUid = q.exec() && q.next() ? q.value(0).toString() : QString();
    m_ownerUidLoaded = true;
    return m_ownerUid;
}

bool ZaloOfflineStore::bindOwner(const QString& uid) {
    if (!m_db.isOpen() || uid.isEmpty()) return false;
    const QString current = ownerUid();
    if (current == uid) return false;
    if (!current.isEmpty()) clearCache();
    QSqlQuery q(m_db);
    q.prepare("INSERT OR REPLACE INTO meta (key, value) VALUES ('owner_uid', :uid);");
    q.bindValue(":uid", uid);
    q.exec();
    m_ownerUid = uid;
    m_ownerUidLoaded = true;
    return !current.isEmpty();
}

void ZaloOfflineStore::clearCache() {
    if (!m_db.isOpen()) return;
    resetCachedQueries();
    if (m_batchDepth > 0) {
        m_db.commit();
        m_batchDepth = 0;
    }
    SqlSavepoint sp(m_db, "clear_cache");
    if (!sp.active) return;
    QSqlQuery q(m_db);
    for (const char* table : {"messages", "reactions", "reaction_events", "unread_reactions", "conversations", "profiles",
                              "read_points", "sync_checkpoints"}) {
        if (!q.exec(QStringLiteral("DELETE FROM %1;").arg(QLatin1String(table)))) return;
    }
    if (!q.exec("DELETE FROM meta WHERE key NOT IN "
                "('fts_version', 'ttl_version', 'media_label_cleanup', 'dedup_cli_version', 'raw_codec', "
                "'recall_scrub_version');")) return;
    if (!sp.release()) return;
    m_ownerUid.clear();
    m_ownerUidLoaded = true;
}

qint64 ZaloOfflineStore::storageBytes() const {
    qint64 total = 0;
    if (m_dbPath.isEmpty()) return total;
    for (const char* suffix : {"", "-wal", "-shm"}) {
        const QFileInfo fi(m_dbPath + QLatin1String(suffix));
        if (fi.exists()) total += fi.size();
    }
    return total;
}

qint64 ZaloOfflineStore::clearMessages() {
    if (!m_db.isOpen()) return 0;
    resetCachedQueries();
    if (m_batchDepth > 0) {
        m_db.commit();
        m_batchDepth = 0;
    }
    const qint64 before = storageBytes();
    {
        SqlSavepoint sp(m_db, QStringLiteral("clear_messages"));
        if (!sp.active) return 0;
        QSqlQuery q(m_db);
        for (const char* table : {"messages", "reactions", "reaction_events", "unread_reactions",
                                  "read_points", "conversations", "sync_checkpoints"}) {
            if (!q.exec(QStringLiteral("DELETE FROM %1;").arg(QLatin1String(table)))) {
                m_databaseError = q.lastError().text();
                emit databaseStateChanged();
                return 0;
            }
        }
        if (m_ftsAvailable && !q.exec(QStringLiteral("DELETE FROM messages_fts;"))) return 0;
        // Drop the sync-done flag (and checkpoints above) so the next phone
        // sync fetches everything instead of resuming incrementally past the
        // cleared history. Owner and fetch cursor stay.
        if (!q.exec(QStringLiteral("DELETE FROM meta WHERE key = 'phone_history_synced';"))) return 0;
        if (!sp.release()) return 0;
    }
    // VACUUM cannot run inside a transaction.
    QSqlQuery v(m_db);
    if (!v.exec(QStringLiteral("VACUUM;"))) {
        m_databaseError = v.lastError().text();
        emit databaseStateChanged();
    }
    v.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE);"));
    return qMax<qint64>(0, before - storageBytes());
}

QHash<QString, QString> ZaloOfflineStore::loadReadPoints() {
    QHash<QString, QString> points;
    if (!m_db.isOpen()) return points;
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT conv_id, msg_id FROM read_points;"))) return points;
    while (q.next()) points.insert(q.value(0).toString(), q.value(1).toString());
    return points;
}

bool ZaloOfflineStore::saveReadPoint(const QString& convId, const QString& msgId) {
    if (!m_db.isOpen() || convId.isEmpty() || msgId.isEmpty()) return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO read_points (conv_id, msg_id) VALUES (:c, :m);"));
    q.bindValue(QStringLiteral(":c"), convId);
    q.bindValue(QStringLiteral(":m"), msgId);
    return q.exec();
}

bool ZaloOfflineStore::saveConversation(const Models::ConversationItem& item) {
    if (!m_db.isOpen() || item.id.isEmpty()) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT OR REPLACE INTO conversations (id, name, last_message, timestamp_str, unread_count, is_online, "
              "is_pinned, avatar_url, category, sender_prefix, last_ts, is_group, is_muted, member_count) "
              "VALUES (:id, :name, :last_message, :timestamp_str, :unread_count, :is_online, :is_pinned, :avatar_url, "
              ":category, :sender_prefix, :last_ts, :is_group, :is_muted, :member_count);");
    q.bindValue(":id", item.id);
    q.bindValue(":name", item.name);
    q.bindValue(":last_message", item.lastMessage);
    q.bindValue(":timestamp_str", item.timestampStr);
    q.bindValue(":unread_count", item.unreadCount);
    q.bindValue(":is_online", 0);
    q.bindValue(":is_pinned", item.isPinned ? 1 : 0);
    q.bindValue(":avatar_url", item.avatarUrl);
    q.bindValue(":category", item.category);
    q.bindValue(":sender_prefix", item.senderPrefix);
    q.bindValue(":last_ts", item.lastTs);
    q.bindValue(":is_group", item.isGroup ? 1 : 0);
    q.bindValue(":is_muted", item.isMuted ? 1 : 0);
    q.bindValue(":member_count", item.memberCount);
    return q.exec();
}

QVector<Models::ConversationItem> ZaloOfflineStore::loadConversations() {
    QVector<Models::ConversationItem> list;
    if (!m_db.isOpen()) return list;

    QSqlQuery q("SELECT id, name, last_message, timestamp_str, unread_count, is_pinned, avatar_url, category, "
                "sender_prefix, last_ts, is_group, is_muted, member_count FROM conversations "
                "ORDER BY is_pinned DESC, last_ts DESC;", m_db);
    while (q.next()) {
        Models::ConversationItem item;
        item.id = q.value(0).toString();
        item.name = q.value(1).toString();
        item.lastMessage = q.value(2).toString();
        item.timestampStr = q.value(3).toString();
        item.unreadCount = q.value(4).toInt();
        item.isPinned = q.value(5).toInt() == 1;
        item.avatarUrl = q.value(6).toString();
        item.category = q.value(7).toString();
        if (item.category.isEmpty()) item.category = QStringLiteral("priority");
        item.senderPrefix = q.value(8).toString();
        item.lastTs = q.value(9).toLongLong();
        item.isGroup = q.value(10).toInt() == 1;
        item.isMuted = q.value(11).toInt() == 1;
        item.memberCount = q.value(12).toInt();
        list.append(item);
    }
    return list;
}

bool ZaloOfflineStore::saveMessage(const QString& convId, const Models::MessageItem& item, const QJsonObject& raw,
                                   bool isGroup) {
    if (!m_db.isOpen() || item.id.isEmpty() || item.id.startsWith(QLatin1String("local-"))) return false;

    if (!item.cliMsgId.isEmpty() && item.cliMsgId != QLatin1String("0")) {
        if (!m_checkCliMsgQuery) {
            m_checkCliMsgQuery = std::make_unique<QSqlQuery>(m_db);
            m_checkCliMsgQuery->prepare(kSqlFindCliDuplicates);
        }
        m_checkCliMsgQuery->bindValue(":conv", convId);
        m_checkCliMsgQuery->bindValue(":cli", item.cliMsgId);
        m_checkCliMsgQuery->bindValue(":id", item.id);
        QStringList stale;
        if (m_checkCliMsgQuery->exec()) {
            while (m_checkCliMsgQuery->next()) {
                const QString existingId = m_checkCliMsgQuery->value(0).toString();
                if (existingId.startsWith(QLatin1String("local-")) || m_checkCliMsgQuery->value(1).toString() == item.senderId) stale << existingId;
            }
        }
        m_checkCliMsgQuery->finish();
        for (const QString& oldId : stale) {
            if (!m_deleteMessageByIdQuery) {
                m_deleteMessageByIdQuery = std::make_unique<QSqlQuery>(m_db);
                m_deleteMessageByIdQuery->prepare("DELETE FROM messages WHERE id = :oldId;");
            }
            m_deleteMessageByIdQuery->bindValue(":oldId", oldId);
            if (m_deleteMessageByIdQuery->exec() && m_deleteMessageByIdQuery->numRowsAffected() > 0) ++m_saveStats.deduped;
        }
    }

    if (!m_messageExistsQuery) {
        m_messageExistsQuery = std::make_unique<QSqlQuery>(m_db);
        m_messageExistsQuery->prepare("SELECT 1, is_recalled FROM messages WHERE id = :id;");
    }
    m_messageExistsQuery->bindValue(":id", item.id);
    const bool existed = m_messageExistsQuery->exec() && m_messageExistsQuery->next();
    const bool existingRecalled = existed && m_messageExistsQuery->value(1).toInt() == 1;
    m_messageExistsQuery->finish();
    const bool recalled = item.isRecalled || existingRecalled;

    if (!m_saveMessageQuery) {
        m_saveMessageQuery = std::make_unique<QSqlQuery>(m_db);
        m_saveMessageQuery->prepare("INSERT INTO messages (id, conv_id, sender_name, text, time_str, is_mine, is_e2ee, reaction, message_type, "
                  "media_url, ts, sender_id, sender_avatar, status, is_recalled, cli_msg_id, quote_msg_id, quote_sender, "
                  "quote_text, is_group, raw, href, file_size, expire_on, seen_uids) VALUES (:id, :conv_id, :sender_name, :text, :time_str, :is_mine, :is_e2ee, "
                  ":reaction, :message_type, :media_url, :ts, :sender_id, :sender_avatar, :status, :is_recalled, "
                  ":cli_msg_id, :quote_msg_id, :quote_sender, :quote_text, :is_group, :raw, :href, :file_size, :expire_on, "
                  ":seen_uids) "
                  "ON CONFLICT(id) DO UPDATE SET conv_id = excluded.conv_id, sender_name = excluded.sender_name, "
                  "text = CASE WHEN messages.is_recalled = 1 THEN messages.text ELSE excluded.text END, "
                  "time_str = excluded.time_str, is_mine = excluded.is_mine, "
                  "is_e2ee = excluded.is_e2ee, reaction = CASE WHEN coalesce(excluded.reaction, '') <> '' "
                  "THEN excluded.reaction ELSE messages.reaction END, "
                  "message_type = CASE WHEN messages.is_recalled = 1 THEN messages.message_type ELSE excluded.message_type END, "
                  "media_url = CASE WHEN messages.is_recalled = 1 THEN '' ELSE excluded.media_url END, ts = excluded.ts, sender_id = excluded.sender_id, "
                  "sender_avatar = excluded.sender_avatar, "
                  "status = CASE "
                  "WHEN messages.status = 'seen' THEN 'seen' "
                  "WHEN excluded.status = 'seen' THEN 'seen' "
                  "WHEN messages.status = 'delivered' THEN 'delivered' "
                  "WHEN excluded.status = 'delivered' THEN 'delivered' "
                  "WHEN messages.status = 'sent' THEN 'sent' "
                  "ELSE excluded.status END, "
                  "is_recalled = MAX(messages.is_recalled, excluded.is_recalled), "
                  "cli_msg_id = excluded.cli_msg_id, quote_msg_id = excluded.quote_msg_id, "
                  "quote_sender = excluded.quote_sender, quote_text = excluded.quote_text, is_group = excluded.is_group, "
                  "href = excluded.href, file_size = excluded.file_size, "
                  "expire_on = CASE WHEN length(coalesce(excluded.raw, '')) > 0 THEN excluded.expire_on "
                  "ELSE messages.expire_on END, "
                  "raw = COALESCE(NULLIF(excluded.raw, ''), messages.raw), "
                  "seen_uids = CASE WHEN length(coalesce(excluded.seen_uids, '')) > 0 "
                  "THEN excluded.seen_uids ELSE messages.seen_uids END;");
    }
    QSqlQuery& q = *m_saveMessageQuery;
    q.bindValue(":id", item.id);
    q.bindValue(":conv_id", convId);
    q.bindValue(":sender_name", item.senderName);
    q.bindValue(":text", item.text);
    q.bindValue(":time_str", item.timeStr);
    q.bindValue(":is_mine", item.isMine ? 1 : 0);
    q.bindValue(":is_e2ee", item.isE2EE ? 1 : 0);
    q.bindValue(":reaction", item.reaction);
    q.bindValue(":message_type", item.messageType);
    q.bindValue(":media_url", item.mediaUrl);
    q.bindValue(":ts", item.ts);
    q.bindValue(":sender_id", item.senderId);
    q.bindValue(":sender_avatar", item.senderAvatar);
    q.bindValue(":status", item.status);
    q.bindValue(":is_recalled", item.isRecalled ? 1 : 0);
    q.bindValue(":cli_msg_id", item.cliMsgId);
    q.bindValue(":quote_msg_id", item.quoteMsgId);
    q.bindValue(":quote_sender", item.quoteSender);
    q.bindValue(":quote_text", item.quoteText);
    q.bindValue(":is_group", isGroup ? 1 : 0);
    const QByteArray encoded = encodeRaw(recalled ? recalledRaw(raw) : raw);
    q.bindValue(":raw", encoded.isEmpty() ? QVariant(QString()) : QVariant(encoded));
    q.bindValue(":href", recalled ? QString() : item.href);
    q.bindValue(":file_size", recalled ? qint64(0) : item.fileSize);
    q.bindValue(":expire_on", expiryOf(raw, item.ts));
    q.bindValue(":seen_uids", item.seenUids.join(QLatin1Char(',')));
    if (!q.exec()) {
        ++m_saveStats.failed;
        return false;
    }
    if (existed) ++m_saveStats.updated;
    else ++m_saveStats.inserted;
    if (recalled) scrubRecalled(item.id);
    indexMessage(item.id, item, existed ? -1 : q.lastInsertId().toLongLong());
    return true;
}

bool ZaloOfflineStore::deleteConversation(const QString& convId) {
    if (!m_db.isOpen()) return false;
    SqlSavepoint tx(m_db, QStringLiteral("delete_conversation"));
    if (!tx.active) return false;
    QSqlQuery q(m_db);
    const auto execWithConv = [&](const char* sql) {
        if (!q.prepare(QString::fromLatin1(sql))) return false;
        q.bindValue(":conv_id", convId);
        return q.exec();
    };
    bool ok = execWithConv("DELETE FROM reaction_events WHERE msg_id IN (SELECT id FROM messages WHERE conv_id = :conv_id);")
              && execWithConv("DELETE FROM unread_reactions WHERE conv_id = :conv_id;")
              && execWithConv("DELETE FROM messages WHERE conv_id = :conv_id;")
              && execWithConv("DELETE FROM conversations WHERE id = :conv_id;");
    if (!ok) {
        m_databaseError = q.lastError().text();
        tx.rollback();
        emit databaseStateChanged();
        return false;
    }
    if (!tx.release()) return false;
    return true;
}

bool ZaloOfflineStore::recordGroupSeen(const QString& msgId, const QString& userId) {
    if (!m_db.isOpen() || msgId.isEmpty() || userId.isEmpty()) return false;
    QSqlQuery r(m_db);
    r.prepare("SELECT seen_uids FROM messages WHERE id = :id LIMIT 1;");
    r.bindValue(":id", msgId);
    QStringList seen;
    if (r.exec() && r.next()) seen = r.value(0).toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (seen.contains(userId)) return true;
    seen.append(userId);
    QSqlQuery q(m_db);
    q.prepare("UPDATE messages SET status = 'seen', seen_uids = :seen WHERE id = :id;");
    q.bindValue(":seen", seen.join(QLatin1Char(',')));
    q.bindValue(":id", msgId);
    return q.exec() && q.numRowsAffected() > 0;
}

QJsonObject ZaloOfflineStore::rawMessage(const QString& msgId) const {
    if (!m_db.isOpen() || msgId.isEmpty()) return {};
    QSqlQuery q(m_db);
    q.prepare("SELECT raw FROM messages WHERE id = :id LIMIT 1;");
    q.bindValue(":id", msgId);
    if (!q.exec() || !q.next()) return {};
    return decodeRaw(q.value(0));
}

bool ZaloOfflineStore::isAnimatedImageHref(const QString& msgType, const QString& href) {
    if (href.isEmpty()) return false;
    if (msgType == QLatin1String("chat.gif")) return true;
    const QUrl hrefUrl(href);
    const QString hrefPath = hrefUrl.path().toLower();
    const QString hrefHost = hrefUrl.host().toLower();
    return hrefPath.endsWith(QLatin1String(".gif")) || hrefPath.endsWith(QLatin1String("_gif"))
           || hrefHost.contains(QLatin1String("zgif")) || hrefHost.contains(QLatin1String("zalo-gif"));
}

namespace {

struct MessageRowReader {
    QSet<QString> stringPool;

    QString internShared(QString s) {
        if (s.isEmpty()) return s;
        auto it = stringPool.constFind(s);
        if (it != stringPool.cend()) return *it;
        if (stringPool.size() < 512) stringPool.insert(s);
        return s;
    }

    Models::MessageItem read(const QSqlQuery& q, QHash<QString, QJsonObject>* raws) {
        Models::MessageItem item;
        item.id = q.value(0).toString();
        item.senderName = internShared(q.value(1).toString());
        item.text = q.value(2).toString();
        item.timeStr = q.value(3).toString();
        item.isMine = q.value(4).toInt() == 1;
        item.isE2EE = q.value(5).toInt() == 1;
        item.reaction = q.value(6).toString();
        item.messageType = Models::MessageModel::internMessageType(q.value(7).toString());
        item.mediaUrl = q.value(8).toString();
        item.ts = q.value(9).toLongLong();
        if (item.ts < 946684800000LL) item.timeStr.clear();
        item.senderId = internShared(q.value(10).toString());
        item.senderAvatar = internShared(q.value(11).toString());
        item.status = Models::MessageModel::internStatus(q.value(12).toString());
        item.isRecalled = q.value(13).toInt() == 1;
        item.cliMsgId = q.value(14).toString();
        item.quoteMsgId = q.value(15).toString();
        item.quoteSender = internShared(q.value(16).toString());
        item.quoteText = q.value(17).toString();
        item.href = q.value(19).toString();
        item.fileSize = q.value(20).toLongLong();
        item.rowid = q.value(21).toLongLong();
        const QString seenColumn = q.value(22).toString();
        if (!seenColumn.isEmpty()) item.seenUids = seenColumn.split(QLatin1Char(','), Qt::SkipEmptyParts);
        const bool needRaw = raws != nullptr
            || (item.messageType == QLatin1String("image") && !item.href.isEmpty()
                && !ZaloOfflineStore::isAnimatedImageHref(QString(), item.href));
        const QJsonObject raw = needRaw ? ZaloOfflineStore::decodeRaw(q.value(18)) : QJsonObject();
        if (item.messageType == QLatin1String("image")
            && ZaloOfflineStore::isAnimatedImageHref(raw.value(QLatin1String("msgType")).toString(), item.href)) {
            item.extra.insert(QStringLiteral("animatedUrl"), item.href);
        }
        if (!item.isMine) Network::UrlPolicy::sanitizeRemoteReferences(&item.mediaUrl, &item.href, &item.extra);
        if (raws && !raw.isEmpty()) raws->insert(item.id, raw);
        return item;
    }
};

}

QVector<Models::MessageItem> ZaloOfflineStore::loadMessages(const QString& convId, QHash<QString, QJsonObject>* raws,
                                                            int limit, qint64 beforeTs, qint64 beforeRowid) {
    QVector<Models::MessageItem> list;
    if (!m_db.isOpen()) return list;

    QSqlQuery q(m_db);
    q.setForwardOnly(true);
    const QString columns =
        "SELECT id, sender_name, text, time_str, is_mine, is_e2ee, reaction, message_type, "
        "media_url, ts, sender_id, sender_avatar, status, is_recalled, cli_msg_id, quote_msg_id, quote_sender, "
        "quote_text, raw, href, file_size, rowid AS r, seen_uids FROM messages WHERE conv_id = :conv_id ";
    if (beforeTs <= 0) {
        q.prepare("SELECT * FROM (" + columns +
                  "AND (expire_on = 0 OR expire_on > :now) ORDER BY ts DESC, r DESC LIMIT :limit) "
                  "ORDER BY ts ASC, r ASC;");
    } else {
        q.prepare("SELECT * FROM (" + columns +
                  "AND (ts < :before OR (ts = :before AND rowid < :before_rowid)) "
                  "AND (expire_on = 0 OR expire_on > :now) ORDER BY ts DESC, r DESC LIMIT :limit) "
                  "ORDER BY ts ASC, r ASC;");
        q.bindValue(":before", beforeTs);
        q.bindValue(":before_rowid", beforeRowid);
    }
    q.bindValue(":conv_id", convId);
    q.bindValue(":limit", limit);
    q.bindValue(":now", QDateTime::currentMSecsSinceEpoch());
    if (q.exec()) {
        MessageRowReader reader;
        while (q.next()) list.append(reader.read(q, raws));
    }
    return list;
}

QHash<QString, Models::MessageItem> ZaloOfflineStore::loadLatestMessages(const QStringList& convIds) {
    QHash<QString, Models::MessageItem> out;
    if (!m_db.isOpen() || convIds.isEmpty()) return out;
    QSqlQuery q(m_db);
    q.setForwardOnly(true);
    if (!q.prepare("SELECT id, sender_name, text, time_str, is_mine, is_e2ee, reaction, message_type, media_url, ts, "
                   "sender_id, sender_avatar, status, is_recalled, cli_msg_id, quote_msg_id, quote_sender, quote_text, raw, "
                   "href, file_size, rowid AS r, seen_uids FROM messages WHERE conv_id = :conv_id "
                   "AND (expire_on = 0 OR expire_on > :now) ORDER BY ts DESC, r DESC LIMIT 1;")) {
        return out;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    MessageRowReader reader;
    out.reserve(convIds.size());
    for (const QString& convId : convIds) {
        q.bindValue(":conv_id", convId);
        q.bindValue(":now", now);
        if (q.exec() && q.next()) out.insert(convId, reader.read(q, nullptr));
        q.finish();
    }
    return out;
}

QHash<QString, qint64> ZaloOfflineStore::latestMessageTimestamps() const {
    QHash<QString, qint64> out;
    if (!m_db.isOpen()) return out;
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT conv_id, MAX(ts) FROM messages WHERE ts > 0 GROUP BY conv_id;"))) return out;
    while (q.next()) {
        const QString convId = q.value(0).toString();
        if (!convId.isEmpty()) out.insert(convId, q.value(1).toLongLong());
    }
    return out;
}

QSet<QString> ZaloOfflineStore::existingMessageIds(const QStringList& ids) {
    QSet<QString> found;
    if (!m_db.isOpen()) return found;
    constexpr int kChunk = 500;
    for (int start = 0; start < ids.size(); start += kChunk) {
        const QStringList chunk = ids.mid(start, kChunk);
        QStringList marks;
        marks.reserve(chunk.size());
        for (int i = 0; i < chunk.size(); ++i) marks.append(QStringLiteral("?"));
        QSqlQuery q(m_db);
        q.prepare(QStringLiteral("SELECT id FROM messages WHERE id IN (%1);").arg(marks.join(QLatin1Char(','))));
        for (const QString& id : chunk) q.addBindValue(id);
        if (!q.exec()) continue;
        while (q.next()) found.insert(q.value(0).toString());
    }
    return found;
}

QHash<QString, qint64> ZaloOfflineStore::syncCheckpoints() {
    QHash<QString, qint64> out;
    if (!m_db.isOpen()) return out;
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT partition, synced_to FROM sync_checkpoints;"))) return out;
    while (q.next()) out.insert(q.value(0).toString(), q.value(1).toLongLong());
    return out;
}

bool ZaloOfflineStore::saveSyncCheckpoints(const QHash<QString, qint64>& checkpoints) {
    if (!m_db.isOpen()) return false;
    beginBatch();
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("INSERT INTO sync_checkpoints (partition, synced_to) VALUES (:partition, :ts) "
                             "ON CONFLICT(partition) DO UPDATE SET synced_to = MAX(synced_to, excluded.synced_to);"));
    bool ok = true;
    for (auto it = checkpoints.cbegin(); it != checkpoints.cend(); ++it) {
        if (it.key().isEmpty() || it.value() <= 0) continue;
        q.bindValue(QStringLiteral(":partition"), it.key());
        q.bindValue(QStringLiteral(":ts"), it.value());
        ok = q.exec() && ok;
    }
    endBatch();
    return ok;
}

QString ZaloOfflineStore::metaValue(const QString& key) const {
    if (!m_db.isOpen()) return {};
    QSqlQuery m(m_db);
    m.prepare("SELECT value FROM meta WHERE key = :k;");
    m.bindValue(":k", key);
    return (m.exec() && m.next()) ? m.value(0).toString() : QString();
}

QString ZaloOfflineStore::newestMessageId(bool group) const {
    if (!m_db.isOpen()) return {};
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id FROM messages WHERE is_group = :g ORDER BY ts DESC LIMIT 1;"));
    q.bindValue(QStringLiteral(":g"), group ? 1 : 0);
    return (q.exec() && q.next()) ? q.value(0).toString() : QString();
}

void ZaloOfflineStore::setMetaValue(const QString& key, const QString& value) {
    if (!m_db.isOpen()) return;
    QSqlQuery m(m_db);
    m.prepare("INSERT INTO meta (key, value) VALUES (:k, :v) ON CONFLICT(key) DO UPDATE SET value = excluded.value;");
    m.bindValue(":k", key);
    m.bindValue(":v", value);
    m.exec();
    if (key == QLatin1String("owner_uid")) {
        m_ownerUid = value;
        m_ownerUidLoaded = true;
    }
}

namespace {
constexpr int kReparseChunkRows = 200;
}

QSet<QString> ZaloOfflineStore::reparseStored(const StoredReparseFn& fn) {
    QSet<QString> touched;
    qint64 afterRowId = 0;
    while (reparseStoredChunk(fn, afterRowId, kReparseChunkRows, touched)) {}
    return touched;
}

bool ZaloOfflineStore::reparseStoredChunk(const StoredReparseFn& fn, qint64& afterRowId, int limit,
                                          QSet<QString>& touched) {
    if (!m_db.isOpen() || limit <= 0) return false;
    struct Update { QString id; QString convId; Models::MessageItem item; };
    QVector<Update> updates;
    int scanned = 0;
    {
        QSqlQuery r(m_db);
        r.setForwardOnly(true);
        r.prepare("SELECT rowid, id, conv_id, is_group, raw, text, message_type, media_url, href FROM messages "
                  "WHERE rowid > :after AND is_recalled = 0 AND raw IS NOT NULL AND length(raw) > 0 "
                  "ORDER BY rowid LIMIT :limit;");
        r.bindValue(":after", afterRowId);
        r.bindValue(":limit", limit);
        r.exec();
        while (r.next()) {
            ++scanned;
            afterRowId = r.value(0).toLongLong();
            const QJsonObject raw = decodeRaw(r.value(4));
            if (raw.isEmpty()) continue;
            Models::MessageItem item;
            if (!fn(raw, r.value(3).toInt() == 1, &item)) continue;
            if (item.text == r.value(5).toString() && item.messageType == r.value(6).toString() &&
                item.mediaUrl == r.value(7).toString() && item.href == r.value(8).toString()) {
                continue;
            }
            updates.append({r.value(1).toString(), r.value(2).toString(), item});
        }
    }
    const bool more = scanned == limit;
    if (updates.isEmpty()) return more;
    m_db.transaction();
    QSqlQuery w(m_db);
    w.prepare("UPDATE messages SET text = :text, message_type = :type, href = :href, media_url = :media WHERE id = :id;");
    for (const Update& u : std::as_const(updates)) {
        w.bindValue(":text", u.item.text);
        w.bindValue(":type", u.item.messageType);
        w.bindValue(":href", u.item.href);
        w.bindValue(":media", u.item.mediaUrl);
        w.bindValue(":id", u.id);
        if (!w.exec()) continue;
        indexMessage(u.id, u.item);
        touched.insert(u.convId);
    }
    m_db.commit();
    return more;
}

qint64 ZaloOfflineStore::expiryOf(const QJsonObject& raw, qint64 ts) {
    static const QSet<QString> broadcast{QStringLiteral("chat.webcontent"), QStringLiteral("chat.webcontent.v2"),
                                         QStringLiteral("chat.list.action"), QStringLiteral("chat.ecard")};
    if (ts <= 0 || broadcast.contains(raw.value("msgType").toString())) return 0;
    const qint64 ttl = raw.value("ttl").toVariant().toLongLong();
    return ttl > 0 ? ts + ttl : 0;
}

QVector<QPair<QString, QString>> ZaloOfflineStore::purgeExpired(qint64 now) {
    QVector<QPair<QString, QString>> gone;
    if (!m_db.isOpen()) return gone;
    QSqlQuery q(m_db);
    q.prepare("SELECT conv_id, id FROM messages WHERE expire_on > 0 AND expire_on <= :now;");
    q.bindValue(":now", now);
    if (q.exec()) {
        while (q.next()) gone.append({q.value(0).toString(), q.value(1).toString()});
    }
    if (gone.isEmpty()) return gone;
    SqlSavepoint tx(m_db, QStringLiteral("purge_expired"));
    if (!tx.active) return {};
    const auto execPurge = [&](const char* sql) {
        if (!q.prepare(QString::fromLatin1(sql))) return false;
        q.bindValue(":now", now);
        return q.exec();
    };
    bool ok = execPurge("DELETE FROM reaction_events WHERE msg_id IN (SELECT id FROM messages WHERE expire_on > 0 AND expire_on <= :now);")
              && execPurge("DELETE FROM unread_reactions WHERE msg_id IN (SELECT id FROM messages WHERE expire_on > 0 AND expire_on <= :now);")
              && execPurge("DELETE FROM messages WHERE expire_on > 0 AND expire_on <= :now;");
    if (!ok) {
        m_databaseError = q.lastError().text();
        tx.rollback();
        emit databaseStateChanged();
        return {};
    }
    if (!tx.release()) return {};
    return gone;
}

qint64 ZaloOfflineStore::nextExpiry(qint64 now) const {
    if (!m_db.isOpen()) return 0;
    QSqlQuery q(m_db);
    q.prepare(kSqlNextExpiry);
    q.bindValue(":now", now);
    return (q.exec() && q.next()) ? q.value(0).toLongLong() : 0;
}

bool ZaloOfflineStore::markRecalled(const QString& convId, const QString& msgId, const QString& placeholder) {
    if (!m_db.isOpen() || convId.isEmpty() || msgId.isEmpty()) return false;
    QSqlQuery q(m_db);
    q.prepare("UPDATE messages SET is_recalled = 1, text = :text, message_type = 'text', media_url = '', "
              "reaction = '', href = '', file_size = 0 WHERE id = :id AND conv_id = :conv;");
    q.bindValue(":text", placeholder);
    q.bindValue(":id", msgId);
    q.bindValue(":conv", convId);
    if (!q.exec()) return false;
    const bool touched = q.numRowsAffected() > 0;
    if (touched) scrubRecalled(msgId);
    removeUnreadReactions(msgId);
    Models::MessageItem gone;
    gone.isRecalled = true;
    if (touched) indexMessage(msgId, gone);
    return touched;
}

bool ZaloOfflineStore::deleteMessage(const QString& msgId) {
    if (!m_db.isOpen() || msgId.isEmpty()) return false;
    SqlSavepoint tx(m_db, QStringLiteral("delete_message"));
    if (!tx.active) return false;
    QSqlQuery q(m_db);
    const auto execWithId = [&](const char* sql) {
        if (!q.prepare(QString::fromLatin1(sql))) return false;
        q.bindValue(":id", msgId);
        return q.exec();
    };
    bool ok = execWithId("DELETE FROM reaction_events WHERE msg_id = :id;")
              && execWithId("DELETE FROM unread_reactions WHERE msg_id = :id;")
              && execWithId("DELETE FROM messages WHERE id = :id;");
    if (!ok) {
        m_databaseError = q.lastError().text();
        tx.rollback();
        emit databaseStateChanged();
        return false;
    }
    if (!tx.release()) return false;
    return true;
}

bool ZaloOfflineStore::dropEmptyConversation(const QString& convId) {
    if (!m_db.isOpen() || convId.isEmpty()) return false;
    QSqlQuery left(m_db);
    left.prepare("SELECT 1 FROM messages WHERE conv_id = :conv AND id NOT GLOB 'sys-*' LIMIT 1;");
    left.bindValue(":conv", convId);
    if (!left.exec() || left.next()) return false;
    return deleteConversation(convId);
}

bool ZaloOfflineStore::deleteMessagesUpTo(const QString& convId, const QString& lastMsgId) {
    if (!m_db.isOpen() || convId.isEmpty()) return false;
    bool numeric = false;
    lastMsgId.toLongLong(&numeric);
    if (!numeric) return false;
    qint64 lastTs = 0;
    {
        QSqlQuery tsQuery(m_db);
        tsQuery.prepare("SELECT ts FROM messages WHERE id = :id LIMIT 1;");
        tsQuery.bindValue(":id", lastMsgId);
        if (tsQuery.exec() && tsQuery.next()) lastTs = tsQuery.value(0).toLongLong();
    }
    SqlSavepoint tx(m_db, QStringLiteral("delete_messages_up_to"));
    if (!tx.active) return false;
    QSqlQuery q(m_db);
    const auto execWithRange = [&](const QString& sql) {
        if (!q.prepare(sql)) return false;
        q.bindValue(":conv", convId);
        q.bindValue(":last", lastMsgId);
        q.bindValue(":last_ts", lastTs);
        return q.exec();
    };
    const QString bound = QStringLiteral("((id NOT GLOB '*[^0-9]*' AND length(id) > 0 "
                                         "AND CAST(id AS INTEGER) <= CAST(:last AS INTEGER)) "
                                         "OR (instr(id, '_') > 0 AND ts <= :last_ts))");
    bool ok = execWithRange(QStringLiteral("DELETE FROM reaction_events WHERE msg_id IN "
                                           "(SELECT id FROM messages WHERE conv_id = :conv AND %1);")
                                .arg(bound))
              && execWithRange(QStringLiteral("DELETE FROM unread_reactions WHERE conv_id = :conv AND msg_id IN "
                                              "(SELECT id FROM messages WHERE conv_id = :conv AND %1);")
                                   .arg(bound))
              && execWithRange(QStringLiteral("DELETE FROM messages WHERE conv_id = :conv AND %1;")
                                   .arg(bound));
    if (!ok) {
        m_databaseError = q.lastError().text();
        tx.rollback();
        emit databaseStateChanged();
        return false;
    }
    if (!tx.release()) return false;
    return true;
}

int ZaloOfflineStore::countIncomingAfter(const QString& convId, qulonglong readPoint) const {
    if (!m_db.isOpen() || convId.isEmpty()) return -1;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT COUNT(*), SUM(CASE WHEN is_mine = 0 AND is_recalled = 0 AND id GLOB '[0-9]*' "
                             "AND length(id) > 0 AND CAST(id AS INTEGER) > :point THEN 1 ELSE 0 END) "
                             "FROM messages WHERE conv_id = :conv;"));
    q.bindValue(QStringLiteral(":conv"), convId);
    q.bindValue(QStringLiteral(":point"), static_cast<qint64>(readPoint));
    if (!q.exec() || !q.next()) return -1;
    if (q.value(0).toInt() <= 0) return -1;
    return q.value(1).toInt();
}

bool ZaloOfflineStore::saveProfile(const CachedProfile& p) {
    if (!m_db.isOpen() || p.id.isEmpty()) return false;
    QSqlQuery q(m_db);
    q.prepare("INSERT OR REPLACE INTO profiles (id, name, avatar, is_group, member_count, is_friend, is_oa) "
              "VALUES (:id, :name, :avatar, :is_group, :member_count, :is_friend, :is_oa);");
    q.bindValue(":id", p.id);
    q.bindValue(":name", p.name);
    q.bindValue(":avatar", p.avatar);
    q.bindValue(":is_group", p.isGroup ? 1 : 0);
    q.bindValue(":member_count", p.memberCount);
    q.bindValue(":is_friend", p.isFriend ? 1 : 0);
    q.bindValue(":is_oa", p.isOfficial ? 1 : 0);
    return q.exec();
}

QVector<ZaloOfflineStore::CachedProfile> ZaloOfflineStore::loadProfiles() {
    QVector<CachedProfile> list;
    if (!m_db.isOpen()) return list;
    QSqlQuery q("SELECT id, name, avatar, is_group, member_count, is_friend, is_oa FROM profiles;", m_db);
    while (q.next()) {
        list.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toInt() == 1,
                     q.value(4).toInt(), q.value(5).toInt() == 1, q.value(6).toInt() == 1});
    }
    return list;
}

bool ZaloOfflineStore::beginBatch() {
    if (!m_db.isOpen()) return false;
    if (m_batchDepth == 0 && !m_db.transaction()) return false;
    ++m_batchDepth;
    return true;
}

void ZaloOfflineStore::endBatch() {
    if (!m_db.isOpen() || m_batchDepth <= 0) return;
    if (--m_batchDepth == 0) m_db.commit();
}

void ZaloOfflineStore::setOfflineActive(bool active) {
    const QString state = active ? QStringLiteral("DISCONNECTED") : QStringLiteral("CONNECTED");
    const bool recovered = !active && m_syncState == "CHECKING";
    if (m_isOfflineActive != active) {
        m_isOfflineActive = active;
        emit offlineStateChanged(m_isOfflineActive);
    }
    if (m_syncState != state) {
        m_syncState = state;
        emit syncStateChanged(m_syncState);
    }
    if (recovered) emit recoveryCompleted(true);
}

void ZaloOfflineStore::startSyncRecovery() {
    m_syncState = "CHECKING";
    emit syncStateChanged(m_syncState);
}

}
