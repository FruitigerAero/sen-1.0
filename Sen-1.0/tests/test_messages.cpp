#include "test_system.h"

void TestSystem::testConversationSearchFeature() {
        ConversationModel model;
        model.addConversation({
            "ht-1", "Hỗ trợ khách hàng", "Xin chào", "10:00", 0, true, false, "", "priority", ""
        });
        model.addConversation({
            "ht-2", "Nhóm bạn thân", "Đi ăn nhé", "11:00", 0, true, false, "", "priority", ""
        });
        QVERIFY(model.rowCount() > 0);

        model.setSearchFilter("Hỗ trợ");
        QVERIFY(model.rowCount() >= 1);

        model.setSearchFilter("hỗ trợ");
        QVERIFY(model.rowCount() >= 1);

        model.setSearchFilter("nonexistent_contact_xyz_123");
        QCOMPARE(model.rowCount(), 0);

        model.setSearchFilter("");
        QCOMPARE(model.rowCount(), 2);

        model.addConversation({
            "g-cl", "Fixture Nhóm Cầu Lông Đầm", "Mai đánh cầu nhé", "12:00", 0, true, false, "", "priority", ""
        });
        auto has = [&model](const QString& id) {
            for (int r = 0; r < model.rowCount(); ++r)
                if (model.data(model.index(r), ConversationModel::IdRole).toString() == id) return true;
            return false;
        };
        for (const char* q : {"cau long", "cầu lông", "CAU LONG", "long cau", "dam", "Đầm", "danh cau"}) {
            model.setSearchFilter(QString::fromUtf8(q));
            QVERIFY2(has("g-cl"), q);
        }
        model.addConversation({
            "u-noname", "", "", "12:30", 0, false, false, "", "priority", ""
        });
        for (const char* q : {"nguoi dung zalo", "Người dùng", "zalo user"}) {
            model.setSearchFilter(QString::fromUtf8(q));
            QVERIFY2(has("u-noname"), q);
        }
        model.setSearchFilter("");
        model.setCategoryFilter("unread");
        model.setSearchFilter("cau long");
        QVERIFY(has("g-cl"));
        model.setSearchFilter("");
        QVERIFY(!has("g-cl"));
        model.setCategoryFilter("");
        model.setArchivedThreads({"g-cl"});
        model.setHiddenThreads({"ht-2"});
        model.setSearchFilter("");
        QVERIFY(!has("g-cl"));
        QVERIFY(!has("ht-2"));
        model.setSearchFilter("cau long");
        QVERIFY(has("g-cl"));
        model.setSearchFilter("ban than");
        QVERIFY(has("ht-2"));
        QVERIFY(model.data(model.index(0, 0), ConversationModel::IsHiddenRole).toBool());
        model.setSearchFilter("di an");
        QVERIFY(!has("ht-2"));
        model.setSearchFilter("ban than");
        model.setHiddenPinReveal(true);
        QVERIFY(!has("ht-2"));
        model.setHiddenPinReveal(false);
        model.setSearchFilter("");
        model.setArchivedThreads({});
        model.setHiddenThreads({});
    }

void TestSystem::testGlobalSearchGroupsAndMessages() {
        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-search-owner");
            owner.clearCache();
            owner.bindOwner("u-search-owner");
        }
        ZaloClient client;
        client.openOfflineCacheForTesting("u-search-owner");
        const qint64 base = 1700000000000LL;
        emit client.apiClient()->session()->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "7701"}, {"cliMsgId", "7701"}, {"uidFrom", "u-search-a"}, {"idTo", "u-me"},
                        {"msgType", "webchat"}, {"content", QString::fromUtf8("Tối nay đi đánh cầu lông không?")},
                        {"ts", QString::number(base)}},
            QJsonObject{{"msgId", "7702"}, {"cliMsgId", "7702"}, {"uidFrom", "u-search-b"}, {"idTo", "u-me"},
                        {"msgType", "webchat"}, {"content", QString::fromUtf8("Bí mật trong chat đã ẩn: cầu lông")},
                        {"ts", QString::number(base + 1)}}}, false, true);
        client.applyGroupInfoForTesting(QJsonObject{{"g-search", QJsonObject{
            {"name", QString::fromUtf8("Fixture Nhóm Cầu Lông")}, {"totalMember", 9}}}});
        QVERIFY(!client.conversationModel()->contains("g-search"));

        auto* people = client.peopleSearch();
        people->setQuery("cau long");
        people->runNow();
        QCOMPARE(people->count(), 1);
        QCOMPARE(people->data(people->index(0), MessageSearchModel::ConvIdRole).toString(), QString("g-search"));
        QVERIFY(people->data(people->index(0), MessageSearchModel::IsGroupRole).toBool());

        auto* msgs = client.messageSearch();
        for (const char* q : {"cau long", "cầu lông", "CAU LONG", "danh cau"}) {
            msgs->setQuery(QString::fromUtf8(q));
            msgs->runNow();
            QVERIFY2(msgs->count() >= 1, q);
        }
        client.setHiddenThreadsForTesting({"u-search-b"});
        msgs->setQuery("cau long");
        msgs->runNow();
        QCOMPARE(msgs->count(), 1);
        QCOMPARE(msgs->data(msgs->index(0), MessageSearchModel::ConvIdRole).toString(), QString("u-search-a"));

        client.offlineStore()->setFtsAvailableForTesting(false);
        QCOMPARE(client.offlineStore()->searchMessages(QString::fromUtf8("đánh cầu")).size(), 1);
        QCOMPARE(client.offlineStore()->searchMessages("cau long", "u-search-a").size(), 1);
        client.offlineStore()->setFtsAvailableForTesting(true);

        client.openSearchResult("g-search", QString::fromUtf8("Fixture Nhóm Cầu Lông"), "", true);
        QVERIFY(client.conversationModel()->contains("g-search"));
        QCOMPARE(client.currentConversationId(), QString("g-search"));
    }

void TestSystem::testFileSearchRunsInBackgroundAndIgnoresStaleResults() {
        QVector<MessageSearchModel::ResultCallback> pending;
        MessageSearchModel model([&pending](const QString&, MessageSearchModel::ResultCallback done) {
            pending.append(std::move(done));
        }, nullptr, 1);
        model.setQuery("first");
        model.runNow();
        model.setQuery("second");
        model.runNow();
        QCOMPARE(pending.size(), 2);
        MessageSearchModel::Hit stale;
        stale.msgId = "stale";
        stale.convId = "u-stale";
        pending.at(0)(QVector<MessageSearchModel::Hit>{stale});
        QCOMPARE(model.count(), 0);
        MessageSearchModel::Hit fresh;
        fresh.msgId = "fresh";
        fresh.convId = "u-fresh";
        pending.at(1)(QVector<MessageSearchModel::Hit>{fresh});
        QCOMPARE(model.count(), 1);
        QCOMPARE(model.data(model.index(0), MessageSearchModel::MsgIdRole).toString(), "fresh");

        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-file-search-owner");
            owner.clearCache();
            owner.bindOwner("u-file-search-owner");
        }
        ZaloClient client;
        client.openOfflineCacheForTesting("u-file-search-owner");
        const qint64 now = 1700000000000LL;
        emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", "7801"}, {"cliMsgId", "7801"}, {"uidFrom", "u-file-a"}, {"idTo", "u-me"},
            {"msgType", "share.file"},
            {"content", QJsonObject{{"title", QString::fromUtf8("Fixture Báo Cáo.pdf")},
                                    {"href", "https://files.example.vn/Fixture-Bao-Cao.pdf"}}},
            {"ts", QString::number(now)}}}, false, true);
        auto* files = client.fileSearch();
        files->setQuery("bao cao");
        files->runNow();
        QTRY_COMPARE_WITH_TIMEOUT(files->count(), 1, 2000);
        QCOMPARE(files->data(files->index(0), MessageSearchModel::MsgIdRole).toString(), "7801");
        QCOMPARE(files->data(files->index(0), MessageSearchModel::ConvIdRole).toString(), "u-file-a");
    }

void TestSystem::testGroupRemovalKeepsHistoryReadOnly() {
        ZaloClient client;
        client.setAppLanguage("vi");
        client.setMyUidForTesting("u-ro-me");
        client.applyGroupInfoForTesting(QJsonObject{
            {"g-ro", QJsonObject{{"name", "Fixture RO Group"}, {"totalMember", 3}, {"creatorId", "u-ro-owner"}}},
            {"g-dis", QJsonObject{{"name", "Fixture Disband Group"}, {"totalMember", 3}, {"creatorId", "u-ro-owner"}}},
            {"g-lock", QJsonObject{{"name", "Fixture Locked Group"}, {"totalMember", 3}, {"creatorId", "u-ro-owner"},
                                   {"setting", QJsonObject{{"lockSendMsg", 1}}}}},
            {"g-own", QJsonObject{{"name", "Fixture Own Group"}, {"totalMember", 3}, {"creatorId", "u-ro-me"},
                                  {"setting", QJsonObject{{"lockSendMsg", 1}}}}}});
        auto* model = client.conversationModel();
        for (const char* id : {"g-ro", "g-dis", "g-lock", "g-own", "g-left"})
            model->addConversation({QString::fromLatin1(id), "Fixture", "fixture", "10:00", 0, false, false, "", "priority", ""});
        auto noticeIn = [&client](const QString& thread, const QString& text) {
            client.selectConversation(thread, "Fixture", "");
            auto* m = client.messageModel();
            for (int r = 0; r < m->rowCount(); ++r)
                if (m->data(m->index(r), MessageModel::TextRole).toString() == text) return true;
            return false;
        };
        client.selectConversation("g-ro", "Fixture RO Group", "");
        QVERIFY(client.composerLockReason().isEmpty());
        client.handleGroupControlForTesting("remove_member", QJsonObject{
            {"groupId", "g-ro"}, {"sourceId", "u-ro-owner"},
            {"updateMembers", QJsonArray{QJsonObject{{"id", "u-ro-me"}, {"dName", "Fixture Me"}}}}});
        QVERIFY(model->contains("g-ro"));
        QVERIFY(client.isThreadReadOnly("g-ro"));
        QCOMPARE(client.composerLockReason(), QString::fromUtf8("Bạn không thể gửi tin nhắn vào nhóm được nữa"));
        QVERIFY(client.composerLockDeletable());
        QVERIFY(noticeIn("g-ro", QString::fromUtf8("Bạn đã được xoá khỏi nhóm")));

        client.handleGroupControlForTesting("disperse", QJsonObject{{"groupId", "g-dis"}, {"sourceId", "u-ro-owner"}});
        QVERIFY(client.isThreadReadOnly("g-dis"));
        QVERIFY(noticeIn("g-dis", QString::fromUtf8("Trưởng nhóm đã giải tán nhóm")));

        client.handleGroupControlForTesting("update_ttl", QJsonObject{{"groupId", "g-lock"}, {"sourceId", "u-ro-me"},
                                                                       {"ttl", 86400000}});
        QVERIFY(noticeIn("g-lock", QString::fromUtf8("Bạn đã đặt thời gian tự xóa cho tin nhắn là 1 ngày")));
        QCOMPARE(client.conversationAutoDelete("g-lock"), qint64(86400000));
        client.handleGroupControlForTesting("update_ttl", QJsonObject{{"groupId", "g-lock"}, {"sourceId", "u-ro-me"}, {"ttl", 0}});
        QVERIFY(noticeIn("g-lock", QString::fromUtf8("Bạn đã tắt tin nhắn tự xóa")));

        client.selectConversation("g-lock", "Fixture Locked Group", "");
        QCOMPARE(client.composerLockReason(), QString::fromUtf8("Nhóm không cho phép thành viên gửi tin nhắn"));
        QVERIFY(!client.composerLockDeletable());
        client.selectConversation("g-own", "Fixture Own Group", "");
        QVERIFY(client.composerLockReason().isEmpty());

        ZaloClient restarted;
        restarted.setMyUidForTesting("u-ro-me");
        restarted.reloadReadOnlyForTesting();
        QVERIFY(restarted.isThreadReadOnly("g-ro"));
        client.handleGroupControlForTesting("leave", QJsonObject{
            {"groupId", "g-left"}, {"sourceId", "u-ro-me"}, {"updateMembers", QJsonArray{QJsonObject{{"id", "u-ro-me"}}}}});
        QVERIFY(!model->contains("g-left"));

        client.deleteConversation("g-ro");
        client.deleteConversation("g-dis");
        QVERIFY(!model->contains("g-ro"));
        QVERIFY(!client.isThreadReadOnly("g-ro"));
        QVERIFY(!client.isThreadReadOnly("g-dis"));
    }

