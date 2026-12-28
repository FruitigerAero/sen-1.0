#include "test_isolation.h"
#include <QtTest>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#include <QRandomGenerator>
#include <QSettings>
#include <QScopeGuard>

#include "network/api_config.h"
#include "network/zalo_crypto.h"
#include "network/zalo_session_helpers.h"
#include "platform/user_agent.h"

using namespace Sen::Core::Network;

class TestProtocol : public QObject {
    Q_OBJECT

private slots:
    void apiConfigLoadsBundledValues() {
        QCOMPARE(ApiConfig::instance().value(QStringLiteral("host.chat")), QStringLiteral("https://chat.zalo.me/"));
        QVERIFY(!ApiConfig::instance().value(QStringLiteral("crypto.zcidKey")).isEmpty());
        QCOMPARE(ApiConfig::instance().route(QStringLiteral("board.list")), QStringLiteral("/api/board/list"));
        QCOMPARE(ApiConfig::instance().route(QStringLiteral("message.sticker.category.detail")),
                 QStringLiteral("/api/message/sticker/category/detail"));
    }

    void apiConfigSettingsOverridesWin() {
        QSettings settings;
        // Heal any state a previously aborted run left behind, and always
        // restore the bundled values even when an assertion fires.
        settings.remove(QStringLiteral("api/routes/message.sms"));
        settings.remove(QStringLiteral("api/values/host.chat"));
        settings.sync();
        ApiConfig::instance().reload();
        auto cleanup = qScopeGuard([&]() {
            settings.remove(QStringLiteral("api/routes/message.sms"));
            settings.remove(QStringLiteral("api/values/host.chat"));
            settings.sync();
            ApiConfig::instance().reload();
        });
        settings.setValue(QStringLiteral("api/routes/message.sms"), QStringLiteral("/override/sms"));
        settings.setValue(QStringLiteral("api/values/host.chat"), QStringLiteral("https://override.example/"));
        settings.sync();
        ApiConfig::instance().reload();
        QCOMPARE(ApiConfig::instance().route(QStringLiteral("message.sms")), QStringLiteral("/override/sms"));
        QCOMPARE(ApiConfig::instance().value(QStringLiteral("host.chat")), QStringLiteral("https://override.example/"));
    }

    void apiStartupValuesAreNonEmpty() {
        QVERIFY(!apiUrl("host.klipy").isEmpty());
        QVERIFY(!apiUrl("url.id.referer.pc").isEmpty());
        QVERIFY(!apiUrl("url.id.referer.chat").isEmpty());
    }

    void paramsEncryptorMatchesZcaJs() {
        const ZaloCrypto::ParamsEncryptor enc(30, "test-imei", 1700000000000LL, "a1b2c3d4e5");
        QCOMPARE(enc.zcid(), QString("D030581B24D15348598F1FC1D1CE6BDF7786AACE1A11883E6084878E9DC9FEED"));
        QCOMPARE(enc.encryptKey(), QString("C3A3B143D3512D54581CDE9DE740E81A"));
        QCOMPARE(enc.encrypt(R"({"a":1})"), QString("sWMVJgssED496svyKnIncg=="));
    }

    void sessionAesRoundTrip() {
        const QString secret = "MDEyMzQ1Njc4OWFiY2RlZg==";
        const QByteArray plain = QString(R"({"hello":"xin chào"})").toUtf8();
        QCOMPARE(ZaloCrypto::encodeAES(secret, plain), QString("z3dsYWfIx8uKMXMiewXppO84lv16LDftlqN7eXztGaU="));

        bool ok = false;
        QCOMPARE(ZaloCrypto::decodeAES(secret, "z3dsYWfIx8uKMXMiewXppO84lv16LDftlqN7eXztGaU%3D", &ok), plain);
        QVERIFY(ok);
    }

    void signKeySortsParameters() {
        const QMap<QString, QString> params{{"zcid", "Z"}, {"type", "30"}, {"client_version", "685"}, {"params", "P"}};
        QCOMPARE(ZaloCrypto::signKey("getlogininfo", params), QString("b9d0c7d8a5449edfbaddce76ad794884"));
    }

    void websocketEventGcmInflate() {
        const QString key = "BwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwc=";
        const QString data = "AQEBAQEBAQEBAQEBAQEBAQICAgICAgICAgICAgICAgLlPG8RpxlrlL5m1hl7n06USc6evCDWDZiY3JRt7ii6b%2B5i%2F%2BXR3KbbO8PT2wPAcz5nCxh2m%2BTwDyVrZ2kU70awx0%2FxRaklfPA%3D";
        bool ok = false;
        const QByteArray json = ZaloCrypto::decodeEventData(data, 2, key, &ok);
        QVERIFY(ok);
        const QJsonObject root = QJsonDocument::fromJson(json).object();
        const QJsonObject msg = root.value("data").toObject().value("msgs").toArray().first().toObject();
        QCOMPARE(msg.value("content").toString(), QString("chào"));

        QString tampered = data;
        tampered[60] = tampered[60] == 'A' ? 'B' : 'A';
        ZaloCrypto::decodeEventData(tampered, 2, key, &ok);
        QVERIFY(!ok);
    }

