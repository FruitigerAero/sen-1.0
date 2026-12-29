#include "render_profile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <QtGui/qtguiglobal.h>

#include <atomic>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace Sen::Core::Platform {

namespace {

QString readTrimmed(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed() : QString();
}

bool envSet(const char* name) {
    return !qEnvironmentVariableIsEmpty(name);
}

}

QString RenderProfile::backendName(Backend b) {
    switch (b) {
    case Backend::Vulkan: return QStringLiteral("vulkan");
    case Backend::OpenGL: return QStringLiteral("opengl");
    case Backend::Software: return QStringLiteral("software");
    default: return QStringLiteral("default");
    }
}

RenderProfile::Backend RenderProfile::backendFromName(const QString& name) {
    if (name == QLatin1String("vulkan")) return Backend::Vulkan;
    if (name == QLatin1String("opengl")) return Backend::OpenGL;
    if (name == QLatin1String("software")) return Backend::Software;
    return Backend::Default;
}

RenderProfile RenderProfile::decide(const Inputs& in) {
    RenderProfile p;
    const QString o = in.override.toLower();
    if (o == "vulkan" || o == "opengl" || o == "software") {
        p.backend = o == "vulkan" ? Backend::Vulkan : o == "opengl" ? Backend::OpenGL : Backend::Software;
        p.fromOverride = true;
        p.reason = QStringLiteral("SEN_RENDERER=%1").arg(o);
    } else if (!in.hardwareAcceleration) {
        p.backend = Backend::Software;
        p.reason = in.hardwareFailed.isEmpty()
                       ? QStringLiteral("hardware acceleration off in settings (default)")
                       : QStringLiteral("%1 renderer failed earlier: software fallback").arg(in.hardwareFailed);
    } else if (!in.hasRenderNode) {
        p.backend = Backend::Software;
        p.reason = QStringLiteral("no GPU render node: software renderer instead of llvmpipe");
    } else if (in.backendChoice == QLatin1String("opengl")) {
        p.backend = Backend::OpenGL;
        p.reason = QStringLiteral("OpenGL chosen in settings");
    } else if (in.backendChoice == QLatin1String("vulkan")) {
        const bool usable = in.qtHasVulkan && !in.vulkanFailedBefore && !in.vulkanProbeFailed;
        p.backend = usable ? Backend::Vulkan : Backend::Software;
        p.reason = usable ? QStringLiteral("Vulkan chosen in settings")
                          : QStringLiteral("Vulkan chosen in settings but unavailable: software");
    } else if (!in.wayland && (in.gpuVendor == "0x1002" || in.gpuVendor == "0x8086") && in.mesaVulkanIcd
               && in.qtHasVulkan && !in.vulkanFailedBefore && !in.vulkanProbeFailed) {
        p.backend = Backend::Vulkan;
        p.reason = QStringLiteral("GPU %1 with Mesa Vulkan driver").arg(in.gpuVendor);
    } else {
        p.backend = Backend::Default;
        p.reason = in.vulkanFailedBefore ? QStringLiteral("Vulkan failed in an earlier launch: OpenGL")
                 : in.vulkanProbeFailed ? QStringLiteral("Vulkan check failed: OpenGL")
                 : in.wayland ? QStringLiteral("GPU %1 on Wayland: OpenGL").arg(in.gpuVendor)
                              : QStringLiteral("GPU %1: Qt default").arg(in.gpuVendor);
    }
    const bool smallMachine = (in.memTotalKb > 0 && in.memTotalKb < 4LL * 1024 * 1024)
                              || (in.cpuCores > 0 && in.cpuCores < 4);
    p.basicRenderLoop = smallMachine && p.backend != Backend::Software;
    if (p.basicRenderLoop) p.reason += QStringLiteral(", small machine: basic render loop");
    return p;
}

