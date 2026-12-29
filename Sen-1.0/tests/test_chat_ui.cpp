#include "test_system.h"

void TestSystem::testPollViewAndMessages() {
        using ZC = Sen::Core::Network::ZaloClient;
        auto person = [](const QString& uid) { return qMakePair(QStringLiteral("Fixture ") + uid, QString()); };
        const QJsonObject detail{
            {"poll_id", 501}, {"question", "Fixture question"}, {"creator", "u-creator"}, {"joined", false},
            {"closed", false}, {"allow_multi_choices", true}, {"allow_add_new_option", true},
            {"is_anonymous", false}, {"is_hide_vote_preview", false}, {"expired_time", 0}, {"num_vote", 0},
            {"options", QJsonArray{
                QJsonObject{{"option_id", 1}, {"content", "A"}, {"votes", 3}, {"voted", false},
                            {"voters", QJsonArray{"u1", "u2", "u3"}}},
                QJsonObject{{"option_id", 2}, {"content", "B"}, {"votes", 1}, {"voted", false},
                            {"voters", QJsonArray{"u1"}}}}}};
        QVariantMap v = ZC::buildPollView(detail, "u-me", false, 1000, person);
        QCOMPARE(v.value("total_votes").toInt(), 4);
        QCOMPARE(v.value("voter_count").toInt(), 3);
        QCOMPARE(v.value("action").toString(), QStringLiteral("vote"));
        QVERIFY(v.value("can_vote").toBool());
        QVERIFY(v.value("can_add_option").toBool());
        QVERIFY(v.value("can_view_voters").toBool());
        QVERIFY(!v.value("can_manage").toBool());
        const QVariantMap a = v.value("options").toList().at(0).toMap();
        QCOMPARE(a.value("percent").toInt(), 75);
        QCOMPARE(a.value("voters").toList().size(), 3);
        QCOMPARE(a.value("preview").toList().size(), 2);
        QCOMPARE(a.value("voters").toList().at(0).toMap().value("name").toString(), QStringLiteral("Fixture u1"));

        QJsonObject joined = detail;
        joined["joined"] = true;
        QCOMPARE(ZC::buildPollView(joined, "u-me", false, 1000, person).value("action").toString(), QStringLiteral("change"));
        joined["is_hide_vote_preview"] = true;
        v = ZC::buildPollView(joined, "u-me", true, 1000, person);
        QCOMPARE(v.value("action").toString(), QStringLiteral("view"));
        QCOMPARE(v.value("lock_reason").toString(), QStringLiteral("after_vote"));
        QVERIFY(!v.value("can_vote").toBool());
        QVERIFY(v.value("can_manage").toBool());

        QJsonObject hidden = detail;
        hidden["is_hide_vote_preview"] = true;
        v = ZC::buildPollView(hidden, "u-me", false, 1000, person);
        QVERIFY(v.value("hide_results").toBool());
        QVERIFY(!v.value("can_view_voters").toBool());
        QVERIFY(v.value("can_vote").toBool());

        QJsonObject anonymous = detail;
        anonymous["is_anonymous"] = true;
        QVERIFY(!ZC::buildPollView(anonymous, "u-me", false, 1000, person).value("can_view_voters").toBool());

        QJsonObject expired = detail;
        expired["expired_time"] = 999;
        v = ZC::buildPollView(expired, "u-me", false, 1000, person);
        QVERIFY(v.value("expired").toBool());
        QCOMPARE(v.value("lock_reason").toString(), QStringLiteral("expired"));
        QCOMPARE(v.value("action").toString(), QStringLiteral("view"));
        QJsonObject closed = detail;
        closed["closed"] = true;
        QCOMPARE(ZC::buildPollView(closed, "u-me", false, 1000, person).value("lock_reason").toString(), QStringLiteral("closed"));

        QCOMPARE(ZC::pollDraftCode("", {"A", "B"}), QStringLiteral("question"));
        QCOMPARE(ZC::pollDraftCode(QString(201, 'q'), {"A", "B"}), QStringLiteral("question_length"));
        QCOMPARE(ZC::pollDraftCode("Q", {"A", ""}), QStringLiteral("min_options"));
        QCOMPARE(ZC::pollDraftCode("Q", {"A", " a "}), QStringLiteral("duplicate"));
        QCOMPARE(ZC::pollDraftCode("Q", {"A", QString(121, 'x')}), QStringLiteral("option_length"));
        QStringList many;
        for (int i = 0; i < 31; ++i) many << QString::number(i);
        QCOMPARE(ZC::pollDraftCode("Q", many), QStringLiteral("max_options"));
        QVERIFY(ZC::pollDraftCode("Q", {"A", "B"}).isEmpty());
        QCOMPARE(ZC::pollTemplateText(QStringLiteral("%1$s tham gia cuộc bình chọn %2$s")),
                 QStringLiteral("tham gia cuộc bình chọn"));

        ZC client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        auto pollMsg = [](const char* id, const char* action, const QJsonObject& params) {
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", "u-voter"}, {"idTo", "g-poll"},
                               {"msgType", "group.poll"}, {"ts", QString::number(1700000000000LL + QByteArray(id).toLongLong())},
                               {"content", QJsonObject{{"action", action},
                                                       {"params", QString::fromUtf8(QJsonDocument(params).toJson(QJsonDocument::Compact))}}}};
        };
        const QJsonObject createParams{{"pollId", 77}, {"question", "Fixture Q"}};
        const QJsonObject voteParams{{"pollId", 77}, {"question", "Fixture Q"}, {"isAnonymous", true},
                                     {"msg", QJsonObject{{"vi", QString::fromUtf8("Có thành viên tham gia cuộc bình chọn %2$s")},
                                                         {"en", "A member voted in the poll %2$s"}}}};
        const auto created = client.toMessageItemForTesting(pollMsg("9001", "create", createParams), true);
        QCOMPARE(created.messageType, QStringLiteral("poll"));
        QCOMPARE(created.pollData.value("poll_id").toLongLong(), 77LL);
        QVERIFY(!created.extra.contains("pollEvent"));
        QCOMPARE(created.extra.value("pollTextVi").toString(), QString::fromUtf8("tạo cuộc bình chọn mới"));
        const auto voted = client.toMessageItemForTesting(pollMsg("9002", "vote", voteParams), true);
        QCOMPARE(voted.messageType, QStringLiteral("poll"));
        QCOMPARE(voted.extra.value("pollEvent").toString(), QStringLiteral("vote"));
        QVERIFY(voted.extra.value("pollAnonActor").toBool());
        QCOMPARE(voted.extra.value("pollTextVi").toString(), QString::fromUtf8("tham gia cuộc bình chọn"));
        QCOMPARE(voted.extra.value("pollTextEn").toString(), QStringLiteral("voted in the poll"));

        MessageModel model;
        model.mergeMessages("g-poll", {created});
        QVERIFY(model.threadOf("g-poll").at(0).pollCard);
        model.mergeMessages("g-poll", {voted});
        QVERIFY(!model.threadOf("g-poll").at(0).pollCard);
        QVERIFY(model.threadOf("g-poll").at(1).pollCard);
    }

void TestSystem::testPollMessageRendersInChat() {
        QTest::failOnWarning(QRegularExpression(QStringLiteral("ChatPollBlock|PollVoteDialog|bound component")));
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.setGroupForTesting(QStringLiteral("g-poll-ui"), QStringLiteral("Fixture Poll Group"), QString());
        client.setUserForTesting(QStringLiteral("u-voter"), QStringLiteral("Fixture Voter"), QString());
        auto* session = client.apiClient()->session();
        const QJsonObject params{{"pollId", 8801}, {"question", "Fixture poll question"},
                                 {"msg", QJsonObject{{"vi", QString::fromUtf8("%1$s tham gia cuộc bình chọn %2$s")},
                                                     {"en", "%1$s voted in the poll %2$s"}}}};
        const qint64 base = QDateTime::currentMSecsSinceEpoch() - 60000;
        QJsonArray msgs;
        for (int i = 0; i < 2; ++i) {
            const QString id = QString::number(88010 + i);
            msgs.append(QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", "u-voter"}, {"idTo", "g-poll-ui"},
                                    {"msgType", "group.poll"}, {"ts", QString::number(base + i * 1000)},
                                    {"content", QJsonObject{{"action", i == 0 ? "create" : "vote"},
                                                            {"params", QString::fromUtf8(QJsonDocument(params).toJson(QJsonDocument::Compact))}}}});
        }
        emit session->messagesReceived(msgs, true, true);
        client.selectConversation(QStringLiteral("g-poll-ui"), QStringLiteral("Fixture Poll Group"), QString());

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("media", new AvatarImageProvider(false));
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QTest::qWait(800);
        QCOMPARE(client.messageModel()->rowCount(), 2);
        window->grabWindow().save(QStringLiteral("test_poll_chat.png"));
        client.openPollDialog(8801, QStringLiteral("g-poll-ui"));
        QTest::qWait(300);
        client.closePollDialog();
        QTest::qWait(100);
    }

void TestSystem::testLocationMessageCard() {
        ZaloClient client;
        client.setAppLanguage("vi");
        auto parse = [&client](const QJsonObject& params, const QString& title) {
            QJsonObject content{{"params", QString::fromUtf8(QJsonDocument(params).toJson(QJsonDocument::Compact))}};
            if (!title.isEmpty()) content.insert("title", title);
            return client.toMessageItemForTesting(QJsonObject{
                {"msgId", "9961"}, {"uidFrom", "u-loc-1"}, {"idTo", "u-loc-me"}, {"msgType", "chat.location.new"},
                {"ts", "1700000000000"}, {"content", content}}, false);
        };
        const MessageItem a = parse(QJsonObject{{"latitude", "10.762622"}, {"longitude", "106.660172"},
                                                {"description", "Fixture street"}}, "Fixture place");
        QCOMPARE(a.messageType, QString("location"));
        QCOMPARE(a.text, QString("Fixture place"));
        QCOMPARE(a.href, QString("https://www.google.com/maps?q=10.762622,106.660172"));
        QCOMPARE(a.extra.value("desc").toString(), QString("Fixture street"));
        const MessageItem b = parse(QJsonObject{{"latitude", 21.0285}, {"longitude", 105.8542}}, "");
        QCOMPARE(b.text, QString::fromUtf8("Vị trí được chia sẻ"));
        QCOMPARE(b.extra.value("coords").toString(), QString("21.028500, 105.854200"));
        const MessageItem c = parse(QJsonObject{{"latitude", "abc"}}, "");
        QVERIFY(c.href.isEmpty());
        QVERIFY(ZaloClient::isReparsedOnLoad("chat.location.new"));
    }

void TestSystem::testCachedParseMigrationAndSpecialCards() {
        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-mig-owner");
            owner.clearCache();
            owner.bindOwner("u-mig-owner");
            MessageItem stale;
            stale.id = "9971";
            stale.senderId = "u-mig-peer";
            stale.text = QString::fromUtf8("[Nội dung web của Zalo]");
            stale.messageType = "text";
            stale.ts = 1700000000000LL;
            const QJsonObject raw{{"msgId", "9971"}, {"uidFrom", "u-mig-peer"}, {"idTo", "u-mig-owner"},
                                  {"msgType", "chat.webcontent"}, {"ts", "1700000000000"},
                                  {"content", QJsonObject{{"title", "Fixture became member"}, {"href", ""},
                                                          {"params", "{\"type\":6}"}}}};
            QVERIFY(owner.saveMessage("u-mig-peer", stale, raw, false));
            Sen::Core::Models::ConversationItem conv;
            conv.id = "u-mig-peer";
            conv.name = "Fixture Peer";
            conv.lastMessage = stale.text;
            conv.lastTs = stale.ts;
            owner.saveConversation(conv);
            owner.setMetaValue("parse_version", "0");
        }
        ZaloClient client;
        client.setAppLanguage("vi");
        client.openOfflineCacheForTesting("u-mig-owner");
        auto* store = client.offlineStore();
        QCOMPARE(store->metaValue("parse_version"), QString::number(ZaloClient::kCacheParseVersion));
        const auto rows = store->loadMessages("u-mig-peer");
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().messageType, QString("system"));
        QCOMPARE(rows.first().text, QString::fromUtf8("Bạn đã trở thành thành viên của nhóm"));
        QCOMPARE(store->searchMessages(QString::fromUtf8("Nội dung web")).size(), 0);
        QCOMPARE(client.conversationModel()->conversation("u-mig-peer").lastMessage,
                 QString::fromUtf8("Bạn đã trở thành thành viên của nhóm"));

        auto parse = [&client](const QString& type, const QJsonValue& content) {
            return client.toMessageItemForTesting(QJsonObject{{"msgId", "9972"}, {"uidFrom", "u-mig-peer"},
                {"idTo", "u-mig-owner"}, {"msgType", type}, {"ts", "1700000000000"}, {"content", content}}, false);
        };
        const MessageItem bank = parse("chat.webcontent", QJsonObject{{"title", "Fixture bank"}, {"href", ""},
            {"action", "zinstant.bankcard"}, {"params", "{\"item\":{\"zinstantdata_id\":\"templateId=11845\"}}"}});
        QCOMPARE(bank.messageType, QString("bankcard"));
        QCOMPARE(bank.text, QString("Fixture bank"));
        const MessageItem devices = parse("chat.list.action", QJsonArray{QJsonObject{
            {"title", "Fixture login alert"}, {"href", ""}, {"action", "action.open.logindevices"}}});
        QCOMPARE(devices.messageType, QString("link"));
        QVERIFY(devices.href.isEmpty());
        QCOMPARE(devices.text, QString("Fixture login alert"));
        QCOMPARE(parse("chat.list.action", QJsonArray{}).messageType, QString("link"));

        const MessageItem todo = parse("chat.todo", QJsonObject{{"message", "Hop 15 gi"},
            {"params", "{\"topicId\":\"4242\"}"}});
        QCOMPARE(todo.messageType, QString("system"));
        QCOMPARE(todo.text, QString("Hop 15 gi"));
        QCOMPARE(todo.extra.value("reminderEventId").toString(), QString("4242"));
        QCOMPARE(parse("chat.todo", QJsonObject{{"message", QJsonObject{{"message", "Nho uong thuoc"}}}}).text,
                 QString("Nho uong thuoc"));
        QCOMPARE(parse("chat.todo", QJsonObject{{"title", "Cuoc hop giao ban"}}).text, QString("Cuoc hop giao ban"));
        QCOMPARE(parse("chat.todo", QJsonObject{}).text, QString::fromUtf8("Nhắc nhở"));
    }

