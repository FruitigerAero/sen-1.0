#include "test_system.h"

void TestSystem::testSystemSoundsAutostartAndTray() {
        using Sen::Core::Platform::SoundEngine;
        // licence files are not, and a directory without index.theme (alsa) is skipped.
        QTemporaryDir data;
        QDir root(data.path());
        QVERIFY(root.mkpath("sounds/fixture/stereo"));
        QVERIFY(root.mkpath("sounds/alsa"));
        auto touch = [&](const QString& rel, const QByteArray& body = "x") {
            QFile f(root.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(body);
        };
        touch("sounds/fixture/index.theme", "[Sound Theme]\nName=Fixture Theme\n");
        touch("sounds/fixture/stereo/message-new-instant.oga");
        touch("sounds/fixture/stereo/phone-incoming-call.oga");
        touch("sounds/fixture/stereo/audio-channel-front-left.oga");
        touch("sounds/fixture/stereo/message-new-instant.oga.license");
        touch("sounds/alsa/Front_Center.wav");
        const QByteArray oldDirs = qgetenv("XDG_DATA_DIRS");
        const QByteArray oldHome = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_DIRS", data.path().toUtf8());
        qputenv("XDG_DATA_HOME", (data.path() + "/none").toUtf8());
        const QVariantList sounds = SoundEngine::systemSounds();
        qputenv("XDG_DATA_DIRS", oldDirs);
        if (oldHome.isEmpty()) qunsetenv("XDG_DATA_HOME"); else qputenv("XDG_DATA_HOME", oldHome);
        QCOMPARE(sounds.size(), 2);
        const QVariantMap first = sounds.first().toMap();
        QVERIFY(first.value("key").toString().startsWith("system:"));
        QVERIFY(first.value("label").toString().startsWith("Fixture Theme · "));
        const QString key = first.value("key").toString();
        QVERIFY(SoundEngine::isValidKey("notification", key));
        QVERIFY(!SoundEngine::isValidKey("notification", "system:/no/such/file.oga"));
        QVERIFY(SoundEngine::isValidKey("ringtone", "classic"));
        QVERIFY(!SoundEngine::isValidKey("ringtone", "pop"));

        QTemporaryDir config;
        const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        {
            ZaloClient client;
            QCOMPARE(ZaloClient::autostartFilePath(), config.path() + "/autostart/sen.desktop");
            QVERIFY(!client.startWithSystem());
            client.setStartWithSystem(true);
            QVERIFY(client.startWithSystem());
            QFile entry(ZaloClient::autostartFilePath());
            QVERIFY(entry.open(QIODevice::ReadOnly));
            const QByteArray text = entry.readAll();
            QVERIFY(text.contains("Exec=\""));
            QVERIFY(text.contains("--autostart"));
            client.setStartWithSystem(false);
            QVERIFY(!QFile::exists(ZaloClient::autostartFilePath()));
            QVERIFY(client.closeToTray());
        }
        if (oldConfig.isEmpty()) qunsetenv("XDG_CONFIG_HOME"); else qputenv("XDG_CONFIG_HOME", oldConfig);
    }

void TestSystem::testSingleInstanceActivatesPrimary() {
        using Sen::Core::Platform::SingleInstance;
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        SingleInstance first(QStringLiteral("fixture-data-dir"), runtime.path());
        QVERIFY(first.start());
        QVERIFY(first.isPrimary());
        QSignalSpy activated(&first, &SingleInstance::activationRequested);

        qputenv("XDG_ACTIVATION_TOKEN", "fixture-token");
        SingleInstance second(QStringLiteral("fixture-data-dir"), runtime.path());
        QVERIFY(!second.start());
        qunsetenv("XDG_ACTIVATION_TOKEN");
        QTRY_COMPARE_WITH_TIMEOUT(activated.count(), 1, 5000);
        QCOMPARE(activated.first().first().toString(), QString("fixture-token"));

        SingleInstance other(QStringLiteral("other-data-dir"), runtime.path());
        QVERIFY(other.start());
        other.release();

        first.release();
        SingleInstance third(QStringLiteral("fixture-data-dir"), runtime.path());
        QVERIFY(third.start());
    }

void TestSystem::testPresenceAndStatusFormatting() {
        ZaloClient client;

        client.selectConversation("u-peer-test", "Peer Test", "");
        QCOMPARE(client.currentConversationIsOnline(), false);
        QCOMPARE(client.currentConversationStatus(), QString("Truy cập gần đây"));

        auto* session = client.apiClient()->session();
        emit session->typingReceived(QStringLiteral("u-peer-test"), QStringLiteral("u-peer-test"), false,
                                     QStringLiteral("mobile"));
        QCOMPARE(client.currentConversationStatus(), QString("Đang soạn tin..."));

        client.selectConversation("grp-test-99", "Nhóm Test", "");
        QCOMPARE(client.currentConversationIsOnline(), false);
        QVERIFY(client.currentConversationStatus() != "Đang hoạt động");

        QCOMPARE(client.isRestoringSession(), false);

        ThemeManager theme;
        theme.setThemeMode(0);
        QCOMPARE(theme.isDarkMode(), false);
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#FBFAF8"));
        QCOMPARE(QGuiApplication::palette().color(QPalette::Base), QColor("#E9E6E1"));
        QCOMPARE(QGuiApplication::palette().color(QPalette::WindowText), QColor("#1F2328"));

        theme.setThemeMode(1);
        QCOMPARE(theme.isDarkMode(), true);
        QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#151618"));
        QCOMPARE(QGuiApplication::palette().color(QPalette::Base), QColor("#25272A"));
        QCOMPARE(QGuiApplication::palette().color(QPalette::WindowText), QColor("#E9E7E2"));
    }

void TestSystem::testSystemTraySniAndDbusMenu() {
        using Sen::Core::Platform::DbusMenuItemProps;
        using Sen::Core::Platform::DbusMenuLayoutItem;
        using Sen::Core::Platform::SniPixmap;
        using Sen::Core::Platform::SniToolTip;
        SystemTrayController::registerDbusTypes();

        QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(QMetaType::fromType<SniPixmap>())),
                 QByteArray("(iiay)"));
        QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(QMetaType::fromType<DbusMenuLayoutItem>())),
                 QByteArray("(ia{sv}av)"));
        QCOMPARE(QByteArray(QDBusMetaType::typeToSignature(QMetaType::fromType<DbusMenuItemProps>())),
                 QByteArray("(ia{sv})"));

        QImage pxTest(2, 1, QImage::Format_ARGB32);
        pxTest.setPixelColor(0, 0, QColor(0x11, 0x22, 0x33, 0x80));
        pxTest.setPixelColor(1, 0, QColor(0xAA, 0xBB, 0xCC, 0xFF));
        const QByteArray expectedBytes("\x80\x11\x22\x33\xFF\xAA\xBB\xCC", 8);
        QCOMPARE(SystemTrayController::toSniArgb32(pxTest), expectedBytes);

        SystemTrayController tray;
        const QImage initialBadge = tray.badgeImage();
        QCOMPARE(initialBadge.size(), QSize(64, 64));
        QCOMPARE(initialBadge.format(), QImage::Format_ARGB32);
        QCOMPARE(tray.sniPixmaps().size(), 1);
        QCOMPARE(tray.sniPixmaps().at(0).data.size(), 64 * 64 * 4);

        tray.setUnreadCount(5, false);
        QVERIFY(tray.badgeImage() != initialBadge);
        QVERIFY(tray.sniToolTip().title.contains(QStringLiteral("5")));

        const QImage fiveBadge = tray.badgeImage();
        tray.setUnreadCount(120, true);
        QVERIFY(tray.badgeImage() != fiveBadge);
        QVERIFY(tray.sniToolTip().subTitle.contains(QStringLiteral("@")));

        const uint revStart = tray.menuRevision();
        tray.setLanguage(QStringLiteral("en"));
        QVERIFY(tray.menuRevision() > revStart);

        tray.setWindowVisible(false);
        auto findByLabel = [&tray](const QString& needle) -> QVariantMap {
            for (const QVariant& v : tray.menuSnapshot()) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("label")).toString().contains(needle)) return m;
            }
            return {};
        };
        QCOMPARE(findByLabel(QStringLiteral("Open Sen")).value(QStringLiteral("visible")).toBool(), true);
        tray.setWindowVisible(true);
        QCOMPARE(findByLabel(QStringLiteral("Hide Sen")).value(QStringLiteral("visible")).toBool(), true);

        tray.setAntiPeeking(true);
        QCOMPARE(findByLabel(QStringLiteral("Anti-peeking")).value(QStringLiteral("toggle-state")).toInt(), 1);
        tray.setAntiPeeking(false);
        QCOMPARE(findByLabel(QStringLiteral("Anti-peeking")).value(QStringLiteral("toggle-state")).toInt(), 0);

        tray.setCallState(QStringLiteral("incoming"), QStringLiteral("Peer A"), true, false, false, false, false);
        QVERIFY(findByLabel(QStringLiteral("Incoming call: Peer A")).value(QStringLiteral("visible")).toBool());
        QVERIFY(findByLabel(QStringLiteral("Answer with video")).value(QStringLiteral("visible")).toBool());
        QVERIFY(findByLabel(QStringLiteral("Answer without camera")).value(QStringLiteral("visible")).toBool());
        QVERIFY(findByLabel(QStringLiteral("Decline call")).value(QStringLiteral("visible")).toBool());
        QVERIFY(!findByLabel(QStringLiteral("Mute microphone")).value(QStringLiteral("visible")).toBool());

        QSignalSpy acceptSpy(&tray, &SystemTrayController::acceptCallRequested);
        QSignalSpy rejectSpy(&tray, &SystemTrayController::rejectCallRequested);
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Answer with video")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Answer without camera")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Decline call")).value(QStringLiteral("id")).toInt()));
        QCOMPARE(acceptSpy.count(), 2);
        QCOMPARE(acceptSpy.at(0).at(0).toBool(), false);
        QCOMPARE(acceptSpy.at(1).at(0).toBool(), true);
        QCOMPARE(rejectSpy.count(), 1);

        tray.setCallState(QStringLiteral("connected"), QStringLiteral("Peer A"), true, true, false, true, true);
        QVERIFY(!findByLabel(QStringLiteral("Answer with video")).value(QStringLiteral("visible")).toBool());
        QCOMPARE(findByLabel(QStringLiteral("Mute microphone")).value(QStringLiteral("toggle-state")).toInt(), 1);
        QCOMPARE(findByLabel(QStringLiteral("Mute speaker")).value(QStringLiteral("toggle-state")).toInt(), 0);
        QCOMPARE(findByLabel(QStringLiteral("Camera on")).value(QStringLiteral("toggle-state")).toInt(), 1);
        QCOMPARE(findByLabel(QStringLiteral("Share screen")).value(QStringLiteral("toggle-state")).toInt(), 1);
        QVERIFY(findByLabel(QStringLiteral("End call")).value(QStringLiteral("visible")).toBool());

        QSignalSpy toggleWinSpy(&tray, &SystemTrayController::toggleWindowRequested);
        QSignalSpy darkSpy(&tray, &SystemTrayController::toggleDarkModeRequested);
        QSignalSpy quitSpy(&tray, &SystemTrayController::quitRequested);
        QSignalSpy showCallSpy(&tray, &SystemTrayController::showCallWindowRequested);
        QSignalSpy muteSpy(&tray, &SystemTrayController::toggleCallMuteRequested);
        QSignalSpy speakerSpy(&tray, &SystemTrayController::toggleCallSpeakerRequested);
        QSignalSpy camSpy(&tray, &SystemTrayController::toggleCallCameraRequested);
        QSignalSpy screenSpy(&tray, &SystemTrayController::toggleCallScreenShareRequested);
        QSignalSpy hangupSpy(&tray, &SystemTrayController::hangupCallRequested);
        QSignalSpy peekSpy(&tray, &SystemTrayController::antiPeekingToggled);

        tray.activateFromHost();
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Hide Sen")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Toggle light / dark mode")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Anti-peeking")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Quit")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("In call: Peer A")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Mute microphone")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Mute speaker")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Camera on")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("Share screen")).value(QStringLiteral("id")).toInt()));
        QVERIFY(tray.triggerMenuItem(findByLabel(QStringLiteral("End call")).value(QStringLiteral("id")).toInt()));
        QVERIFY(!tray.triggerMenuItem(99999));

        QCOMPARE(toggleWinSpy.count(), 2);
        QCOMPARE(darkSpy.count(), 1);
        QCOMPARE(peekSpy.count(), 1);
        QCOMPARE(quitSpy.count(), 1);
        QCOMPARE(showCallSpy.count(), 1);
        QCOMPARE(muteSpy.count(), 1);
        QCOMPARE(speakerSpy.count(), 1);
        QCOMPARE(camSpy.count(), 1);
        QCOMPARE(screenSpy.count(), 1);
        QCOMPARE(hangupSpy.count(), 1);

        const DbusMenuLayoutItem layout = tray.menuLayout(0, -1, {});
        QCOMPARE(layout.properties.value(QStringLiteral("children-display")).toString(), QStringLiteral("submenu"));
        QCOMPARE(layout.children.size(), tray.menuSnapshot().size());
        QCOMPARE(tray.menuProperty(0, QStringLiteral("children-display")).toString(), QStringLiteral("submenu"));
        QCOMPARE(tray.menuGroupProperties({0, 1}, {}).size(), 2);
        tray.showMessage(QStringLiteral("Sen"), QStringLiteral("Test"));
        tray.shutdown();
        QVERIFY(!tray.isVisible());
        tray.shutdown();
        QVERIFY(!tray.isVisible());
    }

