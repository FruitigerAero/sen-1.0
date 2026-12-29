#include "api_config.h"
#include "zalo_session.h"
#include "zalo_session_helpers.h"
#include "error_catalog.h"
#include "zalo_crypto.h"
#include "core/media/media_utils.h"
#include "platform/private_temp.h"

#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <QUrlQuery>

#include <initializer_list>
#include <memory>

namespace Sen::Core::Network {

using namespace Detail;

namespace {

constexpr qint64 kMaxGifBytes = 20LL * 1024 * 1024;

// First non-empty string among keys, in order.
QString pickUploadString(const QJsonObject& obj, std::initializer_list<const char*> keys) {
    for (const char* key : keys) {
        const QString value = obj.value(QLatin1String(key)).toString();
        if (!value.isEmpty()) return value;
    }
    return {};
}

// Copies the uploaded file's server URLs into the final send response so the
// caller can point its local (optimistic) message at them instead of at the
// local file it is about to delete.
QJsonValue withUploadUrls(const QJsonValue& data, const QJsonObject& urls) {
    QJsonObject out = data.toObject();
    for (auto it = urls.constBegin(); it != urls.constEnd(); ++it) {
        if (!it.value().toString().isEmpty()) out.insert(it.key(), it.value());
    }
    return out;
}

}

int ZaloSession::sharefileSetting(const char* key, int fallback) const {
    const QJsonValue v = m_serverSettings.value("features").toObject().value("sharefile").toObject().value(key);
    return v.isDouble() ? v.toInt() : fallback;
}

void ZaloSession::sendAttachment(const QString& threadId, bool isGroup, const QString& filePath,
                                 const QString& caption, Callback cb, const QString& sendClientId, qint64 ttl,
                                 ProgressCallback progress, const QJsonArray& mentions) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    const QFileInfo info(filePath);
    const QString ext = info.suffix().toLower();
    const qint64 maxBytes = qint64(sharefileSetting("max_size_share_file_v3", 1024)) * 1024 * 1024;
    if (info.size() <= 0 || info.size() > maxBytes) {
        cb(false, {}, QStringLiteral("file_too_large"), -2);
        return;
    }
    const QJsonArray restricted = m_serverSettings.value("features").toObject().value("sharefile").toObject()
                                      .value("restricted_ext_file").toArray();
    if (restricted.contains(QJsonValue(ext))) {
        cb(false, {}, QStringLiteral("file_type_blocked"), -3);
        return;
    }

    const bool isImage = (ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "webp" || ext == "jxl");
    const bool isGif = (ext == "gif");
    if (isGif && info.size() > kMaxGifBytes) {
        cb(false, {}, QStringLiteral("file_too_large"), -2);
        return;
    }
    const bool isVideo = (ext == "mp4" || ext == "mov" || ext == "webm" || ext == "mkv" || ext == "avi");
    QSize size;
    if (isImage || isGif) size = QImageReader(filePath).size();
    file.close();
    if (isGif) {
        sendGif(threadId, isGroup, filePath, info.fileName(), size.width(), size.height(), caption, cb, sendClientId, ttl,
                progress, mentions);
        return;
    }
    const UploadKind kind = isImage ? UploadKind::Photo : (isVideo ? UploadKind::Video : UploadKind::File);
    if (isVideo) {
        const QString fileName = info.fileName();
        const QString thumbPath = Platform::privateTempFilePath(QStringLiteral("chatplus-vthumb"), QStringLiteral(".png"));
        Callback cleanupCb = [thumbPath, cb](bool ok, const QJsonValue& data, const QString& error, int code) {
            if (!thumbPath.isEmpty()) QFile::remove(thumbPath);
            cb(ok, data, error, code);
        };
        QPointer<ZaloSession> self(this);
        Sen::Core::Media::MediaUtils::videoInfoAsync(
            filePath, [self, threadId, isGroup, filePath, fileName, caption, cleanupCb, sendClientId, ttl, thumbPath, progress, mentions](
                          bool, int vw, int vh, qint64 durationMs) {
                if (!self) return;
                Sen::Core::Media::MediaUtils::extractVideoThumbnailAsync(
                    filePath, thumbPath, 1000,
                    [self, threadId, isGroup, filePath, fileName, caption, cleanupCb, sendClientId, ttl, vw, vh,
                     durationMs, thumbPath, progress, mentions](bool ok) {
                        if (!self) return;
                        if (!ok && !thumbPath.isEmpty()) QFile::remove(thumbPath);
                        self->uploadChunks(threadId, isGroup, filePath, fileName, UploadKind::Video,
                                           vw > 0 ? vw : 1280, vh > 0 ? vh : 720, caption, cleanupCb, sendClientId,
                                           ttl, durationMs, thumbPath, progress, mentions);
                    });
            });
        return;
    }
    uploadChunks(threadId, isGroup, filePath, info.fileName(), kind,
                 size.width(), size.height(), caption, cb, sendClientId, ttl, 0, QString(), progress, mentions);
}

