#include <QGuiApplication>
#include <QNetworkProxyFactory>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QIcon>
#include <QQuickStyle>
#include <QProcessEnvironment>
#include <QCommandLineParser>
#include <QTimer>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QPixmapCache>
#include <QQuickWindow>
#include <QImage>
#include <QImageReader>
#include <QProcess>
#include <QStandardPaths>
#include <QSettings>
#include <QSet>
#include <iostream>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <string>

#include "core/platform/private_temp.h"
#include "core/media/media_utils.h"
#include "core/models/emoji_catalog.h"
#include "core/network/zalo_crypto.h"
#include "core/models/text_fold.h"
#include "core/models/rich_composer.h"
#include "core/platform/shape_utils.h"
#include "core/network/error_catalog.h"
#include "core/sync/v2/sync_v2_frames.h"
#include "core/sync/v2/sync_v2_crypto.h"
#include <QJsonDocument>
#include "core/network/zalo_session.h"
#include "core/offline/offline_store.h"
#include "core/platform/material_color.h"
#include "core/models/message_model.h"
#include "core/network/api_config.h"
#include "core/network/zalo_client.h"
#include "core/fs/file_utils.h"
#include "core/network/guarded_network_access_manager.h"
#include "core/network/deep_link.h"
#include "core/platform/theme_manager.h"
#include "core/platform/app_icon.h"
#include "core/platform/system_tray.h"
#include "core/crypto/db_cross.h"
#include "core/platform/avatar_image_provider.h"
#include "core/platform/shape_image_provider.h"
#include "core/platform/icon_image_provider.h"
#include "core/platform/render_profile.h"
#include "core/platform/vulkan_probe.h"
#include "core/platform/wheel_boost.h"
#include "core/platform/swipe_back.h"
#include "core/platform/middle_autoscroll.h"
#include "core/platform/dependency_report.h"
#include "core/platform/single_instance.h"

#ifdef __GLIBC__
#include <malloc.h>
#endif
#ifdef __linux__
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

void scanRunningInputMethods(bool& fcitxRunning, bool& ibusRunning) {
    const QDir procDir("/proc");
    const QStringList pids = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& pid : pids) {
        bool isNumeric = false;
        pid.toInt(&isNumeric);
        if (!isNumeric) continue;
        QFile commFile("/proc/" + pid + "/comm");
        if (!commFile.open(QIODevice::ReadOnly)) continue;
        const QByteArray comm = commFile.readAll().trimmed();
        if (comm == "fcitx5" || comm == "fcitx") fcitxRunning = true;
        else if (comm == "ibus-daemon") ibusRunning = true;
        if (fcitxRunning && ibusRunning) break;
    }
}

bool hasInputContextPlugin(const QString& key) {
    QStringList dirs;
    dirs << QLibraryInfo::path(QLibraryInfo::PluginsPath);
    const QString extra = qEnvironmentVariable("QT_PLUGIN_PATH");
    if (!extra.isEmpty()) {
        dirs << extra.split(QDir::listSeparator(), Qt::SkipEmptyParts);
    }
    for (const QString& dir : dirs) {
        const QDir icDir(dir + "/platforminputcontexts");
        if (!icDir.entryList({"*" + key + "*platforminputcontext*"}, QDir::Files).isEmpty()) {
            return true;
        }
    }
    return false;
}

const QByteArray& sessionBusOwnedNames() {
    static const QByteArray names = [] {
        QProcess proc;
        proc.setProcessEnvironment(Sen::Core::Fs::FileUtils::launchEnvironment(QProcessEnvironment::systemEnvironment()));
        proc.start("dbus-send", {"--session", "--print-reply", "--dest=org.freedesktop.DBus", "/org/freedesktop/DBus",
                                 "org.freedesktop.DBus.ListNames"});
        if (!proc.waitForFinished(1500) || proc.exitCode() != 0) return QByteArray{};
        return proc.readAllStandardOutput();
    }();
    return names;
}

bool sessionBusHasName(const QString& name) {
    const QByteArray& reply = sessionBusOwnedNames();
    if (reply.isEmpty()) return false;
    return reply.contains('"' + name.toUtf8() + '"');
}

void configureInputMethod() {
    const QString forced = qEnvironmentVariable("SEN_IM_MODULE");
    if (!forced.isEmpty()) {
        if (forced == "native" || forced == "none") {
            qunsetenv("QT_IM_MODULE");
        } else {
            qputenv("QT_IM_MODULE", forced.toUtf8());
        }
        return;
    }

    // Wayland compositors (KWin, Mutter, wlroots) speak zwp_text_input_v3 and
    // forward it to fcitx5 themselves. Loading an X11 input-context module
    // there disables Qt's built-in text input, which breaks both typing and
    // the language-switch shortcut. Keep QT_IM_MODULE unset on Wayland.
    const QString platform = qEnvironmentVariable("QT_QPA_PLATFORM");
    if (platform.startsWith(QLatin1String("wayland"))) {
        if (!qEnvironmentVariableIsEmpty("QT_IM_MODULE")) qunsetenv("QT_IM_MODULE");
        return;
    }

    const QString current = qEnvironmentVariable("QT_IM_MODULE").toLower();
    bool procFcitx = false;
    bool procIbus = false;
    scanRunningInputMethods(procFcitx, procIbus);
    const bool fcitxRunning = procFcitx
                              || sessionBusHasName("org.fcitx.Fcitx5") || sessionBusHasName("org.freedesktop.portal.Fcitx");
    const bool ibusRunning = procIbus || sessionBusHasName("org.freedesktop.IBus")
                             || sessionBusHasName("org.freedesktop.portal.IBus");
    const bool hasFcitxPlugin = hasInputContextPlugin("fcitx");
    const bool hasIbusPlugin = hasInputContextPlugin("ibus");

    if ((current == "ibus" && ibusRunning && hasIbusPlugin) ||
        ((current == "fcitx" || current == "fcitx5") && fcitxRunning && hasFcitxPlugin) ||
        (!current.isEmpty() && current != "ibus" && current != "fcitx" && current != "fcitx5" && current != "wayland")) {
        return;
    }

    QString chosen;
    if (fcitxRunning && hasFcitxPlugin) {
        chosen = "fcitx";
    } else if ((ibusRunning || fcitxRunning) && hasIbusPlugin) {
        chosen = "ibus";
    }

    if (chosen.isEmpty()) {
        if (!current.isEmpty() && current != "wayland") qunsetenv("QT_IM_MODULE");
        return;
    }

    qputenv("QT_IM_MODULE", chosen.toUtf8());
    qputenv("XMODIFIERS", QByteArray("@im=") + (fcitxRunning ? "fcitx" : "ibus"));
    if (chosen == "ibus" && fcitxRunning && (!ibusRunning || sessionBusHasName("org.freedesktop.portal.IBus"))) {
        qputenv("IBUS_USE_PORTAL", "1");
    }
    if (QFile::exists("/.flatpak-info") || QFile::exists("/run/.containerenv") || QFile::exists("/.dockerenv")) {
        qputenv("IBUS_USE_PORTAL", "1");
    }
}

void ensureSymlink(const QString& target, const QString& linkPath) {
    const QFileInfo info(linkPath);
    if (info.isSymLink()) {
        if (QFileInfo::exists(info.symLinkTarget())) return;
        QFile::remove(linkPath);
    } else if (info.exists()) {
        return;
    }
    QFile::link(target, linkPath);
}

