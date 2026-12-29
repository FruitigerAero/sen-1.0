#pragma once

#include <QString>

namespace Sen::Core::Platform::VulkanProbe {

struct Result {
    bool ok{false};
    QString detail;
};

Result probe(const QString& platform);
int runCli(const char* platform);
bool runSubprocess(const QString& platform, int timeoutMs);
QString cacheKey(const QString& platform);
int cachedVerdict(const QString& platform);
void storeVerdict(const QString& platform, bool ok);
void clearVerdict();
bool checkCached(const QString& platform, int timeoutMs);

}
