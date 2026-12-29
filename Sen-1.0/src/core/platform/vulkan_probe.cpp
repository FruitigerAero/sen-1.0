#include "vulkan_probe.h"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QSettings>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace Sen::Core::Platform::VulkanProbe {

namespace {

using VkInstance = struct VkInstance_T*;
using VkPhysicalDevice = struct VkPhysicalDevice_T*;
using VkResult = int32_t;
using PFN_vkVoidFunction = void (*)();
using PFN_vkGetInstanceProcAddr = PFN_vkVoidFunction (*)(VkInstance, const char*);

constexpr VkResult kVkSuccess = 0;
constexpr VkResult kVkIncomplete = 5;
constexpr uint32_t kApiVersion10 = 1u << 22;
constexpr uint32_t kQueueGraphicsBit = 0x1;
constexpr int32_t kDeviceTypeIntegrated = 1;
constexpr int32_t kDeviceTypeDiscrete = 2;
constexpr int32_t kDeviceTypeVirtual = 3;

struct VkApplicationInfo {
    uint32_t sType;
    const void* pNext;
    const char* pApplicationName;
    uint32_t applicationVersion;
    const char* pEngineName;
    uint32_t engineVersion;
    uint32_t apiVersion;
};

struct VkInstanceCreateInfo {
    uint32_t sType;
    const void* pNext;
    uint32_t flags;
    const VkApplicationInfo* pApplicationInfo;
    uint32_t enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    uint32_t enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
};

struct VkExtensionProperties {
    char extensionName[256];
    uint32_t specVersion;
};

struct VkQueueFamilyProperties {
    uint32_t queueFlags;
    uint32_t queueCount;
    uint32_t timestampValidBits;
    uint32_t minImageTransferGranularity[3];
};

struct alignas(16) PhysicalDeviceProperties {
    uint32_t apiVersion;
    uint32_t driverVersion;
    uint32_t vendorID;
    uint32_t deviceID;
    int32_t deviceType;
    char deviceName[256];
    unsigned char tail[4096];
};

using PFN_EnumerateInstanceExtensions = VkResult (*)(const char*, uint32_t*, VkExtensionProperties*);
using PFN_CreateInstance = VkResult (*)(const VkInstanceCreateInfo*, const void*, VkInstance*);
using PFN_DestroyInstance = void (*)(VkInstance, const void*);
using PFN_EnumeratePhysicalDevices = VkResult (*)(VkInstance, uint32_t*, VkPhysicalDevice*);
using PFN_GetPhysicalDeviceProperties = void (*)(VkPhysicalDevice, PhysicalDeviceProperties*);
using PFN_GetQueueFamilyProperties = void (*)(VkPhysicalDevice, uint32_t*, VkQueueFamilyProperties*);
using PFN_EnumerateDeviceExtensions = VkResult (*)(VkPhysicalDevice, const char*, uint32_t*, VkExtensionProperties*);

template <typename T>
T resolve(PFN_vkGetInstanceProcAddr gipa, VkInstance instance, const char* name) {
    return reinterpret_cast<T>(gipa(instance, name));
}

bool hasExtension(const QList<VkExtensionProperties>& list, const char* name) {
    for (const VkExtensionProperties& e : list) {
        if (std::strncmp(e.extensionName, name, sizeof(e.extensionName)) == 0) return true;
    }
    return false;
}

}

