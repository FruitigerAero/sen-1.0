#include "message_scheduler.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QVariantMap>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include "core/platform/secret_store.h"

namespace Sen::Core::Network {

namespace {

constexpr int kCheckIntervalMs = 15000;
constexpr qint64 kMinLeadMs = 30000;
constexpr qint64 kSendTimeoutMs = 60000;
constexpr auto kEncPrefix = "enc:v1:";

QString settingsKey(const QString& uid) { return QStringLiteral("scheduler/") + uid; }

QByteArray fallbackKeyPath() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("scheduler.key")).toUtf8();
}

QByteArray readKeyFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray key = file.readAll();
    return key.size() == 32 ? key : QByteArray();
}

QByteArray schedulerKey() {
    static QByteArray cached;
    if (!cached.isEmpty()) return cached;
    const QString purpose = QStringLiteral("scheduled_messages");
    const QString account = QStringLiteral("settings-key");
    cached = Platform::SecretStore::read(account, purpose);
    if (cached.size() == 32) return cached;
    const QString path = QString::fromUtf8(fallbackKeyPath());
    cached = readKeyFile(path);
    if (cached.size() == 32) return cached;
    QByteArray key(32, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char*>(key.data()), key.size()) != 1) return {};
    if (!Platform::SecretStore::write(account, key, purpose)) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return {};
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        if (file.write(key) != key.size()) return {};
    }
    cached = key;
    return cached;
}

QString encryptPayload(const QByteArray& plain) {
    const QByteArray key = schedulerKey();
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
    return QString::fromLatin1(kEncPrefix) + QString::fromLatin1(blob.toBase64());
}

QByteArray decryptPayload(const QString& stored) {
    QString b64 = stored;
    if (b64.startsWith(QLatin1String(kEncPrefix))) b64 = b64.mid(int(qstrlen(kEncPrefix)));
    const QByteArray blob = QByteArray::fromBase64(b64.toLatin1());
    if (blob.size() < 28) return {};
    const QByteArray key = schedulerKey();
    if (key.size() != 32) return {};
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

}

MessageScheduler::MessageScheduler(QObject* parent) : QObject(parent) {
    m_timer = new QTimer(this);
    m_timer->setInterval(kCheckIntervalMs);
    connect(m_timer, &QTimer::timeout, this, [this]() { runDue(QDateTime::currentMSecsSinceEpoch()); });
}

void MessageScheduler::updateTimer() {
    bool hasPending = false;
    for (const auto& e : m_entries) {
        if (e.state == QLatin1String("pending") || e.state == QLatin1String("sending")) {
            hasPending = true;
            break;
        }
    }
    if (hasPending) {
        if (!m_timer->isActive()) m_timer->start();
    } else if (m_timer->isActive()) {
        m_timer->stop();
    }
}

void MessageScheduler::setAccount(const QString& uid) {
    m_uid = uid;
    m_entries.clear();
    if (!m_uid.isEmpty()) {
        QSettings settings;
        const QString stored = settings.value(settingsKey(m_uid)).toString();
        const bool legacyPlaintext = !stored.isEmpty() && !stored.startsWith(QLatin1String(kEncPrefix));
        const QByteArray json = legacyPlaintext ? stored.toUtf8() : decryptPayload(stored);
        const QJsonArray arr = QJsonDocument::fromJson(json).array();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            Entry e;
            e.id = o.value("id").toString();
            e.convId = o.value("convId").toString();
            e.isGroup = o.value("isGroup").toBool();
            e.text = o.value("text").toString();
            e.sendAt = o.value("sendAt").toVariant().toLongLong();
            e.state = o.value("state").toString("pending");
            if (e.state == QLatin1String("sending")) e.sendingSince = QDateTime::currentMSecsSinceEpoch();
            if (!e.id.isEmpty() && !e.convId.isEmpty() && !e.text.isEmpty()) m_entries.append(e);
        }
        if (legacyPlaintext) save();
    }
    updateTimer();
    emit changed();
}

void MessageScheduler::clear() {
    m_entries.clear();
    updateTimer();
    emit changed();
    save();
}

