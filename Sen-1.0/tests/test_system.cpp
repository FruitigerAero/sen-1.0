#include "test_isolation.h"
#include "test_system.h"

void TestSystem::initTestCase() {
        QCoreApplication::setOrganizationName("Sen");
        QCoreApplication::setApplicationName("Sen");
        QSettings settings;
        settings.setValue("auth/isLoggedIn", false);
        settings.setValue("auth/userName", "");
        settings.setValue("auth/userPhone", "");
        settings.remove("settings/closeToTray");
        QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QFile::remove(QDir(baseDir).filePath("offline.db"));
        QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    }

void TestSystem::init() {
        QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QFile::remove(QDir(baseDir).filePath("offline.db"));
    }

void TestSystem::cleanupTestCase() {
        QSettings settings;
        settings.setValue("auth/isLoggedIn", false);
        settings.setValue("auth/userName", "");
        settings.setValue("auth/userPhone", "");
        settings.remove("settings/closeToTray");
    }

void TestSystem::testHiddenConversationsZaloStyle() {
        QCOMPARE(ZaloClient::hiddenPinDigest("1234"), QString("81dc9bdb52d04dc20036dbd8313ed055"));
        ZaloClient client;
        client.setMyUidForTesting("u-me");
        QVERIFY(!client.hasHiddenPin());
        QVERIFY(!client.verifyHiddenPin("1234"));
        client.setHiddenPinHashForTesting(ZaloClient::hiddenPinDigest("2468"));
        QVERIFY(client.hasHiddenPin());
        QVERIFY(client.verifyHiddenPin("2468"));
        for (const char* bad : {"2469", "24680", "246", "abcd", ""}) QVERIFY2(!client.verifyHiddenPin(bad), bad);

        auto* model = client.conversationModel();
        model->addConversation({"u-hide-a", "Fixture Hidden Friend", "fixture secret words", "10:00", 0, false, false, "", "priority", ""});
        model->addConversation({"u-hide-b", "Fixture Visible Friend", "fixture hello", "10:01", 0, false, false, "", "priority", ""});
        model->setUnreadCount("u-hide-a", 3);
        model->setUnreadCount("u-hide-b", 2);
        QCOMPARE(model->totalUnreadCount(), 5);
        auto has = [model](const QString& id) {
            for (int r = 0; r < model->rowCount(); ++r)
                if (model->data(model->index(r, 0), ConversationModel::IdRole).toString() == id) return true;
            return false;
        };

        client.handleSyncControlForTesting("hidden_chat", "add_remove", QJsonObject{
            {"add_items", QJsonArray{QJsonObject{{"thread_id", "u-hide-a"}, {"is_group", "0"}}}},
            {"del_items", QJsonArray{}}});
        QVERIFY(client.isConversationHidden("u-hide-a"));
        QVERIFY(!has("u-hide-a"));
        QCOMPARE(model->totalUnreadCount(), 2);
        QVERIFY(!client.canHideConversation("u-hide-a"));
        QVERIFY(client.canHideConversation("u-hide-b"));
        QVERIFY(client.needsHiddenPin("u-hide-a"));
        QVERIFY(!client.needsHiddenPin("u-hide-b"));

        model->setSearchFilter("hidden friend");
        QVERIFY(has("u-hide-a"));
        model->setSearchFilter("secret words");
        QVERIFY(!has("u-hide-a"));
        model->setSearchFilter("2468");
        QVERIFY(model->hiddenPinReveal());
        auto* hidden = client.hiddenSearch();
        hidden->setQuery("2468");
        hidden->runNow();
        QCOMPARE(hidden->count(), 1);
        QCOMPARE(hidden->data(hidden->index(0), MessageSearchModel::ConvIdRole).toString(), QString("u-hide-a"));
        hidden->setQuery("2469");
        hidden->runNow();
        QCOMPARE(hidden->count(), 0);
        model->setSearchFilter("");
        QVERIFY(!model->hiddenPinReveal());

        QSignalSpy hiddenUnreadSpy(&client, &ZaloClient::hiddenUnreadChanged);
        emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", "9701"}, {"cliMsgId", "9701"}, {"uidFrom", "u-hide-a"}, {"idTo", "u-me"}, {"msgType", "webchat"},
            {"content", "fixture hidden ping"}, {"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}},
            false, false);
        QVERIFY(client.hiddenUnread());
        QCOMPARE(hiddenUnreadSpy.count(), 1);
        QCOMPARE(client.notificationsForTesting()->shownForTesting("thread:u-hide-a"), 0);
        emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", "9702"}, {"cliMsgId", "9702"}, {"uidFrom", "u-hide-b"}, {"idTo", "u-me"}, {"msgType", "webchat"},
            {"content", "fixture visible ping"}, {"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}},
            false, false);
        QCOMPARE(client.notificationsForTesting()->shownForTesting("thread:u-hide-b"), 1);
        model->setUnreadCount("u-hide-b", 2);
        QCOMPARE(model->totalUnreadCount(), 2);
        client.dismissHiddenUnread();
        QVERIFY(!client.hiddenUnread());

        client.handleSyncControlForTesting("hidden_chat", "add_remove", QJsonObject{
            {"add_items", QJsonArray{}}, {"del_items", QJsonArray{QJsonObject{{"thread_id", "u-hide-a"}, {"is_group", 0}}}}});
        QVERIFY(!client.isConversationHidden("u-hide-a"));
        QVERIFY(has("u-hide-a"));
        client.handleSyncControlForTesting("hidden_chat", "change_pin",
                                           QJsonObject{{"pin", ZaloClient::hiddenPinDigest("1357").toUpper()}});
        QVERIFY(client.verifyHiddenPin("1357"));
        QVERIFY(!client.verifyHiddenPin("2468"));
        client.handleSyncControlForTesting("hidden_chat", "add_remove", QJsonObject{
            {"add_items", QJsonArray{QJsonObject{{"thread_id", "u-hide-b"}, {"is_group", 0}}}}, {"del_items", QJsonArray{}}});
        client.handleSyncControlForTesting("hidden_chat", "reset", QJsonObject{});
        QVERIFY(!client.hasHiddenPin());
        QVERIFY(!client.isConversationHidden("u-hide-b"));
        QVERIFY(!model->contains("u-hide-b"));
        QVERIFY(model->contains("u-hide-a"));
    }