void TestSystem::testMyDocumentsIsNotTheLastChat() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        client.apiClient()->session()->setLoginInfoForTesting(QJsonObject{{"uid", "u-me"}, {"send2me_id", "u-docs"}});
        QCOMPARE(client.myCloudId(), QStringLiteral("u-docs"));
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        Sen::Core::Models::ConversationItem peer;
        peer.id = "u-peer";
        peer.name = "Fixture Peer";
        client.conversationModel()->upsertConversation(peer);

        client.openMessagesTab();
        QVERIFY(client.currentConversationId().isEmpty());

        client.openMyCloud();
        QCOMPARE(client.currentConversationId(), QStringLiteral("u-docs"));
        client.openMessagesTab();
        QVERIFY2(client.currentConversationId().isEmpty(), "no regular chat yet: Messages shows the welcome screen");

        client.selectConversation("u-peer", "Fixture Peer", "");
        client.openMyCloud();
        QCOMPARE(client.currentConversationId(), QStringLiteral("u-docs"));
        QCOMPARE(client.lastChatId(), QStringLiteral("u-peer"));
        client.openMessagesTab();
        QCOMPARE(client.currentConversationId(), QStringLiteral("u-peer"));
        QCOMPARE(client.currentNavigationTab(), QStringLiteral("messages"));

        client.openMessagesTab();
        QCOMPARE(client.currentConversationId(), QStringLiteral("u-peer"));
    }

void TestSystem::testChatScrollbarDragIsNotPulledBack() {
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        client.setLoggedInForTesting(true);
        QImage pic(480, 640, QImage::Format_RGB32);
        pic.fill(qRgb(90, 120, 160));
        const QString picPath = QDir::temp().filePath("sen-scroll-photo.png");
        pic.save(picPath);
        const QString picUrl = QUrl::fromLocalFile(picPath).toString();
        auto* session = client.apiClient()->session();
        const qint64 base = QDateTime::currentMSecsSinceEpoch() - 200LL * 60000;
        QJsonArray msgs;
        for (int i = 0; i < 160; ++i) {
            const bool mine = i % 3 == 0;
            const QString id = QString::number(50000 + i);
            QJsonValue content = QString::fromUtf8("Fixture line %1 ").arg(i).repeated(1 + (i * 7) % 9);
            QString type = QStringLiteral("webchat");
            if (i % 11 == 5) {
                type = QStringLiteral("chat.photo");
                content = QJsonObject{{"thumb", picUrl}, {"href", picUrl}, {"title", ""}};
            }
            msgs.append(QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", mine ? "0" : "u-scroll"},
                                    {"idTo", mine ? "u-scroll" : "u-me"}, {"msgType", type}, {"content", content},
                                    {"ts", QString::number(base + qint64(i) * 60000)}});
        }
        client.setUserForTesting("u-scroll", "Fixture Scroll", "");
        emit session->messagesReceived(msgs, false, true);
        client.selectConversation("u-scroll", "Fixture Scroll", "");
        client.setMyUidForTesting("u-me");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("media", new AvatarImageProvider(false));
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QTest::qWait(600);
        auto* list = window->findChild<QQuickItem*>("messageList");
        QVERIFY(list != nullptr);
        QTRY_VERIFY(list->property("atYEnd").toBool());

        auto* bar = window->findChild<QQuickItem*>("messageScrollBar");
        QVERIFY(bar != nullptr);
        const double start = list->property("contentY").toDouble();
        const double size = bar->property("size").toDouble();
        const QPointF barTop = bar->mapToScene(QPointF(bar->width() / 2, 0));
        QPoint grab = (barTop + QPointF(0, bar->height() * (1.0 - size / 2))).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, grab);
        for (int step = 1; step <= 10; ++step) {
            grab.ry() -= 20;
            QTest::mouseMove(window, grab);
            QTest::qWait(40);
        }
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, grab);
        QTest::qWait(1200);
        const double afterDrag = list->property("contentY").toDouble();
        QVERIFY2(!list->property("atYEnd").toBool(),
                 qPrintable(QStringLiteral("scrollbar drag pulled back: start %1 now %2").arg(start).arg(afterDrag)));
        QVERIFY(!list->property("stickToBottom").toBool());

        QMetaObject::invokeMethod(list, "scrollToEnd");
        QTRY_VERIFY(list->property("atYEnd").toBool());
        QVERIFY(list->property("stickToBottom").toBool());

        QMetaObject::invokeMethod(list, "scrollToEnd");
        QTRY_VERIFY(list->property("atYEnd").toBool());
        list->setProperty("contentY", list->property("contentY").toDouble() - 30);
        QVERIFY2(!list->property("stickToBottom").toBool(), "a 30 px scroll up (one wheel notch) must stop following");
        QMetaObject::invokeMethod(list, "scrollToEnd");
        QTRY_VERIFY(list->property("atYEnd").toBool());

        QQuickItem* chatArea = window->findChild<QQuickItem*>("chatArea");
        QVERIFY(chatArea != nullptr);
        chatArea->setProperty("searchHits", QStringList{QStringLiteral("50000")});
        chatArea->setProperty("searchCursor", 0);
        QMetaObject::invokeMethod(chatArea, "showSearchHit");
        QVERIFY(!chatArea->property("searchFocusId").toString().isEmpty());
        QVERIFY(!list->property("stickToBottom").toBool());
        chatArea->setProperty("searchHits", QStringList{});
        chatArea->setProperty("searchCursor", -1);
        QTest::qWait(100);
        QMetaObject::invokeMethod(list, "scrollToEnd");
        QTRY_VERIFY(list->property("atYEnd").toBool());
        QTest::qWait(100);
        QMetaObject::invokeMethod(list, "scrollToEnd");
        QTRY_VERIFY(list->property("atYEnd").toBool());

        const QPointF center = list->mapToScene(QPointF(list->width() / 2, list->height() / 2));
        const double beforeWheel = list->property("contentY").toDouble();
        ulong stamp = ulong(QDateTime::currentMSecsSinceEpoch());
        for (int n = 0; n < 3; ++n) {
            QWheelEvent notch(center, window->mapToGlobal(center), QPoint(0, 0), QPoint(0, 120), Qt::NoButton,
                              Qt::NoModifier, Qt::NoScrollPhase, false);
            notch.setTimestamp(stamp += 40);
            QCoreApplication::sendEvent(window, &notch);
            QTest::qWait(40);
        }
        QTest::qWait(400);
        const double afterWheel = list->property("contentY").toDouble();
        QVERIFY2(afterWheel < beforeWheel,
                 qPrintable(QStringLiteral("wheel did not scroll up: %1 -> %2").arg(beforeWheel).arg(afterWheel)));
        QVERIFY2(!list->property("stickToBottom").toBool(),
                 qPrintable(QStringLiteral("a wheel scroll up must stop following the bottom: contentY %1 -> %2, distance %3")
                                .arg(beforeWheel).arg(afterWheel).arg(list->property("distanceToEnd").toDouble())));
        const QString lateId = QStringLiteral("59999");
        emit session->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", lateId}, {"cliMsgId", lateId}, {"uidFrom", "u-scroll"}, {"idTo", "u-me"}, {"msgType", "chat.photo"},
            {"content", QJsonObject{{"thumb", picUrl}, {"href", picUrl}, {"title", ""}}},
            {"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}}, false, true);
        QTest::qWait(1500);
        QVERIFY2(!list->property("atYEnd").toBool(), "a wheel scroll up was pulled back to the end");
    }

void TestSystem::testLongChatMotionFrames() {
        if (qEnvironmentVariable("SEN_FRAME_BENCH") != QLatin1String("1"))
            QSKIP("Set SEN_FRAME_BENCH=1 to run the long-chat frame timing pass");

        ZaloClient client;
        ThemeManager themeMgr;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting("u-me");
        auto* session = client.apiClient()->session();
        const qint64 base = QDateTime::currentMSecsSinceEpoch() - 3000LL * 60000;
        QJsonArray msgs;
        for (int i = 0; i < 2000; ++i) {
            const bool mine = i % 4 == 0;
            const QString id = QString::number(600000 + i);
            const QString text = QStringLiteral("Fixture long thread message %1 · scroll frame sample with some text")
                                     .arg(i).repeated(1 + (i * 3) % 3);
            msgs.append(QJsonObject{{"msgId", id}, {"cliMsgId", id},
                                    {"uidFrom", mine ? "0" : "u-frame-peer"},
                                    {"idTo", mine ? "u-frame-peer" : "u-me"},
                                    {"msgType", "webchat"}, {"content", text},
                                    {"ts", QString::number(base + qint64(i) * 1500)}});
        }
        client.setUserForTesting("u-frame-peer", "Fixture Frame Peer", "");
        emit session->messagesReceived(msgs, false, true);
        client.selectConversation("u-frame-peer", "Fixture Frame Peer", "");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QTest::qWait(1200);
        auto* list = window->findChild<QQuickItem*>("messageList");
        QVERIFY(list != nullptr);
        QCOMPARE(list->property("count").toInt(), 2000);
        QMetaObject::invokeMethod(list, "scrollToEnd");
        QTest::qWait(400);
        qInfo("bench setup: atYEnd %d stick %d contentY %.0f contentHeight %.0f height %.0f",
              list->property("atYEnd").toBool(), list->property("stickToBottom").toBool(),
              list->property("contentY").toDouble(), list->property("contentHeight").toDouble(),
              list->property("height").toDouble());

        QElapsedTimer clock;
        clock.start();
        qint64 last = clock.nsecsElapsed();
        QVector<double> frames;
        QObject::connect(window, &QQuickWindow::frameSwapped, window, [&]() {
            const qint64 now = clock.nsecsElapsed();
            frames.append(double(now - last) / 1e6);
            last = now;
        });

        const double startY = list->property("contentY").toDouble();
        const QPointF wheelCenter = list->mapToScene(QPointF(list->width() / 2, list->height() / 2));
        ulong stamp = 9000;
        QTimer scroll;
        scroll.setInterval(16);
        QObject::connect(&scroll, &QTimer::timeout, window, [window, wheelCenter, &stamp]() {
            QWheelEvent notch(wheelCenter, window->mapToGlobal(wheelCenter), QPoint(0, 0), QPoint(0, 120),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            notch.setTimestamp(stamp += 16);
            QCoreApplication::sendEvent(window, &notch);
        });
        QTest::qWait(300);
        frames.clear();
        last = clock.nsecsElapsed();
        scroll.start();
        QTest::qWait(5000);
        scroll.stop();
        QTest::qWait(200);

        QVector<double> sorted = frames;
        std::sort(sorted.begin(), sorted.end());
        auto percentile = [&](double p) {
            if (sorted.isEmpty()) return 0.0;
            return sorted.at(qBound(0, int(sorted.size() * p), sorted.size() - 1));
        };
        int over25 = 0, over33 = 0, over50 = 0;
        for (double ms : frames) {
            if (ms > 25.0) ++over25;
            if (ms > 33.4) ++over33;
            if (ms > 50.0) ++over50;
        }
        qInfo("long-chat frames: %d over 5s, p95 %.1f ms, p99 %.1f ms, max %.1f ms; late >25ms %d, >33ms %d, >50ms %d; scrolled %.0f px",
              int(frames.size()), percentile(0.95), percentile(0.99), sorted.isEmpty() ? 0.0 : sorted.last(),
              over25, over33, over50, startY - list->property("contentY").toDouble());
        QVERIFY(frames.size() > 20);
        QVERIFY(list->property("contentY").toDouble() < startY - 1000.0);
    }

void TestSystem::testReactionJumpKeepsMessageBelowPinBar() {
        const QString owner = QStringLiteral("u-reaction-jump-owner");
        const QString peer = QStringLiteral("u-reaction-jump-peer");
        {
            ZaloOfflineStore store;
            store.bindOwner(owner);
            store.clearCache();
        }
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        client.openOfflineCacheForTesting(owner);
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(owner);
        client.selectConversation(peer, QStringLiteral("Fixture Reaction Peer"), QString());

        const qint64 base = QDateTime::currentMSecsSinceEpoch() - 300000;
        QVector<MessageItem> items;
        for (int i = 0; i < 100; ++i) {
            MessageItem item;
            item.id = QString::number(62000 + i);
            item.cliMsgId = item.id;
            item.isMine = true;
            item.text = QStringLiteral("Fixture reaction target %1").arg(i);
            item.ts = base + qint64(i) * 1000;
            items.append(item);
        }
        client.messageModel()->mergeMessages(peer, items);
        const int targetRow = client.messageModel()->rowOfMessage(QStringLiteral("62050"));
        QVERIFY(targetRow >= 0);

        const QJsonObject pinParams{{"global_msg_id", "62099"}, {"senderName", "Me"}, {"title", "Fixture pinned note"}};
        const QJsonObject pin{{"id", 1}, {"type", 2},
                              {"params", QString::fromUtf8(QJsonDocument(pinParams).toJson(QJsonDocument::Compact))}};
        client.pins()->applyListForTesting(peer, QJsonObject{{"data", QJsonArray{pin}}}, false);

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("media", new AvatarImageProvider(false));
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QTest::qWait(600);
        auto* list = window->findChild<QQuickItem*>(QStringLiteral("messageList"));
        auto* pinBar = window->findChild<QQuickItem*>(QStringLiteral("pinBar"));
        auto* chatArea = window->findChild<QQuickItem*>(QStringLiteral("chatArea"));
        QVERIFY(list != nullptr && pinBar != nullptr && chatArea != nullptr);
        QVERIFY(pinBar->isVisible());

        const QJsonObject content{{"rIcon", "/-heart"}, {"rType", 5},
                                  {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "62050"}}}}};
        client.handleReactionsForTesting(QJsonArray{QJsonObject{{"uidFrom", peer}, {"idTo", owner},
                                                                {"msgId", "reaction-jump-event"},
                                                                {"content", content}}},
                                         false, false);
        QCOMPARE(client.currentUnreadReactionCount(), 1);

        QVERIFY(QMetaObject::invokeMethod(chatArea, "goToNextUnreadReaction"));
        QTRY_COMPARE(client.currentUnreadReactionCount(), 0);
        QTest::qWait(150);

        QQuickItem* target = nullptr;
        QVERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, target), Q_ARG(int, targetRow)));
        QVERIFY(target != nullptr);
        QVERIFY2(!list->property("stickToBottom").toBool(), "jumping to a reaction must stop following the end");
        const qreal targetTop = target->mapToScene(QPointF(0, 0)).y();
        const qreal targetBottom = target->mapToScene(QPointF(0, target->height())).y();
        const qreal pinBottom = pinBar->mapToScene(QPointF(0, pinBar->height())).y();
        const qreal listBottom = list->mapToScene(QPointF(0, list->height())).y();
        QVERIFY2(targetTop >= pinBottom + 8,
                 qPrintable(QStringLiteral("target top %1 is under the pin bar ending at %2").arg(targetTop).arg(pinBottom)));
        QVERIFY2(targetBottom <= listBottom,
                 qPrintable(QStringLiteral("target bottom %1 is below the list end %2").arg(targetBottom).arg(listBottom)));
        window->grabWindow().save(QStringLiteral("/workspace/build/test_reaction_jump.png"));
    }