bool MessageScheduler::schedule(const QString& convId, bool isGroup, const QString& text, qint64 sendAtMs,
                                QString* error) {
    const QString clean = text.trimmed();
    if (clean.isEmpty() || convId.isEmpty()) {
        if (error) error->clear();
        return false;
    }
    if (sendAtMs <= QDateTime::currentMSecsSinceEpoch() + kMinLeadMs) {
        if (error) *error = QStringLiteral("past");
        return false;
    }
    Entry e;
    e.id = QStringLiteral("sched-%1-%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(++m_seq);
    e.convId = convId;
    e.isGroup = isGroup;
    e.text = clean;
    e.sendAt = sendAtMs;
    e.state = QStringLiteral("pending");
    m_entries.append(e);
    save();
    updateTimer();
    emit changed();
    return true;
}

void MessageScheduler::cancel(const QString& id) {
    for (int i = 0; i < m_entries.size(); ++i) {
        auto& e = m_entries[i];
        if (e.id == id && (e.state == "pending" || e.state == "failed")) {
            e.state = QStringLiteral("cancelled");
            save();
            m_entries.removeAt(i);
            updateTimer();
            emit changed();
            return;
        }
    }
}

QVariantList MessageScheduler::entriesFor(const QString& convId) const {
    QVariantList out;
    for (const auto& e : m_entries) {
        if (e.convId != convId || e.state == "sent" || e.state == "cancelled") continue;
        out.append(QVariantMap{{"id", e.id}, {"text", e.text}, {"sendAt", e.sendAt}, {"state", e.state}});
    }
    return out;
}

void MessageScheduler::runDue(qint64 nowMs) {
    if (m_runningDue) {
        m_runDueAgain = true;
        return;
    }
    m_runningDue = true;
    do {
        m_runDueAgain = false;
        bool timedOut = false;
        for (auto& e : m_entries) {
            if (e.state == QLatin1String("sending") && e.sendingSince > 0 && nowMs - e.sendingSince >= kSendTimeoutMs) {
                e.state = QStringLiteral("failed");
                timedOut = true;
            }
        }
        if (timedOut) {
            save();
            emit sendFailed(QString());
            emit changed();
        }
        bool sendingInFlight = false;
        for (const auto& e : m_entries) {
            if (e.state == QLatin1String("sending")) {
                sendingInFlight = true;
                break;
            }
        }
        if (sendingInFlight || !m_sender || (m_ready && !m_ready())) {
            updateTimer();
            break;
        }
        int dueIndex = -1;
        for (int i = 0; i < m_entries.size(); ++i) {
            const auto& e = m_entries[i];
            if (e.state != QLatin1String("pending") || e.sendAt > nowMs) continue;
            if (dueIndex < 0 || e.sendAt < m_entries[dueIndex].sendAt) dueIndex = i;
        }
        if (dueIndex < 0) {
            updateTimer();
            break;
        }
        auto& entry = m_entries[dueIndex];
        entry.state = QStringLiteral("sending");
        entry.sendingSince = nowMs;
        const QString id = entry.id;
        const QString convId = entry.convId;
        const bool isGroup = entry.isGroup;
        const QString text = entry.text;
        save();
        emit changed();
        QPointer<MessageScheduler> self(this);
        m_sender(convId, isGroup, text, [self, id](bool ok, const QString& error) {
            if (!self) return;
            for (auto& entry : self->m_entries) {
                if (entry.id != id) continue;
                entry.state = ok ? QStringLiteral("sent") : QStringLiteral("failed");
                if (!ok) emit self->sendFailed(error);
            }
            self->save();
            if (ok) {
                for (int i = self->m_entries.size() - 1; i >= 0; --i) {
                    if (self->m_entries[i].id == id) self->m_entries.removeAt(i);
                }
            }
            self->updateTimer();
            emit self->changed();
            self->runDue(QDateTime::currentMSecsSinceEpoch());
        });
    } while (m_runDueAgain);
    m_runningDue = false;
}

void MessageScheduler::save() const {
    if (m_uid.isEmpty()) return;
    QJsonArray arr;
    for (const auto& e : m_entries) {
        if (e.state == "sent" || e.state == "cancelled") continue;
        arr.append(QJsonObject{{"id", e.id}, {"convId", e.convId}, {"isGroup", e.isGroup}, {"text", e.text},
                               {"sendAt", e.sendAt}, {"state", e.state}});
    }
    QSettings settings;
    const QString payload = encryptPayload(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    if (!payload.isEmpty()) settings.setValue(settingsKey(m_uid), payload);
}

}