ZaloSession::GifUpload ZaloSession::prepareGifUpload(const QString& filePath) {
    GifUpload out;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0) return out;
    out.totalSize = file.size();
    out.bytes = file.readAll();
    file.close();
    if (out.bytes.isEmpty()) return out;
    out.checksum = QString::fromLatin1(QCryptographicHash::hash(out.bytes, QCryptographicHash::Md5).toHex());
    QBuffer source(&out.bytes);
    source.open(QIODevice::ReadOnly);
    QImageReader reader(&source);
    reader.setAutoTransform(true);
    const QImage thumbImg = reader.read();
    if (!thumbImg.isNull()) {
        out.frameSize = thumbImg.size();
        QBuffer buf(&out.thumb);
        buf.open(QIODevice::WriteOnly);
        thumbImg.save(&buf, "PNG");
    }
    if (out.thumb.isEmpty()) out.thumb = out.bytes;
    return out;
}

void ZaloSession::sendGif(const QString& threadId, bool isGroup, const QString& filePath, const QString& fileName,
                          int width, int height, const QString& caption, Callback cb,
                          const QString& sendClientId, qint64 ttl, ProgressCallback progress,
                          const QJsonArray& mentions) {
    if (serviceUrl("file").isEmpty() || m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    const QFileInfo info(filePath);
    if (!info.exists() || info.size() <= 0) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    if (info.size() > kMaxGifBytes) {
        cb(false, {}, QStringLiteral("file_too_large"), -2);
        return;
    }
    const QPointer<ZaloSession> self(this);
    const quint64 gen = m_sessionGen;
    QThreadPool::globalInstance()->start([self, gen, threadId, isGroup, filePath, fileName, width, height, caption, cb,
                                          sendClientId, ttl, progress, mentions]() {
        auto prepared = std::make_shared<GifUpload>(prepareGifUpload(filePath));
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(app, [self, gen, prepared, threadId, isGroup, fileName, width, height, caption, cb,
                                        sendClientId, ttl, progress, mentions]() {
            if (!self || gen != self->m_sessionGen) {
                cb(false, {}, QStringLiteral("not_logged_in"), -1);
                return;
            }
            self->sendPreparedGif(threadId, isGroup, fileName, width, height, caption, cb, sendClientId, ttl,
                                  progress, mentions, *prepared);
        }, Qt::QueuedConnection);
    });
}

void ZaloSession::sendPreparedGif(const QString& threadId, bool isGroup, const QString& fileName, int width, int height,
                                  const QString& caption, Callback cb, const QString& sendClientId, qint64 ttl,
                                  ProgressCallback progress, const QJsonArray& mentions, const GifUpload& prepared) {
    const QString base = serviceUrl("file");
    if (base.isEmpty() || m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    if (prepared.bytes.isEmpty()) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    const qint64 totalSize = prepared.totalSize;
    const QByteArray gifBytes = prepared.bytes;
    const QByteArray thumbBytes = prepared.thumb;

    const qint64 clientId = sendClientId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : sendClientId.toLongLong();
    const quint64 gen = m_sessionGen;
    const QString thumbEnc = ZaloCrypto::encodeAES(
        m_secretKey, compactJson(QJsonObject{{"clientId", clientId}, {"imei", m_imei}}).toUtf8());
    QNetworkRequest thumbReq(makeUrl(base + apiRoute("message.upthumb") + QStringLiteral("?"),
                                     {qMakePair(QStringLiteral("params"), thumbEnc)}));
    applyHeaders(thumbReq, false);
    thumbReq.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
    auto* thumbMulti = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart thumbPart;
    thumbPart.setHeader(QNetworkRequest::ContentTypeHeader, "image/png");
    thumbPart.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"fileContent\"; filename=\"blob\""));
    thumbPart.setBody(thumbBytes);
    thumbMulti->append(thumbPart);
    QNetworkReply* thumbReply = m_nam->post(thumbReq, thumbMulti);
    Detail::capReplySize(thumbReply, Detail::kMaxJsonReplyBytes);
    thumbMulti->setParent(thumbReply);

    const QString checksum = prepared.checksum;
    const int gifW = width > 0 ? width : (prepared.frameSize.width() > 0 ? prepared.frameSize.width() : 320);
    const int gifH = height > 0 ? height : (prepared.frameSize.height() > 0 ? prepared.frameSize.height() : 240);
    connect(thumbReply, &QNetworkReply::finished, this, [=, this]() {
        if (gen != m_sessionGen) {
            thumbReply->deleteLater();
            cb(false, {}, QStringLiteral("not_logged_in"), -1);
            return;
        }
        handleApiReply(thumbReply, [=, this](bool ok, const QJsonValue& data, const QString& err, int code) {
            if (gen != m_sessionGen) {
                cb(false, {}, QStringLiteral("not_logged_in"), -1);
                return;
            }
            if (!ok) {
                cb(false, {}, err, code);
                return;
            }
            const QString thumbUrl = data.toObject().value("url").toString();
            QJsonObject params{
                {"clientId", QString::number(clientId)},
                {"fileName", fileName},
                {"totalSize", totalSize},
                {"width", gifW},
                {"height", gifH},
                {"msg", caption},
                {"type", 1},
                {"ttl", ttl},
                {"thumb", thumbUrl},
                {"checksum", checksum},
                {"totalChunk", 1},
                {"chunkId", 1},
            };
            if (isGroup) {
                params["grid"] = threadId;
                params["visibility"] = 0;
                if (!mentions.isEmpty()) {
                    const QString mentionInfo = mentionInfoJson(mentions, caption.size());
                    if (!mentionInfo.isEmpty()) params["mentionInfo"] = mentionInfo;
                }
            } else {
                params["toid"] = threadId;
            }
            const QString enc = ZaloCrypto::encodeAES(m_secretKey, compactJson(params).toUtf8());
            const QString path = isGroup ? apiRoute("group.gif") + QStringLiteral("?") : apiRoute("message.gif") + QStringLiteral("?");
            QNetworkRequest req(makeUrl(base + path,
                                        {qMakePair(QStringLiteral("nretry"), QStringLiteral("0")),
                                         qMakePair(QStringLiteral("params"), enc),
                                         qMakePair(QStringLiteral("type"), QStringLiteral("1"))}));
            applyHeaders(req, false);
            req.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
            auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
            QHttpPart part;
            part.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
            part.setHeader(QNetworkRequest::ContentDispositionHeader,
                           QStringLiteral("form-data; name=\"chunkContent\"; filename=\"%1\"")
                               .arg(sanitizeUploadFilename(fileName)));
            part.setBody(gifBytes);
            multi->append(part);
            QNetworkReply* reply = m_nam->post(req, multi);
            Detail::capReplySize(reply, Detail::kMaxJsonReplyBytes);
            multi->setParent(reply);
            auto gifCancelled = std::make_shared<bool>(false);
            if (progress && !progress(0, totalSize)) *gifCancelled = true;
            connect(reply, &QNetworkReply::uploadProgress, this,
                    [reply, progress, gifCancelled, totalSize](qint64 sentBytes, qint64) {
                        if (progress && !progress(sentBytes, totalSize)) {
                            *gifCancelled = true;
                            reply->abort();
                        }
                    });
            connect(reply, &QNetworkReply::finished, this, [this, reply, cb, gen, thumbUrl, gifCancelled]() {
                if (*gifCancelled) {
                    reply->deleteLater();
                    cb(false, {}, QStringLiteral("upload_cancelled"), -4);
                    return;
                }
                if (gen != m_sessionGen) {
                    reply->deleteLater();
                    cb(false, {}, QStringLiteral("not_logged_in"), -1);
                    return;
                }
                handleApiReply(reply, [cb, thumbUrl](bool ok, const QJsonValue& data, const QString& err, int code) {
                    const QJsonObject uploadUrls{{QStringLiteral("thumbUrl"), thumbUrl}};
                    cb(ok, ok ? withUploadUrls(data, uploadUrls) : data, err, code);
                });
            });
        });
    });
}

