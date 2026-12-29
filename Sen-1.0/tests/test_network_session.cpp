#include "test_system.h"

void TestSystem::testAuthValidationEdgeCases() {
        ZaloClient client;
        client.logout();
        QCOMPARE(client.isLoggedIn(), false);

        client.loginWithPhone("", "", true);
        QCOMPARE(client.isLoggedIn(), false);
        QVERIFY(client.hasLoginError());

        client.loginWithPhone("0900000011", "ValidPassword123", true);
        QTest::qWait(100);
        QCOMPARE(client.isLoggedIn(), false);
        QVERIFY(client.hasLoginError());

        client.refreshQrCode();
        QVERIFY(client.qrSecondsRemaining() > 0);
        QCOMPARE(client.qrMatrix().size(), client.qrSize() * client.qrSize());
        QCOMPARE(client.qrLoginStep(), 0);
    }

void TestSystem::testCryptoEngineSafety() {
        std::string privKey = "A1B2C3D4E5F60718293A4B5C6D7E8F90";
        auto derivedKey = DbCross::deriveAes256Key(privKey);
        QCOMPARE(static_cast<int>(derivedKey.size()), 32);

        QVERIFY(DbCross::verifyCryptoSelfTest());
    }

void TestSystem::testRequestsUseHttp11() {
        ZaloClient client;
        QNetworkReply* reply = client.apiClient()->session()->getWithCookies(QUrl("https://127.0.0.1:9/fixture"));
        QVERIFY(reply != nullptr);
        QCOMPARE(reply->request().attribute(QNetworkRequest::Http2AllowedAttribute).toBool(), false);
        reply->abort();
        reply->deleteLater();
    }

void TestSystem::testSessionHeadersAndZaloappDownloadCookies() {
        ZaloClient client;
        auto* session = client.apiClient()->session();

        QNetworkRequest getReq(QUrl("https://wpa.chat.zalo.me/api/message/pull_mobile_msg"));
        session->applyHeadersForTesting(getReq, false);
        QVERIFY(!getReq.hasRawHeader("Content-Type"));
        QCOMPARE(getReq.rawHeader("Origin"), QByteArray("https://chat.zalo.me"));
        QCOMPARE(getReq.rawHeader("Referer"), QByteArray("https://chat.zalo.me/"));

        QNetworkRequest postReq(QUrl("https://wpa.chat.zalo.me/api/message/sms"));
        session->applyHeadersForTesting(postReq, true);
        QCOMPARE(getReq.header(QNetworkRequest::ContentTypeHeader).toString(), QString());
        QCOMPARE(postReq.header(QNetworkRequest::ContentTypeHeader).toString(), QStringLiteral("application/x-www-form-urlencoded"));

        session->setLoginInfoForTesting(QJsonObject{{"uid", "123456789"}, {"zpw_sek", "fixture_sek"}});
        QNetworkReply* replyZaloapp = session->getWithCookies(QUrl("https://trans-bin.zaloapp.com/download/test_batch"));
        QVERIFY(replyZaloapp != nullptr);
        const QByteArray cookieHeader = replyZaloapp->request().rawHeader("Cookie");
        QVERIFY2(cookieHeader.contains("zpw_uin=123456789"), cookieHeader.constData());
        QVERIFY2(cookieHeader.contains("zpw_sek=fixture_sek"), cookieHeader.constData());
        QCOMPARE(replyZaloapp->request().rawHeader("Referer"), QByteArray("https://chat.zalo.me/"));
        QCOMPARE(replyZaloapp->request().transferTimeout(), 150000);
        replyZaloapp->abort();
        replyZaloapp->deleteLater();

        QNetworkReply* replyExternal = session->getWithCookies(QUrl("https://s3.amazonaws.com/backup/test.zdb"));
        QVERIFY(replyExternal != nullptr);
        QVERIFY(!replyExternal->request().hasRawHeader("Cookie"));
        replyExternal->abort();
        replyExternal->deleteLater();

        auto makeCookie = [](const QByteArray& name, const QByteArray& value, const QString& domain) {
            QNetworkCookie c(name, value);
            c.setDomain(domain);
            c.setPath(QStringLiteral("/"));
            return c;
        };
        client.apiClient()->cookieJar()->replaceCookies({
            makeCookie("zpw_sek", "", QStringLiteral(".zalo.me")),
            makeCookie("zpw_uin", "", QStringLiteral(".zalo.me")),
            makeCookie("fixture_chat", "chat_value", QStringLiteral(".zalo.me")),
            makeCookie("fixture_cdn", "cdn_value", QStringLiteral(".zaloapp.com")),
        });
        QNetworkReply* replyJar = session->getWithCookies(QUrl("https://trans-bin.zaloapp.com/download/test_batch"));
        QVERIFY(replyJar != nullptr);
        QCOMPARE(replyJar->request().attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(),
                 int(QNetworkRequest::Manual));
        const QByteArray jarHeader = replyJar->request().rawHeader("Cookie");
        QVERIFY2(jarHeader.contains("zpw_sek=fixture_sek"), jarHeader.constData());
        QVERIFY2(jarHeader.contains("zpw_uin=123456789"), jarHeader.constData());
        QVERIFY2(jarHeader.contains("fixture_chat=chat_value"), jarHeader.constData());
        QVERIFY2(!jarHeader.contains("zpw_sek=;") && !jarHeader.endsWith("zpw_sek="), jarHeader.constData());
        QVERIFY2(!jarHeader.contains("fixture_cdn"), jarHeader.constData());
        replyJar->abort();
        replyJar->deleteLater();
        client.apiClient()->cookieJar()->replaceCookies({});
    }

void TestSystem::testExternalUrlNormalisation() {
        QCOMPARE(ZaloClient::externalUrl(QStringLiteral("zalo.me/fixture")).host(), QStringLiteral("zalo.me"));
        QVERIFY(ZaloClient::externalUrl(QStringLiteral("  https://example.com/a?b=1 ")).isValid());
        QVERIFY(ZaloClient::externalUrl(QStringLiteral("mailto:fixture@example.com")).isValid());
        QVERIFY(ZaloClient::externalUrl(QStringLiteral("tel:+123456789")).isValid());
        QVERIFY(!ZaloClient::externalUrl(QStringLiteral("file:///tmp/fixture.txt")).isValid());
        QVERIFY(!ZaloClient::externalUrl(QString()).isValid());
        QVERIFY(!ZaloClient::externalUrl(QStringLiteral("   ")).isValid());
        QVERIFY(!ZaloClient::externalUrl(QStringLiteral("smb://attacker/share")).isValid());
        QVERIFY(!ZaloClient::externalUrl(QStringLiteral("custom://host/path")).isValid());
        QVERIFY(!ZaloClient::externalUrl(QStringLiteral("data:text/plain,hello")).isValid());
        QVERIFY(!ZaloClient::externalUrl(QStringLiteral("javascript:alert(1)")).isValid());
    }