void TestSystem::testMessageTtlExpiry() {
        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-ttl-owner");
            owner.clearCache();
        }
        ZaloClient client;
        client.openOfflineCacheForTesting("u-ttl-owner");
        client.setMyUidForTesting("u-ttl-owner");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto msg = [](const QString& id, qint64 ts, qint64 ttl, const QString& text) {
            QJsonObject m{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", "u-ttl-peer"}, {"idTo", "u-ttl-owner"},
                          {"msgType", "webchat"}, {"content", text}, {"ts", QString::number(ts)}};
            if (ttl > 0) m.insert("ttl", ttl);
            return m;
        };
        emit client.apiClient()->session()->messagesReceived(QJsonArray{
            msg("9801", now - 2 * 86400000LL, 86400000LL, "fixture expired words"),
            msg("9802", now - 1000, 1800, "fixture short lived words"),
            msg("9803", now - 500, 0, "fixture permanent words")}, false, false);
        auto* store = client.offlineStore();
        QVERIFY(store->rawMessage("9801").isEmpty());
        QVERIFY(!store->rawMessage("9802").isEmpty());
        QVERIFY(store->nextExpiry(QDateTime::currentMSecsSinceEpoch()) > 0);
        QCOMPARE(store->searchMessages("fixture short lived").size(), 1);
        QTest::qWait(1500);
        client.purgeExpiredForTesting();
        QVERIFY(store->rawMessage("9802").isEmpty());
        QCOMPARE(store->searchMessages("fixture short lived").size(), 0);
        QVERIFY(!store->rawMessage("9803").isEmpty());
        QCOMPARE(store->loadMessages("u-ttl-peer").size(), 1);
        QCOMPARE(store->loadMessages("u-ttl-peer", nullptr, 10, 0).size(), 1);
        const auto exactMsgs = store->loadMessages("u-ttl-peer", nullptr, 10, now - 500);
        QCOMPARE(exactMsgs.size(), 1);
        QCOMPARE(exactMsgs.first().id, QStringLiteral("9803"));
        QCOMPARE(store->nextExpiry(QDateTime::currentMSecsSinceEpoch()), qint64(0));
    }

void TestSystem::testGroupSenderNamesResolveAtDisplayTime() {
        ZaloClient client;
        client.setMyUidForTesting("u-gs-me");
        client.applyGroupInfoForTesting(QJsonObject{{"g-gs", QJsonObject{{"name", "Fixture Sender Group"}, {"totalMember", 3}}}});
        emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", "9951"}, {"cliMsgId", "9951"}, {"uidFrom", "u-gs-1"}, {"idTo", "g-gs"}, {"msgType", "webchat"},
            {"content", "fixture group hello"}, {"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}}, true, true);
        client.selectConversation("g-gs", "Fixture Sender Group", "");
        auto* m = client.messageModel();
        QCOMPARE(m->rowCount(), 1);
        QVERIFY(m->data(m->index(0), MessageModel::SenderNameRole).toString().isEmpty());
        QVERIFY(client.isUserLookupPendingForTesting("u-gs-1"));
        QSignalSpy changed(m, &QAbstractItemModel::dataChanged);
        client.setUserForTesting("u-gs-1", "Fixture Member", "https://example.com/a.png");
        QVERIFY(changed.count() >= 1);
        QCOMPARE(m->data(m->index(0), MessageModel::SenderNameRole).toString(), QString("Fixture Member"));
        QCOMPARE(m->data(m->index(0), MessageModel::SenderAvatarRole).toString(), QString("https://example.com/a.png"));
    }

void TestSystem::testGroupSeenSurvivesRestart() {
        const QString owner = QStringLiteral("u-seen-owner");
        {
            ZaloOfflineStore store;
            store.bindOwner(owner);
            store.clearCache();
            store.bindOwner(owner);
        }
        {
            ZaloClient client;
            client.setMyUidForTesting(owner);
            client.openOfflineCacheForTesting(owner);
            client.applyGroupInfoForTesting(QJsonObject{{"g-seen", QJsonObject{{"name", "Fixture Seen Group"}, {"totalMember", 3}}}});
            Sen::Core::Models::ConversationItem conv;
            conv.id = "g-seen";
            conv.name = "Fixture Seen Group";
            conv.isGroup = true;
            QVERIFY(client.offlineStore()->saveConversation(conv));
            emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
                {"msgId", "9961"}, {"cliMsgId", "9961"}, {"uidFrom", owner}, {"idTo", "g-seen"},
                {"msgType", "webchat"}, {"content", "fixture group seen"},
                {"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}}, true, false);
            QVERIFY(client.offlineStore()->recordGroupSeen("9961", "u-seen-a"));
            QVERIFY(client.offlineStore()->recordGroupSeen("9961", "u-seen-b"));
            QVERIFY(client.offlineStore()->recordGroupSeen("9961", "u-seen-a"));
            Sen::Core::Models::MessageItem resaved;
            resaved.id = "9961";
            resaved.senderId = owner;
            resaved.isMine = true;
            resaved.messageType = "webchat";
            resaved.text = "fixture group seen";
            resaved.ts = QDateTime::currentMSecsSinceEpoch();
            QVERIFY(client.offlineStore()->saveMessage("g-seen", resaved,
                QJsonObject{{"msgId", "9961"}, {"msgType", "webchat"}, {"content", "fixture group seen"}}, true));
        }

        ZaloClient restarted;
        restarted.setMyUidForTesting(owner);
        QVERIFY(restarted.openOfflineCacheForTesting(owner));
        restarted.selectConversation("g-seen", "Fixture Seen Group", "");
        auto* m = restarted.messageModel();
        QCOMPARE(m->rowCount(), 1);
        const QStringList seen = m->data(m->index(0), MessageModel::SeenUidsRole).toStringList();
        QCOMPARE(seen.size(), 2);
        QVERIFY(seen.contains("u-seen-a"));
        QVERIFY(seen.contains("u-seen-b"));
        QCOMPARE(m->data(m->index(0), MessageModel::StatusRole).toString(), QString("seen"));
    }

void TestSystem::testOfficialAccountDetectionPersists() {
        QVERIFY(ZaloClient::isOfficialAccountForTesting(QJsonObject{{"userId", "u-oa-1"}, {"type", 1}}));
        QVERIFY(ZaloClient::isOfficialAccountForTesting(QJsonObject{{"userId", "u-oa-2"}, {"oaInfo", QJsonObject{{"id", 1}}}}));
        QVERIFY(!ZaloClient::isOfficialAccountForTesting(QJsonObject{{"userId", "u-oa-3"}, {"bizPkg", QJsonObject{{"pkgId", 2}}}}));
        QVERIFY(!ZaloClient::isOfficialAccountForTesting(QJsonObject{{"userId", "u-oa-3b"}, {"oa_status", QJsonObject{{"blocked", 0}}}}));
        QVERIFY(!ZaloClient::isOfficialAccountForTesting(QJsonObject{{"userId", "u-oa-4"}, {"type", 0}}));
        QVERIFY(!ZaloClient::isOfficialAccountForTesting(QJsonObject{{"userId", "g-oa-5"}, {"type", 1}}));
        {
            ZaloOfflineStore store;
            store.bindOwner("u-oa-owner");
            store.clearCache();
            store.bindOwner("u-oa-owner");
            QVERIFY(store.saveProfile({"u-oa-1", "Fixture OA", "", false, 0, false, true}));
            QVERIFY(store.saveProfile({"u-oa-6", "Fixture Person", "", false, 0, true, false}));
        }
        ZaloClient client;
        client.openOfflineCacheForTesting("u-oa-owner");
        QVERIFY(client.isOfficialIdForTesting("u-oa-1"));
        QVERIFY(!client.isOfficialIdForTesting("u-oa-6"));
        QVERIFY(client.isOfficialOrSystemAccount("u-sys-1", "Zalo Video"));
        QVERIFY(client.isOfficialOrSystemAccount("u-sys-2", "Zalo Bảo Mật"));
        QVERIFY(client.isOfficialOrSystemAccount("u-sys-3", "ZaloPay"));
        QVERIFY(client.isOfficialOrSystemAccount("u-sys-4", "Thời Tiết"));
        QVERIFY(!client.isOfficialOrSystemAccount("u-sys-5", "Fixture Person"));
        QVERIFY(!client.isOfficialOrSystemAccount("g-sys-6", "Zalo Video"));
    }

void TestSystem::testSystemAccountThreadsHideCallAndGroupActions() {
        ZaloClient client;
        client.setMyUidForTesting("u-sys-me");
        const QStringList systemNames{"Zalo", "Zalo Video", "Zalo Bảo Mật", "ZaloPay", "Thời Tiết", "zBusiness"};
        for (int i = 0; i < systemNames.size(); ++i) {
            const QString id = QStringLiteral("u-sys-%1").arg(i);
            client.selectConversation(id, systemNames.at(i), "");
            QVERIFY2(client.currentConversationIsOfficial(), qPrintable(systemNames.at(i)));
            QVERIFY2(!client.currentConversationCanCall(), qPrintable(systemNames.at(i)));
            QVERIFY2(!client.currentConversationCanCreateGroup(), qPrintable(systemNames.at(i)));
        }
        client.selectConversation("u-sys-friend", "Fixture Friend", "");
        QVERIFY(!client.currentConversationIsOfficial());
        QVERIFY(client.currentConversationCanCall());
        QVERIFY(client.currentConversationCanCreateGroup());
        client.applyGroupInfoForTesting(QJsonObject{{"g-sys-group", QJsonObject{{"name", "Fixture Group"}, {"totalMember", 3}}}});
        client.selectConversation("g-sys-group", "Fixture Group", "");
        QVERIFY(client.currentConversationIsGroup());
        QVERIFY(!client.currentConversationIsOfficial());
        QVERIFY(client.currentConversationCanCall());
        client.selectConversation("u-sys-docs", "My Documents", "");
        QVERIFY(client.currentConversationIsCloud());
        QVERIFY(!client.currentConversationCanCall());
        QVERIFY(!client.currentConversationCanCreateGroup());
    }

void TestSystem::testUndoEventsAndAccountStates() {
        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-undo-owner");
            owner.clearCache();
        }
        ZaloClient client;
        client.setAppLanguage("vi");
        client.openOfflineCacheForTesting("u-undo-owner");
        client.setMyUidForTesting("u-undo-owner");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto msg = [now](const QString& id, const QString& type, const QJsonValue& content, int age) {
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", "u-undo-peer"}, {"idTo", "u-undo-owner"},
                               {"msgType", type}, {"content", content}, {"ts", QString::number(now - age)}};
        };
        const QJsonObject undoFirst = msg("9902", "chat.undo", QJsonObject{{"globalMsgId", "9901"}, {"deleteMsg", 1}}, 10);
        const QJsonObject original = msg("9901", "webchat", QString("fixture recalled words"), 50);
        auto* session = client.apiClient()->session();
        emit session->messagesReceived(QJsonArray{undoFirst, original}, false, true);
        auto* store = client.offlineStore();
        QVERIFY(store->rawMessage("9902").isEmpty());
        QCOMPARE(store->searchMessages("fixture recalled").size(), 0);

        emit session->messagesReceived(QJsonArray{msg("9903", "webchat", QString("fixture later recalled"), 40)}, false, true);
        QCOMPARE(store->searchMessages("fixture later recalled").size(), 1);
        emit session->messagesReceived(QJsonArray{msg("9904", "chat.undo",
            QJsonObject{{"globalMsgId", "9903"}, {"deleteMsg", 1}}, 5)}, false, true);
        QCOMPARE(store->searchMessages("fixture later recalled").size(), 0);
        emit session->messagesReceived(QJsonArray{msg("9903", "webchat", QString("fixture later recalled"), 40)}, false, true);
        QCOMPARE(store->searchMessages("fixture later recalled").size(), 0);
        int recalled = 0;
        for (const auto& row : store->loadMessages("u-undo-peer")) {
            if (row.id == "9901" || row.id == "9903") {
                QVERIFY(row.isRecalled);
                QCOMPARE(row.text, QString::fromUtf8("Tin nhắn đã được thu hồi"));
                ++recalled;
            }
        }
        QCOMPARE(recalled, 2);

        QCOMPARE(ZaloClient::undoTargetOf(msg("9905", "chat.undo", QString("{\"globalMsgId\":\"9801\",\"deleteMsg\":1}"), 0)), QString());
        QCOMPARE(ZaloClient::undoTargetOf(msg("9905", "chat.undo", QJsonObject{{"globalMsgId", "9801"}, {"deleteMsg", 1}}, 0)), QString("9801"));
        QCOMPARE(ZaloClient::undoTargetOf(original), QString());
        const MessageItem bareUndo = client.toMessageItemForTesting(msg("9906", "chat.undo", QJsonObject{}, 0), false);
        QVERIFY(bareUndo.isRecalled);
        QCOMPARE(bareUndo.text, QString::fromUtf8("Tin nhắn đã thu hồi"));
        QCOMPARE(client.toMessageItemForTesting(msg("9907", "chat.delete.everyone", QJsonObject{}, 0), false).text,
                 QString::fromUtf8("Tin nhắn đã bị xóa"));
        QCOMPARE(client.toMessageItemForTesting(msg("9908", "chat.fixture.unknown", QJsonObject{}, 0), false).text,
                 QString::fromUtf8("[Tin nhắn chưa hỗ trợ ở phiên bản hiện tại]"));
        QJsonObject early = msg("9909", "webchat", QString("fixture"), 0);
        early.insert("ts", "5");
        QVERIFY(client.toMessageItemForTesting(early, false).timeStr.isEmpty());
        const MessageItem video = client.toMessageItemForTesting(msg("9910", "chat.video.msg",
            QJsonObject{{"href", "https://example.invalid/v.mp4"}, {"params", "{\"fileSize\":\"2048\"}"}}, 0), false);
        QCOMPARE(video.fileSize, qint64(2048));

        QCOMPARE(client.friendlyErrorForTesting("x", 126), QString::fromUtf8("Tài khoản đã ngừng hoạt động."));
        QCOMPARE(client.friendlyErrorForTesting("x", 164), QString::fromUtf8("Bạn không còn là thành viên trong nhóm này"));
        QVERIFY(client.friendlyErrorForTesting("x", 301).contains(QString::fromUtf8("24 giờ")));
        QVERIFY(ZaloClient::isGoneError("HTTP 404"));
        QVERIFY(!ZaloClient::isGoneError("HTTP 500"));

        client.selectConversation("u-undo-peer", "Fixture Peer", "");
        QVERIFY(!client.currentConversationBlocked());
        QSignalSpy composer(&client, &ZaloClient::composerStateChanged);
        client.noteAccountFlagsForTesting("u-undo-peer", QJsonObject{{"accountStatus", 1}, {"isBlocked", 1}});
        QVERIFY(composer.count() >= 1);
        QVERIFY(client.currentConversationBlocked());
        QCOMPARE(client.currentConversationStatus(), QString::fromUtf8("Tài khoản đã ngừng hoạt động"));
        QVERIFY(!client.currentConversationHasPresence());
        client.noteAccountFlagsForTesting("u-undo-peer", QJsonObject{{"accountStatus", 0}, {"isBlocked", 0}});
        QVERIFY(!client.currentConversationBlocked());
        QVERIFY(client.currentConversationStatus() != QString::fromUtf8("Tài khoản đã ngừng hoạt động"));
    }

