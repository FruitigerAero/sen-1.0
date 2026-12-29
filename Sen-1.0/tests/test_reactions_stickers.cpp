#include "test_system.h"

void TestSystem::testUnreadReactionsOnOwnMessages() {
        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-rx-owner");
            owner.clearCache();
        }
        ZaloClient client;
        client.openOfflineCacheForTesting("u-rx-owner");
        client.setMyUidForTesting("u-rx-owner");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        emit client.apiClient()->session()->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "9901"}, {"cliMsgId", "9901"}, {"uidFrom", "0"}, {"idTo", "u-rx-peer"},
                        {"msgType", "webchat"}, {"content", "fixture own words"}, {"ts", QString::number(now - 5000)}},
            QJsonObject{{"msgId", "9902"}, {"cliMsgId", "9902"}, {"uidFrom", "u-rx-peer"}, {"idTo", "u-rx-owner"},
                        {"msgType", "webchat"}, {"content", "fixture peer words"}, {"ts", QString::number(now - 4000)}}},
            false, false);
        auto react = [now](const QString& target, const QString& icon, int rType, const QString& eventId) {
            return QJsonObject{{"uidFrom", "u-rx-peer"}, {"idTo", "u-rx-owner"}, {"msgId", eventId},
                               {"ts", QString::number(now)},
                               {"content", QJsonObject{{"rIcon", icon}, {"rType", rType},
                                                       {"rMsg", QJsonArray{QJsonObject{{"gMsgID", target}}}}}}};
        };
        client.selectConversation("u-rx-peer", QString(), QString());
        QCOMPARE(client.currentUnreadReactionCount(), 0);

        client.handleReactionsForTesting(QJsonArray{react("9901", "/-heart", 5, "ev-1"),
                                                    react("9902", "/-heart", 5, "ev-2")}, false, true);
        QCOMPARE(client.currentUnreadReactionCount(), 1);
        QCOMPARE(client.nextUnreadReactionMsgId(), QStringLiteral("9901"));
        QVERIFY(!client.currentUnreadReactionIcon().isEmpty());

        client.handleReactionsForTesting(QJsonArray{react("9901", "/-heart", 5, "ev-1")}, false, false);
        client.handleReactionsForTesting(QJsonArray{react("9901", "/-strong", 3, "ev-3")}, false, false);
        QCOMPARE(client.currentUnreadReactionCount(), 1);

        client.handleReactionsForTesting(QJsonArray{react("9901", "", -1, "ev-4")}, false, true);
        QCOMPARE(client.currentUnreadReactionCount(), 0);

        client.handleReactionsForTesting(QJsonArray{react("9901", "/-heart", 5, "ev-5")}, false, false);
        QCOMPARE(client.currentUnreadReactionCount(), 1);
        client.markReactionsSeen("9901");
        QCOMPARE(client.currentUnreadReactionCount(), 0);
        QVERIFY(client.offlineStore()->unreadReactionsOf("u-rx-peer").isEmpty());

        client.handleReactionsForTesting(QJsonArray{react("9901", "/-heart", 5, "ev-6")}, false, false);
        QCOMPARE(client.currentUnreadReactionCount(), 1);
        QCOMPARE(client.offlineStore()->messageText("9901"), QStringLiteral("fixture own words"));
        client.markReactionsSeen("9901");

        QJsonObject cliReact{
            {"uidFrom", "u-rx-peer"}, {"idTo", "u-rx-owner"}, {"msgId", "ev-cli-1"}, {"ts", QString::number(now)},
            {"content", QJsonObject{{"rIcon", "/-strong"}, {"rType", 3},
                                    {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "0"}, {"cMsgID", "9901"}}}}}}
        };
        client.handleReactionsForTesting(QJsonArray{cliReact}, false, true);
        QCOMPARE(client.currentUnreadReactionCount(), 1);
        QCOMPARE(client.nextUnreadReactionMsgId(), QStringLiteral("9901"));
        QCOMPARE(client.notificationsForTesting()->shownForTesting(QStringLiteral("reaction:u-rx-peer:9901")), 2);
        client.markReactionsSeen("9901");

        client.handleReactionsForTesting(QJsonArray{react("8456208657318", ":>", 0, "ev-uncached-1")}, false, true);
        QCOMPARE(client.currentUnreadReactionCount(), 1);
        QCOMPARE(client.nextUnreadReactionMsgId(), QStringLiteral("8456208657318"));
        QCOMPARE(client.notificationsForTesting()->shownForTesting(QStringLiteral("reaction:u-rx-peer:8456208657318")), 1);
        client.markReactionsSeen("8456208657318");

        client.handleReactionsForTesting(QJsonArray{react("9901", "/-heart", 5, "ev-7")}, false, false);
        client.offlineStore()->deleteMessage("9901");
        QVERIFY(client.offlineStore()->unreadReactionsOf("u-rx-peer").isEmpty());
        QVERIFY(client.offlineStore()->messageText("9901").isEmpty());
    }