void setupMinimalPluginPath() {
    if (qEnvironmentVariableIsSet("SEN_BUNDLED_QT")) {
        const QString bundledPlugins = qEnvironmentVariable("QT_PLUGIN_PATH");
        if (!bundledPlugins.isEmpty()) {
            QCoreApplication::setLibraryPaths(bundledPlugins.split(QDir::listSeparator(), Qt::SkipEmptyParts));
        }
        return;
    }

    QStringList srcDirs;
    const QString systemPlugins = QLibraryInfo::path(QLibraryInfo::PluginsPath);
    if (!systemPlugins.isEmpty() && QFileInfo::exists(systemPlugins)) {
        srcDirs << systemPlugins;
    }
    const QString extraPlugins = qEnvironmentVariable("QT_PLUGIN_PATH");
    if (!extraPlugins.isEmpty()) {
        for (const QString& dir : extraPlugins.split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
            if (QFileInfo::exists(dir) && !srcDirs.contains(dir)) srcDirs << dir;
        }
    }
    if (srcDirs.isEmpty()) return;

    QString runtimeBase = qEnvironmentVariable("XDG_RUNTIME_DIR");
    bool usingTempFallback = false;
    if (runtimeBase.isEmpty() || !QFileInfo::exists(runtimeBase)) {
        runtimeBase = QDir::tempPath();
        usingTempFallback = true;
    }
#ifdef __linux__
    const quint64 selfUid = quint64(::getuid());
    const QString uidStr = QString::number(selfUid);
#else
    const QString uidStr = QStringLiteral("0");
#endif
    const QString runtimeDir = runtimeBase + QStringLiteral("/sen-qt-plugins-%1-%2")
                                                 .arg(uidStr, QString::fromLatin1(qVersion()));
    QDir root(runtimeDir);
    if (!root.exists() && !root.mkpath(QStringLiteral("."))) return;
    if (usingTempFallback) {
#ifdef __linux__
        const QFileInfo rtInfo(runtimeDir);
        if (!rtInfo.isDir() || rtInfo.isSymLink() || quint64(rtInfo.ownerId()) != selfUid) return;
#endif
        QFile::setPermissions(runtimeDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }

    const QSet<QString> allowedImagePlugins{
        QStringLiteral("libqjpeg.so"),
        QStringLiteral("libqgif.so"),
        QStringLiteral("libqwebp.so"),
        QStringLiteral("libqsvg.so"),
        QStringLiteral("libqico.so"),
        QStringLiteral("kimg_jxl.so"),
        QStringLiteral("libqjxl.so")
    };

    auto syncFilteredDir = [&](const QString& subName, const QSet<QString>& allowed) {
        QDir subDir(runtimeDir + QLatin1Char('/') + subName);
        if (!subDir.exists() && !subDir.mkpath(QStringLiteral("."))) return;
        for (const QFileInfo& entry : subDir.entryInfoList(QDir::Files | QDir::System | QDir::NoDotAndDotDot)) {
            if (!allowed.contains(entry.fileName()) || (entry.isSymLink() && !QFileInfo::exists(entry.symLinkTarget()))) {
                QFile::remove(entry.absoluteFilePath());
            }
        }
        for (const QString& base : srcDirs) {
            const QDir srcSub(base + QLatin1Char('/') + subName);
            if (!srcSub.exists()) continue;
            for (const QFileInfo& f : srcSub.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
                if (allowed.contains(f.fileName())) {
                    ensureSymlink(f.absoluteFilePath(), subDir.filePath(f.fileName()));
                }
            }
        }
    };

    syncFilteredDir(QStringLiteral("imageformats"), allowedImagePlugins);

    for (const QFileInfo& entry : root.entryInfoList(QDir::Dirs | QDir::System | QDir::NoDotAndDotDot)) {
        if (entry.isSymLink() && !QFileInfo::exists(entry.symLinkTarget())) {
            QFile::remove(entry.absoluteFilePath());
        }
    }

    for (const QString& base : srcDirs) {
        const QDir src(base);
        for (const QFileInfo& sub : src.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString name = sub.fileName();
            if (name == QLatin1String("styles") || name == QLatin1String("imageformats")
                || name == QLatin1String("platformthemes")) {
                continue;
            }
            ensureSymlink(sub.absoluteFilePath(), root.filePath(name));
        }
    }

    qputenv("QT_PLUGIN_PATH", runtimeDir.toUtf8());
    QCoreApplication::setLibraryPaths({runtimeDir});
}

void markColdAnonymousMappings() {
#ifdef __linux__
    constexpr int kMadvCold = 20;
    std::ifstream maps("/proc/self/maps");
    std::string line;
    while (std::getline(maps, line)) {
        const size_t sp1 = line.find(' ');
        if (sp1 == std::string::npos) continue;
        const size_t sp2 = line.find(' ', sp1 + 1);
        if (sp2 == std::string::npos) continue;
        if (sp2 - sp1 - 1 != 4 || line.compare(sp1 + 1, 4, "rw-p") != 0) continue;

        const size_t dash = line.find('-');
        if (dash == std::string::npos || dash >= sp1) continue;

        size_t pos = sp2 + 1;
        for (int field = 0; field < 3 && pos != std::string::npos; ++field) {
            while (pos < line.size() && line[pos] == ' ') ++pos;
            if (field == 2) break;
            pos = line.find(' ', pos);
        }
        if (pos == std::string::npos) continue;
        if (line[pos] != '0' || (pos + 1 < line.size() && line[pos + 1] != ' ')) continue;
        pos = line.find_first_not_of(' ', pos + 1);
        const std::string path = (pos != std::string::npos) ? line.substr(pos) : std::string();
        if (!path.empty() && path != "[heap]") continue;

        unsigned long start = 0;
        unsigned long end = 0;
        try {
            start = std::stoul(line.substr(0, dash), nullptr, 16);
            end = std::stoul(line.substr(dash + 1, sp1 - dash - 1), nullptr, 16);
        } catch (...) {
            continue;
        }
        if (end > start && end - start >= 65536UL) {
            ::madvise(reinterpret_cast<void*>(start), size_t(end - start), kMadvCold);
        }
    }
#endif
}

}

void configureBundledQtEnv() {
    const QString exeDir = QFileInfo(QStringLiteral("/proc/self/exe")).canonicalPath();
    if (exeDir.isEmpty()) return;
    const QStringList candidates{
        QDir::cleanPath(exeDir + QStringLiteral("/../lib/sen/qt6")),
        QDir::cleanPath(exeDir + QStringLiteral("/../lib64/sen/qt6")),
        QDir::cleanPath(exeDir + QStringLiteral("/../lib/qt6-fallback")),
    };
    for (const QString& cand : candidates) {
        if (!QFileInfo::exists(cand + QStringLiteral("/plugins/platforms"))) continue;
        qputenv("SEN_BUNDLED_QT", "1");
        qputenv("QT_PLUGIN_PATH", (cand + QStringLiteral("/plugins")).toUtf8());
        const QString qmlDir = cand + QStringLiteral("/qml");
        qputenv("QML_IMPORT_PATH", qmlDir.toUtf8());
        qputenv("QML2_IMPORT_PATH", qmlDir.toUtf8());
        QCoreApplication::setLibraryPaths({cand + QStringLiteral("/plugins")});
        return;
    }
}

void migrateLegacySettings() {
    QSettings legacy(QStringLiteral("Sen"), QStringLiteral("SenApp"));
    if (!QFileInfo::exists(legacy.fileName())) return;
    QSettings current;
    if (current.fileName() == legacy.fileName()) return;
    const QStringList keys = legacy.allKeys();
    for (const QString& key : keys) {
        if (!current.contains(key)) current.setValue(key, legacy.value(key));
    }
    current.sync();
    legacy.clear();
    legacy.sync();
    QFile::remove(legacy.fileName());
}


namespace {


void configureAllocator() {
#ifdef __GLIBC__
    mallopt(M_ARENA_MAX, 2);
    mallopt(M_MMAP_THRESHOLD, 256 * 1024);
    mallopt(M_TRIM_THRESHOLD, 512 * 1024);
#endif
#ifdef __linux__
    constexpr int kPrSetMemoryMerge = 67;
    ::prctl(kPrSetMemoryMerge, 1, 0, 0, 0);
#endif
}

void configureStartup() {
    configureBundledQtEnv();
    QCoreApplication::setOrganizationName("Sen");
    QCoreApplication::setApplicationName("Sen");
    migrateLegacySettings();
    {
        QSettings settings;
        settings.sync();
        const QString path = settings.fileName();
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.exists() && file.open(QIODevice::WriteOnly)) file.close();
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
}

bool runCheckDeps(int argc, char* argv[], int* exitCode) {
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) != "--check-deps") continue;
        if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
        QGuiApplication probe(argc, argv);
        *exitCode = Sen::Core::Platform::DependencyReport::run();
        return true;
    }
    return false;
}