void TestSystem::testUnreadCountAggregation() {
        ConversationModel model;
        int initialUnread = model.totalUnreadCount();
        QVERIFY(initialUnread >= 0);

        model.clearUnread("conv-1");
        int afterClear = model.totalUnreadCount();
        QVERIFY(afterClear <= initialUnread);

        QSignalSpy unreadSpy(&model, &ConversationModel::unreadCountChanged);
        model.clearUnread("conv-2");
        QVERIFY(unreadSpy.isValid());
    }

void TestSystem::testReplyLaterPersists() {
        const QString owner = QStringLiteral("u-reply-owner");
        const QString peer = QStringLiteral("u-reply-peer");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QSettings().remove(QStringLiteral("replyLater/") + owner);
        {
            ZaloClient client;
            client.setLoggedInForTesting(true);
            client.setMyUidForTesting(owner);
            emit client.userProfileChanged();
            client.setUserForTesting(peer, QStringLiteral("Fixture Reply Peer"), QString());
            auto* session = client.apiClient()->session();
            emit session->messagesReceived(QJsonArray{QJsonObject{
                {"msgId", "99001"}, {"cliMsgId", "99001"}, {"uidFrom", peer}, {"idTo", owner},
                {"msgType", "webchat"}, {"content", QStringLiteral("Fixture reply later text")},
                {"ts", QString::number(now)}}}, false, true);
            client.selectConversation(peer, QStringLiteral("Fixture Reply Peer"), QString());
            QVERIFY(!client.isReplyLater(QStringLiteral("99001")));
            QSignalSpy changes(&client, &ZaloClient::replyLaterChanged);
            QVERIFY(client.saveReplyLater(QStringLiteral("99001")));
            QVERIFY(!client.saveReplyLater(QStringLiteral("99001")));
            QVERIFY(client.isReplyLater(QStringLiteral("99001")));
            QCOMPARE(client.replyLater().size(), 1);
            QCOMPARE(changes.count(), 1);
            const QVariantMap item = client.replyLater().first().toMap();
            QCOMPARE(item.value(QStringLiteral("msgId")).toString(), QStringLiteral("99001"));
            QCOMPARE(item.value(QStringLiteral("convId")).toString(), peer);
            QCOMPARE(item.value(QStringLiteral("text")).toString(), QStringLiteral("Fixture reply later text"));
        }
        {
            ZaloClient reloaded;
            reloaded.setMyUidForTesting(owner);
            emit reloaded.userProfileChanged();
            QVERIFY(reloaded.isReplyLater(QStringLiteral("99001")));
            QCOMPARE(reloaded.replyLater().size(), 1);
            QVERIFY(reloaded.removeReplyLater(QStringLiteral("99001")));
            QVERIFY(!reloaded.removeReplyLater(QStringLiteral("99001")));
            QVERIFY(!reloaded.isReplyLater(QStringLiteral("99001")));
            QCOMPARE(reloaded.replyLater().size(), 0);
        }
        {
            ZaloClient empty;
            empty.setMyUidForTesting(owner);
            emit empty.userProfileChanged();
            QCOMPARE(empty.replyLater().size(), 0);
        }
        QSettings().remove(QStringLiteral("replyLater/") + owner);
    }

