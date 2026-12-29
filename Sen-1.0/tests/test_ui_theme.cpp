#include "test_system.h"

void TestSystem::testAppIconFollowsThemeAccent() {
        const QImage blue = AppIcon::render(QColor("#0068FF"), 64);
        const QImage red = AppIcon::render(QColor("#D93025"), 64);
        QVERIFY(!blue.isNull());
        QVERIFY(!red.isNull());
        QCOMPARE(blue.size(), QSize(64, 64));
        QVERIFY(blue != red);
        int bluePixels = 0;
        int redPixels = 0;
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                const QColor b = blue.pixelColor(x, y);
                if (b.alpha() == 255 && b.blue() > b.red() + 20) ++bluePixels;
                const QColor r = red.pixelColor(x, y);
                if (r.alpha() == 255 && r.red() > r.blue() + 20) ++redPixels;
            }
        }
        QVERIFY(bluePixels > 500);
        QVERIFY(redPixels > 500);

        // Mono master: tinted by substituting currentColor, transparent corners.
        const QImage mono = AppIcon::renderMono(QColor("#24564C"), 64);
        QVERIFY(!mono.isNull());
        QCOMPARE(mono.size(), QSize(64, 64));
        QCOMPARE(mono.pixelColor(1, 1).alpha(), 0);
        int tealPixels = 0;
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                const QColor c = mono.pixelColor(x, y);
                if (c.alpha() > 200 && c.green() > c.red() + 20 && c.blue() > c.red() + 20) ++tealPixels;
            }
        }
        QVERIFY(tealPixels > 200);
        QVERIFY(mono != AppIcon::renderMono(QColor("#D93025"), 64));

        // QML in-app marks request the mono master via image://appicon/<hex>.
        Sen::Core::Platform::AppIconImageProvider provider;
        QSize providedSize;
        const QImage viaProvider = provider.requestImage(QStringLiteral("24564C"), &providedSize, QSize(64, 64));
        QVERIFY(!viaProvider.isNull());
        QCOMPARE(providedSize, QSize(64, 64));
        int providerPixels = 0;
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                const QColor c = viaProvider.pixelColor(x, y);
                if (c.alpha() > 200 && c.green() > c.red() + 20 && c.blue() > c.red() + 20) ++providerPixels;
            }
        }
        QVERIFY(providerPixels > 200);
    }

void TestSystem::testSystemFontFamilyFromSpec() {
        using Sen::Core::Platform::ThemeManager;
        QCOMPARE(ThemeManager::familyFromFontSpec("Ubuntu Medium 12"), QString("Ubuntu"));
        QCOMPARE(ThemeManager::familyFromFontSpec("Noto Sans Bold Italic 11"), QString("Noto Sans"));
        QCOMPARE(ThemeManager::familyFromFontSpec("Cantarell 11"), QString("Cantarell"));
        QCOMPARE(ThemeManager::familyFromFontSpec("Noto Sans,10,-1,5,400,0,0,0,0,0"), QString("Noto Sans"));
        QCOMPARE(ThemeManager::familyFromFontSpec("Source Code Pro Semibold 10.5"), QString("Source Code Pro"));
        QCOMPARE(ThemeManager::familyFromFontSpec("Medium"), QString("Medium"));
        QCOMPARE(QQuickWindow::textRenderType(), QQuickWindow::NativeTextRendering);
    }

void TestSystem::testFilePickerHelpersWithoutQtQuickDialogs() {
        using Sen::Core::Platform::FilePicker;
        const auto filters = FilePicker::parseNameFilters({QStringLiteral("Hình ảnh (*.jpg *.png *.jpg)"),
                                                           QStringLiteral("Tất cả các tệp (*.*)"),
                                                           QStringLiteral("Plain")});
        QCOMPARE(filters.size(), 3);
        QCOMPARE(filters.at(0).patterns, QStringList({QStringLiteral("*.jpg"), QStringLiteral("*.png")}));
        QCOMPARE(filters.at(1).patterns, QStringList({QStringLiteral("*")}));
        QCOMPARE(filters.at(2).patterns, QStringList({QStringLiteral("Plain")}));

        const QList<QUrl> urls = FilePicker::urlsFromLines("/tmp/fixture a.png\n\n/tmp/fixture-b.jpg\n");
        QCOMPARE(urls.size(), 2);
        QCOMPARE(urls.at(0), QUrl::fromLocalFile(QStringLiteral("/tmp/fixture a.png")));

        const QStringList zenity = FilePicker::zenityArguments(FilePicker::OpenFiles, QStringLiteral("Fixture"),
                                                               filters.mid(0, 1), QString());
        QVERIFY(zenity.contains(QStringLiteral("--multiple")));
        QVERIFY(zenity.contains(QStringLiteral("--file-filter=Hình ảnh (*.jpg *.png *.jpg) | *.jpg *.png")));
        const QStringList save = FilePicker::zenityArguments(FilePicker::SaveFile, QString(), {}, QStringLiteral("/tmp/x.jpg"));
        QVERIFY(save.contains(QStringLiteral("--save")));
        QVERIFY(save.contains(QStringLiteral("--filename=/tmp/x.jpg")));
        const QStringList kde = FilePicker::kdialogArguments(FilePicker::SaveFile, QString(), filters.mid(0, 1),
                                                             QStringLiteral("/tmp/x.jpg"));
        QCOMPARE(kde.first(), QStringLiteral("--getsavefilename"));
        QCOMPARE(kde.at(1), QStringLiteral("/tmp/x.jpg"));
        QCOMPARE(kde.last(), QStringLiteral("*.jpg *.png|Hình ảnh (*.jpg *.png *.jpg)"));

        FilePicker picker;
        QCOMPARE(picker.fileMode(), FilePicker::OpenFile);
        QVERIFY(picker.selectedFile().isEmpty());
        QVERIFY(!picker.busy());
    }