void TestSystem::testQuietMessageTypesSkipUnreadAndNotifications() {
        ZaloClient client;
        client.setMyUidForTesting("u-quiet-me");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        int n = 0;
        auto msg = [&n, now](const QString& from, const QString& type, const QJsonValue& content) {
            const QString id = QString::number(9900 + ++n);
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", from}, {"idTo", "u-quiet-me"},
                               {"msgType", type}, {"content", content}, {"ts", QString::number(now - 1000 + n)}};
        };
        const QJsonObject web{{"title", "Fixture notice"}, {"href", ""}, {"params", "{}"}};
        const QJsonArray cards{QJsonObject{{"title", "Fixture card"}, {"href", "https://example.com/a"}}};
        emit client.apiClient()->session()->messagesReceived(QJsonArray{
            msg("u-quiet-oa", "chat.webcontent", web), msg("u-quiet-oa", "chat.list.action", cards),
            msg("u-quiet-oa", "chat.livelocation", QJsonObject{}), msg("u-quiet-oa", "chat.video.live.msg", QJsonObject{})},
            false, false);
        auto* model = client.conversationModel();
        QCOMPARE(model->totalUnreadCount(), 0);
        QCOMPARE(client.notificationsForTesting()->shownForTesting("thread:u-quiet-oa"), 0);
        emit client.apiClient()->session()->messagesReceived(QJsonArray{msg("u-quiet-peer", "webchat", "fixture hello")},
                                                            false, false);
        QCOMPARE(model->totalUnreadCount(), 1);
        QCOMPARE(client.notificationsForTesting()->shownForTesting("thread:u-quiet-peer"), 1);
    }

