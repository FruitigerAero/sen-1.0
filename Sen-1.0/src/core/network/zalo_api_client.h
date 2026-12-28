#pragma once

#include <QtQml/qqmlregistration.h>

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>

#include "network/zalo_session.h"

namespace Sen::Core::Network {

class ZaloApiClient : public QObject {
    Q_OBJECT
    QML_ANONYMOUS


public:
    explicit ZaloApiClient(QObject* parent = nullptr);

    ZaloSession* session() const { return m_session; }
    SessionCookieJar* cookieJar() const { return m_jar; }

    Q_INVOKABLE void generateQrToken();
    Q_INVOKABLE void cancelQrLogin();

    Q_INVOKABLE void syncFromBrowserSession();

    void restoreSavedSession(const QString& language, QObject* context, std::function<void(bool)> done);
    void startSessionLogin(const QString& imei, const QString& userAgent, const QString& language);
    void forgetSession(bool explicitLogout = true, bool deleteSavedCredentials = true);
    static QString credentialsPath();

    void setLanguage(const QString& lang) { m_language = lang; }

signals:
    void qrTokenGenerated(const QString& qrUrl, const QString& token);
    void qrScanned(const QString& displayName, const QString& avatarUrl);
    void qrConfirmed();
    void qrDeclined();
    void qrExpired();
    void qrFailed(const QString& reason);
    void credentialsObtained();
    void credentialsUnavailable(const QString& reason);

private:
    void postIdForm(const QString& url, const QList<QPair<QString, QString>>& form, const QString& tag,
                    const QString& referer);
    void onReplyFinished(QNetworkReply* reply);
    void pollWaitingScan();
    void pollWaitingConfirm();
    void checkSession();

    QNetworkAccessManager* m_netManager{nullptr};
    SessionCookieJar* m_jar{nullptr};
    ZaloSession* m_session{nullptr};
    QString m_language{"vi"};
    QString m_qrVersion;
    QString m_checkSessionUrl;
    QString m_qrCode;
    QString m_qrImageUrl;
    int m_qrGeneration{0};
    int m_qrChromeMajor{0};
    quint64 m_browserSyncGen{0};
    quint64 m_restoreGen{0};
    int m_qrPollRetries{0};
    bool m_isPollingScan{false};
    bool m_isPollingConfirm{false};
    QTimer m_qrRetryTimer;
    QPointer<QNetworkReply> m_activeQrReply;
};

}