void TestSystem::testUiFontNeverFallsBackToEmojiFamily() {
        using Sen::Core::Platform::ThemeManager;
        const QString emojiFamily = ThemeManager::registerEmojiFallbackFont();
        const QString fallback = ThemeManager::fallbackUiFamily();
        QVERIFY(!fallback.isEmpty());
        QVERIFY(ThemeManager::isUsableUiFamily(fallback));
        QVERIFY(ThemeManager::isEmojiOrSymbolFamily(QStringLiteral("Noto Color Emoji")));
        QVERIFY(ThemeManager::isEmojiOrSymbolFamily(QStringLiteral("Symbol")));
        QVERIFY(!ThemeManager::isEmojiOrSymbolFamily(fallback));
        if (!emojiFamily.isEmpty()) {
            QVERIFY(ThemeManager::isEmojiOrSymbolFamily(emojiFamily));
            QVERIFY(!ThemeManager::isUsableUiFamily(emojiFamily));
        }
        QVERIFY(ThemeManager::installedFamilyName(QStringLiteral("Fixture Missing Sans")).isEmpty());
        QVERIFY(!ThemeManager::isUsableUiFamily(QStringLiteral("Fixture Missing Sans")));

        const auto onlyFixture = [](const QString& f) { return f == QLatin1String("Fixture Sans"); };
        QCOMPARE(ThemeManager::chooseUiFont({QString(), QStringLiteral("Fixture Sans Medium 12")}, onlyFixture,
                                            QStringLiteral("Fallback")), QStringLiteral("Fixture Sans"));
        QCOMPARE(ThemeManager::chooseUiFont({QStringLiteral("Fixture Mono,10,-1"), QStringLiteral("Fixture Sans")},
                                            onlyFixture, QStringLiteral("Fallback")), QStringLiteral("Fixture Sans"));
        QCOMPARE(ThemeManager::chooseUiFont({QStringLiteral("Ubuntu,12,-1,5,500,0,0,0,0,0,0,0,0,0,0,1,Medium")},
                                            onlyFixture, QStringLiteral("Fallback")), QStringLiteral("Fallback"));

        QFont::insertSubstitution(QStringLiteral("Fixture Missing Sans"), emojiFamily.isEmpty() ? fallback : emojiFamily);
        const QString resolved = ThemeManager::resolveFontSpecForTesting(QStringLiteral("Fixture Missing Sans,12,-1,5,500"));
        QCOMPARE(resolved, fallback);
        QVERIFY(!ThemeManager::isEmojiOrSymbolFamily(resolved));

        QSettings settings;
        const QVariant savedDesktop = settings.value("appearance/cachedDesktopFont");
        settings.setValue("appearance/cachedSystemFont", emojiFamily.isEmpty() ? QStringLiteral("Sen Color Emoji") : emojiFamily);
        settings.setValue("appearance/cachedDesktopFont", emojiFamily.isEmpty() ? QStringLiteral("Sen Color Emoji") : emojiFamily);
        settings.sync();
        {
            ThemeManager tm;
            QVERIFY(!tm.systemFontFamily().isEmpty());
            QVERIFY(!ThemeManager::isEmojiOrSymbolFamily(tm.systemFontFamily()));
            QVERIFY(!ThemeManager::isEmojiOrSymbolFamily(QGuiApplication::font().family()));
        }
        settings.sync();
        QVERIFY(!settings.contains("appearance/cachedSystemFont"));
        QVERIFY(!ThemeManager::isEmojiOrSymbolFamily(settings.value("appearance/cachedDesktopFont").toString()));
        if (savedDesktop.isValid()) settings.setValue("appearance/cachedDesktopFont", savedDesktop);
        else settings.remove("appearance/cachedDesktopFont");
    }

void TestSystem::testKdeGlobalsThemeParsing() {
        using Sen::Core::Platform::ThemeManager;
        bool known = true;
        const QByteArray dark =
            "[ColorEffects:Disabled]\nColor=56,56,56\n\n[Colors:Window]\nBackgroundAlternate=49,54,59\n"
            "BackgroundNormal=32,35,38\nForegroundNormal=252,252,252\n\n[General]\nAccentColor=61,174,233\n"
            "ColorScheme=BreezeDark\nfont=Noto Sans,10,-1,5,400,0,0,0,0,0\n";
        QVERIFY(ThemeManager::kdeDarkFromGlobals(dark, &known));
        QVERIFY(known);
        QCOMPARE(ThemeManager::kdeAccentFromGlobals(dark), QColor(61, 174, 233));

        const QByteArray light = "[Colors:Window]\nBackgroundNormal=239,240,241\n[General]\nColorScheme=BreezeDark\n";
        QVERIFY(!ThemeManager::kdeDarkFromGlobals(light, &known));
        QVERIFY(known);

        QVERIFY(ThemeManager::kdeDarkFromGlobals("[General]\nColorScheme=BreezeDark\n", &known));
        QVERIFY(known);
        QVERIFY(ThemeManager::kdeDarkFromGlobals("[KDE]\nLookAndFeelPackage=org.kde.breezedark.desktop\n", &known));
        QVERIFY(known);
        QVERIFY(!ThemeManager::kdeDarkFromGlobals("[General]\nColorScheme=BreezeLight\n", &known));
        QVERIFY(known);

        QVERIFY(!ThemeManager::kdeDarkFromGlobals("[Colors:View]\nBackgroundNormal=0,0,0\n", &known));
        QVERIFY(!known);
        QVERIFY(!ThemeManager::kdeAccentFromGlobals("[General]\nAccentColor=bad\n").isValid());
        QVERIFY(!ThemeManager::kdeAccentFromGlobals("").isValid());
    }

