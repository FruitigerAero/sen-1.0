#include "zalo_client_internal.h"
#include "url_policy.h"
#include "platform/private_temp.h"
#include "models/text_fold.h"

#include <QCoreApplication>
#include <QScopeGuard>
#include <QSettings>

namespace Sen::Core::Network {

using namespace Detail;

namespace {

QString normalizePresencePlatform(const QString& raw) {
    const QString v = raw.trimmed().toLower();
    if (v.contains(QStringLiteral("web")) || v.contains(QStringLiteral("browser"))) return QStringLiteral("web");
    if (v.contains(QStringLiteral("mobile")) || v.contains(QStringLiteral("phone"))
        || v.contains(QStringLiteral("android")) || v.contains(QStringLiteral("ios"))) return QStringLiteral("mobile");
    if (v.contains(QStringLiteral("pc")) || v.contains(QStringLiteral("desktop"))
        || v.contains(QStringLiteral("windows")) || v.contains(QStringLiteral("mac"))
        || v.contains(QStringLiteral("linux")) || v.contains(QStringLiteral("computer"))) return QStringLiteral("pc");
    return QString();
}

struct PresenceEntry {
    QString uid;
    bool online{false};
    bool hidden{false};
    QString platform;
};

QJsonObject nestedObject(const QJsonValue& value) {
    if (value.isObject()) return value.toObject();
    if (!value.isString()) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(value.toString().trimmed().toUtf8());
    return doc.isObject() ? doc.object() : QJsonObject{};
}

PresenceEntry parsePresenceEntry(const QJsonObject& o) {
    PresenceEntry e;
    e.uid = idOf(o.value(QStringLiteral("userId")));
    const QJsonValue rawStatus = o.value(QStringLiteral("status"));
    const QJsonObject status = rawStatus.isString() ? nestedObject(rawStatus) : rawStatus.toObject();
    if (status.contains(QStringLiteral("show_online_status")))
        e.hidden = !status.value(QStringLiteral("show_online_status")).toBool(true);
    const QString state = status.value(QStringLiteral("status")).toString(rawStatus.toString()).toLower();
    e.online = state == QLatin1String("on") || state == QLatin1String("online")
               || o.value(QStringLiteral("isOnline")).toInt() == 1 || o.value(QStringLiteral("online")).toBool();
    QString platform = status.value(QStringLiteral("platform")).toString();
    if (platform.isEmpty()) platform = o.value(QStringLiteral("platform")).toString();
    if (platform.isEmpty()) platform = o.value(QStringLiteral("device")).toString();
    e.platform = normalizePresencePlatform(platform);
    return e;
}

} // namespace

QString ZaloClient::threadOfMessage(const QString& msgId) const {
    return m_messageThread.value(msgId, m_currentConvId);
}

bool ZaloClient::isGroupThread(const QString& threadId) const {
    return m_groupIds.contains(threadId) || m_conversationModel->conversation(threadId).isGroup;
}

void ZaloClient::registerUpload(const QString& localId, const QString& name, qint64 size, const QString& convId) {
    m_uploads.append(QVariantMap{{QStringLiteral("localId"), localId},
                                 {QStringLiteral("name"), name},
                                 {QStringLiteral("size"), size},
                                 {QStringLiteral("sent"), qint64(0)},
                                 {QStringLiteral("convId"), convId}});
    emit uploadsChanged();
}

void ZaloClient::updateUploadProgress(const QString& localId, qint64 sentBytes) {
    for (QVariant& entry : m_uploads) {
        QVariantMap map = entry.toMap();
        if (map.value(QStringLiteral("localId")).toString() == localId) {
            map.insert(QStringLiteral("sent"), sentBytes);
            entry = map;
            emit uploadsChanged();
            return;
        }
    }
}

void ZaloClient::finishUpload(const QString& localId) {
    for (int i = 0; i < m_uploads.size(); ++i) {
        if (m_uploads.at(i).toMap().value(QStringLiteral("localId")).toString() == localId) {
            m_uploads.removeAt(i);
            emit uploadsChanged();
            return;
        }
    }
}

void ZaloClient::cancelUpload(const QString& localId) {
    if (!localId.isEmpty()) m_cancelledUploads.insert(localId);
}

bool ZaloClient::canSendFiles(const QStringList& fileUrls) {
    if (!m_isLoggedIn) {
        emit notice(L("Chưa kết nối nên chưa gửi được. Tin và tệp vẫn còn trong ô soạn.",
                      "Not connected, so nothing was sent. Your message and files are still in the message box."));
        return false;
    }
    for (const QString& fileUrl : fileUrls) {
        const QUrl url(fileUrl);
        const QFileInfo info(url.isLocalFile() ? url.toLocalFile() : fileUrl);
        if (info.isFile() && info.isReadable()) continue;
        emit notice(L("Không đọc được tệp \"%1\" nên chưa gửi. Hãy bỏ tệp này rồi gửi lại.",
                      "Couldn't read \"%1\", so nothing was sent. Remove that file and send again.").arg(info.fileName()));
        return false;
    }
    return true;
}

void ZaloClient::sendFile(const QString& fileUrlOrPath, const QString& caption, const QVariantList& mentionList) {
    sendFileWithAlbum(fileUrlOrPath, caption, QJsonObject(), mentionList);
}

void ZaloClient::sendPhotoAlbum(const QStringList& fileUrls) {
    QStringList photos;
    for (const QString& u : fileUrls) {
        const QString ext = QFileInfo(QUrl(u).isLocalFile() ? QUrl(u).toLocalFile() : u).suffix().toLower();
        if (ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "webp") photos << u;
    }
    if (photos.size() < 2) {
        for (const QString& u : fileUrls) sendFile(u);
        return;
    }
    const QString layoutId = QString::number(QDateTime::currentMSecsSinceEpoch());
    for (int i = 0; i < photos.size(); ++i) {
        sendFileWithAlbum(photos.at(i), QString(), QJsonObject{
            {"groupLayoutId", layoutId},
            {"isGroupLayout", 1},
            {"idInGroup", i},
            {"totalItemInGroup", int(photos.size())},
            {"extMsgProp", QStringLiteral("{\"groupMediaMsg\":{\"groupLayoutId\":\"%1\"}}").arg(layoutId)},
        });
    }
    for (const QString& u : fileUrls) {
        if (!photos.contains(u)) sendFile(u);
    }
}

void ZaloClient::sendFileWithAlbum(const QString& fileUrlOrPath, const QString& caption, const QJsonObject& album,
                                   const QVariantList& mentionList) {
    const QUrl url(fileUrlOrPath);
    const QString path = url.isLocalFile() ? url.toLocalFile() : fileUrlOrPath;
    const bool ephemeral = Platform::isPrivateTempPath(path);
    bool handedOff = false;
    auto cleanup = qScopeGuard([&]() {
        if (ephemeral && !handedOff) QFile::remove(path);
    });
    if (m_currentConvId.isEmpty() || !m_isLoggedIn) return;
    const QFileInfo info(path);
    if (!info.isFile()) {
        emit notice(L("Không đọc được tệp đã chọn.", "Couldn't read the selected file."));
        return;
    }

    const QString convId = m_currentConvId;
    const bool isGroup = currentConversationIsGroup();
    const QString ext = info.suffix().toLower();
    const bool isGif = ext == "gif";
    const bool isImage = isGif || ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "webp" || ext == "jxl";
    const bool isVideo = ext == "mp4" || ext == "mov" || ext == "webm" || ext == "mkv" || ext == "avi";
    const QString captionText = caption.trimmed();
    const int lead = leadingSpaces(caption);
    const QJsonArray mentions = (isGroup && !mentionList.isEmpty())
        ? composerMentions(mentionList, lead, captionText.size()) : QJsonArray();

    if (!captionText.isEmpty() && !isImage && !isVideo) sendCurrentChat(caption, mentionList, {}, false);

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Models::MessageItem local = newLocalOutgoingItem(convId, now);
    local.messageType = isImage ? QStringLiteral("image") : (isVideo ? QStringLiteral("video") : QStringLiteral("file"));
    local.mediaUrl = isImage ? QUrl::fromLocalFile(path).toString() : QString();
    if (isVideo) {
        // Show a real frame once extracted; keep upload and UI responsive meanwhile.
        local.href = QUrl::fromLocalFile(path).toString();
    }
    if (isGif) local.extra.insert(QStringLiteral("animatedUrl"), local.mediaUrl);
    if (!album.isEmpty()) local.extra.insert(QStringLiteral("groupLayoutId"), album.value(QStringLiteral("groupLayoutId")).toString());
    local.text = (isImage || (isVideo && !captionText.isEmpty())) ? captionText : info.fileName();
    if (isGroup && (isImage || isVideo)) {
        for (const QJsonValue& v : mentions) {
            const QJsonObject o = v.toObject();
            Models::MessageMention mention;
            mention.uid = o.value("uid").toString();
            mention.pos = o.value("pos").toInt();
            mention.len = o.value("len").toInt();
            local.mentions.append(mention);
        }
    }
    m_messageModel->mergeMessages(convId, {local});
    m_conversationModel->recordMessage(convId, isImage ? L("[Hình ảnh]", "[Photo]") : (isVideo ? L("[Video] ", "[Video] ") + info.fileName() : L("[Tệp] ", "[File] ") + info.fileName()),
                                       L("Bạn: ", "You: "), local.ts, false);
    QString thumbPath;
    if (isVideo) {
        thumbPath = Platform::privateTempFilePath(QStringLiteral("chatplus-vthumb"), QStringLiteral(".jpg"));
        const QString localId = local.id;
        QPointer<ZaloClient> self(this);
        Sen::Core::Media::MediaUtils::extractVideoThumbnailAsync(
            path, thumbPath, 1000, [self, convId, localId, thumbPath](bool ok) {
                if (!self) return;
                if (ok) {
                    self->m_messageModel->setMedia(convId, localId, QUrl::fromLocalFile(thumbPath).toString());
                } else if (!thumbPath.isEmpty()) {
                    QFile::remove(thumbPath);
                }
            });
    }

    m_pendingAttachments++;
    emit attachmentStateChanged();
    const QString localId = local.id;
    registerUpload(localId, info.fileName(), info.size(), convId);
    const QString cliMsgId = local.cliMsgId;
    const qint64 ttl = m_autoDeleteTtl.value(convId, 0);
    if (!album.isEmpty()) m_apiClient->session()->setPhotoSendExtras(cliMsgId, album);
    m_apiClient->session()->sendAttachment(convId, isGroup, path, (isImage || isVideo) ? captionText : QString(),
        [this, convId, localId, cliMsgId, ephemeral, path, thumbPath, isImage, isVideo, isGif](bool ok, const QJsonValue& data, const QString& error, int code) {
            m_pendingAttachments = qMax(0, m_pendingAttachments - 1);
            emit attachmentStateChanged();
            const bool cancelled = m_cancelledUploads.remove(localId) > 0;
            finishUpload(localId);
            if (cancelled) {
                if (ephemeral) QFile::remove(path);
                if (!thumbPath.isEmpty()) QFile::remove(thumbPath);
                m_messageModel->removeMessage(convId, localId);
                return;
            }
            if (!ok) {
                if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG")) {
                    const Models::MessageItem item = m_messageModel->message(convId, localId);
                    fprintf(stderr, "[attach] sendFile ok=0 code=%d conv=%s msgId=%s cliMsgId=%s type=%s mediaUrl=%s href=%s\n",
                            code, qPrintable(convId), qPrintable(item.id), qPrintable(cliMsgId),
                            qPrintable(item.messageType), qPrintable(stripUrlQueryForDebug(item.mediaUrl)),
                            qPrintable(stripUrlQueryForDebug(item.href)));
                }
                if (ephemeral) QFile::remove(path);
                if (!thumbPath.isEmpty()) QFile::remove(thumbPath);
                m_messageModel->setStatus(convId, localId, QStringLiteral("failed"));
                QString reason = friendlyError(error, code);
                if (code == -2) reason = L("tệp quá lớn", "the file is too large");
                else if (code == -3) reason = L("định dạng tệp bị Zalo chặn", "Zalo blocks this file type");
                emit notice(L("Không gửi được tệp: ", "Couldn't send the file: ") + reason);
                return;
            }
            // Point the message at the uploaded server URLs before the local
            // (possibly ephemeral) file is deleted; otherwise the row keeps a
            // dead file:// URL and shows as expired after a chat switch/restart.
            const QJsonObject out = data.toObject();
            const QString serverUrl = pickString(out, {"mediaUrl", "normalUrl", "hdUrl", "fileUrl", "url"});
            const QString thumbUrl = out.value(QStringLiteral("thumbUrl")).toString();
            if (!serverUrl.isEmpty()) {
                m_messageModel->setMedia(convId, localId, serverUrl);
                if (isGif) {
                    m_messageModel->setMessageExtra(convId, localId, QString(),
                                                    {{QStringLiteral("animatedUrl"), serverUrl}});
                }
            } else if (isImage && !thumbUrl.isEmpty()) {
                m_messageModel->setMedia(convId, localId, thumbUrl);
            }
            if (isVideo) {
                const QString videoUrl = pickString(out, {"videoUrl", "mediaUrl", "fileUrl", "url"});
                if (!videoUrl.isEmpty()) m_messageModel->setHref(convId, localId, videoUrl);
                if (!thumbUrl.isEmpty()) m_messageModel->setMedia(convId, localId, thumbUrl);
            } else if (!isImage && !serverUrl.isEmpty()) {
                m_messageModel->setHref(convId, localId, serverUrl);
            }
            if (ephemeral) QFile::remove(path);
            const QString serverId = idOf(out.value("msgId"));
            m_messageModel->setStatus(convId, localId, QStringLiteral("sent"));
            if (!serverId.isEmpty()) {
                m_messageModel->confirmMessage(convId, localId, serverId);
                persistMessage(convId, serverId);
            }
            if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG")) {
                const Models::MessageItem item =
                    m_messageModel->message(convId, serverId.isEmpty() ? localId : serverId);
                fprintf(stderr, "[attach] sendFile ok=1 code=%d conv=%s msgId=%s cliMsgId=%s type=%s mediaUrl=%s href=%s\n",
                        code, qPrintable(convId), qPrintable(item.id), qPrintable(cliMsgId),
                        qPrintable(item.messageType), qPrintable(stripUrlQueryForDebug(item.mediaUrl)),
                        qPrintable(stripUrlQueryForDebug(item.href)));
            }
        }, cliMsgId, ttl,
        [this, localId](qint64 sentBytes, qint64) {
            if (m_cancelledUploads.contains(localId)) return false;
            updateUploadProgress(localId, sentBytes);
            return true;
        }, mentions);
    if ((isImage || isVideo) && !captionText.isEmpty()) setDraft(convId, QString());
    handedOff = true;
}

void ZaloClient::sendGifFromUrl(const QString& url, const QString& title) {
    if (m_currentConvId.isEmpty() || !m_isLoggedIn) return;
    const QUrl remote(url);
    if (!remote.isValid() || remote.scheme().isEmpty()) return;

    if (!m_gifNam) m_gifNam = new QNetworkAccessManager(this);
    QNetworkAccessManager* nam = m_gifNam;
    const QString path = Platform::privateTempFilePath(QStringLiteral("chatplus-gif"), QStringLiteral(".gif"));
    if (path.isEmpty()) return;
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::WriteOnly)) {
        emit notice(L("Không lưu được GIF tạm.", "Couldn't save the temporary GIF."));
        return;
    }
    QNetworkRequest req(remote);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Sen/1.0 (Linux)"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    emit notice(L("Đang tải GIF…", "Downloading GIF…"));
    QNetworkReply* reply = nam->get(req);
    QPointer<ZaloClient> self(this);
    auto total = std::make_shared<qint64>(0);
    auto tooLarge = std::make_shared<bool>(false);
    connect(reply, &QNetworkReply::readyRead, this, [reply, file, total, tooLarge]() {
        if (*tooLarge) return;
        const QByteArray chunk = reply->readAll();
        *total += chunk.size();
        if (*total > 20 * 1024 * 1024) {
            *tooLarge = true;
            reply->abort();
            return;
        }
        file->write(chunk);
    });
    connect(reply, &QNetworkReply::finished, this, [self, reply, file, total, tooLarge, path, title]() {
        reply->deleteLater();
        if (!*tooLarge && reply->error() == QNetworkReply::NoError) {
            const QByteArray rest = reply->readAll();
            *total += rest.size();
            if (*total > 20 * 1024 * 1024) *tooLarge = true;
            else if (!rest.isEmpty()) file->write(rest);
        }
        const bool writeOk = file->error() == QFileDevice::NoError;
        file->close();
        if (!*tooLarge && reply->error() == QNetworkReply::NoError && writeOk && *total > 0) {
            if (!self) {
                QFile::remove(path);
                return;
            }
            self->sendFile(path, title.trimmed());
            return;
        }
        QFile::remove(path);
        if (!self) return;
        if (!writeOk) {
            emit self->notice(self->L("Không lưu được GIF tạm.", "Couldn't save the temporary GIF."));
        } else if (*tooLarge || (reply->error() == QNetworkReply::NoError && *total <= 0)) {
            emit self->notice(self->L("GIF rỗng hoặc quá lớn.", "The GIF is empty or too large."));
        } else {
            emit self->notice(self->L("Không tải được GIF. Hãy kiểm tra kết nối mạng.",
                                      "Couldn't download the GIF. Check your connection."));
        }
    });
}

