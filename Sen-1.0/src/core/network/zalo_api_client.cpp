#include "api_config.h"
#include "browser_session_reader.h"
#include "zalo_api_client.h"
#include "zalo_crypto.h"
#include "zalo_session_helpers.h"

#include "core/platform/secret_store.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkRequest>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>

namespace Sen::Core::Network {

namespace {

constexpr auto kTagAttr = QNetworkRequest::Attribute(QNetworkRequest::User + 1);
constexpr auto kGenAttr = QNetworkRequest::Attribute(QNetworkRequest::User + 2);
constexpr int kTransferTimeoutMs = 45000;
constexpr int kLongPollTimeoutMs = 180000;

void applyIdHeaders(QNetworkRequest& req, const QString& referer, bool navigate = false) {
    req.setHeader(QNetworkRequest::UserAgentHeader, ZaloSession::defaultUserAgent());
    req.setRawHeader("Accept", navigate ? "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8" : "*/*");
    req.setRawHeader("Accept-Language", "vi-VN,vi;q=0.9,en-US;q=0.8,en;q=0.7");
    req.setRawHeader("sec-ch-ua", "\"Chromium\";v=\"130\", \"Google Chrome\";v=\"130\", \"Not?A_Brand\";v=\"99\"");
    req.setRawHeader("sec-ch-ua-mobile", "?0");
    req.setRawHeader("sec-ch-ua-platform", "\"Windows\"");
    req.setRawHeader("sec-fetch-dest", navigate ? "document" : "empty");
    req.setRawHeader("sec-fetch-mode", navigate ? "navigate" : "cors");
    req.setRawHeader("sec-fetch-site", "same-origin");
    req.setRawHeader("Referer", referer.toUtf8());
}

}

ZaloApiClient::ZaloApiClient(QObject* parent)
    : QObject(parent) {
    m_netManager = new QNetworkAccessManager(this);
    m_netManager->setTransferTimeout(kTransferTimeoutMs);
    m_jar = new SessionCookieJar(this);
    m_netManager->setCookieJar(m_jar);
    m_jar->setParent(this);
    m_session = new ZaloSession(m_netManager, m_jar, this);
    connect(m_netManager, &QNetworkAccessManager::finished, this, &ZaloApiClient::onReplyFinished);
    m_qrRetryTimer.setSingleShot(true);
    connect(&m_qrRetryTimer, &QTimer::timeout, this, [this]() {
        if (m_isPollingScan) pollWaitingScan();
        else if (m_isPollingConfirm) pollWaitingConfirm();
    });
}

QString ZaloApiClient::credentialsPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    return dir + "/session.json";
}

void ZaloApiClient::pingConnectivity() {
    m_networkStatus = "CHECKING";
    emit networkStatusChanged(m_networkStatus);

    QNetworkRequest request(QUrl(apiUrl("host.chat.bare")));
    request.setHeader(QNetworkRequest::UserAgentHeader, ZaloSession::defaultUserAgent());
    request.setAttribute(kTagAttr, "ping");
    m_netManager->head(request);
}

void ZaloApiClient::generateQrToken() {
    cancelQrLogin();
    ++m_qrGeneration;

    QNetworkRequest request(QUrl(apiUrl("url.id.referer.chat")));
    applyIdHeaders(request, apiUrl("host.chat"), true);
    request.setRawHeader("sec-fetch-site", "same-site");
    request.setAttribute(kTagAttr, "qr_step1_load_page");
    request.setAttribute(kGenAttr, m_qrGeneration);
    m_activeQrReply = m_netManager->get(request);
    Detail::capReplySize(m_activeQrReply, Detail::kMaxJsonReplyBytes);
}

void ZaloApiClient::cancelQrLogin() {
    ++m_qrGeneration;
    ++m_browserSyncGen;
    m_isPollingScan = false;
    m_isPollingConfirm = false;
    m_qrPollRetries = 0;
    m_qrRetryTimer.stop();
    if (m_activeQrReply) {
        QNetworkReply* reply = m_activeQrReply.data();
        m_activeQrReply.clear();
        reply->abort();
        reply->deleteLater();
    }
}

void ZaloApiClient::postIdForm(const QString& url, const QList<QPair<QString, QString>>& form, const QString& tag,
                               const QString& referer) {
    QByteArray body;
    for (const auto& item : form) {
        if (!body.isEmpty()) body.append('&');
        body.append(QUrl::toPercentEncoding(item.first) + "=" + QUrl::toPercentEncoding(item.second));
    }
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    applyIdHeaders(req, referer);
    req.setAttribute(kTagAttr, tag);
    req.setAttribute(kGenAttr, m_qrGeneration);
    if (tag == QLatin1String("qr_step5_waiting_scan") || tag == QLatin1String("qr_step6_waiting_confirm"))
        req.setTransferTimeout(kLongPollTimeoutMs);
    m_activeQrReply = m_netManager->post(req, body);
    Detail::capReplySize(m_activeQrReply, Detail::kMaxJsonReplyBytes);
}