void TestSystem::testLinkCardHrefFallbacks() {
        QCOMPARE(ZaloClient::linkHrefOf(QJsonObject{{"href", "https://example.com/a"}}, {}), QStringLiteral("https://example.com/a"));
        QCOMPARE(ZaloClient::linkHrefOf(QJsonObject{{"href", ""}}, QJsonObject{{"href", "https://vt.example.com/x"}}),
                 QStringLiteral("https://vt.example.com/x"));
        QCOMPARE(ZaloClient::linkHrefOf(QJsonObject{{"title", "Xem https://m.example.com/watch?v=1."}}, {}),
                 QStringLiteral("https://m.example.com/watch?v=1"));
        QCOMPARE(ZaloClient::linkHrefOf(QJsonObject{{"description", "www.example.com/p"}}, {}),
                 QStringLiteral("https://www.example.com/p"));
        QVERIFY(ZaloClient::linkHrefOf(QJsonObject{{"title", "Fixture"}}, {}).isEmpty());
    }

void TestSystem::testExternalLaunchEnvironmentDropsBundledRuntime() {
        QProcessEnvironment env;
        env.insert("APPDIR", "/tmp/.mount_fixture");
        env.insert("APPIMAGE", "/home/fixture/Sen.AppImage");
        env.insert("LD_LIBRARY_PATH", "/tmp/.mount_fixture/usr/lib/qt6-fallback/lib:/tmp/.mount_fixture/usr/lib:/usr/local/lib");
        env.insert("PATH", "/tmp/.mount_fixture/usr/bin:/usr/bin");
        env.insert("XDG_DATA_DIRS", "/tmp/.mount_fixture/usr/share:/usr/share");
        env.insert("QT_PLUGIN_PATH", "/usr/lib/sen/qt6/plugins");
        env.insert("QML_IMPORT_PATH", "/usr/lib/sen/qt6/qml");
        env.insert("GLIBC_TUNABLES", "glibc.malloc.arena_max=2");
        env.insert("SEN_BUNDLED_QT", "1");
        env.insert("HOME", "/home/fixture");
        const QProcessEnvironment out = Sen::Core::Fs::FileUtils::launchEnvironment(env);
        QCOMPARE(out.value("LD_LIBRARY_PATH"), QStringLiteral("/usr/local/lib"));
        QCOMPARE(out.value("PATH"), QStringLiteral("/usr/bin"));
        QCOMPARE(out.value("XDG_DATA_DIRS"), QStringLiteral("/usr/share"));
        QCOMPARE(out.value("HOME"), QStringLiteral("/home/fixture"));
        for (const char* key : {"APPDIR", "APPIMAGE", "QT_PLUGIN_PATH", "QML_IMPORT_PATH", "GLIBC_TUNABLES", "SEN_BUNDLED_QT"})
            QVERIFY2(!out.contains(QString::fromLatin1(key)), key);

        QProcessEnvironment deb;
        deb.insert("LD_LIBRARY_PATH", "/usr/lib/sen/qt6/lib");
        const QProcessEnvironment debOut = Sen::Core::Fs::FileUtils::launchEnvironment(deb);
        QVERIFY(!debOut.contains("LD_LIBRARY_PATH"));
        QVERIFY(!debOut.value("PATH").isEmpty());
    }

void TestSystem::testUniqueDownloadFilePath() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QCOMPARE(ZaloClient::uniqueFilePath(dir.path(), "CV.pdf"), dir.filePath("CV.pdf"));
        QFile a(dir.filePath("CV.pdf"));
        QVERIFY(a.open(QIODevice::WriteOnly));
        a.close();
        QCOMPARE(ZaloClient::uniqueFilePath(dir.path(), "CV.pdf"), dir.filePath("CV (1).pdf"));
        QFile b(dir.filePath("CV (1).pdf"));
        QVERIFY(b.open(QIODevice::WriteOnly));
        b.close();
        QCOMPARE(ZaloClient::uniqueFilePath(dir.path(), "CV.pdf"), dir.filePath("CV (2).pdf"));
        QFile c(dir.filePath("README"));
        QVERIFY(c.open(QIODevice::WriteOnly));
        c.close();
        QCOMPARE(ZaloClient::uniqueFilePath(dir.path(), "README"), dir.filePath("README (1)"));
        QCOMPARE(ZaloClient::uniqueFilePath(dir.path(), ""), dir.filePath("file"));
    }

void TestSystem::testReplySizeCap() {
        using namespace Sen::Core::Network::Detail;
        QVERIFY(!replyTooLarge(1024, 0, 1024));
        QVERIFY(replyTooLarge(1025, 0, 1024));
        QVERIFY(replyTooLarge(0, 2048, 1024));
        QVERIFY(!replyTooLarge(0, -1, 1024));
        QCOMPARE(kMaxJsonReplyBytes, qint64(32LL * 1024 * 1024));
    }

void TestSystem::testZaloApiClientEndpoints() {
        ZaloApiClient client;
        client.generateQrToken();

        bool called = false;
        client.session()->fetchFriends([&](bool ok, const QJsonValue&, const QString&, int) {
            called = true;
            QCOMPARE(ok, false);
        });
        QVERIFY(called);
    }

void TestSystem::testZaloClientWrappersIntegration() {
        ZaloClient client;
        QVERIFY(client.offlineStore() != nullptr);
        QVERIFY(client.apiClient() != nullptr);

        QVariantMap disk = client.getDiskUsage("/");
        QVERIFY(disk.contains("available"));
        QVERIFY(disk.contains("total"));

        QTemporaryDir sizedDir;
        QVERIFY(sizedDir.isValid());
        {
            QFile a(sizedDir.filePath(QStringLiteral("a.bin")));
            QVERIFY(a.open(QIODevice::WriteOnly));
            a.write(QByteArray(100, 'a'));
            QFile b(sizedDir.filePath(QStringLiteral("b.bin")));
            QVERIFY(b.open(QIODevice::WriteOnly));
            b.write(QByteArray(200, 'b'));
        }
        QVariantMap dir = client.getDirectorySize(sizedDir.path());
        QVERIFY(dir.contains("totalSize"));

        client.syncOfflineData();
    }

void TestSystem::testSocketQueuesAndFailoverRules() {
        const QJsonObject auth{{"error_code", 0},
            {"data", QJsonObject{
                {"ctrl_qCmds", QJsonArray{QJsonObject{{"cmd", 603}, {"subCmd", 1}}, QJsonObject{{"cmd", 610}, {"subCmd", 1}}}},
                {"qCmds", QJsonArray{QJsonObject{{"cmd", 510}, {"subCmd", 1}}, QJsonObject{{"cmd", 603}, {"subCmd", 1}}}}}}};
        const auto queues = ZaloSession::queuesFromAuth(auth);
        QCOMPARE(queues.size(), 3);
        QCOMPARE(queues.at(0), qMakePair(603, 1));
        QCOMPARE(queues.at(2), qMakePair(510, 1));
        QVERIFY(ZaloSession::queuesFromAuth(QJsonObject()).isEmpty());

        const QJsonObject status{{"603_1", QJsonObject{{"lastId", "70"}, {"ids", QJsonArray{"a", "b"}}}}};
        QJsonObject next = ZaloSession::nextPullPage({{"more", 1}, {"lastActionId", "77"}, {"queueStatus", status}}, 603, 1);
        QCOMPARE(next.value("first").toBool(true), false);
        QCOMPARE(next.value("lastId").toString(), QString("77"));
        QCOMPARE(next.value("preIds").toArray().size(), 2);
        next = ZaloSession::nextPullPage({{"more", 1}, {"queueStatus", status}}, 603, 1);
        QCOMPARE(next.value("lastId").toString(), QString("70"));
        QVERIFY(ZaloSession::nextPullPage({{"more", 0}, {"queueStatus", status}}, 603, 1).isEmpty());
        QVERIFY(ZaloSession::nextPullPage({{"more", 1}}, 603, 1).isEmpty());

        QVERIFY(ZaloSession::isFailoverError(QNetworkReply::HostNotFoundError, 0));
        QVERIFY(ZaloSession::isFailoverError(QNetworkReply::ContentNotFoundError, 404));
        QVERIFY(!ZaloSession::isFailoverError(QNetworkReply::NoError, 200));
        QVERIFY(!ZaloSession::isFailoverError(QNetworkReply::ContentAccessDenied, 403));
    }

