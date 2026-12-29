#include "test_isolation.h"
#include <QtTest>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QFont>
#include <QSignalSpy>
#include <QBuffer>
#include <QImage>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTextCursor>
#include <QTextDocument>
#include <QRandomGenerator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QMutex>
#include <QScopeGuard>

#include "core/network/zalo_client.h"
#include "core/network/zalo_session.h"
#include "core/network/deep_link.h"
#include "core/platform/storage_manager.h"
#include "core/platform/single_instance.h"
#include "core/network/zalo_client_internal.h"
#include "core/network/group_admin.h"
#include "core/network/media_caption.h"
#include "core/network/message_scheduler.h"
#include "core/models/mention_tracker.h"
#include "core/platform/avatar_image_provider.h"
#include "core/platform/secret_store.h"
#include "core/platform/print_portal.h"
#include "core/platform/theme_manager.h"
#include "core/platform/render_profile.h"
#include "core/network/url_policy.h"
#include "core/platform/system_tray.h"
#include "core/crypto/db_cross.h"
#include "core/media/voice_recorder.h"
#include "core/media/media_utils.h"
#include "core/models/conversation_model.h"
#include "core/models/message_model.h"
#include "core/models/text_fold.h"
#include "core/offline/offline_store.h"
#include "core/network/sticker_store.h"
#include "sync/mobile_history_sync.h"

using namespace Sen::Core::Network;
using namespace Sen::Core::Platform;
using namespace Sen::Core::Models;
using namespace Sen::Core::Media;

