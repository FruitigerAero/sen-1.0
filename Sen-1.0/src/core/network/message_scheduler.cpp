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

#include <algorithm>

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

bool writeKeyFile(const QString& path, const QByteArray& key) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return file.write(key) == key.size();
}

QString encryptPayload(const QByteArray& plain, const QByteArray& key) {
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

QByteArray decryptPayload(const QString& stored, const QByteArray& key) {
    QString b64 = stored;
    if (b64.startsWith(QLatin1String(kEncPrefix))) b64 = b64.mid(int(qstrlen(kEncPrefix)));
    const QByteArray blob = QByteArray::fromBase64(b64.toLatin1());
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
    ++m_gen;
    m_uid = uid;
    m_keyRetryScheduled = false;
    m_keyRetryDelayMs = 2000;
    m_entries.clear();
    m_needLoad = false;
    m_pendingStored.clear();
    m_pendingLegacy = false;
    if (!m_uid.isEmpty()) {
        QSettings settings;
        const QString stored = settings.value(settingsKey(m_uid)).toString();
        if (!stored.isEmpty()) {
            m_pendingStored = stored;
            m_pendingLegacy = !stored.startsWith(QLatin1String(kEncPrefix));
            m_needLoad = true;
        }
    }
    if (m_needLoad) {
        if (m_key.size() == 32) loadStored();
        else ensureKey();
    }
    updateTimer();
    emit changed();
}

void MessageScheduler::loadStored() {
    if (!m_needLoad || m_uid.isEmpty() || m_key.size() != 32) return;
    m_needLoad = false;
    const QString stored = m_pendingStored;
    const bool legacyPlaintext = m_pendingLegacy;
    m_pendingStored.clear();
    m_pendingLegacy = false;
    const QVector<Entry> pending = m_entries;
    m_entries.clear();
    bool recovered = false;
    const QByteArray json = legacyPlaintext ? stored.toUtf8() : decryptPayload(stored, m_key);
    const QJsonArray arr = QJsonDocument::fromJson(json).array();
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        Entry e;
        e.id = o.value("id").toString();
        e.convId = o.value("convId").toString();
        e.isGroup = o.value("isGroup").toBool();
        e.text = o.value("text").toString();
        e.mentions = o.value("mentions").toArray();
        e.sendAt = o.value("sendAt").toVariant().toLongLong();
        e.state = o.value("state").toString("pending");
        if (e.state == QLatin1String("sending")) {
            e.state = QStringLiteral("failed");
            recovered = true;
        }
        if (!e.id.isEmpty() && !e.convId.isEmpty() && !e.text.isEmpty()) m_entries.append(e);
    }
    for (const Entry& e : pending) {
        const bool duplicate = std::any_of(m_entries.cbegin(), m_entries.cend(),
                                           [&](const Entry& loaded) { return loaded.id == e.id; });
        if (!duplicate) m_entries.append(e);
    }
    if (legacyPlaintext || recovered) save();
}

void MessageScheduler::ensureKey() {
    if (m_key.size() == 32 || m_keyPending) return;
    m_keyPending = true;
    const QString account = QStringLiteral("settings-key");
    const QString purpose = QStringLiteral("scheduled_messages");
    Platform::SecretStore::readAsync(
        account, purpose, this,
        [this](Platform::SecretStore::ReadResult result) {
            m_keyPending = false;
            if (result.status == Platform::SecretStore::ReadStatus::Found && result.value.size() == 32) {
                m_key = result.value;
                finishKeyReady();
                return;
            }
            if (result.status == Platform::SecretStore::ReadStatus::Unavailable) {
                if (!m_keyRetryScheduled) {
                    m_keyRetryScheduled = true;
                    QTimer::singleShot(m_keyRetryDelayMs, this, [this]() {
                        m_keyRetryScheduled = false;
                        m_keyRetryDelayMs = qMin(m_keyRetryDelayMs * 2, 60000);
                        ensureKey();
                    });
                }
                return;
            }
            if (result.status != Platform::SecretStore::ReadStatus::Missing) return;
            const QByteArray fallback = readKeyFile(QString::fromUtf8(fallbackKeyPath()));
            if (fallback.size() == 32) {
                m_key = fallback;
                finishKeyReady();
                return;
            }
            createKey();
        });
}