bool isForegroundRun(int argc, char* argv[]) {
    bool foregroundRun = qEnvironmentVariableIsSet("SEN_DEBUG");
    for (int i = 1; i < argc && !foregroundRun; ++i) {
        const QByteArray a(argv[i]);
        foregroundRun = a == "--debug" || a == "--test-gui" || a.startsWith("--screenshot")
                        || a == "-h" || a == "--help" || a == "--version" || a == "-v";
    }
    return foregroundRun;
}

void redirectLogsIfDetached(int argc, char* argv[]) {
    if (isForegroundRun(argc, argv)) return;
    const QString logDir = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath("logs");
    QDir().mkpath(logDir);
    const QString logFile = QDir(logDir).filePath("sen.log");
    if (QFileInfo(logFile).size() > 2 * 1024 * 1024) {
        const QString backup = logFile + QStringLiteral(".1");
        QFile::remove(backup);
        QFile::rename(logFile, backup);
    }
    const QByteArray logPath = logFile.toLocal8Bit();
    if (std::freopen(logPath.constData(), "a", stdout)) std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (std::freopen(logPath.constData(), "a", stderr)) std::setvbuf(stderr, nullptr, _IOLBF, 0);
    QFile::setPermissions(logFile, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

Sen::Core::Platform::RenderProfile configureRuntimeEnvironment() {
    if (qEnvironmentVariableIsEmpty("QT_MESSAGE_PATTERN")) {
        qputenv("QT_MESSAGE_PATTERN", "[%{time hh:mm:ss.zzz}] %{if-category}%{category}: %{endif}%{message}");
    }

    using Sen::Core::Platform::RenderProfile;
    const QByteArray userRhiBackend = qgetenv("QSG_RHI_BACKEND");
    const QByteArray userQuickBackend = qgetenv("QT_QUICK_BACKEND");
    RenderProfile::Inputs renderInputs = RenderProfile::probeSystem();
    RenderProfile renderProfile = RenderProfile::decide(renderInputs);
    if (renderProfile.guarded() && renderProfile.backend == RenderProfile::Backend::Vulkan && userRhiBackend.isEmpty()
        && userQuickBackend.isEmpty()
        && !Sen::Core::Platform::VulkanProbe::checkCached(renderInputs.wayland ? QStringLiteral("wayland")
                                                                                : QStringLiteral("xcb"), 5000)) {
        renderInputs.vulkanProbeFailed = true;
        if (renderInputs.backendChoice == QLatin1String("vulkan")) Sen::Core::Platform::RenderGuard::recordVulkanUnavailable();
        renderProfile = RenderProfile::decide(renderInputs);
    }
    renderProfile.apply();
    std::cerr << "[sen] renderer: " << RenderProfile::backendName(renderProfile.backend).toStdString()
              << " (" << renderProfile.reason.toStdString() << ")";
    if (!userQuickBackend.isEmpty()) std::cerr << " [overridden by QT_QUICK_BACKEND=" << userQuickBackend.constData() << "]";
    else if (!userRhiBackend.isEmpty()) std::cerr << " [overridden by QSG_RHI_BACKEND=" << userRhiBackend.constData() << "]";
    std::cerr << std::endl;
    if (renderProfile.guarded() && userRhiBackend.isEmpty() && userQuickBackend.isEmpty()) {
        Sen::Core::Platform::RenderGuard::armRenderCrashMarker(Sen::Core::Platform::RenderGuard::crashMarkerPath(),
                                                               renderProfile.backend);
    }

    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        const auto env = QProcessEnvironment::systemEnvironment();
        if (!env.value("WAYLAND_DISPLAY").isEmpty() || env.value("XDG_SESSION_TYPE").compare("wayland", Qt::CaseInsensitive) == 0) {
            qputenv("QT_QPA_PLATFORM", "wayland;xcb");
        } else if (!env.value("DISPLAY").isEmpty()) {
            qputenv("QT_QPA_PLATFORM", "xcb");
        }
    }

    configureInputMethod();
    setupMinimalPluginPath();

    // UI scale (Appearance, 80-200%) is applied on restart via QT_SCALE_FACTOR,
    // which Qt reads when the GUI application is created below. An explicitly
    // set environment value wins over the stored preference.
    if (qEnvironmentVariableIsEmpty("QT_SCALE_FACTOR")) {
        QSettings settings;
        const int uiScale = Sen::Core::Platform::ThemeManager::clampUiScale(
            settings.value(QStringLiteral("appearance/uiScale"), 100).toInt());
        if (uiScale != 100)
            qputenv("QT_SCALE_FACTOR", Sen::Core::Platform::ThemeManager::uiScaleFactor(uiScale));
    }
    return renderProfile;
}

void configureGuiApplication(QGuiApplication& app) {
    QImageReader::setAllocationLimit(64);
    if (qEnvironmentVariableIsSet("SEN_IM_DEBUG")) {
        std::cerr << "[sen] platform: " << QGuiApplication::platformName().toStdString()
                  << " QT_IM_MODULE: " << qEnvironmentVariable("QT_IM_MODULE").toStdString()
                  << " XMODIFIERS: " << qEnvironmentVariable("XMODIFIERS").toStdString() << std::endl;
    }
    app.setApplicationVersion(QStringLiteral(SEN_APP_VERSION));
    app.setFont(QFont(Sen::Core::Platform::ThemeManager::uiFontFamily()));
    app.setDesktopFileName(QFile::exists(QStringLiteral("/.flatpak-info"))
                               ? QStringLiteral("io.github.cpfriend1721994.sen")
                               : QStringLiteral("sen"));
    app.setWindowIcon(QIcon(":/Sen/assets/icons/sen-icon.svg"));
    QPixmapCache::setCacheLimit(2048);
    Sen::Core::Platform::WheelBoost::applyWheelScrollLines(app.styleHints());
}

struct CliOptions {
    QCommandLineOption testGuiOption{"test-gui", "Run headless GUI sanity check and exit automatically."};
    QCommandLineOption tabOption{"tab", "Select default navigation tab (messages, contacts, cloud).", "name"};
    QCommandLineOption screenshotOption{"screenshot", "Render the main window to an image file and exit (headless verification).", "path"};
    QCommandLineOption screenshotDelayOption{"screenshot-delay", "Delay in milliseconds before capturing the screenshot (default 2500).", "ms", "2500"};
    QCommandLineOption hiddenOption{"hidden", "Start hidden in the system tray."};
    QCommandLineOption autostartOption{"autostart", "Launched by the desktop's autostart entry (honours \"start minimized\")."};
    QCommandLineOption debugOption{"debug", "Keep logs on the terminal and let Ctrl+C quit (default: detach, log to file)."};
    QCommandLineOption printApiOption{"print-api", "Print a value from assets/config/api.json and exit.", "key"};
    QCommandLineOption convertOption{"convert-emoticons", "Diagnostic: print text as sent on the wire and exit.", "text"};
    QCommandLineOption apiCallOption{"api-call", "Diagnostic: signed API call service|path|json.", "spec"};
    QCommandLineOption syncStartOption{"sync-start", "Diagnostic: request phone history sync."};
    QCommandLineOption syncCryptoOption{"sync-crypto-check", "Diagnostic: sync V2 X25519 agreement."};
    QCommandLineOption helpersCheckOption{"helpers-check", "Diagnostic: exercise app helpers."};
    QCommandLineOption foldOption{"fold", "Diagnostic: fold text for search.", "text"};
    QCommandLineOption paramsOption{"params", "Diagnostic: ParamsEncryptor (type:imei:launch:ext).", "spec"};
    QCommandLineOption fetchMsgOption{"fetch-msg", "Diagnostic: fetch a message by id (conv:msg).", "spec"};
    QCommandLineOption m3Option{"m3", "Diagnostic: M3 scheme (seedHex:dark).", "spec"};
    QCommandLineOption cryptoCheckOption{"crypto-check", "Diagnostic: AES/zlib round-trip."};
    QCommandLineOption cryptoOption{"crypto", "Diagnostic: md5/signKey check.", "text"};
    QCommandLineOption suggestOption{"suggest", "Diagnostic: emoji suggestions (query:language).", "spec"};
    QCommandLineOption printMediaOption{"print-media", "Diagnostic: print ffmpeg args (h:speed:pitch).", "spec"};
    QCommandLineOption probeOption{"probe-thread", "Diagnostic: probe history for thread cursor (id:cursor).", "spec"};
    QCommandLineOption openConvOption{"open-conv", "Diagnostic: open a conversation after login.", "id"};
    QCommandLineOption printFontOption{"print-font", "Diagnostic: print the UI font family and exit."};
    QCommandLineOption testAvatarOption{"test-avatar", "Diagnostic: render presence icons and exit."};
    QCommandLineOption testVideoOption{"test-video", "Diagnostic: open a local video in the ImageViewer and capture a frame.", "file"};
    // Read by MobileHistorySync via QCoreApplication::arguments(); registered so the parser accepts it.
    QCommandLineOption forceSyncV2Option{"force-sync-v2", "Debug: use phone history Sync v2 directly (same as SEN_FORCE_SYNC_V2=1)."};
};

void registerCliOptions(QCommandLineParser& parser, CliOptions& options) {
    parser.addOption(options.testGuiOption);
    parser.addOption(options.tabOption);
    parser.addOption(options.screenshotOption);
    parser.addOption(options.screenshotDelayOption);
    parser.addOption(options.hiddenOption);
    parser.addOption(options.autostartOption);
    parser.addOption(options.debugOption);
    parser.addOption(options.printApiOption);
    parser.addOption(options.convertOption);
    parser.addOption(options.apiCallOption);
    parser.addOption(options.syncStartOption);
    parser.addOption(options.syncCryptoOption);
    parser.addOption(options.helpersCheckOption);
    parser.addOption(options.foldOption);
    parser.addOption(options.paramsOption);
    parser.addOption(options.fetchMsgOption);
    parser.addOption(options.m3Option);
    parser.addOption(options.cryptoCheckOption);
    parser.addOption(options.cryptoOption);
    parser.addOption(options.suggestOption);
    parser.addOption(options.printMediaOption);
    parser.addOption(options.probeOption);
    parser.addOption(options.openConvOption);
    parser.addOption(options.printFontOption);
    parser.addOption(options.testAvatarOption);
    parser.addOption(options.testVideoOption);
    parser.addOption(options.forceSyncV2Option);
    parser.addPositionalArgument("url", "zalo:// or zalo.me link to open.", "[url...]");
}

bool runEarlyDiagnostics(const QCommandLineParser& parser, const CliOptions& options, int* exitCode) {
    const auto& m3Option = options.m3Option;
    const auto& cryptoCheckOption = options.cryptoCheckOption;
    const auto& cryptoOption = options.cryptoOption;
    const auto& suggestOption = options.suggestOption;
    const auto& printMediaOption = options.printMediaOption;
    const auto& printFontOption = options.printFontOption;
    const auto& printApiOption = options.printApiOption;
    const auto& convertOption = options.convertOption;
    if (parser.isSet(m3Option)) {
        const QStringList parts = parser.value(m3Option).split(QLatin1Char(':'));
        const QColor seed(parts.value(0));
        const bool dark = parts.value(1).toInt() != 0;
        const auto scheme = Sen::Core::Platform::Material::buildScheme(seed, dark);
        std::cout << "primary=" << scheme.primary.name().toStdString()
                  << " surface=" << scheme.surface.name().toStdString()
                  << " onSurface=" << scheme.onSurface.name().toStdString() << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(cryptoCheckOption)) {
        namespace ZC = Sen::Core::Network::ZaloCrypto;
        const QByteArray key = QByteArray::fromHex(ZC::md5Hex(QByteArray("test")).toLatin1());
        const QString keyB64 = QString::fromLatin1(key.toBase64());
        const QByteArray plain = "hello crypto";
        const QString encrypted = ZC::encodeAES(keyB64, plain);
        bool ok = false;
        const QByteArray decrypted = ZC::decodeAES(keyB64, encrypted, &ok);
        std::cout << "enc=" << encrypted.toStdString() << std::endl;
        std::cout << "dec=" << decrypted.toStdString() << " ok=" << ok << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(cryptoOption)) {
        const QByteArray text = parser.value(cryptoOption).toUtf8();
        QMap<QString, QString> params{{QStringLiteral("a"), QStringLiteral("1")},
                                      {QStringLiteral("b"), QStringLiteral("2")}};
        std::cout << "md5: " << Sen::Core::Network::ZaloCrypto::md5Hex(text).toStdString() << std::endl;
        std::cout << "sign: " << Sen::Core::Network::ZaloCrypto::signKey(QStringLiteral("test"), params).toStdString() << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(suggestOption)) {
        const QString spec = parser.value(suggestOption);
        const int colon = spec.indexOf(QLatin1Char(':'));
        Sen::Core::Models::EmojiCatalog catalog;
        const QVariantList items = catalog.suggest(colon > 0 ? spec.left(colon) : spec, 8,
                                                   colon > 0 ? spec.mid(colon + 1) : QStringLiteral("en"));
        for (const QVariant& v : items) {
            const QVariantMap item = v.toMap();
            std::cout << qPrintable(item.value(QStringLiteral("glyph")).toString()) << " "
                      << qPrintable(item.value(QStringLiteral("code")).toString()) << " "
                      << qPrintable(item.value(QStringLiteral("label")).toString()) << std::endl;
        }
        *exitCode = 0; return true;
    }

    if (parser.isSet(printMediaOption)) {
        const QStringList parts = parser.value(printMediaOption).split(QLatin1Char(':'));
        const int h = parts.value(0).toInt();
        const double speed = parts.value(1).toDouble();
        const double pitch = parts.value(2).toDouble();
        std::cout << "media args: "
                  << Sen::Core::Media::MediaUtils::transformArguments("/in.mp4", "/out.mp4", h, speed, pitch, false)
                         .join(QLatin1Char(' ')).toStdString() << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(printFontOption)) {
        std::cout << "ui font: " << Sen::Core::Platform::ThemeManager::uiFontFamily().toStdString() << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(printApiOption)) {
        std::cout << "resource exists="
                  << QFile::exists(QStringLiteral(":/Sen/assets/config/api.json")) << std::endl;
        const QString key = parser.value(printApiOption);
        std::cout << "Sen api value: " << Sen::Core::Network::ApiConfig::instance().value(key).toStdString() << std::endl;
        std::cout << "Sen api route: " << Sen::Core::Network::ApiConfig::instance().route(key).toStdString() << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(convertOption)) {
        std::cout << "wire: " << Sen::Core::Models::MessageModel::convertForSending(parser.value(convertOption)).toStdString() << std::endl;
        *exitCode = 0; return true;
    }
    return false;
}

bool runClientDiagnostics(const QCommandLineParser& parser, const CliOptions& options,
                          QGuiApplication& app, Sen::Core::Network::ZaloClient* zaloClient, int* exitCode) {
    const auto& syncStartOption = options.syncStartOption;
    const auto& syncCryptoOption = options.syncCryptoOption;
    const auto& helpersCheckOption = options.helpersCheckOption;
    const auto& foldOption = options.foldOption;
    const auto& apiCallOption = options.apiCallOption;
    const auto& paramsOption = options.paramsOption;
    const auto& fetchMsgOption = options.fetchMsgOption;
    if (parser.isSet(syncStartOption)) {
        QTimer::singleShot(5000, zaloClient, [zaloClient]() { zaloClient->requestMobileSync(); });
        QTimer::singleShot(45000, &app, []() { QGuiApplication::quit(); });
        *exitCode = app.exec(); return true;
    }

    if (parser.isSet(syncCryptoOption)) {
        namespace V2 = Sen::Core::Sync::V2;
        const QByteArray privA(32, char(0x01));
        const QByteArray privB(32, char(0x02));
        const QByteArray pubB = V2::calculateAgreement(privB, QByteArray(32, char(0x01))); // placeholder
        // Derive B's public key from its private key using X25519 base point via OpenSSL is
        // not exposed; use fixed RFC 7748 vectors instead.
        const QByteArray uaPriv = QByteArray::fromHex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
        const QByteArray ubPub = QByteArray::fromHex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");
        const QByteArray expected = QByteArray::fromHex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
        const QByteArray ab = V2::calculateAgreement(uaPriv, ubPub);
        std::cout << "agree=" << ab.size()
                  << " match=" << (ab == expected ? 1 : 0)
                  << " hex=" << QString::fromLatin1(ab.toHex()).toStdString() << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(helpersCheckOption)) {
        using namespace Sen::Core;
        std::cout << "style_b=" << Models::RichComposer::isKnownStyle(QStringLiteral("b"))
                  << " style_junk=" << Models::RichComposer::isKnownStyle(QStringLiteral("junk"))
                  << " indent_ind_7=" << Models::RichComposer::isKnownStyle(QStringLiteral("ind_7"))
                  << " colors=" << Models::RichComposer::colorStyles().join(QLatin1Char(',')).toStdString() << std::endl;
        std::cout << "shape=" << Platform::Shapes::normalize(QStringLiteral("  SQUIRCLE ")).toStdString()
                  << " shape_bad=" << Platform::Shapes::normalize(QStringLiteral("junk")).toStdString() << std::endl;
        std::cout << "err_vi=" << Network::ErrorCatalog::render(604, QStringLiteral("Lỗi không xác định"), false).toStdString() << std::endl;
        std::cout << "err_en=" << Network::ErrorCatalog::render(0, QStringLiteral("HTTP 404 Not Found"), true).toStdString() << std::endl;
        std::cout << "phone=" << Network::ErrorCatalog::phoneSyncName(16).toStdString()
                  << "|" << Network::ErrorCatalog::pick(Network::ErrorCatalog::phoneSyncError(16), false).toStdString() << std::endl;
        QVector<Sync::V2::ParsedSyncV2Partition> parts;
        const bool chunkOk = Sync::V2::parseSyncV2Chunk(QByteArray::fromBase64("EhcKAnAxEhEKBnNlbmRlchAqOgVoZWxsbw=="), &parts);
        std::cout << "chunk=" << chunkOk << " n=" << parts.size();
        if (!parts.isEmpty() && !parts.first().messages.isEmpty()) {
            const auto& m = parts.first().messages.first();
            std::cout << " id=" << parts.first().id.toStdString()
                      << " sender=" << m.senderId.toStdString()
                      << " cid=" << m.clientId
                      << " text=" << m.content.toStdString();
        }
        std::cout << std::endl;
        QVector<Sync::V2::ParsedSyncV2Conversation> convs;
        const bool convOk = Sync::V2::parseSyncV2ConversationChunk(QByteArray::fromBase64("EgwKAzEyMxABGAEg5wc="), &convs);
        std::cout << "conv=" << convOk << " n=" << convs.size();
        if (!convs.isEmpty()) std::cout << " id=" << convs.first().convId.toStdString()
                                         << " type=" << convs.first().convType
                                         << " ts=" << convs.first().lastTs;
        std::cout << std::endl;
        QVector<QByteArrayView> frames;
        const bool splitOk = Sync::V2::splitFrames(QByteArray::fromBase64("GQAAABIXCgJwMRIRCgZzZW5kZXIQKjoFaGVsbG8="), &frames);
        std::cout << "frames=" << splitOk << " n=" << frames.size() << std::endl;
        std::cout << "crypto_status=" << Sync::V2::cryptoStatusName(Sync::V2::CryptoStatus::AuthFailed).toStdString() << std::endl;
        using Offline = Sen::Core::Offline::ZaloOfflineStore;
        std::cout << "fts=" << Offline::ftsQuery(QStringLiteral("Tiếng Việt Đẹp")).toStdString()
                  << " animated=" << Offline::isAnimatedImageHref(QString(), QStringLiteral("https://media.zalo.me/a.gif"))
                  << " expiry=" << Offline::expiryOf(QJsonObject{{QStringLiteral("ttl"), 10}}, 1000) << std::endl;
        std::cout << "intern=" << Models::MessageModel::internMessageType(QStringLiteral("chat.photo")).toStdString()
                  << "|" << Models::MessageModel::internStatus(QStringLiteral("seen")).toStdString() << std::endl;
        std::cout << "msg_type=" << Network::ZaloSession::clientMessageType(QStringLiteral("chat.video.msg"))
                  << " props=" << Network::ZaloSession::textPropertiesJson(QJsonArray{
                      QJsonObject{{"start", 0}, {"len", 3}, {"st", QStringLiteral("b")}},
                      QJsonObject{{"start", -1}, {"len", 2}, {"st", QStringLiteral("i")}}}).toStdString() << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(foldOption)) {
        std::cout << Sen::Core::Models::foldForSearch(parser.value(foldOption)).toStdString() << std::endl;
        *exitCode = 0; return true;
    }

    if (parser.isSet(apiCallOption)) {
        const QStringList parts = parser.value(apiCallOption).split(QLatin1Char('|'));
        if (parts.size() == 3) {
            QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::debugApiResult, &app,
                             [](const QString& json) {
                                 std::cout << json.toStdString() << std::endl;
                                 QGuiApplication::quit();
                             });
            QTimer::singleShot(20000, &app, []() {
                std::cout << "{\"error\":\"timeout\"}" << std::endl;
                QGuiApplication::quit();
            });
            QTimer::singleShot(12000, zaloClient, [zaloClient, parts]() {
                zaloClient->debugApiCall(parts[0], parts[1], parts[2]);
            });
            *exitCode = app.exec(); return true;
        }
        *exitCode = 0; return true;
    }

    if (parser.isSet(paramsOption)) {
        const QStringList p = parser.value(paramsOption).split(QLatin1Char(':'));
        if (p.size() >= 3) {
            Sen::Core::Network::ZaloCrypto::ParamsEncryptor e(
                p[0].toInt(), p[1], p[2].toLongLong(), p.value(3));
            std::cout << "zcid=" << e.zcid().toStdString() << " key=" << e.encryptKey().toStdString() << std::endl;
        }
        *exitCode = 0; return true;
    }

    if (parser.isSet(fetchMsgOption)) {
        const QString spec = parser.value(fetchMsgOption);
        const int colon = spec.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::messageFetchFinished, &app,
                             [](const QString& id, bool ok) {
                                 std::cout << "fetch " << id.toStdString() << " ok=" << ok << std::endl;
                                 QGuiApplication::quit();
                             });
            QTimer::singleShot(15000, &app, []() {
                std::cout << "fetch timeout" << std::endl;
                QGuiApplication::quit();
            });
            QTimer::singleShot(12000, zaloClient, [zaloClient, spec, colon]() {
                zaloClient->fetchMessageById(spec.mid(colon + 1), spec.left(colon));
            });
            *exitCode = app.exec(); return true;
        }
    }
    return false;
}

