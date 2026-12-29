#pragma once

#include <QProcessEnvironment>
#include <QString>

namespace Sen::Core::Fs {

struct DiskUsage {
    double available{0.0};
    double free{0.0};
    double total{0.0};
};

struct DirectorySizeResult {
    QString path;
    double totalSize{0.0};
    double fileCount{0.0};
    double dirCount{0.0};
    double durationMs{0.0};
};

class FileUtils {
public:
    static DiskUsage getDiskUsage(const QString& path);

    static DirectorySizeResult getDirectorySize(const QString& path);

    static bool openLocalPath(const QString& path);

    static bool sandboxed();

    static QProcessEnvironment launchEnvironment(const QProcessEnvironment& env);

    static QString trustedAppImagePath();

    static QString urlLauncher();

    static bool openUrlDetached(const QString& url, const QString& failureFile);
};

}