void ZaloSession::sendVoice(const QString& threadId, bool isGroup, const QString& filePath, const QString& clientId,
                            Callback cb, qint64 ttl) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    file.close();
    uploadChunks(threadId, isGroup, filePath, QFileInfo(filePath).fileName(), UploadKind::Voice, 0, 0, {}, cb,
                 clientId, ttl);
}

void ZaloSession::uploadChunks(const QString& threadId, bool isGroup, const QString& filePath,
                               const QString& fileName, UploadKind kind, int width, int height, const QString& caption,
                               Callback cb, const QString& sendClientId, qint64 ttl, qint64 durationMs,
                               const QString& thumbPath, ProgressCallback progress, const QJsonArray& mentions) {
    const bool isImage = kind == UploadKind::Photo || kind == UploadKind::PhotoRaw;
    auto source = std::make_shared<QFile>(filePath);
    if (!source->open(QIODevice::ReadOnly) || source->size() <= 0) {
        cb(false, {}, QStringLiteral("file_unreadable"), -1);
        return;
    }
    const qint64 totalSize = source->size();
    const int chunkSize = qMax(65536, sharefileSetting("chunk_size_file", 3145728));
    const int totalChunk = int((totalSize + chunkSize - 1) / chunkSize);
    const qint64 clientId = sendClientId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : sendClientId.toLongLong();
    const QString base = serviceUrl("file");
    if (base.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    const QString uploadUrl = base
                              + apiUrl("template.upload").arg(isGroup ? QStringLiteral("group") : QStringLiteral("message"))
                              + (isImage ? apiUrl("part.photoOriginalUpload")
                                         : kind == UploadKind::Voice ? apiUrl("part.voiceUpload")
                                                                     : apiUrl("part.asyncfileUpload"));

    QJsonObject baseParams{
        {"totalChunk", totalChunk},
        {"fileName", fileName},
        {"clientId", clientId},
        {"totalSize", totalSize},
        {"imei", m_imei},
        {"isE2EE", 0},
        {"jxl", 0},
    };
    baseParams[isGroup ? "grid" : "toid"] = threadId;
    if (kind == UploadKind::Voice) baseParams["fileType"] = fileName.endsWith(".amr") ? "amr" : "aac";

    const quint64 gen = m_sessionGen;
    auto uploadCancelled = std::make_shared<bool>(false);
    if (progress && !progress(0, totalSize)) {
        cb(false, {}, QStringLiteral("upload_cancelled"), -4);
        return;
    }
    auto md5 = std::make_shared<QCryptographicHash>(QCryptographicHash::Md5);
    auto hashedChunk = std::make_shared<int>(0);
    auto uploadOne = std::make_shared<std::function<void(int)>>();
    const std::weak_ptr<std::function<void(int)>> weakUpload = uploadOne;
    *uploadOne = [=, this](int index) {
        if (gen != m_sessionGen) {
            cb(false, {}, QStringLiteral("not_logged_in"), -1);
            return;
        }
        const auto keep = weakUpload.lock();
        if (!keep) return;
        QJsonObject params = baseParams;
        params["chunkId"] = index + 1;
        const QString encrypted = ZaloCrypto::encodeAES(m_secretKey, compactJson(params).toUtf8());
        QNetworkRequest req(makeUrl(uploadUrl, {qMakePair(QStringLiteral("type"), QString(isGroup ? "11" : "2")),
                                                qMakePair(QStringLiteral("params"), encrypted)}));
        applyHeaders(req, false);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());

        auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        QHttpPart part;
        part.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
        part.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QStringLiteral("form-data; name=\"chunkContent\"; filename=\"%1\"")
                           .arg(sanitizeUploadFilename(fileName)));
        QByteArray chunk;
        if (source->seek(qint64(index) * chunkSize)) chunk = source->read(chunkSize);
        if (chunk.isEmpty()) {
            delete multi;
            cb(false, {}, QStringLiteral("file_unreadable"), -1);
            return;
        }
        if (!isImage && *hashedChunk == index) {
            md5->addData(chunk);
            ++(*hashedChunk);
        }
        part.setBody(chunk);
        multi->append(part);

        QNetworkReply* reply = m_nam->post(req, multi);
        Detail::capReplySize(reply, Detail::kMaxJsonReplyBytes);
        multi->setParent(reply);
        connect(reply, &QNetworkReply::uploadProgress, this,
                [reply, progress, uploadCancelled, index, chunkSize, totalSize](qint64 sentBytes, qint64) {
                    if (!progress) return;
                    const qint64 sent = qMin(totalSize, qint64(index) * chunkSize + sentBytes);
                    if (!progress(sent, totalSize)) {
                        *uploadCancelled = true;
                        reply->abort();
                    }
                });
        connect(reply, &QNetworkReply::finished, this, [=, this]() {
            if (*uploadCancelled) {
                reply->deleteLater();
                cb(false, {}, QStringLiteral("upload_cancelled"), -4);
                return;
            }
            if (gen != m_sessionGen) {
                reply->deleteLater();
                cb(false, {}, QStringLiteral("not_logged_in"), -1);
                return;
            }
            handleApiReply(reply, [=, this](bool ok, const QJsonValue& data, const QString& error, int code) {
                if (gen != m_sessionGen) {
                    cb(false, {}, QStringLiteral("not_logged_in"), -1);
                    return;
                }
                if (!ok) {
                    cb(false, {}, error, code);
                    return;
                }
                if (index + 1 < totalChunk) {
                    (*keep)(index + 1);
                    return;
                }
                const QJsonObject res = data.toObject();
                if (kind == UploadKind::PhotoRaw) {
                    cb(true, res, QString(), 0);
                    return;
                }
                if (isImage) {
                    QJsonObject send{
                        {"photoId", res.value("photoId")},
                        {"clientId", QString::number(clientId)},
                        {"desc", caption},
                        {"width", width},
                        {"height", height},
                        {"rawUrl", res.value("normalUrl")},
                        {"hdUrl", res.value("hdUrl")},
                        {"thumbUrl", res.value("thumbUrl")},
                        {"hdSize", QString::number(totalSize)},
                        {"zsource", -1},
                        {"ttl", ttl},
                        {"jcp", "{\"convertible\":\"jxl\"}"},
                    };
                    const QJsonObject albumProps = m_photoSendExtras.take(QString::number(clientId));
                    for (auto it = albumProps.constBegin(); it != albumProps.constEnd(); ++it) send.insert(it.key(), it.value());
                    if (isGroup) {
                        send["grid"] = threadId;
                        send["oriUrl"] = res.value("normalUrl");
                        if (!mentions.isEmpty()) {
                            const QString mentionInfo = mentionInfoJson(mentions, caption.size());
                            if (!mentionInfo.isEmpty()) send["mentionInfo"] = mentionInfo;
                        }
                    } else {
                        send["toid"] = threadId;
                        send["normalUrl"] = res.value("normalUrl");
                    }
                    const QString mediaUrl = pickUploadString(res, {"normalUrl", "hdUrl", "url"});
                    const QJsonObject uploadUrls{{QStringLiteral("mediaUrl"), mediaUrl},
                                                 {QStringLiteral("normalUrl"), res.value("normalUrl")},
                                                 {QStringLiteral("hdUrl"), res.value("hdUrl")},
                                                 {QStringLiteral("thumbUrl"), res.value("thumbUrl")}};
                    apiPost("file", apiUrl("template.photoOriginalSend").arg(isGroup ? "group" : "message"),
                            send,
                            [cb, uploadUrls](bool ok, const QJsonValue& data, const QString& error, int code) {
                                cb(ok, ok ? withUploadUrls(data, uploadUrls) : data, error, code);
                            },
                            {{"nretry", "0"}});
                    return;
                }
                const QString fileId = jsonIdText(res.value("fileId"));
                if (fileId.isEmpty() || fileId == "-1") {
                    cb(false, {}, QStringLiteral("upload_rejected"), -1);
                    return;
                }
                const QString checksum = QString::fromLatin1(md5->result().toHex());
                source->close();
                auto awaitFileDone = [this, cb, gen](const QString& fid, std::function<void(const QJsonObject&)> onDone) {
                    if (gen != m_sessionGen) {
                        cb(false, {}, QStringLiteral("not_logged_in"), -1);
                        return;
                    }
                    const auto early = m_earlyFileDone.constFind(fid);
                    if (early != m_earlyFileDone.constEnd()) {
                        const QJsonObject data = early.value();
                        m_earlyFileDone.erase(early);
                        onDone(data);
                        return;
                    }
                    m_uploadWaiters.insert(fid, std::move(onDone));
                    QTimer::singleShot(120000, this, [this, fid, cb, gen]() {
                        if (m_uploadWaiters.remove(fid) > 0) {
                            cb(false, {}, gen == m_sessionGen ? QStringLiteral("upload_timeout") : QStringLiteral("not_logged_in"), -1);
                        }
                    });
                };
                if (kind == UploadKind::Voice) {
                    awaitFileDone(fileId, [=, this](const QJsonObject& fileData) {
                        if (gen != m_sessionGen) {
                            cb(false, {}, QStringLiteral("not_logged_in"), -1);
                            return;
                        }
                        const QString aac = fileData.value("aac").toString();
                        const QString amr = fileData.value("amr").toString();
                        const QString voiceUrl = !amr.isEmpty() ? amr : !aac.isEmpty() ? aac
                                                                     : fileData.value("url").toString();
                        if (voiceUrl.isEmpty()) {
                            cb(false, {}, QStringLiteral("upload_rejected"), -1);
                            return;
                        }
                        const QJsonObject info{{"voiceUrl", voiceUrl},
                                               {"m4aUrl", !aac.isEmpty() ? aac : voiceUrl},
                                               {"fileSize", totalSize}};
                        QJsonObject send{
                            {"ttl", ttl},
                            {"zsource", -1},
                            {"msgType", 3},
                            {"clientId", sendClientId.isEmpty() ? QString::number(QDateTime::currentMSecsSinceEpoch())
                                                                : sendClientId},
                            {"msgInfo", compactJson(info)},
                            {"imei", m_imei},
                        };
                        if (isGroup) {
                            send["grid"] = threadId;
                            send["visibility"] = 0;
                        } else {
                            send["toId"] = threadId;
                        }
                        apiPost("file", apiUrl("template.forward").arg(isGroup ? "group" : "message"),
                                send, cb, {{"nretry", "0"}});
                    });
                    return;
                }
                awaitFileDone(fileId, [=, this](const QJsonObject& fileData) {
                    const QString fileUrl = fileData.value("url").toString();
                    if (kind == UploadKind::Video) {
                        if (fileUrl.isEmpty()) {
                            cb(false, {}, QStringLiteral("upload_rejected"), -1);
                            return;
                        }
                        sendVideoForward(threadId, isGroup, fileUrl, thumbPath, width, height,
                                         durationMs, totalSize, caption, clientId, ttl, cb, mentions);
                        return;
                    }
                    QJsonObject send{
                        {"fileId", fileId},
                        {"checksum", checksum},
                        {"checksumSha", ""},
                        {"extention", QFileInfo(fileName).suffix()},
                        {"totalSize", totalSize},
                        {"fileName", fileName},
                        {"clientId", res.value("clientFileId")},
                        {"fType", 1},
                        {"fileCount", 0},
                        {"fdata", "{}"},
                        {"fileUrl", fileUrl},
                        {"zsource", -1},
                        {"ttl", ttl},
                    };
                    send[isGroup ? "grid" : "toid"] = threadId;
                    const QJsonObject uploadUrls{{QStringLiteral("fileUrl"), fileUrl},
                                                 {QStringLiteral("mediaUrl"), fileUrl}};
                    apiPost("file", apiUrl("template.asyncfileMsg").arg(isGroup ? "group" : "message"),
                            send,
                            [cb, uploadUrls](bool ok, const QJsonValue& data, const QString& error, int code) {
                                cb(ok, ok ? withUploadUrls(data, uploadUrls) : data, error, code);
                            },
                            {{"nretry", "0"}});
                });
            });
        });
    };
    (*uploadOne)(0);
}