void TestSystem::testPortalAndGtkThemeParsing() {
        using Sen::Core::Platform::ThemeManager;
        bool known = false;

        QVERIFY(ThemeManager::portalColorSchemeFromVariant(QVariant(uint(1)), &known));
        QVERIFY(known);
        QVERIFY(!ThemeManager::portalColorSchemeFromVariant(QVariant(uint(2)), &known));
        QVERIFY(known);
        QVERIFY(!ThemeManager::portalColorSchemeFromVariant(QVariant(uint(0)), &known));
        QVERIFY(!known);

        const QVariant nestedDark = QVariant::fromValue(QDBusVariant(QVariant::fromValue(QDBusVariant(QVariant(uint(1))))));
        QVERIFY(ThemeManager::portalColorSchemeFromVariant(nestedDark, &known));
        QVERIFY(known);

        QVERIFY(ThemeManager::portalColorSchemeFromVariant(QStringLiteral("prefer-dark"), &known));
        QVERIFY(known);
        QVERIFY(!ThemeManager::portalColorSchemeFromVariant(QStringLiteral("default"), &known));
        QVERIFY(known);
        QVERIFY(!ThemeManager::portalColorSchemeFromVariant(QStringLiteral("prefer-light"), &known));
        QVERIFY(known);
        QVERIFY(!ThemeManager::portalColorSchemeFromVariant(QVariant(), &known));
        QVERIFY(!known);

        const QColor portalAccent = ThemeManager::portalAccentFromVariant(
            QVariant::fromValue(QDBusVariant(QVariantList{0.2, 0.4, 0.8})));
        QVERIFY(portalAccent.isValid());
        QCOMPARE(portalAccent.red(), qRound(0.2 * 255.0));
        QCOMPARE(portalAccent.blue(), qRound(0.8 * 255.0));
        QVERIFY(!ThemeManager::portalAccentFromVariant(QVariantList{1.2, 0.4, 0.8}).isValid());
        QVERIFY(!ThemeManager::portalAccentFromVariant(QVariantList{-0.1, 0.4, 0.8}).isValid());
        QVERIFY(!ThemeManager::portalAccentFromVariant(QVariantList{qQNaN(), 0.4, 0.8}).isValid());

        QVERIFY(ThemeManager::gtkDarkFromSettingsIni("[Settings]\ngtk-application-prefer-dark-theme=1\n", &known));
        QVERIFY(known);
        QVERIFY(ThemeManager::gtkDarkFromSettingsIni("[Settings]\ngtk-application-prefer-dark-theme=true\n", &known));
        QVERIFY(known);
        QVERIFY(ThemeManager::gtkDarkFromSettingsIni("[Settings]\ngtk-theme-name=Adwaita-dark\n", &known));
        QVERIFY(known);
        QVERIFY(!ThemeManager::gtkDarkFromSettingsIni(
            "[Settings]\ngtk-application-prefer-dark-theme=0\ngtk-theme-name=Adwaita\n", &known));
        QVERIFY(known);
        QVERIFY(!ThemeManager::gtkDarkFromSettingsIni("", &known));
        QVERIFY(!known);

        const QPalette original = QGuiApplication::palette();
        QPalette lightDefault;
        lightDefault.setColor(QPalette::Window, QColor("#efefef"));
        lightDefault.setColor(QPalette::Base, QColor("#ffffff"));
        lightDefault.setColor(QPalette::WindowText, QColor("#111111"));
        QGuiApplication::setPalette(lightDefault);
        {
            ThemeManager theme;
            theme.setThemeMode(ThemeManager::SystemTheme);
            theme.setDarkMode(true);
            QVERIFY(theme.isDarkMode());
            QCOMPARE(theme.backgroundColor(), QColor("#151618"));
            QCOMPARE(theme.chatBackgroundColor(), QColor("#151618"));
            QCOMPARE(theme.textColor(), QColor("#E9E7E2"));
        }
        QGuiApplication::setPalette(original);
    }

void TestSystem::testQmlEngineStartup() {
        QQmlApplicationEngine engine;
        engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");

        auto themeManager = new ThemeManager(&engine);
        auto zaloClient = new ZaloClient(&engine);
        auto trayController = new SystemTrayController(&engine);

        engine.rootContext()->setContextProperty("themeManager", themeManager);
        engine.rootContext()->setContextProperty("zaloClient", zaloClient);
        engine.rootContext()->setContextProperty("trayController", trayController);

        loadMainWindow(engine);
        const auto rootObjects = engine.rootObjects();
        QVERIFY(!rootObjects.isEmpty());

        auto window = qobject_cast<QQuickWindow*>(rootObjects.first());
        QVERIFY(window != nullptr);

        Qt::WindowFlags flags = window->flags();
        QVERIFY(flags & Qt::Window);
        QVERIFY(!(flags & Qt::FramelessWindowHint));

        QVERIFY(window->minimumWidth() <= 480);
        QVERIFY(window->minimumHeight() <= 450);

        window->resize(480, 540);
        QTest::qWait(100);
        QCOMPARE(window->width(), 480);
        QCOMPARE(window->height(), 540);
        QImage quarterImg = window->grabWindow();
        quarterImg.save("/workspace/build/test_quarter_screen.png");

        auto loginView = window->findChild<QQuickItem*>("loginViewRoot");
        auto* loginIcon = window->findChild<QQuickItem*>(QStringLiteral("loginAppIcon"));
        QVERIFY(loginIcon != nullptr);
        QVERIFY(loginIcon->property("source").toString().contains(QStringLiteral("sen-icon.svg")));
        if (loginView) {
            loginView->setProperty("activeTab", 1);
            QTest::qWait(100);
            QImage phoneImg = window->grabWindow();
            phoneImg.save("/workspace/build/test_quarter_phone.png");
            loginView->setProperty("activeTab", 0);
            QTest::qWait(50);
        }

        window->resize(800, 600);
        QCOMPARE(window->width(), 800);
        QCOMPARE(window->height(), 600);

        window->resize(1280, 800);
        QCOMPARE(window->width(), 1280);
        QCOMPARE(window->height(), 800);

        window->resize(1920, 1080);
        QCOMPARE(window->width(), 1920);
        QCOMPARE(window->height(), 1080);

        const bool prevCloseToTray = zaloClient->closeToTray();
        zaloClient->setTrayAvailableForTesting(1);
        zaloClient->setCloseToTray(true);
        QCOMPARE(window->close(), false);
        QTRY_VERIFY_WITH_TIMEOUT(!window->isVisible(), 1000);
        window->show();
        QTRY_VERIFY_WITH_TIMEOUT(window->isVisible(), 1000);
        window->setProperty("forceQuit", true);
        QCOMPARE(window->close(), true);
        zaloClient->setTrayAvailableForTesting(-1);
        zaloClient->setCloseToTray(prevCloseToTray);
        QSettings().remove(QStringLiteral("settings/closeToTray"));
    }

void TestSystem::testTypedQmlSingletons() {
        ThemeManager themeMgr;
        QQmlEngine engine;
        engine.addImportPath("qrc:/");
        engine.addImportPath("qrc:/qt/qml");
        QQmlComponent c(&engine);
        c.setData("import QtQuick\nimport Sen\nQtObject {\n"
                  "  property string label: I18n.t('Tin nhắn', 'Messages')\n"
                  "  property color blue: Theme.zaloBlue\n"
                  "  property bool sameTheme: ThemeManager === ThemeManager\n}", QUrl());
        std::unique_ptr<QObject> o(c.create());
        QVERIFY2(o, qPrintable(c.errorString()));
        QCOMPARE(o->property("label").toString(), QStringLiteral("Messages"));
        QCOMPARE(o->property("blue").value<QColor>(), themeMgr.accentColor());
    }

