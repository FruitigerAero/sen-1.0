#include "api_config.h"
#include "zalo_session_helpers.h"
#include "zalo_session.h"
#include "error_catalog.h"
#include "zalo_crypto.h"
#include "core/media/media_utils.h"
#include "core/platform/secret_store.h"
#include "core/platform/user_agent.h"

#include <utility>
#include <QCoreApplication>
#include <QDateTime>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QColor>
#include <QHttpMultiPart>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QBuffer>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSet>
#include <QSslConfiguration>
#include <QSaveFile>
#include <QThreadPool>
#include <QUrl>
#include <QUrlQuery>
#include <QWebSocket>
#include <QtEndian>
#include <QCryptographicHash>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <memory>

namespace Sen::Core::Network {

namespace {
// Optional full realtime capture: SEN_WS_CAPTURE=1 writes every frame to
// logs/ws-capture.log so the exact Zalo replay sequence can be ported.
void captureWsFrame(int cmd, int subCmd, const QJsonObject& parsed, const QByteArray& decoded) {
    if (qEnvironmentVariableIsEmpty("SEN_WS_CAPTURE")) return;
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                            .filePath(QStringLiteral("logs"));
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QFile file(QDir(dir).filePath(QStringLiteral("ws-capture.log")));
    if (file.size() > 512 * 1024) file.remove();
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) return;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray raw = QJsonDocument(parsed).toJson(QJsonDocument::Compact);
    file.write(QDateTime::currentDateTime().toString(Qt::ISODateWithMs).toUtf8());
    file.write(QStringLiteral(" cmd=%1/%2 raw=%3 decoded=%4\n")
                   .arg(cmd).arg(subCmd)
                   .arg(QString::fromUtf8(raw.left(8000)))
                   .arg(QString::fromUtf8(decoded.left(8000)))
                   .toUtf8());
}

constexpr auto kSessionEncPrefix = "enc:v1:";
constexpr auto kSessionAccount = "settings-key";
constexpr auto kSessionPurpose = "session_credentials";

QString sessionKeyFile() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("session.key"));
}

QByteArray readSessionKeyFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray key = file.readAll();
    return key.size() == 32 ? key : QByteArray();
}

bool writeSessionKeyFile(const QString& path, const QByteArray& key) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return file.write(key) == key.size();
}

QByteArray encryptSessionPayload(const QByteArray& plain, const QByteArray& key) {
    if (key.size() != 32) return {};
    unsigned char iv[12];
    if (RAND_bytes(iv, sizeof(iv)) != 1) return {};
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return {};
    QByteArray cipher(plain.size() + 16, Qt::Uninitialized);
    int outLen = 0;
    bool ok = EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
              && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, sizeof(iv), nullptr) == 1
              && EVP_EncryptInit_ex(ctx, nullptr, nullptr,
                                    reinterpret_cast<const unsigned char*>(key.constData()), iv) == 1
              && EVP_EncryptUpdate(ctx, reinterpret_cast<unsigned char*>(cipher.data()), &outLen,
                                   reinterpret_cast<const unsigned char*>(plain.constData()), plain.size()) == 1;
    int finalLen = 0;
    if (ok) ok = EVP_EncryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(cipher.data()) + outLen, &finalLen) == 1;
    unsigned char tag[16];
    if (ok) ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, sizeof(tag), tag) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) return {};
    QByteArray blob(reinterpret_cast<const char*>(iv), sizeof(iv));
    blob.append(reinterpret_cast<const char*>(tag), sizeof(tag));
    blob.append(cipher.constData(), outLen + finalLen);
    return QByteArray(kSessionEncPrefix) + blob.toBase64();
}

QByteArray decryptSessionPayload(const QByteArray& stored, const QByteArray& key) {
    if (!stored.startsWith(kSessionEncPrefix)) return {};
    const QByteArray blob = QByteArray::fromBase64(stored.mid(int(qstrlen(kSessionEncPrefix))));
    if (blob.size() < 28 || key.size() != 32) return {};
    const unsigned char* iv = reinterpret_cast<const unsigned char*>(blob.constData());
    const unsigned char* tag = reinterpret_cast<const unsigned char*>(blob.constData() + 12);
    const unsigned char* cipher = reinterpret_cast<const unsigned char*>(blob.constData() + 28);
    const int cipherLen = blob.size() - 28;
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return {};
    QByteArray plain(cipherLen + 16, Qt::Uninitialized);
    int outLen = 0;
    bool ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1
              && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1
              && EVP_DecryptInit_ex(ctx, nullptr, nullptr,
                                    reinterpret_cast<const unsigned char*>(key.constData()), iv) == 1
              && EVP_DecryptUpdate(ctx, reinterpret_cast<unsigned char*>(plain.data()), &outLen, cipher, cipherLen) == 1;
    if (ok) ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<unsigned char*>(tag)) == 1;
    int finalLen = 0;
    if (ok) ok = EVP_DecryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(plain.data()) + outLen, &finalLen) == 1;
    EVP_CIPHER_CTX_free(ctx);
    if (!ok) return {};
    plain.resize(outLen + finalLen);
    return plain;
}

void obtainSessionKeyAsync(bool createIfMissing, QObject* context, std::function<void(const QByteArray&)> done) {
    const QString account = QString::fromLatin1(kSessionAccount);
    const QString purpose = QString::fromLatin1(kSessionPurpose);
    Platform::SecretStore::readAsync(
        account, purpose, context,
        [createIfMissing, context, account, purpose, done = std::move(done)](
            Platform::SecretStore::ReadResult result) mutable {
            if (result.status == Platform::SecretStore::ReadStatus::Found && result.value.size() == 32) {
                if (done) done(result.value);
                return;
            }
            if (result.status == Platform::SecretStore::ReadStatus::Unavailable) {
                // No keyring backend available - try fallback key file instead of plaintext.
                const QString fallbackPath = sessionKeyFile();
                const QByteArray fallback = readSessionKeyFile(fallbackPath);
                if (fallback.size() == 32) {
                    if (done) done(fallback);
                    return;
                }
                if (!createIfMissing) {
                    if (done) done({});
                    return;
                }
                QByteArray key(32, Qt::Uninitialized);
                if (RAND_bytes(reinterpret_cast<unsigned char*>(key.data()), key.size()) != 1) {
                    if (done) done({});
                    return;
                }
                if (done) done(writeSessionKeyFile(fallbackPath, key) ? key : QByteArray());
                return;
            }
            if (result.status != Platform::SecretStore::ReadStatus::Missing) {
                if (done) done({});
                return;
            }
            const QString fallbackPath = sessionKeyFile();
            const QByteArray fallback = readSessionKeyFile(fallbackPath);
            if (fallback.size() == 32) {
                if (done) done(fallback);
                return;
            }
            if (!createIfMissing) {
                if (done) done({});
                return;
            }
            QByteArray key(32, Qt::Uninitialized);
            if (RAND_bytes(reinterpret_cast<unsigned char*>(key.data()), key.size()) != 1) {
                if (done) done({});
                return;
            }
            Platform::SecretStore::writeAsync(
                account, key, purpose, context,
                [fallbackPath, key, done = std::move(done)](bool written) mutable {
                    if (written || writeSessionKeyFile(fallbackPath, key)) {
                        if (done) done(key);
                    } else if (done) {
                        done({});
                    }
                });
        });
}

bool writeCredentialsFile(const QString& path, const QByteArray& payload) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(payload);
    return file.commit();
}
} // namespace

using namespace Detail;

QString ZaloSession::defaultUserAgent() {
    return UserAgent::current();
}


ZaloSession::ZaloSession(QNetworkAccessManager* nam, SessionCookieJar* jar, QObject* parent)
    : QObject(parent), m_nam(nam), m_jar(jar) {
    m_pongWatchdog.setSingleShot(true);
    connect(&m_pongWatchdog, &QTimer::timeout, this, [this]() {
        logRealtime(QStringLiteral("no frame after ping or socket open: reconnecting"));
        QMetaObject::invokeMethod(this, [this, ws = QPointer<QWebSocket>(m_ws)]() {
            if (!ws || ws != m_ws) return;
            const bool wasReady = m_realtimeReady;
            m_ws = nullptr;
            m_pingTimer.stop();
            m_realtimeReady = false;
            m_cipherKey.clear();
            m_serverQueues.clear();
            m_pullPages.clear();
            m_catchUpCmds.clear();
            ws->disconnect(this);
            ws->abort();
            ws->deleteLater();
            logRealtime(QStringLiteral("socket never connected: dropping it and retrying"));
            if (wasReady) emit realtimeStateChanged(false);
            if (m_replacedByOtherClient || m_secretKey.isEmpty()) return;
            const QJsonArray all = m_loginInfo.value("zpw_ws").toArray();
            m_wsUrlIndex = all.isEmpty() ? 0 : (m_wsUrlIndex + 1) % all.size();
            scheduleWsReconnect();
        }, Qt::QueuedConnection);
    });

    m_pingTimer.setSingleShot(false);
    connect(&m_pingTimer, &QTimer::timeout, this, [this]() {
        sendWs(2, 1, QJsonObject{{"eventId", QDateTime::currentMSecsSinceEpoch()}}, QString());
        m_pongWatchdog.start(15000);
    });

    m_wsReconnectTimer.setSingleShot(true);
    connect(&m_wsReconnectTimer, &QTimer::timeout, this, &ZaloSession::connectRealtime);

    m_queueCursorSaveTimer.setSingleShot(true);
    m_queueCursorSaveTimer.setInterval(1500);
    connect(&m_queueCursorSaveTimer, &QTimer::timeout, this, &ZaloSession::saveQueueCursors);
}