void TestSystem::testCallBridgeFraming() {
        using Sen::Core::Call::CallBridge;
        const QByteArray key(16, char(0x11));
        const QByteArray expected =
            "3acf70e766113e07d5ea0729112dd8b1f8d784fb418d278748b21eea249ada7d8f07b224bc8af36337b7e2710aa78da49a"
            "d9e6546bc743083349e9f8ad291c38$";
        QJsonObject frame{{"type", "update"}, {"command", "native-ready"}, {"data", QJsonObject()}};
        QByteArray jsFrame = expected;
        QHash<QString, QStringList> none;
        const QList<QJsonObject> fromJs = CallBridge::decodeFrames(jsFrame, key, &none);
        QCOMPARE(fromJs.size(), 1);
        QCOMPARE(fromJs.first(), frame);
        QByteArray ours = CallBridge::encodeFrame(frame, key);
        QCOMPARE(CallBridge::decodeFrames(ours, key, &none).value(0), frame);

        QJsonObject big{{"type", "control"}, {"data", QJsonObject{{"blob", QString(6000, QChar('x'))}}}};
        QByteArray buffer = CallBridge::encodeFrame(big, key) + expected.left(20);
        QHash<QString, QStringList> chunks;
        QList<QJsonObject> frames = CallBridge::decodeFrames(buffer, key, &chunks);
        QCOMPARE(frames.size(), 1);
        QCOMPARE(frames.first().value("data").toObject().value("blob").toString().size(), 6000);
        buffer += expected.mid(20);
        frames = CallBridge::decodeFrames(buffer, key, &chunks);
        QCOMPARE(frames.size(), 1);
        QCOMPARE(frames.first().value("command").toString(), QString("native-ready"));
    }

void TestSystem::testCallTransportKeyFile() {
        const QByteArray key = QByteArray::fromHex("00112233445566778899aabbccddeeff");
        QTemporaryFile file(QDir::tempPath() + "/sen-test-XXXXXX.key");
        QVERIFY(CallBridge::writeKeyFile(&file, key));
        QCOMPARE(file.permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther), QFileDevice::Permissions());
        file.close();
        QFile readBack(file.fileName());
        QVERIFY(readBack.open(QIODevice::ReadOnly));
        QCOMPARE(QByteArray::fromBase64(readBack.readAll().trimmed()), key);
    }

void TestSystem::testForgetSessionDeletesEncryptionKeys() {
        using Sen::Core::Platform::SecretStore;
        SecretStore::clearCacheForTesting();
        QMutex deletedMutex;
        QStringList deletedPurposes;
        SecretStore::setBackendForTesting(
            [](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Missing, {}};
            },
            {},
            [&deletedMutex, &deletedPurposes](const QString&, const QString& purpose, int) {
                QMutexLocker locker(&deletedMutex);
                deletedPurposes.append(purpose);
                return true;
            });
        auto hooksGuard = qScopeGuard([]() {
            SecretStore::setBackendForTesting({}, {});
            SecretStore::clearCacheForTesting();
        });

        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(appData);
        const QString sessionKeyPath = QDir(appData).filePath(QStringLiteral("session.key"));
        const QString schedulerKeyPath = QDir(appData).filePath(QStringLiteral("scheduler.key"));
        for (const QString& path : {sessionKeyPath, schedulerKeyPath}) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QByteArray(32, 'k'));
            f.close();
            QVERIFY(QFile::exists(path));
        }

        Sen::Core::Network::ZaloApiClient client;
        client.forgetSession();

        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            QMutexLocker locker(&deletedMutex);
            return deletedPurposes.contains(QStringLiteral("session_credentials"))
                   && deletedPurposes.contains(QStringLiteral("scheduled_messages"));
        }()), 5000);
        QVERIFY2(deletedPurposes.contains(QStringLiteral("session_credentials")),
                 "logout must delete the session key from the keyring");
        QVERIFY2(deletedPurposes.contains(QStringLiteral("scheduled_messages")),
                 "logout must delete the scheduler key from the keyring");
        QVERIFY2(!QFile::exists(sessionKeyPath), "logout must remove the session.key fallback file");
        QVERIFY2(!QFile::exists(schedulerKeyPath), "logout must remove the scheduler.key fallback file");
    }

void TestSystem::testForgetSessionKeepsSchedulerKeyOnExpiry() {
        using Sen::Core::Platform::SecretStore;
        SecretStore::clearCacheForTesting();
        QMutex deletedMutex;
        QStringList deletedPurposes;
        SecretStore::setBackendForTesting(
            [](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Missing, {}};
            },
            {},
            [&deletedMutex, &deletedPurposes](const QString&, const QString& purpose, int) {
                QMutexLocker locker(&deletedMutex);
                deletedPurposes.append(purpose);
                return true;
            });
        auto hooksGuard = qScopeGuard([]() {
            SecretStore::setBackendForTesting({}, {});
            SecretStore::clearCacheForTesting();
        });

        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir().mkpath(appData);
        const QString sessionKeyPath = QDir(appData).filePath(QStringLiteral("session.key"));
        const QString schedulerKeyPath = QDir(appData).filePath(QStringLiteral("scheduler.key"));
        for (const QString& path : {sessionKeyPath, schedulerKeyPath}) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QByteArray(32, 'k'));
            f.close();
            QVERIFY(QFile::exists(path));
        }

        Sen::Core::Network::ZaloApiClient client;
        client.forgetSession(false);

        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            QMutexLocker locker(&deletedMutex);
            return deletedPurposes.contains(QStringLiteral("session_credentials"));
        }()), 5000);
        QVERIFY2(deletedPurposes.contains(QStringLiteral("session_credentials")),
                 "session expiry must still delete the session key from the keyring");
        QVERIFY2(!deletedPurposes.contains(QStringLiteral("scheduled_messages")),
                 "session expiry must keep the scheduler key so scheduled messages survive");
        QVERIFY2(!QFile::exists(sessionKeyPath), "session expiry must remove the session.key fallback file");
        QVERIFY2(QFile::exists(schedulerKeyPath), "session expiry must keep the scheduler.key fallback file");
        QFile::remove(schedulerKeyPath);
    }