    void plainEventPassesThrough() {
        bool ok = false;
        QCOMPARE(ZaloCrypto::decodeEventData(R"({"x":1})", 0, QString(), &ok), QByteArray(R"({"x":1})"));
        QVERIFY(ok);
    }

    void sessionAesPropertyRoundTrip() {
        const QString secret = "MDEyMzQ1Njc4OWFiY2RlZg==";
        QRandomGenerator rng(0x5a10u);
        const int sizes[] = {0, 1, 15, 16, 17, 31, 32, 33, 1024, 4096};
        for (int size : sizes) {
            QByteArray plain(size, '\0');
            for (char& c : plain) c = static_cast<char>(rng.bounded(256));
            const QString cipher = ZaloCrypto::encodeAES(secret, plain);
            QCOMPARE(ZaloCrypto::encodeAES(secret, plain), cipher);
            bool ok = false;
            const QByteArray back = ZaloCrypto::decodeAES(secret, cipher, &ok);
            QVERIFY2(ok, qPrintable(QStringLiteral("size %1").arg(size)));
            QCOMPARE(back, plain);
        }
    }

    void gcmEncryptDecryptRoundTrip() {
        const QByteArray key(16, char(0x2a));
        const QByteArray iv(12, char(0x3b));
        const QByteArray aad("header");
        const QByteArray plain("xin chào zalo");
        bool ok = false;
        const QByteArray sealed = ZaloCrypto::aesGcmEncrypt(key, iv, aad, plain, &ok);
        QVERIFY(ok);
        QCOMPARE(sealed.size(), plain.size() + 16);
        const QByteArray opened = ZaloCrypto::aesGcmDecrypt(QByteArrayView(key), QByteArrayView(iv),
                                                           QByteArrayView(aad), QByteArrayView(sealed), &ok);
        QVERIFY(ok);
        QCOMPARE(opened, plain);

        QByteArray tampered = sealed;
        tampered[tampered.size() - 1] = char(tampered.at(tampered.size() - 1) ^ 0x01);
        QVERIFY(ZaloCrypto::aesGcmDecrypt(key, iv, aad, tampered, &ok).isEmpty());
        QVERIFY(!ok);
    }

    void sessionAesRejectsBadInput() {
        const QString secret = "MDEyMzQ1Njc4OWFiY2RlZg==";
        const QByteArray plain = QByteArray(40, 'x');
        const QString cipher = ZaloCrypto::encodeAES(secret, plain);
        const QByteArray raw = QByteArray::fromBase64(cipher.toLatin1());

        bool ok = true;
        ZaloCrypto::decodeAES(secret, QString::fromLatin1(raw.left(raw.size() - 1).toBase64()), &ok);
        QVERIFY(!ok);

        ok = true;
        ZaloCrypto::decodeAES(secret, "%%%not-base64%%%", &ok);
        QVERIFY(!ok);

        ok = true;
        const QByteArray wrongKey = ZaloCrypto::decodeAES(QStringLiteral("ZXhhbXBsZS1vdGhlci1rZXktMTY="), cipher, &ok);
        QVERIFY(!ok || wrongKey != plain);
    }

    void eventDataRejectsMalformed_data() {
        QTest::addColumn<QString>("data");
        QTest::addColumn<int>("encryptType");
        QTest::addColumn<QString>("key");
        QTest::newRow("unknown type 4") << QStringLiteral("AAAA") << 4 << QStringLiteral("BwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwc=");
        QTest::newRow("negative type") << QStringLiteral("AAAA") << -1 << QString();
        QTest::newRow("gcm blob under 48 bytes") << QStringLiteral("AAAAAAAAAAAAAAAAAAAAAA==") << 2
                                                 << QStringLiteral("BwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwcHBwc=");
        QTest::newRow("gcm without key") << QStringLiteral("AQEBAQEBAQEBAQEBAQEBAQICAgICAgICAgICAgICAgLlPG8RpxlrlL5m1hl7n06USc6evCDWDZiY3JRt7ii6b") << 2 << QString();
        QTest::newRow("zlib type 1 garbage") << QStringLiteral("AAAA") << 1 << QString();
    }

