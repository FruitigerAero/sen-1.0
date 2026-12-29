#pragma once

#include <deque>
#include <memory>

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QObject>
#include <QSet>
#include <QSize>
#include <QStringList>
#include <QTimer>

#include <functional>
#include <optional>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;
class QWebSocket;

namespace Sen::Core::Network {

// Keeps every digit of JSON integer ids; double formatting would round or
// switch to exponent form for very large ids.
inline QString jsonIdText(const QJsonValue& v) {
    if (v.isString()) return v.toString();
    if (!v.isDouble()) return {};
    const double number = v.toDouble();
    if (number >= -9.2e18 && number <= 9.2e18) return QString::number(v.toInteger(qint64(number)));
    return QString::number(number, 'f', 0);
}

inline QString mentionInfoJson(const QJsonArray& mentions, qsizetype length) {
    QJsonArray valid;
    for (const QJsonValue& v : mentions) {
        const QJsonObject m = v.toObject();
        const QString uid = jsonIdText(m.value("uid"));
        const int pos = m.value("pos").toInt(-1);
        const int len = m.value("len").toInt();
        if (uid.isEmpty() || pos < 0 || len <= 0 || pos + len > length) continue;
        valid.append(QJsonObject{{"pos", pos}, {"uid", uid}, {"len", len}, {"type", uid == "-1" ? 1 : 0}});
    }
    return valid.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(valid).toJson(QJsonDocument::Compact));
}

class SessionCookieJar : public QNetworkCookieJar {
    Q_OBJECT
public:
    using QNetworkCookieJar::QNetworkCookieJar;
    QList<QNetworkCookie> cookies() const { return allCookies(); }
    void replaceCookies(const QList<QNetworkCookie>& cookies) { setAllCookies(cookies); }
};

class ZaloSession : public QObject {
    Q_OBJECT

public:
    static constexpr int kApiType = 30;
    static constexpr int kApiVersion = 695;
    static constexpr int kDefaultApiType = kApiType;
    static constexpr int kDefaultApiVersion = kApiVersion;
    struct ApiBuild {
        int type{0};
        int version{0};
    };
    static std::optional<ApiBuild> parseApiBuild(const QString& script, const QString& bundleName);
    static QStringList chatBundleUrls(const QString& html);
    static QString defaultUserAgent();
    void setNextUrgency(int urgency) { m_nextUrgency = urgency; }
    void setPhotoSendExtras(const QString& clientId, const QJsonObject& extras) { m_photoSendExtras.insert(clientId, extras); }
    int apiType() const { return m_apiType; }
    int apiVersion() const { return m_apiVersion; }

    using Callback = std::function<void(bool ok, const QJsonValue& data, const QString& error, int errorCode)>;
    // Upload progress: (bytes sent, total bytes); return false to cancel.
    using ProgressCallback = std::function<bool(qint64 sentBytes, qint64 totalBytes)>;

    explicit ZaloSession(QNetworkAccessManager* nam, SessionCookieJar* jar, QObject* parent = nullptr);

    void login(const QString& imei, const QString& userAgent, const QString& language);
    void reset();
    void forgetQueueCursors();

    bool isReady() const { return !m_secretKey.isEmpty(); }
    QString uid() const { return m_uid; }
    QString imei() const { return m_imei; }
    QString userAgent() const { return m_userAgent; }
    QString send2meId() const { return m_loginInfo.value("send2me_id").toString(); }
    QJsonObject loginInfo() const { return m_loginInfo; }
    QString phonebookVersion() const;

    void saveCredentials(const QString& path, QObject* context, std::function<void(bool)> done = {}) const;
    static void loadCredentials(const QString& path, SessionCookieJar* jar, QObject* context,
                                std::function<void(bool ok, const QString& imei, const QString& userAgent)> done);
    static void importCookies(SessionCookieJar* jar, const QJsonArray& cookies);