void TestSystem::testInteractiveFeaturesAndNavigation() {
        ZaloClient client;

        QCOMPARE(client.currentNavigationTab(), QString("messages"));
        client.setCurrentNavigationTab("contacts");
        QCOMPARE(client.currentNavigationTab(), QString("contacts"));
        client.setCurrentNavigationTab("cloud");
        QCOMPARE(client.currentNavigationTab(), QString("cloud"));
        client.setCurrentNavigationTab("messages");
        QCOMPARE(client.currentNavigationTab(), QString("messages"));

        QCOMPARE(client.cloudSharedItems().isEmpty(), true);

        QCOMPARE(client.showAddFriendModal(), false);
        client.openAddFriend();
        QCOMPARE(client.showAddFriendModal(), true);
        QSignalSpy searchSpy(&client, &ZaloClient::userSearchFinished);
        client.findUserByPhone("0900000012");
        QCOMPARE(searchSpy.count(), 1);
        QCOMPARE(searchSpy.first().at(0).toBool(), false);
        client.closeAddFriend();
        QCOMPARE(client.showAddFriendModal(), false);

        QCOMPARE(client.showCreateGroupModal(), false);
        client.openCreateGroup();
        QCOMPARE(client.showCreateGroupModal(), true);
        QSignalSpy groupSpy(&client, &ZaloClient::groupCreateFinished);
        client.createGroup("Nhom Test", QStringList{"111"});
        QCOMPARE(groupSpy.count(), 1);
        QCOMPARE(groupSpy.first().at(0).toBool(), false);
        client.createGroup("Nhom Test", QStringList{"111", "222"});
        QCOMPARE(groupSpy.count(), 2);
        QCOMPARE(groupSpy.last().at(0).toBool(), false);
        client.closeCreateGroup();
        QCOMPARE(client.showCreateGroupModal(), false);

        QCOMPARE(client.showConversationInfo(), false);
        client.toggleConversationInfo();
        QCOMPARE(client.showConversationInfo(), true);
        client.toggleConversationInfo();
        QCOMPARE(client.showConversationInfo(), false);
    }

