#include "test_system.h"

void TestSystem::testMessageSchedulerSplit() {
        using Sen::Core::Network::MessageScheduler;
        MessageScheduler scheduler;
        bool ready = false;
        QStringList sent;
        std::function<void(bool, const QString&)> pendingDone;
        scheduler.setReadyCheck([&ready]() { return ready; });
        scheduler.setSender([&](const QString& convId, bool, const QString& text, std::function<void(bool, const QString&)> done) {
            sent << convId + ":" + text;
            pendingDone = done;
        });
        QString error;
        QVERIFY(!scheduler.schedule("c1", false, "x", QDateTime::currentMSecsSinceEpoch() + 1000, &error));
        QCOMPARE(error, QString("past"));
        const qint64 at = QDateTime::currentMSecsSinceEpoch() + 3600000;
        QVERIFY(scheduler.schedule("c1", false, "hẹn", at));
        QCOMPARE(scheduler.entriesFor("c1").size(), 1);
        scheduler.runDue(at + 1);
        QVERIFY(sent.isEmpty());
        ready = true;
        scheduler.runDue(at - 1000);
        QVERIFY(sent.isEmpty());
        scheduler.runDue(at + 1);
        QCOMPARE(sent, QStringList({QString::fromUtf8("c1:hẹn")}));
        QSignalSpy failed(&scheduler, &MessageScheduler::sendFailed);
        pendingDone(false, "mạng lỗi");
        QCOMPARE(failed.count(), 1);
        QCOMPARE(scheduler.entriesFor("c1").first().toMap().value("state").toString(), QString("failed"));
        scheduler.cancel(scheduler.entriesFor("c1").first().toMap().value("id").toString());
        QCOMPARE(scheduler.entriesFor("c1").size(), 0);
    }

void TestSystem::testMessageSchedulerSendingTimeout() {
        using Sen::Core::Network::MessageScheduler;
        using Sen::Core::Platform::SecretStore;
        const QString uid = "u-sched-timeout";
        const qint64 at = QDateTime::currentMSecsSinceEpoch() + 3600000;
        QSettings settings;
        settings.remove(QStringLiteral("scheduler/") + uid);
        SecretStore::clearCacheForTesting();
        const QByteArray key(32, 'T');
        SecretStore::setBackendForTesting(
            [key](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Found, key};
            },
            {});
        int sends = 0;
        {
            MessageScheduler scheduler;
            scheduler.setAccount(uid);
            scheduler.setReadyCheck([] { return true; });
            scheduler.setSender([&](const QString&, bool, const QString&, std::function<void(bool, const QString&)>) { ++sends; });
            QVERIFY(scheduler.schedule("c1", false, "later", at));
            QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                settings.sync();
                return settings.value(QStringLiteral("scheduler/") + uid).toString().startsWith(QStringLiteral("enc:v1:"));
            }()), 2000);
            scheduler.runDue(at + 1);
            QCOMPARE(sends, 1);
            QCOMPARE(scheduler.entriesFor("c1").first().toMap().value("state").toString(), QString("sending"));
        }
        {
            MessageScheduler reloaded;
            reloaded.setAccount(uid);
            reloaded.setSender([&](const QString&, bool, const QString&, std::function<void(bool, const QString&)>) { ++sends; });
            QTRY_COMPARE(reloaded.entriesFor("c1").size(), 1);
            QCOMPARE(reloaded.entriesFor("c1").first().toMap().value("state").toString(), QString("sending"));
            reloaded.runDue(QDateTime::currentMSecsSinceEpoch() + 61000);
            QCOMPARE(reloaded.entriesFor("c1").first().toMap().value("state").toString(), QString("failed"));
            QCOMPARE(sends, 1);
            reloaded.clear();
        }
        settings.remove(QStringLiteral("scheduler/") + uid);
        SecretStore::setBackendForTesting({}, {});
        SecretStore::clearCacheForTesting();
    }

void TestSystem::testMessageSchedulerOverdueBatchSequencing() {
        using Sen::Core::Network::MessageScheduler;
        const QString uid = QStringLiteral("u-sched-batch");
        QSettings settings;
        settings.remove(QStringLiteral("scheduler/") + uid);
        MessageScheduler scheduler;
        scheduler.setAccount(uid);
        scheduler.setReadyCheck([] { return true; });
        QStringList sent;
        std::function<void(bool, const QString&)> pendingDone;
        scheduler.setSender([&](const QString& convId, bool, const QString& text,
                                std::function<void(bool, const QString&)> done) {
            sent << convId + QLatin1Char(':') + text;
            pendingDone = std::move(done);
        });
        const qint64 base = QDateTime::currentMSecsSinceEpoch() + 600000;
        QVERIFY(scheduler.schedule(QStringLiteral("c1"), false, QStringLiteral("third"), base + 2000));
        QVERIFY(scheduler.schedule(QStringLiteral("c2"), false, QStringLiteral("first"), base));
        QVERIFY(scheduler.schedule(QStringLiteral("c1"), false, QStringLiteral("second"), base + 1000));
        const qint64 wake = base + 5000;
        scheduler.runDue(wake);
        QCOMPARE(sent, QStringList{QStringLiteral("c2:first")});
        scheduler.runDue(wake);
        QCOMPARE(sent.size(), 1);
        QVERIFY(pendingDone);
        pendingDone(true, QString());
        pendingDone = {};
        scheduler.runDue(wake);
        QCOMPARE(sent, (QStringList{QStringLiteral("c2:first"), QStringLiteral("c1:second")}));
        QVERIFY(pendingDone);
        pendingDone(true, QString());
        pendingDone = {};
        scheduler.runDue(wake);
        QCOMPARE(sent, (QStringList{QStringLiteral("c2:first"), QStringLiteral("c1:second"),
                                    QStringLiteral("c1:third")}));
        QVERIFY(pendingDone);
        pendingDone(true, QString());
        QCOMPARE(scheduler.entriesFor(QStringLiteral("c1")).size(), 0);
        QCOMPARE(scheduler.entriesFor(QStringLiteral("c2")).size(), 0);
        settings.remove(QStringLiteral("scheduler/") + uid);
    }

void TestSystem::testMessageSchedulerEncryptsPayloadAndMigratesPlaintext() {
        using Sen::Core::Network::MessageScheduler;
        using Sen::Core::Platform::SecretStore;
        const QString uid = QStringLiteral("u-sched-enc");
        const QString secret = QStringLiteral("private scheduled body 42");
        QSettings settings;
        settings.remove(QStringLiteral("scheduler/") + uid);
        SecretStore::clearCacheForTesting();
        const QByteArray key(32, 'E');
        SecretStore::setBackendForTesting(
            [key](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Found, key};
            },
            {});
        const qint64 at = QDateTime::currentMSecsSinceEpoch() + 600000;
        {
            MessageScheduler scheduler;
            scheduler.setAccount(uid);
            QVERIFY(scheduler.schedule(QStringLiteral("c-secret"), false, secret, at));
            QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                settings.sync();
                return settings.value(QStringLiteral("scheduler/") + uid).toString().startsWith(QStringLiteral("enc:v1:"));
            }()), 2000);
            settings.sync();
            const QString stored = settings.value(QStringLiteral("scheduler/") + uid).toString();
            QVERIFY(stored.startsWith(QStringLiteral("enc:v1:")));
            QVERIFY(!stored.contains(secret));
            QFile conf(settings.fileName());
            if (conf.open(QIODevice::ReadOnly)) {
                const QByteArray bytes = conf.readAll();
                QVERIFY(!bytes.contains(secret.toUtf8()));
            }
        }
        {
            MessageScheduler reloaded;
            reloaded.setAccount(uid);
            QTRY_COMPARE(reloaded.entriesFor(QStringLiteral("c-secret")).size(), 1);
            QCOMPARE(reloaded.entriesFor(QStringLiteral("c-secret")).first().toMap().value(QStringLiteral("text")).toString(),
                     secret);
            reloaded.clear();
        }
        // Older plaintext entries are encrypted in place on load.
        const QByteArray legacy = QJsonDocument(QJsonArray{QJsonObject{
            {QStringLiteral("id"), QStringLiteral("legacy-1")},
            {QStringLiteral("convId"), QStringLiteral("c-legacy")},
            {QStringLiteral("isGroup"), false},
            {QStringLiteral("text"), QStringLiteral("legacy secret")},
            {QStringLiteral("sendAt"), at},
            {QStringLiteral("state"), QStringLiteral("pending")}}}).toJson(QJsonDocument::Compact);
        settings.setValue(QStringLiteral("scheduler/") + uid, QString::fromUtf8(legacy));
        settings.sync();
        MessageScheduler migrated;
        migrated.setAccount(uid);
        QTRY_COMPARE(migrated.entriesFor(QStringLiteral("c-legacy")).size(), 1);
        settings.sync();
        const QString stored = settings.value(QStringLiteral("scheduler/") + uid).toString();
        QVERIFY(stored.startsWith(QStringLiteral("enc:v1:")));
        QVERIFY(!stored.contains(QStringLiteral("legacy secret")));
        QCOMPARE(migrated.entriesFor(QStringLiteral("c-legacy")).first().toMap().value(QStringLiteral("text")).toString(),
                 QStringLiteral("legacy secret"));
        migrated.clear();
        settings.remove(QStringLiteral("scheduler/") + uid);
        SecretStore::setBackendForTesting({}, {});
        SecretStore::clearCacheForTesting();
    }