void ZaloSession::sendVideoForward(const QString& threadId, bool isGroup, const QString& videoUrl,
                                   const QString& thumbPath, int width, int height, qint64 durationMs,
                                   qint64 fileSize, const QString& caption, qint64 clientId, qint64 ttl,
                                   Callback cb, const QJsonArray& mentions) {
    const QString base = serviceUrl("file");
    if (base.isEmpty() || m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    QByteArray thumbBytes;
    if (!thumbPath.isEmpty()) {
        QFile thumbFile(thumbPath);
        if (thumbFile.open(QIODevice::ReadOnly)) thumbBytes = thumbFile.readAll();
    }
    if (thumbBytes.isEmpty()) {
        QImage placeholder(320, 180, QImage::Format_RGB32);
        placeholder.fill(QColor("#18191A"));
        QBuffer buffer(&thumbBytes);
        buffer.open(QIODevice::WriteOnly);
        placeholder.save(&buffer, "PNG");
    }

    const quint64 gen = m_sessionGen;
    const QString thumbEnc = ZaloCrypto::encodeAES(
        m_secretKey, compactJson(QJsonObject{{"clientId", clientId}, {"imei", m_imei}}).toUtf8());
    QNetworkRequest thumbReq(makeUrl(base + apiRoute("message.upthumb") + QStringLiteral("?"),
                                     {qMakePair(QStringLiteral("params"), thumbEnc)}));
    applyHeaders(thumbReq, false);
    thumbReq.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
    auto* thumbMulti = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart thumbPart;
    thumbPart.setHeader(QNetworkRequest::ContentTypeHeader, "image/png");
    thumbPart.setHeader(QNetworkRequest::ContentDispositionHeader,
                        QStringLiteral("form-data; name=\"fileContent\"; filename=\"blob\""));
    thumbPart.setBody(thumbBytes);
    thumbMulti->append(thumbPart);
    QNetworkReply* thumbReply = m_nam->post(thumbReq, thumbMulti);
    Detail::capReplySize(thumbReply, Detail::kMaxJsonReplyBytes);
    thumbMulti->setParent(thumbReply);

    connect(thumbReply, &QNetworkReply::finished, this, [=, this]() {
        if (gen != m_sessionGen) {
            thumbReply->deleteLater();
            cb(false, {}, QStringLiteral("not_logged_in"), -1);
            return;
        }
        handleApiReply(thumbReply, [=, this](bool ok, const QJsonValue& data, const QString& err, int code) {
            if (gen != m_sessionGen) {
                cb(false, {}, QStringLiteral("not_logged_in"), -1);
                return;
            }
            if (!ok) {
                cb(false, {}, err, code);
                return;
            }
            const QString thumbUrl = data.toObject().value("url").toString();
            if (thumbUrl.isEmpty()) {
                cb(false, {}, QStringLiteral("upload_rejected"), -1);
                return;
            }
            const QJsonObject properties{
                {"color", -1},
                {"size", -1},
                {"type", 1003},
                {"subType", 0},
                {"ext", QJsonObject{{"sSrcType", -1}, {"sSrcStr", QString()}, {"msg_warning_type", 0}}},
            };
            const QJsonObject info{
                {"videoUrl", videoUrl},
                {"thumbUrl", thumbUrl},
                {"duration", durationMs},
                {"width", width > 0 ? width : 1280},
                {"height", height > 0 ? height : 720},
                {"fileSize", fileSize},
                {"properties", properties},
                {"title", caption},
            };
            QJsonObject send{
                {"clientId", QString::number(clientId)},
                {"ttl", ttl},
                {"zsource", 704},
                {"msgType", 5},
                {"msgInfo", compactJson(info)},
                {"imei", m_imei},
            };
            if (isGroup) {
                send["grid"] = threadId;
                send["visibility"] = 0;
                if (!mentions.isEmpty()) {
                    const QString mentionInfo = mentionInfoJson(mentions, caption.size());
                    if (!mentionInfo.isEmpty()) send["mentionInfo"] = mentionInfo;
                }
            } else {
                send["toId"] = threadId;
            }
            const QJsonObject uploadUrls{{QStringLiteral("videoUrl"), videoUrl},
                                         {QStringLiteral("thumbUrl"), thumbUrl}};
            apiPost("file", apiUrl("template.forward").arg(isGroup ? QStringLiteral("group") : QStringLiteral("message")),
                    send,
                    [cb, uploadUrls](bool ok, const QJsonValue& data, const QString& error, int code) {
                        cb(ok, ok ? withUploadUrls(data, uploadUrls) : data, error, code);
                    },
                    {{"nretry", "0"}});
        });
    });
}

namespace {

bool avatarJpeg(const QString& path, QByteArray* jpeg, QSize* size) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull()) return false;
    if (qMax(image.width(), image.height()) > 1080) image = image.scaled(1080, 1080, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QBuffer buffer(jpeg);
    buffer.open(QIODevice::WriteOnly);
    if (!image.convertToFormat(QImage::Format_RGB888).save(&buffer, "JPEG", 90)) return false;
    *size = image.size();
    return true;
}

void avatarJpegAsync(const QString& path, std::function<void(bool, const QByteArray&, const QSize&)> done) {
    QThreadPool::globalInstance()->start([path, done = std::move(done)]() {
        QByteArray jpeg;
        QSize size;
        const bool ok = avatarJpeg(path, &jpeg, &size);
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(app, [done, ok, jpeg, size]() { done(ok, jpeg, size); }, Qt::QueuedConnection);
    });
}

}

