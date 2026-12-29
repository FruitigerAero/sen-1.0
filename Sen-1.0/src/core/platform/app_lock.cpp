#include "app_lock.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QEvent>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QSettings>

namespace Sen::Core::Platform {

namespace {

QByteArray derive(const QString& passcode, const QByteArray& salt, int iterations) {
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, passcode.toUtf8(), salt,
                                              iterations, 32);
}

bool sameBytes(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    return diff == 0;
}

}

AppLock::AppLock(QObject* parent) : QObject(parent) {
    QSettings settings;
    m_salt = QByteArray::fromBase64(settings.value("lock/salt").toByteArray());
    m_hash = QByteArray::fromBase64(settings.value("lock/hash").toByteArray());
    const int stored = settings.value("lock/iterations").toInt();
    m_iterations = stored > 0 ? stored : kIterations;
    m_autoLockMinutes = qBound(0, settings.value("lock/autoMinutes", 0).toInt(), 24 * 60);
    m_failures = qMax(0, settings.value("lock/failures", 0).toInt());
    m_blockedUntil = settings.value("lock/blockedUntil", 0).toLongLong();
    m_locked = hasPasscode();

    m_idle.setSingleShot(true);
    connect(&m_idle, &QTimer::timeout, this, [this]() {
        if (m_callActive) {
            restartIdle();
            return;
        }
        if (hasPasscode()) lock();
    });
    m_retryTick.setInterval(1000);
    connect(&m_retryTick, &QTimer::timeout, this, [this]() {
        if (retryAfterSeconds() == 0) m_retryTick.stop();
        emit retryChanged();
    });
    if (retryAfterSeconds() > 0) m_retryTick.start();
    restartIdle();
}

AppLock::~AppLock() {
    if (m_filterInstalled && QCoreApplication::instance()) {
        QCoreApplication::instance()->removeEventFilter(this);
        m_filterInstalled = false;
    }
}

void AppLock::setAutoLockMinutes(int minutes) {
    minutes = qBound(0, minutes, 24 * 60);
    if (minutes == m_autoLockMinutes) return;
    m_autoLockMinutes = minutes;
    QSettings().setValue("lock/autoMinutes", minutes);
    restartIdle();
    emit autoLockChanged();
}

int AppLock::retryAfterSeconds() const {
    const qint64 left = m_blockedUntil - QDateTime::currentMSecsSinceEpoch();
    return left > 0 ? int((left + 999) / 1000) : 0;
}

bool AppLock::verify(const QString& passcode) const {
    return hasPasscode() && sameBytes(derive(passcode, m_salt, m_iterations), m_hash);
}

bool AppLock::verifyWithLockout(const QString& passcode) {
    if (retryAfterSeconds() > 0) return false;
    if (verify(passcode)) {
        if (m_failures != 0 || m_blockedUntil != 0) {
            m_failures = 0;
            m_blockedUntil = 0;
            QSettings settings;
            settings.remove("lock/failures");
            settings.remove("lock/blockedUntil");
        }
        return true;
    }
    ++m_failures;
    if (m_failures >= kFreeAttempts) {
        const int round = qMin(m_failures - kFreeAttempts, 10);
        m_blockedUntil = QDateTime::currentMSecsSinceEpoch()
                         + qint64(kPenaltySeconds) * 1000 * (qint64(1) << round);
        m_retryTick.start();
    }
    persistFailureState();
    emit retryChanged();
    return false;
}

void AppLock::persistFailureState() {
    QSettings settings;
    settings.setValue("lock/failures", m_failures);
    settings.setValue("lock/blockedUntil", m_blockedUntil);
}

bool AppLock::setPasscode(const QString& current, const QString& passcode) {
    if (passcode.size() < kMinLength) return false;
    if (hasPasscode() && !verifyWithLockout(current)) return false;
    QByteArray salt(16, '\0');
    QRandomGenerator::system()->generate(reinterpret_cast<quint32*>(salt.data()),
                                         reinterpret_cast<quint32*>(salt.data() + salt.size()));
    m_salt = salt;
    m_iterations = kIterations;
    m_hash = derive(passcode, salt, m_iterations);
    QSettings settings;
    settings.setValue("lock/salt", m_salt.toBase64());
    settings.setValue("lock/hash", m_hash.toBase64());
    settings.setValue("lock/iterations", kIterations);
    restartIdle();
    emit passcodeChanged();
    return true;
}

bool AppLock::removePasscode(const QString& current) {
    if (!hasPasscode() || !verifyWithLockout(current)) return false;
    forgetPasscode();
    return true;
}

void AppLock::forgetPasscode() {
    m_failures = 0;
    m_blockedUntil = 0;
    m_retryTick.stop();
    m_salt.clear();
    m_hash.clear();
    m_iterations = kIterations;
    QSettings settings;
    settings.remove("lock/salt");
    settings.remove("lock/hash");
    settings.remove("lock/iterations");
    settings.remove("lock/failures");
    settings.remove("lock/blockedUntil");
    if (m_locked) {
        m_locked = false;
        emit lockedChanged();
    }
    m_idle.stop();
    syncEventFilter();
    emit retryChanged();
    emit passcodeChanged();
}

void AppLock::lockForSleep() {
    if (hasPasscode() && m_autoLockMinutes > 0) lock();
}

void AppLock::setCallActive(bool active) {
    if (m_callActive == active) return;
    m_callActive = active;
    if (!active) restartIdle();
}

void AppLock::lock() {
    if (!hasPasscode() || m_locked) return;
    m_locked = true;
    m_idle.stop();
    syncEventFilter();
    emit lockedChanged();
}

bool AppLock::unlock(const QString& passcode) {
    if (!m_locked) return true;
    if (!verifyWithLockout(passcode)) return false;
    {
        QSettings settings;
        if (m_iterations != kIterations) {
            m_hash = derive(passcode, m_salt, kIterations);
            m_iterations = kIterations;
            settings.setValue("lock/hash", m_hash.toBase64());
            settings.setValue("lock/iterations", kIterations);
        }
    }
    m_locked = false;
    restartIdle();
    emit retryChanged();
    emit lockedChanged();
    return true;
}

void AppLock::noteActivity() {
    if (m_locked || !m_idle.isActive()) return;
    if (m_lastActivity.isValid() && m_lastActivity.elapsed() < 1000) return;
    m_lastActivity.restart();
    m_idle.start();
}

void AppLock::syncEventFilter() {
    const bool want = hasPasscode() && m_autoLockMinutes > 0 && !m_locked;
    if (want == m_filterInstalled) return;
    if (QCoreApplication* app = QCoreApplication::instance()) {
        if (want) app->installEventFilter(this);
        else app->removeEventFilter(this);
    }
    m_filterInstalled = want;
}

void AppLock::restartIdle() {
    m_lastActivity.invalidate();
    if (hasPasscode() && m_autoLockMinutes > 0 && !m_locked) m_idle.start(m_autoLockMinutes * 60 * 1000);
    else m_idle.stop();
    syncEventFilter();
}

bool AppLock::eventFilter(QObject* watched, QEvent* event) {
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::Wheel:
    case QEvent::TouchBegin:
        noteActivity();
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

}
