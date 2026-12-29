#include "test_system.h"

void TestSystem::testMessageSearchFtsAndRawCodec() {
        using Sen::Core::Models::MessageItem;
        QCOMPARE(ZaloOfflineStore::ftsQuery("Đường  phố\"x"), QString("\"duong\"* \"pho\"* \"x\"*"));
        QCOMPARE(ZaloOfflineStore::ftsQuery("  ** \" "), QString());
        const QJsonObject rawIn{{"msgId", "1"}, {"content", "Fixture payload"}};
        const QByteArray packed = ZaloOfflineStore::encodeRaw(rawIn);
        QVERIFY(!packed.isEmpty() && packed.at(0) != '{');
        QCOMPARE(ZaloOfflineStore::decodeRaw(packed), rawIn);
        QCOMPARE(ZaloOfflineStore::decodeRaw(QString("{\"a\":1}")).value("a").toInt(), 1);
        QVERIFY(ZaloOfflineStore::decodeRaw(QVariant()).isEmpty());
        {
            ZaloOfflineStore store;
            store.clearCache();
            QVERIFY(store.ftsAvailable());
            auto msg = [](const QString& id, const QString& text, qint64 ts) {
                MessageItem m;
                m.id = id;
                m.text = text;
                m.messageType = "text";
                m.senderName = "Fixture";
                m.ts = ts;
                return m;
            };
            QVERIFY(store.saveMessage("u-fts-a", msg("7001", "Hẹn gặp ở đường Fixture lúc 9 giờ", 1000), rawIn));
            QVERIFY(store.saveMessage("u-fts-a", msg("7002", "Không liên quan", 2000)));
            QVERIFY(store.saveMessage("u-fts-b", msg("7003", "Đường mới mở", 3000)));
            QCOMPARE(store.rawMessage("7001"), rawIn);
            auto ids = [](const QVector<ZaloOfflineStore::SearchHit>& hits) {
                QStringList out;
                for (const auto& h : hits) out << h.msgId;
                return out;
            };
            QCOMPARE(ids(store.searchMessages("duong")), (QStringList{"7003", "7001"}));
            QCOMPARE(ids(store.searchMessages("DUONG fixt", "u-fts-a")), QStringList{"7001"});
            QCOMPARE(ids(store.searchMessages("hen gap")), QStringList{"7001"});
            QVERIFY(store.searchMessages("\"").isEmpty());
            QVERIFY(store.markRecalled("u-fts-b", "7003", "Tin nhắn đã được thu hồi"));
            QCOMPARE(ids(store.searchMessages("duong")), QStringList{"7001"});
            QVERIFY(store.deleteMessage("7001"));
            QVERIFY(store.searchMessages("duong").isEmpty());
            QVERIFY(store.saveMessage("u-fts-a", msg("7002", "Giờ thì có đường", 2000)));
            QCOMPARE(ids(store.searchMessages("duong")), QStringList{"7002"});
            QCOMPARE(store.countMessagesBetween("u-fts-a", 0, 5000), 1);
            QString conv;
            QCOMPARE(store.messageTs("7002", &conv), 2000);
            QCOMPARE(conv, QString("u-fts-a"));
        }
        const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("offline.db");
        {
            QSqlDatabase legacy = QSqlDatabase::addDatabase("QSQLITE", "fts_legacy");
            legacy.setDatabaseName(path);
            QVERIFY(legacy.open());
            QSqlQuery q(legacy);
            QVERIFY(q.exec("INSERT INTO messages (id, conv_id, text, message_type, ts, is_recalled, raw) VALUES "
                           "('7100', 'u-fts-c', 'Đường cũ', 'text', 10, 0, '{\"legacy\":true}');"));
            QVERIFY(q.exec("DELETE FROM meta WHERE key IN ('fts_version', 'raw_codec');"));
            QVERIFY(q.exec("DELETE FROM messages_fts;"));
            legacy.close();
        }
        QSqlDatabase::removeDatabase("fts_legacy");
        {
            ZaloOfflineStore upgraded;
            QCOMPARE(upgraded.searchMessages("duong cu").size(), 1);
            QCOMPARE(upgraded.rawMessage("7100").value("legacy").toBool(), true);
            QCOMPARE(upgraded.pragmaForTesting("auto_vacuum"), QString("2"));
            upgraded.clearCache();
        }
    }

void TestSystem::testCliMsgIdLookupsUseIndex() {
        // idx_messages_conv_cli and idx_messages_cli are partial (WHERE cli_msg_id <> ''). SQLite only uses a
        // partial index when the query repeats that condition; otherwise every saved message scans the whole
        // conversation, which makes phone history import quadratic.
        ZaloOfflineStore store;
        store.clearCache();
        QSqlDatabase db = QSqlDatabase::database(store.connectionNameForTesting());
        QVERIFY(db.isOpen());
        const struct {
            const char* sql;
            const char* index;
        } cases[] = {
            {ZaloOfflineStore::kSqlFindCliDuplicates, "idx_messages_conv_cli"},
            {ZaloOfflineStore::kSqlIdByConvAndCliId, "idx_messages_conv_cli"},
            {ZaloOfflineStore::kSqlIdByCliId, "idx_messages_cli"},
            {ZaloOfflineStore::kSqlTsByCliId, "idx_messages_cli"},
        };
        for (const auto& c : cases) {
            QSqlQuery q(db);
            QVERIFY2(q.prepare(QStringLiteral("EXPLAIN QUERY PLAN ") + QLatin1String(c.sql)), c.sql);
            for (const char* name : {":conv", ":c", ":cli", ":id"}) {
                if (QByteArray(c.sql).contains(QByteArray(name) + ' ') || QByteArray(c.sql).contains(QByteArray(name) + ';')) {
                    q.bindValue(QLatin1String(name), QStringLiteral("x"));
                }
            }
            QVERIFY2(q.exec(), c.sql);
            QStringList plan;
            while (q.next()) plan << q.value(3).toString();
            const QString joined = plan.join(QStringLiteral(" | "));
            QVERIFY2(joined.contains(QLatin1String(c.index)), qPrintable(QStringLiteral("%1 -> %2").arg(c.sql, joined)));
        }
    }

void TestSystem::testOfflineStoreSqlite() {
        ZaloOfflineStore store;

        Sen::Core::Models::ConversationItem item;
        item.id = "test-conv-sqlite";
        item.name = "Test SQLite Contact";
        item.lastMessage = "Tin nhắn lưu ngoại tuyến";
        item.timestampStr = "12:30";
        item.unreadCount = 0;
        item.isOnline = true;
        item.isPinned = false;
        item.category = "priority";

        bool savedConv = store.saveConversation(item);
        QVERIFY(savedConv);

        QVector<Sen::Core::Models::ConversationItem> convs = store.loadConversations();
        QVERIFY(!convs.isEmpty());

        Sen::Core::Models::MessageItem msg;
        msg.id = "msg-sqlite-1";
        msg.senderName = "Tôi";
        msg.text = "Tin nhắn offline SQLite";
        msg.timeStr = "12:31";
        msg.isMine = true;
        msg.isE2EE = false;
        msg.messageType = "text";

        bool savedMsg = store.saveMessage("test-conv-sqlite", msg);
        QVERIFY(savedMsg);

        QVector<Sen::Core::Models::MessageItem> msgs = store.loadMessages("test-conv-sqlite");
        QVERIFY(!msgs.isEmpty());
        QCOMPARE(msgs.first().text, QString("Tin nhắn offline SQLite"));

        store.setOfflineActive(true);
        QCOMPARE(store.isOfflineActive(), true);
        QCOMPARE(store.syncState(), QString("DISCONNECTED"));

        store.setOfflineActive(false);
        QCOMPARE(store.isOfflineActive(), false);
    }

void TestSystem::testOfflineStoreFailureInjection() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        {
            ZaloOfflineStore store;
            QSignalSpy stateSpy(&store, &ZaloOfflineStore::databaseStateChanged);
            QVERIFY(!store.initializeDatabase(dir.path()));
            QVERIFY(store.isDegraded());
            QVERIFY(!store.databaseError().isEmpty());
            QVERIFY(store.initializeDatabase(dir.filePath(QStringLiteral("recovered.db"))));
            QVERIFY(!store.isDegraded());
            QVERIFY(store.databaseError().isEmpty());
            QCOMPARE(stateSpy.count(), 2);
        }
        const QString dbPath = dir.filePath(QStringLiteral("rollback.db"));
        ZaloOfflineStore store;
        QVERIFY(store.initializeDatabase(dbPath));
        ConversationItem conv;
        conv.id = QStringLiteral("c-rollback");
        conv.name = QStringLiteral("Rollback Fixture");
        QVERIFY(store.saveConversation(conv));
        MessageItem msg;
        msg.id = QStringLiteral("m-rollback");
        msg.senderName = QStringLiteral("Fixture");
        msg.text = QStringLiteral("keep me");
        msg.messageType = QStringLiteral("text");
        QVERIFY(store.saveMessage(conv.id, msg));
        {
            QSqlDatabase raw = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                         QStringLiteral("offline_failure_inject"));
            raw.setDatabaseName(dbPath);
            QVERIFY(raw.open());
            QSqlQuery q(raw);
            QVERIFY(q.exec(QStringLiteral("DROP TABLE reaction_events;")));
            raw.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("offline_failure_inject"));
        QSignalSpy stateSpy(&store, &ZaloOfflineStore::databaseStateChanged);
        QVERIFY(!store.deleteConversation(conv.id));
        QVERIFY(stateSpy.count() >= 1);
        QVERIFY(!store.databaseError().isEmpty());
        QCOMPARE(store.loadMessages(conv.id).size(), 1);
        QVERIFY(!store.loadConversations().isEmpty());
        QVERIFY(!store.deleteMessage(QStringLiteral("m-rollback")));
        QCOMPARE(store.loadMessages(conv.id).size(), 1);
    }

    // Probe (Bug 1 suspect, commit 34a4b26): savepoint-based deletes/purges run
    // inside beginBatch()'s transaction during ingest. They must not lose or
    // resurrect neighbouring saves.

void TestSystem::testOfflineBatchWithSavepointOps() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        ZaloOfflineStore store;
        QVERIFY(store.initializeDatabase(dir.filePath(QStringLiteral("batch.db"))));
        ConversationItem conv;
        conv.id = QStringLiteral("c-batch");
        conv.name = QStringLiteral("Batch Fixture");
        QVERIFY(store.saveConversation(conv));
        auto saveMsg = [&store](const QString& id, qint64 ts, const QJsonObject& raw = {}) {
            MessageItem m;
            m.id = id;
            m.text = id;
            m.ts = ts;
            m.messageType = QStringLiteral("text");
            return store.saveMessage(QStringLiteral("c-batch"), m, raw);
        };
        auto ids = [&store] {
            QStringList out;
            for (const auto& m : store.loadMessages(QStringLiteral("c-batch"))) out << m.id;
            return out;
        };
        QVERIFY(saveMsg(QStringLiteral("del-1"), 1000));
        QVERIFY(saveMsg(QStringLiteral("keep-1"), 2000));
        // expire_on = ts + ttl = 1001 (already expired at purge time below)
        QVERIFY(saveMsg(QStringLiteral("exp-1"), 1000, QJsonObject{{"ttl", 1}}));

        QVERIFY(store.beginBatch());
        QVERIFY(saveMsg(QStringLiteral("batch-1"), 3000));
        QVERIFY(store.deleteMessage(QStringLiteral("del-1")));
        QVERIFY(saveMsg(QStringLiteral("batch-2"), 4000));
        const auto purged = store.purgeExpired(5000);
        QVERIFY(purged.contains(qMakePair(QStringLiteral("c-batch"), QStringLiteral("exp-1"))));
        QVERIFY(saveMsg(QStringLiteral("batch-3"), 6000));
        store.endBatch();

        QCOMPARE(ids(), QStringList({QStringLiteral("keep-1"), QStringLiteral("batch-1"),
                                     QStringLiteral("batch-2"), QStringLiteral("batch-3")}));

        // Nested batches with a savepoint op in between.
        QVERIFY(store.beginBatch());
        QVERIFY(store.beginBatch());
        QVERIFY(store.deleteMessage(QStringLiteral("keep-1")));
        store.endBatch();
        QVERIFY(saveMsg(QStringLiteral("batch-4"), 7000));
        store.endBatch();
        QCOMPARE(ids(), QStringList({QStringLiteral("batch-1"), QStringLiteral("batch-2"),
                                     QStringLiteral("batch-3"), QStringLiteral("batch-4")}));

        // Standalone savepoint ops afterwards: no dangling transaction.
        QVERIFY(store.deleteMessage(QStringLiteral("batch-4")));
        QVERIFY(saveMsg(QStringLiteral("after-1"), 8000));
        QCOMPARE(ids(), QStringList({QStringLiteral("batch-1"), QStringLiteral("batch-2"),
                                     QStringLiteral("batch-3"), QStringLiteral("after-1")}));
    }