Result probe(const QString& platform) {
    Result r;
    if (qEnvironmentVariableIsEmpty("VK_LOADER_DRIVERS_DISABLE") && qEnvironmentVariableIsEmpty("VK_ICD_FILENAMES")
        && qEnvironmentVariableIsEmpty("VK_DRIVER_FILES")) {
        qputenv("VK_LOADER_DRIVERS_DISABLE", "*lvp_icd*,*dzn_icd*");
    }
    void* lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        r.detail = QStringLiteral("no Vulkan loader");
        return r;
    }
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vkGetInstanceProcAddr"));
    if (!gipa) {
        r.detail = QStringLiteral("loader without vkGetInstanceProcAddr");
        dlclose(lib);
        return r;
    }

    const char* surfaceExt = platform.startsWith(QLatin1String("wayland")) ? "VK_KHR_wayland_surface" : "VK_KHR_xcb_surface";
    auto enumInstExt = resolve<PFN_EnumerateInstanceExtensions>(gipa, nullptr, "vkEnumerateInstanceExtensionProperties");
    auto createInstance = resolve<PFN_CreateInstance>(gipa, nullptr, "vkCreateInstance");
    QList<VkExtensionProperties> instExts;
    uint32_t count = 0;
    if (enumInstExt && enumInstExt(nullptr, &count, nullptr) == kVkSuccess && count > 0) {
        instExts.resize(count);
        const VkResult res = enumInstExt(nullptr, &count, instExts.data());
        instExts.resize(res == kVkSuccess || res == kVkIncomplete ? count : 0);
    }
    if (!createInstance || !hasExtension(instExts, "VK_KHR_surface") || !hasExtension(instExts, surfaceExt)) {
        r.detail = QStringLiteral("missing VK_KHR_surface or %1").arg(QLatin1String(surfaceExt));
        dlclose(lib);
        return r;
    }

    VkApplicationInfo app{0, nullptr, "sen", 1, "sen", 1, kApiVersion10};
    const char* exts[] = {"VK_KHR_surface", surfaceExt};
    VkInstanceCreateInfo info{1, nullptr, 0, &app, 0, nullptr, 2, exts};
    VkInstance instance = nullptr;
    if (createInstance(&info, nullptr, &instance) != kVkSuccess || !instance) {
        r.detail = QStringLiteral("vkCreateInstance failed");
        dlclose(lib);
        return r;
    }

    auto destroyInstance = resolve<PFN_DestroyInstance>(gipa, instance, "vkDestroyInstance");
    auto enumDevices = resolve<PFN_EnumeratePhysicalDevices>(gipa, instance, "vkEnumeratePhysicalDevices");
    auto getProps = resolve<PFN_GetPhysicalDeviceProperties>(gipa, instance, "vkGetPhysicalDeviceProperties");
    auto getQueues = resolve<PFN_GetQueueFamilyProperties>(gipa, instance, "vkGetPhysicalDeviceQueueFamilyProperties");
    auto enumDevExt = resolve<PFN_EnumerateDeviceExtensions>(gipa, instance, "vkEnumerateDeviceExtensionProperties");

    r.detail = QStringLiteral("no GPU with graphics queue and swapchain");
    uint32_t deviceCount = 0;
    if (enumDevices && getProps && getQueues && enumDevExt && enumDevices(instance, &deviceCount, nullptr) == kVkSuccess
        && deviceCount > 0) {
        QList<VkPhysicalDevice> devices(deviceCount);
        const VkResult res = enumDevices(instance, &deviceCount, devices.data());
        if (res == kVkSuccess || res == kVkIncomplete) devices.resize(deviceCount);
        else devices.clear();
        for (VkPhysicalDevice device : devices) {
            PhysicalDeviceProperties props{};
            getProps(device, &props);
            if (props.deviceType != kDeviceTypeIntegrated && props.deviceType != kDeviceTypeDiscrete
                && props.deviceType != kDeviceTypeVirtual) {
                continue;
            }
            uint32_t queueCount = 0;
            getQueues(device, &queueCount, nullptr);
            QList<VkQueueFamilyProperties> queues(queueCount);
            if (queueCount > 0) getQueues(device, &queueCount, queues.data());
            bool graphics = false;
            for (const VkQueueFamilyProperties& q : queues) graphics = graphics || ((q.queueFlags & kQueueGraphicsBit) && q.queueCount > 0);
            uint32_t extCount = 0;
            QList<VkExtensionProperties> devExts;
            if (enumDevExt(device, nullptr, &extCount, nullptr) == kVkSuccess && extCount > 0) {
                devExts.resize(extCount);
                const VkResult er = enumDevExt(device, nullptr, &extCount, devExts.data());
                devExts.resize(er == kVkSuccess || er == kVkIncomplete ? extCount : 0);
            }
            if (graphics && hasExtension(devExts, "VK_KHR_swapchain")) {
                props.deviceName[sizeof(props.deviceName) - 1] = '\0';
                r.ok = true;
                r.detail = QString::fromUtf8(props.deviceName);
                break;
            }
        }
    }
    if (destroyInstance) destroyInstance(instance, nullptr);
    dlclose(lib);
    return r;
}

bool runSubprocess(const QString& platform, int timeoutMs) {
    char exe[4096];
    const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return false;
    exe[n] = '\0';
    const QByteArray plat = platform.toLocal8Bit();
    char flag[] = "--probe-vulkan";
    char* argv[] = {exe, flag, const_cast<char*>(plat.constData()), nullptr};
    pid_t pid = 0;
    if (::posix_spawn(&pid, exe, nullptr, nullptr, argv, environ) != 0) return false;
    const timespec step{0, 20 * 1000 * 1000};
    for (int waited = 0; waited <= timeoutMs; waited += 20) {
        int status = 0;
        const pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (r < 0 && errno != EINTR) break;
        ::nanosleep(&step, nullptr);
    }
    ::kill(pid, SIGKILL);
    ::waitpid(pid, nullptr, 0);
    return false;
}

QString cacheKey(const QString& platform) {
    QStringList parts{platform, qEnvironmentVariable("VK_ICD_FILENAMES"), qEnvironmentVariable("VK_DRIVER_FILES")};
    for (const QString& dir : {QStringLiteral("/usr/share/vulkan/icd.d"), QStringLiteral("/etc/vulkan/icd.d"),
                               QStringLiteral("/usr/local/share/vulkan/icd.d")}) {
        for (const QFileInfo& fi : QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
            parts << fi.fileName() + QLatin1Char('@') + QString::number(fi.lastModified().toSecsSinceEpoch())
                         + QLatin1Char(':') + QString::number(fi.size());
        }
    }
    return parts.join(QLatin1Char('|'));
}

int cachedVerdict(const QString& platform) {
    QSettings s;
    if (s.value(QStringLiteral("render/vulkanProbeKey")).toString() != cacheKey(platform)) return 0;
    return s.value(QStringLiteral("render/vulkanProbeOk")).toBool() ? 1 : -1;
}

void storeVerdict(const QString& platform, bool ok) {
    QSettings s;
    s.setValue(QStringLiteral("render/vulkanProbeKey"), cacheKey(platform));
    s.setValue(QStringLiteral("render/vulkanProbeOk"), ok);
    s.sync();
}

void clearVerdict() {
    QSettings s;
    s.remove(QStringLiteral("render/vulkanProbeKey"));
    s.remove(QStringLiteral("render/vulkanProbeOk"));
    s.sync();
}

bool checkCached(const QString& platform, int timeoutMs) {
    const int cached = cachedVerdict(platform);
    if (cached != 0) return cached > 0;
    const bool ok = runSubprocess(platform, timeoutMs);
    storeVerdict(platform, ok);
    return ok;
}

int runCli(const char* platform) {
    const Result r = probe(QString::fromLocal8Bit(platform ? platform : ""));
    std::printf("vulkan: %s (%s)\n", r.ok ? "ok" : "unavailable", r.detail.toLocal8Bit().constData());
    std::fflush(stdout);
    return r.ok ? 0 : 2;
}

}