void TestSystem::testMessageSchedulerUnavailableKeyDoesNotOverwrite() {
        using Sen::Core::Network::MessageScheduler;
        using Sen::Core::Platform::SecretStore;
        const QString uid = QStringLiteral("u-sched-unavailable");
        QSettings settings;
        settings.remove(QStringLiteral("scheduler/") + uid);
        const QString fallbackKey = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                        .filePath(QStringLiteral("scheduler.key"));
        QFile::remove(fallbackKey);
        SecretStore::clearCacheForTesting();

        QByteArray originalKey;
        int writes = 0;
        SecretStore::setBackendForTesting(
            [](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Missing, {}};
            },
            [&](const QString&, const QByteArray& value, const QString&, int) {
                ++writes;
                originalKey = value;
                return true;
            });

        const qint64 at = QDateTime::currentMSecsSinceEpoch() + 3600000;
        {
            MessageScheduler seed;
            seed.setAccount(uid);
            QVERIFY(seed.schedule(QStringLiteral("c-old"), false, QStringLiteral("old scheduled"), at));
            QTRY_COMPARE(writes, 1);
            QCOMPARE(originalKey.size(), 32);
            QTRY_VERIFY(settings.value(QStringLiteral("scheduler/") + uid).toString()
                            .startsWith(QStringLiteral("enc:v1:")));
        }
        settings.sync();
        const QString before = settings.value(QStringLiteral("scheduler/") + uid).toString();
        QVERIFY(before.startsWith(QStringLiteral("enc:v1:")));

        SecretStore::clearCacheForTesting();
        int reads = 0;
        int lockedWrites = 0;
        SecretStore::setBackendForTesting(
            [&reads](const QString&, const QString&, int) {
                ++reads;
                return SecretStore::ReadResult{SecretStore::ReadStatus::Unavailable, {}};
            },
            [&lockedWrites](const QString&, const QByteArray&, const QString&, int) {
                ++lockedWrites;
                return true;
            });

        MessageScheduler locked;
        locked.setAccount(uid);
        QTRY_COMPARE(reads, 1);
        QTest::qWait(100);
        QCOMPARE(locked.entriesFor(QStringLiteral("c-old")).size(), 0);
        QCOMPARE(settings.value(QStringLiteral("scheduler/") + uid).toString(), before);
        QCOMPARE(lockedWrites, 0);

        QVERIFY(locked.schedule(QStringLiteral("c-new"), false, QStringLiteral("new while locked"), at + 1000));
        QTRY_VERIFY(reads >= 2);
        QTest::qWait(100);
        QCOMPARE(settings.value(QStringLiteral("scheduler/") + uid).toString(), before);
        QCOMPARE(lockedWrites, 0);

        SecretStore::setBackendForTesting(
            [originalKey](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Found, originalKey};
            },
            {});
        QVERIFY(locked.schedule(QStringLiteral("c-new2"), false, QStringLiteral("after recovery"), at + 2000));
        QTRY_COMPARE(locked.entriesFor(QStringLiteral("c-old")).size(), 1);
        QCOMPARE(locked.entriesFor(QStringLiteral("c-new")).size(), 1);
        QCOMPARE(locked.entriesFor(QStringLiteral("c-new2")).size(), 1);
        QVERIFY(settings.value(QStringLiteral("scheduler/") + uid).toString().startsWith(QStringLiteral("enc:v1:")));

        locked.clear();
        settings.remove(QStringLiteral("scheduler/") + uid);
        SecretStore::setBackendForTesting({}, {});
        SecretStore::clearCacheForTesting();
    }

void TestSystem::testSecretStoreAsyncTimeoutAndCache() {
        using Sen::Core::Platform::SecretStore;
        SecretStore::clearCacheForTesting();

        QSemaphore backendFinished;
        SecretStore::setBackendForTesting(
            [&backendFinished](const QString&, const QString&, int) {
                QThread::msleep(600);
                backendFinished.release();
                return SecretStore::ReadResult{SecretStore::ReadStatus::Found, QByteArray(32, 's')};
            },
            {});

        QObject context;
        QElapsedTimer clock;
        clock.start();
        bool delivered = false;
        SecretStore::ReadResult result;
        SecretStore::readAsync(QStringLiteral("test-timeout"), QStringLiteral("slow"), &context,
                               [&](SecretStore::ReadResult r) {
            delivered = true;
            result = r;
        }, 60);
        QVERIFY(clock.elapsed() < 300);
        QTRY_VERIFY_WITH_TIMEOUT(delivered, 2000);
        QVERIFY(clock.elapsed() < 1000);
        QCOMPARE(result.status, SecretStore::ReadStatus::Unavailable);
        QVERIFY(backendFinished.tryAcquire(1, 2000));

        SecretStore::clearCacheForTesting();
        int backendCalls = 0;
        SecretStore::setBackendForTesting(
            [&backendCalls](const QString&, const QString&, int) {
                ++backendCalls;
                return SecretStore::ReadResult{SecretStore::ReadStatus::Found, QByteArray(32, 'c')};
            },
            {});

        QObject cacheContext;
        int completions = 0;
        std::function<void(SecretStore::ReadResult)> readOnce;
        readOnce = [&](SecretStore::ReadResult r) {
            QCOMPARE(r.status, SecretStore::ReadStatus::Found);
            ++completions;
            if (completions == 1) {
                SecretStore::readAsync(QStringLiteral("test-cache"), QStringLiteral("found"), &cacheContext,
                                       readOnce, 500);
            }
        };
        SecretStore::readAsync(QStringLiteral("test-cache"), QStringLiteral("found"), &cacheContext, readOnce, 500);
        QTRY_COMPARE(completions, 2);
        QCOMPARE(backendCalls, 1);

        SecretStore::setBackendForTesting({}, {});
        SecretStore::clearCacheForTesting();
    }