void TestSystem::testGapFillContinuationDecision() {
        // Fetched page ends after the cache begins: keep paging.
        QVERIFY(ZaloClient::shouldContinueGapFill(5000, 1000, 1, 0, false));
        QVERIFY(ZaloClient::shouldContinueGapFill(5000, 1000, 20, 0, false));
        QVERIFY(ZaloClient::shouldContinueGapFill(5000, 1000, 1, 99, false));
        // Fetched page overlaps the cache: ranges are contiguous, stop.
        QVERIFY(!ZaloClient::shouldContinueGapFill(500, 1000, 1, 0, false));
        QVERIFY(!ZaloClient::shouldContinueGapFill(1000, 1000, 1, 0, false));
        // No cache (fresh thread) or empty page: nothing to fill towards.
        QVERIFY(!ZaloClient::shouldContinueGapFill(5000, 0, 1, 0, false));
        QVERIFY(!ZaloClient::shouldContinueGapFill(0, 1000, 1, 0, false));
        // Server says there is no more, or a cap is reached: per-chat page
        // 21, or the 100th startup follow-up already issued.
        QVERIFY(!ZaloClient::shouldContinueGapFill(5000, 1000, 1, 0, true));
        QVERIFY(!ZaloClient::shouldContinueGapFill(5000, 1000, 21, 0, false));
        QVERIFY(!ZaloClient::shouldContinueGapFill(5000, 1000, 1, 100, false));
    }

void TestSystem::testFetchCursorRestoredFromOfflineMeta() {
        ZaloClient client;
        QVERIFY(client.offlineStore() != nullptr);
        client.offlineStore()->bindOwner(QStringLiteral("u-cursor-owner"));
        client.setMyUidForTesting(QStringLiteral("u-cursor-owner"));
        client.offlineStore()->setMetaValue(QStringLiteral("last_action_id"), QStringLiteral("111"));
        client.offlineStore()->setMetaValue(QStringLiteral("last_action_id_other"), QStringLiteral("222"));

        client.restoreFetchCursor();

        QVERIFY(client.apiClient() != nullptr);
        QVERIFY(client.apiClient()->session() != nullptr);
        QCOMPARE(client.apiClient()->session()->fetchCursor(), QStringLiteral("111"));
        QCOMPARE(client.apiClient()->session()->fetchCursorOther(), QStringLiteral("222"));
    }

void TestSystem::testOfflineCacheTimelineAndOwner() {
        {
            ZaloOfflineStore store;
            store.bindOwner("u-owner-fixture");
            store.clearCache();
            store.bindOwner("u-owner-fixture");
            ConversationItem conv; conv.id = "u-fixture-peer"; conv.name = "Fixture Peer"; conv.lastTs = 2000;
            conv.lastMessage = "second"; conv.isMuted = true;
            QVERIFY(store.saveConversation(conv));
            MessageItem later; later.id = "502"; later.text = "second"; later.ts = 2000; later.senderId = "u-fixture-peer";
            MessageItem earlier; earlier.id = "501"; earlier.text = "first"; earlier.ts = 1000; earlier.isMine = true;
            earlier.status = "seen"; earlier.quoteText = "q"; earlier.quoteSender = "Fixture";
            const QJsonObject raw{{"msgId", "502"}, {"uidFrom", "u-fixture-peer"}, {"idTo", "0"}, {"content", "second"}};
            QVERIFY(store.saveMessage("u-fixture-peer", later, raw, false));
            QVERIFY(store.saveMessage("u-fixture-peer", earlier, {}, false));
            MessageItem localEcho; localEcho.id = "local-1-1"; localEcho.text = "x";
            QVERIFY(!store.saveMessage("u-fixture-peer", localEcho));
            later.reaction = "❤️";
            QVERIFY(store.saveMessage("u-fixture-peer", later));
            store.saveProfile({"u-fixture-peer", "Fixture Peer", "", false, 0, true});

            QHash<QString, QJsonObject> raws;
            const auto msgs = store.loadMessages("u-fixture-peer", &raws);
            QCOMPARE(msgs.size(), 2);
            QCOMPARE(msgs.at(0).id, QString("501"));
            QCOMPARE(msgs.at(0).status, QString("seen"));
            QCOMPARE(msgs.at(0).quoteText, QString("q"));
            QCOMPARE(msgs.at(1).reaction, QString::fromUtf8("❤️"));
            QCOMPARE(raws.value("502").value("content").toString(), QString("second"));
            QCOMPARE(store.loadConversations().first().lastTs, qint64(2000));
        }

        {
            ZaloClient client;
            QVERIFY(!client.openOfflineCacheForTesting("u-someone-else"));
            QVERIFY(client.openOfflineCacheForTesting("u-owner-fixture"));
            QVERIFY(client.conversationModel()->contains("u-fixture-peer"));
            QCOMPARE(client.conversationModel()->conversation("u-fixture-peer").isMuted, true);
            client.selectConversation("u-fixture-peer", "Fixture Peer", "");
            QCOMPARE(client.messageModel()->rowCount(), 2);
            QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString(),
                     QString("501"));
            QVERIFY(client.canRecall("501") == false);
        }

        {
            ZaloOfflineStore store;
            QVERIFY(store.bindOwner("u-other-owner"));
            QVERIFY(store.loadConversations().isEmpty());
            QVERIFY(store.loadMessages("u-fixture-peer").isEmpty());
            store.clearCache();
        }
    }

void TestSystem::testClearOfflineMessagesPreservesMetaAndRefreshesOpenChat() {
        using Sen::Core::Models::MessageItem;
        using Sen::Core::Platform::StorageManager;
        const QString owner = QStringLiteral("u-clear-owner");
        const QString peer = QStringLiteral("u-clear-peer");
        ZaloClient client;
        QVERIFY(client.offlineStore() != nullptr);
        auto* store = client.offlineStore();
        store->bindOwner(owner);
        store->clearCache();
        store->bindOwner(owner);
        store->setMetaValue(QStringLiteral("phone_history_synced"), QStringLiteral("1"));
        store->setMetaValue(QStringLiteral("last_action_id"), QStringLiteral("111"));
        store->setMetaValue(QStringLiteral("last_action_id_other"), QStringLiteral("222"));
        const QHash<QString, qint64> checkpoints{{QStringLiteral("messages"), 9001},
                                                  {QStringLiteral("reactions"), 9002}};
        QVERIFY(store->saveSyncCheckpoints(checkpoints));
        ConversationItem conv;
        conv.id = peer;
        conv.name = QStringLiteral("Fixture Clear Peer");
        conv.lastMessage = QStringLiteral("fixture clear message");
        conv.lastTs = 2000;
        QVERIFY(store->saveConversation(conv));
        MessageItem msg;
        msg.id = QStringLiteral("8001");
        msg.text = QStringLiteral("fixture clear message");
        msg.messageType = QStringLiteral("text");
        msg.senderName = QStringLiteral("Fixture");
        msg.ts = 2000;
        const QJsonObject raw{{"msgId", "8001"}, {"content", "fixture clear message"}};
        QVERIFY(store->saveMessage(peer, msg, raw, false));
        QVERIFY(store->addReactionEvent(QStringLiteral("8001"), QStringLiteral("u-other"), QStringLiteral(":>"),
                                        QStringLiteral("evt-1"), 2000));
        QVERIFY(store->saveReadPoint(peer, QStringLiteral("8001")));
        store->saveProfile({peer, QStringLiteral("Fixture Clear Peer"), QString(), false, 0, true});
        QVERIFY(!store->searchMessages(QStringLiteral("fixture clear")).isEmpty());

        client.setMyUidForTesting(owner);
        QVERIFY(client.openOfflineCacheForTesting(owner));
        client.selectConversation(peer, QStringLiteral("Fixture Clear Peer"), QString());
        QCOMPARE(client.messageModel()->rowCount(), 1);

        QSignalSpy usageSpy(client.storage(), &StorageManager::usageReady);
        client.storage()->usage();
        QVERIFY(usageSpy.wait(5000));
        const QVariantList usage = usageSpy.last().at(0).value<QVariantList>();
        QCOMPARE(usage.size(), 7);
        QVariantMap offlineRow;
        for (const QVariant& v : usage) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("key")).toString() == QLatin1String("offline")) offlineRow = m;
        }
        QCOMPARE(offlineRow.value(QStringLiteral("key")).toString(), QStringLiteral("offline"));
        QCOMPARE(offlineRow.value(QStringLiteral("clearable")).toBool(), true);
        qint64 diskBytes = 0;
        const QString base = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                 .filePath(QStringLiteral("offline.db"));
        for (const char* suffix : {"", "-wal", "-shm"}) {
            const QFileInfo fi(base + QLatin1String(suffix));
            if (fi.exists()) diskBytes += fi.size();
        }
        QVERIFY(diskBytes > 0);
        QCOMPARE(offlineRow.value(QStringLiteral("bytes")).toLongLong(), diskBytes);

        QSignalSpy convSpy(&client, &ZaloClient::currentConversationChanged);
        QSignalSpy clearSpy(client.storage(), &StorageManager::cleared);
        client.storage()->clear(QStringLiteral("offline"));
        QVERIFY(clearSpy.wait(5000));
        QCOMPARE(clearSpy.last().at(0).toString(), QStringLiteral("offline"));
        QVERIFY(clearSpy.last().at(1).toLongLong() >= 0);
        QVERIFY(convSpy.count() >= 1);
        QCOMPARE(client.currentConversationId(), peer);
        QCOMPARE(client.messageModel()->rowCount(), 0);

        QVERIFY(store->loadMessages(peer).isEmpty());
        QVERIFY(store->loadConversations().isEmpty());
        QVERIFY(store->loadReadPoints().isEmpty());
        QVERIFY(store->unreadReactionsOf(peer).isEmpty());
        QVERIFY(store->searchMessages(QStringLiteral("fixture clear")).isEmpty());
        QVERIFY(!store->loadProfiles().isEmpty());
        QCOMPARE(store->ownerUid(), owner);
        QVERIFY2(store->metaValue(QStringLiteral("phone_history_synced")).isEmpty(),
                 "clear must drop phone_history_synced so the next sync fetches everything");
        QCOMPARE(store->metaValue(QStringLiteral("last_action_id")), QStringLiteral("111"));
        QCOMPARE(store->metaValue(QStringLiteral("last_action_id_other")), QStringLiteral("222"));
        QVERIFY2(store->syncCheckpoints().isEmpty(),
                 "clear must drop sync checkpoints so the next sync is not incremental");
        QCOMPARE(store->pragmaForTesting(QStringLiteral("freelist_count")), QStringLiteral("0"));
        client.restoreFetchCursor();
        QCOMPARE(client.apiClient()->session()->fetchCursor(), QStringLiteral("111"));
        QCOMPARE(client.apiClient()->session()->fetchCursorOther(), QStringLiteral("222"));
        store->clearCache();
    }

void TestSystem::testOfflineOwnerlessCacheIsAdopted() {
        {
            ZaloOfflineStore store;
            store.clearCache();
            ConversationItem conv; conv.id = "u-ownerless"; conv.name = "Ownerless";
            QVERIFY(store.saveConversation(conv));
        }
        ZaloOfflineStore reopened;
        QVERIFY(!reopened.bindOwner("u-adopted-owner"));
        QCOMPARE(reopened.ownerUid(), QString("u-adopted-owner"));
        QCOMPARE(reopened.loadConversations().size(), 1);
    }