void TestSystem::testReactionRemovalNotRevivedByReplay() {
        ZaloClient client;
        client.setMyUidForTesting("u-me");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto frame = [now](const QString& from, const QString& icon, int rType, const QString& eventId, qint64 ts) {
            return QJsonObject{{"uidFrom", from}, {"idTo", "g-rr"}, {"msgId", eventId}, {"ts", QString::number(ts)},
                               {"content", QJsonObject{{"rIcon", icon}, {"rType", rType},
                                                       {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "m-rr"}}}}}}};
        };
        const QJsonObject addOld = frame("u-a", "/-heart", 5, "ev-old", now - 3000);
        client.handleReactionsForTesting(QJsonArray{addOld}, true);
        QCOMPARE(client.reactionDetails("m-rr").value("total").toInt(), 1);

        client.handleReactionsForTesting(QJsonArray{frame("u-a", "", -1, "ev-undo", now - 2000)}, true);
        QCOMPARE(client.reactionDetails("m-rr").value("total").toInt(), 0);

        client.handleReactionsForTesting(QJsonArray{addOld}, true);
        QCOMPARE(client.reactionDetails("m-rr").value("total").toInt(), 0);

        client.handleReactionsForTesting(QJsonArray{frame("u-a", "/-strong", 3, "ev-new", now - 1000)}, true);
        QCOMPARE(client.reactionDetails("m-rr").value("total").toInt(), 1);
    }

void TestSystem::testReactionDetails() {
        ZaloClient client;
        client.setMyUidForTesting("u-me");
        auto react = [](const QString& from, const QString& icon, int rType) {
            return QJsonObject{{"uidFrom", from}, {"idTo", "g-r"},
                               {"content", QJsonObject{{"rIcon", icon}, {"rType", rType},
                                                       {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "m-r1"}}}}}}};
        };
        QVERIFY(!client.reactionDetails("m-r1").value("known").toBool());
        client.handleReactionsForTesting(QJsonArray{react("u-a", "/-heart", 5), react("u-b", "/-strong", 3),
                                                    react("u-c", "/-strong", 3), react("0", "/-heart", 5)}, true);
        QVariantMap d = client.reactionDetails("m-r1");
        QVERIFY(d.value("known").toBool());
        QCOMPARE(d.value("total").toInt(), 4);
        const QVariantList groups = d.value("groups").toList();
        QCOMPARE(groups.size(), 2);
        QCOMPARE(groups.at(0).toMap().value("count").toInt(), 2);
        const QVariantList people = d.value("people").toList();
        QCOMPARE(people.size(), 4);
        QVERIFY(people.first().toMap().value("isMe").toBool());
        QCOMPARE(people.first().toMap().value("emoji").toString(), QString::fromUtf8("❤️"));
        client.handleReactionsForTesting(QJsonArray{react("u-b", "", -1)}, true);
        d = client.reactionDetails("m-r1");
        QCOMPARE(d.value("total").toInt(), 3);
        QCOMPARE(d.value("groups").toList().size(), 2);
    }