void ZaloClient::sendStickerItem(qint64 stickerId, qint64 cateId, int type) {
    if (m_currentConvId.isEmpty() || !m_isLoggedIn) return;
    const QString convId = m_currentConvId;
    const bool isGroup = currentConversationIsGroup();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Models::MessageItem local = newLocalOutgoingItem(convId, now);
    const QString cliMsgId = local.cliMsgId;
    local.messageType = QStringLiteral("sticker");
    local.text = L("[Sticker]", "[Sticker]");
    local.mediaUrl = stickerThumb(QString::number(stickerId));
    m_messageModel->mergeMessages(convId, {local});
    m_conversationModel->recordMessage(convId, L("[Sticker]", "[Sticker]"), L("Bạn: ", "You: "), local.ts, false);

    const QString localId = local.id;
    const qint64 ttl = m_autoDeleteTtl.value(convId, 0);
    m_apiClient->session()->sendSticker(convId, isGroup, stickerId, cateId, type,
        [this, convId, localId](bool ok, const QJsonValue& data, const QString& error, int code) {
            if (ok) {
                m_messageModel->setStatus(convId, localId, QStringLiteral("sent"));
                const QString serverId = idOf(data.toObject().value("msgId"));
                if (!serverId.isEmpty()) m_messageModel->confirmMessage(convId, localId, serverId);
            } else {
                m_messageModel->setStatus(convId, localId, QStringLiteral("failed"));
                emit notice(L("Không gửi được sticker: ", "Couldn't send the sticker: ") + friendlyError(error, code));
            }
        }, cliMsgId, ttl);
}

void ZaloClient::sendCustomEmoji(const QString& id) {
    if (m_currentConvId.isEmpty() || !m_isLoggedIn) return;
    const QVariantMap item = m_customEmojiStore->item(id);
    if (item.isEmpty()) {
        emit notice(L("Không tìm thấy emoji này.", "This emoji could not be found."));
        return;
    }
    const QString convId = m_currentConvId;
    const bool isGroup = currentConversationIsGroup();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Models::MessageItem local = newLocalOutgoingItem(convId, now);
    const QString cliMsgId = local.cliMsgId;
    const QString staticUrl = item.value(QStringLiteral("staticUrl")).toString();
    const QString webpUrl = item.value(QStringLiteral("webpUrl")).toString();

    local.messageType = QStringLiteral("sticker");
    local.text = L("[Sticker]", "[Sticker]");
    local.mediaUrl = staticUrl;
    local.extra.insert(QStringLiteral("sticker"),
                       QVariantMap{{QStringLiteral("url"), staticUrl},
                                   {QStringLiteral("animatedUrl"), webpUrl}});
    m_messageModel->mergeMessages(convId, {local});
    m_conversationModel->recordMessage(convId, L("[Sticker]", "[Sticker]"), L("Bạn: ", "You: "), local.ts, false);

    const QString localId = local.id;
    const qint64 ttl = m_autoDeleteTtl.value(convId, 0);
    m_apiClient->session()->sendCustomSticker(
        convId, isGroup, item.value(QStringLiteral("staticPath")).toString(),
        item.value(QStringLiteral("webpPath")).toString(),
        item.value(QStringLiteral("width")).toInt(), item.value(QStringLiteral("height")).toInt(),
        [this, convId, localId](bool ok, const QJsonValue& data, const QString& error, int code) {
            if (ok) {
                m_messageModel->setStatus(convId, localId, QStringLiteral("sent"));
                const QString serverId = idOf(data.toObject().value("msgId"));
                if (!serverId.isEmpty()) m_messageModel->confirmMessage(convId, localId, serverId);
            } else {
                m_messageModel->setStatus(convId, localId, QStringLiteral("failed"));
                emit notice(L("Không gửi được emoji: ", "Couldn't send the emoji: ") + friendlyError(error, code));
            }
        }, ttl);
}

QString ZaloClient::stickerThumb(const QString& stickerId) const {
    return m_stickerStore->info(stickerId).value("url").toString();
}

void ZaloClient::prefetchStickers(const QVariantList& stickers) {
    m_stickerStore->prefetch(stickers, [this]() { emit stickerRevisionChanged(); });
}

void ZaloClient::resolveSticker(const QString& convId, const QString& msgId, qint64 stickerId) {
    m_stickerStore->resolve(stickerId, [this, convId, msgId](const QVariantMap& info) {
        m_messageModel->setSticker(convId, msgId, info);
        persistMessage(convId, msgId);
    });
}

namespace {
QString localPath(const QString& fileUrlOrPath) {
    const QUrl url(fileUrlOrPath);
    return url.isLocalFile() ? url.toLocalFile() : fileUrlOrPath;
}
}

void ZaloClient::changeMyAvatar(const QString& fileUrlOrPath) {
    if (!m_isLoggedIn) {
        emit notice(L("Cần kết nối tới Zalo để đổi ảnh đại diện.", "Connect to Zalo to change your avatar."));
        return;
    }
    emit notice(L("Đang tải ảnh đại diện lên…", "Uploading your avatar…"));
    m_apiClient->session()->uploadProfileAvatar(localPath(fileUrlOrPath), [this](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) {
            emit notice(L("Không đổi được ảnh đại diện: ", "Couldn't change your avatar: ") + friendlyError(error, code));
            return;
        }
        m_apiClient->session()->fetchAccountInfo([this](bool ok2, const QJsonValue& data, const QString&, int) {
            if (ok2) {
                const QString avatar = data.toObject().value("profile").toObject().value("avatar").toString();
                if (!avatar.isEmpty()) {
                    m_userAvatar = avatar;
                    m_myProfile.avatar = avatar;
                    if (m_activeProfile.userId == m_myUid) m_activeProfile.avatar = avatar;
                    m_calls->setLocalUser(m_myUid, m_userName, m_userAvatar);
                    emit userProfileChanged();
                    emit currentProfileChanged();
                }
            }
            emit notice(L("Đã đổi ảnh đại diện.", "Avatar changed."));
        });
    });
}

void ZaloClient::findUserByUsername(const QString& username) {
    const QString uname = normalizeUsernameQuery(username);
    if (!m_isLoggedIn) {
        emit userSearchFinished(false, {}, L("Bạn cần đăng nhập trước.", "Please sign in first."));
        return;
    }
    if (uname.isEmpty()) {
        emit userSearchFinished(false, {}, L("Nhập tên người dùng để tìm.", "Enter a username to search."));
        return;
    }
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->findUserByUsername(uname, [this, gen, uname](bool ok, const QJsonValue& data, const QString& error, int code) {
        if (gen != m_accountLoadGen) return;
        const QJsonObject obj = data.toObject();
        const QString uid = idOf(obj.value("uid"));
        if (!ok || uid.isEmpty()) {
            emit userSearchFinished(false, {}, code == 216 || ok
                ? L("Không tìm thấy người dùng với tên này.", "No user found with this username.")
                : L("Không tìm được: ", "Search failed: ") + friendlyError(error, code));
            return;
        }
        QVariantMap profile;
        profile["uid"] = uid;
        profile["name"] = pickName(obj);
        profile["avatar"] = obj.value("avatar").toString();
        profile["isFriend"] = m_friendIds.contains(uid);
        profile["subtitle"] = QStringLiteral("@") + uname;
        m_users[uid] = {profile["name"].toString(), profile["avatar"].toString(), 0};
        noteAccountFlags(uid, obj);
        emit userSearchFinished(true, profile, QString());
    });
}

QString ZaloClient::phoneDigits(const QString& text) const {
    QString out;
    for (const QChar ch : text) {
        if ((ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) || ch == QLatin1Char('+')) out.append(ch);
    }
    return out;
}

int ZaloClient::phoneDigitCount(const QString& text) const {
    int count = 0;
    for (const QChar ch : text) {
        if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ++count;
    }
    return count;
}

bool ZaloClient::looksLikePhone(const QString& text) const {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 25) return false;
    int digits = 0;
    for (const QChar ch : trimmed) {
        if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) {
            ++digits;
            continue;
        }
        if (ch == QLatin1Char('+') || ch == QLatin1Char('-') || ch == QLatin1Char('.')
            || ch == QLatin1Char('(') || ch == QLatin1Char(')') || ch.isSpace()) {
            continue;
        }
        return false;
    }
    return digits >= 9 && digits <= 15;
}

QString ZaloClient::normalizeUsernameQuery(const QString& text) const {
    QString out = text.trimmed();
    while (out.startsWith(QLatin1Char('@'))) out.remove(0, 1);
    return out.trimmed();
}

QVariantList ZaloClient::searchLocalPeople(const QString& query) const {
    QVariantList out;
    const QStringList terms = Models::foldTerms(query);
    if (terms.isEmpty()) return out;

    struct Candidate {
        QString uid;
        QString name;
        QString avatar;
        bool isFriend{false};
        QString subtitle;
    };
    QList<Candidate> found;
    QSet<QString> seen;

    auto tryAdd = [&](const QString& uid, const QString& name, const QString& avatar, bool isFriend, const QString& subtitle) {
        if (uid.isEmpty() || name.isEmpty() || uid == m_myUid || seen.contains(uid)) return;
        if (m_hiddenThreads.contains(uid)) return;
        if (!Models::containsAllTerms(Models::foldForSearch(name), terms)) return;
        seen.insert(uid);
        found.append({uid, name, avatar, isFriend, subtitle});
    };

    for (const QString& uid : std::as_const(m_friendIds)) {
        const Profile p = m_users.value(uid);
        tryAdd(uid, p.name, p.avatar, true, L("Bạn bè", "Friend"));
    }

    for (const Models::ConversationItem& c : m_conversationModel->conversations()) {
        if (c.isGroup || c.id.isEmpty()) continue;
        const bool isFr = m_friendIds.contains(c.id);
        tryAdd(c.id, c.name, c.avatarUrl, isFr, isFr ? L("Bạn bè", "Friend") : L("Đã trò chuyện", "Recent chat"));
    }

    for (auto it = m_users.cbegin(); it != m_users.cend(); ++it) {
        const bool isFr = m_friendIds.contains(it.key());
        tryAdd(it.key(), it.value().name, it.value().avatar, isFr,
               isFr ? L("Bạn bè", "Friend") : L("Người dùng đã biết", "Known user"));
    }

    std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) {
        if (a.isFriend != b.isFriend) return a.isFriend;
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });

    const int limit = qMin(found.size(), 12);
    for (int i = 0; i < limit; ++i) {
        const Candidate& c = found.at(i);
        out.append(QVariantMap{
            {"uid", c.uid},
            {"name", c.name},
            {"avatar", c.avatar},
            {"isFriend", c.isFriend},
            {"subtitle", c.subtitle},
        });
    }
    return out;
}

void ZaloClient::clearSidebarLookup() {
    ++m_sidebarLookupGen;
    const bool hadChange = m_sidebarLookupBusy || m_sidebarLookupHasResult || !m_sidebarLookupError.isEmpty();
    m_sidebarLookupBusy = false;
    m_sidebarLookupHasResult = false;
    m_sidebarLookupError.clear();
    m_sidebarLookupUser.clear();
    if (hadChange) emit sidebarLookupChanged();
}

void ZaloClient::lookupSidebarUser(const QString& query) {
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        clearSidebarLookup();
        return;
    }
    if (!m_isLoggedIn || !m_apiClient->session()) {
        ++m_sidebarLookupGen;
        m_sidebarLookupBusy = false;
        m_sidebarLookupHasResult = false;
        m_sidebarLookupUser.clear();
        m_sidebarLookupError = L("Bạn cần đăng nhập trước.", "Please sign in first.");
        emit sidebarLookupChanged();
        return;
    }

    const bool byPhone = looksLikePhone(trimmed);
    const QString uname = normalizeUsernameQuery(trimmed);
    if (!byPhone && uname.isEmpty()) {
        clearSidebarLookup();
        return;
    }

    const quint64 lookupGen = ++m_sidebarLookupGen;
    const quint64 accountGen = m_accountLoadGen;
    m_sidebarLookupBusy = true;
    m_sidebarLookupHasResult = false;
    m_sidebarLookupError.clear();
    m_sidebarLookupUser.clear();
    emit sidebarLookupChanged();

    auto handleReply = [this, lookupGen, accountGen, byPhone, trimmed, uname](bool ok, const QJsonValue& data, const QString& error, int code) {
        if (lookupGen != m_sidebarLookupGen || accountGen != m_accountLoadGen) return;
        m_sidebarLookupBusy = false;
        const QJsonObject obj = data.toObject();
        const QString uid = idOf(obj.value("uid"));
        if (!ok || uid.isEmpty()) {
            m_sidebarLookupHasResult = false;
            m_sidebarLookupUser.clear();
            if (byPhone && (code == 312 || code == 313)) {
                m_sidebarLookupError = L("Bạn đã vượt quá giới hạn tìm kiếm theo số điện thoại trong giờ. Vui lòng thử lại sau.",
                                         "Hourly phone search limit reached. Please try again later.");
            } else if (code == 216 || ok) {
                m_sidebarLookupError = byPhone
                    ? L("Số điện thoại chưa đăng ký Zalo hoặc không cho phép tìm kiếm.",
                        "This number isn't on Zalo or doesn't allow search.")
                    : L("Không tìm thấy người dùng với tên này.", "No user found with this username.");
            } else {
                m_sidebarLookupError = L("Không tìm được: ", "Search failed: ") + friendlyError(error, code);
            }
            emit sidebarLookupChanged();
            return;
        }

        const QString name = pickName(obj);
        const QString avatar = obj.value("avatar").toString();
        const bool isFr = m_friendIds.contains(uid);
        m_users[uid] = {name, avatar, 0};
        noteAccountFlags(uid, obj);
        m_sidebarLookupUser = QVariantMap{
            {"uid", uid},
            {"name", name},
            {"avatar", avatar},
            {"isFriend", isFr},
            {"subtitle", byPhone ? trimmed : (QStringLiteral("@") + uname)},
        };
        m_sidebarLookupHasResult = true;
        m_sidebarLookupError.clear();
        emit sidebarLookupChanged();
    };

    if (byPhone) {
        m_apiClient->session()->findUserByPhone(phoneDigits(trimmed), handleReply);
    } else {
        m_apiClient->session()->findUserByUsername(uname, handleReply);
    }
}

void ZaloClient::refreshSentFriendRequests() {
    if (!m_isLoggedIn || !m_apiClient->session()) return;
    m_apiClient->session()->fetchSentFriendRequests([this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        m_sentFriendRequests.clear();
        const QJsonObject obj = data.toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            const QJsonObject r = it.value().toObject();
            const QString uid = idOf(r.value("userId"));
            if (uid.isEmpty()) continue;
            QVariantMap m;
            m["uid"] = uid;
            m["name"] = pickName(r);
            m["avatar"] = r.value("avatar").toString();
            m["message"] = r.value("fReqInfo").toObject().value("message").toString();
            m_sentFriendRequests.append(m);
        }
        emit sentFriendRequestsChanged();
    });
}