void setupTray(QGuiApplication& app, Sen::Core::Platform::ThemeManager* themeManager,
               Sen::Core::Platform::SystemTrayController* trayController,
               Sen::Core::Network::ZaloClient* zaloClient,
               const QCommandLineParser& parser, const CliOptions& options) {
    const auto& hiddenOption = options.hiddenOption;
    const auto& autostartOption = options.autostartOption;
    const auto applyAccentIcon = [&app, themeManager, trayController]() {
        const QColor accent = themeManager->systemAccentColor().isValid()
                                  ? themeManager->systemAccentColor()
                                  : themeManager->accentColor();
        if (!accent.isValid()) return;
        Sen::Core::Platform::AppIcon::installThemeIcon(accent);
        app.setWindowIcon(Sen::Core::Platform::AppIcon::icon(accent));
        trayController->setBaseIcon(Sen::Core::Platform::AppIcon::renderMono(accent, 64));
    };
    QObject::connect(themeManager, &Sen::Core::Platform::ThemeManager::systemAccentColorChanged,
                     &app, applyAccentIcon);
    QObject::connect(themeManager, &Sen::Core::Platform::ThemeManager::themeColorsChanged,
                     &app, applyAccentIcon);
    applyAccentIcon();

    zaloClient->setLaunchHidden(zaloClient->trayAvailable()
                                && (parser.isSet(hiddenOption)
                                    || (parser.isSet(autostartOption) && zaloClient->startHiddenInTray())));
    zaloClient->storage()->setAvatarMemoryCleaner([]() { Sen::Core::Platform::AvatarImageProvider::clearMemCache(); });

    QObject::connect(trayController, &Sen::Core::Platform::SystemTrayController::antiPeekingToggled,
                     zaloClient, &Sen::Core::Network::ZaloClient::setAntiPeeking);
    QObject::connect(trayController, &Sen::Core::Platform::SystemTrayController::notificationsToggled,
                     zaloClient, &Sen::Core::Network::ZaloClient::setNotifyNewMessage);
    QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::settingsChanged, trayController,
                     [zaloClient, trayController]() {
        trayController->setAntiPeeking(zaloClient->antiPeeking());
        trayController->setNotificationsEnabled(zaloClient->notifyNewMessage());
    });
    trayController->setAntiPeeking(zaloClient->antiPeeking());
    trayController->setNotificationsEnabled(zaloClient->notifyNewMessage());
    QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::appLanguageChanged, trayController,
                     [zaloClient, trayController]() { trayController->setLanguage(zaloClient->appLanguage()); });
    trayController->setLanguage(zaloClient->appLanguage());

    QObject::connect(zaloClient->conversationModel(), &Sen::Core::Models::ConversationModel::unreadCountChanged,
                     trayController, &Sen::Core::Platform::SystemTrayController::setUnreadCount);
    trayController->setUnreadCount(zaloClient->conversationModel()->totalUnreadCount(),
                                   zaloClient->conversationModel()->hasAnyUnreadMention(),
                                   zaloClient->conversationModel()->allUnreadMuted());
    QObject::connect(trayController, &Sen::Core::Platform::SystemTrayController::markAllReadRequested,
                     zaloClient, [zaloClient]() {
        if (!zaloClient->isLoggedIn()) return;
        if (zaloClient->appLock() && zaloClient->appLock()->locked()) return;
        zaloClient->markAllConversationsRead();
    });
    if (zaloClient->appLock()) {
        QObject::connect(zaloClient->appLock(), &Sen::Core::Platform::AppLock::lockedChanged, trayController,
                         [zaloClient, trayController]() { trayController->setLocked(zaloClient->appLock()->locked()); });
        trayController->setLocked(zaloClient->appLock()->locked());
    }
    auto syncTrayOffline = [zaloClient, trayController]() {
        trayController->setOffline(zaloClient->isLoggedIn() && !zaloClient->isConnected());
    };
    QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::connectionStateChanged, trayController, syncTrayOffline);
    QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::loginStateChanged, trayController, syncTrayOffline);
    syncTrayOffline();
}