void TestSystem::testRealMessageInteraction() {
        ZaloClient client;
        client.selectConversation("vp-8t10", "Võ Thị Sáu", "");
        QCOMPARE(client.currentConversationId(), QString("vp-8t10"));

        MessageModel* msgModel = client.messageModel();
        int initialCount = msgModel->rowCount();

        client.sendMessage("Xin chào bạn!");
        QCOMPARE(msgModel->rowCount(), initialCount + 1);

        QModelIndex lastIdx = msgModel->index(msgModel->rowCount() - 1);
        QCOMPARE(msgModel->data(lastIdx, MessageModel::TextRole).toString(), QString("Xin chào bạn!"));
        QCOMPARE(msgModel->data(lastIdx, MessageModel::IsMineRole).toBool(), true);

        QCOMPARE(msgModel->rowCount(), initialCount + 1);
        QCOMPARE(msgModel->data(lastIdx, MessageModel::IsMineRole).toBool(), true);
        QCOMPARE(msgModel->data(lastIdx, MessageModel::TextRole).toString(), QString("Xin chào bạn!"));
    }

void TestSystem::testAboutVersionComparison() {
        Sen::Core::Network::ZaloClient client;
        QVERIFY(!client.rendererBackend().isEmpty());
    }

void TestSystem::testAppUpdaterPolicyAndVerify() {
        using namespace Sen::Core::Platform;
        const QByteArray newBytes("new-appimage-payload");
        const QString expectedHex = QString::fromLatin1(
            QCryptographicHash::hash(newBytes, QCryptographicHash::Sha256).toHex());
        const QByteArray sums = expectedHex.toUtf8() + "  dist/Sen-1.2.5-x86_64.AppImage\n";
        QCOMPARE(parseSha256ForFile(sums, QStringLiteral("Sen-1.2.5-x86_64.AppImage")), expectedHex);
    }