    void apiGet(const QString& service, const QString& path, const QJsonObject& params, Callback cb,
                bool alwaysSendParams = false);
    void apiPost(const QString& service, const QString& path, const QJsonObject& params, Callback cb,
                 const QHash<QString, QString>& extraQuery = {});

    void fetchAccountInfo(Callback cb);
    void fetchFriends(Callback cb);
    void fetchGroupIds(Callback cb);
    void fetchGroupInfo(const QStringList& groupIds, Callback cb);
    void fetchPinnedConversations(Callback cb);
    void fetchUserInfo(const QStringList& userIds, Callback cb);
    void fetchFullAvatar(const QString& userId, Callback cb);
    void fetchLastMessages(const QStringList& threadIds, const QSet<QString>& groupIds, Callback cb);
    void fetchLastMessagesWithMap(const QJsonObject& map, Callback cb);
    void setFetchCursor(const QString& lastActionId, const QString& lastActionIdOther);
    QString fetchCursor() const { return m_fetchCursor; }
    QString fetchCursorOther() const { return m_fetchCursorOther; }
    void fetchLastSeen(const QStringList& groupIds, const QStringList& userIds, Callback cb);
    void fetchMessageById(const QString& threadId, const QString& msgId, Callback cb);
    void fetchCloudHistory(const QString& threadId, bool isMyCloud, const QString& beforeMsgId, int count,
                           Callback cb, bool useOldStorage = true);
    void sendText(const QString& threadId, bool isGroup, const QString& text, Callback cb,
                  const QString& cliMsgId = QString(), const QJsonArray& styles = QJsonArray(), qint64 ttl = 0);
    void sendQuote(const QString& threadId, bool isGroup, const QString& text, const QJsonObject& quoted, Callback cb,
                   const QString& cliMsgId = QString(), const QJsonArray& styles = QJsonArray(),
                   const QJsonArray& mentions = QJsonArray(), qint64 ttl = 0);
    void setUnreadMark(const QString& threadId, bool isGroup, bool unread, Callback cb);
    void deleteConversation(const QString& threadId, bool isGroup, const QJsonObject& lastMsg, Callback cb);
    void setMute(const QString& threadId, bool isGroup, qint64 seconds, Callback cb);
    static QString normalizePhoneForSearch(const QString& phone);
    void findUserByPhone(const QString& phone, Callback cb);
    void sendFriendRequest(const QString& userId, const QString& message, Callback cb);
    void createGroup(const QString& name, const QStringList& members, Callback cb);

    void sendReactSeen(const QString& threadId, bool isGroup, const QStringList& reactionIds, Callback cb);
    void addReaction(const QString& threadId, bool isGroup, const QJsonObject& msg, const QString& rIcon, int rType,
                     Callback cb);
    void undoMessage(const QString& threadId, bool isGroup, const QJsonObject& msg, Callback cb);
    void deleteMessage(const QString& threadId, bool isGroup, const QJsonObject& msg, bool onlyMe, Callback cb);
    void sendSeen(const QString& threadId, bool isGroup, const QJsonArray& msgs, Callback cb);
    void sendTyping(const QString& threadId, bool isGroup, Callback cb);