void TestSystem::testReactionHistoryPersists() {
        {
            ZaloOfflineStore store;
            store.bindOwner("u-react-owner");
            store.clearCache();
            store.bindOwner("u-react-owner");
            ConversationItem conv; conv.id = "u-react-peer"; conv.name = "Fixture"; conv.lastTs = 1000;
            QVERIFY(store.saveConversation(conv));
            MessageItem m; m.id = "7001"; m.text = "old"; m.ts = 1000; m.senderId = "u-react-peer";
            QVERIFY(store.saveMessage("u-react-peer", m));
            QVERIFY(store.addReactionEvent("7001", "u-a", "/-heart", "ev-1", 1000));
            QVERIFY(!store.addReactionEvent("7001", "u-a", "/-heart", "ev-1", 1000));
            QVERIFY(store.setMessageReaction("7001", QString::fromUtf8("❤️")));
            QVERIFY(store.saveMessage("u-react-peer", m));
            QCOMPARE(store.loadMessages("u-react-peer").first().reaction, QString::fromUtf8("❤️"));
            QCOMPARE(store.reactionEventsOf("7001").size(), 1);
            QCOMPARE(store.reactionEventsOf("7001").first().icon, QString("/-heart"));
            QVERIFY(store.reactedMessageIds().contains("7001"));
            QVERIFY(store.clearReactions("7001", "u-a"));
            QVERIFY(store.reactionEventsOf("7001").isEmpty());
        }
        {
            ZaloClient client;
            QVERIFY(client.openOfflineCacheForTesting("u-react-owner"));
            client.setMyUidForTesting("u-react-owner");
            client.handleReactionsForTesting(QJsonArray{QJsonObject{{"uidFrom", "u-react-peer"}, {"idTo", "0"},
                {"content", QJsonObject{{"rIcon", "/-strong"}, {"rType", 3}, {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "7001"}}}}}}}}, false);
        }
        {
            ZaloOfflineStore store;
            store.bindOwner("u-react-owner");
            QCOMPARE(store.loadMessages("u-react-peer").first().reaction, QString::fromUtf8("👍"));
            ZaloClient client;
            QVERIFY(client.openOfflineCacheForTesting("u-react-owner"));
            const QVariantMap d = client.reactionDetails("7001");
            QVERIFY(d.value("known").toBool());
            QCOMPARE(d.value("people").toList().first().toMap().value("uid").toString(), QString("u-react-peer"));
            store.clearCache();
        }
    }