    void eventDataRejectsMalformed() {
        QFETCH(QString, data);
        QFETCH(int, encryptType);
        QFETCH(QString, key);
        bool ok = true;
        ZaloCrypto::decodeEventData(data, encryptType, key, &ok);
        QVERIFY(!ok);
    }

    void eventDataPlainAndZlibTypes() {
        const QByteArray json = R"({"ok":true,"msg":"xin chào"})";
        const QByteArray zlibStream = qCompress(json).mid(4);
        bool ok = false;
        QCOMPARE(ZaloCrypto::decodeEventData(QString::fromLatin1(zlibStream.toBase64()), 1, QString(), &ok), json);
        QVERIFY(ok);

        QCOMPARE(ZaloCrypto::decodeEventData(QString::fromUtf8(json), 0, QString(), &ok), json);
        QVERIFY(ok);
    }

    void userAgentTracksChromeSchedule() {
        using namespace Sen::Core::UserAgent;
        QCOMPARE(estimatedChromeMajor(QDate(2026, 12, 8)), kAnchorChromeMajor - kSafetyLag);
        QCOMPARE(estimatedChromeMajor(QDate(2026, 12, 22)), kAnchorChromeMajor);
        QVERIFY(chromeLinux(159).startsWith(QStringLiteral("Mozilla/5.0 (X11; Linux x86_64)")));
        QVERIFY(chromeLinux(159).contains(QStringLiteral("Chrome/159.0.0.0")));
        QVERIFY(secChUa(159).contains("\"Google Chrome\";v=\"159\""));
        QCOMPARE(chromeMajorFromVersionFile("159.0.1.2\n", QDate(2026, 12, 22)), 159);
        QCOMPARE(chromeMajorFromVersionFile("garbage", QDate(2026, 12, 22)), 0);
        QCOMPARE(chromeMajorFromVersionFile("999.0.0.0", QDate(2026, 12, 22)), 0);
    }

    void apiBuildParsingAndBundleOrder() {
        using Sen::Core::Network::Detail::ApiBuild;
        using Sen::Core::Network::Detail::chatBundleUrls;
        using Sen::Core::Network::Detail::parseApiBuild;
        const QString script = QStringLiteral("x,apiVersion:700,apiType:\"embed\"===__ZaBUNDLENAME__?31:30,y");
        const auto web = parseApiBuild(script, QStringLiteral("WEB"));
        QVERIFY(web.has_value());
        QCOMPARE(web->type, 30);
        QCOMPARE(web->version, 700);
        const auto embed = parseApiBuild(script, QStringLiteral("embed"));
        QVERIFY(embed.has_value());
        QCOMPARE(embed->type, 31);
        const auto literal = parseApiBuild(QStringLiteral("apiVersion:701,apiType:33"), QStringLiteral("WEB"));
        QVERIFY(literal.has_value());
        QCOMPARE(literal->type, 33);
        QVERIFY(!parseApiBuild(QStringLiteral("no build here"), QStringLiteral("WEB")).has_value());
        QVERIFY(!parseApiBuild(QStringLiteral("apiVersion:0,apiType:30"), QStringLiteral("WEB")).has_value());

        const QString html = QStringLiteral(
            "<script src=\"https://zalo-chat-static.example.test/main.1a2b3c.js\"></script>"
            "<script src=\"https://other.example.test/evil.js\"></script>"
            "<script src=\"https://zalo-chat-static.example.test/default-embed-render.9f8e7d.js\"></script>");
        const QStringList urls = chatBundleUrls(html);
        QCOMPARE(urls.size(), 2);
        QCOMPARE(urls.at(0), QStringLiteral("https://zalo-chat-static.example.test/default-embed-render.9f8e7d.js"));
        QCOMPARE(urls.at(1), QStringLiteral("https://zalo-chat-static.example.test/main.1a2b3c.js"));
        QVERIFY(chatBundleUrls(QString()).isEmpty());
    }

    void wsReconnectBackoffHelpers() {
        using namespace Sen::Core::Network::Detail;
        QVERIFY(isWsAuthRefusalCode(600));
        QVERIFY(isWsAuthRefusalCode(-102));
        QVERIFY(!isWsAuthRefusalCode(0));
        QCOMPARE(wsFrameErrorCode(QJsonObject{{QStringLiteral("error_code"), 600}}), 600);
        QCOMPARE(wsFrameErrorCode(QJsonObject{{QStringLiteral("error_code"), QStringLiteral("-102")}}), -102);
        QCOMPARE(wsFrameErrorCode(QJsonObject{{QStringLiteral("error_code"), QStringLiteral("nope")}}), 0);
        QCOMPARE(wsReconnectBaseMs(0), 5000);
        QCOMPARE(wsReconnectBaseMs(1), 10000);
        QCOMPARE(wsReconnectBaseMs(9), 30000);
        QCOMPARE(wsReconnectDelayMs(0, 0), 2500);
        QCOMPARE(wsReconnectDelayMs(0, 99999), 5000);
        QCOMPARE(wsAuthCooldownMs(1), 30000);
        QCOMPARE(wsAuthCooldownMs(2), 60000);
        QCOMPARE(wsAuthCooldownMs(9), 300000);
    }