void TestSystem::reactionSnapshotShapes_data() {
        QTest::addColumn<QString>("json");
        QTest::addColumn<QString>("expected");
        QTest::newRow("per-user counts ordered by count") << QStringLiteral(R"({"reacts":{"u1":{"5":1},"u2":{"3":2}}})") << QStringLiteral("👍❤️ 3");
        QTest::newRow("unknown rType is a bullet, never heart") << QStringLiteral(R"({"reacts":{"u1":{"999":1}}})") << QStringLiteral("•");
        QTest::newRow("negative rType and zero count skipped") << QStringLiteral(R"({"reacts":{"u1":{"-1":4,"5":0}}})") << QString();
        QTest::newRow("string count accepted") << QStringLiteral(R"({"reacts":{"u1":{"5":"2"}}})") << QStringLiteral("❤️ 2");
        QTest::newRow("null reacts empty") << QStringLiteral(R"({"reacts":null})") << QString();
        QTest::newRow("missing reacts empty") << QStringLiteral(R"({})") << QString();
        QTest::newRow("top three emojis then total") << QStringLiteral(R"({"reacts":{"u1":{"5":5,"3":4,"0":3,"32":2,"2":1}}})")
                                                       << QStringLiteral("❤️👍😆 15");
        QTest::newRow("legacy icon array") << QStringLiteral(R"({"reacts":["/-heart","/-heart"]})") << QStringLiteral("❤️ 2");
    }

void TestSystem::reactionSnapshotShapes() {
        QFETCH(QString, json);
        QFETCH(QString, expected);
        const QJsonObject msg = QJsonDocument::fromJson(json.toUtf8()).object();
        QCOMPARE(Sen::Core::Network::Detail::parseReactionSnapshot(msg), expected);
    }

void TestSystem::phoneAndOwnProfileNormalisation_data() {
        QTest::addColumn<QString>("raw");
        QTest::addColumn<QString>("expected");
        QTest::newRow("country code to leading zero") << QStringLiteral("84912345678") << QStringLiteral("0912345678");
        QTest::newRow("plus form with spaces") << QStringLiteral("+84 912 345 678") << QStringLiteral("0912345678");
        QTest::newRow("local form untouched") << QStringLiteral("0912345678") << QStringLiteral("0912345678");
        QTest::newRow("double-zero after code untouched") << QStringLiteral("840912345678") << QStringLiteral("840912345678");
        QTest::newRow("short number untouched") << QStringLiteral("8412345") << QStringLiteral("8412345");
    }

void TestSystem::phoneAndOwnProfileNormalisation() {
        using namespace Sen::Core::Network::Detail;
        QFETCH(QString, raw);
        QFETCH(QString, expected);
        QCOMPARE(normalizeDisplayPhone(raw), expected);
    }

void TestSystem::ownProfileIsFoundUnderWrappers() {
        using namespace Sen::Core::Network::Detail;
        const QString name = QStringLiteral("Fixture New");
        const QJsonObject inner{{"displayName", name}};
        QCOMPARE(pickOwnProfileObject(QJsonObject{{"profile", inner}}).value("displayName").toString(), name);
        QCOMPARE(pickOwnProfileObject(QJsonObject{{"info", inner}}).value("displayName").toString(), name);
        QCOMPARE(pickOwnProfileObject(QJsonObject{{"user", inner}}).value("displayName").toString(), name);
        QCOMPARE(pickOwnProfileObject(QJsonObject{{"displayName", name}}).value("displayName").toString(), name);
        QVERIFY(pickOwnProfileObject(QJsonValue(QJsonObject{})).isEmpty());
    }

void TestSystem::muteSnapshotHandlesIndefiniteExpiryAndUnits() {
        using Sen::Core::Network::Detail::parseMuteSnapshot;
        const qint64 now = 1700000000;
        const QJsonObject obj{
            {"systemTime", now * 1000},
            {"chatEntries", QJsonArray{
                QJsonObject{{"id", "u-forever"}, {"muteMode", 2}, {"duration", -1}, {"startTime", now - 100}},
                QJsonObject{{"id", "u-hour"}, {"muteMode", 1}, {"duration", 3600}, {"startTime", now - 60}},
                QJsonObject{{"id", "u-expired"}, {"muteMode", 1}, {"duration", 60}, {"startTime", now - 3600}},
                QJsonObject{{"id", ""}, {"muteMode", 1}, {"duration", -1}},
            }},
            {"groupChatEntries", QJsonArray{
                QJsonObject{{"id", "g-long"}, {"muteMode", 3}, {"duration", 0}, {"startTime", now}},
            }},
        };
        const auto snap = parseMuteSnapshot(obj, now);
        QCOMPARE(snap.muted, (QSet<QString>{"u-forever", "u-hour", "g-long"}));
        QCOMPARE(snap.until.value("u-forever"), qint64(0));
        QCOMPARE(snap.until.value("u-hour"), (now - 60 + 3600) * 1000);
        QCOMPARE(snap.until.value("g-long"), qint64(0));
        QVERIFY(!snap.muted.contains("u-expired"));

        const auto noClock = parseMuteSnapshot(QJsonObject{{"chatEntries", QJsonArray{
            QJsonObject{{"id", "u-x"}, {"muteMode", 1}, {"duration", -1}}}}}, now);
        QVERIFY(noClock.muted.contains("u-x"));
        QVERIFY(parseMuteSnapshot(QJsonObject{}, now).muted.isEmpty());
    }

void TestSystem::loginReplyClassification() {
        using Step = Sen::Core::Network::ZaloSession::LoginStep;
        using Sen::Core::Network::ZaloSession;
        QCOMPARE(ZaloSession::classifyLoginHttp(429, false), Step::Unavailable);
        QCOMPARE(ZaloSession::classifyLoginHttp(503, false), Step::Unavailable);
        QCOMPARE(ZaloSession::classifyLoginHttp(0, true), Step::Unavailable);
        // Any transport error dominates (proxy/captive portal), so a 400/401
        // with a transport failure is Unavailable, not Failed.
        QCOMPARE(ZaloSession::classifyLoginHttp(400, true), Step::Unavailable);
        QCOMPARE(ZaloSession::classifyLoginHttp(401, true), Step::Unavailable);
        QCOMPARE(ZaloSession::classifyLoginHttp(200, false), Step::Proceed);

        QCOMPARE(ZaloSession::classifyLoginBody(true, false, -1, false), Step::Unavailable);
        QCOMPARE(ZaloSession::classifyLoginBody(false, false, -1, true), Step::Failed);
        QCOMPARE(ZaloSession::classifyLoginBody(false, true, -102, true), Step::Failed);
        QCOMPARE(ZaloSession::classifyLoginBody(false, true, 600, true), Step::Failed);
        QCOMPARE(ZaloSession::classifyLoginBody(false, true, 0, false), Step::Failed);
        QCOMPARE(ZaloSession::classifyLoginBody(false, true, 0, true), Step::Proceed);
    }

