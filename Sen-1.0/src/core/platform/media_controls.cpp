#include "media_controls.h"

#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusMessage>
#include <QGuiApplication>

namespace Sen::Core::Platform {

namespace {

const QString kServiceName = QStringLiteral("org.mpris.MediaPlayer2.sen");
const QString kObjectPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kPropertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kPlayerInterface = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString kTrackPath = QStringLiteral("/org/mpris/MediaPlayer2/Track/current");
const QString kNoTrackPath = QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack");

MediaControls* ownerOf(QObject* adaptor) {
    return static_cast<MediaControls*>(adaptor->parent());
}

}

MprisRootAdaptor::MprisRootAdaptor(MediaControls* owner) : QDBusAbstractAdaptor(owner) {}

QString MprisRootAdaptor::identity() const {
    return QStringLiteral("Sen");
}

QString MprisRootAdaptor::desktopEntry() const {
    return QGuiApplication::desktopFileName();
}

MprisPlayerAdaptor::MprisPlayerAdaptor(MediaControls* owner) : QDBusAbstractAdaptor(owner) {}

QString MprisPlayerAdaptor::playbackStatus() const {
    return static_cast<const MediaControls*>(parent())->currentStatusName();
}

QVariantMap MprisPlayerAdaptor::metadata() const {
    return static_cast<const MediaControls*>(parent())->currentMetadata();
}

qlonglong MprisPlayerAdaptor::position() const {
    return static_cast<const MediaControls*>(parent())->currentPositionUs();
}

bool MprisPlayerAdaptor::canPlay() const {
    return static_cast<const MediaControls*>(parent())->hasTrack();
}

bool MprisPlayerAdaptor::canPause() const {
    return static_cast<const MediaControls*>(parent())->hasTrack();
}

bool MprisPlayerAdaptor::canSeek() const {
    return static_cast<const MediaControls*>(parent())->hasTrack();
}

void MprisPlayerAdaptor::Play() {
    emit ownerOf(this)->playRequested();
}

void MprisPlayerAdaptor::Pause() {
    emit ownerOf(this)->pauseRequested();
}

void MprisPlayerAdaptor::PlayPause() {
    emit ownerOf(this)->playPauseRequested();
}

void MprisPlayerAdaptor::Stop() {
    emit ownerOf(this)->stopRequested();
}

void MprisPlayerAdaptor::Seek(qlonglong offsetUs) {
    emit ownerOf(this)->seekRequested(offsetUs / 1000);
}

void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath& trackId, qlonglong positionUs) {
    if (trackId.path() != kTrackPath) return;
    emit ownerOf(this)->setPositionRequested(positionUs / 1000);
}

MediaControls::MediaControls(QObject* parent) : QObject(parent) {}

MediaControls::~MediaControls() {
    if (!m_registered) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.unregisterObject(kObjectPath);
    bus.unregisterService(kServiceName);
}

bool MediaControls::start() {
    if (m_registered) return true;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    new MprisRootAdaptor(this);
    new MprisPlayerAdaptor(this);
    if (!bus.registerService(kServiceName)) return false;
    if (!bus.registerObject(kObjectPath, this, QDBusConnection::ExportAdaptors)) {
        bus.unregisterService(kServiceName);
        return false;
    }
    m_registered = true;
    return true;
}

QString MediaControls::statusName(Status status) {
    switch (status) {
    case Status::Playing: return QStringLiteral("Playing");
    case Status::Paused: return QStringLiteral("Paused");
    case Status::Stopped: break;
    }
    return QStringLiteral("Stopped");
}

QVariantMap MediaControls::metadataFor(const QString& title, qint64 durationMs) {
    if (title.isEmpty()) return {{QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(kNoTrackPath))}};
    return {
        {QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(kTrackPath))},
        {QStringLiteral("mpris:length"), qlonglong(qMax<qint64>(0, durationMs) * 1000)},
        {QStringLiteral("xesam:title"), title},
    };
}

QVariantMap MediaControls::diffProperties(const QVariantMap& before, const QVariantMap& after) {
    QVariantMap changed;
    for (auto it = after.cbegin(); it != after.cend(); ++it) {
        if (!before.contains(it.key()) || before.value(it.key()) != it.value()) changed.insert(it.key(), it.value());
    }
    return changed;
}

void MediaControls::update(Status status, const QString& title, qint64 durationMs, qint64 positionMs) {
    m_status = status;
    m_title = title;
    m_durationMs = durationMs;
    m_positionMs = positionMs;
    if (!m_registered) return;
    QVariantMap current{
        {QStringLiteral("PlaybackStatus"), statusName(status)},
        {QStringLiteral("Metadata"), metadataFor(title, durationMs)},
    };
    const QVariantMap changed = diffProperties(m_lastProperties, current);
    m_lastProperties = current;
    if (!changed.isEmpty()) emitPropertiesChanged(changed);
}

void MediaControls::emitPropertiesChanged(const QVariantMap& changed) {
    QDBusMessage signal = QDBusMessage::createSignal(kObjectPath, kPropertiesInterface, QStringLiteral("PropertiesChanged"));
    signal << kPlayerInterface << changed << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

}