    void voiceUploadConfirmationNumericKeys() {
        using Sen::Core::Network::Detail::expandVoiceUploadConfirmation;
        const QJsonObject mapped = expandVoiceUploadConfirmation(
            QJsonObject{{QStringLiteral("5"), QStringLiteral("amr-url")},
                        {QStringLiteral("6"), QStringLiteral("aac-url")}});
        QCOMPARE(mapped.value(QStringLiteral("amr")).toString(), QStringLiteral("amr-url"));
        QCOMPARE(mapped.value(QStringLiteral("aac")).toString(), QStringLiteral("aac-url"));
        const QJsonObject named = expandVoiceUploadConfirmation(
            QJsonObject{{QStringLiteral("amr"), QStringLiteral("named-amr")},
                        {QStringLiteral("5"), QStringLiteral("old-amr")},
                        {QStringLiteral("6"), QStringLiteral("plain-aac")}});
        QCOMPARE(named.value(QStringLiteral("amr")).toString(), QStringLiteral("named-amr"));
        QCOMPARE(named.value(QStringLiteral("aac")).toString(), QStringLiteral("plain-aac"));
    }

    void mediaDownloadPolicyHelpers() {
        using namespace Sen::Core::Network::Detail;
        QVERIFY(isAllowedCdnUrl(QUrl(QStringLiteral("https://scontent.zdn.vn/a.jpg"))));
        QVERIFY(isAllowedCdnUrl(QUrl(QStringLiteral("https://zdn.vn/a.jpg"))));
        QVERIFY(isAllowedCdnUrl(QUrl(QStringLiteral("https://dlfl.me/x"))));
        QVERIFY(isAllowedCdnUrl(QUrl(QStringLiteral("https://dlfl.vn/x"))));
        QVERIFY(isAllowedCdnUrl(QUrl(QStringLiteral("https://chat.zalo.me/x"))));
        QVERIFY(!isAllowedCdnUrl(QUrl(QStringLiteral("http://scontent.zdn.vn/a.jpg"))));
        QVERIFY(!isAllowedCdnUrl(QUrl(QStringLiteral("https://user@zdn.vn/a.jpg"))));
        QVERIFY(!isAllowedCdnUrl(QUrl(QStringLiteral("https://zdn.vn/renewMedia?a=1"))));
        QVERIFY(!isAllowedCdnUrl(QUrl(QStringLiteral("https://zdn.vn.evil.example/a.jpg"))));
        QVERIFY(!isAllowedCdnUrl(QUrl(QStringLiteral("https://evilzdn.vn/a.jpg"))));
        QVERIFY(!isAllowedCdnUrl(QUrl(QStringLiteral("https://example.com/a.jpg"))));
        QVERIFY(!isAllowedCdnUrl(QUrl(QStringLiteral("file:///tmp/a.jpg"))));

        QTemporaryDir outer;
        QVERIFY(outer.isValid());
        const QString root = outer.filePath(QStringLiteral("root"));
        const QString sibling = outer.filePath(QStringLiteral("root2"));
        QVERIFY(QDir().mkpath(root));
        QVERIFY(QDir().mkpath(sibling));
        const QString inside = root + QStringLiteral("/inside.bin");
        const QString outside = sibling + QStringLiteral("/outside.bin");
        QFile insideFile(inside); QVERIFY(insideFile.open(QIODevice::WriteOnly)); insideFile.write("x"); insideFile.close();
        QFile outsideFile(outside); QVERIFY(outsideFile.open(QIODevice::WriteOnly)); outsideFile.write("x"); outsideFile.close();
        QVERIFY(pathWithinRoots(inside, {root}));
        QVERIFY(!pathWithinRoots(outside, {root}));
        QVERIFY(!pathWithinRoots(root + QStringLiteral("/missing.bin"), {root}));
    }

    void imeiFormat() {
        const QString ua = "Mozilla/5.0 Test";
        const QString imei = ZaloCrypto::generateImei(ua);
        QVERIFY(imei.endsWith("-" + ZaloCrypto::md5Hex(ua.toUtf8())));
        QCOMPARE(imei.size(), 36 + 1 + 32);
    }
};

QTEST_MAIN(TestProtocol)
#include "test_protocol.moc"
