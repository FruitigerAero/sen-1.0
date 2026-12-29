#include "api_config.h"
#include "zalo_client_internal.h"
#include "zalo_session_helpers.h"
#include "platform/private_temp.h"
#include "core/media/media_utils.h"

#include <QCoreApplication>
#include <QThreadPool>
#include <memory>

namespace Sen::Core::Network {

using namespace Detail;

namespace {

constexpr int kMaxMediaRedirectHops = 3;

void startGuardedDownloadGet(ZaloSession* session, const QUrl& url, int hop,
                             std::function<void(QNetworkReply*)> onReply,
                             std::function<void(const QString&)> onError) {
    if (!session) {
        onError(QStringLiteral("not_logged_in"));
        return;
    }
    if (!isAllowedCdnUrl(url)) {
        onError(QStringLiteral("unsupported_url"));
        return;
    }
    QPointer<ZaloSession> sessionGuard(session);
    QNetworkReply* reply = session->getWithCookies(url, true);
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
        if (hop >= kMaxMediaRedirectHops) {
            onError(QStringLiteral("too_many_redirects"));
            return;
        }
        if (!sessionGuard) {
            onError(QStringLiteral("not_logged_in"));
            return;
        }
        startGuardedDownloadGet(sessionGuard.data(), next, hop + 1, onReply, onError);
    });
    QObject::connect(reply, &QNetworkReply::finished, reply, [=]() {
        if (*decided) return;
        *decided = true;
        const QString error = reply->errorString();
        reply->deleteLater();
        onError(error);
    });
}

} // namespace

void ZaloClient::fetchBytes(const QString& url, std::function<void(const QByteArray&, const QString&)> done) {
    constexpr qint64 kMaxFetchBytes = 64LL * 1024 * 1024;
    const QUrl u(url);
    if (u.isLocalFile()) {
        const QString localPath = u.toLocalFile();
        const QStringList roots{
            Platform::privateTempDir(),
            QStandardPaths::writableLocation(QStandardPaths::CacheLocation),
        };
        if (!pathWithinRoots(localPath, roots)
            && !(m_messageModel && m_messageModel->hasLocalEchoMediaUrl(url))) {
            done({}, QStringLiteral("unsupported_url"));
            return;
        }
        QFile f(localPath);
        if (!f.open(QIODevice::ReadOnly)) {
            done({}, QStringLiteral("local_file_error"));
            return;
        }
        if (f.size() > kMaxFetchBytes) {
            done({}, QStringLiteral("file_too_large"));
            return;
        }
        done(f.readAll(), QString());
        return;
    }
    if (!isAllowedCdnUrl(u)) {
        done({}, QStringLiteral("unsupported_url"));
        return;
    }
    auto tooLarge = std::make_shared<bool>(false);
    QPointer<ZaloClient> guard(this);
    auto onReply = [guard, tooLarge, kMaxFetchBytes, done](QNetworkReply* reply) {
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply, tooLarge, kMaxFetchBytes](qint64 received, qint64 total) {
            if (*tooLarge) return;
            if (received > kMaxFetchBytes || (total > 0 && total > kMaxFetchBytes)) {
                *tooLarge = true;
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::finished, reply, [reply, guard, tooLarge, kMaxFetchBytes, done]() {
            reply->deleteLater();
            if (!guard) return;
            if (*tooLarge || reply->bytesAvailable() > kMaxFetchBytes) {
                done({}, QStringLiteral("response_too_large"));
                return;
            }
            if (reply->error() != QNetworkReply::NoError) {
                const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                done({}, http > 0 ? QStringLiteral("HTTP %1").arg(http) : reply->errorString());
                return;
            }
            done(reply->readAll(), QString());
        });
    };
    ZaloSession* session = m_apiClient ? m_apiClient->session() : nullptr;
    startGuardedDownloadGet(session, u, 0, onReply,
                            [guard, done](const QString& error) { if (guard) done({}, error); });
}