void ZaloClient::cancelSentFriendRequest(const QString& uid) {
    if (uid.isEmpty() || !m_apiClient->session()) return;
    m_apiClient->session()->undoFriendRequest(uid, [this](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) {
            emit notice(L("Không thể thu hồi lời mời: ", "Couldn't cancel the request: ") + friendlyError(error, code));
            return;
        }
        emit notice(L("Đã thu hồi lời mời kết bạn", "Friend request cancelled"));
        refreshSentFriendRequests();
    });
}

void ZaloClient::loadMyAvatarHistory() {
    if (!m_isLoggedIn || !m_apiClient->session()) return;
    m_apiClient->session()->fetchAvatarList([this](bool ok, const QJsonValue& data, const QString&, int) {
        m_myAvatarHistory.clear();
        if (ok) {
            const QJsonArray photos = data.toObject().value("photos").toArray();
            for (const QJsonValue& v : photos) {
                const QJsonObject p = v.toObject();
                QVariantMap m;
                m["photoId"] = p.value("photoId").toString();
                m["thumb"] = p.value("thumbnail").toString();
                m["url"] = p.value("url").toString();
                m_myAvatarHistory.append(m);
            }
        }
        emit myAvatarHistoryChanged();
    });
}

void ZaloClient::reuseMyAvatar(const QString& photoId) {
    if (photoId.isEmpty() || !m_apiClient->session()) return;
    m_apiClient->session()->reuseAvatar(photoId, [this](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) {
            emit notice(L("Không thể đặt lại ảnh đại diện: ", "Couldn't set avatar: ") + friendlyError(error, code));
            return;
        }
        m_apiClient->session()->fetchAccountInfo([this](bool ok2, const QJsonValue& data, const QString&, int) {
            if (ok2) {
                const QString avatar = data.toObject().value("profile").toObject().value("avatar").toString();
                if (!avatar.isEmpty()) {
                    m_userAvatar = avatar;
                    m_myProfile.avatar = avatar;
                    if (m_activeProfile.userId == m_myUid) m_activeProfile.avatar = avatar;
                    m_calls->setLocalUser(m_myUid, m_userName, m_userAvatar);
                    emit userProfileChanged();
                    emit currentProfileChanged();
                }
            }
            emit notice(L("Đã cập nhật ảnh đại diện", "Avatar updated"));
        });
        loadMyAvatarHistory();
    });
}

void ZaloClient::deleteMyAvatar(const QString& photoId) {
    if (photoId.isEmpty() || !m_apiClient->session()) return;
    m_apiClient->session()->deleteAvatarPhotos({photoId}, [this](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) {
            emit notice(L("Không thể xóa ảnh: ", "Couldn't delete photo: ") + friendlyError(error, code));
            return;
        }
        loadMyAvatarHistory();
    });
}

void ZaloClient::changeGroupAvatar(const QString& groupId, const QString& fileUrlOrPath) {
    if (!m_isLoggedIn || groupId.isEmpty()) {
        emit notice(L("Cần kết nối tới Zalo để đổi ảnh nhóm.", "Connect to Zalo to change the group photo."));
        return;
    }
    emit notice(L("Đang tải ảnh nhóm lên…", "Uploading the group photo…"));
    m_apiClient->session()->uploadGroupAvatar(groupId, localPath(fileUrlOrPath), [this, groupId](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) {
            emit notice(L("Không đổi được ảnh nhóm: ", "Couldn't change the group photo: ") + friendlyError(error, code));
            return;
        }
        loadGroupInfo({groupId});
        emit notice(L("Đã đổi ảnh nhóm.", "Group photo changed."));
    });
}

void ZaloClient::loadSystemSoundsAsync() {
    if (m_systemSoundsLoaded || m_systemSoundsLoading) return;
    m_systemSoundsLoading = true;
    QPointer<ZaloClient> self(this);
    QThreadPool::globalInstance()->start([self]() {
        const QVariantList sounds = Platform::SoundEngine::systemSounds();
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(app, [self, sounds]() {
            if (!self) return;
            self->m_cachedSystemSounds = sounds;
            self->m_systemSoundsLoaded = true;
            self->m_systemSoundsLoading = false;
            emit self->systemSoundsChanged();
        }, Qt::QueuedConnection);
    });
}

bool ZaloClient::isMediaTooLarge(const QString& url) const {
    return !url.isEmpty() && Platform::AvatarImageProvider::isTooLarge(url);
}

bool ZaloClient::isImageFailureTransient(const QString& url) const {
    return !url.isEmpty() && Platform::AvatarImageProvider::isTransient(url);
}

void ZaloClient::retryFailedImages() {
    ++m_imageRetryRevision;
    emit imageRetryRequested();
}

QVariantList ZaloClient::reactionList() const {
    QVariantList out;
    for (const auto& r : kReactions)
        out.append(QVariantMap{{"key", QString::fromLatin1(r.key)}, {"emoji", QString::fromUtf8(r.emoji)}});
    return out;
}

QString ZaloClient::defaultReactionEmoji() const {
    for (const auto& r : kReactions) {
        if (m_defaultReaction == QLatin1String(r.key)) return QString::fromUtf8(r.emoji);
    }
    return QStringLiteral("👍");
}

void ZaloClient::setDefaultReaction(const QString& key) {
    bool valid = false;
    for (const auto& r : kReactions) {
        if (key == QLatin1String(r.key)) {
            valid = true;
            break;
        }
    }
    if (!valid || m_defaultReaction == key) return;
    m_defaultReaction = key;
    saveSession();
    emit settingsChanged();
}

QVariantList ZaloClient::defaultReactionOptions() const {
    static constexpr const char* kCuratedKeys[] = {
        "like", "heart", "haha", "wow", "cry", "angry",
        "ok", "thanks", "love", "kiss", "handclap", "peace"
    };
    QVariantList list;
    for (const char* k : kCuratedKeys) {
        for (const auto& r : kReactions) {
            if (QLatin1String(r.key) == QLatin1String(k)) {
                list.append(QVariantMap{
                    {QStringLiteral("key"), QString::fromLatin1(r.key)},
                    {QStringLiteral("emoji"), QString::fromUtf8(r.emoji)}
                });
                break;
            }
        }
    }
    return list;
}

void ZaloClient::reactToMessage(const QString& msgId, const QString& reactionKey) {
    if (!isServerMessageId(msgId)) return;
    const QJsonObject raw = rawMessage(msgId);
    if (raw.isEmpty() || !m_isLoggedIn) return;
    if (!(m_messageModel->getMessageById(msgId).value(QStringLiteral("actions")).toInt() & Models::MessageModel::ActionReact)) return;
    QString emoji;
    for (const auto& r : kReactions) {
        if (reactionKey == QLatin1String(r.key)) {
            emoji = QString::fromUtf8(r.emoji);
            break;
        }
    }
    if (emoji.isEmpty()) {
        const QString trimmed = reactionKey.trimmed();
        bool nonAscii = false;
        for (const QChar ch : trimmed) nonAscii = nonAscii || ch.unicode() > 127;
        if (!nonAscii) return;
        emoji = trimmed;
    }
    const QString convId = threadOfMessage(msgId);
    const QString icon = emoji;
    const int rType = reactionHashForEmoji(emoji);
    m_apiClient->session()->addReaction(convId, isGroupThread(convId), raw, icon, rType,
        [this, convId, msgId, icon](bool ok, const QJsonValue&, const QString&, int) {
            if (!ok) {
                emit notice(L("Không thả được cảm xúc.", "Couldn't add the reaction."));
                return;
            }
            addReactionEvent(msgId, m_myUid, icon, QStringLiteral("pending:%1").arg(QDateTime::currentMSecsSinceEpoch()),
                             QDateTime::currentMSecsSinceEpoch());
            refreshReactionSummary(convId, msgId);
        });
}

QVariantMap ZaloClient::reactionDetails(const QString& msgId) const {
    const QVector<Offline::ZaloOfflineStore::ReactionEvent> events =
        m_reactions.contains(msgId) ? m_reactions.value(msgId)
                                    : (m_offlineStore ? m_offlineStore->reactionEventsOf(msgId)
                                                      : QVector<Offline::ZaloOfflineStore::ReactionEvent>());
    QMap<QString, int> counts;
    QStringList order;
    struct Person { QMap<QString, int> perEmoji; QStringList emojiOrder; int total{0}; };
    QHash<QString, Person> byUser;
    QStringList userOrder;
    for (const auto& e : events) {
        const QString emoji = reactionEmoji(e.icon);
        if (!counts.contains(emoji)) order.append(emoji);
        counts[emoji]++;
        if (!byUser.contains(e.uid)) userOrder.append(e.uid);
        Person& p = byUser[e.uid];
        if (!p.perEmoji.contains(emoji)) p.emojiOrder.append(emoji);
        p.perEmoji[emoji]++;
        p.total++;
    }
    QVariantList people;
    for (const QString& uid : userOrder) {
        const Person& p = byUser.value(uid);
        const bool me = !m_myUid.isEmpty() && uid == m_myUid;
        QString name = me ? m_userName : displayNameOf(uid);
        if (name.isEmpty()) name = L("Người dùng Zalo", "Zalo user");
        QStringList emojis = p.emojiOrder;
        std::stable_sort(emojis.begin(), emojis.end(), [&p](const QString& a, const QString& b) {
            return p.perEmoji.value(a) > p.perEmoji.value(b);
        });
        QVariantMap perEmoji;
        for (auto it = p.perEmoji.cbegin(); it != p.perEmoji.cend(); ++it) perEmoji.insert(it.key(), it.value());
        people.append(QVariantMap{{"uid", uid}, {"name", name}, {"avatar", me ? m_userAvatar : m_users.value(uid).avatar},
                                  {"emoji", emojis.value(0)}, {"emojis", emojis.join(QString())}, {"count", p.total},
                                  {"perEmoji", perEmoji}, {"isMe", me}});
    }
    std::sort(people.begin(), people.end(), [](const QVariant& a, const QVariant& b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("isMe").toBool() != y.value("isMe").toBool()) return x.value("isMe").toBool();
        if (x.value("count").toInt() != y.value("count").toInt()) return x.value("count").toInt() > y.value("count").toInt();
        return QString::localeAwareCompare(x.value("name").toString(), y.value("name").toString()) < 0;
    });
    QVariantList groups;
    for (const QString& emoji : order) groups.append(QVariantMap{{"emoji", emoji}, {"count", counts.value(emoji)}});
    std::stable_sort(groups.begin(), groups.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value("count").toInt() > b.toMap().value("count").toInt();
    });
    return {{"total", int(events.size())}, {"known", !events.isEmpty()}, {"groups", groups}, {"people", people}};
}

void ZaloClient::removeMyReaction(const QString& msgId) {
    const QJsonObject raw = rawMessage(msgId);
    if (raw.isEmpty() || !m_isLoggedIn) return;
    bool mine = false;
    for (const auto& e : eventsOf(msgId)) mine = mine || e.uid == m_myUid;
    if (!mine) return;
    const QString convId = threadOfMessage(msgId);
    m_apiClient->session()->addReaction(convId, isGroupThread(convId), raw, QString(), -1,
        [this, convId, msgId](bool ok, const QJsonValue&, const QString&, int) {
            if (!ok) {
                emit notice(L("Không gỡ được cảm xúc.", "Couldn't remove the reaction."));
                return;
            }
            clearReactionsOf(msgId, m_myUid);
            refreshReactionSummary(convId, msgId);
        });
}

void ZaloClient::handleReactions(const QJsonArray& reactions, bool isGroup, bool live) {
    if (reactions.isEmpty()) return;
    if (m_offlineStore) m_offlineStore->beginBatch();
    QHash<QString, QString> dirty;
    bool unreadChanged = false;
    QHash<QString, QPair<QString, QString>> toNotify;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QJsonValue& v : reactions) {
        const QJsonObject r = v.toObject();
        QString uidFrom = idOf(r.value("uidFrom"));
        const bool self = uidFrom == "0" || uidFrom == m_myUid;
        if (self) uidFrom = m_myUid;
        const QString thread = (isGroup || self) ? idOf(r.value("idTo")) : uidFrom;
        const QJsonObject content = r.value("content").toObject();
        QString icon = content.value("rIcon").toString();
        const int rType = content.value("rType").toInt(-1);
        if (icon.isEmpty() && rType >= 0) {
            for (const auto& def : kReactions) {
                if (def.rType == rType) { icon = QString::fromLatin1(def.icon); break; }
            }
        }
        QString eventId = idOf(r.value("msgId"));
        if (eventId.isEmpty()) eventId = idOf(r.value("actionId"));
        if (eventId.isEmpty()) eventId = idOf(r.value("cliMsgId"));
        qint64 ts = r.value("ts").toVariant().toLongLong();
        if (ts > 0 && ts < 10000000000LL) ts *= 1000;
        const bool removal = icon.isEmpty() || rType < 0;
        for (const QJsonValue& target : content.value("rMsg").toArray()) {
            const QJsonObject tObj = target.toObject();
            QString msgId = idOf(tObj.value("gMsgID"));
            const QString cliMsgId = idOf(tObj.value("cMsgID"));
            const bool usedCliId = msgId.isEmpty() || msgId == QLatin1String("0");
            if (usedCliId) msgId = cliMsgId;
            if (msgId.isEmpty() || msgId == QLatin1String("0")) continue;
            const QString convId = m_messageThread.value(msgId, thread == "0" ? m_myUid : thread);
            if (usedCliId) {
                QString resolved;
                for (const auto& item : m_messageModel->threadOf(convId)) {
                    if (item.cliMsgId == cliMsgId) {
                        resolved = item.id;
                        break;
                    }
                }
                if (resolved.isEmpty() && m_offlineStore) {
                    resolved = m_offlineStore->resolveMessageIdByCliId(convId, cliMsgId);
                }
                if (!resolved.isEmpty()) msgId = resolved;
            }
            if (removal) {
                clearReactionsOf(msgId, uidFrom, ts);
                if (!self && m_offlineStore && m_offlineStore->removeUnreadReactions(msgId, uidFrom)) unreadChanged = true;
            } else {
                const QString id = eventId.isEmpty()
                    ? QStringLiteral("anon:%1:%2:%3").arg(uidFrom, icon).arg(ts) : eventId;
                if (self) dropPendingReaction(msgId, icon);
                const bool fresh = addReactionEvent(msgId, uidFrom, icon, id, ts);
                const int ownership = !self ? messageOwnership(convId, msgId) : 0;
                const bool canNotifyOwn = (ownership == 1) || (!isGroup && ownership == -1);
                if (fresh && !self && m_offlineStore && !m_hiddenThreads.contains(convId) && canNotifyOwn
                    && m_offlineStore->addUnreadReaction(convId, msgId, id, uidFrom, icon, ts)) {
                    unreadChanged = true;
                    if (live && (ts <= 0 || now - ts < kReactionNotifyWindowMs)) toNotify.insert(msgId, {convId, uidFrom + QLatin1Char('|') + icon});
                }
            }
            dirty.insert(msgId, convId);
        }
    }
    for (auto it = dirty.cbegin(); it != dirty.cend(); ++it) {
        refreshReactionSummary(it.value(), it.key());
    }
    if (m_offlineStore) m_offlineStore->endBatch();
    for (auto it = toNotify.cbegin(); it != toNotify.cend(); ++it) {
        const QString who = it.value().second.section(QLatin1Char('|'), 0, 0);
        const QString icon = it.value().second.section(QLatin1Char('|'), 1);
        showReactionNotification(it.value().first, it.key(), who, icon);
    }
    if (unreadChanged) refreshUnreadReactions();
}

int ZaloClient::messageOwnership(const QString& convId, const QString& msgId) const {
    for (const auto& item : m_messageModel->threadOf(convId)) {
        if (item.id == msgId || (!item.cliMsgId.isEmpty() && item.cliMsgId == msgId)) {
            return item.isMine ? 1 : 0;
        }
    }
    return m_offlineStore ? m_offlineStore->isMineMessage(msgId) : -1;
}