void TestSystem::testHiddenChatsNeverLeakThroughReplyLaterOrOpenPaths() {
        const QString owner = QStringLiteral("u-hidden-reply-owner");
        const QString hidden = QStringLiteral("u-hidden-reply-secret");
        const QString visible = QStringLiteral("u-hidden-reply-visible");
        const QString secretText = QStringLiteral("fixture hidden reply later secret");
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QSettings().remove(QStringLiteral("replyLater/") + owner);
        QSettings().remove(QStringLiteral("replyLater/anon"));
        {
            ZaloClient client;
            client.setLoggedInForTesting(true);
            client.setMyUidForTesting(owner);
            emit client.userProfileChanged();
            client.setUserForTesting(hidden, QStringLiteral("Fixture Hidden Chat"), QString());
            client.setUserForTesting(visible, QStringLiteral("Fixture Visible Chat"), QString());
            auto* session = client.apiClient()->session();
            emit session->messagesReceived(QJsonArray{QJsonObject{
                {"msgId", "99101"}, {"cliMsgId", "99101"}, {"uidFrom", hidden}, {"idTo", owner},
                {"msgType", "webchat"}, {"content", secretText}, {"ts", QString::number(now)}}}, false, true);
            emit session->messagesReceived(QJsonArray{QJsonObject{
                {"msgId", "99102"}, {"cliMsgId", "99102"}, {"uidFrom", visible}, {"idTo", owner},
                {"msgType", "webchat"}, {"content", QStringLiteral("fixture visible msg")},
                {"ts", QString::number(now + 1)}}}, false, true);
            client.selectConversation(hidden, QStringLiteral("Fixture Hidden Chat"), QString());
            QVERIFY2(client.saveReplyLater(QStringLiteral("99101")), "saving before hide should work");
            QVERIFY(client.isReplyLater(QStringLiteral("99101")));

            client.handleSyncControlForTesting("hidden_chat", "add_remove", QJsonObject{
                {"add_items", QJsonArray{QJsonObject{{"thread_id", hidden}, {"is_group", 0}}}},
                {"del_items", QJsonArray{}}});
            QVERIFY(client.isConversationHidden(hidden));
            QVERIFY2(!client.isReplyLater(QStringLiteral("99101")), "hiding a chat must drop its Reply Later entries");
            QCOMPARE(client.replyLater().size(), 0);
            const QString stored = QSettings().value(QStringLiteral("replyLater/") + owner).toString();
            QVERIFY2(!stored.contains(QStringLiteral("99101")), "hidden entry must be removed from persisted Reply Later");
            QVERIFY2(!stored.contains(secretText), "hidden message text must not remain in settings");
            QVERIFY2(!client.saveReplyLater(QStringLiteral("99101")), "hidden chats must not be saved to Reply Later");

            client.selectConversation(visible, QStringLiteral("Fixture Visible Chat"), QString());
            QCOMPARE(client.currentConversationId(), visible);

            auto* notifications = client.notificationsForTesting();
            QSignalSpy flow(&client, &ZaloClient::hiddenFlowRequested);
            int expectedFlow = 0;
            auto expectPin = [&](const char* label) {
                QCOMPARE(flow.count(), ++expectedFlow);
                const QList<QVariant> args = flow.last();
                QCOMPARE(args.at(0).toString(), QStringLiteral("open"));
                QCOMPARE(args.at(1).toString(), hidden);
                QCOMPARE(client.currentConversationId(), visible);
                QVERIFY2(true, label);
            };

            client.openMessageFromSearch(hidden, QStringLiteral("99101"));
            expectPin("Reply Later click");
            QVERIFY2(!client.isConversationHidden(visible) && client.currentConversationId() == visible,
                     "openMessageFromSearch must not bypass the hidden PIN gate");

            client.selectConversation(hidden, QStringLiteral("Fixture Hidden Chat"), QString());
            expectPin("direct select");

            client.openSearchResult(hidden, QStringLiteral("Fixture Hidden Chat"), QString(), false);
            expectPin("search result");

            client.openConversationWithContact(hidden, QStringLiteral("Fixture Hidden Chat"), QString());
            expectPin("contact open");

            notifications->registerForTesting(QStringLiteral("thread:") + hidden, 201);
            notifications->invokeForTesting(201, QStringLiteral("default"));
            expectPin("notification open");

            notifications->registerForTesting(QStringLiteral("reaction:") + hidden + QStringLiteral(":99101"), 202);
            notifications->invokeForTesting(202, QStringLiteral("default"));
            expectPin("reaction notification open");

            auto* convs = client.conversationModel();
            convs->setUnreadCount(hidden, 2);
            notifications->registerForTesting(QStringLiteral("thread:") + hidden, 203);
            notifications->invokeForTesting(203, QStringLiteral("mark-read"));
            QVERIFY2(convs->conversation(hidden).unreadCount > 0,
                     "notification mark-read must not clear unread on a hidden chat");

            const int hiddenRows = client.messageModel()->threadSize(hidden);
            notifications->setCapabilitiesForTesting({QStringLiteral("actions"), QStringLiteral("inline-reply")});
            notifications->registerForTesting(QStringLiteral("thread:") + hidden, 204);
            notifications->replyForTesting(204, QStringLiteral("hidden inline reply"));
            QCOMPARE(client.messageModel()->threadSize(hidden), hiddenRows);

            client.openHiddenConversation(hidden);
            QCOMPARE(client.currentConversationId(), hidden);
        }
        {
            QSettings settings;
            settings.setValue(QStringLiteral("replyLater/") + owner, QString::fromUtf8(
                QJsonDocument(QJsonArray{QJsonObject{
                    {"msgId", "99103"}, {"convId", hidden}, {"convName", "Fixture Hidden Chat"},
                    {"text", secretText}, {"ts", now}}}).toJson(QJsonDocument::Compact)));
            settings.sync();
            ZaloClient filtered;
            filtered.setLoggedInForTesting(true);
            filtered.setMyUidForTesting(owner);
            filtered.setHiddenThreadsForTesting({hidden});
            emit filtered.userProfileChanged();
            QVERIFY2(filtered.replyLater().isEmpty(), "loading Reply Later must filter hidden conversations");
            QVERIFY(!filtered.isReplyLater(QStringLiteral("99103")));
        }
        QSettings().remove(QStringLiteral("replyLater/") + owner);
        QSettings().remove(QStringLiteral("replyLater/anon"));
    }

