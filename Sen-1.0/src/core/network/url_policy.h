#pragma once

#include <QAbstractSocket>
#include <QHostAddress>
#include <QUrl>

#include <functional>

namespace Sen::Core::Network {

class UrlPolicy {
public:
    static bool isWebUrl(const QUrl& url);
    static bool isPublicAddress(const QHostAddress& address);
    static bool isAllowedRemoteLiteral(const QUrl& url);
    static void verifyRemoteHost(const QUrl& url, std::function<void(bool allowed)> done);
};

}