class TestE2E : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName("Sen");
        QCoreApplication::setApplicationName("Sen");
        QSettings settings;
        settings.setValue("auth/isLoggedIn", false);
        settings.setValue("auth/userName", "");
        settings.setValue("auth/userPhone", "");
    }

    void cleanupTestCase() {
        QSettings settings;
        settings.setValue("auth/isLoggedIn", false);
        settings.setValue("auth/userName", "");
        settings.setValue("auth/userPhone", "");
    }

    void testThemeManagerModesAndColors() {
        ThemeManager theme;

        theme.setThemeMode(0);
        QCOMPARE(theme.themeMode(), 0);
        QCOMPARE(theme.isDarkMode(), false);
        QCOMPARE(theme.railBackgroundColor(), QColor("#F0EEEA"));
        QCOMPARE(theme.backgroundColor(), QColor("#FBFAF8"));

        theme.setThemeMode(1);
        QCOMPARE(theme.themeMode(), 1);
        QCOMPARE(theme.isDarkMode(), true);
        QCOMPARE(theme.railBackgroundColor(), QColor("#1E2022"));
        QCOMPARE(theme.backgroundColor(), QColor("#151618"));
        QCOMPARE(theme.chatBubbleMine(), QColor("#163B6B"));

        theme.toggleTheme();
        QCOMPARE(theme.isDarkMode(), false);
        theme.toggleTheme();
        QCOMPARE(theme.isDarkMode(), true);

        theme.setThemeMode(2);
        QCOMPARE(theme.themeMode(), 2);
        QVERIFY(theme.accentColor().isValid());
        QVERIFY(theme.backgroundColor().isValid());
        QVERIFY(theme.chatBackgroundColor().isValid());
        QVERIFY(theme.textColor().isValid());
        QVERIFY(theme.railBackgroundColor().isValid());
    }

    void testThemeVariantsAndPreviewColors() {
        QSettings settings;
        const QVariant previousLight = settings.value(QStringLiteral("appearance/lightVariant"));
        const QVariant previousDark = settings.value(QStringLiteral("appearance/darkVariant"));
        const QVariant previousMode = settings.value(QStringLiteral("appearance/themeMode"));

        ThemeManager theme;
        theme.setThemeMode(0);
        theme.setLightVariant(1);
        QCOMPARE(theme.lightVariant(), 1);
        QCOMPARE(QSettings().value(QStringLiteral("appearance/lightVariant")).toInt(), 1);
        QCOMPARE(theme.previewColor(0, 1, QStringLiteral("surface")), QColor(QStringLiteral("#FAF7F1")));
        QCOMPARE(theme.previewColor(0, 1, QStringLiteral("rail")), QColor(QStringLiteral("#EDE7DC")));
        QCOMPARE(theme.previewColor(0, 1, QStringLiteral("bubbleMine")), QColor(QStringLiteral("#E1EAF7")));
        QCOMPARE(theme.surfaceColor(), QColor(QStringLiteral("#FAF7F1")));

        theme.setLightVariant(2);
        QCOMPARE(theme.lightVariant(), 2);
        QCOMPARE(theme.previewColor(0, 2, QStringLiteral("surface")), QColor(QStringLiteral("#FFFFFF")));
        QCOMPARE(theme.surfaceColor(), QColor(QStringLiteral("#FFFFFF")));
        QVERIFY(theme.textColor() != QColor(QStringLiteral("#1F2328")));

        theme.setLightVariant(0);
        QCOMPARE(theme.lightVariant(), 0);
        QCOMPARE(theme.surfaceColor(), QColor(QStringLiteral("#FBFAF8")));

        theme.setThemeMode(1);
        theme.setDarkVariant(1);
        QCOMPARE(theme.darkVariant(), 1);
        QCOMPARE(theme.previewColor(1, 1, QStringLiteral("surface")), QColor(QStringLiteral("#0C0D0F")));
        QCOMPARE(theme.surfaceColor(), QColor(QStringLiteral("#0C0D0F")));
        theme.setDarkVariant(0);
        QCOMPARE(theme.surfaceColor(), QColor(QStringLiteral("#151618")));
        QCOMPARE(ThemeManager::normalizeVariant(-1), 0);
        QCOMPARE(ThemeManager::normalizeVariant(9), 0);

        settings.setValue(QStringLiteral("appearance/lightVariant"),
                          previousLight.isValid() ? previousLight : QVariant(0));
        settings.setValue(QStringLiteral("appearance/darkVariant"),
                          previousDark.isValid() ? previousDark : QVariant(0));
        settings.setValue(QStringLiteral("appearance/themeMode"),
                          previousMode.isValid() ? previousMode : QVariant(int(ThemeManager::SystemTheme)));
        settings.sync();
    }

    void testPrintPortalPdfAndLpFailure() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QImage image(32, 16, QImage::Format_ARGB32);
        image.fill(Qt::red);
        const QString pdfPath = dir.filePath(QStringLiteral("out.pdf"));
        QVERIFY(PrintPortal::writePdf(image, pdfPath, QStringLiteral("Test"), {}));
        QFile pdf(pdfPath);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const QByteArray head = pdf.read(5);
        QCOMPARE(head, QByteArray("%PDF-"));
        QVERIFY(!PrintPortal::writePdf(QImage(), pdfPath, QStringLiteral("Test"), {}));
        QCOMPARE(PrintPortal::classifyLpFailure(QStringLiteral("lp: Error - no destinations added")),
                 PrintPortal::Result::NoPrinter);
        QCOMPARE(PrintPortal::classifyLpFailure(QStringLiteral("lp: The scheduler is not running")),
                 PrintPortal::Result::NoPrinter);
        QCOMPARE(PrintPortal::classifyLpFailure(QStringLiteral("lp: Unknown failure")),
                 PrintPortal::Result::Failed);
        PrintPortal portal;
        QVERIFY(!portal.busy());
    }

    void testMobileSyncWaitTable() {
        using Sen::Core::Sync::MobileHistorySync;
        using Wait = MobileHistorySync::Wait;
        QCOMPARE(MobileHistorySync::waitMs(Wait::FirstConfirm), 10 * 60 * 1000);
        QCOMPARE(MobileHistorySync::waitMs(Wait::Confirm), 3 * 60 * 1000);
        QCOMPARE(MobileHistorySync::waitMs(Wait::PhoneBackup), 30 * 60 * 1000);
        QCOMPARE(MobileHistorySync::waitMs(Wait::Download), 2 * 60 * 1000);
        QCOMPARE(MobileHistorySync::waitMs(Wait::BatchIdle), 20 * 1000);
        QCOMPARE(MobileHistorySync::waitMs(Wait::FirstBatch), 60 * 1000);
        QCOMPARE(MobileHistorySync::waitMs(Wait::None), 0);
        QCOMPARE(MobileHistorySync::v2RequestWait(QStringLiteral("conversation")), Wait::FirstConfirm);
        QCOMPARE(MobileHistorySync::v2RequestWait(QStringLiteral("message")), Wait::Confirm);
        QCOMPARE(MobileHistorySync::confirmWaitAfterV2SignalMs(0), 3 * 60 * 1000);
        QCOMPARE(MobileHistorySync::confirmWaitAfterV2SignalMs(50000), 130 * 1000);
        QCOMPARE(MobileHistorySync::confirmWaitAfterV2SignalMs(200000), 0);
        QCOMPARE(MobileHistorySync::sessionInfoWaitMs(0), 60 * 1000);
        QCOMPARE(MobileHistorySync::sessionInfoWaitMs(150000), 30000);
        QCOMPARE(MobileHistorySync::sessionInfoWaitMs(200000), 0);
    }

    void testThemeModeOutOfRangeFallsBackToSystem() {
        QSettings settings;
        const QVariant previous = settings.value(QStringLiteral("appearance/themeMode"));
        settings.setValue(QStringLiteral("appearance/themeMode"), 7);
        settings.sync();

        ThemeManager theme;
        QCOMPARE(theme.themeMode(), int(ThemeManager::SystemTheme));
        QCOMPARE(QSettings().value(QStringLiteral("appearance/themeMode")).toInt(), int(ThemeManager::SystemTheme));

        theme.setThemeMode(-1);
        QCOMPARE(theme.themeMode(), int(ThemeManager::SystemTheme));
        QCOMPARE(QSettings().value(QStringLiteral("appearance/themeMode")).toInt(), int(ThemeManager::SystemTheme));

        theme.setThemeMode(5);
        QCOMPARE(theme.themeMode(), int(ThemeManager::SystemTheme));
        QCOMPARE(QSettings().value(QStringLiteral("appearance/themeMode")).toInt(), int(ThemeManager::SystemTheme));

        settings.setValue(QStringLiteral("appearance/themeMode"),
                          previous.isValid() ? previous : QVariant(int(ThemeManager::SystemTheme)));
        settings.sync();
    }

    void testUiScaleClampsAndPersists() {
        QSettings settings;
        const QVariant previous = settings.value(QStringLiteral("appearance/uiScale"));
        settings.setValue(QStringLiteral("appearance/uiScale"), 250);
        settings.sync();

        ThemeManager theme;
        QCOMPARE(theme.uiScale(), 100);
        QCOMPARE(QSettings().value(QStringLiteral("appearance/uiScale")).toInt(), 100);

        theme.setUiScale(50);
        QCOMPARE(theme.uiScale(), 100);
        QCOMPARE(QSettings().value(QStringLiteral("appearance/uiScale")).toInt(), 100);

        theme.setUiScale(113);
        QCOMPARE(theme.uiScale(), 115);
        QCOMPARE(QSettings().value(QStringLiteral("appearance/uiScale")).toInt(), 115);

        theme.setUiScale(150);
        QCOMPARE(theme.uiScale(), 150);
        QCOMPARE(QSettings().value(QStringLiteral("appearance/uiScale")).toInt(), 150);

        QCOMPARE(ThemeManager::clampUiScale(0), 100);
        QCOMPARE(ThemeManager::clampUiScale(80), 80);
        QCOMPARE(ThemeManager::clampUiScale(500), 100);
        QCOMPARE(ThemeManager::uiScaleFactor(80), QByteArray("0.8"));
        QCOMPARE(ThemeManager::uiScaleFactor(100), QByteArray("1"));
        QCOMPARE(ThemeManager::uiScaleFactor(125), QByteArray("1.25"));

        settings.setValue(QStringLiteral("appearance/uiScale"),
                          previous.isValid() ? previous : QVariant(100));
        settings.sync();
    }

    void testSystemFontInheritance() {
        ThemeManager theme;
        QSignalSpy spy(&theme, &ThemeManager::systemFontFamilyChanged);

        QString initialFont = theme.systemFontFamily();
        QVERIFY(!initialFont.isEmpty());

        theme.setSystemFontFamily("Cantarell");
        QCOMPARE(theme.systemFontFamily(), QString("Cantarell"));
        QCOMPARE(QGuiApplication::font().family(), QString("Cantarell"));
        QCOMPARE(spy.count(), 1);

        theme.setSystemFontFamily("Inter");
        QCOMPARE(theme.systemFontFamily(), QString("Inter"));
        QCOMPARE(QGuiApplication::font().family(), QString("Inter"));
        QCOMPARE(spy.count(), 2);
    }

    void testAuthLifecycle() {
        ZaloClient client;
        QCOMPARE(client.isLoggedIn(), false);

        client.loginWithPhone("0988123456", "SecurePass123", true);
        QCOMPARE(client.isLoggedIn(), false);
        QVERIFY(client.hasLoginError());
        QVERIFY(!client.loginStatusMessage().isEmpty());

        client.clearLoginError();
        QCOMPARE(client.hasLoginError(), false);

        QSignalSpy logoutSpy(&client, &ZaloClient::loginStateChanged);
        client.logout();
        QCOMPARE(client.isLoggedIn(), false);
        QCOMPARE(client.currentConversationId(), QString(""));
        QCOMPARE(client.conversationModel()->rowCount(), 0);
        QCOMPARE(logoutSpy.count(), 1);
    }

    void testConversationNavigation() {
        ZaloClient client;
        auto convModel = client.conversationModel();
        QVERIFY(convModel != nullptr);

        convModel->setCategoryFilter("");
        convModel->addConversation({
            "test-1", "Hỗ trợ khách hàng", "Xin chào", "10:00", 0, true, false, "", "priority", ""
        });
        convModel->addConversation({
            "test-2", "Thông báo tiện ích", "Tin mới", "09:00", 0, true, false, "", "other", ""
        });
        QCOMPARE(convModel->rowCount(), 2);

        convModel->setCategoryFilter("priority");
        QCOMPARE(convModel->activeCategory(), QString("priority"));
        int priorityCount = convModel->rowCount();
        QCOMPARE(priorityCount, 1);

        convModel->setCategoryFilter("other");
        QCOMPARE(convModel->activeCategory(), QString("other"));
        int otherCount = convModel->rowCount();
        QCOMPARE(otherCount, 1);

        convModel->setCategoryFilter("");
        QCOMPARE(convModel->activeCategory(), QString(""));
        QCOMPARE(convModel->rowCount(), priorityCount + otherCount);

        convModel->setSearchFilter("Hỗ trợ");
        QCOMPARE(convModel->rowCount(), 1);
        convModel->setSearchFilter("");
    }

    void testChatAndMessageSending() {
        ZaloClient client;
        auto msgModel = client.messageModel();
        QVERIFY(msgModel != nullptr);

        client.selectConversation("cloud-me", "My Documents", "qrc:/Sen/assets/icons/sen-icon.svg");
        QCOMPARE(client.currentConversationId(), QString("cloud-me"));
        QCOMPARE(client.currentConversationName(), QString("My Documents"));

        int initialMsgCount = msgModel->rowCount();
        QVERIFY(initialMsgCount >= 0);

        QSignalSpy sendSpy(&client, &ZaloClient::messageSent);
        client.sendMessage("Ghi chú tài liệu cá nhân trên Cloud");
        QCOMPARE(sendSpy.count(), 1);
        QCOMPARE(msgModel->rowCount(), initialMsgCount + 1);

        QModelIndex lastIdx = msgModel->index(initialMsgCount);
        QCOMPARE(msgModel->data(lastIdx, MessageModel::TextRole).toString(),
                 QString("Ghi chú tài liệu cá nhân trên Cloud"));
        QCOMPARE(msgModel->data(lastIdx, MessageModel::IsMineRole).toBool(), true);

        client.openWelcomeScreen();
        QCOMPARE(client.currentConversationId(), QString(""));
    }

    void testZaPrivacyFeatures() {
        ZaloClient client;

        client.setBlockTyping(true);
        QCOMPARE(client.blockTyping(), true);
        client.setBlockTyping(false);
        QCOMPARE(client.blockTyping(), false);

        client.setBlockDelivered(true);
        QCOMPARE(client.blockDelivered(), true);
        client.setBlockDelivered(false);
        QCOMPARE(client.blockDelivered(), false);

        client.setBlockSeen(true);
        QCOMPARE(client.blockSeen(), true);
        client.setBlockSeen(false);
        QCOMPARE(client.blockSeen(), false);

    }

    void testZaSoundsFeatures() {
        ZaloClient client;

        client.setSelectedRingtone("ring1");
        QCOMPARE(client.selectedRingtone(), QString("ring1"));

        client.setSelectedNotiSound("ding");
        QCOMPARE(client.selectedNotiSound(), QString("ding"));

        client.playSoundPreview("ringtone", "ring1");
        QCOMPARE(client.isPreviewPlaying(), true);
        QCOMPARE(client.currentPreviewSound(), QString("ring1"));

        client.stopSoundPreview();
        QCOMPARE(client.isPreviewPlaying(), false);
    }

    void testModals() {
        ZaloClient client;

        client.openSettings("appearance");
        QCOMPARE(client.showSettingsModal(), true);
        QCOMPARE(client.settingsInitialTab(), QString("appearance"));
        client.closeSettings();
        QCOMPARE(client.showSettingsModal(), false);

        client.openUserProfile();
        QCOMPARE(client.showUserProfileModal(), true);
        client.closeUserProfile();
        QCOMPARE(client.showUserProfileModal(), false);

    }

    void testVoiceClipActionBoundary() {
        const int max = Sen::Core::Media::VoiceRecorder::kMaxDurationMs;
        QCOMPARE(Sen::Core::Media::voiceClipAction(max - 1, "a", "b"),
                 Sen::Core::Media::VoiceClipAction::Send);
        QCOMPARE(Sen::Core::Media::voiceClipAction(max, "a", "a"),
                 Sen::Core::Media::VoiceClipAction::Send);
        QCOMPARE(Sen::Core::Media::voiceClipAction(max, "a", "b"),
                 Sen::Core::Media::VoiceClipAction::Discard);
    }

    void testConversationsWithUnreadMatching() {
        Sen::Core::Offline::ZaloOfflineStore store;
        store.clearCache();
        auto conv = [](const QString& id, int unread) {
            ConversationItem item;
            item.id = id;
            item.unreadCount = unread;
            return item;
        };
        QVERIFY(store.saveConversation(conv("c-mention", 1)));
        QVERIFY(store.saveConversation(conv("c-read", 1)));
        QVERIFY(store.saveConversation(conv("c-clean", 0)));
        QVERIFY(store.saveConversation(conv("c-old", 1)));
        QVERIFY(store.saveReadPoint("c-mention", "100"));
        QVERIFY(store.saveReadPoint("c-read", "2000"));
        QVERIFY(store.saveReadPoint("c-clean", "100"));
        QVERIFY(store.saveReadPoint("c-old", "3000"));

        auto save = [&store](const QString& convId, const QString& id, bool mine, bool recalled,
                             const QJsonObject& raw) {
            MessageItem m;
            m.id = id;
            m.text = "fixture";
            m.messageType = "text";
            m.senderName = "Fixture";
            m.isMine = mine;
            m.isRecalled = recalled;
            m.ts = id.toLongLong();
            QVERIFY(store.saveMessage(convId, m, raw));
        };
        const QJsonObject mention{{"mentions", QJsonArray{QJsonObject{{"uid", "me"}}}}};
        const QJsonObject other{{"mentions", QJsonArray{QJsonObject{{"uid", "someone"}}}}};
        save("c-mention", "1200", false, false, mention);
        save("c-read", "1100", false, false, mention);
        save("c-clean", "2200", false, false, mention);
        save("c-old", "1150", false, false, mention);
        save("c-mention", "1300", true, false, mention);
        save("c-mention", "1400", false, true, mention);

        const QString myUid = QStringLiteral("me");
        const auto found = store.conversationsWithUnreadMatching([&myUid](const QJsonObject& raw) {
            for (const QJsonValue& v : raw.value("mentions").toArray()) {
                const QString uid = v.toObject().value("uid").toVariant().toString();
                if (!uid.isEmpty() && (uid == myUid || uid == "-1")) return true;
            }
            return false;
        });
        QCOMPARE(found, QSet<QString>{QStringLiteral("c-mention")});

        const auto unrelated = store.conversationsWithUnreadMatching([](const QJsonObject&) { return false; });
        QVERIFY(unrelated.isEmpty());
        QVERIFY(store.conversationsWithUnreadMatching({}).isEmpty());
    }

    void testLatestOwnMessageIdAtOrBeforeInOfflineStore() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Sen::Core::Offline::ZaloOfflineStore store;
        QVERIFY(store.initializeDatabase(tmp.filePath(QStringLiteral("offline.db"))));
        auto saveMsg = [&store](const QString& convId, const QString& id, qint64 ts, bool isMine) {
            MessageItem m;
            m.id = id;
            m.cliMsgId = QStringLiteral("cli-") + id;
            m.senderId = isMine ? QStringLiteral("u-me") : QStringLiteral("u-peer");
            m.isMine = isMine;
            m.messageType = QStringLiteral("text");
            m.text = QStringLiteral("msg ") + id;
            m.ts = ts;
            QCOMPARE(store.saveMessage(convId, m), !id.startsWith(QLatin1String("local-")));
        };
        const QString conv1 = QStringLiteral("conv-1");
        const QString conv2 = QStringLiteral("conv-2");
        saveMsg(conv1, QStringLiteral("200"), 1000, true);
        saveMsg(conv1, QStringLiteral("201"), 1500, false);
        saveMsg(conv1, QStringLiteral("202"), 2000, true);
        saveMsg(conv1, QStringLiteral("local-9"), 2500, true);
        saveMsg(conv2, QStringLiteral("300"), 1800, true);
        QCOMPARE(store.latestOwnMessageIdAtOrBefore(conv1, 0), QString());
        QCOMPARE(store.latestOwnMessageIdAtOrBefore(conv1, 999), QString());
        QCOMPARE(store.latestOwnMessageIdAtOrBefore(conv1, 1000), QStringLiteral("200"));
        QCOMPARE(store.latestOwnMessageIdAtOrBefore(conv1, 1500), QStringLiteral("200"));
        QCOMPARE(store.latestOwnMessageIdAtOrBefore(conv1, 2000), QStringLiteral("202"));
        QCOMPARE(store.latestOwnMessageIdAtOrBefore(conv1, 3000), QStringLiteral("202"));
        QCOMPARE(store.latestOwnMessageIdAtOrBefore(conv2, 2000), QStringLiteral("300"));
        QCOMPARE(store.latestOwnMessageIdAtOrBefore(QStringLiteral("missing"), 3000), QString());
    }

    void testOfflineCountIncomingAfter() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Sen::Core::Offline::ZaloOfflineStore store;
        QVERIFY(store.initializeDatabase(tmp.filePath(QStringLiteral("offline.db"))));
        const QString conv = QStringLiteral("conv-count");
        QCOMPARE(store.countIncomingAfter(conv, 200), -1);
        auto saveMsg = [&store, &conv](const QString& id, bool isMine, bool isRecalled = false) {
            MessageItem m;
            m.id = id;
            m.cliMsgId = QStringLiteral("cli-") + id;
            m.senderId = isMine ? QStringLiteral("u-me") : QStringLiteral("u-peer");
            m.isMine = isMine;
            m.isRecalled = isRecalled;
            m.messageType = QStringLiteral("text");
            m.text = QStringLiteral("msg ") + id;
            m.ts = id.toLongLong();
            QCOMPARE(store.saveMessage(conv, m), !id.startsWith(QLatin1String("local-")));
        };
        saveMsg(QStringLiteral("201"), false);
        saveMsg(QStringLiteral("202"), false, true);
        saveMsg(QStringLiteral("203"), true);
        saveMsg(QStringLiteral("local-204"), false);
        saveMsg(QStringLiteral("210"), false);
        QCOMPARE(store.countIncomingAfter(conv, 200), 2);
        QCOMPARE(store.countIncomingAfter(conv, 205), 1);
        QCOMPARE(store.countIncomingAfter(conv, 210), 0);
        QCOMPARE(store.countIncomingAfter(QStringLiteral("missing"), 0), -1);
    }

    void testDeleteMessagesUpToPreservesNewerSyntheticIds() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        Sen::Core::Offline::ZaloOfflineStore store;
        QVERIFY(store.initializeDatabase(tmp.filePath(QStringLiteral("offline.db"))));
        auto saveMsg = [&store](const QString& convId, const QString& id, qint64 ts) {
            MessageItem m;
            m.id = id;
            m.cliMsgId = QStringLiteral("cli-") + id;
            m.senderId = QStringLiteral("u-peer");
            m.messageType = QStringLiteral("text");
            m.text = QStringLiteral("msg ") + id;
            m.ts = ts;
            QCOMPARE(store.saveMessage(convId, m), !id.startsWith(QLatin1String("local-")));
        };
        const QString conv = QStringLiteral("conv-del");
        saveMsg(conv, QStringLiteral("10"), 100);
        saveMsg(conv, QStringLiteral("7_old"), 90);
        saveMsg(conv, QStringLiteral("8_new"), 200);
        saveMsg(conv, QStringLiteral("20"), 300);
        saveMsg(QStringLiteral("other"), QStringLiteral("9_other"), 50);
        QVERIFY(store.deleteMessagesUpTo(conv, QStringLiteral("10")));
        QSet<QString> left;
        for (const auto& m : store.loadMessages(conv)) left.insert(m.id);
        QCOMPARE(left, (QSet<QString>{QStringLiteral("8_new"), QStringLiteral("20")}));
        QVERIFY(store.messageTs(QStringLiteral("9_other")) > 0);
    }

    void testRecalledMessageScrubsOfflineContent() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString dbPath = tmp.filePath(QStringLiteral("offline.db"));
        {
            Sen::Core::Offline::ZaloOfflineStore store;
            QVERIFY(store.initializeDatabase(dbPath));
            QVERIFY(store.ftsAvailable());
            MessageItem m;
            m.id = QStringLiteral("8501");
            m.cliMsgId = QStringLiteral("cli-8501");
            m.senderId = QStringLiteral("u-peer");
            m.senderName = QStringLiteral("Fixture");
            m.text = QStringLiteral("secret fixture caption");
            m.messageType = QStringLiteral("image");
            m.mediaUrl = QStringLiteral("https://cdn.example/fixture.jpg");
            m.href = QStringLiteral("https://cdn.example/fixture.jpg");
            m.fileSize = 123;
            m.ts = 5000;
            const QJsonObject raw{{"msgId", "8501"}, {"cliMsgId", "cli-8501"}, {"globalMsgId", "g-8501"},
                                  {"uidFrom", "u-peer"}, {"idTo", "u-me"}, {"ts", 5000}, {"msgType", "webcontent"},
                                  {"content", QJsonObject{{"title", "secret title"}}},
                                  {"href", "https://cdn.example/fixture.jpg"}};
            QVERIFY(store.saveMessage(QStringLiteral("conv-recall"), m, raw));
            QCOMPARE(store.rawMessage(QStringLiteral("8501")).value("content").toObject().value("title").toString(),
                     QStringLiteral("secret title"));
            QVERIFY(store.markRecalled(QStringLiteral("conv-recall"), QStringLiteral("8501"), QStringLiteral("Message recalled")));
            const QJsonObject scrubbed = store.rawMessage(QStringLiteral("8501"));
            QCOMPARE(scrubbed.value("msgId").toString(), QStringLiteral("8501"));
            QCOMPARE(scrubbed.value("cliMsgId").toString(), QStringLiteral("cli-8501"));
            QVERIFY(scrubbed.value("content").isUndefined());
            QVERIFY(scrubbed.value("href").isUndefined());
            QVERIFY(store.searchMessages(QStringLiteral("secret")).isEmpty());
            const auto rows = store.loadMessages(QStringLiteral("conv-recall"));
            QCOMPARE(rows.size(), 1);
            QVERIFY(rows.first().href.isEmpty());
            QCOMPARE(rows.first().fileSize, qint64(0));
            QVERIFY(rows.first().isRecalled);

            MessageItem recalled = rows.first();
            recalled.isRecalled = true;
            QJsonObject rawAgain = raw;
            QVERIFY(store.saveMessage(QStringLiteral("conv-recall"), recalled, rawAgain));
            QVERIFY(store.rawMessage(QStringLiteral("8501")).value("content").isUndefined());

            QSqlDatabase db = QSqlDatabase::database(store.connectionNameForTesting());
            QSqlQuery q(db);
            QVERIFY(q.exec("INSERT INTO messages (id, conv_id, text, message_type, ts, is_recalled, raw, href, file_size) "
                           "VALUES ('8502', 'conv-recall', 'Message recalled', 'text', 6000, 1, "
                           "'{\"msgId\":\"8502\",\"content\":\"secret legacy\"}', "
                           "'https://cdn.example/legacy', 456);"));
            QVERIFY(q.exec("DELETE FROM meta WHERE key = 'recall_scrub_version';"));
        }
        {
            Sen::Core::Offline::ZaloOfflineStore reopened;
            QVERIFY(reopened.initializeDatabase(dbPath));
            const QJsonObject raw = reopened.rawMessage(QStringLiteral("8502"));
            QCOMPARE(raw.value("msgId").toString(), QStringLiteral("8502"));
            QVERIFY(raw.value("content").isUndefined());
            bool found = false;
            for (const auto& r : reopened.loadMessages(QStringLiteral("conv-recall"))) {
                if (r.id != QStringLiteral("8502")) continue;
                found = true;
                QVERIFY(r.href.isEmpty());
                QCOMPARE(r.fileSize, qint64(0));
            }
            QVERIFY(found);
        }
    }

    void testMobileSyncPartialStatusAndGroupSenderFallback() {
        using Sen::Core::Sync::MobileHistorySync;
        QVERIFY(MobileHistorySync::v2UnfinishedStatus(false, 0).contains(QStringLiteral("hội thoại")));
        QVERIFY(MobileHistorySync::v2UnfinishedStatus(false, 3).contains(QStringLiteral("3")));
        QVERIFY(MobileHistorySync::v2UnfinishedStatus(true, 0).contains(QStringLiteral("conversations")));
        QVERIFY(MobileHistorySync::v2UnfinishedStatus(true, 4).contains(QStringLiteral("4")));

        MobileHistorySync::BackupConversation conv;
        conv.plainId = "g-plain";
        conv.isGroup = true;
        MobileHistorySync::BackupRow row;
        row.globalMsgId = "100";
        row.cliMsgId = "c100";
        row.msgType = 1;
        row.ts = 1234;
        row.senderId = "u-plain";
        row.text = "hello";
        conv.rows.append(row);
        QHash<QString, QString> ids{{"g-plain", "g-noised"}};
        QJsonArray msgs = MobileHistorySync::toMessages(conv, ids, "me", "me-noised", nullptr, 0, -1, nullptr, false);
        QCOMPARE(msgs.size(), 1);
        QCOMPARE(msgs.at(0).toObject().value("uidFrom").toString(), QStringLiteral("u-plain"));
        ids.insert("u-plain", "");
        msgs = MobileHistorySync::toMessages(conv, ids, "me", "me-noised", nullptr, 0, -1, nullptr, false);
        QCOMPARE(msgs.size(), 0);
        ids.insert("u-plain", "u-noised");
        msgs = MobileHistorySync::toMessages(conv, ids, "me", "me-noised", nullptr, 0, -1, nullptr, false);
        QCOMPARE(msgs.size(), 1);
        QCOMPARE(msgs.at(0).toObject().value("uidFrom").toString(), QStringLiteral("u-noised"));

        MobileHistorySync sync(nullptr);
        QHash<QString, QString> meta{{"phone_incremental_failed", "1"}};
        sync.setStoreHooks([](const QStringList&) { return QSet<QString>{}; },
                           [&meta](const QString& k) { return meta.value(k); },
                           [&meta](const QString& k, const QString& v) {
                               if (v.isEmpty()) meta.remove(k);
                               else meta.insert(k, v);
                           });
        QSignalSpy spy(&sync, &MobileHistorySync::stateChanged);
        sync.recordStoreDelta(1, 0, 0, 1);
        sync.finishImportForTesting(false);
        QVERIFY(!meta.contains("phone_history_synced"));
        QCOMPARE(meta.value("phone_incremental_failed"), QStringLiteral("1"));
        QVERIFY(spy.takeLast().at(1).toString().contains(QStringLiteral("1")));

        auto metaGet = [&meta](const QString& k) { return meta.value(k); };
        auto metaSet = [&meta](const QString& k, const QString& v) {
            if (v.isEmpty()) meta.remove(k);
            else meta.insert(k, v);
        };
        auto noStored = [](const QStringList&) { return QSet<QString>{}; };
        MobileHistorySync sync2(nullptr);
        sync2.setStoreHooks(noStored, metaGet, metaSet);
        sync2.recordStoreDelta(1, 0, 0, 0);
        sync2.finishImportForTesting(false);
        QCOMPARE(meta.value("phone_history_synced"), QStringLiteral("1"));
        QVERIFY(!meta.contains("phone_incremental_failed"));

        meta.clear();
        MobileHistorySync sync3(nullptr);
        sync3.setStoreHooks(noStored, metaGet, metaSet);
        sync3.recordStoreDelta(1, 0, 0, 0);
        QSignalSpy spy3(&sync3, &MobileHistorySync::stateChanged);
        sync3.finishImportForTesting(true);
        QVERIFY(meta.isEmpty());
        QCOMPARE(spy3.takeLast().at(0).toInt(), int(MobileHistorySync::PartialDone));
    }

    void testStickerCategoryDetailParsing() {
        const QVariantMap direct = StickerStore::describeCategory(
            5, QJsonObject{{"name", "Fixture Pack"}, {"thumbImg", "http://example.com/i.png"}});
        QCOMPARE(direct.value("id").toInt(), 5);
        QCOMPARE(direct.value("name").toString(), QStringLiteral("Fixture Pack"));
        QCOMPARE(direct.value("iconUrl").toString(), QStringLiteral("https://example.com/i.png"));
        const QVariantMap nested = StickerStore::describeCategory(
            9, QJsonObject{{"cate", QJsonObject{{"name", "Nested"}, {"iconUrl", "https://example.com/n.png"}}}});
        QCOMPARE(nested.value("id").toInt(), 9);
        QCOMPARE(nested.value("name").toString(), QStringLiteral("Nested"));
        QCOMPARE(nested.value("iconUrl").toString(), QStringLiteral("https://example.com/n.png"));
        QVERIFY(StickerStore::describeCategory(5, QJsonObject{}).isEmpty());
    }

    void testRemoteImageFormatAllowlist() {
        QVERIFY(MediaUtils::isAllowedImageFormat(QByteArrayLiteral("jpeg")));
        QVERIFY(!MediaUtils::isAllowedImageFormat(QByteArrayLiteral("svg")));
        QImage pixel(2, 2, QImage::Format_RGB32);
        pixel.fill(Qt::white);
        QByteArray png;
        QBuffer pngBuf(&png);
        QVERIFY(pngBuf.open(QIODevice::WriteOnly));
        QVERIFY(pixel.save(&pngBuf, "PNG"));
        QVERIFY(MediaUtils::isAllowedImageBytes(png));
        const QByteArray svg = QByteArrayLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"2\" height=\"2\"><rect width=\"2\" height=\"2\"/></svg>");
        QVERIFY(!MediaUtils::isAllowedImageBytes(svg));
        QVERIFY(!MediaUtils::isAllowedImageBytes(QByteArrayLiteral("not an image")));
        QVERIFY(!MediaUtils::isAllowedImageBytes(QByteArray()));
    }

    void testLeftWholeKeepsSurrogatePairs() {
        QCOMPARE(leftWhole(QStringLiteral("abcdef"), 3), QStringLiteral("abc"));
        const QString emoji = QString::fromUtf8("😀x");
        QCOMPARE(emoji.size(), 3);
        QCOMPARE(leftWhole(emoji, 1), QString());
        QCOMPARE(leftWhole(emoji, 2), QString::fromUtf8("😀"));
        QCOMPARE(leftWhole(emoji, 3), emoji);
    }

    void testLockedGroupKeepsNoDraft() {
        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-dl-me"));
        auto group = [](const QString& name, const QString& creator, int locked) {
            QJsonObject g{{"name", name}, {"totalMember", 3}, {"creatorId", creator},
                          {"memVerList", QJsonArray{QStringLiteral("u-dl-me"), creator}}};
            if (locked >= 0) g.insert("setting", QJsonObject{{"lockSendMsg", locked}});
            return g;
        };
        client.applyGroupInfoForTesting(QJsonObject{
            {QStringLiteral("g-dl-lock"), group(QStringLiteral("Fixture Locked"), QStringLiteral("u-dl-owner"), 1)},
            {QStringLiteral("g-dl-own"), group(QStringLiteral("Fixture Own"), QStringLiteral("u-dl-me"), 1)},
            {QStringLiteral("g-dl-late"), group(QStringLiteral("Fixture Late"), QStringLiteral("u-dl-owner"), -1)},
        });

        client.setDraft(QStringLiteral("g-dl-lock"), QStringLiteral("u"));
        QVERIFY(client.draftFor(QStringLiteral("g-dl-lock")).isEmpty());
        client.reloadDraftsForTesting();
        QVERIFY(client.draftFor(QStringLiteral("g-dl-lock")).isEmpty());

        client.setDraft(QStringLiteral("g-dl-own"), QStringLiteral("fixture own draft"));
        QCOMPARE(client.draftFor(QStringLiteral("g-dl-own")), QStringLiteral("fixture own draft"));

        client.setDraft(QStringLiteral("g-dl-late"), QStringLiteral("fixture late draft"));
        QCOMPARE(client.draftFor(QStringLiteral("g-dl-late")), QStringLiteral("fixture late draft"));
        client.applyGroupInfoForTesting(QJsonObject{
            {QStringLiteral("g-dl-late"), group(QStringLiteral("Fixture Late"), QStringLiteral("u-dl-owner"), 1)},
        });
        QVERIFY(client.draftFor(QStringLiteral("g-dl-late")).isEmpty());
        client.reloadDraftsForTesting();
        QVERIFY(client.draftFor(QStringLiteral("g-dl-late")).isEmpty());

        client.setDraft(QStringLiteral("g-dl-late"), QStringLiteral("fixture removed draft"));
        client.handleGroupControlForTesting(QStringLiteral("remove_member"), QJsonObject{
            {"groupId", QStringLiteral("g-dl-late")}, {"sourceId", QStringLiteral("u-dl-owner")},
            {"updateMembers", QJsonArray{QJsonObject{{"id", QStringLiteral("u-dl-me")}, {"dName", QStringLiteral("Me")}}}},
        });
        QVERIFY(client.draftFor(QStringLiteral("g-dl-late")).isEmpty());
        client.reloadReadOnlyForTesting();
        QVERIFY(client.draftFor(QStringLiteral("g-dl-late")).isEmpty());

        client.setDraft(QStringLiteral("g-dl-own"), QString());
    }

    void testCanSendFilesKeepsUnsendable() {
        ZaloClient client;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("fixture.txt"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("fixture");
        file.close();
        const QString url = QUrl::fromLocalFile(path).toString();
        const QString missing = QUrl::fromLocalFile(dir.filePath(QStringLiteral("missing.txt"))).toString();

        client.setLoggedInForTesting(false);
        QVERIFY(!client.canSendFiles({url}));
        client.setLoggedInForTesting(true);
        QVERIFY(client.canSendFiles({url}));
        QVERIFY(!client.canSendFiles({url, missing}));
        client.setLoggedInForTesting(false);
    }

    void testMarkColdThreadReadUsesStoredTail() {
        ZaloClient client;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QVERIFY(client.offlineStore()->initializeDatabase(tmp.filePath(QStringLiteral("offline.db"))));
        const QString uid = QStringLiteral("u-rp-cold");
        client.setMyUidForTesting(uid);
        client.offlineStore()->bindOwner(uid);
        const QString conv = QStringLiteral("conv-cold");
        ConversationItem item;
        item.id = conv; item.name = QStringLiteral("Cold"); item.unreadCount = 1;
        client.conversationModel()->addConversation(item);
        for (const QString& id : {QStringLiteral("800"), QStringLiteral("801"), QStringLiteral("802")}) {
            MessageItem m;
            m.id = id;
            m.cliMsgId = QStringLiteral("cli-") + id;
            m.senderId = QStringLiteral("u-peer");
            m.messageType = QStringLiteral("text");
            m.text = QStringLiteral("stored");
            m.ts = 1000 + id.toLongLong();
            QVERIFY(client.offlineStore()->saveMessage(conv, m));
        }
        client.setLoggedInForTesting(false);
        QCOMPARE(client.messageModel()->threadSize(conv), 0);
        client.markThreadReadForTesting(conv);
        QCOMPARE(client.readPointForTesting(conv), 802ULL);
        QCOMPARE(client.conversationModel()->conversation(conv).unreadCount, 0);
    }

    void testHistoryLoadingResetsOnSwitch() {
        ZaloClient client;
        client.setLoadingHistoryForTesting(true);
        client.selectConversation(QStringLiteral("conv-history-reset"), QString(), QString());
        QVERIFY(!client.isLoadingHistory());
        client.setLoadingHistoryForTesting(true);
        client.openWelcomeScreen();
        QVERIFY(!client.isLoadingHistory());
    }

    void testMediaCaptionsAndFriendNotices() {
        using Sen::Core::Network::sanitizeMediaCaption;
        const QString cdnUrl = QStringLiteral("https://f1-zpg-r.zdn.vn/12345/photo.jpg");
        QCOMPARE(sanitizeMediaCaption(cdnUrl, {cdnUrl}), QString());
        QCOMPARE(sanitizeMediaCaption(QStringLiteral("www.example.com/pic.jpg")), QString());
        QCOMPARE(sanitizeMediaCaption(QStringLiteral("f2-zpg-r.zdn.vn/abc/img.png")), QString());
        QCOMPARE(sanitizeMediaCaption(QStringLiteral("Chuyến đi vui\n") + cdnUrl, {cdnUrl}),
                 QStringLiteral("Chuyến đi vui"));
        QCOMPARE(sanitizeMediaCaption(QStringLiteral("[Hình ảnh]")), QString());
        const QString androidPath = QStringLiteral(
            "/storage/emulated/0/Android/data/com.zing.zalo/files/zalo/semicache/chat_small_file_dl/c793f4eb9608ffcb9ea38390a1305593.jpg");
        const QString iosPath = QStringLiteral(
            "/var/mobile/Containers/Data/Application/1234-ABCD/Library/Caches/zalo/photo.heic");
        const QString contentUri = QStringLiteral("content://media/external/images/media/12345");
        const QString winPath = QStringLiteral("C:\\Users\\Alice\\AppData\\Local\\ZaloPC\\cache\\img.png");
        QCOMPARE(sanitizeMediaCaption(androidPath), QString());
        QCOMPARE(sanitizeMediaCaption(iosPath), QString());
        QCOMPARE(sanitizeMediaCaption(contentUri), QString());
        QCOMPARE(sanitizeMediaCaption(winPath), QString());
        QCOMPARE(sanitizeMediaCaption(androidPath + QStringLiteral("\nBiên lai chuyển khoản")),
                 QStringLiteral("Biên lai chuyển khoản"));
        QCOMPARE(sanitizeMediaCaption(QStringLiteral("Đi chơi 20/11/2026")),
                 QStringLiteral("Đi chơi 20/11/2026"));
        QCOMPARE(sanitizeMediaCaption(QStringLiteral("/help")), QStringLiteral("/help"));
        QVERIFY(isBareMediaUrl(QStringLiteral("dlfl.vn/abc.jpg")));
        QVERIFY(isBareMediaUrl(QStringLiteral("dlfl.me/abc.jpg")));

        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.setAppLanguage(QStringLiteral("vi"));

        const QJsonObject actionListMsg{
            {"msgId", "m-fr-1"},
            {"uidFrom", "u-andy"},
            {"idTo", "u-me"},
            {"ts", "1700000001000"},
            {"msgType", "webchat"},
            {"content", QJsonObject{
                {"action", "msginfo.actionlist"},
                {"title", QString::fromUtf8("Bạn vừa kết bạn với Andy Tran")},
                {"params", QJsonObject{
                    {"msg", QJsonObject{
                        {"vi", QString::fromUtf8("Bạn vừa kết bạn với %1$s")},
                        {"en", "You just became friends with %1$s"}}},
                    {"highLightsV2", QJsonArray{QJsonObject{{"type", 0}, {"uid", "u-andy"}, {"dpn", "Andy Tran"}}}}
                }}
            }}
        };
        const auto item1 = client.toMessageItemForTesting(actionListMsg, false);
        QCOMPARE(item1.messageType, QStringLiteral("system"));
        QCOMPARE(item1.text, QString::fromUtf8("Bạn vừa kết bạn với Andy Tran"));

        const QJsonObject webContentNoType9{
            {"msgId", "m-fr-2"},
            {"uidFrom", "u-andy"},
            {"idTo", "u-me"},
            {"ts", "1700000002000"},
            {"msgType", "chat.webcontent"},
            {"content", QJsonObject{
                {"title", QString::fromUtf8("Bạn vừa kết bạn với Andy Tran")},
                {"params", QJsonObject{
                    {"type", 1},
                    {"customMsg", QJsonObject{
                        {"msg", QJsonObject{{"vi", QString::fromUtf8("Bạn vừa kết bạn với Andy Tran")}}}
                    }}
                }}
            }}
        };
        const auto item2 = client.toMessageItemForTesting(webContentNoType9, false);
        QCOMPARE(item2.messageType, QStringLiteral("system"));
        QCOMPARE(item2.text, QString::fromUtf8("Bạn vừa kết bạn với Andy Tran"));

        const QJsonObject plainFriendMsg{
            {"msgId", "m-fr-3"},
            {"uidFrom", "u-andy"},
            {"idTo", "u-me"},
            {"ts", "1700000003000"},
            {"msgType", "webchat"},
            {"content", QString::fromUtf8("Bạn vừa kết bạn với Andy Tran")}
        };
        const auto item3 = client.toMessageItemForTesting(plainFriendMsg, false);
        QCOMPARE(item3.messageType, QStringLiteral("system"));
        QCOMPARE(item3.text, QString::fromUtf8("Bạn vừa kết bạn với Andy Tran"));

        const QJsonObject rawPhoto{
            {"msgId", "m-photo-1"},
            {"uidFrom", "u-peer"},
            {"idTo", "u-me"},
            {"ts", "1700000006000"},
            {"msgType", "chat.photo"},
            {"content", QJsonObject{
                {"title", cdnUrl},
                {"description", QStringLiteral("f1-zpg-r.zdn.vn/12345/photo.jpg")},
                {"href", cdnUrl},
                {"thumb", QStringLiteral("https://b1-zpg-r.zdn.vn/12345/thumb.jpg")}
            }}
        };
        const auto parsedPhoto = client.toMessageItemForTesting(rawPhoto, false);
        QCOMPARE(parsedPhoto.messageType, QStringLiteral("image"));
        QCOMPARE(parsedPhoto.text, QString());

        const QJsonObject phonePhoto{
            {"msgId", "m-photo-android"},
            {"uidFrom", "u-peer"},
            {"idTo", "u-me"},
            {"ts", "1700000009000"},
            {"msgType", "chat.photo"},
            {"content", QJsonObject{
                {"title", androidPath},
                {"href", cdnUrl},
                {"thumb", cdnUrl}
            }}
        };
        const auto parsedPhonePhoto = client.toMessageItemForTesting(phonePhoto, false);
        QCOMPARE(parsedPhonePhoto.messageType, QStringLiteral("image"));
        QCOMPARE(parsedPhonePhoto.text, QString());

        const QJsonObject quotedPhonePhoto{
            {"msgId", "m-quote-android"},
            {"uidFrom", "u-me"},
            {"idTo", "u-peer"},
            {"ts", "1700000010000"},
            {"msgType", "webchat"},
            {"content", "Ok"},
            {"quote", QJsonObject{
                {"cliMsgType", 2},
                {"msg", androidPath},
                {"attach", QJsonObject{{"href", cdnUrl}, {"title", androidPath}}}
            }}
        };
        const auto parsedQuote = client.toMessageItemForTesting(quotedPhonePhoto, false);
        QVERIFY(!parsedQuote.quoteText.contains(QStringLiteral("/storage/emulated")));
        QVERIFY(parsedQuote.quoteText == QStringLiteral("[Hình ảnh]") || parsedQuote.quoteText == QStringLiteral("[Photo]"));

        MessageModel model;
        MessageItem polluted1;
        polluted1.id = QStringLiteral("p-1");
        polluted1.senderId = QStringLiteral("u-peer");
        polluted1.messageType = QStringLiteral("image");
        polluted1.mediaUrl = cdnUrl;
        polluted1.href = cdnUrl;
        polluted1.text = cdnUrl;
        polluted1.ts = 1700000007000LL;
        MessageItem polluted2 = polluted1;
        polluted2.id = QStringLiteral("p-2");
        polluted2.text = QString();
        polluted2.ts = 1700000008000LL;
        model.loadConversation(QStringLiteral("u-peer"));
        model.mergeMessages(QStringLiteral("u-peer"), {polluted1, polluted2});
        QCOMPARE(model.data(model.index(0), MessageModel::TextRole).toString(), QString());
        QCOMPARE(model.data(model.index(0), MessageModel::RichTextRole).toString(), QString());
        QCOMPARE(model.data(model.index(0), MessageModel::MediaRunRole).toList().size(), 2);

        MessageItem phoneCached = parsedPhonePhoto;
        phoneCached.text = androidPath;
        model.mergeMessages(QStringLiteral("u-peer"), {phoneCached});
        const int phoneRow = model.rowCount() - 1;
        QCOMPARE(model.data(model.index(phoneRow), MessageModel::TextRole).toString(), QString());
        QCOMPARE(model.data(model.index(phoneRow), MessageModel::RichTextRole).toString(), QString());

        using Sen::Core::Sync::MobileHistorySync;
        MobileHistorySync::BackupConversation conv;
        conv.plainId = QStringLiteral("g-plain");
        conv.isGroup = true;
        MobileHistorySync::BackupRow row;
        row.globalMsgId = QStringLiteral("200");
        row.cliMsgId = QStringLiteral("c200");
        row.msgType = 3;
        row.ts = 1234;
        row.senderId = QStringLiteral("u-plain");
        row.text = cdnUrl;
        row.hasParsedBin = true;
        MobileHistorySync::BackupRow row2;
        row2.globalMsgId = QStringLiteral("201");
        row2.cliMsgId = QStringLiteral("c201");
        row2.msgType = 3;
        row2.ts = 1235;
        row2.senderId = QStringLiteral("u-plain");
        row2.hasParsedBin = true;
        Sen::Core::Crypto::AttachmentData attach;
        attach.type = "chat.photo";
        attach.title = androidPath.toStdString();
        attach.href = cdnUrl.toStdString();
        attach.thumb = cdnUrl.toStdString();
        attach.description = "Biên lai";
        row2.parsedBin.attachs.push_back(attach);
        conv.rows = {row, row2};
        QHash<QString, QString> ids{{"g-plain", "g-noised"}, {"u-plain", "u-noised"}};
        const QJsonArray msgs = MobileHistorySync::toMessages(conv, ids, "me", "me-noised", nullptr, 0, -1, nullptr, false);
        QCOMPARE(msgs.size(), 2);
        const QJsonObject firstContent = msgs.at(0).toObject().value("content").toObject();
        QCOMPARE(firstContent.value("href").toString(), cdnUrl);
        QCOMPARE(firstContent.value("thumb").toString(), cdnUrl);
        const QJsonObject secondContent = msgs.at(1).toObject().value("content").toObject();
        QVERIFY(secondContent.value("title").toString().isEmpty());
        QCOMPARE(secondContent.value("description").toString(), QStringLiteral("Biên lai"));
    }

    void testGroupCallCardsAndServerText() {
        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.setAppLanguage(QStringLiteral("vi"));

        const QJsonObject endedMsg{
            {"msgId", "m-gcall-end"}, {"uidFrom", "u-peer"}, {"idTo", "g1"},
            {"ts", "1700000020000"}, {"msgType", "webchat"}, {"content", "Group call ended"}
        };
        const auto ended = client.toMessageItemForTesting(endedMsg, true);
        QCOMPARE(ended.messageType, QStringLiteral("call"));
        QCOMPARE(ended.text, QString::fromUtf8("Cuộc gọi nhóm đã kết thúc"));
        QVERIFY(ended.extra.value("group").toBool());

        const QJsonObject recommended{
            {"msgId", "m-gcall-start"}, {"uidFrom", "u-peer"}, {"idTo", "g1"},
            {"ts", "1700000021000"}, {"msgType", "chat.recommended"},
            {"content", QJsonObject{{"title", "sendGroupCallMessage"}, {"href", "https://zalo.me/x"}}}
        };
        const auto started = client.toMessageItemForTesting(recommended, true);
        QCOMPARE(started.messageType, QStringLiteral("call"));
        QCOMPARE(started.text, QString::fromUtf8("Cuộc gọi nhóm đến"));
        QVERIFY(started.extra.value("group").toBool());
        QVERIFY(started.href.isEmpty());

        const QJsonObject actionListMsg{
            {"msgId", "m-proto"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
            {"ts", "1700000022000"}, {"msgType", "webchat"},
            {"content", QJsonObject{{"action", "msginfo.actionlist"}, {"title", "sendGroupCallMessage"}}}
        };
        const auto proto = client.toMessageItemForTesting(actionListMsg, false);
        QCOMPARE(proto.messageType, QStringLiteral("system"));
        QCOMPARE(proto.text, QString::fromUtf8("Thông báo hệ thống"));
    }

    void testMuteWindowAndReplayRules() {
        using namespace Sen::Core::Network::Detail;
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const auto skewed = muteWindowFor(3600, 1, 0, now - 1000, now - 1000, now);
        QVERIFY(skewed.muted);
        QCOMPARE(skewed.untilMs, (now + 3600) * 1000);
        QVERIFY(!muteWindowFor(60, 1, 0, now - 7200, now, now).muted);
        const auto zeroStart = muteWindowFor(3600, 1, 0, now, 0, now);
        QVERIFY(zeroStart.muted);
        QCOMPARE(zeroStart.untilMs, (now + 3600) * 1000);
        QVERIFY(!muteWindowFor(0, 1, now, now, now, now).muted);
        QVERIFY(muteWindowFor(-1, 1, 0, 0, 0, now).muted);
        QCOMPARE(muteWindowFor(-1, 1, 0, 0, 0, now).untilMs, qint64(0));

        ZaloClient client;
        const quint64 epoch0 = client.muteSyncEpochForTesting();
        client.handleSyncControlForTesting(
            "mute", "set",
            QJsonObject{{"toId", "u-expired"}, {"duration", 60}, {"muteMode", 1},
                        {"systemTime", now - 7200}, {"currentTime", now}},
            false);
        QVERIFY(!client.isThreadMutedForTesting("u-expired"));
        client.handleSyncControlForTesting(
            "mute", "set",
            QJsonObject{{"toId", "u-replay"}, {"duration", 3600}, {"muteMode", 1},
                        {"systemTime", now}, {"currentTime", now}},
            true);
        QVERIFY(!client.isThreadMutedForTesting("u-replay"));
        client.handleSyncControlForTesting(
            "mute", "set",
            QJsonObject{{"toId", "u-hour"}, {"duration", 3600}, {"muteMode", 1},
                        {"systemTime", now}, {"currentTime", now}},
            false);
        QVERIFY(client.isThreadMutedForTesting("u-hour"));
        QVERIFY(client.muteSyncEpochForTesting() > epoch0);
        client.handleSyncControlForTesting("mute", "unset", QJsonObject{{"toId", "u-hour"}}, false);
        QVERIFY(!client.isThreadMutedForTesting("u-hour"));
    }

    void testRecallOnlyFromOriginalSender() {
        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        const QJsonObject original{{"msgId", "9100"}, {"cliMsgId", "c9100"}, {"uidFrom", "u-original"},
                                   {"idTo", "g-recall"}, {"ts", "1700000000000"}, {"msgType", "webchat"},
                                   {"content", "top secret"}};
        const QJsonObject spoofed{{"msgId", "9101"}, {"cliMsgId", "c9101"}, {"uidFrom", "u-spoofer"},
                                  {"idTo", "g-recall"}, {"ts", "1700000001000"}, {"msgType", "chat.undo"},
                                  {"content", QJsonObject{{"globalMsgId", "9100"}, {"deleteMsg", 1}}}};
        client.handleIncomingMessagesForTesting(QJsonArray{original, spoofed}, true, true);
        const MessageItem kept = client.messageModel()->message(QStringLiteral("g-recall"), QStringLiteral("9100"));
        QCOMPARE(kept.text, QStringLiteral("top secret"));
        QVERIFY(!kept.isRecalled);

        const QJsonObject genuine{{"msgId", "9102"}, {"cliMsgId", "c9102"}, {"uidFrom", "u-original"},
                                  {"idTo", "g-recall"}, {"ts", "1700000002000"}, {"msgType", "chat.undo"},
                                  {"content", QJsonObject{{"globalMsgId", "9100"}, {"deleteMsg", 1}}}};
        client.handleIncomingMessagesForTesting(QJsonArray{genuine}, true, true);
        const MessageItem recalled = client.messageModel()->message(QStringLiteral("g-recall"), QStringLiteral("9100"));
        QVERIFY(recalled.isRecalled);
        QVERIFY(recalled.text != QStringLiteral("top secret"));
    }

    void testSharedLinkCardShowsPageTitle() {
        ZaloClient client;
        const QJsonObject content{{"action", "recommened.link"}, {"title", "https://short.example.org/x1"},
                                  {"description", "1 Fixture Street, Fixture City"},
                                  {"href", "https://short.example.org/x1"}, {"thumb", ""},
                                  {"params", QJsonObject{{"mediaTitle", "Fixture Place · Hotel"},
                                                         {"src", "www.example.org"}}}};
        const QJsonObject msg{{"msgId", "9301"}, {"cliMsgId", "c9301"}, {"uidFrom", "u-link"},
                              {"idTo", "u-me"}, {"ts", 1700000000000LL}, {"msgType", "chat.recommended"},
                              {"content", content}};
        const MessageItem link = client.toMessageItemForTesting(msg, false);
        QCOMPARE(link.messageType, QStringLiteral("link"));
        QCOMPARE(link.text, QStringLiteral("https://short.example.org/x1"));
        QCOMPARE(link.extra.value("linkTitle").toString(), QStringLiteral("Fixture Place · Hotel"));
        QCOMPARE(link.extra.value("desc").toString(), QStringLiteral("1 Fixture Street, Fixture City"));
        QCOMPARE(link.extra.value("domain").toString(), QStringLiteral("www.example.org"));

        // A plain link card without mediaTitle keeps its previous shape.
        const QJsonObject plainMsg{{"msgId", "9302"}, {"cliMsgId", "c9302"}, {"uidFrom", "u-link"},
                                   {"idTo", "u-me"}, {"ts", 1700000001000LL}, {"msgType", "chat.recommended"},
                                   {"content", QJsonObject{{"action", "recommened.link"},
                                                           {"title", "https://example.org/a"},
                                                           {"description", "About the fixture"},
                                                           {"href", "https://example.org/a"}}}};
        const MessageItem plain = client.toMessageItemForTesting(plainMsg, false);
        QVERIFY(!plain.extra.contains("linkTitle"));
        QCOMPARE(plain.extra.value("domain").toString(), QStringLiteral("example.org"));
        QCOMPARE(plain.extra.value("desc").toString(), QStringLiteral("About the fixture"));
    }

    void testGroupSettingTogglesDoNotRevert() {
        QString role = "admin";
        GroupAdmin::Hooks hooks;
        hooks.myRole = [&role](const QString&) { return role; };
        GroupAdmin admin(hooks);
        admin.openManage("g-toggle");
        admin.rememberSettings("g-toggle", QJsonObject{{"joinAppr", 1}, {"lockSendMsg", 0}});
        const quint64 baseGen = admin.settingGenForTesting("g-toggle");
        QVERIFY(baseGen > 0);

        // Two toggles in flight: the older response never reverts the newer one.
        const quint64 g1 = admin.beginSettingForTesting("g-toggle", "blockName", true);
        const QJsonObject s1 = admin.settingsOf("g-toggle");
        const quint64 g2 = admin.beginSettingForTesting("g-toggle", "joinAppr", false);
        const QJsonObject s2 = admin.settingsOf("g-toggle");
        QVERIFY(g1 < g2);
        admin.finishSettingForTesting("g-toggle", s1, g1, true);
        QCOMPARE(admin.settings().value("joinAppr").toBool(), false);
        QCOMPARE(admin.settings().value("blockName").toBool(), true);
        admin.finishSettingForTesting("g-toggle", s2, g2, true);
        QCOMPARE(admin.settings().value("joinAppr").toBool(), false);
        QCOMPARE(admin.settings().value("blockName").toBool(), true);

        // A failed newest toggle rolls back to the last confirmed settings.
        const quint64 g3 = admin.beginSettingForTesting("g-toggle", "lockSendMsg", true);
        const QJsonObject s3 = admin.settingsOf("g-toggle");
        QCOMPARE(admin.settings().value("lockSendMsg").toBool(), true);
        admin.finishSettingForTesting("g-toggle", s3, g3, false, "boom", 1);
        QCOMPARE(admin.settings().value("lockSendMsg").toBool(), false);
        QCOMPARE(admin.settings().value("joinAppr").toBool(), false);

        // A remote settings update invalidates an in-flight older failure.
        const quint64 g4 = admin.beginSettingForTesting("g-toggle", "lockSendMsg", true);
        const QJsonObject s4 = admin.settingsOf("g-toggle");
        admin.rememberSettings("g-toggle", QJsonObject{{"joinAppr", 1}, {"lockSendMsg", 0}, {"blockName", 0}});
        admin.finishSettingForTesting("g-toggle", s4, g4, false, "boom", 1);
        QCOMPARE(admin.settings().value("lockSendMsg").toBool(), false);
        QCOMPARE(admin.settings().value("blockName").toBool(), false);
        QCOMPARE(admin.settings().value("joinAppr").toBool(), true);
        admin.reset();
        QCOMPARE(admin.settingGenForTesting("g-toggle"), quint64(0));
    }

    void testOtherSendsKeepDraft() {
        ZaloClient client;
        client.selectConversation("cloud-me", "My Documents", "qrc:/Sen/assets/icons/sen-icon.svg");
        client.setDraft("cloud-me", "still writing");
        client.sendMessage("👋 Xin chào!");
        QCOMPARE(client.draftFor("cloud-me"), QString("still writing"));
        client.sendMessageWithMentions("Ghi chú", {});
        QCOMPARE(client.draftFor("cloud-me"), QString("still writing"));
        client.sendComposedMessage("Gửi từ ô nhập", {}, {});
        QCOMPARE(client.draftFor("cloud-me"), QString());
    }

    void testNumericJsonIdsKeepAllDigits() {
        using Sen::Core::Network::Detail::idOf;
        const QJsonObject parsed = QJsonDocument::fromJson(
            R"({"big":1234567890123456789,"round":2000000000000000000,"mid":100000000,"neg":-42,"small":7,"text":"8000000000000000001"})")
                                       .object();
        QCOMPARE(idOf(parsed.value("big")), QString("1234567890123456789"));
        QCOMPARE(idOf(parsed.value("round")), QString("2000000000000000000"));
        QCOMPARE(idOf(parsed.value("mid")), QString("100000000"));
        QCOMPARE(idOf(parsed.value("neg")), QString("-42"));
        QCOMPARE(idOf(parsed.value("small")), QString("7"));
        QCOMPARE(idOf(parsed.value("text")), QString("8000000000000000001"));
        QCOMPARE(idOf(QJsonValue(1e8)), QString("100000000"));
        QCOMPARE(idOf(QJsonValue(2e18)), QString("2000000000000000000"));
        QCOMPARE(idOf(QJsonValue(qint64(1234567890123456789))), QString("1234567890123456789"));
        QCOMPARE(idOf(QJsonValue()), QString());
        for (const char* key : {"big", "round", "mid", "neg", "small", "text"}) {
            QCOMPARE(jsonIdText(parsed.value(QLatin1String(key))), idOf(parsed.value(QLatin1String(key))));
        }
    }

    void testMentionTagsFollowEdits() {
        QTextDocument doc;
        doc.documentLayout();
        RichComposer composer;
        composer.attachDocument(&doc);
        const auto tags = [&]() {
            QStringList out;
            for (const QVariant& v : composer.mentionsFor(doc.toPlainText())) {
                const QVariantMap m = v.toMap();
                out << QStringLiteral("%1:%2:%3").arg(m.value("uid").toString()).arg(m.value("pos").toInt()).arg(m.value("len").toInt());
            }
            return out.join(QLatin1Char(' '));
        };
        const auto put = [&](int at, int removed, const QString& text) {
            QTextCursor c(&doc);
            c.setPosition(at);
            c.setPosition(at + removed, QTextCursor::KeepAnchor);
            c.insertText(text);
        };
        const auto fill = [&](const QString& text, const QVariantList& mentions) {
            doc.setPlainText(text);
            composer.setMentions(mentions);
        };
        const auto tag = [](const char* uid, int pos, int len) {
            return QVariantMap{{"uid", QString::fromLatin1(uid)}, {"pos", pos}, {"len", len}};
        };
        const QVariantList twins{tag("u-1", 0, 3), tag("u-2", 4, 3)};

        fill(QStringLiteral("@An @An hi"), twins);
        QCOMPARE(tags(), QStringLiteral("u-1:0:3 u-2:4:3"));
        put(0, 4, QString());
        QCOMPARE(doc.toPlainText(), QStringLiteral("@An hi"));
        QCOMPARE(tags(), QStringLiteral("u-2:0:3"));
        doc.undo();
        QCOMPARE(tags(), QStringLiteral("u-1:0:3 u-2:4:3"));
        put(4, 4, QString());
        QCOMPARE(tags(), QStringLiteral("u-1:0:3"));

        fill(QStringLiteral("@An hi"), {tag("u-1", 0, 3)});
        put(0, 0, QStringLiteral("xin "));
        QCOMPARE(tags(), QStringLiteral("u-1:4:3"));
        put(4, 1, QString());
        QCOMPARE(tags(), QString());
        put(4, 0, QStringLiteral("@"));
        QCOMPARE(tags(), QStringLiteral("u-1:4:3"));
        put(6, 1, QString());
        QCOMPARE(tags(), QString());
        put(6, 0, QStringLiteral("m"));
        QCOMPARE(tags(), QString());
        put(6, 1, QStringLiteral("n"));
        QCOMPARE(tags(), QStringLiteral("u-1:4:3"));

        fill(QStringLiteral("@An hi"), {tag("u-1", 0, 3)});
        put(3, 1, QString());
        QCOMPARE(doc.toPlainText(), QStringLiteral("@Anhi"));
        QCOMPARE(tags(), QString());
        put(3, 0, QStringLiteral(", "));
        QCOMPARE(tags(), QStringLiteral("u-1:0:3"));

        fill(QStringLiteral("hi @An ok"), {tag("u-1", 3, 3)});
        put(0, 9, QStringLiteral("x"));
        QCOMPARE(tags(), QString());
        doc.undo();
        QCOMPARE(doc.toPlainText(), QStringLiteral("hi @An ok"));
        QCOMPARE(tags(), QStringLiteral("u-1:3:3"));

        fill(QStringLiteral("@An"), {tag("u-1", 0, 3)});
        put(0, 3, QString());
        for (const QChar c : QStringLiteral("@An")) put(doc.characterCount() - 1, 0, c);
        QCOMPARE(doc.toPlainText(), QStringLiteral("@An"));
        QCOMPARE(tags(), QString());

        fill(QStringLiteral("a\n@An b"), {tag("u-1", 2, 3)});
        put(0, 0, QStringLiteral("m\n\n"));
        QCOMPARE(tags(), QStringLiteral("u-1:5:3"));
        composer.apply(QStringLiteral("b"), 0, doc.characterCount() - 1);
        composer.toggleList(QStringLiteral("lst_1"), 0, doc.characterCount() - 1);
        QCOMPARE(tags(), QStringLiteral("u-1:5:3"));
        composer.clearFormatting(0, 0);
        QCOMPARE(tags(), QStringLiteral("u-1:5:3"));

        fill(QStringLiteral("@An hi"), {tag("u-1", 0, 3), tag("u-2", 3, 3), tag("u-3", -1, 3), tag("", 0, 3), tag("u-4", 0, 99)});
        QCOMPARE(tags(), QStringLiteral("u-1:0:3"));

        doc.setPlainText(QStringLiteral("chào @an nhé"));
        QVERIFY(composer.insertMention(QStringLiteral("u-5"), QStringLiteral(" Lê\u00a0 Ơn \U0001F600 "), 5, 8));
        QCOMPARE(doc.toPlainText(), QStringLiteral("chào @Lê Ơn \U0001F600  nhé"));
        QCOMPARE(tags(), QStringLiteral("u-5:5:9"));
        doc.undo();
        QCOMPARE(doc.toPlainText(), QStringLiteral("chào @an nhé"));
        QCOMPARE(tags(), QString());
        doc.redo();
        QCOMPARE(tags(), QStringLiteral("u-5:5:9"));

        doc.setPlainText(QStringLiteral("đậm @a"));
        composer.clearMentions();
        composer.apply(QStringLiteral("b"), 0, 3);
        QVERIFY(composer.insertMention(QStringLiteral("u-6"), QStringLiteral("An"), 4, 6));
        QCOMPARE(composer.styles().size(), 1);
        QCOMPARE(composer.styles().first().toMap().value("len").toInt(), 3);
    }

    void testMentionUndoAcrossSeveralEdits() {
        QTextDocument doc;
        doc.documentLayout();
        RichComposer composer;
        composer.attachDocument(&doc);
        const auto uids = [&]() {
            QStringList out;
            for (const QVariant& v : composer.mentionsFor(doc.toPlainText())) out << v.toMap().value("uid").toString();
            return out;
        };
        const auto put = [&](int at, int removed, const QString& text) {
            QTextCursor c(&doc);
            c.setPosition(at);
            c.setPosition(at + removed, QTextCursor::KeepAnchor);
            c.insertText(text);
        };
        const auto undoTo = [&](const QString& text) {
            for (int i = 0; i < 20 && doc.toPlainText() != text; ++i) doc.undo();
            return doc.toPlainText() == text;
        };
        const auto start = [&](const QString& text, const QVariantList& mentions) {
            doc.setPlainText(text);
            composer.setMentions(mentions);
        };
        const QVariantMap an{{"uid", "u-1"}, {"pos", 0}, {"len", 3}};
        const QVariantMap other{{"uid", "u-2"}, {"pos", 4}, {"len", 3}};

        start(QStringLiteral("@An "), {an});
        put(1, 3, QString());
        QVERIFY(composer.insertMention(QStringLiteral("u-2"), QStringLiteral("An"), 0, 1));
        QCOMPARE(uids(), QStringList{"u-2"});
        doc.undo();
        QVERIFY(uids().isEmpty());
        QVERIFY(undoTo(QStringLiteral("@An ")));
        QCOMPARE(uids(), QStringList{"u-1"});
        while (doc.isRedoAvailable()) doc.redo();
        QCOMPARE(doc.toPlainText(), QStringLiteral("@An "));
        QCOMPARE(uids(), QStringList{"u-2"});

        start(QStringLiteral("@An"), {an});
        put(2, 1, QString());
        put(2, 0, QStringLiteral("m"));
        put(0, 3, QString());
        QVERIFY(undoTo(QStringLiteral("@An")));
        QCOMPARE(uids(), QStringList{"u-1"});

        start(QStringLiteral("@An"), {an});
        put(0, 1, QString());
        put(0, 0, QStringLiteral("hello "));
        QVERIFY(undoTo(QStringLiteral("@An")));
        QCOMPARE(uids(), QStringList{"u-1"});

        start(QStringLiteral("@An @An hi"), {an, other});
        put(0, 4, QString());
        QCOMPARE(uids(), QStringList{"u-2"});
        put(0, 6, QStringLiteral("@An hoi"));
        QVERIFY(!uids().contains(QStringLiteral("u-1")));

        start(QStringLiteral("@An @An hi"), {an, other});
        for (int round = 0; round < 3; ++round) {
            put(0, 4, QString());
            QCOMPARE(uids(), QStringList{"u-2"});
            doc.undo();
            QCOMPARE(uids(), (QStringList{"u-1", "u-2"}));
            doc.redo();
            QCOMPARE(uids(), QStringList{"u-2"});
            doc.undo();
            put(4, 4, QString());
            QCOMPARE(uids(), QStringList{"u-1"});
            doc.undo();
            QCOMPARE(uids(), (QStringList{"u-1", "u-2"}));
        }

        start(QStringLiteral("@An"), {an});
        put(0, 3, QString());
        put(0, 0, QStringLiteral("@An nhớ nhé"));
        QVERIFY(uids().isEmpty());
        doc.setPlainText(QStringLiteral("@An"));
        QVERIFY(uids().isEmpty());
    }

    void testMentionTrackerRandomEditsNeverSwapPeople() {
        const QString chars = QStringLiteral("@An x");
        for (const bool byCursor : {false, true}) {
            for (quint32 seed = 1; seed <= 3000; ++seed) {
                QRandomGenerator rng(seed);
                QString text = QStringLiteral("@An @An hi @An");
                const QList<int> starts{0, 4, 11};
                QList<int> owner(text.size(), -1);
                QVariantList mentions;
                for (int i = 0; i < 3; ++i) {
                    for (int k = 0; k < 3; ++k) owner[starts.at(i) + k] = i * 10 + k;
                    mentions.append(QVariantMap{{"uid", QString::number(i)}, {"pos", starts.at(i)}, {"len", 3}});
                }
                MentionTracker tracker;
                tracker.reset(text, mentions);
                for (int step = 0; step < 6; ++step) {
                    const int at = int(rng.bounded(text.size() + 1));
                    const bool cut = rng.bounded(2) == 0;
                    const int removed = cut ? int(rng.bounded(qMin(6, int(text.size()) - at) + 1)) : 0;
                    QString added;
                    if (!cut) for (int k = int(rng.bounded(4)); k >= 0; --k) added += chars.at(rng.bounded(chars.size()));
                    text.replace(at, removed, added);
                    owner.remove(at, removed);
                    owner.insert(at, added.size(), -1);
                    if (byCursor) tracker.follow(text, at + int(added.size()));
                    else tracker.edit(at, removed, int(added.size()), text);
                    QHash<int, int> found;
                    for (const QVariant& v : tracker.mentionsFor(text)) {
                        const int uid = v.toMap().value("uid").toInt();
                        const int pos = v.toMap().value("pos").toInt();
                        QVERIFY2(QStringView(text).mid(pos, 3) == QStringLiteral("@An"), qPrintable(QStringLiteral("seed %1").arg(seed)));
                        bool own = false;
                        for (int k = 0; k < 3; ++k) {
                            if (owner.at(pos + k) < 0) continue;
                            QVERIFY2(owner.at(pos + k) / 10 == uid, qPrintable(QStringLiteral("swapped, seed %1 '%2'").arg(seed).arg(text)));
                            own = true;
                        }
                        QVERIFY2(own, qPrintable(QStringLiteral("revived, seed %1 '%2'").arg(seed).arg(text)));
                        found.insert(uid, pos);
                    }
                    for (int pos = 0; pos + 3 <= text.size(); ++pos) {
                        const int first = owner.at(pos);
                        if (first < 0 || first % 10 != 0 || owner.at(pos + 1) != first + 1 || owner.at(pos + 2) != first + 2) continue;
                        if (pos + 3 < text.size() && text.at(pos + 3).isLetterOrNumber()) continue;
                        QVERIFY2(found.value(first / 10, -1) == pos, qPrintable(QStringLiteral("lost, seed %1 '%2'").arg(seed).arg(text)));
                    }
                }
            }
        }
    }

    void testMentionCopyFollowsScheduleField() {
        QTextDocument doc;
        RichComposer composer;
        composer.attachDocument(&doc);
        doc.setPlainText(QStringLiteral("@An @An hi"));
        composer.setMentions({QVariantMap{{"uid", "u-1"}, {"pos", 0}, {"len", 3}}, QVariantMap{{"uid", "u-2"}, {"pos", 4}, {"len", 3}}});
        composer.beginMentionCopy(doc.toPlainText());
        QCOMPARE(composer.mentionCopyFor(QStringLiteral("@An @An hi")).size(), 2);
        composer.followMentionCopy(QStringLiteral("ok @An @An hi"), 3);
        const QVariantList moved = composer.mentionCopyFor(QStringLiteral("ok @An @An hi"));
        QCOMPARE(moved.size(), 2);
        QCOMPARE(moved.at(0).toMap().value("pos").toInt(), 3);
        composer.followMentionCopy(QStringLiteral("ok @An hi"), 3);
        const QVariantList left = composer.mentionCopyFor(QStringLiteral("ok @An hi"));
        QCOMPARE(left.size(), 1);
        QCOMPARE(left.at(0).toMap().value("uid").toString(), QStringLiteral("u-2"));
        composer.beginMentionCopy(doc.toPlainText());
        composer.followMentionCopy(QStringLiteral(" @An hi"), 0);
        composer.followMentionCopy(QStringLiteral("@An hi"), 0);
        QCOMPARE(composer.mentionCopyFor(QStringLiteral("@An hi")).at(0).toMap().value("uid").toString(), QStringLiteral("u-2"));
        for (int i = 2; i >= 0; --i) composer.followMentionCopy(QStringLiteral("@An").left(i) + QStringLiteral(" hi"), i);
        for (int i = 1; i <= 3; ++i) composer.followMentionCopy(QStringLiteral("@An").left(i) + QStringLiteral(" hi"), i);
        QVERIFY(composer.mentionCopyFor(QStringLiteral("@An hi")).isEmpty());
        composer.beginMentionCopy(doc.toPlainText());
        composer.followMentionCopy(QStringLiteral("@An hi"), 6);
        QVERIFY(composer.mentionCopyFor(QStringLiteral("@An hi")).isEmpty());
        QCOMPARE(composer.mentionsFor(doc.toPlainText()).size(), 2);
        QVERIFY(composer.mentionCopyFor(QStringLiteral("other")).isEmpty());
    }

    void testDraftKeepsMentions() {
        const QString owner = QStringLiteral("u-tag-owner");
        const QString group = QStringLiteral("g-tag");
        const QString text = QStringLiteral("hi @Fixture An and @Fixture Binh");
        const QVariantMap first{{"uid", "u-tag-a"}, {"pos", 3}, {"len", 11}};
        const QVariantMap second{{"uid", "u-tag-b"}, {"pos", 19}, {"len", 13}};
        const auto roster = [&group](const QJsonArray& members, int total) {
            return QJsonObject{{group, QJsonObject{{"name", "Fixture Group"}, {"totalMember", total},
                                                   {"creatorId", "u-tag-owner"}, {"memVerList", members}}}};
        };
        QSettings settings;
        settings.remove(QStringLiteral("drafts/") + owner);
        settings.remove(QStringLiteral("draftMentions/") + owner);
        QTextDocument doc;
        ZaloClient client;
        client.setMyUidForTesting(owner);
        client.composer()->attachDocument(&doc);
        client.applyGroupInfoForTesting(roster({"u-tag-owner_0", "u-tag-a_0", "u-tag-b_0"}, 3));
        const auto restored = [&]() {
            doc.setPlainText(client.draftFor(group));
            client.restoreDraftMentions(group);
            return client.composer()->mentionsFor(client.draftFor(group));
        };

        client.setDraftWithMentions(group, text, {first, second});
        client.reloadDraftsForTesting();
        QCOMPARE(client.draftFor(group), text);
        QCOMPARE(restored(), (QVariantList{first, second}));

        client.setDraftWithMentions(group, text, {second});
        client.reloadDraftsForTesting();
        QCOMPARE(restored(), QVariantList{second});

        client.setDraftWithMentions(group, text, {first, second});
        client.composer()->clearMentions();
        client.restoreDraftMentions(group);
        client.saveComposerDraft(group, text);
        client.reloadDraftsForTesting();
        QCOMPARE(restored(), (QVariantList{first, second}));
        client.saveComposerDraft(group, text + QLatin1Char('!'));
        QVERIFY(restored().isEmpty());

        client.setDraftWithMentions(group, text, {first, second});
        client.applyGroupInfoForTesting(roster({"u-tag-owner_0", "u-tag-b_0"}, 3));
        QCOMPARE(restored(), (QVariantList{first, second}));
        client.applyGroupInfoForTesting(roster({"u-tag-owner_0", "u-tag-b_0"}, 2));
        QCOMPARE(restored(), QVariantList{second});

        const QString tagKey = QStringLiteral("draftMentions/%1/%2").arg(owner, group);
        {
            QSettings s;
            QVERIFY(s.contains(tagKey));
            s.setValue(QStringLiteral("drafts/%1/%2").arg(owner, group), QStringLiteral("hi @Fixture Em and @Fixture Binh"));
            s.setValue(QStringLiteral("draftMentions/%1/g-tag-orphan").arg(owner), QStringLiteral("[{\"uid\":\"u-tag-a\",\"pos\":0,\"label\":\"@An\"}]"));
        }
        client.reloadDraftsForTesting();
        QCOMPARE(restored(), QVariantList{second});
        {
            QSettings s;
            QVERIFY(!s.contains(QStringLiteral("draftMentions/%1/g-tag-orphan").arg(owner)));
            s.setValue(tagKey, QStringLiteral("not json"));
        }
        client.reloadDraftsForTesting();
        QVERIFY(restored().isEmpty());

        client.setDraftWithMentions(group, text, {second});
        client.selectConversation(group, QStringLiteral("Fixture Group"), QString());
        client.sendMessageWithMentions(QStringLiteral("@Fixture Binh hello"),
                                       {QVariantMap{{"uid", "u-tag-b"}, {"pos", 0}, {"len", 13}}});
        QCOMPARE(client.draftFor(group), text);
        QCOMPARE(restored(), QVariantList{second});
        client.sendComposedMessage(text, {second}, {});
        QVERIFY(client.draftFor(group).isEmpty());
        QVERIFY(!settings.contains(tagKey));
        settings.remove(QStringLiteral("drafts/") + owner);
        settings.remove(QStringLiteral("draftMentions/") + owner);
    }

    void testGroupMembersExposeRealNames() {
        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-real-me"));
        client.setUserForTesting(QStringLiteral("u-real-a"), QStringLiteral("Fixture Alpha"), QString());
        client.applyAliasesForTesting({{QStringLiteral("u-real-a"), QStringLiteral("Private Label")},
                                       {QStringLiteral("u-real-b"), QStringLiteral("Private Unknown")}});
        client.applyGroupInfoForTesting(QJsonObject{{"g-real", QJsonObject{
            {"name", "Fixture Group"}, {"totalMember", 3}, {"creatorId", "u-real-me"},
            {"memVerList", QJsonArray{"u-real-me_0", "u-real-a_0", "u-real-b_0"}}}}});
        const QVariantList rows = client.groupMembers(QStringLiteral("g-real"));
        QCOMPARE(rows.size(), 3);
        QVariantMap entryA, entryB;
        for (const QVariant& v : rows) {
            const QVariantMap m = v.toMap();
            if (m.value("id").toString() == QLatin1String("u-real-a")) entryA = m;
            if (m.value("id").toString() == QLatin1String("u-real-b")) entryB = m;
        }
        QCOMPARE(entryA.value("name").toString(), QStringLiteral("Private Label"));
        QCOMPARE(entryA.value("realName").toString(), QStringLiteral("Fixture Alpha"));
        QCOMPARE(entryB.value("name").toString(), QStringLiteral("Private Unknown"));
        QVERIFY(entryB.value("realName").toString().isEmpty());
    }

    void testAliasChangeRefreshesGroupMembersAndMentions() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-real-me"));
        client.setUserForTesting(QStringLiteral("u-real-a"), QStringLiteral("Fixture Alpha"), QString());
        client.applyAliasesForTesting({{QStringLiteral("u-real-a"), QStringLiteral("Private Label")}});
        client.applyGroupInfoForTesting(QJsonObject{{"g-real", QJsonObject{
            {"name", "Fixture Group"}, {"totalMember", 2}, {"creatorId", "u-real-me"},
            {"memVerList", QJsonArray{"u-real-me_0", "u-real-a_0"}}}}});
        client.selectConversation(QStringLiteral("g-real"), QStringLiteral("Fixture Group"), QString());
        const QVariantList before = client.groupMembers(QStringLiteral("g-real"));
        QVERIFY(!before.isEmpty());
        QSignalSpy changedSpy(&client, &ZaloClient::groupMembersChanged);
        client.applyAliasesForTesting({{QStringLiteral("u-real-a"), QStringLiteral("Bestie")}});
        QVERIFY(changedSpy.count() >= 1);
        QCOMPARE(changedSpy.last().at(0).toString(), QStringLiteral("g-real"));
        const QVariantList rows = client.groupMembers(QStringLiteral("g-real"));
        QVariantMap entryA;
        for (const QVariant& v : rows) {
            const QVariantMap m = v.toMap();
            if (m.value("id").toString() == QLatin1String("u-real-a")) entryA = m;
        }
        QCOMPARE(entryA.value("name").toString(), QStringLiteral("Bestie"));
        QCOMPARE(entryA.value("realName").toString(), QStringLiteral("Fixture Alpha"));
    }

    void testAliasPrecedenceInModelReplyAndSearch() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.setUserForTesting(QStringLiteral("u-peer"), QStringLiteral("Real  Name"), QString());
        client.applyAliasesForTesting({{QStringLiteral("u-peer"), QStringLiteral("  Bestie  ")}});
        const QString ts = QString::number(QDateTime::currentMSecsSinceEpoch());
        emit client.apiClient()->session()->messagesReceived(QJsonArray{QJsonObject{
            {"msgId", "9101"}, {"cliMsgId", "9101"}, {"uidFrom", "u-peer"}, {"idTo", "u-me"},
            {"dName", QStringLiteral("Real  Name")}, {"msgType", "webchat"}, {"content", "hello alias"},
            {"ts", ts}}}, false, false);
        client.selectConversation(QStringLiteral("u-peer"), QStringLiteral("Real Name"), QString());
        auto* model = client.messageModel();
        const int row = model->rowOfMessage(QStringLiteral("9101"));
        QVERIFY(row >= 0);
        QCOMPARE(model->data(model->index(row), MessageModel::SenderNameRole).toString(), QStringLiteral("Bestie"));
        const QVariantList hits = client.searchConversationHits(QStringLiteral("hello alias"));
        QVERIFY(!hits.isEmpty());
        QCOMPARE(hits.first().toMap().value("senderName").toString(), QStringLiteral("Bestie"));

        client.setReplyTarget(QStringLiteral("9101"));
        QCOMPARE(client.replyTarget().value("senderName").toString(), QStringLiteral("Bestie"));
        QSignalSpy replySpy(&client, &ZaloClient::replyTargetChanged);
        client.applyAliasesForTesting({{QStringLiteral("u-peer"), QStringLiteral("Sweetie")}});
        QCOMPARE(client.replyTarget().value("senderName").toString(), QStringLiteral("Sweetie"));
        QVERIFY(replySpy.count() >= 1);
        QCOMPARE(model->data(model->index(row), MessageModel::SenderNameRole).toString(), QStringLiteral("Sweetie"));
    }

    void testSendFileCaptionMentionPayloadHelpers() {
        const QString caption = QStringLiteral("  @Lê Văn A hi @All");
        const int lead = Sen::Core::Network::Detail::leadingSpaces(caption);
        QCOMPARE(lead, 2);
        const QString trimmed = caption.trimmed();
        const int allPos = trimmed.indexOf(QStringLiteral("@All"));
        const QVariantList list{
            QVariantMap{{"uid", "u-a"}, {"pos", 2}, {"len", 9}},
            QVariantMap{{"uid", "-1"}, {"pos", allPos + 2}, {"len", 4}},
            QVariantMap{{"uid", "u-oob"}, {"pos", 999}, {"len", 4}},
        };
        const QJsonArray mentions = Sen::Core::Network::Detail::composerMentions(list, lead, trimmed.size());
        QCOMPARE(mentions.size(), 2);
        QCOMPARE(mentions.at(0).toObject().value("pos").toInt(), 0);
        QCOMPARE(mentions.at(0).toObject().value("uid").toString(), QStringLiteral("u-a"));
        QCOMPARE(mentions.at(1).toObject().value("pos").toInt(), allPos);
        const QString info = mentionInfoJson(mentions, trimmed.size());
        QVERIFY(!info.isEmpty());
        const QJsonArray wire = QJsonDocument::fromJson(info.toUtf8()).array();
        QCOMPARE(wire.size(), 2);
        QCOMPARE(wire.at(0).toObject().value("type").toInt(), 0);
        QCOMPARE(wire.at(1).toObject().value("type").toInt(), 1);
        QCOMPARE(wire.at(1).toObject().value("uid").toString(), QStringLiteral("-1"));
        QVERIFY(mentionInfoJson(QJsonArray{}, 5).isEmpty());
    }

    void testScheduledMessagesKeepMentions() {
        const QString uid = QStringLiteral("u-sched-mention");
        const QString key = QStringLiteral("scheduler/") + uid;
        const qint64 at = QDateTime::currentMSecsSinceEpoch() + 3600000;
        const QJsonArray mentions{QJsonObject{{"uid", "u-peer"}, {"pos", 0}, {"len", 8}}};
        QSettings settings;
        settings.remove(key);
        SecretStore::clearCacheForTesting();
        SecretStore::setBackendForTesting(
            [](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Found, QByteArray(32, 'M')};
            },
            [](const QString&, const QByteArray&, const QString&, int) { return true; });
        {
            MessageScheduler scheduler;
            scheduler.setAccount(uid);
            QVERIFY(scheduler.schedule(QStringLiteral("g1"), true, QStringLiteral("@Fixture hi"), at, nullptr, mentions));
            QVERIFY(scheduler.schedule(QStringLiteral("c1"), false, QStringLiteral("@Fixture hi"), at, nullptr, mentions));
            QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                settings.sync();
                return !settings.value(key).toString().isEmpty();
            }()), 2000);
        }
        {
            MessageScheduler loaded;
            loaded.setAccount(uid);
            QHash<QString, QJsonArray> sent;
            loaded.setSender([&sent](const QString& convId, bool, const QString&, const QJsonArray& tags,
                                     std::function<void(bool, const QString&)> done) {
                sent.insert(convId, tags);
                done(true, {});
            });
            QTRY_COMPARE_WITH_TIMEOUT(loaded.entriesFor(QStringLiteral("g1")).size(), 1, 2000);
            QCOMPARE(loaded.entriesFor(QStringLiteral("c1")).size(), 1);
            loaded.runDue(at + 1);
            QCOMPARE(sent.size(), 2);
            QCOMPARE(sent.value(QStringLiteral("g1")), mentions);
            QVERIFY(sent.value(QStringLiteral("c1")).isEmpty());
        }
        const QJsonArray old{QJsonObject{{"id", "sched-old"}, {"convId", "g1"}, {"isGroup", true},
                                         {"text", "@Fixture hi"}, {"sendAt", at}, {"state", "pending"}}};
        settings.setValue(key, QString::fromUtf8(QJsonDocument(old).toJson(QJsonDocument::Compact)));
        settings.sync();
        {
            MessageScheduler legacy;
            legacy.setAccount(uid);
            QHash<QString, QJsonArray> sent;
            legacy.setSender([&sent](const QString& convId, bool, const QString&, const QJsonArray& tags,
                                     std::function<void(bool, const QString&)>) { sent.insert(convId, tags); });
            QTRY_COMPARE_WITH_TIMEOUT(legacy.entriesFor(QStringLiteral("g1")).size(), 1, 2000);
            legacy.runDue(at + 1);
            QVERIFY(sent.contains(QStringLiteral("g1")));
            QVERIFY(sent.value(QStringLiteral("g1")).isEmpty());
        }
        settings.remove(key);
        SecretStore::setBackendForTesting({}, {});
        SecretStore::clearCacheForTesting();
    }

    void testQuoteMentionPayloadMatchesMention() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));
        ZaloSession* session = client.apiClient()->session();
        QVector<QPair<QString, QJsonObject>> sent;
        session->setApiPostObserverForTesting([&sent](const QString& path, const QJsonObject& params) {
            sent.append(qMakePair(path, params));
        });
        const QJsonObject quoted{{"msgId", "7001"}, {"cliMsgId", "11"}, {"uidFrom", "u-peer"},
                                 {"msgType", "webchat"}, {"content", "Fixture"}, {"ts", "1700000000000"}};
        const QJsonArray mentions{QJsonObject{{"uid", "-1"}, {"pos", 0}, {"len", 4}},
                                  QJsonObject{{"uid", "u-peer"}, {"pos", 5}, {"len", 8}},
                                  QJsonObject{{"uid", "u-out"}, {"pos", 12}, {"len", 20}}};
        const auto ignore = [](bool, const QJsonValue&, const QString&, int) {};
        const auto lastWith = [&sent](const QString& part) -> QJsonObject {
            for (int i = sent.size() - 1; i >= 0; --i) {
                if (sent.at(i).first.contains(part)) return sent.at(i).second;
            }
            return {};
        };

        session->sendQuote(QStringLiteral("g-quote"), true, QStringLiteral("@All @Fixture"), quoted, ignore,
                           QStringLiteral("21"), {}, mentions);
        const QJsonObject quoteParams = lastWith(QStringLiteral("quote"));
        QVERIFY(!quoteParams.isEmpty());
        const QJsonArray wire = QJsonDocument::fromJson(quoteParams.value("mentionInfo").toString().toUtf8()).array();
        QCOMPARE(wire.size(), 2);
        QCOMPARE(wire.at(0).toObject().value("type").toInt(-1), 1);
        QCOMPARE(wire.at(1).toObject().value("type").toInt(-1), 0);
        QCOMPARE(wire.at(1).toObject().value("uid").toString(), QStringLiteral("u-peer"));

        session->sendMention(QStringLiteral("g-quote"), QStringLiteral("@All @Fixture"), mentions, ignore, QStringLiteral("22"));
        const QJsonObject mentionParams = lastWith(QStringLiteral("mention"));
        QVERIFY(!mentionParams.isEmpty());
        QCOMPARE(mentionParams.value("mentionInfo").toString(), quoteParams.value("mentionInfo").toString());

        sent.clear();
        session->sendQuote(QStringLiteral("g-quote"), true, QStringLiteral("hi"), quoted, ignore, QStringLiteral("23"), {}, mentions);
        QVERIFY(!lastWith(QStringLiteral("quote")).contains("mentionInfo"));

        sent.clear();
        session->sendMention(QStringLiteral("g-quote"), QStringLiteral("plain"), {}, ignore, QStringLiteral("24"));
        QCOMPARE(sent.size(), 1);
        QVERIFY(!sent.first().first.contains(QStringLiteral("mention")));
        QVERIFY(!sent.first().second.contains("mentionInfo"));
    }

    void testFullAvatarCacheAndProfileReset() {
        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        QSignalSpy avatarSpy(&client, &ZaloClient::fullAvatarChanged);

        const QString small = QStringLiteral("https://example.com/small.jpg");
        const QString full = QStringLiteral("https://example.com/full.jpg");
        client.setUserForTesting(QStringLiteral("u-peer"), QStringLiteral("Peer"), small);
        client.rememberFullAvatarForTesting(QStringLiteral("u-peer"), full, small);
        QCOMPARE(avatarSpy.count(), 1);
        QCOMPARE(client.fullAvatarOf(QStringLiteral("u-peer")), full);

        client.setUserForTesting(QStringLiteral("u-peer"), QStringLiteral("Peer"),
                                 QStringLiteral("https://example.com/new-small.jpg"));
        QVERIFY(client.fullAvatarOf(QStringLiteral("u-peer")).isEmpty());

        client.rememberFullAvatarForTesting(QStringLiteral("u-peer"), QStringLiteral("file:///etc/passwd"),
                                            QStringLiteral("https://example.com/new-small.jpg"));
        QVERIFY(client.fullAvatarOf(QStringLiteral("u-peer")).isEmpty());

        client.applyGroupInfoForTesting(QJsonObject{
            {QStringLiteral("g2"), QJsonObject{
                {QStringLiteral("name"), QStringLiteral("Group")},
                {QStringLiteral("avt"), QStringLiteral("https://example.com/g2-small.jpg")},
                {QStringLiteral("fullAvt"), QStringLiteral("https://example.com/g2-full.jpg")},
                {QStringLiteral("totalMember"), 2}}}});
        QCOMPARE(client.fullAvatarOf(QStringLiteral("g2")), QStringLiteral("https://example.com/g2-full.jpg"));

        client.rememberFullAvatarForTesting(QStringLiteral("u-peer"), full,
                                            QStringLiteral("https://example.com/new-small.jpg"));
        client.viewProfile(QStringLiteral("u-peer"));
        QCOMPARE(client.profileFullAvatar(), full);
        client.viewProfile(QStringLiteral("u-me"));
        QVERIFY(client.profileIsSelf());
        QVERIFY(client.profileFullAvatar().isEmpty());
    }

    void testFailedImageRetryRequests() {
        const QString url = QStringLiteral("https://example.invalid/image.jpg?key=1");
        AvatarImageProvider::markTransient(url, true);
        QVERIFY(AvatarImageProvider::isTransient(url));

        ZaloClient client;
        QSignalSpy retrySpy(&client, &ZaloClient::imageRetryRequested);
        const int before = client.imageRetryRevision();
        QVERIFY(client.isImageFailureTransient(url));
        client.retryFailedImages();
        QCOMPARE(client.imageRetryRevision(), before + 1);
        QCOMPARE(retrySpy.count(), 1);

        AvatarImageProvider::markTransient(url, false);
        QVERIFY(!AvatarImageProvider::isTransient(url));
        AvatarImageProvider::markTransient(url, true);
        AvatarImageProvider::clearMemCache();
        QVERIFY(!AvatarImageProvider::isTransient(url));
    }

    void testReactionEmojiAndErrorCodes() {
        QCOMPARE(Sen::Core::Network::Detail::reactionEmoji(QStringLiteral("unknown")), QStringLiteral("•"));
        QCOMPARE(Sen::Core::Network::Detail::reactionEmoji(QStringLiteral("/-heart")), QString::fromUtf8("❤️"));
        const QString customEmoji = QString::fromUtf8("🥰");
        QCOMPARE(Sen::Core::Network::Detail::reactionEmoji(customEmoji), customEmoji);
        QCOMPARE(Sen::Core::Network::Detail::reactionHashForEmoji(QString::fromUtf8("👍")), 1772464);
        QCOMPARE(Sen::Core::Network::Detail::reactionHashForEmoji(QString::fromUtf8("❤️")), 377643);
        QCOMPARE(Sen::Core::Network::Detail::reactionHashForEmoji(QString::fromUtf8("👀")), 1772451);
        QCOMPARE(Sen::Core::Network::Detail::reactionHashForEmoji(QString::fromUtf8("👏")), 100);
        QCOMPARE(Sen::Core::Network::Detail::reactionHashForEmoji(QString::fromUtf8("🎉")), 101);

        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        const QString eyes = QString::fromUtf8("👀");
        client.handleReactionsForTesting(QJsonArray{QJsonObject{
            {"uidFrom", "u-friend"}, {"idTo", "g-reaction"},
            {"content", QJsonObject{{"rIcon", eyes},
                                    {"rType", Sen::Core::Network::Detail::reactionHashForEmoji(eyes)},
                                    {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "m-reaction"}}}}}}}}, true);
        const QVariantMap reaction = client.reactionDetails(QStringLiteral("m-reaction"));
        QVERIFY(reaction.value("known").toBool());
        QCOMPARE(reaction.value("total").toInt(), 1);
        QCOMPARE(reaction.value("groups").toList().first().toMap().value("emoji").toString(), eyes);

        client.setAppLanguage(QStringLiteral("en"));
        QVERIFY(client.friendlyErrorForTesting(QString(), 821).contains(QStringLiteral("quick message")));
        QVERIFY(client.friendlyErrorForTesting(QString(), 183).contains(QStringLiteral("pinned")));
        QVERIFY(client.friendlyErrorForTesting(QStringLiteral("file_type_blocked"), 0).contains(QStringLiteral("file type")));
        QVERIFY(client.friendlyErrorForTesting(QStringLiteral("file_too_large"), 0).contains(QStringLiteral("too large")));
    }

    void testBirthdayValidationAndDisplay() {
        ZaloClient client;
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.setAppLanguage(QStringLiteral("en"));
        QSignalSpy noticeSpy(&client, &ZaloClient::notice);
        client.updateMyProfile(QStringLiteral("Me"), 0, QStringLiteral("31/12/1990"), QString());
        QCOMPARE(noticeSpy.count(), 1);
        client.viewProfile(QStringLiteral("u-me"));
        QCOMPARE(client.profileDob(), QStringLiteral("31/12/1990"));

        client.updateMyProfile(QStringLiteral("Me"), 0, QStringLiteral("31/02/2020"), QString());
        QCOMPARE(noticeSpy.count(), 2);
        QVERIFY(noticeSpy.last().first().toString().contains(QStringLiteral("Invalid birthday")));
        QCOMPARE(client.profileDob(), QStringLiteral("31/12/1990"));

        client.updateMyProfile(QStringLiteral("Me"), 0, QStringLiteral("1899-12-31"), QString());
        QCOMPARE(noticeSpy.count(), 3);
        QCOMPARE(client.profileDob(), QStringLiteral("31/12/1990"));
    }

    void testPeopleLookupHelpersAndLocalSearch() {
        ZaloClient client;
        client.setAppLanguage(QStringLiteral("en"));
        client.setMyUidForTesting(QStringLiteral("u-me"));

        QCOMPARE(client.phoneDigits(QStringLiteral("+84 (912) 345-678")), QStringLiteral("+84912345678"));
        QCOMPARE(client.phoneDigitCount(QStringLiteral("+84 (912) 345-678")), 11);
        QVERIFY(client.looksLikePhone(QStringLiteral("+84 912-345-678")));
        QVERIFY(client.looksLikePhone(QStringLiteral("0912345678")));
        QVERIFY(client.looksLikePhone(QStringLiteral("0912.345.678")));
        QVERIFY(!client.looksLikePhone(QStringLiteral("12345678")));
        QVERIFY(!client.looksLikePhone(QStringLiteral("abc 0912345678")));
        QVERIFY(!client.looksLikePhone(QStringLiteral("+84 912 345 678 901 23")));
        QCOMPARE(client.normalizeUsernameQuery(QStringLiteral("  @@@alice ")), QStringLiteral("alice"));
        QCOMPARE(client.normalizeUsernameQuery(QStringLiteral("@")), QString());

        client.setFriendsForTesting({QStringLiteral("u-friend")});
        client.setUserForTesting(QStringLiteral("u-friend"), QStringLiteral("Alice Nguyễn"), QStringLiteral("a.png"));
        client.setUserForTesting(QStringLiteral("u-other"), QStringLiteral("Alice Other"), QStringLiteral("o.png"));
        client.setUserForTesting(QStringLiteral("u-me"), QStringLiteral("Alice Self"), QStringLiteral("self.png"));
        ConversationItem recent;
        recent.id = QStringLiteral("u-recent");
        recent.name = QStringLiteral("Alice Recent");
        recent.avatarUrl = QStringLiteral("r.png");
        client.conversationModel()->addConversation(recent);

        QVariantList hits = client.searchLocalPeople(QStringLiteral("alice"));
        QCOMPARE(hits.size(), 3);
        QCOMPARE(hits.first().toMap().value("uid").toString(), QStringLiteral("u-friend"));
        QVERIFY(hits.first().toMap().value("isFriend").toBool());
        QSet<QString> ids;
        for (const QVariant& hit : hits) ids.insert(hit.toMap().value("uid").toString());
        QVERIFY(ids.contains(QStringLiteral("u-recent")));
        QVERIFY(ids.contains(QStringLiteral("u-other")));
        QVERIFY(!ids.contains(QStringLiteral("u-me")));

        hits = client.searchLocalPeople(QStringLiteral("nguyen"));
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.first().toMap().value("uid").toString(), QStringLiteral("u-friend"));
        QVERIFY(client.searchLocalPeople(QStringLiteral("zzz")).isEmpty());

        client.setHiddenThreadsForTesting({QStringLiteral("u-recent")});
        hits = client.searchLocalPeople(QStringLiteral("alice"));
        QCOMPARE(hits.size(), 2);
        for (const QVariant& hit : hits)
            QVERIFY(hit.toMap().value("uid").toString() != QStringLiteral("u-recent"));
    }

    void testLabelFolderSettingsValidationAndPersistence() {
        ZaloClient client;
        QSignalSpy settingsSpy(&client, &ZaloClient::settingsChanged);

        client.setLabelFolderStyle(QStringLiteral("squircle"));
        QCOMPARE(client.labelFolderStyle(), QStringLiteral("squircle"));
        QCOMPARE(QSettings().value(QStringLiteral("settings/labelFolderStyle")).toString(), QStringLiteral("squircle"));
        const int afterStyle = settingsSpy.count();
        client.setLabelFolderStyle(QStringLiteral("squircle"));
        client.setLabelFolderStyle(QStringLiteral("neon"));
        QCOMPARE(client.labelFolderStyle(), QStringLiteral("squircle"));
        QCOMPARE(settingsSpy.count(), afterStyle);

        client.setLabelFolderBadge(QStringLiteral("tag"));
        QCOMPARE(client.labelFolderBadge(), QStringLiteral("tag"));
        QCOMPARE(QSettings().value(QStringLiteral("settings/labelFolderBadge")).toString(), QStringLiteral("tag"));
        client.setLabelFolderBadge(QStringLiteral("none"));
        QCOMPARE(client.labelFolderBadge(), QStringLiteral("tag"));

        client.setLabelFolderShowCount(true);
        QCOMPARE(client.labelFolderShowCount(), true);
        QCOMPARE(QSettings().value(QStringLiteral("settings/labelFolderShowCount")).toBool(), true);

        client.setNotifyFriendRequests(false);
        QCOMPARE(client.notifyFriendRequests(), false);
        QCOMPARE(QSettings().value(QStringLiteral("settings/notifyFriendRequests")).toBool(), false);

        client.setLabelFolderStyle(QStringLiteral("classic"));
        client.setLabelFolderBadge(QStringLiteral("initials"));
        client.setLabelFolderShowCount(false);
        client.setNotifyFriendRequests(true);
    }

    void testVideoThumbCacheStoreAndLookup() {
        const QString key = QStringLiteral("fixture-video-key");
        const QString stale = MediaUtils::cachedVideoThumbPath(key);
        if (!stale.isEmpty()) QFile::remove(stale);

        const QString saved = MediaUtils::saveVideoThumbCache(key, QByteArray("fixture-png-bytes"));
        QVERIFY(!saved.isEmpty());
        QVERIFY(QFile::exists(saved));
        QCOMPARE(MediaUtils::cachedVideoThumbPath(key), saved);
        QCOMPARE(MediaUtils::cachedVideoThumbPath(QString()), QString());
        QCOMPARE(MediaUtils::saveVideoThumbCache(QString(), QByteArray("x")), QString());
        QCOMPARE(MediaUtils::saveVideoThumbCache(key, QByteArray()), QString());
        QVERIFY(QFile::remove(saved));
        QCOMPARE(MediaUtils::cachedVideoThumbPath(key), QString());
    }

    void testSaveCredentialsWithoutCallbackWritesSessionFile() {
        SecretStore::clearCacheForTesting();
        const QByteArray key(32, 'K');
        SecretStore::setBackendForTesting(
            [key](const QString&, const QString&, int) {
                return SecretStore::ReadResult{SecretStore::ReadStatus::Found, key};
            },
            [](const QString&, const QByteArray&, const QString&, int) { return true; });
        auto cleanup = qScopeGuard([]() {
            SecretStore::setBackendForTesting({}, {});
            SecretStore::clearCacheForTesting();
        });

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("session.json"));
        QNetworkAccessManager nam;
        SessionCookieJar jar;
        QNetworkCookie cookie("zpsid", "fixture-session");
        cookie.setDomain(QStringLiteral(".zalo.me"));
        cookie.setPath(QStringLiteral("/"));
        jar.insertCookie(cookie);
        ZaloSession session(&nam, &jar);
        session.login(QStringLiteral("fixture-save-imei"), QStringLiteral("fixture-save-ua"), QStringLiteral("en"));
        session.saveCredentials(path, &session);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(path), 5000);

        SessionCookieJar restoredJar;
        bool finished = false;
        bool loaded = false;
        QString imei;
        QString userAgent;
        ZaloSession::loadCredentials(path, &restoredJar, &session,
            [&](bool ok, const QString& loadedImei, const QString& loadedUa) {
                finished = true;
                loaded = ok;
                imei = loadedImei;
                userAgent = loadedUa;
            });
        QTRY_VERIFY_WITH_TIMEOUT(finished, 5000);
        QVERIFY(loaded);
        QCOMPARE(imei, QStringLiteral("fixture-save-imei"));
        QCOMPARE(userAgent, QStringLiteral("fixture-save-ua"));
        QCOMPARE(restoredJar.cookiesForUrl(QUrl(QStringLiteral("https://chat.zalo.me/"))).size(), 1);
    }

    void testFailedSessionRestoreKeepsSavedCredentials() {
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
        auto cleanup = qScopeGuard([]() {
            SecretStore::setBackendForTesting({}, {});
            SecretStore::clearCacheForTesting();
        });

        const QString credsPath = ZaloApiClient::credentialsPath();
        const QString appData = QFileInfo(credsPath).absolutePath();
        const QString sessionKeyPath = QDir(appData).filePath(QStringLiteral("session.key"));
        QDir().mkpath(appData);
        for (const QString& path : {credsPath, sessionKeyPath}) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(path == credsPath ? QByteArray("enc:v1:fixture") : QByteArray(32, 'k'));
        }

        ZaloClient client;
        client.failRestoreForTesting(QStringLiteral("fixture_restore_failure"));
        QTest::qWait(100);
        QVERIFY2(QFile::exists(credsPath), "failed restore must keep session.json");
        QVERIFY2(QFile::exists(sessionKeyPath), "failed restore must keep session.key");
        QMutexLocker locker(&deletedMutex);
        QVERIFY2(!deletedPurposes.contains(QStringLiteral("session_credentials")),
                 "failed restore must not delete the session key from the keyring");
        QFile::remove(credsPath);
        QFile::remove(sessionKeyPath);
    }

    void testDeepLinkParsingAndForwarding() {
        using DeepLink = Sen::Core::Network::DeepLink;
        auto parsed = [](const QString& raw) { return DeepLink::parse(raw); };
        {
            const DeepLink l = parsed("zalo://conversation?phone=%2B84901234567");
            QCOMPARE(l.kind, DeepLink::Kind::Phone);
            QCOMPARE(l.value, QStringLiteral("84901234567"));
            QVERIFY(l.openChat);
        }
        {
            const DeepLink l = parsed("zalo://conversation?username=alice.ng");
            QCOMPARE(l.kind, DeepLink::Kind::Username);
            QCOMPARE(l.value, QStringLiteral("alice.ng"));
            QVERIFY(l.openChat);
        }
        {
            const DeepLink l = parsed("zalo://conversation?id=123456789");
            QCOMPARE(l.kind, DeepLink::Kind::Thread);
            QCOMPARE(l.value, QStringLiteral("123456789"));
            QVERIFY(l.openChat);
        }
        {
            const DeepLink l = parsed("zalo://phone/84901234567");
            QCOMPARE(l.kind, DeepLink::Kind::Phone);
            QCOMPARE(l.value, QStringLiteral("84901234567"));
            QVERIFY(!l.openChat);
        }
        {
            const DeepLink l = parsed("https://zalo.me/g/abc123");
            QCOMPARE(l.kind, DeepLink::Kind::GroupInvite);
            QCOMPARE(l.value, QStringLiteral("https://zalo.me/g/abc123"));
        }
        QCOMPARE(parsed("https://zalo.me/creategroup").kind, DeepLink::Kind::CreateGroup);
        QCOMPARE(parsed("https://chat.zalo.me/84901234567").value, QStringLiteral("84901234567"));
        QVERIFY(!parsed("https://chat.zalo.me/123456").isValid());
        QVERIFY(!parsed("https://evil.com/84901234567").isValid());
        QVERIFY(!parsed("https://zalo.me.evil.com/123456").isValid());
        QVERIFY(!parsed("https://user@zalo.me/123456").isValid());
        QVERIFY(!parsed("https://zalo.me:8443/123456").isValid());
        QVERIFY(!parsed("zalo://conversation?phone=abc").isValid());
        QVERIFY(!parsed("zalo://phone/12").isValid());
        QVERIFY(!parsed("https://zalo.me/g/ab").isValid());
        QVERIFY(!parsed("javascript:alert(1)").isValid());
        QVERIFY(!parsed(QStringLiteral("https://zalo.me/") + QString(2050, QLatin1Char('1'))).isValid());
        QVERIFY(DeepLink::isLaunchUrl("zalo://conversation?id=1"));
        QVERIFY(DeepLink::isLaunchUrl("https://zalo.me/84901234567"));
        QVERIFY(!DeepLink::isLaunchUrl("https://evil.com/123456"));
        QVERIFY(!DeepLink::isLaunchUrl("--debug"));
        QVERIFY(!DeepLink::isLaunchUrl("notes.txt"));

        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        SingleInstance first(QStringLiteral("fixture-deeplink-data-dir"), runtime.path());
        QVERIFY(first.start());
        QSignalSpy opened(&first, &SingleInstance::openRequested);
        SingleInstance second(QStringLiteral("fixture-deeplink-data-dir"), runtime.path());
        QVERIFY(!second.start({"zalo://conversation?phone=84901234567", "https://zalo.me/g/abcd"}));
        QTRY_COMPARE_WITH_TIMEOUT(opened.count(), 2, 5000);
        QCOMPARE(opened.at(0).first().toString(), QStringLiteral("zalo://conversation?phone=84901234567"));
        QCOMPARE(opened.at(1).first().toString(), QStringLiteral("https://zalo.me/g/abcd"));
        first.release();
    }

    void testV135DefaultsRenderAndUrlPolicy() {
        ZaloClient client;
        const QVariantList options = client.defaultReactionOptions();
        QCOMPARE(options.size(), 12);
        client.setDefaultReaction(QStringLiteral("heart"));
        QCOMPARE(client.defaultReaction(), QStringLiteral("heart"));
        QCOMPARE(client.defaultReactionEmoji(), QString::fromUtf8("❤️"));
        client.setDefaultReaction(QStringLiteral("not-a-reaction"));
        QCOMPARE(client.defaultReaction(), QStringLiteral("heart"));

        using RP = Sen::Core::Platform::RenderProfile;
        namespace RG = Sen::Core::Platform::RenderGuard;
        RP::Inputs in;
        in.hardwareAcceleration = true;
        in.hasRenderNode = true;
        in.backendChoice = QStringLiteral("opengl");
        QCOMPARE(RP::decide(in).backend, RP::Backend::OpenGL);
        in.backendChoice = QStringLiteral("vulkan");
        in.vulkanProbeFailed = true;
        QCOMPARE(RP::decide(in).backend, RP::Backend::Software);
        in.vulkanProbeFailed = false;
        in.qtHasVulkan = true;
        QCOMPARE(RP::decide(in).backend, RP::Backend::Vulkan);
        in.backendChoice.clear();
        in.wayland = true;
        QCOMPARE(RP::decide(in).backend, RP::Backend::Default);
        QVERIFY(RP::decide(in).reason.contains(QStringLiteral("Wayland")));
        QCOMPARE(RP::backendFromName(QStringLiteral("vulkan")), RP::Backend::Vulkan);
        QVERIFY(!RG::crashMarkerPath().isEmpty());

        QCOMPARE(Sen::Core::Network::UrlPolicy::sanitizeRemoteReference(QStringLiteral("  https://example.com/a.png  ")),
                 QStringLiteral("https://example.com/a.png"));
        QVERIFY(Sen::Core::Network::UrlPolicy::sanitizeRemoteReference(QStringLiteral("/etc/passwd")).isEmpty());
        QVERIFY(Sen::Core::Network::UrlPolicy::sanitizeRemoteReference(QStringLiteral("file:///tmp/a")).isEmpty());
        QVERIFY(Sen::Core::Network::UrlPolicy::isLocalReference(QStringLiteral("/tmp/a.png")));
        QVERIFY(!Sen::Core::Network::UrlPolicy::isLocalReference(QString()));
        QCOMPARE(Sen::Core::Network::UrlPolicy::sanitizeRemoteReference(QStringLiteral("zalo.me/fixture")),
                 QStringLiteral("http://zalo.me/fixture"));
    }

    void testV134HistoricRevealGifPrepareAndStorageSummary() {
        using namespace Sen::Core::Network;
        using namespace Sen::Core::Offline;
        using namespace Sen::Core::Platform;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString uid = QStringLiteral("u-v134");
        const QString conv = QStringLiteral("conv-v134-reveal");
        {
            ZaloClient client;
            QVERIFY(client.offlineStore()->initializeDatabase(tmp.filePath(QStringLiteral("offline.db"))));
            client.setMyUidForTesting(uid);
            client.offlineStore()->bindOwner(uid);
            QCOMPARE(client.offlineStore()->ownerUid(), uid);
            client.setLoggedInForTesting(false);
            QVERIFY(client.offlineStore()->beginBatch());
            auto saveMsg = [&](const QString& id, qint64 ts) {
                MessageItem m;
                m.id = id;
                m.cliMsgId = QStringLiteral("cli-") + id;
                m.senderId = QStringLiteral("u-peer");
                m.senderName = QStringLiteral("Fixture");
                m.messageType = QStringLiteral("text");
                m.text = QStringLiteral("msg ") + id;
                m.ts = ts;
                return client.offlineStore()->saveMessage(conv, m);
            };
            QVERIFY(saveMsg(QStringLiteral("old-target"), 100));
            for (int i = 0; i < 6000; ++i) {
                const QString id = QString::number(101 + i);
                QVERIFY(saveMsg(id, 101 + i));
            }
            client.offlineStore()->endBatch();
            ConversationItem convItem;
            convItem.id = conv;
            convItem.name = QStringLiteral("Fixture");
            QVERIFY(client.offlineStore()->saveConversation(convItem));
            ZaloOfflineStore::CachedProfile group;
            group.id = QStringLiteral("grp-v134");
            group.name = QStringLiteral("Fixture Group");
            group.avatar = QString();
            group.isGroup = true;
            group.memberCount = 4;
            QVERIFY(client.offlineStore()->saveProfile(group));
            QVERIFY(client.openOfflineCacheForTesting(uid));
            client.selectConversation(conv, QStringLiteral("Fixture"), QString());
            QCOMPARE(client.revealMessageResult(QStringLiteral("old-target")), ZaloClient::RevealResult::TooFar);
            QSignalSpy noticeSpy(&client, &ZaloClient::notice);
            QVERIFY(!client.revealMessage(QStringLiteral("old-target")));
            QCOMPARE(noticeSpy.count(), 1);
            QCOMPARE(noticeSpy.first().first().toString(), client.revealTooFarText());

            const QVariantList groups = client.groupsForInvite(QStringLiteral("u-peer"));
            bool foundGroup = false;
            for (const QVariant& v : groups) {
                const QVariantMap g = v.toMap();
                if (g.value(QStringLiteral("id")).toString() != QStringLiteral("grp-v134")) continue;
                foundGroup = true;
                QCOMPARE(g.value(QStringLiteral("name")).toString(), QStringLiteral("Fixture Group"));
                QCOMPARE(g.value(QStringLiteral("memberCount")).toInt(), 4);
            }
            QVERIFY(foundGroup);
        }

        {
            QImage img(3, 2, QImage::Format_ARGB32);
            img.fill(Qt::red);
            const QString gifPath = tmp.filePath(QStringLiteral("v134.png"));
            QVERIFY(img.save(gifPath, "PNG"));
            QFile file(gifPath);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray expected = file.readAll();
            file.close();
            const ZaloSession::GifUpload prepared = ZaloSession::prepareGifUpload(gifPath);
            QCOMPARE(prepared.bytes, expected);
            QCOMPARE(prepared.totalSize, qint64(expected.size()));
            QCOMPARE(prepared.frameSize, QSize(3, 2));
            QVERIFY(!prepared.thumb.isEmpty());
            QCOMPARE(prepared.checksum.size(), 32);
            QVERIFY(ZaloSession::prepareGifUpload(tmp.filePath(QStringLiteral("missing.gif"))).bytes.isEmpty());
        }

        {
            StorageManager storage;
            QCOMPARE(storage.formatBytes(512), QStringLiteral("512 B"));
            QCOMPARE(storage.formatBytes(2048), QStringLiteral("2 KB"));
            QCOMPARE(storage.formatBytes(1048576), QStringLiteral("1.0 MB"));
            QCOMPARE(storage.formatBytes(1073741824), QStringLiteral("1.0 GB"));
            QVERIFY(QDir().mkpath(StorageManager::directory(QStringLiteral("avatars"))));
            const QString fixture = StorageManager::directory(QStringLiteral("avatars"))
                                    + QStringLiteral("/v134-fixture.bin");
            QFile fixtureFile(fixture);
            QVERIFY(fixtureFile.open(QIODevice::WriteOnly));
            QCOMPARE(fixtureFile.write(QByteArray(2048, 'x')), qint64(2048));
            fixtureFile.close();
            QSignalSpy summarySpy(&storage, &StorageManager::usageSummaryChanged);
            storage.usage();
            QVERIFY(summarySpy.wait(5000));
            QVERIFY(storage.cacheTotalBytes() >= 2048);
            QVERIFY(storage.cacheTotalFiles() >= 1);
            bool hasAvatars = false;
            for (const QVariant& v : storage.cacheItems()) {
                if (v.toMap().value(QStringLiteral("key")).toString() == QLatin1String("avatars")) hasAvatars = true;
            }
            QVERIFY(hasAvatars);
            QSignalSpy changedSpy(&storage, &StorageManager::usageChanged);
            storage.clearAllCaches();
            QVERIFY(changedSpy.wait(5000));
            QVERIFY(!QFile::exists(fixture));
        }
    }

    void testSystemTraySync() {
        SystemTrayController tray;
        tray.setUnreadCount(5);
        tray.setUnreadCount(99);
        tray.setUnreadCount(100);
        tray.setUnreadCount(150, true);
        tray.setUnreadCount(0);

        tray.setUnreadCount(5, false, true);
        const QColor mutedFill = tray.badgeImage().pixelColor(30, 44);
        QVERIFY(mutedFill.red() < 150 && mutedFill.green() < 150 && qAbs(mutedFill.red() - mutedFill.green()) < 30);
        tray.setUnreadCount(5, false, false);
        const QColor unmutedFill = tray.badgeImage().pixelColor(30, 44);
        QVERIFY(unmutedFill.red() > 200 && unmutedFill.green() < 100);
        tray.setUnreadCount(5, true, true);
        const QColor mentionFill = tray.badgeImage().pixelColor(30, 44);
        QVERIFY(mentionFill.red() > 200 && mentionFill.green() < 100);

        auto findByLabel = [&tray](const QString& needle) -> QVariantMap {
            for (const QVariant& v : tray.menuSnapshot()) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("label")).toString().contains(needle)) return m;
            }
            return {};
        };
        tray.setLanguage(QStringLiteral("en"));
        QSignalSpy settingsSpy(&tray, &SystemTrayController::openSettingsRequested);
        QSignalSpy notificationsSpy(&tray, &SystemTrayController::notificationsToggled);
        tray.setNotificationsEnabled(false);
        const QVariantMap notifications = findByLabel(QStringLiteral("Notifications"));
        QCOMPARE(notifications.value(QStringLiteral("toggle-state")).toInt(), 0);
        QVERIFY(tray.triggerMenuItem(notifications.value(QStringLiteral("id")).toInt()));
        QCOMPARE(notificationsSpy.count(), 1);
        tray.setNotificationsEnabled(true);
        const QVariantMap settings = findByLabel(QStringLiteral("Settings"));
        QVERIFY(tray.triggerMenuItem(settings.value(QStringLiteral("id")).toInt()));
        QCOMPARE(settingsSpy.count(), 1);
    }
};

QTEST_MAIN(TestE2E)
#include "test_e2e.moc"