RenderProfile::Inputs RenderProfile::probeSystem() {
    Inputs in;
    in.override = qEnvironmentVariable("SEN_RENDERER");
    const QStringList nodes = QDir(QStringLiteral("/dev/dri")).entryList({QStringLiteral("renderD*")}, QDir::System);
    for (const QString& node : nodes) {
        const QString path = QStringLiteral("/dev/dri/") + node;
        if (::access(path.toLocal8Bit().constData(), R_OK | W_OK) != 0) continue;
        in.hasRenderNode = true;
        in.gpuVendor = readTrimmed(QStringLiteral("/sys/class/drm/%1/device/vendor").arg(node));
        break;
    }
    const QString icdPrefix = in.gpuVendor == "0x1002" ? QStringLiteral("radeon_icd")
                            : in.gpuVendor == "0x8086" ? QStringLiteral("intel_icd") : QString();
    if (!icdPrefix.isEmpty()) {
        for (const QString& dir : {QStringLiteral("/usr/share/vulkan/icd.d"), QStringLiteral("/etc/vulkan/icd.d"),
                                   QStringLiteral("/usr/local/share/vulkan/icd.d")}) {
            if (!QDir(dir).entryList({icdPrefix + "*.json"}, QDir::Files).isEmpty()) {
                in.mesaVulkanIcd = true;
                break;
            }
        }
    }
#if QT_CONFIG(vulkan)
    in.qtHasVulkan = true;
#endif
    in.vulkanFailedBefore = RenderGuard::vulkanFailedBefore();
    in.hardwareAcceleration = RenderGuard::hardwareAccelerationEnabled();
    in.backendChoice = RenderGuard::backendChoice();
    const QByteArray qpa = qgetenv("QT_QPA_PLATFORM");
    in.wayland = qpa.isEmpty() ? !qgetenv("WAYLAND_DISPLAY").isEmpty() : qpa.startsWith("wayland");
    if (!in.hardwareAcceleration) in.hardwareFailed = RenderGuard::lastFailure();
    const QString meminfo = readTrimmed(QStringLiteral("/proc/meminfo"));
    for (const QString& line : meminfo.split('\n')) {
        if (line.startsWith(QLatin1String("MemTotal:"))) {
            in.memTotalKb = line.section(':', 1).trimmed().section(' ', 0, 0).toLongLong();
            break;
        }
    }
    in.cpuCores = QThread::idealThreadCount();
    return in;
}

void RenderProfile::apply() const {
    const bool userChoseBackend = envSet("QSG_RHI_BACKEND") || envSet("QT_QUICK_BACKEND");
    if (!userChoseBackend) {
        if (backend == Backend::Software) qputenv("QT_QUICK_BACKEND", "software");
        else if (backend == Backend::Vulkan) qputenv("QSG_RHI_BACKEND", "vulkan");
        else if (backend == Backend::OpenGL) qputenv("QSG_RHI_BACKEND", "opengl");
    }
    if (backend == Backend::Vulkan && !envSet("VK_LOADER_DRIVERS_DISABLE") && !envSet("VK_ICD_FILENAMES")
        && !envSet("VK_DRIVER_FILES")) {
        qputenv("VK_LOADER_DRIVERS_DISABLE", "*lvp_icd*,*dzn_icd*");
    }
    if (basicRenderLoop && !envSet("QSG_RENDER_LOOP")) qputenv("QSG_RENDER_LOOP", "basic");
}

namespace RenderGuard {

constexpr int kRenderGuardVersion = 3;

void ensureGuardVersion(QSettings& s) {
    const int version = s.value("render/guardVersion", 0).toInt();
    if (version >= kRenderGuardVersion) return;
    if (version < 2) {
        s.remove("render/vulkanBroken");
        s.remove("render/pending");
    }
    if (version < 3) {
        s.setValue("render/hardwareAcceleration", false);
        s.remove("render/hardwareFailed");
    }
    s.setValue("render/guardVersion", kRenderGuardVersion);
    s.sync();
}

void writeFailure(QSettings& s, RenderProfile::Backend backend) {
    if (backend == RenderProfile::Backend::Vulkan) s.setValue("render/vulkanBroken", true);
    s.setValue("render/hardwareAcceleration", false);
    s.setValue("render/hardwareFailed", RenderProfile::backendName(backend));
    s.remove("render/pending");
}

void consumePending(QSettings& s) {
    const QString pending = s.value("render/pending").toString();
    if (pending.isEmpty()) return;
    writeFailure(s, RenderProfile::backendFromName(pending));
    s.sync();
}

char g_crashMarker[1024] = {0};
char g_crashBackend[16] = {0};
size_t g_crashBackendLen = 0;
std::atomic<long> g_renderTid{0};

void onFatalSignal(int sig) {
    const long tid = static_cast<long>(::syscall(SYS_gettid));
    const long renderTid = g_renderTid.load(std::memory_order_relaxed);
    if (renderTid != 0 && tid == renderTid && g_crashMarker[0] != '\0') {
        const int fd = ::open(g_crashMarker, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd >= 0) {
            const ssize_t written = ::write(fd, g_crashBackend, g_crashBackendLen);
            (void)written;
            ::close(fd);
        }
    }
    ::signal(sig, SIG_DFL);
    ::raise(sig);
}

void consumeCrashMarker(QSettings& s) {
    const QString marker = crashMarkerPath();
    if (marker.isEmpty() || !QFile::exists(marker)) return;
    QFile f(marker);
    const QString name = f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed() : QString();
    f.close();
    QFile::remove(marker);
    writeFailure(s, RenderProfile::backendFromName(name));
    s.setValue("render/vulkanNotice", QStringLiteral("crash"));
    s.remove("render/vulkanProbeKey");
    s.remove("render/vulkanProbeOk");
    s.remove("render/backend");
    s.sync();
}

bool vulkanFailedBefore() {
    QSettings s;
    ensureGuardVersion(s);
    consumePending(s);
    consumeCrashMarker(s);
    return s.value("render/vulkanBroken", false).toBool();
}

QString backendChoice() {
    const QString choice = QSettings().value("render/backend").toString();
    return choice == QLatin1String("opengl") || choice == QLatin1String("vulkan") ? choice : QStringLiteral("auto");
}

void setBackendChoice(const QString& choice) {
    QSettings s;
    if (choice == QLatin1String("opengl") || choice == QLatin1String("vulkan")) s.setValue("render/backend", choice);
    else s.remove("render/backend");
    if (choice == QLatin1String("vulkan")) {
        s.remove("render/vulkanBroken");
        s.remove("render/vulkanNotice");
    }
    s.sync();
}

QString crashMarkerPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return dir.isEmpty() ? QString() : QDir(dir).filePath(QStringLiteral("render-crash"));
}