void TestSystem::testSystemThemePaletteSnapshot() {
        const QPalette original = QGuiApplication::palette();

        QPalette system;
        system.setColor(QPalette::Window, QColor("#101010"));
        system.setColor(QPalette::Base, QColor("#0A0A0A"));
        system.setColor(QPalette::AlternateBase, QColor("#202020"));
        system.setColor(QPalette::WindowText, QColor("#EAEAEA"));
        system.setColor(QPalette::PlaceholderText, QColor("#7F7F7F"));
        system.setColor(QPalette::Link, QColor("#FF00FF"));
        QGuiApplication::setPalette(system);

        {
            ThemeManager theme;
            theme.setThemeMode(ThemeManager::SystemTheme);
            QCOMPARE(theme.backgroundColor(), QColor("#151618"));
            QCOMPARE(theme.chatBackgroundColor(), QColor("#151618"));
            QCOMPARE(theme.cardBackgroundColor(), QColor("#1A1B1D"));
            QCOMPARE(theme.textColor(), QColor("#E9E7E2"));
            QCOMPARE(QGuiApplication::palette().color(QPalette::Window), QColor("#151618"));
            QVERIFY(QGuiApplication::palette().color(QPalette::Link) != QColor("#FF00FF"));
            QCOMPARE(theme.linkColor(), QColor("#9EC3FF"));
            QCOMPARE(theme.uiLinkColor(), QColor("#9EC3FF"));
            QCOMPARE(theme.reactionSurfaceColor(), QColor("#25272A"));
            QCOMPARE(theme.inactiveSubtleColor().rgba(), QColor(233, 231, 226, 97).rgba());

            theme.setThemeMode(ThemeManager::ZaloLight);
            QCOMPARE(theme.uiAccentColor(), QColor("#0068FF"));
            QCOMPARE(theme.activenessColor(), QColor("#0068FF"));
            QCOMPARE(theme.uiLinkColor(), QColor("#0068FF"));
            QCOMPARE(theme.cardBackgroundColor(), QColor("#F5F3EF"));
            QCOMPARE(theme.reactionSurfaceColor(), QColor("#E9E6E1"));
            QCOMPARE(theme.inactiveSubtleColor().rgba(), QColor(31, 35, 40, 97).rgba());
            QCOMPARE(theme.inactiveDisabledColor().rgba(), QColor(31, 35, 40, 51).rgba());
            QCOMPARE(theme.activeDisabledColor().rgba(), QColor(0, 104, 255, 140).rgba());
            QCOMPARE(theme.dropOverlayColor().rgba(), QColor(220, 232, 255, 217).rgba());

            theme.setThemeMode(ThemeManager::ZaloDark);
            QCOMPARE(theme.activenessColor(), QColor("#9EC3FF"));
            QCOMPARE(theme.uiLinkColor(), QColor("#9EC3FF"));
            QCOMPARE(theme.cardBackgroundColor(), QColor("#1A1B1D"));
            QCOMPARE(theme.reactionSurfaceColor(), QColor("#25272A"));
            QCOMPARE(theme.inactiveSubtleColor().rgba(), QColor(233, 231, 226, 97).rgba());
            QCOMPARE(theme.inactiveDisabledColor().rgba(), QColor(233, 231, 226, 51).rgba());
            QCOMPARE(theme.activeDisabledColor().rgba(), QColor(158, 195, 255, 140).rgba());
            QCOMPARE(theme.dropOverlayColor().rgba(), QColor(22, 59, 107, 217).rgba());
        }

        QGuiApplication::setPalette(original);
    }

void TestSystem::testChatBackgroundModes() {
        {
            QSettings settings;
            settings.remove("settings/chatBackgroundMode");
            settings.remove("settings/chatBackgroundImage");
            settings.remove("settings/useAvatarAsChatBackground");
            settings.setValue("settings/chatBackgroundMode", "background");
        }
        ZaloClient client;
        QCOMPARE(client.chatBackgroundMode(), QString("none"));
        QCOMPARE(client.currentConversationBackground(), QString());

        QCOMPARE(ZaloClient::backgroundOf({{"cover", "https://x/cover.jpg"},
                                           {"bgavatar", "https://x/bg.jpg"}}),
                 QString("https://x/cover.jpg"));
        QCOMPARE(ZaloClient::backgroundOf({{"avatar", "https://x/av.jpg"},
                                           {"bgavatar", "https://x/bg.jpg"}}),
                 QString("https://x/bg.jpg"));
        QCOMPARE(ZaloClient::backgroundOf({{"avt", "https://x/avt.jpg"},
                                           {"fullAvt", "https://x/full.jpg"}}),
                 QString("https://x/full.jpg"));
        QCOMPARE(ZaloClient::backgroundOf({{"avatar", "https://x/av.jpg"}}),
                 QString("https://cover-talk.zadn.vn/default"));

        QSignalSpy bgSpy(&client, &ZaloClient::currentConversationBackgroundChanged);
        client.setGroupForTesting("grp-1", "Nh\u1ed3m th\u1eed", "https://x/group_av.jpg");
        client.setUserForTesting("u-peer-2", "B\u1ea1n th\u1eed", "https://x/peer2_av.jpg");
        client.selectConversation("grp-1", "Nh\u1ee9m th\u1eed", "https://x/group_av.jpg");
        QCOMPARE(client.currentConversationBackground(), QString());
        const int spyBeforeMode = bgSpy.count();
        client.setChatBackgroundMode("avatar");
        QCOMPARE(client.chatBackgroundMode(), QString("avatar"));
        QCOMPARE(client.currentConversationBackground(), QString("https://x/group_av.jpg"));
        QCOMPARE(bgSpy.count(), spyBeforeMode + 1);

        client.selectConversation("u-peer-2", QString(), QString());
        QCOMPARE(client.currentConversationBackground(), QString("https://x/peer2_av.jpg"));
        QCOMPARE(bgSpy.count(), spyBeforeMode + 2);

        client.openWelcomeScreen();
        QCOMPARE(client.currentConversationBackground(), QString());
        QCOMPARE(bgSpy.count(), spyBeforeMode + 3);

        client.selectConversation("grp-1", "Nh\u1ee9m th\u1eed", "https://x/group_av.jpg");
        QCOMPARE(client.currentConversationBackground(), QString("https://x/group_av.jpg"));
        QCOMPARE(bgSpy.count(), spyBeforeMode + 4);

        client.setChatBackgroundMode("wallpaper");
        QCOMPARE(client.chatBackgroundMode(), QString("none"));
        QCOMPARE(client.currentConversationBackground(), QString());

        QTemporaryFile source;
        source.setFileTemplate(QDir::tempPath() + QStringLiteral("/sen_bg_XXXXXX.png"));
        QVERIFY(source.open());
        source.write("fake-image-bytes");
        source.flush();

        client.setChatBackgroundImage(QUrl::fromLocalFile(source.fileName()).toString());
        QCOMPARE(client.chatBackgroundMode(), QString("custom"));
        QVERIFY(!client.chatBackgroundImage().isEmpty());
        QVERIFY(QFileInfo::exists(client.chatBackgroundImage()));
        QVERIFY(client.currentConversationBackground().startsWith(QStringLiteral("file://")));

        client.clearChatBackgroundImage();
        QCOMPARE(client.chatBackgroundMode(), QString("none"));
        QVERIFY(client.chatBackgroundImage().isEmpty());
        QCOMPARE(client.currentConversationBackground(), QString());

        {
            QSettings legacySettings;
            legacySettings.setValue("settings/useAvatarAsChatBackground", true);
            legacySettings.setValue("settings/chatBackgroundMode", "none");
        }
        {
            ZaloClient clientNone;
            QCOMPARE(clientNone.chatBackgroundMode(), QString("none"));
            QSettings legacySettings;
            QVERIFY(!legacySettings.contains("settings/useAvatarAsChatBackground"));
        }

        QSettings settings;
        settings.remove("settings/chatBackgroundMode");
        settings.remove("settings/chatBackgroundImage");
        settings.remove("settings/useAvatarAsChatBackground");
    }