void TestSystem::testExpiredMediaRunKeepsHoverActions() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QString dead = QStringLiteral("https://expired.invalid/sen-fixture.jpg");
        auto msg = [&](const QString& id, const QString& type, const QJsonValue& content, qint64 ts) {
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", "u-run"}, {"idTo", "u-me"},
                               {"msgType", type}, {"content", content}, {"ts", QString::number(ts)}};
        };
        QJsonArray msgs{
            msg("9401", "chat.photo", QJsonObject{{"thumb", dead}, {"href", dead}, {"title", ""}}, now - 90000),
            msg("9402", "chat.photo", QJsonObject{{"thumb", dead}, {"href", dead}, {"title", ""}}, now - 80000),
            msg("9403", "chat.video.msg", QJsonObject{{"thumb", dead}, {"href", dead}, {"title", ""}}, now - 70000),
        };
        client.setUserForTesting("u-run", "Fixture Run", "");
        emit session->messagesReceived(msgs, false, true);
        client.selectConversation("u-run", "Fixture Run", "");
        client.setMyUidForTesting("u-me");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        std::function<QQuickItem*(QQuickItem*, const QString&)> findItem = [&](QQuickItem* root, const QString& name) -> QQuickItem* {
            if (!root) return nullptr;
            if (root->objectName() == name) return root;
            for (QQuickItem* child : root->childItems()) {
                if (QQuickItem* hit = findItem(child, name)) return hit;
            }
            return nullptr;
        };
        QQuickItem* tile = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((tile = findItem(window->contentItem(), QStringLiteral("mediaRunTile"))) != nullptr, 5000);
        QTest::qWait(1500);

        const QPointF center = tile->mapToScene(QPointF(tile->width() / 2.0, tile->height() / 2.0));
        QTest::mouseMove(window, center.toPoint());
        QTest::qWait(300);
        QQuickItem* actions = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((actions = findItem(window->contentItem(), QStringLiteral("messageActions"))) != nullptr
                                 && actions->isVisible() && actions->width() > 0, 3000);
        const QRectF bounds = actions->mapRectToScene(QRectF(QPointF(0, 0), QSizeF(actions->width(), actions->height())));
        QVERIFY(bounds.left() >= 0 && bounds.right() <= window->width());
        QVERIFY(bounds.top() >= 0 && bounds.bottom() <= window->height());
        window->grabWindow().save(QStringLiteral("/workspace/build/test_expired_run_actions.png"));

        std::function<void(QQuickItem*, QList<QQuickItem*>&)> collectTiles = [&](QQuickItem* root, QList<QQuickItem*>& out) {
            if (!root) return;
            if (root->objectName() == QLatin1String("mediaRunTile") && root->isVisible()) out.append(root);
            for (QQuickItem* child : root->childItems()) collectTiles(child, out);
        };
        QList<QQuickItem*> tiles;
        collectTiles(window->contentItem(), tiles);
        QCOMPARE(tiles.size(), 2);
        for (QQuickItem* each : std::as_const(tiles)) {
            const QPointF at = each->mapToScene(QPointF(each->width() / 2.0, each->height() / 2.0));
            QTest::mouseMove(window, QPoint(0, 0));
            QTest::qWait(100);
            QTest::mouseMove(window, at.toPoint());
            QTest::qWait(300);
            QQuickItem* bar = nullptr;
            QTRY_VERIFY_WITH_TIMEOUT((bar = findItem(window->contentItem(), QStringLiteral("messageActions"))) != nullptr
                                     && bar->isVisible() && bar->width() > 0, 3000);
            const QRectF r = bar->mapRectToScene(QRectF(QPointF(0, 0), QSizeF(bar->width(), bar->height())));
            QVERIFY2(r.left() >= 0 && r.right() <= window->width() && r.top() >= 0 && r.bottom() <= window->height(),
                     qPrintable(QStringLiteral("bar %1 %2 %3 %4 in %5x%6").arg(r.left()).arg(r.top()).arg(r.right()).arg(r.bottom()).arg(window->width()).arg(window->height())));
        }

        QQuickItem* lowest = nullptr;
        std::function<void(QQuickItem*)> collect = [&](QQuickItem* root) {
            if (!root) return;
            if (root->objectName() == QLatin1String("mediaClickArea") && root->isVisible()
                && (!lowest || root->mapToScene(QPointF(0, 0)).y() > lowest->mapToScene(QPointF(0, 0)).y())) {
                lowest = root;
            }
            for (QQuickItem* child : root->childItems()) collect(child);
        };
        collect(window->contentItem());
        QVERIFY(lowest != nullptr);
        const QPointF videoCenter = lowest->mapToScene(QPointF(lowest->width() / 2.0, lowest->height() / 2.0));
        QTest::mouseMove(window, QPoint(0, 0));
        QTest::qWait(100);
        QTest::mouseMove(window, videoCenter.toPoint());
        QTest::qWait(300);
        QQuickItem* videoActions = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((videoActions = findItem(window->contentItem(), QStringLiteral("messageActions"))) != nullptr
                                 && videoActions->isVisible() && videoActions->width() > 0, 3000);
        const QRectF videoBounds = videoActions->mapRectToScene(QRectF(QPointF(0, 0), QSizeF(videoActions->width(), videoActions->height())));
        QVERIFY(videoBounds.left() >= 0 && videoBounds.right() <= window->width());
        QVERIFY(videoBounds.top() >= 0 && videoBounds.bottom() <= window->height());
        window->grabWindow().save(QStringLiteral("/workspace/build/test_expired_video_actions.png"));
    }

void TestSystem::testGroupedMessagesAreTightAndAligned() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto msg = [&](const QString& id, const QString& from, qint64 ts, const QString& text) {
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", from},
                               {"idTo", QStringLiteral("g-peer")},
                               {"msgType", "webchat"}, {"content", text}, {"ts", QString::number(ts)}};
        };
        QJsonArray msgs{
            msg("9501", "u-peer", now - 180000, QStringLiteral("grouped one")),
            msg("9502", "u-peer", now - 120000, QStringLiteral("grouped two")),
            msg("9503", "u-peer", now - 60000, QStringLiteral("grouped three")),
            msg("9504", "u-other", now - 30000, QStringLiteral("next group")),
        };
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        client.setUserForTesting("u-other", "Fixture Other", "");
        emit session->messagesReceived(msgs, true, true);
        client.selectConversation("g-peer", "Fixture Group", "");
        client.setMyUidForTesting("u-me");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(600);

        std::function<void(QQuickItem*, QList<QQuickItem*>&)> collectBubbles = [&](QQuickItem* root, QList<QQuickItem*>& out) {
            if (!root) return;
            if (root->objectName() == QLatin1String("messageBubble") && root->isVisible())
                out.append(root);
            for (QQuickItem* child : root->childItems()) collectBubbles(child, out);
        };
        QList<QQuickItem*> bubbles;
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                                      bubbles.clear();
                                      collectBubbles(window->contentItem(), bubbles);
                                      return bubbles.size() >= 4;
                                  })(), 5000);
        std::sort(bubbles.begin(), bubbles.end(), [](QQuickItem* a, QQuickItem* b) {
            return a->mapToScene(QPointF(0, 0)).y() < b->mapToScene(QPointF(0, 0)).y();
        });
        QVERIFY(bubbles.size() >= 4);
        auto top = [](QQuickItem* i) { return i->mapToScene(QPointF(0, 0)).y(); };
        auto bottom = [](QQuickItem* i) { return i->mapToScene(QPointF(0, i->height())).y(); };
        auto left = [](QQuickItem* i) { return i->mapToScene(QPointF(0, 0)).x(); };
        // Same indent for every bubble in the group (avatar slot is reserved).
        QVERIFY2(qAbs(left(bubbles[1]) - left(bubbles[0])) <= 1
                     && qAbs(left(bubbles[2]) - left(bubbles[0])) <= 1,
                 qPrintable(QStringLiteral("grouped bubble indents differ: %1 %2 %3")
                                .arg(left(bubbles[0])).arg(left(bubbles[1])).arg(left(bubbles[2]))));
        const qreal groupedGap1 = top(bubbles[1]) - bottom(bubbles[0]);
        const qreal groupedGap2 = top(bubbles[2]) - bottom(bubbles[1]);
        const qreal groupBreakGap = top(bubbles[3]) - bottom(bubbles[2]);
        QVERIFY2(groupedGap1 <= 6 && groupedGap2 <= 6,
                 qPrintable(QStringLiteral("grouped gaps %1 %2 exceed 6px").arg(groupedGap1).arg(groupedGap2)));
        QVERIFY2(groupBreakGap > groupedGap2 + 8,
                 qPrintable(QStringLiteral("group break gap %1 not looser than grouped %2").arg(groupBreakGap).arg(groupedGap2)));
    }

void TestSystem::testBubbleCornersHaveNoStripOrNotch() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QString dead = QStringLiteral("https://expired.invalid/sen-bubble.jpg");
        QJsonArray msgs{
            QJsonObject{{"msgId", "9601"}, {"cliMsgId", "9601"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                        {"msgType", "chat.photo"},
                        {"content", QJsonObject{{"thumb", dead}, {"href", dead}, {"title", "bubble caption"}}},
                        {"ts", QString::number(now - 120000)}},
            QJsonObject{{"msgId", "9602"}, {"cliMsgId", "9602"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                        {"msgType", "share.file"},
                        {"content", QJsonObject{{"title", "bubble-file.pdf"}, {"href", "https://example.com/f.pdf"},
                                                 {"params", "{\"fileSize\":\"1234\",\"fileExt\":\"pdf\"}"}}},
                        {"ts", QString::number(now - 60000)}},
        };
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        emit session->messagesReceived(msgs, false, true);
        client.selectConversation("u-peer", "Fixture Peer", "");
        client.setMyUidForTesting("u-me");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(600);

        std::function<void(QQuickItem*, QList<QQuickItem*>&)> collectBubbles = [&](QQuickItem* root, QList<QQuickItem*>& out) {
            if (!root) return;
            if (root->objectName() == QLatin1String("messageBubble") && root->isVisible())
                out.append(root);
            for (QQuickItem* child : root->childItems()) collectBubbles(child, out);
        };
        QList<QQuickItem*> bubbles;
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                                      bubbles.clear();
                                      collectBubbles(window->contentItem(), bubbles);
                                      return bubbles.size() >= 2;
                                  })(), 5000);

        bool sawBareCaption = false;
        bool sawFilledBubble = false;
        for (QQuickItem* bubble : std::as_const(bubbles)) {
            const double bl = bubble->property("bottomLeftRadius").toDouble();
            const double br = bubble->property("bottomRightRadius").toDouble();
            const double tl = bubble->property("topLeftRadius").toDouble();
            const double tr = bubble->property("topRightRadius").toDouble();
            QVERIFY2(qFuzzyCompare(bl, 16.0) && qFuzzyCompare(br, 16.0),
                     qPrintable(QStringLiteral("notched bubble corner: bottom %1/%2").arg(bl).arg(br)));
            QVERIFY2(qFuzzyCompare(tl, 16.0) && qFuzzyCompare(tr, 16.0),
                     qPrintable(QStringLiteral("photo caption corners must stay rounded: %1/%2").arg(tl).arg(tr)));
            const QColor fill = bubble->property("color").value<QColor>();
            sawBareCaption = sawBareCaption || fill.alpha() == 0;
            sawFilledBubble = sawFilledBubble || fill.alpha() > 0;
            // No protruding strip child: a full-width 8px square rectangle at y=0.
            for (QQuickItem* child : bubble->childItems()) {
                QVERIFY2(!(qFuzzyCompare(child->width(), bubble->width()) && qFuzzyCompare(child->height(), 8.0)
                           && qFuzzyCompare(child->y(), 0.0) && child->property("color").value<QColor>() == bubble->property("color").value<QColor>()),
                         "bubble still carries the protruding top strip");
            }
        }
        QVERIFY(sawBareCaption);  // photo caption renders chromeless like plain text
        QVERIFY(sawFilledBubble); // ordinary bubble keeps its fill
    }