void TestSystem::testStickerStore() {
        QVariantMap a = StickerStore::describe(QJsonObject{{"id", 11}, {"cateId", 5}, {"type", 7}, {"ext", 2},
            {"stickerUrl", "https://example.com/s.png"}, {"stickerSpriteUrl", "https://example.com/s.webp"}, {"totalFrames", 1}});
        QCOMPARE(a.value("animatedUrl").toString(), QString("https://example.com/s.webp"));
        QCOMPARE(a.value("url").toString(), QString("https://example.com/s.png"));
        QVariantMap b = StickerStore::describe(QJsonObject{{"id", 12}, {"cateId", 5}, {"ext", 0}, {"totalFrames", 16},
            {"duration", 80}, {"stickerUrl", "https://example.com/t.png"}, {"stickerSpriteUrl", "https://example.com/t-sprite.png"},
            {"stickerWebpUrl", QJsonValue::Null}});
        QCOMPARE(b.value("spriteUrl").toString(), QString("https://example.com/t-sprite.png"));
        QCOMPARE(b.value("frames").toInt(), 16);
        QCOMPARE(b.value("duration").toInt(), 80);
        QVERIFY(b.value("animatedUrl").toString().isEmpty());
        QVariantMap c = StickerStore::describe(QJsonObject{{"id", 13}, {"stickerUrl", "https://example.com/u.png"},
            {"stickerWebpUrl", "https://example.com/u.webp"}, {"totalFrames", 10}, {"stickerSpriteUrl", "https://example.com/u-sprite.png"}});
        QCOMPARE(c.value("animatedUrl").toString(), QString("https://example.com/u.webp"));
        QVERIFY(c.value("spriteUrl").toString().isEmpty());
        QVERIFY(StickerStore::describe(QJsonObject{{"id", 0}}).isEmpty());
        QCOMPARE(StickerStore::stickerArray(QJsonObject{{"stickers", QJsonArray{1, 2}}}).size(), 2);

        QTemporaryDir dir;
        QString sent;
        StickerStore::Hooks hooks;
        hooks.session = []() -> ZaloSession* { return nullptr; };
        hooks.send = [&sent](qint64 id, qint64 cate, int type) { sent = QString("%1/%2/%3").arg(id).arg(cate).arg(type); };
        hooks.account = []() { return QString("u-sticker-fixture"); };
        QSettings().remove("stickers/recent/u-sticker-fixture");
        {
            StickerStore store(hooks);
            store.setCacheFile(dir.filePath("info.json"));
            store.applyPersonalForTesting(QJsonObject{{"sticker_cates", QJsonArray{5, 9}}, {"version", 3}});
            store.applyCatalogForTesting(QJsonArray{QJsonObject{{"id", 5}, {"name", "Fixture Pack"}, {"iconUrl", "https://example.com/i.png"}}});
            QCOMPARE(store.categories().size(), 2);
            QCOMPARE(store.categories().first().toMap().value("name").toString(), QString("Fixture Pack"));
            store.applyCategoryForTesting(5, QJsonArray{QJsonObject{{"id", 12}, {"cateId", 5}, {"totalFrames", 16},
                {"stickerUrl", "https://example.com/t.png"}, {"stickerSpriteUrl", "https://example.com/t-sprite.png"}}});
            store.selectCategory(5);
            QCOMPARE(store.stickers().size(), 1);
            QCOMPARE(store.info("12").value("frames").toInt(), 16);
            store.send(store.stickers().first().toMap());
            QCOMPARE(sent, QString("12/5/0"));
            QCOMPARE(store.categories().first().toMap().value("id").toInt(), int(StickerStore::kRecentId));
            store.selectCategory(StickerStore::kRecentId);
            QCOMPARE(store.stickers().size(), 1);
        }
        StickerStore again(hooks);
        again.setCacheFile(dir.filePath("info.json"));
        QCOMPARE(again.info("12").value("spriteUrl").toString(), QString("https://example.com/t-sprite.png"));
        QSettings().remove("stickers/recent/u-sticker-fixture");

        ZaloClient client;
        client.stickers()->remember(b);
        const MessageItem m = client.toMessageItemForTesting(QJsonObject{{"msgId", "s-1"}, {"uidFrom", "u-a"}, {"idTo", "u-me"},
            {"msgType", "chat.sticker"}, {"ts", "1700000000000"}, {"content", QJsonObject{{"id", 12}, {"catId", 5}}}}, false);
        QCOMPARE(m.extra.value("sticker").toMap().value("frames").toInt(), 16);
        QCOMPARE(m.mediaUrl, QString("https://example.com/t.png"));
        {
            QTemporaryDir dir2;
            QVERIFY(dir2.isValid());
            QSettings().remove("stickers/recent/u-sticker-catalog");
            StickerStore::Hooks hooks2;
            hooks2.session = []() -> ZaloSession* { return nullptr; };
            hooks2.account = []() { return QString("u-sticker-catalog"); };
            StickerStore catStore(hooks2);
            catStore.setCacheFile(dir2.filePath("info2.json"));
            catStore.applyPersonalForTesting(QJsonObject{{"sticker_cates", QJsonArray{5}}, {"version", 3}});
            catStore.applyCatalogForTesting(QJsonArray{
                QJsonObject{{"id", 5}, {"name", "Personal"}, {"iconUrl", "https://example.com/5.png"}},
                QJsonObject{{"id", 42}, {"name", "Official Catalog"}, {"thumbImg", "http://example.com/42.png"}}});
            const QVariantList cats = catStore.categories();
            QCOMPARE(cats.size(), 2);
            QCOMPARE(cats.at(1).toMap().value("id").toInt(), 42);
            QCOMPARE(cats.at(1).toMap().value("iconUrl").toString(), QString("https://example.com/42.png"));
            catStore.selectCategory(42);
            QCOMPARE(catStore.currentCategoryName(), QString("Official Catalog"));
        }
    }

void TestSystem::testBoardServiceHost() {
        ZaloClient client;
        ZaloSession& session = *client.apiClient()->session();
        session.setLoginInfoForTesting(QJsonObject{{"zpw_service_map_v3", QJsonObject{
            {"group_board", QJsonArray{"https://groupboard.example"}}}}});
        QCOMPARE(session.serviceUrls("boards"), QStringList{"https://board-wpa.api.zalo.me"});
        session.setLoginInfoForTesting(QJsonObject{{"zpw_service_map_v3", QJsonObject{
            {"board", QJsonArray{"https://board.example"}}}}});
        QCOMPARE(session.serviceUrls("boards"), QStringList{"https://board.example"});
        session.setLoginInfoForTesting(QJsonObject{{"zpw_service_map_v3", QJsonObject{
            {"boards", QJsonArray{"https://boards.example"}}, {"board", QJsonArray{"https://board.example"}}}}});
        QCOMPARE(session.serviceUrls("boards"), QStringList{"https://boards.example"});

        session.setLoginInfoForTesting(QJsonObject{{"zpw_service_map_v3", QJsonObject{
            {"group", QJsonArray{"https://group-fallback.example"}}}}});
        QCOMPARE(session.serviceUrls("group_poll"), QStringList{"https://group-fallback.example"});
        session.setLoginInfoForTesting(QJsonObject{{"zpw_service_map_v3", QJsonObject{
            {"group", QJsonArray{"https://group-fallback.example"}},
            {"group_poll", QJsonArray{"https://grouppoll.example"}}}}});
        QCOMPARE(session.serviceUrls("group_poll"), QStringList{"https://grouppoll.example"});

        Sen::Core::Call::CallBridge bridge(nullptr);
        QVERIFY(bridge.micAutoGain());
        bridge.injectUiLineForTesting(QByteArray(R"({"type":"state","phase":"connected","micVolume":65,"micAutoGain":false})"));
        QCOMPARE(bridge.micVolume(), 65);
        QVERIFY(!bridge.micAutoGain());
        bridge.setMicAutoGain(true);
        QVERIFY(bridge.micAutoGain());
        bridge.setMicVolume(45);
        QCOMPARE(bridge.micVolume(), 45);
        QVERIFY(!bridge.micAutoGain());
    }