void TestSystem::testOfflineStorePagingSameTimestamp() {
        ZaloOfflineStore store;
        store.bindOwner("u-page-owner");
        store.clearCache();
        store.bindOwner("u-page-owner");
        constexpr qint64 kTs = 1700000000000LL;
        for (int i = 1; i <= 250; ++i) {
            MessageItem m;
            m.id = QString::number(i);
            m.text = QStringLiteral("msg %1").arg(i);
            m.ts = kTs;
            m.senderId = QStringLiteral("u-page-peer");
            QVERIFY2(store.saveMessage("u-page-peer", m), qPrintable(m.id));
        }
        QSet<QString> seen;
        auto page = store.loadMessages("u-page-peer", nullptr, 200);
        QCOMPARE(page.size(), 200);
        for (const auto& m : page) seen.insert(m.id);
        for (int guard = 0; guard < 10 && !page.isEmpty(); ++guard) {
            const MessageItem& oldest = page.first();
            QVERIFY(oldest.rowid > 0);
            page = store.loadMessages("u-page-peer", nullptr, 201, oldest.ts, oldest.rowid);
            int fresh = 0;
            for (const auto& m : page)
                if (!seen.contains(m.id)) ++fresh;
            for (const auto& m : page) seen.insert(m.id);
            if (fresh == 0) break;
        }
        QCOMPARE(seen.size(), 250);
        QVERIFY(seen.contains(QStringLiteral("1")));
        QVERIFY(seen.contains(QStringLiteral("250")));

        // Oldest row arrived without a cache rowid (live/network history
        // path): resolve the paging cursor by message id instead.
        const auto firstPage = store.loadMessages("u-page-peer", nullptr, 200);
        QCOMPARE(firstPage.size(), 200);
        MessageItem oldestNoRowid = firstPage.first();
        const qint64 realRowid = oldestNoRowid.rowid;
        QVERIFY(realRowid > 0);
        oldestNoRowid.rowid = 0;
        QCOMPARE(store.messageRowid(oldestNoRowid.id), realRowid);
        const auto rest = store.loadMessages("u-page-peer", nullptr, 201, oldestNoRowid.ts,
                                             store.messageRowid(oldestNoRowid.id));
        QCOMPARE(rest.size(), 50);
        QCOMPARE(store.messageRowid(QStringLiteral("no-such-id")), qint64(0));
        store.clearCache();
    }

void TestSystem::testMobileHistoryBackupPipeline() {
        using Sen::Core::Sync::MobileHistorySync;

        const auto keys = MobileHistorySync::generateKeyPair();
        QVERIFY(!keys.publicKeyBase64.isEmpty());
        const QByteArray der = QByteArray::fromBase64(keys.publicKeyBase64.toLatin1());
        const unsigned char* p = reinterpret_cast<const unsigned char*>(der.constData());
        EVP_PKEY* pub = d2i_PUBKEY(nullptr, &p, der.size());
        QVERIFY(pub != nullptr);
        const QByteArray backupKey = QByteArray::fromHex("00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");
        EVP_PKEY_CTX* ectx = EVP_PKEY_CTX_new(pub, nullptr);
        QVERIFY(EVP_PKEY_encrypt_init(ectx) == 1);
        EVP_PKEY_CTX_set_rsa_padding(ectx, RSA_PKCS1_PADDING);
        size_t clen = 0;
        EVP_PKEY_encrypt(ectx, nullptr, &clen, reinterpret_cast<const unsigned char*>(backupKey.constData()), backupKey.size());
        QByteArray cipher(int(clen), '\0');
        QVERIFY(EVP_PKEY_encrypt(ectx, reinterpret_cast<unsigned char*>(cipher.data()), &clen,
                                 reinterpret_cast<const unsigned char*>(backupKey.constData()), backupKey.size()) == 1);
        cipher.resize(int(clen));
        EVP_PKEY_CTX_free(ectx);
        EVP_PKEY_free(pub);
        bool ok = false;
        QCOMPARE(MobileHistorySync::rsaDecrypt(keys.privateKeyPem, QString::fromLatin1(cipher.toBase64()), &ok), backupKey);
        QVERIFY(ok);
        const QString keyText = MobileHistorySync::backupKeyText(backupKey, 1);
        QCOMPARE(keyText, QString::fromLatin1(backupKey.toHex()));

        QTemporaryDir work;
        QVERIFY(work.isValid());
        auto makeDb = [&](const QString& name, const QList<QVariantList>& rows) {
            const QString conn = "fixture_" + name;
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn);
                db.setDatabaseName(work.filePath(name));
                QVERIFY(db.open());
                QSqlQuery q(db);
                QVERIFY(q.exec("CREATE TABLE ChatContent (MsgType INTEGER, TimeStamp INTEGER, MsgStatus INTEGER, "
                               "CliMsgId TEXT, SenderId TEXT, GlbMsgId TEXT, MsgContent TEXT, BinNet BLOB, TTL INTEGER)"));
                for (const QVariantList& r : rows) {
                    q.prepare("INSERT INTO ChatContent VALUES (?,?,?,?,?,?,?,?,?)");
                    for (const QVariant& v : r) q.addBindValue(v);
                    QVERIFY(q.exec());
                }
                db.close();
            }
            QSqlDatabase::removeDatabase(conn);
        };
        makeDb("1001.db", {{0, 1000, 1, "c1", "1001", "5001", QString::fromUtf8("chào bạn"), QByteArray(), 0},
                           {0, 2000, 1, "c2", "1111", "5002", QString::fromUtf8("chào"), QByteArray(), 0},
                           {36, 3000, 1, "c3", "1001", "5003", "", QByteArray(), 0}});
        makeDb("group_2002.db", {{0, 1500, 1, "c4", "1003", "6001", "hello group", QByteArray(), 0}});

        QByteArray payload;
        QByteArray table;
        QStringList names{"1001.db", "group_2002.db"};
        auto be32 = [](QByteArray& b, quint32 v) { b.append(char(v >> 24)).append(char(v >> 16)).append(char(v >> 8)).append(char(v)); };
        for (const QString& n : names) {
            QFile f(work.filePath(n));
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray data = f.readAll();
            be32(table, quint32(n.size()));
            table.append(n.toLatin1());
            be32(table, quint32(data.size()));
            payload.append(data);
        }
        QByteArray xz(int(lzma_stream_buffer_bound(size_t(payload.size()))), '\0');
        size_t xzLen = 0;
        QCOMPARE(lzma_easy_buffer_encode(6, LZMA_CHECK_CRC64, nullptr, reinterpret_cast<const uint8_t*>(payload.constData()),
                                         size_t(payload.size()), reinterpret_cast<uint8_t*>(xz.data()), &xzLen, size_t(xz.size())),
                 LZMA_OK);
        xz.resize(int(xzLen));
        QByteArray plain = QByteArray("ZDB4.0") + QByteArray(8, '\0');
        be32(plain, quint32(names.size()));
        plain += table + xz;
        plain.append(QByteArray((16 - plain.size() % 16) % 16, '\0'));
        const QByteArray aesKey = keyText.left(32).toUpper().toLatin1();
        QByteArray enc;
        for (int off = 0; off < plain.size(); off += 65536) {
            const QByteArray part = plain.mid(off, 65536);
            EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
            const unsigned char iv[16] = {0};
            EVP_EncryptInit_ex(c, EVP_aes_256_cbc(), nullptr, reinterpret_cast<const unsigned char*>(aesKey.constData()), iv);
            EVP_CIPHER_CTX_set_padding(c, 0);
            QByteArray out(part.size() + 16, '\0');
            int l1 = 0, l2 = 0;
            EVP_EncryptUpdate(c, reinterpret_cast<unsigned char*>(out.data()), &l1,
                              reinterpret_cast<const unsigned char*>(part.constData()), part.size());
            EVP_EncryptFinal_ex(c, reinterpret_cast<unsigned char*>(out.data()) + l1, &l2);
            EVP_CIPHER_CTX_free(c);
            enc += out.left(l1 + l2);
        }
        QFile backup(work.filePath("backup.zdb"));
        QVERIFY(backup.open(QIODevice::WriteOnly));
        backup.write(enc);
        backup.close();

        std::string err;
        QVERIFY(!Sen::Core::Crypto::DbCross::decompressAndDecryptZdb4(work.filePath("backup.zdb").toStdString(),
                                                                       work.filePath("bad").toStdString(),
                                                                       std::string(64, 'f'), &err));
        QVERIFY(!err.empty());
        QVERIFY(Sen::Core::Crypto::DbCross::decompressAndDecryptZdb4(work.filePath("backup.zdb").toStdString(),
                                                                      work.filePath("out").toStdString(),
                                                                      keyText.toStdString(), &err));
        QString readErr;
        const auto convs = MobileHistorySync::readBackupDirectory(work.filePath("out"), &readErr);
        QCOMPARE(convs.size(), 2);

        const QHash<QString, QString> ids{{"1001", "9001"}, {"2002", "9002"}, {"1003", "9003"}};
        int skipped = 0;
        QJsonArray oneToOne;
        QJsonArray group;
        for (const auto& c : convs) {
            const QJsonArray m = MobileHistorySync::toMessages(c, ids, "1111", "u-me-fixture", &skipped);
            (c.isGroup ? group : oneToOne) = m;
        }
        QCOMPARE(skipped, 0);
        {
            bool sawRecall = false;
            for (const QJsonValue& v : oneToOne) {
                if (v.toObject().value("msgType").toString() == QStringLiteral("chat.undo")
                    && v.toObject().value("content").toObject().value("globalMsgId").toString() == QStringLiteral("5003")) {
                    sawRecall = true;
                }
            }
            QVERIFY(sawRecall);
        }
        {
            MobileHistorySync::BackupConversation media;
            media.plainId = "1001";
            MobileHistorySync::BackupRow photoRow;
            photoRow.globalMsgId = "7001"; photoRow.cliMsgId = "c9"; photoRow.msgType = 3; photoRow.ts = 4000;
            photoRow.senderId = "1001"; photoRow.text = "[Photo] ";
            media.rows = {photoRow};
            int skippedMedia = 0;
            QVERIFY(MobileHistorySync::toMessages(media, ids, "1111", "u-me-fixture", &skippedMedia).isEmpty());
            QCOMPARE(skippedMedia, 1);
        }
        QCOMPARE(oneToOne.size(), 4);
        QCOMPARE(oneToOne.at(0).toObject().value("uidFrom").toString(), QString("9001"));
        QCOMPARE(oneToOne.at(1).toObject().value("uidFrom").toString(), QString("0"));
        QCOMPARE(oneToOne.at(1).toObject().value("idTo").toString(), QString("9001"));
        QCOMPARE(group.at(0).toObject().value("idTo").toString(), QString("9002"));
        QCOMPARE(group.at(0).toObject().value("uidFrom").toString(), QString("9003"));
        QVERIFY(MobileHistorySync::toMessages(convs.at(0), {}, "1111", "u-me-fixture").isEmpty());

        ZaloClient client;
        emit client.apiClient()->session()->messagesReceived(oneToOne, false, true);
        emit client.apiClient()->session()->messagesReceived(group, true, true);
        QVERIFY(client.conversationModel()->contains("9001"));
        QVERIFY(client.conversationModel()->contains("9002"));
        QCOMPARE(client.conversationModel()->totalUnreadCount(), 0);
        client.selectConversation("9001", "Fixture", "");
        QCOMPARE(client.messageModel()->rowCount(), 3);
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::TextRole).toString(),
                 QString::fromUtf8("chào bạn"));

        client.requestMobileSync();
        QCOMPARE(client.mobileSyncState(), 5);

        MobileHistorySync::BackupConversation v2Conv;
        v2Conv.plainId = "u-v2-peer";
        v2Conv.isGroup = true;
        MobileHistorySync::BackupRow v2Row;
        v2Row.globalMsgId = "9009";
        v2Row.cliMsgId = "5005";
        v2Row.msgType = 1;
        v2Row.ts = 1700000300000ULL;
        v2Row.ttl = 30000;
        v2Row.senderId = "u-v2-sender";
        v2Row.text = "@All hello";
        Sen::Core::Sync::V2::ParsedSyncV2Quote q;
        q.ownerId = "u-v2-owner";
        q.globalMsgId = 8008;
        q.cliMsgId = 4004;
        q.msg = "prev";
        q.fromD = "Owner";
        q.ts = 1700000200000ULL;
        v2Row.v2Quote = q;
        v2Row.v2Mentions = {Sen::Core::Sync::V2::ParsedSyncV2Mention{QStringLiteral("-1"), 0, 4, 1},
                            Sen::Core::Sync::V2::ParsedSyncV2Mention{QStringLiteral("u-v2-ment"), 5, 2, 0}};
        v2Conv.rows = {v2Row};
        const QHash<QString, QString> v2Ids{{"u-v2-peer", "u-v2-peer"}, {"u-v2-sender", "u-v2-sender"},
                                            {"u-v2-owner", "u-v2-owner"}, {"u-v2-ment", "u-v2-ment"}};
        const QJsonArray v2Out = MobileHistorySync::toMessages(v2Conv, v2Ids, "u-me-fixture", "u-me-fixture");
        QCOMPARE(v2Out.size(), 1);
        const QJsonObject v2Obj = v2Out.at(0).toObject();
        QCOMPARE(v2Obj.value("ttl").toVariant().toLongLong(), 30000LL);
        QCOMPARE(v2Obj.value("quote").toObject().value("ownerId").toString(), QStringLiteral("u-v2-owner"));
        QCOMPARE(v2Obj.value("quote").toObject().value("msg").toString(), QStringLiteral("prev"));
        QCOMPARE(v2Obj.value("mentions").toArray().size(), 2);
        QCOMPARE(v2Obj.value("mentions").toArray().at(0).toObject().value("uid").toString(), QStringLiteral("-1"));
        QCOMPARE(v2Obj.value("mentions").toArray().at(1).toObject().value("uid").toString(), QStringLiteral("u-v2-ment"));
    }