void TestSystem::testDesktopNotificationActions() {
        using Sen::Core::Platform::DesktopNotifications;
        DesktopNotifications n;
        DesktopNotifications::Request r;
        r.actions = {{"default", "Mở"}, {"mark-read", "Đánh dấu đã đọc"}};
        r.inlineReply = true;
        r.replyPlaceholder = "Trả lời…";
        n.setCapabilitiesForTesting({"body", "actions"});
        QCOMPARE(n.actionList(r), QStringList({"default", "Mở", "mark-read", "Đánh dấu đã đọc"}));
        n.setCapabilitiesForTesting({"body", "actions", "inline-reply"});
        QVERIFY(n.actionList(r).contains("inline-reply"));

        QSignalSpy actions(&n, &DesktopNotifications::actionInvoked);
        QSignalSpy replies(&n, &DesktopNotifications::replied);
        n.registerForTesting("thread:u-a", 41);
        n.tokenForTesting(41, "tok-1");
        n.invokeForTesting(41, "default");
        QCOMPARE(actions.count(), 1);
        QCOMPARE(actions.first().at(0).toString(), QString("thread:u-a"));
        QCOMPARE(actions.first().at(2).toString(), QString("tok-1"));
        n.invokeForTesting(999, "default");
        n.invokeForTesting(41, "inline-reply");
        QCOMPARE(actions.count(), 1);
        n.replyForTesting(41, "  ");
        n.replyForTesting(41, "ok nhé");
        QCOMPARE(replies.count(), 1);
        QCOMPARE(replies.first().at(1).toString(), QString::fromUtf8("ok nhé"));
        n.registerForTesting("thread:u-a", 42);
        n.invokeForTesting(41, "default");
        QCOMPARE(actions.count(), 1);
        n.closedForTesting(42);
        QCOMPARE(n.idForTesting("thread:u-a"), 0u);

        ZaloClient client;
        auto* session = client.apiClient()->session();
        const QString ts = QString::number(QDateTime::currentMSecsSinceEpoch());
        emit session->messagesReceived(QJsonArray{QJsonObject{{"msgId", "9101"}, {"uidFrom", "u-notif"}, {"idTo", "0"},
            {"msgType", "webchat"}, {"content", "xin chào"}, {"ts", ts}}}, false, false);
        auto* convs = client.conversationModel();
        QVERIFY(convs->contains("u-notif"));
        auto* notifications = client.notificationsForTesting();
        notifications->setCapabilitiesForTesting({"actions", "inline-reply"});
        notifications->registerForTesting("thread:u-notif", 7);
        QSignalSpy raise(&client, &ZaloClient::windowActivationRequested);
        convs->setUnreadCount("u-notif", 3);
        notifications->invokeForTesting(7, "mark-read");
        QCOMPARE(convs->conversation("u-notif").unreadCount, 0);
        QCOMPARE(client.currentConversationId(), QString());
        notifications->registerForTesting("thread:u-notif", 8);
        notifications->invokeForTesting(8, "default");
        QCOMPARE(client.currentConversationId(), QString("u-notif"));
        QCOMPARE(raise.count(), 1);
        notifications->registerForTesting("thread:u-notif", 9);
        const int before = client.messageModel()->threadSize("u-notif");
        notifications->replyForTesting(9, QString::fromUtf8("đã nhận"));
        QCOMPARE(client.messageModel()->threadSize("u-notif"), before + 1);
        QVERIFY(convs->conversation("u-notif").lastMessage.contains(QString::fromUtf8("đã nhận")));

        client.appLock()->setPasscode("", "432100");
        client.appLock()->lock();
        notifications->registerForTesting("thread:u-notif", 10);
        notifications->replyForTesting(10, "blocked");
        QCOMPARE(client.messageModel()->threadSize("u-notif"), before + 1);
        QVERIFY(client.appLock()->unlock("432100"));
        QVERIFY(client.appLock()->removePasscode("432100"));
    }

