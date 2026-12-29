#include "test_isolation.h"
#include <QtTest>
#include <QSet>
#include <QDateTime>
#include <QStandardPaths>
#include "models/conversation_model.h"
#include "models/message_model.h"
#include "models/contact_model.h"
#include "models/text_fold.h"
#include "models/emoji_catalog.h"
#include "models/encrypted_payload.h"

using namespace Sen::Core::Models;

namespace {

qint64 runBaseMs() {
    return QDateTime(QDate(2026, 11, 2), QTime(9, 0)).toMSecsSinceEpoch();
}

MessageItem ownLocal(const QString& cliMsgId, qint64 ts) {
    MessageItem m;
    m.id = QStringLiteral("local-") + cliMsgId;
    m.cliMsgId = cliMsgId;
    m.senderId = QStringLiteral("u-me");
    m.isMine = true;
    m.text = QStringLiteral("fixture ") + cliMsgId;
    m.status = QStringLiteral("sending");
    m.ts = ts;
    m.tsOrigin = TsOrigin::Provisional;
    return m;
}

MessageItem ownServerCopy(const QString& id, const QString& cliMsgId, qint64 ts) {
    MessageItem m = ownLocal(cliMsgId, ts);
    m.id = id;
    m.status = QStringLiteral("sent");
    m.timeStr = QStringLiteral("srv-") + id;
    m.tsOrigin = TsOrigin::Server;
    return m;
}

MessageItem peerMessage(const QString& id, qint64 ts) {
    MessageItem m;
    m.id = id;
    m.senderId = QStringLiteral("u-peer");
    m.text = QStringLiteral("fixture ") + id;
    m.ts = ts;
    m.tsOrigin = TsOrigin::Server;
    return m;
}

QString threadIds(const MessageModel& model, const QString& convId) {
    QStringList ids;
    for (const MessageItem& m : model.threadOf(convId)) ids << m.id;
    return ids.join(QStringLiteral(","));
}

MessageItem runImage(int i)
{
    MessageItem m;
    m.id = QStringLiteral("run-%1").arg(i);
    m.cliMsgId = QStringLiteral("cli-run-%1").arg(i);
    m.senderId = QStringLiteral("u-new");
    m.messageType = QStringLiteral("image");
    m.mediaUrl = QStringLiteral("https://cdn.example/run-%1.jpg").arg(i);
    m.ts = runBaseMs() + i * 1000LL;
    return m;
}

void loadImageRun(MessageModel& model, const QString& convId, int count)
{
    QVector<MessageItem> rows;
    rows.reserve(count);
    for (int i = 0; i < count; ++i) rows.append(runImage(i));
    model.loadConversation(convId);
    model.mergeMessages(convId, rows);
}

}

class TestModels : public QObject {
    Q_OBJECT

private slots:
    void testSetSenderRefreshesPresentationAndRuns() {
        MessageModel model;
        loadImageRun(model, QStringLiteral("c-run"), 6);
        QSignalSpy spy(&model, &QAbstractItemModel::dataChanged);
        model.setSender(QStringLiteral("c-run"), QStringLiteral("run-3"), QStringLiteral("u-other"));
        bool headRefreshed = false;
        for (const QList<QVariant>& args : std::as_const(spy)) {
            const int top = args.at(0).toModelIndex().row();
            const QList<int> roles = args.at(2).value<QList<int>>();
            if (top == 0 && (roles.isEmpty() || roles.contains(MessageModel::MediaRunRole))) headRefreshed = true;
        }
        QVERIFY(headRefreshed);

        MessageItem named = runImage(10);
        named.id = QStringLiteral("named");
        named.messageType = QStringLiteral("text");
        named.senderName = QStringLiteral("Old Name");
        named.senderAvatar = QStringLiteral("https://cdn.example/old.png");
        model.mergeMessages(QStringLiteral("c-run"), {named});
        model.setSender(QStringLiteral("c-run"), QStringLiteral("named"), QStringLiteral("u-other"));
        QVERIFY(model.message(QStringLiteral("c-run"), QStringLiteral("named")).senderName.isEmpty());
        QVERIFY(model.message(QStringLiteral("c-run"), QStringLiteral("named")).senderAvatar.isEmpty());
    }

    void testMessageActionsFollowMessageType() {
        constexpr int React = MessageModel::ActionReact;
        constexpr int Reply = MessageModel::ActionReply;
        constexpr int Forward = MessageModel::ActionForward;
        constexpr int Copy = MessageModel::ActionCopy;
        constexpr int Menu = MessageModel::ActionMenu;
        auto actions = [](const QString& type, const QString& id = QStringLiteral("1"), const QVariantMap& extra = {}) {
            MessageItem m;
            m.id = id;
            m.messageType = type;
            m.extra = extra;
            return MessageModel::actionsFor(m);
        };
        QCOMPARE(actions("text"), React | Reply | Forward | Copy | Menu);
        QCOMPARE(actions("image"), React | Reply | Forward | Copy | Menu);
        QCOMPARE(actions("video"), React | Reply | Forward | Copy | Menu);
        QCOMPARE(actions("file"), React | Reply | Forward | Menu);
        QCOMPARE(actions("link"), React | Reply | Forward | Copy | Menu);
        QCOMPARE(actions("location"), Reply | Forward | Menu);
        QCOMPARE(actions("sticker"), Reply | Menu);
        QCOMPARE(actions("voice"), Reply | Menu);
        QCOMPARE(actions("card"), Reply | Menu);
        for (const char* none : {"call", "system", "ecard", "poll", "bankcard", "unknown"})
            QCOMPARE(actions(QString::fromLatin1(none)), 0);
        QCOMPARE(actions("link", "1", {{"template", true}}), 0);
        QCOMPARE(actions("text", "local-1-1"), Copy | Menu);
        QCOMPARE(actions("sticker", "local-1-1"), int(Menu));
        QCOMPARE(actions("text", QString()), Copy | Menu);
        QCOMPARE(actions("image", "1700000000000_u1_u2"), Copy | Menu);
        QVERIFY(!MessageModel::isServerId("1700000000000_u1_u2"));
        QVERIFY(MessageModel::isServerId("1700000000000"));

        MessageModel model;
        model.loadConversation("t");
        MessageItem call; call.id = "c1"; call.messageType = "call"; call.text = "Fixture call";
        MessageItem text; text.id = "t1"; text.messageType = "text"; text.text = "hello";
        model.mergeMessages("t", {call, text});
        const QModelIndex callIdx = model.index(model.rowOfMessage("c1"));
        const QModelIndex textIdx = model.index(model.rowOfMessage("t1"));
        QCOMPARE(model.data(callIdx, MessageModel::CanReactRole).toBool(), false);
        QCOMPARE(model.data(callIdx, MessageModel::HasMenuRole).toBool(), false);
        QCOMPARE(model.data(textIdx, MessageModel::CanReactRole).toBool(), true);
        QCOMPARE(model.data(textIdx, MessageModel::CanForwardRole).toBool(), true);
        QCOMPARE(model.getMessageById("c1").value("hasMenu").toBool(), false);
        QCOMPARE(model.getMessageById("t1").value("canReply").toBool(), true);
        QVERIFY(model.roleNames().values().contains("canReact"));

        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.markRecalled("t", "t1", "recalled");
        QCOMPARE(model.data(textIdx, MessageModel::CanReactRole).toBool(), false);
        QCOMPARE(model.data(textIdx, MessageModel::HasMenuRole).toBool(), false);
        bool reactRoleChanged = false;
        for (const QList<QVariant>& args : changed)
            reactRoleChanged = reactRoleChanged || args.at(2).value<QList<int>>().contains(MessageModel::CanReactRole);
        QVERIFY(reactRoleChanged);
    }

    void testAccentInsensitiveSearch() {
        QCOMPARE(foldForSearch(QStringLiteral("Nguyễn Đức Thắng")), QStringLiteral("nguyen duc thang"));

        ConversationModel convs;
        ConversationItem a; a.id = "c1"; a.name = QStringLiteral("Nhóm Đi Học");
        ConversationItem b; b.id = "c2"; b.name = QStringLiteral("Fixture Peer");
        convs.setConversations({a, b});
        convs.setSearchFilter("di hoc");
        QCOMPARE(convs.rowCount(), 1);
        convs.setSearchFilter("");

        MessageModel msgs;
        msgs.loadConversation("c1");
        MessageItem m1; m1.id = "1"; m1.text = QStringLiteral("Hẹn gặp lúc tám giờ"); m1.ts = 1;
        MessageItem m2; m2.id = "2"; m2.text = QStringLiteral("ok"); m2.ts = 2;
        msgs.mergeMessages("c1", {m1, m2});
        QCOMPARE(msgs.searchMessages("HEN GAP").size(), 1);
        QCOMPARE(msgs.searchMessages("khong co").size(), 0);
    }

    void testEncryptedPayloadDetection() {
        QByteArray ratchet(48, '\x11');
        ratchet[0] = '\x00';
        ratchet[1] = '\x33';
        ratchet[2] = '\x0a';
        ratchet[3] = '\x21';
        QVERIFY(isEncryptedPayload(QString::fromLatin1(ratchet.toBase64())));
        QByteArray preKey(64, '\x22');
        preKey[0] = '\x01';
        preKey[1] = '\x33';
        preKey[2] = '\x08';
        QVERIFY(isEncryptedPayload(QString::fromLatin1(preKey.toBase64())));
        QByteArray shortPreKey(48, '\x22');
        shortPreKey[0] = '\x01';
        shortPreKey[1] = '\x33';
        shortPreKey[2] = '\x08';
        QVERIFY(!isEncryptedPayload(QString::fromLatin1(shortPreKey.toBase64())));
        QByteArray wrongVersion = ratchet;
        wrongVersion[0] = '\x04';
        QVERIFY(!isEncryptedPayload(QString::fromLatin1(wrongVersion.toBase64())));
        QVERIFY(!isEncryptedPayload(QStringLiteral("thấy khách than quá kk")));
        QVERIFY(!isEncryptedPayload(QStringLiteral("https://fixture.example/some/very/long/path/without/spaces")));
        QVERIFY(!isEncryptedPayload(QString(64, QLatin1Char('A'))));
        QVERIFY(!isEncryptedPayload(QString::fromLatin1(ratchet.toBase64()).replace(10, 1, QLatin1Char('='))));
        QVERIFY(!isEncryptedPayload(QString()));
    }

    void testHasLocalEchoMediaUrl() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem echo; echo.id = "local-1-1"; echo.cliMsgId = "1700000000001"; echo.ts = 10;
        echo.mediaUrl = "file:///tmp/sent.png";
        MessageItem remote; remote.id = "200"; remote.ts = 11;
        remote.mediaUrl = "file:///home/someone/private.png";
        model.mergeMessages("t", {echo, remote});
        QVERIFY(model.hasLocalEchoMediaUrl("file:///tmp/sent.png"));
        QVERIFY(!model.hasLocalEchoMediaUrl("file:///home/someone/private.png"));
        QVERIFY(!model.hasLocalEchoMediaUrl(QString()));

        MessageItem storedEcho; storedEcho.id = "local-2-1"; storedEcho.ts = 12;
        storedEcho.mediaUrl = "file:///tmp/other.png";
        model.mergeMessages("other", {storedEcho});
        QVERIFY(model.hasLocalEchoMediaUrl("file:///tmp/other.png"));