    void sendAttachment(const QString& threadId, bool isGroup, const QString& filePath, const QString& caption,
                        Callback cb, const QString& sendClientId = QString(), qint64 ttl = 0,
                        ProgressCallback progress = {}, const QJsonArray& mentions = QJsonArray());
    void sendGif(const QString& threadId, bool isGroup, const QString& filePath, const QString& fileName,
                 int width, int height, const QString& caption, Callback cb,
                 const QString& sendClientId = QString(), qint64 ttl = 0, ProgressCallback progress = {},
                 const QJsonArray& mentions = QJsonArray());
    struct GifUpload {
        qint64 totalSize{0};
        QByteArray bytes;
        QByteArray thumb;
        QString checksum;
        QSize frameSize;
    };
    static GifUpload prepareGifUpload(const QString& filePath);
    void sendVoice(const QString& threadId, bool isGroup, const QString& filePath, const QString& clientId, Callback cb, qint64 ttl = 0);
    void sendSticker(const QString& threadId, bool isGroup, qint64 stickerId, qint64 cateId, int type, Callback cb,
                     const QString& cliMsgId = QString(), qint64 ttl = 0);
    // Uploads a single image and reports its public URLs without sending a chat
    // message; used to build custom stickers.
    void uploadCustomStickerAsset(const QString& threadId, bool isGroup, const QString& filePath, Callback cb);
    void sendCustomSticker(const QString& threadId, bool isGroup, const QString& staticPath,
                           const QString& webpPath, int width, int height, Callback cb, qint64 ttl = 0);
    void uploadProfileAvatar(const QString& imagePath, Callback cb);
    void uploadGroupAvatar(const QString& groupId, const QString& imagePath, Callback cb);
    void searchStickers(const QString& keyword, Callback cb);
    void fetchStickerDetail(qint64 stickerId, Callback cb);
    void fetchStickerCategories(Callback cb);
    void fetchPersonalStickerList(Callback cb);
    void fetchStickerCategoryDetail(int cateId, Callback cb);
    void fetchCategoryStickers(qint64 cateId, Callback cb);
    void searchStickerIds(const QString& keyword, int limit, Callback cb);

    void fetchFriendOnlines(Callback cb);
    void fetchLastOnline(const QString& userId, Callback cb);
    void fetchProfileRank(const QString& userId, Callback cb);
    void fetchLabels(Callback cb);
    void updateLabels(const QJsonArray& labelData, qint64 version, Callback cb);
    void fetchUserQr(const QStringList& userIds, Callback cb);
    void fetchFriendRecommendations(Callback cb);
    void acceptFriendRequest(const QString& userId, Callback cb);
    void rejectFriendRequest(const QString& userId, Callback cb);
    void fetchSentFriendRequests(Callback cb);
    void undoFriendRequest(const QString& userId, Callback cb);
    void findUserByUsername(const QString& username, Callback cb);
    void fetchAvatarList(Callback cb);
    void reuseAvatar(const QString& photoId, Callback cb);
    void deleteAvatarPhotos(const QStringList& photoIds, Callback cb);

    void pullMobileMessages(const QString& pcName, const QString& publicKey, qint64 fromSeqId, qint64 minSeqId,
                            bool isRetry, Callback cb, const QString& tempKey = QString());
    void cancelPullMobileMessages(const QString& pcName, const QString& publicKey, Callback cb);
    void cleanMobileSync(const QString& publicKey, Callback cb);
    bool sendSyncV2Request(const QString& syncId, const QJsonObject& syncData);
    void sendSyncV2Release(const QString& syncId, int reason);
    void sendSyncV2WakeUp(const QString& syncId);
    void fetchAliasList(int page, int count, Callback cb);
    void fetchUnreadMarks(Callback cb);
    void fetchNoisedIds(const QStringList& userIds, const QStringList& groupIds, Callback cb);
    QNetworkReply* getWithCookies(const QUrl& url, bool manualRedirects = false);
    static bool sendsSessionCookies(const QUrl& url);

    void createPoll(const QString& groupId, const QString& question, const QStringList& options,
                    const QVariantMap& settings, Callback cb);
    void votePoll(qint64 pollId, const QList<int>& optionIds, Callback cb);
    void addPollOptions(qint64 pollId, const QJsonArray& newOptions, const QList<int>& votedOptionIds, Callback cb);
    void sharePoll(qint64 pollId, Callback cb);
    void lockPoll(qint64 pollId, Callback cb);

    void changeGroupName(const QString& groupId, const QString& newName, Callback cb);
    void addUserToGroup(const QString& groupId, const QStringList& memberIds, Callback cb);
    void removeUserFromGroup(const QString& groupId, const QString& memberId, Callback cb);
    void leaveGroup(const QString& groupId, bool silent, Callback cb);