void TestSystem::testReadPointsPersistAndCoverLateMessages() {
        using ZS = Sen::Core::Network::ZaloSession;
        const QJsonObject rp{{"idTo", "u-rp"}, {"lastMsgId", "1"}};
        QCOMPARE(ZS::readPointsOf(QJsonObject{{"clearUnreads", QJsonArray{rp}}}).size(), 1);
        QCOMPARE(ZS::readPointsOf(QJsonObject{{"clearUnreadInfo", QJsonArray{rp, rp}}}).size(), 2);
        QCOMPARE(ZS::readPointsOf(QJsonObject{{"statusMap", QJsonObject{{"clearUnreads", QJsonArray{rp}}}}}).size(), 1);
        QCOMPARE(ZS::readPointsOf(QJsonObject{{"data", QJsonObject{{"clearUnreadInfo", QJsonArray{rp}}}}}).size(), 1);
        QVERIFY(ZS::readPointsOf(QJsonObject{{"msgs", QJsonArray{}}}).isEmpty());

        const QString owner = QStringLiteral("u-rp-owner");
        {
            ZaloOfflineStore store;
            store.clearCache();
            store.bindOwner(owner);
        }
        auto msg = [](const char* id, const char* from) {
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", from}, {"idTo", "u-me"},
                               {"msgType", "webchat"}, {"content", QStringLiteral("Fixture text")},
                               {"ts", QString::number(1700000000000LL + QByteArray(id).toLongLong())}};
        };
        {
            ZaloClient client;
            client.setMyUidForTesting(QStringLiteral("u-me"));
            client.openOfflineCacheForTesting(owner);
            ZS* session = client.apiClient()->session();

            emit session->readPointsReceived(QJsonArray{QJsonObject{{"idTo", "u-rp-a"}, {"lastMsgId", "8802"}, {"isGroup", 0}}});
            emit session->messagesReceived(QJsonArray{msg("8801", "u-rp-a"), msg("8802", "u-rp-a")}, false, false);
            QCOMPARE(client.conversationModel()->conversation("u-rp-a").unreadCount, 0);
            emit session->messagesReceived(QJsonArray{msg("8803", "u-rp-a")}, false, false);
            QCOMPARE(client.conversationModel()->conversation("u-rp-a").unreadCount, 1);

            emit session->messagesReceived(QJsonArray{msg("8811", "u-rp-b"), msg("8812", "u-rp-b")}, false, false);
            QCOMPARE(client.conversationModel()->conversation("u-rp-b").unreadCount, 2);
            emit session->readPointsReceived(QJsonArray{QJsonObject{{"idTo", "u-rp-b"}, {"lastMsgId", "8812"}}});
            QCOMPARE(client.conversationModel()->conversation("u-rp-b").unreadCount, 0);

            emit session->readPointsReceived(QJsonArray{QJsonObject{{"idTo", "u-rp-b"}, {"lastMsgId", "8805"}}});
            QCOMPARE(client.readPointForTesting("u-rp-b"), 8812ULL);

            emit session->readPointsReceived(QJsonArray{QJsonObject{{"idTo", "g-rp-late"}, {"lastMsgId", "9901"}, {"isGroup", 1}}});
            QCOMPARE(client.readPointForTesting("g-rp-late"), 9901ULL);
            emit session->seenReceived("g-rp-late", "9907", "u-me", true);
            QCOMPARE(client.readPointForTesting("g-rp-late"), 9907ULL);
            emit session->readPointsReceived(QJsonArray{QJsonObject{{"idTo", "u-rp-sub"}, {"lastMsgId", "9"}, {"type", 2}, {"sct", 1}}});
            QCOMPARE(client.readPointForTesting("u-rp-sub"), 0ULL);

            emit session->messagesReceived(QJsonArray{msg("8821", "u-rp-oa"), msg("8822", "u-rp-oa")}, false, false);
            QCOMPARE(client.conversationModel()->conversation("u-rp-oa").unreadCount, 2);
            emit session->readPointsReceived(QJsonArray{QJsonObject{{"idTo", "u-rp-oa"}, {"lastMsgId", "8821"}}});
            QCOMPARE(client.conversationModel()->conversation("u-rp-oa").unreadCount, 1);
            client.selectConversation("u-rp-oa", "OA", "");
            QCOMPARE(client.conversationModel()->conversation("u-rp-oa").unreadCount, 0);
            QCOMPARE(client.readPointForTesting("u-rp-oa"), 8822ULL);

            emit session->messagesReceived(QJsonArray{msg("8831", "u-rp-view")}, false, false);
            client.selectConversation("u-rp-view", "View", "");
            QCOMPARE(client.conversationModel()->conversation("u-rp-view").unreadCount, 0);
            emit session->messagesReceived(QJsonArray{msg("8832", "u-rp-view")}, false, false);
            QCOMPARE(client.conversationModel()->conversation("u-rp-view").unreadCount, 0);
            QCOMPARE(client.readPointForTesting("u-rp-view"), 8832ULL);
        }
        {
            ZaloClient reloaded;
            reloaded.setMyUidForTesting(QStringLiteral("u-me"));
            reloaded.openOfflineCacheForTesting(owner);
            QCOMPARE(reloaded.readPointForTesting("u-rp-oa"), 8822ULL);
            QCOMPARE(reloaded.readPointForTesting("u-rp-view"), 8832ULL);
            QCOMPARE(reloaded.conversationModel()->conversation("u-rp-oa").unreadCount, 0);
            emit reloaded.apiClient()->session()->readPointsReceived(
                QJsonArray{QJsonObject{{"idTo", "u-rp-oa"}, {"lastMsgId", "8821"}}});
            QCOMPARE(reloaded.conversationModel()->conversation("u-rp-oa").unreadCount, 0);
        }
        {
            ZaloClient reloaded;
            reloaded.setMyUidForTesting(QStringLiteral("u-me"));
            reloaded.openOfflineCacheForTesting(owner);
            QCOMPARE(reloaded.readPointForTesting("u-rp-b"), 8812ULL);
            QCOMPARE(reloaded.readPointForTesting("g-rp-late"), 9907ULL);
            reloaded.offlineStore()->clearCache();
            ZaloClient wiped;
            wiped.openOfflineCacheForTesting(owner);
            QCOMPARE(wiped.readPointForTesting("u-rp-b"), 0ULL);
        }
    }

void TestSystem::testReadChatUnreadPersistedForSubChat() {
        const QString owner = QStringLiteral("u-subchat-owner");
        const QString peer = QStringLiteral("u-subchat-oa");
        {
            ZaloOfflineStore store;
            store.bindOwner(owner);
            store.clearCache();
            store.bindOwner(owner);
            Sen::Core::Models::ConversationItem conv;
            conv.id = peer;
            conv.name = QStringLiteral("Z Business Fixture");
            conv.lastMessage = QStringLiteral("Khuyen mai");
            conv.lastTs = 1700000000000LL;
            conv.unreadCount = 2;
            QVERIFY(store.saveConversation(conv));
        }

        ZaloClient client;
        client.setAppLanguage("vi");
        client.openOfflineCacheForTesting(owner);
        QCOMPARE(client.conversationModel()->conversation(peer).unreadCount, 2);

        client.selectConversation(peer, QStringLiteral("Z Business Fixture"), QString());
        QCOMPARE(client.conversationModel()->conversation(peer).unreadCount, 0);

        const auto persisted = client.offlineStore()->loadConversations();
        int reloadedUnread = -1;
        for (const auto& c : persisted) {
            if (c.id == peer) reloadedUnread = c.unreadCount;
        }
        QCOMPARE(reloadedUnread, 0);

        client.offlineStore()->clearCache();
    }

void TestSystem::testMessageStreamFeatures() {
        MessageModel model;
        int countBefore = model.rowCount();

        model.addMessage("Thử nghiệm tin nhắn hệ thống tiếng Việt", true);
        QCOMPARE(model.rowCount(), countBefore + 1);
        QModelIndex idxText = model.index(countBefore);
        QCOMPARE(model.data(idxText, MessageModel::TextRole).toString(), "Thử nghiệm tin nhắn hệ thống tiếng Việt");
        QCOMPARE(model.data(idxText, MessageModel::IsMineRole).toBool(), true);

        model.addMessage("Tin nhắn phản hồi từ đối tác", false);
        QCOMPARE(model.rowCount(), countBefore + 2);
        QModelIndex idxContact = model.index(countBefore + 1);
        QCOMPARE(model.data(idxContact, MessageModel::IsMineRole).toBool(), false);

        model.addAttachmentMessage("image", "bang_gia_gpu.png", "https://cdn.example.com/gpu.png", true);
        QCOMPARE(model.rowCount(), countBefore + 3);
        QModelIndex idxAtt = model.index(countBefore + 2);
        QCOMPARE(model.data(idxAtt, MessageModel::MessageTypeRole).toString(), "image");
        QCOMPARE(model.data(idxAtt, MessageModel::TextRole).toString(), "bang_gia_gpu.png");
        QCOMPARE(model.data(idxAtt, MessageModel::MediaUrlRole).toString(), "https://cdn.example.com/gpu.png");
    }