void TestSystem::testBulkHistoryImportPerformance() {
        ZaloClient client;
        auto* convs = client.conversationModel();
        QSignalSpy resets(convs, &QAbstractItemModel::modelReset);
        QJsonArray batch;
        const qint64 base = 1700000000000LL;
        for (int t = 0; t < 200; ++t) {
            for (int m = 0; m < 100; ++m) {
                const int n = t * 100 + m;
                batch.append(QJsonObject{{"msgId", QString::number(800000 + n)}, {"cliMsgId", QString::number(n)},
                                         {"uidFrom", m % 2 ? "0" : QString("u-bulk-%1").arg(t)},
                                         {"idTo", m % 2 ? QString("u-bulk-%1").arg(t) : "u-me"},
                                         {"msgType", "webchat"}, {"content", QString("fixture %1").arg(n)},
                                         {"ts", QString::number(base + n)}});
            }
        }
        QElapsedTimer timer;
        timer.start();
        emit client.apiClient()->session()->messagesReceived(batch, false, true);
        const qint64 ms = timer.elapsed();
        qInfo("bulk import of %d messages took %lld ms", int(batch.size()), ms);
        QCOMPARE(convs->rowCount(), 200);
        QCOMPARE(resets.count(), 1);
        QCOMPARE(convs->totalUnreadCount(), 0);
        QVERIFY2(ms < 20000, "bulk import is too slow");
    }

void TestSystem::testHistoryImportMemoryFootprint() {
        auto rssKb = []() -> qint64 {
            QFile f("/proc/self/status");
            if (!f.open(QIODevice::ReadOnly)) return 0;
            for (const QByteArray& line : f.readAll().split('\n')) {
                if (line.startsWith("VmRSS:")) return line.mid(6).trimmed().split(' ').first().toLongLong();
            }
            return 0;
        };
        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-mem-owner");
            owner.clearCache();
            owner.bindOwner("u-mem-owner");
        }
        ZaloClient client;
        client.openOfflineCacheForTesting("u-mem-owner");
        const qint64 before = rssKb();
        const qint64 base = 1700000000000LL;
        for (int t = 0; t < 400; ++t) {
            QJsonArray batch;
            for (int m = 0; m < 170; ++m) {
                const int n = t * 170 + m;
                batch.append(QJsonObject{{"msgId", QString::number(900000 + n)}, {"cliMsgId", QString::number(n)},
                                         {"uidFrom", m % 2 ? "0" : QString("u-mem-%1").arg(t)},
                                         {"idTo", m % 2 ? QString("u-mem-%1").arg(t) : "u-me"},
                                         {"msgType", "webchat"},
                                         {"content", QString("fixture message number %1 with some typical length text").arg(n)},
                                         {"ts", QString::number(base + n)}});
            }
            emit client.apiClient()->session()->messagesReceived(batch, false, true);
        }
        const qint64 after = rssKb();
        qInfo("RSS before %lld kB, after 68000 history messages %lld kB (+%lld kB)", before, after, after - before);
        QCOMPARE(client.conversationModel()->rowCount(), 400);
        QVERIFY2(after - before < 70000, "history of closed threads must not stay in RAM");
        client.selectConversation("u-mem-7", "Fixture", "");
        QCOMPARE(client.messageModel()->rowCount(), 170);
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString(),
                 QString::number(900000 + 7 * 170));
        for (int t = 0; t < 40; ++t) client.selectConversation(QString("u-mem-%1").arg(t), "Fixture", "");
        QCOMPARE(client.messageModel()->threadSize("u-mem-0"), 0);
        client.selectConversation("u-mem-0", "Fixture", "");
        QCOMPARE(client.messageModel()->rowCount(), 170);
        QJsonArray big;
        for (int m = 0; m < 500; ++m) {
            big.append(QJsonObject{{"msgId", QString::number(5000000 + m)}, {"cliMsgId", QString::number(800000 + m)},
                                   {"uidFrom", "u-mem-big"}, {"idTo", "u-me"}, {"msgType", "webchat"},
                                   {"content", QString("fixture long thread message %1").arg(m)},
                                   {"ts", QString::number(base + 1000000 + m)}});
        }
        emit client.apiClient()->session()->messagesReceived(big, false, true);
#ifdef __GLIBC__
        const size_t heapBefore = mallinfo2().uordblks;
#endif
        client.selectConversation("u-mem-big", "Fixture", "");
        QCOMPARE(client.messageModel()->rowCount(), 500);
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString(),
                 QString::number(5000000));
        const QStringList found = client.searchConversationMessages("fixture long thread message 12");
        QVERIFY(found.contains(QString::number(5000000 + 12)));
        QCOMPARE(found.first(), QString::number(5000000 + 12));
        QVERIFY(client.revealMessage(QString::number(5000000 + 12)));
        QCOMPARE(client.messageModel()->rowCount(), 500);
        QVERIFY(!client.revealMessage("does-not-exist"));
        client.messageSearch()->setQuery("fixture long thread message 12");
        client.messageSearch()->runNow();
        QVERIFY(client.messageSearch()->count() >= 1);
        const QModelIndex first = client.messageSearch()->index(0);
        QCOMPARE(client.messageSearch()->data(first, Sen::Core::Models::MessageSearchModel::ConvIdRole).toString(),
                 QString("u-mem-big"));
        client.messageSearch()->setQuery("x");
        QCOMPARE(client.messageSearch()->count(), 0);
        QSignalSpy revealSpy(&client, &ZaloClient::revealRequested);
        client.openMessageFromSearch("u-mem-big", QString::number(5000000 + 12));
        QCOMPARE(revealSpy.count(), 1);
        client.selectConversation("u-mem-1", "Fixture", "");
        for (int t = 2; t < 16; ++t) client.selectConversation(QString("u-mem-%1").arg(t), "Fixture", "");
        client.selectConversation("u-mem-big", "Fixture", "");
        // Evicted while inactive, so reselect reloads the newest cache page
        // (kCachePageRows); loadOlder then pages in strict (ts,rowid) pages.
        QCOMPARE(client.messageModel()->rowCount(), 200);
        client.loadOlderMessages();
        QCOMPARE(client.messageModel()->rowCount(), 401);
        client.loadOlderMessages();
        QCOMPARE(client.messageModel()->rowCount(), 500);
        client.loadOlderMessages();
#ifdef __GLIBC__
        qInfo("heap for 500 resident cached messages: %zu kB (%zu B each)", (mallinfo2().uordblks - heapBefore) / 1024,
              (mallinfo2().uordblks - heapBefore) / 500);
#endif
        QCOMPARE(client.messageModel()->rowCount(), 500);
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString(),
                 QString::number(5000000));
        client.setReplyTarget(QString::number(5000000));
        QCOMPARE(client.replyTarget().value("id").toString(), QString::number(5000000));
        client.clearReplyTarget();
        ZaloOfflineStore cleanup;
        cleanup.clearCache();
    }

void TestSystem::testPhoneSyncTransferErrorOrder() {
        using MHS = Sen::Core::Sync::MobileHistorySync;
        using K = MHS::TransferErrorKind;
        QVERIFY(MHS::classifyTransferError(QJsonObject{{"status", 2}, {"error_code", -1}}) == K::PhoneIdle);
        QVERIFY(MHS::classifyTransferError(QJsonObject{{"status", 1}, {"error_code", -1}}) == K::PhoneActive);
        QVERIFY(MHS::classifyTransferError(QJsonObject{{"status", 1}}) == K::PhoneActive);
        QVERIFY(MHS::classifyTransferError(QJsonObject{{"error_code", -1}}) == K::Failed);
        QVERIFY(MHS::classifyTransferError(QJsonObject{{"status", 0}, {"error_code", 7}}) == K::Failed);
        QVERIFY(MHS::classifyTransferError(QJsonObject{{"status", 0}, {"error_code", 0}}) == K::Ignore);
    }

void TestSystem::testMobileSyncDownloadRetryPolicy() {
        using Sen::Core::Sync::MobileHistorySync;
        const QDateTime now = QDateTime::fromString(QStringLiteral("2026-01-01T00:00:00Z"), Qt::ISODate);
        const int none = int(QNetworkReply::NoError);

        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(404, none, 1, {}, now), 1000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(400, none, 2, {}, now), 2000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(502, none, 3, {}, now), 4000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(500, none, 4, {}, now), 8000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(500, none, 5, {}, now), -1);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(403, none, 1, {}, now), -1);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(401, none, 1, {}, now), -1);

        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(0, int(QNetworkReply::RemoteHostClosedError), 1, {}, now), 1000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(0, int(QNetworkReply::TimeoutError), 1, {}, now), 1000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(0, int(QNetworkReply::HostNotFoundError), 1, {}, now), 1000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(0, int(QNetworkReply::OperationCanceledError), 1, {}, now), -1);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(0, int(QNetworkReply::SslHandshakeFailedError), 1, {}, now), -1);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(0, int(QNetworkReply::InsecureRedirectError), 1, {}, now), -1);

        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(429, none, 1, "5", now), 5000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(503, none, 1, " 12 ", now), 12000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(429, none, 3, "0", now), 4000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(429, none, 1, "86400", now), 30000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(429, none, 1, "Thu, 01 Jan 2026 00:00:07 GMT", now), 7000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(429, none, 1, "Wed, 31 Dec 2025 23:00:00 GMT", now), 1000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(429, none, 1, "garbage", now), 1000);
        QCOMPARE(MobileHistorySync::downloadRetryDelayMs(500, none, 1, "20", now), 1000);
    }

void TestSystem::testMobileSyncBackupIntegrity() {
        using Sen::Core::Sync::MobileHistorySync;
        QVERIFY(MobileHistorySync::backupIntegrityOk(100, 100, QStringLiteral("abc123"), QStringLiteral("ABC123")));
        QVERIFY(!MobileHistorySync::backupIntegrityOk(99, 100, QStringLiteral("abc123"), QStringLiteral("abc123")));
        QVERIFY(!MobileHistorySync::backupIntegrityOk(100, 100, QStringLiteral("abc123"), QStringLiteral("def456")));
        QVERIFY(MobileHistorySync::backupIntegrityOk(100, 0, QString(), QString()));
    }

void TestSystem::testMobileSyncBackupDownloadCap() {
        using Sen::Core::Sync::MobileHistorySync;
        QVERIFY(!MobileHistorySync::backupDownloadTooLarge(1024, 0, 1024));
        QVERIFY(MobileHistorySync::backupDownloadTooLarge(1025, 0, 1024));
        QVERIFY(MobileHistorySync::backupDownloadTooLarge(0, 2048, 1024));
    }