void TestSystem::realtimeRejectsUnsafeSocketUrl() {
        using Sen::Core::Network::ZaloSession;
        using Sen::Core::Network::SessionCookieJar;
        QVERIFY(ZaloSession::isSafeRealtimeUrl(QUrl(QStringLiteral("wss://ws.chat.zalo.me/"))));
        QVERIFY(ZaloSession::isSafeRealtimeUrl(QUrl(QStringLiteral("wss://chat.zaloapp.com/"))));
        QVERIFY(!ZaloSession::isSafeRealtimeUrl(QUrl(QStringLiteral("ws://ws.chat.zalo.me/"))));
        QVERIFY(!ZaloSession::isSafeRealtimeUrl(QUrl(QStringLiteral("wss://attacker.example/"))));
        QVERIFY(!ZaloSession::isSafeRealtimeUrl(QUrl(QStringLiteral("wss://zalo.me.attacker.example/"))));
        QVERIFY(!ZaloSession::isSafeRealtimeUrl(QUrl(QStringLiteral("https://ws.chat.zalo.me/"))));
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QByteArray handshake;
        connect(&server, &QTcpServer::newConnection, &server, [&]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [sock, &handshake]() { handshake += sock->readAll(); });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        QNetworkAccessManager nam;
        SessionCookieJar jar;
        ZaloSession session(&nam, &jar);
        const QString url = QStringLiteral("ws://127.0.0.1:%1/ws").arg(server.serverPort());
        session.setLoginInfoForTesting(QJsonObject{
            {"zpw_ws", QJsonArray{url}},
            {"zpw_sek", QStringLiteral("sek-fixture")},
            {"zpw_enk", QStringLiteral("enk-fixture")},
            {"uid", QStringLiteral("111")},
        });
        session.connectRealtime();
        QTest::qWait(500);
        QVERIFY2(handshake.isEmpty(), "session cookie must not be sent to a non-wss/non-Zalo realtime URL");
        session.disconnectRealtime();
    }

void TestSystem::credentialsFileLoadRules() {
        using Sen::Core::Network::ZaloSession;
        using Sen::Core::Network::SessionCookieJar;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto write = [&dir](const QString& name, const QByteArray& body) {
            QFile f(dir.filePath(name));
            if (f.open(QIODevice::WriteOnly)) f.write(body);
            return f.fileName();
        };
        const QByteArray good = R"({"imei":"fixture-imei","userAgent":"fixture-ua",)"
                                R"("cookies":[{"name":"zpsid","value":"fixture-value","domain":"chat.zalo.me","path":"/"}]})";
        QObject context;
        auto load = [&context](const QString& path, SessionCookieJar* jar, QString* imei, QString* ua) {
            bool ok = false;
            bool called = false;
            QString loadedImei;
            QString loadedUa;
            ZaloSession::loadCredentials(path, jar, &context,
                [&](bool success, const QString& loadedI, const QString& loadedU) {
                    ok = success;
                    loadedImei = loadedI;
                    loadedUa = loadedU;
                    called = true;
                });
            Q_ASSERT(called);
            if (imei) *imei = loadedImei;
            if (ua) *ua = loadedUa;
            return ok;
        };
        QString imei;
        QString ua;
        {
            SessionCookieJar jar;
            QVERIFY(load(write("good.json", good), &jar, &imei, &ua));
            QCOMPARE(imei, QString("fixture-imei"));
            QCOMPARE(ua, QString("fixture-ua"));
            QCOMPARE(jar.cookiesForUrl(QUrl("https://chat.zalo.me/")).size(), 1);
        }
        {
            SessionCookieJar jar;
            QVERIFY(!load(write("truncated.json", good.left(good.size() - 9)), &jar, &imei, &ua));
        }
        {
            SessionCookieJar jar;
            QVERIFY(!load(write("no-imei.json", R"({"cookies":[{"name":"a","value":"b"}]})"), &jar, &imei, &ua));
        }
        {
            SessionCookieJar jar;
            QVERIFY(!load(write("no-cookies.json", R"({"imei":"fixture-imei","cookies":[]})"), &jar, &imei, &ua));
        }
        {
            SessionCookieJar jar;
            QVERIFY(!load(dir.filePath("missing.json"), &jar, &imei, &ua));
        }
    }

void TestSystem::credentialsSaveNeverDowngrades() {
        using Sen::Core::Platform::SecretStore;
        using Sen::Core::Network::SessionCookieJar;
        using Sen::Core::Network::ZaloSession;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QNetworkAccessManager nam;
        SessionCookieJar jar;
        QNetworkCookie cookie("zpsid", "fixture-value");
        cookie.setDomain(".zalo.me");
        cookie.setPath("/");
        jar.insertCookie(cookie);
        ZaloSession session(&nam, &jar);
        session.login("fixture-imei", "fixture-ua", "en");

        const QString encryptedPath = dir.filePath("encrypted.json");
        const QByteArray encryptedBody = QByteArray("enc:v1:") + "stored-ciphertext";
        {
            QFile f(encryptedPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(encryptedBody);
        }

        const QString sessionKeyPath = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                           .filePath(QStringLiteral("session.key"));
        QFile existingKey(sessionKeyPath);
        const bool hadKey = existingKey.exists() && existingKey.open(QIODevice::ReadOnly);
        const QByteArray savedKey = hadKey ? existingKey.readAll() : QByteArray();
        existingKey.close();
        QFile::remove(sessionKeyPath);
        SecretStore::clearCacheForTesting();
        auto cleanup = qScopeGuard([sessionKeyPath, hadKey, savedKey] {
            QFile::remove(sessionKeyPath);
            if (hadKey && !savedKey.isEmpty()) {
                QFile restore(sessionKeyPath);
                if (restore.open(QIODevice::WriteOnly)) {
                    restore.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
                    restore.write(savedKey);
                }
            }
            SecretStore::setBackendForTesting({}, {});
            SecretStore::clearCacheForTesting();
        });
        int writes = 0;
        SecretStore::setBackendForTesting(
            [](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Unavailable, {}};
            },
            [&writes](const QString&, const QByteArray&, const QString&, int) {
                ++writes;
                return true;
            });

        QObject context;
        bool saveDone = false;
        bool saveOk = true;
        auto startSave = [&](const QString& path) {
            saveDone = false;
            saveOk = true;
            session.saveCredentials(path, &context, [&](bool ok) {
                saveOk = ok;
                saveDone = true;
            });
        };
        auto waitSave = [&]() { return QTest::qWaitFor([&]() { return saveDone; }, 5000); };
        startSave(encryptedPath);
        QVERIFY(waitSave());
        QVERIFY(saveOk);
        {
            QFile existing(encryptedPath);
            QVERIFY(existing.open(QIODevice::ReadOnly));
            const QByteArray body = existing.readAll();
            QVERIFY(body.startsWith("enc:v1:"));
            QVERIFY(body != encryptedBody);
        }
        QCOMPARE(writes, 0);

        const QString plainPath = dir.filePath("plain.json");
        startSave(plainPath);
        QVERIFY(waitSave());
        QVERIFY(saveOk);
        QFile plainFile(plainPath);
        QVERIFY(plainFile.open(QIODevice::ReadOnly));
        const QByteArray plainBody = plainFile.readAll();
        QVERIFY(plainBody.startsWith("enc:v1:"));
        QFile keyFile(sessionKeyPath);
        QVERIFY(keyFile.open(QIODevice::ReadOnly));
        QCOMPARE(keyFile.size(), qint64(32));
        const auto groupOther = QFileDevice::ReadGroup | QFileDevice::WriteGroup
                                | QFileDevice::ReadOther | QFileDevice::WriteOther;
        QCOMPARE(keyFile.permissions() & groupOther, QFileDevice::Permissions());
    }