void TestSystem::testReactionEventsFromSocketShapes() {
        ZaloClient client;
        client.setMyUidForTesting("u-me");
        ZaloSession* session = client.apiClient()->session();
        QSignalSpy spy(session, &ZaloSession::reactionsReceived);
        const QJsonArray mixed{
            QJsonObject{{"msgId", "8001"}, {"uidFrom", "u-peer"}, {"idTo", "0"}, {"msgType", "webchat"}, {"content", "hi"}},
            QJsonObject{{"msgId", "8002"}, {"uidFrom", "u-peer"}, {"idTo", "0"}, {"msgType", "chat.reaction"},
                        {"content", QString::fromUtf8(QJsonDocument(QJsonObject{{"rType", 3},
                            {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "7999"}}}}}).toJson(QJsonDocument::Compact))}}};
        const QJsonArray kept = session->splitReactionMessages(mixed, false, false);
        QCOMPARE(kept.size(), 1);
        QCOMPARE(kept.first().toObject().value("msgId").toString(), QString("8001"));
        QCOMPARE(spy.count(), 1);
        const QVariantMap d = client.reactionDetails("7999");
        QVERIFY(d.value("known").toBool());
        QCOMPARE(d.value("people").toList().first().toMap().value("emoji").toString(), QString::fromUtf8("👍"));
    }

void TestSystem::testReactionMultipleTapsPerPerson() {
        ZaloClient client;
        client.setMyUidForTesting("u-me");
        auto tap = [](const QString& from, const QString& icon, int rType, const QString& eventId) {
            return QJsonObject{{"msgId", eventId}, {"uidFrom", from}, {"idTo", "g-r"}, {"ts", "1700000000000"},
                               {"content", QJsonObject{{"rIcon", icon}, {"rType", rType},
                                                       {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "m-multi"}}}}}}};
        };
        QJsonArray taps;
        for (int i = 0; i < 6; ++i) taps.append(tap("u-tu", "/-heart", 5, QString("h%1").arg(i)));
        for (int i = 0; i < 3; ++i) taps.append(tap("u-tu", "/-strong", 3, QString("s%1").arg(i)));
        for (int i = 0; i < 4; ++i) taps.append(tap("u-harvey", "/-heart", 5, QString("x%1").arg(i)));
        taps.append(tap("u-tu", "/-heart", 5, "h0"));
        client.handleReactionsForTesting(taps, true);
        QVariantMap d = client.reactionDetails("m-multi");
        QCOMPARE(d.value("total").toInt(), 13);
        QCOMPARE(d.value("groups").toList().first().toMap().value("count").toInt(), 10);
        const QVariantMap tu = d.value("people").toList().first().toMap();
        QCOMPARE(tu.value("uid").toString(), QString("u-tu"));
        QCOMPARE(tu.value("count").toInt(), 9);
        QCOMPARE(tu.value("emojis").toString(), QString::fromUtf8("❤️👍"));
        QCOMPARE(tu.value("perEmoji").toMap().value(QString::fromUtf8("👍")).toInt(), 3);
        client.handleReactionsForTesting(QJsonArray{tap("u-tu", "", -1, "r1")}, true);
        d = client.reactionDetails("m-multi");
        QCOMPARE(d.value("total").toInt(), 4);
        QCOMPARE(d.value("people").toList().size(), 1);
    }

