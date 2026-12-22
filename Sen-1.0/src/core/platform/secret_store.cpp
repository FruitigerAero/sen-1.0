#include "secret_store.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDeadlineTimer>
#include <QHash>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QScopeGuard>
#include <QThreadPool>
#include <QTimer>
#include <QVariant>
#include <QVariantMap>

#include <memory>

namespace Sen::Core::Platform {

namespace {

constexpr auto kApplication = "Sen";
const QString kKWalletFolder = QStringLiteral("Sen");

#ifdef SEN_TESTING
QMutex g_hookMutex;
SecretStore::ReadHook g_readHook;
SecretStore::WriteHook g_writeHook;
SecretStore::DeleteHook g_deleteHook;

SecretStore::ReadHook readHookCopy() {
    QMutexLocker lock(&g_hookMutex);
    return g_readHook;
}

SecretStore::WriteHook writeHookCopy() {
    QMutexLocker lock(&g_hookMutex);
    return g_writeHook;
}

bool hasReadHook() {
    QMutexLocker lock(&g_hookMutex);
    return static_cast<bool>(g_readHook);
}

bool hasWriteHook() {
    QMutexLocker lock(&g_hookMutex);
    return static_cast<bool>(g_writeHook);
}

SecretStore::DeleteHook deleteHookCopy() {
    QMutexLocker lock(&g_hookMutex);
    return g_deleteHook;
}

bool hasDeleteHook() {
    QMutexLocker lock(&g_hookMutex);
    return static_cast<bool>(g_deleteHook);
}
#endif

QMutex g_cacheMutex;
QHash<QString, SecretStore::ReadResult> g_cache;

QString cacheKey(const QString& account, const QString& purpose) {
    return account + QChar(0x1f) + purpose;
}

bool cachedRead(const QString& account, const QString& purpose, SecretStore::ReadResult* out) {
    QMutexLocker lock(&g_cacheMutex);
    const auto it = g_cache.constFind(cacheKey(account, purpose));
    if (it == g_cache.cend()) return false;
    if (out) *out = it.value();
    return true;
}

void cacheReadResult(const QString& account, const QString& purpose,
                     const SecretStore::ReadResult& result) {
    // Only a positive hit may be cached: a transient Missing would make the
    // caller replace a key that the keyring still holds.
    if (result.status != SecretStore::ReadStatus::Found) return;
    QMutexLocker lock(&g_cacheMutex);
    g_cache.insert(cacheKey(account, purpose), result);
}

void evictCache(const QString& account, const QString& purpose) {
    QMutexLocker lock(&g_cacheMutex);
    g_cache.remove(cacheKey(account, purpose));
}

void cacheWrittenValue(const QString& account, const QString& purpose, const QByteArray& value) {
    QMutexLocker lock(&g_cacheMutex);
    g_cache.insert(cacheKey(account, purpose),
                   SecretStore::ReadResult{SecretStore::ReadStatus::Found, value});
}

int remainingMs(const QDeadlineTimer& deadline) {
    const qint64 ms = deadline.remainingTime();
    return ms > 0 ? int(qMin<qint64>(ms, 0x7fffffff)) : 0;
}

bool applyTimeout(QDBusInterface& iface, const QDeadlineTimer& deadline) {
    const int ms = remainingMs(deadline);
    if (ms <= 0) return false;
    iface.setTimeout(ms);
    return true;
}

enum class ServicePresence { Absent, Present, Unknown };

ServicePresence servicePresence(const QDBusConnection& bus, const QString& service,
                                const QDeadlineTimer& deadline) {
    if (!bus.isConnected()) return ServicePresence::Absent;
    int ms = remainingMs(deadline);
    if (ms <= 0) return ServicePresence::Unknown;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameHasOwner"));
    msg << service;
    const QDBusMessage reply = bus.call(msg, QDBus::Block, ms);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return ServicePresence::Unknown;
    }
    if (reply.arguments().at(0).toBool()) return ServicePresence::Present;
    // A daemon that is installed but not started yet is activatable, not missing.
    ms = remainingMs(deadline);
    if (ms <= 0) return ServicePresence::Unknown;
    const QDBusMessage activatableMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ListActivatableNames"));
    const QDBusMessage activatableReply = bus.call(activatableMsg, QDBus::Block, ms);
    if (activatableReply.type() != QDBusMessage::ReplyMessage || activatableReply.arguments().isEmpty()) {
        return ServicePresence::Unknown;
    }
    return activatableReply.arguments().at(0).toStringList().contains(service)
               ? ServicePresence::Present
               : ServicePresence::Absent;
}

QMap<QString, QString> secretAttributes(const QString& account, const QString& purpose) {
    return {{QStringLiteral("application"), QString::fromLatin1(kApplication)},
            {QStringLiteral("purpose"), purpose},
            {QStringLiteral("account"), account}};
}

SecretStore::ReadResult decodeHexSecret(const QByteArray& hex) {
    const QByteArray raw = QByteArray::fromHex(hex.trimmed());
    if (raw.isEmpty()) return {SecretStore::ReadStatus::Unavailable, {}};
    return {SecretStore::ReadStatus::Found, raw};
}

SecretStore::ReadResult secretServiceRead(const QDBusConnection& bus, const QString& account,
                                          const QString& purpose, const QDeadlineTimer& deadline) {
    qDBusRegisterMetaType<QMap<QString, QString>>();
    qDBusRegisterMetaType<QList<QDBusObjectPath>>();
    const QString service = QStringLiteral("org.freedesktop.secrets");
    QDBusInterface secrets(service, QStringLiteral("/org/freedesktop/secrets"),
                           QStringLiteral("org.freedesktop.Secret.Service"), bus);
    if (!applyTimeout(secrets, deadline)) return {};
    const QDBusMessage opened = secrets.call(QStringLiteral("OpenSession"), QStringLiteral("plain"),
                                             QVariant::fromValue(QDBusVariant(QString())));
    if (opened.type() != QDBusMessage::ReplyMessage || opened.arguments().size() < 2) return {};
    const QDBusObjectPath session = qdbus_cast<QDBusObjectPath>(opened.arguments().at(1));
    auto closeSession = qScopeGuard([&]() {
        if (!session.path().isEmpty() && session.path() != QLatin1String("/")) {
            QDBusInterface(service, session.path(), QStringLiteral("org.freedesktop.Secret.Session"), bus)
                .call(QDBus::NoBlock, QStringLiteral("Close"));
        }
    });

    if (!applyTimeout(secrets, deadline)) return {};
    const QMap<QString, QString> attributes = secretAttributes(account, purpose);
    const QDBusMessage found = secrets.call(QStringLiteral("SearchItems"), QVariant::fromValue(attributes));
    if (found.type() != QDBusMessage::ReplyMessage || found.arguments().isEmpty()) return {};

    QList<QDBusObjectPath> items = qdbus_cast<QList<QDBusObjectPath>>(found.arguments().at(0));
    const QList<QDBusObjectPath> locked = found.arguments().size() >= 2
        ? qdbus_cast<QList<QDBusObjectPath>>(found.arguments().at(1))
        : QList<QDBusObjectPath>{};
    if (items.isEmpty() && locked.isEmpty()) return {SecretStore::ReadStatus::Missing, {}};

    if (!locked.isEmpty()) {
        if (!applyTimeout(secrets, deadline)) return {};
        const QDBusMessage unlockedReply = secrets.call(QStringLiteral("Unlock"), QVariant::fromValue(locked));
        if (unlockedReply.type() != QDBusMessage::ReplyMessage || unlockedReply.arguments().size() < 2) {
            return {};
        }
        const QList<QDBusObjectPath> nowUnlocked =
            qdbus_cast<QList<QDBusObjectPath>>(unlockedReply.arguments().at(0));
        const QDBusObjectPath prompt = qdbus_cast<QDBusObjectPath>(unlockedReply.arguments().at(1));
        if (!prompt.path().isEmpty() && prompt.path() != QLatin1String("/")) return {};
        items += nowUnlocked;
        if (items.isEmpty()) return {};
    }

    for (const QDBusObjectPath& item : items) {
        if (!applyTimeout(secrets, deadline)) break;
        QDBusInterface entry(service, item.path(), QStringLiteral("org.freedesktop.Secret.Item"), bus);
        if (!applyTimeout(entry, deadline)) break;
        const QDBusMessage reply = entry.call(QStringLiteral("GetSecret"), QVariant::fromValue(session));
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) continue;
        const QDBusArgument arg = reply.arguments().at(0).value<QDBusArgument>();
        QDBusObjectPath owner;
        QByteArray parameters;
        QByteArray secretValue;
        QString contentType;
        arg.beginStructure();
        arg >> owner >> parameters >> secretValue >> contentType;
        arg.endStructure();
        if (!secretValue.isEmpty()) {
            const auto decoded = decodeHexSecret(secretValue);
            if (decoded.status == SecretStore::ReadStatus::Found) return decoded;
        }
    }
    return {};
}