void ZaloApiClient::pollWaitingScan() {
    if (!m_isPollingScan || m_qrCode.isEmpty()) return;
    postIdForm(apiUrl("url.id.qr.waitingScan"),
               {{"code", m_qrCode}, {"continue", apiUrl("host.chat")}, {"v", m_qrVersion}},
               "qr_step5_waiting_scan", apiUrl("url.id.referer.chat"));
}

void ZaloApiClient::pollWaitingConfirm() {
    if (!m_isPollingConfirm || m_qrCode.isEmpty()) return;
    postIdForm(apiUrl("url.id.qr.waitingConfirm"),
               {{"code", m_qrCode}, {"gToken", ""}, {"gAction", "CONFIRM_QR"},
                {"continue", apiUrl("host.chat")}, {"v", m_qrVersion}},
               "qr_step6_waiting_confirm", apiUrl("url.id.referer.chat"));
}

void ZaloApiClient::checkSession() {
    QNetworkRequest req(QUrl(apiUrl("url.id.checkSession")));
    applyIdHeaders(req, apiUrl("url.id.referer.chat"), true);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setAttribute(kTagAttr, "qr_step7_check_session");
    req.setAttribute(kGenAttr, m_qrGeneration);
    m_activeQrReply = m_netManager->get(req);
    Detail::capReplySize(m_activeQrReply, Detail::kMaxJsonReplyBytes);
}

void ZaloApiClient::startSessionLogin(const QString& imei, const QString& userAgent, const QString& language) {
    ++m_restoreGen;
    m_language = language;
    m_session->login(imei, userAgent, language);
}

void ZaloApiClient::restoreSavedSession(const QString& language, QObject* context,
                                        std::function<void(bool)> done) {
    const quint64 gen = ++m_restoreGen;
    m_language = language;
    QPointer<ZaloApiClient> self(this);
    ZaloSession::loadCredentials(
        credentialsPath(), m_jar, context ? context : this,
        [self, gen, language, done = std::move(done)](bool ok, const QString& imei,
                                                      const QString& userAgent) mutable {
            if (!self || gen != self->m_restoreGen) return;
            if (!ok) {
                if (done) done(false);
                return;
            }
            self->startSessionLogin(imei, userAgent, language);
            if (done) done(true);
        });
}

void ZaloApiClient::forgetSession(bool explicitLogout) {
    ++m_restoreGen;
    cancelQrLogin();
    m_session->reset();
    m_jar->replaceCookies({});
    QFile::remove(credentialsPath());
    // Removing session.json is not enough: a surviving encryption key
    // would keep a backup copy of it decryptable. Delete the session key
    // always; the scheduler key only on explicit logout, so scheduled
    // messages stay decryptable after a session-expiry re-login.
    Platform::SecretStore::deleteAsync(QStringLiteral("settings-key"), QStringLiteral("session_credentials"),
                                       this, [](bool) {});
    if (explicitLogout) {
        Platform::SecretStore::deleteAsync(QStringLiteral("settings-key"), QStringLiteral("scheduled_messages"),
                                           this, [](bool) {});
    }
    const QString appData = QFileInfo(credentialsPath()).absolutePath();
    QFile::remove(QDir(appData).filePath(QStringLiteral("session.key")));
    if (explicitLogout) QFile::remove(QDir(appData).filePath(QStringLiteral("scheduler.key")));
}

void ZaloApiClient::syncFromBrowserSession() {
    cancelQrLogin();
    const quint64 syncGen = ++m_browserSyncGen;
    QPointer<ZaloApiClient> self(this);
    QThreadPool::globalInstance()->start([self, syncGen]() {
        const Platform::BrowserSessionResult res = Platform::BrowserSessionReader::readSession();
        QObject* target = QCoreApplication::instance();
        if (!target || !self) return;
        QMetaObject::invokeMethod(
            target,
            [self, syncGen, res]() {
                if (!self || syncGen != self->m_browserSyncGen) return;
                if (!res.success) {
                    emit self->credentialsUnavailable(
                        res.reason.isEmpty() ? QStringLiteral("no_browser_session") : res.reason);
                    return;
                }
                if (res.cookies.isEmpty() || res.imei.isEmpty()) {
                    emit self->credentialsUnavailable(QStringLiteral("incomplete_session"));
                    return;
                }
                self->m_jar->replaceCookies({});
                ZaloSession::importCookies(self->m_jar, res.cookies);
                emit self->credentialsObtained();
                self->startSessionLogin(
                    res.imei, res.userAgent.isEmpty() ? ZaloSession::defaultUserAgent() : res.userAgent,
                    self->m_language);
            },
            Qt::QueuedConnection);
    });
}

