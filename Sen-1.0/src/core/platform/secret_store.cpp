#include "secret_store.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QMap>
#include <QVariant>
#include <QVariantMap>

namespace Sen::Core::Platform {

namespace {

constexpr int kDbusTimeoutMs = 1500;
constexpr auto kApplication = "Sen";
const QString kKWalletFolder = QStringLiteral("Sen");

bool serviceRegistered(const QDBusConnection& bus, const QString& service) {
    return bus.isConnected() && bus.interface() && bus.interface()->isServiceRegistered(service).value();
}

QMap<QString, QString> secretAttributes(const QString& account, const QString& purpose) {
    return {{QStringLiteral("application"), QString::fromLatin1(kApplication)},
            {QStringLiteral("purpose"), purpose},
            {QStringLiteral("account"), account}};
}

QByteArray secretServiceRead(const QString& account, const QString& purpose) {
    const QString service = QStringLiteral("org.freedesktop.secrets");
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!serviceRegistered(bus, service)) return {};
    qDBusRegisterMetaType<QMap<QString, QString>>();
    QDBusInterface secrets(service, QStringLiteral("/org/freedesktop/secrets"),
                           QStringLiteral("org.freedesktop.Secret.Service"), bus);
    secrets.setTimeout(kDbusTimeoutMs);
    const QDBusMessage opened = secrets.call(QStringLiteral("OpenSession"), QStringLiteral("plain"),
                                             QVariant::fromValue(QDBusVariant(QString())));
    if (opened.type() != QDBusMessage::ReplyMessage || opened.arguments().size() < 2) return {};
    const QDBusObjectPath session = qdbus_cast<QDBusObjectPath>(opened.arguments().at(1));
    QByteArray value;
    const QMap<QString, QString> attributes = secretAttributes(account, purpose);
    const QDBusMessage found = secrets.call(QStringLiteral("SearchItems"), QVariant::fromValue(attributes));
    if (found.type() == QDBusMessage::ReplyMessage && !found.arguments().isEmpty()) {
        const auto unlocked = qdbus_cast<QList<QDBusObjectPath>>(found.arguments().at(0));
        for (const QDBusObjectPath& item : unlocked) {
            QDBusInterface entry(service, item.path(), QStringLiteral("org.freedesktop.Secret.Item"), bus);
            entry.setTimeout(kDbusTimeoutMs);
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
                value = secretValue;
                break;
            }
        }
    }
    if (!session.path().isEmpty()) {
        QDBusInterface(service, session.path(), QStringLiteral("org.freedesktop.Secret.Session"), bus)
            .call(QDBus::NoBlock, QStringLiteral("Close"));
    }
    return value;
}

bool secretServiceWrite(const QString& account, const QByteArray& value, const QString& purpose) {
    const QString service = QStringLiteral("org.freedesktop.secrets");
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!serviceRegistered(bus, service)) return false;
    qDBusRegisterMetaType<QMap<QString, QString>>();
    QDBusInterface secrets(service, QStringLiteral("/org/freedesktop/secrets"),
                           QStringLiteral("org.freedesktop.Secret.Service"), bus);
    secrets.setTimeout(kDbusTimeoutMs);
    const QDBusMessage opened = secrets.call(QStringLiteral("OpenSession"), QStringLiteral("plain"),
                                             QVariant::fromValue(QDBusVariant(QString())));
    if (opened.type() != QDBusMessage::ReplyMessage || opened.arguments().size() < 2) return false;
    const QDBusObjectPath session = qdbus_cast<QDBusObjectPath>(opened.arguments().at(1));

    QString collectionPath = QStringLiteral("/org/freedesktop/secrets/aliases/default");
    const QDBusMessage aliasReply = secrets.call(QStringLiteral("ReadAlias"), QStringLiteral("default"));
    if (aliasReply.type() == QDBusMessage::ReplyMessage && !aliasReply.arguments().isEmpty()) {
        const QDBusObjectPath alias = qdbus_cast<QDBusObjectPath>(aliasReply.arguments().at(0));
        if (!alias.path().isEmpty() && alias.path() != QLatin1String("/")) collectionPath = alias.path();
    }
    QDBusInterface collection(service, collectionPath, QStringLiteral("org.freedesktop.Secret.Collection"), bus);
    collection.setTimeout(kDbusTimeoutMs);
    QVariantMap properties;
    properties.insert(QStringLiteral("org.freedesktop.Secret.Item.Label"), QStringLiteral("Sen secret"));
    properties.insert(QStringLiteral("org.freedesktop.Secret.Item.Attributes"),
                      QVariant::fromValue(secretAttributes(account, purpose)));
    QDBusArgument secret;
    secret.beginStructure();
    secret << session << QByteArray() << value << QStringLiteral("text/plain");
    secret.endStructure();
    const QDBusMessage created = collection.call(QStringLiteral("CreateItem"),
        QVariant::fromValue(properties), QVariant::fromValue(secret), true);
    bool ok = created.type() == QDBusMessage::ReplyMessage && !created.arguments().isEmpty();
    if (ok && created.arguments().size() >= 2) {
        const QDBusObjectPath prompt = qdbus_cast<QDBusObjectPath>(created.arguments().at(1));
        if (!prompt.path().isEmpty() && prompt.path() != QLatin1String("/")) ok = false;
    }
    if (!session.path().isEmpty()) {
        QDBusInterface(service, session.path(), QStringLiteral("org.freedesktop.Secret.Session"), bus)
            .call(QDBus::NoBlock, QStringLiteral("Close"));
    }
    return ok;
}

