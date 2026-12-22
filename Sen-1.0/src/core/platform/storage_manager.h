#pragma once

#include <QtQml/qqmlregistration.h>

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <functional>

namespace Sen::Core::Platform {

class StorageManager : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int avatarLimitMb READ avatarLimitMb WRITE setAvatarLimitMb NOTIFY settingsChanged FINAL)
    Q_PROPERTY(int maxAgeDays READ maxAgeDays WRITE setMaxAgeDays NOTIFY settingsChanged FINAL)

public:
    explicit StorageManager(QObject* parent = nullptr);

    int avatarLimitMb() const { return m_avatarLimitMb; }
    void setAvatarLimitMb(int mb);
    int maxAgeDays() const { return m_maxAgeDays; }
    void setMaxAgeDays(int days);

    Q_INVOKABLE void usage();
    Q_INVOKABLE void clear(const QString& key);
    Q_INVOKABLE bool openDownloadsFolder() const;
    Q_INVOKABLE qint64 prune();
    void pruneAsync();

    void setAvatarMemoryCleaner(std::function<void()> cleaner) { m_avatarMemoryCleaner = std::move(cleaner); }
    void cleanAvatarMemory() const { if (m_avatarMemoryCleaner) m_avatarMemoryCleaner(); }
    void setOfflineCleaner(std::function<qint64()> cleaner) { m_offlineCleaner = std::move(cleaner); }
    static void cleanTemporaryFiles();

    static QString directory(const QString& key);
    static qint64 pruneDirectory(const QString& dir, qint64 limitBytes, qint64 maxAgeMs);

signals:
    void settingsChanged();
    void usageChanged();
    void usageReady(const QVariantList& usage);
    void cleared(const QString& key, qint64 freed);

private:
    int m_avatarLimitMb{300};
    int m_maxAgeDays{31};
    QTimer m_daily;
    std::function<void()> m_avatarMemoryCleaner;
    std::function<qint64()> m_offlineCleaner;
};

}