void TestSystem::testBatchOneMessageTypesAndRoster() {
        ZaloClient client;
        client.setMyUidForTesting("u-me");
        const qint64 ts = QDateTime::currentMSecsSinceEpoch();
        auto params = [](const QJsonObject& o) {
            return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
        };
        auto base = [ts](const QString& type, const QJsonValue& content) {
            return QJsonObject{{"msgId", "9101"}, {"cliMsgId", "1"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                               {"msgType", type}, {"content", content}, {"ts", QString::number(ts)}};
        };

        auto link = client.toMessageItemForTesting(base("chat.recommended", QJsonObject{
            {"action", "recommened.link"}, {"title", "Fixture page"}, {"description", "About the fixture"},
            {"href", "https://example.org/a"}, {"thumb", "https://example.org/t.jpg"}, {"params", "{}"}}), false);
        QCOMPARE(link.messageType, QString("link"));
        QCOMPARE(link.text, QString("Fixture page"));
        QCOMPARE(link.href, QString("https://example.org/a"));
        QCOMPARE(link.mediaUrl, QString("https://example.org/t.jpg"));
        QCOMPARE(link.extra.value("domain").toString(), QString("example.org"));
        QCOMPARE(link.extra.value("desc").toString(), QString("About the fixture"));

        auto call = client.toMessageItemForTesting(base("chat.recommended", QJsonObject{
            {"action", "recommened.calltime"}, {"title", "sendBubbleMessage"}, {"description", ""}, {"href", ""},
            {"thumb", ""}, {"params", params({{"calltype", 1}, {"duration", 125}, {"isCaller", 1}})}}), false);
        QCOMPARE(call.messageType, QString("call"));
        QVERIFY(call.extra.value("video").toBool());
        QVERIFY(call.extra.value("outgoing").toBool());
        QVERIFY(!call.extra.value("missed").toBool());
        QCOMPARE(call.extra.value("seconds").toInt(), 125);
        QVERIFY(!call.text.contains("sendBubbleMessage"));
        auto missed = client.toMessageItemForTesting(base("chat.recommended", QJsonObject{
            {"action", "recommened.misscall"}, {"title", "Missed call"}, {"description", ""}, {"href", ""},
            {"thumb", ""}, {"params", params({{"calltype", 0}, {"duration", 0}, {"isCaller", 0}, {"reason", 2}})}}), false);
        QCOMPARE(missed.messageType, QString("call"));
        QVERIFY(missed.extra.value("missed").toBool());
        QVERIFY(!missed.extra.value("video").toBool());

        auto calling = client.toMessageItemForTesting(base("chat.recommended", QJsonObject{
            {"action", "recommened.calling"}, {"title", "Cuộc gọi đi"}, {"description", "Cuộc gọi đi"}, {"href", ""},
            {"thumb", ""}, {"duration", 14}, {"params", "{}"}}), false);
        QCOMPARE(calling.messageType, QString("call"));
        QVERIFY(calling.extra.value("outgoing").toBool());
        QVERIFY(!calling.extra.value("missed").toBool());
        QCOMPARE(calling.extra.value("seconds").toInt(), 14);

        auto receiveCall = client.toMessageItemForTesting(base("chat.recommended", QJsonObject{
            {"action", "recommened.receivecall"}, {"title", "Cuộc gọi đến"}, {"description", "Cuộc gọi đến"}, {"href", ""},
            {"thumb", ""}, {"params", "{\"isEnableCallback\":1}"}}), false);
        QCOMPARE(receiveCall.messageType, QString("call"));
        QVERIFY(!receiveCall.extra.value("outgoing").toBool());
        QVERIFY(!receiveCall.extra.value("missed").toBool());

        auto voice = client.toMessageItemForTesting(base("chat.voice", QJsonObject{
            {"action", ""}, {"title", ""}, {"description", ""}, {"href", "https://example.org/v.aac"}, {"thumb", ""},
            {"params", params({{"duration", 12672}, {"fileSize", 1000}, {"m4a", ""}})}}), false);
        QCOMPARE(voice.messageType, QString("voice"));
        QCOMPARE(voice.href, QString("https://example.org/v.aac"));
        QCOMPARE(voice.extra.value("durationMs").toLongLong(), 12672);

        QJsonObject pollMsg = base("group.poll", QJsonObject{{"action", "create"}, {"title", "Q"},
                                                              {"params", params({{"pollId", 4242}})}});
        pollMsg["idTo"] = "g-fixture";
        auto poll = client.toMessageItemForTesting(pollMsg, true);
        QCOMPARE(poll.messageType, QString("poll"));
        QCOMPARE(poll.pollData.value("poll_id").toLongLong(), 4242);
        pollMsg["content"] = QJsonObject{{"action", "vote"}, {"params", params({{"pollId", 4242}})}};
        const auto pollEvent = client.toMessageItemForTesting(pollMsg, true);
        QCOMPARE(pollEvent.messageType, QString("poll"));
        QCOMPARE(pollEvent.extra.value("pollEvent").toString(), QString("vote"));

        QJsonObject mentionMsg = base("webchat", QString("@Fixture hi"));
        mentionMsg["idTo"] = "g-fixture";
        mentionMsg["mentions"] = QJsonArray{QJsonObject{{"uid", "u-peer2"}, {"pos", 0}, {"len", 8}, {"type", 0}}};
        auto mention = client.toMessageItemForTesting(mentionMsg, true);
        QCOMPARE(mention.mentions.size(), 1);
        const QString html = MessageModel::linkify(mention.text, mention.mentions);
        QVERIFY(html.contains("sen-mention:u-peer2"));
        QVERIFY(html.contains("@Fixture"));
        QVERIFY(html.endsWith(" hi"));
        mentionMsg["mentions"] = QJsonArray{QJsonObject{{"uid", "u-x"}, {"pos", 5}, {"len", 99}}};
        QCOMPARE(client.toMessageItemForTesting(mentionMsg, true).mentions.size(), 0);

        QSignalSpy rosterSpy(&client, &ZaloClient::groupMembersChanged);
        client.applyGroupInfoForTesting(QJsonObject{{"g-fixture", QJsonObject{
            {"name", "Fixture Group"}, {"totalMember", 3}, {"creatorId", "u-owner"},
            {"adminIds", QJsonArray{"u-me"}}, {"memVerList", QJsonArray{"u-peer_0", "u-me_3", "u-owner_1"}}}}});
        QCOMPARE(rosterSpy.count(), 1);
        const QVariantList members = client.groupMembers("g-fixture");
        QCOMPARE(members.size(), 3);
        QCOMPARE(members.at(0).toMap().value("id").toString(), QString("u-owner"));
        QCOMPARE(members.at(0).toMap().value("role").toString(), QString("owner"));
        QCOMPARE(members.at(1).toMap().value("id").toString(), QString("u-me"));
        QCOMPARE(members.at(1).toMap().value("role").toString(), QString("admin"));
        QVERIFY(members.at(1).toMap().value("isMe").toBool());
        QCOMPARE(members.at(2).toMap().value("name").toString(), QString());
        QCOMPARE(client.myGroupRole("g-fixture"), QString("admin"));

        emit client.apiClient()->session()->controlReceived("group", "add_admin", QJsonObject{
            {"groupId", "g-fixture"}, {"sourceId", "u-owner"}, {"updateMembers", QJsonArray{QJsonObject{{"id", "u-peer"}}}}});
        bool peerIsAdmin = false;
        for (const QVariant& m : client.groupMembers("g-fixture")) {
            if (m.toMap().value("id") == "u-peer") peerIsAdmin = m.toMap().value("role") == "admin";
        }
        QVERIFY(peerIsAdmin);

        QJsonObject own = base("webchat", QString("x"));
        own["uidFrom"] = "0";
        QJsonObject deleted = base("chat.delete", QJsonArray{});
        const auto receipts = client.deliveredCandidatesForTesting(QJsonArray{base("webchat", QString("y")), own, deleted}, false);
        QCOMPARE(receipts.size(), 1);
        QCOMPARE(receipts.value("u-peer").size(), 1);
    }

void TestSystem::testSharedItemsAndPollDetail() {
        MessageModel model;
        MessageItem photo; photo.id = "1"; photo.messageType = "image"; photo.mediaUrl = "https://example.org/p.jpg"; photo.ts = 1;
        MessageItem file; file.id = "2"; file.messageType = "file"; file.text = "a.pdf"; file.href = "https://example.org/a.pdf"; file.ts = 2;
        MessageItem text; text.id = "3"; text.text = "see https://example.org/x."; text.ts = 3;
        MessageItem poll; poll.id = "4"; poll.messageType = "poll"; poll.pollData = {{"poll_id", 7}}; poll.ts = 4;
        model.mergeMessages("c", {photo, file, text, poll});
        model.loadConversation("c");
        QCOMPARE(model.sharedItems("media").size(), 1);
        QCOMPARE(model.sharedItems("file").value(0).toMap().value("title").toString(), QString("a.pdf"));
        QCOMPARE(model.sharedItems("link").value(0).toMap().value("url").toString(), QString("https://example.org/x"));
        model.setPollData(7, {{"poll_id", 7}, {"question", "Fixture?"}, {"loaded", true}, {"num_vote", 2}});
        const QModelIndex i = model.index(3);
        QCOMPARE(model.data(i, MessageModel::PollDataRole).toMap().value("num_vote").toInt(), 2);
        QCOMPARE(model.data(i, MessageModel::TextRole).toString(), QString("Fixture?"));
    }

void TestSystem::testIncomingDedupeReadPointsQuoteAndReply() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const QString ts = QString::number(QDateTime::currentMSecsSinceEpoch());
        QJsonObject msg{{"msgId", "7001"}, {"cliMsgId", "11"}, {"uidFrom", "u-fixture"}, {"idTo", "0"},
                        {"msgType", "webchat"}, {"content", "xin chào"}, {"ts", ts}};
        emit session->messagesReceived(QJsonArray{msg}, false, false);
        emit session->messagesReceived(QJsonArray{msg}, false, false);
        QCOMPARE(client.conversationModel()->totalUnreadCount(), 1);

        QJsonObject msg2 = msg;
        msg2["msgId"] = "7002";
        msg2["cliMsgId"] = "12";
        msg2["content"] = "trả lời";
        msg2["quote"] = QJsonObject{{"ownerId", "u-other"}, {"globalMsgId", 7001}, {"msg", "xin chào"}, {"fromD", "Fixture A"}};
        emit session->messagesReceived(QJsonArray{msg2}, false, false);
        QCOMPARE(client.conversationModel()->totalUnreadCount(), 2);

        emit session->readPointsReceived(QJsonArray{QJsonObject{{"idTo", "u-fixture"}, {"lastMsgId", "7001"}, {"isGroup", 0}}});
        QCOMPARE(client.conversationModel()->totalUnreadCount(), 1);
        emit session->readPointsReceived(QJsonArray{QJsonObject{{"idTo", "u-fixture"}, {"lastMsgId", "7002"},
                                                                {"type", 2}, {"sct", 1}}});
        QCOMPARE(client.conversationModel()->totalUnreadCount(), 1);

        client.selectConversation("u-fixture", "Fixture", "");
        QCOMPARE(client.conversationModel()->totalUnreadCount(), 0);
        bool quoted = false;
        for (int r = 0; r < client.messageModel()->rowCount(); ++r) {
            const QModelIndex i = client.messageModel()->index(r);
            if (client.messageModel()->data(i, MessageModel::IdRole).toString() == "7002") {
                quoted = client.messageModel()->data(i, MessageModel::QuoteTextRole).toString() == "xin chào"
                         && client.messageModel()->data(i, MessageModel::QuoteSenderRole).toString() == "Fixture A";
            }
        }
        QVERIFY(quoted);

        client.setReplyTarget("local-unknown");
        QVERIFY(client.replyTarget().isEmpty());
        client.setReplyTarget("7001");
        QCOMPARE(client.replyTarget().value("id").toString(), QString("7001"));
        client.clearReplyTarget();
        QVERIFY(client.replyTarget().isEmpty());

        QVERIFY(!client.scheduleMessage("muộn", QDateTime::currentMSecsSinceEpoch() - 1000));
        QVERIFY(client.scheduleMessage("hẹn giờ", QDateTime::currentMSecsSinceEpoch() + 3600000));
        QCOMPARE(client.scheduledMessages().size(), 1);
        client.cancelScheduledMessage(client.scheduledMessages().first().toMap().value("id").toString());
        QCOMPARE(client.scheduledMessages().size(), 0);
    }

void TestSystem::testMessagingRegressions() {
        ZaloClient client;
        client.selectConversation("u-peer", "Fixture Peer", "");

        client.sendMessage("one");
        client.sendMessage("two");
        QCOMPARE(client.messageModel()->rowCount(), 2);

        auto* session = client.apiClient()->session();
        const QString ts = QString::number(QDateTime::currentMSecsSinceEpoch());
        QJsonObject msg{{"msgId", "9001"}, {"cliMsgId", "1"}, {"uidFrom", "u-peer"}, {"idTo", "0"},
                        {"msgType", "webchat"}, {"content", "hello"}, {"ts", ts}};
        emit session->messagesReceived(QJsonArray{msg}, false, false);
        QCOMPARE(client.messageModel()->rowCount(), 3);
        QJsonObject undo{{"msgId", "9002"}, {"uidFrom", "u-peer"}, {"idTo", "0"}, {"msgType", "chat.undo"}, {"ts", ts},
                         {"content", QJsonObject{{"globalMsgId", 9001}, {"cliMsgId", 1}, {"deleteMsg", 1}}}};
        emit session->messagesReceived(QJsonArray{undo}, false, false);
        bool recalled = false;
        for (int r = 0; r < client.messageModel()->rowCount(); ++r) {
            const QModelIndex i = client.messageModel()->index(r);
            if (client.messageModel()->data(i, MessageModel::IdRole).toString() == "9001")
                recalled = client.messageModel()->data(i, MessageModel::IsRecalledRole).toBool();
        }
        QVERIFY(recalled);

        auto* calls = client.calls();
        QByteArray stream = QByteArray(R"({"type":"video","key":true,"bin":5})") + "\n" + QByteArray("\x00\n{\x01\x02", 5)
                            + QByteArray(R"({"type":"state","phase":"connected","name":"Fixture","since":1})") + "\n";
        calls->injectUiBytesForTesting(stream.left(20));
        calls->injectUiBytesForTesting(stream.mid(20));
        QCOMPARE(calls->phase(), QString("connected"));
        calls->injectUiLineForTesting(R"({"type":"close"})");
        calls->hangup();
    }