void TestSystem::testPrivateTempFilesAreOwnerOnlyAndCleaned() {
        using Sen::Core::Platform::StorageManager;
        using namespace Sen::Core::Platform;
        const QFileDevice::Permissions otherAccess =
            QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
            | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
        const QByteArray savedRuntime = qgetenv("XDG_RUNTIME_DIR");
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        QVERIFY(QFile::setPermissions(runtime.path(),
                                      QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());

        const QString path = privateTempFilePath(QStringLiteral("sen_shot"), QStringLiteral(".png"));
        QVERIFY(!path.isEmpty());
        QCOMPARE(QFileInfo(path).absolutePath(), QFileInfo(runtime.path()).absoluteFilePath());
        QVERIFY(privateTempFilePath(QStringLiteral("sen_shot"), QStringLiteral(".png")) != path);
        QVERIFY(isPrivateTempPath(path));
        QVERIFY(!isPrivateTempPath(QDir::tempPath() + QStringLiteral("/sen_shot_user.png")));
        QCOMPARE(QFileInfo(runtime.path()).permissions() & otherAccess, QFileDevice::Permissions());

        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("private");
        file.close();
        QFile aged(path);
        QVERIFY(aged.open(QIODevice::ReadWrite));
        QVERIFY(aged.setFileTime(QDateTime::currentDateTime().addSecs(-2 * 3600), QFileDevice::FileModificationTime));
        aged.close();
        StorageManager::cleanTemporaryFiles();
        QVERIFY(QFile::exists(path));
        const QString printed = privateTempFilePath(QStringLiteral("sen_print"), QStringLiteral(".png"));
        QFile printFile(printed);
        QVERIFY(printFile.open(QIODevice::WriteOnly));
        printFile.write("private");
        printFile.close();
        QFile agedPrint(printed);
        QVERIFY(agedPrint.open(QIODevice::ReadWrite));
        QVERIFY(agedPrint.setFileTime(QDateTime::currentDateTime().addSecs(-2 * 3600),
                                     QFileDevice::FileModificationTime));
        agedPrint.close();
        StorageManager::cleanTemporaryFiles();
        QVERIFY(!QFile::exists(printed));
        QVERIFY(aged.open(QIODevice::ReadWrite));
        QVERIFY(aged.setFileTime(QDateTime::currentDateTime().addSecs(-25 * 3600), QFileDevice::FileModificationTime));
        aged.close();
        StorageManager::cleanTemporaryFiles();
        QVERIFY(!QFile::exists(path));

        const QString abandoned = privateTempFilePath(QStringLiteral("sen_paste"), QStringLiteral(".png"));
        QFile paste(abandoned);
        QVERIFY(paste.open(QIODevice::WriteOnly));
        paste.write("private");
        paste.close();
        ZaloClient client;
        client.sendFile(abandoned);
        QVERIFY(!QFile::exists(abandoned));

        qunsetenv("XDG_RUNTIME_DIR");
        const QString fallback = privateTempFilePath(QStringLiteral("sen_screen"), QStringLiteral(".png"));
        QVERIFY(!fallback.isEmpty());
        const QFileInfo fallbackInfo(fallback);
        QVERIFY(fallbackInfo.absolutePath().startsWith(QDir::tempPath()));
        QCOMPARE(QFileInfo(fallbackInfo.absolutePath()).permissions() & otherAccess, QFileDevice::Permissions());
        QVERIFY(isPrivateTempPath(fallback));

        if (savedRuntime.isEmpty()) qunsetenv("XDG_RUNTIME_DIR");
        else qputenv("XDG_RUNTIME_DIR", savedRuntime);
    }

    // Bug 2 regression (model/store level; the upload itself needs a live
    // session): a sent image whose optimistic row points at an ephemeral
    // local file must end up pointing at the uploaded server URL, and that
    // must survive persistence + reload after the temp file is deleted.

void TestSystem::testSentMediaUsesServerUrlAfterUpload() {
        using Sen::Core::Models::MessageItem;
        using Sen::Core::Models::MessageModel;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // Ephemeral source file, deleted below like the private-temp cleanup.
        const QString tempPath = dir.filePath(QStringLiteral("sen_paste_deadbeef.png"));
        {
            QFile f(tempPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("fake-png");
        }

        MessageModel model;
        MessageItem local;
        local.id = QStringLiteral("local-1-1");
        local.cliMsgId = QStringLiteral("4242");
        local.messageType = QStringLiteral("image");
        local.mediaUrl = QUrl::fromLocalFile(tempPath).toString();
        local.ts = 1700000000000LL;
        local.isMine = true;
        local.status = QStringLiteral("sending");
        model.mergeMessages(QStringLiteral("c-sent"), {local});

        // What the fixed sendFile callback does on upload success.
        model.setMedia(QStringLiteral("c-sent"), QStringLiteral("local-1-1"),
                       QStringLiteral("https://cdn.example.test/photo.jpg"));
        model.setHref(QStringLiteral("c-sent"), QStringLiteral("local-1-1"),
                      QStringLiteral("https://cdn.example.test/photo.jpg"));
        QVERIFY(QFile::remove(tempPath));
        model.confirmMessage(QStringLiteral("c-sent"), QStringLiteral("local-1-1"),
                             QStringLiteral("srv-1"));

        const MessageItem sent = model.message(QStringLiteral("c-sent"), QStringLiteral("srv-1"));
        QVERIFY(!sent.id.isEmpty());
        QCOMPARE(sent.mediaUrl, QStringLiteral("https://cdn.example.test/photo.jpg"));
        QCOMPARE(sent.href, QStringLiteral("https://cdn.example.test/photo.jpg"));

        ZaloOfflineStore store;
        QVERIFY(store.initializeDatabase(dir.filePath(QStringLiteral("sent.db"))));
        QVERIFY(store.saveMessage(QStringLiteral("c-sent"), sent));
        const auto loaded = store.loadMessages(QStringLiteral("c-sent"));
        QCOMPARE(loaded.size(), 1);
        QCOMPARE(loaded.first().mediaUrl, QStringLiteral("https://cdn.example.test/photo.jpg"));
        QCOMPARE(loaded.first().href, QStringLiteral("https://cdn.example.test/photo.jpg"));
    }

void TestSystem::testPrivateAppDataModes() {
        using Sen::Core::Network::SessionCookieJar;
        using Sen::Core::Network::ZaloSession;
        using Sen::Core::Sync::MobileHistorySync;
        QTemporaryDir dataHome;
        QVERIFY(dataHome.isValid());
        const QByteArray savedDataHome = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", dataHome.path().toUtf8());
        const mode_t oldUmask = ::umask(022);
        auto restore = qScopeGuard([&] {
            ::umask(oldUmask);
            if (savedDataHome.isEmpty()) qunsetenv("XDG_DATA_HOME");
            else qputenv("XDG_DATA_HOME", savedDataHome);
        });

        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QVERIFY(appData.startsWith(dataHome.path()));
        QDir(appData).removeRecursively();

        const auto otherAccess = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
                                 | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
        const auto ownerRwx = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
        const auto ownerRw = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
        const auto allBits = ownerRwx | otherAccess;

        {
            ZaloOfflineStore store;
            QVERIFY(store.isDatabaseOpen());
            QCOMPARE(QFileInfo(appData).permissions() & allBits, ownerRwx);
            const QString dbPath = QDir(appData).filePath("offline.db");
            for (const QString& path : {dbPath, dbPath + QStringLiteral("-wal"), dbPath + QStringLiteral("-shm")}) {
                QVERIFY2(QFile::exists(path), qPrintable(path));
                QCOMPARE(QFileInfo(path).permissions() & allBits, ownerRw);
            }

            QNetworkAccessManager nam;
            SessionCookieJar jar;
            ZaloSession session(&nam, &jar);
            session.logDiagnostic("fixture");
            const QString realtimeLog = QDir(appData).filePath("logs/realtime.log");
            QVERIFY(QFile::exists(realtimeLog));
            QCOMPARE(QFileInfo(realtimeLog).permissions() & allBits, ownerRw);

            MobileHistorySync sync(&session);
            sync.start("u-fixture", "pc");
            sync.cancel();
            const QString syncLog = QDir(appData).filePath("logs/mobile-sync.log");
            QVERIFY(QFile::exists(syncLog));
            QCOMPARE(QFileInfo(syncLog).permissions() & allBits, ownerRw);
        }
    }

void TestSystem::testDebugLogFilesArePrivate() {
        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        const QString logsDir = QDir(appData).filePath(QStringLiteral("logs"));
        // stat(2) directly: QFileInfo may serve its cached pre-chmod mode.
        auto modeOf = [](const QString& p) {
            struct stat st {};
            return ::stat(p.toUtf8().constData(), &st) == 0 ? int(st.st_mode & 0777) : -1;
        };

        Sen::Core::Network::ErrorCatalog::trace(QStringLiteral("test"), QStringLiteral("fixture"));
        const QString errorsPath = QDir(logsDir).filePath(QStringLiteral("errors.log"));
        QVERIFY2(QFile::exists(errorsPath), "errors.log should exist after trace()");
        QCOMPARE(modeOf(errorsPath) & 077, 0);

        qputenv("SEN_WS_CAPTURE", "1");
        auto envGuard = qScopeGuard([]() { qunsetenv("SEN_WS_CAPTURE"); });
        ZaloClient client;
        auto* session = client.apiClient()->session();
        auto injectFrame = [&]() {
            QByteArray frame("\x01\x02\x00\x01", 4);
            frame += R"({"eventId":1})";
            session->injectWsBinaryForTesting(frame);
        };
        injectFrame();
        const QString capturePath = QDir(logsDir).filePath(QStringLiteral("ws-capture.log"));
        QVERIFY2(QFile::exists(capturePath), "ws-capture.log should exist after a captured frame");
        QCOMPARE(modeOf(capturePath), 0600);
        QCOMPARE(modeOf(logsDir) & 077, 0);

        // Oversized capture files are rotated away instead of growing forever.
        {
            QFile big(capturePath);
            QVERIFY(big.open(QIODevice::WriteOnly | QIODevice::Truncate));
            big.write(QByteArray(600 * 1024, 'x'));
            big.close();
        }
        injectFrame();
        QVERIFY2(QFileInfo(capturePath).size() < 512 * 1024, "ws-capture.log must rotate past its cap");
    }

void TestSystem::testAppLockStoredIterations() {
        using Sen::Core::Platform::AppLock;
        {
            AppLock lock;
            if (lock.hasPasscode()) QSKIP("a passcode from another run is set in this profile");
            QVERIFY(lock.setPasscode("", "135790"));
        }
        // Simulate a hash stored with a different iteration count.
        QSettings settings;
        const QByteArray salt = QByteArray::fromBase64(settings.value("lock/salt").toByteArray());
        const QByteArray oldHash = QPasswordDigestor::deriveKeyPbkdf2(
            QCryptographicHash::Sha256, QByteArrayLiteral("135790"), salt, 1000, 32);
        settings.setValue("lock/hash", oldHash.toBase64());
        settings.setValue("lock/iterations", 1000);
        settings.sync();
        {
            AppLock lock;
            QVERIFY(lock.hasPasscode());
            QVERIFY(lock.locked());
            QVERIFY(!lock.unlock("0000"));
            QVERIFY(lock.unlock("135790"));
            QVERIFY(lock.removePasscode("135790"));
            QVERIFY(!lock.hasPasscode());
        }
        QSettings after;
        QVERIFY(!after.contains("lock/hash"));
    }

void TestSystem::testAppLockLockoutOnPasscodeChange() {
        using Sen::Core::Platform::AppLock;
        QSettings settings;
        {
            AppLock lock;
            if (lock.hasPasscode()) QSKIP("a passcode from another run is set in this profile");
            QVERIFY(lock.setPasscode("", "246810"));
            for (int i = 0; i < AppLock::kFreeAttempts; ++i)
                QVERIFY(!lock.setPasscode("000000", "135790"));
            QVERIFY(lock.retryAfterSeconds() > 0);
            settings.sync();
            QCOMPARE(settings.value("lock/failures").toInt(), AppLock::kFreeAttempts);
            QVERIFY(settings.value("lock/blockedUntil").toLongLong() > QDateTime::currentMSecsSinceEpoch());
            QVERIFY(!lock.setPasscode("246810", "135790"));
            QVERIFY(!lock.removePasscode("246810"));
        }
        {
            AppLock lock;
            QVERIFY(lock.hasPasscode());
            QVERIFY(lock.retryAfterSeconds() > 0);
            QVERIFY(!lock.setPasscode("246810", "135790"));
            QVERIFY(!lock.removePasscode("246810"));
        }
        settings.setValue("lock/blockedUntil", 0);
        settings.setValue("lock/failures", 0);
        settings.sync();
        {
            AppLock lock;
            for (int i = 0; i < AppLock::kFreeAttempts; ++i)
                QVERIFY(!lock.removePasscode("000000"));
            QVERIFY(lock.retryAfterSeconds() > 0);
            settings.sync();
            QCOMPARE(settings.value("lock/failures").toInt(), AppLock::kFreeAttempts);
            QVERIFY(settings.value("lock/blockedUntil").toLongLong() > QDateTime::currentMSecsSinceEpoch());
            QVERIFY(!lock.removePasscode("246810"));
        }
        settings.setValue("lock/blockedUntil", 0);
        settings.setValue("lock/failures", 0);
        settings.sync();
        {
            AppLock lock;
            QVERIFY(lock.removePasscode("246810"));
            QVERIFY(!lock.hasPasscode());
        }
        QVERIFY(!settings.contains("lock/hash"));
        QVERIFY(!settings.contains("lock/failures"));
        QVERIFY(!settings.contains("lock/blockedUntil"));
    }

void TestSystem::testShortcutTableAndPasscodeLock() {
        using Sen::Core::Platform::AppLock;
        using Sen::Core::Platform::ShortcutMap;
        QTemporaryDir config;
        QFile custom(config.path() + "/shortcuts-custom.json");
        QVERIFY(custom.open(QIODevice::WriteOnly));
        const QJsonArray overrides{
            QJsonObject{{"command", "chat.next"}, {"keys", QJsonArray{"Alt+J"}}},
            QJsonObject{{"command", "app.quit"}, {"keys", QJsonArray{}}},
            QJsonObject{{"command", "made.up"}, {"keys", QJsonArray{"Ctrl+Y"}}},
            QJsonObject{{"command", "chat.previous"}, {"keys", QJsonArray{"not a key ###"}}}};
        custom.write(QJsonDocument(overrides).toJson());
        custom.close();
        ShortcutMap map;
        map.load(config.path());
        QCOMPARE(map.keys("chat.next"), QStringList({"Alt+J"}));
        QVERIFY(map.keys("app.quit").isEmpty());
        QVERIFY(map.keys("made.up").isEmpty());
        QCOMPARE(map.keys("composer.voice"), QStringList({"Ctrl+Shift+V"}));
        QVERIFY(QFile::exists(config.path() + "/shortcuts-default.json"));
        QCOMPARE(map.all().size(), map.commands().size());

        {
            AppLock lock;
            if (lock.hasPasscode()) QSKIP("a passcode from another run is set in this profile");
            QVERIFY(!lock.isEventFilterInstalledForTesting());
            QVERIFY(!lock.locked());
            QVERIFY(!lock.setPasscode("", "12"));
            QVERIFY(!lock.setPasscode("", "24681"));
            QVERIFY(lock.setPasscode("", "246810"));
            QVERIFY(!lock.isEventFilterInstalledForTesting());
            lock.setAutoLockMinutes(5);
            QVERIFY(lock.isEventFilterInstalledForTesting());
            QVERIFY(!lock.setPasscode("0000", "135790"));
            lock.lock();
            QVERIFY(lock.locked());
            QVERIFY(!lock.isEventFilterInstalledForTesting());
            for (int i = 0; i < AppLock::kFreeAttempts; ++i) QVERIFY(!lock.unlock("0000"));
            QVERIFY(lock.retryAfterSeconds() > 0);
            QVERIFY(!lock.unlock("246810"));
        }
        {
            AppLock lock;
            QVERIFY(lock.hasPasscode());
            QVERIFY(lock.locked());
            // Lockout persisted across restart: still blocked, correct code rejected.
            QVERIFY(lock.retryAfterSeconds() > 0);
            QVERIFY(!lock.unlock("246810"));
            QSettings settings;
            settings.setValue("lock/blockedUntil", 0);
            settings.setValue("lock/failures", 0);
            settings.sync();
        }
        {
            AppLock lock;
            QVERIFY(lock.unlock("246810"));
            QVERIFY(lock.isEventFilterInstalledForTesting());
            QVERIFY(!lock.removePasscode("0000"));
            QVERIFY(lock.removePasscode("246810"));
            QVERIFY(!lock.hasPasscode());
            QVERIFY(!lock.isEventFilterInstalledForTesting());
            lock.setAutoLockMinutes(0);
        }
        QSettings settings;
        QVERIFY(!settings.contains("lock/hash"));
    }

void TestSystem::testOversizedGifRejected() {
        ZaloClient client;
        QTemporaryFile gif(QStringLiteral("big-XXXXXX.gif"));
        QVERIFY(gif.open());
        QVERIFY(gif.resize(20LL * 1024 * 1024 + 1));
        gif.close();
        bool called = false;
        QString error;
        int code = 0;
        client.apiClient()->session()->sendAttachment(
            "u-peer", false, gif.fileName(), "",
            [&](bool, const QJsonValue&, const QString& err, int c) { called = true; error = err; code = c; });
        QVERIFY(called);
        QCOMPARE(error, QString("file_too_large"));
        QCOMPARE(code, -2);
    }

void TestSystem::testStoragePruneAndVoiceRecorder() {
        using Sen::Core::Platform::StorageManager;
        QTemporaryDir dir;
        const QDateTime now = QDateTime::currentDateTime();
        auto make = [&](const QString& name, int kb, int daysOld) {
            QFile f(dir.path() + "/" + name);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray(kb * 1024, 'x'));
            f.flush();
            QVERIFY(f.setFileTime(now.addDays(-daysOld), QFileDevice::FileModificationTime));
            f.close();
        };
        make("old", 10, 40);
        make("mid", 10, 5);
        make("new", 10, 0);
        const qint64 freed = StorageManager::pruneDirectory(dir.path(), 15 * 1024, 31LL * 24 * 3600 * 1000);
        QCOMPARE(freed, qint64(20 * 1024));
        QVERIFY(!QFile::exists(dir.path() + "/old"));
        QVERIFY(!QFile::exists(dir.path() + "/mid"));
        QVERIFY(QFile::exists(dir.path() + "/new"));
        StorageManager storage;
        QVariantList usage;
        {
            QSignalSpy spy(&storage, &StorageManager::usageReady);
            storage.usage();
            QVERIFY(spy.wait(5000));
            usage = spy.last().at(0).value<QVariantList>();
        }
        QCOMPARE(usage.size(), 7);
        for (const QVariant& v : usage) {
            const QVariantMap m = v.toMap();
            QCOMPARE(m.value("clearable").toBool(), m.value("key").toString() != "downloads");
        }
        {
            QSignalSpy spy(&storage, &StorageManager::cleared);
            storage.clear("downloads");
            QVERIFY(spy.wait(5000));
            QCOMPARE(spy.last().at(0).toString(), QString("downloads"));
            QCOMPARE(spy.last().at(1).toLongLong(), qint64(0));
        }

        // Videos are counted and clearable; a pruned video drops its thumbnail.
        {
            const QString videoDir = StorageManager::directory("videos");
            QVERIFY(QDir().mkpath(videoDir));
            QFile clip(videoDir + "/clip-test.mp4");
            QVERIFY(clip.open(QIODevice::WriteOnly));
            clip.write(QByteArray(2048, 'v'));
            clip.close();
            {
                QSignalSpy spy(&storage, &StorageManager::cleared);
                storage.clear("videos");
                QVERIFY(spy.wait(5000));
                QCOMPARE(spy.last().at(0).toString(), QString("videos"));
                QVERIFY(spy.last().at(1).toLongLong() >= 2048);
            }
            QVERIFY(!QFile::exists(videoDir + "/clip-test.mp4"));

            QTemporaryDir thumbs;
            auto makeOld = [&](const QString& name, int bytes, int daysOld) {
                QFile f(thumbs.path() + "/" + name);
                QVERIFY(f.open(QIODevice::WriteOnly));
                f.write(QByteArray(bytes, 'x'));
                f.flush();
                QVERIFY(f.setFileTime(now.addDays(-daysOld), QFileDevice::FileModificationTime));
                f.close();
            };
            makeOld("clip.mp4", 100, 40);
            makeOld("clip.jpg", 50, 0);
            QCOMPARE(StorageManager::pruneDirectory(thumbs.path(), -1, 31LL * 24 * 3600 * 1000), qint64(150));
            QVERIFY(!QFile::exists(thumbs.path() + "/clip.mp4"));
            QVERIFY(!QFile::exists(thumbs.path() + "/clip.jpg"));
        }

        Sen::Core::Media::VoiceRecorder recorder;
        if (recorder.available()) QSKIP("a microphone is present");
        QSignalSpy failed(&recorder, &Sen::Core::Media::VoiceRecorder::failed);
        QVERIFY(!recorder.start());
        QVERIFY(!recorder.recording());
        QCOMPARE(failed.count(), 1);

        QTemporaryDir takes;
        const QString take = takes.path() + "/take.aac";
        QFile f(take);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(2048, '\0'));
        f.close();
        ZaloClient client;
        client.selectConversation("u-voice", "Voice", "");
        client.sendVoiceMessage("u-voice", take, 3200);
        QCOMPARE(client.messageModel()->rowCount(), 1);
        const QModelIndex i = client.messageModel()->index(0);
        QCOMPARE(client.messageModel()->data(i, MessageModel::MessageTypeRole).toString(), QString("voice"));
        QCOMPARE(client.messageModel()->data(i, MessageModel::StatusRole).toString(), QString("failed"));
        QCOMPARE(client.messageModel()->data(i, MessageModel::ExtraRole).toMap().value("durationMs").toInt(), 3200);
    }