bool secretServiceWrite(const QDBusConnection& bus, const QString& account, const QByteArray& hex,
                        const QString& purpose, const QDeadlineTimer& deadline) {
    qDBusRegisterMetaType<QMap<QString, QString>>();
    const QString service = QStringLiteral("org.freedesktop.secrets");
    QDBusInterface secrets(service, QStringLiteral("/org/freedesktop/secrets"),
                           QStringLiteral("org.freedesktop.Secret.Service"), bus);
    if (!applyTimeout(secrets, deadline)) return false;
    const QDBusMessage opened = secrets.call(QStringLiteral("OpenSession"), QStringLiteral("plain"),
                                             QVariant::fromValue(QDBusVariant(QString())));
    if (opened.type() != QDBusMessage::ReplyMessage || opened.arguments().size() < 2) return false;
    const QDBusObjectPath session = qdbus_cast<QDBusObjectPath>(opened.arguments().at(1));
    auto closeSession = qScopeGuard([&]() {
        if (!session.path().isEmpty() && session.path() != QLatin1String("/")) {
            QDBusInterface(service, session.path(), QStringLiteral("org.freedesktop.Secret.Session"), bus)
                .call(QDBus::NoBlock, QStringLiteral("Close"));
        }
    });

    QString collectionPath = QStringLiteral("/org/freedesktop/secrets/aliases/default");
    if (!applyTimeout(secrets, deadline)) return false;
    const QDBusMessage aliasReply = secrets.call(QStringLiteral("ReadAlias"), QStringLiteral("default"));
    if (aliasReply.type() == QDBusMessage::ReplyMessage && !aliasReply.arguments().isEmpty()) {
        const QDBusObjectPath alias = qdbus_cast<QDBusObjectPath>(aliasReply.arguments().at(0));
        if (!alias.path().isEmpty() && alias.path() != QLatin1String("/")) collectionPath = alias.path();
    }
    QDBusInterface collection(service, collectionPath, QStringLiteral("org.freedesktop.Secret.Collection"), bus);
    if (!applyTimeout(collection, deadline)) return false;
    QVariantMap properties;
    properties.insert(QStringLiteral("org.freedesktop.Secret.Item.Label"), QStringLiteral("Sen secret"));
    properties.insert(QStringLiteral("org.freedesktop.Secret.Item.Attributes"),
                      QVariant::fromValue(secretAttributes(account, purpose)));
    QDBusArgument secret;
    secret.beginStructure();
    secret << session << QByteArray() << hex << QStringLiteral("text/plain");
    secret.endStructure();
    const QDBusMessage created = collection.call(QStringLiteral("CreateItem"),
                                                 QVariant::fromValue(properties), QVariant::fromValue(secret), true);
    bool ok = created.type() == QDBusMessage::ReplyMessage && !created.arguments().isEmpty();
    if (ok && created.arguments().size() >= 2) {
        const QDBusObjectPath prompt = qdbus_cast<QDBusObjectPath>(created.arguments().at(1));
        if (!prompt.path().isEmpty() && prompt.path() != QLatin1String("/")) ok = false;
    }
    return ok;
}