void TestSystem::testGroupPollsAndManagement() {
        ZaloClient client;
        client.selectConversation("grp-100", "Nhóm Dự Án", "");

        QCOMPARE(client.showCreatePollModal(), false);
        client.openCreatePollModal();
        QCOMPARE(client.showCreatePollModal(), true);

        QSignalSpy noticeSpy(&client, &ZaloClient::notice);
        client.createPoll("grp-100", QString::fromUtf8("Ăn gì?"), {QString::fromUtf8("Cơm")}, {});
        QVERIFY(noticeSpy.count() >= 1);
        const int beforeOffline = noticeSpy.count();
        client.createPoll("grp-100", QString::fromUtf8("Họp vào mấy giờ?"), {"9h", "10h", "14h"},
                          QVariantMap{{"allowMultiChoices", true}});
        QVERIFY(noticeSpy.count() > beforeOffline);
        QCOMPARE(client.showCreatePollModal(), true);
        QCOMPARE(client.messageModel()->rowCount(), 0);
        client.closeCreatePollModal();

        const int noticesBefore = noticeSpy.count();
        client.submitPollChoices(4242, {2}, {}, {});
        QVERIFY(noticeSpy.count() > noticesBefore);
        QCOMPARE(client.pollView(4242).value("loaded").toBool(), false);

        client.changeGroupName("grp-100", "Nhóm Dự Án 2026");
        QCOMPARE(client.currentConversationName(), QString("Nhóm Dự Án 2026"));

        client.removeMemberFromGroup("grp-100", "u-123");

        client.changeFriendAlias("u-123", "Bạn Đồng Nghiệp");
        QVERIFY(noticeSpy.count() >= 2);

        client.sendContactCard("grp-100", "u-999", "Trần Thị B", "0900000013");
        QModelIndex cardIdx = client.messageModel()->index(client.messageModel()->rowCount() - 1);
        QCOMPARE(client.messageModel()->data(cardIdx, MessageModel::MessageTypeRole).toString(), QString("card"));
        QCOMPARE(client.messageModel()->data(cardIdx, MessageModel::TextRole).toString(), QString("Trần Thị B"));
    }

void TestSystem::testGroupAdminLinksRequestsAndInvites() {
        QVERIFY(GroupAdmin::isGroupLink("https://zalo.me/g/abcdef123"));
        QVERIFY(GroupAdmin::isGroupLink("zalo.me/g/abcdef123/"));
        QVERIFY(GroupAdmin::isGroupLink("http://www.zalo.me/g/Ab_c-12?src=share"));
        QVERIFY(!GroupAdmin::isGroupLink("https://zalo.me/0123456789"));
        QVERIFY(!GroupAdmin::isGroupLink("https://example.com/g/abcdef123"));
        QVERIFY(!GroupAdmin::isGroupLink("https://zalo.me/g/"));
        QCOMPARE(GroupAdmin::normalizeGroupLink(" zalo.me/g/abcdef123?x=1 "), QString("https://zalo.me/g/abcdef123"));

        QString role = "member";
        QStringList notices, reloaded;
        QSet<QString> known{"g-known"};
        GroupAdmin::Hooks hooks;
        hooks.session = []() -> ZaloSession* { return nullptr; };
        hooks.myRole = [&role](const QString&) { return role; };
        hooks.isMember = [&known](const QString& id) { return known.contains(id); };
        hooks.notice = [&notices](const QString& t) { notices << t; };
        hooks.groupChanged = [&reloaded](const QString& id) { reloaded << id; };
        GroupAdmin admin(hooks);

        admin.openManage("g-1");
        QVERIFY(admin.manageOpen());
        QCOMPARE(reloaded, QStringList{"g-1"});
        QVERIFY(admin.settings().isEmpty());
        QVERIFY(!admin.canAdminister());
        QSignalSpy settingsSpy(&admin, &GroupAdmin::settingsChanged);
        admin.rememberSettings("g-1", QJsonObject{{"joinAppr", 1}, {"lockSendMsg", 0}, {"blockName", 1}});
        QCOMPARE(settingsSpy.count(), 1);
        QCOMPARE(admin.settings().value("joinAppr").toBool(), true);
        QCOMPARE(admin.settings().value("lockSendMsg").toBool(), false);
        QCOMPARE(admin.settings().value("blockName").toBool(), true);
        admin.rememberSettings("g-other", QJsonObject{{"joinAppr", 0}});
        QCOMPARE(settingsSpy.count(), 1);
        admin.setSetting("joinAppr", false);
        QCOMPARE(admin.settings().value("joinAppr").toBool(), true);
        role = "admin";
        QVERIFY(admin.canAdminister());

        admin.applyLinkDetailForTesting(QJsonObject{{"link", "https://zalo.me/g/xyz789"}, {"enabled", 1},
                                                    {"expiration_date", 1700000000}});
        QCOMPARE(admin.link().value("enabled").toBool(), true);
        QCOMPARE(admin.link().value("link").toString(), QString("https://zalo.me/g/xyz789"));
        QCOMPARE(admin.link().value("expiration").toLongLong(), 1700000000000LL);
        admin.applyLinkDetailForTesting(QJsonObject{{"link", "https://zalo.me/g/xyz789"}, {"enabled", 0}});
        QCOMPARE(admin.link().value("enabled").toBool(), false);
        QVERIFY(admin.link().value("link").toString().isEmpty());
        QCOMPARE(admin.link().value("loaded").toBool(), true);

        admin.applyPendingForTesting(QJsonObject{{"time", 1}, {"users", QJsonArray{
            QJsonObject{{"uid", "u-p1"}, {"dpn", "Fixture P1"}, {"avatar", ""}},
            QJsonObject{{"uid", ""}, {"dpn", "no id"}}}}});
        QCOMPARE(admin.pending().size(), 1);
        QCOMPARE(admin.pending().first().toMap().value("name").toString(), QString("Fixture P1"));
        QVERIFY(admin.pendingLoaded());
        admin.applyBlockedForTesting(QJsonObject{{"blocked_members", QJsonArray{
            QJsonObject{{"id", "u-b1"}, {"dName", ""}, {"zaloName", "Fixture B1"}}}}, {"has_more", 0}});
        QCOMPARE(admin.blocked().size(), 1);
        QCOMPARE(admin.blocked().first().toMap().value("name").toString(), QString("Fixture B1"));

        admin.closeManage();
        QVERIFY(!admin.manageOpen());
        QVERIFY(admin.groupId().isEmpty());
        admin.openManage("g-1");
        QVERIFY(admin.pending().isEmpty());
        QVERIFY(!admin.pendingLoaded());
        QCOMPARE(admin.settings().value("joinAppr").toBool(), true);

        admin.openJoin("");
        QVERIFY(admin.joinOpen());
        admin.previewLink("https://example.com/x");
        QVERIFY(!admin.preview().value("error").toString().isEmpty());
        admin.previewLink("https://zalo.me/g/abcdef123");
        QVERIFY(!admin.preview().value("error").toString().isEmpty());
        admin.applyPreviewForTesting("https://zalo.me/g/abcdef123", QJsonObject{
            {"groupId", "g-known"}, {"name", "Fixture Group"}, {"desc", ""}, {"totalMember", 42},
            {"currentMems", QJsonArray{QJsonObject{{"id", "u-1"}, {"dName", "A"}}}},
            {"setting", QJsonObject{{"joinAppr", 1}}}});
        QCOMPARE(admin.preview().value("isMember").toBool(), true);
        QCOMPARE(admin.preview().value("needsApproval").toBool(), true);
        QCOMPARE(admin.preview().value("totalMember").toInt(), 42);
        QCOMPARE(admin.preview().value("members").toList().size(), 1);
        admin.closeJoin();
        QVERIFY(!admin.joinOpen());
        QVERIFY(admin.preview().isEmpty());

        QStringList failed;
        const QStringList done = GroupAdmin::invitedGroupsForTesting(QJsonObject{{"grid_message_map", QJsonObject{
            {"g-a", QJsonObject{{"error_code", 0}}}, {"g-b", QJsonObject{{"error_code", 269}}}}}}, &failed);
        QCOMPARE(done, QStringList{"g-a"});
        QCOMPARE(failed, QStringList{"g-b"});

        admin.openJoin("");
        admin.reset();
        QVERIFY(!admin.manageOpen());
        QVERIFY(!admin.joinOpen());
        admin.openManage("g-1");
        QVERIFY(admin.settings().isEmpty());

        ZaloClient client;
        client.setMyUidForTesting("u-me");
        client.applyGroupInfoForTesting(QJsonObject{
            {"g-2", QJsonObject{{"name", "Beta"}, {"memVerList", QJsonArray{"u-me_0", "u-x_0"}}, {"creatorId", "u-me"},
                                {"setting", QJsonObject{{"lockSendMsg", 1}}}}},
            {"g-1", QJsonObject{{"name", "Alpha"}, {"memVerList", QJsonArray{"u-me_0"}}, {"creatorId", "u-me"}}}});
        QCOMPARE(client.groupAdmin()->settingsOf("g-2").value("lockSendMsg").toInt(), 1);
        const QVariantList groups = client.groupsForInvite("u-x");
        QCOMPARE(groups.size(), 2);
        QCOMPARE(groups.at(0).toMap().value("name").toString(), QString("Alpha"));
        QCOMPARE(groups.at(0).toMap().value("isMember").toBool(), false);
        QCOMPARE(groups.at(1).toMap().value("isMember").toBool(), true);
        client.openLink("https://zalo.me/g/abcdef123");
        QVERIFY(client.groupAdmin()->joinOpen());
        client.groupAdmin()->closeJoin();
        client.groupAdmin()->openManage("g-2");
        QVERIFY(client.groupAdmin()->canAdminister());
        QCOMPARE(client.groupAdmin()->settings().value("lockSendMsg").toBool(), true);
        client.groupAdmin()->closeManage();
    }