void TestSystem::testFileUtilsAndDiskUsage() {
        DiskUsage usage = FileUtils::getDiskUsage("/");
        QVERIFY(usage.total > 0.0);
        QVERIFY(usage.available > 0.0);
        QVERIFY(usage.free <= usage.total);

        DirectorySizeResult res = FileUtils::getDirectorySize("/tmp");
        QCOMPARE(res.path, QString("/tmp"));
        QVERIFY(res.durationMs >= 0.0);
    }

void TestSystem::testWheelBoostScalesTouchpadOnly() {
        using Sen::Core::Platform::WheelBoost;
        struct Recorder : QObject {
            QList<QPoint> pixel;
            QList<QPoint> angle;
            bool event(QEvent* e) override {
                if (e->type() != QEvent::Wheel) return QObject::event(e);
                auto* w = static_cast<QWheelEvent*>(e);
                pixel << w->pixelDelta();
                angle << w->angleDelta();
                w->accept();
                return true;
            }
        } target;
        WheelBoost boost;
        target.installEventFilter(&boost);
        auto send = [&target](QPoint pixel, QPoint angle, Qt::ScrollPhase phase) {
            QWheelEvent e(QPointF(10, 10), QPointF(10, 10), pixel, angle, Qt::NoButton, Qt::NoModifier, phase, false);
            e.setAccepted(false);
            QCoreApplication::sendEvent(&target, &e);
            return e.isAccepted();
        };

        QVERIFY(send({0, -30}, {0, -30}, Qt::ScrollUpdate));
        QCOMPARE(target.pixel.last(), QPoint(0, -50));
        QCOMPARE(target.angle.last(), QPoint(0, -50));

        target.pixel.clear();
        send({}, {}, Qt::ScrollBegin);
        for (int i = 0; i < 3; ++i) send({0, 1}, {0, 1}, Qt::ScrollUpdate);
        int total = 0;
        for (const QPoint& p : std::as_const(target.pixel)) total += p.y();
        QCOMPARE(total, 5);

        send({}, {0, 120}, Qt::NoScrollPhase);
        QCOMPARE(target.angle.last(), QPoint(0, 120));
        send({0, 15}, {0, 120}, Qt::NoScrollPhase);
        QCOMPARE(target.pixel.last(), QPoint(0, 15));
        QCOMPARE(target.angle.last(), QPoint(0, 120));

        QStyleHints* hints = QGuiApplication::styleHints();
        const int original = hints->wheelScrollLines();
        hints->setWheelScrollLines(3);
        WheelBoost::applyWheelScrollLines(hints);
        QCOMPARE(hints->wheelScrollLines(), WheelBoost::kMinWheelScrollLines);
        hints->setWheelScrollLines(8);
        WheelBoost::applyWheelScrollLines(hints);
        QCOMPARE(hints->wheelScrollLines(), 8);
        hints->setWheelScrollLines(original);
    }