void wireComposerColors(Sen::Core::Network::ZaloClient* zaloClient, Sen::Core::Platform::ThemeManager* themeManager) {
    const auto apply = [zaloClient, themeManager]() {
        zaloClient->composer()->setMentionColor(themeManager->uiLinkColor());
    };
    QObject::connect(themeManager, &Sen::Core::Platform::ThemeManager::themeColorsChanged, zaloClient, apply);
    apply();
}

void applyNavigationOptions(const QCommandLineParser& parser, const CliOptions& options,
                           QGuiApplication& app, Sen::Core::Network::ZaloClient* zaloClient) {
    const auto& tabOption = options.tabOption;
    const auto& openConvOption = options.openConvOption;
    const auto& probeOption = options.probeOption;
    if (parser.isSet(tabOption)) {
        const QString tab = parser.value(tabOption);
        zaloClient->setCurrentNavigationTab(tab);
        if (tab == "contacts") {
            zaloClient->contactModel()->setCategoryFilter("friends");
        }
    }

    if (qEnvironmentVariable("SEN_TEXT_RENDERING").toLower() != "qt") {
        QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    }

    if (parser.isSet(openConvOption)) {
        const QString convId = parser.value(openConvOption);
        QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::loginStateChanged, &app,
                         [zaloClient, convId]() {
            static bool opened = false;
            if (!opened && zaloClient->isLoggedIn()) {
                opened = true;
                zaloClient->selectConversation(convId, QString(), QString());
            }
        });
    }

    if (parser.isSet(probeOption)) {
        const QString spec = parser.value(probeOption);
        const int colon = spec.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            const QString id = spec.left(colon);
            const QString cursor = spec.mid(colon + 1);
            QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::loginStateChanged, &app,
                             [zaloClient, id, cursor]() {
                static bool done = false;
                if (!done && zaloClient->isLoggedIn()) { done = true; zaloClient->probeThreadHistory(id, cursor); }
            });
        }
    }
}