void ZaloSession::uploadProfileAvatar(const QString& imagePath, Callback cb) {
    QPointer<ZaloSession> self(this);
    avatarJpegAsync(imagePath, [self, cb](bool ok, const QByteArray& jpeg, const QSize& size) {
        if (!self) return;
        if (!ok) {
            cb(false, {}, QStringLiteral("file_unreadable"), -1);
            return;
        }
        const QString base = self->serviceUrl("file");
        if (base.isEmpty() || self->m_secretKey.isEmpty()) {
            cb(false, {}, QStringLiteral("not_logged_in"), -1);
            return;
        }
        const QJsonObject dims{{"width", size.width()}, {"height", size.height()}};
        QJsonObject processed = dims;
        processed["size"] = jpeg.size();
        const QJsonObject params{
            {"avatarSize", 120},
            {"clientId", QString::number(QDateTime::currentMSecsSinceEpoch())},
            {"language", "vi"},
            {"metaData", compactJson(QJsonObject{{"origin", dims}, {"processed", processed}})},
        };
        self->postMultipartFile(base + apiRoute("profile.upavatar"), params, jpeg, cb);
    });
}

void ZaloSession::uploadGroupAvatar(const QString& groupId, const QString& imagePath, Callback cb) {
    QPointer<ZaloSession> self(this);
    avatarJpegAsync(imagePath, [self, groupId, cb](bool ok, const QByteArray& jpeg, const QSize& size) {
        if (!self) return;
        if (!ok) {
            cb(false, {}, QStringLiteral("file_unreadable"), -1);
            return;
        }
        const QString base = self->serviceUrl("file");
        if (base.isEmpty() || self->m_secretKey.isEmpty()) {
            cb(false, {}, QStringLiteral("not_logged_in"), -1);
            return;
        }
        const QJsonObject params{
            {"grid", groupId},
            {"avatarSize", 120},
            {"clientId", QString::number(QDateTime::currentMSecsSinceEpoch())},
            {"originWidth", size.width()},
            {"originHeight", size.height()},
            {"imei", self->m_imei},
        };
        self->postMultipartFile(base + apiRoute("group.upavatar"), params, jpeg, cb);
    });
}