void TestSystem::testReactionsNeverCoverTextAndHoverBarSitsBeside() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto msg = [&](const QString& id, qint64 ts, const QString& text) {
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                               {"msgType", "webchat"}, {"content", text}, {"ts", QString::number(ts)}};
        };
        QJsonArray msgs{
            msg("9701", now - 120000, QStringLiteral("a reaction lands here")),
            msg("9702", now - 60000, QString::fromUtf8("😀")),
        };
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        emit session->messagesReceived(msgs, false, true);
        client.selectConversation("u-peer", "Fixture Peer", "");
        client.setMyUidForTesting("u-me");
        const QJsonObject content{{"rIcon", "/-heart"}, {"rType", 5},
                                  {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "9701"}}}}};
        client.handleReactionsForTesting(QJsonArray{QJsonObject{{"uidFrom", "u-peer"}, {"idTo", "u-me"}, {"content", content}}},
                                         false);

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(600);

        std::function<QQuickItem*(QQuickItem*, const QString&)> findFirst = [&](QQuickItem* root, const QString& name) -> QQuickItem* {
            if (!root) return nullptr;
            if (root->objectName() == name && root->isVisible()) return root;
            for (QQuickItem* child : root->childItems())
                if (QQuickItem* hit = findFirst(child, name)) return hit;
            return nullptr;
        };

        QQuickItem* pill = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((pill = findFirst(window->contentItem(), QStringLiteral("reactionPill"))) != nullptr, 5000);
        QQuickItem* bubble = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((bubble = findFirst(window->contentItem(), QStringLiteral("messageBubble"))) != nullptr, 5000);
        const qreal pillTop = pill->mapToScene(QPointF(0, 0)).y();
        const qreal bubbleBottom = bubble->mapToScene(QPointF(0, bubble->height())).y();
        QVERIFY2(pillTop >= bubbleBottom - 1,
                 qPrintable(QStringLiteral("reaction pill top %1 covers bubble ending %2").arg(pillTop).arg(bubbleBottom)));

        QQuickItem* emoji = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((emoji = findFirst(window->contentItem(), QStringLiteral("singleEmojiText"))) != nullptr, 5000);
        const QPointF emojiCenter = emoji->mapToScene(QPointF(emoji->width() / 2.0, emoji->height() / 2.0));
        const qreal emojiRight = emoji->mapToScene(QPointF(emoji->width(), 0)).x();
        QTest::mouseMove(window, QPoint(0, 0));
        QTest::qWait(100);
        QTest::mouseMove(window, emojiCenter.toPoint());
        QTest::qWait(300);
        // Every row carries a messageActions loader; pick the one loaded by hover.
        std::function<QQuickItem*(QQuickItem*)> findActions = [&](QQuickItem* root) -> QQuickItem* {
            if (!root) return nullptr;
            if (root->objectName() == QLatin1String("messageActions") && root->width() > 0 && root->isVisible())
                return root;
            for (QQuickItem* child : root->childItems())
                if (QQuickItem* hit = findActions(child)) return hit;
            return nullptr;
        };
        QQuickItem* actions = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((actions = findActions(window->contentItem())) != nullptr, 3000);
        const qreal actionsLeft = actions->mapToScene(QPointF(0, 0)).x();
        QVERIFY2(actionsLeft >= emojiRight - 1,
                 qPrintable(QStringLiteral("hover bar left %1 overlaps emoji ending %2").arg(actionsLeft).arg(emojiRight)));
    }

void TestSystem::testSharedPanelIsFirstCollapsibleAndDockedOnlyWhenWide() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QJsonArray msgs{
            QJsonObject{{"msgId", "9801"}, {"cliMsgId", "9801"}, {"uidFrom", "u-peer"}, {"idTo", "g-shared"},
                        {"msgType", "chat.photo"},
                        {"content", QJsonObject{{"thumb", "https://expired.invalid/shared.jpg"},
                                                 {"href", "https://expired.invalid/shared.jpg"}, {"title", ""}}},
                        {"ts", QString::number(now - 120000)}},
            QJsonObject{{"msgId", "9802"}, {"cliMsgId", "9802"}, {"uidFrom", "u-peer"}, {"idTo", "g-shared"},
                        {"msgType", "share.file"},
                        {"content", QJsonObject{{"title", "shared-notes.pdf"}, {"href", "https://example.com/n.pdf"},
                                                 {"params", "{\"fileSize\":\"1234\",\"fileExt\":\"pdf\"}"}}},
                        {"ts", QString::number(now - 60000)}},
        };
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        emit session->messagesReceived(msgs, true, true);
        client.selectConversation("g-shared", "Fixture Shared", "");
        client.setMyUidForTesting("u-me");
        client.setShowConversationInfo(true);

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1600, 900);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(800);

        std::function<QQuickItem*(QQuickItem*, const QString&)> findFirst = [&](QQuickItem* root, const QString& name) -> QQuickItem* {
            if (!root) return nullptr;
            if (root->objectName() == name && root->isVisible()) return root;
            for (QQuickItem* child : root->childItems())
                if (QQuickItem* hit = findFirst(child, name)) return hit;
            return nullptr;
        };
        QQuickItem* section = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((section = findFirst(window->contentItem(), QStringLiteral("sharedSection"))) != nullptr, 5000);
        auto* panel = window->findChild<QQuickItem*>(QStringLiteral("conversationInfoPanel"));
        QVERIFY(panel != nullptr);
        // Shared sits at the top of the panel body, not buried below members.
        QVERIFY2(section->mapToScene(QPointF(0, 0)).y() <= panel->mapToScene(QPointF(0, 0)).y() + 140,
                 qPrintable(QStringLiteral("shared section starts at %1, panel at %2")
                                .arg(section->mapToScene(QPointF(0, 0)).y()).arg(panel->mapToScene(QPointF(0, 0)).y())));

        QQuickItem* fileRow = findFirst(window->contentItem(), QStringLiteral("sharedFileRow"));
        QVERIFY(fileRow != nullptr);
        QVERIFY2(qAbs(fileRow->height() - 36) <= 1,
                 qPrintable(QStringLiteral("shared file row height %1").arg(fileRow->height())));

        // Docked while wide: the info slot reserves panel width in the layout.
        auto* slot = window->findChild<QQuickItem*>(QStringLiteral("conversationInfoSlot"));
        QVERIFY(slot != nullptr);
        QVERIFY2(slot->width() > 200, qPrintable(QStringLiteral("wide slot width %1").arg(slot->width())));

        // Collapse hides the shared content.
        QQuickItem* collapseBtn = findFirst(window->contentItem(), QStringLiteral("sharedCollapseBtn"));
        QVERIFY(collapseBtn != nullptr);
        const QPointF btnCenter = collapseBtn->mapToScene(QPointF(collapseBtn->width() / 2.0, collapseBtn->height() / 2.0));
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, btnCenter.toPoint());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, btnCenter.toPoint());
        QTest::qWait(300);
        QQuickItem* photosAfter = findFirst(window->contentItem(), QStringLiteral("sharedPhotosLabel"));
        QVERIFY2(photosAfter == nullptr || !photosAfter->isVisible(), "shared content still visible after collapse");

        // Narrow window: panel overlays instead of docking (slot width 0).
        window->resize(700, 800);
        QTest::qWait(800);
        QVERIFY2(!slot->isVisible(), "narrow window still docks the panel instead of overlaying it");
    }

void TestSystem::testMockupChatElements() {
        ZaloClient client;
        ThemeManager themeMgr;
        themeMgr.setThemeMode(4); // Lotus Pond, as in the mock-up
        client.setAppLanguage(QStringLiteral("en"));
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const QString dead = QStringLiteral("https://expired.invalid/mock.jpg");
        QJsonArray msgs;
        for (int i = 0; i < 5; ++i) {
            msgs.append(QJsonObject{{"msgId", QString("990%1").arg(i)}, {"cliMsgId", QString("990%1").arg(i)},
                                    {"uidFrom", "u-peer"}, {"idTo", "g-mock"}, {"msgType", "chat.photo"},
                                    {"content", QJsonObject{{"thumb", dead}, {"href", dead}, {"title", ""}}},
                                    {"ts", QString::number(now - 120000 + i * 10000)}});
        }
        msgs.append(QJsonObject{{"msgId", "9910"}, {"cliMsgId", "9910"}, {"uidFrom", "u-peer"}, {"idTo", "g-mock"},
                                {"msgType", "chat.list.action"},
                                {"content", QJsonObject{{"title", "School timetable"}, {"href", "https://example.com/timetable"},
                                                         {"thumb", ""}, {"description", "Lessons this week"}}},
                                {"ts", QString::number(now - 50000)}});
        msgs.append(QJsonObject{{"msgId", "9911"}, {"cliMsgId", "9911"}, {"uidFrom", "u-peer"}, {"idTo", "g-mock"},
                                {"msgType", "share.file"},
                                {"content", QJsonObject{{"title", "Timetable.pdf"}, {"href", "https://example.com/f.pdf"},
                                                         {"params", "{\"fileSize\":\"498688\",\"fileExt\":\"pdf\"}"}}},
                                {"ts", QString::number(now - 40000)}});
        msgs.append(QJsonObject{{"msgId", "9912"}, {"cliMsgId", "9912"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                                {"msgType", "webchat"}, {"content", "older chat"},
                                {"ts", QString::number(now - 200000)}});
        for (int i = 1; i <= 5; ++i)
            client.setUserForTesting(QStringLiteral("u-m%1").arg(i), QStringLiteral("Member %1").arg(i), "");
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        emit session->messagesReceived(msgs, true, true);
        emit session->messagesReceived(QJsonArray{msgs.at(7).toObject()}, false, true);
        client.applyGroupInfoForTesting(QJsonObject{{"g-mock", QJsonObject{
            {"name", "English Class"}, {"totalMember", 35},
            {"memVerList", QJsonArray{"u-m1_0", "u-peer_0", "u-m2_0", "u-m3_0", "u-m4_0", "u-me_0"}},
            {"creatorId", "u-me"},
            {"setting", QJsonObject{{"joinAppr", 1}, {"lockCreatePoll", 1}, {"signAdminMsg", 1}}}}}});
        client.selectConversation("g-mock", "English Class", "");
        client.setMyUidForTesting("u-me");
        emit session->typingReceived(QStringLiteral("u-peer"), QStringLiteral("u-peer"), false, QStringLiteral("mobile"));

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1600, 900);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(800);

        std::function<void(QQuickItem*, const QString&, QList<QQuickItem*>&)> collect = [&](QQuickItem* root, const QString& name, QList<QQuickItem*>& out) {
            if (!root) return;
            if (root->objectName() == name && root->isVisible()) out.append(root);
            for (QQuickItem* child : root->childItems()) collect(child, name, out);
        };
        auto findAll = [&](const QString& name) {
            QList<QQuickItem*> out;
            collect(window->contentItem(), name, out);
            return out;
        };

        // Member faces in the header with a "+N" overflow tile.
        QList<QQuickItem*> faces = findAll(QStringLiteral("memberFaces"));
        QVERIFY(!faces.isEmpty());
        QList<QQuickItem*> facesMore = findAll(QStringLiteral("memberFacesMore"));
        QVERIFY(facesMore.size() == 1);
        QCOMPARE(facesMore.first()->property("text").toString(), QStringLiteral("+32"));

        // Photo run: two tiles plus a "+3" tile for the remaining three.
        QCOMPARE(findAll(QStringLiteral("mediaRunTile")).size(), 2);
        QList<QQuickItem*> runMore = findAll(QStringLiteral("mediaRunMoreText"));
        QVERIFY(runMore.size() == 1);
        QCOMPARE(runMore.first()->property("text").toString(), QStringLiteral("+3"));

        // Date divider: plain centred muted text, no pill.
        QList<QQuickItem*> dividers = findAll(QStringLiteral("dateDividerText"));
        QVERIFY(!dividers.isEmpty());
        QCOMPARE(dividers.first()->property("text").toString(), QStringLiteral("Today"));
        QCOMPARE(dividers.first()->property("color").value<QColor>(), QColor("#94A7A2"));

        // Link card accent strip and labelled file download button.
        QList<QQuickItem*> accents = findAll(QStringLiteral("linkCardAccent"));
        QVERIFY(accents.size() == 1);
        QVERIFY(qAbs(accents.first()->width() - 3) <= 1);
        QList<QQuickItem*> downloadLabels = findAll(QStringLiteral("fileDownloadLabel"));
        QVERIFY(downloadLabels.size() == 1);
        QCOMPARE(downloadLabels.first()->property("text").toString(), QStringLiteral("Download"));

        // Sidebar typing preview: lowercase, green, not italic.
        QList<QQuickItem*> previews = findAll(QStringLiteral("convPreviewText"));
        QQuickItem* typingText = nullptr;
        for (QQuickItem* item : std::as_const(previews))
            if (item->property("text").toString() == QStringLiteral("typing...")) typingText = item;
        QVERIFY(typingText != nullptr);
        QCOMPARE(typingText->property("color").value<QColor>(), QColor("#7ADB9B"));
        QVERIFY(!typingText->property("font.italic").toBool());
    }