QString ZaloClient::suggestedMediaFileName(const QString& url) const {
    const QUrl u(url);
    QString name = u.fileName();
    if (name.isEmpty() || !name.contains('.') || name.compare(QLatin1String("renewMedia"), Qt::CaseInsensitive) == 0) {
        const QString lower = url.toLower();
        const bool isVid = lower.contains(QLatin1String("video")) || lower.contains(QLatin1String(".mp4"))
                           || lower.contains(QLatin1String(".mov")) || lower.contains(QLatin1String(".webm"));
        name = QStringLiteral("zalo-%1.%2")
                   .arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"),
                        isVid ? QStringLiteral("mp4") : QStringLiteral("jpg"));
    }
    if (name.endsWith(QLatin1String(".jxl"), Qt::CaseInsensitive)) {
        name.chop(4);
        name += QStringLiteral(".jpg");
    }
    return name;
}

QString ZaloClient::suggestedMediaSaveUrl(const QString& url) const {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty() || !QDir(dir).exists()) dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty()) dir = QDir::homePath();
    return QUrl::fromLocalFile(QDir(dir).filePath(suggestedMediaFileName(url))).toString();
}

QString ZaloClient::annotatedImageTempPath() const {
    QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (base.isEmpty()) base = QDir::tempPath();
    QDir().mkpath(base);
    return QDir(base).filePath(QStringLiteral("annotated-copy.png"));
}

void ZaloClient::saveMediaTo(const QString& url, const QString& destinationFileUrl) {
    const QString dest = QUrl(destinationFileUrl).isLocalFile() ? QUrl(destinationFileUrl).toLocalFile() : destinationFileUrl;
    if (url.isEmpty() || dest.isEmpty()) return;
    downloadToFile(url, dest, 1024LL * 1024 * 1024, [this, dest](const QString& error) {
        if (!error.isEmpty()) {
            emit notice(L("Không lưu được tệp đa phương tiện", "Couldn't save the media file")
                        + (error.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(friendlyError(error))));
            return;
        }
        const QString saved = Media::MediaUtils::matchPhotoToSuffix(dest);
        emit notice(L("Đã lưu vào ", "Saved to ") + saved);
    });
}

void ZaloClient::copyImage(const QString& url) {
    fetchBytes(url, [this](const QByteArray& data, const QString& error) {
        QImage image;
        if (error.isEmpty() && Media::MediaUtils::isAllowedImageBytes(data)) image.loadFromData(data);
        if (image.isNull()) {
            emit notice(L("Không sao chép được ảnh.", "Couldn't copy the picture."));
            return;
        }
        QGuiApplication::clipboard()->setImage(image);
        emit notice(L("Đã sao chép ảnh.", "Picture copied."));
    });
}

void ZaloClient::openFileMessage(const QString& url, const QString& fileName) {
    openRemoteFile(url, fileName, L("File không còn tồn tại trên hệ thống", "The file no longer exists on the server"), true);
}

void ZaloClient::downloadFileMessage(const QString& url, const QString& fileName) {
    openRemoteFile(url, fileName, L("File không còn tồn tại trên hệ thống", "The file no longer exists on the server"), false);
}

void ZaloClient::attachVideoSink(QObject* player, QObject* sink) {
    auto* mediaPlayer = qobject_cast<QMediaPlayer*>(player);
    auto* videoSink = qobject_cast<QVideoSink*>(sink);
    if (mediaPlayer && videoSink) mediaPlayer->setVideoSink(videoSink);
}

bool ZaloClient::isVideoFileName(const QString& nameOrUrl) {
    auto hasExt = [](const QString& s) {
        static const QStringList kExts{
            QStringLiteral(".mp4"), QStringLiteral(".mov"), QStringLiteral(".webm"),
            QStringLiteral(".mkv"), QStringLiteral(".m4v")
        };
        const QString trimmed = s.trimmed();
        for (const QString& ext : kExts) {
            if (trimmed.endsWith(ext, Qt::CaseInsensitive)) return true;
        }
        return false;
    };
    return hasExt(nameOrUrl) || hasExt(QUrl(nameOrUrl).path());
}