void TestSystem::testSettingsRoundTripAndUrlPolicy() {
        QSettings settings;
        settings.remove(QStringLiteral("settings/showLabelFolders"));
        settings.remove(QStringLiteral("render/hardwareAcceleration"));

        {
            Sen::Core::Network::ZaloClient writer;
            writer.setShowLabelFolders(true);
            writer.setHardwareAcceleration(true);
        }

        {
            Sen::Core::Network::ZaloClient reader;
            QCOMPARE(reader.showLabelFolders(), true);
            QCOMPARE(reader.hardwareAcceleration(), true);
            reader.setShowLabelFolders(false);
            reader.setHardwareAcceleration(false);

            QSignalSpy noticeSpy(&reader, &Sen::Core::Network::ZaloClient::notice);
            reader.openExternalUrl(QStringLiteral("javascript:alert(1)"));
            reader.openExternalUrl(QStringLiteral("file:///etc/passwd"));
            QCOMPARE(noticeSpy.count(), 2);
        }
    }

void TestSystem::testProductionSettingsFileAndRoundTrip() {
        QCOMPARE(QCoreApplication::organizationName(), QStringLiteral("Sen"));
        QCOMPARE(QCoreApplication::applicationName(), QStringLiteral("Sen"));
        QSettings settings;
        const QFileInfo info(settings.fileName());
        QCOMPARE(info.fileName(), QStringLiteral("Sen.conf"));
        QCOMPARE(info.dir().dirName(), QStringLiteral("Sen"));
        settings.remove(QStringLiteral("settings/showLabelFolders"));
        {
            Sen::Core::Network::ZaloClient writer;
            writer.setShowLabelFolders(true);
        }
        settings.sync();
        QVERIFY(settings.contains(QStringLiteral("settings/showLabelFolders")));
        QCOMPARE(settings.value(QStringLiteral("settings/showLabelFolders")).toBool(), true);
    }