QString kwalletKey(const QString& account, const QString& purpose) {
    return purpose + QLatin1Char('/') + account;
}

QByteArray kwalletRead(const QString& account, const QString& purpose) {
    const QDBusConnection bus = QDBusConnection::sessionBus();
    const QString appId = QString::fromLatin1(kApplication);
    for (const auto& [service, path] : {std::pair{"org.kde.kwalletd6", "/modules/kwalletd6"},
                                        std::pair{"org.kde.kwalletd5", "/modules/kwalletd5"}}) {
        if (!serviceRegistered(bus, QString::fromLatin1(service))) continue;
        QDBusInterface wallet(QString::fromLatin1(service), QString::fromLatin1(path),
                              QStringLiteral("org.kde.KWallet"), bus);
        wallet.setTimeout(kDbusTimeoutMs);
        const QDBusReply<QString> name = wallet.call(QStringLiteral("networkWallet"));
        const QDBusReply<int> handle = wallet.call(QStringLiteral("open"),
                                                   name.isValid() && !name.value().isEmpty() ? name.value()
                                                                                             : QStringLiteral("kdewallet"),
                                                   qlonglong(0), appId);
        if (!handle.isValid() || handle.value() < 0) continue;
        const QDBusReply<QString> password = wallet.call(QStringLiteral("readPassword"), handle.value(),
                                                         kKWalletFolder, kwalletKey(account, purpose), appId);
        wallet.call(QDBus::NoBlock, QStringLiteral("close"), handle.value(), false, appId);
        if (password.isValid() && !password.value().isEmpty()) return password.value().toUtf8();
    }
    return {};
}

bool kwalletWrite(const QString& account, const QByteArray& value, const QString& purpose) {
    const QDBusConnection bus = QDBusConnection::sessionBus();
    const QString appId = QString::fromLatin1(kApplication);
    for (const auto& [service, path] : {std::pair{"org.kde.kwalletd6", "/modules/kwalletd6"},
                                        std::pair{"org.kde.kwalletd5", "/modules/kwalletd5"}}) {
        if (!serviceRegistered(bus, QString::fromLatin1(service))) continue;
        QDBusInterface wallet(QString::fromLatin1(service), QString::fromLatin1(path),
                              QStringLiteral("org.kde.KWallet"), bus);
        wallet.setTimeout(kDbusTimeoutMs);
        const QDBusReply<QString> name = wallet.call(QStringLiteral("networkWallet"));
        const QDBusReply<int> handle = wallet.call(QStringLiteral("open"),
                                                   name.isValid() && !name.value().isEmpty() ? name.value()
                                                                                             : QStringLiteral("kdewallet"),
                                                   qlonglong(0), appId);
        if (!handle.isValid() || handle.value() < 0) continue;
        const QDBusReply<bool> hasFolder = wallet.call(QStringLiteral("hasFolder"), handle.value(),
                                                       kKWalletFolder, appId);
        if (!hasFolder.isValid() || !hasFolder.value()) {
            wallet.call(QStringLiteral("createFolder"), handle.value(), kKWalletFolder, appId);
        }
        const QDBusReply<int> wrote = wallet.call(QStringLiteral("writePassword"), handle.value(),
                                                  kKWalletFolder, kwalletKey(account, purpose),
                                                  QString::fromLatin1(value.toHex()), appId);
        wallet.call(QDBus::NoBlock, QStringLiteral("close"), handle.value(), false, appId);
        if (wrote.isValid() && wrote.value() == 0) return true;
    }
    return false;
}

}

QByteArray SecretStore::read(const QString& account, const QString& purpose) {
    QByteArray hex = secretServiceRead(account, purpose);
    if (hex.trimmed().isEmpty()) hex = kwalletRead(account, purpose);
    return QByteArray::fromHex(hex.trimmed());
}

bool SecretStore::write(const QString& account, const QByteArray& value, const QString& purpose) {
    if (value.isEmpty()) return false;
    const QByteArray hex = value.toHex();
    return secretServiceWrite(account, hex, purpose) || kwalletWrite(account, hex, purpose);
}

}