void TestSystem::testMiddleAutoScrollHoldAndToggle() {
        using Sen::Core::Platform::MiddleAutoScroll;
        QCOMPARE(MiddleAutoScroll::stepFor(0), 0.0);
        QCOMPARE(MiddleAutoScroll::stepFor(MiddleAutoScroll::kDeadZone), 0.0);
        QVERIFY(MiddleAutoScroll::stepFor(60) > 0);
        QCOMPARE(MiddleAutoScroll::stepFor(-60), -MiddleAutoScroll::stepFor(60));
        QVERIFY(MiddleAutoScroll::stepFor(150) > MiddleAutoScroll::stepFor(60));
        QCOMPARE(MiddleAutoScroll::stepFor(5000), MiddleAutoScroll::kMaxStep);

        QQmlEngine engine;
        QQmlComponent comp(&engine);
        comp.setData("import QtQuick\nWindow { width: 300; height: 300; visible: true\n"
                     "  Flickable { objectName: \"list\"; anchors.fill: parent; contentHeight: 4000\n"
                     "    Rectangle { width: 300; height: 4000 } }\n"
                     "  Rectangle { objectName: \"cover\"; x: 0; y: 250; width: 300; height: 50 } }",
                     QUrl());
        std::unique_ptr<QObject> root(comp.create());
        QVERIFY2(root, qPrintable(comp.errorString()));
        auto* window = qobject_cast<QQuickWindow*>(root.get());
        QVERIFY(window);
        auto* list = window->findChild<QQuickItem*>("list");
        QVERIFY(list);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        MiddleAutoScroll autoScroll;
        window->installEventFilter(&autoScroll);
        QCOMPARE(MiddleAutoScroll::scrollableAt(window->contentItem(), QPointF(150, 100)), list);
        QCOMPARE(MiddleAutoScroll::scrollableAt(window->contentItem(), QPointF(150, 270)), nullptr);

        QTest::mousePress(window, Qt::MiddleButton, {}, QPoint(150, 270));
        QVERIFY(!autoScroll.active());
        QTest::mouseRelease(window, Qt::MiddleButton, {}, QPoint(150, 270));

        QTest::mousePress(window, Qt::MiddleButton, {}, QPoint(150, 100));
        QVERIFY(autoScroll.active());
        QTest::mouseMove(window, QPoint(150, 200));
        QTRY_VERIFY(list->property("contentY").toReal() > 50);
        QTest::mouseRelease(window, Qt::MiddleButton, {}, QPoint(150, 200));
        QVERIFY(!autoScroll.active());
        const qreal stopped = list->property("contentY").toReal();
        QTest::qWait(80);
        QCOMPARE(list->property("contentY").toReal(), stopped);

        QTest::mousePress(window, Qt::MiddleButton, {}, QPoint(150, 150));
        QTest::mouseRelease(window, Qt::MiddleButton, {}, QPoint(150, 150));
        QVERIFY(autoScroll.active());
        QTest::mouseMove(window, QPoint(150, 20));
        QTRY_VERIFY(list->property("contentY").toReal() < stopped);
        QTRY_COMPARE(list->property("contentY").toReal(), 0.0);
        QTest::mouseClick(window, Qt::LeftButton, {}, QPoint(150, 20));
        QVERIFY(!autoScroll.active());

        QTest::mousePress(window, Qt::MiddleButton, {}, QPoint(150, 150));
        QTest::mouseRelease(window, Qt::MiddleButton, {}, QPoint(150, 150));
        QVERIFY(autoScroll.active());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!autoScroll.active());
    }