void TestSystem::testWelcomeBentoCountsPinnedAndSync() {
        ZaloClient client;
        ThemeManager themeMgr;
        themeMgr.setThemeMode(4);
        client.setAppLanguage(QStringLiteral("en"));
        client.setLoggedInForTesting(true);
        QSettings().remove(QStringLiteral("replyLater/u-me"));
        client.setMyUidForTesting("u-me");
        emit client.userProfileChanged();
        client.updateMyProfile("Alex Kim", 0, "", "");
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        client.setUserForTesting("u-alex", "Alex Kim", "");
        client.setUserForTesting("u-hidden", "Hidden Person", "");
        client.setUserForTesting("g-class", "Fixture Class", "");
        emit session->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "w1"}, {"cliMsgId", "w1"}, {"uidFrom", "u-alex"}, {"idTo", "u-me"},
                        {"msgType", "webchat"}, {"content", "Can you send the notes?"}, {"ts", QString::number(now - 30000)}},
            QJsonObject{{"msgId", "w2"}, {"cliMsgId", "w2"}, {"uidFrom", "u-hidden"}, {"idTo", "u-me"},
                        {"msgType", "webchat"}, {"content", "SECRET-HIDDEN-TEXT"}, {"ts", QString::number(now - 20000)}},
            QJsonObject{{"msgId", "w3"}, {"cliMsgId", "w3"}, {"uidFrom", "u-alex"}, {"idTo", "g-class"},
                        {"msgType", "webchat"}, {"content", "Merry Christmas!"}, {"ts", QString::number(now - 10000)}}},
            false, true);
        client.selectConversation("u-alex", "Alex Kim", "");
        QVERIFY(client.saveReplyLater(QStringLiteral("w1")));
        client.selectConversation("", "", "");
        client.conversationModel()->setPinned("u-alex", true);
        client.conversationModel()->setPinned("u-hidden", true);
        emit session->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "w4"}, {"cliMsgId", "w4"}, {"uidFrom", "u-alex"}, {"idTo", "u-me"},
                        {"msgType", "webchat"}, {"content", "second unread"}, {"ts", QString::number(now)}}},
            false, false);
        emit session->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "w5"}, {"cliMsgId", "w5"}, {"uidFrom", "u-alex"}, {"idTo", "g-class"},
                        {"msgType", "webchat"}, {"content", "group unread"}, {"ts", QString::number(now + 1)}}},
            true, false);
        client.conversationModel()->setPinned("g-class", true);
        client.setHiddenThreadsForTesting({"u-hidden"});
        QVERIFY(!client.isConversationHidden("u-alex"));

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1600, 900);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(800);

        std::function<QQuickItem*(QQuickItem*, const QString&)> findFirst = [&](QQuickItem* root, const QString& name) -> QQuickItem* {
            if (!root) return nullptr;
            if (root->objectName() == name && root->isVisible()) return root;
            for (QQuickItem* child : root->childItems())
                if (QQuickItem* hit = findFirst(child, name)) return hit;
            return nullptr;
        };
        std::function<void(QQuickItem*, QStringList&)> collectText = [&](QQuickItem* root, QStringList& out) {
            if (!root) return;
            if (QString::fromLatin1(root->metaObject()->className()).contains(QStringLiteral("Text")))
                out << root->property("text").toString();
            for (QQuickItem* child : root->childItems()) collectText(child, out);
        };

        QQuickItem* greeting = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((greeting = findFirst(window->contentItem(), QStringLiteral("welcomeGreeting"))) != nullptr, 5000);
        const QString greetingText = greeting->property("text").toString();
        QVERIFY2(greetingText.contains(QStringLiteral("Alex")), qPrintable(greetingText));
        QVERIFY(greetingText.contains(QStringLiteral("Good morning"))
                || greetingText.contains(QStringLiteral("Good afternoon"))
                || greetingText.contains(QStringLiteral("Good evening")));

        // Unread chats: Alex + group = 2 chats; the hidden chat is never counted.
        QQuickItem* unreadCount = findFirst(window->contentItem(), QStringLiteral("welcomeUnreadCount"));
        QVERIFY(unreadCount != nullptr);
        QCOMPARE(unreadCount->property("text").toString(), QStringLiteral("2"));
        QQuickItem* replyCount = findFirst(window->contentItem(), QStringLiteral("welcomeReplyCount"));
        QVERIFY(replyCount != nullptr);
        QCOMPARE(replyCount->property("text").toString(), QStringLiteral("1"));

        // Pinned people: Alex only (hidden person and pinned group excluded).
        QQuickItem* pinnedTile = findFirst(window->contentItem(), QStringLiteral("welcomePinnedTile"));
        QVERIFY(pinnedTile != nullptr);
        std::function<int(QQuickItem*, const QString&)> countNamed = [&](QQuickItem* root, const QString& name) -> int {
            int n = (root && root->objectName() == name && root->isVisible()) ? 1 : 0;
            if (root)
                for (QQuickItem* child : root->childItems()) n += countNamed(child, name);
            return n;
        };
        QCOMPARE(countNamed(window->contentItem(), QStringLiteral("welcomePinnedPerson")), 1);

        // No message text anywhere on the welcome bento, hidden text included.
        QStringList texts;
        collectText(pinnedTile->parentItem(), texts);
        const QString joined = texts.join(QStringLiteral("\n"));
        QVERIFY(!joined.contains(QStringLiteral("SECRET-HIDDEN-TEXT")));
        QVERIFY(!joined.contains(QStringLiteral("Can you send the notes?")));
        QVERIFY(!joined.contains(QStringLiteral("Hidden Person")));
        QVERIFY(!joined.contains(QStringLiteral("Fixture Class")));

        // Sync tile only while syncing, with the real step/status.
        QCOMPARE(findFirst(window->contentItem(), QStringLiteral("welcomeSyncTile")), nullptr);
        client.setMobileSyncStateForTesting(3, QStringLiteral("Importing messages (1/2 conversations)..."), 55);
        QTRY_VERIFY_WITH_TIMEOUT(findFirst(window->contentItem(), QStringLiteral("welcomeSyncTile")) != nullptr, 3000);
        QQuickItem* step = findFirst(window->contentItem(), QStringLiteral("welcomeSyncStep"));
        QVERIFY(step != nullptr);
        QVERIFY(step->property("text").toString().contains(QStringLiteral("Importing messages")));
        QTest::qWait(400);
        window->grabWindow().save(QStringLiteral("test_chat_welcome.png"));
        client.setMobileSyncStateForTesting(4, QString(), 100);
        QTest::qWait(300);
        QCOMPARE(findFirst(window->contentItem(), QStringLiteral("welcomeSyncTile")), nullptr);
        QVERIFY(client.removeReplyLater(QStringLiteral("w1")));
    }

void TestSystem::testProfileBentoShowsOnlyRealDetails() {
        ZaloClient client;
        ThemeManager themeMgr;
        themeMgr.setThemeMode(4);
        client.setAppLanguage(QStringLiteral("en"));
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        emit session->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "p1"}, {"cliMsgId", "p1"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                        {"msgType", "chat.photo"},
                        {"content", QJsonObject{{"thumb", "https://expired.invalid/shared.jpg"},
                                                 {"href", "https://expired.invalid/shared.jpg"}, {"title", ""}}},
                        {"ts", QString::number(now - 120000)}},
            QJsonObject{{"msgId", "f1"}, {"cliMsgId", "f1"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                        {"msgType", "share.file"},
                        {"content", QJsonObject{{"title", "fixture-notes.pdf"}, {"href", "https://example.com/n.pdf"},
                                                 {"params", "{\"fileSize\":\"1234\",\"fileExt\":\"pdf\"}"}}},
                        {"ts", QString::number(now - 60000)}}},
            false, true);
        client.selectConversation("u-peer", "Fixture Peer", "");
        client.setMyUidForTesting("u-me");
        client.setOnlineIdsForTesting({"u-peer"});
        client.conversationModel()->setPinned("u-peer", true);
        client.updateMyProfile("Alex Kim", 0, "15/03/1995", "");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1600, 900);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(800);

        auto visibleProp = [&](const QString& name) -> bool {
            auto* item = window->findChild<QQuickItem*>(name);
            return item != nullptr && item->property("visible").toBool();
        };
        std::function<int(QQuickItem*, const QString&)> countNamed = [&](QQuickItem* root, const QString& name) -> int {
            int n = (root && root->objectName() == name && root->isVisible()) ? 1 : 0;
            if (root)
                for (QQuickItem* child : root->childItems()) n += countNamed(child, name);
            return n;
        };

        client.viewProfile("u-peer");
        QTest::qWait(700);

        auto* presence = window->findChild<QQuickItem*>(QStringLiteral("profilePresenceText"));
        QVERIFY(presence != nullptr);
        QCOMPARE(presence->property("text").toString(), QStringLiteral("Active now"));
        QVERIFY(visibleProp(QStringLiteral("profileMessageBtn")));
        QVERIFY(visibleProp(QStringLiteral("profileCallBtn")));
        QVERIFY(visibleProp(QStringLiteral("profileVideoBtn")));
        QVERIFY(visibleProp(QStringLiteral("profileHideBtn")));
        QVERIFY(visibleProp(QStringLiteral("profileChatSettingsTile")));
        auto* pinSwitch = window->findChild<QQuickItem*>(QStringLiteral("profilePinSwitch"));
        QVERIFY(pinSwitch != nullptr);
        QVERIFY(pinSwitch->property("checked").toBool());
        auto* muteSwitch = window->findChild<QQuickItem*>(QStringLiteral("profileMuteSwitch"));
        QVERIFY(muteSwitch != nullptr);
        QVERIFY(!muteSwitch->property("checked").toBool());
        QVERIFY(visibleProp(QStringLiteral("profileSharedPhotosTile")));
        QVERIFY(countNamed(window->contentItem(), QStringLiteral("profileSharedPhotoCell")) >= 1);
        QVERIFY(visibleProp(QStringLiteral("profileFilesTile")));
        QVERIFY(countNamed(window->contentItem(), QStringLiteral("profileSharedFileRow")) >= 1);
        // No phone in the fixture profile: the row must not be shown at all.
        QVERIFY(!visibleProp(QStringLiteral("profilePhoneRow")));
        QTest::qWait(300);
        window->grabWindow().save(QStringLiteral("test_chat_profile.png"));

        // Hidden chat: shared media and chat settings must disappear.
        client.setHiddenThreadsForTesting({"u-peer"});
        client.viewProfile("u-peer");
        QTest::qWait(600);
        QVERIFY(!visibleProp(QStringLiteral("profileSharedPhotosTile")));
        QVERIFY(!visibleProp(QStringLiteral("profileFilesTile")));
        QVERIFY(!visibleProp(QStringLiteral("profileChatSettingsTile")));
        auto* hideBtn = window->findChild<QQuickItem*>(QStringLiteral("profileHideBtn"));
        QVERIFY(hideBtn != nullptr);
        QVERIFY(hideBtn->property("text").toString().contains(QStringLiteral("Unhide")));

        // Own profile: no call/hide/chat-settings/shared tiles; real birthday shown.
        client.setHiddenThreadsForTesting({});
        client.openUserProfile();
        QTest::qWait(600);
        QVERIFY(!visibleProp(QStringLiteral("profileCallBtn")));
        QVERIFY(!visibleProp(QStringLiteral("profileVideoBtn")));
        QVERIFY(!visibleProp(QStringLiteral("profileChatSettingsTile")));
        QVERIFY(!visibleProp(QStringLiteral("profileSharedPhotosTile")));
        QVERIFY(visibleProp(QStringLiteral("profileBirthdayRow")));
        auto* birthday = window->findChild<QQuickItem*>(QStringLiteral("profileBirthdayValue"));
        QVERIFY(birthday != nullptr);
        QCOMPARE(birthday->property("text").toString(), QStringLiteral("15 March"));
    }

void TestSystem::testUploadTrayShowsProgressAndCancel() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        emit session->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "9951"}, {"cliMsgId", "9951"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                        {"msgType", "webchat"}, {"content", "hi"}, {"ts", QString::number(now - 60000)}}},
            false, true);
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        client.selectConversation("u-peer", "Fixture Peer", "");
        client.setMyUidForTesting("u-me");
        client.addUploadForTesting(QStringLiteral("local-up1"), QStringLiteral("Trip photos.zip"),
                                   25165824, 15099494, QStringLiteral("u-peer"));

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(600);

        std::function<QQuickItem*(QQuickItem*, const QString&)> findFirst = [&](QQuickItem* root, const QString& name) -> QQuickItem* {
            if (!root) return nullptr;
            if (root->objectName() == name && root->isVisible()) return root;
            for (QQuickItem* child : root->childItems())
                if (QQuickItem* hit = findFirst(child, name)) return hit;
            return nullptr;
        };
        QQuickItem* tray = nullptr;
        QTRY_VERIFY_WITH_TIMEOUT((tray = findFirst(window->contentItem(), QStringLiteral("uploadTray"))) != nullptr, 5000);
        QQuickItem* percent = findFirst(window->contentItem(), QStringLiteral("uploadPercentText"));
        QVERIFY(percent != nullptr);
        QCOMPARE(percent->property("text").toString(), QStringLiteral("60%"));
        QQuickItem* name = findFirst(window->contentItem(), QStringLiteral("uploadNameText"));
        QVERIFY(name != nullptr);
        QVERIFY(name->property("text").toString().contains(QStringLiteral("Trip photos.zip")));

        window->grabWindow().save(QStringLiteral("/workspace/build/ui_upload_tray.png"));
        QQuickItem* cancelBtn = findFirst(window->contentItem(), QStringLiteral("uploadCancelBtn"));
        QVERIFY(cancelBtn != nullptr);
        const QPointF center = cancelBtn->mapToScene(QPointF(cancelBtn->width() / 2.0, cancelBtn->height() / 2.0));
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
        QTest::qWait(200);
        QVERIFY(client.uploadCancelledForTesting(QStringLiteral("local-up1")));
    }