void TestSystem::testReactionSnapshotAndFallbackIds() {
        ZaloClient client;
        client.setMyUidForTesting("u-me");

        const QJsonObject msgWithReacts{
            {"msgId", "m-snap1"},
            {"cliMsgId", "c-snap1"},
            {"uidFrom", "u-friend"},
            {"idTo", "u-me"},
            {"msgType", "webchat"},
            {"content", "Hello snapshot"},
            {"reacts", QJsonObject{
                {"reactions", QJsonObject{
                    {"u-friend", QJsonObject{{"5", 2}}},
                    {"u-other", QJsonObject{{"3", 1}}}
                }}
            }}
        };
        const Sen::Core::Models::MessageItem item1 = client.toMessageItemForTesting(msgWithReacts, false);
        QCOMPARE(item1.reaction, QString::fromUtf8("❤️👍 3"));

        const QJsonObject msgWithArrayReacts{
            {"msgId", "m-snap2"},
            {"cliMsgId", "c-snap2"},
            {"uidFrom", "u-friend"},
            {"idTo", "u-me"},
            {"msgType", "webchat"},
            {"content", "Hello array"},
            {"reacts", QJsonObject{
                {"reactions", QJsonArray{
                    QJsonObject{{"rIcon", "/-strong"}, {"count", 1}}
                }}
            }}
        };
        const Sen::Core::Models::MessageItem item2 = client.toMessageItemForTesting(msgWithArrayReacts, false);
        QCOMPARE(item2.reaction, QString::fromUtf8("👍"));

        const QJsonObject rMsgWithZeroGMsg{
            {"msgId", "ev-cmsg"},
            {"uidFrom", "u-friend"},
            {"idTo", "u-me"},
            {"content", QJsonObject{
                {"rIcon", "/-heart"},
                {"rType", 5},
                {"rMsg", QJsonArray{
                    QJsonObject{{"gMsgID", "0"}, {"cMsgID", "c-client-target"}}
                }}
            }}
        };
        client.handleReactionsForTesting(QJsonArray{rMsgWithZeroGMsg}, false);
        const QVariantMap d = client.reactionDetails("c-client-target");
        QVERIFY(d.value("known").toBool());
        QCOMPARE(d.value("total").toInt(), 1);
        QCOMPARE(d.value("people").toList().first().toMap().value("uid").toString(), QString("u-friend"));

        const QJsonObject fwdMsg{
            {"msgId", "m-fwd"},
            {"uidFrom", "u-friend"},
            {"idTo", "u-me"},
            {"content", "Forwarded text"},
            {"reference", QJsonObject{{"fw", 1}}},
            {"e2eeStatus", 1}
        };
        const Sen::Core::Models::MessageItem itemFwd = client.toMessageItemForTesting(fwdMsg, false);
        QVERIFY(itemFwd.isForwarded);
        QVERIFY(itemFwd.isE2EE);
    }

void TestSystem::testPinMediaCandidatesPreferLiveMessageUrls() {
        const QVariantMap photo{{"msgType", 32}, {"thumb", "https://pin.invalid/stale-thumb.jpg"},
                                {"href", "https://pin.invalid/stale-href.jpg"}};
        const QJsonObject raw{{"content", QJsonObject{{"thumb", "https://msg.invalid/thumb.jpg"},
                                                     {"href", "https://msg.invalid/full.jpg"},
                                                     {"params", QString::fromUtf8(QJsonDocument(QJsonObject{{"hd", "https://msg.invalid/hd.jpg"}}).toJson(QJsonDocument::Compact))}}}};
        QCOMPARE(PinBoard::mediaCandidates(photo, raw, false),
                 QStringList({"https://msg.invalid/thumb.jpg", "https://pin.invalid/stale-thumb.jpg",
                              "https://msg.invalid/full.jpg", "https://msg.invalid/hd.jpg", "https://pin.invalid/stale-href.jpg"}));
        QCOMPARE(PinBoard::mediaCandidates(photo, raw, true).first(), QString("https://msg.invalid/full.jpg"));
        QCOMPARE(PinBoard::mediaCandidates(photo, {}, false),
                 QStringList({"https://pin.invalid/stale-thumb.jpg", "https://pin.invalid/stale-href.jpg"}));
        const QVariantMap file{{"msgType", 46}, {"thumb", ""}, {"href", "https://pin.invalid/archive.zip"}};
        QVERIFY(PinBoard::mediaCandidates(file, QJsonObject{{"content", QJsonObject{{"href", "https://msg.invalid/archive.zip"}}}}, true).isEmpty());
        QVERIFY(PinBoard::mediaCandidates(QVariantMap{{"msgType", 1}, {"thumb", "not a url"}}, {}, false).isEmpty());
    }

