#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>

class QLocalServer;
class QLockFile;

namespace Sen::Core::Platform {

class SingleInstance : public QObject {
    Q_OBJECT
public:
    explicit SingleInstance(const QString& id, const QString& runtimeDir = QString(), QObject* parent = nullptr);
    ~SingleInstance() override;

    bool start(const QStringList& openUrls = {});
    void release();
    bool isPrimary() const { return m_primary; }

    static QString defaultId();
    QString serverName() const { return m_serverName; }

signals:
    void activationRequested(const QString& activationToken);
    void openRequested(const QString& url);

private:
    bool notifyPrimary(const QStringList& openUrls);
    void listen();

    QString m_serverName;
    QString m_lockPath;
    QString m_socketPath;
    std::unique_ptr<QLockFile> m_lock;
    QLocalServer* m_server{nullptr};
    bool m_primary{false};
};

}