void TestSystem::testCallEndAndNotificationRecovery() {
        {
            ZaloClient client;
            ZaloSession* session = client.apiClient()->session();
            QSignalSpy voipSpy(session, &ZaloSession::voipControlReceived);
            const QJsonObject inner{
                {"act_type", "voip"},
                {"act", "end_call"},
                {"data", QJsonObject{{"callId", QJsonValue::Null}, {"ts", QDateTime::currentMSecsSinceEpoch() - 180000}}}
            };
            session->handleControlsForTesting(QJsonArray{QJsonObject{{"content", QString::fromUtf8(QJsonDocument(inner).toJson(QJsonDocument::Compact))}}});
            QCOMPARE(voipSpy.count(), 1);
            QCOMPARE(voipSpy.at(0).at(0).toJsonObject().value(QStringLiteral("act")).toString(), QStringLiteral("end_call"));
        }

        {
            CallBridge bridge(nullptr);
            bridge.handleVoipControl(QJsonObject{
                {"act", "request"},
                {"data", QJsonObject{{"callId", "999"}, {"ts", QDateTime::currentMSecsSinceEpoch() - 120000}}}
            });
            QVERIFY(bridge.findChild<QProcess*>() == nullptr);

            bridge.startVoiceCall(QStringLiteral("u-call-end"), QStringLiteral("Peer"), QString());
            QVERIFY(bridge.findChild<QProcess*>() != nullptr);
            const int before = bridge.pendingEngineFrameCountForTesting();
            const qint64 staleTs = QDateTime::currentMSecsSinceEpoch() - 180000;
            bridge.handleVoipControl(QJsonObject{
                {"act", "end_call"},
                {"data", QJsonObject{{"callId", "999"}, {"ts", staleTs}}}
            });
            QCOMPARE(bridge.pendingEngineFrameCountForTesting(), before + 1);
            bridge.shutdown();
        }

        {
            ZaloClient client;
            client.setLoggedInForTesting(true);
            client.setMyUidForTesting(QStringLiteral("u-me"));
            client.setNotifyNewMessage(true);
            auto* calls = client.calls();
            calls->injectUiLineForTesting(R"({"type":"state","phase":"outgoing","name":"Peer","avatar":"","since":0})");
            calls->injectUiLineForTesting(R"({"type":"close","statusCode":"ended"})");
            QCOMPARE(calls->phase(), QStringLiteral("ended"));

            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            const QJsonObject msg{
                {"msgId", "m-after-call-1"},
                {"cliMsgId", "m-after-call-1"},
                {"uidFrom", "u-peer-after"},
                {"idTo", "u-me"},
                {"dName", "Peer After"},
                {"msgType", "webchat"},
                {"content", "Message after call ended"},
                {"ts", QString::number(now)}
            };
            emit client.apiClient()->session()->messagesReceived(QJsonArray{msg}, false, false);
            QCOMPARE(client.notificationsForTesting()->shownForTesting(QStringLiteral("thread:u-peer-after")), 1);
        }
    }

QTEST_MAIN(TestSystem)