SecretStore::ReadResult kwalletRead(const QDBusConnection& bus, const QString& service,
                                    const QString& path, const QString& account, const QString& purpose,
                                    const QDeadlineTimer& deadline) {
    const QString appId = QString::fromLatin1(kApplication);
    QDBusInterface wallet(service, path, QStringLiteral("org.kde.KWallet"), bus);
    if (!applyTimeout(wallet, deadline)) return {};
    const QDBusMessage nameReply = wallet.call(QStringLiteral("networkWallet"));
    if (nameReply.type() != QDBusMessage::ReplyMessage || nameReply.arguments().isEmpty()) return {};
    const QString walletName = nameReply.arguments().at(0).toString();
    if (!applyTimeout(wallet, deadline)) return {};
    const QDBusMessage openReply = wallet.call(QStringLiteral("open"),
                                               walletName.isEmpty() ? QStringLiteral("kdewallet") : walletName,
                                               qlonglong(0), appId);
    if (openReply.type() != QDBusMessage::ReplyMessage || openReply.arguments().isEmpty()) return {};
    bool ok = false;
    const int handle = openReply.arguments().at(0).toInt(&ok);
    if (!ok || handle < 0) return {};
    auto closeWallet = qScopeGuard([&]() {
        wallet.call(QDBus::NoBlock, QStringLiteral("close"), handle, false, appId);
    });
    if (!applyTimeout(wallet, deadline)) return {};
    const QDBusMessage passwordReply = wallet.call(QStringLiteral("readPassword"), handle, kKWalletFolder,
                                                    purpose + QLatin1Char('/') + account, appId);
    if (passwordReply.type() != QDBusMessage::ReplyMessage || passwordReply.arguments().isEmpty()) return {};
    const QString password = passwordReply.arguments().at(0).toString();
    if (password.isEmpty()) return {SecretStore::ReadStatus::Missing, {}};
    return decodeHexSecret(password.toUtf8());
}