void TestSystem::testPinBoard() {
        const QString topicJson = QString::fromUtf8(QJsonDocument(QJsonObject{{"id", 501}, {"type", 2},
            {"params", QString::fromUtf8(QJsonDocument(QJsonObject{{"global_msg_id", "9001"}, {"client_msg_id", "1700"},
                {"senderUid", "u-a"}, {"senderName", "Fixture A"}, {"title", "Fixture pinned text"}, {"msg_type", 1}}).toJson(QJsonDocument::Compact))}}).toJson(QJsonDocument::Compact));
        qint64 version = 0;
        int limit = 0;
        QVariantList friendPins = PinBoard::parseList(QJsonObject{{"data", QJsonArray{topicJson}}, {"version", 7}}, false, &version, &limit);
        QCOMPARE(friendPins.size(), 1);
        QCOMPARE(version, 7);
        const QVariantMap t = friendPins.first().toMap();
        QCOMPARE(t.value("id").toString(), QString("501"));
        QCOMPARE(t.value("msgId").toString(), QString("9001"));
        QCOMPARE(t.value("title").toString(), QString("Fixture pinned text"));
        QCOMPARE(t.value("senderName").toString(), QString("Fixture A"));
        const QVariantList groupPins = PinBoard::parseList(QJsonObject{{"items", QJsonArray{QJsonDocument::fromJson(topicJson.toUtf8()).object()}},
                                                                      {"boardVersion", 12}, {"pinLimit", 3}}, true, &version, &limit);
        QCOMPARE(groupPins.size(), 1);
        QCOMPARE(version, 12);
        QCOMPARE(limit, 3);

        const QJsonObject photo{{"msgId", "9002"}, {"cliMsgId", "1701"}, {"uidFrom", "0"}, {"msgType", "chat.photo"},
                                {"content", QJsonObject{{"thumb", "https://example.com/t.jpg"}, {"title", "cap"}}}};
        const QJsonObject topic = PinBoard::topicForMessage(photo, "u-me", "Me");
        QCOMPARE(topic.value("type").toInt(), int(PinBoard::kMessageTopic));
        const QJsonObject params = topic.value("params").toObject();
        QCOMPARE(params.value("senderUid").toString(), QString("u-me"));
        QCOMPARE(params.value("global_msg_id").toString(), QString("9002"));
        QCOMPARE(params.value("msg_type").toInt(), 32);
        QCOMPARE(params.value("thumb").toString(), QString("https://example.com/t.jpg"));
        QCOMPARE(PinBoard::topicForMessage(QJsonObject{{"msgId", "1"}, {"uidFrom", "u-b"}, {"msgType", "webchat"}, {"content", "hello"}},
                                           "u-me", "B").value("params").toObject().value("title").toString(), QString("hello"));

        ZaloClient client;
        QSignalSpy noticeSpy(&client, &ZaloClient::notice);
        client.selectConversation("u-a", "Fixture A", "");
        client.pins()->applyListForTesting("u-a", QJsonObject{{"data", QJsonArray{topicJson}}, {"version", 7}}, false);
        QCOMPARE(client.pins()->pins().size(), 1);
        QVERIFY(client.pins()->isPinned("9001"));
        QCOMPARE(client.pins()->versionForTesting("u-a"), 7);
        const QString longText = QString("Fixture line\n").repeated(200);
        client.pins()->applyListForTesting("u-a", QJsonObject{{"version", 8}, {"data", QJsonArray{
            QJsonObject{{"id", 502}, {"type", 2}, {"params", QJsonObject{{"global_msg_id", "9100"}, {"title", longText},
                {"senderName", "Fixture A"}, {"msg_type", 1}}}},
            QJsonObject{{"id", 503}, {"type", 2}, {"params", QJsonObject{{"global_msg_id", "9101"}, {"title", "cap"},
                {"thumb", "https://example.com/t2.jpg"}, {"msg_type", 32}}}}}}}, false);
        const QVariantMap detail = client.pins()->detail("502");
        QCOMPARE(detail.value("text").toString(), longText);
        QCOMPARE(detail.value("local").toBool(), false);
        QCOMPARE(client.pins()->detail("503").value("image").toString(), QString("https://example.com/t2.jpg"));
        QVERIFY(client.pins()->detail("nope").isEmpty());
        QSignalSpy brokenSpy(&client, &ZaloClient::brokenMediaChanged);
        const int rev = client.brokenMediaRevision();
        QVERIFY(!client.isMediaBroken("https://example.com/t2.jpg"));
        client.markMediaBroken("https://example.com/t2.jpg");
        client.markMediaBroken("https://example.com/t2.jpg");
        QVERIFY(client.isMediaBroken("https://example.com/t2.jpg"));
        QCOMPARE(brokenSpy.count(), 1);
        QVERIFY(client.brokenMediaRevision() > rev);
        QVERIFY(!client.isMediaBroken(""));
        client.retryMedia("https://example.com/t2.jpg");
        QVERIFY(!client.isMediaBroken("https://example.com/t2.jpg"));
        QCOMPARE(brokenSpy.count(), 2);
        client.pins()->applyListForTesting("u-a", QJsonObject{{"data", QJsonArray{topicJson}}, {"version", 7}}, false);
        client.pins()->pinMessage("9001");
        QVERIFY(noticeSpy.count() >= 1);
        QVERIFY(client.pins()->handleControl("unpin_topic", QJsonObject{{"conversationId", "u-a"}}));
        QVERIFY(!client.pins()->handleControl("join", QJsonObject{}));
        client.selectConversation("u-b", "Fixture B", "");
    }

