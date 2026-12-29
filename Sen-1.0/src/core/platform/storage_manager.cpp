#include "storage_manager.h"
#include "fs/file_utils.h"
#include "private_temp.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>

#include <unistd.h>

namespace Sen::Core::Platform {

namespace {

constexpr qint64 kMb = 1024 * 1024;
constexpr qint64 kGb = 1024 * kMb;
constexpr qint64 kDayMs = 24LL * 60 * 60 * 1000;
const QStringList kKeys = {"avatars", "voice", "sounds", "qmlcache", "videos", "downloads", "offline"};

struct DirStats {
    qint64 bytes{0};
    int files{0};
};

DirStats stats(const QString& dir) {
    DirStats s;
    if (dir.isEmpty()) return s;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        s.bytes += it.fileInfo().size();
        ++s.files;
    }
    return s;
}

QString offlineDbPath() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("offline.db"));
}

DirStats offlineStats() {
    DirStats s;
    const QString base = offlineDbPath();
    for (const char* suffix : {"", "-wal", "-shm"}) {
        const QFileInfo fi(base + QLatin1String(suffix));
        if (!fi.exists()) continue;
        s.bytes += fi.size();
        ++s.files;
    }
    return s;
}

QVariantList collectUsage() {
    QVariantList out;
    for (const QString& key : kKeys) {
        const bool offline = key == QLatin1String("offline");
        const QString path = offline ? offlineDbPath() : StorageManager::directory(key);
        const DirStats s = offline ? offlineStats() : stats(path);
        out.append(QVariantMap{{"key", key}, {"bytes", s.bytes}, {"files", s.files},
                               {"clearable", key != "downloads"}, {"path", path}});
    }
    return out;
}

qint64 clearDirectory(const QString& key) {
    const QString dir = StorageManager::directory(key);
    if (dir.isEmpty()) return 0;
    const qint64 before = stats(dir).bytes;
    QDir d(dir);
    for (const QFileInfo& fi : d.entryInfoList(QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
        if (fi.isDir()) QDir(fi.absoluteFilePath()).removeRecursively();
        else QFile::remove(fi.absoluteFilePath());
    }
    return before - stats(dir).bytes;
}

}

StorageManager::StorageManager(QObject* parent) : QObject(parent) {
    QSettings settings;
    m_avatarLimitMb = qBound(50, settings.value("storage/avatarLimitMb", 300).toInt(), 10240);
    m_maxAgeDays = qBound(1, settings.value("storage/maxAgeDays", 31).toInt(), 3650);
    QTimer::singleShot(30000, this, [this]() { pruneAsync(); });
    m_daily.setInterval(int(kDayMs));
    connect(&m_daily, &QTimer::timeout, this, [this]() { pruneAsync(); });
    m_daily.start();
}

void StorageManager::setAvatarLimitMb(int mb) {
    mb = qBound(50, mb, 10240);
    if (mb == m_avatarLimitMb) return;
    m_avatarLimitMb = mb;
    QSettings().setValue("storage/avatarLimitMb", mb);
    emit settingsChanged();
    pruneAsync();
}

void StorageManager::setMaxAgeDays(int days) {
    days = qBound(1, days, 3650);
    if (days == m_maxAgeDays) return;
    m_maxAgeDays = days;
    QSettings().setValue("storage/maxAgeDays", days);
    emit settingsChanged();
    pruneAsync();
}

QString StorageManager::directory(const QString& key) {
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (key == "avatars") return cache + "/avatars";
    if (key == "voice") return cache + "/voice";
    if (key == "sounds") return cache + "/sounds";
    if (key == "qmlcache") return cache + "/qmlcache";
    if (key == "videos") return cache + "/videos";
    if (key == "downloads") {
        const QString chosen = QSettings().value(QStringLiteral("settings/downloadDir")).toString();
        if (!chosen.isEmpty() && QFileInfo(chosen).isDir()) return chosen;
        return QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath("Sen");
    }
    return {};
}