void TestSystem::testUiGalleryScreenshots() {
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        client.setLoggedInForTesting(true);
        QImage pic(640, 420, QImage::Format_RGB32);
        for (int y = 0; y < pic.height(); ++y)
            for (int x = 0; x < pic.width(); ++x) pic.setPixel(x, y, qRgb(40 + x / 4, 90 + y / 5, 160));
        const QString picPath = QDir::temp().filePath("sen-gallery-photo.png");
        pic.save(picPath);
        auto* session = client.apiClient()->session();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto msg = [&](const QString& id, bool mine, const QString& type, const QJsonValue& content, qint64 ts) {
            return QJsonObject{{"msgId", id}, {"cliMsgId", id}, {"uidFrom", mine ? "0" : "u-gallery"},
                               {"idTo", mine ? "u-gallery" : "u-me"}, {"msgType", type}, {"content", content},
                               {"ts", QString::number(ts)}};
        };
        QJsonArray msgs{
            msg("9101", false, "webchat", QString::fromUtf8("Chào bạn, gửi mình tài liệu nhé https://example.com/docs"), now - 3 * 86400000LL),
            msg("9102", true, "webchat", QString::fromUtf8("Ok, đây nhé"), now - 3600000),
            msg("9103", true, "chat.photo", QJsonObject{{"thumb", QUrl::fromLocalFile(picPath).toString()},
                                                        {"href", QUrl::fromLocalFile(picPath).toString()}, {"title", ""}}, now - 3500000),
            msg("9104", false, "share.file", QJsonObject{{"title", "bao-cao-quy-3.pdf"}, {"href", "https://example.com/f.pdf"},
                                                         {"params", "{\"fileSize\":\"482133\",\"fileExt\":\"pdf\"}"}}, now - 3400000),
            msg("9106", false, "chat.recommended", QJsonObject{{"action", "recommened.user"}, {"title", "Fixture Card"},
                                                               {"params", "u-cardfix"}, {"thumb", ""},
                                                               {"description", "{\"phone\":\"0900000000\"}"}}, now - 120000),
            msg("9105", false, "chat.photo", QJsonObject{{"thumb", QUrl::fromLocalFile(picPath).toString()},
                                                         {"href", QUrl::fromLocalFile(picPath).toString()},
                                                         {"title", QString::fromUtf8("Ảnh chụp buổi họp")}}, now - 60000),
        };
        client.setUserForTesting("u-gallery", "Fixture Gallery", "");
        emit session->messagesReceived(msgs, false, true);
        client.selectConversation("u-gallery", "Fixture Gallery", "");
        client.setMyUidForTesting("u-me");
        client.setOnlineIdsForTesting({"u-gallery"});
        client.labels()->applyServer(QJsonObject{{"version", 1}, {"labelData", QJsonArray{
            QJsonObject{{"id", 1}, {"text", "Fixture A"}, {"color", "#D91B1B"}, {"offset", 0}, {"conversations", QJsonArray{"u-gallery"}}},
            QJsonObject{{"id", 2}, {"text", "Fixture B"}, {"color", "#4BC377"}, {"offset", 1}, {"conversations", QJsonArray{}}}}}});
        const QJsonObject initialPins{{"version", 1}, {"data", QJsonArray{
            QString::fromUtf8(QJsonDocument(QJsonObject{{"id", 1}, {"type", 2}, {"params", QString::fromUtf8(QJsonDocument(QJsonObject{
                {"global_msg_id", "9101"}, {"senderName", "Fixture Gallery"}, {"title", "Fixture pinned note"}}).toJson(QJsonDocument::Compact))}}).toJson(QJsonDocument::Compact)),
            QString::fromUtf8(QJsonDocument(QJsonObject{{"id", 2}, {"type", 2}, {"params", QString::fromUtf8(QJsonDocument(QJsonObject{
                {"global_msg_id", "9102"}, {"senderName", "Me"}, {"title", "Second pin"}}).toJson(QJsonDocument::Compact))}}).toJson(QJsonDocument::Compact))}}};
        client.pins()->applyListForTesting("u-gallery", initialPins, false);
        client.handleReactionsForTesting(QJsonArray{
            QJsonObject{{"uidFrom", "u-gallery"}, {"idTo", "u-me"}, {"content", QJsonObject{{"rIcon", "/-heart"}, {"rType", 5},
                {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "9104"}}}}}}},
            QJsonObject{{"uidFrom", "0"}, {"idTo", "u-gallery"}, {"content", QJsonObject{{"rIcon", "/-strong"}, {"rType", 3},
                {"rMsg", QJsonArray{QJsonObject{{"gMsgID", "9104"}}}}}}}}, false);
        client.applyGroupInfoForTesting(QJsonObject{{"g-gallery", QJsonObject{
            {"name", "Fixture Team"}, {"totalMember", 7},
            {"memVerList", QJsonArray{"u-me_0", "u-gallery_0", "u-f1_0", "u-f2_0", "u-f3_0"}}, {"creatorId", "u-me"},
            {"setting", QJsonObject{{"joinAppr", 1}, {"lockCreatePoll", 1}, {"signAdminMsg", 1}}}}}});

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
        auto shot = [&](const QString& name) {
            QTest::qWait(300);
            window->grabWindow().save(QString("/workspace/build/ui_%1.png").arg(name));
        };
        client.setNotifySound(true);
        for (int mode : {0, 1}) {
            themeMgr.setThemeMode(mode);
            const QString suffix = mode ? "dark" : "light";
            client.pins()->applyListForTesting("u-gallery", initialPins, false);
            client.setCurrentNavigationTab("messages");
            shot("chat_" + suffix);
            if (auto* ml = window->findChild<QQuickItem*>("messageList")) {
                QVERIFY2(ml->property("atYEnd").toBool(), "the chat must open at its end, bottom margin included");
                QCOMPARE(ml->property("bottomMargin").toDouble(), 20.0);
                auto* pill = window->findChild<QQuickItem*>("typingPill");
                QVERIFY(pill != nullptr);
                const double pillTop = pill->height() + pill->property("anchors").value<QObject*>()->property("bottomMargin").toDouble();
                QVERIFY2(pillTop <= 20.0 + 10.0 - 3.0, "the typing pill must fit in the gap under the last row");
            }
            if (mode == 0) {
                QList<QQuickItem*> rows;
                std::function<void(QQuickItem*)> findRows = [&](QQuickItem* item) {
                    if (item->objectName() == QLatin1String("messageRow")) { rows.append(item); return; }
                    for (QQuickItem* c : item->childItems()) findRows(c);
                };
                findRows(window->contentItem());
                std::function<int(QQuickItem*)> weight = [&](QQuickItem* item) {
                    int n = 1 + int(item->findChildren<QObject*>(Qt::FindDirectChildrenOnly).size());
                    for (QQuickItem* c : item->childItems()) n += weight(c);
                    return n;
                };
                int objects = 0;
                for (QQuickItem* row : rows) objects += weight(row);
                const int perRow = rows.isEmpty() ? 0 : objects / int(rows.size());
                qInfo("message rows: %d, QML objects: %d (%d per row)", int(rows.size()), objects, perRow);
                qInfo("window QML objects: %d visual, %d in the QObject tree", weight(window->contentItem()),
                      int(window->findChildren<QObject*>().size()));
                QVERIFY2(perRow < 260, "message rows must create only the parts of their type (Loaders)");
                QVERIFY(!rows.isEmpty());
            }
            client.setAntiPeeking(true);
            shot("chat_antipeek_" + suffix);
            client.setAntiPeeking(false);
            {
                const QString conv = client.currentConversationId();
                auto topic = [](const QString& id, int type, const QString& title, int msgType) {
                    return QJsonObject{{"id", id}, {"type", type}, {"params", QJsonObject{
                        {"title", title}, {"senderUid", "u-gallery"}, {"senderName", "Fixture Gallery"},
                        {"global_msg_id", "m-" + id}, {"client_msg_id", "c-" + id}, {"msg_type", msgType}}}};
                };
                QJsonObject photoPin = topic("t2", 2, "", 32);
                QJsonObject photoParams = photoPin.value("params").toObject();
                photoParams.insert("thumb", "file:///nonexistent/fixture-expired-thumb.jpg");
                photoPin.insert("params", photoParams);
                client.pins()->applyListForTesting(conv, QJsonObject{{"version", 3}, {"data", QJsonArray{
                    topic("t1", 2, "Fixture pinned text message\n" + QString("Fixture detail line with enough words to wrap. ").repeated(12), 1), photoPin,
                    topic("t3", 1, "Fixture note", 1), topic("t4", 3, "Fixture poll", 1)}}}, false);
                shot("pins_" + suffix);
                {
                    QJsonObject httpPin = topic("t0", 2, "", 32);
                    QJsonObject httpParams = httpPin.value("params").toObject();
                    httpParams.insert("thumb", "http://127.0.0.1:9/fixture-unreachable-thumb.jpg");
                    httpPin.insert("params", httpParams);
                    client.pins()->applyListForTesting(conv, QJsonObject{{"version", 2}, {"data", QJsonArray{httpPin}}}, false);
                    QObject* topBar = window->findChild<QObject*>("pinBar");
                    QVERIFY(topBar != nullptr);
                    QTRY_VERIFY(client.isMediaBroken("http://127.0.0.1:9/fixture-unreachable-thumb.jpg"));
                    auto* glyph = qobject_cast<QQuickItem*>(topBar->findChild<QObject*>("pinTopicThumbGlyph"));
                    QVERIFY(glyph != nullptr);
                    QTRY_VERIFY(glyph->isVisible());
                    shot("pins_photo_top_" + suffix);
                    client.pins()->applyListForTesting(conv, QJsonObject{{"version", 3}, {"data", QJsonArray{
                        topic("t1", 2, "Fixture pinned text message\n" + QString("Fixture detail line with enough words to wrap. ").repeated(12), 1), photoPin,
                        topic("t3", 1, "Fixture note", 1), topic("t4", 3, "Fixture poll", 1)}}}, false);
                }
                QObject* bar = window->findChild<QObject*>("pinBar");
                QVERIFY(bar != nullptr);
                QVERIFY(bar->property("visible").toBool());
                bar->setProperty("expanded", true);
                shot("pins_expanded_" + suffix);
                bar->setProperty("expanded", false);
                QObject* chatArea = window->findChild<QObject*>("chatArea");
                QVERIFY(chatArea != nullptr);
                QVERIFY(QMetaObject::invokeMethod(chatArea, "openPinDetail", Q_ARG(QString, "t1")));
                QObject* detail = window->findChild<QObject*>("pinDetailPopup");
                QVERIFY(detail != nullptr);
                QTRY_VERIFY(detail->property("opened").toBool());
                QVERIFY(detail->property("fullText").toString().contains("Fixture detail line"));
                shot("pins_detail_" + suffix);
                QVERIFY(QMetaObject::invokeMethod(detail, "close"));
                QTRY_VERIFY(client.isMediaBroken("file:///nonexistent/fixture-expired-thumb.jpg"));
                QVERIFY(QMetaObject::invokeMethod(chatArea, "openPinDetail", Q_ARG(QString, "t2")));
                shot("pins_detail_expired_" + suffix);
                QVERIFY(QMetaObject::invokeMethod(detail, "close"));
                client.pins()->applyListForTesting(conv, QJsonObject{{"version", 4}, {"data", QJsonArray{}}}, false);
                QVERIFY(!bar->property("visible").toBool());
            }
            for (const char* tab : {"general", "language", "appearance", "notifications", "privacy", "security", "storage", "sync"}) {
                client.openSettings(tab);
                shot(QString("settings_%1_%2").arg(tab, suffix));
                client.setShowSettingsModal(false);
            }
            client.openCreateGroup();
            shot("create_group_" + suffix);
            client.closeCreateGroup();
            client.setCurrentNavigationTab("contacts");
            shot("contacts_" + suffix);
            client.setCurrentNavigationTab("messages");
            client.viewProfile("u-gallery");
            shot("profile_" + suffix);
            client.closeUserProfile();
            client.selectConversation("g-gallery", "Fixture Team", "");
            client.setShowConversationInfo(true);
            shot("group_composite_" + suffix);
            client.setShowConversationInfo(false);
            client.selectConversation("u-gallery", "Fixture Gallery", "");
            client.groupAdmin()->openManage("g-gallery");
            QTest::qWait(100);
            client.groupAdmin()->applyLinkDetailForTesting(QJsonObject{{"link", "https://zalo.me/g/fixture01"}, {"enabled", 1}});
            client.groupAdmin()->applyPendingForTesting(QJsonObject{{"users", QJsonArray{
                QJsonObject{{"uid", "u-req1"}, {"dpn", "Fixture Request"}}}}});
            client.groupAdmin()->applyBlockedForTesting(QJsonObject{{"blocked_members", QJsonArray{}}});
            shot("group_manage_" + suffix);
            client.groupAdmin()->closeManage();
            client.groupAdmin()->openJoin("");
            client.groupAdmin()->applyPreviewForTesting("https://zalo.me/g/fixture02", QJsonObject{
                {"groupId", "g-preview"}, {"name", "Fixture Club"}, {"desc", "Neutral fixture group"}, {"totalMember", 12},
                {"currentMems", QJsonArray{QJsonObject{{"id", "u-a"}, {"dName", "A"}}, QJsonObject{{"id", "u-b"}, {"dName", "B"}}}}});
            shot("group_join_" + suffix);
            client.groupAdmin()->closeJoin();
            client.labels()->applyServer(QJsonObject{{"version", 1}, {"labelData", QJsonArray{
                QJsonObject{{"id", 1}, {"text", "Fixture A"}, {"color", "#D91B1B"}, {"offset", 0}, {"conversations", QJsonArray{"u-gallery"}}},
                QJsonObject{{"id", 2}, {"text", "Fixture B"}, {"color", "#4BC377"}, {"offset", 1}, {"conversations", QJsonArray{}}}}}});
            client.labels()->setManageOpen(true);
            shot("labels_" + suffix);
            client.labels()->setManageOpen(false);
            client.openShareCard("u-gallery", "Fixture Gallery");
            shot("share_card_" + suffix);
            client.closeForwardModal();
            client.appLock()->setPasscode("", "975310");
            client.appLock()->lock();
            shot("lock_" + suffix);
            QVERIFY(client.appLock()->unlock("975310"));
            QVERIFY(client.appLock()->removePasscode("975310"));
            auto* chat = window->findChild<QQuickItem*>("chatArea");
            QVERIFY(chat != nullptr);
            QVERIFY(QMetaObject::invokeMethod(chat, "openReactionDetails", Q_ARG(QString, QStringLiteral("9104")),
                                              Q_ARG(QQuickItem*, chat)));
            shot("reactions_" + suffix);
            QTest::keyClick(window, Qt::Key_Escape);
            QVERIFY(QMetaObject::invokeMethod(chat, "openViewer", Q_ARG(QString, QStringLiteral("9105"))));
            shot("viewer_" + suffix);
            QTest::keyClick(window, Qt::Key_Escape);
            QTest::qWait(100);
        }
        themeMgr.setThemeMode(1);
        client.setCurrentNavigationTab("messages");
        client.selectConversation("u-gallery", "Fixture Gallery", "");
        client.setShowConversationInfo(false);
        for (const QSize& s : {QSize(1920, 1080), QSize(1280, 800), QSize(960, 1080), QSize(683, 768),
                               QSize(520, 480), QSize(380, 420)}) {
            window->resize(s);
            shot(QString("responsive_%1x%2").arg(s.width()).arg(s.height()));
        }
        client.setShowConversationInfo(true);
        for (const QSize& s : {QSize(1280, 800), QSize(760, 700), QSize(560, 600)}) {
            window->resize(s);
            shot(QString("responsive_info_%1x%2").arg(s.width()).arg(s.height()));
        }
        client.setShowConversationInfo(false);
        window->resize(1280, 800);

        if (window->findChild<QObject*>("sidebar")) {
            themeMgr.setThemeMode(1);
            window->resize(1100, 760);
            shot("sidebar_tabs_dark");
            client.openWelcomeScreen();
            window->resize(380, 600);
            shot("sidebar_tabs_compact_dark");
            window->resize(1100, 760);
            client.selectConversation("u-gallery", "Fixture Gallery", "");
            client.applyGroupInfoForTesting(QJsonObject{{"g-dir", QJsonObject{{"name", "Fixture Directory Group"}, {"totalMember", 4}}}});
            client.conversationModel()->setSearchFilter("fixture");
            client.peopleSearch()->setQuery("fixture");
            client.peopleSearch()->runNow();
            client.messageSearch()->setQuery("fixture");
            client.messageSearch()->runNow();
            shot("sidebar_search_dark");
            client.conversationModel()->setSearchFilter("");
            client.peopleSearch()->clear();
            client.messageSearch()->clear();

            client.setHiddenPinHashForTesting(ZaloClient::hiddenPinDigest("2468"));
            client.openWelcomeScreen();
            client.setHiddenThreadsForTesting({"u-gallery"});
            client.conversationModel()->setSearchFilter("2468");
            client.hiddenSearch()->setQuery("2468");
            client.hiddenSearch()->runNow();
            shot("sidebar_hidden_search_dark");
            QCOMPARE(client.hiddenSearch()->count(), 1);
            client.conversationModel()->setSearchFilter("");
            client.hiddenSearch()->clear();
            client.requestHiddenFlow("hide", "u-gallery", false);
            QObject* pinPopup = window->findChild<QObject*>("hiddenPinPopup");
            QVERIFY(pinPopup != nullptr);
            QTRY_VERIFY(pinPopup->property("opened").toBool());
            shot("hidden_pin_dark");
            QVERIFY(QMetaObject::invokeMethod(pinPopup, "close"));
            client.setHiddenThreadsForTesting({});
            client.setHiddenPinHashForTesting(QString());
            client.selectConversation("u-gallery", "Fixture Gallery", "");
        }

        client.setShowLabelFolders(true);
        client.setCurrentNavigationTab("messages");
        window->resize(1100, 760);
        themeMgr.setThemeMode(1);
        shot("rail_dark");
        themeMgr.setThemeMode(0);
        shot("rail_light");
        client.setShowLabelFolders(false);

        {
            // Lotus Pond mockup pass: English, grouped chat, pinned/recent
            // sidebar sections, label folders on the rail.
            themeMgr.setThemeMode(4);
            client.setAppLanguage("en");
            client.setShowLabelFolders(true);
            client.setCurrentNavigationTab("messages");
            auto addConv = [&](const QString& id, const QString& name, const QString& last, const QString& tsStr,
                               int unread, bool pinned, const QString& tag, const QString& tagColor, qint64 ts) {
                Sen::Core::Models::ConversationItem item;
                item.id = id;
                item.name = name;
                item.lastMessage = last;
                item.timestampStr = tsStr;
                item.unreadCount = unread;
                item.isPinned = pinned;
                item.tag = tag;
                item.tagColor = tagColor;
                item.lastTs = ts;
                client.conversationModel()->addConversation(item);
            };
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            addConv("pc-eng", "English Class", "Sam: Merry Christmas!", "38 min", 2, true, "Study", "#94A7A2", nowMs - 38 * 60000);
            addConv("pc-bio", "Biology 10", "Ms Lee: Who wants to...", "11 h", 1, true, "", "", nowMs - 11 * 3600000LL);
            addConv("pc-lit", "Literature", "Jo: Here is the essay...", "13 h", 0, true, "Work", "#D9A441", nowMs - 13 * 3600000LL);
            addConv("pc-his", "History 8", "An: maps attached", "1 d", 0, true, "", "", nowMs - 86400000LL);
            addConv("pc-geo", "Geography", "Bo: homework done", "2 d", 0, true, "", "", nowMs - 2 * 86400000LL);
            addConv("rc-math", "Maths 2", "Riley: [Card] Birthday...", "35 min", 0, false, "", "", nowMs - 35 * 60000);
            addConv("rc-fam", "Family", "ok", "9 h", 0, false, "Family", "#D6A1AD", nowMs - 9 * 3600000LL);
            addConv("rc-g1", "Group 1", "Casey: ok", "10 h", 3, false, "", "", nowMs - 10 * 3600000LL);
            const auto& picUrl = QUrl::fromLocalFile(picPath).toString();
            QJsonArray extra{
                msg("9201", true, "webchat", QString::fromUtf8("i like nicknames system in chatting apps"), nowMs - 300000),
                msg("9202", true, "webchat", QString::fromUtf8("second line from me in the same group"), nowMs - 240000),
                msg("9203", false, "webchat", QString::fromUtf8("Merry Christmas everyone"), nowMs - 60000),
                msg("9204", true, "chat.photo", QJsonObject{{"thumb", picUrl}, {"href", picUrl},
                                                              {"title", "/storage/emulated/0/DCIM/100ANDRO/DSC_0042.jpg"}}, nowMs - 30000),
                // U+2764 heavy black heart: in DejaVu too, so the headless
                // gallery (no colour-emoji font) still shows the glyph.
                msg("9205", false, "webchat", QString::fromUtf8("\xE2\x9D\xA4"), nowMs - 20000),
            };
            emit session->messagesReceived(extra, false, true);
            client.selectConversation("u-gallery", "Fixture Gallery", "");
            client.setCurrentNavigationTab("messages");
            window->resize(1600, 980);
            shot("lotus_chat");
        }

        client.setShowLabelFolders(false);
        themeMgr.setThemeMode(0);
        client.setNotifySound(false);
        QFile::remove(picPath);
    }