bool kwalletWrite(const QDBusConnection& bus, const QString& service, const QString& path,
                  const QString& account, const QByteArray& hex, const QString& purpose,
                  const QDeadlineTimer& deadline) {
    const QString appId = QString::fromLatin1(kApplication);
    QDBusInterface wallet(service, path, QStringLiteral("org.kde.KWallet"), bus);
    if (!applyTimeout(wallet, deadline)) return false;
    const QDBusMessage nameReply = wallet.call(QStringLiteral("networkWallet"));
    if (nameReply.type() != QDBusMessage::ReplyMessage || nameReply.arguments().isEmpty()) return false;
    const QString walletName = nameReply.arguments().at(0).toString();
    if (!applyTimeout(wallet, deadline)) return false;
    const QDBusMessage openReply = wallet.call(QStringLiteral("open"),
                                               walletName.isEmpty() ? QStringLiteral("kdewallet") : walletName,
                                               qlonglong(0), appId);
    if (openReply.type() != QDBusMessage::ReplyMessage || openReply.arguments().isEmpty()) return false;
    bool ok = false;
    const int handle = openReply.arguments().at(0).toInt(&ok);
    if (!ok || handle < 0) return false;
    auto closeWallet = qScopeGuard([&]() {
        wallet.call(QDBus::NoBlock, QStringLiteral("close"), handle, false, appId);
    });
    if (!applyTimeout(wallet, deadline)) return false;
    const QDBusMessage hasFolder = wallet.call(QStringLiteral("hasFolder"), handle, kKWalletFolder, appId);
    if (hasFolder.type() != QDBusMessage::ReplyMessage || hasFolder.arguments().isEmpty()) return false;
    if (!hasFolder.arguments().at(0).toBool()) {
        if (!applyTimeout(wallet, deadline)) return false;
        const QDBusMessage created = wallet.call(QStringLiteral("createFolder"), handle, kKWalletFolder, appId);
        if (created.type() != QDBusMessage::ReplyMessage) return false;
    }
    if (!applyTimeout(wallet, deadline)) return false;
    const QDBusMessage wrote = wallet.call(QStringLiteral("writePassword"), handle, kKWalletFolder,
                                           purpose + QLatin1Char('/') + account,
                                           QString::fromLatin1(hex), appId);
    if (wrote.type() != QDBusMessage::ReplyMessage || wrote.arguments().isEmpty()) return false;
    return wrote.arguments().at(0).toInt() == 0;
}