void ZaloSession::logRealtime(const QString& line) const {
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(appData);
    QFile::setPermissions(appData, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QString dir = QDir(appData).filePath("logs");
    QDir().mkpath(dir);
    QFile f(QDir(dir).filePath(QStringLiteral("realtime.log")));
    if (f.size() > 512 * 1024) f.remove();
    if (!f.open(QIODevice::Append | QIODevice::Text)) return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write((QDateTime::currentDateTime().toString(Qt::ISODateWithMs) + " " + line + "\n").toUtf8());
}

void ZaloSession::reset() {
    ++m_sessionGen;
    m_replacedByOtherClient = false;
    m_wsReconnectTimer.stop();
    disconnectRealtime();
    m_pendingWsFrames.clear();
    auto waiters = std::move(m_uploadWaiters);
    m_uploadWaiters.clear();
    for (auto it = waiters.cbegin(); it != waiters.cend(); ++it) {
        if (it.value()) it.value()(QJsonObject{});
    }
    m_earlyFileDone.clear();
    m_pullPages.clear();
    if (m_queueCursorSaveTimer.isActive()) {
        m_queueCursorSaveTimer.stop();
        saveQueueCursors();
    }
    m_queueCursors.clear();
    m_queueCursorsLoaded = false;
    m_catchUpCmds.clear();
    m_preferredHost.clear();
    m_secretKey.clear();
    m_uid.clear();
    m_loginInfo = {};
    m_serverSettings = {};
    m_extraVer = {};
    m_wsReconnectAttempts = 0;
    m_wsAuthRefusals = 0;
    m_wsAuthedAt.invalidate();
}

bool ZaloSession::isWsAuthRefusalCode(int code) {
    return Detail::isWsAuthRefusalCode(code);
}

int ZaloSession::wsFrameErrorCode(const QJsonObject& frame) {
    return Detail::wsFrameErrorCode(frame);
}

int ZaloSession::wsReconnectBaseMs(int attempt) {
    return Detail::wsReconnectBaseMs(attempt);
}

int ZaloSession::wsReconnectDelayMs(int attempt, int jitterMs) {
    return Detail::wsReconnectDelayMs(attempt, jitterMs);
}

int ZaloSession::wsAuthCooldownMs(int refusals) {
    return Detail::wsAuthCooldownMs(refusals);
}

void ZaloSession::scheduleWsReconnect() {
    if (m_secretKey.isEmpty() || m_wsReconnectTimer.isActive()) return;
    if (m_wsAuthedAt.isValid() && m_wsAuthedAt.elapsed() >= Detail::kWsHealthyResetMs) m_wsReconnectAttempts = 0;
    m_wsAuthedAt.invalidate();
    const int attempt = m_wsReconnectAttempts++;
    const int base = wsReconnectBaseMs(attempt);
    const int jitterMs = int(QRandomGenerator::global()->bounded(quint32(base / 2) + 1U));
    m_wsReconnectTimer.start(wsReconnectDelayMs(attempt, jitterMs));
}

void ZaloSession::onWsAuthRefused(int code) {
    const int refusals = ++m_wsAuthRefusals;
    disconnectRealtime();
    m_wsReconnectTimer.start(wsAuthCooldownMs(refusals));
    if (refusals == 1) emit realtimeAuthRefused(code);
}

QString ZaloSession::phonebookVersion() const {
    return QString::number(m_extraVer.value("phonebook").toVariant().toLongLong());
}

void ZaloSession::saveCredentials(const QString& path, QObject* context, std::function<void(bool)> done) const {
    if (!m_jar || m_imei.isEmpty()) {
        if (done) done(false);
        return;
    }
    QJsonArray cookies;
    for (const QNetworkCookie& c : m_jar->cookies()) {
        if (!c.domain().contains("zalo.me")) continue;
        QJsonObject obj{
            {"name", QString::fromUtf8(c.name())},
            {"value", QString::fromUtf8(c.value())},
            {"domain", c.domain()},
            {"path", c.path()},
        };
        if (c.expirationDate().isValid()) obj["expires"] = c.expirationDate().toSecsSinceEpoch();
        cookies.append(obj);
    }
    const QJsonObject root{{"imei", m_imei}, {"userAgent", m_userAgent}, {"cookies", cookies}};
    const QByteArray plain = QJsonDocument(root).toJson(QJsonDocument::Compact);
    obtainSessionKeyAsync(
        true, context,
        [path, plain, done = std::move(done)](const QByteArray& key) mutable {
            if (key.size() == 32) {
                const QByteArray encrypted = encryptSessionPayload(plain, key);
                if (done) done(!encrypted.isEmpty() && writeCredentialsFile(path, encrypted));
                return;
            }
            // Keyring unavailable and no fallback key file exists - fail closed
            // to prevent storing unencrypted session cookies.
            if (done) done(false);
        });
}

void ZaloSession::loadCredentials(
    const QString& path, SessionCookieJar* jar, QObject* context,
    std::function<void(bool ok, const QString& imei, const QString& userAgent)> done) {
    QFile file(path);
    if (!jar || !file.open(QIODevice::ReadOnly)) {
        if (done) done(false, {}, {});
        return;
    }
    const QByteArray stored = file.readAll();
    const bool legacyPlaintext = !stored.startsWith(kSessionEncPrefix);
    QPointer<SessionCookieJar> safeJar(jar);
    auto finish = [path, stored, legacyPlaintext, context, safeJar,
                   done = std::move(done)](const QByteArray& plain) mutable {
        const QJsonObject root = QJsonDocument::fromJson(plain).object();
        const QString imei = root.value("imei").toString();
        SessionCookieJar* targetJar = safeJar.data();
        if (imei.isEmpty() || root.value("cookies").toArray().isEmpty() || !targetJar) {
            if (done) done(false, {}, {});
            return;
        }
        importCookies(targetJar, root.value("cookies").toArray());
        const QString userAgent = root.value("userAgent").toString(defaultUserAgent());
        if (done) done(true, imei, userAgent);
        if (legacyPlaintext && plain == stored) {
            obtainSessionKeyAsync(true, context, [path, plain](const QByteArray& key) {
                if (key.size() == 32) {
                    const QByteArray encrypted = encryptSessionPayload(plain, key);
                    if (!encrypted.isEmpty()) writeCredentialsFile(path, encrypted);
                }
            });
        }
    };
    if (legacyPlaintext) {
        finish(stored);
        return;
    }
    obtainSessionKeyAsync(false, context, [finish = std::move(finish), stored](const QByteArray& key) mutable {
        if (key.size() != 32) {
            finish({});
            return;
        }
        finish(decryptSessionPayload(stored, key));
    });
}

void ZaloSession::importCookies(SessionCookieJar* jar, const QJsonArray& cookies) {
    for (const QJsonValue& v : cookies) {
        const QJsonObject obj = v.toObject();
        QNetworkCookie cookie(obj.value("name").toString().toUtf8(), obj.value("value").toString().toUtf8());
        QString domain = obj.value("domain").toString(".chat.zalo.me");
        if (!domain.startsWith('.')) domain.prepend('.');
        cookie.setDomain(domain);
        cookie.setPath(obj.value("path").toString("/"));
        if (obj.contains("expires")) {
            cookie.setExpirationDate(QDateTime::fromSecsSinceEpoch(obj.value("expires").toVariant().toLongLong()));
        }
        jar->insertCookie(cookie);
    }
}

std::optional<ZaloSession::ApiBuild> ZaloSession::parseApiBuild(const QString& script, const QString& bundleName) {
    const auto build = Detail::parseApiBuild(script, bundleName);
    if (!build) return std::nullopt;
    return ApiBuild{build->type, build->version};
}

QStringList ZaloSession::chatBundleUrls(const QString& html) {
    return Detail::chatBundleUrls(html, apiUrl("host.chat"));
}

void ZaloSession::resolveApiBuild(const std::function<void()>& done) {
    QNetworkRequest req(QUrl(apiUrl("host.chat")));
    req.setTransferTimeout(8000);
    req.setRawHeader("User-Agent", m_userAgent.toUtf8());
    req.setRawHeader("Accept", "text/html");
    QNetworkReply* reply = m_nam->get(req);
    Detail::capReplySize(reply, Detail::kMaxJsonReplyBytes);
    const QPointer<ZaloSession> guard(this);
    connect(reply, &QNetworkReply::finished, this, [this, reply, guard, done]() {
        reply->deleteLater();
        if (!guard) return;
        const QString html = reply->error() == QNetworkReply::NoError ? QString::fromUtf8(reply->readAll()) : QString();
        static const QRegularExpression nameRe(QStringLiteral(R"(__ZaBUNDLENAME__\s*=\s*['"](\w+)['"])"));
        const QRegularExpressionMatch nameMatch = nameRe.match(html);
        const QString bundleName = nameMatch.hasMatch() ? nameMatch.captured(1) : QStringLiteral("WEB");
        const QStringList urls = chatBundleUrls(html);
        const QString cachedUrl = QSettings().value(QStringLiteral("api/bundleUrl")).toString();
        if (!cachedUrl.isEmpty() && urls.contains(cachedUrl)) {
            useStoredApiBuild();
            done();
            return;
        }
        probeApiBundles(urls, 0, bundleName, done);
    });
}

void ZaloSession::probeApiBundles(const QStringList& urls, int index, const QString& bundleName,
                                  const std::function<void()>& done) {
    if (index >= urls.size()) {
        useStoredApiBuild();
        done();
        return;
    }
    QNetworkRequest req(QUrl(urls.at(index)));
    req.setTransferTimeout(8000);
    req.setRawHeader("User-Agent", m_userAgent.toUtf8());
    req.setRawHeader("Accept", "*/*");
    QNetworkReply* reply = m_nam->get(req);
    Detail::capReplySize(reply, Detail::kMaxJsonReplyBytes);
    const QPointer<ZaloSession> guard(this);
    connect(reply, &QNetworkReply::finished, this, [this, reply, guard, urls, index, bundleName, done]() {
        reply->deleteLater();
        if (!guard) return;
        if (reply->error() == QNetworkReply::NoError) {
            const std::optional<ApiBuild> build = parseApiBuild(QString::fromUtf8(reply->readAll()), bundleName);
            if (build) {
                m_apiType = build->type;
                m_apiVersion = build->version;
                QSettings settings;
                settings.setValue(QStringLiteral("api/bundleUrl"), urls.at(index));
                settings.setValue(QStringLiteral("api/apiType"), m_apiType);
                settings.setValue(QStringLiteral("api/apiVersion"), m_apiVersion);
                done();
                return;
            }
        }
        probeApiBundles(urls, index + 1, bundleName, done);
    });
}

void ZaloSession::useStoredApiBuild() {
    QSettings settings;
    const int type = settings.value(QStringLiteral("api/apiType")).toInt();
    const int version = settings.value(QStringLiteral("api/apiVersion")).toInt();
    m_apiType = type > 0 ? type : kDefaultApiType;
    m_apiVersion = version > 0 ? version : kDefaultApiVersion;
}

void ZaloSession::login(const QString& imei, const QString& userAgent, const QString& language) {
    reset();
    const quint64 gen = ++m_sessionGen;
    m_imei = imei;
    m_userAgent = userAgent.isEmpty() ? defaultUserAgent() : userAgent;
    m_language = language.isEmpty() ? QStringLiteral("vi") : language;
    resolveApiBuild([this, gen]() {
        if (gen == m_sessionGen) requestLoginInfo(gen);
    });
}

void ZaloSession::requestLoginInfo(quint64 gen) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QJsonObject data{{"computer_name", "Web"}, {"imei", m_imei}, {"language", m_language}, {"ts", now}};
    const ZaloCrypto::ParamsEncryptor encryptor(m_apiType, m_imei, now);

    QMap<QString, QString> params{
        {"zcid", encryptor.zcid()},
        {"zcid_ext", encryptor.zcidExt()},
        {"enc_ver", encryptor.encVersion()},
        {"params", encryptor.encrypt(compactJson(data).toUtf8())},
        {"type", QString::number(m_apiType)},
        {"client_version", QString::number(m_apiVersion)},
    };
    const QString sign = ZaloCrypto::signKey("getlogininfo", params);

    QList<QPair<QString, QString>> query;
    for (auto it = params.cbegin(); it != params.cend(); ++it) query.append(qMakePair(it.key(), it.value()));
    query.append(qMakePair(QStringLiteral("signkey"), sign));
    query.append(qMakePair(QStringLiteral("nretry"), QStringLiteral("0")));

    QNetworkRequest req(makeUrl(apiUrl("url.wpa.loginInfo"), query));
    applyHeaders(req, false);
    QNetworkReply* reply = m_nam->get(req);
    Detail::capReplySize(reply, Detail::kMaxJsonReplyBytes);
    const QByteArray encryptKey = encryptor.encryptKey().toUtf8();
    connect(reply, &QNetworkReply::finished, this, [this, reply, encryptKey, gen]() {
        reply->deleteLater();
        if (gen != m_sessionGen) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool rejected = status == 401 || status == 403;
        const LoginStep httpStep = rejected ? LoginStep::Failed
                                            : classifyLoginHttp(status, reply->error() != QNetworkReply::NoError);
        if (httpStep == LoginStep::Unavailable) {
            emit loginUnavailable(reply->errorString());
            return;
        }
        if (httpStep == LoginStep::Failed) {
            emit loginFailed(reply->errorString());
            return;
        }
        if (!reply->isOpen()) {
            emit loginUnavailable(reply->errorString());
            return;
        }
        const QJsonObject outer = QJsonDocument::fromJson(reply->readAll()).object();
        bool ok = false;
        const QByteArray plain = outer.isEmpty() ? QByteArray()
            : ZaloCrypto::decodeRespAES(encryptKey, outer.value("data").toString(), &ok);
        const QJsonObject inner = QJsonDocument::fromJson(plain).object();
        const QJsonObject info = inner.value("data").toObject();
        const LoginStep bodyStep = classifyLoginBody(outer.isEmpty(), ok, inner.value("error_code").toInt(-1),
                                                     !info.value("zpw_enk").toString().isEmpty());
        if (bodyStep == LoginStep::Unavailable) {
            emit loginUnavailable(QStringLiteral("empty_response"));
            return;
        }
        if (bodyStep == LoginStep::Failed) {
            const QString msg = inner.value("error_message").toString(outer.value("error_message").toString());
            emit loginFailed(msg.isEmpty() ? QStringLiteral("session_invalid") : msg);
            return;
        }
        m_loginInfo = info;
        m_secretKey = info.value("zpw_enk").toString();
        m_uid = jsonIdText(info.value("uid"));
        requestServerInfo();
    });
}

namespace {
// Upstream 1.3.4: Zalo now expects sp_mtn/bkt/floatMenuPos in the signed
// getServerInfo query. Try the legacy query first, then fall back to the
// fully-signed one when the server returns no settings.
QList<QPair<QString, QString>> buildServerInfoQuery(const QString& imei, int apiType, int apiVersion,
                                                    bool signAll, int supportMaintenance, int bucketId) {
    QList<QPair<QString, QString>> query{
        {"imei", imei},
        {"type", QString::number(apiType)},
        {"client_version", QString::number(apiVersion)},
        {"computer_name", "Web"},
    };
    QMap<QString, QString> signParams;
    for (const auto& kv : std::as_const(query)) signParams.insert(kv.first, kv.second);
    if (signAll) {
        query.append(qMakePair(QStringLiteral("sp_mtn"), QString::number(supportMaintenance)));
        query.append(qMakePair(QStringLiteral("bkt"), QString::number(bucketId)));
        query.append(qMakePair(QStringLiteral("floatMenuPos"), QStringLiteral("null")));
        signParams.clear();
        for (const auto& kv : std::as_const(query)) signParams.insert(kv.first, kv.second);
    }
    query.append(qMakePair(QStringLiteral("signkey"), ZaloCrypto::signKey("getserverinfo", signParams)));
    return query;
}
} // namespace

void ZaloSession::requestServerInfo(int retryCount, bool signAll) {
    const auto query = buildServerInfoQuery(m_imei, m_apiType, m_apiVersion, signAll,
                                            m_drSupportMaintenance, m_drBucketId);
    QNetworkRequest req(makeUrl(apiUrl("url.wpa.serverInfo"), query, false));
    applyHeaders(req, false);
    QNetworkReply* reply = m_nam->get(req);
    Detail::capReplySize(reply, Detail::kMaxJsonReplyBytes);
    const QString keyAtStart = m_secretKey;
    const quint64 gen = m_sessionGen;
    connect(reply, &QNetworkReply::finished, this, [this, reply, retryCount, signAll, keyAtStart, gen]() {
        reply->deleteLater();
        if (gen != m_sessionGen) return;
        QJsonObject settings;
        QJsonObject data;
        if (reply->error() == QNetworkReply::NoError && reply->isOpen()) {
            data = QJsonDocument::fromJson(reply->readAll()).object().value("data").toObject();
            settings = data.value("setttings").toObject();
            if (settings.isEmpty()) settings = data.value("settings").toObject();
        }
        if (!data.isEmpty()) {
            const QJsonObject dr = settings.value("features").toObject().value("dr_config").toObject();
            if (!dr.isEmpty()) {
                m_drSupportMaintenance = dr.value("supportMaintenance").toVariant().toInt();
                m_drBucketId = dr.value("bucketId").toVariant().toInt();
            }
        }
        if (settings.isEmpty() && !signAll) {
            requestServerInfo(retryCount, true);
            return;
        }
        if (!settings.isEmpty()) {
            m_serverSettings = settings;
            m_extraVer = data.value("extra_ver").toObject();
        } else if (retryCount < 2 && !keyAtStart.isEmpty()) {
            QTimer::singleShot(1500, this, [this, retryCount, keyAtStart, gen]() {
                if (gen == m_sessionGen && !m_secretKey.isEmpty() && m_secretKey == keyAtStart) {
                    requestServerInfo(retryCount + 1, true);
                }
            });
        }
        if (retryCount == 0) emit loggedIn();
    });
}

QStringList ZaloSession::serviceUrls(const QString& service) const {
    const QJsonObject map = m_loginInfo.value("zpw_service_map_v3").toObject();
    if (service == QLatin1String("presence")) {
        QStringList out = apiUrl("presence.hosts").split(QLatin1Char('|'), Qt::SkipEmptyParts);
        for (const QJsonValue& v : map.value(QStringLiteral("profile")).toArray()) {
            const QString host = v.toString();
            if (!host.isEmpty() && !out.contains(host)) out.append(host);
        }
        return out;
    }
    QJsonArray urls = map.value(service).toArray();
    if (urls.isEmpty() && service == "friend_board") urls = map.value("friendboard").toArray();
    if (urls.isEmpty() && (service == "alias" || service == "friendboard" || service == "friend_board")) {
        urls = map.value("friend").toArray();
        if (urls.isEmpty()) urls = map.value("profile").toArray();
    }
    if (urls.isEmpty() && service == "boards") {
        urls = map.value("board").toArray();
        if (urls.isEmpty()) urls = QJsonArray{apiUrl("host.board")};
    }
    if (urls.isEmpty() && service == QLatin1String("group_poll")) {
        urls = map.value(QStringLiteral("group")).toArray();
    }
    if (urls.isEmpty() && service == QLatin1String("group_cloud_message")) {
        urls = QJsonArray{apiUrl("host.ttgroup")};
    }
    if (urls.isEmpty() && service == QLatin1String("settings")) {
        urls = QJsonArray{QStringLiteral("https://wpa.chat.zalo.me")};
    }
    if (urls.isEmpty() && service == QLatin1String("aext")) {
        urls = QJsonArray{QStringLiteral("https://aextra-wpa.chat.zalo.me")};
    }
    QStringList out;
    for (const QJsonValue& v : urls) {
        const QString url = v.toString();
        if (!url.isEmpty() && !out.contains(url)) out << url;
    }
    return out;
}

QString ZaloSession::serviceUrl(const QString& service) const {
    const QStringList urls = serviceUrls(service);
    return urls.isEmpty() ? QString() : urls.at(qBound(0, m_preferredHost.value(service), int(urls.size()) - 1));
}

void ZaloSession::preconnect() {
    if (!m_nam) return;
    QSet<QString> hosts;
    for (const QString& service : {QStringLiteral("chat"), QStringLiteral("group"), QStringLiteral("file")}) {
        const QUrl url(serviceUrl(service));
        if (url.scheme() == QLatin1String("https") && !url.host().isEmpty()) hosts.insert(url.host());
    }
    if (hosts.isEmpty()) return;
    QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    ssl.setAllowedNextProtocols({QSslConfiguration::NextProtocolHttp1_1});
    for (const QString& host : std::as_const(hosts)) m_nam->connectToHostEncrypted(host, 443, ssl);
}

ZaloSession::LoginStep ZaloSession::classifyLoginHttp(int httpStatus, bool transportError) {
    // A proxy/captive-portal reply has a non-zero HTTP status but is a
    // transport-level failure — treat it as temporarily unavailable instead of
    // a bad session (which would delete the saved credentials).
    if (httpStatus == 429 || httpStatus >= 500 || transportError) return LoginStep::Unavailable;
    return LoginStep::Proceed;
}

ZaloSession::LoginStep ZaloSession::classifyLoginBody(bool outerEmpty, bool decrypted, int errorCode, bool hasSessionKey) {
    if (outerEmpty) return LoginStep::Unavailable;
    if (!decrypted || errorCode != 0 || !hasSessionKey) return LoginStep::Failed;
    return LoginStep::Proceed;
}

bool ZaloSession::isFailoverError(int networkError, int httpStatus) {
    if (httpStatus == 404 || httpStatus == 502 || httpStatus == 503 || httpStatus == 504) return true;
    switch (networkError) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::TimeoutError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::SslHandshakeFailedError:
        return true;
    default:
        return false;
    }
}

QUrl ZaloSession::makeUrl(const QString& base, const QList<QPair<QString, QString>>& query, bool withVersion) const {
    QList<QPair<QString, QString>> items;
    if (withVersion) {
        items.append(qMakePair(QStringLiteral("zpw_ver"), QString::number(m_apiVersion)));
        items.append(qMakePair(QStringLiteral("zpw_type"), QString::number(m_apiType)));
    }
    items.append(query);
    QByteArray encoded = base.toUtf8();
    if (!items.isEmpty()) {
        encoded.append(base.contains('?') ? '&' : '?');
        encoded.append(encodeQuery(items));
    }
    return QUrl::fromEncoded(encoded, QUrl::StrictMode);
}

void ZaloSession::applyHeaders(QNetworkRequest& req, bool isPost) const {
    req.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent.isEmpty() ? defaultUserAgent() : m_userAgent);
    if (isPost) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    }
    req.setRawHeader("Accept", "application/json, text/plain, */*");
    req.setRawHeader("Accept-Language", "vi-VN,vi;q=0.9,en-US;q=0.8,en;q=0.7");
    req.setRawHeader("Origin", apiUrl("host.chat.bare").toUtf8());
    req.setRawHeader("Referer", apiUrl("host.chat").toUtf8());
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
}

void ZaloSession::apiGet(const QString& service, const QString& path, const QJsonObject& params, Callback cb,
                         bool alwaysSendParams) {
    sendApi(service, path, false, params, cb,
            alwaysSendParams ? QHash<QString, QString>{{"__params_in_query", "1"}} : QHash<QString, QString>{}, -1);
}

void ZaloSession::apiPost(const QString& service, const QString& path, const QJsonObject& params, Callback cb,
                          const QHash<QString, QString>& extraQuery) {
#ifdef SEN_TESTING
    if (m_apiPostObserver) m_apiPostObserver(path, params);
#endif
    sendApi(service, path, true, params, cb, extraQuery, -1);
}

