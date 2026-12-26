#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;
class QWebSocket;

namespace Sen::Core::Network {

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
    static const QString kDefaultUserAgent;

    using Callback = std::function<void(bool ok, const QJsonValue& data, const QString& error, int errorCode)>;
    // Upload progress: (bytes sent, total bytes); return false to cancel.
    using ProgressCallback = std::function<bool(qint64 sentBytes, qint64 totalBytes)>;

    explicit ZaloSession(QNetworkAccessManager* nam, SessionCookieJar* jar, QObject* parent = nullptr);

    void login(const QString& imei, const QString& userAgent, const QString& language);
    void reset();

    bool isReady() const { return !m_secretKey.isEmpty(); }
    QString uid() const { return m_uid; }
    QString imei() const { return m_imei; }
    QString userAgent() const { return m_userAgent; }
    QString send2meId() const { return m_loginInfo.value("send2me_id").toString(); }
    QJsonObject loginInfo() const { return m_loginInfo; }
    QString phonebookVersion() const;

    bool saveCredentials(const QString& path) const;
    static bool loadCredentials(const QString& path, SessionCookieJar* jar, QString* imei, QString* userAgent);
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
    void fetchGroupHistory(const QString& groupId, int count, Callback cb);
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
                        ProgressCallback progress = {});
    void sendGif(const QString& threadId, bool isGroup, const QString& filePath, const QString& fileName,
                 int width, int height, const QString& caption, Callback cb,
                 const QString& sendClientId = QString(), qint64 ttl = 0, ProgressCallback progress = {});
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
    void fetchCategoryStickers(qint64 cateId, Callback cb);
    void searchStickerIds(const QString& keyword, int limit, Callback cb);

    void logDiagnostic(const QString& line) const { logRealtime(line); }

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
    QNetworkReply* getWithCookies(const QUrl& url);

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
    void createGroupPin(const QString& groupId, const QJsonObject& topic, Callback cb);
    void unpinGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb);
    void reorderGroupPins(const QString& groupId, const QJsonArray& topics, qint64 boardVersion, Callback cb);

    void createReminder(const QString& threadId, bool isGroup, const QString& title, const QString& emoji,
                        qint64 startTime, int repeat, Callback cb);
    void listReminders(const QString& threadId, bool isGroup, Callback cb);
    void removeReminder(const QString& threadId, bool isGroup, const QString& reminderId, Callback cb);
    void createNote(const QString& groupId, const QString& title, bool pin, Callback cb);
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
    void fetchBizAccount(const QString& fid, Callback cb);
    void registerCatalog(bool enable, Callback cb);
    void fetchCatalogList(int page, int limit, Callback cb);
    void createCatalog(const QString& name, Callback cb);
    void updateCatalog(const QString& catalogId, const QString& name, Callback cb);
    void deleteCatalog(const QString& catalogId, Callback cb);
    void fetchProductCatalogList(const QString& catalogId, int page, int limit, Callback cb);
    void createProductCatalog(const QString& catalogId, const QString& name, const QString& price,
                              const QString& description, const QStringList& photos, Callback cb);
    void updateProductCatalog(const QString& catalogId, const QString& productId, const QString& name,
                              const QString& price, const QString& description, const QStringList& photos,
                              qint64 createTime, Callback cb);
    void deleteProductCatalog(const QString& catalogId, const QStringList& productIds, Callback cb);
    void fetchAutoReplyList(const QString& lang, Callback cb);
    void createAutoReply(const QString& lang, const QString& content, bool enable, qint64 startTime,
                         qint64 endTime, int scope, const QStringList& uids, Callback cb);
    void updateAutoReply(const QString& lang, qint64 id, const QString& content, bool enable,
                         qint64 startTime, qint64 endTime, int scope, const QStringList& uids, Callback cb);
    void deleteAutoReply(const QString& lang, qint64 id, Callback cb);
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
    void fetchLinkedDevices(Callback cb);
    void scanUrl(const QString& url, Callback cb);
    void sendReport(const QString& threadId, bool isGroup, int reason, const QString& content, Callback cb);
    void fetchCloseFriends(Callback cb);
    void upgradeGroupToCommunity(const QString& groupId, Callback cb);
    void fetchBankList(Callback cb);
    void fetchBankAccounts(int page, int limit, Callback cb);
    void createBankAccount(int binBank, const QString& numAccBank, const QString& nameAccBank, Callback cb);
    void sendBankCard(const QString& threadId, bool isGroup, int binBank, const QString& numAccBank,
                      const QString& nameAccBank, Callback cb, const QString& cliMsgId = QString());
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
    static QJsonObject nextPullPage(const QJsonObject& data, int cmd, int subCmd);
    static QJsonArray readPointsOf(const QJsonObject& data);
    static bool isFailoverError(int networkError, int httpStatus);
    static bool isSafeRealtimeUrl(const QUrl& url);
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
    void messagesReceived(const QJsonArray& messages, bool isGroup, bool isOld);
    void fetchCursorChanged(const QString& actionId, const QString& actionIdOther);
    void reactionsReceived(const QJsonArray& reactions, bool isGroup, bool live);
    void typingReceived(const QString& threadId, const QString& userId, bool isGroup, const QString& platform);
    void seenReceived(const QString& threadId, const QString& msgId, const QString& userId, bool isGroup);
    void deliveredReceived(const QString& threadId, const QString& msgId, bool isGroup);
    void readPointsReceived(const QJsonArray& clearUnreads);
    void friendEventReceived(const QString& action, const QJsonValue& data);
    void voipControlReceived(const QJsonObject& content);
    void mobileSyncControlReceived(const QJsonObject& content);
    void controlReceived(const QString& actType, const QString& act, const QJsonValue& data);
    void syncV2RequestSent();
    void syncV2RequestAcked(int err);
    void syncV2ReleaseAcked(const QString& reqId);