bool secretServiceDelete(const QDBusConnection& bus, const QString& account, const QString& purpose,
                         const QDeadlineTimer& deadline) {
    qDBusRegisterMetaType<QMap<QString, QString>>();
    qDBusRegisterMetaType<QList<QDBusObjectPath>>();
    const QString service = QStringLiteral("org.freedesktop.secrets");
    QDBusInterface secrets(service, QStringLiteral("/org/freedesktop/secrets"),
                           QStringLiteral("org.freedesktop.Secret.Service"), bus);
    if (!applyTimeout(secrets, deadline)) return false;
    const QMap<QString, QString> attributes = secretAttributes(account, purpose);
    const QDBusMessage found = secrets.call(QStringLiteral("SearchItems"), QVariant::fromValue(attributes));
    if (found.type() != QDBusMessage::ReplyMessage || found.arguments().isEmpty()) return false;

    QList<QDBusObjectPath> items = qdbus_cast<QList<QDBusObjectPath>>(found.arguments().at(0));
    const QList<QDBusObjectPath> locked = found.arguments().size() >= 2
        ? qdbus_cast<QList<QDBusObjectPath>>(found.arguments().at(1))
        : QList<QDBusObjectPath>{};
    if (items.isEmpty() && locked.isEmpty()) return true;

    if (!locked.isEmpty()) {
        if (!applyTimeout(secrets, deadline)) return false;
        const QDBusMessage unlockedReply = secrets.call(QStringLiteral("Unlock"), QVariant::fromValue(locked));
        if (unlockedReply.type() != QDBusMessage::ReplyMessage || unlockedReply.arguments().size() < 2) {
            return false;
        }
        const QList<QDBusObjectPath> nowUnlocked =
            qdbus_cast<QList<QDBusObjectPath>>(unlockedReply.arguments().at(0));
        const QDBusObjectPath prompt = qdbus_cast<QDBusObjectPath>(unlockedReply.arguments().at(1));
        if (!prompt.path().isEmpty() && prompt.path() != QLatin1String("/")) return false;
        items += nowUnlocked;
        if (items.isEmpty()) return false;
    }

    for (const QDBusObjectPath& item : items) {
        if (!applyTimeout(secrets, deadline)) return false;
        QDBusInterface entry(service, item.path(), QStringLiteral("org.freedesktop.Secret.Item"), bus);
        if (!applyTimeout(entry, deadline)) return false;
        const QDBusMessage reply = entry.call(QStringLiteral("Delete"));
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()
            || !reply.arguments().at(0).toBool()) {
            return false;
        }
    }
    return true;
}

bool kwalletDelete(const QDBusConnection& bus, const QString& service, const QString& path,
                   const QString& account, const QString& purpose, const QDeadlineTimer& deadline) {
    const QString appId = QString::fromLatin1(kApplication);
    QDBusInterface wallet(service, path, QStringLiteral("org.kde.KWallet"), bus);
    if (!applyTimeout(wallet, deadline)) return false;
    const QDBusMessage nameReply = wallet.call(QStringLiteral("networkWallet"));
    if (nameReply.type() != QDBusMessage::ReplyMessage || nameReply.arguments().isEmpty()) return false;
    const QString walletName = nameReply.arguments().at(0).toString();
    if (!applyTimeout(wallet, deadline)) return false;
    const QDBusMessage openReply = wallet.call(QStringLiteral("open"),
                                               walletName.isEmpty() ? QStringLiteral("kdewallet") : walletName,
                                               qlonglong(0), appId);
    if (openReply.type() != QDBusMessage::ReplyMessage || openReply.arguments().isEmpty()) return false;
    bool ok = false;
    const int handle = openReply.arguments().at(0).toInt(&ok);
    if (!ok || handle < 0) return false;
    auto closeWallet = qScopeGuard([&]() {
        wallet.call(QDBus::NoBlock, QStringLiteral("close"), handle, false, appId);
    });
    if (!applyTimeout(wallet, deadline)) return false;
    const QDBusMessage hasFolder = wallet.call(QStringLiteral("hasFolder"), handle, kKWalletFolder, appId);
    if (hasFolder.type() != QDBusMessage::ReplyMessage || hasFolder.arguments().isEmpty()) return false;
    if (!hasFolder.arguments().at(0).toBool()) return true;
    if (!applyTimeout(wallet, deadline)) return false;
    const QDBusMessage removed = wallet.call(QStringLiteral("removePassword"), handle, kKWalletFolder,
                                             purpose + QLatin1Char('/') + account, appId);
    if (removed.type() != QDBusMessage::ReplyMessage || removed.arguments().isEmpty()) return false;
    return removed.arguments().at(0).toInt() == 0;
}