void ZaloClient::prepareVideoPlayback(const QString& url) {
    if (url.isEmpty()) {
        emit videoPlaybackReady(url, QString(), QStringLiteral("empty_url"));
        return;
    }
    const QUrl parsed(url);
    if (parsed.isLocalFile() || (!parsed.scheme().startsWith(QLatin1String("http"), Qt::CaseInsensitive) && QFileInfo::exists(url))) {
        const QString localPath = parsed.isLocalFile() ? parsed.toLocalFile() : url;
        const QStringList roots{
            Platform::privateTempDir(),
            QStandardPaths::writableLocation(QStandardPaths::CacheLocation),
        };
        if (!pathWithinRoots(localPath, roots)
            && !(m_messageModel && m_messageModel->hasLocalEchoMediaUrl(url))) {
            emit videoPlaybackReady(url, QString(), QStringLiteral("unsupported_url"));
            return;
        }
        if (QFileInfo::exists(localPath)) {
            emit videoPlaybackReady(url, QUrl::fromLocalFile(localPath).toString(), QString());
        } else {
            emit videoPlaybackReady(url, QString(), QStringLiteral("local_file_missing"));
        }
        return;
    }
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/videos");
    QDir().mkpath(cacheDir);
    QString suffix = QFileInfo(parsed.path()).suffix().toLower();
    static const QStringList kVideoExts{QStringLiteral("mp4"), QStringLiteral("mov"), QStringLiteral("webm"),
                                        QStringLiteral("mkv"), QStringLiteral("m4v")};
    if (!kVideoExts.contains(suffix)) suffix = QStringLiteral("mp4");
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString cachePath = cacheDir + QLatin1Char('/') + hash + QLatin1Char('.') + suffix;
    const QFileInfo existing(cachePath);
    if (existing.exists() && existing.size() > 0) {
        emit videoPlaybackReady(url, QUrl::fromLocalFile(cachePath).toString(), QString());
        return;
    }
    const QString key = QStringLiteral("video:") + hash;
    if (m_downloadsInFlight.contains(key)) return;
    m_downloadsInFlight.insert(key);
    downloadToFile(url, cachePath, 512LL * 1024 * 1024, [this, url, cachePath, key](const QString& error) {
        m_downloadsInFlight.remove(key);
        if (!error.isEmpty()) {
            emit videoPlaybackReady(url, QString(), error);
            return;
        }
        emit videoPlaybackReady(url, QUrl::fromLocalFile(cachePath).toString(), QString());
    });
}

bool ZaloClient::isGoneError(const QString& error) {
    return error == QLatin1String("HTTP 403") || error == QLatin1String("HTTP 404") || error == QLatin1String("HTTP 410");
}

void ZaloClient::openRemoteFile(const QString& url, const QString& fileName, const QString& goneText, bool openAfter) {
    if (url.isEmpty()) {
        emit notice(L("Tệp này không còn đường dẫn tải.", "This file has no download link."));
        return;
    }
    const QString key = QStringLiteral("downloadIndex/")
                        + QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Md5).toHex());
    const QString known = knownDownloadPath(key);
    if (!known.isEmpty() && QFileInfo::exists(known)) {
        if (openAfter) openLocalFile(known);
        else emit notice(L("Đã tải về ", "Downloaded to ") + known);
        return;
    }
    if (m_downloadsInFlight.contains(key)) {
        emit notice(L("Tệp đang được tải, vui lòng chờ...", "The file is still downloading..."));
        return;
    }
    const QString dir = downloadDirectory();
    QDir().mkpath(dir);
    QString safe = QFileInfo(fileName).fileName();
    if (safe.isEmpty()) safe = suggestedMediaFileName(url);
    const QString path = uniqueFilePath(dir, safe);
    m_downloadsInFlight.insert(key);
    m_downloadProgress.insert(url, 0.0);
    bumpFileStates();
    emit notice(L("Đang tải ", "Downloading ") + QFileInfo(path).fileName() + "...");
    downloadToFile(url, path, 1024LL * 1024 * 1024, [this, url, path, key, goneText, openAfter](const QString& error) {
        m_downloadsInFlight.remove(key);
        m_downloadProgress.remove(url);
        bumpFileStates();
        if (isGoneError(error)) {
            emit notice(goneText);
            return;
        }
        if (!error.isEmpty()) {
            emit notice(L("Tải tệp thất bại", "Download failed") + " (" + friendlyError(error) + ")");
            return;
        }
        const QString saved = Media::MediaUtils::matchPhotoToSuffix(path);
        rememberDownload(key, saved);
        bumpFileStates();
        emit notice(L("Đã tải về ", "Downloaded to ") + saved);
        if (openAfter) openLocalFile(saved);
    }, [this, url](qint64 received, qint64 total) {
        if (total <= 0) return;
        const double ratio = qBound(0.0, double(received) / double(total), 1.0);
        if (int(ratio * 100) == int(m_downloadProgress.value(url, -1.0) * 100)) return;
        m_downloadProgress.insert(url, ratio);
        bumpFileStates();
    });
}