void ZaloSession::postMultipartFile(const QString& url, const QJsonObject& params, const QByteArray& content,
                                   Callback cb) {
    const QString encrypted = ZaloCrypto::encodeAES(m_secretKey, compactJson(params).toUtf8());
    QNetworkRequest req(makeUrl(url, {qMakePair(QStringLiteral("params"), encrypted)}));
    applyHeaders(req, false);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QVariant());
    auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentTypeHeader, "image/jpeg");
    part.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"fileContent\"; filename=\"blob\""));
    part.setBody(content);
    multi->append(part);
    QNetworkReply* reply = m_nam->post(req, multi);
    Detail::capReplySize(reply, Detail::kMaxJsonReplyBytes);
    multi->setParent(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, cb]() { handleApiReply(reply, cb); });
}

void ZaloSession::sendSticker(const QString& threadId, bool isGroup, qint64 stickerId, qint64 cateId, int type,
                              Callback cb, const QString& cliMsgId, qint64 ttl) {
    const qint64 clientId = cliMsgId.isEmpty() ? QDateTime::currentMSecsSinceEpoch() : cliMsgId.toLongLong();
    QJsonObject params{
        {"stickerId", stickerId},
        {"cateId", cateId},
        {"type", type},
        {"clientId", clientId},
        {"imei", m_imei},
        {"zsource", 101},
        {"ttl", ttl},
    };
    params[isGroup ? "grid" : "toid"] = threadId;
    if (isGroup) apiPost("group", apiRoute("group.sticker"), params, cb, {{"nretry", "0"}});
    else apiPost("chat", apiRoute("message.sticker"), params, cb, {{"nretry", "0"}});
}