        MessageItem videoEcho; videoEcho.id = "local-3-1"; videoEcho.ts = 13; videoEcho.messageType = "video";
        videoEcho.href = "file:///home/someone/Videos/clip.mp4";
        model.mergeMessages("t", {videoEcho});
        QVERIFY(model.hasLocalEchoMediaUrl("file:///home/someone/Videos/clip.mp4"));
    }

    void testLocalEchoBridgedByCliMsgId() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem echo1; echo1.id = "local-1-1"; echo1.cliMsgId = "1700000000001"; echo1.text = "ok"; echo1.ts = 10;
        echo1.isMine = true; echo1.status = "sending";
        MessageItem echo2; echo2.id = "local-1-2"; echo2.cliMsgId = "1700000000002"; echo2.text = "ok"; echo2.ts = 11;
        echo2.isMine = true; echo2.status = "sending";
        model.mergeMessages("t", {echo1, echo2});

        MessageItem server; server.id = "5002"; server.cliMsgId = "1700000000002"; server.text = "ok"; server.ts = 11;
        server.isMine = true;
        model.mergeMessages("t", {server});
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(model.contains("t", "local-1-1"));
        QVERIFY(model.contains("t", "5002"));
        QVERIFY(!model.contains("t", "local-1-2"));
        QCOMPARE(model.data(model.index(1), MessageModel::StatusRole).toString(), QString("sent"));

        QCOMPARE(model.oldestMessageId("t"), QString("5002"));
        QCOMPARE(model.latestMessageId("t"), QString("5002"));
    }

    void testBankCardEchoPreservesDetails() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem echo;
        echo.id = "local-9-1"; echo.cliMsgId = "cli-bank-1"; echo.ts = 10; echo.isMine = true;
        echo.messageType = "bankcard"; echo.text = "custom note";
        echo.extra = {{"binBank", 970436}, {"bankName", "Vietcombank"}, {"accountNumber", "0123456789"},
                      {"accountHolder", "NGUYEN VAN A"}, {"desc", "NGUYEN VAN A"}};
        model.mergeMessages("t", {echo});

        MessageItem server;
        server.id = "900"; server.cliMsgId = "cli-bank-1"; server.ts = 10; server.isMine = true;
        server.messageType = "bankcard"; server.text = "Thông tin chuyển khoản";
        server.extra = {{"binBank", 0}, {"bankName", ""}};
        model.mergeMessages("t", {server});

        QCOMPARE(model.rowCount(), 1);
        QVERIFY(model.contains("t", "900"));
        QVERIFY(!model.contains("t", "local-9-1"));
        const QVariantMap extra = model.data(model.index(0), MessageModel::ExtraRole).toMap();
        QCOMPARE(extra.value("binBank").toInt(), 970436);
        QCOMPARE(extra.value("accountNumber").toString(), QString("0123456789"));
        QCOMPARE(extra.value("accountHolder").toString(), QString("NGUYEN VAN A"));
        QCOMPARE(extra.value("bankName").toString(), QString("Vietcombank"));
        QCOMPARE(extra.value("desc").toString(), QString("NGUYEN VAN A"));
        QCOMPARE(model.data(model.index(0), MessageModel::TextRole).toString(), QString("custom note"));
    }

    void testBankCardEchoWithoutAccountMergesWithLocal() {
        MessageModel model;
        model.loadConversation("c-bank-echo");
        MessageItem local;
        local.id = "local-bank-2";
        local.cliMsgId = "9101";
        local.ts = 1700000000000;
        local.isMine = true;
        local.senderId = "u-me";
        local.status = "sending";
        local.messageType = "bankcard";
        local.text = "ACB · 19176667";
        local.extra = {{"accountNumber", "19176667"}, {"bankName", "ACB"}, {"binBank", 970416}, {"accountHolder", "FIXTURE HOLDER"}};
        model.mergeMessages("c-bank-echo", {local});

        MessageItem echo;
        echo.id = "srv-bank-echo";
        echo.cliMsgId = "7777";
        echo.ts = 1700000002000;
        echo.isMine = true;
        echo.senderId = "u-me";
        echo.messageType = "bankcard";
        echo.text = "Thông tin chuyển khoản";
        echo.extra = {{"desc", "Open Zalo on your phone"}};
        model.mergeMessages("c-bank-echo", {echo});
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), MessageModel::IdRole).toString(), QStringLiteral("srv-bank-echo"));
        QCOMPARE(model.data(model.index(0), MessageModel::ExtraRole).toMap().value("accountNumber").toString(), QStringLiteral("19176667"));
    }

    void testSameBatchCliMsgIdDuplicatesInOpenThread() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem first; first.id = "100"; first.cliMsgId = "1700000000100"; first.senderId = "u1"; first.ts = 1;
        model.mergeMessages("t", {first});
        QCOMPARE(model.rowCount(), 1);

        MessageItem phoneCopy; phoneCopy.id = "1700000000200"; phoneCopy.cliMsgId = "1700000000200";
        phoneCopy.senderId = "u1"; phoneCopy.text = "fixture"; phoneCopy.ts = 2;
        MessageItem serverCopy = phoneCopy; serverCopy.id = "9200";
        model.mergeMessages("t", {phoneCopy, serverCopy});
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(model.contains("t", "9200"));
        QVERIFY(!model.contains("t", "1700000000200"));
    }

    void testResyncDedupesByCliMsgId() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem synced; synced.id = "1700000000009"; synced.cliMsgId = "1700000000009"; synced.text = "x";
        synced.ts = 5; synced.isMine = true;
        model.mergeMessages("t", {synced});
        MessageItem server = synced; server.id = "9001";
        model.mergeMessages("t", {server});
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(model.contains("t", "9001"));
    }

    void testLinkDetectionCoversBareDomainsAndStyles() {
        const auto links = MessageModel::findLinks(QStringLiteral("xem vt.example.com/abc, fb.watch/x1 va https://a.example.vn/p?q=1."));
        QCOMPARE(links.size(), 3);
        QCOMPARE(links.at(0).href, QStringLiteral("https://vt.example.com/abc"));
        QCOMPARE(links.at(1).href, QStringLiteral("https://fb.watch/x1"));
        QCOMPARE(links.at(2).href, QStringLiteral("https://a.example.vn/p?q=1"));
        QVERIFY(MessageModel::findLinks(QStringLiteral("fixture@example.com")).isEmpty());
        QVERIFY(MessageModel::findLinks(QStringLiteral("ver 1.2.3 and file.txt")).isEmpty());
        QVERIFY(MessageModel::findLinks(QStringLiteral("example.community")).isEmpty());
        QCOMPARE(MessageModel::linkifyPlain(QStringLiteral("a <b> example.com")),
                 QStringLiteral("a &lt;b&gt; <a href=\"https://example.com\">example.com</a>"));

        const QString text = QStringLiteral("go https://example.com/long/path now");
        const QVariantList styles{QVariantMap{{"start", 12}, {"len", 6}, {"st", "b"}}};
        const QString html = MessageModel::styledHtml(text, {}, styles);
        QCOMPARE(html.count(QStringLiteral("href=\"https://example.com/long/path\"")), 3);
        QVERIFY(!html.contains(QStringLiteral("href=\"https://example.com/lo\"")));
    }

    void testStyledHtmlSplitsCommaJoinedStyles() {
        const QString text = QStringLiteral("Xin chào\nmục một");
        const QVariantList styles{
            QVariantMap{{"start", 0}, {"len", 8}, {"st", "b,i,c_db342e,f_18"}},
            QVariantMap{{"start", 9}, {"len", 7}, {"st", "lst_1,u"}},
        };
        const QString html = MessageModel::styledHtml(text, {}, styles);
        QVERIFY(html.contains(QStringLiteral("<b>")));
        QVERIFY(html.contains(QStringLiteral("<i>")));
        QVERIFY(html.contains(QStringLiteral("color:#db342e")));
        QVERIFY(html.contains(QStringLiteral("font-size:")));
        QVERIFY(html.contains(QStringLiteral("<u>")));
        QVERIFY(html.contains(QStringLiteral("• ")));
    }

    void testEmoticonShortcodes() {
        const QString pacman = MessageModel::linkify(QStringLiteral("hay :v"));
        QVERIFY(pacman.contains(QStringLiteral("image://icon/pacman/17")));
        QVERIFY(pacman.contains(QStringLiteral("width=\"17\" height=\"17\"")));
        QVERIFY(MessageModel::linkify(QStringLiteral("hay :V")).contains(QStringLiteral("image://icon/pacman/17")));
        QVERIFY(MessageModel::linkify(QStringLiteral("peace :v:")).contains(QString::fromUtf8("✌️")));
        QVERIFY(MessageModel::linkify(QStringLiteral("haha =))")).contains(QString::fromUtf8("🤣")));
        QVERIFY(MessageModel::linkify(QStringLiteral("gui /-loveu")).contains(QString::fromUtf8("🤟")));
        QVERIFY(MessageModel::linkify(QStringLiteral("vo tay :handclap")).contains(QStringLiteral("image://icon/clapping/19")));
        QVERIFY(MessageModel::linkify(QStringLiteral("tang /-rose va /-coffee")).contains(QString::fromUtf8("🌹")));
        QVERIFY(MessageModel::linkify(QStringLiteral("tang /-rose va /-coffee")).contains(QString::fromUtf8("☕")));
        QVERIFY(MessageModel::linkify(QStringLiteral("ok /-strong")).contains(QString::fromUtf8("👍")));
        QVERIFY(MessageModel::linkify(QStringLiteral("cam on /-thanks")).contains(QString::fromUtf8("👏")));
        QVERIFY(MessageModel::linkify(QStringLiteral("co /-flag")).contains(QString::fromUtf8("🇻🇳")));
        QVERIFY(MessageModel::linkify(QStringLiteral("e then /-showlove")).contains(QStringLiteral("image://icon/shy/19")));
        QVERIFY(MessageModel::linkify(QStringLiteral("hi :-|")).contains(QStringLiteral("image://icon/embarrassed/19")));
        QCOMPARE(MessageModel::convertForSending(QStringLiteral("hi :v :handclap :-|")),
                 QStringLiteral("hi 😃 🙌 😐"));
        QVERIFY(!MessageModel::convertForSending(QStringLiteral(":v :+")).contains(QChar(0xFDD0)));
        QVERIFY(MessageModel::linkify(QStringLiteral("12:30")).contains(QStringLiteral("12:30")));
        QVERIFY(MessageModel::linkify(QStringLiteral("https://a.b:8080/v")).contains(QStringLiteral("8080/v")));
        QVERIFY(!MessageModel::linkify(QStringLiteral(":))))")).contains(QString::fromUtf8("😆")));
        QVERIFY(!MessageModel::linkify(QStringLiteral("=))))")).contains(QString::fromUtf8("🤣")));
        QVERIFY(!MessageModel::linkify(QStringLiteral("(:))")).contains(QString::fromUtf8("🤣")));
        QVERIFY(!MessageModel::linkify(QStringLiteral(":))!")).contains(QString::fromUtf8("🤣")));
        QVERIFY(MessageModel::linkify(QStringLiteral("hi :))) ok")).contains(QString::fromUtf8("😆")));
        QVERIFY(MessageModel::linkify(QStringLiteral("hi =)) ok")).contains(QString::fromUtf8("🤣")));

        const QString mixed = MessageModel::linkify(
            QStringLiteral("Xin chao 123 😄 ❤️ 👍🏽 🇻🇳 👨‍👩‍👧‍👦 1️⃣ 12:30"));
        QVERIFY(mixed.contains(QStringLiteral("<span style=\"font-size:19px;\">😄</span>")));
        QVERIFY(mixed.contains(QStringLiteral("<span style=\"font-size:19px;\">❤️</span>")));
        QVERIFY(mixed.contains(QStringLiteral("<span style=\"font-size:19px;\">👍🏽</span>")));
        QVERIFY(mixed.contains(QStringLiteral("<span style=\"font-size:19px;\">🇻🇳</span>")));
        QVERIFY(mixed.contains(QStringLiteral("<span style=\"font-size:19px;\">👨‍👩‍👧‍👦</span>")));
        QVERIFY(mixed.contains(QStringLiteral("<span style=\"font-size:19px;\">1️⃣</span>")));
        QVERIFY(!MessageModel::linkify(QStringLiteral("Xin chào 123 12:30")).contains(QStringLiteral("font-size:")));

        const QString smallStyled = MessageModel::styledHtml(
            QStringLiteral("hi 😄 :v"), {},
            QVariantList{QVariantMap{{"start", 0}, {"len", 8}, {"st", "f_13"}}});
        QVERIFY(smallStyled.contains(QStringLiteral("<span style=\"font-size:16px;\">😄</span>")));
        QVERIFY(smallStyled.contains(QStringLiteral("image://icon/pacman/14")));
        QVERIFY(smallStyled.contains(QStringLiteral("width=\"14\" height=\"14\"")));

        const QString normalStyled = MessageModel::styledHtml(
            QStringLiteral("hi 😄 :v"), {},
            QVariantList{QVariantMap{{"start", 0}, {"len", 8}, {"st", "b"}}});
        QVERIFY(normalStyled.contains(QStringLiteral("<span style=\"font-size:19px;\">😄</span>")));
        QVERIFY(normalStyled.contains(QStringLiteral("image://icon/pacman/17")));
        QVERIFY(normalStyled.contains(QStringLiteral("width=\"17\" height=\"17\"")));

        const QString largeStyled = MessageModel::styledHtml(
            QStringLiteral("hi 😄 :v"), {},
            QVariantList{QVariantMap{{"start", 0}, {"len", 8}, {"st", "f_18"}}});
        QVERIFY(largeStyled.contains(QStringLiteral("<span style=\"font-size:23px;\">😄</span>")));
        QVERIFY(largeStyled.contains(QStringLiteral("image://icon/pacman/20")));
        QVERIFY(largeStyled.contains(QStringLiteral("width=\"20\" height=\"20\"")));

        QCOMPARE(MessageModel::jumboEmojiSizeFor(QStringLiteral("😄")), 44);
        QCOMPARE(MessageModel::jumboEmojiSizeFor(QStringLiteral(":v")), 44);
        QCOMPARE(MessageModel::jumboEmojiSizeFor(QStringLiteral(" 😄 :v ")), 36);
        QCOMPARE(MessageModel::jumboEmojiSizeFor(QStringLiteral("😄 ❤️ :v")), 32);
        QCOMPARE(MessageModel::jumboEmojiSizeFor(QStringLiteral("👨‍👩‍👧‍👦 🇻🇳 👍🏽")), 32);
        QCOMPARE(MessageModel::jumboEmojiSizeFor(QStringLiteral("😄 ❤️ 👍 :v")), 0);
        QCOMPARE(MessageModel::jumboEmojiSizeFor(QStringLiteral("hi :v")), 0);
        QCOMPARE(MessageModel::jumboEmojiSizeFor(QStringLiteral("123")), 0);

        MessageModel jm;
        jm.loadConversation(QStringLiteral("c-jumbo"));
        MessageItem j1; j1.id = QStringLiteral("j1"); j1.ts = 1; j1.text = QStringLiteral(":v");
        MessageItem j2; j2.id = QStringLiteral("j2"); j2.ts = 2; j2.text = QStringLiteral("😄 ❤️");
        MessageItem j3; j3.id = QStringLiteral("j3"); j3.ts = 3; j3.text = QStringLiteral("😄 ❤️ :v");
        MessageItem jQuoted; jQuoted.id = QStringLiteral("jq"); jQuoted.ts = 4; jQuoted.text = QStringLiteral("😄"); jQuoted.quoteText = QStringLiteral("ref");
        MessageItem jMent; jMent.id = QStringLiteral("jm"); jMent.ts = 5; jMent.text = QStringLiteral("😄");
        jMent.mentions.append({QStringLiteral("u1"), 0, 1});
        MessageItem jStyled; jStyled.id = QStringLiteral("js"); jStyled.ts = 6; jStyled.text = QStringLiteral("😄");
        jStyled.extra.insert(QStringLiteral("styles"), QVariantList{QVariantMap{{"start", 0}, {"len", 2}, {"st", "b"}}});
        jm.mergeMessages(QStringLiteral("c-jumbo"), {j1, j2, j3, jQuoted, jMent, jStyled});

        QCOMPARE(jm.data(jm.index(0), MessageModel::JumboEmojiSizeRole).toInt(), 44);
        QVERIFY(jm.data(jm.index(0), MessageModel::RichTextRole).toString().contains(QStringLiteral("image://icon/pacman/40")));
        QVERIFY(jm.data(jm.index(0), MessageModel::RichTextRole).toString().contains(QStringLiteral("width=\"40\" height=\"40\"")));
        QCOMPARE(jm.data(jm.index(1), MessageModel::JumboEmojiSizeRole).toInt(), 36);
        QVERIFY(jm.data(jm.index(1), MessageModel::RichTextRole).toString().contains(QStringLiteral("font-size:36px;")));
        QCOMPARE(jm.data(jm.index(2), MessageModel::JumboEmojiSizeRole).toInt(), 32);
        QVERIFY(jm.data(jm.index(2), MessageModel::RichTextRole).toString().contains(QStringLiteral("image://icon/pacman/29")));
        QVERIFY(jm.data(jm.index(2), MessageModel::RichTextRole).toString().contains(QStringLiteral("width=\"29\" height=\"29\"")));
        QCOMPARE(jm.data(jm.index(3), MessageModel::JumboEmojiSizeRole).toInt(), 0);
        QCOMPARE(jm.data(jm.index(4), MessageModel::JumboEmojiSizeRole).toInt(), 0);
        QCOMPARE(jm.data(jm.index(5), MessageModel::JumboEmojiSizeRole).toInt(), 0);

        jm.markRecalled(QStringLiteral("c-jumbo"), QStringLiteral("j1"), QStringLiteral("Recalled"));
        QCOMPARE(jm.data(jm.index(0), MessageModel::JumboEmojiSizeRole).toInt(), 0);
    }

    void testSingleEmojiTextGate() {
        EmojiCatalog catalog;
        for (const char* text : {"→", "✓", "★", "™", "±", "©", "®", "─", "∑", "☐", "A", "1", "#", "", "   ",
                                 "→ ✓", "❤", "👍👍"}) {
            const QString s = QString::fromUtf8(text);
            QVERIFY2(!catalog.isSingleEmojiText(s), qPrintable(QStringLiteral("should stay in bubble: %1").arg(s)));
        }
        for (const char* text : {"❤️", "✅", "⭐", "😭", "☕", "✈️", "⚽", "👍", "🇻🇳", "👍🏽",
                                 "👨‍👩‍👧‍👦", "❤️‍🔥", "1️⃣", "#️⃣", "™️", "©️", "  😭  "}) {
            const QString s = QString::fromUtf8(text);
            QVERIFY2(catalog.isSingleEmojiText(s), qPrintable(QStringLiteral("should render big: %1").arg(s)));
        }
    }

    void testGroupSeenRecording() {
        MessageModel model;
        model.loadConversation("g-1");
        MessageItem m;
        m.id = "msg-101";
        m.text = "Hello group";
        m.ts = 1000;
        m.isMine = true;
        m.status = "sent";
        model.mergeMessages("g-1", {m});

        QCOMPARE(model.data(model.index(0), MessageModel::SeenUidsRole).toStringList().size(), 0);
        QCOMPARE(model.data(model.index(0), MessageModel::StatusRole).toString(), QString("sent"));

        model.recordGroupSeen("g-1", "msg-101", "user-2");
        model.recordGroupSeen("g-1", "msg-101", "user-3");
        model.recordGroupSeen("g-1", "msg-101", "user-2");

        const QStringList seen = model.data(model.index(0), MessageModel::SeenUidsRole).toStringList();
        QCOMPARE(seen.size(), 2);
        QCOMPARE(seen.at(0), QString("user-2"));
        QCOMPARE(seen.at(1), QString("user-3"));
        QCOMPARE(model.data(model.index(0), MessageModel::StatusRole).toString(), QString("seen"));
    }

    void testReadPointsAndConversationActions() {
        MessageModel msgs;
        MessageItem mine; mine.id = "100"; mine.isMine = true; mine.ts = 1;
        MessageItem in1; in1.id = "101"; in1.ts = 2;
        MessageItem in2; in2.id = "102"; in2.ts = 3;
        msgs.mergeMessages("t", {mine, in1, in2});
        QCOMPARE(msgs.countIncomingAfter("t", "100"), 2);
        QCOMPARE(msgs.countIncomingAfter("t", "101"), 1);
        QCOMPARE(msgs.countIncomingAfter("t", "102"), 0);

        ConversationModel convs;
        ConversationItem c; c.id = "t";
        convs.setConversations({c});
        convs.setUnreadCount("t", 2);
        QCOMPARE(convs.totalUnreadCount(), 2);
        convs.removeConversation("t");
        QCOMPARE(convs.rowCount(), 0);
        QCOMPARE(convs.totalUnreadCount(), 0);

        ConversationItem c2; c2.id = "t2";
        convs.setConversations({c2});
        convs.setDraft("t2", QStringLiteral("draft text"));
        convs.setMemberAvatars("t2", {QVariantMap{{"name", QStringLiteral("A")}}});
        QCOMPARE(convs.draft("t2"), QStringLiteral("draft text"));
        QCOMPARE(convs.memberAvatars("t2").size(), 1);
        convs.removeConversation("t2");
        QVERIFY(convs.draft("t2").isEmpty());
        QVERIFY(convs.memberAvatars("t2").isEmpty());

        msgs.clearThread("t");
        QCOMPARE(msgs.threadSize("t"), 0);
    }

    void testQuoteRoles() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem m; m.id = "1"; m.text = "reply"; m.quoteMsgId = "0"; m.quoteSender = "Fixture"; m.quoteText = "orig";
        model.mergeMessages("t", {m});
        QCOMPARE(model.data(model.index(0), MessageModel::QuoteTextRole).toString(), QString("orig"));
        QCOMPARE(model.data(model.index(0), MessageModel::QuoteSenderRole).toString(), QString("Fixture"));
    }

    void testForwardedAndExpireRoles() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem m;
        m.id = "f1";
        m.text = "test";
        m.isForwarded = true;
        m.isE2EE = true;
        m.expireOn = 1800000000000LL;
        model.mergeMessages("t", {m});
        QCOMPARE(model.data(model.index(0), MessageModel::IsForwardedRole).toBool(), true);
        QCOMPARE(model.data(model.index(0), MessageModel::IsE2EERole).toBool(), true);
        QCOMPARE(model.data(model.index(0), MessageModel::ExpireOnRole).toLongLong(), 1800000000000LL);
    }

    void testPresentationRoles() {
        MessageModel model;
        model.loadConversation("t");
        const qint64 day = QDateTime(QDate(2026, 11, 2), QTime(9, 0)).toMSecsSinceEpoch();
        MessageItem a; a.id = "1"; a.senderId = "u"; a.ts = day;
        MessageItem b; b.id = "2"; b.senderId = "u"; b.ts = day + 60000;
        MessageItem c; c.id = "3"; c.senderId = "u"; c.ts = day + 60000 + 31 * 60000;
        MessageItem d; d.id = "4"; d.isMine = true; d.senderId = "me"; d.ts = day + 86400000; d.status = "sent";
        MessageItem e; e.id = "5"; e.isMine = true; e.senderId = "me"; e.ts = day + 86400000 + 1000; e.status = "seen";
        model.mergeMessages("t", {a, b, c, d, e});
        auto role = [&](int row, int r) { return model.data(model.index(row), r).toBool(); };
        QVERIFY(role(0, MessageModel::FirstInGroupRole));
        QVERIFY(!role(0, MessageModel::LastInGroupRole));
        QVERIFY(!role(1, MessageModel::FirstInGroupRole));
        QVERIFY(role(1, MessageModel::LastInGroupRole));
        QVERIFY(role(2, MessageModel::FirstInGroupRole));
        QVERIFY(role(0, MessageModel::DateSeparatorRole));
        QVERIFY(!role(1, MessageModel::DateSeparatorRole));
        QVERIFY(role(3, MessageModel::DateSeparatorRole));
        QVERIFY(!role(3, MessageModel::ShowStatusRole));
        QVERIFY(role(4, MessageModel::ShowStatusRole));
        QVERIFY(!role(0, MessageModel::ShowStatusRole));
    }

    void testLastInGroupLongMediaRun() {
        // 20 stickers from one sender, 4 minutes apart: within the 30-minute
        // group window pairwise, but past the 16-tile media-run cap as a
        // whole. Only the true last row may report lastInGroup.
        MessageModel model;
        model.loadConversation("t");
        const qint64 day = QDateTime(QDate(2026, 11, 2), QTime(9, 0)).toMSecsSinceEpoch();
        QVector<MessageItem> stickers;
        for (int i = 0; i < 20; ++i) {
            MessageItem m;
            m.id = QStringLiteral("s%1").arg(i);
            m.senderId = "u";
            m.messageType = "sticker";
            m.ts = day + i * 4 * 60000;
            stickers.append(m);
        }
        model.mergeMessages("t", stickers);
        QCOMPARE(model.rowCount(), 20);
        auto last = [&](int row) { return model.data(model.index(row), MessageModel::LastInGroupRole).toBool(); };
        QVERIFY2(!last(0), "row 0 is mid-group, not last");
        QVERIFY2(!last(15), "row 15 is mid-group, not last");
        QVERIFY2(!last(18), "row 18 is mid-group, not last");
        QVERIFY2(last(19), "the final sticker ends the group");
    }

    void testChunkedMergeDedupesAcrossChunks() {
        // Sync imports arrive in chunks; each chunk must dedupe against
        // everything merged before it (by id, and by cliMsgId for echoes).
        MessageModel model;
        model.loadConversation("t");
        auto msg = [](const QString& id, qint64 ts, const QString& cli = QString()) {
            MessageItem m;
            m.id = id;
            m.cliMsgId = cli;
            m.senderId = "u";
            m.ts = ts;
            m.text = "text-" + id;
            return m;
        };
        model.mergeMessages("t", {msg("1", 1000), msg("2", 2000), msg("local-9", 3000, "cli-9")});
        model.mergeMessages("t", {msg("2", 2000), msg("9", 3000, "cli-9"), msg("3", 4000)});
        model.mergeMessages("t", {msg("3", 4000), msg("4", 5000)});
        QCOMPARE(model.rowCount(), 5);
        QCOMPARE(model.data(model.index(0), MessageModel::IdRole).toString(), QString("1"));
        QCOMPARE(model.data(model.index(1), MessageModel::IdRole).toString(), QString("2"));
        QCOMPARE(model.data(model.index(2), MessageModel::IdRole).toString(), QString("9"));
        QCOMPARE(model.data(model.index(3), MessageModel::IdRole).toString(), QString("3"));
        QCOMPARE(model.data(model.index(4), MessageModel::IdRole).toString(), QString("4"));
        // Many further overlapping chunks must not grow or reorder the thread.
        for (int round = 0; round < 10; ++round) {
            model.mergeMessages("t", {msg("1", 1000), msg("4", 5000), msg("5", 6000)});
            QCOMPARE(model.rowCount(), 6);
        }
        QCOMPARE(model.data(model.index(5), MessageModel::IdRole).toString(), QString("5"));
    }

    void testLinkifyEscapesAndLinks() {
        const QString html = MessageModel::linkify("xem https://example.com/a?b=1, và <b>đậm</b>\nwww.example.org.");
        QVERIFY(html.contains("<a href=\"https://example.com/a?b=1\">https://example.com/a?b=1</a>,"));
        QVERIFY(html.contains("&lt;b&gt;đậm&lt;/b&gt;"));
        QVERIFY(html.contains("<br>"));
        QVERIFY(html.contains("<a href=\"https://www.example.org\">www.example.org</a>."));
    }

    void testMentionRenderingUsesLocalAliasAndFallback() {
        MessageModel model;
        model.loadConversation("c");
        QHash<QString, QString> aliases{{"u-a", "My Bro"}, {"u-at", "@Already"}};
        model.setSenderResolver([&aliases](const QString& uid) {
            return qMakePair(aliases.value(uid), QString());
        });
        MessageItem m;
        m.id = "1";
        m.senderId = "u-peer";
        m.text = QStringLiteral("@Lê Văn A hi @All @Ghost @Already");
        m.ts = 100;
        const auto addMention = [&m](const QString& uid, const QString& needle) {
            MessageMention mention;
            mention.uid = uid;
            mention.pos = m.text.indexOf(needle);
            mention.len = needle.size();
            m.mentions.append(mention);
        };
        addMention("u-a", "@Lê Văn A");
        addMention("-1", "@All");
        addMention("u-missing", "@Ghost");
        addMention("u-at", "@Already");
        model.mergeMessages("c", {m});
        const int row = model.rowOfMessage("1");
        QVERIFY(row >= 0);
        const auto html = [&model, row]() {
            return model.data(model.index(row), MessageModel::RichTextRole).toString();
        };
        QVERIFY(html().contains(">@My Bro<"));
        QVERIFY(!html().contains("Lê Văn A"));
        QVERIFY(html().contains(">@All<"));
        QVERIFY(html().contains(">@Ghost<"));
        QVERIFY(html().contains(">@Already<"));
        QVERIFY(!html().contains("@@Already"));

        aliases["u-a"] = "Bestie";
        model.refreshSenders();
        QVERIFY(html().contains(">@Bestie<"));
        QVERIFY(!html().contains("@My Bro"));

        // A style boundary splitting a mention must still render its label once.
        const QString styled = MessageModel::styledHtml(
            QStringLiteral("@Lê Văn A hi"), {MessageMention{QStringLiteral("u-a"), 0, 9}},
            QVariantList{QVariantMap{{"start", 0}, {"len", 4}, {"st", "b"}}},
            [](const QString& uid) { return uid == QLatin1String("u-a") ? QStringLiteral("My Bro") : QString(); });
        QCOMPARE(styled.count(QStringLiteral("@My Bro")), 1);
        QVERIFY(!styled.contains("Lê Văn A"));
    }

    void testSenderDisplayAliasPrecedenceAndRefresh() {
        MessageModel model;
        model.loadConversation("c");
        QHash<QString, QString> aliases{{"u-a", QStringLiteral("  Alias\t One  ")}};
        QHash<QString, QString> avatars{{"u-a", QStringLiteral("https://cdn.example/alias.png")}};
        model.setSenderResolver([&aliases, &avatars](const QString& uid) {
            return qMakePair(aliases.value(uid), avatars.value(uid));
        });
        MessageItem media;
        media.id = "m1"; media.senderId = "u-a"; media.senderName = "Real Name";
        media.senderAvatar = "https://cdn.example/old.png"; media.messageType = "image";
        media.mediaUrl = "https://cdn.example/thumb.png"; media.href = "https://cdn.example/full.png"; media.ts = 10;
        MessageItem link;
        link.id = "m2"; link.senderId = "u-a"; link.senderName = "Real Name";
        link.text = "see https://example.org/x"; link.ts = 11;
        MessageItem fallback;
        fallback.id = "m3"; fallback.senderId = "u-b"; fallback.senderName = "Cached Name"; fallback.text = "hello"; fallback.ts = 12;
        MessageItem sys;
        sys.id = "m4"; sys.senderId = "system"; sys.senderName = "System Name"; sys.text = "sys"; sys.ts = 13;
        model.mergeMessages("c", {media, link, fallback, sys});

        const int row = model.rowOfMessage("m1");
        QVERIFY(row >= 0);
        QCOMPARE(model.data(model.index(row), MessageModel::SenderNameRole).toString(), QStringLiteral("Alias One"));
        QCOMPARE(model.data(model.index(row), MessageModel::SenderAvatarRole).toString(), QStringLiteral("https://cdn.example/alias.png"));
        QCOMPARE(model.mediaItems().value(0).toMap().value("senderName").toString(), QStringLiteral("Alias One"));
        QCOMPARE(model.sharedItems("media").value(0).toMap().value("senderName").toString(), QStringLiteral("Alias One"));
        QCOMPARE(model.sharedItems("link").value(0).toMap().value("senderName").toString(), QStringLiteral("Alias One"));
        QCOMPARE(model.getMessageById("m1").value("senderName").toString(), QStringLiteral("Alias One"));
        QCOMPARE(model.data(model.index(model.rowOfMessage("m3")), MessageModel::SenderNameRole).toString(), QStringLiteral("Cached Name"));
        QCOMPARE(model.data(model.index(model.rowOfMessage("m4")), MessageModel::SenderNameRole).toString(), QStringLiteral("System Name"));

        QSignalSpy spy(&model, &QAbstractItemModel::dataChanged);
        aliases["u-a"] = QStringLiteral("  New \t Alias  ");
        model.refreshSenders();
        QVERIFY(spy.count() >= 1);
        QCOMPARE(model.data(model.index(row), MessageModel::SenderNameRole).toString(), QStringLiteral("New Alias"));
        QCOMPARE(model.mediaItems().value(0).toMap().value("senderName").toString(), QStringLiteral("New Alias"));
        QCOMPARE(model.getMessageById("m1").value("senderName").toString(), QStringLiteral("New Alias"));
    }

    void testMediaItemsForViewer() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem p1; p1.id = "1"; p1.ts = 1; p1.messageType = "image"; p1.mediaUrl = "file:///thumb1.png"; p1.href = "file:///full1.png";
        MessageItem t1; t1.id = "2"; t1.ts = 2; t1.text = "hi";
        MessageItem p2; p2.id = "3"; p2.ts = 3; p2.messageType = "image"; p2.mediaUrl = "file:///only-thumb.png";
        MessageItem v1; v1.id = "4"; v1.ts = 4; v1.messageType = "video"; v1.mediaUrl = "file:///vthumb.png"; v1.href = "file:///clip.mp4";
        MessageItem gone; gone.id = "5"; gone.ts = 5; gone.messageType = "image"; gone.mediaUrl = "x"; gone.isRecalled = true;
        model.mergeMessages("t", {p1, t1, p2, v1, gone});
        const QVariantList items = model.mediaItems();
        QCOMPARE(items.size(), 3);
        QCOMPARE(items.at(0).toMap().value("url").toString(), QString("file:///full1.png"));
        QCOMPARE(items.at(0).toMap().value("isVideo").toBool(), false);
        QCOMPARE(items.at(1).toMap().value("url").toString(), QString("file:///only-thumb.png"));
        QCOMPARE(items.at(2).toMap().value("url").toString(), QString("file:///clip.mp4"));
        QCOMPARE(items.at(2).toMap().value("isVideo").toBool(), true);
    }

    void testConversationModelInitial() {
        ConversationModel model;
        QCOMPARE(model.rowCount(), 0);
        QCOMPARE(model.totalUnreadCount(), 0);

        model.addConversation({
            "conv-1", "Hội bạn", "Xin chào", "10:00", 2, true, false, "", "priority", ""
        });
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.totalUnreadCount(), 2);
        QCOMPARE(model.conversations().size(), 1);
        QCOMPARE(model.conversations().first().id, QStringLiteral("conv-1"));
    }

    void testConversationClearUnread() {
        ConversationModel model;
        model.addConversation({
            "conv-1", "Hội bạn", "Xin chào", "10:00", 2, true, false, "", "priority", ""
        });
        QCOMPARE(model.totalUnreadCount(), 2);
        model.clearUnread("conv-1");
        QCOMPARE(model.totalUnreadCount(), 0);
    }

    void testWelcomeCountsExcludeHiddenAndArchived() {
        ConversationModel model;
        ConversationItem unread; unread.id = "u-1"; unread.name = "Alice"; unread.unreadCount = 3;
        ConversationItem unreadHidden; unreadHidden.id = "u-hidden"; unreadHidden.name = "Secret"; unreadHidden.unreadCount = 5;
        ConversationItem unreadArchived; unreadArchived.id = "u-arch"; unreadArchived.name = "Old"; unreadArchived.unreadCount = 2;
        ConversationItem read; read.id = "u-2"; read.name = "Bob";
        model.setConversations({unread, unreadHidden, unreadArchived, read});

        QCOMPARE(model.unreadChatCount(), 3);
        model.setHiddenThreads({"u-hidden"});
        QCOMPARE(model.unreadChatCount(), 2);
        model.setArchivedThreads({"u-arch"});
        QCOMPARE(model.unreadChatCount(), 1);
        // Message total keeps its own (hidden-only) rule.
        QCOMPARE(model.totalUnreadCount(), 5);
    }

    void testAllUnreadMutedFollowsMuting() {
        ConversationModel convs;
        ConversationItem a; a.id = "a";
        ConversationItem b; b.id = "b";
        convs.setConversations({a, b});
        QVERIFY(!convs.allUnreadMuted());
        convs.setUnreadCount("a", 1);
        QVERIFY(!convs.allUnreadMuted());
        convs.setMuted("a", true);
        QVERIFY(convs.allUnreadMuted());
        convs.setUnreadCount("b", 1);
        QVERIFY(!convs.allUnreadMuted());
        convs.setMuted("b", true);
        QVERIFY(convs.allUnreadMuted());
        convs.clearUnread("a");
        convs.clearUnread("b");
        QVERIFY(!convs.allUnreadMuted());
    }

    void testReplyStepSkipsUnreplyable() {
        MessageModel model;
        model.loadConversation("c");
        MessageItem a; a.id = "1001"; a.messageType = "text"; a.ts = 100; a.text = "a";
        MessageItem local; local.id = "local-1"; local.messageType = "text"; local.ts = 200; local.text = "local";
        MessageItem recalled; recalled.id = "1002"; recalled.messageType = "text"; recalled.ts = 300; recalled.isRecalled = true;
        MessageItem voice; voice.id = "1003"; voice.messageType = "voice"; voice.ts = 400;
        model.mergeMessages("c", {a, local, recalled, voice});
        QCOMPARE(model.replyStep("1001", 1), QStringLiteral("1003"));
        QCOMPARE(model.replyStep("1003", -1), QStringLiteral("1001"));
        QCOMPARE(model.replyStep("1001", -1), QString());
        QCOMPARE(model.replyStep("", 1), QString());
        QCOMPARE(model.replyStep("1003", 1), QString());
    }

    void testPinnedPeopleDirectOnly() {
        ConversationModel model;
        ConversationItem person; person.id = "u-1"; person.name = "Alice Kim"; person.avatarUrl = "a.png"; person.isPinned = true;
        ConversationItem group; group.id = "g-1"; group.name = "Class"; group.isGroup = true; group.isPinned = true;
        ConversationItem hidden; hidden.id = "u-hidden"; hidden.name = "Secret"; hidden.isPinned = true;
        ConversationItem plain; plain.id = "u-2"; plain.name = "Bob";
        model.setConversations({person, group, hidden, plain});
        model.setHiddenThreads({"u-hidden"});

        const QVariantList people = model.pinnedPeople();
        QCOMPARE(people.size(), 1);
        QCOMPARE(people.at(0).toMap().value("id").toString(), QString("u-1"));
        QCOMPARE(people.at(0).toMap().value("name").toString(), QString("Alice Kim"));
        QCOMPARE(people.at(0).toMap().value("avatar").toString(), QString("a.png"));

        model.setPinned("u-1", false);
        QCOMPARE(model.pinnedPeople().size(), 0);
    }

    void testConversationModelViewModeDirectAndArchived() {
        ConversationModel model;
        ConversationItem cDirect;
        cDirect.id = "c-direct";
        cDirect.name = "Alice";
        cDirect.isGroup = false;

        ConversationItem cGroup;
        cGroup.id = "c-group";
        cGroup.name = "Work Group";
        cGroup.isGroup = true;
        cGroup.hasUnreadMention = false;

        ConversationItem cMention;
        cMention.id = "c-mention";
        cMention.name = "Class Group";
        cMention.isGroup = true;
        cMention.hasUnreadMention = true;
        cMention.unreadCount = 3;

        ConversationItem cArchived;
        cArchived.id = "c-archived";
        cArchived.name = "Old Chat";
        cArchived.isGroup = false;

        model.setConversations({cDirect, cGroup, cMention, cArchived});
        model.setArchivedThreads({"c-archived"});

        model.setViewMode("normal");
        QCOMPARE(model.rowCount(), 3);

        model.setViewMode("archived");
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), ConversationModel::IdRole).toString(), "c-archived");

        model.setViewMode("direct");
        QCOMPARE(model.rowCount(), 2);
        QSet<QString> directIds;
        directIds.insert(model.data(model.index(0), ConversationModel::IdRole).toString());
        directIds.insert(model.data(model.index(1), ConversationModel::IdRole).toString());
        QVERIFY(directIds.contains("c-direct"));
        QVERIFY(directIds.contains("c-mention"));
        QVERIFY(!directIds.contains("c-group"));

        model.setViewMode("normal");
        QSignalSpy convResetSpy(&model, &QAbstractItemModel::modelReset);
        QSignalSpy convDataSpy(&model, &QAbstractItemModel::dataChanged);
        cDirect.lastMessage = QStringLiteral("Updated message");
        cDirect.unreadCount = 4;
        model.upsertConversation(cDirect);
        QCOMPARE(convResetSpy.count(), 0);
        QVERIFY(convDataSpy.count() >= 1);
        const QList<int> changedRoles = convDataSpy.last().at(2).value<QList<int>>();
        QVERIFY(changedRoles.contains(ConversationModel::LastMessageRole));
        QVERIFY(changedRoles.contains(ConversationModel::UnreadCountRole));
    }

    void testSplitPriorityArchivedVisibilityAndCount() {
        ConversationModel model;
        ConversationItem normal; normal.id = "c-normal"; normal.name = "Normal";
        ConversationItem archived; archived.id = "c-arch"; archived.name = "Archived"; archived.unreadCount = 2;
        ConversationItem archivedHidden; archivedHidden.id = "c-arch-hidden"; archivedHidden.name = "Hidden"; archivedHidden.unreadCount = 5;
        model.setConversations({normal, archived, archivedHidden});
        model.setArchivedThreads({"c-arch", "c-arch-hidden"});
        model.setHiddenThreads({"c-arch-hidden"});

        QCOMPARE(model.archivedUnreadCount(), 2);
        QCOMPARE(model.rowCount(), 1);
        model.setViewMode("archived");
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), ConversationModel::IdRole).toString(), "c-arch");

        model.setSplitPriorityInbox(false);
        QCOMPARE(model.viewMode(), QStringLiteral("normal"));
        QCOMPARE(model.archivedUnreadCount(), 0);
        QCOMPARE(model.rowCount(), 2);
        QSet<QString> visible;
        for (int row = 0; row < model.rowCount(); ++row)
            visible.insert(model.data(model.index(row), ConversationModel::IdRole).toString());
        QVERIFY(visible.contains("c-normal"));
        QVERIFY(visible.contains("c-arch"));
        QVERIFY(!visible.contains("c-arch-hidden"));

        model.setSplitPriorityInbox(true);
        QCOMPARE(model.archivedUnreadCount(), 2);
        QCOMPARE(model.rowCount(), 1);
    }

    void testMessageModelAdd() {
        MessageModel model;
        int countBefore = model.rowCount();
        model.addMessage("Xin chào từ bộ kiểm thử tự động", true);
        QCOMPARE(model.rowCount(), countBefore + 1);

        QModelIndex lastIdx = model.index(countBefore);
        QCOMPARE(model.data(lastIdx, MessageModel::TextRole).toString(), "Xin chào từ bộ kiểm thử tự động");
        QCOMPARE(model.data(lastIdx, MessageModel::IsMineRole).toBool(), true);
    }

    void testMessageSearchAndGetById() {
        MessageModel model;
        model.addMessageDirect("conv-1", "m1", "Alice", "Xin chào mọi người", "10:00", false, false);
        model.addMessageDirect("conv-1", "m2", "Bob", "Hôm nay thời tiết đẹp quá", "10:01", false, false);
        model.addMessageDirect("conv-1", "m3", "Tôi", "Hẹn gặp mọi người vào chiều nay nhé", "10:02", true, false);

        model.loadConversation("conv-1");
        QCOMPARE(model.rowCount(), 3);

        QList<int> search1 = model.searchMessages("mọi người");
        QCOMPARE(search1.size(), 2);
        QCOMPARE(search1.at(0), 0);
        QCOMPARE(search1.at(1), 2);

        QList<int> search2 = model.searchMessages("thời tiết");
        QCOMPARE(search2.size(), 1);
        QCOMPARE(search2.at(0), 1);

        QList<int> searchEmpty = model.searchMessages("không tồn tại");
        QCOMPARE(searchEmpty.size(), 0);

        QVariantMap item = model.getMessageById("m2");
        QCOMPARE(item.value("id").toString(), "m2");
        QCOMPARE(item.value("senderName").toString(), "Bob");
        QCOMPARE(item.value("text").toString(), "Hôm nay thời tiết đẹp quá");
    }

    void testContactModelFilteringAndCounts() {
        ContactModel model;
        QCOMPARE(model.rowCount(), 0);

        ContactItem c1{"u1", "Đới Chàn", "https://zadn.vn/ava1.jpg", true, false, 0, "friends"};
        ContactItem c2{"u2", "Nguyễn Văn A", "https://zadn.vn/ava2.jpg", false, false, 0, "friends"};
        ContactItem c3{"g1", "Nhóm Gia Đình", "https://zadn.vn/grp1.jpg", true, true, 5, "groups"};
        ContactItem c4{"u3", "Người Lạ", "", false, false, 0, "invites"};

        model.setContacts({c1, c2, c3, c4});
        QCOMPARE(model.friendCount(), 2);
        QCOMPARE(model.groupCount(), 1);
        QCOMPARE(model.inviteCount(), 1);

        QCOMPARE(model.rowCount(), 2);

        QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);
        QSignalSpy dataSpy(&model, &QAbstractItemModel::dataChanged);

        model.setSearchFilter("Đới");
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), ContactModel::NameRole).toString(), "Đới Chàn");
        QCOMPARE(resetSpy.count(), 0);

        model.setSearchFilter("");
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(resetSpy.count(), 0);

        c2.isOnline = true;
        model.setContacts({c1, c2, c3, c4});
        QCOMPARE(resetSpy.count(), 0);
        QVERIFY(dataSpy.count() >= 1);
        const QList<int> contactRoles = dataSpy.last().at(2).value<QList<int>>();
        QVERIFY(contactRoles.contains(ContactModel::IsOnlineRole));

        model.setCategoryFilter("groups");
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), ContactModel::NameRole).toString(), "Nhóm Gia Đình");

        model.setCategoryFilter("invites");
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), ContactModel::NameRole).toString(), "Người Lạ");
    }

    void testPollMessageAndVoting() {
        MessageModel model;
        MessageItem pollItem;
        pollItem.id = "poll1";
        pollItem.messageType = "poll";
        pollItem.text = "Trưa nay ăn gì?";
        pollItem.ts = 1000;

        QVariantMap pData;
        pData["poll_id"] = 12345LL;
        pData["question"] = "Trưa nay ăn gì?";
        pData["closed"] = false;
        pData["num_vote"] = 0;
        pData["allow_multi_choices"] = false;

        QVariantList optList;
        QVariantMap opt1{{"option_id", 1}, {"content", "Cơm tấm"}, {"votes", 0}, {"voted", false}};
        QVariantMap opt2{{"option_id", 2}, {"content", "Phở bò"}, {"votes", 0}, {"voted", false}};
        optList << opt1 << opt2;
        pData["options"] = optList;
        pollItem.pollData = pData;

        model.mergeMessages("g1", {pollItem});
        model.loadConversation("g1");
        QCOMPARE(model.rowCount(), 1);

        const QVariantMap data = model.data(model.index(0), MessageModel::PollDataRole).toMap();
        QCOMPARE(data.value("poll_id").toLongLong(), 12345LL);
        QCOMPARE(data.value("num_vote").toInt(), 0);
        const QVariantList options = data.value("options").toList();
        QCOMPARE(options.size(), 2);
        QCOMPARE(options.at(0).toMap().value("option_id").toInt(), 1);
    }

    void testSingleBufferActiveConversation() {
        MessageModel model;
        MessageItem a1; a1.id = "101"; a1.text = "hello c1"; a1.ts = 10;
        MessageItem b1; b1.id = "201"; b1.text = "hello c2"; b1.ts = 20;
        model.mergeMessages("c1", {a1});
        model.mergeMessages("c2", {b1});
        QCOMPARE(model.threadSize("c1"), 1);
        QCOMPARE(model.threadSize("c2"), 1);

        model.loadConversation("c1");
        QVERIFY(!model.isActiveThreadDuplicatedForTesting());
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.threadSize("c1"), 1);

        MessageItem a2; a2.id = "102"; a2.text = "second c1"; a2.ts = 11;
        model.mergeMessages("c1", {a2});
        model.setReaction("c1", "101", "❤️ 1");
        model.setStatus("c1", "102", "seen");
        QVERIFY(!model.isActiveThreadDuplicatedForTesting());
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.threadSize("c1"), 2);

        model.loadConversation("c2");
        QVERIFY(!model.isActiveThreadDuplicatedForTesting());
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.threadSize("c1"), 2);
        QCOMPARE(model.threadSize("c2"), 1);
        QCOMPARE(model.message("c1", "101").reaction, QString("❤️ 1"));

        model.loadConversation("c1");
        QVERIFY(!model.isActiveThreadDuplicatedForTesting());
        QCOMPARE(model.rowCount(), 2);
    }

    void testEmojiCatalog() {
        QStandardPaths::setTestModeEnabled(true);
        EmojiCatalog catalog;
        QCOMPARE(EmojiCatalog::categoryCount(), 11);
        QVERIFY(EmojiCatalog::totalCount() >= 600);
        QCOMPARE(catalog.categories().size(), 11);
        QCOMPARE(catalog.currentCategory(), QStringLiteral("zalo"));
        QVERIFY(catalog.items().size() >= 80);
        bool sawPacman = false;
        for (const QVariant& v : catalog.items()) {
            const QVariantMap item = v.toMap();
            if (item.value(QStringLiteral("code")).toString() == QLatin1String(":v")) {
                QCOMPARE(item.value(QStringLiteral("icon")).toString(), QStringLiteral("pacman"));
                QCOMPARE(item.value(QStringLiteral("insert")).toString(), QStringLiteral(":v"));
                sawPacman = true;
            }
            if (item.value(QStringLiteral("code")).toString() == QLatin1String(":)"))
                QVERIFY(item.value(QStringLiteral("icon")).toString().isEmpty());
        }
        QVERIFY(sawPacman);

        catalog.selectCategory(QStringLiteral("smileys"));
        QVERIFY(catalog.items().size() >= 100);
        catalog.selectCategory(QStringLiteral("flags"));
        QVERIFY(catalog.items().size() >= 30);

        catalog.search(QStringLiteral("/-heart"));
        QVERIFY(!catalog.items().isEmpty());
        QCOMPARE(catalog.items().first().toMap().value(QStringLiteral("glyph")).toString(), QStringLiteral("❤️"));

        catalog.search(QStringLiteral("cà phê"));
        QVERIFY(!catalog.items().isEmpty());

        catalog.search(QStringLiteral("mèo"), QStringLiteral("vi"));
        QVERIFY(!catalog.items().isEmpty());
        catalog.search(QStringLiteral("mèo"), QStringLiteral("en"));
        QVERIFY(catalog.items().isEmpty());
        catalog.search(QStringLiteral("smiley"), QStringLiteral("en"));
        QVERIFY(!catalog.items().isEmpty());
        catalog.search(QStringLiteral("smiley"), QStringLiteral("vi"));
        QVERIFY(catalog.items().isEmpty());

        catalog.search(QString());
        catalog.recordRecent(QStringLiteral("🚀"));
        catalog.recordRecent(QStringLiteral("🎉"));
        catalog.recordRecent(QStringLiteral("🚀"));
        catalog.selectCategory(QStringLiteral("recent"));
        const QVariantList rec = catalog.items();
        QVERIFY(rec.size() >= 2);
        QCOMPARE(rec.at(0).toMap().value(QStringLiteral("glyph")).toString(), QStringLiteral("🚀"));
        QCOMPARE(rec.at(1).toMap().value(QStringLiteral("glyph")).toString(), QStringLiteral("🎉"));

        const QVariantList allSections = catalog.sections();
        QCOMPARE(allSections.size(), 11);
        QCOMPARE(allSections.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("recent"));
        QCOMPARE(allSections.at(1).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("zalo"));

        catalog.search(QStringLiteral("cà phê"));
        const QVariantList searchSections = catalog.sections();
        QCOMPARE(searchSections.size(), 1);
        QCOMPARE(searchSections.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("search"));

        EmojiCatalog reloaded;
        const QVariantList reloadedSections = reloaded.sections();
        QCOMPARE(reloadedSections.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("recent"));
        const QVariantList reloadedRecent = reloadedSections.first().toMap().value(QStringLiteral("items")).toList();
        QCOMPARE(reloadedRecent.at(0).toMap().value(QStringLiteral("glyph")).toString(), QStringLiteral("🚀"));

        const QVariantList rows = reloaded.flatRows(8);
        QVERIFY(rows.size() > reloadedSections.size());
        QVERIFY(rows.first().toMap().value(QStringLiteral("isHeader")).toBool());
        QVERIFY(!rows.at(1).toMap().value(QStringLiteral("isHeader")).toBool());
        QVERIFY(rows.at(1).toMap().value(QStringLiteral("items")).toList().size() <= 8);
        for (const QVariant& row : rows) {
            const QVariantMap map = row.toMap();
            QVERIFY2(map.contains(QStringLiteral("isHeader")), "header flag missing");
            QVERIFY2(map.contains(QStringLiteral("nameVi")), "Vietnamese header missing");
            QVERIFY2(map.contains(QStringLiteral("nameEn")), "English header missing");
            QVERIFY2(map.contains(QStringLiteral("items")), "emoji items missing");
        }

        catalog.recordRecent(QStringLiteral(":v"));
        catalog.recordRecent(QStringLiteral(":v"));
        catalog.selectCategory(QStringLiteral("recent"));
        const QVariantList recentWithCode = catalog.items();
        QCOMPARE(recentWithCode.first().toMap().value(QStringLiteral("code")).toString(), QStringLiteral(":v"));
        QCOMPARE(recentWithCode.first().toMap().value(QStringLiteral("icon")).toString(), QStringLiteral("pacman"));
        QCOMPARE(recentWithCode.first().toMap().value(QStringLiteral("insert")).toString(), QStringLiteral(":v"));
        int zaloRecentCount = 0;
        for (const QVariant& v : recentWithCode) {
            if (v.toMap().value(QStringLiteral("code")).toString() == QLatin1String(":v")) ++zaloRecentCount;
        }
        QCOMPARE(zaloRecentCount, 1);

        catalog.search(QStringLiteral(":v"));
        QSet<QString> searchKeys;
        const QVariantList searchItems = catalog.items();
        QVERIFY(!searchItems.isEmpty());
        for (const QVariant& v : searchItems) {
            const QVariantMap map = v.toMap();
            const QString icon = map.value(QStringLiteral("icon")).toString();
            const QString key = icon.isEmpty() ? map.value(QStringLiteral("glyph")).toString()
                                               : QStringLiteral("icon:") + icon;
            QVERIFY2(!searchKeys.contains(key), "duplicate emoji in search results");
            searchKeys.insert(key);
        }
    }

    void testConversationTypeFilter() {
        ConversationModel model;
        ConversationItem direct;
        direct.id = QStringLiteral("u-1");
        direct.name = QStringLiteral("Fixture Direct");
        direct.isGroup = false;
        ConversationItem stranger;
        stranger.id = QStringLiteral("u-2");
        stranger.name = QStringLiteral("Fixture Stranger");
        stranger.isGroup = false;
        ConversationItem myDocs;
        myDocs.id = QStringLiteral("u-docs");
        myDocs.name = QStringLiteral("My Documents");
        myDocs.isGroup = false;
        ConversationItem group;
        group.id = QStringLiteral("g-1");
        group.name = QStringLiteral("Fixture Group");
        group.isGroup = true;
        model.setFriendContext({QStringLiteral("u-1")}, {}, QStringLiteral("u-me"), true);
        model.setConversations({direct, stranger, myDocs, group});

        QCOMPARE(model.typeFilter(), QStringLiteral("all"));
        QCOMPARE(model.rowCount(), 4);

        model.setTypeFilter(QStringLiteral("group"));
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0, 0), ConversationModel::IdRole).toString(), QStringLiteral("g-1"));

        model.setTypeFilter(QStringLiteral("direct"));
        QCOMPARE(model.rowCount(), 3);

        model.setTypeFilter(QStringLiteral("friend"));
        QCOMPARE(model.typeFilter(), QStringLiteral("friend"));
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0, 0), ConversationModel::IdRole).toString(), QStringLiteral("u-1"));

        model.setTypeFilter(QStringLiteral("stranger"));
        QCOMPARE(model.typeFilter(), QStringLiteral("stranger"));
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0, 0), ConversationModel::IdRole).toString(), QStringLiteral("u-2"));

        model.setTypeFilter(QStringLiteral("all"));
        QCOMPARE(model.rowCount(), 4);
    }

    void testShowStatusAndEmoticonsAndStyledHtml() {
        MessageModel model;
        model.loadConversation("c1");
        MessageItem m1; m1.id = "m1"; m1.ts = 1; m1.isMine = true; m1.text = "first";
        MessageItem m2; m2.id = "m2"; m2.ts = 2; m2.isMine = false; m2.text = "peer";
        MessageItem m3; m3.id = "m3"; m3.ts = 3; m3.isMine = true; m3.text = "second";
        model.mergeMessages("c1", {m1, m2, m3});
        QVERIFY(!model.data(model.index(0), MessageModel::ShowStatusRole).toBool());
        QVERIFY(!model.data(model.index(1), MessageModel::ShowStatusRole).toBool());
        QVERIFY(model.data(model.index(2), MessageModel::ShowStatusRole).toBool());
        model.removeMessage("c1", "m3");
        QVERIFY(model.data(model.index(0), MessageModel::ShowStatusRole).toBool());
        model.clearAll();
        QCOMPARE(model.rowCount(), 0);

        QCOMPARE(MessageModel::linkify(QStringLiteral("plain text")), QStringLiteral("plain text"));
        QVERIFY(MessageModel::linkify(QStringLiteral("hi :-) :v")).contains(QStringLiteral("🙂")));
        QVERIFY(MessageModel::linkify(QStringLiteral("hi :v")).contains(QStringLiteral("image://icon/pacman/17")));
        QCOMPARE(MessageModel::linkify(QStringLiteral("https://example.com/path?q=:)&x=1")),
                 QStringLiteral("<a href=\"https://example.com/path?q=:)&amp;x=1\">https://example.com/path?q=:)&amp;x=1</a>"));

        const QString xss = MessageModel::styledHtml(
            QStringLiteral("<script>alert(1)</script>"), {},
            QVariantList{QVariantMap{{"start", 0}, {"len", 5}, {"st", "c_ff\"'><"}}});
        QVERIFY(!xss.contains(QStringLiteral("<script>")));
        QVERIFY(!xss.contains(QStringLiteral("\"'><")));
    }

    void testConversationModelMultiRowMoveNoResetAndOfficialCache() {
        ConversationModel model;
        ConversationItem c1; c1.id = "c1"; c1.name = QStringLiteral("Nguyễn Văn A"); c1.lastTs = 100;
        ConversationItem c2; c2.id = "c2"; c2.name = QStringLiteral("Trần B"); c2.lastTs = 90;
        ConversationItem c3; c3.id = "c3"; c3.name = QStringLiteral("ZaloPay"); c3.lastTs = 80;
        ConversationItem c4; c4.id = "c4"; c4.name = QStringLiteral("Cửa hàng"); c4.lastTs = 70;
        model.setConversations({c1, c2, c3, c4});

        QCOMPARE(model.data(model.index(2), ConversationModel::IsOfficialRole).toBool(), true);
        QCOMPARE(model.data(model.index(3), ConversationModel::IsOfficialRole).toBool(), false);

        QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);
        QSignalSpy moveSpy(&model, &QAbstractItemModel::rowsMoved);
        QSignalSpy dataSpy(&model, &QAbstractItemModel::dataChanged);

        model.beginBatch();
        model.recordMessage("c4", "hi", "", 200, true);
        model.recordMessage("c3", "yo", "", 150, false);
        model.endBatch();

        QCOMPARE(resetSpy.count(), 0);
        QVERIFY(moveSpy.count() >= 1);
        QCOMPARE(dataSpy.isEmpty(), false);
        QCOMPARE(model.data(model.index(0), ConversationModel::IdRole).toString(), QStringLiteral("c4"));
        QCOMPARE(model.data(model.index(1), ConversationModel::IdRole).toString(), QStringLiteral("c3"));
        QCOMPARE(model.data(model.index(2), ConversationModel::IdRole).toString(), QStringLiteral("c1"));
        QCOMPARE(model.data(model.index(3), ConversationModel::IdRole).toString(), QStringLiteral("c2"));

        model.updateProfile("c4", QStringLiteral("ZBusiness"), QString());
        QCOMPARE(model.data(model.index(0), ConversationModel::IsOfficialRole).toBool(), true);
    }

    void testMessageModelActiveIndexAndTargetedPollData() {
        MessageModel model;
        MessageItem p1; p1.id = "10"; p1.cliMsgId = "c10"; p1.messageType = "poll"; p1.text = QStringLiteral("Ăn gì?"); p1.ts = 100;
        p1.pollData = {{"poll_id", 77LL}, {"question", QStringLiteral("Ăn gì?")}};
        MessageItem m1; m1.id = "20"; m1.cliMsgId = "c20"; m1.text = "unread1"; m1.ts = 200;
        MessageItem m2; m2.id = "30"; m2.cliMsgId = "c30"; m2.text = "unread2"; m2.ts = 300;
        model.mergeMessages("g1", {p1, m1, m2});

        MessageItem p2; p2.id = "99"; p2.messageType = "poll"; p2.text = QStringLiteral("Uống gì?"); p2.ts = 100;
        p2.pollData = {{"poll_id", 77LL}, {"question", QStringLiteral("Uống gì?")}};
        model.mergeMessages("g2", {p2});

        model.loadConversation("g1");
        model.setPollData(77LL, {{"poll_id", 77LL}, {"question", QStringLiteral("Trưa nay ăn gì?")}, {"loaded", true}},
                          QStringLiteral("g1"));
        QCOMPARE(model.message("g1", "10").text, QStringLiteral("Trưa nay ăn gì?"));
        QCOMPARE(model.message("g2", "99").text, QStringLiteral("Uống gì?"));

        QCOMPARE(model.rowOfMessage("10"), 0);
        QCOMPARE(model.rowOfMessage("c20"), 1);
        QCOMPARE(model.getMessageById("30").value("text").toString(), QStringLiteral("unread2"));
        QVERIFY(model.contains("g1", "20"));

        model.setUnreadMarker("g1", 2);
        QCOMPARE(model.unreadMarkerRow(), 1);
        model.clearUnreadMarker();
        QCOMPARE(model.unreadMarkerRow(), -1);

        model.addMessage("temp", true);
        const QString localId = model.data(model.index(3), MessageModel::IdRole).toString();
        QCOMPARE(model.rowOfMessage(localId), 3);
        model.confirmMessage("g1", localId, "40");
        QCOMPARE(model.rowOfMessage(localId), -1);
        QCOMPARE(model.rowOfMessage("40"), 3);

        model.removeMessage("g1", "20");
        QCOMPARE(model.rowOfMessage("20"), -1);
        QCOMPARE(model.rowOfMessage("30"), 1);
        QCOMPARE(model.rowOfMessage("40"), 2);

        model.removeMessagesUpTo("g1", "10");
        QCOMPARE(model.rowOfMessage("10"), -1);
        QCOMPARE(model.rowOfMessage("30"), 0);

        model.loadConversation("g2");
        QCOMPARE(model.rowOfMessage("99"), 0);
        QCOMPARE(model.rowOfMessage("30"), -1);
        model.loadConversation("g1");
        QCOMPARE(model.rowOfMessage("30"), 0);
    }

    void testRemoveMessagesUpToKeepsNewerSyntheticIds() {
        MessageModel model;
        model.loadConversation("t");
        MessageItem anchor; anchor.id = "10"; anchor.ts = 100;
        MessageItem oldSynthetic; oldSynthetic.id = "7_old"; oldSynthetic.ts = 90;
        MessageItem newSynthetic; newSynthetic.id = "8_new"; newSynthetic.ts = 200;
        MessageItem later; later.id = "20"; later.ts = 300;
        model.mergeMessages("t", {anchor, oldSynthetic, newSynthetic, later});
        model.removeMessagesUpTo("t", "10");
        QVERIFY(!model.contains("t", "10"));
        QVERIFY(!model.contains("t", "7_old"));
        QVERIFY(model.contains("t", "8_new"));
        QVERIFY(model.contains("t", "20"));

        MessageItem storedAnchor; storedAnchor.id = "10"; storedAnchor.ts = 100;
        MessageItem storedOld; storedOld.id = "7_old"; storedOld.ts = 90;
        MessageItem storedNew; storedNew.id = "8_new"; storedNew.ts = 200;
        model.mergeMessages("u", {storedAnchor, storedOld, storedNew});
        model.removeMessagesUpTo("u", "10");
        QVERIFY(!model.contains("u", "10"));
        QVERIFY(!model.contains("u", "7_old"));
        QVERIFY(model.contains("u", "8_new"));
        model.loadConversation("u");
        QVERIFY(!model.contains("u", "10"));
        QVERIFY(!model.contains("u", "7_old"));
        QVERIFY(model.contains("u", "8_new"));
    }

    void testMessageItemPackingAndStringInterning() {
        const size_t expectedSize = 15 * sizeof(QString) + 5 * sizeof(qint64) + 2 * sizeof(QVariantMap)
                                  + sizeof(QVector<MessageMention>) + sizeof(QStringList) + 16;
        QCOMPARE(sizeof(MessageItem), expectedSize);
        const QString t1 = MessageModel::internMessageType(QStringLiteral("image"));
        const QString t2 = MessageModel::internMessageType(QStringLiteral("image"));
        QCOMPARE(t1.constData(), t2.constData());
        QCOMPARE(MessageModel::internMessageType(QString()), QStringLiteral("text"));
        QCOMPARE(MessageModel::internMessageType(QStringLiteral("custom.x")), QStringLiteral("custom.x"));

        const QString s1 = MessageModel::internStatus(QStringLiteral("seen"));
        const QString s2 = MessageModel::internStatus(QStringLiteral("seen"));
        QCOMPARE(s1.constData(), s2.constData());
        QVERIFY(MessageModel::internStatus(QString()).isEmpty());
        QCOMPARE(MessageModel::internStatus(QStringLiteral("queued")), QStringLiteral("queued"));
    }

    void testMessageModelMediaRunCap16() {
        MessageModel model;
        QVector<MessageItem> batch;
        batch.reserve(20);
        for (int i = 0; i < 20; ++i) {
            MessageItem m;
            m.id = QStringLiteral("img-%1").arg(i);
            m.senderId = QStringLiteral("u-1");
            m.messageType = QStringLiteral("image");
            m.mediaUrl = QStringLiteral("https://cdn.example/%1.jpg").arg(i);
            m.ts = 1700000000000LL + i * 1000LL;
            batch.append(m);
        }
        model.mergeMessages(QStringLiteral("c-run"), batch);
        model.loadConversation(QStringLiteral("c-run"));
        QCOMPARE(model.rowCount(), 20);
        QCOMPARE(model.data(model.index(0), MessageModel::InMediaRunRole).toBool(), false);
        QCOMPARE(model.data(model.index(0), MessageModel::MediaRunRole).toList().size(), 16);
        QCOMPARE(model.data(model.index(15), MessageModel::InMediaRunRole).toBool(), true);
        QCOMPARE(model.data(model.index(16), MessageModel::InMediaRunRole).toBool(), false);
        QCOMPARE(model.data(model.index(16), MessageModel::MediaRunRole).toList().size(), 4);
    }

    void testMediaRunPrependRefreshesWholeRun() {
        MessageModel model;
        auto image = [](int i) {
            MessageItem m;
            m.id = QStringLiteral("run-%1").arg(i);
            m.senderId = QStringLiteral("u-1");
            m.messageType = QStringLiteral("image");
            m.mediaUrl = QStringLiteral("https://cdn.example/run-%1.jpg").arg(i);
            m.ts = 1700000000000LL + i * 1000LL;
            return m;
        };
        QVector<MessageItem> newer;
        for (int i = 10; i < 40; ++i) newer.append(image(i));
        model.mergeMessages(QStringLiteral("c-run2"), newer);
        model.loadConversation(QStringLiteral("c-run2"));
        QCOMPARE(model.rowCount(), 30);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        QVector<MessageItem> older;
        for (int i = 0; i < 10; ++i) older.append(image(i));
        model.mergeMessages(QStringLiteral("c-run2"), older);
        QCOMPARE(model.rowCount(), 40);
        int maxRow = -1;
        for (const QList<QVariant>& args : std::as_const(changed)) {
            const QVector<int> roles = args.at(2).value<QVector<int>>();
            if (roles.contains(MessageModel::InMediaRunRole)) maxRow = qMax(maxRow, args.at(1).toModelIndex().row());
        }
        QCOMPARE(maxRow, 39);
        QCOMPARE(model.data(model.index(32), MessageModel::InMediaRunRole).toBool(), false);
        QCOMPARE(model.data(model.index(32), MessageModel::MediaRunRole).toList().size(), 8);
    }

    void testMediaItemsIncludesPlayableVideoFiles() {
        MessageModel model;
        MessageItem vidFile;
        vidFile.id = QStringLiteral("f-mp4");
        vidFile.senderId = QStringLiteral("u-1");
        vidFile.messageType = QStringLiteral("file");
        vidFile.text = QStringLiteral("clip.mp4");
        vidFile.href = QStringLiteral("https://cdn.example/clip.mp4");
        vidFile.ts = 1700000001000LL;

        MessageItem movFile;
        movFile.id = QStringLiteral("f-mov");
        movFile.senderId = QStringLiteral("u-1");
        movFile.messageType = QStringLiteral("file");
        movFile.text = QStringLiteral("attachment-1");
        movFile.href = QStringLiteral("https://cdn.example/video/sample.MOV?token=123");
        movFile.ts = 1700000002000LL;

        MessageItem docFile;
        docFile.id = QStringLiteral("f-pdf");
        docFile.senderId = QStringLiteral("u-1");
        docFile.messageType = QStringLiteral("file");
        docFile.text = QStringLiteral("notes.pdf");
        docFile.href = QStringLiteral("https://cdn.example/notes.pdf");
        docFile.ts = 1700000003000LL;

        model.mergeMessages(QStringLiteral("c-vid"), {vidFile, movFile, docFile});
        model.loadConversation(QStringLiteral("c-vid"));
        const QVariantList items = model.mediaItems();
        QCOMPARE(items.size(), 2);
        QCOMPARE(items.at(0).toMap().value(QStringLiteral("msgId")).toString(), QStringLiteral("f-mp4"));
        QCOMPARE(items.at(0).toMap().value(QStringLiteral("isVideo")).toBool(), true);
        QCOMPARE(items.at(1).toMap().value(QStringLiteral("msgId")).toString(), QStringLiteral("f-mov"));
        QCOMPARE(items.at(1).toMap().value(QStringLiteral("isVideo")).toBool(), true);
    }

    void serverCallLogReplacesNearbyLocalPlaceholder() {
        MessageModel model;
        const qint64 t0 = 1795515000000LL;
        MessageItem oldLocal;
        oldLocal.id = QStringLiteral("local-call-%1").arg(t0 - 300000);
        oldLocal.senderId = QStringLiteral("me");
        oldLocal.isMine = true;
        oldLocal.messageType = QStringLiteral("call");
        oldLocal.text = QStringLiteral("Cuộc gọi thoại đi");
        oldLocal.ts = t0 - 300000;

        MessageItem recentLocal;
        recentLocal.id = QStringLiteral("local-call-%1").arg(t0);
        recentLocal.senderId = QStringLiteral("me");
        recentLocal.isMine = true;
        recentLocal.messageType = QStringLiteral("call");
        recentLocal.text = QStringLiteral("Cuộc gọi video đi đã hủy");
        recentLocal.ts = t0;

        model.mergeMessages(QStringLiteral("c-call"), {oldLocal, recentLocal});
        model.loadConversation(QStringLiteral("c-call"));
        QCOMPARE(model.rowCount(), 2);

        MessageItem serverCall;
        serverCall.id = QStringLiteral("8524449999001");
        serverCall.cliMsgId = QStringLiteral("1795515002000");
        serverCall.senderId = QStringLiteral("me");
        serverCall.isMine = true;
        serverCall.messageType = QStringLiteral("call");
        serverCall.text = QStringLiteral("Cuộc gọi video đi");
        serverCall.ts = t0 + 2000;
        serverCall.extra = {{QStringLiteral("video"), true}, {QStringLiteral("outgoing"), true}, {QStringLiteral("seconds"), 5}};

        model.mergeMessages(QStringLiteral("c-call"), {serverCall});
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(0), MessageModel::IdRole).toString(), oldLocal.id);
        QCOMPARE(model.data(model.index(1), MessageModel::IdRole).toString(), serverCall.id);
        QCOMPARE(model.data(model.index(1), MessageModel::TextRole).toString(), serverCall.text);
        QVERIFY(model.contains(QStringLiteral("c-call"), serverCall.id));
        QVERIFY(!model.contains(QStringLiteral("c-call"), recentLocal.id));
    }

    void testLatestOwnMessageIdAtOrBeforeInMessageModel() {
        MessageModel model;
        const QString convId = QStringLiteral("conv-1");
        auto makeMsg = [](const QString& id, qint64 ts, bool isMine) {
            MessageItem m;
            m.id = id;
            m.cliMsgId = QStringLiteral("cli-") + id;
            m.senderId = isMine ? QStringLiteral("u-me") : QStringLiteral("u-peer");
            m.isMine = isMine;
            m.messageType = QStringLiteral("text");
            m.text = QStringLiteral("msg ") + id;
            m.ts = ts;
            return m;
        };
        model.mergeMessages(convId, {
            makeMsg(QStringLiteral("100"), 1000, true),
            makeMsg(QStringLiteral("101"), 1500, false),
            makeMsg(QStringLiteral("102"), 2000, true),
            makeMsg(QStringLiteral("103"), 2500, false),
            makeMsg(QStringLiteral("local-1"), 3000, true),
            makeMsg(QStringLiteral("nonnum-1"), 3500, true),
        });
        QCOMPARE(model.latestOwnMessageIdAtOrBefore(convId, 0), QString());
        QCOMPARE(model.latestOwnMessageIdAtOrBefore(convId, 999), QString());
        QCOMPARE(model.latestOwnMessageIdAtOrBefore(convId, 1000), QStringLiteral("100"));
        QCOMPARE(model.latestOwnMessageIdAtOrBefore(convId, 1500), QStringLiteral("100"));
        QCOMPARE(model.latestOwnMessageIdAtOrBefore(convId, 2000), QStringLiteral("102"));
        QCOMPARE(model.latestOwnMessageIdAtOrBefore(convId, 4000), QStringLiteral("102"));
        QCOMPARE(model.latestOwnMessageIdAtOrBefore(QStringLiteral("missing"), 4000), QString());
    }

    void testServerCopyAfterConfirmMovesOwnMessageDown() {
        MessageModel model;
        const QString conv = QStringLiteral("t");
        const qint64 base = runBaseMs();
        model.loadConversation(conv);
        MessageItem local = ownLocal(QStringLiteral("701"), base);
        local.mentions.append({QStringLiteral("u-peer"), 0, 3});
        local.extra.insert(QStringLiteral("styles"), QVariantList{QVariantMap{{"start", 0}, {"len", 3}, {"st", "b"}}});
        model.mergeMessages(conv, {peerMessage(QStringLiteral("101"), base)});
        model.mergeMessages(conv, {local});
        model.mergeMessages(conv, {peerMessage(QStringLiteral("102"), base + 2000)});
        QCOMPARE(threadIds(model, conv), QStringLiteral("101,local-701,102"));
        model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));
        model.setStatus(conv, QStringLiteral("201"), QStringLiteral("seen"));
        model.setReaction(conv, QStringLiteral("201"), QStringLiteral("fixture-reaction"));

        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy moves(&model, &QAbstractItemModel::rowsMoved);
        model.mergeMessages(conv, {ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + 5000)});
        QCOMPARE(threadIds(model, conv), QStringLiteral("101,102,201"));
        QCOMPARE(resets.count(), 0);
        QCOMPARE(moves.count(), 1);
        QCOMPARE(model.rowOfMessage(QStringLiteral("201")), 2);
        const MessageItem settled = model.message(conv, QStringLiteral("201"));
        QCOMPARE(settled.ts, base + 5000);
        QCOMPARE(settled.timeStr, QStringLiteral("srv-201"));
        QCOMPARE(settled.status, QStringLiteral("seen"));
        QCOMPARE(settled.reaction, QStringLiteral("fixture-reaction"));
        QCOMPARE(settled.mentions.size(), 1);
        QCOMPARE(settled.extra.value(QStringLiteral("styles")).toList().size(), 1);
        QVERIFY(model.data(model.index(2), MessageModel::ShowStatusRole).toBool());
        QVERIFY(!model.data(model.index(1), MessageModel::ShowStatusRole).toBool());
    }

    void testServerCopyAfterConfirmMovesOwnMessageUp() {
        MessageModel model;
        const QString conv = QStringLiteral("t");
        const qint64 base = runBaseMs();
        const qint64 day = 86400000;
        model.loadConversation(conv);
        model.mergeMessages(conv, {peerMessage(QStringLiteral("101"), base), peerMessage(QStringLiteral("102"), base + 10000)});
        model.setUnreadMarker(conv, 1);
        QCOMPARE(model.unreadMarkerRow(), 1);
        model.mergeMessages(conv, {ownLocal(QStringLiteral("701"), base + day)});
        model.mergeMessages(conv, {ownLocal(QStringLiteral("702"), base + day + 1)});
        QVERIFY(model.data(model.index(2), MessageModel::DateSeparatorRole).toBool());
        model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));
        model.confirmMessage(conv, QStringLiteral("local-702"), QStringLiteral("202"));

        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy moves(&model, &QAbstractItemModel::rowsMoved);
        model.mergeMessages(conv, {ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + 5000)});
        QCOMPARE(threadIds(model, conv), QStringLiteral("101,201,102,202"));
        QCOMPARE(moves.count(), 1);
        QCOMPARE(model.unreadMarkerRow(), 2);
        QVERIFY(!model.data(model.index(1), MessageModel::DateSeparatorRole).toBool());
        QVERIFY(model.data(model.index(3), MessageModel::DateSeparatorRole).toBool());

        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.mergeMessages(conv, {ownServerCopy(QStringLiteral("202"), QStringLiteral("702"), base + 12000)});
        QCOMPARE(threadIds(model, conv), QStringLiteral("101,201,102,202"));
        QCOMPARE(moves.count(), 1);
        QCOMPARE(resets.count(), 0);
        QVERIFY(!model.data(model.index(3), MessageModel::DateSeparatorRole).toBool());
        QVERIFY(model.data(model.index(3), MessageModel::ShowStatusRole).toBool());
        bool separatorNotified = false;
        for (const QList<QVariant>& args : std::as_const(changed)) {
            if (args.at(1).toModelIndex().row() >= 3
                && args.at(2).value<QList<int>>().contains(int(MessageModel::DateSeparatorRole))) separatorNotified = true;
        }
        QVERIFY(separatorNotified);
    }

    void testServerCopyBeforeConfirmReordersOnce() {
        for (const qint64 offset : {qint64(-3000), qint64(5000)}) {
            MessageModel model;
            const QString conv = QStringLiteral("t");
            const qint64 base = runBaseMs();
            model.loadConversation(conv);
            model.mergeMessages(conv, {peerMessage(QStringLiteral("101"), base - 10000)});
            model.mergeMessages(conv, {peerMessage(QStringLiteral("102"), base)});
            model.mergeMessages(conv, {ownLocal(QStringLiteral("701"), base)});
            model.mergeMessages(conv, {peerMessage(QStringLiteral("103"), base + 2000)});
            model.mergeMessages(conv, {ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + offset)});
            const QString expected = offset < 0 ? QStringLiteral("101,201,102,103") : QStringLiteral("101,102,103,201");
            QCOMPARE(threadIds(model, conv), expected);
            model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));
            QCOMPARE(threadIds(model, conv), expected);
            QCOMPARE(model.message(conv, QStringLiteral("201")).ts, base + offset);
        }
    }

    void testServerCopyReordersInactiveThread() {
        const QString conv = QStringLiteral("c-idle");
        const qint64 base = runBaseMs();
        for (const bool confirmFirst : {true, false}) {
            MessageModel model;
            model.loadConversation(QStringLiteral("c-open"));
            model.mergeMessages(conv, {peerMessage(QStringLiteral("101"), base), ownLocal(QStringLiteral("701"), base),
                                       peerMessage(QStringLiteral("102"), base + 2000)});
            if (confirmFirst) model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));
            model.mergeMessages(conv, {ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + 5000)});
            if (!confirmFirst) model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));
            QCOMPARE(threadIds(model, conv), QStringLiteral("101,102,201"));
            QCOMPARE(model.message(conv, QStringLiteral("201")).ts, base + 5000);
            model.loadConversation(conv);
            QCOMPARE(model.rowOfMessage(QStringLiteral("201")), 2);
        }
    }

    void testStoredCopyNeverOverridesServerTime() {
        const QString conv = QStringLiteral("t");
        const qint64 base = runBaseMs();
        MessageModel model;
        model.loadConversation(conv);
        model.mergeMessages(conv, {peerMessage(QStringLiteral("101"), base)});
        model.mergeMessages(conv, {ownLocal(QStringLiteral("701"), base)});
        model.mergeMessages(conv, {peerMessage(QStringLiteral("102"), base + 2000)});
        model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));

        MessageItem stored = ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base);
        stored.tsOrigin = TsOrigin::Stored;
        model.mergeMessages(conv, {stored});
        QCOMPARE(threadIds(model, conv), QStringLiteral("101,201,102"));
        QCOMPARE(model.message(conv, QStringLiteral("201")).tsOrigin, TsOrigin::Provisional);

        model.mergeMessages(conv, {ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + 5000)});
        QCOMPARE(threadIds(model, conv), QStringLiteral("101,102,201"));
        model.mergeMessages(conv, {stored});
        QCOMPARE(threadIds(model, conv), QStringLiteral("101,102,201"));
        QCOMPARE(model.message(conv, QStringLiteral("201")).ts, base + 5000);

        MessageItem renamed = stored;
        renamed.id = QStringLiteral("701");
        model.mergeMessages(conv, {renamed});
        QCOMPARE(model.rowCount(), 3);
        QCOMPARE(model.threadOf(conv).constLast().cliMsgId, QStringLiteral("701"));
        QCOMPARE(model.threadOf(conv).constLast().ts, base + 5000);

        model.mergeMessages(conv, {ownLocal(QStringLiteral("702"), base + 5000)});
        model.confirmMessage(conv, QStringLiteral("local-702"), QStringLiteral("202"));
        MessageItem saved = ownServerCopy(QStringLiteral("202"), QStringLiteral("702"), base + 1000);
        saved.tsOrigin = TsOrigin::Stored;
        model.mergeMessages(conv, {saved});
        QCOMPARE(model.rowOfMessage(QStringLiteral("202")), 1);
        model.mergeMessages(conv, {ownServerCopy(QStringLiteral("202"), QStringLiteral("702"), base + 6000)});
        QCOMPARE(model.rowOfMessage(QStringLiteral("202")), 3);
    }

    void testQuickSendsKeepOrderWhileServerCopiesArrive() {
        const QString conv = QStringLiteral("t");
        const qint64 base = runBaseMs();
        for (const bool active : {true, false}) {
            MessageModel model;
            if (active) model.loadConversation(conv);
            model.mergeMessages(conv, {peerMessage(QStringLiteral("101"), base)});
            for (const QString& cli : {QStringLiteral("701"), QStringLiteral("702"), QStringLiteral("703")}) {
                model.mergeMessages(conv, {ownLocal(cli, base)});
            }
            QCOMPARE(threadIds(model, conv), QStringLiteral("101,local-701,local-702,local-703"));
            QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
            model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));
            model.mergeMessages(conv, {ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + 3000)});
            QCOMPARE(threadIds(model, conv), QStringLiteral("101,201,local-702,local-703"));
            model.mergeMessages(conv, {ownServerCopy(QStringLiteral("202"), QStringLiteral("702"), base + 3500)});
            QCOMPARE(threadIds(model, conv), QStringLiteral("101,201,202,local-703"));
            model.mergeMessages(conv, {ownServerCopy(QStringLiteral("203"), QStringLiteral("703"), base + 4000)});
            QCOMPARE(threadIds(model, conv), QStringLiteral("101,201,202,203"));
            QCOMPARE(resets.count(), 0);
        }
    }

    void testLateServerCopyLeavesOlderFailedMessageInPlace() {
        const QString conv = QStringLiteral("t");
        const qint64 base = runBaseMs();
        MessageModel model;
        model.loadConversation(conv);
        model.mergeMessages(conv, {ownLocal(QStringLiteral("701"), base)});
        model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));
        model.mergeMessages(conv, {peerMessage(QStringLiteral("101"), base + 1000)});
        model.mergeMessages(conv, {ownLocal(QStringLiteral("702"), base + 2000)});
        model.setStatus(conv, QStringLiteral("local-702"), QStringLiteral("failed"));
        model.mergeMessages(conv, {peerMessage(QStringLiteral("102"), base + 3000)});
        model.mergeMessages(conv, {ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + 9000)});
        QCOMPARE(threadIds(model, conv), QStringLiteral("101,local-702,102,201"));
        QCOMPARE(model.message(conv, QStringLiteral("local-702")).ts, base + 2000);
    }

    void testReceiptStopsAtItsMessageWhenTimesTie() {
        const QString conv = QStringLiteral("t");
        const qint64 base = runBaseMs();
        MessageModel model;
        model.loadConversation(conv);
        model.mergeMessages(conv, {ownLocal(QStringLiteral("701"), base)});
        model.mergeMessages(conv, {ownLocal(QStringLiteral("702"), base)});
        for (const QString& n : {QStringLiteral("1"), QStringLiteral("2")}) {
            model.confirmMessage(conv, QStringLiteral("local-70") + n, QStringLiteral("20") + n);
            model.setStatus(conv, QStringLiteral("20") + n, QStringLiteral("sent"));
        }
        model.mergeMessages(conv, {ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + 3000)});
        QCOMPARE(model.message(conv, QStringLiteral("202")).ts, base + 3000);
        QCOMPARE(model.latestOwnMessageIdAtOrBefore(conv, base + 3000), QStringLiteral("201"));
        model.markDeliveredUpTo(conv, QStringLiteral("201"));
        QCOMPARE(model.message(conv, QStringLiteral("201")).status, QStringLiteral("delivered"));
        QCOMPARE(model.message(conv, QStringLiteral("202")).status, QStringLiteral("sent"));
    }

    void testServerCopyAndNewMessageInOneBatchStaySorted() {
        const QString conv = QStringLiteral("t");
        const qint64 base = runBaseMs();
        for (const bool confirmFirst : {true, false}) {
            MessageModel model;
            model.loadConversation(conv);
            model.mergeMessages(conv, {peerMessage(QStringLiteral("101"), base)});
            model.mergeMessages(conv, {ownLocal(QStringLiteral("701"), base)});
            if (confirmFirst) model.confirmMessage(conv, QStringLiteral("local-701"), QStringLiteral("201"));
            model.mergeMessages(conv, {peerMessage(QStringLiteral("102"), base + 2000),
                                       ownServerCopy(QStringLiteral("201"), QStringLiteral("701"), base + 3000)});
            QCOMPARE(threadIds(model, conv), QStringLiteral("101,102,201"));
            QCOMPARE(model.rowOfMessage(QStringLiteral("201")), 2);
        }
    }

    void testReplaceLastTsOnlyTouchesMatchingTime() {
        ConversationModel model;
        ConversationItem a; a.id = "c-a"; a.name = QStringLiteral("Fixture A"); a.lastTs = 900;
        ConversationItem b; b.id = "c-b"; b.name = QStringLiteral("Fixture B"); b.lastTs = 500;
        model.setConversations({a, b});
        model.replaceLastTs("c-a", 0, 100);
        model.replaceLastTs("c-a", 800, 100);
        QCOMPARE(model.lastTsOf("c-a"), qint64(900));
        model.replaceLastTs("c-a", 900, 400);
        QCOMPARE(model.lastTsOf("c-a"), qint64(400));
        auto convIdAt = [&](int row) {
            return model.data(model.index(row), ConversationModel::IdRole).toString();
        };
        QCOMPARE(convIdAt(0), QStringLiteral("c-b"));
        QCOMPARE(convIdAt(1), QStringLiteral("c-a"));
    }

    void testSharedLinksSkipPlainTextBeforeResolvingSender() {
        MessageModel model;
        model.loadConversation("t");
        int resolved = 0;
        model.setSenderResolver([&resolved](const QString& id) {
            ++resolved;
            return qMakePair(QStringLiteral("Name ") + id, QString());
        });
        MessageItem plain; plain.id = "1"; plain.senderId = "u-peer"; plain.text = "plain words"; plain.ts = 10;
        MessageItem link; link.id = "2"; link.senderId = "u-peer"; link.text = "see https://example.com/a."; link.ts = 20;
        MessageItem card; card.id = "3"; card.senderId = "u-peer"; card.messageType = "link";
        card.text = "Example"; card.href = "https://example.com/b"; card.ts = 30;
        MessageItem recalled = link; recalled.id = "4"; recalled.isRecalled = true; recalled.ts = 40;
        model.mergeMessages("t", {plain, link, card, recalled});
        const QVariantList links = model.sharedItems("link", 10);
        QCOMPARE(links.size(), 2);
        QCOMPARE(links.at(0).toMap().value("url").toString(), QStringLiteral("https://example.com/b"));
        QCOMPARE(links.at(0).toMap().value("senderName").toString(), QStringLiteral("Name u-peer"));
        QCOMPARE(links.at(1).toMap().value("url").toString(), QStringLiteral("https://example.com/a"));
        QCOMPARE(resolved, 2);
    }

    void testTsMoveUsesRowMovesNotReset() {
        MessageModel model;
        model.loadConversation("t");
        QVector<MessageItem> seed;
        const QStringList ids{"10", "local-1", "30", "40", "50"};
        for (int i = 0; i < ids.size(); ++i) {
            MessageItem m; m.id = ids.at(i); m.senderId = "u-me"; m.isMine = true; m.text = "x"; m.ts = (i + 1) * 100;
            if (m.id == "local-1") m.cliMsgId = "cli-1";
            seed.append(m);
        }
        model.mergeMessages("t", seed);
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy moves(&model, &QAbstractItemModel::rowsMoved);
        MessageItem server; server.id = "60"; server.cliMsgId = "cli-1"; server.senderId = "u-me"; server.isMine = true;
        server.text = "x"; server.ts = 600;
        model.mergeMessages("t", {server});
        QCOMPARE(resets.count(), 0);
        QCOMPARE(moves.count(), 1);
        QCOMPARE(model.data(model.index(4), MessageModel::IdRole).toString(), QStringLiteral("60"));
        QCOMPARE(model.rowOfMessage("60"), 4);
        QCOMPARE(model.rowOfMessage("cli-1"), 4);
        QCOMPARE(model.rowOfMessage("30"), 1);
        QCOMPARE(model.rowOfMessage("50"), 3);
        QVERIFY(model.data(model.index(4), MessageModel::ShowStatusRole).toBool());
        QVERIFY(!model.data(model.index(3), MessageModel::ShowStatusRole).toBool());

        MessageItem early; early.id = "70"; early.cliMsgId = "cli-7"; early.senderId = "u-me"; early.isMine = true;
        early.text = "y"; early.ts = 700;
        model.mergeMessages("t", {early});
        MessageItem earlyServer = early; earlyServer.id = "71"; earlyServer.ts = 50;
        model.mergeMessages("t", {earlyServer});
        QCOMPARE(resets.count(), 0);
        QCOMPARE(moves.count(), 2);
        QCOMPARE(model.data(model.index(0), MessageModel::IdRole).toString(), QStringLiteral("71"));
        for (int row = 1; row < model.rowCount(); ++row) {
            QVERIFY(model.data(model.index(row - 1), MessageModel::TimestampRole).toLongLong()
                    <= model.data(model.index(row), MessageModel::TimestampRole).toLongLong());
            QCOMPARE(model.rowOfMessage(model.data(model.index(row), MessageModel::IdRole).toString()), row);
        }
    }

    void testContactSetSkipsUnchanged() {
        ContactModel model;
        ContactItem a; a.id = "u1"; a.name = "Alice"; a.category = "friends"; a.isOnline = true;
        model.setContacts({a});
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy counts(&model, &ContactModel::countChanged);
        model.setContacts({a});
        QCOMPARE(resets.count(), 0);
        QCOMPARE(counts.count(), 0);
        a.isOnline = false;
        model.setContacts({a});
        QVERIFY(resets.count() > 0 || counts.count() > 0);
    }

    void testConversationFilterIncremental() {
        ConversationModel convs;
        ConversationItem c1; c1.id = "c1"; c1.name = "Alpha"; c1.lastMessage = "hi"; c1.lastTs = 100;
        ConversationItem c2; c2.id = "c2"; c2.name = "Beta"; c2.lastMessage = "yo"; c2.lastTs = 200;
        ConversationItem c3; c3.id = "c3"; c3.name = "Gamma"; c3.lastMessage = "ok"; c3.lastTs = 300;
        convs.setConversations({c1, c2, c3});
        QSignalSpy resets(&convs, &QAbstractItemModel::modelReset);
        QSignalSpy moves(&convs, &QAbstractItemModel::rowsMoved);
        QSignalSpy inserts(&convs, &QAbstractItemModel::rowsInserted);
        QSignalSpy removes(&convs, &QAbstractItemModel::rowsRemoved);

        convs.recordMessage("c1", "bump", "", 400, false);
        QCOMPARE(resets.count(), 0);
        QCOMPARE(moves.count(), 1);
        QCOMPARE(convs.data(convs.index(0, 0), ConversationModel::IdRole).toString(), QStringLiteral("c1"));

        convs.setPinned("c3", true);
        QCOMPARE(resets.count(), 0);
        QVERIFY(moves.count() >= 2);
        QCOMPARE(convs.data(convs.index(0, 0), ConversationModel::IdRole).toString(), QStringLiteral("c3"));

        convs.setSearchFilter("needle");
        QCOMPARE(convs.rowCount(), 0);
        const int resetsBefore = resets.count();
        convs.recordMessage("c2", "a needle in text", "", 500, false);
        QCOMPARE(resets.count(), resetsBefore);
        QCOMPARE(convs.rowCount(), 1);
        QCOMPARE(convs.data(convs.index(0, 0), ConversationModel::IdRole).toString(), QStringLiteral("c2"));
        QVERIFY(inserts.count() >= 1);

        const int removesBefore = removes.count();
        convs.recordMessage("c2", "no match now", "", 600, false);
        QCOMPARE(convs.rowCount(), 0);
        QVERIFY(removes.count() > removesBefore);
        QCOMPARE(resets.count(), resetsBefore);

        convs.setSearchFilter("");
        convs.setCategoryFilter("unread");
        QCOMPARE(convs.rowCount(), 0);
        const int resetsBefore2 = resets.count();
        convs.setUnreadCount("c1", 2);
        QCOMPARE(convs.rowCount(), 1);
        const int removesBefore2 = removes.count();
        convs.clearUnread("c1");
        QCOMPARE(convs.rowCount(), 0);
        QVERIFY(removes.count() > removesBefore2);
        QCOMPARE(resets.count(), resetsBefore2);
    }

    void testRecallKindStoredAndPreserved() {
        MessageModel model;
        model.loadConversation("c");
        MessageItem m; m.id = "1"; m.senderId = "u-peer"; m.text = "Tin nhắn đã thu hồi"; m.ts = 100; m.messageType = "text";
        model.mergeMessages("c", {m});
        model.markRecalled("c", "1", "Tin nhắn đã thu hồi", "undo");
        int row = model.rowOfMessage("1");
        QVERIFY(row >= 0);
        QCOMPARE(model.data(model.index(row), MessageModel::ExtraRole).toMap().value("recall").toString(), QStringLiteral("undo"));
        MessageItem server = m; server.text = QStringLiteral("other");
        model.mergeMessages("c", {server});
        row = model.rowOfMessage("1");
        QVERIFY(model.data(model.index(row), MessageModel::IsRecalledRole).toBool());
        QCOMPARE(model.data(model.index(row), MessageModel::ExtraRole).toMap().value("recall").toString(), QStringLiteral("undo"));
        model.markRecalled("c", "1", "Tin nhắn đã bị xóa", "delete");
        row = model.rowOfMessage("1");
        QCOMPARE(model.data(model.index(row), MessageModel::ExtraRole).toMap().value("recall").toString(), QStringLiteral("delete"));
    }
};

QTEST_MAIN(TestModels)
#include "test_models.moc"

