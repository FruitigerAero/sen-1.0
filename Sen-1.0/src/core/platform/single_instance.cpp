#include "single_instance.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QUrl>

#include <memory>

#include <unistd.h>

namespace Sen::Core::Platform {

namespace {

constexpr int kConnectTimeoutMs = 1500;
constexpr int kMaxOpenUrls = 8;
constexpr qint64 kMaxLineBytes = 8192;

}

SingleInstance::SingleInstance(const QString& id, const QString& runtimeDir, QObject* parent) : QObject(parent) {
    const QByteArray hash = QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    m_serverName = QStringLiteral("sen-%1-%2").arg(getuid()).arg(QString::fromLatin1(hash));
    QString dir = runtimeDir;
    if (dir.isEmpty()) dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) dir = QDir::tempPath();
    m_lockPath = dir + QLatin1Char('/') + m_serverName + QStringLiteral(".lock");
    m_socketPath = dir + QLatin1Char('/') + m_serverName + QStringLiteral(".sock");
}

SingleInstance::~SingleInstance() { release(); }

QString SingleInstance::defaultId() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

bool SingleInstance::start(const QStringList& openUrls) {
    m_lock = std::make_unique<QLockFile>(m_lockPath);
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        if (notifyPrimary(openUrls)) {
            m_lock.reset();
            return false;
        }
        m_lock->removeStaleLockFile();
        if (!m_lock->tryLock(0)) {
            m_lock.reset();
            return false;
        }
    }
    m_primary = true;
    listen();
    return true;
}

void SingleInstance::release() {
    if (m_server) {
        m_server->close();
        delete m_server;
        m_server = nullptr;
    }
    if (m_lock) {
        m_lock->unlock();
        m_lock.reset();
    }
    m_primary = false;
}

bool SingleInstance::notifyPrimary(const QStringList& openUrls) {
    QLocalSocket socket;
    socket.connectToServer(m_socketPath);
    if (!socket.waitForConnected(kConnectTimeoutMs)) return false;
    const QByteArray token = qgetenv("XDG_ACTIVATION_TOKEN");
    QByteArray payload = "activate " + token + '\n';
    for (const QString& url : openUrls.mid(0, kMaxOpenUrls)) {
        const QByteArray encoded = QUrl::toPercentEncoding(url);
        if (!encoded.isEmpty() && encoded.size() < kMaxLineBytes) payload += "open " + encoded + '\n';
    }
    payload += "end\n";
    socket.write(payload);
    socket.flush();
    socket.waitForBytesWritten(kConnectTimeoutMs);
    socket.waitForReadyRead(kConnectTimeoutMs);
    socket.disconnectFromServer();
    return true;
}

void SingleInstance::listen() {
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server->listen(m_socketPath)) {
        QLocalServer::removeServer(m_socketPath);
        m_server->listen(m_socketPath);
    }
    connect(m_server, &QLocalServer::newConnection, this, [this]() {
        while (QLocalSocket* client = m_server->nextPendingConnection()) {
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
            auto opened = std::make_shared<int>(0);
            connect(client, &QLocalSocket::readyRead, client, [this, client, opened]() {
                while (client->canReadLine()) {
                    const QByteArray line = client->readLine(kMaxLineBytes).trimmed();
                    if (line == "activate" || line.startsWith("activate ")) {
                        emit activationRequested(QString::fromUtf8(line.mid(9)));
                    } else if (line.startsWith("open ") && *opened < kMaxOpenUrls) {
                        ++*opened;
                        const QString url = QUrl::fromPercentEncoding(line.mid(5));
                        if (!url.isEmpty()) emit openRequested(url);
                    } else if (line == "end") {
                        client->write("ok\n");
                        client->flush();
                    }
                }
                if (client->bytesAvailable() > kMaxLineBytes) client->abort();
            });
        }
    });
}

}