void configureQmlEngine(QQmlApplicationEngine& engine, QGuiApplication& app) {
    QObject::connect(&engine, &QQmlEngine::warnings, &app, [](const QList<QQmlError>& errors) {
        for (const QQmlError& error : errors)
            std::cerr << "[qml] " << error.toString().toStdString() << std::endl;
    });
    // Front-end reads non-protocol links (help, repo, map tiles) from the same
    // central config as the C++ network layer; no URLs are baked into QML.
    engine.rootContext()->setContextProperty(QStringLiteral("ApiConfig"),
                                             &Sen::Core::Network::ApiConfig::instance());
    engine.addImageProvider("avatar", new Sen::Core::Platform::AvatarImageProvider);
    engine.addImageProvider("cover", new Sen::Core::Platform::AvatarImageProvider(false));
    engine.addImageProvider("media", new Sen::Core::Platform::AvatarImageProvider(false));
    engine.addImageProvider("shape", new Sen::Core::Platform::ShapeImageProvider);
    engine.addImageProvider("icon", new Sen::Core::Platform::IconImageProvider);
    engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
    engine.addImportPath("qrc:/");
    engine.addImportPath("qrc:/qt/qml");
}

void connectRootObjectCreated(QQmlApplicationEngine& engine, QGuiApplication& app,
                              Sen::Core::Platform::SystemTrayController* trayController,
                              Sen::Core::Network::ZaloClient* zaloClient,
                              Sen::Core::Platform::SingleInstance& singleInstance) {
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &app, [trayController, zaloClient, &singleInstance](QObject* obj, const QUrl& objUrl) {
        if (!obj) {
            std::cerr << "Failed to load QML root component: " << objUrl.toString().toStdString() << std::endl;
            QCoreApplication::exit(-1);
            return;
        }

        if (obj) {
            QObject::connect(trayController, &Sen::Core::Platform::SystemTrayController::toggleWindowRequested,
                             obj, [obj]() {
                QMetaObject::invokeMethod(obj, "toggleVisibility");
            });
            QObject::connect(trayController, &Sen::Core::Platform::SystemTrayController::openSettingsRequested,
                             obj, [obj, zaloClient]() {
                QMetaObject::invokeMethod(obj, "showAndActivate");
                zaloClient->openSettings(QStringLiteral("general"));
            });
            QObject::connect(trayController, &Sen::Core::Platform::SystemTrayController::toggleDarkModeRequested,
                             obj, [obj]() {
                QMetaObject::invokeMethod(obj, "toggleTheme");
            });
            QObject::connect(trayController, &Sen::Core::Platform::SystemTrayController::quitRequested,
                             obj, [obj, zaloClient, trayController]() {
                obj->setProperty("forceQuit", true);
                if (zaloClient->calls()) {
                    zaloClient->calls()->hangup();
                    zaloClient->calls()->shutdown();
                }
                trayController->shutdown();
                QGuiApplication::quit();
            });
            auto activate = [obj](const QString& token) {
                if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
                QMetaObject::invokeMethod(obj, "showAndActivate");
            };
            QObject::connect(&singleInstance, &Sen::Core::Platform::SingleInstance::activationRequested, obj, activate);
            QObject::connect(&singleInstance, &Sen::Core::Platform::SingleInstance::openRequested, zaloClient,
                             [zaloClient](const QString& url) { zaloClient->openDeepLink(url); });
            QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::windowActivationRequested, obj, activate);

        }
    }, Qt::QueuedConnection);
}