QString ZaloClient::messageSnippet(const QString& convId, const QString& msgId) const {
    for (const auto& item : m_messageModel->threadOf(convId)) {
        if (item.id == msgId) return Models::leftWhole(item.text.simplified(), 80);
    }
    return m_offlineStore ? Models::leftWhole(m_offlineStore->messageText(msgId).simplified(), 80) : QString();
}

void ZaloClient::showReactionNotification(const QString& convId, const QString& msgId, const QString& uid,
                                          const QString& icon) {
    if (!m_notifyReactions || convId.isEmpty() || isThreadMuted(convId) || m_hiddenThreads.contains(convId)) return;
    const auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
    const bool focused = app && app->focusWindow();
    const bool activeHere = focused && convId == m_currentConvId;
    if (activeHere) return;
    const bool callRinging = m_calls
        && (m_calls->phase() == QLatin1String("incoming") || m_calls->phase() == QLatin1String("outgoing"));
    if (m_notifySound && !callRinging) m_sound->play("notification", m_selectedNotiSound);
    const bool hide = m_antiPeeking || m_appLock->locked();
    const bool group = isGroupThread(convId);
    const QString who = displayNameOf(uid);
    Platform::DesktopNotifications::Request request;
    if (hide) {
        request.title = QStringLiteral("Sen");
        request.body = L("Bạn có tương tác mới", "You have a new interaction");
    } else {
        request.title = group ? m_groups.value(convId).name : who;
        if (request.title.isEmpty()) request.title = QStringLiteral("Sen");
        const QString snippet = messageSnippet(convId, msgId);
        const QString emoji = reactionEmoji(icon);
        request.body = (who.isEmpty() ? L("Có người", "Someone") : who)
                       + L(" đã bày tỏ cảm xúc ", " reacted ") + emoji
                       + (snippet.isEmpty() ? L(" với tin nhắn bạn gửi", " to your message")
                                            : L(" với tin nhắn: «", " to: «") + snippet + QStringLiteral("»"));
    }
    request.category = QStringLiteral("im.received");
    request.actions = {{QStringLiteral("default"), L("Mở", "Open")}};
    m_notifications->show(QStringLiteral("reaction:") + convId + QLatin1Char(':') + msgId, request);
}

void ZaloClient::refreshUnreadReactions() {
    QStringList ids;
    QString icon;
    if (m_offlineStore && !m_currentConvId.isEmpty()) {
        for (const auto& r : m_offlineStore->unreadReactionsOf(m_currentConvId)) {
            if (!ids.contains(r.msgId)) ids.append(r.msgId);
            if (ids.size() == 1 && r.msgId == ids.first()) icon = r.icon;
        }
    }
    const QString emoji = icon.isEmpty() ? QString() : reactionEmoji(icon);
    if (ids == m_currentUnreadReactionIds && emoji == m_currentUnreadReactionIcon) return;
    m_currentUnreadReactionIds = ids;
    m_currentUnreadReactionIcon = emoji;
    emit unreadReactionsChanged();
}

QString ZaloClient::nextUnreadReactionMsgId() const {
    return m_currentUnreadReactionIds.isEmpty() ? QString() : m_currentUnreadReactionIds.first();
}

void ZaloClient::markReactionsSeen(const QString& msgId) {
    if (msgId.isEmpty() || !m_offlineStore || m_currentConvId.isEmpty()) return;
    QStringList eventIds;
    for (const auto& r : m_offlineStore->unreadReactionsOf(m_currentConvId)) {
        if (r.msgId == msgId) eventIds.append(r.eventId);
    }
    if (!m_offlineStore->removeUnreadReactions(msgId)) return;
    m_notifications->close(QStringLiteral("reaction:") + m_currentConvId + QLatin1Char(':') + msgId);
    refreshUnreadReactions();
    if (!m_isLoggedIn || !m_apiClient || !m_apiClient->session()) return;
    QStringList serverIds;
    for (const QString& e : std::as_const(eventIds)) {
        if (!e.startsWith(QLatin1String("anon:")) && !e.startsWith(QLatin1String("legacy:"))) serverIds.append(e);
    }
    if (!serverIds.isEmpty()) {
        m_apiClient->session()->sendReactSeen(m_currentConvId, isGroupThread(m_currentConvId), serverIds,
                                              [](bool, const QJsonValue&, const QString&, int) {});
    }
}

void ZaloClient::setNotifyReactions(bool on) {
    if (on == m_notifyReactions) return;
    m_notifyReactions = on;
    saveSession();
    emit settingsChanged();
}

void ZaloClient::setNotifyFriendRequests(bool on) {
    if (on == m_notifyFriendRequests) return;
    m_notifyFriendRequests = on;
    saveSession();
    emit settingsChanged();
}

QVector<Offline::ZaloOfflineStore::ReactionEvent>& ZaloClient::eventsOf(const QString& msgId) {
    auto it = m_reactions.find(msgId);
    if (it == m_reactions.end()) {
        it = m_reactions.insert(msgId, m_offlineStore ? m_offlineStore->reactionEventsOf(msgId)
                                                      : QVector<Offline::ZaloOfflineStore::ReactionEvent>());
    }
    return it.value();
}

bool ZaloClient::hasReactions(const QString& msgId) {
    if (!m_reactedIdsLoaded && m_offlineStore && !m_offlineStore->ownerUid().isEmpty()) {
        m_reactedIds = m_offlineStore->reactedMessageIds();
        m_reactedIdsLoaded = true;
    }
    return m_reactedIds.contains(msgId) || !m_reactions.value(msgId).isEmpty();
}

bool ZaloClient::addReactionEvent(const QString& msgId, const QString& uid, const QString& icon, const QString& eventId,
                                  qint64 ts) {
    if (ts > 0 && ts < m_reactionClearedTs.value(msgId + QLatin1Char('|') + uid, 0)) return false;
    auto& events = eventsOf(msgId);
    for (const auto& e : std::as_const(events)) {
        if (e.eventId == eventId) return false;
    }
    events.append({uid, icon, eventId, ts});
    m_reactedIds.insert(msgId);
    if (m_offlineStore) m_offlineStore->addReactionEvent(msgId, uid, icon, eventId, ts);
    return true;
}

void ZaloClient::dropPendingReaction(const QString& msgId, const QString& icon) {
    auto& events = eventsOf(msgId);
    for (int i = 0; i < events.size(); ++i) {
        const auto& e = events.at(i);
        if (e.uid == m_myUid && e.icon == icon && e.eventId.startsWith(QLatin1String("pending:"))) {
            if (m_offlineStore) m_offlineStore->removeReactionEvent(msgId, e.eventId);
            events.removeAt(i);
            return;
        }
    }
}

void ZaloClient::clearReactionsOf(const QString& msgId, const QString& uid, qint64 clearTs) {
    const qint64 clearedAt = clearTs > 0 ? clearTs : QDateTime::currentMSecsSinceEpoch();
    qint64& mark = m_reactionClearedTs[msgId + QLatin1Char('|') + uid];
    mark = qMax(mark, clearedAt);
    auto& events = eventsOf(msgId);
    events.erase(std::remove_if(events.begin(), events.end(), [&uid, clearTs](const auto& e) {
        return e.uid == uid && (clearTs <= 0 || e.ts <= clearTs);
    }), events.end());
    if (m_offlineStore) m_offlineStore->clearReactions(msgId, uid);
}

void ZaloClient::refreshReactionSummary(const QString& convId, const QString& msgId) {
    QMap<QString, int> counts;
    QStringList order;
    for (const auto& e : eventsOf(msgId)) {
        const QString emoji = reactionEmoji(e.icon);
        if (!counts.contains(emoji)) order.append(emoji);
        counts[emoji]++;
    }
    std::stable_sort(order.begin(), order.end(), [&counts](const QString& a, const QString& b) {
        return counts.value(a) > counts.value(b);
    });
    int total = 0;
    for (int n : std::as_const(counts)) total += n;
    const QString summary = order.isEmpty() ? QString()
        : order.mid(0, 3).join("") + (total > 1 ? " " + QString::number(total) : QString());
    const Models::MessageItem current = m_messageModel->message(convId, msgId);
    if (!current.id.isEmpty() && current.reaction == summary) return;
    m_messageModel->setReaction(convId, msgId, summary);
    if (m_offlineStore) m_offlineStore->setMessageReaction(msgId, summary);
}

bool ZaloClient::isServerMessageId(const QString& msgId) {
    return !msgId.isEmpty() && !msgId.startsWith(QLatin1String("local-"))
           && !Sync::MobileHistorySync::isPhoneLocalId(msgId);
}

bool ZaloClient::canRecall(const QString& msgId) const {
    if (!isServerMessageId(msgId)) return false;
    const QJsonObject raw = rawMessage(msgId);
    if (raw.isEmpty()) return false;
    const QString from = idOf(raw.value("uidFrom"));
    return from == "0" || from == m_myUid;
}

void ZaloClient::recallMessage(const QString& msgId) {
    if (!isServerMessageId(msgId)) return;
    const QJsonObject raw = rawMessage(msgId);
    if (raw.isEmpty() || !m_isLoggedIn) return;
    const QString convId = threadOfMessage(msgId);
    m_apiClient->session()->undoMessage(convId, isGroupThread(convId), raw,
        [this, convId, msgId](bool ok, const QJsonValue&, const QString& error, int code) {
            if (!ok) {
                emit notice(L("Không thu hồi được tin nhắn: ", "Couldn't recall the message: ") + friendlyError(error, code));
                return;
            }
            m_messageModel->markRecalled(convId, msgId, L("Tin nhắn đã được thu hồi", "Message recalled"));
            forgetRecalledContent(msgId);
            persistMessage(convId, msgId);
        });
}

bool ZaloClient::canModerateCurrent() const {
    if (!currentConversationIsGroup()) return false;
    const QString role = myGroupRole(m_currentConvId);
    return role == QLatin1String("owner") || role == QLatin1String("admin");
}

void ZaloClient::deleteMessageForEveryone(const QString& msgId) {
    const QJsonObject raw = rawMessage(msgId);
    const QString convId = threadOfMessage(msgId);
    if (raw.isEmpty() || !m_isLoggedIn || !isGroupThread(convId)) {
        emit notice(L("Chưa xóa được tin nhắn này cho mọi người.", "This message couldn't be deleted for everyone."));
        return;
    }
    m_apiClient->session()->deleteMessage(convId, true, raw, false,
        [this, convId, msgId](bool ok, const QJsonValue&, const QString& error, int code) {
            if (!ok) {
                emit notice(L("Không xóa được tin nhắn: ", "Couldn't delete the message: ") + friendlyError(error, code));
                return;
            }
            m_messageModel->removeMessage(convId, msgId);
            m_rawMessages.remove(msgId);
            m_messageThread.remove(msgId);
            m_reactions.remove(msgId);
            m_reactedIds.remove(msgId);
            if (m_offlineStore) m_offlineStore->deleteMessage(msgId);
            revalidateReplyTarget();
            refreshUnreadReactions();
            emit notice(L("Đã xóa tin nhắn cho mọi người.", "Message deleted for everyone."));
        });
}

void ZaloClient::deleteMessagesForMe(const QStringList& msgIds) {
    for (const QString& id : msgIds) deleteMessageForMe(id);
}

QString ZaloClient::copyMessages(const QStringList& msgIds) {
    const QString convId = m_currentConvId;
    QStringList lines;
    for (const auto& m : m_messageModel->threadOf(convId)) {
        if (!msgIds.contains(m.id) || !(Models::MessageModel::actionsFor(m) & Models::MessageModel::ActionCopy)) continue;
        const QString text = m.text.trimmed();
        if (text.isEmpty()) continue;
        const QString sender = resolvedSenderName(m);
        lines << (currentConversationIsGroup() && !sender.isEmpty() ? sender + QStringLiteral(": ") + text : text);
    }
    const QString joined = lines.join(QLatin1Char('\n'));
    if (!joined.isEmpty()) copyText(joined);
    return joined;
}

void ZaloClient::openForwardModalMulti(const QStringList& msgIds) {
    QStringList ordered;
    int skipped = 0;
    for (const auto& m : m_messageModel->threadOf(m_currentConvId)) {
        if (!msgIds.contains(m.id)) continue;
        if (Models::MessageModel::actionsFor(m) & Models::MessageModel::ActionForward) ordered << m.id;
        else ++skipped;
    }
    if (ordered.isEmpty()) {
        if (skipped > 0) emit notice(L("Không thể chuyển tiếp các tin nhắn đã chọn", "The selected messages can't be forwarded"));
        return;
    }
    if (skipped > 0)
        emit notice(L("Bỏ qua %1 tin nhắn không thể chuyển tiếp", "Skipped %1 messages that can't be forwarded").arg(skipped));
    m_forwardMode = QStringLiteral("messages");
    m_forwardCardUid.clear();
    m_forwardSourceMsgIds = ordered;
    m_forwardSourceMsgId = ordered.first();
    m_forwardSourcePreview = L("%1 tin nhắn", "%1 messages").arg(ordered.size());
    m_showForwardModal = true;
    emit forwardModalChanged();
}

void ZaloClient::forwardMessagesTo(const QString& targetThreadId) {
    const QStringList ids = m_forwardSourceMsgIds;
    if (targetThreadId.isEmpty() || ids.isEmpty()) return;
    auto index = std::make_shared<int>(0);
    auto step = std::make_shared<std::function<void()>>();
    QPointer<ZaloClient> guard(this);
    *step = [guard, ids, targetThreadId, index, step]() {
        if (!guard || *index >= ids.size()) return;
        const QString id = ids.at((*index)++);
        guard->sendForward(targetThreadId, id, false, [guard, step](bool) {
            if (guard) QTimer::singleShot(150, guard, [step]() { (*step)(); });
        });
    };
    (*step)();
}

void ZaloClient::setComposerUrgency(int urgency) {
    urgency = (urgency == 1 || urgency == 2) ? urgency : 0;
    if (m_composerUrgency == urgency) return;
    m_composerUrgency = urgency;
    emit composerUrgencyChanged();
}

void ZaloClient::deleteMessageForMe(const QString& msgId) {
    const QJsonObject raw = rawMessage(msgId);
    const QString convId = threadOfMessage(msgId);
    auto removeLocal = [this, convId, msgId]() {
        m_messageModel->removeMessage(convId, msgId);
        m_rawMessages.remove(msgId);
        m_messageThread.remove(msgId);
        m_reactions.remove(msgId);
        m_reactedIds.remove(msgId);
        if (m_offlineStore) m_offlineStore->deleteMessage(msgId);
        revalidateReplyTarget();
        refreshUnreadReactions();
    };
    if (raw.isEmpty() || !m_isLoggedIn) {
        removeLocal();
        return;
    }
    m_apiClient->session()->deleteMessage(convId, isGroupThread(convId), raw, true,
        [this, removeLocal](bool ok, const QJsonValue&, const QString& error, int code) {
            if (!ok) {
                emit notice(L("Không xóa được tin nhắn: ", "Couldn't delete the message: ") + friendlyError(error, code));
                return;
            }
            removeLocal();
        });
}

QStringList ZaloClient::searchConversationMessages(const QString& query) {
    QStringList ids;
    for (const QVariant& hit : searchConversationHits(query)) ids << hit.toMap().value(QStringLiteral("msgId")).toString();
    return ids;
}

