#pragma once

#include <QNetworkAccessManager>
#include <QUrl>
#include <QtQml/qqmlnetworkaccessmanagerfactory.h>

#include <functional>

namespace Sen::Core::Network {

class GuardedNetworkAccessManager : public QNetworkAccessManager {
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& request, QIODevice* outgoingData) override;
};

class GuardedNetworkAccessManagerFactory : public QQmlNetworkAccessManagerFactory {
public:
    QNetworkAccessManager* create(QObject* parent) override;
};

using GuardedFetchFn = std::function<QNetworkReply*(const QUrl& url)>;

void startGuardedGet(const GuardedFetchFn& fetch, const QUrl& url, int hop,
                     std::function<void(QNetworkReply* reply)> onReply,
                     std::function<void(const QString& error)> onError);

}