void TestSystem::testDropFilesAskBeforeSending() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        emit session->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "9961"}, {"cliMsgId", "9961"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                        {"msgType", "webchat"}, {"content", "hi"}, {"ts", QString::number(now - 60000)}}},
            false, true);
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        client.selectConversation("u-peer", "Fixture Peer", "");
        client.setMyUidForTesting("u-me");

        const QString dropPath = QDir::temp().filePath(QStringLiteral("sen-drop-test-%1.txt").arg(QRandomGenerator::global()->generate()));
        {
            QFile f(dropPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("dropped hello");
        }

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(600);
        auto* chatArea = window->findChild<QQuickItem*>(QStringLiteral("chatArea"));
        QVERIFY(chatArea != nullptr);
        const int rowsBefore = client.messageModel()->rowCount();

        const QStringList urls{QUrl::fromLocalFile(dropPath).toString()};
        QVERIFY(QMetaObject::invokeMethod(chatArea, "stageDroppedFiles", Q_ARG(QVariant, QVariant(urls))));
        QTest::qWait(300);
        // Staged only: nothing sent until the user confirms.
        QCOMPARE(client.messageModel()->rowCount(), rowsBefore);
        auto* dialog = window->findChild<QObject*>(QStringLiteral("dropConfirmDialog"));
        QVERIFY(dialog != nullptr);
        QTRY_VERIFY(dialog->property("visible").toBool());

        QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
        QTest::qWait(300);
        QCOMPARE(client.messageModel()->rowCount(), rowsBefore + 1);

        // Rejecting a second drop sends nothing.
        QVERIFY(QMetaObject::invokeMethod(chatArea, "stageDroppedFiles", Q_ARG(QVariant, QVariant(urls))));
        QTest::qWait(300);
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
        QTest::qWait(200);
        QCOMPARE(client.messageModel()->rowCount(), rowsBefore + 1);
        QFile::remove(dropPath);
    }

void TestSystem::testDelayedLoadingPlaceholderAppearsAfter300ms() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        emit session->messagesReceived(QJsonArray{
            QJsonObject{{"msgId", "9971"}, {"cliMsgId", "9971"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
                        {"msgType", "webchat"}, {"content", "hi"}, {"ts", QString::number(now - 60000)}}},
            false, true);
        client.setUserForTesting("u-peer", "Fixture Peer", "");
        client.selectConversation("u-peer", "Fixture Peer", "");
        client.setMyUidForTesting("u-me");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(400);

        auto* placeholder = window->findChild<QQuickItem*>(QStringLiteral("historyPlaceholder"));
        QVERIFY(placeholder != nullptr);
        QVERIFY(!placeholder->isVisible());

        client.setLoadingHistoryForTesting(true);
        QTest::qWait(120);
        QVERIFY2(!placeholder->isVisible(), "placeholder flashed before 300ms");
        QTRY_VERIFY_WITH_TIMEOUT(placeholder->isVisible(), 3000);
        QVERIFY(placeholder->height() > 60);

        client.setLoadingHistoryForTesting(false);
        QTest::qWait(200);
        QVERIFY(!placeholder->isVisible());
    }

void TestSystem::testWebcontentSystemMessagesAndAppOnlyLinks() {
        ZaloClient client;
        client.setAppLanguage("vi");
        const QString birthdayParams = QString::fromUtf8(QJsonDocument(QJsonObject{
            {"item", QJsonObject{{"zinstantdata_id", "templateId=14030"}, {"data_type", 2}, {"version", 1}}},
            {"type", 11},
            {"customMsg", QJsonObject{{"msg", QJsonObject{
                {"en", "Celebrate Fixture Friend's birthday today (01/01) with your best wishes!"},
                {"vi", QString::fromUtf8("Hôm nay (01/01) là sinh nhật của Fixture Friend, hãy gửi một lời chúc!")}}},
                {"highLightsV2", QJsonArray{}}}}}).toJson(QJsonDocument::Compact));
        const QString noticeParams = QString::fromUtf8(QJsonDocument(QJsonObject{
            {"item", QJsonObject{{"zinstantdata_id", "templateId=99999"}}},
            {"type", 5},
            {"customMsg", QJsonObject{{"msg", QJsonObject{{"en", "Fixture notice"},
                                                          {"vi", QString::fromUtf8("Fixture thông báo")}}}}}}).toJson(QJsonDocument::Compact));
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto msg = [](const QString& id, qint64 ts, const QJsonObject& content) {
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", "u-sys-fixture"}, {"idTo", "u-me"},
                               {"msgType", "chat.webcontent"}, {"content", content}, {"ts", QString::number(ts)}};
        };
        emit client.apiClient()->session()->messagesReceived(QJsonArray{
            msg("7101", now - 2000, QJsonObject{{"title", "Celebrate Fixture Friend's birthday today (01/01) with your best wishes!"},
                                                {"href", ""}, {"params", birthdayParams}}),
            msg("7102", now - 1000, QJsonObject{{"title", "Fixture notice"}, {"href", ""}, {"params", noticeParams}})},
            false, true);
        client.selectConversation("u-sys-fixture", "Fixture Friend", "");
        auto* m = client.messageModel();
        QCOMPARE(m->rowCount(), 2);
        QCOMPARE(m->data(m->index(0), MessageModel::MessageTypeRole).toString(), QString("ecard"));
        QVERIFY(m->data(m->index(0), MessageModel::TextRole).toString().startsWith(QString::fromUtf8("Hôm nay (01/01)")));
        const QVariantMap extra = m->data(m->index(0), MessageModel::ExtraRole).toMap();
        QCOMPARE(extra.value("ecardType").toString(), QString("1"));
        QVERIFY(extra.value("suggestStickers").toBool());
        QCOMPARE(m->data(m->index(1), MessageModel::MessageTypeRole).toString(), QString("link"));
        QCOMPARE(m->data(m->index(1), MessageModel::TextRole).toString(), QString::fromUtf8("Fixture thông báo"));
        QVERIFY(m->data(m->index(1), MessageModel::HrefRole).toString().isEmpty());

        client.setMyUidForTesting("u-me");
        auto parse = [&client](const QJsonObject& params, const QString& title) {
            return client.toMessageItemForTesting(QJsonObject{
                {"msgId", "7201"}, {"uidFrom", "u-sys-fixture"}, {"idTo", "g-fixture"}, {"msgType", "chat.webcontent"},
                {"ts", "1700000000000"},
                {"content", QJsonObject{{"title", title}, {"href", ""},
                                        {"params", QString::fromUtf8(QJsonDocument(params).toJson(QJsonDocument::Compact))}}}},
                true);
        };
        const MessageItem reminder = parse(QJsonObject{
            {"type", 2}, {"item", QJsonObject{{"zinstantdata_id", "templateId=11366"}}},
            {"customMsg", QJsonObject{
                {"msg", QJsonObject{{"vi", QString::fromUtf8("%1$s đã tạo nhắc hẹn mới cho %2$s %3$s")}}},
                {"highLightsV2", QJsonArray{QJsonObject{{"dpn", "Fixture Member"}, {"uid", "u-other"}},
                                            QJsonObject{{"dpn", "Fixture Me"}, {"uid", "u-me"}}}}}},
            {"actions", QJsonArray{QJsonObject{{"actionType", "action.open.calendar.event"},
                                               {"actionData", QJsonObject{{"eventId", "8801"}}}}}}}, "Fixture title");
        QCOMPARE(reminder.messageType, QString("system"));
        QCOMPARE(reminder.text, QString::fromUtf8("Fixture Member đã tạo nhắc hẹn mới cho Bạn"));
        QCOMPARE(reminder.extra.value("reminderEventId").toString(), QString("8801"));
        QCOMPARE(parse(QJsonObject{{"type", 6}}, "You became group member").text,
                 QString::fromUtf8("Bạn đã trở thành thành viên của nhóm"));
        QCOMPARE(parse(QJsonObject{{"type", 6}}, "You just created the group").text, QString::fromUtf8("Bạn vừa tạo nhóm"));
        const MessageItem owner = parse(QJsonObject{{"type", 19}}, "You were appointed as new group owner");
        QCOMPARE(owner.messageType, QString("system"));
        QCOMPARE(owner.text, QString::fromUtf8("Bạn được bổ nhiệm làm trưởng nhóm"));
        QCOMPARE(parse(QJsonObject{{"type", 34}}, "Fixture safety").messageType, QString("system"));
        QCOMPARE(parse(QJsonObject{{"type", 77}}, "").text,
                 QString::fromUtf8("Tin nhắn chưa hỗ trợ hiển thị trên phiên bản hiện tại"));
        QCOMPARE(parse(QJsonObject{{"type", 77}}, "Fixture other").text, QString("Fixture other"));

        auto parseOne = [&client](const QString& msgType, const QJsonValue& content, qint64 ttl) {
            QJsonObject raw{{"msgId", "7301"}, {"uidFrom", "u-oa-fixture"}, {"idTo", "u-me"}, {"msgType", msgType},
                            {"ts", "1700000000000"}, {"content", content}};
            if (ttl > 0) raw.insert("ttl", ttl);
            return client.toMessageItemForTesting(raw, false);
        };
        const MessageItem oaNotice = parseOne("chat.webcontent", QJsonObject{
            {"title", "Fixture OA title"}, {"description", "Fixture OA body"}, {"href", ""},
            {"params", QString::fromUtf8(QJsonDocument(QJsonObject{{"type", 2}}).toJson(QJsonDocument::Compact))}}, 17459000);
        QCOMPARE(oaNotice.messageType, QString("link"));
        QVERIFY(oaNotice.href.isEmpty());
        QCOMPARE(oaNotice.text, QString("Fixture OA title"));
        QCOMPARE(oaNotice.extra.value("desc").toString(), QString("Fixture OA body"));
        QVERIFY(!oaNotice.extra.contains("expireOn"));
        const MessageItem oaList = parseOne("chat.list.action", QJsonObject{
            {"title", "Fixture login notice"}, {"description", "Fixture device line"}, {"href", ""},
            {"action", "action.open.logindevices"}, {"type", "l.a.header.only"}}, 0);
        QCOMPARE(oaList.messageType, QString("link"));
        QCOMPARE(oaList.extra.value("desc").toString(), QString("Fixture device line"));
        QCOMPARE(client.toMessageItemForTesting(QJsonObject{
            {"msgId", "7302"}, {"uidFrom", "u-oa-fixture"}, {"idTo", "g-fixture"}, {"msgType", "chat.list.action"},
            {"ts", "1700000000000"}, {"content", QJsonObject{{"title", "Fixture group line"}, {"href", ""}}}}, true).messageType,
            QString("system"));
        auto customParams = [](int type, const QString& tpl, const QString& vi) {
            return QString::fromUtf8(QJsonDocument(QJsonObject{{"type", type}, {"item", QJsonObject{{"zinstantdata_id", tpl}}},
                {"customMsg", QJsonObject{{"msg", QJsonObject{{"vi", vi}}}}}}).toJson(QJsonDocument::Compact));
        };
        const MessageItem accepted = parseOne("chat.webcontent", QJsonObject{{"title", "Fixture"}, {"href", ""},
            {"params", customParams(9, "", QString::fromUtf8("Fixture Friend đã đồng ý kết bạn"))}}, 0);
        QCOMPARE(accepted.messageType, QString("system"));
        const MessageItem order = parseOne("chat.webcontent", QJsonObject{{"title", "Fixture"}, {"href", ""},
            {"params", customParams(27, "templateId=10904", QString::fromUtf8("Fixture greeting\nFixture order line"))}}, 0);
        QCOMPARE(order.messageType, QString("link"));
        QCOMPARE(order.text, QString("Fixture greeting"));
        QCOMPARE(order.extra.value("desc").toString(), QString("Fixture order line"));
        QCOMPARE(parseOne("chat.webcontent", QJsonObject{{"title", "Fixture safety"}, {"href", ""},
            {"params", QString::fromUtf8(QJsonDocument(QJsonObject{{"type", 34}}).toJson(QJsonDocument::Compact))}}, 0).text,
            QString::fromUtf8("Zalo gửi thông báo về an toàn tài khoản của bạn"));

        // Pin/unpin notices arrive as server webcontent/text in either
        // language; they must render as small centred system notices in the
        // app's language, never as a link/text bubble.
        auto pinNotice = [&](const QString& viText) {
            return parseOne("chat.webcontent", QJsonObject{{"title", "Fixture"}, {"href", ""},
                {"params", customParams(2, "", viText)}}, 0);
        };
        const MessageItem pinVi = pinNotice(QString::fromUtf8("Fixture Member đã ghim một tin nhắn"));
        QCOMPARE(pinVi.messageType, QString("system"));
        QCOMPARE(pinVi.text, QString::fromUtf8("Fixture Member đã ghim một tin nhắn"));
        client.setAppLanguage(QStringLiteral("en"));
        QCOMPARE(pinNotice(QString::fromUtf8("Fixture Member đã ghim một tin nhắn")).text,
                 QStringLiteral("Fixture Member pinned a message"));
        QCOMPARE(pinNotice(QString::fromUtf8("Fixture Member đã bỏ ghim tin nhắn")).text,
                 QStringLiteral("Fixture Member unpinned a message"));
        const MessageItem pinEnAsText = parseOne("webchat", QStringLiteral("Fixture Member pinned a message"), 0);
        QCOMPARE(pinEnAsText.messageType, QString("system"));
        QCOMPARE(pinEnAsText.text, QStringLiteral("Fixture Member pinned a message"));
        client.setAppLanguage(QStringLiteral("vi"));
        QCOMPARE(parseOne("webchat", QStringLiteral("Fixture Member pinned a message"), 0).text,
                 QString::fromUtf8("Fixture Member đã ghim một tin nhắn"));
        const MessageItem merelyMentioningPin = parseOne("webchat",
            QString::fromUtf8("Lan đã ghim một tin nhắn hôm qua"), 0);
        QCOMPARE(merelyMentioningPin.messageType, QString("text"));
        QCOMPARE(merelyMentioningPin.text, QString::fromUtf8("Lan đã ghim một tin nhắn hôm qua"));

        QCOMPARE(ZaloOfflineStore::expiryOf(QJsonObject{{"msgType", "chat.webcontent"}, {"ttl", 86400000}}, 1000), qint64(0));
        QCOMPARE(ZaloOfflineStore::expiryOf(QJsonObject{{"msgType", "chat.list.action"}, {"ttl", 17459000}}, 1000), qint64(0));
        QCOMPARE(ZaloOfflineStore::expiryOf(QJsonObject{{"msgType", "chat.ecard"}, {"ttl", 86400000}}, 1000), qint64(0));
        QCOMPARE(ZaloOfflineStore::expiryOf(QJsonObject{{"msgType", "webchat"}, {"ttl", 60000}}, 1000), qint64(61000));
        QCOMPARE(ZaloOfflineStore::expiryOf(QJsonObject{{"msgType", "webchat"}}, 1000), qint64(0));

        QVERIFY(ZaloClient::isAppOnlyLink("https://zalo.me/v/video/1000000000000000001?source=fixture&type=0"));
        QVERIFY(ZaloClient::isAppOnlyLink("https://zalo.me/s/1000000000000000002?utm_source=fixture"));
        QVERIFY(ZaloClient::isAppOnlyLink("https://zalo.video/s/FIXTURE"));
        QVERIFY(!ZaloClient::isAppOnlyLink("https://zalo.me/g/fixture01"));
        QVERIFY(!ZaloClient::isAppOnlyLink("https://example.com/v/video/1"));
        QSignalSpy appLink(&client, &ZaloClient::appOnlyLinkRequested);
        client.openLink("https://zalo.me/v/video/1000000000000000001", "Fixture video", "");
        QCOMPARE(appLink.count(), 1);
        QCOMPARE(appLink.at(0).at(1).toString(), QString("Fixture video"));
        const QVariantMap qr = client.qrModules("https://zalo.me/v/video/1000000000000000001");
        const int size = qr.value("size").toInt();
        QVERIFY(size >= 21);
        QCOMPARE(qr.value("modules").toList().size(), size * size);
    }