void TestSystem::testIconProviderAntialiases() {
        Sen::Core::Platform::IconImageProvider provider;
        const QString check = "M9 16.17L4.83 12l-1.42 1.41L9 19 21 7l-1.41-1.41z";
        QSize size;
        const QImage img = provider.requestImage(
            "f/" + QString::fromLatin1(QUrl::toPercentEncoding("#0068ff")) + "/" + QString::fromLatin1(QUrl::toPercentEncoding(check)),
            &size, QSize(36, 36));
        QCOMPARE(size, QSize(36, 36));
        int opaque = 0, partial = 0;
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                const int a = qAlpha(img.pixel(x, y));
                if (a == 255) ++opaque;
                else if (a > 0) ++partial;
            }
        QVERIFY(opaque > 20);
        QVERIFY(partial > 10);
        QVERIFY(Sen::Core::Platform::IconImageProvider::svgFor(false, QColor("#123456"), check).contains("stroke=\"#123456\""));
        QVERIFY(!provider.requestImage("f/x/", &size, QSize(16, 16)).isNull());
    }

void TestSystem::testEmojiFallbackRendersColorAndAscii() {
        const QString emojiFamily = Sen::Core::Platform::ThemeManager::registerEmojiFallbackFont();
        QVERIFY(!emojiFamily.isEmpty());

        QImage canvas(320, 72, QImage::Format_ARGB32_Premultiplied);
        canvas.fill(Qt::white);
        {
            QPainter p(&canvas);
            QFont f(QStringLiteral("Sans Serif"), 24);
            p.setFont(f);
            p.setPen(Qt::black);
            p.drawText(QRect(0, 0, 150, 72), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("Hello 123 #*"));
            p.drawText(QRect(150, 0, 170, 72), Qt::AlignVCenter | Qt::AlignLeft,
                       QStringLiteral("\U0001F600\u2764\uFE0F\U0001F44D\U0001F389"));
        }

        int asciiInkPixels = 0;
        for (int y = 0; y < canvas.height(); ++y) {
            for (int x = 0; x < 150; ++x) {
                const QColor c = canvas.pixelColor(x, y);
                if (c.red() < 200 || c.green() < 200 || c.blue() < 200) ++asciiInkPixels;
            }
        }
        QVERIFY2(asciiInkPixels > 40, "ASCII text/digits should render visibly with emoji fallback active");

        int colorEmojiPixels = 0;
        for (int y = 0; y < canvas.height(); ++y) {
            for (int x = 150; x < canvas.width(); ++x) {
                const QColor c = canvas.pixelColor(x, y);
                const int spread = std::max({c.red(), c.green(), c.blue()}) - std::min({c.red(), c.green(), c.blue()});
                if (spread > 40) ++colorEmojiPixels;
            }
        }
        QVERIFY2(colorEmojiPixels > 40, "CBDT emoji fallback should draw colored emoji pixels");
    }

void TestSystem::testUiFeatureSettingsAndKikiFallback() {
        QSettings settings;
        settings.remove("render/hardwareAcceleration");

        Sen::Core::Network::ZaloClient client;
        QCOMPARE(client.hardwareAcceleration(), false);

        client.setHardwareAcceleration(true);
        QCOMPARE(client.hardwareAcceleration(), true);
        settings.sync();
        QCOMPARE(settings.value("render/hardwareAcceleration").toBool(), true);
        QCOMPARE(Sen::Core::Platform::RenderProfile::probeSystem().hardwareAcceleration, true);
        client.setHardwareAcceleration(false);
        QCOMPARE(client.hardwareAcceleration(), false);
        settings.sync();
        QCOMPARE(settings.value("render/hardwareAcceleration").toBool(), false);
        QCOMPARE(Sen::Core::Platform::RenderProfile::probeSystem().hardwareAcceleration, false);
    }