void ZaloSession::sendApi(const QString& service, const QString& path, bool post, const QJsonObject& params,
                          Callback cb, const QHash<QString, QString>& extraQuery, int hostIndex) {
    const QStringList hosts = serviceUrls(service);
    if (m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    if (hosts.isEmpty()) {
        logRealtime(QStringLiteral("no host for service \"%1\" (%2)").arg(service, path));
        cb(false, {}, QStringLiteral("service_unavailable"), -1);
        return;
    }
    const int first = qBound(0, m_preferredHost.value(service), int(hosts.size()) - 1);
    const int attempt = hostIndex < 0 ? 0 : hostIndex;
    const int index = (first + attempt) % hosts.size();
    const int maxAttempts = qMax(int(hosts.size()), 2);
    const QString base = hosts.at(index);

    const bool rawParams = extraQuery.contains("__raw_params");
    const QString encrypted = ZaloCrypto::encodeAES(
        m_secretKey, rawParams ? extraQuery.value("__raw_params").toUtf8() : compactJson(params).toUtf8());
    const bool paramsInQuery = !post || extraQuery.value("__params_in_query") == "1";
    QList<QPair<QString, QString>> query;
    for (auto it = extraQuery.cbegin(); it != extraQuery.cend(); ++it) {
        if (!it.key().startsWith("__")) query.append(qMakePair(it.key(), it.value()));
    }
    if (paramsInQuery && (post || rawParams || !params.isEmpty() || extraQuery.contains("__params_in_query"))) query.append(qMakePair(QStringLiteral("params"), encrypted));

    QNetworkRequest req(makeUrl(base + path, query));
    applyHeaders(req, post);
    QNetworkReply* reply = post ? m_nam->post(req, paramsInQuery ? QByteArray() : encodeQuery({{"params", encrypted}}))
                                : m_nam->get(req);
    Detail::capReplySize(reply, Detail::kMaxJsonReplyBytes);
    const QString keyAtStart = m_secretKey;
    const quint64 gen = m_sessionGen;
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, cb, service, path, post, params, extraQuery, attempt, index, hosts, maxAttempts, keyAtStart, gen]() {
        if (gen != m_sessionGen || m_secretKey.isEmpty() || m_secretKey != keyAtStart) {
            reply->deleteLater();
            cb(false, {}, QStringLiteral("not_logged_in"), -1);
            return;
        }
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool transient = isFailoverError(reply->error(), status) || status == 404 || status == 429;
        // Upstream 1.3.2: a timed-out POST may already have reached the server.
        // Retrying it duplicates the message; only retry connection-level failures.
        const int netError = reply->error();
        const bool connectPhase = netError == QNetworkReply::ConnectionRefusedError
            || netError == QNetworkReply::HostNotFoundError
            || netError == QNetworkReply::ProxyConnectionRefusedError
            || netError == QNetworkReply::TemporaryNetworkFailureError;
        const bool mayHaveLanded = post && status == 0 && netError != QNetworkReply::NoError && !connectPhase;
        if ((netError != QNetworkReply::NoError || status == 404 || status == 429)
            && transient && !mayHaveLanded && attempt + 1 < maxAttempts) {
            reply->deleteLater();
            if (attempt + 1 < int(hosts.size())) {
                sendApi(service, path, post, params, cb, extraQuery, attempt + 1);
            } else {
                QTimer::singleShot(600, this, [this, service, path, post, params, extraQuery, attempt, cb, keyAtStart, gen]() {
                    if (gen != m_sessionGen || m_secretKey.isEmpty() || m_secretKey != keyAtStart) {
                        cb(false, {}, QStringLiteral("not_logged_in"), -1);
                        return;
                    }
                    sendApi(service, path, post, params, cb, extraQuery, attempt + 1);
                });
            }
            return;
        }
        if (reply->error() == QNetworkReply::NoError) m_preferredHost[service] = index;
        handleApiReply(reply, cb);
    });
}

void ZaloSession::handleApiReply(QNetworkReply* reply, Callback cb) {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError || !reply->isOpen()) {
        cb(false, {}, reply->errorString(), -1);
        return;
    }
    const QJsonObject outer = QJsonDocument::fromJson(reply->readAll()).object();
    const int outerCode = outer.value("error_code").toInt(-1);
    if (outerCode != 0) {
        cb(false, parseMaybeJsonString(outer.value("data")), outer.value("error_message").toString(), outerCode);
        return;
    }
    const QJsonValue rawData = outer.value("data");
    if (!rawData.isString()) {
        cb(true, rawData, QString(), 0);
        return;
    }
    struct DecodedApiReply {
        bool ok{false};
        bool innerEmpty{true};
        int innerCode{-1};
        QJsonValue data;
        QString errMsg;
    };
    const auto decodePayload = [](const auto& key, const QString& payload) {
        DecodedApiReply res;
        const QByteArray plain = ZaloCrypto::decodeAES(key, payload, &res.ok);
        const QJsonObject inner = QJsonDocument::fromJson(plain).object();
        res.innerEmpty = inner.isEmpty();
        if (!res.ok || res.innerEmpty) return res;
        res.innerCode = inner.value("error_code").toInt(-1);
        res.errMsg = inner.value("error_message").toString();
        res.data = (res.innerCode == 0) ? parseMaybeJsonString(inner.value("data")) : inner.value("data");
        return res;
    };
    const auto dispatchReply = [](const Callback& fn, const DecodedApiReply& res) {
        if (!res.ok || res.innerEmpty) {
            fn(false, {}, QStringLiteral("decrypt_failed"), -1);
            return;
        }
        if (res.innerCode != 0) {
            fn(false, res.data, res.errMsg, res.innerCode);
            return;
        }
        fn(true, res.data, QString(), 0);
    };
    const QString encoded = rawData.toString();
    if (encoded.size() > 32768) {
        const auto secretKey = m_secretKey;
        const quint64 gen = m_sessionGen;
        QPointer<ZaloSession> self(this);
        QThreadPool::globalInstance()->start([self, secretKey, gen, encoded, cb, decodePayload, dispatchReply]() {
            const DecodedApiReply res = decodePayload(secretKey, encoded);
            QObject* app = QCoreApplication::instance();
            if (!app) return;
            QMetaObject::invokeMethod(
                app,
                [self, secretKey, gen, cb, res, dispatchReply]() {
                    if (!self || gen != self->m_sessionGen || self->m_secretKey != secretKey) return;
                    dispatchReply(cb, res);
                },
                Qt::QueuedConnection);
        });
        return;
    }
    dispatchReply(cb, decodePayload(m_secretKey, encoded));
}

void ZaloSession::fetchAccountInfo(Callback cb) {
    apiGet("profile", apiRoute("social.profile.me-v2"), {}, cb);
}

void ZaloSession::fetchFriends(Callback cb) {
    apiGet("profile", apiRoute("social.friend.getfriends"),
           {{"incInvalid", 1}, {"page", 1}, {"count", 20000}, {"avatar_size", 120}, {"actiontime", 0}, {"imei", m_imei}},
           cb);
}

void ZaloSession::fetchGroupIds(Callback cb) {
    apiGet("group_poll", apiRoute("group.getlg.v4"), {}, cb);
}

void ZaloSession::fetchGroupInfo(const QStringList& groupIds, Callback cb) {
    QJsonObject verMap;
    for (const QString& id : groupIds) verMap.insert(id, 0);
    apiPost("group", apiRoute("group.getmg-v2"), {{"gridVerMap", compactJson(verMap)}}, cb);
}

void ZaloSession::fetchPinnedConversations(Callback cb) {
    apiGet("conversation", apiRoute("pinconvers.list"), {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchUserInfo(const QStringList& userIds, Callback cb) {
    QJsonArray ids;
    for (const QString& id : userIds) ids.append(id.contains('_') ? id : id + "_0");
    apiPost("profile", apiRoute("social.friend.getprofiles.v2"),
            {{"phonebook_version", m_extraVer.value("phonebook").toVariant().toLongLong()},
             {"friend_pversion_map", ids},
             {"avatar_size", 120},
             {"language", m_language},
             {"show_online_status", 1},
             {"imei", m_imei}},
            cb);
}

void ZaloSession::fetchFullAvatar(const QString& userId, Callback cb) {
    apiGet("profile", apiRoute("social.profile.avatar"), {{"fid", userId}, {"imei", m_imei}}, cb);
}

void ZaloSession::setFetchCursor(const QString& lastActionId, const QString& lastActionIdOther) {
    m_fetchCursor = lastActionId;
    m_fetchCursorOther = lastActionIdOther;
}

void ZaloSession::fetchLastMessages(const QStringList& threadIds, const QSet<QString>& groupIds, Callback cb) {
    QJsonObject map;
    if (threadIds.size() <= 25) {
        for (const QString& id : threadIds) map.insert(id + (groupIds.contains(id) ? "_1" : "_0"), QStringLiteral("1"));
    }
    fetchLastMessagesWithMap(map, cb);
}

void ZaloSession::fetchLastMessagesWithMap(const QJsonObject& map, Callback cb) {
    QJsonObject params{{"threadIdLocalMsgId", compactJson(map)}, {"imei", m_imei}};
    // Replay everything the PC has not seen yet instead of only a snapshot.
    if (!m_fetchCursor.isEmpty()) params.insert(QStringLiteral("lastActionId"), m_fetchCursor);
    if (!m_fetchCursorOther.isEmpty()) params.insert(QStringLiteral("lastActionIdOther"), m_fetchCursorOther);
    apiGet("conversation", apiRoute("preloadconvers.get-last-msgs"), params, cb);
}

void ZaloSession::fetchLastSeen(const QStringList& groupIds, const QStringList& userIds, Callback cb) {
    const QJsonObject param{{"group", QJsonArray::fromStringList(groupIds)}, {"oneone", QJsonArray::fromStringList(userIds)}};
    apiGet("chat", apiRoute("preloadconvers.get-last-seen"), {{"param", compactJson(param)}}, cb);
}

QJsonArray ZaloSession::readPointsOf(const QJsonObject& data) {
    QJsonArray points;
    auto take = [&points](const QJsonValue& v) {
        for (const QJsonValue& e : v.toArray()) points.append(e);
    };
    take(data.value("clearUnreads"));
    take(data.value("clearUnreadInfo"));
    take(data.value("statusMap").toObject().value("clearUnreads"));
    if (points.isEmpty() && data.value("data").isObject()) return readPointsOf(data.value("data").toObject());
    return points;
}

void ZaloSession::fetchMessageById(const QString& threadId, const QString& msgId, Callback cb) {
    if (threadId.isEmpty() || msgId.isEmpty()) {
        cb(false, {}, QStringLiteral("empty_request"), -1);
        return;
    }
    // Zalo Web's dedicated "jump to message" cloud request.
    QJsonObject params{
        {"groupId", threadId},
        {"globalMsgId", msgId},
        {"count", 50},
        {"msgJump", 1},
        {"msgIds", QJsonArray()},
        {"src", -1},
    };
    apiGet("group_cloud_message", apiRoute("cm.rgetv2"), params, cb);
}

void ZaloSession::fetchCloudHistory(const QString& threadId, bool isMyCloud, const QString& beforeMsgId, int count,
                                    Callback cb, bool useOldStorage) {
    const bool hasCursor = !beforeMsgId.isEmpty() && beforeMsgId != QLatin1String("0");
    const QString globalMsgId = useOldStorage
        ? (hasCursor ? beforeMsgId : QStringLiteral("9223372036854775808"))
        : (hasCursor ? beforeMsgId : QStringLiteral("0"));
    QJsonObject params{
        {"groupId", threadId},
        {"globalMsgId", globalMsgId},
        {"count", count},
        {"msgIds", QJsonArray()},
        {"imei", m_imei},
        {"src", (!useOldStorage && !hasCursor) ? 1 : 3},
    };
    if (isMyCloud) params["isOA"] = 1;
    sendApi("group_cloud_message", useOldStorage ? apiRoute("cm.getoldv2") : apiRoute("cm.getrecentv2"), false, params, cb,
            {{"nretry", "0"}}, -1);
}

void ZaloSession::sendQuote(const QString& threadId, bool isGroup, const QString& text, const QJsonObject& quoted,
                            Callback cb, const QString& cliMsgId, const QJsonArray& styles,
                            const QJsonArray& mentions, qint64 ttl) {
    const QJsonValue content = quoted.value("content");
    QString qmsgOwner = jsonIdText(quoted.value("uidFrom"));
    if (qmsgOwner.isEmpty() || qmsgOwner == QLatin1String("0")) {
        qmsgOwner = !m_uid.isEmpty() ? m_uid : (!isGroup ? threadId : QStringLiteral("0"));
    }
    const QJsonValue qmsgId = quoted.value("msgId");
    QJsonValue qmsgCliId = quoted.value("cliMsgId");
    const QString qmsgCliIdStr = jsonIdText(qmsgCliId);
    if (qmsgCliIdStr.isEmpty() || qmsgCliIdStr == QLatin1String("0")) {
        qmsgCliId = qmsgId;
    }
    QJsonObject params{
        {"message", text},
        {"clientId", cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong()},
        {"qmsgOwner", qmsgOwner},
        {"qmsgId", qmsgId},
        {"qmsgCliId", qmsgCliId},
        {"qmsgType", clientMessageType(quoted.value("msgType").toString())},
        {"qmsgTs", quoted.value("ts")},
        {"qmsg", content.isString() ? content.toString() : QString()},
        {"qmsgTTL", quoted.value("ttl").toInt(0)},
        {"ttl", ttl},
    };
    if (isGroup) {
        QJsonObject attach;
        if (content.isObject()) {
            attach = content.toObject();
            attach["thumbUrl"] = attach.value("thumb");
            attach["oriUrl"] = attach.value("href");
            attach["normalUrl"] = attach.value("href");
        } else if (quoted.value("propertyExt").isObject()) {
            attach = quoted.value("propertyExt").toObject();
        }
        params["grid"] = threadId;
        params["visibility"] = 0;
        params["qmsgAttach"] = compactJson(attach);
        if (const QString info = mentionInfoJson(mentions, text.size()); !info.isEmpty()) params["mentionInfo"] = info;
        if (const QString props = textPropertiesJson(styles); !props.isEmpty()) params["textProperties"] = props;
        apiPost("group", apiRoute("group.quote"), params, cb);
    } else {
        params["toid"] = threadId;
        params["imei"] = m_imei;
        if (const QString props = textPropertiesJson(styles); !props.isEmpty()) params["textProperties"] = props;
        apiPost("chat", apiRoute("message.quote"), params, cb);
    }
}

void ZaloSession::setUnreadMark(const QString& threadId, bool isGroup, bool unread, Callback cb) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString mine = isGroup ? "convsGroup" : "convsUser";
    const QString other = isGroup ? "convsUser" : "convsGroup";
    QJsonObject inner;
    if (unread) {
        inner[mine] = QJsonArray{QJsonObject{{"id", threadId}, {"cliMsgId", QString::number(now)}, {"fromUid", "0"},
                                             {"ts", now}}};
        inner[other] = QJsonArray();
        inner["imei"] = m_imei;
    } else {
        inner[mine] = QJsonArray{threadId};
        inner[other] = QJsonArray();
        inner[mine + "Data"] = QJsonArray{QJsonObject{{"id", threadId}, {"ts", now}}};
        inner[other + "Data"] = QJsonArray();
    }
    apiPost("conversation", unread ? apiRoute("conv.addUnreadMark") : apiRoute("conv.removeUnreadMark"),
            {{"param", compactJson(inner)}}, cb);
}

void ZaloSession::deleteConversation(const QString& threadId, bool isGroup, const QJsonObject& lastMsg, Callback cb) {
    QJsonObject params{
        {"cliMsgId", QString::number(QDateTime::currentMSecsSinceEpoch())},
        {"conver", QJsonObject{{"ownerId", lastMsg.value("uidFrom")},
                               {"cliMsgId", lastMsg.value("cliMsgId")},
                               {"globalMsgId", lastMsg.value("msgId")}}},
        {"onlyMe", 1},
        {"imei", m_imei},
    };
    params[isGroup ? "grid" : "toid"] = threadId;
    apiPost(isGroup ? "group" : "chat", isGroup ? apiRoute("group.deleteconver") : apiRoute("message.deleteconver"), params, cb,
            {{"nretry", "0"}});
}

void ZaloSession::setMute(const QString& threadId, bool isGroup, qint64 seconds, Callback cb) {
    apiPost("profile", apiRoute("social.profile.setmute"),
            {{"toid", threadId}, {"duration", seconds == 0 ? -1 : seconds}, {"action", seconds == 0 ? 3 : 1},
             {"startTime", QDateTime::currentSecsSinceEpoch()}, {"muteType", isGroup ? 2 : 1}, {"imei", m_imei}},
            cb);
}

QString ZaloSession::textPropertiesJson(const QJsonArray& styles) {
    QJsonArray valid;
    for (const QJsonValue& v : styles) {
        const QJsonObject o = v.toObject();
        const int start = o.value("start").toInt(-1);
        const int len = o.value("len").toInt();
        const QString st = o.value("st").toString();
        if (start < 0 || len <= 0 || st.isEmpty()) continue;
        valid.append(QJsonObject{{"start", start}, {"len", len}, {"st", st}});
    }
    if (valid.isEmpty()) return {};
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"styles", valid}, {"ver", 0}}).toJson(QJsonDocument::Compact));
}

void ZaloSession::sendText(const QString& threadId, bool isGroup, const QString& text, Callback cb,
                           const QString& cliMsgId, const QJsonArray& styles, qint64 ttl) {
    const qint64 clientId = cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong();
    QJsonObject params{{"message", text}, {"clientId", clientId}, {"ttl", ttl}};
    const QString props = textPropertiesJson(styles);
    if (!props.isEmpty()) params.insert("textProperties", props);
    if (isGroup) {
        params.insert("visibility", 0);
        params.insert("grid", threadId);
        apiPost("group", apiRoute("group.sendmsg"), params, cb, {{"nretry", "0"}});
    } else {
        params.insert("imei", m_imei);
        params.insert("toid", threadId);
        apiPost("chat", apiRoute("message.sms"), params, cb, {{"nretry", "0"}});
    }
}

QString ZaloSession::normalizePhoneForSearch(const QString& phone) {
    const QString trimmed = phone.trimmed();
    const bool hadPlus = trimmed.startsWith(QLatin1Char('+'));
    bool hadInternationalPrefix = false;
    QString digits;
    digits.reserve(trimmed.size());
    for (const QChar ch : trimmed) {
        if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) digits.append(ch);
    }
    if (!hadPlus && digits.startsWith(QLatin1String("00")) && digits.size() > 11) {
        digits.remove(0, 2);
        hadInternationalPrefix = true;
    }
    if (digits.startsWith(QLatin1String("840")) && digits.size() == 12) {
        return QStringLiteral("84") + digits.mid(3);
    }
    if (!hadPlus && !hadInternationalPrefix && digits.startsWith(QLatin1Char('0')) && digits.size() >= 9 && digits.size() <= 11) {
        return QStringLiteral("84") + digits.mid(1);
    }
    if (!hadPlus && !hadInternationalPrefix && !digits.startsWith(QLatin1Char('0')) && digits.size() == 9) {
        return QStringLiteral("84") + digits;
    }
    return digits;
}