void TestSystem::testNetworkChaosAndMalformedJsonFuzzing() {
        ZaloClient client;
        auto* session = client.apiClient()->session();

        session->injectWsBinaryForTesting(QByteArray());
        session->injectWsBinaryForTesting(QByteArray("\x01"));
        session->injectWsBinaryForTesting(QByteArray("\x01\x02\x03"));

        QByteArray malformedFrame("\x01\xf5\x01\x00{invalid-json-payload-broken", 32);
        session->injectWsBinaryForTesting(malformedFrame);

        QJsonArray fuzzedBatch;
        fuzzedBatch.append(QJsonObject{{"msgId", QJsonValue::Null}, {"cliMsgId", QJsonValue::Null}, {"content", QJsonValue::Null}});
        fuzzedBatch.append(QJsonObject{{"msgId", 12345}, {"cliMsgId", 67890}, {"uidFrom", 999}, {"content", QJsonArray{1, 2, 3}}});
        fuzzedBatch.append(QJsonObject{{"randomField", "chaos"}});
        fuzzedBatch.append(QJsonObject{{"msgId", "999999"}, {"cliMsgId", "c-chaos"}, {"ts", "invalid-ts-number"}, {"content", "safe text"}});

        emit session->messagesReceived(fuzzedBatch, false, false);
        QVERIFY(client.conversationModel() != nullptr);

        QJsonArray outOfOrderBatch;
        const qint64 tNow = 1700000000000LL;
        outOfOrderBatch.append(QJsonObject{{"msgId", "801"}, {"cliMsgId", "c-801"}, {"uidFrom", "u-chaos"}, {"idTo", "u-me"},
                                           {"msgType", "webchat"}, {"content", "Message 2 (newer)"}, {"ts", QString::number(tNow + 2000)}});
        outOfOrderBatch.append(QJsonObject{{"msgId", "800"}, {"cliMsgId", "c-800"}, {"uidFrom", "u-chaos"}, {"idTo", "u-me"},
                                           {"msgType", "webchat"}, {"content", "Message 1 (older)"}, {"ts", QString::number(tNow + 1000)}});
        emit session->messagesReceived(outOfOrderBatch, false, false);

        client.selectConversation("u-chaos", "Chaos Peer", "");
        QCOMPARE(client.messageModel()->rowCount(), 2);
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString(), QString("800"));
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(1), MessageModel::IdRole).toString(), QString("801"));

        QJsonArray duplicateBatch;
        duplicateBatch.append(QJsonObject{{"msgId", "801"}, {"cliMsgId", "c-801"}, {"uidFrom", "u-chaos"}, {"idTo", "u-me"},
                                          {"msgType", "webchat"}, {"content", "Message 2 (duplicate replay)"}, {"ts", QString::number(tNow + 2000)}});
        emit session->messagesReceived(duplicateBatch, false, false);
        QCOMPARE(client.messageModel()->rowCount(), 2);
    }

void TestSystem::testLogoutRemovesPrivateStateAndSettingsFileIsPrivate() {
        const QString owner = QStringLiteral("u-logout-private");
        const QString peer = QStringLiteral("u-logout-peer");
        const QString draftKey = QStringLiteral("drafts/") + owner;
        const QString draftConvKey = draftKey + QStringLiteral("/") + peer;
        const QString laterKey = QStringLiteral("replyLater/") + owner;
        QSettings cleanup;
        cleanup.remove(draftKey);
        cleanup.remove(laterKey);
        cleanup.remove(QStringLiteral("replyLater/anon"));
        cleanup.sync();
        {
            ZaloClient client;
            client.setLoggedInForTesting(true);
            client.setMyUidForTesting(owner);
            emit client.userProfileChanged();
            client.setUserForTesting(peer, QStringLiteral("Fixture Logout Peer"), QString());
            emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
                {"msgId", "99201"}, {"cliMsgId", "99201"}, {"uidFrom", peer}, {"idTo", owner},
                {"msgType", "webchat"}, {"content", QStringLiteral("fixture reply later private")},
                {"ts", QString::number(QDateTime::currentMSecsSinceEpoch())}}}, false, true);
            client.selectConversation(peer, QStringLiteral("Fixture Logout Peer"), QString());
            QVERIFY(client.saveReplyLater(QStringLiteral("99201")));
            client.setDraft(peer, QStringLiteral("fixture private draft"));
            QSettings settings;
            settings.setValue(QStringLiteral("replyLater/anon"), QStringLiteral("fixture anon stale"));
            settings.sync();
            QVERIFY(settings.contains(draftConvKey));
            QVERIFY(settings.contains(laterKey));

            client.logout();

            QSettings after;
            QVERIFY2(!after.contains(draftConvKey), "explicit logout must delete drafts for the user");
            QVERIFY2(!after.contains(laterKey), "explicit logout must delete Reply Later for the user");
            QVERIFY2(!after.contains(QStringLiteral("replyLater/anon")),
                     "explicit logout must delete the anonymous Reply Later bucket");
            QVERIFY2(client.replyLater().isEmpty(), "logged-out Reply Later must be empty");
        }
        {
            QSettings settings;
            settings.setValue(draftConvKey, QStringLiteral("fixture expiry draft"));
            settings.setValue(laterKey, QStringLiteral("fixture expiry reply later"));
            settings.sync();
            ZaloClient client;
            client.setLoggedInForTesting(true);
            client.setMyUidForTesting(owner);
            client.apiClient()->forgetSession(false);
            QSettings after;
            QVERIFY2(after.contains(draftConvKey), "session expiry must keep drafts");
            QVERIFY2(after.contains(laterKey), "session expiry must keep Reply Later");
        }
        cleanup.remove(draftKey);
        cleanup.remove(laterKey);
        cleanup.remove(QStringLiteral("replyLater/anon"));
        cleanup.sync();

        QTemporaryDir configHome;
        QVERIFY(configHome.isValid());
        const QString senPath = QCoreApplication::applicationDirPath() + QStringLiteral("/sen");
        QVERIFY2(QFileInfo::exists(senPath), qPrintable(senPath));
        const mode_t oldUmask = ::umask(022);
        auto restoreUmask = qScopeGuard([oldUmask]() { ::umask(oldUmask); });
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), configHome.filePath(QStringLiteral("config")));
        env.insert(QStringLiteral("XDG_DATA_HOME"), configHome.filePath(QStringLiteral("data")));
        env.insert(QStringLiteral("XDG_CACHE_HOME"), configHome.filePath(QStringLiteral("cache")));
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        process.setProcessEnvironment(env);
        process.start(senPath, {QStringLiteral("--version")});
        QVERIFY2(process.waitForFinished(15000), "sen --version should exit promptly");
        QCOMPARE(process.exitCode(), 0);
        const QString settingsPath = configHome.filePath(QStringLiteral("config/Sen/Sen.conf"));
        QVERIFY2(QFile::exists(settingsPath), qPrintable(settingsPath));
        struct stat st {};
        QCOMPARE(::stat(settingsPath.toUtf8().constData(), &st), 0);
        QCOMPARE(int(st.st_mode & 0777), 0600);
    }