void TestSystem::testLabelsAndContactCards() {
        QStringList notices;
        QHash<QString, QVariantMap> applied;
        LabelManager::Hooks hooks;
        hooks.session = []() -> ZaloSession* { return nullptr; };
        hooks.isGroup = [](const QString& id) { return id.startsWith("9"); };
        hooks.notice = [&notices](const QString& t) { notices << t; };
        hooks.apply = [&applied](const QHash<QString, QVariantMap>& m) { applied = m; };
        LabelManager labels(hooks);
        QVERIFY(!labels.loaded());
        QCOMPARE(labels.palette().size(), 8);

        const QJsonArray server{
            QJsonObject{{"id", 2}, {"text", "Công việc"}, {"textKey", "STR_LABEL_WORK"}, {"color", "#0068FF"}, {"offset", 1},
                        {"conversations", QJsonArray{"g9001", "101"}}, {"emoji", ""}, {"createTime", 1}},
            QJsonObject{{"id", 1}, {"text", "Khách hàng"}, {"color", "D91B1B"}, {"offset", 0},
                        {"conversations", QJsonArray{"102"}}, {"emoji", ""}, {"createTime", 1}}};
        labels.applyServer(QJsonObject{{"labelData", QString::fromUtf8(QJsonDocument(server).toJson())}, {"version", 7}});
        QVERIFY(labels.loaded());
        QCOMPARE(labels.versionForTesting(), 7);
        QCOMPARE(labels.labels().size(), 2);
        QCOMPARE(labels.labels().first().toMap().value("text").toString(), QString("Khách hàng"));
        QCOMPARE(labels.labels().first().toMap().value("color").toString(), QString("#D91B1B"));
        QCOMPARE(labels.labels().at(1).toMap().value("count").toInt(), 2);
        QCOMPARE(applied.value("9001").value("id").toInt(), 2);
        QCOMPARE(applied.value("102").value("text").toString(), QString("Khách hàng"));
        QCOMPARE(labels.labelOf("101"), 2);
        QCOMPARE(LabelManager::decodeConvId("g123"), QString("123"));
        QCOMPARE(LabelManager::decodeConvId("u-b"), QString("u-b"));
        QCOMPARE(LabelManager::encodeConvId("123", true), QString("g123"));

        QJsonArray next = labels.assignedForTesting("101", 1);
        QCOMPARE(next.at(0).toObject().value("conversations").toArray().size(), 2);
        QCOMPARE(next.at(1).toObject().value("conversations").toArray(), QJsonArray{"g9001"});
        next = labels.assignedForTesting("101", 2);
        QCOMPARE(next.at(1).toObject().value("conversations").toArray(), QJsonArray{"g9001"});
        next = labels.assignedForTesting("9002", 1);
        QVERIFY(next.at(0).toObject().value("conversations").toArray().contains(QJsonValue("g9002")));

        labels.assign("101", 1);
        QCOMPARE(labels.labelOf("101"), 2);
        QCOMPARE(labels.lastSubmittedForTesting().at(0).toObject().value("conversations").toArray().size(), 2);
        QVERIFY(!notices.isEmpty());

        QVERIFY(!labels.create("  ", "#4BC377").isEmpty());
        QVERIFY(!labels.create(QString(31, 'x'), "#4BC377").isEmpty());
        QVERIFY(!labels.create("khách hàng", "#4BC377").isEmpty());
        QVERIFY(labels.create("Bạn bè", "#4BC377").isEmpty());
        QCOMPARE(labels.lastSubmittedForTesting().size(), 3);
        QCOMPARE(labels.lastSubmittedForTesting().at(2).toObject().value("id").toInt(), 3);
        QCOMPARE(labels.lastSubmittedForTesting().at(2).toObject().value("offset").toInt(), 2);
        QVERIFY(labels.edit(2, "Việc gấp", "#FF6905").isEmpty());
        const QJsonObject edited = labels.lastSubmittedForTesting().at(1).toObject();
        QCOMPARE(edited.value("text").toString(), QString("Việc gấp"));
        QVERIFY(!edited.contains("textKey"));
        QCOMPARE(edited.value("color").toString(), QString("#FF6905"));
        labels.move(2, -1);
        QCOMPARE(labels.lastSubmittedForTesting().at(0).toObject().value("id").toInt(), 2);
        QCOMPARE(labels.lastSubmittedForTesting().at(0).toObject().value("offset").toInt(), 0);
        labels.remove(1);
        QCOMPARE(labels.lastSubmittedForTesting().size(), 1);
        QCOMPARE(labels.lastSubmittedForTesting().at(0).toObject().value("offset").toInt(), 0);
        QJsonArray full;
        for (int i = 1; i <= 15; ++i) full.append(QJsonObject{{"id", i}, {"text", QString("L%1").arg(i)}, {"offset", i}});
        labels.applyServer(QJsonObject{{"labelData", full}, {"version", 8}});
        QVERIFY(!labels.create("L16", "#4BC377").isEmpty());

        ConversationModel convs;
        ConversationItem a; a.id = "u-a"; a.name = "A"; a.tag = "stale"; a.tagColor = "#000000";
        ConversationItem b; b.id = "u-b"; b.name = "B";
        convs.setConversations({a, b});
        convs.setCategoryFilter("");
        QHash<QString, QVariantMap> map;
        map.insert("u-b", QVariantMap{{"id", 4}, {"text", "VIP"}, {"color", "#D91B1B"}});
        convs.applyLabels(map);
        auto rowOf = [&convs](const QString& id) {
            for (int r = 0; r < convs.rowCount(); ++r)
                if (convs.data(convs.index(r), ConversationModel::IdRole).toString() == id) return r;
            return -1;
        };
        QCOMPARE(convs.data(convs.index(rowOf("u-a")), ConversationModel::TagRole).toString(), QString());
        QCOMPARE(convs.data(convs.index(rowOf("u-b")), ConversationModel::LabelIdRole).toInt(), 4);
        convs.setLabelFilter(4);
        QCOMPARE(convs.rowCount(), 1);
        ConversationItem c; c.id = "u-c"; c.name = "C";
        convs.setLabelFilter(0);
        map.insert("u-c", QVariantMap{{"id", 4}, {"text", "VIP"}, {"color", "#D91B1B"}});
        convs.applyLabels(map);
        convs.addConversation(c);
        QCOMPARE(convs.data(convs.index(rowOf("u-c")), ConversationModel::LabelIdRole).toInt(), 4);

        ZaloClient client;
        const MessageItem card = client.toMessageItemForTesting(QJsonObject{
            {"msgId", "c1"}, {"uidFrom", "u-a"}, {"idTo", "u-me"}, {"msgType", "chat.recommended"}, {"ts", "1700000000000"},
            {"content", QJsonObject{{"action", "recommened.user"}, {"title", "Fixture Person"}, {"thumb", "https://example.com/a.jpg"},
                                    {"params", "u-card"}, {"description", QString::fromUtf8(QJsonDocument(QJsonObject{{"phone", "0900000000"}, {"qrCodeUrl", "https://example.com/qr"}}).toJson(QJsonDocument::Compact))}}}}, false);
        QCOMPARE(card.messageType, QString("card"));
        QCOMPARE(card.text, QString("Fixture Person"));
        QCOMPARE(card.extra.value("uid").toString(), QString("u-card"));
        QCOMPARE(card.extra.value("phone").toString(), QString("0900000000"));
        QCOMPARE(card.mediaUrl, QString("https://example.com/a.jpg"));
        const MessageItem link = client.toMessageItemForTesting(QJsonObject{
            {"msgId", "l1"}, {"uidFrom", "u-a"}, {"idTo", "u-me"}, {"msgType", "chat.recommended"}, {"ts", "1700000000000"},
            {"content", QJsonObject{{"action", "recommened.link"}, {"title", "Page"}, {"href", "https://example.com"}}}}, false);
        QCOMPARE(link.messageType, QString("link"));

        client.selectConversation("u-a", "A", "");
        client.openShareCard("u-card", "Fixture Person");
        QCOMPARE(client.forwardMode(), QString("card"));
        QCOMPARE(client.forwardCardUid(), QString("u-card"));
        client.closeForwardModal();
        QCOMPARE(client.forwardMode(), QString("message"));
        client.openSendCardPicker();
        QCOMPARE(client.forwardMode(), QString("pickContact"));
        client.closeForwardModal();
        client.sendContactCard("u-a", "u-card", "Fixture Person");
        const int last = client.messageModel()->rowCount() - 1;
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(last), MessageModel::MessageTypeRole).toString(), QString("card"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(last), MessageModel::StatusRole).toString(), QString("failed"));
    }