    void changeFriendAlias(const QString& friendId, const QString& alias, Callback cb);
    void sendContactCard(const QString& threadId, bool isGroup, const QString& contactId, const QString& qrCodeUrl,
                         const QString& phone, const QString& cliMsgId, Callback cb);
    static int clientMessageType(const QString& msgType);
    void fetchGroupPins(const QString& groupId, qint64 boardVersion, Callback cb);
    void fetchGroupBoardList(const QString& groupId, Callback cb);
    void createGroupPin(const QString& groupId, const QJsonObject& topic, Callback cb);
    void unpinGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb);
    void reorderGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb);

    void createReminder(const QString& threadId, bool isGroup, const QString& title, const QString& emoji,
                        qint64 startTime, int repeat, Callback cb);
    void listReminders(const QString& threadId, bool isGroup, Callback cb);
    void removeReminder(const QString& threadId, bool isGroup, const QString& reminderId, Callback cb);
    void fetchFriendPins(const QString& userId, qint64 version, Callback cb);
    void createFriendPin(const QString& userId, const QJsonObject& topic, qint64 version, Callback cb);
    void unpinFriendPins(const QString& userId, const QJsonArray& topics, qint64 version, Callback cb);
    void reorderFriendPins(const QString& userId, const QJsonArray& topics, qint64 version, Callback cb);

    void updateProfile(const QString& name, int gender, const QString& dob, Callback cb);
    void updateProfileBio(const QString& status, Callback cb);
    void blockUser(const QString& userId, Callback cb);
    void unblockUser(const QString& userId, Callback cb);
    void fetchBlockedUsers(int page, int count, Callback cb);
    void removeFriend(const QString& userId, Callback cb);

    void fetchGroupMembersInfo(const QStringList& memberIds, Callback cb);
    void fetchPollDetail(qint64 pollId, Callback cb);
    void parseLink(const QString& link, Callback cb);
    void sendLink(const QString& threadId, bool isGroup, const QString& text, const QJsonObject& preview,
                  Callback cb, const QString& cliMsgId = QString(), qint64 ttl = 0);
    void sendMention(const QString& groupId, const QString& text, const QJsonArray& mentions, Callback cb,
                     const QString& cliMsgId = QString(), const QJsonArray& styles = QJsonArray(), qint64 ttl = 0);
    static QString textPropertiesJson(const QJsonArray& styles);
    void sendDelivered(const QString& threadId, bool isGroup, const QJsonArray& msgs, Callback cb);
    void fetchQuickMessages(Callback cb);
    void createQuickMessage(const QString& keyword, const QString& title, Callback cb);
    void updateQuickMessage(qint64 itemId, const QString& keyword, const QString& title, Callback cb);
    void deleteQuickMessage(qint64 itemId, Callback cb);
    void getSettings(Callback cb);
    void updateSetting(const QString& type, int value, Callback cb);
    void fetchHiddenConversations(Callback cb);
    void setHiddenConversation(const QString& threadId, bool isGroup, bool hide, Callback cb);
    void updateHiddenConversPin(const QString& pinMd5, Callback cb);
    void resetHiddenConversPin(Callback cb);
    void fetchArchivedChats(Callback cb);
    void setArchivedChat(const QString& threadId, bool isGroup, bool archive, Callback cb);
    void fetchAutoDeleteChats(Callback cb);
    void setAutoDeleteChat(const QString& threadId, bool isGroup, qint64 ttl, Callback cb);
    void setGroupDeputy(const QString& groupId, const QString& memberId, bool add, Callback cb);
    void changeGroupOwner(const QString& groupId, const QString& memberId, Callback cb);
    void disperseGroup(const QString& groupId, Callback cb);
    void removeFriendAlias(const QString& friendId, Callback cb);

    void fetchGroupLink(const QString& groupId, Callback cb);
    void newGroupLink(const QString& groupId, Callback cb);
    void disableGroupLink(const QString& groupId, Callback cb);
    void fetchGroupLinkInfo(const QString& link, int memberPage, Callback cb);
    void joinGroupLink(const QString& link, Callback cb);
    void fetchPendingMembers(const QString& groupId, Callback cb);
    void reviewPendingMembers(const QString& groupId, const QStringList& memberIds, bool approve, Callback cb);
    void updateGroupSettings(const QString& groupId, const QJsonObject& setting, Callback cb);
    void fetchBlockedMembers(const QString& groupId, int page, int count, Callback cb);
    void setMembersBlocked(const QString& groupId, const QStringList& memberIds, bool blocked, Callback cb);
    void inviteToGroups(const QString& userId, const QStringList& groupIds, Callback cb);

    void fetchGroupInviteBoxList(int page, int invPerPage, Callback cb);
    void joinGroupInviteBox(const QString& groupId, Callback cb);
    void deleteGroupInviteBox(const QStringList& groupIds, bool blockFuture, Callback cb);
    void fetchRelatedFriendGroups(const QStringList& friendIds, Callback cb);
    void scanUrl(const QString& url, Callback cb);
    void sendReport(const QString& threadId, bool isGroup, int reason, const QString& content, Callback cb);
    void upgradeGroupToCommunity(const QString& groupId, Callback cb);
    void fetchMediaStorePreview(const QString& threadId, bool isSendToMe, int limit, Callback cb);

    void connectRealtime();
    void probeRealtime();
    void disconnectRealtime();
    bool isRealtimeConnected() const { return m_realtimeReady; }
    void requestOldMessages(bool isGroup, const QString& lastMsgId = QString());
    void requestOldReactions(bool isGroup);
    bool canPullQueue(int cmd, int subCmd) const;
    QList<QPair<int, int>> serverQueues() const { return m_serverQueues; }

    static QList<QPair<int, int>> queuesFromAuth(const QJsonObject& auth);
    static QJsonValue extractQueueCursor(const QJsonObject& data, int cmd, int subCmd);
    static QJsonObject initialPullPayload(const QJsonValue& cursor);
    static QJsonObject nextPullPage(const QJsonObject& data, int cmd, int subCmd);
    static QJsonArray readPointsOf(const QJsonObject& data);
    static bool isFailoverError(int networkError, int httpStatus);
    static bool isSafeRealtimeUrl(const QUrl& url);
    static bool isWsAuthRefusalCode(int code);
    static int wsFrameErrorCode(const QJsonObject& frame);
    static int wsReconnectBaseMs(int attempt);
    static int wsReconnectDelayMs(int attempt, int jitterMs);
    static int wsAuthCooldownMs(int refusals);
    enum class LoginStep { Unavailable, Failed, Proceed };
    static LoginStep classifyLoginHttp(int httpStatus, bool transportError);
    static LoginStep classifyLoginBody(bool outerEmpty, bool decrypted, int errorCode, bool hasSessionKey);
    static bool syncV2AckOf(const QJsonObject& frame, QString* reqId, int* err);

