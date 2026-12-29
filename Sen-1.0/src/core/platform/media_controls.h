#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

namespace Sen::Core::Platform {

class MediaControls;

class MprisRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ canQuit FINAL)
    Q_PROPERTY(bool CanRaise READ canRaise FINAL)
    Q_PROPERTY(bool HasTrackList READ hasTrackList FINAL)
    Q_PROPERTY(QString Identity READ identity FINAL)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry FINAL)
    Q_PROPERTY(QStringList SupportedUriSchemes READ supportedUriSchemes FINAL)
    Q_PROPERTY(QStringList SupportedMimeTypes READ supportedMimeTypes FINAL)

public:
    explicit MprisRootAdaptor(MediaControls* owner);

    bool canQuit() const { return false; }
    bool canRaise() const { return false; }
    bool hasTrackList() const { return false; }
    QString identity() const;
    QString desktopEntry() const;
    QStringList supportedUriSchemes() const { return {}; }
    QStringList supportedMimeTypes() const { return {}; }
};

class MprisPlayerAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus FINAL)
    Q_PROPERTY(QString LoopStatus READ loopStatus FINAL)
    Q_PROPERTY(double Rate READ rate FINAL)
    Q_PROPERTY(double MinimumRate READ rate FINAL)
    Q_PROPERTY(double MaximumRate READ rate FINAL)
    Q_PROPERTY(bool Shuffle READ shuffle FINAL)
    Q_PROPERTY(QVariantMap Metadata READ metadata FINAL)
    Q_PROPERTY(double Volume READ volume FINAL)
    Q_PROPERTY(qlonglong Position READ position FINAL)
    Q_PROPERTY(bool CanGoNext READ canGoNext FINAL)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious FINAL)
    Q_PROPERTY(bool CanPlay READ canPlay FINAL)
    Q_PROPERTY(bool CanPause READ canPause FINAL)
    Q_PROPERTY(bool CanSeek READ canSeek FINAL)
    Q_PROPERTY(bool CanControl READ canControl FINAL)

public:
    explicit MprisPlayerAdaptor(MediaControls* owner);

    QString playbackStatus() const;
    QString loopStatus() const { return QStringLiteral("None"); }
    double rate() const { return 1.0; }
    bool shuffle() const { return false; }
    QVariantMap metadata() const;
    double volume() const { return 1.0; }
    qlonglong position() const;
    bool canGoNext() const { return false; }
    bool canGoPrevious() const { return false; }
    bool canPlay() const;
    bool canPause() const;
    bool canSeek() const;
    bool canControl() const { return true; }

public Q_SLOTS:
    void Play();
    void Pause();
    void PlayPause();
    void Stop();
    void Next() {}
    void Previous() {}
    void Seek(qlonglong offsetUs);
    void SetPosition(const QDBusObjectPath& trackId, qlonglong positionUs);
};

class MediaControls : public QObject {
    Q_OBJECT

public:
    enum class Status { Stopped, Playing, Paused };

    explicit MediaControls(QObject* parent = nullptr);
    ~MediaControls() override;

    bool start();
    bool isRegistered() const { return m_registered; }

    void update(Status status, const QString& title, qint64 durationMs, qint64 positionMs);

    static QString statusName(Status status);
    static QVariantMap metadataFor(const QString& title, qint64 durationMs);
    static QVariantMap diffProperties(const QVariantMap& before, const QVariantMap& after);

    QString currentStatusName() const { return statusName(m_status); }
    QVariantMap currentMetadata() const { return metadataFor(m_title, m_durationMs); }
    qlonglong currentPositionUs() const { return qlonglong(m_positionMs) * 1000; }
    bool hasTrack() const { return !m_title.isEmpty(); }

Q_SIGNALS:
    void playRequested();
    void pauseRequested();
    void playPauseRequested();
    void stopRequested();
    void seekRequested(qint64 offsetMs);
    void setPositionRequested(qint64 positionMs);

private:
    void emitPropertiesChanged(const QVariantMap& changed);

    bool m_registered{false};
    Status m_status{Status::Stopped};
    QString m_title;
    qint64 m_durationMs{0};
    qint64 m_positionMs{0};
    QVariantMap m_lastProperties;
};

}
