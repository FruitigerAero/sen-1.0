#pragma once

#include <QHash>
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

class QAudioOutput;
class QProcess;
class QMediaPlayer;
class QSoundEffect;

namespace Sen::Core::Platform {

class SoundEngine : public QObject {
    Q_OBJECT

public:
    explicit SoundEngine(QObject* parent = nullptr);
    ~SoundEngine() override;

    static QStringList notificationKeys();
    static QStringList ringtoneKeys();

    static QVariantList systemSounds();
    static bool isSystemKey(const QString& key) { return key.startsWith(QLatin1String("system:")); }
    static bool isValidKey(const QString& kind, const QString& key);

    void play(const QString& kind, const QString& key, bool loop = false);
    void stop();
    bool isPlaying() const;

    static int durationMs(const QString& key);

    static QString renderToFile(const QString& key);

signals:
    void playingChanged(bool playing);

private:
    QSoundEffect* ensureEffect();
    QMediaPlayer* ensurePlayer();
    static QString externalPlayer();
    void startExternal();
    void playExternal(const QString& file, bool loop);
    void haltExternal();
    void playWithMediaPlayer(const QString& file, bool loop);
    QProcess* m_process{nullptr};
    QString m_externalFile;
    bool m_externalLoop{false};
    bool m_externalStopping{false};
    bool m_externalRestart{false};
    QElapsedTimer m_externalStarted;
    QSoundEffect* m_effect{nullptr};
    QMediaPlayer* m_player{nullptr};
};

}