QVariantList ZaloClient::searchConversationHits(const QString& query) {
    QVariantList out;
    const QString convId = m_currentConvId;
    if (convId.isEmpty() || query.trimmed().isEmpty()) return out;
    QVector<Offline::ZaloOfflineStore::SearchHit> hits;
    QSet<QString> seen;
    if (cacheUsable()) {
        for (const auto& hit : m_offlineStore->searchMessages(query, convId, 500)) {
            if (seen.contains(hit.msgId)) continue;
            seen.insert(hit.msgId);
            hits.append(hit);
        }
    }
    using Models::MessageModel;
    for (int row : m_messageModel->searchMessages(query)) {
        const QModelIndex idx = m_messageModel->index(row, 0);
        const QString id = m_messageModel->data(idx, MessageModel::IdRole).toString();
        if (id.isEmpty() || seen.contains(id)) continue;
        seen.insert(id);
        Offline::ZaloOfflineStore::SearchHit hit;
        hit.msgId = id;
        hit.convId = convId;
        hit.senderName = m_messageModel->data(idx, MessageModel::SenderNameRole).toString();
        hit.text = m_messageModel->data(idx, MessageModel::TextRole).toString();
        hit.ts = m_messageModel->data(idx, MessageModel::TimestampRole).toLongLong();
        hit.senderId = m_messageModel->data(idx, MessageModel::SenderIdRole).toString();
        hit.senderAvatar = m_messageModel->data(idx, MessageModel::SenderAvatarRole).toString();
        hit.isMine = m_messageModel->data(idx, MessageModel::IsMineRole).toBool();
        hits.append(hit);
    }
    std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) { return a.ts < b.ts; });
    out.reserve(hits.size());
    for (const auto& hit : hits) {
        QString name = hit.isMine ? L("Bạn", "You") : displayNameOf(hit.senderId);
        if (name.isEmpty()) name = hit.senderName;
        if (name.isEmpty()) name = m_currentConvName;
        QString avatar = hit.isMine ? m_userAvatar : m_users.value(hit.senderId).avatar;
        if (avatar.isEmpty()) avatar = hit.senderAvatar;
        out.append(QVariantMap{{"msgId", hit.msgId}, {"senderName", name}, {"avatar", avatar},
                               {"text", hit.text}, {"ts", hit.ts}});
    }
    return out;
}

ZaloClient::RevealResult ZaloClient::revealMessageResult(const QString& msgId) {
    if (msgId.isEmpty()) return RevealResult::Missing;
    if (m_messageModel->rowOfMessage(msgId) >= 0) return RevealResult::Shown;
    const QString convId = m_currentConvId;
    if (convId.isEmpty() || !cacheUsable()) return RevealResult::Missing;
    QString owner;
    const qint64 ts = m_offlineStore->messageTs(msgId, &owner);
    const qint64 oldest = m_messageModel->oldestTimestamp(convId);
    if (ts <= 0 || owner != convId || oldest <= 0 || ts >= oldest) return RevealResult::Missing;
    const int between = m_offlineStore->countMessagesBetween(convId, ts, oldest);
    if (between > kMaxRevealGap) return RevealResult::TooFar;
    QHash<QString, QJsonObject> raws;
    const auto rows = m_offlineStore->loadMessages(convId, &raws, between + 20, oldest,
                                                   oldestCacheRowid(convId, oldest));
    mergeCacheRows(convId, rows, raws);
    return m_messageModel->rowOfMessage(msgId) >= 0 ? RevealResult::Shown : RevealResult::Missing;
}

bool ZaloClient::revealMessage(const QString& msgId) {
    const RevealResult result = revealMessageResult(msgId);
    if (result == RevealResult::TooFar) emit notice(revealTooFarText());
    return result == RevealResult::Shown;
}

QString ZaloClient::revealTooFarText() const {
    return L("Tin nhắn này nằm quá xa trong lịch sử. Hãy cuộn lên để xem dần.",
             "This message is too far back in the history. Scroll up to reach it.");
}

QString ZaloClient::quoteFallbackId(const QString& replyId, const QString& quoteId) const {
    const QJsonObject quote = rawMessage(replyId).value(QStringLiteral("quote")).toObject();
    for (const char* key : {"cliMsgId", "globalMsgId", "msgId"}) {
        const QString id = idOf(quote.value(QLatin1String(key)));
        if (!id.isEmpty() && id != QLatin1String("0") && id != quoteId) return id;
    }
    return {};
}

void ZaloClient::openSearchResult(const QString& id, const QString& name, const QString& avatar, bool isGroup) {
    if (id.isEmpty()) return;
    if (!m_conversationModel->contains(id)) {
        ensureConversation(id, isGroup);
        m_conversationModel->updateProfile(id, name, avatar);
    }
    setCurrentNavigationTab("messages");
    selectConversation(id, name, avatar);
}

void ZaloClient::openMessageFromSearch(const QString& convId, const QString& msgId) {
    if (convId.isEmpty()) return;
    if (needsHiddenPin(convId)) {
        requestHiddenFlow(QStringLiteral("open"), convId, false);
        return;
    }
    if (convId != m_currentConvId) {
        const Models::ConversationItem conv = m_conversationModel->conversation(convId);
        selectConversation(convId, conv.name, conv.avatarUrl);
    }
    const RevealResult result = revealMessageResult(msgId);
    if (result == RevealResult::Shown) emit revealRequested(msgId);
    else if (result == RevealResult::TooFar) emit notice(revealTooFarText());
    else emit notice(L("Không mở được tin nhắn này trong lịch sử đã lưu", "Couldn't open this message in the stored history"));
}

void ZaloClient::markMediaBroken(const QString& url) {
    if (url.isEmpty() || m_brokenMedia.contains(url)) return;
    if (m_brokenMedia.size() >= kMaxTrackedIds) m_brokenMedia.erase(m_brokenMedia.begin());
    m_brokenMedia.insert(url);
    ++m_brokenMediaRevision;
    emit brokenMediaChanged();
}

void ZaloClient::retryMedia(const QString& url) {
    if (!m_brokenMedia.remove(url)) return;
    ++m_brokenMediaRevision;
    emit brokenMediaChanged();
}

void ZaloClient::copyText(const QString& text) {
    QString clean = text;
    clean.replace(QChar::ParagraphSeparator, u'\n');
    clean.replace(QChar::LineSeparator, u'\n');
    clean.replace(QChar::Nbsp, u' ');
    clean.remove(QChar::ObjectReplacementCharacter);
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(clean);
}

void ZaloClient::notifyTyping() {
    if (!m_isLoggedIn || m_blockTyping || m_currentConvId.isEmpty() || m_currentConvId == myCloudId()) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastTypingSent < 4000) return;
    m_lastTypingSent = now;
    m_apiClient->session()->sendTyping(m_currentConvId, currentConversationIsGroup(),
                                       [](bool, const QJsonValue&, const QString&, int) {});
}

void ZaloClient::handleTyping(const QString& threadId, const QString& userId, bool isGroup, const QString& platform) {
    if (userId == m_myUid || threadId.isEmpty()) return;
    m_typingUntil[threadId] = QDateTime::currentMSecsSinceEpoch() + 6000;
    if (isGroup && !userId.isEmpty()) m_typingUser[threadId] = userId;
    else m_typingUser.remove(threadId);
    m_conversationModel->setTyping(threadId, true);
    if (!m_typingTimer->isActive()) m_typingTimer->start();

    // A typing frame proves the sender is online and tells us their platform.
    // This is the reliable presence source: the old friend/onlines endpoint is
    // gone, but Zalo still tags desktop typing with isPC=1.
    if (!userId.isEmpty() && !m_hiddenPresenceIds.contains(userId)) {
        if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
            fprintf(stderr, "[presence] mark typing uid=%s platform=%s\n", qPrintable(userId), qPrintable(platform));
        const bool newOnline = !m_onlineIds.contains(userId);
        const bool newPlatform = m_onlinePlatforms.value(userId) != platform;
        m_onlineIds.insert(userId);
        m_onlinePlatforms.insert(userId, platform);
        if (newOnline || newPlatform) {
            ++m_presenceRevision;
            m_groupMembersCache.clear();
            m_conversationModel->setOnlineIds(m_onlineIds);
            m_contactModel->setOnlineIds(m_onlineIds);
            emit presenceChanged();
            emit groupMembersChanged(m_currentConvId);
            emit conversationStatusChanged();
            // Respect "hide active status": if the user hid it, drop the badge.
            m_apiClient->session()->fetchLastOnline(userId, [this, userId](bool ok, const QJsonValue& data, const QString&, int) {
                if (!ok) return;
                const QJsonObject obj = data.toObject();
                if (obj.value(QStringLiteral("settings")).toObject().value(QStringLiteral("show_online_status")).toBool(true))
                    return;
                m_hiddenPresenceIds.insert(userId);
                m_onlineIds.remove(userId);
                m_onlinePlatforms.remove(userId);
                ++m_presenceRevision;
                m_groupMembersCache.clear();
                m_conversationModel->setOnlineIds(m_onlineIds);
                m_contactModel->setOnlineIds(m_onlineIds);
                emit presenceChanged();
                emit groupMembersChanged(m_currentConvId);
                emit conversationStatusChanged();
            });
        }
    }
    if (threadId == m_currentConvId) emit conversationStatusChanged();
}

void ZaloClient::handleDeliveredReceipt(const QString& threadId, const QString& msgId, bool isGroup) {
    Q_UNUSED(isGroup);
    if (threadId.isEmpty() || msgId.isEmpty()) return;
    m_messageModel->markDeliveredUpTo(threadId, msgId);
}

void ZaloClient::handleDeliveredTsReceipt(const QString& threadId, qint64 ts, bool isGroup) {
    if (threadId.isEmpty() || ts <= 0) return;
    QString msgId = m_messageModel->latestOwnMessageIdAtOrBefore(threadId, ts);
    if (msgId.isEmpty() && cacheUsable()) {
        msgId = m_offlineStore->latestOwnMessageIdAtOrBefore(threadId, ts);
    }
    if (!msgId.isEmpty()) handleDeliveredReceipt(threadId, msgId, isGroup);
}

void ZaloClient::handleSeen(const QString& threadId, const QString& msgId, const QString& userId, bool isGroup) {
    if (m_offlineStore && !m_seenBatchOpen) {
        m_seenBatchOpen = m_offlineStore->beginBatch();
        if (m_seenBatchOpen) {
            QTimer::singleShot(0, this, [this]() {
                if (m_offlineStore && m_seenBatchOpen) m_offlineStore->endBatch();
                m_seenBatchOpen = false;
            });
        }
    }
    if (userId == m_myUid) {
        if (isGroup && !threadId.isEmpty() && !msgId.isEmpty())
            applyReadPoints({QJsonObject{{"idTo", threadId}, {"lastMsgId", msgId}, {"isGroup", 1}}});
        return;
    }
    if (isGroup && !userId.isEmpty()) {
        m_messageModel->recordGroupSeen(threadId, msgId, userId);
        if (m_offlineStore) m_offlineStore->recordGroupSeen(msgId, userId);
    } else {
        m_messageModel->markSeenUpTo(threadId, msgId);
    }
}

void ZaloClient::sendSeenForCurrent() {
    if (m_currentConvId.isEmpty()) return;
    sendSeenFor(m_currentConvId, currentConversationIsGroup());
}

void ZaloClient::sendSeenFor(const QString& convId, bool isGroup) {
    sendSeenFor(convId, isGroup, m_messageModel->threadOf(convId), m_rawMessages);
}

void ZaloClient::sendSeenFor(const QString& convId, bool isGroup, const QVector<Models::MessageItem>& rows,
                             const QHash<QString, QJsonObject>& raws) {
    if (!m_isLoggedIn || m_blockSeen || convId.isEmpty()) return;
    if (m_seenSent.size() > 5000) m_seenSent.clear();
    QJsonArray unseen;
    QStringList batchIds;
    for (auto it = rows.crbegin(); it != rows.crend(); ++it) {
        if (unseen.size() >= 50) break;
        if (it->isMine || it->isRecalled || m_seenSent.contains(it->id) || m_seenInFlight.contains(it->id)) continue;
        if (it->senderId == QLatin1String("0") || it->senderId == m_myUid) continue;
        bool ok = false;
        const qulonglong idNum = it->id.toULongLong(&ok);
        if (!ok || idNum == 0) continue;
        if (!raws.isEmpty()) {
            const QJsonObject raw = raws.value(it->id);
            if (!raw.isEmpty()) {
                unseen.append(raw);
                batchIds.append(it->id);
                m_seenInFlight.insert(it->id);
                continue;
            }
        }
        QJsonObject item{
            {"cliMsgId", it->cliMsgId.isEmpty() ? it->id : it->cliMsgId},
            {"msgId", it->id},
            {"uidFrom", it->senderId.isEmpty() ? convId : it->senderId},
            {"idTo", isGroup ? convId : QStringLiteral("0")},
            {"msgType", it->messageType.isEmpty() ? QStringLiteral("webchat") : it->messageType},
            {"st", 0},
            {"at", 0},
            {"cmd", 510},
            {"ts", it->ts}
        };
        unseen.append(item);
        batchIds.append(it->id);
        m_seenInFlight.insert(it->id);
    }
    if (unseen.isEmpty()) return;
    QPointer<ZaloClient> self(this);
    const QString owner = m_myUid;
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->sendSeen(convId, isGroup, unseen,
        [self, owner, gen, batchIds](bool ok, const QJsonValue&, const QString&, int) {
            if (!self || owner != self->m_myUid || gen != self->m_accountLoadGen) return;
            for (const QString& id : batchIds) {
                self->m_seenInFlight.remove(id);
                if (ok) self->m_seenSent.insert(id);
            }
        });
}

