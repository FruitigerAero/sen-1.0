#include "guarded_network_access_manager.h"

#include "url_policy.h"

#include <QNetworkReply>
#include <QTimer>

#include <memory>

namespace Sen::Core::Network {

namespace {

constexpr int kMaxRedirectHops = 3;

class BlockedReply : public QNetworkReply {
public:
    BlockedReply(const QNetworkRequest& request, QObject* parent) : QNetworkReply(parent) {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::GetOperation);
        setError(ContentAccessDenied, QStringLiteral("blocked_remote_address"));
        setFinished(true);
        QTimer::singleShot(0, this, [this]() { emit finished(); });
    }

    void abort() override {}

protected:
    qint64 readData(char*, qint64) override { return -1; }
};

}

QNetworkReply* GuardedNetworkAccessManager::createRequest(Operation op, const QNetworkRequest& request,
                                                          QIODevice* outgoingData) {
    if (UrlPolicy::isWebUrl(request.url()) && !UrlPolicy::isAllowedRemoteLiteral(request.url())) {
        return new BlockedReply(request, this);
    }
    return QNetworkAccessManager::createRequest(op, request, outgoingData);
}

QNetworkAccessManager* GuardedNetworkAccessManagerFactory::create(QObject* parent) {
    return new GuardedNetworkAccessManager(parent);
}

void startGuardedGet(const GuardedFetchFn& fetch, const QUrl& url, int hop,
                     std::function<void(QNetworkReply*)> onReply,
                     std::function<void(const QString&)> onError) {
    UrlPolicy::verifyRemoteHost(url, [fetch, url, hop, onReply, onError](bool allowed) {
        if (!allowed) {
            onError(QStringLiteral("blocked_remote_address"));
            return;
        }
        QNetworkReply* reply = fetch(url);
        if (!reply) {
            onError(QStringLiteral("unsupported_url"));
            return;
        }
        auto decided = std::make_shared<bool>(false);
        QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [=]() {
            if (*decided) return;
            *decided = true;
            const QVariant location = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
            if (!location.isValid()) {
                onReply(reply);
                return;
            }
            const QUrl next = reply->url().resolved(location.toUrl());
            reply->abort();
            reply->deleteLater();
            if (hop >= kMaxRedirectHops) {
                onError(QStringLiteral("too_many_redirects"));
                return;
            }
            if (!UrlPolicy::isWebUrl(next)) {
                onError(QStringLiteral("unsupported_url"));
                return;
            }
            startGuardedGet(fetch, next, hop + 1, onReply, onError);
        });
        QObject::connect(reply, &QNetworkReply::finished, reply, [=]() {
            if (*decided) return;
            *decided = true;
            const QString error = reply->errorString();
            reply->deleteLater();
            onError(error);
        });
    });
}

}
