#pragma once

// Runs before main() (and before any static initializer that might touch
// QSettings), so a test binary launched directly is isolated too.
// ctest already sets per-test XDG dirs (sen_test_env in CMakeLists.txt);
// only fill in when unset so ctest keeps its own location.
#include <cstdlib>
#include <cstring>
#include <limits.h>
#include <string>
#include <unistd.h>

namespace sen_test_isolation {
inline void init() {
    if (std::getenv("XDG_CONFIG_HOME") && std::getenv("XDG_CONFIG_HOME")[0]) return;
    char exe[PATH_MAX]{};
    const ssize_t n = ::readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    std::string name = n > 0 ? std::string(exe, static_cast<size_t>(n)) : "test";
    const size_t slash = name.find_last_of('/');
    if (slash != std::string::npos) name = name.substr(slash + 1);
    const char* tmp = std::getenv("TMPDIR");
    const std::string base = std::string(tmp && tmp[0] ? tmp : "/tmp") + "/sen-tests/" + name;
    ::setenv("XDG_CONFIG_HOME", (base + "/config").c_str(), 0);
    ::setenv("XDG_DATA_HOME", (base + "/data").c_str(), 0);
    ::setenv("XDG_CACHE_HOME", (base + "/cache").c_str(), 0);
}
} // namespace sen_test_isolation

__attribute__((constructor(101))) static void senTestIsolate() { sen_test_isolation::init(); }
