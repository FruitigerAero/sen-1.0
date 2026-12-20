#include "private_temp.h"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QTemporaryDir>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace Sen::Core::Platform {

namespace {

constexpr auto kOwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
constexpr auto kOtherAccess = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
                              | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;

bool isPrivateRuntimeDir(const QFileInfo& info) {
    if (!info.isDir() || info.isSymLink()) return false;
    if ((info.permissions() & (kOwnerOnly | kOtherAccess)) != kOwnerOnly) return false;
#ifdef Q_OS_UNIX
    if (info.ownerId() != quint64(::getuid())) return false;
#endif
    return true;
}

}

QString privateTempDir() {
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtime.isEmpty()) {
        const QFileInfo info(runtime);
        if (isPrivateRuntimeDir(info)) return info.absoluteFilePath();
    }
    static const QTemporaryDir fallback(QDir::tempPath() + QStringLiteral("/sen-private-XXXXXX"));
    if (!fallback.isValid()) return {};
    QFile::setPermissions(fallback.path(), kOwnerOnly);
    return fallback.path();
}

QString privateTempFilePath(const QString& prefix, const QString& suffix) {
    const QString dir = privateTempDir();
    if (dir.isEmpty()) return {};
    const QString random = QString::number(QRandomGenerator::global()->generate64(), 16)
                           + QString::number(QRandomGenerator::global()->generate64(), 16);
    return QDir(dir).filePath(prefix + QLatin1Char('_') + random + suffix);
}

bool isPrivateTempPath(const QString& path) {
    const QFileInfo info(path);
    if (!info.isAbsolute()) return false;
    const QString dir = privateTempDir();
    if (dir.isEmpty() || info.absolutePath() != QDir(dir).absolutePath()) return false;
    const QString name = info.fileName();
    return name.startsWith(QLatin1String("sen_shot_"))
           || name.startsWith(QLatin1String("sen_paste_"))
           || name.startsWith(QLatin1String("sen_print_"))
           || name.startsWith(QLatin1String("sen_screen_"))
           || name.startsWith(QLatin1String("chatplus-gif_"))
           || name.startsWith(QLatin1String("chatplus-gif-"))
           || name.startsWith(QLatin1String("chatplus-vthumb_"))
           || name.startsWith(QLatin1String("chatplus-vthumb-"));
}

}