void TestSystem::testAuthenticUserAccountSessionAndResponsiveLayout() {
        ZaloClient client;

        client.logout();
        QCOMPARE(client.isLoggedIn(), false);
        QCOMPARE(client.currentUserName(), QString(""));
        QCOMPARE(client.conversationModel()->rowCount(), 0);
        QCOMPARE(client.messageModel()->rowCount(), 0);

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto makeConv = [&](const QString& id, const QString& name, bool pinned, qint64 ts, bool group, int members) {
            ConversationItem item;
            item.id = id;
            item.name = name;
            item.isPinned = pinned;
            item.lastTs = ts;
            item.isGroup = group;
            item.memberCount = members;
            item.lastMessage = "test";
            return item;
        };
        auto* convModel = client.conversationModel();
        convModel->setCategoryFilter("");
        convModel->upsertConversation(makeConv("u-old", "Fixture Old", false, now - 3600000, false, 0));
        convModel->upsertConversation(makeConv("u-new", "Fixture New", false, now - 60000, false, 0));
        convModel->upsertConversation(makeConv("g-pin", "Fixture Group", true, now - 86400000, true, 12));
        QCOMPARE(convModel->rowCount(), 3);
        QCOMPARE(convModel->data(convModel->index(0), ConversationModel::IdRole).toString(), QString("g-pin"));
        QCOMPARE(convModel->data(convModel->index(1), ConversationModel::IdRole).toString(), QString("u-new"));
        QCOMPARE(convModel->data(convModel->index(2), ConversationModel::IdRole).toString(), QString("u-old"));

        convModel->recordMessage("u-old", "hi", "", now, true);
        QCOMPARE(convModel->data(convModel->index(1), ConversationModel::IdRole).toString(), QString("u-old"));
        QCOMPARE(convModel->totalUnreadCount(), 1);
        convModel->setCategoryFilter("unread");
        QCOMPARE(convModel->rowCount(), 1);
        convModel->setCategoryFilter("");

        MessageItem m1; m1.id = "2"; m1.ts = now; m1.text = "second";
        MessageItem m2; m2.id = "1"; m2.ts = now - 1000; m2.text = "first";
        client.selectConversation("u-new", "Fixture New", "");
        client.messageModel()->mergeMessages("u-new", {m1, m2, m1});
        QCOMPARE(client.messageModel()->rowCount(), 2);
        QCOMPARE(client.messageModel()->data(client.messageModel()->index(0), MessageModel::TextRole).toString(), QString("first"));

        auto* msgModel = client.messageModel();
        msgModel->setReaction("u-new", "1", QString::fromUtf8("❤️👍 2"));
        QCOMPARE(msgModel->data(msgModel->index(0), MessageModel::ReactionRole).toString(), QString::fromUtf8("❤️👍 2"));
        MessageItem mine; mine.id = "3"; mine.ts = now + 1000; mine.text = "mine"; mine.isMine = true; mine.status = "sent";
        msgModel->mergeMessages("u-new", {mine});
        msgModel->markSeenUpTo("u-new", "3");
        QCOMPARE(msgModel->data(msgModel->index(2), MessageModel::StatusRole).toString(), QString("seen"));
        msgModel->markRecalled("u-new", "2", "recalled");
        QCOMPARE(msgModel->data(msgModel->index(1), MessageModel::IsRecalledRole).toBool(), true);
        QCOMPARE(msgModel->data(msgModel->index(1), MessageModel::TextRole).toString(), QString("recalled"));

        convModel->setTyping("u-old", true);
        convModel->setTag("g-pin", "Fixture Tag", "#2563EB");
        convModel->setOnlineIds({"u-new"});
        QCOMPARE(convModel->data(convModel->index(0), ConversationModel::TagRole).toString(), QString("Fixture Tag"));

        ContactItem invite; invite.id = "inv-1"; invite.name = "Fixture Request"; invite.category = "invites";
        invite.subtitle = "hello";
        ContactItem friendItem; friendItem.id = "f-1"; friendItem.name = "Fixture Friend";
        client.contactModel()->setContacts({invite, friendItem});
        QCOMPARE(client.contactModel()->inviteCount(), 1);
        QCOMPARE(client.contactModel()->friendCount(), 1);

        client.setLoggedInForTesting(true);
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        QQmlApplicationEngine engine;
        engine.addImageProvider("avatar", new AvatarImageProvider);
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        engine.rootContext()->setContextProperty("zaloClient", &client);
        engine.rootContext()->setContextProperty("themeManager", &themeMgr);
        engine.rootContext()->setContextProperty("trayController", &trayCtrl);
        loadMainWindow(engine);
        auto window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);

        std::function<int(QQuickItem*)> countItems = [&](QQuickItem* item) {
            int n = 1;
            for (QQuickItem* c : item->childItems()) n += countItems(c);
            return n;
        };
        auto itemCount = [&]() { return countItems(window->contentItem()); };
        {
            QQmlComponent probe(&engine);
            probe.setData("import QtQuick\nimport Sen\nQtObject { property var c: ZaloClient }", QUrl());
            std::unique_ptr<QObject> o(probe.create());
            QVERIFY2(o, qPrintable(probe.errorString()));
            QCOMPARE(o->property("c").value<QObject*>(), static_cast<QObject*>(&client));
        }
        const int closedItems = itemCount();
        client.setShowSettingsModal(true);
        QTest::qWait(100);
        const int openItems = itemCount();
        client.setShowSettingsModal(false);
        QTest::qWait(100);
        QVERIFY2(openItems > closedItems + 50, "settings must be created on open");
        QVERIFY2(itemCount() < openItems, "settings must be destroyed on close");

        QCOMPARE(client.showConversationInfo(), false);
        QCOMPARE(window->findChild<QQuickItem*>("conversationInfoPanel"), nullptr);
        client.setShowConversationInfo(true);
        QTest::qWait(100);
        QVERIFY(window->findChild<QQuickItem*>("conversationInfoPanel") != nullptr);
        client.setShowConversationInfo(false);
        QTest::qWait(350);
        QCOMPARE(window->findChild<QQuickItem*>("conversationInfoPanel"), nullptr);

        const QList<QSize> sizes{{1920, 1080}, {960, 1080}, {1280, 720}, {640, 480}, {480, 540}};
        for (const QSize& size : sizes) {
            window->resize(size);
            QTest::qWait(250);
            QCOMPARE(window->size(), size);
            window->grabWindow().save(QString("/workspace/build/test_chat_%1x%2.png").arg(size.width()).arg(size.height()));
        }

        client.setShowConversationInfo(true);
        for (const QSize& size : sizes) {
            window->resize(size);
            QTest::qWait(250);
            auto* panel = window->findChild<QQuickItem*>("conversationInfoPanel");
            auto* list = window->findChild<QQuickItem*>("messageList");
            QVERIFY(panel != nullptr && list != nullptr);
            const QString where = QStringLiteral("%1x%2 panel %3 list %4 visible %5")
                                      .arg(size.width()).arg(size.height()).arg(panel->width()).arg(list->width())
                                      .arg(list->isVisible());
            QVERIFY2(panel->width() <= 280.5, qPrintable(where));
            QVERIFY2(list->isVisible() && list->width() > 200, qPrintable(where));
            window->grabWindow().save(QString("/workspace/build/test_chat_info_%1x%2.png").arg(size.width()).arg(size.height()));
        }
        client.setShowConversationInfo(false);

        window->resize(1280, 720);
        client.setCurrentNavigationTab("contacts");
        QTest::qWait(200);
        window->grabWindow().save("/workspace/build/test_contacts_tab.png");
        client.contactModel()->setCategoryFilter("invites");
        QTest::qWait(200);
        window->grabWindow().save("/workspace/build/test_contacts_invites.png");
        client.contactModel()->setCategoryFilter("friends");

        client.setCurrentNavigationTab("messages");
        auto accountMenu = window->findChild<QObject*>("accountMenu");
        if (accountMenu) {
            QMetaObject::invokeMethod(accountMenu, "open");
            QTest::qWait(200);
            window->grabWindow().save("/workspace/build/test_settings_popup.png");
            QMetaObject::invokeMethod(accountMenu, "close");
        }
        QCOMPARE(client.showLabelFolders(), false);
        client.labels()->applyServer(QJsonObject{{"version", 1}, {"labelData", QJsonArray{
            QJsonObject{{"id", 1}, {"text", "Công việc"}, {"color", "#D91B1B"}, {"offset", 0}, {"conversations", QJsonArray{}}},
            QJsonObject{{"id", 2}, {"text", "Gia đình"}, {"color", "#4BC377"}, {"offset", 1}, {"conversations", QJsonArray{}}},
            QJsonObject{{"id", 3}, {"text", "Bạn bè"}, {"color", "#2F80ED"}, {"offset", 2}, {"conversations", QJsonArray{}}}}}});
        client.setShowLabelFolders(true);
        QCOMPARE(client.showLabelFolders(), true);
        QTest::qWait(150);
        window->grabWindow().save("/workspace/build/test_rail_label_folders.png");
        client.setShowLabelFolders(false);

        client.setAppLanguage("en");
        QCOMPARE(client.appLanguage(), QString("en"));
        QTest::qWait(150);
        window->grabWindow().save("/workspace/build/test_chat_english.png");
        client.setAppLanguage("vi");
        QCOMPARE(client.appLanguage(), QString("vi"));

        client.setCurrentNavigationTab("messages");
        themeMgr.setThemeMode(0);
        QTest::qWait(200);
        window->grabWindow().save("/workspace/build/test_chat_light.png");
        themeMgr.setThemeMode(1);
        QTest::qWait(200);
        window->grabWindow().save("/workspace/build/test_chat_dark.png");

        auto chatArea = window->findChild<QQuickItem*>("chatArea");
        if (chatArea) {
            QCOMPARE(chatArea->property("isFormattingActive").toBool(), false);
            QCOMPARE(chatArea->property("isEditorExpanded").toBool(), false);

            chatArea->setProperty("isFormattingActive", true);
            QTest::qWait(200);
            QCOMPARE(chatArea->property("isFormattingActive").toBool(), true);
            QTest::qWait(150);
            auto formatBar = window->findChild<QQuickItem*>("formatToolbar");
            QVERIFY(formatBar != nullptr);
            QVERIFY2(formatBar->height() >= 30, qPrintable(QString::number(formatBar->height())));
            auto composer = window->findChild<QQuickItem*>("composerBox");
            QVERIFY(composer != nullptr);
            QVERIFY2(composer->height() >= 44 + 34 + 3 * 18 + 16, qPrintable(QString::number(composer->height())));
            window->grabWindow().save("/workspace/build/test_chat_rtf_toolbar.png");

            chatArea->setProperty("isEditorExpanded", true);
            QTest::qWait(200);
            QCOMPARE(chatArea->property("isEditorExpanded").toBool(), true);
            window->grabWindow().save("/workspace/build/test_chat_expanded_editor.png");

            chatArea->setProperty("isEditorExpanded", false);
            chatArea->setProperty("isFormattingActive", false);
            QTest::qWait(100);

            themeMgr.setThemeMode(0);
            const QString peer = client.currentConversationId();
            const QString nowTs = QString::number(QDateTime::currentMSecsSinceEpoch());
            QJsonObject q{{"msgId", "8801"}, {"cliMsgId", "21"}, {"uidFrom", peer}, {"idTo", "0"}, {"msgType", "webchat"},
                          {"content", QString::fromUtf8("Tin nhắn có trích dẫn")}, {"ts", nowTs},
                          {"quote", QJsonObject{{"ownerId", "u-other"}, {"globalMsgId", 1}, {"fromD", "Fixture A"},
                                                {"msg", QString::fromUtf8("Nội dung gốc được trích dẫn")}}}};
            emit client.apiClient()->session()->messagesReceived(QJsonArray{q}, false, false);
            client.setReplyTarget("8801");
            QVERIFY(client.scheduleMessage(QString::fromUtf8("Tin hẹn giờ"), QDateTime::currentMSecsSinceEpoch() + 3600000));
            QMetaObject::invokeMethod(chatArea, "openSearch");
            QTest::qWait(250);
            window->grabWindow().save("/workspace/build/test_chat_reply_schedule.png");
            QMetaObject::invokeMethod(chatArea, "closeSearch");
            client.clearReplyTarget();
            for (const QVariant& v : client.scheduledMessages()) client.cancelScheduledMessage(v.toMap().value("id").toString());
            QTest::qWait(100);
        }

        auto* calls = client.calls();
        QSignalSpy incomingSpy(calls, &Sen::Core::Call::CallBridge::incomingCall);
        calls->injectUiLineForTesting(R"({"type":"state","phase":"incoming","name":"Fixture Caller","avatar":"","text":"","since":0})");
        QCOMPARE(calls->phase(), QString("incoming"));
        QCOMPARE(calls->canAnswer(), true);
        QCOMPARE(incomingSpy.count(), 1);
        QTest::qWait(200);
        window->grabWindow().save("/workspace/build/test_call_incoming.png");
        const qint64 since = QDateTime::currentMSecsSinceEpoch() - 65000;
        calls->injectUiLineForTesting(QStringLiteral(R"({"type":"state","phase":"connected","name":"Fixture Caller","since":%1,"peerMuted":true})")
                                          .arg(since).toUtf8());
        QCOMPARE(calls->phase(), QString("connected"));
        QCOMPARE(calls->peerMuted(), true);
        QTest::qWait(1200);
        window->grabWindow().save("/workspace/build/test_call_connected.png");
        calls->injectUiLineForTesting(R"({"type":"close","text":""})");
        QCOMPARE(calls->phase(), QString("ended"));
        calls->hangup();
        QCOMPARE(calls->phase(), QString(""));

        client.setLoggedInForTesting(false);
        client.logout();
        QTest::qWait(200);
        window->grabWindow().save("/workspace/build/test_qr_view.png");
    }