void ZaloClient::refreshPresence() {
    if (!m_isLoggedIn || !m_windowVisible) return;
    m_apiClient->session()->fetchFriendOnlines([this](bool ok, const QJsonValue& data, const QString& err, int code) {
        if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG")) {
            fprintf(stderr, "[presence] callback ok=%d visible=%d err=%s code=%d raw=%s\n", ok ? 1 : 0,
                    m_windowVisible ? 1 : 0, qPrintable(err), code,
                    qPrintable(QJsonDocument(data.toObject()).toJson(QJsonDocument::Compact).left(2000)));
        }
        if (!ok || !m_windowVisible) {
            if (m_windowVisible) {
                QStringList ids;
                if (currentConversationIsGroup()) {
                    for (const QVariant& v : groupMembers(m_currentConvId))
                        ids.append(v.toMap().value(QStringLiteral("id")).toString());
                }
                ids.append(m_users.keys());
                probePresence(ids);
            }
            return;
        }
        QSet<QString> online;
        QSet<QString> hidden;
        QHash<QString, QString> platforms;
        const QJsonArray onlineArray = data.toObject().value("onlines").toArray();
        for (const QJsonValue& v : onlineArray) {
            const PresenceEntry entry = parsePresenceEntry(v.toObject());
            if (entry.uid.isEmpty()) continue;
            if (entry.hidden) {
                hidden.insert(entry.uid);
                continue;
            }
            if (entry.online) {
                online.insert(entry.uid);
                if (!entry.platform.isEmpty()) platforms.insert(entry.uid, entry.platform);
            }
        }
        const bool changed = m_onlineIds != online || m_onlinePlatforms != platforms || m_hiddenPresenceIds != hidden;
        if (changed) {
            m_onlineIds = online;
            m_onlinePlatforms = platforms;
            m_hiddenPresenceIds = hidden;
            ++m_presenceRevision;
            m_groupMembersCache.clear();
            emit presenceChanged();
            emit groupMembersChanged(m_currentConvId);
            m_conversationModel->setOnlineIds(online);
            m_contactModel->setOnlineIds(online);
            emit conversationStatusChanged();
        }

        if (!m_currentConvId.isEmpty() && !currentConversationIsGroup() && !m_onlineIds.contains(m_currentConvId)) {
            m_apiClient->session()->fetchLastOnline(m_currentConvId, [this, convId = m_currentConvId](bool ok2, const QJsonValue& data2, const QString&, int) {
                if (!ok2 || convId != m_currentConvId) return;
                const QJsonObject obj = data2.toObject();
                if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
                    fprintf(stderr, "[presence] lastOnline uid=%s json=%s\n", qPrintable(convId),
                            qPrintable(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
                if (!obj.value("settings").toObject().value("show_online_status").toBool(true)) {
                    // Hidden activity status: never show this person as online.
                    m_hiddenPresenceIds.insert(convId);
                    m_presenceKnownIds.remove(convId);
                    m_onlineIds.remove(convId);
                    m_onlinePlatforms.remove(convId);
                    m_conversationModel->setOnlineIds(m_onlineIds);
                    m_contactModel->setOnlineIds(m_onlineIds);
                    ++m_presenceRevision;
                    emit presenceChanged();
                    emit groupMembersChanged(m_currentConvId);
                    emit conversationStatusChanged();
                    return;
                }
                qint64 ts = obj.value("lastOnline").toVariant().toLongLong();
                if (ts > 0 && ts < 10000000000LL) ts *= 1000;
                const qint64 nextLast = ts > 0 && ts < kMinPlausibleEpochMs ? -1 : ts;
                if (m_currentLastOnline != nextLast) {
                    m_currentLastOnline = nextLast;
                    emit conversationStatusChanged();
                }
            });
        }

        // The old friend/onlines endpoint is gone; probe lastOnline for the
        // people we actually see so green presence dots still work.
        QStringList ids;
        if (currentConversationIsGroup()) {
            for (const QVariant& v : groupMembers(m_currentConvId))
                ids.append(v.toMap().value(QStringLiteral("id")).toString());
        }
        ids.append(m_users.keys());
        probePresence(ids);
    });
}

void ZaloClient::loadLabels() {
    m_labelManager->reload();
}

void ZaloClient::loadHiddenConversations() {
    if (!m_isLoggedIn) return;
    m_apiClient->session()->fetchHiddenConversations([this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        const QJsonObject obj = data.toObject();
        QSet<QString> ids;
        for (const QJsonValue& v : obj.value("threads").toArray()) {
            const QString id = idOf(v.toObject().value("thread_id"));
            if (!id.isEmpty()) ids.insert(id);
        }
        const QString pin = obj.value("pin").toString().trimmed().toLower();
        if (pin != m_hiddenPinHash) {
            m_hiddenPinHash = pin;
            emit hiddenPinChanged();
        }
        applyHiddenSet(ids);
        if (m_hiddenRefreshTimer) m_hiddenRefreshTimer->start();
    });
}

void ZaloClient::applyHiddenSet(const QSet<QString>& ids) {
    m_hiddenThreads = ids;
    m_conversationModel->setHiddenThreads(m_hiddenThreads);
    m_draftAndReplyLaterStore->dropHiddenThreads(m_hiddenThreads);
    emit conversationFlagsChanged();
}

void ZaloClient::dropHiddenConversationsLocally(const QSet<QString>& ids) {
    for (const QString& id : ids) {
        if (id == m_currentConvId) openWelcomeScreen();
        m_conversationModel->removeConversation(id);
        if (m_offlineStore) m_offlineStore->deleteConversation(id);
    }
}

void ZaloClient::markHiddenUnread(qint64 ts) {
    if (m_hiddenUnread || (ts > 0 && ts <= m_hiddenDismissedAt)) return;
    m_hiddenUnread = true;
    emit hiddenUnreadChanged();
}

void ZaloClient::dismissHiddenUnread() {
    m_hiddenDismissedAt = QDateTime::currentMSecsSinceEpoch();
    QSettings settings;
    settings.setValue("settings/hiddenUnreadDismissedAt", m_hiddenDismissedAt);
    if (!m_hiddenUnread) return;
    m_hiddenUnread = false;
    emit hiddenUnreadChanged();
}

QString ZaloClient::hiddenPinDigest(const QString& pin) {
    return QString::fromLatin1(QCryptographicHash::hash(pin.toUtf8(), QCryptographicHash::Md5).toHex());
}

bool ZaloClient::verifyHiddenPin(const QString& pin) const {
    static const QRegularExpression fourDigits(QStringLiteral("^\\d{4}$"));
    if (m_hiddenPinHash.isEmpty() || !fourDigits.match(pin).hasMatch()) return false;
    return hiddenPinDigest(pin) == m_hiddenPinHash;
}

void ZaloClient::setHiddenPin(const QString& pin, const QString& thenHideId) {
    static const QRegularExpression fourDigits(QStringLiteral("^\\d{4}$"));
    if (!m_isLoggedIn || !fourDigits.match(pin).hasMatch()) {
        emit hiddenOpFinished(QStringLiteral("pin"), false);
        return;
    }
    const QString digest = hiddenPinDigest(pin);
    m_apiClient->session()->updateHiddenConversPin(digest, [this, digest, thenHideId](bool ok, const QJsonValue&,
                                                                                      const QString& error, int code) {
        if (!ok) {
            emit notice(code < 0 && error != QLatin1String("decrypt_failed")
                            ? L("Không có kết nối. Vui lòng thử lại sau", "No connection. Please try again later")
                            : L("Có lỗi trong quá trình thay đổi mã PIN. Vui lòng thử lại (%1)",
                                "Couldn't change the PIN. Please try again (%1)").arg(code));
            emit hiddenOpFinished(QStringLiteral("pin"), false);
            return;
        }
        m_hiddenPinHash = digest;
        emit hiddenPinChanged();
        emit hiddenOpFinished(QStringLiteral("pin"), true);
        if (!thenHideId.isEmpty()) hideConversation(thenHideId, true);
    });
}

void ZaloClient::resetHiddenPin() {
    if (!m_isLoggedIn) {
        emit hiddenOpFinished(QStringLiteral("reset"), false);
        return;
    }
    m_apiClient->session()->resetHiddenConversPin([this](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) {
            emit notice(L("Không thể xóa mã PIN: ", "Couldn't remove the PIN: ") + friendlyError(error, code));
            emit hiddenOpFinished(QStringLiteral("reset"), false);
            return;
        }
        const QSet<QString> dropped = m_hiddenThreads;
        m_hiddenPinHash.clear();
        emit hiddenPinChanged();
        dropHiddenConversationsLocally(dropped);
        applyHiddenSet({});
        emit notice(L("Đã xóa thành công mã PIN và các trò chuyện ẩn", "The PIN and the hidden conversations were removed"));
        emit hiddenOpFinished(QStringLiteral("reset"), true);
    });
}

bool ZaloClient::canHideConversation(const QString& id) const {
    return !id.isEmpty() && !m_officialIds.contains(id) && !m_hiddenThreads.contains(id);
}

bool ZaloClient::needsHiddenPin(const QString& id) const {
    return m_hiddenThreads.contains(id) && id != m_currentConvId && id != m_hiddenUnlockedId;
}

void ZaloClient::openHiddenConversation(const QString& id, const QString& msgId) {
    if (id.isEmpty()) return;
    m_hiddenUnlockedId = id;
    if (!msgId.isEmpty()) {
        openMessageFromSearch(id, msgId);
        return;
    }
    const Models::ConversationItem conv = m_conversationModel->conversation(id);
    QString name = conv.name;
    if (name.isEmpty()) name = isGroupThread(id) ? m_groups.value(id).name : displayNameOf(id);
    selectConversation(id, name, conv.avatarUrl);
}

void ZaloClient::requestHiddenFlow(const QString& flow, const QString& id, bool bypass) {
    QString name;
    if (!id.isEmpty()) {
        name = m_conversationModel->conversation(id).name;
        if (name.isEmpty()) name = isGroupThread(id) ? m_groups.value(id).name : displayNameOf(id);
    }
    emit hiddenFlowRequested(flow, id, name, bypass);
}

void ZaloClient::loadArchivedChats() {
    if (!m_isLoggedIn) return;
    m_apiClient->session()->fetchArchivedChats([this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        m_archivedThreads.clear();
        for (const QJsonValue& v : data.toObject().value("items").toArray()) {
            const QJsonObject o = v.toObject();
            QString id = idOf(o.value("id"));
            if (id.isEmpty()) id = idOf(o.value("conversationId"));
            if (id.isEmpty()) id = idOf(o.value("threadId"));
            if (id.isEmpty() && v.isString()) id = v.toString();
            if (!id.isEmpty()) m_archivedThreads.insert(id);
        }
        m_conversationModel->setArchivedThreads(m_archivedThreads);
        emit conversationFlagsChanged();
    });
}

void ZaloClient::loadAutoDeleteSettings() {
    if (!m_isLoggedIn) return;
    m_apiClient->session()->fetchAutoDeleteChats([this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        m_autoDeleteTtl.clear();
        for (const QJsonValue& v : data.toObject().value("convers").toArray()) {
            const QJsonObject o = v.toObject();
            const QString id = idOf(o.value("destId"));
            const qint64 ttl = o.value("ttl").toVariant().toLongLong();
            if (!id.isEmpty() && ttl > 0) m_autoDeleteTtl.insert(id, ttl);
        }
        emit conversationFlagsChanged();
    });
}

void ZaloClient::hideConversation(const QString& id, bool hide) {
    const QString op = hide ? QStringLiteral("hide") : QStringLiteral("unhide");
    if (id.isEmpty() || !m_isLoggedIn || (hide && m_officialIds.contains(id))) {
        emit hiddenOpFinished(op, false);
        return;
    }
    m_apiClient->session()->setHiddenConversation(id, isGroupThread(id), hide,
                                                  [this, id, hide, op](bool ok, const QJsonValue&, const QString&, int) {
        if (!ok) {
            emit hiddenOpFinished(op, false);
            return;
        }
        QSet<QString> next = m_hiddenThreads;
        if (hide) {
            next.insert(id);
            if (id == m_currentConvId) m_hiddenUnlockedId = id;
        } else {
            next.remove(id);
        }
        applyHiddenSet(next);
        emit hiddenOpFinished(op, true);
    });
}

void ZaloClient::archiveConversation(const QString& id, bool archive) {
    if (id.isEmpty()) return;
    const bool wasArchived = m_archivedThreads.contains(id);
    if (wasArchived == archive) return;
    const quint64 opGen = ++m_archiveOpGen[id];
    if (archive) m_archivedThreads.insert(id);
    else m_archivedThreads.remove(id);
    m_conversationModel->setArchivedThreads(m_archivedThreads);
    emit conversationFlagsChanged();
    QPointer<ZaloClient> self(this);
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->setArchivedChat(id, isGroupThread(id), archive,
                                            [self, id, wasArchived, opGen, gen](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!self || gen != self->m_accountLoadGen) return;
        if (ok || self->m_archiveOpGen.value(id) != opGen) return;
        if (wasArchived) self->m_archivedThreads.insert(id);
        else self->m_archivedThreads.remove(id);
        self->m_conversationModel->setArchivedThreads(self->m_archivedThreads);
        emit self->conversationFlagsChanged();
        emit self->notice(self->L("Không thể lưu trữ hội thoại: ", "Couldn't archive the conversation: ") + self->friendlyError(error, code));
    });
}

void ZaloClient::setConversationAutoDelete(const QString& id, qint64 ttl) {
    if (id.isEmpty()) return;
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->setAutoDeleteChat(id, isGroupThread(id), ttl,
                                             [this, id, ttl, gen](bool ok, const QJsonValue&, const QString& error, int code) {
        if (gen != m_accountLoadGen) return;
        if (!ok) {
            emit notice(L("Không thể đặt tin tự xóa: ", "Couldn't set disappearing messages: ") + friendlyError(error, code));
            return;
        }
        if (ttl > 0) m_autoDeleteTtl.insert(id, ttl);
        else m_autoDeleteTtl.remove(id);
        emit conversationFlagsChanged();
    });
}

void ZaloClient::refreshFriendRequests() {
    if (!m_isLoggedIn) return;
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->fetchFriendRecommendations([this, gen](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok || gen != m_accountLoadGen || !m_isLoggedIn) return;
        m_friendRequests.clear();
        QSet<QString> currentIds;
        for (const QJsonValue& v : data.toObject().value("recommItems").toArray()) {
            const QJsonObject info = v.toObject().value("dataInfo").toObject();
            if (info.value("recommType").toInt() != 2) continue;
            Models::ContactItem c;
            c.id = idOf(info.value("userId"));
            c.name = pickName(info);
            c.avatarUrl = info.value("avatar").toString();
            c.category = "invites";
            c.subtitle = info.value("recommInfo").toObject().value("message").toString();
            m_friendRequests.append(c);
            m_users[c.id] = {c.name, c.avatarUrl, 0};
            if (!c.id.isEmpty()) currentIds.insert(c.id);
        }
        if (!m_friendRequestsSeeded) {
            for (const auto& c : std::as_const(m_friendRequests)) {
                if (c.id.isEmpty()) continue;
                if (m_pendingFriendRequestNotifyUids.remove(c.id)) {
                    notifyIncomingFriendRequest(c.id, c.name, c.avatarUrl, c.subtitle);
                } else {
                    m_knownFriendRequestIds.insert(c.id);
                }
            }
            m_friendRequestsSeeded = true;
        } else {
            for (auto it = m_knownFriendRequestIds.begin(); it != m_knownFriendRequestIds.end();) {
                if (!currentIds.contains(*it)) it = m_knownFriendRequestIds.erase(it);
                else ++it;
            }
            for (const auto& c : std::as_const(m_friendRequests)) {
                if (c.id.isEmpty()) continue;
                m_pendingFriendRequestNotifyUids.remove(c.id);
                if (!m_knownFriendRequestIds.contains(c.id)) {
                    notifyIncomingFriendRequest(c.id, c.name, c.avatarUrl, c.subtitle);
                }
            }
        }
        m_pendingFriendRequestNotifyUids.clear();
        loadSeenFriendRequests();
        bool pruned = false;
        for (auto it = m_seenFriendRequestIds.begin(); it != m_seenFriendRequestIds.end();) {
            if (!currentIds.contains(*it)) {
                it = m_seenFriendRequestIds.erase(it);
                pruned = true;
            } else {
                ++it;
            }
        }
        if (pruned) saveSeenFriendRequests();
        recomputeUnreadFriendRequests();
        rebuildContacts();
    });
}

void ZaloClient::loadSeenFriendRequests() {
    if (m_seenFriendRequestsLoaded) return;
    const QString uid = !m_cachedUid.isEmpty() ? m_cachedUid
        : (m_apiClient && m_apiClient->session() ? m_apiClient->session()->uid() : QString());
    if (uid.isEmpty()) return;
    m_seenFriendRequestsLoaded = true;
    QSettings settings;
    const QStringList list = settings.value(QStringLiteral("friendRequests/seen/") + uid).toStringList();
    m_seenFriendRequestIds = QSet<QString>(list.cbegin(), list.cend());
}

void ZaloClient::saveSeenFriendRequests() const {
    const QString uid = !m_cachedUid.isEmpty() ? m_cachedUid
        : (m_apiClient && m_apiClient->session() ? m_apiClient->session()->uid() : QString());
    if (uid.isEmpty()) return;
    QStringList list(m_seenFriendRequestIds.cbegin(), m_seenFriendRequestIds.cend());
    list.sort();
    QSettings settings;
    settings.setValue(QStringLiteral("friendRequests/seen/") + uid, list);
}

void ZaloClient::recomputeUnreadFriendRequests() {
    loadSeenFriendRequests();
    const bool viewingInvites = m_currentNavigationTab == QLatin1String("contacts")
        && m_contactModel && m_contactModel->activeCategory() == QLatin1String("invites");
    if (viewingInvites) {
        bool added = false;
        for (const auto& c : std::as_const(m_friendRequests)) {
            if (!c.id.isEmpty() && !m_seenFriendRequestIds.contains(c.id)) {
                m_seenFriendRequestIds.insert(c.id);
                added = true;
            }
        }
        if (added) saveSeenFriendRequests();
    }
    int unseen = 0;
    for (const auto& c : std::as_const(m_friendRequests)) {
        if (!c.id.isEmpty() && !m_seenFriendRequestIds.contains(c.id)) ++unseen;
    }
    if (unseen != m_unreadFriendRequestCount) {
        m_unreadFriendRequestCount = unseen;
        emit unreadFriendRequestCountChanged();
    }
}

void ZaloClient::markFriendRequestsSeen() {
    loadSeenFriendRequests();
    bool added = false;
    for (const auto& c : std::as_const(m_friendRequests)) {
        if (!c.id.isEmpty() && !m_seenFriendRequestIds.contains(c.id)) {
            m_seenFriendRequestIds.insert(c.id);
            added = true;
        }
    }
    if (added) saveSeenFriendRequests();
    if (m_unreadFriendRequestCount != 0) {
        m_unreadFriendRequestCount = 0;
        emit unreadFriendRequestCountChanged();
    }
}