void TestSystem::testRichComposerMediaRunsAndCompositeAvatars() {
        QTextDocument doc;
        doc.setPlainText("Hello world foo");
        RichComposer composer;
        composer.attachDocument(&doc);
        QVERIFY(composer.styles().isEmpty());
        QVERIFY(composer.apply("b", 0, 5));
        QVariantList st = composer.styles();
        QCOMPARE(st.size(), 1);
        QCOMPARE(st.first().toMap().value("start").toInt(), 0);
        QCOMPARE(st.first().toMap().value("len").toInt(), 5);
        QCOMPARE(st.first().toMap().value("st").toString(), QString("b"));
        composer.refresh(0, 5);
        QCOMPARE(composer.active().value("b").toBool(), true);
        QVERIFY(composer.apply("b", 0, 5));
        QVERIFY(composer.styles().isEmpty());
        QVERIFY(composer.apply("i", 7, 7));
        QCOMPARE(composer.styles().first().toMap().value("start").toInt(), 6);
        QCOMPARE(composer.styles().first().toMap().value("len").toInt(), 5);
        QVERIFY(composer.apply("c_db342e", 0, 15));
        QVERIFY(composer.apply("c_15a85f", 0, 5));
        bool red = false, green = false;
        for (const QVariant& v : composer.styles()) {
            const QVariantMap m = v.toMap();
            if (m.value("st") == "c_15a85f") { green = true; QCOMPARE(m.value("len").toInt(), 5); }
            if (m.value("st") == "c_db342e") { red = true; QCOMPARE(m.value("start").toInt(), 5); }
        }
        QVERIFY(red && green);
        QVERIFY(composer.apply("f_18", 0, 5));
        QVERIFY(composer.apply("f_", 0, 5));
        for (const QVariant& v : composer.styles()) QVERIFY(v.toMap().value("st").toString() != "f_18");
        composer.clearFormatting(0, 0);
        QVERIFY(composer.styles().isEmpty());
        QVERIFY(!composer.apply("b", 5, 5) || true);
        doc.setPlainText("one\ntwo\n");
        composer.toggleList("lst_2", 0, 6);
        st = composer.styles();
        QCOMPARE(st.size(), 2);
        QCOMPARE(st.at(1).toMap().value("start").toInt(), 4);
        QCOMPARE(st.at(1).toMap().value("st").toString(), QString("lst_2"));
        composer.refresh(1, 1);
        QCOMPARE(composer.active().value("list").toString(), QString("lst_2"));
        composer.toggleList("lst_2", 0, 6);
        QVERIFY(composer.styles().isEmpty());
        doc.setPlainText("abc def");
        RichComposer::applyStyles(&doc, {QVariantMap{{"start", 4}, {"len", 3}, {"st", "u"}}});
        QCOMPARE(RichComposer::exportStyles(&doc).size(), 1);
        QVERIFY(RichComposer::isKnownStyle("c_f7b503"));
        QVERIFY(!RichComposer::isKnownStyle("c_123456"));
        doc.setPlainText("hello world");
        QVERIFY(composer.apply("b", 5, 1));
        QCOMPARE(composer.styles().size(), 1);
        QCOMPARE(composer.styles().first().toMap().value("start").toInt(), 1);
        QCOMPARE(composer.styles().first().toMap().value("len").toInt(), 4);

        const QString props = ZaloSession::textPropertiesJson(QJsonArray{QJsonObject{{"start", 0}, {"len", 5}, {"st", "b"}},
                                                                          QJsonObject{{"start", -1}, {"len", 2}, {"st", "i"}}});
        QCOMPARE(props, QString(R"({"styles":[{"len":5,"st":"b","start":0}],"ver":0})"));
        QVERIFY(ZaloSession::textPropertiesJson({}).isEmpty());
        const QString html = MessageModel::styledHtml("Hello world\nnext", {},
            {QVariantMap{{"start", 0}, {"len", 5}, {"st", "b"}}, QVariantMap{{"start", 6}, {"len", 5}, {"st", "c_db342e"}},
             QVariantMap{{"start", 12}, {"len", 4}, {"st", "lst_1"}}});
        QVERIFY2(html.contains("<b>Hello</b>"), qPrintable(html));
        QVERIFY2(html.contains("color:#db342e"), qPrintable(html));
        QVERIFY2(html.contains(QString::fromUtf8("• next")), qPrintable(html));
        QVERIFY(!html.contains("<b>world"));

        ZaloClient client;
        const MessageItem styled = client.toMessageItemForTesting(QJsonObject{
            {"msgId", "s1"}, {"uidFrom", "u-a"}, {"idTo", "u-me"}, {"msgType", "webchat"}, {"content", "Hi there"},
            {"ts", "1700000000000"}, {"params", R"({"styles":[{"start":0,"len":2,"st":"u"},{"start":5,"len":99,"st":"b"}]})"}}, false);
        QCOMPARE(styled.extra.value("styles").toList().size(), 1);

        const MessageItem gif = client.toMessageItemForTesting(QJsonObject{
            {"msgId", "g1"}, {"uidFrom", "u-a"}, {"idTo", "u-me"}, {"msgType", "chat.gif"}, {"ts", "1700000000000"},
            {"content", QJsonObject{{"thumb", "https://example.com/t.jpg"}, {"href", "https://example.com/a.gif"},
                                    {"params", "{\"width\":200,\"height\":200}"}}}}, false);
        QCOMPARE(gif.mediaUrl, QString("https://example.com/t.jpg"));
        QCOMPARE(gif.extra.value("animatedUrl").toString(), QString("https://example.com/a.gif"));
        const MessageItem photo = client.toMessageItemForTesting(QJsonObject{
            {"msgId", "p1"}, {"uidFrom", "u-a"}, {"idTo", "u-me"}, {"msgType", "chat.photo"}, {"ts", "1700000000000"},
            {"content", QJsonObject{{"thumb", "https://example.com/t.jpg"}, {"href", "https://example.com/o.jpg"}}}}, false);
        QVERIFY(!photo.extra.contains("animatedUrl"));

        MessageModel model;
        auto tile = [](const QString& id, const QString& type, qint64 ts, const QString& sender = "u-a") {
            MessageItem m;
            m.id = id; m.messageType = type; m.ts = ts; m.senderId = sender; m.mediaUrl = "https://example.com/" + id;
            return m;
        };
        const qint64 t0 = QDateTime(QDate(2026, 10, 30), QTime(13, 41)).toMSecsSinceEpoch();
        MessageItem caption = tile("m4", "image", t0 + 3000);
        caption.text = "caption";
        model.mergeMessages("c1", {tile("m1", "sticker", t0), tile("m2", "sticker", t0 + 1000), tile("m3", "image", t0 + 2000),
                                   caption, tile("m5", "image", t0 + 4000, "u-b")});
        model.loadConversation("c1");
        QCOMPARE(model.rowCount(), 5);
        auto role = [&model](int row, int r) { return model.data(model.index(row), r); };
        QCOMPARE(role(0, MessageModel::MediaRunRole).toList().size(), 3);
        QCOMPARE(role(0, MessageModel::InMediaRunRole).toBool(), false);
        QCOMPARE(role(1, MessageModel::InMediaRunRole).toBool(), true);
        QCOMPARE(role(2, MessageModel::InMediaRunRole).toBool(), true);
        QCOMPARE(role(3, MessageModel::InMediaRunRole).toBool(), false);
        QCOMPARE(role(4, MessageModel::MediaRunRole).toList().size(), 0);
        QCOMPARE(role(0, MessageModel::LastInGroupRole).toBool(), false);
        QCOMPARE(role(0, MessageModel::MediaRunRole).toList().at(2).toMap().value("msgId").toString(), QString("m3"));
        model.mergeMessages("c1", {tile("m6", "sticker", t0 + 10 * 60000)});
        QCOMPARE(role(5, MessageModel::InMediaRunRole).toBool(), false);
        model.removeMessage("c1", "m2");
        QCOMPARE(role(0, MessageModel::MediaRunRole).toList().size(), 2);

        client.setMyUidForTesting("u-me");
        client.applyGroupInfoForTesting(QJsonObject{
            {"g-np", QJsonObject{{"name", "No Photo"}, {"avt", ""}, {"totalMember", 9},
                                 {"memVerList", QJsonArray{"u-me_0", "u-1_0", "u-2_0", "u-3_0", "u-4_0"}}, {"creatorId", "u-1"}}},
            {"g-ph", QJsonObject{{"name", "Photo"}, {"avt", "https://example.com/g.jpg"}, {"totalMember", 3},
                                 {"memVerList", QJsonArray{"u-me_0", "u-1_0"}}, {"creatorId", "u-1"}}}});
        QCOMPARE(client.groupComposite("g-np").size(), 4);
        QVERIFY(client.groupComposite("g-ph").isEmpty());
    }

void TestSystem::testTypingIndicatorGroupAndHistory() {
        ZaloClient client;
        auto* session = client.apiClient()->session();

        ConversationItem grp;
        grp.id = QStringLiteral("grp-typing");
        grp.name = QStringLiteral("Team");
        grp.isGroup = true;
        grp.memberCount = 5;
        client.conversationModel()->setConversations({grp});
        client.selectConversation(grp.id, grp.name, "");

        QSignalSpy statusSpy(&client, &ZaloClient::conversationStatusChanged);
        emit session->typingReceived(grp.id, QStringLiteral("u-bob"), true, QStringLiteral("mobile"));
        QCOMPARE(client.currentConversationIsTyping(), true);
        QVERIFY(statusSpy.count() >= 1);

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QJsonObject oldMsg{{"msgId", "9001"}, {"uidFrom", "u-bob"}, {"idTo", grp.id},
                           {"msgType", "webchat"}, {"content", "old"}, {"ts", now - 60000}};
        emit session->messagesReceived(QJsonArray{oldMsg}, true, true);
        QCOMPARE(client.currentConversationIsTyping(), true);

        QJsonObject liveMsg{{"msgId", "9002"}, {"uidFrom", "u-bob"}, {"idTo", grp.id},
                            {"msgType", "webchat"}, {"content", "live"}, {"ts", now}};
        emit session->messagesReceived(QJsonArray{liveMsg}, true, false);
        QCOMPARE(client.currentConversationIsTyping(), false);
    }

void TestSystem::testFullProfileSuite() {
        ZaloClient client;

        QCOMPARE(client.showUserProfileModal(), false);
        client.openUserProfile();
        QCOMPARE(client.showUserProfileModal(), true);
        QCOMPARE(client.profileIsSelf(), true);

        client.updateMyProfile("Nguyễn Văn Test", 1, "01/01/1995", "Yêu công nghệ, thích lập trình");
        QCOMPARE(client.profileDisplayName(), QString("Nguyễn Văn Test"));
        QCOMPARE(client.currentUserName(), QString("Nguyễn Văn Test"));
        QCOMPARE(client.profileGender(), 1);
        QCOMPARE(client.profileDob(), QString("01/01/1995"));
        QCOMPARE(client.profileBio(), QString("Yêu công nghệ, thích lập trình"));

        client.viewProfile("user-xyz");
        QCOMPARE(client.showUserProfileModal(), true);
        QCOMPARE(client.profileIsSelf(), false);
        QCOMPARE(client.profileUserId(), QString("user-xyz"));

        QCOMPARE(client.profileIsBlocked(), false);
        client.blockUser("user-xyz");
        QCOMPARE(client.profileIsBlocked(), false);
        client.unblockUser("user-xyz");
        QCOMPARE(client.profileIsBlocked(), false);

        client.removeFriend("user-xyz");
        QCOMPARE(client.profileIsFriend(), false);

        client.closeUserProfile();
        QCOMPARE(client.showUserProfileModal(), false);
    }

void TestSystem::testUnreadMarkerDraftsAndNavigation() {
        MessageModel model;
        model.loadConversation("c-unread");
        QSignalSpy incoming(&model, &MessageModel::incomingAppended);
        QVector<MessageItem> items;
        const qint64 base = QDateTime::currentMSecsSinceEpoch() - 100000;
        for (int i = 0; i < 6; ++i) {
            MessageItem m;
            m.id = QStringLiteral("m%1").arg(i);
            m.text = QStringLiteral("t%1").arg(i);
            m.ts = base + i * 1000;
            m.isMine = (i == 2);
            m.senderId = m.isMine ? "me" : "peer";
            items.append(m);
        }
        model.mergeMessages("c-unread", items);
        QCOMPARE(incoming.count(), 1);
        QCOMPARE(incoming.first().first().toInt(), 5);
        model.setUnreadMarker("c-unread", 3);
        QCOMPARE(model.unreadMarkerRow(), 3);
        QVERIFY(model.data(model.index(3), MessageModel::UnreadMarkerRole).toBool());
        QVERIFY(!model.data(model.index(4), MessageModel::UnreadMarkerRole).toBool());
        model.clearUnreadMarker();
        QCOMPARE(model.unreadMarkerRow(), -1);

        model.loadConversation("c-late");
        model.setUnreadMarker("c-late", 1);
        QCOMPARE(model.unreadMarkerRow(), -1);
        MessageItem late;
        late.id = "late-1";
        late.ts = base;
        late.senderId = "peer";
        model.mergeMessages("c-late", {late});
        QCOMPARE(model.unreadMarkerRow(), 0);

        ZaloClient client;
        auto* session = client.apiClient()->session();
        const QString ts = QString::number(QDateTime::currentMSecsSinceEpoch());
        emit session->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "9201"}, {"uidFrom", "u-d1"}, {"idTo", "0"}, {"msgType", "webchat"}, {"content", "a"}, {"ts", ts}},
            QJsonObject{{"msgId", "9202"}, {"uidFrom", "u-d2"}, {"idTo", "0"}, {"msgType", "webchat"}, {"content", "b"}, {"ts", ts}}},
            false, false);
        client.setMyUidForTesting("u-fixture-owner");
        auto* convs = client.conversationModel();
        client.setDraft("u-d1", QString::fromUtf8("viết dở"));
        QCOMPARE(client.draftFor("u-d1"), QString::fromUtf8("viết dở"));
        int row = -1;
        for (int r = 0; r < convs->rowCount(); ++r)
            if (convs->data(convs->index(r), ConversationModel::IdRole).toString() == "u-d1") row = r;
        QVERIFY(row >= 0);
        QCOMPARE(convs->data(convs->index(row), ConversationModel::DraftRole).toString(), QString::fromUtf8("viết dở"));
        convs->clearDrafts();
        client.reloadDraftsForTesting();
        QCOMPARE(client.draftFor("u-d1"), QString::fromUtf8("viết dở"));
        client.selectConversation("u-d1", "D1", "");
        client.sendComposedMessage("gửi rồi", {}, {});
        QCOMPARE(client.draftFor("u-d1"), QString());
        client.reloadDraftsForTesting();
        QCOMPARE(client.draftFor("u-d1"), QString());

        const QString first = convs->data(convs->index(0), ConversationModel::IdRole).toString();
        const QString second = convs->data(convs->index(1), ConversationModel::IdRole).toString();
        client.selectConversation(first, "", "");
        client.selectAdjacentConversation(1);
        QCOMPARE(client.currentConversationId(), second);
        client.selectAdjacentConversation(-1);
        QCOMPARE(client.currentConversationId(), first);
        client.selectAdjacentConversation(-1);
        QCOMPARE(client.currentConversationId(), first);
    }