void TestSystem::testRenderProfileDecisions() {
        using RP = Sen::Core::Platform::RenderProfile;
        RP::Inputs fresh;
        fresh.hasRenderNode = true;
        fresh.gpuVendor = "0x1002";
        fresh.mesaVulkanIcd = true;
        fresh.qtHasVulkan = true;
        QCOMPARE(RP::decide(fresh).backend, RP::Backend::Software);
        QVERIFY(!RP::decide(fresh).guarded());

        RP::Inputs vm;
        vm.hardwareAcceleration = true;
        vm.memTotalKb = 8LL * 1024 * 1024;
        vm.cpuCores = 8;
        QCOMPARE(RP::decide(vm).backend, RP::Backend::Software);
        QVERIFY(!RP::decide(vm).basicRenderLoop);

        RP::Inputs amd = vm;
        amd.hasRenderNode = true;
        amd.gpuVendor = "0x1002";
        amd.mesaVulkanIcd = true;
        amd.qtHasVulkan = true;
        QCOMPARE(RP::decide(amd).backend, RP::Backend::Vulkan);
        QVERIFY(RP::decide(amd).guarded());
        amd.vulkanFailedBefore = true;
        QCOMPARE(RP::decide(amd).backend, RP::Backend::Default);

        RP::Inputs nvidia = vm;
        nvidia.hasRenderNode = true;
        nvidia.gpuVendor = "0x10de";
        QCOMPARE(RP::decide(nvidia).backend, RP::Backend::Default);

        RP::Inputs small = amd;
        small.vulkanFailedBefore = false;
        small.memTotalKb = 2LL * 1024 * 1024;
        QVERIFY(RP::decide(small).basicRenderLoop);

        RP::Inputs forced = vm;
        forced.override = "opengl";
        QCOMPARE(RP::decide(forced).backend, RP::Backend::OpenGL);
        QVERIFY(!RP::decide(forced).guarded());

        RP::Inputs sw = amd;
        sw.vulkanFailedBefore = false;
        sw.hardwareAcceleration = false;
        QCOMPARE(RP::decide(sw).backend, RP::Backend::Software);
        sw.hardwareFailed = "opengl";
        QVERIFY(RP::decide(sw).reason.contains("software fallback"));
        sw.override = "vulkan";
        QCOMPARE(RP::decide(sw).backend, RP::Backend::Vulkan);
    }

void TestSystem::testRenderGuardRemembersVulkanFailure() {
        namespace RG = Sen::Core::Platform::RenderGuard;
        using RP = Sen::Core::Platform::RenderProfile;
        QSettings s;
        s.remove("render/vulkanBroken");
        RG::markAttempt(RP::Backend::Vulkan);
        RG::markFirstFrame();
        QVERIFY(!RG::vulkanFailedBefore());
        RG::markAttempt(RP::Backend::Vulkan);
        QVERIFY(RG::vulkanFailedBefore());
        QVERIFY(RG::vulkanFailedBefore());
        s.setValue("render/guardVersion", 1);
        s.setValue("render/vulkanBroken", true);
        s.sync();
        QVERIFY(!RG::vulkanFailedBefore());
        s.sync();
        QCOMPARE(s.value("render/guardVersion").toInt(), 3);
        s.remove("render/vulkanBroken");
        s.remove("render/pending");
        s.remove("render/guardVersion");
        s.remove("render/hardwareFailed");
    }

void TestSystem::testRenderGuardFallsBackToSoftware() {
        namespace RG = Sen::Core::Platform::RenderGuard;
        using RP = Sen::Core::Platform::RenderProfile;
        QSettings s;
        for (const char* k : {"render/guardVersion", "render/hardwareAcceleration", "render/hardwareFailed",
                              "render/vulkanBroken", "render/pending"}) s.remove(k);
        s.setValue("render/guardVersion", 2);
        s.setValue("render/hardwareAcceleration", true);
        s.sync();
        QVERIFY(!RG::hardwareAccelerationEnabled());
        QVERIFY(!RP::probeSystem().hardwareAcceleration);
        QVERIFY(RG::lastFailure().isEmpty());

        RG::setHardwareAccelerationEnabled(true);
        QVERIFY(RP::probeSystem().hardwareAcceleration);
        RG::markAttempt(RP::Backend::OpenGL);
        RG::markFirstFrame();
        QVERIFY(RP::probeSystem().hardwareAcceleration);

        RG::markAttempt(RP::Backend::Default);
        const RP::Inputs afterCrash = RP::probeSystem();
        QVERIFY(!afterCrash.hardwareAcceleration);
        QCOMPARE(afterCrash.hardwareFailed, QStringLiteral("default"));
        QVERIFY(!afterCrash.vulkanFailedBefore);
        QCOMPARE(RP::decide(afterCrash).backend, RP::Backend::Software);
        {
            Sen::Core::Network::ZaloClient client;
            QVERIFY(!client.hardwareAcceleration());
            QVERIFY(client.hardwareAccelerationFailed());
            QVERIFY(!client.hardwareAccelerationRestartRequired());
            client.setHardwareAcceleration(true);
            QVERIFY(!client.hardwareAccelerationFailed());
            QVERIFY(client.hardwareAccelerationRestartRequired());
        }
        QVERIFY(RG::lastFailure().isEmpty());
        QVERIFY(RG::hardwareAccelerationEnabled());

        RG::recordFailure(RP::Backend::Vulkan);
        QVERIFY(!RG::hardwareAccelerationEnabled());
        QCOMPARE(RG::lastFailure(), QStringLiteral("vulkan"));
        QVERIFY(RG::vulkanFailedBefore());
        RG::setHardwareAccelerationEnabled(true);
        RP::Inputs retry = RP::probeSystem();
        retry.hasRenderNode = true;
        retry.gpuVendor = "0x8086";
        retry.mesaVulkanIcd = true;
        retry.qtHasVulkan = true;
        QCOMPARE(RP::decide(retry).backend, RP::Backend::Default);

        RG::recordFailure(RP::Backend::Software);
        QVERIFY(RG::hardwareAccelerationEnabled());

        for (const char* k : {"render/guardVersion", "render/hardwareAcceleration", "render/hardwareFailed",
                              "render/vulkanBroken", "render/pending"}) s.remove(k);
        s.sync();
    }

void TestSystem::testMemoryAndStorageTuning() {
        const QByteArray saved = qgetenv("VK_LOADER_DRIVERS_DISABLE");
        const QByteArray savedRhi = qgetenv("QSG_RHI_BACKEND");
        qunsetenv("VK_LOADER_DRIVERS_DISABLE");
        using RenderProfile = Sen::Core::Platform::RenderProfile;
        using RenderProfile = Sen::Core::Platform::RenderProfile;
        RenderProfile vk;
        vk.backend = RenderProfile::Backend::Vulkan;
        vk.apply();
        QCOMPARE(qgetenv("VK_LOADER_DRIVERS_DISABLE"), QByteArray("*lvp_icd*,*dzn_icd*"));
        qunsetenv("VK_LOADER_DRIVERS_DISABLE");
        RenderProfile gl;
        gl.backend = RenderProfile::Backend::OpenGL;
        gl.apply();
        QVERIFY(qgetenv("VK_LOADER_DRIVERS_DISABLE").isEmpty());
        if (!saved.isEmpty()) qputenv("VK_LOADER_DRIVERS_DISABLE", saved);
        if (savedRhi.isEmpty()) qunsetenv("QSG_RHI_BACKEND"); else qputenv("QSG_RHI_BACKEND", savedRhi);

        ZaloOfflineStore store;
        QCOMPARE(store.pragmaForTesting("journal_mode").toLower(), QString("wal"));
        QCOMPARE(store.pragmaForTesting("synchronous"), QString("1"));
    }