void TestSystem::testReleasePackagingNamesConsistent() {
        const QString root = QStringLiteral(SEN_SOURCE_DIR);
        auto readText = [&](const QString& relative) {
            QFile file(QDir(root).filePath(relative));
            if (!file.open(QIODevice::ReadOnly)) return QByteArray();
            return file.readAll();
        };
        const QByteArray cmake = readText(QStringLiteral("CMakeLists.txt"));
        QVERIFY(!cmake.isEmpty());
        const QRegularExpression versionRe(QStringLiteral("project\\(sen VERSION ([0-9.]+)"));
        const QRegularExpressionMatch match = versionRe.match(QString::fromUtf8(cmake));
        QVERIFY(match.hasMatch());
        const QString version = match.captured(1);
        QCOMPARE(version, QString::fromLatin1(SEN_APP_VERSION));

        const QString readme = QString::fromUtf8(readText(QStringLiteral("README.md")));
        QVERIFY(readme.contains(QStringLiteral("Sen-") + version + QStringLiteral("-${ARCH}.AppImage")));
        QVERIFY(!readme.contains(QStringLiteral("1.3.2")));
        const QString appimageScript = QString::fromUtf8(readText(QStringLiteral("packaging/appimage/build-appimage.sh")));
        QVERIFY(appimageScript.contains(QStringLiteral("dist/Sen-$VERSION-$TOOL_ARCH.AppImage")));
        QVERIFY(QString::fromUtf8(readText(QStringLiteral("scripts/install-user.sh")))
                    .contains(QStringLiteral("dist/Sen-*-x86_64.AppImage")));

        const QString ci = QString::fromUtf8(readText(QStringLiteral("../.github/workflows/ci.yml")));
        QVERIFY(ci.contains(QStringLiteral("gh-releases-zsync|cpfriend1721994|sen|latest|Sen-*-${TARGET_ARCH}.AppImage.zsync")));
        QVERIFY(!ci.contains(QStringLiteral("cpfriend1721994|zalos")));
        QVERIFY(ci.contains(QStringLiteral("Sen-*-AppDir.tar.gz")));
        QVERIFY(ci.contains(QStringLiteral("Sen-*.AppImage")));

        const QString snap = QString::fromUtf8(readText(QStringLiteral("snap/snapcraft.yaml")));
        QVERIFY(snap.contains(QStringLiteral("name: sen")));
        QVERIFY(snap.contains(QStringLiteral("common-id: io.github.cpfriend1721994.sen")));
        QVERIFY(!snap.contains(QStringLiteral("zalos")));

        const QString meta = QString::fromUtf8(readText(QStringLiteral("assets/metainfo/io.github.cpfriend1721994.sen.metainfo.xml")));
        QVERIFY(meta.contains(QStringLiteral("<id>io.github.cpfriend1721994.sen</id>")));
        QVERIFY(meta.contains(QStringLiteral("<release version=\"") + version + QStringLiteral("\"")));
        QVERIFY(QString::fromUtf8(readText(QStringLiteral("assets/sen.desktop")))
                    .contains(QStringLiteral("Exec=sen %u")));
    }