void ZaloClient::notifyIncomingFriendRequest(const QString& uid, const QString& name, const QString& avatar, const QString& message) {
    if (!m_isLoggedIn || uid.isEmpty()) return;
    if (m_knownFriendRequestIds.contains(uid)) return;
    m_knownFriendRequestIds.insert(uid);
    if (!m_notifyFriendRequests) return;

    const auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
    const bool focused = app && app->focusWindow();
    const bool callRinging = m_calls
        && (m_calls->phase() == QLatin1String("incoming") || m_calls->phase() == QLatin1String("outgoing"));
    if (m_notifySound && !focused && !callRinging && m_sound) {
        m_sound->play("notification", m_selectedNotiSound);
    }

    const bool hide = m_antiPeeking || (m_appLock && m_appLock->locked());
    QString sender = displayNameOf(uid);
    if (sender.isEmpty()) sender = name.simplified();
    const QString displaySender = hide ? L("Có lời mời kết bạn mới", "New friend request")
                                       : (sender.isEmpty() ? uid : sender);
    const QString trimmedMsg = message.simplified();
    const QString displayMsg = hide ? QString()
                                    : (trimmedMsg.isEmpty() ? L("Đã gửi lời mời kết bạn", "Sent you a friend request")
                                                            : trimmedMsg);

    if (m_notifications) {
        Platform::DesktopNotifications::Request request;
        request.title = hide ? QStringLiteral("Sen") : displaySender;
        request.body = hide ? L("Có lời mời kết bạn mới", "New friend request") : displayMsg;
        request.category = QStringLiteral("im.received");
        request.actions = {{QStringLiteral("default"), L("Xem lời mời", "View request")}};
        if (!hide) {
            request.actions.append({QStringLiteral("accept"), L("Chấp nhận", "Accept")});
        }
        m_notifications->show(QStringLiteral("friend_request:") + uid, request);
    }

    emit friendRequestArrived(uid, displaySender, hide ? QString() : avatar, displayMsg);
}

void ZaloClient::openFriendRequests() {
    setCurrentNavigationTab(QStringLiteral("contacts"));
    if (m_contactModel) m_contactModel->setCategoryFilter(QStringLiteral("invites"));
    markFriendRequestsSeen();
    refreshFriendRequests();
    emit friendRequestsOpened();
}

void ZaloClient::acceptFriendRequest(const QString& uid) {
    m_apiClient->session()->acceptFriendRequest(uid, [this, uid](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) {
            emit notice(L("Không đồng ý kết bạn được: ", "Couldn't accept the request: ") + friendlyError(error, code));
            return;
        }
        emit notice(L("Đã trở thành bạn bè.", "You are now friends."));
        if (m_notifications) m_notifications->close(QStringLiteral("friend_request:") + uid);
        m_knownFriendRequestIds.remove(uid);
        if (m_seenFriendRequestIds.remove(uid)) saveSeenFriendRequests();
        m_friendIds.insert(uid);
        m_friendRequests.erase(std::remove_if(m_friendRequests.begin(), m_friendRequests.end(),
                                              [&](const Models::ContactItem& c) { return c.id == uid; }),
                               m_friendRequests.end());
        recomputeUnreadFriendRequests();
        rebuildContacts();
    });
}

void ZaloClient::rejectFriendRequest(const QString& uid) {
    m_apiClient->session()->rejectFriendRequest(uid, [this, uid](bool ok, const QJsonValue&, const QString& error, int code) {
        if (!ok) {
            emit notice(L("Không từ chối được lời mời: ", "Couldn't decline the request: ") + friendlyError(error, code));
            return;
        }
        if (m_notifications) m_notifications->close(QStringLiteral("friend_request:") + uid);
        m_knownFriendRequestIds.remove(uid);
        if (m_seenFriendRequestIds.remove(uid)) saveSeenFriendRequests();
        m_friendRequests.erase(std::remove_if(m_friendRequests.begin(), m_friendRequests.end(),
                                              [&](const Models::ContactItem& c) { return c.id == uid; }),
                               m_friendRequests.end());
        recomputeUnreadFriendRequests();
        rebuildContacts();
    });
}

bool ZaloClient::isOfficialOrSystemAccount(const QString& id, const QString& name) const {
    if (id.isEmpty() || id.startsWith('g')) return false;
    if (m_officialIds.contains(id)) return true;
    const QString key = Models::foldForSearch(name.isEmpty() ? displayNameOf(id) : name).simplified();
    if (key.isEmpty()) return false;
    if (!m_friendIds.contains(id) && (key == QLatin1String("zalo") || key.startsWith(QLatin1String("zalo "))))
        return true;
    return key == QLatin1String("zbusiness") || key == QLatin1String("zcloud") || key == QLatin1String("zalopay")
        || key == QLatin1String("thoi tiet") || key.contains(QLatin1String("medlatec"));
}

bool ZaloClient::currentConversationIsCloud() const {
    if (m_currentConvId.isEmpty()) return false;
    if (m_currentConvId == myCloudId() || m_currentConvId == m_myUid) return true;
    const QString name = m_currentConvName.trimmed();
    if (name.compare(QLatin1String("My Documents"), Qt::CaseInsensitive) == 0 ||
        name.compare(QLatin1String("Cloud của tôi"), Qt::CaseInsensitive) == 0 ||
        name.compare(QLatin1String("Truyền File"), Qt::CaseInsensitive) == 0) {
        return true;
    }
    return false;
}

bool ZaloClient::currentConversationIsOfficial() const {
    const QString name = m_currentConvName.isEmpty() && !m_currentConvId.isEmpty()
                             ? m_conversationModel->conversation(m_currentConvId).name
                             : m_currentConvName;
    return isOfficialOrSystemAccount(m_currentConvId, name);
}

bool ZaloClient::currentConversationCanCall() const {
    if (m_currentConvId.isEmpty()) return false;
    if (currentConversationIsCloud() || currentConversationIsOfficial()) return false;
    if (currentConversationBlocked() || m_inactiveIds.contains(m_currentConvId)) return false;
    return true;
}

bool ZaloClient::currentConversationCanCreateGroup() const {
    if (m_currentConvId.isEmpty()) return false;
    if (currentConversationIsCloud() || currentConversationIsOfficial()) return false;
    return true;
}

bool ZaloClient::currentConversationCanShareContact() const {
    if (m_currentConvId.isEmpty() || currentConversationIsGroup()) return false;
    if (currentConversationIsCloud() || currentConversationIsOfficial()) return false;
    return true;
}

bool ZaloClient::isUserOnline(const QString& uid) const {
    return !uid.isEmpty() && !m_hiddenPresenceIds.contains(uid) && m_onlineIds.contains(uid);
}

QString ZaloClient::onlinePlatform(const QString& uid) const {
    if (!isUserOnline(uid)) return QString();
    return m_onlinePlatforms.value(uid);
}

bool ZaloClient::isUserInactive(const QString& uid) const {
    return !uid.isEmpty() && !m_hiddenPresenceIds.contains(uid)
           && m_presenceKnownIds.contains(uid) && !m_onlineIds.contains(uid);
}

void ZaloClient::probePresence(const QStringList& ids) {
    if (!m_isLoggedIn) return;
    QSet<QString> seen;
    int count = 0;
    for (const QString& id : ids) {
        if (id.isEmpty() || id == m_myUid || seen.contains(id) || id == myCloudId()) continue;
        if (m_officialIds.contains(id) || m_inactiveIds.contains(id) || m_hiddenPresenceIds.contains(id)) continue;
        seen.insert(id);
        if (++count > 60) break;
        QTimer::singleShot(count * 120, this, [this, id]() {
            if (!m_isLoggedIn || m_hiddenPresenceIds.contains(id)) return;
            m_apiClient->session()->fetchLastOnline(id, [this, id](bool ok, const QJsonValue& data, const QString& err, int code) {
                if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
                    fprintf(stderr, "[presence] probe uid=%s ok=%d code=%d err=%s raw=%s\n", qPrintable(id),
                            ok ? 1 : 0, code, qPrintable(err),
                            qPrintable(QJsonDocument(data.toObject()).toJson(QJsonDocument::Compact)));
                if (!ok || m_hiddenPresenceIds.contains(id)) return;
                const QJsonObject obj = data.toObject();
                if (!obj.value(QStringLiteral("settings")).toObject()
                           .value(QStringLiteral("show_online_status")).toBool(true)) {
                    m_hiddenPresenceIds.insert(id);
                    m_presenceKnownIds.remove(id);
                    m_onlineIds.remove(id);
                    m_onlinePlatforms.remove(id);
                    ++m_presenceRevision;
                    m_groupMembersCache.clear();
                    m_conversationModel->setOnlineIds(m_onlineIds);
                    m_contactModel->setOnlineIds(m_onlineIds);
                    emit presenceChanged();
                    emit groupMembersChanged(m_currentConvId);
                    emit conversationStatusChanged();
                    return;
                }
                qint64 ts = obj.value(QStringLiteral("lastOnline")).toVariant().toLongLong();
                if (ts > 0 && ts < 10000000000LL) ts *= 1000;
                const qint64 age = QDateTime::currentMSecsSinceEpoch() - ts;
                const bool wasKnown = m_presenceKnownIds.contains(id);
                if (!wasKnown) {
                    m_presenceKnownIds.insert(id);
                    ++m_presenceRevision;
                    emit presenceChanged();
                }
                // Old activity => inactive (gray dot).  Keep an existing online
                // mark from a fresh typing frame; it is more recent than this.
                if (ts < kMinPlausibleEpochMs || age < 0 || age > 120000) return;
                if (m_onlineIds.contains(id) && m_onlinePlatforms.value(id) == QString()) return;
                m_onlineIds.insert(id);
                if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
                    fprintf(stderr, "[presence] ONLINE uid=%s age=%lldms\n", qPrintable(id), (long long)age);
                if (!m_onlinePlatforms.contains(id)) m_onlinePlatforms.insert(id, QString());
                ++m_presenceRevision;
                m_groupMembersCache.clear();
                m_conversationModel->setOnlineIds(m_onlineIds);
                m_contactModel->setOnlineIds(m_onlineIds);
                emit presenceChanged();
                emit groupMembersChanged(m_currentConvId);
                emit conversationStatusChanged();
            });
        });
    }
}

bool ZaloClient::currentConversationIsOnline() const {
    if (m_currentConvId.isEmpty() || currentConversationIsGroup() || currentConversationIsCloud() || currentConversationIsOfficial()) return false;
    return m_onlineIds.contains(m_currentConvId);
}

bool ZaloClient::currentConversationIsTyping() const {
    if (m_currentConvId.isEmpty() || currentConversationIsCloud()) return false;
    return m_typingUntil.contains(m_currentConvId);
}

QString ZaloClient::currentConversationStatus() const {
    if (m_currentConvId.isEmpty() || currentConversationIsCloud()) return {};
    if (m_typingUntil.contains(m_currentConvId)) {
        if (currentConversationIsGroup() && m_typingUser.contains(m_currentConvId)) {
            const QString name = displayNameOf(m_typingUser.value(m_currentConvId));
            if (!name.isEmpty()) return L("%1 đang soạn tin...", "%1 is typing...").arg(name);
        }
        return L("Đang soạn tin...", "Typing...");
    }
    if (currentConversationIsGroup()) {
        const int members = currentConversationMemberCount();
        return members > 0 ? QString::number(members) + L(" thành viên", " members") : QString();
    }
    if (currentConversationIsOfficial()) return L("Tài khoản chính thức", "Official account");
    if (m_inactiveIds.contains(m_currentConvId)) return L("Tài khoản đã ngừng hoạt động", "Account no longer active");
    if (m_onlineIds.contains(m_currentConvId)) return L("Đang hoạt động", "Active now");
    if (m_currentLastOnline < 0) return {};
    if (m_currentLastOnline > 0) {
        qint64 lastMs = m_currentLastOnline;
        if (lastMs > 0 && lastMs < 10000000000LL) lastMs *= 1000;
        if (lastMs < kMinPlausibleEpochMs) return {};
        const qint64 diffMs = QDateTime::currentMSecsSinceEpoch() - lastMs;
        const qint64 minutes = diffMs / 60000;
        if (minutes < 1) return L("Vừa mới truy cập", "Just now");
        if (minutes < 60) return L("Truy cập %1 phút trước", "Last seen %1m ago").arg(qMax<qint64>(1, minutes));
        if (minutes < 24 * 60) return L("Truy cập %1 giờ trước", "Last seen %1h ago").arg(minutes / 60);
        const qint64 days = minutes / (24 * 60);
        if (days == 1) return L("Truy cập hôm qua", "Last seen yesterday");
        if (days < 7) return L("Truy cập %1 ngày trước", "Last seen %1d ago").arg(days);
        const QDateTime dt = QDateTime::fromMSecsSinceEpoch(lastMs);
        return L("Truy cập %1", "Last seen %1").arg(dt.toString("dd/MM/yyyy"));
    }
    return L("Truy cập gần đây", "Recently active");
}

bool ZaloClient::currentConversationHasPresence() const {
    if (m_currentConvId.isEmpty() || currentConversationIsGroup() || currentConversationIsCloud()) return false;
    if (currentConversationIsOfficial() || m_inactiveIds.contains(m_currentConvId)) return false;
    return m_currentLastOnline >= 0;
}

void ZaloClient::noticeCallUnavailable(const QString& reason) {
    const QString why = reason == QLatin1String("engine_missing")
        ? L("thiếu thành phần gọi đi kèm Sen (hãy cài lại Sen)",
            "a bundled component needed for calls is missing (reinstall Sen)")
        : L("không tạo được khóa truyền tin nội bộ cho cuộc gọi", "the local call transport key could not be created");
    emit notice(L("Chưa gọi được: ", "Calls unavailable: ") + why);
}

void ZaloClient::startVoiceCall() {
    if (m_currentConvId.isEmpty() || currentConversationIsGroup() || !currentConversationCanCall()) return;
    m_calls->refreshAvailability();
    if (!m_calls->isAvailable()) {
        noticeCallUnavailable(m_calls->unavailableReason());
        return;
    }
    m_calls->startVoiceCall(m_currentConvId, m_currentConvName, m_currentConvAvatar);
}

void ZaloClient::startVideoCall() {
    if (m_currentConvId.isEmpty() || currentConversationIsGroup() || !currentConversationCanCall()) return;
    m_calls->refreshAvailability();
    if (!m_calls->isAvailable()) {
        noticeCallUnavailable(m_calls->unavailableReason());
        return;
    }
    m_calls->startVideoCall(m_currentConvId, m_currentConvName, m_currentConvAvatar);
}

void ZaloClient::startGroupCall(bool isVideo) {
    if (m_currentConvId.isEmpty() || !currentConversationIsGroup()) return;
    m_calls->refreshAvailability();
    if (!m_calls->isAvailable()) {
        noticeCallUnavailable(m_calls->unavailableReason());
        return;
    }
    const QVariantList members = groupMembers(m_currentConvId);
    m_calls->startGroupCall(m_currentConvId, m_currentConvName, m_currentConvAvatar, members, isVideo);
}

void ZaloClient::setAppLanguage(const QString& lang) {
    if (m_appLanguage != lang && (lang == "vi" || lang == "en")) {
        m_appLanguage = lang;
        m_apiClient->setLanguage(lang);
        saveSession();
        emit appLanguageChanged();
        emit composerStateChanged();
        emit conversationStatusChanged();
    }
}

void ZaloClient::refreshGroupInvites() {
    if (!m_isLoggedIn || !m_apiClient->session()) return;
    m_apiClient->session()->fetchGroupInviteBoxList(0, 20, [this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        const QJsonArray arr = data.toObject().value("invitations").toArray();
        QVariantList out;
        for (const QJsonValue& v : arr) {
            const QJsonObject inv = v.toObject();
            const QJsonObject g = inv.value("groupInfo").toObject();
            const QJsonObject inviter = inv.value("inviterInfo").toObject();
            const QString gid = g.value("groupId").toString(inv.value("grid").toString());
            if (gid.isEmpty()) continue;
            out.append(QVariantMap{
                {"groupId", gid},
                {"name", g.value("name").toString(gid)},
                {"avatar", g.value("avt").toString()},
                {"memberCount", g.value("totalMember").toInt()},
                {"inviterName", pickName(inviter)},
                {"expiredTs", inv.value("expiredTs").toString()},
            });
        }
        m_groupInvites = out;
        emit groupInvitesChanged();
    });
}