void TestSystem::testTdesktopMemoryOptimizations() {
        QImage big(1600, 900, QImage::Format_RGB32);
        big.fill(QColor("#0068FF"));
        QByteArray pngBytes;
        {
            QBuffer out(&pngBytes);
            QVERIFY(out.open(QIODevice::WriteOnly));
            QVERIFY(big.save(&out, "PNG"));
        }
        {
            QBuffer in(&pngBytes);
            QVERIFY(in.open(QIODevice::ReadOnly));
            const QImage avatarDecoded = AvatarImageProvider::decodeScaled(&in, 96, true);
            QVERIFY(!avatarDecoded.isNull());
            QCOMPARE( qMin(avatarDecoded.width(), avatarDecoded.height()), 96 );
            QVERIFY(avatarDecoded.width() < 300);
        }
        {
            QBuffer in(&pngBytes);
            QVERIFY(in.open(QIODevice::ReadOnly));
            const QImage coverDecoded = AvatarImageProvider::decodeScaled(&in, 320, false);
            QVERIFY(!coverDecoded.isNull());
            QCOMPARE(coverDecoded.width(), 320);
            QCOMPARE(coverDecoded.height(), 180);
        }

        {
            ZaloOfflineStore owner;
            owner.bindOwner("me-opt");
            owner.clearCache();
            owner.bindOwner("me-opt");
        }
        ZaloClient client;
        client.openOfflineCacheForTesting("me-opt");

        client.selectConversation("u-active", "Active Peer", "");
        QJsonArray incoming;
        for (int i = 1; i <= 5; ++i) {
            const QString peer = QStringLiteral("u-cold-%1").arg(i);
            client.selectConversation(peer, peer, "");
            incoming.append(QJsonObject{
                {"msgId", QStringLiteral("990%1").arg(i)},
                {"cliMsgId", QStringLiteral("10%1").arg(i)},
                {"uidFrom", peer},
                {"idTo", "me-opt"},
                {"msgType", "webchat"},
                {"content", QStringLiteral("Hello %1").arg(i)},
                {"ts", QString::number(1700000000000LL + i * 1000)}
            });
        }
        client.selectConversation("u-active", "Active Peer", "");
        emit client.apiClient()->session()->messagesReceived(incoming, false, false);

        QCOMPARE(client.rawMessageCountForTesting(), 0);
        QVERIFY(client.residentThreadCountForTesting() >= 5);

        client.storage()->setAvatarMemoryCleaner([]() { AvatarImageProvider::clearMemCache(); });
        AvatarImageProvider::insertMemCache("test-bg-trim-key", QImage(32, 32, QImage::Format_ARGB32));
        QImage dummyOut;
        QVERIFY(AvatarImageProvider::lookupMemCache("test-bg-trim-key", &dummyOut));

        client.trimMemoryForBackground();
        QCOMPARE(client.residentThreadCountForTesting(), 1);
        QCOMPARE(client.currentConversationId(), QString("u-active"));
        QVERIFY(!AvatarImageProvider::lookupMemCache("test-bg-trim-key", &dummyOut));

        ZaloOfflineStore cleanup;
        cleanup.clearCache();
    }

void TestSystem::testComprehensiveMemoryLifecycle() {
        auto getVmRssKb = []() -> qint64 {
            QFile f("/proc/self/status");
            if (!f.open(QIODevice::ReadOnly)) return 0;
            for (const QByteArray& line : f.readAll().split('\n')) {
                if (line.startsWith("VmRSS:")) {
                    return line.mid(6).trimmed().split(' ').first().toLongLong();
                }
            }
            return 0;
        };

        const qint64 initialRss = getVmRssKb();

        {
            ZaloOfflineStore owner;
            owner.bindOwner("u-mem-audit");
            owner.clearCache();
            owner.bindOwner("u-mem-audit");
        }

        ZaloClient client;
        client.openOfflineCacheForTesting("u-mem-audit");

        const qint64 baseTs = 1700000000000LL;
        for (int c = 0; c < 30; ++c) {
            QJsonArray batch;
            const QString convId = QString("u-audit-conv-%1").arg(c);
            for (int m = 0; m < 100; ++m) {
                const int id = c * 100 + m;
                batch.append(QJsonObject{
                    {"msgId", QString::number(1000000 + id)},
                    {"cliMsgId", QString::number(id)},
                    {"uidFrom", m % 2 == 0 ? "0" : convId},
                    {"idTo", m % 2 == 0 ? convId : "u-mem-audit"},
                    {"msgType", "webchat"},
                    {"content", QString("Audit message payload #%1 for testing RAM scaling").arg(id)},
                    {"ts", QString::number(baseTs + id)}
                });
            }
            emit client.apiClient()->session()->messagesReceived(batch, false, true);
        }

        QCOMPARE(client.conversationModel()->rowCount(), 30);
        QCOMPARE(client.rawMessageCountForTesting(), 0);

        const qint64 rssAfterIngestion = getVmRssKb();
        qInfo("[MemoryAudit] Ingestion (3,000 msgs): Initial RSS = %lld kB, Post-Ingestion = %lld kB (+%lld kB)",
              initialRss, rssAfterIngestion, rssAfterIngestion - initialRss);
        QVERIFY2(rssAfterIngestion - initialRss < 65000, "Cold message ingestion exceeded bounded RSS limit!");

        for (int round = 0; round < 2; ++round) {
            for (int c = 0; c < 30; ++c) {
                client.selectConversation(QString("u-audit-conv-%1").arg(c), "Peer", "");
            }
        }

        QCOMPARE(client.currentConversationId(), QString("u-audit-conv-29"));
        QVERIFY2(client.residentThreadCountForTesting() <= 12,
                 "Resident thread LRU eviction failed: more than 12 threads held in RAM!");
        QCOMPARE(client.messageModel()->threadSize("u-audit-conv-0"), 0);

        QByteArray encodedJpg;
        {
            QImage highRes4K(3840, 2160, QImage::Format_RGB32);
            highRes4K.fill(QColor("#0068FF"));
            QBuffer buffer(&encodedJpg);
            buffer.open(QIODevice::WriteOnly);
            highRes4K.save(&buffer, "JPG", 85);
        }

#ifdef __GLIBC__
        const size_t heapBeforeImage = mallinfo2().uordblks;
#endif
        {
            QBuffer inBuf(&encodedJpg);
            inBuf.open(QIODevice::ReadOnly);
            const QImage thumb = AvatarImageProvider::decodeScaled(&inBuf, 96, true);
            QVERIFY(!thumb.isNull());
            QCOMPARE(qMin(thumb.width(), thumb.height()), 96);
        }

#ifdef __GLIBC__
        const size_t heapAfterImage = mallinfo2().uordblks;
        const size_t imageHeapDelta = heapAfterImage > heapBeforeImage ? (heapAfterImage - heapBeforeImage) : 0;
        qInfo("[MemoryAudit] 4K Image Scaled Decode Heap Delta: %zu bytes (~%zu kB)",
              imageHeapDelta, imageHeapDelta / 1024);
        QVERIFY2(imageHeapDelta < 16 * 1024 * 1024, "Image decode triggered full-resolution heap spike!");
#endif

        client.storage()->setAvatarMemoryCleaner([]() { AvatarImageProvider::clearMemCache(); });
        AvatarImageProvider::insertMemCache("audit-avatar-1", QImage(64, 64, QImage::Format_ARGB32));
        AvatarImageProvider::insertMemCache("audit-avatar-2", QImage(64, 64, QImage::Format_ARGB32));

        QImage probe;
        QVERIFY(AvatarImageProvider::lookupMemCache("audit-avatar-1", &probe));

        client.trimMemoryForBackground();

        QCOMPARE(client.residentThreadCountForTesting(), 1);
        QCOMPARE(client.currentConversationId(), QString("u-audit-conv-29"));
        QVERIFY(!AvatarImageProvider::lookupMemCache("audit-avatar-1", &probe));
        QVERIFY(!AvatarImageProvider::lookupMemCache("audit-avatar-2", &probe));

        ZaloOfflineStore cleanup;
        cleanup.clearCache();
    }

void TestSystem::testCorruptedStorageRecovery() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dbPath = tempDir.filePath("corrupted_offline.db");

        {
            QFile f(dbPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("CORRUPTED_GARBAGE_HEADER_NOT_SQLITE3_DATABASE_FILE_TEST");
            f.close();
        }

        ZaloOfflineStore store;
        const bool openResult = store.initializeDatabase(dbPath);
        if (!openResult) {
            QVERIFY(!store.isDatabaseOpen());
        }
    }