void ZaloSession::findUserByPhone(const QString& phone, Callback cb) {
    const QString normalized = normalizePhoneForSearch(phone);
    apiGet("friend", apiRoute("friend.profile.get"),
           {{"phone", normalized}, {"avatar_size", 240}, {"language", m_language}, {"imei", m_imei}, {"reqSrc", 40}},
           cb);
}

void ZaloSession::sendFriendRequest(const QString& userId, const QString& message, Callback cb) {
    apiPost("friend", apiRoute("friend.sendreq"),
            {{"toid", userId},
             {"msg", message},
             {"reqsrc", 30},
             {"imei", m_imei},
             {"language", m_language},
             {"srcParams", compactJson({{"uidTo", userId}})}},
            cb);
}

void ZaloSession::createGroup(const QString& name, const QStringList& members, Callback cb) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonArray memberArr;
    QJsonArray memberTypes;
    for (const QString& m : members) {
        memberArr.append(m);
        memberTypes.append(-1);
    }
    QJsonObject params{
        {"clientId", now},
        {"gname", name.isEmpty() ? QString::number(now) : name},
        {"gdesc", QJsonValue::Null},
        {"members", memberArr},
        {"membersTypes", memberTypes},
        {"nameChanged", name.isEmpty() ? 0 : 1},
        {"createLink", 1},
        {"clientLang", m_language},
        {"imei", m_imei},
        {"zsource", 601},
    };
    apiPost("group", apiRoute("group.create.v2"), params, cb, {{"__params_in_query", "1"}});
}

void ZaloSession::sendReactSeen(const QString& threadId, bool isGroup, const QStringList& reactionIds, Callback cb) {
    if (threadId.isEmpty() || reactionIds.isEmpty()) return;
    QJsonArray infos;
    for (const QString& id : reactionIds) {
        QJsonObject info{{"msgIds", QJsonArray{id}}};
        info.insert(isGroup ? QStringLiteral("groupId") : QStringLiteral("uid"), threadId);
        infos.append(info);
    }
    apiPost("reaction", isGroup ? apiRoute("group.react_seen") : apiRoute("message.react_seen"),
            QJsonObject{{"seenInfos", infos}, {"imei", m_imei}}, cb);
}

void ZaloSession::addReaction(const QString& threadId, bool isGroup, const QJsonObject& msg, const QString& rIcon,
                              int rType, Callback cb) {
    const QString mType = msg.value("msgType").toString();
    const int reactMsgType = (mType == "chat.sticker" || msg.contains("stickerId")) ? 5 : 1;
    const QJsonObject message{
        {"rMsg", QJsonArray{QJsonObject{{"gMsgID", msg.value("msgId").toVariant().toLongLong()},
                                        {"cMsgID", msg.value("cliMsgId").toVariant().toLongLong()},
                                        {"msgType", reactMsgType}}}},
        {"rIcon", rIcon},
        {"rType", rType},
        {"source", 6},
    };
    QJsonObject params{
        {"react_list", QJsonArray{QJsonObject{{"message", compactJson(message)},
                                              {"clientId", QDateTime::currentMSecsSinceEpoch()}}}},
    };
    if (isGroup) {
        params["grid"] = threadId;
        params["imei"] = m_imei;
    } else {
        params["toid"] = threadId;
    }
    apiPost("reaction", isGroup ? apiRoute("group.reaction") : apiRoute("message.reaction"), params, cb);
}

void ZaloSession::undoMessage(const QString& threadId, bool isGroup, const QJsonObject& msg, Callback cb) {
    QJsonObject params{
        {"msgId", msg.value("msgId")},
        {"clientId", QDateTime::currentMSecsSinceEpoch()},
        {"cliMsgIdUndo", msg.value("cliMsgId")},
    };
    if (isGroup) {
        params["grid"] = threadId;
        params["visibility"] = 0;
        params["imei"] = m_imei;
    } else {
        params["toid"] = threadId;
    }
    if (isGroup) apiPost("group", apiRoute("group.undomsg"), params, cb);
    else apiPost("chat", apiRoute("message.undo"), params, cb);
}

void ZaloSession::deleteMessage(const QString& threadId, bool isGroup, const QJsonObject& msg, bool onlyMe,
                                Callback cb) {
    QString owner = jsonIdText(msg.value("uidFrom"));
    if (owner == "0") owner = m_uid;
    QJsonObject params{
        {isGroup ? "grid" : "toid", threadId},
        {"cliMsgId", QDateTime::currentMSecsSinceEpoch()},
        {"msgs", QJsonArray{QJsonObject{{"cliMsgId", jsonIdText(msg.value("cliMsgId"))},
                                        {"globalMsgId", jsonIdText(msg.value("msgId"))},
                                        {"ownerId", owner},
                                        {"destId", threadId}}}},
        {"onlyMe", onlyMe ? 1 : 0},
    };
    if (!isGroup) params["imei"] = m_imei;
    if (isGroup) apiPost("group", apiRoute("group.deletemsg"), params, cb);
    else apiPost("chat", apiRoute("message.delete"), params, cb);
}

void ZaloSession::sendSeen(const QString& threadId, bool isGroup, const QJsonArray& msgs, Callback cb) {
    if (msgs.isEmpty() || threadId.isEmpty()) return;
    auto flag = [](const QJsonValue& v) { return v.isUndefined() || v.isNull() ? -1 : 0; };
    QJsonArray data;
    QJsonArray msgIds;
    for (const QJsonValue& v : msgs) {
        const QJsonObject m = v.toObject();
        const QString idTo = jsonIdText(m.value("idTo"));
        const QString msgId = jsonIdText(m.value("msgId"));
        bool ok = false;
        qint64 numId = msgId.toLongLong(&ok);
        if (ok && numId > 0) {
            msgIds.append(numId);
        }
        qint64 ts = m.value("ts").toVariant().toLongLong();
        if (ts <= 0) ts = m.value("sendDttm").toVariant().toLongLong();
        if (ts <= 0) ts = -1;
        data.append(QJsonObject{
            {"cmi", jsonIdText(m.value("cliMsgId"))},
            {"gmi", msgId},
            {"si", jsonIdText(m.value("uidFrom"))},
            {"di", isGroup || idTo != m_uid ? idTo : QStringLiteral("0")},
            {"mt", m.value("msgType").toString()},
            {"st", flag(m.value("st"))},
            {"at", flag(m.value("at"))},
            {"cmd", flag(m.value("cmd"))},
            {"ts", ts},
        });
    }
    QJsonObject infos{{"data", data}, {isGroup ? "grid" : "senderId", threadId}};
    QJsonObject params{{"msgInfos", compactJson(infos)}};
    if (isGroup) params["imei"] = m_imei;
    if (isGroup) apiPost("group", apiRoute("group.seenv2"), params, cb, {{"nretry", "0"}});
    else apiPost("chat", apiRoute("message.seenv2"), params, cb, {{"nretry", "0"}});

    if (!msgIds.isEmpty()) {
        QJsonObject v1Params;
        v1Params.insert("msg_ids", msgIds);
        auto noop = [](bool, const QJsonValue&, const QString&, int) {};
        if (isGroup) {
            v1Params.insert("grid", threadId.toLongLong());
            apiPost("group", apiRoute("group.seen"), v1Params, noop, {{"nretry", "0"}});
        } else {
            v1Params.insert("senderId", threadId.toLongLong());
            apiPost("chat", apiRoute("message.seen"), v1Params, noop, {{"nretry", "0"}});
        }
    }
}

void ZaloSession::sendTyping(const QString& threadId, bool isGroup, Callback cb) {
    QJsonObject params{{isGroup ? "grid" : "toid", threadId}, {"imei", m_imei}};
    if (!isGroup) params["destType"] = 3;
    if (isGroup) apiPost("group", apiRoute("group.typing"), params, cb);
    else apiPost("chat", apiRoute("message.typing"), params, cb);
}