public:
    QJsonObject kikiAssistantConfig() const {
        return m_serverSettings.value(QStringLiteral("features")).toObject().value(QStringLiteral("kiki_assistant")).toObject();
    }
    QStringList serviceUrls(const QString& service) const;
    void setLoginInfoForTesting(const QJsonObject& info) {
        m_loginInfo = info;
        if (info.contains(QStringLiteral("zpw_enk"))) m_secretKey = info.value(QStringLiteral("zpw_enk")).toString();
        if (info.contains(QStringLiteral("uid"))) m_uid = info.value(QStringLiteral("uid")).toVariant().toString();
    }
    QJsonArray splitReactionMessages(const QJsonArray& msgs, bool isGroup, bool live);
    static QHash<QString, QString> globalIdMapOf(const QJsonValue& data);
    void decryptGlobalIds(const QStringList& globalIds, Callback cb);
    void encryptToGlobalIds(const QStringList& ids, Callback cb);
    QString lastSyncV2ReleaseReqId() const { return m_syncV2ReleaseReqId; }

private:
    QString serviceUrl(const QString& service) const;
    void sendApi(const QString& service, const QString& path, bool post, const QJsonObject& params, Callback cb,
                 const QHash<QString, QString>& extraQuery, int hostIndex);
    void pullServerQueues();
    void logRealtime(const QString& line) const;
    void handleControls(const QJsonArray& controls);
    void emitReactionArrays(const QJsonObject& data, bool users, bool groups, bool live);
    void emitMessageBuckets(const QJsonObject& data, bool isOld);
    QUrl makeUrl(const QString& base, const QList<QPair<QString, QString>>& query, bool withVersion = true) const;
    void applyHeaders(QNetworkRequest& req, bool isPost = false) const;
    void handleApiReply(QNetworkReply* reply, Callback cb);
    void postMultipartFile(const QString& url, const QJsonObject& params, const QByteArray& content, Callback cb);
    void requestServerInfo(int retryCount = 0, bool signAll = false);
    void sendWs(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey = QStringLiteral("req_id"));
    void enqueuePendingWsFrame(int cmd, int subCmd, QJsonObject data, const QString& reqIdKey);
    void scheduleWsReconnect();
    void onWsBinary(const QByteArray& frame);
#ifdef SEN_TESTING
public:
    void injectWsBinaryForTesting(const QByteArray& frame) { onWsBinary(frame); }
    void handleControlsForTesting(const QJsonArray& controls) { handleControls(controls); }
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
                      const QString& thumbPath = QString(), ProgressCallback progress = {});
    static QJsonObject globalIdDecryptParams(const QStringList& globalIds);
    void sendVideoForward(const QString& threadId, bool isGroup, const QString& videoUrl, const QString& thumbPath,
                          int width, int height, qint64 durationMs, qint64 fileSize, const QString& caption,
                          qint64 clientId, qint64 ttl, Callback cb);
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
    QJsonObject m_extraVer;
    int m_drSupportMaintenance = 0;
    int m_drBucketId = 0;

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
    int m_wsRequestId{0};
    QString m_syncV2ReqId;
    QString m_syncV2ReleaseReqId;
    QList<QPair<int, int>> m_serverQueues;
    QList<PendingWsFrame> m_pendingWsFrames;
    QHash<int, int> m_pullPages;
    QSet<int> m_unhandledCmdsLogged;
    QString m_wsAttempt;
    QHash<QString, int> m_preferredHost;
    QHash<QString, std::function<void(const QJsonObject& fileData)>> m_uploadWaiters;
    QHash<QString, QJsonObject> m_earlyFileDone;
};

}