void ZaloApiClient::onReplyFinished(QNetworkReply* reply) {
    const QString tag = reply->request().attribute(kTagAttr).toString();
    if (tag.isEmpty()) return;
    if (m_activeQrReply == reply) m_activeQrReply.clear();
    reply->deleteLater();

    if (tag == "ping") {
        m_networkStatus = reply->error() == QNetworkReply::NoError ? "CONNECTED" : "DISCONNECTED";
        emit networkStatusChanged(m_networkStatus);
        return;
    }

    if (reply->request().attribute(kGenAttr).toInt() != m_qrGeneration) return;

    if (tag == "qr_step7_check_session") {
        if (reply->error() == QNetworkReply::NoError || reply->error() == QNetworkReply::UnknownContentError) {
            emit credentialsObtained();
            startSessionLogin(ZaloCrypto::generateImei(ZaloSession::defaultUserAgent()), ZaloSession::defaultUserAgent(),
                              m_language);
        } else {
            emit qrFailed(reply->errorString());
        }
        return;
    }

    if (reply->error() != QNetworkReply::NoError) {
        if ((tag == "qr_step5_waiting_scan" && m_isPollingScan)
            || (tag == "qr_step6_waiting_confirm" && m_isPollingConfirm)) {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const bool transient = ZaloSession::isFailoverError(reply->error(), status) || status == 429 || status == 0;
            if (transient && reply->error() != QNetworkReply::OperationCanceledError && m_qrPollRetries < 5) {
                ++m_qrPollRetries;
                m_qrRetryTimer.start(1500);
                return;
            }
            cancelQrLogin();
        }
        emit qrFailed(reply->errorString());
        return;
    }

    if (!reply->isOpen()) {
        emit qrFailed("connection_closed");
        return;
    }

    if (tag == "qr_step1_load_page") {
        const QString html = QString::fromUtf8(reply->readAll());
        static const QRegularExpression re(apiUrl("regex.loginScript"));
        const QRegularExpressionMatch match = re.match(html);
        if (!match.hasMatch()) {
            emit qrFailed("version_not_found");
            return;
        }
        m_qrVersion = match.captured(1);
        postIdForm(apiUrl("url.id.loginInfo"),
                   {{"continue", apiUrl("url.zalo.pc")}, {"v", m_qrVersion}}, "qr_step2_login_info", apiUrl("url.id.referer.pc"));
        return;
    }

    if (tag == "qr_step2_login_info") {
        postIdForm(apiUrl("url.id.verifyClient"),
                   {{"type", "device"}, {"continue", apiUrl("url.zalo.pc")}, {"v", m_qrVersion}},
                   "qr_step3_verify_client", apiUrl("url.id.referer.pc"));
        return;
    }

    if (tag == "qr_step3_verify_client") {
        postIdForm(apiUrl("url.id.qr.generate"),
                   {{"continue", apiUrl("url.zalo.pc")}, {"v", m_qrVersion}}, "qr_step4_generate", apiUrl("url.id.referer.pc"));
        return;
    }

    const QJsonObject rootObj = QJsonDocument::fromJson(reply->readAll()).object();
    const int errorCode = rootObj.value("error_code").toInt(-1);

    if (tag == "qr_step4_generate") {
        if (errorCode != 0) {
            emit qrFailed(rootObj.value("error_message").toString());
            return;
        }
        const QJsonObject dataObj = rootObj.value("data").toObject();
        m_qrCode = dataObj.value("code").toString();
        m_qrImageUrl = dataObj.value("image").toString();
        if (!m_qrImageUrl.startsWith("data:")) {
            m_qrImageUrl = "data:image/png;base64," + m_qrImageUrl;
        }
        emit qrTokenGenerated(m_qrImageUrl, dataObj.value("token").toString());

        m_isPollingScan = true;
        pollWaitingScan();
        return;
    }

    if (tag == "qr_step5_waiting_scan") {
        if (!m_isPollingScan) return;
        m_qrPollRetries = 0;
        if (errorCode == 8) {
            pollWaitingScan();
            return;
        }
        m_isPollingScan = false;
        if (errorCode == 0) {
            const QJsonObject dataObj = rootObj.value("data").toObject();
            emit qrScanned(dataObj.value("display_name").toString(), dataObj.value("avatar").toString());
            m_isPollingConfirm = true;
            pollWaitingConfirm();
            return;
        }
        emit qrExpired();
        return;
    }

    if (tag == "qr_step6_waiting_confirm") {
        if (!m_isPollingConfirm) return;
        m_qrPollRetries = 0;
        if (errorCode == 8) {
            pollWaitingConfirm();
            return;
        }
        m_isPollingConfirm = false;
        if (errorCode == 0) {
            emit qrConfirmed();
            checkSession();
        } else if (errorCode == -13) {
            emit qrDeclined();
        } else {
            emit qrExpired();
        }
        return;
    }
}

}