void TestSystem::testCollectBackupIds() {
        using Sen::Core::Sync::MobileHistorySync;
        MobileHistorySync::BackupConversation userConv;
        userConv.plainId = "2002";
        MobileHistorySync::BackupRow row;
        row.senderId = "3003";
        row.hasParsedBin = true;
        row.parsedBin.quote.ownerId = 4004;
        row.parsedBin.mentions.push_back(Sen::Core::Crypto::MentionData{5005, 0, 0, 0});
        row.parsedBin.mentions.push_back(Sen::Core::Crypto::MentionData{0, 0, 0, 0});
        MobileHistorySync::BackupRow selfRow;
        selfRow.senderId = "1111";
        MobileHistorySync::BackupRow zeroRow;
        zeroRow.senderId = "0";
        userConv.rows << row << selfRow << zeroRow;

        MobileHistorySync::BackupConversation groupConv;
        groupConv.plainId = "7007";
        groupConv.isGroup = true;

        QSet<QString> users;
        QSet<QString> groups;
        MobileHistorySync::collectBackupIds({userConv, groupConv}, QStringLiteral("1111"), &users, &groups);
        QCOMPARE(groups, QSet<QString>({"7007"}));
        QVERIFY(users.contains(QStringLiteral("2002")));
        QVERIFY(users.contains(QStringLiteral("3003")));
        QVERIFY(users.contains(QStringLiteral("4004")));
        QVERIFY(users.contains(QStringLiteral("5005")));
        QVERIFY(!users.contains(QStringLiteral("1111")));
        QVERIFY(!users.contains(QStringLiteral("0")));
        QCOMPARE(users.size(), 4);
    }

void TestSystem::testSmartMobileSyncOfferLogic() {
        Sen::Core::Network::ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-smart-sync"));
        if (client.offlineStore()) client.offlineStore()->bindOwner(QStringLiteral("u-smart-sync"));
        client.setLoggedInForTesting(true);
        QSettings settings;
        settings.remove(QStringLiteral("mobileSync/done/u-smart-sync"));
        settings.remove(QStringLiteral("mobileSync/neverAsk/u-smart-sync"));

        QCOMPARE(client.shouldOfferMobileSync(), false);

        Sen::Core::Models::ConversationItem emptyGroup;
        emptyGroup.id = QStringLiteral("g-empty");
        emptyGroup.name = QStringLiteral("Fixture Empty Group");
        emptyGroup.isGroup = true;
        client.conversationModel()->upsertConversation(emptyGroup);
        QCOMPARE(client.shouldOfferMobileSync(), true);

        emptyGroup.lastMessage = QStringLiteral("Hello");
        emptyGroup.lastTs = 1700000000000LL;
        client.conversationModel()->upsertConversation(emptyGroup);
        QCOMPARE(client.shouldOfferMobileSync(), true);

        QVERIFY(client.offlineStore() != nullptr);
        for (int i = 0; i < 2; ++i) {
            Sen::Core::Models::MessageItem msg;
            msg.id = QStringLiteral("smart-%1").arg(i);
            msg.text = QStringLiteral("Hello");
            msg.ts = 1700000000000LL + i;
            msg.senderId = QStringLiteral("u-peer");
            QVERIFY(client.offlineStore()->saveMessage(QStringLiteral("g-empty"), msg, {}, true));
        }
        QCOMPARE(client.shouldOfferMobileSync(), false);
    }

void TestSystem::partialMobileSyncStaysRetryable() {
        using Sen::Core::Network::ZaloClient;
        using Sen::Core::Network::ZaloSession;
        using Sen::Core::Network::SessionCookieJar;
        using MSC = Sen::Core::Sync::MobileHistorySync;

        // Sync-object side: a partial finish must not stamp the done meta.
        {
            QNetworkAccessManager nam;
            SessionCookieJar jar;
            ZaloSession session(&nam, &jar);
            QMap<QString, QString> meta;
            MSC sync(&session);
            sync.setStoreHooks({}, [&meta](const QString& key) { return meta.value(key); },
                               [&meta](const QString& key, const QString& value) { meta.insert(key, value); });
            sync.finishImportForTesting(true);
            QCOMPARE(sync.state(), int(MSC::PartialDone));
            QVERIFY2(meta.value(QStringLiteral("phone_history_synced")).isEmpty(),
                     "partial sync must leave the done flag unset");
            MSC fullSync(&session);
            fullSync.setStoreHooks({}, [&meta](const QString& key) { return meta.value(key); },
                                   [&meta](const QString& key, const QString& value) { meta.insert(key, value); });
            fullSync.finishImportForTesting(false);
            QCOMPARE(fullSync.state(), int(MSC::Done));
            QCOMPARE(meta.value(QStringLiteral("phone_history_synced")), QStringLiteral("1"));
        }

        // Client side: a partial finish keeps the gap, stamps no last-sync
        // times, and stays offerable for a retry.
        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-partial-sync"));
        if (client.offlineStore()) client.offlineStore()->bindOwner(QStringLiteral("u-partial-sync"));
        client.setLoggedInForTesting(true);
        QSettings settings;
        settings.remove(QStringLiteral("mobileSync/done/u-partial-sync"));
        settings.remove(QStringLiteral("mobileSync/partial/u-partial-sync"));
        settings.remove(QStringLiteral("mobileSync/neverAsk/u-partial-sync"));
        settings.remove(QStringLiteral("mobileSync/lastIncremental/u-partial-sync"));
        settings.remove(QStringLiteral("mobileSync/lastAuto/u-partial-sync"));

        Sen::Core::Models::ConversationItem emptyGroup;
        emptyGroup.id = QStringLiteral("g-partial");
        emptyGroup.name = QStringLiteral("Fixture Partial Group");
        emptyGroup.isGroup = true;
        client.conversationModel()->upsertConversation(emptyGroup);
        client.recordGapUnresolvedForTesting(QStringLiteral("conv-gap"));
        QVERIFY(client.isGapUnresolvedForTesting(QStringLiteral("conv-gap")));

        client.setMobileSyncStateForTesting(MSC::PartialDone, QStringLiteral("partial"), 100);

        QCOMPARE(client.mobileSyncState(), int(MSC::PartialDone));
        QVERIFY2(client.isGapUnresolvedForTesting(QStringLiteral("conv-gap")),
                 "partial sync must keep the unresolved gap");
        QVERIFY2(!settings.value(QStringLiteral("mobileSync/done/u-partial-sync")).toBool(),
                 "partial sync must leave the done flag unset");
        QCOMPARE(settings.value(QStringLiteral("mobileSync/lastIncremental/u-partial-sync"), 0).toLongLong(), qint64(0));
        QCOMPARE(settings.value(QStringLiteral("mobileSync/lastAuto/u-partial-sync"), 0).toLongLong(), qint64(0));
        QVERIFY2(client.shouldOfferMobileSync(), "partial sync must stay retryable/offered");
        QVERIFY2(settings.value(QStringLiteral("mobileSync/partial/u-partial-sync")).toBool(),
                 "partial sync must persist the per-account partial marker");

        // Restart: a fresh client is Idle again and the partial import left
        // messages behind, so only the persisted marker can re-offer the sync.
        ZaloClient restarted;
        restarted.setMyUidForTesting(QStringLiteral("u-partial-sync"));
        if (restarted.offlineStore()) {
            restarted.offlineStore()->bindOwner(QStringLiteral("u-partial-sync"));
            Sen::Core::Models::MessageItem m;
            m.id = "p1";
            m.text = "hi";
            m.ts = 1700000000000LL;
            m.senderId = "u-peer";
            QVERIFY(restarted.offlineStore()->saveMessage("conv-gap", m, {}, false));
        }
        restarted.setLoggedInForTesting(true);
        Sen::Core::Models::ConversationItem conv;
        conv.id = QStringLiteral("conv-gap");
        conv.name = QStringLiteral("Fixture Partial Group");
        conv.isGroup = true;
        conv.lastMessage = QStringLiteral("Hello");
        conv.lastTs = 1700000000000LL;
        restarted.conversationModel()->upsertConversation(conv);

        QCOMPARE(restarted.mobileSyncState(), 0);
        QVERIFY2(restarted.shouldOfferMobileSync(),
                 "partial marker must re-offer the sync after a restart despite imported messages");
        restarted.maybeOfferMobileSync();
        QVERIFY2(restarted.showSyncPrompt(), "partial marker must show the sync prompt after a restart");
        restarted.dismissSyncPrompt(false);
        restarted.maybeOfferMobileSync();
        QVERIFY2(!restarted.showSyncPrompt(), "dismiss must suppress the partial-sync prompt for this session");

        ZaloClient fresh;
        fresh.setMyUidForTesting(QStringLiteral("u-partial-sync"));
        if (fresh.offlineStore()) fresh.offlineStore()->bindOwner(QStringLiteral("u-partial-sync"));
        fresh.setLoggedInForTesting(true);
        settings.setValue(QStringLiteral("mobileSync/neverAsk/u-partial-sync"), true);
        QVERIFY2(!fresh.shouldOfferMobileSync(), "neverAsk must still suppress the partial-sync prompt");
        settings.remove(QStringLiteral("mobileSync/neverAsk/u-partial-sync"));
        QVERIFY2(fresh.shouldOfferMobileSync(), "partial sync must stay offered once neverAsk is cleared");

        restarted.setMobileSyncStateForTesting(MSC::Done, QStringLiteral("done"), 100);
        QVERIFY2(!settings.value(QStringLiteral("mobileSync/partial/u-partial-sync")).toBool(),
                 "Done must clear the partial marker");
        settings.remove(QStringLiteral("mobileSync/partial/u-partial-sync"));
    }

void TestSystem::offlineSaveStatsCountInsertUpdateDedupe() {
        ZaloOfflineStore store;
        store.bindOwner("u-stats-fixture");
        store.clearCache();
        store.bindOwner("u-stats-fixture");
        const auto base = store.saveStats();
        Sen::Core::Models::MessageItem a;
        a.id = "stats-a"; a.senderName = "Fixture"; a.text = "one"; a.messageType = "text"; a.senderId = "u-peer"; a.cliMsgId = "cli-7";
        QVERIFY(store.saveMessage("stats-conv", a, {}, false));
        QVERIFY(store.saveMessage("stats-conv", a, {}, false));
        Sen::Core::Models::MessageItem b = a;
        b.id = "stats-b";
        QVERIFY(store.saveMessage("stats-conv", b, {}, false));
        const auto after = store.saveStats();
        QCOMPARE(after.inserted - base.inserted, 2);
        QCOMPARE(after.updated - base.updated, 1);
        QCOMPARE(after.deduped - base.deduped, 1);
        QCOMPARE(after.failed - base.failed, 0);
        store.clearCache();
    }

void TestSystem::syncUndoAndPollRowsAreImported() {
        using Sen::Core::Sync::MobileHistorySync;
        MobileHistorySync::BackupConversation conv;
        conv.plainId = "1001";
        MobileHistorySync::BackupRow undo;
        undo.globalMsgId = "9100";
        undo.cliMsgId = "c9100";
        undo.msgType = 36;
        undo.text = R"({"globalMsgId":"5001","cliMsgId":"c5001","deleteMsg":1})";
        undo.senderId = "1001";
        undo.ts = 1700000000000LL;
        MobileHistorySync::BackupRow poll;
        poll.globalMsgId = "9200";
        poll.cliMsgId = "c9200";
        poll.msgType = 26;
        poll.text = R"({"poll_id":77,"action":"create","params":{"question":"q"}})";
        poll.senderId = "1001";
        poll.ts = 1700000001000LL;
        MobileHistorySync::BackupRow brokenUndo = undo;
        brokenUndo.globalMsgId = "9300";
        brokenUndo.text = "{}";
        conv.rows << undo << poll << brokenUndo;
        int skipped = 0;
        QHash<QString, int> reasons;
        const QJsonArray out = MobileHistorySync::toMessages(conv, {{"1001", "9001"}}, "1111", "u-me-fixture", &skipped, 0, -1, &reasons);
        QCOMPARE(out.size(), 5);
        QCOMPARE(out.at(0).toObject().value("msgType").toString(), QStringLiteral("webchat"));
        QCOMPARE(out.at(0).toObject().value("msgId").toString(), QStringLiteral("5001"));
        QCOMPARE(out.at(1).toObject().value("msgType").toString(), QStringLiteral("chat.undo"));
        QCOMPARE(out.at(1).toObject().value("content").toObject().value("globalMsgId").toString(), QStringLiteral("5001"));
        QCOMPARE(out.at(2).toObject().value("msgType").toString(), QStringLiteral("group.poll"));
        QCOMPARE(out.at(2).toObject().value("content").toObject().value("poll_id").toInt(), 77);
        QCOMPARE(skipped, 0);
    }