bool runGuiDiagnostics(const QCommandLineParser& parser, const CliOptions& options,
                       QGuiApplication& app, QQmlApplicationEngine& engine, int* exitCode) {
    const auto& testAvatarOption = options.testAvatarOption;
    const auto& testVideoOption = options.testVideoOption;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (parser.isSet(testAvatarOption)) {
        const QByteArray avatarQml = R"QML(
import QtQuick
import QtQuick.Window
import QtQuick.Effects
import Sen
Window {
    width: 520; height: 200; visible: true; color: "#222222"
    Text {
        id: secret
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 6
        text: "ANTI PEEK SECRET TEXT"
        color: "white"
        font.pixelSize: 20
        layer.enabled: true
        layer.effect: MultiEffect { blurEnabled: true; blur: 1.0; blurMax: 64; brightness: -0.48 }
    }
    Row {
        anchors.centerIn: parent
        spacing: 24
        ZAvatar { size: 110; name: "PC"; isOnline: true; showStatusDot: true; presencePlatform: "pc" }
        ZAvatar { size: 110; name: "Mobile"; isOnline: true; showStatusDot: true; presencePlatform: "mobile" }
        ZAvatar { size: 110; name: "Dot"; isOnline: true; showStatusDot: true; presencePlatform: "" }
        ZAvatar { size: 110; name: "Away"; isInactive: true; showStatusDot: true }
    }
}
)QML";
        QTimer::singleShot(4000, &app, [&engine]() {
            const QString path = Sen::Core::Platform::privateTempFilePath(
                QStringLiteral("sen-avatar-test"), QStringLiteral(".png"));
            for (QObject* obj : engine.rootObjects())
                if (auto* w = qobject_cast<QQuickWindow*>(obj)) {
                    const bool saved = w->grabWindow().save(path);
                    std::cerr << "[sen] diagnostic screenshot " << (saved ? "saved: " : "FAILED: ")
                              << path.toStdString() << std::endl;
                }
            QGuiApplication::quit();
        });
        engine.loadData(avatarQml);
        *exitCode = app.exec();
        return true;
    }
    if (parser.isSet(testVideoOption)) {
        auto* state = engine.singletonInstance<QObject*>("Sen", "ImageViewerState");
        if (state) {
            QVariantList items;
            items.append(QVariantMap{{QStringLiteral("url"), QUrl::fromLocalFile(parser.value(testVideoOption)).toString()},
                                      {QStringLiteral("thumb"), QString()},
                                      {QStringLiteral("isVideo"), true}});
            state->setProperty("items", items);
            state->setProperty("open", true);
            QMetaObject::invokeMethod(state, "syncCurrent");
        }
        QTimer::singleShot(9000, &app, [&engine]() {
            for (QObject* obj : engine.rootObjects()) {
                auto* window = qobject_cast<QQuickWindow*>(obj);
                if (!window) {
                    if (auto* item = qobject_cast<QQuickItem*>(obj)) window = item->window();
                }
                if (window) {
                    const QString path = Sen::Core::Platform::privateTempFilePath(
                        QStringLiteral("sen-imageviewer-test"), QStringLiteral(".png"));
                    const bool saved = window->grabWindow().save(path);
                    std::cerr << "[sen] diagnostic screenshot " << (saved ? "saved: " : "FAILED: ")
                              << path.toStdString() << std::endl;
                }
            }
            QGuiApplication::quit();
        });
        const QByteArray diagnosticQml = R"QML(
import QtQuick
import QtQuick.Window
import QtQuick.Effects
import Sen
Window {
    width: 900; height: 600; visible: true; color: "black"
    ImageViewer { anchors.fill: parent }
}
)QML";
        engine.loadData(diagnosticQml);
        *exitCode = app.exec();
        return true;
    }
#endif
    return false;
}

void wireMainWindow(QQuickWindow* window, QGuiApplication& app, QQmlApplicationEngine& engine,
                    Sen::Core::Network::ZaloClient* zaloClient,
                    const Sen::Core::Platform::RenderProfile& renderProfile,
                    const std::function<void()>& performRestart) {
    auto attemptMarked = std::make_shared<bool>(false);
    auto firstFrameSwapped = std::make_shared<bool>(false);
    if (window->isVisible() && renderProfile.guarded()) {
        *attemptMarked = true;
        Sen::Core::Platform::RenderGuard::markAttempt(renderProfile.backend);
    }
    QObject::connect(window, &QQuickWindow::sceneGraphInitialized, window,
                     []() { Sen::Core::Platform::RenderGuard::setRenderThread(); }, Qt::DirectConnection);
    auto firstFrame = std::make_shared<QMetaObject::Connection>();
    *firstFrame = QObject::connect(window, &QQuickWindow::frameSwapped, window, [firstFrame, firstFrameSwapped, window]() {
        *firstFrameSwapped = true;
        Sen::Core::Platform::RenderGuard::markFirstFrame();
        QObject::disconnect(*firstFrame);
        const auto api = window->rendererInterface() ? window->rendererInterface()->graphicsApi()
                                                     : QSGRendererInterface::Unknown;
        const char* name = api == QSGRendererInterface::Vulkan ? "vulkan"
                         : api == QSGRendererInterface::OpenGL ? "opengl"
                         : api == QSGRendererInterface::Software ? "software" : "other";
        std::cerr << "[sen] renderer active: " << name << std::endl;
    });
    auto* bgTrimTimer = new QTimer(window);
    bgTrimTimer->setSingleShot(true);
    bgTrimTimer->setInterval(30000);
    QObject::connect(bgTrimTimer, &QTimer::timeout, window, [window, &engine, zaloClient]() {
        if (window->isVisible()) return;
        if (zaloClient->calls() && !zaloClient->calls()->phase().isEmpty()
            && zaloClient->calls()->phase() != QLatin1String("ended")) {
            return;
        }
        zaloClient->trimMemoryForBackground();
        QPixmapCache::clear();
        engine.trimComponentCache();
        engine.collectGarbage();
        window->releaseResources();
#ifdef __GLIBC__
        malloc_trim(0);
#endif
        markColdAnonymousMappings();
    });
    auto* swipeBack = new Sen::Core::Platform::SwipeBack(window);
    QObject::connect(swipeBack, &Sen::Core::Platform::SwipeBack::swipeBack, zaloClient,
                     &Sen::Core::Network::ZaloClient::swipeBackRequested);
    window->installEventFilter(swipeBack);
    zaloClient->setWindowVisible(window->isVisible());
    const auto updateViewing = [window, zaloClient]() {
        zaloClient->setWindowViewing(window->isVisible() && window->isActive()
                                     && window->visibility() != QWindow::Minimized);
    };
    updateViewing();
    QObject::connect(window, &QWindow::activeChanged, zaloClient, updateViewing);
    QObject::connect(window, &QWindow::visibilityChanged, zaloClient, updateViewing);
    QObject::connect(window, &QWindow::visibleChanged, bgTrimTimer,
                     [bgTrimTimer, zaloClient, attemptMarked, firstFrameSwapped, renderProfile](bool visible) {
        if (visible && !*attemptMarked && !*firstFrameSwapped && renderProfile.guarded()) {
            *attemptMarked = true;
            Sen::Core::Platform::RenderGuard::markAttempt(renderProfile.backend);
        }
        zaloClient->setWindowVisible(visible);
        if (visible) bgTrimTimer->stop();
        else bgTrimTimer->start();
    });
    if (!window->isVisible()) bgTrimTimer->start();
    QObject::connect(window, &QQuickWindow::sceneGraphError, &app,
                     [renderProfile, performRestart](QQuickWindow::SceneGraphError, const QString& message) {
        std::cerr << "[sen] scene graph error: " << message.toStdString() << std::endl;
        if (!renderProfile.guarded()) return;
        Sen::Core::Platform::RenderGuard::recordFailure(renderProfile.backend);
        performRestart();
    });
    QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::memoryTrimRequested, window, [window, &engine]() {
        engine.collectGarbage();
        engine.trimComponentCache();
        window->releaseResources();
#ifdef __GLIBC__
        malloc_trim(0);
#endif
    });
}