void ZaloSession::uploadCustomStickerAsset(const QString& threadId, bool isGroup, const QString& filePath,
                                           Callback cb) {
    const QSize size = QImageReader(filePath).size();
    uploadChunks(threadId, isGroup, filePath, QFileInfo(filePath).fileName(), UploadKind::PhotoRaw,
                 size.width(), size.height(), QString(), cb);
}

void ZaloSession::sendCustomSticker(const QString& threadId, bool isGroup, const QString& staticPath,
                                    const QString& webpPath, int width, int height, Callback cb, qint64 ttl) {
    const QString base = serviceUrl("file");
    if (base.isEmpty() || m_secretKey.isEmpty()) {
        cb(false, {}, QStringLiteral("not_logged_in"), -1);
        return;
    }
    QSize staticSize = QImageReader(staticPath).size();
    QSize webpSize = QImageReader(webpPath).size();
    const int w = width > 0 ? width : (staticSize.width() > 0 ? staticSize.width() : webpSize.width());
    const int h = height > 0 ? height : (staticSize.height() > 0 ? staticSize.height() : webpSize.height());

    uploadCustomStickerAsset(threadId, isGroup, staticPath,
        [=, this](bool ok, const QJsonValue& data, const QString& error, int code) {
            if (!ok) {
                cb(false, {}, error, code);
                return;
            }
            const QJsonObject obj = data.toObject();
            QString staticUrl = obj.value("normalUrl").toString();
            if (staticUrl.isEmpty()) staticUrl = obj.value("hdUrl").toString();
            if (staticUrl.isEmpty()) staticUrl = obj.value("thumbUrl").toString();
            if (staticUrl.isEmpty()) {
                cb(false, {}, QStringLiteral("upload_rejected"), -1);
                return;
            }
            uploadCustomStickerAsset(threadId, isGroup, webpPath,
                [=, this](bool ok2, const QJsonValue& data2, const QString& error2, int code2) {
                    if (!ok2) {
                        cb(false, {}, error2, code2);
                        return;
                    }
                    const QJsonObject obj2 = data2.toObject();
                    QString webpUrl = obj2.value("normalUrl").toString();
                    if (webpUrl.isEmpty()) webpUrl = obj2.value("hdUrl").toString();
                    if (webpUrl.isEmpty()) webpUrl = obj2.value("thumbUrl").toString();
                    if (webpUrl.isEmpty()) {
                        cb(false, {}, QStringLiteral("upload_rejected"), -1);
                        return;
                    }
                    const qint64 clientId = QDateTime::currentMSecsSinceEpoch();
                    const QJsonObject properties{
                        {"subType", 0},
                        {"color", -1},
                        {"size", -1},
                        {"type", 3},
                        {"ext", compactJson(QJsonObject{{"sSrcStr", QString()}, {"sSrcType", -1}})},
                    };
                    QJsonObject params{
                        {"clientId", clientId},
                        {"title", QString()},
                        // Animated asset goes in ori/hd so Zalo keeps the motion.
                        {"oriUrl", webpUrl},
                        {"thumbUrl", staticUrl},
                        {"hdUrl", webpUrl},
                        {"width", w},
                        {"height", h},
                        {"properties", compactJson(properties)},
                        {"contentId", clientId + 1},
                        {"thumb_height", h},
                        {"thumb_width", w},
                        {"webp", compactJson(QJsonObject{{"width", w}, {"height", h}, {"url", webpUrl}})},
                        {"jcp", compactJson(QJsonObject{{"pStickerType", 1}})},
                        {"zsource", -1},
                        {"ttl", ttl},
                    };
                    if (isGroup) {
                        params["grid"] = threadId;
                        params["visibility"] = 0;
                    } else {
                        params["toId"] = threadId;
                    }
                    apiPost("file", apiUrl("template.photoUrl")
                                        .arg(isGroup ? QStringLiteral("group") : QStringLiteral("message")),
                            params, cb, {{"nretry", "0"}});
                });
        });
}


} // namespace Sen::Core::Network