void TestSystem::syncRowWithoutIdIsCountedAsSkipped() {
        using Sen::Core::Sync::MobileHistorySync;
        MobileHistorySync::BackupConversation conv;
        conv.plainId = "1001";
        MobileHistorySync::BackupRow row;
        row.globalMsgId = "0";
        row.cliMsgId = "";
        row.msgType = 0;
        row.text = "xin chào";
        row.senderId = "1001";
        row.ts = 1700000000000LL;
        conv.rows.append(row);
        int skipped = 0;
        QHash<QString, int> reasons;
        const QJsonArray out = MobileHistorySync::toMessages(conv, {{"1001", "9001"}}, "1111", "u-me-fixture", &skipped, 0, -1, &reasons);
        QVERIFY(out.isEmpty());
        QCOMPARE(skipped, 1);
        QCOMPARE(reasons.value(QStringLiteral("no_id")), 1);
    }

void TestSystem::syncMsgType20IsTextNotSkipped() {
        using Sen::Core::Sync::MobileHistorySync;
        MobileHistorySync::BackupConversation conv;
        conv.plainId = "1001";
        conv.isGroup = false;
        MobileHistorySync::BackupRow row;
        row.globalMsgId = "5001";
        row.cliMsgId = "c5001";
        row.msgType = 20;
        row.text = "xin chào";
        row.senderId = "1001";
        row.ts = 1700000000000LL;
        conv.rows.append(row);
        const QHash<QString, QString> ids{{"1001", "9001"}};
        int skipped = 0;
        QHash<QString, int> reasons;
        const QJsonArray out = MobileHistorySync::toMessages(conv, ids, "1111", "u-me-fixture", &skipped, 0, -1, &reasons);
        QCOMPARE(out.size(), 1);
        QCOMPARE(skipped, 0);
        QVERIFY(reasons.isEmpty());
    }

void TestSystem::clearOfflineMessagesCancelsSync() {
        using ZC = Sen::Core::Network::ZaloClient;
        using MSC = Sen::Core::Sync::MobileHistorySync;
        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-clear-sync"));
        if (client.offlineStore()) {
            client.offlineStore()->bindOwner(QStringLiteral("u-clear-sync"));
            Sen::Core::Models::MessageItem m;
            m.id = "c1";
            m.text = "hi";
            m.ts = 1700000000000LL;
            m.senderId = "u-peer";
            QVERIFY(client.offlineStore()->saveMessage("conv-clear", m, {}, false));
        }
        client.setLoggedInForTesting(true);
        client.setMobileSyncStateForTesting(MSC::Importing, QStringLiteral("syncing"), 40);
        QCOMPARE(client.mobileSyncState(), int(MSC::Importing));

        client.clearOfflineMessages();

        QCOMPARE(client.mobileSyncState(), 0);
        if (client.offlineStore()) QVERIFY(!client.offlineStore()->hasAnyMessages());
    }

void TestSystem::testAutoStartupMobileSyncPolicy() {
        using ZC = Sen::Core::Network::ZaloClient;
        ZC client;
        QCOMPARE(client.autoSyncOnStartup(), false);
        const bool oldSetting = client.autoSyncOnStartup();
        client.setAutoSyncOnStartup(false);
        QCOMPARE(client.autoSyncOnStartup(), false);
        client.setAutoSyncOnStartup(oldSetting);
        QCOMPARE(client.autoSyncOnStartup(), oldSetting);

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const qint64 sixHours = 6LL * 60 * 60 * 1000;
        const qint64 fifteenMinutes = 15LL * 60 * 1000;
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, false, now, 0, 0, now), false);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, false, now - sixHours, 0, 0, now), true);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, false, 0, 0, 0, now), true);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, true, now, 0, 0, now), true);
        // A gap bypasses the 6h window...
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, true, now, now, 0, now), true);
        // ...but not the cooldown after a failed or cancelled attempt.
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, true, now, now, now + fifteenMinutes, now), false);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, true, now, now, now - 1, now), true);
        // Done clears the gap set and stamps the 6h window, so no auto-start follows.
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, false, now, now, 0, now), false);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, true, false, 0, now, 0, now), false);
        QCOMPARE(ZC::shouldAutoStartMobileSync(false, true, false, false, true, true, now, 0, 0, now), false);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, false, false, false, true, true, now, 0, 0, now), false);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, true, false, true, true, now, 0, 0, now), false);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, true, true, true, now, 0, 0, now), false);
        QCOMPARE(ZC::shouldAutoStartMobileSync(true, true, false, false, false, true, now, 0, 0, now), false);

        QSignalSpy noticeSpy(&client, &ZC::notice);
        client.maybeAutoStartMobileSync();
        QCOMPARE(noticeSpy.count(), 0);
        client.setLoggedInForTesting(true);
        client.maybeAutoStartMobileSync();
        QCOMPARE(noticeSpy.count(), 0);
    }

void TestSystem::testCrossDeviceSyncControls() {
        ZaloClient client;
        client.setMyUidForTesting("u-me");
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        auto* convs = client.conversationModel();
        const QString ts = QString::number(QDateTime::currentMSecsSinceEpoch());
        emit session->messagesReceived(QJsonArray{QJsonObject{{"msgId", "8001"}, {"uidFrom", "u-sync"}, {"idTo", "u-me"},
            {"msgType", "webchat"}, {"content", "a"}, {"ts", ts}}}, false, true);
        emit session->messagesReceived(QJsonArray{QJsonObject{{"msgId", "8002"}, {"uidFrom", "u-sync"}, {"idTo", "g-sync"},
            {"msgType", "webchat"}, {"content", "b"}, {"ts", ts}}}, true, true);
        QVERIFY(convs->contains("u-sync") && convs->contains("g-sync"));

        client.applyAliasesForTesting({{"u-sync", QString::fromUtf8("Anh Tư")}});
        QCOMPARE(convs->conversation("u-sync").name, QString::fromUtf8("Anh Tư"));

        emit session->controlReceived("group", "update", QJsonObject{{"groupId", "g-sync"}, {"groupName", "Fixture Team"},
                                                                     {"sourceId", "u-sync"}});
        QCOMPARE(convs->conversation("g-sync").name, QString("Fixture Team"));
        client.selectConversation("g-sync", "Fixture Team", "");
        bool notice = false;
        for (int r = 0; r < client.messageModel()->rowCount(); ++r) {
            const QModelIndex i = client.messageModel()->index(r);
            notice |= client.messageModel()->data(i, MessageModel::MessageTypeRole).toString() == "system";
        }
        QVERIFY(notice);

        emit session->controlReceived("mute", "set", QJsonObject{{"toId", "u-sync"}, {"duration", -1}, {"muteType", 1}});
        QVERIFY(convs->conversation("u-sync").isMuted);
        emit session->controlReceived("mute", "unset", QJsonObject{{"toId", "u-sync"}});
        QVERIFY(!convs->conversation("u-sync").isMuted);
        emit session->controlReceived("pinned_convers", "update", QJsonObject{{"action", 1}, {"pinIds", QJsonArray{"u" + QString("u-sync")}}});
        QVERIFY(convs->conversation("u-sync").isPinned);
        emit session->controlReceived("mark_unread", "add", QJsonObject{{"convsUser", QJsonArray{QJsonObject{{"id", "u-sync"}}}}});
        QVERIFY(client.isMarkedUnread("u-sync"));
        QCOMPARE(convs->conversation("u-sync").unreadCount, 1);
        emit session->controlReceived("mark_unread", "remove", QJsonObject{{"convsUser", QJsonArray{"u-sync"}}});
        QVERIFY(!client.isMarkedUnread("u-sync"));
        QCOMPARE(convs->conversation("u-sync").unreadCount, 0);

        emit session->messagesReceived(QJsonArray{QJsonObject{{"msgId", "8003"}, {"uidFrom", "u-me"}, {"idTo", "u-sync"},
            {"msgType", "chat.delete"}, {"ts", ts},
            {"content", QJsonArray{QJsonObject{{"uidFrom", "u-me"}, {"uidTo", "u-sync"}, {"globalDelMsgId", "8001"}, {"type", 2}}}}}},
            false, false);
        QVERIFY(!convs->contains("u-sync"));

    }