bool deleteFromBackends(const QString& account, const QString& purpose, const QDeadlineTimer& deadline) {
#ifdef SEN_TESTING
    if (const auto hook = deleteHookCopy()) return hook(account, purpose, remainingMs(deadline));
#endif
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;

    if (servicePresence(bus, QStringLiteral("org.freedesktop.secrets"), deadline) == ServicePresence::Present
        && secretServiceDelete(bus, account, purpose, deadline)) {
        return true;
    }

    const std::pair<const char*, const char*> wallets[] = {
        {"org.kde.kwalletd6", "/modules/kwalletd6"},
        {"org.kde.kwalletd5", "/modules/kwalletd5"},
    };
    for (const auto& [serviceName, path] : wallets) {
        const QString service = QString::fromLatin1(serviceName);
        if (servicePresence(bus, service, deadline) != ServicePresence::Present) continue;
        if (kwalletDelete(bus, service, QString::fromLatin1(path), account, purpose, deadline)) {
            return true;
        }
    }
    return false;
}

SecretStore::ReadResult readFromBackends(const QString& account, const QString& purpose,
                                         const QDeadlineTimer& deadline) {
#ifdef SEN_TESTING
    if (const auto hook = readHookCopy()) return hook(account, purpose, remainingMs(deadline));
#endif
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return {};
    bool unavailable = false;
    bool sawBackend = false;

    const ServicePresence secretPresence =
        servicePresence(bus, QStringLiteral("org.freedesktop.secrets"), deadline);
    if (secretPresence == ServicePresence::Unknown) unavailable = true;
    if (secretPresence == ServicePresence::Present) {
        sawBackend = true;
        const auto result = secretServiceRead(bus, account, purpose, deadline);
        if (result.status == SecretStore::ReadStatus::Found) return result;
        if (result.status == SecretStore::ReadStatus::Unavailable) unavailable = true;
    }

    const std::pair<const char*, const char*> wallets[] = {
        {"org.kde.kwalletd6", "/modules/kwalletd6"},
        {"org.kde.kwalletd5", "/modules/kwalletd5"},
    };
    for (const auto& [serviceName, path] : wallets) {
        const QString service = QString::fromLatin1(serviceName);
        const ServicePresence presence = servicePresence(bus, service, deadline);
        if (presence == ServicePresence::Unknown) {
            unavailable = true;
            continue;
        }
        if (presence == ServicePresence::Absent) continue;
        sawBackend = true;
        const auto result = kwalletRead(bus, service, QString::fromLatin1(path), account, purpose, deadline);
        if (result.status == SecretStore::ReadStatus::Found) return result;
        if (result.status == SecretStore::ReadStatus::Unavailable) unavailable = true;
    }

    if (unavailable) return {};
    if (sawBackend) return {SecretStore::ReadStatus::Missing, {}};
    return {SecretStore::ReadStatus::Missing, {}};
}

bool writeToBackends(const QString& account, const QByteArray& value, const QString& purpose,
                     const QDeadlineTimer& deadline) {
    const QByteArray hex = value.toHex();
#ifdef SEN_TESTING
    if (const auto hook = writeHookCopy()) return hook(account, value, purpose, remainingMs(deadline));
#endif
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;

    const ServicePresence secretPresence =
        servicePresence(bus, QStringLiteral("org.freedesktop.secrets"), deadline);
    if (secretPresence == ServicePresence::Present &&
        secretServiceWrite(bus, account, hex, purpose, deadline)) {
        return true;
    }

    const std::pair<const char*, const char*> wallets[] = {
        {"org.kde.kwalletd6", "/modules/kwalletd6"},
        {"org.kde.kwalletd5", "/modules/kwalletd5"},
    };
    for (const auto& [serviceName, path] : wallets) {
        const QString service = QString::fromLatin1(serviceName);
        if (servicePresence(bus, service, deadline) != ServicePresence::Present) continue;
        if (kwalletWrite(bus, service, QString::fromLatin1(path), account, hex, purpose, deadline)) {
            return true;
        }
    }
    return false;
}

struct AsyncState {
    QMutex mutex;
    bool finished{false};
};