void TestSystem::testAntiPeekingQuickSwitch() {
        ZaloClient client;
        SystemTrayController tray;
        QObject::connect(&tray, &SystemTrayController::antiPeekingToggled, &client, &ZaloClient::setAntiPeeking);
        QObject::connect(&client, &ZaloClient::settingsChanged, &tray, [&]() { tray.setAntiPeeking(client.antiPeeking()); });
        client.confirmAntiPeeking(false);
        // Toggling anti-peeking only requests the PIN flow; the state
        // changes in confirmAntiPeeking (zalo_client_profile.cpp).
        QSignalSpy flowSpy(&client, &ZaloClient::hiddenFlowRequested);
        emit tray.antiPeekingToggled(true);
        QCOMPARE(flowSpy.count(), 1);
        QCOMPARE(flowSpy.first().at(0).toString(), QStringLiteral("antiPeekOn"));
        QCOMPARE(client.antiPeeking(), false);
        client.confirmAntiPeeking(true);
        QCOMPARE(client.antiPeeking(), true);
        client.setAntiPeeking(false);
        QCOMPARE(flowSpy.count(), 2);
        QCOMPARE(flowSpy.at(1).at(0).toString(), QStringLiteral("antiPeekOff"));
        QCOMPARE(client.antiPeeking(), true);
        client.confirmAntiPeeking(false);
        QCOMPARE(client.antiPeeking(), false);
    }

void TestSystem::testComposeGuiPathsAndMounts() {
        QFile file(QDir(QStringLiteral(SEN_SOURCE_DIR)).filePath(QStringLiteral("docker-compose.yml")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString compose = QString::fromUtf8(file.readAll());
        QVERIFY(!compose.contains(QStringLiteral("/workspace/build/zalos")));
        QVERIFY(compose.contains(QStringLiteral("/workspace/build/sen --test-gui")));
        QVERIFY(!compose.contains(QStringLiteral("dist/Zalos-")));
        QVERIFY(compose.contains(QStringLiteral("dist/Sen-*.AppImage")));
        const QRegularExpression serviceRe(QStringLiteral("(?m)^  ([a-z0-9-]+):\\s*$"));
        QRegularExpressionMatchIterator it = serviceRe.globalMatch(compose);
        QVector<QPair<QString, int>> services;
        while (it.hasNext()) {
            const auto m = it.next();
            services.append({m.captured(1), int(m.capturedStart())});
        }
        QVERIFY(!services.isEmpty());
        for (int i = 0; i < services.size(); ++i) {
            const int start = services[i].second;
            const int end = i + 1 < services.size() ? services[i + 1].second : compose.size();
            const QString block = compose.mid(start, end - start);
            if (!block.contains(QStringLiteral("cmake")) && !block.contains(QStringLiteral("build-appimage.sh")))
                continue;
            QVERIFY2(!block.contains(QStringLiteral("chatplus-rust")),
                     qPrintable(QStringLiteral("compose service still references Rust: ") + services[i].first));
        }
    }

void TestSystem::testLocalFileRiskGate() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto write = [&dir](const QString& name, const QByteArray& data, bool exec = false) {
            const QString path = dir.filePath(name);
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly)) return QString();
            f.write(data);
            f.close();
            if (exec && !QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
                return QString();
            return path;
        };
        const QString desktop = write(QStringLiteral("evil.desktop"), QByteArray("[Desktop Entry]\nExec=evil\n"));
        const QString script = write(QStringLiteral("run.sh"), QByteArray("#!/bin/sh\nexit 0\n"), true);
        const QString scriptNoExec = write(QStringLiteral("notes.sh"), QByteArray("echo hi\n"));
        const QString elf = write(QStringLiteral("blob"), QByteArray("\x7f" "ELF...."));
        const QString txt = write(QStringLiteral("notes.txt"), QByteArray("hello\n"));
        const QString png = write(QStringLiteral("pic.png"), QByteArray("\x89PNG\r\n\x1a\n", 8));
        QVERIFY(!desktop.isEmpty() && !script.isEmpty() && !scriptNoExec.isEmpty() && !elf.isEmpty()
                && !txt.isEmpty() && !png.isEmpty());

        using Risk = ZaloClient::LocalFileRisk;
        QVERIFY(ZaloClient::localFileRisk(desktop) == Risk::Blocked);
        QVERIFY(ZaloClient::localFileRisk(script) == Risk::Dangerous);
        QVERIFY(ZaloClient::localFileRisk(scriptNoExec) == Risk::Dangerous);
        QVERIFY(ZaloClient::localFileRisk(elf) == Risk::Dangerous);
        QVERIFY(ZaloClient::localFileRisk(txt) == Risk::Safe);
        QVERIFY(ZaloClient::localFileRisk(png) == Risk::Safe);

        ZaloClient client;
        QSignalSpy dangerSpy(&client, &ZaloClient::dangerousFileOpenRequested);
        QSignalSpy noticeSpy(&client, &ZaloClient::notice);
        QVERIFY(!client.openLocalFileForTesting(desktop));
        QCOMPARE(dangerSpy.count(), 0);
        QVERIFY(noticeSpy.count() >= 1);
        QVERIFY(!client.openLocalFileForTesting(script));
        QCOMPARE(dangerSpy.count(), 1);
        QCOMPARE(dangerSpy.first().at(0).toString(), script);
        const int dangerBefore = dangerSpy.count();
        client.openLocalFileForTesting(txt);
        QCOMPARE(dangerSpy.count(), dangerBefore);
        client.confirmOpenLocalFile(script);
        QCOMPARE(dangerSpy.count(), dangerBefore);

        // Trusted media path (app cache): safe image opens without the danger
        // gate; a received-style file:// link still warns and is blocked.
        client.openMediaFileExternally(png);
        QCOMPARE(dangerSpy.count(), dangerBefore);
        const int noticesBefore = noticeSpy.count();
        QVERIFY(!client.openExternalUrl(QStringLiteral("file://") + png));
        QVERIFY(noticeSpy.count() > noticesBefore);
        QCOMPARE(dangerSpy.count(), dangerBefore);
    }

void TestSystem::testLinkScanRoutingSpy() {
        Sen::Core::Network::ZaloClient client;
        QStringList scanned;
        client.setScanUrlForTesting([&scanned](const QString& url) { scanned << url; });
        QSignalSpy appLink(&client, &Sen::Core::Network::ZaloClient::appOnlyLinkRequested);
        client.openLink(QStringLiteral("https://example.com/fixture?a=1"), QString(), QString());
        client.openLink(QStringLiteral("https://zalo.me/v/video/1000000000000000001"), QStringLiteral("Fixture"), QString());
        QCOMPARE(scanned, QStringList{QStringLiteral("https://example.com/fixture?a=1")});
        QCOMPARE(appLink.count(), 1);
    }

void TestSystem::testImageClickOpensPreview() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString p1 = dir.filePath(QStringLiteral("p1.png"));
        const QString p2 = dir.filePath(QStringLiteral("p2.png"));
        QImage img1(16, 16, QImage::Format_RGBA8888);
        img1.fill(Qt::red);
        QVERIFY(img1.save(p1, "PNG"));
        QImage img2(16, 16, QImage::Format_RGBA8888);
        img2.fill(Qt::blue);
        QVERIFY(img2.save(p2, "PNG"));

        ZaloClient client;
        ThemeManager themeMgr;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));

        ConversationItem conv;
        conv.id = QStringLiteral("u-img-chat");
        conv.name = QStringLiteral("Photo Friend");
        client.conversationModel()->setConversations({conv});
        client.selectConversation(conv.id, conv.name, QString());

        const QString u1 = QUrl::fromLocalFile(p1).toString();
        const QString u2 = QUrl::fromLocalFile(p2).toString();
        MessageItem m1;
        m1.id = QStringLiteral("m-img-1");
        m1.messageType = QStringLiteral("image");
        m1.senderId = conv.id;
        m1.senderName = conv.name;
        m1.mediaUrl = u1;
        m1.href = u1;
        m1.ts = 1700000000000LL;
        MessageItem m2;
        m2.id = QStringLiteral("m-img-2");
        m2.messageType = QStringLiteral("image");
        m2.senderId = conv.id;
        m2.senderName = conv.name;
        m2.mediaUrl = u2;
        m2.href = u2;
        m2.ts = 1700001000000LL;
        client.messageModel()->mergeMessages(conv.id, {m1, m2});

        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("avatar"), new AvatarImageProvider);
        engine.addImageProvider(QStringLiteral("cover"), new AvatarImageProvider(false));
        engine.addImageProvider(QStringLiteral("media"), new AvatarImageProvider(false));
        engine.addImageProvider(QStringLiteral("icon"), new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath(QStringLiteral("qrc:/"));
        engine.addImportPath(QStringLiteral("qrc:/qt/qml"));
        loadMainWindow(engine);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto findItems = [&](const QString& name) {
            QList<QQuickItem*> out;
            std::function<void(QQuickItem*)> walk = [&](QQuickItem* item) {
                if (!item) return;
                if (item->objectName() == name) out.append(item);
                for (QQuickItem* c : item->childItems()) walk(c);
            };
            walk(window->contentItem());
            return out;
        };
        QTRY_VERIFY_WITH_TIMEOUT(findItems(QStringLiteral("mediaClickArea")).size() >= 2, 2000);
        const auto areas = findItems(QStringLiteral("mediaClickArea"));
        QQuickItem* target = areas.last();
        QTRY_VERIFY_WITH_TIMEOUT(target->isVisible() && target->width() > 0 && target->height() > 0, 1000);
        const QPoint center = target->mapToScene(QPointF(target->width() / 2.0, target->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center);

        QTRY_VERIFY_WITH_TIMEOUT(!findItems(QStringLiteral("imageViewerRoot")).isEmpty(), 2000);
        QQuickItem* viewer = findItems(QStringLiteral("imageViewerRoot")).first();
        QTRY_VERIFY_WITH_TIMEOUT(viewer->isVisible(), 1000);
        QCOMPARE(viewer->property("count").toInt(), 2);
        QCOMPARE(viewer->property("currentUrl").toString(), u2);

        const auto flicks = findItems(QStringLiteral("imageViewerToolsFlick"));
        QCOMPARE(flicks.size(), 1);
        QQuickItem* toolsFlick = flicks.first();
        QTRY_VERIFY_WITH_TIMEOUT(toolsFlick->width() >= 250 && toolsFlick->height() >= 36, 1000);

        const auto strips = findItems(QStringLiteral("imageViewerToolsStrip"));
        QCOMPARE(strips.size(), 1);
        QQuickItem* toolsStrip = strips.first();
        QTRY_VERIFY_WITH_TIMEOUT(toolsStrip->width() >= 250 && toolsStrip->height() >= 36, 1000);
        for (QQuickItem* child : toolsStrip->childItems()) {
            if (child->isVisible()) {
                QVERIFY2(child->width() >= 32 && child->height() >= 36, "Top toolbar button collapsed");
            }
        }

        viewer->setProperty("annotating", true);
        const auto annRows = findItems(QStringLiteral("imageViewerAnnotateRow"));
        QCOMPARE(annRows.size(), 1);
        QQuickItem* annRow = annRows.first();
        QTRY_VERIFY_WITH_TIMEOUT(annRow->isVisible() && annRow->width() > 200 && annRow->height() >= 32, 1000);
        int visibleButtons = 0;
        for (QQuickItem* child : annRow->childItems()) {
            if (child->isVisible() && child->width() > 1) {
                ++visibleButtons;
                QVERIFY2(child->width() >= 22 && child->height() >= 22, "Annotate toolbar item collapsed");
            }
        }
        QVERIFY(visibleButtons >= 11);
        window->grabWindow().save(QStringLiteral("test_image_viewer_annotating.png"));

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(findItems(QStringLiteral("imageViewerRoot")).isEmpty(), 1000);
    }

void TestSystem::testSidebarTypeFilterStranger() {
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting("u-me");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("media", new AvatarImageProvider(false));
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        QTest::qWait(300);

        ConversationItem friendConv;
        friendConv.id = QStringLiteral("u-friend");
        friendConv.name = QStringLiteral("Friend A");
        friendConv.isGroup = false;
        ConversationItem strangerConv;
        strangerConv.id = QStringLiteral("u-stranger");
        strangerConv.name = QStringLiteral("Stranger B");
        strangerConv.isGroup = false;
        ConversationItem myDocs;
        myDocs.id = QStringLiteral("u-docs");
        myDocs.name = QStringLiteral("My Documents");
        myDocs.isGroup = false;
        client.conversationModel()->setFriendContext({QStringLiteral("u-friend")}, {}, QStringLiteral("u-me"), true);
        client.conversationModel()->setConversations({friendConv, strangerConv, myDocs});
        QCOMPARE(client.conversationModel()->rowCount(), 3);

        auto* btn = window->findChild<QQuickItem*>(QStringLiteral("typeFilterButton"));
        QVERIFY(btn != nullptr);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          btn->mapToScene(QPointF(btn->width() / 2, btn->height() / 2)).toPoint());
        QTest::qWait(100);

        auto* menu = window->findChild<QObject*>(QStringLiteral("typeFilterMenu"));
        QVERIFY(menu != nullptr);
        QTRY_VERIFY(menu->property("opened").toBool());

        auto* groupRow = window->findChild<QQuickItem*>(QStringLiteral("typeFilterGroup"));
        QVERIFY(groupRow != nullptr);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          groupRow->mapToScene(QPointF(groupRow->width() / 2, groupRow->height() / 2)).toPoint());
        QTest::qWait(100);
        QCOMPARE(client.conversationModel()->typeFilter(), QStringLiteral("group"));

        QMetaObject::invokeMethod(menu, "open");
        QTest::qWait(100);
        auto* strangerRow = window->findChild<QQuickItem*>(QStringLiteral("typeFilterStranger"));
        QVERIFY(strangerRow != nullptr);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          strangerRow->mapToScene(QPointF(strangerRow->width() / 2, strangerRow->height() / 2)).toPoint());
        QTest::qWait(100);

        QCOMPARE(client.conversationModel()->typeFilter(), QStringLiteral("stranger"));
        QCOMPARE(client.conversationModel()->rowCount(), 1);
        QCOMPARE(client.conversationModel()->data(client.conversationModel()->index(0, 0), ConversationModel::IdRole).toString(),
                 QStringLiteral("u-stranger"));
    }