signals:
    void loggedIn();
    void loginFailed(const QString& reason);
    void loginUnavailable(const QString& reason);
    void realtimeStateChanged(bool connected);
    void realtimeReplaced();
    void realtimeAuthRefused(int code);
    void messagesReceived(const QJsonArray& messages, bool isGroup, bool isOld);
    void fetchCursorChanged(const QString& actionId, const QString& actionIdOther);
    void reactionsReceived(const QJsonArray& reactions, bool isGroup, bool live);
    void typingReceived(const QString& threadId, const QString& userId, bool isGroup, const QString& platform);
    void seenReceived(const QString& threadId, const QString& msgId, const QString& userId, bool isGroup);
    void deliveredReceived(const QString& threadId, const QString& msgId, bool isGroup);
    void deliveredTsReceived(const QString& threadId, qint64 ts, bool isGroup);
    void readPointsReceived(const QJsonArray& clearUnreads);
    void friendEventReceived(const QString& action, const QJsonValue& data);
    void voipControlReceived(const QJsonObject& content);
    void mobileSyncControlReceived(const QJsonObject& content);
    void controlReceived(const QString& actType, const QString& act, const QJsonValue& data, bool replayed = false);
    void syncV2RequestSent();
    void syncV2RequestAcked(int err);
    void syncV2ReleaseAcked(const QString& reqId);