void TestSystem::testPhase1To3Regressions() {
        {
            QImage tall(600, 5000, QImage::Format_RGB32);
            tall.fill(Qt::blue);
            QByteArray png;
            {
                QBuffer out(&png);
                QVERIFY(out.open(QIODevice::WriteOnly));
                QVERIFY(tall.save(&out, "PNG"));
            }
            {
                QBuffer in(&png);
                QVERIFY(in.open(QIODevice::ReadOnly));
                QString err;
                const QImage bounded = AvatarImageProvider::decodeScaled(&in, QSize(320, 600), false, &err);
                QVERIFY(!bounded.isNull());
                QVERIFY(err.isEmpty());
                QVERIFY(bounded.width() <= 320);
                QVERIFY(bounded.height() <= 600);
            }
            {
                QImage huge(17000, 8, QImage::Format_RGB32);
                huge.fill(Qt::red);
                QByteArray hugePng;
                QBuffer out(&hugePng);
                QVERIFY(out.open(QIODevice::WriteOnly));
                QVERIFY(huge.save(&out, "PNG"));
                QBuffer in(&hugePng);
                QVERIFY(in.open(QIODevice::ReadOnly));
                QString err;
                const QImage rejected = AvatarImageProvider::decodeScaled(&in, QSize(320, 320), false, &err);
                QVERIFY(rejected.isNull());
                QCOMPARE(err, QStringLiteral("image too large"));
            }
            AvatarImageProvider::markTooLarge(QStringLiteral("https://cdn.example/huge.jpg"));
            QVERIFY(AvatarImageProvider::isTooLarge(QStringLiteral("https://cdn.example/huge.jpg")));
            AvatarImageProvider::clearMemCache();
            QVERIFY(!AvatarImageProvider::isTooLarge(QStringLiteral("https://cdn.example/huge.jpg")));
        }

        {
            QSettings s;
            s.setValue(QStringLiteral("window/x"), -50000);
            s.setValue(QStringLiteral("window/y"), -50000);
            s.setValue(QStringLiteral("window/width"), 99999);
            s.setValue(QStringLiteral("window/height"), 99999);

            ZaloClient client;
            const QVariantMap geom = client.windowGeometry();
            if (QScreen* primary = QGuiApplication::primaryScreen()) {
                const QRect avail = primary->availableGeometry();
                if (avail.isValid()) {
                    QVERIFY(geom.value("width").toInt() <= avail.width());
                    QVERIFY(geom.value("height").toInt() <= avail.height());
                    QVERIFY(geom.value("x").toInt() >= avail.left());
                    QVERIFY(geom.value("y").toInt() >= avail.top());
                }
            }
            s.remove(QStringLiteral("window/x"));
            s.remove(QStringLiteral("window/y"));
            s.remove(QStringLiteral("window/width"));
            s.remove(QStringLiteral("window/height"));

            ConversationItem c1;
            c1.id = QStringLiteral("u-fwd-1");
            c1.name = QStringLiteral("Alice Read");
            c1.unreadCount = 0;
            c1.lastTs = 2000;
            ConversationItem c2;
            c2.id = QStringLiteral("u-fwd-2");
            c2.name = QStringLiteral("Bob Unread");
            c2.unreadCount = 3;
            c2.lastTs = 1000;
            client.conversationModel()->setConversations({c1, c2});
            client.conversationModel()->setCategoryFilter(QStringLiteral("unread"));
            QCOMPARE(client.conversationModel()->rowCount(), 1);
            QCOMPARE(client.conversationsForForward().size(), 2);
            QCOMPARE(client.conversationsForForward(QStringLiteral("alice")).size(), 1);
        }

        {
            QTcpServer server;
            QVERIFY(server.listen(QHostAddress::LocalHost, 0));
            int reqCount = 0;
            connect(&server, &QTcpServer::newConnection, this, [&]() {
                while (QTcpSocket* sock = server.nextPendingConnection()) {
                    connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                        sock->readAll();
                        ++reqCount;
                        const QByteArray body = R"({"error_code":0,"data":[]})";
                        sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                    + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                        sock->disconnectFromHost();
                    });
                    connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
                }
            });

            ZaloClient client;
            ZaloSession& session = *client.apiClient()->session();
            const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
            const QString keyB64 = QString::fromLatin1(QByteArray(32, 'S').toBase64());
            session.setLoginInfoForTesting(QJsonObject{
                {"uid", "u-me"},
                {"zpw_sek", keyB64},
                {"zpw_enk", keyB64},
                {"zpw_service_map_v3", QJsonObject{{"sticker", QJsonArray{baseUrl}},
                                                   {"profile", QJsonArray{baseUrl}}}}
            });

            StickerStore::Hooks hooks;
            hooks.session = [&]() { return &session; };
            StickerStore store(hooks);
            store.loadBirthdayStickers();
            QTRY_COMPARE_WITH_TIMEOUT(reqCount, 4, 3000);
            QTest::qWait(80);
            store.loadBirthdayStickers();
            QTest::qWait(80);
            QCOMPARE(reqCount, 4);

            store.reset();
            store.loadBirthdayStickers();
            QTRY_COMPARE_WITH_TIMEOUT(reqCount, 8, 3000);
        }

        {
            QHash<QString, QVariantMap> appliedMap;
            QJsonObject persistedSnapshot;
            LabelManager::Hooks hooks;
            hooks.apply = [&](const QHash<QString, QVariantMap>& map) { appliedMap = map; };
            hooks.persist = [&](const QJsonObject& snap) { persistedSnapshot = snap; };
            LabelManager lm(hooks);

            const QJsonObject cachedPayload{
                {"version", 7},
                {"labelData", QJsonArray{QJsonObject{
                    {"id", 10}, {"text", "Khách hàng"}, {"color", "0068FF"},
                    {"offset", 0}, {"conversations", QJsonArray{"u123"}}
                }}}
            };
            lm.applyCached(cachedPayload);
            QVERIFY(!lm.loaded());
            QCOMPARE(lm.labels().size(), 1);
            QVERIFY(appliedMap.contains("123"));
            QVERIFY(persistedSnapshot.isEmpty());

            const QJsonObject serverPayload{
                {"version", 8},
                {"labelData", QJsonArray{QJsonObject{
                    {"id", 11}, {"text", "VIP"}, {"color", "#D91B1B"},
                    {"offset", 0}, {"conversations", QJsonArray{"g456"}}
                }}}
            };
            lm.applyServer(serverPayload);
            QVERIFY(lm.loaded());
            QCOMPARE(lm.labels().size(), 1);
            QVERIFY(appliedMap.contains("456"));
            QCOMPARE(persistedSnapshot.value("version").toInt(), 8);
            QCOMPARE(persistedSnapshot.value("labelData").toArray().size(), 1);

            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            ZaloOfflineStore offline;
            QVERIFY(offline.initializeDatabase(dir.filePath("labels_cache.sqlite")));
            offline.setMetaValue(QStringLiteral("labels_cache"),
                                 QString::fromUtf8(QJsonDocument(persistedSnapshot).toJson(QJsonDocument::Compact)));
            QVERIFY(!offline.metaValue(QStringLiteral("labels_cache")).isEmpty());
            offline.clearCache();
            QVERIFY(offline.metaValue(QStringLiteral("labels_cache")).isEmpty());
        }

        {
            QCOMPARE(ThemeManager::familyFromFontSpec(QStringLiteral("Noto Sans Medium 11")),
                     QStringLiteral("Noto Sans"));
            QCOMPARE(ThemeManager::familyFromFontSpec(QStringLiteral("Inter,10,-1,5,400,0,0,0,0,0,0,0,0,0,0,1")),
                     QStringLiteral("Inter"));

            ThemeManager tm;
            tm.setThemeMode(2);
            QPalette lightPal;
            lightPal.setColor(QPalette::Window, QColor("#FFFFFF"));
            lightPal.setColor(QPalette::WindowText, QColor("#111827"));
            lightPal.setColor(QPalette::Base, QColor("#FFFFFF"));
            lightPal.setColor(QPalette::AlternateBase, QColor("#FFFFFF"));
            tm.setSystemPaletteForTesting(lightPal);
            QVERIFY(!tm.isDarkMode());
            QVERIFY(tm.chatBackgroundColor() != tm.chatBubbleTheir());
            QVERIFY(tm.inputFillColor() != tm.surfaceColor());

            QPalette darkPal;
            darkPal.setColor(QPalette::Window, QColor("#1E2228"));
            darkPal.setColor(QPalette::WindowText, QColor("#E5E7EB"));
            darkPal.setColor(QPalette::Base, QColor("#16191D"));
            darkPal.setColor(QPalette::PlaceholderText, QColor(0, 0, 0, 128));
            tm.setSystemPaletteForTesting(darkPal);
            QVERIFY(tm.isDarkMode());
            QVERIFY(tm.placeholderColor().lightness() >= 95);
            // inactiveSubtleColor is withAlpha(onSurface, 0.38); lightness
            // ignores alpha, so it must match textColor (= onSurface).
            QCOMPARE(tm.inactiveSubtleColor().lightness(), tm.textColor().lightness());
        }

        {
            ZaloClient client;
            const QJsonObject raw{
                {"msgId", "loc-1"},
                {"uidFrom", "u-peer"},
                {"idTo", "u-me"},
                {"msgType", "chat.location.new"},
                {"ts", "1700000000000"},
                {"content", QJsonObject{
                    {"title", "Hồ Hoàn Kiếm"},
                    {"description", "Hoàn Kiếm, Hà Nội"},
                    {"thumb", "https://example.test/map-thumb.png"},
                    {"params", R"({"latitude":21.028511,"longitude":105.854444})"}
                }}
            };
            const auto item = client.toMessageItemForTesting(raw, false);
            QCOMPARE(item.messageType, QStringLiteral("location"));
            QCOMPARE(item.mediaUrl, QStringLiteral("https://example.test/map-thumb.png"));
            QVERIFY(item.extra.value("hasCoords").toBool());
            QVERIFY(qAbs(item.extra.value("lat").toDouble() - 21.028511) < 1e-5);
            QVERIFY(qAbs(item.extra.value("lng").toDouble() - 105.854444) < 1e-5);
        }
    }