void wireMainWindowLifecycle(QGuiApplication& app, QQmlApplicationEngine& engine,
                             Sen::Core::Network::ZaloClient* zaloClient,
                             Sen::Core::Platform::SystemTrayController* trayController,
                             Sen::Core::Platform::SingleInstance& singleInstance,
                             Sen::Core::Platform::WheelBoost& wheelBoost,
                             Sen::Core::Platform::MiddleAutoScroll& middleAutoScroll,
                             const Sen::Core::Platform::RenderProfile& renderProfile,
                             const QProcessEnvironment& launchEnvironment) {
    QObject::connect(&app, &QCoreApplication::aboutToQuit, zaloClient, [zaloClient, trayController]() {
        Sen::Core::Platform::RenderGuard::markFirstFrame();
        if (zaloClient->calls()) zaloClient->calls()->shutdown();
        trayController->shutdown();
    });

    auto restartArgs = []() {
        QStringList args;
        for (const QString& a : QCoreApplication::arguments().mid(1)) {
            if (a == QLatin1String("--hidden") || a == QLatin1String("--autostart")) continue;
            if (Sen::Core::Network::DeepLink::isLaunchUrl(a)) continue;
            args << a;
        }
        return args;
    };
    auto restarting = std::make_shared<bool>(false);
    auto performRestart = [&engine, &singleInstance, &launchEnvironment, zaloClient, trayController, restartArgs, restarting]() {
        if (*restarting) return;
        *restarting = true;
        for (QObject* obj : engine.rootObjects()) {
            if (obj) obj->setProperty("forceQuit", true);
        }
        if (zaloClient->calls()) {
            zaloClient->calls()->hangup();
            zaloClient->calls()->shutdown();
        }
        trayController->shutdown();
        const QString trustedAppImage = Sen::Core::Fs::FileUtils::trustedAppImagePath();
        const QString exe = trustedAppImage.isEmpty() ? QCoreApplication::applicationFilePath() : trustedAppImage;
        singleInstance.release();
        QProcess relaunch;
        relaunch.setProgram(exe);
        relaunch.setArguments(restartArgs());
        relaunch.setProcessEnvironment(launchEnvironment);
        relaunch.startDetached();
        QCoreApplication::exit(0);
    };
    QObject::connect(zaloClient, &Sen::Core::Network::ZaloClient::restartRequested, &app, performRestart);
    for (QObject* obj : engine.rootObjects()) {
        auto* window = qobject_cast<QQuickWindow*>(obj);
        if (!window) continue;
        window->installEventFilter(&wheelBoost);
        window->installEventFilter(&middleAutoScroll);
        wireMainWindow(window, app, engine, zaloClient, renderProfile, performRestart);
    }
}

}

int main(int argc, char* argv[]) {
    ::umask(077);
    const QProcessEnvironment launchEnvironment = QProcessEnvironment::systemEnvironment();
    configureAllocator();
    configureStartup();
    int exitCode = 0;
    if (runCheckDeps(argc, argv, &exitCode)) return exitCode;
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) != "--probe-vulkan") continue;
        return Sen::Core::Platform::VulkanProbe::runCli(i + 1 < argc ? argv[i + 1] : "");
    }
    if (qEnvironmentVariableIsEmpty("QT_QUICK_FLICKABLE_WHEEL_DECELERATION")) {
        qputenv("QT_QUICK_FLICKABLE_WHEEL_DECELERATION", "5000");
    }
    redirectLogsIfDetached(argc, argv);

    const auto renderProfile = configureRuntimeEnvironment();

    QGuiApplication app(argc, argv);
    QNetworkProxyFactory::setUseSystemConfiguration(true);
    configureGuiApplication(app);
    Sen::Core::Platform::WheelBoost wheelBoost;
    Sen::Core::Platform::MiddleAutoScroll middleAutoScroll;

    QCommandLineParser parser;
    parser.setApplicationDescription("Sen - Native Qt6 (C++/QML) messaging client for Zalo on Linux");
    parser.addHelpOption();
    parser.addVersionOption();
    CliOptions options;
    registerCliOptions(parser, options);
    parser.process(app);
    QStringList launchUrls;
    for (const QString& arg : parser.positionalArguments()) {
        if (Sen::Core::Network::DeepLink::isLaunchUrl(arg)) launchUrls << arg;
    }

    if (runEarlyDiagnostics(parser, options, &exitCode)) return exitCode;

    if (parser.isSet(options.testGuiOption)) {
        QTimer::singleShot(1000, &app, &QGuiApplication::quit);
    }

    Sen::Core::Platform::SingleInstance singleInstance(Sen::Core::Platform::SingleInstance::defaultId());
    const bool diagnosticRun = parser.isSet(options.testGuiOption) || parser.isSet(options.screenshotOption);
    if (!diagnosticRun && qEnvironmentVariable("SEN_ALLOW_MULTIPLE") != QLatin1String("1")
        && !singleInstance.start(launchUrls)) {
        std::cout << "Sen đang chạy: đã chuyển tới cửa sổ hiện có." << std::endl;
        return 0;
    }

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        QQuickStyle::setStyle("Basic");
    }

    Sen::Core::Platform::ThemeManager::registerEmojiFallbackFont();
    auto themeManager = new Sen::Core::Platform::ThemeManager(&app);
    Q_UNUSED(themeManager);
    const auto zaloClientOwner = std::make_unique<Sen::Core::Network::ZaloClient>();
    auto* zaloClient = zaloClientOwner.get();
    if (runClientDiagnostics(parser, options, app, zaloClient, &exitCode)) return exitCode;

    auto trayController = new Sen::Core::Platform::SystemTrayController(&app);
    setupTray(app, themeManager, trayController, zaloClient, parser, options);
    wireComposerColors(zaloClient, themeManager);
    applyNavigationOptions(parser, options, app, zaloClient);

    Sen::Core::Network::GuardedNetworkAccessManagerFactory guardedNetworkFactory;
    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(&guardedNetworkFactory);
    configureQmlEngine(engine, app);
    connectRootObjectCreated(engine, app, trayController, zaloClient, singleInstance);
    if (runGuiDiagnostics(parser, options, app, engine, &exitCode)) return exitCode;

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    engine.loadFromModule("Sen", "Main");
#else
    engine.load(QUrl(QStringLiteral("qrc:/Sen/src/qml/Main.qml")));
#endif
    for (const QString& url : launchUrls) zaloClient->openDeepLink(url);

    wireMainWindowLifecycle(app, engine, zaloClient, trayController, singleInstance,
                            wheelBoost, middleAutoScroll, renderProfile, launchEnvironment);

    const QString vulkanNotice = Sen::Core::Platform::RenderGuard::takeVulkanNotice();
    if (!vulkanNotice.isEmpty()) {
        QTimer::singleShot(2000, zaloClient, [zaloClient, vulkanNotice]() { zaloClient->showRendererFallbackNotice(vulkanNotice); });
    }

    if (parser.isSet(options.screenshotOption)) {
        const QString shotPath = parser.value(options.screenshotOption);
        QTimer::singleShot(parser.value(options.screenshotDelayOption).toInt(), &app, [&engine, shotPath]() {
            for (QObject* obj : engine.rootObjects()) {
                if (auto* window = qobject_cast<QQuickWindow*>(obj)) {
                    window->grabWindow().save(shotPath);
                }
            }
            QGuiApplication::quit();
        });
    }

    return app.exec();
}