void TestSystem::testGroupImageThenTextViewedOnPhoneHistorySync() {
        ZaloClient parseClient;
        QCOMPARE(parseClient.apiClient()->session()->serviceUrls(QStringLiteral("group_cloud_message")),
                 QStringList{QStringLiteral("https://tt-group-cm.api.zaloapp.com")});
        const MessageItem stringPhoto = parseClient.toMessageItemForTesting(
            QJsonObject{{"msgId", "1998"},
                        {"uidFrom", "u-peer"},
                        {"idTo", "g-photo"},
                        {"msgType", "chat.photo"},
                        {"ts", "1730000000500"},
                        {"content", QStringLiteral("{\"normalUrl\":\"https://cdn.example/norm.jpg\","
                                                   "\"thumbUrl\":\"https://cdn.example/th.jpg\","
                                                   "\"description\":\"Ảnh nhóm\"}")}},
            true);
        QCOMPARE(stringPhoto.messageType, QStringLiteral("image"));
        QCOMPARE(stringPhoto.mediaUrl, QStringLiteral("https://cdn.example/th.jpg"));
        QCOMPARE(stringPhoto.href, QStringLiteral("https://cdn.example/norm.jpg"));
        QCOMPARE(stringPhoto.text, QString::fromUtf8("Ảnh nhóm"));

        const MessageItem hdPlaceholder = parseClient.toMessageItemForTesting(
            QJsonObject{{"msgId", "1999"},
                        {"uidFrom", "u-peer"},
                        {"idTo", "g-photo"},
                        {"msgType", "chat.photo"},
                        {"ts", "1730000000700"},
                        {"content", QJsonObject{{"title", "[Photo]"},
                                                {"description", "https://cdn.example/desc-url"},
                                                {"hdUrl", "https://cdn.example/hd.jpg"}}}},
            true);
        QCOMPARE(hdPlaceholder.messageType, QStringLiteral("image"));
        QCOMPARE(hdPlaceholder.mediaUrl, QStringLiteral("https://cdn.example/hd.jpg"));
        QCOMPARE(hdPlaceholder.href, QStringLiteral("https://cdn.example/hd.jpg"));
        QVERIFY(hdPlaceholder.text.isEmpty());

        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-photo-rep");
            owner.clearCache();
            owner.bindOwner("u-photo-rep");
            MessageItem stale;
            stale.id = "2000";
            stale.senderId = "u-peer";
            stale.text = QString();
            stale.messageType = "image";
            stale.ts = 1730000000800LL;
            const QJsonObject raw{
                {"msgId", "2000"},
                {"uidFrom", "u-peer"},
                {"idTo", "g-photo"},
                {"msgType", "chat.photo"},
                {"ts", "1730000000800"},
                {"content", QStringLiteral("{\"href\":\"https://cdn.example/full2000.jpg\","
                                           "\"thumb\":\"https://cdn.example/th2000.jpg\"}")}};
            QVERIFY(owner.saveMessage("g-photo", stale, raw, true));
            owner.setMetaValue("parse_version", "5");
        }
        {
            ZaloClient repClient;
            repClient.openOfflineCacheForTesting("u-photo-rep");
            auto* store = repClient.offlineStore();
            QCOMPARE(store->metaValue("parse_version"), QString::number(ZaloClient::kCacheParseVersion));
            const auto rows = store->loadMessages("g-photo");
            QCOMPARE(rows.size(), 1);
            QCOMPARE(rows.first().messageType, QStringLiteral("image"));
            QCOMPARE(rows.first().mediaUrl, QStringLiteral("https://cdn.example/th2000.jpg"));
            QCOMPARE(rows.first().href, QStringLiteral("https://cdn.example/full2000.jpg"));
            store->clearCache();
        }

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QStringList cmPaths;
        QStringList oldCursors;
        int oldCalls = 0;
        const QString keyB64 = QString::fromLatin1(QByteArray(32, 'C').toBase64());

        connect(&server, &QTcpServer::newConnection, this, [&]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                    const QByteArray raw = sock->readAll();
                    const int sp1 = raw.indexOf(' ');
                    const int sp2 = raw.indexOf(' ', sp1 + 1);
                    const QUrl url(QString::fromUtf8(raw.mid(sp1 + 1, sp2 - sp1 - 1)));
                    const QString path = url.path();
                    if (path.startsWith(QLatin1String("/api/cm/"))) cmPaths.append(path);

                    QJsonObject dataObj;
                    if (path == QLatin1String("/api/cm/getrecentv2")) {
                        dataObj = QJsonObject{
                            {"data", QJsonObject{{"groupMsgs", QJsonArray{}},
                                                 {"hasMore", 1},
                                                 {"isOld", 1},
                                                 {"lastMsgId", "2002"}}}};
                    } else if (path == QLatin1String("/api/cm/getoldv2")) {
                        ++oldCalls;
                        const QUrlQuery q(url.query(QUrl::FullyDecoded));
                        const QString enc = QUrl::fromPercentEncoding(
                            q.queryItemValue(QStringLiteral("params"), QUrl::FullyEncoded).toUtf8());
                        bool decOk = false;
                        const QByteArray dec = Sen::Core::Network::ZaloCrypto::decodeAES(keyB64, enc, &decOk);
                        if (decOk) {
                            oldCursors.append(
                                QJsonDocument::fromJson(dec).object().value("globalMsgId").toVariant().toString());
                        }
                        const QJsonObject img2001{
                            {"msgId", "2001"},
                            {"uidFrom", "u-peer"},
                            {"idTo", "g-img-sync"},
                            {"msgType", "chat.photo"},
                            {"ts", "1730000001000"},
                            {"content", QStringLiteral("{\"href\":\"https://cdn.example/full2001.jpg\","
                                                       "\"thumb\":\"https://cdn.example/th2001.jpg\"}")}};
                        const QJsonObject txt2002{
                            {"msgId", "2002"},
                            {"uidFrom", "u-peer"},
                            {"idTo", "g-img-sync"},
                            {"msgType", "webchat"},
                            {"ts", "1730000002000"},
                            {"content", "Đã xem ảnh"}};
                        const QJsonObject older2000{
                            {"msgId", "2000"},
                            {"uidFrom", "u-peer"},
                            {"idTo", "g-img-sync"},
                            {"msgType", "webchat"},
                            {"ts", "1730000000500"},
                            {"content", "Tin cũ hơn"}};
                        if (oldCalls == 1) {
                            dataObj = QJsonObject{{"groupMsgs", QJsonArray{img2001, txt2002}},
                                                  {"hasMore", 1},
                                                  {"isOld", 1},
                                                  {"lastMsgId", "2001"}};
                        } else {
                            dataObj = QJsonObject{{"groupMsgs", QJsonArray{older2000}},
                                                  {"hasMore", 0},
                                                  {"isOld", 1},
                                                  {"lastMsgId", "2000"}};
                        }
                    }

                    const QByteArray body = QJsonDocument(QJsonObject{{"error_code", 0}, {"data", dataObj}})
                                                .toJson(QJsonDocument::Compact);
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });

        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.setGroupForTesting(QStringLiteral("g-img-sync"), QString::fromUtf8("Nhóm Ảnh"), {});
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        client.apiClient()->session()->setLoginInfoForTesting(QJsonObject{
            {"uid", "u-me"},
            {"zpw_enk", keyB64},
            {"zpw_service_map_v3", QJsonObject{{"group_cloud_message", QJsonArray{baseUrl}},
                                               {"conversation", QJsonArray{baseUrl}},
                                               {"group", QJsonArray{baseUrl}},
                                               {"profile", QJsonArray{baseUrl}}}}
        });

        client.setLoggedInForTesting(false);
        client.selectConversation(QStringLiteral("g-img-sync"), QString::fromUtf8("Nhóm Ảnh"), {});
        QCoreApplication::processEvents();
        QVERIFY(cmPaths.isEmpty());

        client.setLoggedInForTesting(true);
        client.selectConversation(QStringLiteral("g-img-sync"), QString::fromUtf8("Nhóm Ảnh"), {});
        QTRY_VERIFY_WITH_TIMEOUT(client.messageModel()->rowCount() == 2 && !client.isLoadingHistory(), 3000);

        QCOMPARE(cmPaths, (QStringList{QStringLiteral("/api/cm/getrecentv2"), QStringLiteral("/api/cm/getoldv2")}));
        QCOMPARE(oldCursors, QStringList{QStringLiteral("2002")});
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString(),
                 QStringLiteral("2001"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::MessageTypeRole).toString(),
                 QStringLiteral("image"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::MediaUrlRole).toString(),
                 QStringLiteral("https://cdn.example/th2001.jpg"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::HrefRole).toString(),
                 QStringLiteral("https://cdn.example/full2001.jpg"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(1), MessageModel::IdRole).toString(),
                 QStringLiteral("2002"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(1), MessageModel::TextRole).toString(),
                 QString::fromUtf8("Đã xem ảnh"));

        client.loadOlderMessages();
        QTRY_VERIFY_WITH_TIMEOUT(client.messageModel()->rowCount() == 3 && !client.isLoadingHistory(), 3000);
        QCOMPARE(oldCalls, 2);
        QCOMPARE(oldCursors.at(1), QStringLiteral("2001"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString(),
                 QStringLiteral("2000"));
        QVERIFY(client.historyExhausted());
    }

void TestSystem::testStartupSnapshotDoesNotHideMissedGap() {
        const QString owner = QStringLiteral("u-gap-owner");
        const QString conv = QStringLiteral("g-gap");
        const qint64 base = 1730000000000LL;
        const auto tsOf = [base](int n) { return QString::number(base + n); };

        // Before Sen closed, only message 0 was cached.
        {
            ZaloOfflineStore store;
            store.bindOwner(owner);
            store.clearCache();
            store.bindOwner(owner);
            Sen::Core::Models::ConversationItem c;
            c.id = conv;
            c.name = QStringLiteral("Gap Group");
            c.isGroup = true;
            c.lastTs = base;
            QVERIFY(store.saveConversation(c));
            Sen::Core::Models::MessageItem old;
            old.id = QStringLiteral("0");
            old.cliMsgId = QStringLiteral("0");
            old.senderId = QStringLiteral("u-peer");
            old.senderName = QStringLiteral("Peer");
            old.text = QStringLiteral("old cached");
            old.messageType = QStringLiteral("text");
            old.ts = base;
            QJsonObject raw{{"msgId", "0"}, {"cliMsgId", "0"}, {"uidFrom", "u-peer"}, {"idTo", conv},
                            {"msgType", "webchat"}, {"content", "old cached"}, {"ts", tsOf(0)}};
            QVERIFY(store.saveMessage(conv, old, raw, true));
        }

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QStringList cmPaths;
        QStringList oldCursors;
        int oldCalls = 0;
        const QString keyB64 = QString::fromLatin1(QByteArray(32, 'G').toBase64());
        const auto makeMsg = [&](int n) {
            return QJsonObject{{"msgId", QString::number(n)},
                               {"cliMsgId", QString::number(n)},
                               {"uidFrom", "u-peer"},
                               {"idTo", conv},
                               {"msgType", "webchat"},
                               {"content", QStringLiteral("message %1").arg(n)},
                               {"ts", tsOf(n)}};
        };

        connect(&server, &QTcpServer::newConnection, this, [&]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                    const QByteArray raw = sock->readAll();
                    const int sp1 = raw.indexOf(' ');
                    const int sp2 = raw.indexOf(' ', sp1 + 1);
                    const QUrl url(QString::fromUtf8(raw.mid(sp1 + 1, sp2 - sp1 - 1)));
                    const QString path = url.path();
                    if (path.startsWith(QLatin1String("/api/cm/"))) cmPaths.append(path);
                    QJsonObject dataObj;
                    if (path.contains(QLatin1String("get-last-msgs"))) {
                        // Startup preload snapshot: only the newest message.
                        dataObj = QJsonObject{{"groupMsgs", QJsonArray{makeMsg(100)}},
                                              {"msgs", QJsonArray()},
                                              {"hasMore", 0},
                                              {"lastActionId", "cursor-after-preload"}};
                    } else if (path == QLatin1String("/api/cm/getrecentv2")) {
                        QJsonArray page;
                        for (int n = 51; n <= 100; ++n) page.append(makeMsg(n));
                        dataObj = QJsonObject{{"groupMsgs", page}, {"hasMore", 1}, {"isOld", 1},
                                              {"lastMsgId", "51"}};
                    } else if (path == QLatin1String("/api/cm/getoldv2")) {
                        ++oldCalls;
                        const QUrlQuery q(url.query(QUrl::FullyDecoded));
                        const QString enc = QUrl::fromPercentEncoding(
                            q.queryItemValue(QStringLiteral("params"), QUrl::FullyEncoded).toUtf8());
                        bool decOk = false;
                        const QByteArray dec = Sen::Core::Network::ZaloCrypto::decodeAES(keyB64, enc, &decOk);
                        if (decOk) {
                            oldCursors.append(QJsonDocument::fromJson(dec).object()
                                                  .value("globalMsgId").toVariant().toString());
                        }
                        QJsonArray page;
                        for (int n = 1; n <= 50; ++n) page.append(makeMsg(n));
                        dataObj = QJsonObject{{"groupMsgs", page}, {"hasMore", 0}, {"isOld", 1},
                                              {"lastMsgId", "1"}};
                    }
                    const QByteArray body = QJsonDocument(QJsonObject{{"error_code", 0}, {"data", dataObj}})
                                                .toJson(QJsonDocument::Compact);
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });

        ZaloClient client;
        client.setMyUidForTesting(owner);
        QVERIFY(client.openOfflineCacheForTesting(owner));
        client.setGroupForTesting(conv, QStringLiteral("Gap Group"), {});
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        client.apiClient()->session()->setLoginInfoForTesting(QJsonObject{
            {"uid", owner},
            {"zpw_enk", keyB64},
            {"zpw_service_map_v3", QJsonObject{{"group_cloud_message", QJsonArray{baseUrl}},
                                               {"conversation", QJsonArray{baseUrl}},
                                               {"group", QJsonArray{baseUrl}},
                                               {"profile", QJsonArray{baseUrl}}}}
        });
        client.setLoggedInForTesting(true);

        // Startup preload gets only the newest snapshot (100) and stores it
        // before the thread is opened.  Messages 1..50 were missed while Sen
        // was closed and must still be gap-filled when the thread opens.
        client.captureGapFillBaselineForTesting();
        client.preloadRecentThreadsForTesting();
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            const auto cached = client.offlineStore()->loadMessages(conv, nullptr, 1);
            return !cached.isEmpty() && cached.first().id == QLatin1String("100");
        }()), 3000);

        client.selectConversation(conv, QStringLiteral("Gap Group"), {});
        QTRY_VERIFY_WITH_TIMEOUT(!client.isLoadingHistory(), 4000);
        QCOMPARE(cmPaths, (QStringList{QStringLiteral("/api/cm/getrecentv2"),
                                       QStringLiteral("/api/cm/getoldv2")}));
        QCOMPARE(oldCalls, 1);
        QCOMPARE(oldCursors.value(0), QStringLiteral("51"));
        QVERIFY2(!client.messageModel()->message(conv, QStringLiteral("1")).id.isEmpty(),
                 "missed message 1 never got merged");
    }