void ZaloClient::bumpFileStates() {
    ++m_fileStateRevision;
    emit fileStatesChanged();
}

QVariantMap ZaloClient::fileState(const QString& url) const {
    QVariantMap out;
    if (url.isEmpty()) return out;
    const auto progress = m_downloadProgress.constFind(url);
    out.insert(QStringLiteral("downloading"), progress != m_downloadProgress.constEnd());
    out.insert(QStringLiteral("progress"), progress != m_downloadProgress.constEnd() ? *progress : 0.0);
    const QString key = QStringLiteral("downloadIndex/")
                        + QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Md5).toHex());
    const QString known = knownDownloadPath(key);
    out.insert(QStringLiteral("path"), !known.isEmpty() && QFileInfo::exists(known) ? known : QString());
    return out;
}

void ZaloClient::ensureDownloadIndex() const {
    if (m_downloadIndexLoaded) return;
    m_downloadIndexLoaded = true;
    QSettings settings;
    settings.beginGroup(QStringLiteral("downloadIndex"));
    for (const QString& name : settings.childKeys()) {
        const QString path = settings.value(name).toString();
        if (!path.isEmpty() && QFileInfo::exists(path)) m_downloadIndex.insert(QStringLiteral("downloadIndex/") + name, path);
        else settings.remove(name);
    }
}

QString ZaloClient::knownDownloadPath(const QString& key) const {
    ensureDownloadIndex();
    return m_downloadIndex.value(key);
}

void ZaloClient::rememberDownload(const QString& key, const QString& path) {
    ensureDownloadIndex();
    m_downloadIndex.insert(key, path);
    QSettings().setValue(key, path);
}

QString ZaloClient::downloadDirectory() const {
    const QString chosen = QSettings().value(QStringLiteral("settings/downloadDir")).toString();
    if (!chosen.isEmpty() && QFileInfo(chosen).isDir()) return chosen;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).filePath("Sen");
}

void ZaloClient::setDownloadDirectory(const QString& urlOrPath) {
    const QUrl u(urlOrPath);
    const QString path = u.isLocalFile() ? u.toLocalFile() : urlOrPath;
    QSettings settings;
    if (path.isEmpty()) settings.remove(QStringLiteral("settings/downloadDir"));
    else if (QFileInfo(path).isDir()) settings.setValue(QStringLiteral("settings/downloadDir"), path);
    else return;
    emit settingsChanged();
}

void ZaloClient::revealFile(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        emit notice(L("Không tìm thấy tệp trên máy.", "The file wasn't found on this computer."));
        return;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"),
                                                      QStringLiteral("/org/freedesktop/FileManager1"),
                                                      QStringLiteral("org.freedesktop.FileManager1"),
                                                      QStringLiteral("ShowItems"));
    msg << QStringList{QUrl::fromLocalFile(path).toString()} << QString();
    const QString dir = QFileInfo(path).absolutePath();
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, dir]() {
        watcher->deleteLater();
        if (QDBusPendingReply<>(*watcher).isError()) openLocalFile(dir);
    });
}

QString ZaloClient::uniqueFilePath(const QString& dir, const QString& fileName) {
    const QString name = fileName.isEmpty() ? QStringLiteral("file") : fileName;
    QString candidate = QDir(dir).filePath(name);
    if (!QFileInfo::exists(candidate)) return candidate;
    const QFileInfo info(name);
    const QString base = info.completeBaseName().isEmpty() ? name : info.completeBaseName();
    const QString suffix = info.suffix().isEmpty() || info.completeBaseName().isEmpty() ? QString() : "." + info.suffix();
    for (int n = 1; n < 10000; ++n) {
        candidate = QDir(dir).filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(suffix));
        if (!QFileInfo::exists(candidate)) return candidate;
    }
    return QDir(dir).filePath(QStringLiteral("%1 (%2)%3").arg(base, QString::number(QDateTime::currentMSecsSinceEpoch()), suffix));
}