public:
    QStringList serviceUrls(const QString& service) const;
    void preconnect();
    void setLoginInfoForTesting(const QJsonObject& info) {
        m_loginInfo = info;
        if (info.contains(QStringLiteral("zpw_enk"))) m_secretKey = info.value(QStringLiteral("zpw_enk")).toString();
        if (info.contains(QStringLiteral("uid"))) m_uid = jsonIdText(info.value(QStringLiteral("uid")));
    }
    QJsonArray splitReactionMessages(const QJsonArray& msgs, bool isGroup, bool live);
    static QHash<QString, QString> globalIdMapOf(const QJsonValue& data);
    void decryptGlobalIds(const QStringList& globalIds, Callback cb);
    void encryptToGlobalIds(const QStringList& ids, Callback cb);
    QString lastSyncV2ReleaseReqId() const { return m_syncV2ReleaseReqId; }

private:
    void sendPreparedGif(const QString& threadId, bool isGroup, const QString& fileName, int width, int height,
                         const QString& caption, Callback cb, const QString& sendClientId, qint64 ttl,
                         ProgressCallback progress, const QJsonArray& mentions, const GifUpload& prepared);
    QString serviceUrl(const QString& service) const;
    void sendApi(const QString& service, const QString& path, bool post, const QJsonObject& params, Callback cb,
                 const QHash<QString, QString>& extraQuery, int hostIndex);
    void pullServerQueues();
    void handleControls(const QJsonArray& controls, bool replayed = false);
    void emitReactionArrays(const QJsonObject& data, bool users, bool groups, bool live);
    void emitMessageBuckets(const QJsonObject& data, bool isOld);
    QUrl makeUrl(const QString& base, const QList<QPair<QString, QString>>& query, bool withVersion = true) const;
    void applyHeaders(QNetworkRequest& req, bool isPost = false) const;
    void handleApiReply(QNetworkReply* reply, Callback cb);
    void postMultipartFile(const QString& url, const QJsonObject& params, const QByteArray& content, Callback cb);
    void requestLoginInfo(quint64 gen);
    void resolveApiBuild(const std::function<void()>& done);
    void probeApiBundles(const QStringList& urls, int index, const QString& bundleName,
                         const std::function<void()>& done);
    void useStoredApiBuild();
    void requestServerInfo(int retryCount = 0, bool signAll = false);
    void applyUrgency(QJsonObject& params);
    void sendWs(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey = QStringLiteral("req_id"));
    void enqueuePendingWsFrame(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey);
    void scheduleWsReconnect();
    void onWsAuthRefused(int code);
    void onWsBinary(const QByteArray& frame);
    struct WsInboxEntry {
        QByteArray frame;
        bool ready{true};
        bool preDecoded{false};
        QJsonObject parsed;
        QByteArray json;
        bool jsonOk{false};
        QString key;
    };
    void handleWsFrame(const WsInboxEntry& entry);
    void drainWsInbox();
    void resetWsInbox();
    std::deque<std::shared_ptr<WsInboxEntry>> m_wsInbox;
    quint64 m_wsInboxGen{0};
    void handleRealtimeAuth(const QJsonObject& parsed);
    void handleRealtimeReplaced();
    void handleRealtimeSyncV2(const QJsonObject& parsed, int cmd, int subCmd);
    void handleRealtimeUnknownCommand(const QJsonObject& parsed, int cmd, int subCmd);
    void handleRealtimeLiveMessages(const QJsonObject& data, int cmd, int subCmd, bool isGroup,
                                    bool live, bool old);
    void handleRealtimeTyping(const QJsonObject& data);
    void handleRealtimeDeliveredSeen(const QJsonObject& data, int cmd);