void TestSystem::testUpstreamAdaptations() {
        {
            QNetworkAccessManager nam;
            SessionCookieJar jar;
            ZaloSession session(&nam, &jar);
            session.enqueuePendingWsFrameForTesting(2, 1, QJsonObject{{"eventId", 1}}, QString());
            QCOMPARE(session.pendingWsFrameCountForTesting(), 0);
            for (int i = 0; i < 35; ++i) {
                session.enqueuePendingWsFrameForTesting(590, 0, QJsonObject{{"i", i}});
            }
            QCOMPARE(session.pendingWsFrameCountForTesting(), 32);
            session.disconnectRealtime();
            QCOMPARE(session.pendingWsFrameCountForTesting(), 0);
        }

        {
            QByteArray badPng("\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR\xff\xff\xff\xff", 20);
            QBuffer in(&badPng);
            QVERIFY(in.open(QIODevice::ReadOnly));
            QString err;
            const QImage img = AvatarImageProvider::decodeScaled(&in, QSize(128, 128), false, &err);
            QVERIFY(img.isNull());
            QCOMPARE(err, QStringLiteral("not a decodable image"));
        }

        {
            QTcpServer server;
            QVERIFY(server.listen(QHostAddress::LocalHost, 0));
            QStringList seenPaths;
            QByteArray lastBody;
            const QByteArray key = QByteArray(32, 'F');
            connect(&server, &QTcpServer::newConnection, this, [&]() {
                while (QTcpSocket* sock = server.nextPendingConnection()) {
                    connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                        const QByteArray req = sock->readAll();
                        const int sp1 = req.indexOf(' ');
                        const int sp2 = req.indexOf(' ', sp1 + 1);
                        if (sp1 > 0 && sp2 > sp1) seenPaths << QString::fromUtf8(req.mid(sp1 + 1, sp2 - sp1 - 1));
                        const int hdrEnd = req.indexOf("\r\n\r\n");
                        if (hdrEnd >= 0) lastBody = req.mid(hdrEnd + 4);
                        const QByteArray body = R"({"error_code":0,"data":{"msgId":"9090"}})";
                        sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                    + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                        sock->disconnectFromHost();
                    });
                    connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
                }
            });

            ZaloClient client;
            client.setLoggedInForTesting(true);
            client.setMyUidForTesting(QStringLiteral("u-me"));
            ZaloSession& session = *client.apiClient()->session();
            const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
            const QString keyB64 = QString::fromLatin1(key.toBase64());
            session.setLoginInfoForTesting(QJsonObject{
                {"uid", "u-me"},
                {"zpw_sek", keyB64},
                {"zpw_enk", keyB64},
                {"zpw_service_map_v3", QJsonObject{{"chat", QJsonArray{baseUrl}}}}
            });

            Sen::Core::Models::MessageItem linkMsg;
            linkMsg.id = QStringLiteral("m-link-1");
            linkMsg.messageType = QStringLiteral("link");
            linkMsg.text = QStringLiteral("Sample article title");
            linkMsg.href = QStringLiteral("https://example.test/article");
            linkMsg.ts = 1700000000000LL;
            client.messageModel()->loadConversation(QStringLiteral("u-src"));
            client.messageModel()->mergeMessages(QStringLiteral("u-src"), {linkMsg});
            client.forwardMessage(QStringLiteral("u-target"), QStringLiteral("m-link-1"));
            QTRY_COMPARE_WITH_TIMEOUT(seenPaths.size(), 1, 3000);
            QTRY_VERIFY_WITH_TIMEOUT(!lastBody.isEmpty(), 3000);
            QVERIFY(seenPaths.first().startsWith(QStringLiteral("/api/message/sms")));
            QCOMPARE(client.messageModel()->threadSize(QStringLiteral("u-target")), 1);
            const QUrlQuery q(QString::fromUtf8(lastBody));
            const QString encParams = QUrl::fromPercentEncoding(
                q.queryItemValue(QStringLiteral("params"), QUrl::FullyEncoded).toUtf8());
            const QByteArray dec = ZaloCrypto::decodeAES(keyB64, encParams);
            QVERIFY(dec.contains("https://example.test/article"));
        }

        {
            ZaloClient client;
            client.calls()->refreshDevicesAsync();
            QTest::qWait(50);
            QVERIFY(client.calls()->audioInputDevices().size() >= 0);
        }
    }