void ZaloSession::searchStickers(const QString& keyword, Callback cb) {
    apiGet("sticker", apiRoute("message.sticker.suggest.stickers"),
           {{"keyword", keyword}, {"gif", 1}, {"guggy", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchStickerDetail(qint64 stickerId, Callback cb) {
    apiGet("sticker", apiRoute("message.sticker.sticker_detail"), {{"sid", stickerId}}, cb);
}

void ZaloSession::fetchStickerCategories(Callback cb) {
    sendApi("sticker", apiRoute("message.sticker.category.list.v2"), false, {}, cb, {{"__raw_params", QString()}}, -1);
}

void ZaloSession::fetchPersonalStickerList(Callback cb) {
    apiGet("sticker", apiRoute("message.sticker.personalized.list"), {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchStickerCategoryDetail(int cateId, Callback cb) {
    apiGet("sticker", apiRoute("message.sticker.category.detail"), {{"cid", cateId}}, cb);
}

void ZaloSession::fetchCategoryStickers(qint64 cateId, Callback cb) {
    sendApi("sticker", apiRoute("message.sticker.category.sticker_detail"), false, {}, cb,
            {{"__raw_params", QStringLiteral("{\"cid\":\"%1\"}").arg(cateId)}}, -1);
}

void ZaloSession::searchStickerIds(const QString& keyword, int limit, Callback cb) {
    apiGet("sticker", apiRoute("message.sticker.search"),
           {{"keyword", keyword}, {"limit", limit}, {"srcType", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchFriendOnlines(Callback cb) {
    apiGet("presence", apiRoute("social.friend.onlines"), {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchLastOnline(const QString& userId, Callback cb) {
    apiGet("profile", apiRoute("social.profile.lastOnline"), {{"uid", userId}, {"conv_type", 1}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchProfileRank(const QString& userId, Callback cb) {
    apiGet("profile", apiRoute("social.profile.getrank"), {{"profile_id", userId}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchLabels(Callback cb) {
    apiGet("label", apiRoute("convlabel.get"), {{"imei", m_imei}}, cb);
}

void ZaloSession::fetchFriendRecommendations(Callback cb) {
    apiGet("friend", apiRoute("friend.recommendsv2.list"), {{"imei", m_imei}}, cb);
}

void ZaloSession::acceptFriendRequest(const QString& userId, Callback cb) {
    apiPost("friend", apiRoute("friend.accept"), {{"fid", userId}, {"language", m_language}}, cb);
}

void ZaloSession::rejectFriendRequest(const QString& userId, Callback cb) {
    apiPost("friend", apiRoute("friend.reject"), {{"fid", userId}}, cb);
}

void ZaloSession::fetchSentFriendRequests(Callback cb) {
    apiGet("friend", apiRoute("friend.requested.list"), {{"imei", m_imei}}, cb, true);
}

void ZaloSession::undoFriendRequest(const QString& userId, Callback cb) {
    apiPost("friend", apiRoute("friend.undo"), {{"fid", userId}}, cb);
}

void ZaloSession::findUserByUsername(const QString& username, Callback cb) {
    apiGet("friend", apiRoute("friend.search.by-user-name"), {{"user_name", username}, {"avatar_size", 240}}, cb);
}

void ZaloSession::fetchAvatarList(Callback cb) {
    apiGet("profile", apiRoute("social.avatar-list"),
           {{"page", 1}, {"albumId", "0"}, {"count", 50}, {"imei", m_imei}}, cb);
}

void ZaloSession::reuseAvatar(const QString& photoId, Callback cb) {
    apiGet("profile", apiRoute("social.reuse-avatar"),
           {{"photoId", photoId}, {"isPostSocial", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::deleteAvatarPhotos(const QStringList& photoIds, Callback cb) {
    QJsonArray delPhotos;
    for (const QString& id : photoIds) delPhotos.append(QJsonObject{{"photoId", id}});
    const QString delJson = QString::fromUtf8(QJsonDocument(delPhotos).toJson(QJsonDocument::Compact));
    apiGet("profile", apiRoute("social.del-avatars"), {{"delPhotos", delJson}, {"imei", m_imei}}, cb);
}

void ZaloSession::pullMobileMessages(const QString& pcName, const QString& publicKey, qint64 fromSeqId,
                                     qint64 minSeqId, bool isRetry, Callback cb, const QString& tempKey) {
    const qint64 seqId = fromSeqId > 0 ? (fromSeqId + 1) : 0;
    apiGet("file", apiRoute("message.pull_mobile_msg"),
           {{"pc_name", pcName}, {"public_key", publicKey}, {"from_seq_id", seqId}, {"is_retry", isRetry ? 1 : 0},
            {"min_seq_id", minSeqId}, {"temp_key", tempKey}, {"imei", m_imei}},
           cb);
}

void ZaloSession::cancelPullMobileMessages(const QString& pcName, const QString& publicKey, Callback cb) {
    apiGet("file", apiRoute("message.cancel_pull_mobile_msg"),
           {{"pc_name", pcName}, {"public_key", publicKey}, {"imei", m_imei}}, cb);
}

void ZaloSession::cleanMobileSync(const QString& publicKey, Callback cb) {
    apiGet("file", apiRoute("message.delete_snapshot_mobile_msg"),
           {{"public_key", publicKey}, {"imei", m_imei}}, cb);
}

bool ZaloSession::syncV2AckOf(const QJsonObject& frame, QString* reqId, int* err) {
    const QJsonObject data = frame.contains("reqId") ? frame : frame.value("data").toObject();
    const QString id = data.value("reqId").toString();
    if (id.isEmpty()) return false;
    if (reqId) *reqId = id;
    if (err) *err = data.value("err").toInt(0);
    return true;
}

QJsonObject ZaloSession::globalIdDecryptParams(const QStringList& globalIds) {
    const QByteArray ids = QJsonDocument(QJsonArray::fromStringList(globalIds)).toJson(QJsonDocument::Compact);
    return {{"globalUids", QString::fromUtf8(ids)}};
}

QHash<QString, QString> ZaloSession::globalIdMapOf(const QJsonValue& data) {
    QHash<QString, QString> out;
    const QJsonObject obj = data.toObject();
    const QJsonObject map = obj.value("data").isObject() ? obj.value("data").toObject() : obj;
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        const QString id = jsonIdText(it.value());
        if (!id.isEmpty() && id != QLatin1String("0")) out.insert(it.key(), id);
    }
    return out;
}

void ZaloSession::decryptGlobalIds(const QStringList& globalIds, Callback cb) {
    apiGet("profile", "/api/gid/decrypt", globalIdDecryptParams(globalIds), cb);
}

void ZaloSession::encryptToGlobalIds(const QStringList& ids, Callback cb) {
    apiGet("profile", "/api/gid/encrypt", {{"noiseUids", QJsonArray::fromStringList(ids)}}, cb);
}

bool ZaloSession::sendSyncV2Request(const QString& syncId, const QJsonObject& syncData) {
    Q_UNUSED(syncId)
    const bool wsReady = m_ws && m_ws->state() == QAbstractSocket::ConnectedState;
    if (wsReady) {
        sendWs(590, 0, {{"data", syncData}}, QStringLiteral("reqId"));
    }
    return wsReady;
}

void ZaloSession::sendSyncV2Release(const QString& syncId, int reason) {
    m_syncV2ReleaseReqId.clear();
    if (syncId.isEmpty()) return;
    sendWs(591, 0,
           {{"data", QJsonObject{{"syncId", syncId}, {"toDevice", 0}, {"reason", reason}}}},
           QStringLiteral("reqId"));
}

void ZaloSession::sendSyncV2WakeUp(const QString& syncId) {
    if (syncId.isEmpty()) return;
    sendWs(592, 0,
           {{"data", QJsonObject{{"syncId", syncId}, {"toDevice", 0}}}},
           QStringLiteral("reqId"));
}

void ZaloSession::fetchAliasList(int page, int count, Callback cb) {
    apiGet("alias", apiRoute("alias.list"), {{"page", page}, {"count", count}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchUnreadMarks(Callback cb) {
    apiGet("conversation", apiRoute("conv.getUnreadMark"), {}, cb, true);
}

void ZaloSession::fetchNoisedIds(const QStringList& userIds, const QStringList& groupIds, Callback cb) {
    apiGet("profile", apiRoute("znoise"),
           {{"fids", QJsonArray::fromStringList(userIds)}, {"gids", QJsonArray::fromStringList(groupIds)}}, cb);
}

static bool isZaloHost(const QString& rawHost) {
    const QString host = rawHost.toLower();
    return Detail::hostMatchesDomain(host, QLatin1String("zalo.me"))
        || Detail::hostMatchesDomain(host, QLatin1String("zaloapp.com"))
        || Detail::hostMatchesDomain(host, QLatin1String("zdn.vn"))
        || Detail::hostMatchesDomain(host, QLatin1String("zadn.vn"))
        || Detail::hostMatchesDomain(host, QLatin1String("zalo.vn"))
        || Detail::hostMatchesDomain(host, QLatin1String("dlmd.me"))
        || Detail::hostMatchesDomain(host, QLatin1String("dlfl.vn"))
        || Detail::hostMatchesDomain(host, QLatin1String("dlfl.me"));
}

static bool isSessionCookieHost(const QString& rawHost) {
    const QString host = rawHost.toLower();
    return Detail::hostMatchesDomain(host, QLatin1String("zalo.me"))
        || Detail::hostMatchesDomain(host, QLatin1String("zaloapp.com"));
}

static bool sendsSessionCookies(const QUrl& url) {
    return url.scheme() == QLatin1String("https") && isSessionCookieHost(url.host());
}

bool ZaloSession::isSafeRealtimeUrl(const QUrl& url) {
    return url.scheme() == QLatin1String("wss") && isZaloHost(url.host());
}

QNetworkReply* ZaloSession::getWithCookies(const QUrl& url, bool manualRedirects) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent.isEmpty() ? defaultUserAgent() : m_userAgent);
    req.setRawHeader("Accept", "*/*");
    req.setRawHeader("Accept-Language", "vi-VN,vi;q=0.9,en-US;q=0.8,en;q=0.7");

    const bool isZaloDomain = sendsSessionCookies(url);

    if (isZaloDomain) {
        QStringList parts;
        bool hasUin = false;
        bool hasSek = false;
        for (const QNetworkCookie& c : m_jar->cookiesForUrl(QUrl(apiUrl("host.chat")))) {
            const QByteArray name = c.name();
            const QByteArray val = c.value();
            if (name == "zpw_uin") {
                if (val.isEmpty()) continue;
                hasUin = true;
            } else if (name == "zpw_sek") {
                if (val.isEmpty()) continue;
                hasSek = true;
            }
            parts << QString::fromUtf8(name) + "=" + QString::fromUtf8(val);
        }
        const QString uin = m_uid.isEmpty() ? jsonIdText(m_loginInfo.value(QStringLiteral("uid"))) : m_uid;
        if (!hasUin && !uin.isEmpty()) {
            parts << QStringLiteral("zpw_uin=") + uin;
        }
        const QString sek = m_loginInfo.value(QStringLiteral("zpw_sek")).toString();
        if (!hasSek && !sek.isEmpty()) {
            parts << QStringLiteral("zpw_sek=") + sek;
        }
        if (!parts.isEmpty()) req.setRawHeader("Cookie", parts.join("; ").toUtf8());
        req.setRawHeader("Referer", apiUrl("host.chat").toUtf8());
        req.setRawHeader("Origin", apiUrl("host.chat.bare").toUtf8());
    }
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     manualRedirects ? QNetworkRequest::ManualRedirectPolicy
                     : isZaloDomain  ? QNetworkRequest::UserVerifiedRedirectPolicy
                                     : QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(150000);
    QNetworkReply* reply = m_nam->get(req);
    if (isZaloDomain && reply && !manualRedirects) {
        connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& target) {
            if (sendsSessionCookies(target)) {
                reply->redirectAllowed();
            } else {
                reply->abort();
            }
        });
    }
    return reply;
}

void ZaloSession::fetchGroupMembersInfo(const QStringList& memberIds, Callback cb) {
    QJsonArray ids;
    for (const QString& id : memberIds) ids.append(id.endsWith("_0") ? id : id + "_0");
    apiGet("profile", apiRoute("social.group.members"), {{"friend_pversion_map", ids}}, cb);
}

void ZaloSession::fetchPollDetail(qint64 pollId, Callback cb) {
    apiPost("group", apiRoute("poll.detail"), {{"poll_id", pollId}, {"imei", m_imei}}, cb);
}

void ZaloSession::parseLink(const QString& link, Callback cb) {
    apiGet("file", apiRoute("message.parselink"), {{"link", link}, {"version", 1}, {"imei", m_imei}}, cb);
}

void ZaloSession::sendLink(const QString& threadId, bool isGroup, const QString& text, const QJsonObject& preview,
                           Callback cb, const QString& cliMsgId, qint64 ttl) {
    const qint64 clientId = cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong();
    QJsonObject params{
        {"msg", text},
        {"href", preview.value("href")},
        {"src", preview.value("src")},
        {"title", preview.value("title")},
        {"desc", preview.value("desc")},
        {"thumb", preview.value("thumb")},
        {"type", 2},
        {"media", compactJson(preview.value("media").toObject())},
        {"ttl", ttl},
        {"clientId", clientId},
    };
    if (isGroup) {
        params["grid"] = threadId;
        params["imei"] = m_imei;
        apiPost("group", apiRoute("group.sendlink"), params, cb, {{"nretry", "0"}});
    } else {
        params["toId"] = threadId;
        params["mentionInfo"] = "";
        apiPost("chat", apiRoute("message.link"), params, cb, {{"nretry", "0"}});
    }
}

void ZaloSession::sendMention(const QString& groupId, const QString& text, const QJsonArray& mentions, Callback cb,
                              const QString& cliMsgId, const QJsonArray& styles, qint64 ttl) {
    const QString mentionInfo = mentionInfoJson(mentions, text.size());
    if (mentionInfo.isEmpty()) {
        sendText(groupId, true, text, cb, cliMsgId, styles, ttl);
        return;
    }
    const qint64 clientId = cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong();
    QJsonObject params{{"message", text}, {"clientId", clientId},
                       {"mentionInfo", mentionInfo},
                       {"visibility", 0}, {"ttl", ttl}, {"grid", groupId}};
    if (const QString props = textPropertiesJson(styles); !props.isEmpty()) params.insert("textProperties", props);
    apiPost("group", apiRoute("group.mention"), params, cb, {{"nretry", "0"}});
}

void ZaloSession::sendDelivered(const QString& threadId, bool isGroup, const QJsonArray& msgs, Callback cb) {
    if (msgs.isEmpty()) return;
    auto flag = [](const QJsonValue& v) { return v.isUndefined() || v.isNull() ? -1 : 0; };
    QJsonArray data;
    for (const QJsonValue& v : msgs) {
        const QJsonObject m = v.toObject();
        const QString idTo = jsonIdText(m.value("idTo"));
        data.append(QJsonObject{
            {"cmi", jsonIdText(m.value("cliMsgId"))},
            {"gmi", jsonIdText(m.value("msgId"))},
            {"si", jsonIdText(m.value("uidFrom"))},
            {"di", idTo == m_uid ? QStringLiteral("0") : idTo},
            {"mt", m.value("msgType").toString()},
            {"st", flag(m.value("st"))},
            {"at", flag(m.value("at"))},
            {"cmd", flag(m.value("cmd"))},
            {"ts", m.value("ts").isUndefined() || m.value("ts").isNull() ? -1 : 0},
        });
        if (data.size() >= 50) break;
    }
    QJsonObject infos{{"seen", 0}, {"data", data}};
    if (isGroup) infos["grid"] = threadId;
    QJsonObject params{{"msgInfos", compactJson(infos)}};
    if (isGroup) params["imei"] = m_imei;
    if (isGroup) apiPost("group", apiRoute("group.deliveredv2"), params, cb);
    else apiPost("chat", apiRoute("message.deliveredv2"), params, cb);
}

void ZaloSession::fetchQuickMessages(Callback cb) {
    apiGet("quick_message", apiRoute("quickmessage.list"), {{"version", 0}, {"lang", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::createQuickMessage(const QString& keyword, const QString& title, Callback cb) {
    apiGet("quick_message", apiRoute("quickmessage.create"),
           {{"keyword", keyword}, {"message", QJsonObject{{"title", title}, {"params", ""}}},
            {"type", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::updateQuickMessage(qint64 itemId, const QString& keyword, const QString& title, Callback cb) {
    apiGet("quick_message", apiRoute("quickmessage.update"),
           {{"itemId", itemId}, {"keyword", keyword}, {"message", QJsonObject{{"title", title}, {"params", ""}}},
            {"type", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::deleteQuickMessage(qint64 itemId, Callback cb) {
    apiGet("quick_message", apiRoute("quickmessage.delete"), {{"itemIds", QJsonArray{itemId}}}, cb);
}

void ZaloSession::getSettings(Callback cb) {
    apiGet("chat", apiRoute("setting.me"), {}, cb, true);
}

void ZaloSession::updateSetting(const QString& type, int value, Callback cb) {
    apiGet("chat", apiRoute("setting.update"), {{type, value}}, cb);
}

void ZaloSession::fetchHiddenConversations(Callback cb) {
    apiGet("conversation", apiRoute("hiddenconvers.get-all"), {{"imei", m_imei}}, cb);
}

void ZaloSession::setHiddenConversation(const QString& threadId, bool isGroup, bool hide, Callback cb) {
    const QJsonArray arr{QJsonObject{{"thread_id", threadId}, {"is_group", isGroup ? 1 : 0}}};
    const QString threads = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    apiPost("conversation", apiRoute("hiddenconvers.add-remove"),
            {{hide ? "add_threads" : "del_threads", threads},
             {hide ? "del_threads" : "add_threads", QStringLiteral("[]")},
             {"imei", m_imei}}, cb);
}

void ZaloSession::updateHiddenConversPin(const QString& pinMd5, Callback cb) {
    apiGet("conversation", apiRoute("hiddenconvers.update-pin"), {{"new_pin", pinMd5}, {"imei", m_imei}}, cb);
}

void ZaloSession::resetHiddenConversPin(Callback cb) {
    apiGet("conversation", apiRoute("hiddenconvers.reset"), {}, cb, true);
}

void ZaloSession::fetchArchivedChats(Callback cb) {
    apiGet("label", apiRoute("archivedchat.list"), {{"version", 1}, {"imei", m_imei}}, cb);
}

void ZaloSession::setArchivedChat(const QString& threadId, bool isGroup, bool archive, Callback cb) {
    const QJsonArray ids{QJsonObject{{"id", threadId}, {"type", isGroup ? 1 : 0}}};
    apiPost("label", apiRoute("archivedchat.update"),
            {{"actionType", archive ? 0 : 1}, {"ids", ids}, {"imei", m_imei},
             {"version", QDateTime::currentMSecsSinceEpoch()}}, cb);
}

void ZaloSession::fetchAutoDeleteChats(Callback cb) {
    apiGet("conversation", apiRoute("conv.autodelete.getConvers"), {}, cb, true);
}

void ZaloSession::setAutoDeleteChat(const QString& threadId, bool isGroup, qint64 ttl, Callback cb) {
    apiPost("conversation", apiRoute("conv.autodelete.updateConvers"),
            {{"threadId", threadId}, {"isGroup", isGroup ? 1 : 0}, {"ttl", ttl}, {"clientLang", m_language}}, cb);
}

void ZaloSession::setGroupDeputy(const QString& groupId, const QString& memberId, bool add, Callback cb) {
    QJsonObject params{{"grid", groupId}, {"imei", m_imei}};
    params.insert("members", QJsonArray{memberId});
    apiGet("group", add ? apiRoute("group.admins.add") : apiRoute("group.admins.remove"), params, cb);
}

void ZaloSession::changeGroupOwner(const QString& groupId, const QString& memberId, Callback cb) {
    apiGet("group", apiRoute("group.change-owner"),
           {{"grid", groupId}, {"newAdminId", memberId}, {"imei", m_imei}, {"language", m_language}}, cb);
}

void ZaloSession::disperseGroup(const QString& groupId, Callback cb) {
    apiPost("group", apiRoute("group.disperse"), {{"grid", groupId}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchGroupLink(const QString& groupId, Callback cb) {
    apiGet("group", apiRoute("group.link.detail"), {{"grid", groupId}, {"imei", m_imei}}, cb);
}

void ZaloSession::newGroupLink(const QString& groupId, Callback cb) {
    apiGet("group", apiRoute("group.link.new"), {{"grid", groupId}, {"imei", m_imei}}, cb);
}

void ZaloSession::disableGroupLink(const QString& groupId, Callback cb) {
    apiGet("group", apiRoute("group.link.disable"), {{"grid", groupId}}, cb);
}

void ZaloSession::fetchGroupLinkInfo(const QString& link, int memberPage, Callback cb) {
    apiGet("group", apiRoute("group.link.ginfo"),
           {{"link", link}, {"avatar_size", 120}, {"member_avatar_size", 120}, {"mpage", qMax(1, memberPage)}}, cb);
}

void ZaloSession::joinGroupLink(const QString& link, Callback cb) {
    apiGet("group", apiRoute("group.link.join"), {{"link", link}, {"clientLang", m_language}}, cb);
}

void ZaloSession::fetchPendingMembers(const QString& groupId, Callback cb) {
    apiGet("group", apiRoute("group.pending-mems.list"), {{"grid", groupId}, {"imei", m_imei}}, cb);
}

void ZaloSession::reviewPendingMembers(const QString& groupId, const QStringList& memberIds, bool approve,
                                       Callback cb) {
    apiGet("group", apiRoute("group.pending-mems.review"),
           {{"grid", groupId}, {"members", QJsonArray::fromStringList(memberIds)}, {"isApprove", approve ? 1 : 0}},
           cb);
}

void ZaloSession::updateGroupSettings(const QString& groupId, const QJsonObject& setting, Callback cb) {
    static const char* const kKeys[] = {"blockName", "signAdminMsg", "setTopicOnly", "enableMsgHistory",
                                        "joinAppr", "lockCreatePost", "lockCreatePoll", "lockSendMsg",
                                        "lockViewMember", "bannFeature", "dirtyMedia", "banDuration"};
    QJsonObject params;
    for (const char* key : kKeys) params.insert(key, setting.value(key).toInt());
    params.insert("blocked_members", QJsonArray{});
    params.insert("grid", groupId);
    params.insert("imei", m_imei);
    apiGet("group", apiRoute("group.setting.update"), params, cb);
}

void ZaloSession::fetchBlockedMembers(const QString& groupId, int page, int count, Callback cb) {
    apiGet("group", apiRoute("group.blockedmems.list"),
           {{"grid", groupId}, {"page", qMax(1, page)}, {"count", qBound(1, count, 200)}, {"imei", m_imei}}, cb);
}

void ZaloSession::setMembersBlocked(const QString& groupId, const QStringList& memberIds, bool blocked, Callback cb) {
    apiGet("group", blocked ? apiRoute("group.blockedmems.add") : apiRoute("group.blockedmems.remove"),
           {{"grid", groupId}, {"members", QJsonArray::fromStringList(memberIds)}}, cb);
}

void ZaloSession::inviteToGroups(const QString& userId, const QStringList& groupIds, Callback cb) {
    apiGet("group", apiRoute("group.invite.multi"),
           {{"grids", QJsonArray::fromStringList(groupIds)}, {"member", userId}, {"memberType", -1},
            {"srcInteraction", 2}, {"clientLang", m_language}}, cb);
}

void ZaloSession::removeFriendAlias(const QString& friendId, Callback cb) {
    apiGet("alias", apiRoute("alias.remove"), {{"friendId", friendId}}, cb);
}

void ZaloSession::createPoll(const QString& groupId, const QString& question, const QStringList& options,
                             const QVariantMap& settings, Callback cb) {
    QJsonArray optArr;
    for (const QString& opt : options) {
        const QString trimmed = opt.trimmed();
        if (!trimmed.isEmpty()) {
            optArr.append(trimmed);
        }
    }
    const QJsonObject params{
        {"group_id", groupId},
        {"question", question},
        {"options", optArr},
        {"expired_time", settings.value("expiredTime").toLongLong()},
        {"pinAct", settings.value("pinAct").toBool()},
        {"allow_multi_choices", settings.value("allowMultiChoices").toBool()},
        {"allow_add_new_option", settings.value("allowAddNewOption").toBool()},
        {"is_hide_vote_preview", settings.value("hideVotePreview").toBool()},
        {"is_anonymous", settings.value("isAnonymous").toBool()},
        {"poll_type", 0},
        {"src", 1},
        {"imei", m_imei}
    };
    apiPost("group", apiRoute("poll.create"), params, cb);
}

void ZaloSession::votePoll(qint64 pollId, const QList<int>& optionIds, Callback cb) {
    QJsonArray optArr;
    for (int id : optionIds) {
        optArr.append(id);
    }
    const QJsonObject params{
        {"poll_id", pollId},
        {"option_ids", optArr},
        {"imei", m_imei}
    };
    apiGet("group", apiRoute("poll.vote"), params, cb);
}

void ZaloSession::addPollOptions(qint64 pollId, const QJsonArray& newOptions, const QList<int>& votedOptionIds, Callback cb) {
    QJsonArray votedArr;
    for (int id : votedOptionIds) votedArr.append(id);
    const QJsonObject params{
        {"poll_id", pollId},
        {"new_options", compactJsonArray(newOptions)},
        {"voted_option_ids", votedArr},
    };
    apiGet("group", apiRoute("poll.option.add"), params, cb);
}

void ZaloSession::sharePoll(qint64 pollId, Callback cb) {
    apiPost("group", apiRoute("poll.share"), {{"poll_id", pollId}, {"imei", m_imei}}, cb);
}

void ZaloSession::lockPoll(qint64 pollId, Callback cb) {
    const QJsonObject params{
        {"poll_id", pollId},
        {"imei", m_imei}
    };
    apiPost("group", apiRoute("poll.end"), params, cb);
}

void ZaloSession::changeGroupName(const QString& groupId, const QString& newName, Callback cb) {
    const QJsonObject params{
        {"grid", groupId},
        {"gname", newName.isEmpty() ? QString::number(QDateTime::currentMSecsSinceEpoch()) : newName},
        {"imei", m_imei}
    };
    apiPost("group", apiRoute("group.updateinfo"), params, cb);
}

void ZaloSession::addUserToGroup(const QString& groupId, const QStringList& memberIds, Callback cb) {
    QJsonArray memberArr;
    QJsonArray memberTypes;
    for (const QString& m : memberIds) {
        memberArr.append(m);
        memberTypes.append(-1);
    }
    const QJsonObject params{
        {"grid", groupId},
        {"members", memberArr},
        {"memberTypes", memberTypes},
        {"imei", m_imei},
        {"clientLang", m_language}
    };
    apiPost("group", apiRoute("group.invite.v2"), params, cb);
}

void ZaloSession::removeUserFromGroup(const QString& groupId, const QString& memberId, Callback cb) {
    const QJsonObject params{
        {"grid", groupId},
        {"members", QJsonArray{memberId}},
        {"imei", m_imei}
    };
    apiPost("group", apiRoute("group.kick"), params, cb);
}

void ZaloSession::leaveGroup(const QString& groupId, bool silent, Callback cb) {
    const QJsonObject params{
        {"grids", QJsonArray{groupId}},
        {"imei", m_imei},
        {"silent", silent ? 1 : 0},
        {"language", m_language}
    };
    apiPost("group", apiRoute("group.leave"), params, cb);
}

void ZaloSession::changeFriendAlias(const QString& friendId, const QString& alias, Callback cb) {
    const QJsonObject params{
        {"friendId", friendId},
        {"alias", alias},
        {"imei", m_imei}
    };
    apiGet("alias", apiRoute("alias.update"), params, cb);
}

void ZaloSession::sendContactCard(const QString& threadId, bool isGroup, const QString& contactId,
                                 const QString& qrCodeUrl, const QString& phone, const QString& cliMsgId, Callback cb) {
    QJsonObject msgInfo{{"contactUid", contactId}, {"qrCodeUrl", qrCodeUrl}};
    if (!phone.isEmpty()) msgInfo.insert("phone", phone);
    QJsonObject params{{"ttl", 0},
                       {"msgType", 6},
                       {"clientId", cliMsgId.isEmpty() ? QString::number(QDateTime::currentMSecsSinceEpoch()) : cliMsgId},
                       {"msgInfo", compactJson(msgInfo)}};
    if (isGroup) {
        params["grid"] = threadId;
        params["visibility"] = 0;
        apiPost("file", apiRoute("group.forward"), params, cb);
    } else {
        params["toId"] = threadId;
        params["imei"] = m_imei;
        apiPost("file", apiRoute("message.forward"), params, cb);
    }
}

void ZaloSession::fetchUserQr(const QStringList& userIds, Callback cb) {
    apiPost("friend", apiRoute("friend.mget-qr"), {{"fids", QJsonArray::fromStringList(userIds)}}, cb);
}

void ZaloSession::updateLabels(const QJsonArray& labelData, qint64 version, Callback cb) {
    apiPost("label", apiRoute("convlabel.update"),
            {{"labelData", QString::fromUtf8(QJsonDocument(labelData).toJson(QJsonDocument::Compact))},
             {"version", version},
             {"imei", m_imei}},
            cb);
}

int ZaloSession::clientMessageType(const QString& msgType) {
    static const QHash<QString, int> kClientTypes{
        {"webchat", 1}, {"chat.voice", 31}, {"chat.photo", 32}, {"chat.sticker", 36}, {"chat.doodle", 37},
        {"chat.recommended", 38}, {"chat.link", 38}, {"chat.video.msg", 44}, {"share.file", 46},
        {"chat.gif", 49}, {"chat.location.new", 43},
    };
    return kClientTypes.value(msgType, 1);
}

void ZaloSession::fetchGroupPins(const QString& groupId, qint64 boardVersion, Callback cb) {
    apiGet("group_board", apiRoute("board.pin.list"), {{"groupId", groupId}, {"boardVersion", boardVersion}, {"imei", m_imei}}, cb);
}

void ZaloSession::fetchGroupBoardList(const QString& groupId, Callback cb) {
    apiGet("group_board", apiRoute("board.list"),
           {{"group_id", groupId}, {"board_type", 0}, {"page", 0}, {"count", 50},
            {"last_id", 0}, {"last_type", 0}, {"imei", m_imei}}, cb);
}

void ZaloSession::createGroupPin(const QString& groupId, const QJsonObject& topic, Callback cb) {
    QJsonObject params{{"grid", groupId},
                       {"type", topic.value("type").toInt(2)},
                       {"color", topic.value("color").toInt(-16777216)},
                       {"emoji", topic.value("emoji").toString()},
                       {"startTime", -1},
                       {"duration", -1},
                       {"params", compactJson(topic.value("params").toObject())},
                       {"pinAct", 1},
                       {"repeat", 0},
                       {"src", -1},
                       {"imei", m_imei}};
    apiPost("group_board", apiRoute("board.topic.createv2"), params, cb);
}

void ZaloSession::createReminder(const QString& threadId, bool isGroup, const QString& title, const QString& emoji,
                                 qint64 startTime, int repeat, Callback cb) {
    const QString glyph = emoji.isEmpty() ? QStringLiteral("⏰") : emoji;
    const qint64 when = startTime > 0 ? startTime : QDateTime::currentMSecsSinceEpoch();
    if (isGroup) {
        QJsonObject params{{"grid", threadId}, {"type", 0}, {"color", -16245706}, {"emoji", glyph},
                           {"startTime", when}, {"duration", -1},
                           {"params", compactJson(QJsonObject{{"title", title}})},
                           {"repeat", repeat}, {"src", 1}, {"imei", m_imei}, {"pinAct", 0}};
        apiPost("group_board", apiRoute("board.topic.createv2"), params, cb);
        return;
    }
    const QJsonObject objectData{{"toUid", threadId}, {"type", 0}, {"color", -16245706}, {"emoji", glyph},
                                 {"startTime", when}, {"duration", -1},
                                 {"params", QJsonObject{{"title", title}}}, {"needPin", false},
                                 {"repeat", repeat}, {"creatorUid", m_uid}, {"src", 1}};
    apiPost("group_board", apiRoute("board.oneone.create"),
            {{"objectData", compactJson(objectData)}, {"imei", m_imei}}, cb);
}

void ZaloSession::listReminders(const QString& threadId, bool isGroup, Callback cb) {
    const QJsonObject objectData = isGroup
        ? QJsonObject{{"group_id", threadId}, {"board_type", 1}, {"page", 1}, {"count", 20}, {"last_id", 0}, {"last_type", 0}}
        : QJsonObject{{"uid", threadId}, {"board_type", 1}, {"page", 1}, {"count", 20}, {"last_id", 0}, {"last_type", 0}};
    QJsonObject params{{"objectData", compactJson(objectData)}};
    if (isGroup) params.insert("imei", m_imei);
    apiGet("group_board", isGroup ? apiRoute("board.listReminder") : apiRoute("board.oneone.list"), params, cb, true);
}

void ZaloSession::removeReminder(const QString& threadId, bool isGroup, const QString& reminderId, Callback cb) {
    if (isGroup) {
        apiPost("group_board", apiRoute("board.topic.remove"),
                {{"grid", threadId}, {"topicId", reminderId}, {"imei", m_imei}}, cb);
        return;
    }
    apiPost("group_board", apiRoute("board.oneone.remove"), {{"uid", threadId}, {"reminderId", reminderId}}, cb);
}

void ZaloSession::unpinGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb) {
    if (topics.size() == 1) {
        apiGet("group_board", apiRoute("board.unpinv2"),
               {{"grid", groupId}, {"imei", m_imei}, {"topic", topics.first()}, {"boardVersion", boardVersion}}, cb);
    } else {
        apiGet("group_board", apiRoute("board.multi_unpin"), {{"grid", groupId}, {"topics", topics}, {"boardVersion", boardVersion}}, cb);
    }
}

void ZaloSession::reorderGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb) {
    apiPost("group_board", apiRoute("board.pin.update"), {{"groupId", groupId}, {"topics", topics}, {"boardVersion", boardVersion}}, cb);
}

void ZaloSession::fetchFriendPins(const QString& userId, qint64 version, Callback cb) {
    apiGet("friend_board", apiRoute("friendboard.list"), {{"conversationId", userId}, {"version", version}, {"imei", m_imei}}, cb);
}

void ZaloSession::createFriendPin(const QString& userId, const QJsonObject& topic, qint64 version, Callback cb) {
    QJsonObject t = topic;
    t.insert("params", compactJson(topic.value("params").toObject()));
    t.insert("src", -1);
    t.insert("pinAct", 1);
    apiGet("friend_board", apiRoute("friendboard.create"),
           {{"conversationId", userId}, {"topic", t}, {"version", version}, {"lang", m_language}}, cb);
}

void ZaloSession::unpinFriendPins(const QString& userId, const QJsonArray& topics, qint64 version, Callback cb) {
    apiGet("friend_board", apiRoute("friendboard.multi_unpin"),
           {{"conversationId", userId}, {"topics", topics}, {"version", version}, {"lang", m_language}}, cb);
}

void ZaloSession::reorderFriendPins(const QString& userId, const QJsonArray& topics, qint64 version, Callback cb) {
    apiGet("friend_board", apiRoute("friendboard.reorder"),
           {{"conversationId", userId}, {"topics", topics}, {"version", version}, {"lang", m_language}}, cb);
}

void ZaloSession::updateProfile(const QString& name, int gender, const QString& dob, Callback cb) {
    const QJsonObject profileObj{
        {"name", name},
        {"gender", gender},
        {"dob", dob}
    };
    const QJsonObject params{
        {"profile", QString::fromUtf8(QJsonDocument(profileObj).toJson(QJsonDocument::Compact))},
        {"biz", QStringLiteral("{}")},
        {"language", m_language}
    };
    apiPost("profile", apiRoute("social.profile.update"), params, cb);
}

void ZaloSession::updateProfileBio(const QString& status, Callback cb) {
    const QJsonObject params{
        {"status", status}
    };
    apiPost("profile", apiRoute("social.profile.status"), params, cb);
}

void ZaloSession::blockUser(const QString& userId, Callback cb) {
    const QJsonObject params{
        {"fid", userId},
        {"imei", m_imei}
    };
    apiPost("friend", apiRoute("friend.block"), params, cb);
}

void ZaloSession::unblockUser(const QString& userId, Callback cb) {
    const QJsonObject params{
        {"fid", userId},
        {"imei", m_imei}
    };
    apiPost("friend", apiRoute("friend.unblock"), params, cb);
}

void ZaloSession::fetchBlockedUsers(int page, int count, Callback cb) {
    apiGet("friend", apiRoute("friend.blocklistv2"),
           {{"page", qMax(1, page)}, {"count", qBound(1, count, 100)}, {"avatar", 75}}, cb);
}

void ZaloSession::removeFriend(const QString& userId, Callback cb) {
    const QJsonObject params{
        {"fid", userId},
        {"imei", m_imei}
    };
    apiPost("friend", apiRoute("friend.remove"), params, cb);
}

void ZaloSession::probeRealtime() {
    if (m_secretKey.isEmpty() || m_replacedByOtherClient) return;
    if (m_wsAuthRefusals > 0 && m_wsReconnectTimer.isActive()) return;
    m_wsReconnectAttempts = 0;
    m_wsReconnectTimer.stop();
    if (!m_ws) {
        logRealtime(QStringLiteral("probe: no socket, connecting now"));
        connectRealtime();
        return;
    }
    if (!m_realtimeReady) {
        logRealtime(QStringLiteral("probe: resetting half-open socket after network change or resume"));
        disconnectRealtime();
    m_pendingWsFrames.clear();
        connectRealtime();
        return;
    }
    logRealtime(QStringLiteral("probe: ping after network change or resume"));
    sendWs(2, 1, QJsonObject{{"eventId", QDateTime::currentMSecsSinceEpoch()}}, QString());
    m_pongWatchdog.start(15000);
}

void ZaloSession::connectRealtime() {
    m_wsReconnectTimer.stop();
    m_replacedByOtherClient = false;
    const QJsonArray urls = m_loginInfo.value("zpw_ws").toArray();
    if (urls.isEmpty() || m_ws) return;

    resetWsInbox();
    // The URL comes from login info, i.e. server-supplied: only wss to a
    // Zalo host may receive the session cookies attached below. Skip to
    // the next URL when one is unsafe.
    QUrl wsUrl;
    const int firstIndex = qBound(0, m_wsUrlIndex, urls.size() - 1);
    for (int i = 0; i < urls.size() && wsUrl.isEmpty(); ++i) {
        const int index = (firstIndex + i) % urls.size();
        QUrl candidate = makeUrl(urls.at(index).toString(),
                                 {{"t", QString::number(QDateTime::currentMSecsSinceEpoch())}});
        if (isSafeRealtimeUrl(candidate)) {
            wsUrl = candidate;
            m_wsUrlIndex = index;
        }
    }
    if (wsUrl.isEmpty()) {
        logRealtime(QStringLiteral("no safe realtime url in login info (wss + Zalo host required)"));
        return;
    }
    if (wsUrl.path().isEmpty()) wsUrl.setPath(QStringLiteral("/"));

    m_ws = new QWebSocket(apiUrl("host.chat.bare"), QWebSocketProtocol::VersionLatest, this);
    connect(m_ws, &QWebSocket::binaryMessageReceived, this, &ZaloSession::onWsBinary);
    connect(m_ws, &QWebSocket::textMessageReceived, this, [this](const QString&) { m_pongWatchdog.stop(); });
    connect(m_ws, &QWebSocket::pong, this, [this](quint64, const QByteArray&) { m_pongWatchdog.stop(); });
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(m_ws, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError e) {
#else
    connect(m_ws, QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::error), this, [this](QAbstractSocket::SocketError e) {
#endif
        logRealtime(QStringLiteral("socket error %1: %2 [%3]").arg(int(e)).arg(m_ws ? m_ws->errorString() : QString(), m_wsAttempt));
    });
    connect(m_ws, &QWebSocket::disconnected, this, [this]() {
        const bool wasReady = m_realtimeReady;
        const auto closeCode = m_ws ? m_ws->closeCode() : QWebSocketProtocol::CloseCodeNormal;
        logRealtime(QStringLiteral("disconnected: close code %1 %2").arg(int(closeCode))
                        .arg(m_ws ? m_ws->closeReason() : QString()));
        m_pingTimer.stop();
        m_pongWatchdog.stop();
        m_realtimeReady = false;
        m_cipherKey.clear();
        m_serverQueues.clear();
        m_pullPages.clear();
        m_catchUpCmds.clear();
        if (m_ws) {
            m_ws->deleteLater();
            m_ws = nullptr;
        }
        if (wasReady) emit realtimeStateChanged(false);
        if (m_replacedByOtherClient || closeCode == 3000 || m_secretKey.isEmpty()) return;
        const QJsonArray all = m_loginInfo.value("zpw_ws").toArray();
        m_wsUrlIndex = all.isEmpty() ? 0 : (m_wsUrlIndex + 1) % all.size();
        scheduleWsReconnect();
    });

    QNetworkRequest req(wsUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent);
    req.setRawHeader("Accept-Language", "vi-VN,vi;q=0.9,en-US;q=0.8,en;q=0.7");
    req.setRawHeader("Cache-Control", "no-cache");
    QStringList cookieParts;
    bool hasUin = false;
    bool hasSek = false;
    for (const QNetworkCookie& c : m_jar->cookiesForUrl(QUrl(apiUrl("host.chat")))) {
        const QByteArray name = c.name();
        const bool authCookie = name == "zpw_uin" || name == "zpw_sek";
        if (authCookie && c.value().isEmpty()) continue;
        if (name == "zpw_uin") hasUin = true;
        if (name == "zpw_sek") hasSek = true;
        cookieParts << QString::fromUtf8(name) + "=" + QString::fromUtf8(c.value());
    }
    if (!hasUin && !m_uid.isEmpty()) {
        cookieParts << QStringLiteral("zpw_uin=") + m_uid;
    }
    const QString sek = m_loginInfo.value(QStringLiteral("zpw_sek")).toString();
    if (!hasSek && !sek.isEmpty()) {
        cookieParts << QStringLiteral("zpw_sek=") + sek;
    }
    req.setRawHeader("Cookie", cookieParts.join("; ").toUtf8());
    QStringList queryKeys;
    for (const auto& item : QUrlQuery(req.url()).queryItems()) queryKeys << item.first;
    int headerBytes = 0;
    for (const QByteArray& name : req.rawHeaderList()) headerBytes += int(name.size() + req.rawHeader(name).size()) + 4;
    m_wsAttempt = QStringLiteral("host=%1 path=%2 query=%3 cookies=%4 headerBytes=%5 qt=%6")
                      .arg(req.url().host(), req.url().path(), queryKeys.join(','))
                      .arg(cookieParts.size())
                      .arg(headerBytes)
                      .arg(QString::fromLatin1(qVersion()));
    m_ws->open(req);
    m_pongWatchdog.start(20000);
}

void ZaloSession::disconnectRealtime() {
    m_wsReconnectTimer.stop();
    m_pingTimer.stop();
    m_pongWatchdog.stop();
    m_realtimeReady = false;
    m_cipherKey.clear();
    m_pendingWsFrames.clear();
    resetWsInbox();
    if (m_ws) {
        QWebSocket* ws = m_ws;
        m_ws = nullptr;
        ws->disconnect(this);
        ws->close();
        ws->deleteLater();
    }
}

void ZaloSession::fetchGroupInviteBoxList(int page, int invPerPage, Callback cb) {
    QJsonObject params{
        {"mpage", 1},
        {"page", page},
        {"invPerPage", invPerPage},
        {"mcount", 10},
        {"lastGroupId", QJsonValue()},
        {"avatar_size", 120},
        {"member_avatar_size", 120},
    };
    apiGet("group", apiRoute("group.inv-box.list"), params, cb);
}

void ZaloSession::joinGroupInviteBox(const QString& groupId, Callback cb) {
    apiGet("group", apiRoute("group.inv-box.join"), QJsonObject{
        {"grid", groupId},
        {"lang", "vi"},
    }, cb);
}

void ZaloSession::deleteGroupInviteBox(const QStringList& groupIds, bool blockFuture, Callback cb) {
    QJsonArray inv;
    for (const QString& gid : groupIds) {
        inv.append(QJsonObject{{"grid", gid}});
    }
    apiGet("group", apiRoute("group.inv-box.mdel-inv"), QJsonObject{
        {"invitations", QString::fromUtf8(QJsonDocument(inv).toJson(QJsonDocument::Compact))},
        {"block", blockFuture ? 1 : 0},
    }, cb);
}

void ZaloSession::fetchRelatedFriendGroups(const QStringList& friendIds, Callback cb) {
    QJsonArray ids;
    for (const QString& fid : friendIds) ids.append(fid);
    apiPost("friend", apiRoute("friend.group.related"), QJsonObject{
        {"friend_ids", QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact))},
        {"imei", m_imei},
    }, cb);
}

void ZaloSession::scanUrl(const QString& url, Callback cb) {
    apiPost("file", apiRoute("message.scanurl"), QJsonObject{{"url", url}}, cb);
}

void ZaloSession::sendReport(const QString& threadId, bool isGroup, int reason, const QString& content, Callback cb) {
    if (isGroup) {
        QJsonObject params{
            {"uidTo", threadId},
            {"type", 14},
            {"reason", reason},
            {"content", reason == 0 ? content : QString()},
            {"imei", m_imei},
        };
        apiPost("profile", apiRoute("social.profile.reportabuse"), params, cb);
    } else {
        QJsonObject params{
            {"idTo", threadId},
            {"objId", QStringLiteral("person.profile")},
            {"reason", QString::number(reason)},
            {"imei", m_imei},
        };
        if (reason == 0 && !content.isEmpty()) params["content"] = content;
        apiPost("profile", apiRoute("report.abuse-v2"), params, cb);
    }
}

void ZaloSession::upgradeGroupToCommunity(const QString& groupId, Callback cb) {
    apiGet("group", apiRoute("group.upgrade.community"), QJsonObject{
        {"grId", groupId},
        {"language", "vi"},
    }, cb);
}

void ZaloSession::fetchMediaStorePreview(const QString& threadId, bool isSendToMe, int limit, Callback cb) {
    QJsonObject params{{"limit", qBound(1, limit, 100)}};
    if (!isSendToMe) {
        params["group_id"] = threadId;
        params["imei"] = m_imei;
    }
    apiPost(isSendToMe ? QStringLiteral("media_store_send2me") : QStringLiteral("media_store"),
            isSendToMe ? apiRoute("media.oneone.preview") + QStringLiteral("?") : apiRoute("mediastore.preview") + QStringLiteral("?"),
            params, cb, {{"__params_in_query", "1"}});
}

namespace {
bool isHistoryQueue(int cmd, int subCmd) {
    return subCmd == 1 && (cmd == 510 || cmd == 511 || cmd == 610 || cmd == 611);
}
constexpr int kMaxPullPages = 20;

QString queueCursorsSettingsKey(const QString& uid) {
    return QStringLiteral("queueCursors/") + uid;
}

bool parseCursorUint64(const QJsonValue& v, quint64* out) {
    if (v.isDouble()) {
        const qint64 n = v.toInteger(-1);
        if (n <= 1) return false;
        if (out) *out = static_cast<quint64>(n);
        return true;
    }
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        if (s.isEmpty() || s == QLatin1String("0") || s == QLatin1String("1")) return false;
        bool ok = false;
        const quint64 n = s.toULongLong(&ok);
        if (!ok || n <= 1) return false;
        if (out) *out = n;
        return true;
    }
    return false;
}

bool isValidQueueCursor(const QJsonValue& v) {
    if (v.isDouble()) return v.toInteger(0) > 1;
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        return !s.isEmpty() && s != QLatin1String("0") && s != QLatin1String("1");
    }
    return false;
}
}

QJsonValue ZaloSession::extractQueueCursor(const QJsonObject& data, int cmd, int subCmd) {
    const QJsonValue direct = data.value("lastActionId");
    if (isValidQueueCursor(direct)) return direct;

    const QJsonValue statusLast = data.value("queueStatus").toObject()
                                      .value(QStringLiteral("%1_%2").arg(cmd).arg(subCmd)).toObject()
                                      .value("lastId");
    if (isValidQueueCursor(statusLast)) return statusLast;

    const QJsonArray controls = data.value("controls").toArray();
    quint64 bestNum = 0;
    QString bestText;
    for (const QJsonValue& item : controls) {
        const QJsonValue raw = item.toObject().value("actionId");
        quint64 num = 0;
        if (!parseCursorUint64(raw, &num)) continue;
        if (num > bestNum) {
            bestNum = num;
            bestText = raw.isString() ? raw.toString().trimmed() : QString::number(num);
        }
    }
    return bestNum > 1 ? QJsonValue(bestText) : QJsonValue();
}

QJsonObject ZaloSession::initialPullPayload(const QJsonValue& cursor) {
    if (!cursor.isUndefined() && !cursor.isNull()) {
        return {{"first", false}, {"lastId", cursor}, {"preIds", QJsonArray()}};
    }
    return {{"first", true}, {"lastId", 1}, {"preIds", QJsonArray()}};
}

void ZaloSession::restoreQueueCursors() {
    if (m_uid.isEmpty()) return;
    m_queueCursorsLoaded = true;
    QSettings settings;
    const QJsonObject saved = QJsonDocument::fromJson(
        settings.value(queueCursorsSettingsKey(m_uid)).toString().toUtf8()).object();
    for (auto it = saved.constBegin(); it != saved.constEnd(); ++it) {
        const QStringList parts = it.key().split(QLatin1Char('_'));
        if (parts.size() != 2) continue;
        bool cmdOk = false;
        bool subOk = false;
        const int cmd = parts.at(0).toInt(&cmdOk);
        const int subCmd = parts.at(1).toInt(&subOk);
        if (!cmdOk || !subOk || cmd <= 0 || isHistoryQueue(cmd, subCmd)) continue;
        if (!isValidQueueCursor(it.value())) continue;
        const int queueKey = (cmd << 8) | subCmd;
        if (!m_queueCursors.contains(queueKey)) m_queueCursors.insert(queueKey, it.value());
    }
}

void ZaloSession::saveQueueCursors() {
    if (m_uid.isEmpty()) return;
    QJsonObject out;
    for (auto it = m_queueCursors.constBegin(); it != m_queueCursors.constEnd(); ++it) {
        out.insert(QStringLiteral("%1_%2").arg(it.key() >> 8).arg(it.key() & 0xff), it.value());
    }
    QSettings settings;
    settings.setValue(queueCursorsSettingsKey(m_uid),
                      QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
}

void ZaloSession::scheduleQueueCursorSave() {
    if (!m_queueCursorSaveTimer.isActive()) m_queueCursorSaveTimer.start();
}

void ZaloSession::forgetQueueCursors() {
    m_queueCursorSaveTimer.stop();
    m_queueCursors.clear();
    m_queueCursorsLoaded = false;
    if (m_uid.isEmpty()) return;
    QSettings settings;
    settings.remove(queueCursorsSettingsKey(m_uid));
}

QList<QPair<int, int>> ZaloSession::queuesFromAuth(const QJsonObject& auth) {
    QList<QPair<int, int>> out;
    const QJsonObject data = auth.value("data").toObject();
    for (const char* key : {"ctrl_qCmds", "qCmds"}) {
        for (const QJsonValue& v : data.value(key).toArray()) {
            const QJsonObject q = v.toObject();
            if (!q.contains("cmd")) continue;
            const QPair<int, int> pair(q.value("cmd").toInt(), q.value("subCmd").toInt(0));
            if (pair.first > 0 && !out.contains(pair)) out.append(pair);
        }
    }
    return out;
}

QJsonObject ZaloSession::nextPullPage(const QJsonObject& data, int cmd, int subCmd) {
    if (data.value("more").toInt() != 1) return {};
    const QJsonObject status = data.value("queueStatus").toObject()
                                   .value(QStringLiteral("%1_%2").arg(cmd).arg(subCmd)).toObject();
    QJsonValue lastId = data.value("lastActionId");
    if (lastId.isUndefined() || lastId.isNull()) lastId = status.value("lastId");
    if (lastId.isUndefined() || lastId.isNull()) return {};
    return {{"first", false}, {"lastId", lastId}, {"preIds", status.value("ids").toArray()}};
}

void ZaloSession::pullServerQueues() {
    if (!m_queueCursorsLoaded) restoreQueueCursors();
    for (const auto& q : std::as_const(m_serverQueues)) {
        if (isHistoryQueue(q.first, q.second)) continue;
        const int queueKey = (q.first << 8) | q.second;
        m_catchUpCmds.insert(q.first);
        sendWs(q.first, q.second, initialPullPayload(m_queueCursors.value(queueKey)), QStringLiteral("reqId"));
    }
}

void ZaloSession::requestOldMessages(bool isGroup, const QString& lastMsgId) {
    if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
        fprintf(stderr, "[sync] request old group=%d lastId=%s\n", isGroup ? 1 : 0, qPrintable(lastMsgId));
    m_pullPages.remove(((isGroup ? 511 : 510) << 8) | 1);
    sendWs(isGroup ? 511 : 510, 1,
           {{"first", true}, {"lastId", lastMsgId.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(lastMsgId)},
            {"preIds", QJsonArray()}});
}

void ZaloSession::requestOldReactions(bool isGroup) {
    const int cmd = isGroup ? 611 : 610;
    if (!canPullQueue(cmd, 1)) return;
    sendWs(cmd, 1, {{"first", true}, {"lastId", QJsonValue(QJsonValue::Null)}, {"preIds", QJsonArray()}});
}

bool ZaloSession::canPullQueue(int cmd, int subCmd) const {
    if (m_serverQueues.isEmpty()) return true;
    const QPair<int, int> pair(cmd, subCmd);
    return m_serverQueues.contains(pair);
}

void ZaloSession::enqueuePendingWsFrame(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey) {
    if (cmd == 2 && subCmd == 1) return;
    constexpr int kMaxPendingOutbound = 32;
    while (m_pendingWsFrames.size() >= kMaxPendingOutbound) m_pendingWsFrames.removeFirst();
    m_pendingWsFrames.append(PendingWsFrame{cmd, subCmd, std::move(data), reqIdKey});
}

void ZaloSession::sendWs(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey) {
    if (!m_ws) return;
    const auto state = m_ws->state();
    if (state == QAbstractSocket::ConnectingState || (state == QAbstractSocket::ConnectedState && !m_realtimeReady)) {
        enqueuePendingWsFrame(cmd, subCmd, std::move(data), reqIdKey);
        return;
    }
    if (state != QAbstractSocket::ConnectedState) return;
    if (!reqIdKey.isEmpty()) data[reqIdKey] = QStringLiteral("req_%1").arg(m_wsRequestId++);
    if (cmd == 590 && !reqIdKey.isEmpty()) m_syncV2ReqId = data.value(reqIdKey).toString();
    if (cmd == 591 && !reqIdKey.isEmpty()) m_syncV2ReleaseReqId = data.value(reqIdKey).toString();
    if (cmd == 591 || cmd == 592) {
        ErrorCatalog::trace("phone-sync", QStringLiteral("ws send cmd=%1 %2").arg(cmd).arg(
                                              QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact))));
    }
    const QByteArray payload = QJsonDocument(data).toJson(QJsonDocument::Compact);
    QByteArray frame(4, '\0');
    frame[0] = 1;
    qToLittleEndian<quint16>(static_cast<quint16>(cmd), frame.data() + 1);
    frame[3] = static_cast<char>(subCmd);
    m_ws->sendBinaryMessage(frame + payload);
    if (cmd == 590) emit syncV2RequestSent();
}

void ZaloSession::resetWsInbox() {
    m_wsInbox.clear();
    ++m_wsInboxGen;
}

void ZaloSession::drainWsInbox() {
    while (!m_wsInbox.empty() && m_wsInbox.front()->ready) {
        const std::shared_ptr<WsInboxEntry> entry = m_wsInbox.front();
        m_wsInbox.pop_front();
        handleWsFrame(*entry);
    }
}

void ZaloSession::onWsBinary(const QByteArray& frame) {
    m_pongWatchdog.stop();
    if (frame.size() < 4) return;
    constexpr qsizetype kWsOffloadBytes = 32 * 1024;
    if (frame.size() <= kWsOffloadBytes) {
        if (m_wsInbox.empty()) {
            handleWsFrame(WsInboxEntry{frame});
            return;
        }
        auto entry = std::make_shared<WsInboxEntry>();
        entry->frame = frame;
        m_wsInbox.push_back(entry);
        drainWsInbox();
        return;
    }
    auto entry = std::make_shared<WsInboxEntry>();
    entry->frame = frame;
    entry->ready = false;
    entry->key = m_cipherKey;
    m_wsInbox.push_back(entry);
    QPointer<ZaloSession> self(this);
    const quint64 gen = m_wsInboxGen;
    QThreadPool::globalInstance()->start([self, entry, frame, key = entry->key, gen]() {
        const QJsonObject parsed = QJsonDocument::fromJson(frame.mid(4)).object();
        bool ok = false;
        QByteArray json;
        if (!key.isEmpty() && parsed.value("data").isString()) {
            json = ZaloCrypto::decodeEventData(parsed.value("data").toString(), parsed.value("encrypt").toInt(-1), key, &ok);
        }
        ZaloSession* target = self.data();
        if (!target) return;
        QMetaObject::invokeMethod(target, [self, entry, parsed, json, ok, gen]() {
            if (!self || gen != self->m_wsInboxGen) return;
            entry->parsed = parsed;
            entry->json = json;
            entry->jsonOk = ok;
            entry->preDecoded = true;
            entry->ready = true;
            self->drainWsInbox();
        }, Qt::QueuedConnection);
    });
}

void ZaloSession::handleWsFrame(const WsInboxEntry& entry) {
    const QByteArray& frame = entry.frame;
    const int version = static_cast<quint8>(frame.at(0));
    const int cmd = qFromLittleEndian<quint16>(frame.constData() + 1);
    const int subCmd = static_cast<quint8>(frame.at(3));
    const QJsonObject parsed = entry.preDecoded ? entry.parsed : QJsonDocument::fromJson(frame.mid(4)).object();
    if (parsed.isEmpty() || version != 1) return;
    if (!qEnvironmentVariableIsEmpty("SEN_WS_CAPTURE")) {
        QByteArray decoded;
        if (parsed.value(QStringLiteral("data")).isString()) {
            bool decOk = false;
            decoded = ZaloCrypto::decodeEventData(parsed.value(QStringLiteral("data")).toString(),
                                                  parsed.value(QStringLiteral("encrypt")).toInt(-1),
                                                  m_cipherKey, &decOk);
            if (!decOk) decoded.clear();
        }
        captureWsFrame(cmd, subCmd, parsed, decoded);
    }

    if (cmd == 1 && subCmd == 1 && parsed.contains("key")) {
        handleRealtimeAuth(parsed);
        return;
    }
    if (cmd == 1 && subCmd == 1 && isWsAuthRefusalCode(wsFrameErrorCode(parsed))) {
        onWsAuthRefused(wsFrameErrorCode(parsed));
        return;
    }
    if (cmd == 3000) {
        handleRealtimeReplaced();
        return;
    }
    if (cmd == 590 || cmd == 591 || cmd == 592) {
        handleRealtimeSyncV2(parsed, cmd, subCmd);
        return;
    }
    const bool userLive = (cmd == 501 || cmd == 551) && subCmd == 0;
    const bool groupLive = cmd == 521 && subCmd == 0;
    const bool userOld = cmd == 510 && subCmd == 1;
    const bool groupOld = cmd == 511 && subCmd == 1;
    const bool offlineMsgs = cmd == 513 || cmd == 514 || cmd == 515 || cmd == 517 || cmd == 518 || cmd == 534
                             || cmd == 570;

    auto isKnownCommand = [cmd, userLive, groupLive, userOld, groupOld, offlineMsgs]() -> bool {
        if (userLive || groupLive || userOld || groupOld || offlineMsgs) return true;
        switch (cmd) {
        case 502: case 522: case 533:
        case 601: case 602: case 603: case 604:
        case 610: case 611: case 612:
            return true;
        default:
            return false;
        }
    };
    if (!isKnownCommand()) {
        handleRealtimeUnknownCommand(parsed, cmd, subCmd);
        return;
    }
    const bool reuse = entry.preDecoded && entry.key == m_cipherKey;
    bool ok = reuse && entry.jsonOk;
    const QByteArray json = reuse ? entry.json
                                  : ZaloCrypto::decodeEventData(parsed.value("data").toString(),
                                                                parsed.value("encrypt").toInt(-1), m_cipherKey, &ok);
    if (!ok) return;
    const QJsonObject data = QJsonDocument::fromJson(json).object().value("data").toObject();

    const QJsonObject next = nextPullPage(data, cmd, subCmd);
    const bool replayed = m_catchUpCmds.contains(cmd) && !isHistoryQueue(cmd, subCmd);
    if (next.isEmpty()) m_catchUpCmds.remove(cmd);
    // Zalo can deliver sync/control events on several command ids (601/603/604
    // and, in newer clients, 504/524/other envelopes).  Never drop a control
    // just because we don't classify its command as a "known" one — this is
    // what left phone-sync stuck at "waiting for confirmation".
    const QJsonArray frameControls = data.value(QStringLiteral("controls")).toArray();
    if (!frameControls.isEmpty()) handleControls(frameControls, replayed);
    if (cmd == 533) {
        if (data.contains("queueId") && data.contains("ids")) {
            sendWs(570, 0, {{"queueId", data.value("queueId")}, {"ids", data.value("ids")}, {"lastId", "1"}},
                   QStringLiteral("reqId"));
        }
        return;
    }
    const int queueKey = (cmd << 8) | subCmd;
    if (!isHistoryQueue(cmd, subCmd)) {
        const QJsonValue cursor = extractQueueCursor(data, cmd, subCmd);
        if (isValidQueueCursor(cursor)) {
            const QJsonValue existing = m_queueCursors.value(queueKey);
            quint64 oldNum = 0;
            quint64 newNum = 0;
            if (!parseCursorUint64(existing, &oldNum) || !parseCursorUint64(cursor, &newNum) || newNum >= oldNum) {
                m_queueCursors.insert(queueKey, cursor);
                scheduleQueueCursorSave();
            }
        }
    }
    if (!next.isEmpty()) {
        int& pages = m_pullPages[queueKey];
        if (pages++ < kMaxPullPages) {
            sendWs(cmd, subCmd, next, isHistoryQueue(cmd, subCmd) ? QStringLiteral("req_id") : QStringLiteral("reqId"));
        }
    } else {
        m_pullPages.remove(queueKey);
    }
    const QJsonArray readPoints = readPointsOf(data);
    const auto flushReadPoints = qScopeGuard([this, &readPoints, cmd, subCmd]() {
        if (readPoints.isEmpty()) return;
        logRealtime(QStringLiteral("read points via cmd %1/%2: %3").arg(cmd).arg(subCmd).arg(readPoints.size()));
        emit readPointsReceived(readPoints);
    });
    if (userLive || groupLive || userOld || groupOld) {
        handleRealtimeLiveMessages(data, cmd, subCmd, groupLive || groupOld,
                                   userLive || groupLive, userOld || groupOld);
        return;
    }
    if (offlineMsgs) {
        emitMessageBuckets(data, false);
        return;
    }

    if (cmd == 612 || cmd == 610 || cmd == 611) {
        emitReactionArrays(data, cmd != 611, cmd != 610, cmd == 612);
        return;
    }

    if (cmd == 602) {
        handleRealtimeTyping(data);
        return;
    }

    if (cmd == 502 || cmd == 522) {
        handleRealtimeDeliveredSeen(data, cmd);
        return;
    }

    if (cmd == 601 || cmd == 603 || cmd == 604) {
        emitReactionArrays(data, true, true, true);
    }
}

void ZaloSession::handleRealtimeAuth(const QJsonObject& parsed) {
    m_cipherKey = parsed.value("key").toString();
    m_serverQueues.clear();
    m_pullPages.clear();
    m_catchUpCmds.clear();
    if (parsed.value("data").isString()) {
        bool authOk = false;
        const QByteArray body = ZaloCrypto::decodeEventData(parsed.value("data").toString(),
                                                            parsed.value("encrypt").toInt(-1), m_cipherKey, &authOk);
        if (authOk) {
            const QJsonObject authBody = QJsonDocument::fromJson(body).object();
            m_serverQueues = queuesFromAuth(authBody);
            QStringList queueNames;
            for (const auto& q : m_serverQueues)
                queueNames << QStringLiteral("%1_%2").arg(q.first).arg(q.second);
            logRealtime(QStringLiteral("server queues: %1").arg(queueNames.join(QLatin1Char(','))));
        }
    }
    const int interval = m_serverSettings.value("features").toObject().value("socket").toObject()
                             .value("ping_interval").toInt(60000);
    m_pingTimer.start(qMax(10000, interval));
    m_wsAuthedAt.start();
    m_wsAuthRefusals = 0;
    m_realtimeReady = true;
    emit realtimeStateChanged(true);
    pullServerQueues();
    const auto queued = std::exchange(m_pendingWsFrames, {});
    for (const auto& f : queued) sendWs(f.cmd, f.subCmd, f.data, f.reqIdKey);
    return;
}

void ZaloSession::handleRealtimeReplaced() {
    m_replacedByOtherClient = true;
    emit realtimeReplaced();
    logRealtime(QStringLiteral("cmd 3000: another client took over"));
    QMetaObject::invokeMethod(this, [this]() {
        if (m_ws) m_ws->close(QWebSocketProtocol::CloseCode(3000));
    }, Qt::QueuedConnection);
    return;
}

void ZaloSession::handleRealtimeSyncV2(const QJsonObject& parsed, int cmd, int subCmd) {
    QString detail = QString::fromUtf8(QJsonDocument(parsed).toJson(QJsonDocument::Compact));
    if (parsed.value("data").isString()) {
        bool decOk = false;
        const QByteArray dec = ZaloCrypto::decodeEventData(parsed.value("data").toString(),
                                                           parsed.value("encrypt").toInt(-1), m_cipherKey, &decOk);
        if (decOk) detail = QString::fromUtf8(dec);
    }
    if (cmd == 590) {
        const QJsonObject ack = parsed.value("data").isObject()
                                    ? parsed.value("data").toObject()
                                    : QJsonDocument::fromJson(detail.toUtf8()).object();
        QString reqId;
        int err = 0;
        if (syncV2AckOf(ack, &reqId, &err) && !m_syncV2ReqId.isEmpty() && reqId == m_syncV2ReqId) {
            m_syncV2ReqId.clear();
            emit syncV2RequestAcked(err);
        }
    }
    ErrorCatalog::trace("phone-sync", QStringLiteral("ws cmd=%1 sub=%2 %3").arg(cmd).arg(subCmd).arg(detail.left(400)));
    if (cmd == 591) {
        QString reqId;
        int err = 0;
        const QJsonObject ack = parsed.value("data").isObject() ? parsed.value("data").toObject()
                                                                : QJsonDocument::fromJson(detail.toUtf8()).object();
        if (syncV2AckOf(ack, &reqId, &err)) emit syncV2ReleaseAcked(reqId);
    }
    return;
}

void ZaloSession::handleRealtimeUnknownCommand(const QJsonObject& parsed, int cmd, int subCmd) {
    bool decoded = false;
    const QByteArray raw = ZaloCrypto::decodeEventData(parsed.value("data").toString(),
                                                       parsed.value("encrypt").toInt(-1), m_cipherKey, &decoded);
    if (cmd == 621 && !qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG")) {
        fprintf(stderr, "[sync] cmd 621 sub=%d decoded=%s\n", subCmd,
                qPrintable(QString::fromUtf8(raw).left(3000)));
    }
    const QJsonArray points = decoded
        ? readPointsOf(QJsonDocument::fromJson(raw).object().value("data").toObject()) : QJsonArray();
    if (!points.isEmpty()) {
        logRealtime(QStringLiteral("read points via cmd %1/%2: %3").arg(cmd).arg(subCmd).arg(points.size()));
        emit readPointsReceived(points);
    } else if (!m_unhandledCmdsLogged.contains((cmd << 8) | subCmd)) {
        m_unhandledCmdsLogged.insert((cmd << 8) | subCmd);
        logRealtime(QStringLiteral("unhandled cmd %1/%2").arg(cmd).arg(subCmd));
    }
    return;
}

void ZaloSession::handleRealtimeLiveMessages(const QJsonObject& data, int cmd, int subCmd, bool isGroup,
                                               bool live, bool old) {
    if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
        fprintf(stderr, "[sync] ws msgs cmd=%d/%d userMsgs=%d groupMsgs=%d pageMsgs=%d keys=%s\n", cmd, subCmd,
                data.value("msgs").toArray().size(), data.value("groupMsgs").toArray().size(),
                data.value("pageMsgs").toArray().size(),
                qPrintable(data.keys().join(QLatin1Char(','))));
    QJsonArray msgs = data.value(isGroup ? "groupMsgs" : "msgs").toArray();
    // Zalo delivers paged/old messages in `pageMsgs`, not only in `msgs`.
    // Dropping that array is why messages missed while offline never showed.
    for (const QJsonValue& v : data.value(QStringLiteral("pageMsgs")).toArray()) msgs.append(v);
    msgs = splitReactionMessages(msgs, isGroup, live);
    // Only advance the saved cursor when a frame actually carried messages;
    // empty ack frames would otherwise skip missed messages on next launch.
    if (!msgs.isEmpty() && !data.value(QStringLiteral("lastActionId")).toString().isEmpty()) {
        setFetchCursor(data.value(QStringLiteral("lastActionId")).toString(),
                       data.value(QStringLiteral("lastActionIdOther")).toString());
        emit fetchCursorChanged(m_fetchCursor, m_fetchCursorOther);
    }
    if (!msgs.isEmpty() || old) emit messagesReceived(msgs, isGroup, old);
}

void ZaloSession::handleRealtimeTyping(const QJsonObject& data) {
    for (const QJsonValue& v : data.value("actions").toArray()) {
        const QJsonObject action = v.toObject();
        if (action.value("act_type").toString() != "typing") continue;
        QString rawData = action.value("data").toString().trimmed();
        if (!rawData.startsWith('{') && !rawData.isEmpty()) rawData = "{" + rawData + "}";
        const QJsonObject t = QJsonDocument::fromJson(rawData.toUtf8()).object();
        if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
            fprintf(stderr, "[presence] typing action=%s raw=%s parsed=%s\n",
                    qPrintable(action.value("act").toString()), qPrintable(rawData),
                    qPrintable(QJsonDocument(t).toJson(QJsonDocument::Compact)));
        const bool isGroup = action.value("act").toString() == "gtyping";
        const QString uid = jsonIdText(t.value("uid"));
        // Zalo's typing frame carries the sender's platform: isPC=1 for a
        // desktop client, isPC=0 for phone.  Web clients send isWeb.
        QString platform = t.value(QStringLiteral("platform")).toString();
        if (platform.isEmpty()) {
            if (t.value(QStringLiteral("isPC")).toInt() != 0 || t.value(QStringLiteral("isPc")).toBool()
                || t.value(QStringLiteral("is_pc")).toInt() != 0) platform = QStringLiteral("pc");
            else if (t.value(QStringLiteral("isWeb")).toInt() != 0 || t.value(QStringLiteral("is_web")).toInt() != 0)
                platform = QStringLiteral("web");
            else platform = QStringLiteral("mobile");
        }
        emit typingReceived(isGroup ? jsonIdText(t.value("gid")) : uid, uid, isGroup, platform);
    }
    return;
}

void ZaloSession::handleRealtimeDeliveredSeen(const QJsonObject& data, int cmd) {
    for (const QJsonValue& v : data.value("delivereds").toArray()) {
        const QJsonObject del = v.toObject();
        const QString thread = jsonIdText(del.value(cmd == 522 ? "groupId" : "idTo"));
        const QString msgId = jsonIdText(del.value("msgId"));
        if (!thread.isEmpty() && !msgId.isEmpty()) {
            emit deliveredReceived(thread, msgId, cmd == 522);
        } else if (!thread.isEmpty() && msgId.isEmpty() && cmd == 502) {
            qint64 ts = del.value("ts").toVariant().toLongLong();
            if (ts <= 0) ts = del.value("dTs").toVariant().toLongLong();
            if (ts <= 0) ts = del.value("deliveredTs").toVariant().toLongLong();
            if (ts > 0) emit deliveredTsReceived(thread, ts, false);
        }
    }
    if (cmd == 502) {
        for (const QJsonValue& v : data.value("seens").toArray()) {
            const QJsonObject seen = v.toObject();
            const QString thread = jsonIdText(seen.value("idTo"));
            const QString msgId = jsonIdText(seen.value("msgId"));
            if (thread.isEmpty() || msgId.isEmpty()) continue;
            emit seenReceived(thread, msgId, thread, false);
        }
    } else {
        for (const QJsonValue& v : data.value("groupSeens").toArray()) {
            const QJsonObject seen = v.toObject();
            const QString groupId = jsonIdText(seen.value("groupId"));
            const QString msgId = jsonIdText(seen.value("msgId"));
            if (groupId.isEmpty() || msgId.isEmpty()) continue;
            for (const QJsonValue& u : seen.value("seenUids").toArray()) {
                const QString uid = jsonIdText(u);
                if (uid.isEmpty()) continue;
                emit seenReceived(groupId, msgId, uid, true);
            }
        }
    }
    return;
}

void ZaloSession::emitReactionArrays(const QJsonObject& data, bool users, bool groups, bool live) {
    auto normalise = [](const QJsonArray& in) {
        QJsonArray out;
        for (const QJsonValue& v : in) {
            QJsonObject r = v.toObject();
            if (r.value("content").isString())
                r["content"] = QJsonDocument::fromJson(r.value("content").toString().toUtf8()).object();
            out.append(r);
        }
        return out;
    };
    if (users) {
        const QJsonArray reacts = normalise(data.value("reacts").toArray());
        if (!reacts.isEmpty()) emit reactionsReceived(reacts, false, live);
    }
    if (groups) {
        const QJsonArray reactGroups = normalise(data.value("reactGroups").toArray());
        if (!reactGroups.isEmpty()) emit reactionsReceived(reactGroups, true, live);
    }
}

QJsonArray ZaloSession::splitReactionMessages(const QJsonArray& msgs, bool isGroup, bool live) {
    QJsonArray kept, reactions;
    for (const QJsonValue& v : msgs) {
        const QJsonObject m = v.toObject();
        if (m.value("msgType").toString() != QLatin1String("chat.reaction")) {
            kept.append(v);
            continue;
        }
        QJsonValue content = m.value("content");
        QJsonObject c = content.isString() ? QJsonDocument::fromJson(content.toString().toUtf8()).object() : content.toObject();
        if (c.value("params").isString()) {
            const QJsonObject inner = QJsonDocument::fromJson(c.value("params").toString().toUtf8()).object();
            if (inner.contains("rMsg")) c = inner;
        }
        if (!c.contains("rMsg")) continue;
        QJsonObject r = m;
        r["content"] = c;
        reactions.append(r);
    }
    if (!reactions.isEmpty()) emit reactionsReceived(reactions, isGroup, live);
    return kept;
}

void ZaloSession::emitMessageBuckets(const QJsonObject& data, bool isOld) {
    QJsonArray users = data.value("msgs").toArray();
    for (const QJsonValue& v : data.value("pageMsgs").toArray()) users.append(v);
    users = splitReactionMessages(users, false, false);
    const QJsonArray groups = splitReactionMessages(data.value("groupMsgs").toArray(), true, false);
    emitReactionArrays(data, true, true, false);
    if (!users.isEmpty()) emit messagesReceived(users, false, isOld);
    if (!groups.isEmpty()) emit messagesReceived(groups, true, isOld);
}

void ZaloSession::handleControls(const QJsonArray& controls, bool replayed) {
    for (const QJsonValue& v : controls) {
        const QJsonValue rawContent = v.toObject().value("content");
        const QJsonObject content = rawContent.isString()
            ? QJsonDocument::fromJson(rawContent.toString().toUtf8()).object()
            : rawContent.toObject();
        const QString type = content.value("act_type").toString();
        if (type.contains(QStringLiteral("sync"), Qt::CaseInsensitive)
            || type.contains(QStringLiteral("transfer"), Qt::CaseInsensitive)
            || type.contains(QStringLiteral("backup"), Qt::CaseInsensitive)) {
            logRealtime(QStringLiteral("control type=%1 act=%2").arg(type, content.value("act").toString()));
        }
        if (type == "file_done" || type == "voice_aac_success") {
            const QString fileId = jsonIdText(content.value("fileId"));
            const QJsonValue raw = content.value("data");
            QJsonObject fileData = raw.isString()
                ? QJsonDocument::fromJson(raw.toString().toUtf8()).object() : raw.toObject();
            if (type == "voice_aac_success") fileData = Detail::expandVoiceUploadConfirmation(fileData);
            auto waiter = m_uploadWaiters.take(fileId);
            if (waiter) {
                waiter(fileData);
            } else if (!fileId.isEmpty()) {
                m_earlyFileDone.insert(fileId, fileData);
                QTimer::singleShot(120000, this, [this, fileId]() { m_earlyFileDone.remove(fileId); });
            }
        } else if (type == "voip") {
            emit voipControlReceived(content);
        } else if (type == "syncmsgmb" || type == "transfer_msg" || type == "transfer_sync2"
                   || type == "transfer_after_login") {
            emit mobileSyncControlReceived(content);
        } else if (type == "fr") {
            const QString act = content.value("act").toString();
            if (act == "pin_create" || act == "pin_unpin") {
                QJsonValue cdata = content.value("data");
                const QString raw = cdata.toString().trimmed();
                if (raw.startsWith('{') || raw.startsWith('[')) {
                    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
                    cdata = doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
                }
                emit controlReceived("pin_board", act, cdata, replayed);
            } else if (act != "req") {
                QJsonValue parsedData = content.value("data");
                if (parsedData.isString()) {
                    const QString raw = parsedData.toString().trimmed();
                    if (raw.startsWith('{') || raw.startsWith('[')) {
                        QJsonParseError err;
                        const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &err);
                        if (err.error == QJsonParseError::NoError && !doc.isNull()) {
                            parsedData = doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
                        }
                    }
                }
                emit friendEventReceived(act, parsedData);
            }
        } else if (!type.isEmpty()) {
            QJsonValue data = content.value("data");
            const QString raw = data.toString().trimmed();
            if (raw.startsWith('{') || raw.startsWith('[')) {
                const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
                data = doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
            }
            emit controlReceived(type, content.value("act").toString(), data, replayed);
        }
    }
}

}