void MessageScheduler::createKey() {
    if (m_key.size() == 32 || m_keyPending) return;
    m_keyPending = true;
    QByteArray key(32, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char*>(key.data()), key.size()) != 1) {
        m_keyPending = false;
        return;
    }
    const QString account = QStringLiteral("settings-key");
    const QString purpose = QStringLiteral("scheduled_messages");
    const QString path = QString::fromUtf8(fallbackKeyPath());
    Platform::SecretStore::writeAsync(
        account, key, purpose, this,
        [this, key, path](bool ok) {
            m_keyPending = false;
            if (!ok && !writeKeyFile(path, key)) return;
            m_key = key;
            finishKeyReady();
        });
}

void MessageScheduler::finishKeyReady() {
    if (m_key.size() != 32) return;
    m_keyRetryScheduled = false;
    m_keyRetryDelayMs = 2000;
    if (m_needLoad) loadStored();
    if (m_saveQueued) {
        m_saveQueued = false;
        save();
    }
    updateTimer();
    emit changed();
}

void MessageScheduler::clear() {
    ++m_gen;
    m_uid.clear();
    m_entries.clear();
    updateTimer();
    emit changed();
    m_key.clear();
}

bool MessageScheduler::schedule(const QString& convId, bool isGroup, const QString& text, qint64 sendAtMs,
                                QString* error, const QJsonArray& mentions) {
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
    if (isGroup) e.mentions = mentions;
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

void MessageScheduler::retry(const QString& id) {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (Entry& e : m_entries) {
        if (e.id != id || e.state != QLatin1String("failed")) continue;
        e.state = QStringLiteral("pending");
        e.sendAt = qMin(e.sendAt, nowMs);
        save();
        updateTimer();
        emit changed();
        runDue(nowMs);
        return;
    }
}

void MessageScheduler::markWaiting(qint64 nowMs) {
    bool marked = false;
    for (Entry& e : m_entries) {
        if (e.waiting || e.state != QLatin1String("pending") || e.sendAt > nowMs) continue;
        e.waiting = true;
        marked = true;
    }
    if (marked) emit changed();
}

QVariantList MessageScheduler::entriesFor(const QString& convId) const {
    QVariantList out;
    for (const auto& e : m_entries) {
        if (e.convId != convId || e.state == "sent" || e.state == "cancelled") continue;
        out.append(QVariantMap{{"id", e.id}, {"text", e.text}, {"sendAt", e.sendAt},
                               {"state", e.waiting ? QStringLiteral("waiting") : e.state}});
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
        if (!m_sender) {
            updateTimer();
            break;
        }
        if (sendingInFlight) {
            updateTimer();
            break;
        }
        if (m_ready && !m_ready()) {
            markWaiting(nowMs);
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
        entry.waiting = false;
        const QString id = entry.id;
        const QString convId = entry.convId;
        const bool isGroup = entry.isGroup;
        const QString text = entry.text;
        const QJsonArray mentions = entry.mentions;
        save();
        emit changed();
        QPointer<MessageScheduler> self(this);
        const quint64 gen = m_gen;
        m_sender(convId, isGroup, text, mentions, [self, id, gen](bool ok, const QString& error) {
            if (!self || self->m_gen != gen) return;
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

void MessageScheduler::save() {
    if (m_uid.isEmpty()) return;
    if (m_key.size() != 32) {
        m_saveQueued = true;
        ensureKey();
        return;
    }
    QJsonArray arr;
    for (const auto& e : m_entries) {
        if (e.state == "sent" || e.state == "cancelled") continue;
        QJsonObject row{{"id", e.id}, {"convId", e.convId}, {"isGroup", e.isGroup}, {"text", e.text},
                        {"sendAt", e.sendAt}, {"state", e.state}};
        if (!e.mentions.isEmpty()) row.insert("mentions", e.mentions);
        arr.append(row);
    }
    QSettings settings;
    const QString payload = encryptPayload(QJsonDocument(arr).toJson(QJsonDocument::Compact), m_key);
    if (!payload.isEmpty()) settings.setValue(settingsKey(m_uid), payload);
}

}