void armRenderCrashMarker(const QString& markerPath, RenderProfile::Backend backend) {
    const QByteArray path = markerPath.toLocal8Bit();
    const QByteArray name = RenderProfile::backendName(backend).toLatin1() + '\n';
    if (backend == RenderProfile::Backend::Software || path.isEmpty()
        || static_cast<size_t>(path.size()) >= sizeof(g_crashMarker)
        || static_cast<size_t>(name.size()) > sizeof(g_crashBackend)) {
        return;
    }
    std::memcpy(g_crashBackend, name.constData(), static_cast<size_t>(name.size()));
    g_crashBackendLen = static_cast<size_t>(name.size());
    QDir().mkpath(QFileInfo(markerPath).absolutePath());
    std::memcpy(g_crashMarker, path.constData(), static_cast<size_t>(path.size()));
    g_crashMarker[path.size()] = '\0';
    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_handler = onFatalSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_NODEFER | SA_RESETHAND;
    for (int sig : {SIGSEGV, SIGBUS, SIGABRT, SIGILL}) ::sigaction(sig, &sa, nullptr);
}

void setRenderThread() {
    g_renderTid.store(static_cast<long>(::syscall(SYS_gettid)), std::memory_order_relaxed);
}

void recordVulkanUnavailable() {
    QSettings s;
    ensureGuardVersion(s);
    writeFailure(s, RenderProfile::Backend::Vulkan);
    s.setValue("render/vulkanNotice", QStringLiteral("unavailable"));
    s.remove("render/backend");
    s.sync();
}

QString takeVulkanNotice() {
    QSettings s;
    const QString notice = s.value("render/vulkanNotice").toString();
    if (notice.isEmpty()) return {};
    s.remove("render/vulkanNotice");
    s.sync();
    return notice;
}

void markAttempt(RenderProfile::Backend backend) {
    QSettings s;
    ensureGuardVersion(s);
    if (backend != RenderProfile::Backend::Software) s.setValue("render/pending", RenderProfile::backendName(backend));
    else s.remove("render/pending");
    s.sync();
}

void markFirstFrame() {
    QSettings s;
    s.remove("render/pending");
    s.sync();
}

void recordFailure(RenderProfile::Backend backend) {
    if (backend == RenderProfile::Backend::Software) return;
    QSettings s;
    ensureGuardVersion(s);
    writeFailure(s, backend);
    s.sync();
}

QString lastFailure() {
    QSettings s;
    ensureGuardVersion(s);
    return s.value("render/hardwareFailed").toString();
}

bool hardwareAccelerationEnabled() {
    QSettings s;
    ensureGuardVersion(s);
    return s.value("render/hardwareAcceleration", false).toBool();
}

void setHardwareAccelerationEnabled(bool enabled) {
    QSettings s;
    ensureGuardVersion(s);
    s.setValue("render/hardwareAcceleration", enabled);
    if (enabled) s.remove("render/hardwareFailed");
    s.sync();
}

}

}