void StorageManager::usage() {
    QPointer<StorageManager> self(this);
    QThreadPool::globalInstance()->start([self]() {
        const QVariantList result = collectUsage();
        QObject* app = QCoreApplication::instance();
        if (app && self) {
            QMetaObject::invokeMethod(app, [self, result]() {
                if (!self) return;
                qint64 dlBytes = 0;
                int dlFiles = 0;
                qint64 cBytes = 0;
                int cFiles = 0;
                QVariantList cItems;
                for (const QVariant& entry : result) {
                    const QVariantMap item = entry.toMap();
                    if (item.value(QStringLiteral("key")).toString() == QLatin1String("downloads")) {
                        dlBytes = item.value(QStringLiteral("bytes")).toLongLong();
                        dlFiles = item.value(QStringLiteral("files")).toInt();
                    } else if (item.value(QStringLiteral("clearable")).toBool()) {
                        cBytes += item.value(QStringLiteral("bytes")).toLongLong();
                        cFiles += item.value(QStringLiteral("files")).toInt();
                        cItems.append(item);
                    }
                }
                self->m_downloadsBytes = dlBytes;
                self->m_downloadsFiles = dlFiles;
                self->m_cacheTotalBytes = cBytes;
                self->m_cacheTotalFiles = cFiles;
                self->m_cacheItems = std::move(cItems);
                emit self->usageSummaryChanged();
                emit self->usageReady(result);
            }, Qt::QueuedConnection);
        }
    });
}

void StorageManager::clear(const QString& key) {
    if (key == "downloads" || !kKeys.contains(key)) {
        QMetaObject::invokeMethod(this, [this, key]() { emit cleared(key, 0); }, Qt::QueuedConnection);
        return;
    }
    if (key == "offline") {
        // shortcut: offline clear is serialized on the UI thread because its
        // SQLite connection and message models are thread-affine; move to a
        // worker-owned connection if VACUUM starts stalling large databases.
        QMetaObject::invokeMethod(this, [this]() {
            const qint64 freed = m_offlineCleaner ? m_offlineCleaner() : 0;
            emit cleared(QStringLiteral("offline"), freed);
            emit usageChanged();
        }, Qt::QueuedConnection);
        return;
    }
    QPointer<StorageManager> self(this);
    QThreadPool::globalInstance()->start([self, key]() {
        const qint64 freed = clearDirectory(key);
        QObject* app = QCoreApplication::instance();
        if (!app || !self) return;
        QMetaObject::invokeMethod(app, [self, key, freed]() {
            if (!self) return;
            if (key == QLatin1String("avatars") && self->m_avatarMemoryCleaner) self->m_avatarMemoryCleaner();
            emit self->cleared(key, freed);
            emit self->usageChanged();
        }, Qt::QueuedConnection);
    });
}

void StorageManager::clearAllCaches() {
    qint64 offlineFreed = 0;
    if (m_offlineCleaner) offlineFreed = m_offlineCleaner();
    QPointer<StorageManager> self(this);
    QThreadPool::globalInstance()->start([self, offlineFreed]() {
        Q_UNUSED(offlineFreed);
        for (const QString& key : kKeys) {
            if (key == QLatin1String("downloads") || key == QLatin1String("offline")) continue;
            clearDirectory(key);
        }
        QObject* app = QCoreApplication::instance();
        if (app && self) {
            QMetaObject::invokeMethod(app, [self]() {
                if (!self) return;
                if (self->m_avatarMemoryCleaner) self->m_avatarMemoryCleaner();
                emit self->usageChanged();
            }, Qt::QueuedConnection);
        }
    });
}

QString StorageManager::formatBytes(qint64 bytes) const {
    if (bytes >= 1073741824LL) return QString::number(double(bytes) / 1073741824.0, 'f', 1) + QStringLiteral(" GB");
    if (bytes >= 1048576LL) return QString::number(double(bytes) / 1048576.0, 'f', 1) + QStringLiteral(" MB");
    if (bytes >= 1024LL) return QString::number(qRound(double(bytes) / 1024.0)) + QStringLiteral(" KB");
    return QString::number(qMax(qint64(0), bytes)) + QStringLiteral(" B");
}

bool StorageManager::openDownloadsFolder() const {
    const QString dir = directory("downloads");
    QDir().mkpath(dir);
    return Fs::FileUtils::openLocalPath(dir);
}