#ifdef SEN_TESTING
public:
    void setApiPostObserverForTesting(std::function<void(const QString&, const QJsonObject&)> observer) {
        m_apiPostObserver = std::move(observer);
    }
    std::function<void(const QString&, const QJsonObject&)> m_apiPostObserver;
    void injectWsBinaryForTesting(const QByteArray& frame) { onWsBinary(frame); }
    void handleControlsForTesting(const QJsonArray& controls, bool replayed = false) { handleControls(controls, replayed); }
    void applyHeadersForTesting(QNetworkRequest& req, bool isPost = false) const { applyHeaders(req, isPost); }
    int pendingWsFrameCountForTesting() const { return m_pendingWsFrames.size(); }
    void enqueuePendingWsFrameForTesting(int cmd, int subCmd, QJsonObject data,
                                         const QString& reqIdKey = QStringLiteral("req_id")) {
        enqueuePendingWsFrame(cmd, subCmd, std::move(data), reqIdKey);
    }
private:
#endif
    struct PendingWsFrame {
        int cmd{0};
        int subCmd{0};
        QJsonObject data;
        QString reqIdKey;
    };
    enum class UploadKind { Photo, PhotoRaw, File, Voice, Video };
    void uploadChunks(const QString& threadId, bool isGroup, const QString& filePath, const QString& fileName,
                      UploadKind kind, int width, int height, const QString& caption, Callback cb,
                      const QString& sendClientId = QString(), qint64 ttl = 0, qint64 durationMs = 0,
                      const QString& thumbPath = QString(), ProgressCallback progress = {},
                      const QJsonArray& mentions = QJsonArray());
    static QJsonObject globalIdDecryptParams(const QStringList& globalIds);
    void sendVideoForward(const QString& threadId, bool isGroup, const QString& videoUrl, const QString& thumbPath,
                          int width, int height, qint64 durationMs, qint64 fileSize, const QString& caption,
                          qint64 clientId, qint64 ttl, Callback cb, const QJsonArray& mentions = QJsonArray());
    int sharefileSetting(const char* key, int fallback) const;

    QNetworkAccessManager* m_nam{nullptr};
    SessionCookieJar* m_jar{nullptr};
    QString m_imei;
    QString m_fetchCursor;
    QString m_fetchCursorOther;
    QString m_userAgent;
    QString m_language{"vi"};
    QString m_secretKey;
    QString m_uid;
    QJsonObject m_loginInfo;
    QJsonObject m_serverSettings;
    int m_nextUrgency{0};
    QHash<QString, QJsonObject> m_photoSendExtras;
    QJsonObject m_extraVer;
    int m_drSupportMaintenance = 0;
    int m_drBucketId = 0;
    int m_apiType{kApiType};
    int m_apiVersion{kApiVersion};

    QWebSocket* m_ws{nullptr};
    QTimer m_pingTimer;
    QTimer m_pongWatchdog;
    QTimer m_wsReconnectTimer;
    QString m_cipherKey;
    bool m_realtimeReady{false};
    bool m_replacedByOtherClient{false};
    quint64 m_sessionGen{0};
    int m_wsUrlIndex{0};
    int m_wsReconnectAttempts{0};
    int m_wsAuthRefusals{0};
    QElapsedTimer m_wsAuthedAt;
    int m_wsRequestId{0};
    QString m_syncV2ReqId;
    QString m_syncV2ReleaseReqId;
    QList<QPair<int, int>> m_serverQueues;
    QList<PendingWsFrame> m_pendingWsFrames;
    QHash<int, int> m_pullPages;
    QSet<int> m_catchUpCmds;
    QHash<int, QJsonValue> m_queueCursors;
    bool m_queueCursorsLoaded{false};
    QTimer m_queueCursorSaveTimer;
    QString m_wsAttempt;
    QHash<QString, int> m_preferredHost;
    QHash<QString, std::function<void(const QJsonObject& fileData)>> m_uploadWaiters;
    QHash<QString, QJsonObject> m_earlyFileDone;
    void restoreQueueCursors();
    void saveQueueCursors();
    void scheduleQueueCursorSave();
};

}
