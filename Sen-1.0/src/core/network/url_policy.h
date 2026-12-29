#pragma once

#include <QAbstractSocket>
#include <QHostAddress>
#include <QString>
#include <QUrl>
#include <QVariantMap>

#include <functional>

namespace Sen::Core::Network {

class UrlPolicy {
public:
    static bool isWebUrl(const QUrl& url);
    static QUrl upgradeToHttps(const QUrl& url);
    static QString sanitizeRemoteReference(const QString& value);
    static bool isLocalReference(const QString& value);
    static void sanitizeRemoteReferences(QString* mediaUrl, QString* href, QVariantMap* extra);
    static bool isPublicAddress(const QHostAddress& address);
    static bool isAllowedRemoteLiteral(const QUrl& url);
    static void verifyRemoteHost(const QUrl& url, std::function<void(bool allowed)> done);
};

}
