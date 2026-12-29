#include "file_utils.h"

#include <QCoreApplication>

#include <sys/statvfs.h>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

namespace Sen::Core::Fs {

DiskUsage FileUtils::getDiskUsage(const QString& path) {
    DiskUsage usage;
    struct statvfs stat;
    QByteArray cPath = QFile::encodeName(path.isEmpty() ? "/" : path);

    if (statvfs(cPath.constData(), &stat) == 0) {
        double factor = (stat.f_frsize > 0) ? static_cast<double>(stat.f_frsize) : static_cast<double>(stat.f_bsize);
        usage.available = static_cast<double>(stat.f_bavail) * factor;
        usage.free = static_cast<double>(stat.f_bfree) * factor;
        usage.total = static_cast<double>(stat.f_blocks) * factor;
    }
    return usage;
}

DirectorySizeResult FileUtils::getDirectorySize(const QString& path) {
    DirectorySizeResult result;
    result.path = path;

    QElapsedTimer timer;
    timer.start();

    QDir dir(path);
    if (!dir.exists()) {
        result.durationMs = timer.elapsed();
        return result;
    }

    QDirIterator it(path, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::NoSymLinks,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        QFileInfo info = it.fileInfo();
        if (info.isDir()) {
            result.dirCount += 1.0;
        } else {
            result.fileCount += 1.0;
            result.totalSize += static_cast<double>(info.size());
        }
    }

    result.durationMs = static_cast<double>(timer.elapsed());
    return result;
}

bool FileUtils::sandboxed() {
    return qEnvironmentVariableIsSet("FLATPAK_ID") || qEnvironmentVariableIsSet("SNAP");
}

QProcessEnvironment FileUtils::launchEnvironment(const QProcessEnvironment& env) {
    QProcessEnvironment out = env;
    const QString appDir = env.value(QStringLiteral("APPDIR"));
    const auto isPrivate = [&appDir](const QString& entry) {
        if (entry.isEmpty()) return true;
        if (!appDir.isEmpty() && (entry == appDir || entry.startsWith(appDir + QLatin1Char('/')))) return true;
        return entry.contains(QLatin1String("/qt6-fallback")) || entry.contains(QLatin1String("/sen/qt6"))
               || entry.contains(QLatin1String("/sen/fallback")) || entry.contains(QLatin1String("/xkb-fallback"))
               || entry.startsWith(QLatin1String("/opt/qt6"));
    };
    const auto filterList = [&](const QString& key) {
        if (!out.contains(key)) return;
        QStringList kept;
        for (const QString& entry : out.value(key).split(QLatin1Char(':'))) {
            if (!isPrivate(entry)) kept << entry;
        }
        if (kept.isEmpty()) out.remove(key);
        else out.insert(key, kept.join(QLatin1Char(':')));
    };
    filterList(QStringLiteral("LD_LIBRARY_PATH"));
    filterList(QStringLiteral("PATH"));
    filterList(QStringLiteral("XDG_DATA_DIRS"));
    for (const char* key : {"QT_PLUGIN_PATH", "QML_IMPORT_PATH", "QML2_IMPORT_PATH", "SEN_BUNDLED_QT",
                            "GLIBC_TUNABLES", "QT_QPA_PLATFORMTHEME", "APPDIR", "APPIMAGE", "ARGV0", "OWD",
                            "XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID", "ZCALL_TOKEN", "ZCALL_UI_TOKEN"}) {
        out.remove(QString::fromLatin1(key));
    }
    if (!out.contains(QStringLiteral("PATH"))) out.insert(QStringLiteral("PATH"), QStringLiteral("/usr/local/bin:/usr/bin:/bin"));
    return out;
}

QString FileUtils::trustedAppImagePath() {
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    const QString appDir = qEnvironmentVariable("APPDIR");
    if (appImage.trimmed().isEmpty() || appDir.trimmed().isEmpty()) return {};
    const QString exe = QCoreApplication::applicationFilePath();
    return exe.startsWith(QDir::cleanPath(appDir) + QLatin1Char('/')) ? appImage : QString();
}

QString FileUtils::urlLauncher() {
    const QString xdgOpen = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
    if (!xdgOpen.isEmpty()) return QLatin1Char('"') + xdgOpen + QStringLiteral("\" \"$1\"");
    const QString gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
    if (!gio.isEmpty()) return QLatin1Char('"') + gio + QStringLiteral("\" open \"$1\"");
    return QString();
}

bool FileUtils::openUrlDetached(const QString& url, const QString& failureFile) {
    if (url.isEmpty()) return false;
    const QString launcher = urlLauncher();
    const QString sh = QStandardPaths::findExecutable(QStringLiteral("sh"));
    if (launcher.isEmpty() || sh.isEmpty()) return false;
    QString script = launcher;
    if (!failureFile.isEmpty()) script += QStringLiteral(" || echo $? > \"$2\"");
    QProcess proc;
    proc.setProgram(sh);
    proc.setArguments({QStringLiteral("-c"), script, QStringLiteral("sen-open"), url, failureFile});
    proc.setProcessEnvironment(launchEnvironment(QProcessEnvironment::systemEnvironment()));
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    return proc.startDetached();
}

bool FileUtils::openLocalPath(const QString& path) {
    if (path.isEmpty()) return false;
    if (!sandboxed()) {
        const QString xdgOpen = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
        if (!xdgOpen.isEmpty()) {
            QProcess proc;
            proc.setProgram(xdgOpen);
            proc.setArguments({path});
            proc.setProcessEnvironment(launchEnvironment(QProcessEnvironment::systemEnvironment()));
            proc.setStandardInputFile(QProcess::nullDevice());
            proc.setStandardOutputFile(QProcess::nullDevice());
            proc.setStandardErrorFile(QProcess::nullDevice());
            if (proc.startDetached()) return true;
        }
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

}