void TestSystem::testSyncPromptStickersAndReactionList() {
        ZaloClient client;
        client.setMyUidForTesting("u-prompt-owner");
        if (client.offlineStore()) client.offlineStore()->bindOwner("u-prompt-owner");
        Sen::Core::Models::ConversationItem emptyGroup;
        emptyGroup.id = QStringLiteral("g-prompt");
        emptyGroup.name = QStringLiteral("Fixture Prompt Group");
        emptyGroup.isGroup = true;
        client.conversationModel()->upsertConversation(emptyGroup);
        QSettings settings;
        settings.remove("mobileSync/done/u-prompt-owner");
        settings.remove("mobileSync/neverAsk/u-prompt-owner");
        client.maybeOfferMobileSync();
        QVERIFY(!client.showSyncPrompt());
        client.setLoggedInForTesting(true);
        client.maybeOfferMobileSync();
        QVERIFY(client.showSyncPrompt());
        client.dismissSyncPrompt(false);
        QVERIFY(!client.showSyncPrompt());
        client.maybeOfferMobileSync();
        QVERIFY(!client.showSyncPrompt());
        client.dismissSyncPrompt(true);
        client.maybeOfferMobileSync();
        QVERIFY(!client.showSyncPrompt());
        settings.remove("mobileSync/neverAsk/u-prompt-owner");
        settings.setValue("mobileSync/done/u-prompt-owner", true);
        client.maybeOfferMobileSync();
        QVERIFY(!client.showSyncPrompt());
        settings.remove("mobileSync/done/u-prompt-owner");
        client.setLoggedInForTesting(false);

        const QVariantList reactions = client.reactionList();
        QVERIFY(reactions.size() > 6);
        QSet<QString> emojis;
        for (const QVariant& v : reactions) emojis.insert(v.toMap().value("emoji").toString());
        QCOMPARE(emojis.size(), reactions.size());

        auto* session = client.apiClient()->session();
        const QString ts = QString::number(QDateTime::currentMSecsSinceEpoch());
        emit session->messagesReceived(QJsonArray{QJsonObject{{"msgId", "9301"}, {"uidFrom", "u-stk"}, {"idTo", "0"},
            {"msgType", "chat.sticker"}, {"content", QJsonObject{{"id", 12345}, {"catId", 10}, {"type", 7}}}, {"ts", ts}}},
            false, false);
        client.selectConversation("u-stk", "Sticker", "");
        QCOMPARE(client.messageModel()->rowCount(), 1);
        const QModelIndex i = client.messageModel()->index(0);
        QCOMPARE(client.messageModel()->data(i, MessageModel::MessageTypeRole).toString(), QString("sticker"));
        QVERIFY(client.messageModel()->data(i, MessageModel::MediaUrlRole).toString().isEmpty());
    }