qint64 StorageManager::pruneDirectory(const QString& dir, qint64 limitBytes, qint64 maxAgeMs) {
    if (dir.isEmpty()) return 0;
    struct Entry {
        QString path;
        qint64 size;
        qint64 mtime;
    };
    QList<Entry> entries;
    qint64 total = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        entries.append({fi.absoluteFilePath(), fi.size(), fi.lastModified().toMSecsSinceEpoch()});
        total += fi.size();
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.mtime < b.mtime; });
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    qint64 freed = 0;
    for (const Entry& e : std::as_const(entries)) {
        const bool tooOld = maxAgeMs > 0 && now - e.mtime > maxAgeMs;
        const bool overLimit = limitBytes >= 0 && total > limitBytes;
        if (!tooOld && !overLimit) break;
        if (QFile::remove(e.path)) {
            total -= e.size;
            freed += e.size;
            // A pruned video takes its same-base thumbnail with it.
            static const QStringList kVideoExts{QStringLiteral(".mp4"), QStringLiteral(".mov"),
                                                QStringLiteral(".webm"), QStringLiteral(".mkv"),
                                                QStringLiteral(".m4v"), QStringLiteral(".avi")};
            const QFileInfo info(e.path);
            if (kVideoExts.contains(info.suffix().prepend(QLatin1Char('.')).toLower())) {
                QString base = info.completeBaseName();
                const int pitch = base.indexOf(QStringLiteral("-pitch-"));
                if (pitch > 0) base.truncate(pitch);
                for (const QString& ext : {QStringLiteral(".jpg"), QStringLiteral(".jpeg"),
                                           QStringLiteral(".png"), QStringLiteral(".webp")}) {
                    const QString thumb = info.dir().filePath(base + ext);
                    QFileInfo thumbInfo(thumb);
                    const qint64 thumbSize = thumbInfo.size();
                    if (thumbInfo.exists() && thumbInfo.absoluteFilePath() != info.absoluteFilePath()
                        && QFile::remove(thumb))
                        freed += thumbSize;
                }
            }
        }
    }
    return freed;
}

void StorageManager::pruneAsync() {
    const int limitMb = m_avatarLimitMb;
    const int maxAgeDays = m_maxAgeDays;
    QPointer<StorageManager> self(this);
    QThreadPool::globalInstance()->start([self, limitMb, maxAgeDays]() {
        cleanTemporaryFiles();
        qint64 freed = pruneDirectory(directory("avatars"), qint64(limitMb) * kMb, qint64(maxAgeDays) * kDayMs);
        freed += pruneDirectory(directory("voice"), -1, kDayMs);
        freed += pruneDirectory(directory("videos"), 2 * kGb, qint64(maxAgeDays) * kDayMs);
        QObject* app = QCoreApplication::instance();
        if (freed > 0 && app && self) {
            QMetaObject::invokeMethod(app, [self]() {
                if (self) emit self->usageChanged();
            }, Qt::QueuedConnection);
        }
    });
}

void StorageManager::cleanTemporaryFiles() {
    const uint selfUid = uint(::getuid());
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    constexpr qint64 kMaxAgeMs = 15 * 60 * 1000;
    constexpr qint64 kDayMaxAgeMs = 24 * 60 * 60 * 1000;
    const QStringList shortFilters = {"sen_print_*", "sen_screen_*", "chatplus-vthumb-*",
                                      "chatplus-vthumb_*", "chatplus-gif_*"};
    const QStringList draftFilters = {"sen_paste_*", "sen_annotated_*", "sen_shot_*"};

    auto stale = [&](const QFileInfo& fi, qint64 maxAgeMs) {
        return fi.ownerId() == selfUid && now - fi.lastModified().toMSecsSinceEpoch() > maxAgeMs;
    };
    auto cleanDir = [&](const QString& path) {
        if (path.isEmpty()) return;
        QDir dir(path);
        auto removeStale = [&](const QStringList& filters, qint64 maxAgeMs) {
            const QFileInfoList list = dir.entryInfoList(filters, QDir::Files | QDir::NoSymLinks);
            for (const QFileInfo& fi : list) {
                if (stale(fi, maxAgeMs)) QFile::remove(fi.absoluteFilePath());
            }
        };
        removeStale(shortFilters, kMaxAgeMs);
        removeStale(draftFilters, kDayMaxAgeMs);
    };

    cleanDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
    const QString privateDir = privateTempDir();
    if (privateDir != QStandardPaths::writableLocation(QStandardPaths::TempLocation)) cleanDir(privateDir);

    const QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (tempDir.isEmpty()) return;
    QDir dir(tempDir);
    const QFileInfoList dirs = dir.entryInfoList({QStringLiteral("sen_fwd_*")},
                                                 QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo& fi : dirs) {
        if (stale(fi, kMaxAgeMs)) QDir(fi.absoluteFilePath()).removeRecursively();
    }
}

}