void TestSystem::testGapFillHonorsRecentStorageFlag() {
        const QString owner = QStringLiteral("u-gap-recent-owner");
        const QString conv = QStringLiteral("g-gap-recent");
        const qint64 base = 1730000001000LL;
        const auto tsOf = [base](int n) { return QString::number(base + n); };

        {
            ZaloOfflineStore store;
            store.bindOwner(owner);
            store.clearCache();
            store.bindOwner(owner);
            Sen::Core::Models::ConversationItem c;
            c.id = conv;
            c.name = QStringLiteral("Recent Gap");
            c.isGroup = true;
            c.lastTs = base;
            QVERIFY(store.saveConversation(c));
            Sen::Core::Models::MessageItem old;
            old.id = QStringLiteral("0");
            old.cliMsgId = QStringLiteral("0");
            old.senderId = QStringLiteral("u-peer");
            old.senderName = QStringLiteral("Peer");
            old.text = QStringLiteral("old cached");
            old.messageType = QStringLiteral("text");
            old.ts = base;
            QJsonObject raw{{"msgId", "0"}, {"cliMsgId", "0"}, {"uidFrom", "u-peer"}, {"idTo", conv},
                            {"msgType", "webchat"}, {"content", "old cached"}, {"ts", tsOf(0)}};
            QVERIFY(store.saveMessage(conv, old, raw, true));
        }

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        int recentCalls = 0;
        int oldCalls = 0;
        QStringList recentCursors;
        const QString keyB64 = QString::fromLatin1(QByteArray(32, 'R').toBase64());
        const auto makeMsg = [&](int n) {
            return QJsonObject{{"msgId", QString::number(n)},
                               {"cliMsgId", QString::number(n)},
                               {"uidFrom", "u-peer"},
                               {"idTo", conv},
                               {"msgType", "webchat"},
                               {"content", QStringLiteral("message %1").arg(n)},
                               {"ts", tsOf(n)}};
        };
        const auto cursorOf = [&](const QUrl& url) {
            const QUrlQuery q(url.query(QUrl::FullyDecoded));
            const QString enc = QUrl::fromPercentEncoding(
                q.queryItemValue(QStringLiteral("params"), QUrl::FullyEncoded).toUtf8());
            bool decOk = false;
            const QByteArray dec = Sen::Core::Network::ZaloCrypto::decodeAES(keyB64, enc, &decOk);
            return decOk ? QJsonDocument::fromJson(dec).object()
                               .value("globalMsgId").toVariant().toString()
                         : QString();
        };

        connect(&server, &QTcpServer::newConnection, this, [&]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                    const QByteArray raw = sock->readAll();
                    const int sp1 = raw.indexOf(' ');
                    const int sp2 = raw.indexOf(' ', sp1 + 1);
                    const QUrl url(QString::fromUtf8(raw.mid(sp1 + 1, sp2 - sp1 - 1)));
                    const QString path = url.path();
                    QJsonObject dataObj;
                    if (path == QLatin1String("/api/cm/getrecentv2")) {
                        ++recentCalls;
                        recentCursors.append(cursorOf(url));
                        QJsonArray page;
                        if (recentCalls == 1) {
                            for (int n = 51; n <= 100; ++n) page.append(makeMsg(n));
                            dataObj = QJsonObject{{"groupMsgs", page}, {"hasMore", 1}, {"isOld", 0},
                                                  {"lastMsgId", "51"}};
                        } else {
                            for (int n = 1; n <= 50; ++n) page.append(makeMsg(n));
                            dataObj = QJsonObject{{"groupMsgs", page}, {"hasMore", 0}, {"isOld", 0},
                                                  {"lastMsgId", "1"}};
                        }
                    } else if (path == QLatin1String("/api/cm/getoldv2")) {
                        ++oldCalls;
                    }
                    const QByteArray body = QJsonDocument(QJsonObject{{"error_code", 0}, {"data", dataObj}})
                                                .toJson(QJsonDocument::Compact);
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });

        ZaloClient client;
        client.setMyUidForTesting(owner);
        QVERIFY(client.openOfflineCacheForTesting(owner));
        client.setGroupForTesting(conv, QStringLiteral("Recent Gap"), {});
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        client.apiClient()->session()->setLoginInfoForTesting(QJsonObject{
            {"uid", owner},
            {"zpw_enk", keyB64},
            {"zpw_service_map_v3", QJsonObject{{"group_cloud_message", QJsonArray{baseUrl}},
                                               {"conversation", QJsonArray{baseUrl}},
                                               {"group", QJsonArray{baseUrl}},
                                               {"profile", QJsonArray{baseUrl}}}}
        });
        client.setLoggedInForTesting(true);
        client.captureGapFillBaselineForTesting();

        client.selectConversation(conv, QStringLiteral("Recent Gap"), {});
        QTRY_VERIFY_WITH_TIMEOUT(!client.isLoadingHistory(), 4000);
        QCOMPARE(recentCalls, 2);
        QCOMPARE(oldCalls, 0);
        QCOMPARE(recentCursors.value(1), QStringLiteral("51"));
        QVERIFY2(!client.messageModel()->message(conv, QStringLiteral("1")).id.isEmpty(),
                 "missed message 1 never got merged from recent storage");
    }

void TestSystem::testEmptyCloudPageFlagsUnresolvedGap() {
        const QString owner = QStringLiteral("u-empty-gap-owner");
        const QString staleConv = QStringLiteral("g-empty-gap");
        const QString currentConv = QStringLiteral("g-empty-current");
        const qint64 base = 1730000000000LL;

        // staleConv: cache ends at base, conversation already knows a newer
        // message (base+5000). currentConv: cache already ends at the
        // conversation's latest message.
        {
            ZaloOfflineStore store;
            store.bindOwner(owner);
            store.clearCache();
            store.bindOwner(owner);
            const auto seed = [&](const QString& conv, const QString& msgId, qint64 msgTs, qint64 lastTs) {
                Sen::Core::Models::ConversationItem c;
                c.id = conv;
                c.name = conv;
                c.isGroup = true;
                c.lastTs = lastTs;
                QVERIFY(store.saveConversation(c));
                Sen::Core::Models::MessageItem old;
                old.id = msgId;
                old.cliMsgId = msgId;
                old.senderId = QStringLiteral("u-peer");
                old.senderName = QStringLiteral("Peer");
                old.text = QStringLiteral("cached");
                old.messageType = QStringLiteral("text");
                old.ts = msgTs;
                QJsonObject raw{{"msgId", msgId}, {"cliMsgId", msgId}, {"uidFrom", "u-peer"}, {"idTo", conv},
                                {"msgType", "webchat"}, {"content", "cached"}, {"ts", QString::number(msgTs)}};
                QVERIFY(store.saveMessage(conv, old, raw, true));
            };
            seed(staleConv, QStringLiteral("0"), base, base + 5000);
            seed(currentConv, QStringLiteral("5000"), base + 5000, base + 5000);
        }

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const QString keyB64 = QString::fromLatin1(QByteArray(32, 'E').toBase64());
        connect(&server, &QTcpServer::newConnection, this, [&]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                    const QByteArray raw = sock->readAll();
                    const int sp1 = raw.indexOf(' ');
                    const int sp2 = raw.indexOf(' ', sp1 + 1);
                    const QString path = QUrl(QString::fromUtf8(raw.mid(sp1 + 1, sp2 - sp1 - 1))).path();
                    QJsonObject payload{{"error_code", 0}, {"data", QJsonObject{}}};
                    if (path == QLatin1String("/api/cm/getrecentv2")) {
                        // Successful page, but it carries no messages at all.
                        payload = QJsonObject{{"error_code", 0},
                                              {"data", QJsonObject{{"groupMsgs", QJsonArray{}},
                                                                   {"msgs", QJsonArray{}},
                                                                   {"hasMore", 0},
                                                                   {"isOld", 0},
                                                                   {"lastMsgId", "0"}}}};
                    }
                    const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });

        ZaloClient client;
        client.setMyUidForTesting(owner);
        QVERIFY(client.openOfflineCacheForTesting(owner));
        client.setGroupForTesting(staleConv, QStringLiteral("Stale Gap"), {});
        client.setGroupForTesting(currentConv, QStringLiteral("Current Gap"), {});
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        client.apiClient()->session()->setLoginInfoForTesting(QJsonObject{
            {"uid", owner},
            {"zpw_enk", keyB64},
            {"zpw_service_map_v3", QJsonObject{{"group_cloud_message", QJsonArray{baseUrl}},
                                               {"conversation", QJsonArray{baseUrl}},
                                               {"group", QJsonArray{baseUrl}},
                                               {"profile", QJsonArray{baseUrl}}}}
        });
        client.setLoggedInForTesting(true);
        client.captureGapFillBaselineForTesting();

        client.selectConversation(staleConv, QStringLiteral("Stale Gap"), {});
        QTRY_VERIFY_WITH_TIMEOUT(!client.isLoadingHistory(), 4000);
        QVERIFY2(client.isGapUnresolvedForTesting(staleConv),
                 "empty successful page left the gap unresolved but was treated as filled");

        client.selectConversation(currentConv, QStringLiteral("Current Gap"), {});
        QTRY_VERIFY_WITH_TIMEOUT(!client.isLoadingHistory(), 4000);
        QVERIFY2(!client.isGapUnresolvedForTesting(currentConv),
                 "cache already at the conversation's latest message must not be flagged");
    }

void TestSystem::testCloudHistoryFallbackAndExhaustedErrorCode() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QString mode = QStringLiteral("success");
        QStringList hitPaths;
        const QString keyB64 = QString::fromLatin1(QByteArray(32, 'D').toBase64());

        connect(&server, &QTcpServer::newConnection, this, [&]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                    const QByteArray raw = sock->readAll();
                    const int sp1 = raw.indexOf(' ');
                    const int sp2 = raw.indexOf(' ', sp1 + 1);
                    const QString path = QUrl(QString::fromUtf8(raw.mid(sp1 + 1, sp2 - sp1 - 1))).path();
                    if (path.startsWith(QLatin1String("/api/cm/")) || path == QLatin1String("/api/group/history")) {
                        hitPaths.append(path);
                    }
                    QJsonObject payload{{"error_code", 0}, {"data", QJsonObject{}}};
                    if (path == QLatin1String("/api/cm/getrecentv2")) {
                        if (mode == QLatin1String("success")) {
                            const QJsonObject img3001{
                                {"msgId", "3001"},
                                {"uidFrom", "u-peer"},
                                {"idTo", "g-fallback"},
                                {"msgType", "chat.photo"},
                                {"ts", "1730000003000"},
                                {"content", QJsonObject{{"href", "https://cdn.example/full3001.jpg"},
                                                        {"thumb", "https://cdn.example/th3001.jpg"}}}};
                            payload = QJsonObject{{"error_code", 0},
                                                  {"data", QJsonObject{{"groupMsgs", QJsonArray{img3001}}}}};
                        } else {
                            payload = QJsonObject{{"error_code", mode == QLatin1String("exhausted") ? -69 : -1},
                                                  {"error_message", QStringLiteral("cloud err")}};
                        }
                    }
                    const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });

        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.setGroupForTesting(QStringLiteral("g-fallback"), QStringLiteral("Group Fallback"), {});
        client.setGroupForTesting(QStringLiteral("g-fail"), QStringLiteral("Group Fail"), {});
        client.setGroupForTesting(QStringLiteral("g-exhaust"), QStringLiteral("Group Exhaust"), {});
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        client.apiClient()->session()->setLoginInfoForTesting(QJsonObject{
            {"uid", "u-me"},
            {"zpw_enk", keyB64},
            {"zpw_service_map_v3", QJsonObject{{"group_cloud_message", QJsonArray{baseUrl}},
                                               {"group", QJsonArray{baseUrl}},
                                               {"conversation", QJsonArray{baseUrl}},
                                               {"profile", QJsonArray{baseUrl}}}}
        });
        client.setLoggedInForTesting(true);

        client.selectConversation(QStringLiteral("g-fallback"), QStringLiteral("Group Fallback"), {});
        QTRY_VERIFY_WITH_TIMEOUT(client.messageModel()->rowCount() == 1 && !client.isLoadingHistory(), 3000);
        QCOMPARE(hitPaths, (QStringList{QStringLiteral("/api/cm/getrecentv2"),
                                        QStringLiteral("/api/cm/getoldv2")}));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString(),
                 QStringLiteral("3001"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::MessageTypeRole).toString(),
                 QStringLiteral("image"));
        QVERIFY(!client.historyExhausted());

        hitPaths.clear();
        mode = QStringLiteral("fallback");
        client.selectConversation(QStringLiteral("g-fail"), QStringLiteral("Group Fail"), {});
        QTRY_VERIFY_WITH_TIMEOUT(hitPaths.contains(QStringLiteral("/api/cm/getrecentv2")) && !client.isLoadingHistory(), 3000);
        QCOMPARE(hitPaths, QStringList{QStringLiteral("/api/cm/getrecentv2")});
        QCOMPARE(client.messageModel()->rowCount(), 0);
        QVERIFY(!client.historyExhausted());

        hitPaths.clear();
        mode = QStringLiteral("exhausted");
        client.selectConversation(QStringLiteral("g-exhaust"), QStringLiteral("Group Exhaust"), {});
        QTRY_VERIFY_WITH_TIMEOUT(client.historyExhausted() && !client.isLoadingHistory(), 3000);
        QCOMPARE(hitPaths, QStringList{QStringLiteral("/api/cm/getrecentv2")});
        QCOMPARE(client.messageModel()->rowCount(), 0);
    }