void ZaloClient::joinGroupInvite(const QString& groupId) {
    if (!m_isLoggedIn || !m_apiClient->session() || groupId.isEmpty()) return;
    m_apiClient->session()->joinGroupInviteBox(groupId, [this, groupId](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!ok) {
            emit notice(L("Không thể tham gia nhóm: ", "Could not join group: ") + friendlyError(err, code));
            return;
        }
        for (int i = m_groupInvites.size() - 1; i >= 0; --i) {
            if (m_groupInvites.at(i).toMap().value("groupId").toString() == groupId) {
                m_groupInvites.removeAt(i);
            }
        }
        emit groupInvitesChanged();
        loadAccountData();
        emit notice(L("Đã tham gia nhóm", "Joined group"));
    });
}

void ZaloClient::deleteGroupInvite(const QString& groupId, bool blockFuture) {
    if (!m_isLoggedIn || !m_apiClient->session() || groupId.isEmpty()) return;
    m_apiClient->session()->deleteGroupInviteBox({groupId}, blockFuture, [this, groupId](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!ok) {
            emit notice(L("Không thể xóa lời mời nhóm: ", "Could not delete group invite: ") + friendlyError(err, code));
            return;
        }
        for (int i = m_groupInvites.size() - 1; i >= 0; --i) {
            if (m_groupInvites.at(i).toMap().value("groupId").toString() == groupId) {
                m_groupInvites.removeAt(i);
            }
        }
        emit groupInvitesChanged();
        emit notice(L("Đã xóa lời mời nhóm", "Group invite removed"));
    });
}

void ZaloClient::refreshFriendRecommendations() {
    if (!m_isLoggedIn || !m_apiClient->session()) return;
    m_apiClient->session()->fetchFriendRecommendations([this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        const QJsonArray arr = data.toObject().value("recommItems").toArray();
        QVariantList out;
        for (const QJsonValue& v : arr) {
            const QJsonObject item = v.toObject();
            const QJsonObject info = item.value("dataInfo").toObject();
            const QString uid = info.value("userId").toString();
            if (uid.isEmpty() || uid == m_myUid || m_friendIds.contains(uid)) continue;
            out.append(QVariantMap{
                {"id", uid},
                {"name", pickName(info)},
                {"avatar", info.value("avatar").toString()},
                {"message", item.value("recommInfo").toObject().value("message").toString()},
                {"isSent", info.value("isSeenFriendReq").toBool()},
            });
        }
        m_friendRecommendations = out;
        emit friendRecommendationsChanged();
    });
}

void ZaloClient::scanAndOpenUrl(const QString& url) {
    const QString trimmed = url.trimmed();
    if (trimmed.isEmpty()) return;
#ifdef SEN_TESTING
    if (m_scanUrlForTesting) {
        m_scanUrlForTesting(trimmed);
        return;
    }
#endif
    if (!m_isLoggedIn || !m_apiClient->session()) {
        openExternalUrl(trimmed);
        return;
    }
    auto settled = std::make_shared<bool>(false);
    QPointer<ZaloClient> self(this);
    QTimer::singleShot(kScanUrlWaitMs, this, [this, settled, trimmed]() {
        if (*settled) return;
        *settled = true;
        openExternalUrl(trimmed);
    });
    m_apiClient->session()->scanUrl(trimmed, [self, settled, trimmed](bool ok, const QJsonValue& data, const QString&, int) {
        if (!self || *settled) return;
        *settled = true;
        if (ok && data.isObject() && data.toObject().contains("isSafe") && !data.toObject().value("isSafe").toBool(true)) {
            emit self->notice(self->L("Cảnh báo: Zalo đánh dấu liên kết này có thể không an toàn.",
                                      "Warning: Zalo flagged this link as potentially unsafe."));
            return;
        }
        self->openExternalUrl(trimmed);
    });
}

void ZaloClient::reportAbuse(const QString& threadId, bool isGroup, int reason, const QString& content) {
    if (!m_isLoggedIn || !m_apiClient->session() || threadId.isEmpty()) return;
    m_apiClient->session()->sendReport(threadId, isGroup, reason, content,
        [this](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!ok) {
                emit notice(L("Gửi báo cáo thất bại: ", "Report failed: ") + friendlyError(err, code));
                return;
            }
            emit notice(L("Đã gửi báo cáo vi phạm", "Abuse report submitted"));
        });
}

void ZaloClient::upgradeGroupToCommunity(const QString& groupId) {
    if (!m_isLoggedIn || !m_apiClient->session() || groupId.isEmpty()) return;
    m_apiClient->session()->upgradeGroupToCommunity(groupId,
        [this, groupId](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!ok) {
                emit notice(L("Không thể nâng cấp lên Cộng đồng: ", "Could not upgrade to Community: ") + friendlyError(err, code));
                return;
            }
            loadGroupInfo({groupId});
            emit notice(L("Đã nâng cấp nhóm lên Cộng đồng", "Group upgraded to Community"));
        });
}

QString ZaloClient::bankShortNameForBin(int bin) {
    switch (bin) {
    case 970425: return QStringLiteral("ABBank");
    case 970416: return QStringLiteral("ACB");
    case 970405: return QStringLiteral("Agribank");
    case 970418: return QStringLiteral("BIDV");
    case 963666: return QStringLiteral("BNP Paribas HCM");
    case 963668: return QStringLiteral("BNP Paribas HN");
    case 970454: return QStringLiteral("BVBank");
    case 970409: return QStringLiteral("Bac A Bank");
    case 970438: return QStringLiteral("BaoViet Bank");
    case 546034: return QStringLiteral("CAKE");
    case 168999: return QStringLiteral("Cathay United");
    case 970444: return QStringLiteral("VCBNeo");
    case 422589: return QStringLiteral("CIMB");
    case 970446: return QStringLiteral("Co-opBank");
    case 796500: return QStringLiteral("DBS");
    case 970406: return QStringLiteral("DongA Bank");
    case 970431: return QStringLiteral("Eximbank");
    case 533948: return QStringLiteral("Citibank");
    case 970408: return QStringLiteral("GPBank");
    case 970437: return QStringLiteral("HDBank");
    case 458761: return QStringLiteral("HSBC");
    case 970442: return QStringLiteral("Hong Leong");
    case 970456: return QStringLiteral("IBK HCM");
    case 970455: return QStringLiteral("IBK HN");
    case 970434: return QStringLiteral("Indovina");
    case 668888: return QStringLiteral("KBank");
    case 970452: return QStringLiteral("KienlongBank");
    case 970463: return QStringLiteral("Kookmin HCM");
    case 970462: return QStringLiteral("Kookmin HN");
    case 963369: return QStringLiteral("Liobank");
    case 970449: return QStringLiteral("LPBank");
    case 970422: return QStringLiteral("MB Bank");
    case 970426: return QStringLiteral("MSB");
    case 971025: return QStringLiteral("MoMo");
    case 970419: return QStringLiteral("NCB");
    case 970428: return QStringLiteral("Nam A Bank");
    case 801011: return QStringLiteral("NongHyup");
    case 970448: return QStringLiteral("OCB");
    case 970414: return QStringLiteral("OceanBank");
    case 970430: return QStringLiteral("PGBank");
    case 970412: return QStringLiteral("PVcomBank");
    case 970439: return QStringLiteral("Public Bank");
    case 970429: return QStringLiteral("SCB");
    case 970443: return QStringLiteral("SHB");
    case 970403: return QStringLiteral("Sacombank");
    case 970400: return QStringLiteral("Saigonbank");
    case 970440: return QStringLiteral("SeABank");
    case 970424: return QStringLiteral("Shinhan Bank");
    case 970410: return QStringLiteral("Standard Chartered");
    case 963326: return QStringLiteral("TNEX");
    case 970423: return QStringLiteral("TPBank");
    case 970407: return QStringLiteral("Techcombank");
    case 963388: return QStringLiteral("Timo");
    case 546035: return QStringLiteral("UBank");
    case 970458: return QStringLiteral("UOB Vietnam");
    case 970441: return QStringLiteral("VIB");
    case 970432: return QStringLiteral("VPBank");
    case 970421: return QStringLiteral("VRB");
    case 970427: return QStringLiteral("VietABank");
    case 970433: return QStringLiteral("VietBank");
    case 970436: return QStringLiteral("Vietcombank");
    case 970415: return QStringLiteral("VietinBank");
    case 970457: return QStringLiteral("Woori Bank");
    default: return {};
    }
}

void ZaloClient::resolveZInstantBankCard(const QString& convId, const QString& msgId, const QString& dataUrl) {
    if (!m_isLoggedIn || convId.isEmpty() || msgId.isEmpty() || dataUrl.isEmpty()) return;
    const QUrl url = UrlPolicy::upgradeToHttps(QUrl(dataUrl.trimmed()));
    if (!UrlPolicy::isWebUrl(url) || url.scheme() != QLatin1String("https")) return;
    const QString key = convId + QLatin1Char(':') + msgId;
    if (m_bankCardFetching.contains(key)) return;
    dropOldestIfFull(m_bankCardFetching);
    m_bankCardFetching.insert(key);
    QPointer<ZaloClient> guard(this);
    fetchBytes(url.toString(), [guard, key, convId, msgId](const QByteArray& bytes, const QString& err) {
        if (!guard) return;
        guard->m_bankCardFetching.remove(key);
        if (!err.isEmpty() || bytes.isEmpty()) return;
        const QJsonDocument doc = QJsonDocument::fromJson(bytes);
        const QString textFallback = QString::fromUtf8(bytes);
        const BankCardFields card = extractBankCardFields(
            doc.isNull() ? QJsonValue() : (doc.isObject() ? QJsonValue(doc.object()) : QJsonValue(doc.array())),
            textFallback);
        if (card.binBank <= 0 && card.accountNumber.isEmpty() && card.accountHolder.isEmpty()) return;
        QString bankName = card.bankName;
        if (bankName.isEmpty() && card.binBank > 0) bankName = bankShortNameForBin(card.binBank);
        QVariantMap extra;
        if (card.binBank > 0) extra.insert(QStringLiteral("binBank"), card.binBank);
        if (!bankName.isEmpty()) extra.insert(QStringLiteral("bankName"), bankName);
        if (!card.accountNumber.isEmpty()) extra.insert(QStringLiteral("accountNumber"), card.accountNumber);
        if (!card.accountHolder.isEmpty()) {
            extra.insert(QStringLiteral("accountHolder"), card.accountHolder);
            extra.insert(QStringLiteral("desc"), card.accountHolder);
        }
        QString displayText;
        if (!bankName.isEmpty() && !card.accountNumber.isEmpty()) {
            displayText = QStringLiteral("%1 · %2").arg(bankName, card.accountNumber);
        } else if (!card.accountNumber.isEmpty()) {
            displayText = card.accountNumber;
        }
        guard->m_messageModel->setMessageExtra(convId, msgId, displayText, extra);
    });
}

void ZaloClient::fetchConversationSharedMedia(const QString& convId) {
    if (!m_isLoggedIn || !m_apiClient->session() || convId.isEmpty()) return;
    const bool isSendToMe = (convId == myCloudId());
    QPointer<ZaloClient> guard(this);
    const quint64 gen = m_logoutGen;
    m_apiClient->session()->fetchMediaStorePreview(convId, isSendToMe, 50,
        [guard, convId, gen](bool ok, const QJsonValue& data, const QString&, int) {
            if (!guard || !ok || gen != guard->m_logoutGen) return;
            QJsonArray arr;
            if (data.isArray()) arr = data.toArray();
            else if (data.isObject()) {
                const QJsonObject obj = data.toObject();
                arr = obj.contains("items") ? obj.value("items").toArray() : obj.value("data").toArray();
            }
            QVariantList mediaList;
            QVariantList fileList;
            QVariantList linkList;
            for (const QJsonValue& v : arr) {
                const QJsonObject item = v.toObject();
                const QString rawType = item.value("type").toString();
                const QString msgId = idOf(item.value("global_msg_id").isUndefined() ? item.value("msgId") : item.value("global_msg_id"));
                const QString ownerId = idOf(item.value("owner_id").isUndefined() ? item.value("fromUid") : item.value("owner_id"));
                qint64 ts = item.value("created_time").toVariant().toLongLong();
                if (ts <= 0) ts = item.value("sendDttm").toVariant().toLongLong();
                if (ts > 0 && ts < 10000000000LL) ts *= 1000;
                const QString sender = ownerId == guard->m_myUid ? guard->m_userName : guard->displayNameOf(ownerId);
                const QString srcUrl = UrlPolicy::sanitizeRemoteReference(
                    item.value("src_url").toString(item.value("href").toString(item.value("url").toString())));
                const QString thumb = UrlPolicy::sanitizeRemoteReference(
                    item.value("thumb_url").toString(item.value("thumb").toString(item.value("previewThumb").toString())));
                const QString title = item.value("file_name").toString(item.value("title").toString());
                const qint64 fileSize = item.value("file_size").toVariant().toLongLong();
                QVariantMap entry{{"msgId", msgId}, {"senderName", sender}, {"ts", ts}};
                if (rawType == QLatin1String("media") || rawType == QLatin1String("image")) {
                    const int subType = item.value("sub_type").toInt(item.value("subType").toInt(1));
                    const QString mediaUrl = srcUrl.isEmpty() ? thumb : srcUrl;
                    if (mediaUrl.isEmpty() && thumb.isEmpty()) continue;
                    entry["thumb"] = thumb.isEmpty() ? mediaUrl : thumb;
                    entry["url"] = mediaUrl;
                    entry["isVideo"] = (subType == 2);
                    mediaList.append(entry);
                } else if (rawType == QLatin1String("file")) {
                    if (srcUrl.isEmpty() && title.isEmpty()) continue;
                    entry["title"] = title.isEmpty() ? QStringLiteral("Tệp đính kèm") : title;
                    entry["url"] = srcUrl;
                    entry["fileSize"] = fileSize;
                    fileList.append(entry);
                } else if (rawType == QLatin1String("link")) {
                    if (srcUrl.isEmpty()) continue;
                    entry["title"] = title.isEmpty() ? srcUrl : title;
                    entry["url"] = srcUrl;
                    linkList.append(entry);
                }
            }
            QHash<QString, QVariantList> store;
            store.insert(QStringLiteral("media"), mediaList);
            store.insert(QStringLiteral("file"), fileList);
            store.insert(QStringLiteral("link"), linkList);
            guard->m_serverSharedMedia.insert(convId, store);
            emit guard->sharedMediaUpdated(convId);
        });
}

QVariantList ZaloClient::sharedItemsForConversation(const QString& convId, const QString& kind, int limit) {
    QVariantList out = (!convId.isEmpty() && convId == m_currentConvId && m_messageModel)
                           ? m_messageModel->sharedItems(kind, limit)
                           : QVariantList{};
    const QVariantList server = m_serverSharedMedia.value(convId).value(kind);
    if (server.isEmpty()) return out;

    QSet<QString> seenIds;
    QSet<QString> seenUrls;
    for (const QVariant& v : std::as_const(out)) {
        const QVariantMap m = v.toMap();
        const QString mid = m.value("msgId").toString();
        const QString u = m.value("url").toString();
        if (!mid.isEmpty()) seenIds.insert(mid);
        if (!u.isEmpty()) seenUrls.insert(u);
    }
    for (const QVariant& v : server) {
        if (out.size() >= limit) break;
        const QVariantMap m = v.toMap();
        const QString mid = m.value("msgId").toString();
        const QString u = m.value("url").toString();
        if ((!mid.isEmpty() && seenIds.contains(mid)) || (!u.isEmpty() && seenUrls.contains(u))) continue;
        if (!mid.isEmpty()) seenIds.insert(mid);
        if (!u.isEmpty()) seenUrls.insert(u);
        out.append(m);
    }
    std::stable_sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value("ts").toLongLong() > b.toMap().value("ts").toLongLong();
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

}