void ZaloClient::downloadToFile(const QString& url, const QString& path, qint64 maxBytes,
                                std::function<void(const QString& error)> done,
                                std::function<void(qint64, qint64)> progress) {
    const QUrl u(url);
    if (u.isLocalFile()) {
        const QString localPath = u.toLocalFile();
        const QStringList roots{
            Platform::privateTempDir(),
            QStandardPaths::writableLocation(QStandardPaths::CacheLocation),
        };
        if (!pathWithinRoots(localPath, roots)
            && !(m_messageModel && m_messageModel->hasLocalEchoMediaUrl(url))) {
            done(QStringLiteral("unsupported_url"));
            return;
        }
        if (QFileInfo(localPath).size() > maxBytes) {
            done(QStringLiteral("file_too_large"));
            return;
        }
        const QPointer<ZaloClient> self(this);
        QThreadPool::globalInstance()->start([self, localPath, path, done]() {
            QFile::remove(path);
            const bool copied = QFile::copy(localPath, path)
                && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
            QObject* app = QCoreApplication::instance();
            if (!app) return;
            QMetaObject::invokeMethod(app, [self, done, copied]() {
                if (self) done(copied ? QString() : QStringLiteral("local_file_error"));
            }, Qt::QueuedConnection);
        });
        return;
    }
    if (!isAllowedCdnUrl(u)) {
        done(QStringLiteral("unsupported_url"));
        return;
    }
    auto out = std::make_shared<QSaveFile>(path);
    if (!out->open(QIODevice::WriteOnly)) {
        done(QStringLiteral("local_file_error"));
        return;
    }
    auto writeFailed = std::make_shared<bool>(false);
    auto tooLarge = std::make_shared<bool>(false);
    auto received = std::make_shared<qint64>(0);
    QPointer<ZaloClient> guard(this);
    auto onReply = [guard, out, writeFailed, tooLarge, received, maxBytes, done, progress](QNetworkReply* reply) {
        if (progress) connect(reply, &QNetworkReply::downloadProgress, reply, [progress](qint64 got, qint64 total) {
            progress(got, total);
        });
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply, tooLarge, maxBytes](qint64 got, qint64 total) {
            if (*tooLarge) return;
            if (got > maxBytes || (total > 0 && total > maxBytes)) {
                *tooLarge = true;
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::readyRead, reply, [reply, guard, out, writeFailed, tooLarge, received, maxBytes]() {
            if (!guard) return;
            const QByteArray chunk = reply->readAll();
            if (*writeFailed || *tooLarge || chunk.isEmpty()) return;
            *received += chunk.size();
            if (*received > maxBytes) {
                *tooLarge = true;
                reply->abort();
                return;
            }
            if (out->write(chunk) != chunk.size()) {
                *writeFailed = true;
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::finished, reply, [reply, guard, out, writeFailed, tooLarge, received, maxBytes, done]() {
            reply->deleteLater();
            if (!guard) {
                out->cancelWriting();
                return;
            }
            const QByteArray tail = reply->readAll();
            *received += tail.size();
            if (*received > maxBytes) *tooLarge = true;
            if (*tooLarge) {
                out->cancelWriting();
                done(QStringLiteral("response_too_large"));
                return;
            }
            if (!*writeFailed && !tail.isEmpty() && out->write(tail) != tail.size()) *writeFailed = true;
            if (*writeFailed) {
                out->cancelWriting();
                done(QStringLiteral("local_file_error"));
                return;
            }
            if (reply->error() != QNetworkReply::NoError) {
                out->cancelWriting();
                const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                done(http > 0 ? QStringLiteral("HTTP %1").arg(http) : reply->errorString());
                return;
            }
            done(out->commit() ? QString() : QStringLiteral("local_file_error"));
        });
    };
    ZaloSession* session = m_apiClient ? m_apiClient->session() : nullptr;
    startGuardedDownloadGet(session, u, 0, onReply, [guard, out, done](const QString& error) {
        out->cancelWriting();
        if (guard) done(error);
    });
}


namespace {

QString resolveLocalVideoPath(const QString& url) {
    const QUrl parsed(url);
    if (parsed.isLocalFile()) return parsed.toLocalFile();
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/videos");
    const QStringList entries = QDir(dir).entryList(QDir::Files);
    for (const QString& entry : entries) {
        if (entry.startsWith(hash) && (entry.endsWith(QStringLiteral(".mp4"))
            || entry.endsWith(QStringLiteral(".mov")) || entry.endsWith(QStringLiteral(".webm"))))
            return dir + QLatin1Char('/') + entry;
    }
    return {};
}

} // namespace

void ZaloClient::applyVideoPitch(const QString& url, double pitchRatio) {
    const QString input = resolveLocalVideoPath(url);
    if (input.isEmpty()) {
        emit videoPitchReady(url, QString(), QStringLiteral("video_not_cached"));
        return;
    }
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/videos");
    QDir().mkpath(dir);
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString output = dir + QLatin1Char('/') + hash + QStringLiteral("-pitch-")
                           + QString::number(qRound(pitchRatio * 100)) + QStringLiteral(".mp4");
    if (QFile::exists(output) && QFileInfo(output).size() > 0) {
        emit videoPitchReady(url, QUrl::fromLocalFile(output).toString(), QString());
        return;
    }
    auto* proc = new QProcess(this);
    proc->start(QStringLiteral("ffmpeg"),
                Sen::Core::Media::MediaUtils::transformArguments(input, output, 0, 1.0, pitchRatio, true));
    auto settled = std::make_shared<bool>(false);
    connect(proc, &QProcess::errorOccurred, this, [this, proc, settled, url](QProcess::ProcessError) {
        if (*settled) return;
        *settled = true;
        emit videoPitchReady(url, QString(), QStringLiteral("pitch_failed"));
        proc->deleteLater();
    });
    connect(proc, &QProcess::finished, this, [this, proc, url, output, settled](int code) {
        if (*settled) { proc->deleteLater(); return; }
        *settled = true;
        const QString error = code == 0 ? QString() : QStringLiteral("pitch_failed");
        emit videoPitchReady(url, error.isEmpty() ? QUrl::fromLocalFile(output).toString() : QString(), error);
        proc->deleteLater();
    });
}

void ZaloClient::downloadVideoConfigured(const QString& url, int height, double speed, double pitchRatio) {
    const QString input = resolveLocalVideoPath(url);
    if (input.isEmpty()) {
        emit notice(L("Video chưa được tải xong.", "The video hasn't finished downloading yet."));
        return;
    }
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty()) dir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + QStringLiteral("/Downloads");
    dir += QStringLiteral("/Sen");
    QDir().mkpath(dir);
    QString name = suggestedMediaFileName(url);
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) name.truncate(dot);
    if (height > 0) name += QStringLiteral("-%1p").arg(height);
    if (!qFuzzyCompare(speed, 1.0)) name += QStringLiteral("-%1x").arg(speed, 0, 'f', 2);
    if (!qFuzzyCompare(pitchRatio, 1.0)) name += QStringLiteral("-pitch%1").arg(qRound(pitchRatio * 100));
    const QString output = uniqueFilePath(dir, name + QStringLiteral(".mp4"));
    auto* proc = new QProcess(this);
    proc->start(QStringLiteral("ffmpeg"),
                Sen::Core::Media::MediaUtils::transformArguments(input, output, height, speed, pitchRatio, false));
    auto settled = std::make_shared<bool>(false);
    connect(proc, &QProcess::errorOccurred, this, [this, proc, settled](QProcess::ProcessError) {
        if (*settled) return;
        *settled = true;
        emit notice(L("Không thể lưu video. FFmpeg có thể chưa được cài đặt.", "Couldn't save the video. FFmpeg may not be installed."));
        proc->deleteLater();
    });
    connect(proc, &QProcess::finished, this, [this, proc, output, settled](int code) {
        if (*settled) { proc->deleteLater(); return; }
        *settled = true;
        if (code == 0)
            emit notice(L("Đã lưu video vào ", "Video saved to ") + output);
        else
            emit notice(L("Không thể lưu video với cài đặt này.", "Couldn't save the video with these settings."));
        proc->deleteLater();
    });
}

} // namespace Sen::Core::Network