template <typename T>
void runAsync(QObject* context, int timeoutMs, std::function<T()> work,
              std::function<void(const T&)> onDelivered, std::function<void(T)> onResult,
              T timeoutValue) {
    auto state = std::make_shared<AsyncState>();
    QPointer<QObject> ctx(context);
    if (context && timeoutMs > 0) {
        QTimer::singleShot(timeoutMs, context, [state, onResult, timeoutValue]() {
            bool deliver = false;
            {
                QMutexLocker lock(&state->mutex);
                if (!state->finished) {
                    state->finished = true;
                    deliver = true;
                }
            }
            if (deliver) onResult(timeoutValue);
        });
    }
    QThreadPool::globalInstance()->start(
        [state, work = std::move(work), onDelivered = std::move(onDelivered),
         onResult = std::move(onResult), ctx]() mutable {
            const T result = work();
            bool deliver = false;
            {
                QMutexLocker lock(&state->mutex);
                if (!state->finished) {
                    state->finished = true;
                    deliver = true;
                }
            }
            if (!deliver) return;
            if (onDelivered) onDelivered(result);
            if (!ctx) return;
            QMetaObject::invokeMethod(ctx.data(), [onResult = std::move(onResult), result]() {
                onResult(result);
            }, Qt::QueuedConnection);
        });
}

} // namespace

#ifdef SEN_TESTING
void SecretStore::setBackendForTesting(ReadHook readHook, WriteHook writeHook, DeleteHook deleteHook) {
    QMutexLocker lock(&g_hookMutex);
    g_readHook = std::move(readHook);
    g_writeHook = std::move(writeHook);
    g_deleteHook = std::move(deleteHook);
}

void SecretStore::clearCacheForTesting() {
    QMutexLocker lock(&g_cacheMutex);
    g_cache.clear();
}
#endif

void SecretStore::readAsync(const QString& account, const QString& purpose, QObject* context,
                            std::function<void(ReadResult)> done, int timeoutMs) {
    ReadResult cached;
    if (cachedRead(account, purpose, &cached)) {
        done(cached);
        return;
    }

    bool useHook = false;
#ifdef SEN_TESTING
    useHook = hasReadHook();
#endif
    if (!useHook && !QDBusConnection::sessionBus().isConnected()) {
        // No bus means no backend could be asked: that is Unavailable, never Missing.
        done(ReadResult{ReadStatus::Unavailable, {}});
        return;
    }

    const QDeadlineTimer deadline(timeoutMs);
    runAsync<ReadResult>(
        context, timeoutMs,
        [account, purpose, deadline]() { return readFromBackends(account, purpose, deadline); },
        [account, purpose](const ReadResult& result) { cacheReadResult(account, purpose, result); },
        [done](ReadResult result) { done(result); },
        ReadResult{ReadStatus::Unavailable, {}});
}

void SecretStore::writeAsync(const QString& account, const QByteArray& value, const QString& purpose,
                             QObject* context, std::function<void(bool)> done, int timeoutMs) {
    if (value.isEmpty()) {
        done(false);
        return;
    }

    bool useHook = false;
#ifdef SEN_TESTING
    useHook = hasWriteHook();
#endif
    if (!useHook && !QDBusConnection::sessionBus().isConnected()) {
        done(false);
        return;
    }

    const QDeadlineTimer deadline(timeoutMs);
    runAsync<bool>(
        context, timeoutMs,
        [account, value, purpose, deadline]() { return writeToBackends(account, value, purpose, deadline); },
        [account, purpose, value](const bool& ok) {
            if (ok) cacheWrittenValue(account, purpose, value);
        },
        [done](bool ok) { done(ok); },
        false);
}

void SecretStore::deleteAsync(const QString& account, const QString& purpose, QObject* context,
                              std::function<void(bool)> done, int timeoutMs) {
    bool useHook = false;
#ifdef SEN_TESTING
    useHook = hasDeleteHook();
#endif
    if (!useHook && !QDBusConnection::sessionBus().isConnected()) {
        done(false);
        return;
    }

    const QDeadlineTimer deadline(timeoutMs);
    runAsync<bool>(
        context, timeoutMs,
        [account, purpose, deadline]() { return deleteFromBackends(account, purpose, deadline); },
        [account, purpose](const bool& ok) {
            if (ok) evictCache(account, purpose);
        },
        [done](bool ok) { done(ok); },
        false);
}

} // namespace Sen::Core::Platform