void TestSystem::testGroupAOptimizationsLockIn() {
        AvatarImageProvider::clearMemCache();
        QImage avatarImg(48, 48, QImage::Format_ARGB32);
        avatarImg.fill(Qt::red);
        AvatarImageProvider::insertMemCache(QStringLiteral("https://zadn.vn/ava.jpg@48c"), avatarImg);

        QImage hugeMedia(1200, 1200, QImage::Format_ARGB32);
        hugeMedia.fill(Qt::green);
        AvatarImageProvider::insertMemCache(QStringLiteral("https://zadn.vn/huge.jpg#1200n"), hugeMedia);
        QImage probeOut;
        QVERIFY(!AvatarImageProvider::lookupMemCache(QStringLiteral("https://zadn.vn/huge.jpg#1200n"), &probeOut));

        QImage chunkMedia(880, 880, QImage::Format_ARGB32);
        chunkMedia.fill(Qt::blue);
        for (int i = 0; i < 6; ++i) {
            AvatarImageProvider::insertMemCache(QStringLiteral("https://zadn.vn/m%1.jpg#880n").arg(i), chunkMedia);
        }
        QVERIFY(AvatarImageProvider::lookupMemCache(QStringLiteral("https://zadn.vn/ava.jpg@48c"), &probeOut));
        QCOMPARE(probeOut.size(), QSize(48, 48));
        AvatarImageProvider::clearMemCache();

        ZaloClient client;
        const QJsonObject staticWebp{
            {"msgId", "7101"}, {"uidFrom", "u-p1"}, {"idTo", "u-me"},
            {"msgType", "chat.photo"}, {"ts", "1700000000000"},
            {"content", QJsonObject{{"href", "https://example.invalid/static.webp"},
                                    {"thumb", "https://example.invalid/static.webp"}}}
        };
        const MessageItem webpItem = client.toMessageItemForTesting(staticWebp, false);
        QCOMPARE(webpItem.messageType, QStringLiteral("image"));
        QVERIFY(webpItem.extra.value("animatedUrl").toString().isEmpty());

        const QJsonObject animGif{
            {"msgId", "7102"}, {"uidFrom", "u-p1"}, {"idTo", "u-me"},
            {"msgType", "chat.photo"}, {"ts", "1700000000001"},
            {"content", QJsonObject{{"href", "https://example.invalid/anim.gif"},
                                    {"thumb", "https://example.invalid/anim.jpg"}}}
        };
        const MessageItem gifItem = client.toMessageItemForTesting(animGif, false);
        QCOMPARE(gifItem.messageType, QStringLiteral("image"));
        QCOMPARE(gifItem.extra.value("animatedUrl").toString(), QStringLiteral("https://example.invalid/anim.gif"));

        const QJsonObject zgifMsg{
            {"msgId", "7103"}, {"uidFrom", "u-p1"}, {"idTo", "g-gif"},
            {"msgType", "chat.gif"}, {"ts", "1700000000002"},
            {"content", QJsonObject{{"href", "https://zchat-search.zadn.vn/8884179135713762630_gif"},
                                    {"thumb", "https://zchat-search.zadn.vn/8884179135713762630_png"}}}
        };
        const MessageItem zgifItem = client.toMessageItemForTesting(zgifMsg, true);
        QCOMPARE(zgifItem.messageType, QStringLiteral("image"));
        QCOMPARE(zgifItem.extra.value("animatedUrl").toString(),
                 QStringLiteral("https://zchat-search.zadn.vn/8884179135713762630_gif"));

        {
            ZaloOfflineStore store;
            store.bindOwner(QStringLiteral("u-ts-owner"));
            store.clearCache();
            store.bindOwner(QStringLiteral("u-ts-owner"));
            QCOMPARE(store.ownerUid(), QStringLiteral("u-ts-owner"));

            MessageItem item;
            item.id = QStringLiteral("msg-ts-901");
            item.cliMsgId = QStringLiteral("cli-ts-901");
            item.senderId = QStringLiteral("u-ts-peer");
            item.text = QStringLiteral("indexed ts check");
            item.ts = 1700000123456LL;
            QVERIFY(store.saveMessage(QStringLiteral("u-ts-peer"), item));

            MessageItem cachedGif;
            cachedGif.id = QStringLiteral("msg-gif-902");
            cachedGif.senderId = QStringLiteral("u-ts-peer");
            cachedGif.messageType = QStringLiteral("image");
            cachedGif.mediaUrl = QStringLiteral("https://zgif-v2.zdn.vn/thumb.png");
            cachedGif.href = QStringLiteral("https://zgif-v2.zdn.vn/anim.gif");
            cachedGif.ts = 1700000123457LL;
            QVERIFY(store.saveMessage(QStringLiteral("u-ts-peer"), cachedGif, zgifMsg, true));

            MessageItem cachedStaticWebp = webpItem;
            cachedStaticWebp.id = QStringLiteral("msg-webp-903");
            cachedStaticWebp.ts = 1700000123458LL;
            QVERIFY(store.saveMessage(QStringLiteral("u-ts-peer"), cachedStaticWebp, staticWebp, false));

            const QVector<MessageItem> reloaded = store.loadMessages(QStringLiteral("u-ts-peer"));
            bool foundGif = false;
            bool foundWebp = false;
            for (const MessageItem& r : reloaded) {
                if (r.id == QStringLiteral("msg-gif-902")) {
                    foundGif = true;
                    QCOMPARE(r.extra.value("animatedUrl").toString(), cachedGif.href);
                } else if (r.id == QStringLiteral("msg-webp-903")) {
                    foundWebp = true;
                    QVERIFY(r.extra.value("animatedUrl").toString().isEmpty());
                }
            }
            QVERIFY(foundGif);
            QVERIFY(foundWebp);

            MessageModel gifModel;
            gifModel.loadConversation(QStringLiteral("u-ts-peer"));
            MessageItem staleGif = gifItem;
            staleGif.extra.remove(QStringLiteral("animatedUrl"));
            gifModel.mergeMessages(QStringLiteral("u-ts-peer"), {staleGif});
            QVERIFY(gifModel.data(gifModel.index(0), MessageModel::ExtraRole).toMap().value("animatedUrl").toString().isEmpty());
            QSignalSpy backfillSpy(&gifModel, &MessageModel::dataChanged);
            gifModel.mergeMessages(QStringLiteral("u-ts-peer"), {gifItem});
            QVERIFY(!backfillSpy.isEmpty());
            QCOMPARE(gifModel.data(gifModel.index(0), MessageModel::ExtraRole).toMap().value("animatedUrl").toString(),
                     QStringLiteral("https://example.invalid/anim.gif"));
            const QVariantList media = gifModel.mediaItems();
            QCOMPARE(media.size(), 1);
            QCOMPARE(media.at(0).toMap().value("animated").toBool(), true);
            QCOMPARE(media.at(0).toMap().value("url").toString(), QStringLiteral("https://example.invalid/anim.gif"));

            QString convOut;
            QCOMPARE(store.messageTs(QStringLiteral("msg-ts-901"), &convOut), 1700000123456LL);
            QCOMPARE(convOut, QStringLiteral("u-ts-peer"));
            convOut.clear();
            QCOMPARE(store.messageTs(QStringLiteral("cli-ts-901"), &convOut), 1700000123456LL);
            QCOMPARE(convOut, QStringLiteral("u-ts-peer"));
            store.clearCache();
        }

        {
            Sen::Core::Call::CameraSender sender;
            QVideoSink previewSink;
            QSignalSpy previewSpy(&previewSink, &QVideoSink::videoFrameChanged);
            QSignalSpy encodeSpy(&sender, &Sen::Core::Call::CameraSender::frameEncoded);
            sender.setPreviewSink(&previewSink);
            sender.setEncodingEnabled(false);
            QCOMPARE(sender.encodingEnabled(), false);

            QVideoFrame frame(QVideoFrameFormat(QSize(640, 360), QVideoFrameFormat::Format_YUV420P));
            QVERIFY(frame.map(QVideoFrame::WriteOnly));
            for (int p = 0; p < frame.planeCount(); ++p) {
                memset(frame.bits(p), 128, size_t(frame.mappedBytes(p)));
            }
            frame.unmap();

            sender.processFrame(frame);
            QCOMPARE(previewSpy.count(), 1);
            QCOMPARE(encodeSpy.count(), 0);

            sender.setEncodingEnabled(true);
            QCOMPARE(sender.encodingEnabled(), true);
            if (Sen::Core::Call::OpenH264::instance().available()) {
                sender.processFrame(frame);
                QCOMPARE(encodeSpy.count(), 1);
                QCOMPARE(encodeSpy.first().at(0).toBool(), true);
            }
        }

        {
            Sen::Core::Media::VoiceRecorder recorder;
            const bool hasHwMic = !QDir(QStringLiteral("/dev/snd")).entryList({QStringLiteral("pcm*c")}, QDir::System).isEmpty();
            if (!hasHwMic) {
                QCOMPARE(recorder.available(), false);
                QCOMPARE(recorder.unavailableReason(), QStringLiteral("no_microphone"));
            }
        }
    }