void TestSystem::testImePreeditEnterToSendAndComposerIndent() {
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting("u-me");

        ConversationItem conv;
        conv.id = QStringLiteral("u-ime-peer");
        conv.name = QStringLiteral("Peer IME");
        client.conversationModel()->setConversations({conv});
        client.selectConversation(conv.id, conv.name, "");

        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("media", new AvatarImageProvider(false));
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        loadMainWindow(engine);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        window->resize(1280, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(200);

        auto* msgInput = window->findChild<QQuickItem*>(QStringLiteral("msgInput"));
        QVERIFY(msgInput != nullptr);
        msgInput->forceActiveFocus();
        QTest::qWait(50);

        QSignalSpy sentSpy(&client, &ZaloClient::messageSent);

        {
            QInputMethodEvent pre(QStringLiteral("tieeng"), {});
            QCoreApplication::sendEvent(msgInput, &pre);
            QCOMPARE(msgInput->property("preeditText").toString(), QStringLiteral("tieeng"));

            QInputMethodEvent enterCommit;
            enterCommit.setCommitString(QStringLiteral("tiếng\n"));
            QCoreApplication::sendEvent(msgInput, &enterCommit);
        }
        QTRY_COMPARE_WITH_TIMEOUT(sentSpy.count(), 1, 1000);
        QCOMPARE(sentSpy.at(0).at(0).toString(), QStringLiteral("tiếng"));
        QCOMPARE(msgInput->property("text").toString(), QString());
        QCOMPARE(msgInput->property("preeditText").toString(), QString());

        {
            QInputMethodEvent pre(QStringLiteral("chao"), {});
            QCoreApplication::sendEvent(msgInput, &pre);
            QTest::keyClick(window, Qt::Key_Return);
        }
        QTRY_COMPARE_WITH_TIMEOUT(sentSpy.count(), 2, 1000);
        QCOMPARE(sentSpy.at(1).at(0).toString(), QStringLiteral("chao"));
        QCOMPARE(msgInput->property("text").toString(), QString());

        {
            QInputMethodEvent lateDup;
            lateDup.setCommitString(QStringLiteral("chao"));
            QCoreApplication::sendEvent(msgInput, &lateDup);
        }
        QTest::qWait(30);
        QCOMPARE(msgInput->property("text").toString(), QString());

        {
            QInputMethodEvent pre(QStringLiteral("dong1"), {});
            QCoreApplication::sendEvent(msgInput, &pre);
            QTest::keyClick(window, Qt::Key_Return, Qt::ShiftModifier);
        }
        QTest::qWait(50);
        QCOMPARE(sentSpy.count(), 2);
        QCOMPARE(msgInput->property("text").toString(), QStringLiteral("dong1\n"));

        QTextDocument doc;
        doc.setPlainText(QStringLiteral("Doan thut le"));
        RichComposer composer;
        composer.attachDocument(&doc);
        composer.changeIndent(2, 0, 5);
        const QVariantList styles = composer.styles();
        QCOMPARE(styles.size(), 1);
        QCOMPARE(styles.at(0).toMap().value("st").toString(), QStringLiteral("ind_20"));
        const QString html = MessageModel::styledHtml(doc.toPlainText(), {}, styles);
        QVERIFY(html.startsWith(QString(8, QChar(0x00A0))));

        QTextDocument restored;
        restored.setPlainText(QStringLiteral("Doan thut le"));
        RichComposer::applyStyles(&restored, styles);
        QCOMPARE(RichComposer::exportStyles(&restored).at(0).toMap().value("st").toString(), QStringLiteral("ind_20"));
    }

void TestSystem::testRoundedImageReloadKeepsMaskChildrenStable() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString imgPath = dir.filePath(QStringLiteral("sample.png"));
        QImage sample(64, 64, QImage::Format_RGBA8888);
        sample.fill(QColor(0xE0, 0x30, 0x30));
        QVERIFY(sample.save(imgPath, "PNG"));

        ThemeManager themeMgr;
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral("qrc:/"));
        engine.addImportPath(QStringLiteral("qrc:/qt/qml"));

        QQmlComponent comp(&engine);
        comp.setData(
            "import QtQuick\n"
            "import QtQuick.Window\n"
            "import Sen\n"
            "Window {\n"
            "  width: 200; height: 200\n"
            "  ZRoundedImage {\n"
            "    id: rounded\n"
            "    objectName: \"roundedTarget\"\n"
            "    anchors.centerIn: parent\n"
            "    width: 120; height: 120\n"
            "    radius: 16\n"
            "    cache: false\n"
            "  }\n"
            "}\n",
            QUrl(QStringLiteral("qrc:/test_rounded_image.qml")));
        std::unique_ptr<QObject> rootObj(comp.create());
        QVERIFY2(rootObj, qPrintable(comp.errorString()));
        auto* window = qobject_cast<QQuickWindow*>(rootObj.get());
        QVERIFY(window != nullptr);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto* rounded = window->findChild<QQuickItem*>(QStringLiteral("roundedTarget"));
        QVERIFY(rounded != nullptr);
        rounded->setProperty("sourceSize", QSize(120, 120));
        rounded->setProperty("source", QUrl::fromLocalFile(imgPath));

        QTRY_COMPARE_WITH_TIMEOUT(rounded->property("status").toInt(), 1, 2000);
        QCOMPARE(rounded->property("maskArmed").toBool(), true);
        const bool gpu = rounded->property("gpu").toBool();
        if (gpu) {
            QTRY_COMPARE_WITH_TIMEOUT(rounded->property("masked").toBool(), true, 2000);
            QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                const QImage frame = window->grabWindow();
                if (frame.isNull()) return false;
                const QPoint center = rounded->mapToScene(QPointF(60, 60)).toPoint();
                const QPoint corner = rounded->mapToScene(QPointF(1, 1)).toPoint();
                const QColor cCenter = frame.pixelColor(center);
                const QColor cCorner = frame.pixelColor(corner);
                return cCenter.red() > 180 && cCenter.green() < 80 && cCorner != cCenter;
            }()), 2000);
        }

        const QList<QQuickItem*> initialChildren = rounded->childItems();
        QList<QPointer<QQuickItem>> watchedChildren;
        for (QQuickItem* child : initialChildren) {
            watchedChildren.append(child);
            QObject* layerObj = child->property("layer").value<QObject*>();
            if (layerObj) {
                QCOMPARE(layerObj->property("enabled").toBool(), false);
            }
        }

        rounded->setProperty("sourceSize", QSize(180, 180));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        QEvent dprEvent(QEvent::DevicePixelRatioChange);
        QCoreApplication::sendEvent(window, &dprEvent);
#endif

        QCOMPARE(rounded->property("maskArmed").toBool(), true);
        if (gpu) {
            QCOMPARE(rounded->property("masked").toBool(), true);
        }
        QCOMPARE(rounded->childItems(), initialChildren);
        for (const QPointer<QQuickItem>& ptr : watchedChildren) {
            QVERIFY2(!ptr.isNull(), "A ZRoundedImage child item was destroyed during async reload / DPR update");
        }

        QTRY_COMPARE_WITH_TIMEOUT(rounded->property("status").toInt(), 1, 2000);
        QCOMPARE(rounded->childItems(), initialChildren);

        rounded->setProperty("source", QUrl());
        QCOMPARE(rounded->property("maskArmed").toBool(), false);
        QCOMPARE(rounded->property("masked").toBool(), false);
        QCOMPARE(rounded->childItems(), initialChildren);
        for (const QPointer<QQuickItem>& ptr : watchedChildren) {
            QVERIFY(!ptr.isNull());
        }
    }

void TestSystem::testGroupSidebarSenderPrefix() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.setUserForTesting(QStringLiteral("u-friend"), QStringLiteral("Minh Anh"), QString());
        client.setGroupForTesting(QStringLiteral("g-team"), QStringLiteral("Project Team"), QString());

        auto* session = client.apiClient()->session();
        emit session->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", "70001"},
            {"cliMsgId", "70001"},
            {"uidFrom", "u-friend"},
            {"idTo", "g-team"},
            {"dName", "Minh Anh"},
            {"msgType", "webchat"},
            {"content", "Chao moi nguoi"},
            {"ts", QString::number(1700000100000LL)}
        }}, true, false);

        QCOMPARE(client.conversationModel()->conversation(QStringLiteral("g-team")).senderPrefix,
                 QStringLiteral("Minh Anh: "));

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        connect(&server, &QTcpServer::newConnection, this, [&server]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [sock]() {
                    sock->readAll();
                    const QJsonObject payload{
                        {"changed_profiles", QJsonObject{
                            {"u-unknown_0", QJsonObject{{"userId", "u-unknown"}, {"displayName", "Hai Dang"}, {"avatar", ""}}}
                        }}
                    };
                    const QByteArray body = QJsonDocument(QJsonObject{{"error_code", 0}, {"data", payload}})
                                                .toJson(QJsonDocument::Compact);
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        session->setLoginInfoForTesting(QJsonObject{
            {"uid", "u-me"},
            {"zpw_enk", QString::fromLatin1(QByteArray(32, 'A').toBase64())},
            {"zpw_service_map_v3", QJsonObject{{"profile", QJsonArray{baseUrl}}}}
        });

        emit session->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", "70002"},
            {"cliMsgId", "70002"},
            {"uidFrom", "u-unknown"},
            {"idTo", "g-team"},
            {"msgType", "webchat"},
            {"content", "Cap nhat tien do"},
            {"ts", QString::number(1700000200000LL)}
        }}, true, false);

        QVERIFY(client.isUserLookupPendingForTesting(QStringLiteral("u-unknown")));
        QCOMPARE(client.conversationModel()->conversation(QStringLiteral("g-team")).senderPrefix, QString());

        client.resolveUnknownUsersForTesting();
        QTRY_COMPARE_WITH_TIMEOUT(client.conversationModel()->conversation(QStringLiteral("g-team")).senderPrefix,
                                  QStringLiteral("Hai Dang: "), 3000);

        client.applyAliasesForTesting(QHash<QString, QString>{{QStringLiteral("u-unknown"), QStringLiteral("Anh Dang")}});
        QCOMPARE(client.conversationModel()->conversation(QStringLiteral("g-team")).senderPrefix,
                 QStringLiteral("Anh Dang: "));

        emit session->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", "70003"},
            {"cliMsgId", "70003"},
            {"uidFrom", "u-friend"},
            {"idTo", "g-team"},
            {"msgType", "chat.list.action"},
            {"content", QJsonObject{{"title", "Minh Anh joined the group"}}},
            {"ts", QString::number(1700000300000LL)}
        }}, true, false);
        QCOMPARE(client.conversationModel()->conversation(QStringLiteral("g-team")).senderPrefix, QString());

        {
            ZaloOfflineStore store;
            store.bindOwner(QStringLiteral("u-prefix-backfill"));
            store.clearCache();
            store.bindOwner(QStringLiteral("u-prefix-backfill"));
            store.saveProfile({QStringLiteral("u-friend"), QStringLiteral("Minh Anh"), QString(), false, 0, true, false});
            store.saveProfile({QStringLiteral("g-backfill"), QStringLiteral("Backfill Group"), QString(), true, 5, false, false});
            ConversationItem conv;
            conv.id = QStringLiteral("g-backfill");
            conv.name = QStringLiteral("Backfill Group");
            conv.isGroup = true;
            conv.lastMessage = QStringLiteral("Tin cuoi trong nhom");
            conv.senderPrefix = QString();
            conv.lastTs = 1700000400000LL;
            store.saveConversation(conv);
            MessageItem msg;
            msg.id = QStringLiteral("70004");
            msg.senderId = QStringLiteral("u-friend");
            msg.senderName = QString();
            msg.text = QStringLiteral("Tin cuoi trong nhom");
            msg.messageType = QStringLiteral("text");
            msg.ts = 1700000400000LL;
            store.saveMessage(QStringLiteral("g-backfill"), msg, QJsonObject(), true);
        }

        ZaloClient client2;
        QVERIFY(client2.openOfflineCacheForTesting(QStringLiteral("u-prefix-backfill")));
        QCOMPARE(client2.conversationModel()->conversation(QStringLiteral("g-backfill")).senderPrefix,
                 QStringLiteral("Minh Anh: "));
        client2.offlineStore()->clearCache();
    }

