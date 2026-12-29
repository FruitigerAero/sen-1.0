#pragma once

#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <functional>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <memory>

class QMediaPlayer;
class QNetworkAccessManager;

#include "models/conversation_model.h"
#include "models/message_model.h"
#include "models/contact_model.h"

#include "call/call_bridge.h"
#include "offline/offline_store.h"
#include "network/zalo_api_client.h"
#include "network/group_admin.h"
#include "network/label_manager.h"
#include "network/sticker_store.h"
#include "network/gif_store.h"
#include "network/pin_board.h"
#include "network/draft_and_reply_later_store.h"
#include "network/deep_link.h"
#include "models/rich_composer.h"
#include "models/message_search_model.h"
#include "models/emoji_catalog.h"
#include "models/custom_emoji_store.h"
#include "platform/sound_engine.h"

#include "media/voice_recorder.h"
#include "platform/app_lock.h"
#include "platform/shortcut_map.h"
#include "platform/storage_manager.h"

namespace Sen::Core::Platform { class DesktopNotifications; class SystemTrayController; class PrintPortal; class MediaControls; }

namespace Sen::Core::Sync { class MobileHistorySync; }

namespace Sen::Core::Network {

class GifStore;

class ZaloClient : public QObject {
    Q_OBJECT

    Q_PROPERTY(Sen::Core::Offline::ZaloOfflineStore* offlineStore READ offlineStore CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Network::ZaloApiClient* apiClient READ apiClient CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Call::CallBridge* calls READ calls CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Media::VoiceRecorder* voiceRecorder READ voiceRecorder CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Platform::ShortcutMap* shortcuts READ shortcuts CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Platform::AppLock* appLock READ appLock CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Platform::StorageManager* storage READ storage CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Network::GroupAdmin* groupAdmin READ groupAdmin CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Network::LabelManager* labels READ labels CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Network::StickerStore* stickers READ stickers CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Network::GifStore* gifs READ gifs CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Models::EmojiCatalog* emojis READ emojis CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Models::CustomEmojiStore* customEmojis READ customEmojis CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Network::PinBoard* pins READ pins CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Models::MessageSearchModel* messageSearch READ messageSearch CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Models::MessageSearchModel* peopleSearch READ peopleSearch CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Models::MessageSearchModel* hiddenSearch READ hiddenSearch CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Models::MessageSearchModel* fileSearch READ fileSearch CONSTANT FINAL)
    Q_PROPERTY(bool sidebarLookupBusy READ sidebarLookupBusy NOTIFY sidebarLookupChanged FINAL)
    Q_PROPERTY(QString sidebarLookupError READ sidebarLookupError NOTIFY sidebarLookupChanged FINAL)
    Q_PROPERTY(QVariantMap sidebarLookupUser READ sidebarLookupUser NOTIFY sidebarLookupChanged FINAL)
    Q_PROPERTY(bool sidebarLookupHasResult READ sidebarLookupHasResult NOTIFY sidebarLookupChanged FINAL)
    Q_PROPERTY(bool hasHiddenPin READ hasHiddenPin NOTIFY hiddenPinChanged FINAL)
    Q_PROPERTY(bool hiddenUnread READ hiddenUnread NOTIFY hiddenUnreadChanged FINAL)
    Q_PROPERTY(Sen::Core::Models::RichComposer* composer READ composer CONSTANT FINAL)
    Q_PROPERTY(bool showSyncPrompt READ showSyncPrompt NOTIFY syncPromptChanged FINAL)
    Q_PROPERTY(bool gapSyncPrompt READ gapSyncPrompt NOTIFY syncPromptChanged FINAL)

    Q_PROPERTY(bool isLoggedIn READ isLoggedIn NOTIFY loginStateChanged FINAL)
    Q_PROPERTY(bool isRestoringSession READ isRestoringSession NOTIFY restoringSessionChanged FINAL)
    Q_PROPERTY(QString currentUserName READ currentUserName NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(QString myUid READ myUid NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(QString currentUserAvatar READ currentUserAvatar NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(bool isOfflineMode READ isOfflineMode NOTIFY offlineModeChanged FINAL)
    Q_PROPERTY(bool isLoggingIn READ isLoggingIn NOTIFY loginStateChanged FINAL)
    Q_PROPERTY(bool hasLoginError READ hasLoginError NOTIFY loginStatusChanged FINAL)
    Q_PROPERTY(QString loginStatusMessage READ loginStatusMessage NOTIFY loginStatusChanged FINAL)
    Q_PROPERTY(QString qrImageUrl READ qrImageUrl NOTIFY qrCodeChanged FINAL)
    Q_PROPERTY(int qrSecondsRemaining READ qrSecondsRemaining NOTIFY qrTimerTick FINAL)
    Q_PROPERTY(int qrSize READ qrSize NOTIFY qrMatrixChanged FINAL)
    Q_PROPERTY(QVariantList qrMatrix READ qrMatrix NOTIFY qrMatrixChanged FINAL)
    Q_PROPERTY(int qrLoginStep READ qrLoginStep NOTIFY qrLoginStepChanged FINAL)
    Q_PROPERTY(QString scannedUserName READ scannedUserName NOTIFY qrLoginStepChanged FINAL)
    Q_PROPERTY(QString scannedUserAvatar READ scannedUserAvatar NOTIFY qrLoginStepChanged FINAL)

    Q_PROPERTY(QString currentConversationId READ currentConversationId NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(QString currentConversationName READ currentConversationName NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(QString currentConversationAvatar READ currentConversationAvatar NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationIsGroup READ currentConversationIsGroup NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationIsCloud READ currentConversationIsCloud NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationIsOfficial READ currentConversationIsOfficial NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationCanCall READ currentConversationCanCall NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationCanCreateGroup READ currentConversationCanCreateGroup NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationCanShareContact READ currentConversationCanShareContact NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(QString composerLockReason READ composerLockReason NOTIFY composerStateChanged FINAL)
    Q_PROPERTY(bool composerLockDeletable READ composerLockDeletable NOTIFY composerStateChanged FINAL)
    Q_PROPERTY(int currentConversationMemberCount READ currentConversationMemberCount NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationPinned READ currentConversationPinned NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationMuted READ currentConversationMuted NOTIFY currentConversationChanged FINAL)
    Q_PROPERTY(bool currentConversationIsOnline READ currentConversationIsOnline NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(int presenceRevision READ presenceRevision NOTIFY presenceChanged FINAL)
    Q_PROPERTY(bool isLoadingHistory READ isLoadingHistory NOTIFY historyLoadingChanged FINAL)
    Q_PROPERTY(bool isSyncing READ isSyncing NOTIFY syncStateChanged FINAL)
    Q_PROPERTY(QString myCloudId READ myCloudId NOTIFY userProfileChanged FINAL)
    Q_PROPERTY(QString currentConversationStatus READ currentConversationStatus NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(bool currentConversationIsTyping READ currentConversationIsTyping NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(bool currentConversationHasPresence READ currentConversationHasPresence NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(QVariantList uploads READ uploads NOTIFY uploadsChanged FINAL)
    Q_PROPERTY(bool isConnected READ isConnected NOTIFY connectionStateChanged FINAL)
    Q_PROPERTY(QStringList currentMentionIds READ currentMentionIds NOTIFY currentMentionsChanged FINAL)
    Q_PROPERTY(QString pendingDeleteConversation READ pendingDeleteConversation NOTIFY pendingDeleteChanged FINAL)
    Q_PROPERTY(int fileStateRevision READ fileStateRevision NOTIFY fileStatesChanged FINAL)
    Q_PROPERTY(int composerUrgency READ composerUrgency WRITE setComposerUrgency NOTIFY composerUrgencyChanged FINAL)
    Q_PROPERTY(QString downloadDirectory READ downloadDirectory NOTIFY settingsChanged FINAL)
    Q_PROPERTY(int brokenMediaRevision READ brokenMediaRevision NOTIFY brokenMediaChanged FINAL)
    Q_PROPERTY(int imageRetryRevision READ imageRetryRevision NOTIFY imageRetryRequested FINAL)
    Q_PROPERTY(int stickerRevision READ stickerRevision NOTIFY stickerRevisionChanged FINAL)
    Q_PROPERTY(Sen::Core::Models::ConversationModel* conversationModel READ conversationModel CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Models::MessageModel* messageModel READ messageModel CONSTANT FINAL)
    Q_PROPERTY(Sen::Core::Models::ContactModel* contactModel READ contactModel CONSTANT FINAL)
    Q_PROPERTY(QString appLanguage READ appLanguage WRITE setAppLanguage NOTIFY appLanguageChanged FINAL)

    Q_PROPERTY(bool showSettingsModal READ showSettingsModal WRITE setShowSettingsModal NOTIFY settingsModalChanged FINAL)
    Q_PROPERTY(QString settingsInitialTab READ settingsInitialTab NOTIFY settingsModalChanged FINAL)
    Q_PROPERTY(bool showUserProfileModal READ showUserProfileModal WRITE setShowUserProfileModal NOTIFY userProfileModalChanged FINAL)
    Q_PROPERTY(int profileOriginGlobalX READ profileOriginGlobalX NOTIFY userProfileModalChanged FINAL)
    Q_PROPERTY(int profileOriginGlobalY READ profileOriginGlobalY NOTIFY userProfileModalChanged FINAL)
    Q_PROPERTY(bool showAddFriendModal READ showAddFriendModal WRITE setShowAddFriendModal NOTIFY addFriendModalChanged FINAL)
    Q_PROPERTY(bool showCreateGroupModal READ showCreateGroupModal WRITE setShowCreateGroupModal NOTIFY createGroupModalChanged FINAL)
    Q_PROPERTY(bool showConversationInfo READ showConversationInfo WRITE setShowConversationInfo NOTIFY conversationInfoChanged FINAL)
    Q_PROPERTY(bool showForwardModal READ showForwardModal WRITE setShowForwardModal NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(QString forwardSourceMsgId READ forwardSourceMsgId NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(QString forwardSourcePreview READ forwardSourcePreview NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(QString forwardMode READ forwardMode NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(QString forwardCardUid READ forwardCardUid NOTIFY forwardModalChanged FINAL)
    Q_PROPERTY(bool showCreatePollModal READ showCreatePollModal WRITE setShowCreatePollModal NOTIFY createPollModalChanged FINAL)
    Q_PROPERTY(qint64 pollDialogId READ pollDialogId NOTIFY pollDialogChanged FINAL)
    Q_PROPERTY(bool pollDialogVoters READ pollDialogVoters NOTIFY pollDialogChanged FINAL)
    Q_PROPERTY(int pollRevision READ pollRevision NOTIFY pollRevisionChanged FINAL)
    Q_PROPERTY(bool convertEmoticons READ convertEmoticons WRITE setConvertEmoticons NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString currentNavigationTab READ currentNavigationTab WRITE setCurrentNavigationTab NOTIFY navigationTabChanged FINAL)


    Q_PROPERTY(QString profileUserId READ profileUserId NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(bool profileIsSelf READ profileIsSelf NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(bool profileIsOnline READ profileIsOnline NOTIFY conversationStatusChanged FINAL)
    Q_PROPERTY(QString profileDisplayName READ profileDisplayName NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(QString profileZaloName READ profileZaloName NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(QString profileAvatar READ profileAvatar NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(QString profileFullAvatar READ profileFullAvatar NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(QString profileCover READ profileCover NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(int profileGender READ profileGender NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(QString profileDob READ profileDob NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(QString profileBio READ profileBio NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(QString profilePhone READ profilePhone NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(bool profileIsFriend READ profileIsFriend NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(bool profileIsOfficial READ profileIsOfficial NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(bool profileIsBlocked READ profileIsBlocked NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(bool profileIsInactive READ profileIsInactive NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(bool currentConversationBlocked READ currentConversationBlocked NOTIFY composerStateChanged FINAL)

    Q_PROPERTY(int mobileSyncState READ mobileSyncState NOTIFY mobileSyncStateChanged FINAL)
    Q_PROPERTY(QString mobileSyncStatus READ mobileSyncStatus NOTIFY mobileSyncStateChanged FINAL)
    Q_PROPERTY(int mobileSyncProgress READ mobileSyncProgress NOTIFY mobileSyncProgressChanged FINAL)
    Q_PROPERTY(bool autoSyncOnStartup READ autoSyncOnStartup WRITE setAutoSyncOnStartup NOTIFY settingsChanged FINAL)

    Q_PROPERTY(QVariantMap replyTarget READ replyTarget NOTIFY replyTargetChanged FINAL)
    Q_PROPERTY(QVariantList replyLater READ replyLater NOTIFY replyLaterChanged FINAL)
    Q_PROPERTY(QVariantList scheduledMessages READ scheduledMessages NOTIFY scheduledMessagesChanged FINAL)
    Q_PROPERTY(bool historyExhausted READ historyExhausted NOTIFY historyLoadingChanged FINAL)
    Q_PROPERTY(bool notifyNewMessage READ notifyNewMessage WRITE setNotifyNewMessage NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool notifyReactions READ notifyReactions WRITE setNotifyReactions NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool notifyFriendRequests READ notifyFriendRequests WRITE setNotifyFriendRequests NOTIFY settingsChanged FINAL)
    Q_PROPERTY(int unreadFriendRequestCount READ unreadFriendRequestCount NOTIFY unreadFriendRequestCountChanged FINAL)
    Q_PROPERTY(QStringList currentUnreadReactionIds READ currentUnreadReactionIds NOTIFY unreadReactionsChanged FINAL)
    Q_PROPERTY(int currentUnreadReactionCount READ currentUnreadReactionCount NOTIFY unreadReactionsChanged FINAL)
    Q_PROPERTY(QString currentUnreadReactionIcon READ currentUnreadReactionIcon NOTIFY unreadReactionsChanged FINAL)
    Q_PROPERTY(bool notifySound READ notifySound WRITE setNotifySound NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool pinnedSectionCollapsed READ pinnedSectionCollapsed WRITE setPinnedSectionCollapsed NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool pinnedSectionExpanded READ pinnedSectionExpanded WRITE setPinnedSectionExpanded NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool antiPeeking READ antiPeeking WRITE setAntiPeeking NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString defaultReaction READ defaultReaction WRITE setDefaultReaction NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString defaultReactionEmoji READ defaultReactionEmoji NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString chatBackgroundMode READ chatBackgroundMode WRITE setChatBackgroundMode NOTIFY settingsChanged FINAL)
    Q_PROPERTY(qreal chatBackgroundOpacity READ chatBackgroundOpacity WRITE setChatBackgroundOpacity NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString chatBackgroundImage READ chatBackgroundImage NOTIFY chatBackgroundImageChanged FINAL)
    Q_PROPERTY(QString currentConversationBackground READ currentConversationBackground NOTIFY currentConversationBackgroundChanged FINAL)
    Q_PROPERTY(bool showLabelFolders READ showLabelFolders WRITE setShowLabelFolders NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString labelFolderStyle READ labelFolderStyle WRITE setLabelFolderStyle NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString labelFolderBadge READ labelFolderBadge WRITE setLabelFolderBadge NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool labelFolderShowCount READ labelFolderShowCount WRITE setLabelFolderShowCount NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString currentDeviceSummary READ currentDeviceSummary CONSTANT FINAL)
    Q_PROPERTY(bool hardwareAcceleration READ hardwareAcceleration WRITE setHardwareAcceleration NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool hardwareAccelerationRestartRequired READ hardwareAccelerationRestartRequired NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool hardwareAccelerationFailed READ hardwareAccelerationFailed NOTIFY settingsChanged FINAL)
    Q_PROPERTY(QString renderBackendChoice READ renderBackendChoice WRITE setRenderBackendChoice NOTIFY settingsChanged FINAL)
    Q_PROPERTY(int vulkanSupport READ vulkanSupport NOTIFY vulkanSupportChanged FINAL)
    Q_PROPERTY(QString rendererBackend READ rendererBackend NOTIFY appLanguageChanged FINAL)
    Q_PROPERTY(bool multimediaAvailable READ multimediaAvailable CONSTANT FINAL)
    Q_PROPERTY(bool effectsAvailable READ effectsAvailable CONSTANT FINAL)
    Q_PROPERTY(bool startHiddenInTray READ startHiddenInTray WRITE setStartHiddenInTray NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool closeToTray READ closeToTray WRITE setCloseToTray NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool startWithSystem READ startWithSystem WRITE setStartWithSystem NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool trayAvailable READ trayAvailable NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool launchHidden READ launchHidden CONSTANT FINAL)

    Q_PROPERTY(bool blockTyping READ blockTyping WRITE setBlockTyping NOTIFY privacySettingsChanged FINAL)
    Q_PROPERTY(bool blockDelivered READ blockDelivered WRITE setBlockDelivered NOTIFY privacySettingsChanged FINAL)
    Q_PROPERTY(bool blockSeen READ blockSeen WRITE setBlockSeen NOTIFY privacySettingsChanged FINAL)

    Q_PROPERTY(QString selectedRingtone READ selectedRingtone WRITE setSelectedRingtone NOTIFY soundSettingsChanged FINAL)
    Q_PROPERTY(QString selectedNotiSound READ selectedNotiSound WRITE setSelectedNotiSound NOTIFY soundSettingsChanged FINAL)
    Q_PROPERTY(bool isPreviewPlaying READ isPreviewPlaying NOTIFY previewPlayingChanged FINAL)
    Q_PROPERTY(QString currentPreviewSound READ currentPreviewSound NOTIFY previewPlayingChanged FINAL)
    Q_PROPERTY(QString currentPreviewType READ currentPreviewType NOTIFY previewPlayingChanged FINAL)

    Q_PROPERTY(QVariantList quickMessages READ quickMessages NOTIFY quickMessagesChanged FINAL)
    Q_PROPERTY(QString playingVoiceId READ playingVoiceId NOTIFY voicePlaybackChanged FINAL)
    Q_PROPERTY(qint64 voicePosition READ voicePosition NOTIFY voicePlaybackChanged FINAL)
    Q_PROPERTY(qint64 voiceDuration READ voiceDuration NOTIFY voicePlaybackChanged FINAL)
    Q_PROPERTY(qreal voicePlaybackRate READ voicePlaybackRate WRITE setVoicePlaybackRate NOTIFY voicePlaybackChanged FINAL)
    Q_PROPERTY(bool voicePaused READ voicePaused NOTIFY voicePlaybackChanged FINAL)

    Q_PROPERTY(bool showOnlineStatus READ showOnlineStatus NOTIFY serverSettingsChanged FINAL)
    Q_PROPERTY(bool displaySeenStatus READ displaySeenStatus NOTIFY serverSettingsChanged FINAL)
    Q_PROPERTY(bool displayOnRecommendFriend READ displayOnRecommendFriend NOTIFY serverSettingsChanged FINAL)

    Q_PROPERTY(QVariantList groupInvites READ groupInvites NOTIFY groupInvitesChanged FINAL)
    Q_PROPERTY(QVariantList friendRecommendations READ friendRecommendations NOTIFY friendRecommendationsChanged FINAL)
    Q_PROPERTY(QVariantList profileRelatedGroups READ profileRelatedGroups NOTIFY currentProfileChanged FINAL)
    Q_PROPERTY(QVariantList cachedSystemSounds READ cachedSystemSounds NOTIFY systemSoundsChanged FINAL)
    Q_PROPERTY(bool addFriendViaPhone READ addFriendViaPhone NOTIFY serverSettingsChanged FINAL)
    Q_PROPERTY(bool addFriendViaQr READ addFriendViaQr NOTIFY serverSettingsChanged FINAL)
    Q_PROPERTY(bool addFriendViaGroup READ addFriendViaGroup NOTIFY serverSettingsChanged FINAL)
    Q_PROPERTY(bool splitPriorityInbox READ splitPriorityInbox WRITE setSplitPriorityInbox NOTIFY serverSettingsChanged FINAL)
    Q_PROPERTY(bool receiveStrangerMessage READ receiveStrangerMessage NOTIFY serverSettingsChanged FINAL)
    Q_PROPERTY(bool acceptStrangerCall READ acceptStrangerCall NOTIFY serverSettingsChanged FINAL)
    Q_PROPERTY(QVariantList reminders READ reminders NOTIFY remindersChanged FINAL)
    Q_PROPERTY(bool isLoadingReminders READ isLoadingReminders NOTIFY remindersChanged FINAL)
    Q_PROPERTY(QVariantList sentFriendRequests READ sentFriendRequests NOTIFY sentFriendRequestsChanged FINAL)
    Q_PROPERTY(QVariantList myAvatarHistory READ myAvatarHistory NOTIFY myAvatarHistoryChanged FINAL)

public:
    QVariantList sentFriendRequests() const { return m_sentFriendRequests; }
    QVariantList myAvatarHistory() const { return m_myAvatarHistory; }
    static inline ZaloClient* s_instance = nullptr;
    explicit ZaloClient(QObject* parent = nullptr);

    bool isLoggedIn() const { return m_isLoggedIn; }
    bool isRestoringSession() const { return m_restoringSession; }
    QString currentUserName() const { return m_userName; }
    QString currentUserAvatar() const { return m_userAvatar; }
    bool isOfflineMode() const { return m_isOfflineMode; }
    bool isLoggingIn() const { return m_isLoggingIn; }
    bool hasLoginError() const { return m_hasLoginError; }
    QString loginStatusMessage() const { return m_loginStatusMessage; }
    QString qrImageUrl() const { return m_qrImageUrl; }
    int qrSecondsRemaining() const { return m_qrSecondsRemaining; }
    int qrSize() const { return m_qrSize; }
    QVariantList qrMatrix() const { return m_qrMatrix; }
    int qrLoginStep() const { return m_qrLoginStep; }
    QString scannedUserName() const { return m_scannedUserName; }
    QString scannedUserAvatar() const { return m_scannedUserAvatar; }

    QString currentConversationId() const { return m_currentConvId; }
    QString currentConversationName() const { return m_currentConvName; }
    QString currentConversationAvatar() const { return m_currentConvAvatar; }
    QString currentConversationBackground() const;
    bool currentConversationIsGroup() const;
    bool currentConversationIsCloud() const;
    bool currentConversationIsOfficial() const;
    bool currentConversationCanCall() const;
    bool currentConversationCanCreateGroup() const;
    bool currentConversationCanShareContact() const;
    bool isOfficialOrSystemAccount(const QString& id, const QString& name) const;
    QString composerLockReason() const;
    QString composerLockReasonFor(const QString& convId) const;
    bool composerLockDeletable() const { return m_readOnlyThreads.contains(m_currentConvId); }
    bool isStrangerLocked(const QString& id) const;
    bool noteSendFailure(const QString& convId, int code, const QJsonValue& data);
    bool isThreadReadOnly(const QString& id) const { return m_readOnlyThreads.contains(id); }
    int currentConversationMemberCount() const;
    bool currentConversationPinned() const;
    bool currentConversationMuted() const;
    bool currentConversationIsOnline() const;
    int presenceRevision() const { return m_presenceRevision; }
    Q_INVOKABLE bool isUserOnline(const QString& uid) const;
    Q_INVOKABLE QString onlinePlatform(const QString& uid) const;
    Q_INVOKABLE int onlineMemberCount(const QString& groupId);
    Q_INVOKABLE void probeThreadHistory(const QString& threadId, const QString& cursor);
    Q_INVOKABLE void fetchMessageById(const QString& msgId, const QString& convId = QString());
    Q_INVOKABLE void debugApiCall(const QString& service, const QString& path, const QString& paramsJson);
    Q_INVOKABLE void applyVideoPitch(const QString& url, double pitchRatio);
    Q_INVOKABLE void downloadVideoConfigured(const QString& url, int height, double speed, double pitchRatio);
    // True once we've probed this person and they are not currently active.
    Q_INVOKABLE bool isUserInactive(const QString& uid) const;
    // Fallback presence source: probe lastOnline for visible people.  Used
    // because Zalo retired /api/social/friend/onlines on some sessions.
    Q_INVOKABLE void probePresence(const QStringList& ids);
    bool isLoadingHistory() const { return m_loadingHistory; }
    bool isSyncing() const { return m_syncing; }
    QString myCloudId() const;
    QString currentConversationStatus() const;
    bool currentConversationIsTyping() const;
    bool currentConversationHasPresence() const;
    QVariantList uploads() const { return m_uploads; }
    Q_INVOKABLE void cancelUpload(const QString& localId);
    Platform::SoundEngine* soundEngine() const { return m_sound; }
    Call::CallBridge* calls() const { return m_calls; }
    Media::VoiceRecorder* voiceRecorder() const { return m_voiceRecorder; }
    Platform::ShortcutMap* shortcuts() const { return m_shortcuts; }
    Platform::AppLock* appLock() const { return m_appLock; }
    Platform::StorageManager* storage() const { return m_storage; }
    GroupAdmin* groupAdmin() const { return m_groupAdmin; }
    LabelManager* labels() const { return m_labelManager; }
    StickerStore* stickers() const { return m_stickerStore; }
    GifStore* gifs() const { return m_gifStore; }
    Models::EmojiCatalog* emojis() const { return m_emojiCatalog; }
    Models::CustomEmojiStore* customEmojis() const { return m_customEmojiStore; }
    PinBoard* pins() const { return m_pinBoard; }
    Models::MessageSearchModel* messageSearch() const { return m_messageSearch; }
    Models::MessageSearchModel* fileSearch() const { return m_fileSearch; }
    Models::MessageSearchModel* peopleSearch() const { return m_peopleSearch; }
    Models::MessageSearchModel* hiddenSearch() const { return m_hiddenSearch; }
    bool hasHiddenPin() const { return !m_hiddenPinHash.isEmpty(); }
    bool hiddenUnread() const { return m_hiddenUnread; }
    static QString hiddenPinDigest(const QString& pin);
    static bool isReparsedOnLoad(const QString& msgType);
    static bool isGoneError(const QString& error);
    static bool storeOnlyIngest(bool resident, bool cacheUsable, bool phoneImport);
    QString myUid() const { return m_myUid; }
    Models::RichComposer* composer() const { return m_composer; }
    bool showSyncPrompt() const { return m_showSyncPrompt; }
    bool gapSyncPrompt() const { return m_gapSyncPromptActive; }
    Q_INVOKABLE void acceptSyncPrompt();
    Q_INVOKABLE void dismissSyncPrompt(bool permanently);
    bool shouldOfferMobileSync() const;
    bool hasPartialSyncMarker() const;
    void maybeOfferMobileSync();
    void maybeOfferGapSync();
    void maybeAutoStartMobileSync();
    void maybeFallbackToPhoneSync();
    static bool shouldAutoStartMobileSync(bool enabled, bool loggedIn, bool syncRunning, bool alreadyAttempted,
                                          bool phoneSynced, bool hasGap, qint64 lastSyncMs,
                                          qint64 lastAutoSyncMs, qint64 retryAfterMs, qint64 nowMs);
    Q_INVOKABLE void selectAdjacentConversation(int delta);
    Q_INVOKABLE void openPinnedConversation(int n);
    void sendVoiceMessage(const QString& convId, const QString& filePath, int durationMs);
    Q_INVOKABLE void startVoiceCall();
    Q_INVOKABLE void startVideoCall();
    Q_INVOKABLE void startGroupCall(bool isVideo = false);
    bool isConnected() const { return m_isConnected; }

    Models::ConversationModel* conversationModel() const { return m_conversationModel; }
    Models::MessageModel* messageModel() const { return m_messageModel; }
    Models::ContactModel* contactModel() const { return m_contactModel; }

    QString appLanguage() const { return m_appLanguage; }
    Q_INVOKABLE void setAppLanguage(const QString& lang);

    Q_INVOKABLE void openConversationWithContact(const QString& id, const QString& name, const QString& avatarUrl);
    Offline::ZaloOfflineStore* offlineStore() const { return m_offlineStore; }
    // Clears stored message data only (keeps owner id, sync flags and cursor)
    // and refreshes the open chat from the now-empty cache.
    Q_INVOKABLE qint64 clearOfflineMessages();
    // Feeds the persisted lastActionId replay cursor back into the session so
    // the startup preload replays actions missed while Sen was closed
    // instead of returning only a per-thread snapshot.
    void restoreFetchCursor();
    // True while an initial history fetch has not yet reached the newest
    // cached message: another older page must be fetched to close the gap.
    // Bounded per chat (follow-up pages) and per startup (all chats), and
    // follow-up requests are spaced by kGapFillDelayMs.
    static constexpr int kGapFillMaxPagesPerChat = 20;
    static constexpr int kGapFillMaxPagesPerStartup = 100;
    static constexpr int kGapFillDelayMs = 300;
    static constexpr int kPreloadMaxPages = 10;
    static constexpr int kPreloadMaxRetries = 3;
    static bool shouldContinueGapFill(qint64 oldestFetchedTs, qint64 newestCachedTs, int pagesFetched,
                                      int startupFollowUps, bool exhausted);
    static constexpr int kCacheParseVersion = 8;
    ZaloApiClient* apiClient() const { return m_apiClient; }

    bool showSettingsModal() const { return m_showSettingsModal; }
    void setShowSettingsModal(bool show);
    QString settingsInitialTab() const { return m_settingsInitialTab; }

    bool showUserProfileModal() const { return m_showUserProfileModal; }
    void setShowUserProfileModal(bool show);
    int profileOriginGlobalX() const { return m_profileOriginGlobalX; }
    int profileOriginGlobalY() const { return m_profileOriginGlobalY; }

    QString profileUserId() const;
    bool profileIsSelf() const;
    bool profileIsOnline() const;
    QString profileDisplayName() const;
    QString profileZaloName() const;
    QString profileAvatar() const;
    QString profileFullAvatar() const;
    QString profileCover() const;
    Q_INVOKABLE QString fullAvatarOf(const QString& threadId) const;
    Q_INVOKABLE void requestFullAvatar(const QString& threadId);
    int profileGender() const;
    QString profileDob() const;
    QString profileBio() const;
    QString profilePhone() const;
    bool profileIsFriend() const;
    bool profileIsOfficial() const;
    static bool isOfficialAccountForTesting(const QJsonObject& user);
    bool isOfficialIdForTesting(const QString& id) const { return m_officialIds.contains(id); }
    bool profileIsBlocked() const;
    bool profileIsInactive() const;
    bool currentConversationBlocked() const;
    static QString undoTargetOf(const QJsonObject& msg);
    static QString backgroundOf(const QJsonObject& profile);
    void noteAccountFlagsForTesting(const QString& uid, const QJsonObject& profile) { noteAccountFlags(uid, profile); }
    int residentThreadCountForTesting() const { return int(m_residentThreads.size()); }
    int rawMessageCountForTesting() const { return int(m_rawMessages.size()); }
    Q_INVOKABLE void trimMemoryForBackground();
    Q_INVOKABLE void requestMemoryTrim();
    void setWindowVisible(bool visible);
    void setWindowViewing(bool viewing);
    bool windowViewingForTesting() const { return m_windowViewing; }

    bool showAddFriendModal() const { return m_showAddFriendModal; }
    void setShowAddFriendModal(bool show);

    bool showCreateGroupModal() const { return m_showCreateGroupModal; }
    void setShowCreateGroupModal(bool show);

    bool showConversationInfo() const { return m_showConversationInfo; }
    void setShowConversationInfo(bool show);

    bool showForwardModal() const { return m_showForwardModal; }
    void setShowForwardModal(bool show);
    QString forwardSourceMsgId() const { return m_forwardSourceMsgId; }
    QString forwardSourcePreview() const { return m_forwardSourcePreview; }
    Q_INVOKABLE void openForwardModal(const QString& msgId, const QString& previewText = QString());
    Q_INVOKABLE void closeForwardModal();
    QString forwardMode() const { return m_forwardMode; }
    QString forwardCardUid() const { return m_forwardCardUid; }
    Q_INVOKABLE void openShareCard(const QString& userId, const QString& name);
    Q_INVOKABLE void openSendCardPicker();
    Q_INVOKABLE QVariantList friendsForCard(const QString& query = QString()) const;
    Q_INVOKABLE QVariantList conversationsForForward(const QString& query = QString()) const;
    Q_INVOKABLE void forwardMessage(const QString& targetThreadId, const QString& msgId);

    bool showCreatePollModal() const { return m_showCreatePollModal; }
    void setShowCreatePollModal(bool show);
    Q_INVOKABLE void openCreatePollModal();
    Q_INVOKABLE void closeCreatePollModal();
    Q_INVOKABLE void createPoll(const QString& groupId, const QString& question, const QStringList& options,
                                const QVariantMap& settings);
    Q_INVOKABLE QString pollDraftError(const QString& question, const QStringList& options) const;
    Q_INVOKABLE void submitPollChoices(qint64 pollId, const QVariantList& selectedIds, const QStringList& newOptions,
                                       const QVariantList& newVoted);
    Q_INVOKABLE void openPollDialog(qint64 pollId, const QString& groupId, bool voters = false);
    Q_INVOKABLE void closePollDialog();
    Q_INVOKABLE QVariantMap pollView(qint64 pollId) const;
    Q_INVOKABLE bool pollCanPick(qint64 pollId) const;
    Q_INVOKABLE bool pollJoined(qint64 pollId) const;
    Q_INVOKABLE bool pollMultiChoice(qint64 pollId) const;
    qint64 pollDialogId() const { return m_pollDialogId; }
    bool pollDialogVoters() const { return m_pollDialogVoters; }
    int pollRevision() const { return m_pollRevision; }
    using PersonLookup = std::function<QPair<QString, QString>(const QString& uid)>;
    static QVariantMap buildPollView(const QJsonObject& detail, const QString& myUid, bool canManage, qint64 nowMs,
                                     const PersonLookup& person);
    static QString pollDraftCode(const QString& question, const QStringList& options);
    static QString pollTemplateText(const QString& raw);
    Q_INVOKABLE void sharePoll(qint64 pollId);
    Q_INVOKABLE void lockPoll(qint64 pollId);

    Q_INVOKABLE void changeGroupName(const QString& groupId, const QString& newName);
    Q_INVOKABLE void removeMemberFromGroup(const QString& groupId, const QString& memberId);
    Q_INVOKABLE void leaveGroup(const QString& groupId, bool silent = false);

    Q_INVOKABLE bool pasteClipboardToDraft();
    Q_INVOKABLE void parkDraftAttachments(const QString& convId, const QVariantList& rows);
    Q_INVOKABLE QVariantList takeParkedAttachments(const QString& convId);
    Q_INVOKABLE QVariantMap fileInfoForUrl(const QString& fileUrlOrPath);

    Q_INVOKABLE void changeFriendAlias(const QString& friendId, const QString& newAlias);
    Q_INVOKABLE void sendContactCard(const QString& targetThreadId, const QString& contactId, const QString& contactName, const QString& phone = QString());

    int mobileSyncState() const { return m_mobileSyncState; }
    QString mobileSyncStatus() const { return m_mobileSyncStatus; }
    int mobileSyncProgress() const { return m_mobileSyncProgress; }
    bool autoSyncOnStartup() const { return m_autoSyncOnStartup; }
    void setAutoSyncOnStartup(bool val);
    Q_INVOKABLE void requestMobileSync();
    Q_INVOKABLE void cancelMobileSync();

    QString currentNavigationTab() const { return m_currentNavigationTab; }
    Q_INVOKABLE void setCurrentNavigationTab(const QString& tab);

    bool notifyNewMessage() const { return m_notifyNewMessage; }
    bool notifyReactions() const { return m_notifyReactions; }
    Q_INVOKABLE void setNotifyReactions(bool on);
    bool notifyFriendRequests() const { return m_notifyFriendRequests; }
    Q_INVOKABLE void setNotifyFriendRequests(bool on);
    Q_INVOKABLE void openFriendRequests();
    int unreadFriendRequestCount() const { return m_unreadFriendRequestCount; }
    Q_INVOKABLE void markFriendRequestsSeen();
    QStringList currentUnreadReactionIds() const { return m_currentUnreadReactionIds; }
    int currentUnreadReactionCount() const { return int(m_currentUnreadReactionIds.size()); }
    QString currentUnreadReactionIcon() const { return m_currentUnreadReactionIcon; }
    Q_INVOKABLE QString nextUnreadReactionMsgId() const;
    Q_INVOKABLE void markReactionsSeen(const QString& msgId);
    void setNotifyNewMessage(bool val);

    bool notifySound() const { return m_notifySound; }
    bool pinnedSectionCollapsed() const { return m_pinnedSectionCollapsed; }
    void setPinnedSectionCollapsed(bool val);
    bool pinnedSectionExpanded() const { return m_pinnedSectionExpanded; }
    void setPinnedSectionExpanded(bool val);
    bool antiPeeking() const { return m_antiPeeking; }
    bool splitPriorityInbox() const { return m_serverSettings.value(QStringLiteral("archivedChatStatus"), 1) != 0; }
    void setSplitPriorityInbox(bool enabled);
    Q_INVOKABLE void setAntiPeeking(bool val);
    Q_INVOKABLE void confirmAntiPeeking(bool val);
    QVariantMap replyTarget() const { return m_replyTarget; }
    QVariantList replyLater() const { return m_draftAndReplyLaterStore->replyLater(); }
    QVariantList scheduledMessages() const;
    bool historyExhausted() const { return m_historyExhausted.contains(m_currentConvId); }
    void setNotifySound(bool val);

    QString chatBackgroundMode() const { return m_chatBackgroundMode; }
    void setChatBackgroundMode(const QString& mode);
    qreal chatBackgroundOpacity() const { return m_chatBackgroundOpacity; }
    void setChatBackgroundOpacity(qreal opacity);

    QString chatBackgroundImage() const { return m_chatBackgroundImage; }
    Q_INVOKABLE void setChatBackgroundImage(const QString& urlOrPath);
    Q_INVOKABLE void clearChatBackgroundImage();
    bool showLabelFolders() const { return m_showLabelFolders; }
    void setShowLabelFolders(bool val);
    QString labelFolderStyle() const { return m_labelFolderStyle; }
    void setLabelFolderStyle(const QString& style);
    QString labelFolderBadge() const { return m_labelFolderBadge; }
    void setLabelFolderBadge(const QString& badge);
    bool labelFolderShowCount() const { return m_labelFolderShowCount; }
    void setLabelFolderShowCount(bool val);
    QString currentDeviceSummary() const;
    bool convertEmoticons() const { return m_convertEmoticons; }
    void setConvertEmoticons(bool val);
    bool hardwareAcceleration() const { return m_hardwareAcceleration; }
    void setHardwareAcceleration(bool val);
    bool hardwareAccelerationRestartRequired() const {
        return m_hardwareAcceleration != m_startupHardwareAcceleration || m_renderBackendChoice != m_startupRenderBackendChoice;
    }
    bool hardwareAccelerationFailed() const { return m_hardwareAccelerationFailed; }
    QString renderBackendChoice() const { return m_renderBackendChoice; }
    void setRenderBackendChoice(const QString& choice);
    int vulkanSupport() const { return m_vulkanSupport; }
    Q_INVOKABLE void probeVulkanSupport();
    void showRendererFallbackNotice(const QString& kind);
    Q_INVOKABLE void restartApp();

    QString rendererBackend() const;
    bool multimediaAvailable() const;
    bool effectsAvailable() const;

    bool startHiddenInTray() const { return m_startHiddenInTray; }
    void setStartHiddenInTray(bool val);
    bool closeToTray() const { return m_closeToTray; }
    void setCloseToTray(bool val);
    bool startWithSystem() const;
    void setStartWithSystem(bool val);
    bool trayAvailable() const;
    bool launchHidden() const { return m_launchHidden; }
    void setLaunchHidden(bool hidden) { m_launchHidden = hidden; }
    static QString autostartFilePath();

    bool blockTyping() const { return m_blockTyping; }
    void setBlockTyping(bool val);

    bool blockDelivered() const { return m_blockDelivered; }
    void setBlockDelivered(bool val);

    bool blockSeen() const { return m_blockSeen; }
    void setBlockSeen(bool val);

    QString selectedRingtone() const { return m_selectedRingtone; }
    void setSelectedRingtone(const QString& val);

    QString selectedNotiSound() const { return m_selectedNotiSound; }
    void setSelectedNotiSound(const QString& val);

    bool isPreviewPlaying() const { return m_isPreviewPlaying; }
    QString currentPreviewSound() const { return m_currentPreviewSound; }
    QString currentPreviewType() const { return m_currentPreviewType; }

    Q_INVOKABLE void playSoundPreview(const QString& soundType, const QString& soundKey);
    Q_INVOKABLE void stopSoundPreview();

    Q_INVOKABLE void loginWithPhone(const QString& phone, const QString& password, bool remember = true);
    Q_INVOKABLE void syncFromBrowserSession();
    Q_INVOKABLE void cancelQrScan();
    Q_INVOKABLE void refreshQrCode();
    Q_INVOKABLE void clearLoginError();
    Q_INVOKABLE void logout();
    Q_INVOKABLE void forgetPasscodeAndLogout();
    int applyCorrectedSenders(const QHash<QString, QString>& senders);
    QJsonArray withoutServerCopies(const QJsonArray& messages, bool isGroup, int* dropped);

#ifdef SEN_TESTING
    void failRestoreForTesting(const QString& reason) {
        m_restoringSession = true;
        onSessionLoginFailed(reason);
    }
    bool openLocalFileForTesting(const QString& path) { return openLocalFile(path); }
    void setScanUrlForTesting(std::function<void(const QString&)> cb) { m_scanUrlForTesting = std::move(cb); }
    void applyAliasesForTesting(const QHash<QString, QString>& aliases) { applyAliases(aliases); }
    void applyGroupInfoForTesting(const QJsonObject& gridInfoMap) { applyGroupInfo(gridInfoMap); }
    void rememberFullAvatarForTesting(const QString& threadId, const QString& url, const QString& thumb) {
        rememberFullAvatar(threadId, url, thumb);
    }
    Models::MessageItem toMessageItemForTesting(const QJsonObject& msg, bool isGroup) const {
        QString thread, preview;
        return toMessageItem(msg, isGroup, &thread, &preview);
    }
    QHash<QString, QJsonArray> deliveredCandidatesForTesting(const QJsonArray& msgs, bool isGroup) const {
        return deliveredCandidates(msgs, isGroup);
    }
    void setMyUidForTesting(const QString& uid) { m_myUid = uid; }
    void setLoadingHistoryForTesting(bool loading) { m_loadingHistory = loading; emit historyLoadingChanged(); }
    void addUploadForTesting(const QString& localId, const QString& name, qint64 size, qint64 sentBytes,
                             const QString& convId) { registerUpload(localId, name, size, convId); updateUploadProgress(localId, sentBytes); }
    bool uploadCancelledForTesting(const QString& localId) const { return m_cancelledUploads.contains(localId); }
    void captureGapFillBaselineForTesting() { captureGapFillBaseline(); }
    void preloadRecentThreadsForTesting() { preloadRecentThreads(); }
    bool isGapUnresolvedForTesting(const QString& convId) const { return m_gapUnresolved.contains(convId); }
    void recordGapUnresolvedForTesting(const QString& convId) { recordGapUnresolved(convId); }
    void setMobileSyncStateForTesting(int state, const QString& status, int progress) { setMobileSyncState(state, status, progress); }
    void setHiddenThreadsForTesting(const QSet<QString>& ids) { m_hiddenThreads = ids; m_conversationModel->setHiddenThreads(ids); }
    void setHiddenPinHashForTesting(const QString& hash) { m_hiddenPinHash = hash; emit hiddenPinChanged(); }
    void handleGroupControlForTesting(const QString& act, const QJsonObject& data) { handleGroupControl(act, data); }
    void reloadReadOnlyForTesting() { loadReadOnlyThreads(); }
    void setFriendsForTesting(const QSet<QString>& ids) { m_friendIds = ids; m_friendsKnown = true; syncFriendContext(); }
    void setStrangerRankForTesting(const QString& id, const QJsonObject& data);
    QString friendlyErrorForTesting(const QString& error, int code) const { return friendlyError(error, code); }
    void purgeExpiredForTesting() { purgeExpiredMessages(); }
    void setUserForTesting(const QString& uid, const QString& name, const QString& avatar) {
        m_users[uid] = {name, avatar, 0};
        m_messageModel->refreshSenders();
    }
    void setGroupForTesting(const QString& gid, const QString& name, const QString& avatar) {
        m_groups[gid] = {name, avatar, 0};
        m_groupIds.insert(gid);
    }
    bool isUserLookupPendingForTesting(const QString& uid) const { return m_pendingUserLookups.contains(uid); }
    void handleSyncControlForTesting(const QString& actType, const QString& act, const QJsonValue& data,
                                     bool replayed = false) {
        handleSyncControl(actType, act, data, replayed);
    }
    void handleIncomingMessagesForTesting(const QJsonArray& messages, bool isGroup, bool isOld = false) {
        handleIncomingMessages(messages, isGroup, isOld);
    }
    quint64 muteSyncEpochForTesting() const { return m_muteSyncEpoch; }
    bool isThreadMutedForTesting(const QString& threadId) { return isThreadMuted(threadId); }
    void handleReactionsForTesting(const QJsonArray& reactions, bool isGroup, bool live = false) {
        handleReactions(reactions, isGroup, live);
    }
    Platform::DesktopNotifications* notificationsForTesting() const { return m_notifications; }
    void reloadDraftsForTesting() { loadDrafts(); }
    void resolveUnknownUsersForTesting() { resolveUnknownUsers(); }
    Sync::MobileHistorySync* historySyncForTesting() const { return m_historySync; }
    bool openOfflineCacheForTesting(const QString& uid) {
        m_cachedUid = uid;
        return loadOfflineCache();
    }
    qulonglong readPointForTesting(const QString& convId) { return readPointOf(convId); }
    void markThreadReadForTesting(const QString& convId) { markThreadRead(convId); }
    void setLoggedInForTesting(bool loggedIn) {
        m_isLoggedIn = loggedIn;
        m_restoringSession = false;
        emit restoringSessionChanged();
        emit loginStateChanged();
    }
    void setOnlineIdsForTesting(const QSet<QString>& ids) {
        m_onlineIds = ids;
        m_conversationModel->setOnlineIds(ids);
        m_contactModel->setOnlineIds(ids);
        emit conversationStatusChanged();
    }
    void applyServerSettingsForTesting(const QJsonValue& data) { applyServerSettings(data); }
#endif

    Q_INVOKABLE QVariantList groupMembers(const QString& groupId);
    Q_INVOKABLE QString myGroupRole(const QString& groupId) const;
    Q_INVOKABLE void setGroupDeputy(const QString& groupId, const QString& memberId, bool add);
    Q_INVOKABLE void transferGroupOwner(const QString& groupId, const QString& memberId);
    Q_INVOKABLE void disperseGroup(const QString& groupId);
    Q_INVOKABLE void refreshPoll(qint64 pollId, bool force = false);
    Q_INVOKABLE void sendMessageWithMentions(const QString& text, const QVariantList& mentions);
    Q_INVOKABLE void sendComposedMessage(const QString& text, const QVariantList& mentions, const QVariantList& styles);
    QVariantList quickMessages() const { return m_quickMessages; }
    Q_INVOKABLE void loadQuickMessages();
    Q_INVOKABLE void createQuickMessage(const QString& keyword, const QString& title);
    Q_INVOKABLE void updateQuickMessage(qint64 id, const QString& keyword, const QString& title);
    Q_INVOKABLE void deleteQuickMessage(qint64 id);

    bool showOnlineStatus() const { return m_serverSettings.value("show_online_status", 1) != 0; }
    bool displaySeenStatus() const { return m_serverSettings.value("display_seen_status", 1) != 0; }
    bool displayOnRecommendFriend() const { return m_serverSettings.value("display_on_recommend_friend", 1) != 0; }
    bool addFriendViaPhone() const { return m_serverSettings.value("add_friend_via_phone", 1) != 0; }
    bool addFriendViaQr() const { return m_serverSettings.value("add_friend_via_qr", 1) != 0; }
    bool addFriendViaGroup() const { return m_serverSettings.value("add_friend_via_group", 1) != 0; }
    bool receiveStrangerMessage() const { return m_serverSettings.value("receive_message", 1) == 1; }
    bool acceptStrangerCall() const {
        const int v = m_serverSettings.value("accept_stranger_call", 3);
        return v != 0 && v != 2;
    }
    Q_INVOKABLE void loadServerSettings();
    Q_INVOKABLE void setServerSetting(const QString& type, int value);

    QVariantList reminders() const { return m_reminders; }
    bool isLoadingReminders() const { return m_loadingReminders; }
    Q_INVOKABLE void loadReminders();
    Q_INVOKABLE void createReminder(const QString& title, qint64 startTimeMs, const QString& emoji, int repeat);
    Q_INVOKABLE void removeReminder(const QString& reminderId);
    QString playingVoiceId() const { return m_playingVoiceId; }
    qint64 voicePosition() const;
    qint64 voiceDuration() const;
    qreal voicePlaybackRate() const { return m_voicePlaybackRate; }
    bool voicePaused() const;
    Q_INVOKABLE void toggleVoice(const QString& msgId, const QString& url);
    Q_INVOKABLE void seekVoice(qint64 positionMs);
    Q_INVOKABLE void setVoicePlaybackRate(qreal rate);

    Q_INVOKABLE void openWelcomeScreen();
    Q_INVOKABLE void selectConversation(const QString& id, const QString& name, const QString& avatar);
    Q_INVOKABLE void setDraft(const QString& convId, const QString& text);
    void setDraftWithMentions(const QString& convId, const QString& text, const QVariantList& mentions);
    Q_INVOKABLE void saveComposerDraft(const QString& convId, const QString& text);
    Q_INVOKABLE void restoreDraftMentions(const QString& convId);
    Q_INVOKABLE QVariantList currentMembersOnly(const QString& convId, const QVariantList& mentions) const;
    Q_INVOKABLE QString draftFor(const QString& convId) const;
    Q_INVOKABLE void sendMessage(const QString& text);
    Q_INVOKABLE void sendAttachment(const QString& type, const QString& name, const QString& url);

    Q_INVOKABLE void openSettings(const QString& initialTab = "appearance");
    Q_INVOKABLE void closeSettings();
    Q_INVOKABLE void openUserProfile();
    Q_INVOKABLE void viewProfile(const QString& userId);
    Q_INVOKABLE void closeUserProfile();
    Q_INVOKABLE void updateMyProfile(const QString& name, int gender, const QString& dob, const QString& bio);
    Q_INVOKABLE void updateMyStatus(const QString& status);
    Q_INVOKABLE void blockUser(const QString& userId);
    Q_INVOKABLE void unblockUser(const QString& userId);
    Q_INVOKABLE void removeFriend(const QString& userId);

    Q_INVOKABLE void openAddFriend();
    Q_INVOKABLE void closeAddFriend();
    Q_INVOKABLE void openCreateGroup();
    Q_INVOKABLE void closeCreateGroup();
    Q_INVOKABLE void toggleConversationInfo();
    Q_INVOKABLE void findUserByPhone(const QString& phone);
    Q_INVOKABLE void findUserByUsername(const QString& username);
    Q_INVOKABLE QVariantList searchLocalPeople(const QString& query) const;
    Q_INVOKABLE bool looksLikePhone(const QString& text) const;
    Q_INVOKABLE QString phoneDigits(const QString& text) const;
    Q_INVOKABLE int phoneDigitCount(const QString& text) const;
    Q_INVOKABLE QString normalizeUsernameQuery(const QString& text) const;
    bool sidebarLookupBusy() const { return m_sidebarLookupBusy; }
    QString sidebarLookupError() const { return m_sidebarLookupError; }
    QVariantMap sidebarLookupUser() const { return m_sidebarLookupUser; }
    bool sidebarLookupHasResult() const { return m_sidebarLookupHasResult; }
    Q_INVOKABLE void lookupSidebarUser(const QString& query);
    Q_INVOKABLE void clearSidebarLookup();
    Q_INVOKABLE void sendFriendRequest(const QString& uid, const QString& message);
    Q_INVOKABLE void createGroup(const QString& name, const QStringList& members);
    Q_INVOKABLE void openMyCloud();
    Q_INVOKABLE void openMessagesTab();
    QString lastChatId() const { return m_lastChatId; }
    Q_INVOKABLE QVariantList cloudSharedItems(const QString& kind = QStringLiteral("all")) const;
    Q_INVOKABLE void loadOlderMessages();
    Q_INVOKABLE void refreshContacts();

    Q_INVOKABLE void sendFile(const QString& fileUrlOrPath, const QString& caption = QString(),
                              const QVariantList& mentionList = QVariantList());
    Q_INVOKABLE void sendPhotoAlbum(const QStringList& fileUrls);
    void sendFileWithAlbum(const QString& fileUrlOrPath, const QString& caption, const QJsonObject& album,
                           const QVariantList& mentionList = QVariantList());
    Q_INVOKABLE bool canModerateCurrent() const;
    Q_INVOKABLE void deleteMessageForEveryone(const QString& msgId);
    Q_INVOKABLE void deleteMessagesForMe(const QStringList& msgIds);
    Q_INVOKABLE QString copyMessages(const QStringList& msgIds);
    Q_INVOKABLE void openForwardModalMulti(const QStringList& msgIds);
    Q_INVOKABLE void forwardMessagesTo(const QString& targetThreadId);
    Q_INVOKABLE void setComposerUrgency(int urgency);
    int composerUrgency() const { return m_composerUrgency; }
    Q_INVOKABLE bool canSendFiles(const QStringList& fileUrls);
    Q_INVOKABLE void sendStickerItem(qint64 stickerId, qint64 cateId, int type);
    Q_INVOKABLE void sendCustomEmoji(const QString& id);
    Q_INVOKABLE void sendGifFromUrl(const QString& url, const QString& title = QString());
    Q_INVOKABLE QString stickerThumb(const QString& stickerId) const;
    Q_INVOKABLE void prefetchStickers(const QVariantList& stickers);
    int stickerRevision() const { return m_stickerStore->revision(); }
    Q_INVOKABLE void reactToMessage(const QString& msgId, const QString& reactionKey);
    Q_INVOKABLE void changeMyAvatar(const QString& fileUrlOrPath);
    Q_INVOKABLE void changeGroupAvatar(const QString& groupId, const QString& fileUrlOrPath);
    Q_INVOKABLE QVariantList reactionList() const;
    QString defaultReaction() const { return m_defaultReaction; }
    QString defaultReactionEmoji() const;
    Q_INVOKABLE void setDefaultReaction(const QString& key);
    Q_INVOKABLE QVariantList defaultReactionOptions() const;
    Q_INVOKABLE void loadSystemSoundsAsync();
    QVariantList cachedSystemSounds() const { return m_cachedSystemSounds; }
    Q_INVOKABLE bool canRecall(const QString& msgId) const;
    Q_INVOKABLE static bool isServerMessageId(const QString& msgId);
    Q_INVOKABLE void recallMessage(const QString& msgId);
    Q_INVOKABLE void deleteMessageForMe(const QString& msgId);
    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE QStringList searchConversationMessages(const QString& query);
    Q_INVOKABLE QVariantList searchConversationHits(const QString& query);
    Q_INVOKABLE bool revealMessage(const QString& msgId);
    enum class RevealResult { Shown, Missing, TooFar };
    static constexpr int kMaxRevealGap = 5000;
    RevealResult revealMessageResult(const QString& msgId);
    QString revealTooFarText() const;
    Q_INVOKABLE QString quoteFallbackId(const QString& replyId, const QString& quoteId) const;
    Q_INVOKABLE void openMessageFromSearch(const QString& convId, const QString& msgId);
    Q_INVOKABLE void openSearchResult(const QString& id, const QString& name, const QString& avatar, bool isGroup);
    Q_INVOKABLE void markMediaBroken(const QString& url);
    Q_INVOKABLE bool isMediaBroken(const QString& url) const { return !url.isEmpty() && m_brokenMedia.contains(url); }
    Q_INVOKABLE bool isMediaTooLarge(const QString& url) const;
    Q_INVOKABLE bool isImageFailureTransient(const QString& url) const;
    Q_INVOKABLE void retryMedia(const QString& url);
    int imageRetryRevision() const { return m_imageRetryRevision; }
    void retryFailedImages();
    int brokenMediaRevision() const { return m_brokenMediaRevision; }
    Q_INVOKABLE QVariantMap reactionDetails(const QString& msgId) const;
    Q_INVOKABLE void removeMyReaction(const QString& msgId);
    Q_INVOKABLE QString displayNameOf(const QString& uid) const;
    Q_INVOKABLE QString avatarOf(const QString& uid) const;
    Q_INVOKABLE void showNotice(const QString& text) { emit notice(text); }
    Q_INVOKABLE void openLink(const QString& url, const QString& title = QString(), const QString& thumb = QString());
    bool openDeepLink(const QString& url);
    Q_INVOKABLE bool openExternalUrl(const QString& url);
    Q_INVOKABLE bool openMediaFileExternally(const QString& url);
    Q_INVOKABLE QString linkifyText(const QString& text) const;
    static QUrl externalUrl(const QString& url);
    static QString forwardableLocalPath(const QString& mediaUrl);
    enum class LocalFileRisk { Safe, Dangerous, Blocked };
    static LocalFileRisk localFileRisk(const QString& path);
    Q_INVOKABLE void confirmOpenLocalFile(const QString& path);
    static QString linkHrefOf(const QJsonObject& obj, const QJsonObject& params);
    static QString uniqueFilePath(const QString& dir, const QString& fileName);
    Q_INVOKABLE QVariantMap qrModules(const QString& text) const;
    static bool isAppOnlyLink(const QString& url);
    Q_INVOKABLE QVariantList groupsForInvite(const QString& userId) const;
    Q_INVOKABLE QVariantList groupComposite(const QString& groupId, int revision = 0) const {
        Q_UNUSED(revision);
        return m_conversationModel->memberAvatars(groupId);
    }
    Q_INVOKABLE void saveMediaTo(const QString& url, const QString& destinationFileUrl);
    Q_INVOKABLE void copyImage(const QString& url);
    Q_INVOKABLE void openFileMessage(const QString& url, const QString& fileName);
    Q_INVOKABLE void downloadFileMessage(const QString& url, const QString& fileName);
    Q_INVOKABLE QVariantMap fileState(const QString& url) const;
    Q_INVOKABLE void revealFile(const QString& path);
    Q_INVOKABLE void setDownloadDirectory(const QString& urlOrPath);
    QString downloadDirectory() const;
    int fileStateRevision() const { return m_fileStateRevision; }
    Q_INVOKABLE void setScrollAnchor(const QString& convId, const QString& msgId);
    Q_INVOKABLE QString scrollAnchor(const QString& convId) const;
    QVariantMap nextVoiceAfter(const QString& msgId) const;
    Q_INVOKABLE void prepareVideoPlayback(const QString& url);
    // QML MediaPlayer has no videoSink property; attach our CPU-rendered sink
    // from C++ after the player object is created.
    Q_INVOKABLE void attachVideoSink(QObject* player, QObject* sink);
    Q_INVOKABLE static bool isVideoFileName(const QString& nameOrUrl);
    Q_INVOKABLE QString suggestedMediaFileName(const QString& url) const;
    Q_INVOKABLE QString suggestedMediaSaveUrl(const QString& url) const;
    Q_INVOKABLE QString annotatedImageTempPath() const;
    Q_INVOKABLE void notifyTyping();
    Q_INVOKABLE void acceptFriendRequest(const QString& uid);
    Q_INVOKABLE void rejectFriendRequest(const QString& uid);
    Q_INVOKABLE void refreshFriendRequests();
    Q_INVOKABLE void refreshSentFriendRequests();
    Q_INVOKABLE void cancelSentFriendRequest(const QString& uid);
    Q_INVOKABLE void loadMyAvatarHistory();
    Q_INVOKABLE void reuseMyAvatar(const QString& photoId);
    Q_INVOKABLE void deleteMyAvatar(const QString& photoId);

    Q_INVOKABLE void pinConversation(const QString& id);
    Q_INVOKABLE bool conversationPinned(const QString& id) const { return m_conversationModel->conversation(id).isPinned; }
    Q_INVOKABLE void muteConversation(const QString& id);
    Q_INVOKABLE bool conversationMuted(const QString& id) const { return m_conversationModel->conversation(id).isMuted; }
    Q_INVOKABLE void muteConversationFor(const QString& id, int seconds);
    Q_INVOKABLE void toggleUnreadMark(const QString& id);
    Q_INVOKABLE void markConversationRead(const QString& convId);
    Q_INVOKABLE int markAllConversationsRead();
    Q_INVOKABLE void consumeMention(const QString& msgId);
    QStringList currentMentionIds() const { return m_currentMentionIds; }
    Q_INVOKABLE bool isMarkedUnread(const QString& id) const { return m_markedUnread.contains(id); }
    Q_INVOKABLE void deleteConversation(const QString& id);
    Q_INVOKABLE void deleteConversationWithUndo(const QString& id);
    Q_INVOKABLE void undoDeleteConversation();
    Q_INVOKABLE void commitPendingDelete();
    QString pendingDeleteConversation() const { return m_pendingDeleteId; }
    Q_INVOKABLE void hideConversation(const QString& id, bool hide);
    Q_INVOKABLE bool isConversationHidden(const QString& id) const { return m_hiddenThreads.contains(id); }
    Q_INVOKABLE void archiveConversation(const QString& id, bool archive);
    Q_INVOKABLE bool verifyHiddenPin(const QString& pin) const;
    Q_INVOKABLE void setHiddenPin(const QString& pin, const QString& thenHideId = QString());
    Q_INVOKABLE void resetHiddenPin();
    Q_INVOKABLE bool canHideConversation(const QString& id) const;
    Q_INVOKABLE bool needsHiddenPin(const QString& id) const;
    Q_INVOKABLE void openHiddenConversation(const QString& id, const QString& msgId = QString());
    Q_INVOKABLE void requestHiddenFlow(const QString& flow, const QString& id = QString(), bool bypass = false);
    Q_INVOKABLE void dismissHiddenUnread();
    Q_INVOKABLE bool isConversationArchived(const QString& id) const { return m_archivedThreads.contains(id); }
    Q_INVOKABLE void setConversationAutoDelete(const QString& id, qint64 ttl);
    Q_INVOKABLE qint64 conversationAutoDelete(const QString& id) const { return m_autoDeleteTtl.value(id, 0); }

    Q_INVOKABLE void setReplyTarget(const QString& msgId);
    Q_INVOKABLE void clearReplyTarget();
    Q_INVOKABLE QString stepReplyTarget(int direction);
    Q_INVOKABLE bool saveReplyLater(const QString& msgId);
    Q_INVOKABLE bool removeReplyLater(const QString& msgId);
    Q_INVOKABLE bool isReplyLater(const QString& msgId) const;

    Q_INVOKABLE bool scheduleMessage(const QString& text, qint64 sendAtMs);
    Q_INVOKABLE void cancelScheduledMessage(const QString& id);
    Q_INVOKABLE void retryScheduledMessage(const QString& id);

#ifdef SEN_TESTING
    void setTrayAvailableForTesting(int mode) { m_trayAvailableOverride = mode; emit settingsChanged(); }
    void triggerNotificationActionForTesting(const QString& key, const QString& action, const QString& token = {}) {
        onNotificationAction(key, action, token);
    }
#endif
    Q_INVOKABLE void requestScreenshot(bool hideWindow = false);
    Q_INVOKABLE void printMedia(const QString& url);
    Q_INVOKABLE QVariantMap windowGeometry() const;
    Q_INVOKABLE void saveWindowGeometry(int x, int y, int width, int height, bool maximized);
    Q_INVOKABLE void notifyWindowVisibility(bool visible);
    Q_INVOKABLE void hideWindowToTray();
    Q_SLOT void onScreenshotResponse(uint response, const QVariantMap& results);

    Q_INVOKABLE QVariantMap getDiskUsage(const QString& path = QString());
    Q_INVOKABLE QVariantMap getDirectorySize(const QString& path);
    Q_INVOKABLE QString cachedVideoThumbnail(const QString& key) const;
    Q_INVOKABLE void syncOfflineData();


    QVariantList groupInvites() const { return m_groupInvites; }
    QVariantList friendRecommendations() const { return m_friendRecommendations; }
    QVariantList profileRelatedGroups() const { return m_profileRelatedGroups; }
    Q_INVOKABLE void refreshGroupInvites();
    Q_INVOKABLE void joinGroupInvite(const QString& groupId);
    Q_INVOKABLE void deleteGroupInvite(const QString& groupId, bool blockFuture = false);
    Q_INVOKABLE void refreshFriendRecommendations();
    Q_INVOKABLE void refreshBlockedUsers();
    Q_INVOKABLE void scanAndOpenUrl(const QString& url);
    Q_INVOKABLE void reportAbuse(const QString& threadId, bool isGroup, int reason = 0, const QString& content = QString());
    Q_INVOKABLE void upgradeGroupToCommunity(const QString& groupId);
    Q_INVOKABLE void fetchConversationSharedMedia(const QString& convId);
    Q_INVOKABLE QVariantList sharedItemsForConversation(const QString& convId, const QString& kind, int limit = 60);
    static QString bankShortNameForBin(int bin);

signals:
    void currentMentionsChanged();
    void pendingDeleteChanged();
    void fileStatesChanged();
    void composerUrgencyChanged();
    void windowActivationRequested(const QString& activationToken);
    void hideWindowRequested();
    void swipeBackRequested();
    void syncPromptChanged();
    void groupMembersChanged(const QString& groupId);
    void quickMessagesChanged();
    void serverSettingsChanged();
    void sentFriendRequestsChanged();
    void myAvatarHistoryChanged();
    void conversationFlagsChanged();
    void hiddenPinChanged();
    void hiddenUnreadChanged();
    void hiddenOpFinished(const QString& op, bool ok);
    void hiddenFlowRequested(const QString& flow, const QString& convId, const QString& convName, bool bypass);
    void remindersChanged();
    void voicePlaybackChanged();
    void loginStateChanged();
    void restoringSessionChanged();
    void userProfileChanged();
    void offlineModeChanged();
    void loginStatusChanged();
    void qrCodeChanged();
    void qrTimerTick();
    void qrMatrixChanged();
    void appOnlyLinkRequested(const QString& url, const QString& title, const QString& thumb);
    void qrLoginStepChanged();

    void currentConversationChanged();
    void unreadReactionsChanged();
    void reactionJumpRequested(const QString& msgId);
    void composerStateChanged();
    void appLanguageChanged();
    void connectionStateChanged(bool connected);
    void stickerRevisionChanged();
    void brokenMediaChanged();
    void imageRetryRequested();
    void videoPlaybackReady(const QString& originalUrl, const QString& localFileUrl, const QString& error);
    void videoPitchReady(const QString& originalUrl, const QString& localFileUrl, const QString& error);
    void messageFetchFinished(const QString& msgId, bool ok);
    void debugApiResult(const QString& json);
    void revealRequested(const QString& msgId);
    void messageSent(const QString& text);
    void screenshotCaptured(const QString& uri);
    void clipboardAttachmentsReady(const QVariantList& items);
    void systemSoundsChanged();

    void settingsModalChanged();
    void userProfileModalChanged();
    void currentProfileChanged();
    void addFriendModalChanged();
    void createGroupModalChanged();
    void conversationInfoChanged();
    void forwardModalChanged();
    void createPollModalChanged();
    void pollDialogChanged();
    void pollRevisionChanged();
    void mobileSyncStateChanged();
    void mobileSyncProgressChanged();
    void navigationTabChanged();
    void settingsChanged();
    void vulkanSupportChanged();
    void restartRequested();
    void memoryTrimRequested();
    void privacySettingsChanged();
    void soundSettingsChanged();
    void previewPlayingChanged();
    void historyLoadingChanged();
    void syncStateChanged();
    void userSearchFinished(bool ok, const QVariantMap& profile, const QString& message);
    void sidebarLookupChanged();
    void friendRequestFinished(bool ok, const QString& message);
    void friendRequestsOpened();
    void unreadFriendRequestCountChanged();
    void friendRequestArrived(const QString& uid, const QString& name, const QString& avatar, const QString& message);
    void groupCreateFinished(bool ok, const QString& message);
    void notice(const QString& message);
    void dangerousFileOpenRequested(const QString& path);
    void conversationStatusChanged();
    void presenceChanged();
    void currentConversationBackgroundChanged();
    void fullAvatarChanged(const QString& threadId);
    void chatBackgroundImageChanged();
    void attachmentStateChanged();
    void uploadsChanged();
    void stickersFound(const QVariantList& stickers);
    void replyTargetChanged();
    void replyLaterChanged();
    void scheduledMessagesChanged();
    void requestHideForScreenshot();
    void requestRestoreAfterScreenshot();
    void groupInvitesChanged();
    void friendRecommendationsChanged();
    void sharedMediaUpdated(const QString& convId);

private Q_SLOTS:
    void onPrepareForSleep(bool sleeping);

private:
    struct Profile {
        QString name;
        QString avatar;
        int memberCount{0};
    };
    struct FullAvatar {
        QString url;
        QString thumb;
    };
    struct MessageParseContext {
        const QJsonObject& msg;
        const QJsonObject& obj;
        const QJsonObject& objParams;
        const QJsonValue& content;
        const QString& type;
        bool isGroup;
        Models::MessageItem& item;
        QString& label;
    };

    void notifyIncomingCallDbus(const QString& callerName);
    void notifyIncomingFriendRequest(const QString& uid, const QString& name, const QString& avatar, const QString& message);
    void loadSeenFriendRequests();
    void saveSeenFriendRequests() const;
    void recomputeUnreadFriendRequests();
    void executeScreenshotCapture();
    void saveSession();
    void loadSession();
    void setupCoreModels();
    void wireLoginSignals();
    void wireSessionSignals();
    void setupScheduler();
    void setupPlatformServices();
    void setupStores();
    void setupSearch();
    void setupMediaAndNotifications();
    void setupCalls();
    void setupTimersAndRealtime();
    void startSessionRestore();
    void generateQrMatrix();
    QString L(const QString& vi, const QString& en) const { return m_appLanguage == "en" ? en : vi; }
    void noticeCallUnavailable(const QString& reason);
    bool openLocalFile(const QString& path);
    bool openLocalFileNow(const QString& path);
    QString nextOpenFailureFile();
    void watchOpenFailure(const QString& failureFile, const QUrl& url);
    void reportOpenFailure(const QUrl& url);
    quint64 m_openSeq = 0;
    static constexpr int kScanUrlWaitMs = 2500;
    void setLoginStatus(const QString& message, bool isError);
    QString friendlyError(const QString& error, int code = 0) const;

    void onSessionLoggedIn();
    void onSessionLoginFailed(const QString& reason);
    void onSessionLoginUnavailable(const QString& reason);
    void watchConnectivity();
    void scheduleReconnectProbe();
    void loadAccountData();
    void preloadRecentThreads();
    void preloadRecentThreadsPage(const QStringList& threadIds, const QSet<QString>& groupIds, int page,
                                  const QString& prevAction, const QString& prevOther, int retry = 0);
    void captureGapFillBaseline();
    void handleSyncControl(const QString& actType, const QString& act, const QJsonValue& data, bool replayed);
    void requestMuteSnapshot(int attempt = 0);
    void handleGroupControl(const QString& act, const QJsonObject& data);
    void markThreadReadOnly(const QString& id, const QString& reason, qint64 ts);
    void purgeExpiredMessages();
    void migrateCachedParses();
    void noteAccountFlags(const QString& uid, const QJsonObject& profile);
    void openRemoteFile(const QString& url, const QString& fileName, const QString& goneText, bool openAfter = true);
    void downloadToFile(const QString& url, const QString& path, qint64 maxBytes,
                        std::function<void(const QString& error)> done,
                        std::function<void(qint64, qint64)> progress = {});
    void bumpFileStates();
    void ensureDownloadIndex() const;
    QString knownDownloadPath(const QString& key) const;
    void rememberDownload(const QString& key, const QString& path);
    void queueUnknownSenders(int first, int last);
    void scheduleExpiry();
    void loadReadOnlyThreads();
    void saveReadOnlyThreads() const;
    void saveStrangerLocks() const;
    void scheduleStrangerUnlock();
    void refreshStrangerRank(const QString& convId);
    void syncFriendContext();
    QString ttlText(qint64 ttlMs) const;
    void handleRemoteDeletes(const QJsonArray& entries, const QString& actor, bool isGroup);
    void runDeepLink(const DeepLink& link);
    void flushPendingDeepLink();
    void openUserFromLookup(bool ok, const QJsonValue& data, int code, bool openChat, bool byPhone);
    void addSystemNotice(const QString& threadId, bool isGroup, const QString& text, qint64 ts);
    void loadAliases(int page = 1, QHash<QString, QString> collected = {});
    void applyAliases(const QHash<QString, QString>& complete);
    void applyGroupInfo(const QJsonObject& gridInfoMap);
    void callLogItem(const QJsonObject& obj, bool missed, Models::MessageItem* item, QString* label) const;
    void resolveGroupMembers(const QString& groupId);
    QHash<QString, QJsonArray> deliveredCandidates(const QJsonArray& msgs, bool isGroup) const;
    void sendDeliveredReceipts(const QJsonArray& msgs, bool isGroup);
    void loadUnreadMarks();
    void resyncAfterReconnect();
    bool loadOfflineCache();
    void refreshPhoneImportedThreads();
    void mergeCachedThread(const QString& convId);
    void mergeCacheRows(const QString& convId, QVector<Models::MessageItem> rows, const QHash<QString, QJsonObject>& raws);
    bool loadOlderFromCache(const QString& convId);
    qint64 oldestCacheRowid(const QString& convId, qint64 oldestTs);
    static constexpr int kCachePageRows = 200;
    QJsonObject rawMessage(const QString& msgId) const;
    void persistMessage(const QString& convId, const QString& msgId);
    void revalidateReplyTarget();
    void forgetRecalledContent(const QString& msgId);
    bool cacheUsable() const;
    bool isThreadResident(const QString& convId) const;
    void touchResidentThread(const QString& convId);
    void evictColdThreads(int maxResident = 12);
    void rememberMessageId(const QString& msgId);
    void releaseFreedMemory();
    void startIdleMemoryTrim();
    void fetchBytes(const QString& url, std::function<void(const QByteArray& data, const QString& error)> done);
    void applyStrangerRank(const QString& id, const QJsonObject& data);
    void persistProfile(const QString& id, bool isGroup);
    void applyReadPoints(const QJsonArray& clearUnreads);
    qulonglong readPointOf(const QString& convId);
    bool advanceReadPoint(const QString& convId, const QString& msgId);
    void resetReadPoints();
    void scheduleReadPointSync(int delayMs = 4000);
    void syncReadPoints();
    bool isThreadMuted(const QString& threadId);
    void showMessageNotification(const QString& threadId, const QString& title, const QString& body);
    void onNotificationAction(const QString& key, const QString& action, const QString& activationToken);
    void openConversationById(const QString& id);
    void markThreadRead(const QString& convId);
    void collectCurrentMentions(const QString& convId, int unreadCount);
    void loadDrafts();
    void dropLockedDraft(const QString& convId);
    void sendSeenFor(const QString& convId, bool isGroup);
    void sendSeenFor(const QString& convId, bool isGroup, const QVector<Models::MessageItem>& rows,
                     const QHash<QString, QJsonObject>& raws);
    void sendCurrentChat(const QString& text, const QVariantList& mentionList,
                         const QVariantList& styleList, bool clearDraft);
    void sendTextTo(const QString& convId, bool isGroup, const QString& cleanText,
                    const QVector<Models::MessageMention>& localMentions, const QJsonArray& mentions,
                    const QJsonObject& quoted, const QJsonArray& styles = QJsonArray());
    void sendTextNow(const QString& convId, bool isGroup, const QString& text, const QJsonArray& mentions,
                     const QJsonObject& quoted,
                     const QString& localId, const QString& cliMsgId, const QJsonArray& styles = QJsonArray());
    Models::MessageItem newLocalOutgoingItem(const QString& convId, qint64 now);
    void loadGroupInfo(const QStringList& groupIds);
    void requestGroupRoster(const QString& groupId);
    void sendForward(const QString& targetThreadId, const QString& msgId, bool notifySuccess,
                     std::function<void(bool ok)> done = {});
    void updateGroupComposite(const QString& groupId);
    void lookupCompositeMembers();
    void resolveUnknownUsers();
    void handleIncomingMessages(const QJsonArray& messages, bool isGroup, bool isOld);
    Models::MessageItem toMessageItem(const QJsonObject& msg, bool isGroup, QString* threadId, QString* preview) const;
    QString quotePreviewText(const QJsonObject& quote) const;
    void parseTextContent(MessageParseContext& ctx) const;
    void parsePhotoContent(MessageParseContext& ctx) const;
    void parseFileContent(MessageParseContext& ctx) const;
    void parseStickerContent(MessageParseContext& ctx) const;
    void parseVoiceContent(MessageParseContext& ctx) const;
    void parseVideoContent(MessageParseContext& ctx) const;
    void parseLocationContent(MessageParseContext& ctx) const;
    void parseEcardContent(MessageParseContext& ctx) const;
    void parseListActionContent(MessageParseContext& ctx) const;
    void parseWebcontentContent(MessageParseContext& ctx) const;
    void parseTodoContent(MessageParseContext& ctx) const;
    void parseRecommendedContent(MessageParseContext& ctx) const;
    void parsePollContent(MessageParseContext& ctx) const;
    void parseContactContent(MessageParseContext& ctx) const;
    void parseFallbackContent(MessageParseContext& ctx) const;
    void applyPinNotice(Models::MessageItem& item, QString& label) const;
    void applyUndoOverride(const QString& type, Models::MessageItem& item, QString& label) const;
    void finishMessageItem(const QJsonObject& msg, const QString& type, QString* threadId, QString* preview,
                           Models::MessageItem& item, QString label) const;
    QString fillHighlights(const QString& text, const QJsonArray& highlights) const;
    static bool isQuietMessageType(const QString& msgType);
    void ensureConversation(const QString& threadId, bool isGroup);
    void applyProfileToConversation(const QString& id);
    QString resolvedSenderName(const Models::MessageItem& item) const;
    QString previewPrefixFor(const Models::MessageItem& item, bool isGroup) const;
    void refreshGroupSenderPrefixes(const QSet<QString>& uids);
    void rebuildContacts();
    void rebuildContactsNow();
    void setSyncing(bool syncing);

    void handleReactions(const QJsonArray& reactions, bool isGroup, bool live = false);
    int messageOwnership(const QString& convId, const QString& msgId) const;
    QString messageSnippet(const QString& convId, const QString& msgId) const;
    void showReactionNotification(const QString& convId, const QString& msgId, const QString& uid, const QString& icon);
    void refreshUnreadReactions();
    void refreshReactionSummary(const QString& convId, const QString& msgId);
    void handleTyping(const QString& threadId, const QString& userId, bool isGroup, const QString& platform);
    void handleSeen(const QString& threadId, const QString& msgId, const QString& userId, bool isGroup);
    void handleDeliveredReceipt(const QString& threadId, const QString& msgId, bool isGroup);
    void handleDeliveredTsReceipt(const QString& threadId, qint64 ts, bool isGroup);
    void sendSeenForCurrent();
    void refreshPresence();
    void loadLabels();
    void loadHiddenConversations();
    void applyHiddenSet(const QSet<QString>& ids);
    void dropHiddenConversationsLocally(const QSet<QString>& ids);
    void markHiddenUnread(qint64 ts);
    void loadArchivedChats();
    void loadAutoDeleteSettings();
    void resolveSticker(const QString& convId, const QString& msgId, qint64 stickerId);
    void resolveZInstantBankCard(const QString& convId, const QString& msgId, const QString& dataUrl);
    QString threadOfMessage(const QString& msgId) const;
    bool isGroupThread(const QString& threadId) const;
    QString listAvatarOf(const QString& threadId) const;
    bool knowsFullAvatar(const QString& threadId) const;
    void rememberFullAvatar(const QString& threadId, const QString& url, const QString& thumb);
    void requestFullGroupAvatar(const QString& groupId);
    void handleMobileSyncControl(const QJsonObject& content);
    void setMobileSyncState(int state, const QString& status, int progress = 0);
    void trimMessageCaches();

    QHash<QString, QJsonObject> m_rawMessages;
    QHash<QString, QString> m_messageThread;
    QHash<QString, QVector<Offline::ZaloOfflineStore::ReactionEvent>> m_reactions;
    QSet<QString> m_reactedIds;
    QHash<QString, qint64> m_reactionClearedTs;
    QHash<QString, int> m_ingestDrops;
    bool m_reactedIdsLoaded{false};
    QVector<Offline::ZaloOfflineStore::ReactionEvent>& eventsOf(const QString& msgId);
    bool hasReactions(const QString& msgId);
    bool addReactionEvent(const QString& msgId, const QString& uid, const QString& icon, const QString& eventId, qint64 ts);
    void dropPendingReaction(const QString& msgId, const QString& icon);
    void clearReactionsOf(const QString& msgId, const QString& uid, qint64 clearTs = 0);
    QSet<QString> m_brokenMedia;
    int m_brokenMediaRevision{0};
    int m_imageRetryRevision{0};
    QSet<QString> m_onlineIds;
    QSet<QString> m_hiddenPresenceIds;
    QSet<QString> m_presenceKnownIds;
    QHash<QString, QString> m_onlinePlatforms;
    int m_presenceRevision{0};
    QSet<QString> m_officialIds;
    QSet<QString> m_inactiveIds;
    QSet<QString> m_blockedIds;
    static constexpr qint64 kMinPlausibleEpochMs = 946684800000LL;
    QSet<QString> m_seenSent;
    QSet<QString> m_seenInFlight;
    QHash<QString, qint64> m_typingUntil;
    QHash<QString, QString> m_typingUser;
    bool m_userLookupInFlight{false};
    qint64 m_currentLastOnline{0};
    qint64 m_lastTypingSent{0};
    int m_pendingAttachments{0};
    QVariantList m_uploads;
    QSet<QString> m_cancelledUploads;
    void registerUpload(const QString& localId, const QString& name, qint64 size, const QString& convId);
    void updateUploadProgress(const QString& localId, qint64 sentBytes);
    void finishUpload(const QString& localId);
    quint64 m_localSeq{0};
    QTimer* m_presenceTimer{nullptr};
    bool m_windowVisible{true};
    bool m_windowViewing{true};
    QTimer* m_typingTimer{nullptr};
    QVector<Models::ContactItem> m_friendRequests;
    bool m_friendRequestsSeeded{false};
    QSet<QString> m_knownFriendRequestIds;
    QSet<QString> m_pendingFriendRequestNotifyUids;
    QSet<QString> m_seenFriendRequestIds;
    bool m_seenFriendRequestsLoaded{false};
    int m_unreadFriendRequestCount{0};
    QVariantList m_sentFriendRequests;
    QVariantList m_myAvatarHistory;
    Platform::SoundEngine* m_sound{nullptr};
    Call::CallBridge* m_calls{nullptr};
    QPointer<Platform::SystemTrayController> m_boundTray;
    QString m_lastCallPhase;
    void syncCallTrayState();

    QHash<QString, Profile> m_users;
    QHash<QString, Profile> m_groups;
    QHash<QString, FullAvatar> m_fullAvatars;
    QSet<QString> m_fullAvatarPending;
    QSet<QString> m_friendIds;
    QSet<QString> m_groupIds;
    QSet<QString> m_pendingUserLookups;
    QSet<QString> m_mutedIds;
    QSet<QString> m_hiddenThreads;
    QHash<QString, QString> m_readOnlyThreads;
    struct StrangerRank {
        int rank{0};
        QString title;
        QString text;
    };
    QHash<QString, StrangerRank> m_strangerRanks;
    QHash<QString, qint64> m_strangerLocks;
    QTimer* m_strangerUnlockTimer{nullptr};
    bool m_friendsKnown{false};
    QString m_hiddenPinHash;
    QString m_hiddenUnlockedId;
    bool m_hiddenUnread{false};
    qint64 m_hiddenDismissedAt{0};
    QTimer* m_hiddenRefreshTimer{nullptr};
    QTimer* m_expiryTimer{nullptr};
    QSet<QString> m_archivedThreads;
    QHash<QString, quint64> m_archiveOpGen;
    QHash<QString, qint64> m_autoDeleteTtl;
    QSet<QString> m_historyLoaded;
    QString m_myUid;
    bool m_restoringSession{false};
    int m_restoreAttempts{0};
    qint64 m_lastClientId{0};
    bool m_phoneImporting{false};
    QString m_cachedUid;
    QSet<QString> m_cacheMerged;
    QSet<QString> m_phoneImportedResident;
    QHash<QString, qint64> m_cacheFloor;
    QStringList m_residentThreads;
    QSet<QString> m_recentIds;
    QStringList m_recentIdOrder;
    QTimer* m_trimTimer{nullptr};
    QTimer* m_idleTrimTimer{nullptr};
    QHash<QString, qint64> m_muteUntil;
    quint64 m_muteSyncEpoch{0};
    QSet<QString> m_markedUnread;
    struct GroupRoster {
        QStringList members;
        QSet<QString> admins;
        QString creator;
    };
    QHash<QString, GroupRoster> m_groupRosters;
    QHash<QString, QVariantList> m_draftMentions;
    QHash<QString, QString> m_groupVersions;
    mutable QHash<QString, QVariantList> m_groupMembersCache;
    QSet<QString> m_groupLookupInFlight;
    QSet<QString> m_memberLookupInFlight;
    QSet<QString> m_compositeLookups;
    QSet<QString> m_compositeAsked;
    QHash<QString, int> m_compositeRetries;
    bool m_compositeLookupInFlight{false};
    QSet<QString> m_unresolvedMembers;
    QHash<qint64, qint64> m_pollFetchedAt;
    QHash<qint64, QJsonObject> m_pollDetails;
    QHash<qint64, QString> m_pollGroups;
    qint64 m_pollDialogId{0};
    QString m_pollDialogGroupId;
    bool m_pollDialogVoters{false};
    int m_pollRevision{0};
    void storePollDetail(qint64 pollId, const QJsonObject& detail);
    bool canManagePoll(qint64 pollId, const QJsonObject& detail) const;
    QString pollErrorText(const QString& prefix, const QString& err, int code) const;
    QVariantList m_quickMessages;
    QHash<QString, int> m_serverSettings;
    void applyServerSettings(const QJsonValue& data);
    QVariantList m_reminders;
    QString m_remindersConvId;
    bool m_loadingReminders{false};
    QHash<QString, QVariantList> m_parkedAttachments;
    QMediaPlayer* m_voicePlayer{nullptr};
    QString m_playingVoiceId;
    Platform::MediaControls* m_mediaControls{nullptr};
    void initMediaControls();
    void syncMediaControls();
    void pauseVoice();
    void resumeVoice();
    qreal m_voicePlaybackRate{1.0};
    QHash<QString, QString> m_aliases;
    bool m_realtimeWasUp{false};
    QTimer* m_labelDebounce{nullptr};
    QTimer* m_readPointSyncTimer{nullptr};
    bool m_readPointSyncPending{false};
    QElapsedTimer m_readPointSyncFirstAsk;
    QTimer* m_memoryTrimTimer{nullptr};
    QHash<QString, qulonglong> m_readPoints;
    bool m_readPointsLoaded{false};
    int m_readPointSyncInFlight{0};
    int m_readPointSyncRetries{0};
    QTimer* m_profileRefreshTimer{nullptr};
    QTimer* m_friendEventDebounce{nullptr};
    QTimer* m_rebuildContactsTimer{nullptr};
    QSet<QString> m_historyExhausted;
    struct CloudPageState {
        QString lastMsgId;
        bool useOld{false};
        bool initialized{false};
        bool cloudFailed{false};
    };
    QHash<QString, CloudPageState> m_cloudPageState;
    // Newest cached ts per thread captured before a startup/reconnect preload,
    // and the target/pages used while gap-filling toward it when a thread opens.
    QHash<QString, qint64> m_gapFillBaseline;
    QHash<QString, qint64> m_gapFillTarget;
    QHash<QString, int> m_gapFillPages;
    QSet<QString> m_gapUnresolved;
    int m_gapFillFollowUpsTotal{0};
    void recordGapUnresolved(const QString& convId);
    void fetchInitialConversationHistory(const QString& id);
    void fetchCloudHistoryPage(const QString& convId, bool isGroup, bool isMyCloud, const QString& cursor,
                               bool useOld, bool initialOpen, bool allowOldFollowup);
    QVariantMap m_replyTarget;
    class MessageScheduler* m_scheduler{nullptr};
    Platform::DesktopNotifications* m_notifications{nullptr};
    QHash<QString, QString> m_notifiedMsgIds;
    QStringList m_currentMentionIds;
    QString m_voiceStartedId;
    bool m_seenBatchOpen{false};
    int m_composerUrgency{0};
    QHash<QString, int> m_pendingUrgency;
    QStringList m_forwardSourceMsgIds;
    QHash<QString, QString> m_scrollAnchors;
    QHash<QString, double> m_downloadProgress;
    mutable QHash<QString, QString> m_downloadIndex;
    mutable bool m_downloadIndexLoaded{false};
    int m_fileStateRevision{0};
    QString m_pendingDeleteId;
    Models::ConversationItem m_pendingDeleteItem;
    QHash<QString, Models::ConversationItem> m_deleteRestore;
    QTimer* m_pendingDeleteTimer{nullptr};
    Media::VoiceRecorder* m_voiceRecorder{nullptr};
    Platform::PrintPortal* m_printPortal{nullptr};
    Platform::ShortcutMap* m_shortcuts{nullptr};
    Platform::AppLock* m_appLock{nullptr};
    QString m_pendingDeepLink;
    Platform::StorageManager* m_storage{nullptr};
    GroupAdmin* m_groupAdmin{nullptr};
    LabelManager* m_labelManager{nullptr};
    StickerStore* m_stickerStore{nullptr};
    GifStore* m_gifStore{nullptr};
    Models::EmojiCatalog* m_emojiCatalog{nullptr};
    Models::CustomEmojiStore* m_customEmojiStore{nullptr};
    PinBoard* m_pinBoard{nullptr};
    DraftAndReplyLaterStore* m_draftAndReplyLaterStore{nullptr};
    Models::MessageSearchModel* m_messageSearch{nullptr};
    Models::MessageSearchModel* m_fileSearch{nullptr};
    Models::MessageSearchModel* m_peopleSearch{nullptr};
    Models::MessageSearchModel* m_hiddenSearch{nullptr};
    QVariantMap m_sidebarLookupUser;
    bool m_sidebarLookupBusy{false};
    bool m_sidebarLookupHasResult{false};
    QString m_sidebarLookupError;
    quint64 m_sidebarLookupGen{0};
    QString m_screenshotRequest;
    QString m_screenshotTarget;
    Models::RichComposer* m_composer{nullptr};
    bool m_showSyncPrompt{false};
    bool m_syncPromptDismissedThisSession{false};
    bool m_gapSyncPromptShown{false};
    bool m_gapSyncPromptActive{false};
    QString m_voiceTarget;
    QTimer* m_restoreRetryTimer{nullptr};
    QTimer* m_reconnectProbeTimer{nullptr};
    qint64 m_lastPreconnectMs{0};
    QSet<QString> m_downloadsInFlight;
    bool m_loadingHistory{false};
    void resetHistoryLoading();
    bool m_syncing{false};
    quint64 m_accountLoadGen{0};
    quint64 m_logoutGen{0};
    QTimer* m_userLookupTimer{nullptr};

    bool m_isLoggedIn{false};
#ifdef SEN_TESTING
    std::function<void(const QString&)> m_scanUrlForTesting;
#endif
    bool m_isLoggingIn{false};
    bool m_hasLoginError{false};
    bool m_isOfflineMode{false};
    QString m_userName{""};
    QString m_userPhone{""};
    QString m_userAvatar{""};
    QString m_loginStatusMessage;
    QString m_qrImageUrl{""};
    QString m_qrCodeData{""};
    int m_qrSecondsRemaining{120};
    int m_qrSize{0};
    int m_qrLoginStep{0};
    QString m_scannedUserName;
    QString m_scannedUserAvatar;
    QVariantList m_qrMatrix;
    QTimer* m_qrTimer{nullptr};

    QString m_currentConvId{""};
    QString m_lastChatId;
    QString m_currentConvName;
    QString m_currentConvAvatar;
    bool m_isConnected{false};

    bool m_showSettingsModal{false};
    QString m_settingsInitialTab{"appearance"};
    bool m_showUserProfileModal{false};
    int m_profileOriginGlobalX{-1};
    int m_profileOriginGlobalY{-1};
    struct UserProfileData {
        QString userId;
        QString displayName;
        QString zaloName;
        QString avatar;
        QString fullAvatar;
        QString cover;
        int gender{0};
        qint64 dob{0};
        QString sdob;
        QString status;
        QString phoneNumber;
        bool isFriend{false};
        bool isBlocked{false};
    };
    UserProfileData m_myProfile;
    UserProfileData m_activeProfile;
    bool m_profileLoading{false};
    bool m_showAddFriendModal{false};
    bool m_showCreateGroupModal{false};
    bool m_showConversationInfo{false};
    bool m_showForwardModal{false};
    bool m_showCreatePollModal{false};
    QString m_forwardSourceMsgId;
    QString m_forwardSourcePreview;
    QString m_forwardMode{"message"};
    QString m_forwardCardUid;
    QString m_currentNavigationTab{"messages"};

    int m_mobileSyncState{0};
    QString m_mobileSyncStatus;
    int m_mobileSyncProgress{0};
    bool m_autoSyncOnStartup{false};
    bool m_autoSyncAttempted{false};
    bool m_autoSyncFailed{false};
    qint64 m_autoSyncRetryAfterMs{0};
    Sync::MobileHistorySync* m_historySync{nullptr};

    bool m_notifyNewMessage{true};
    bool m_notifyReactions{true};
    bool m_notifyFriendRequests{true};
    QStringList m_currentUnreadReactionIds;
    QString m_currentUnreadReactionIcon;
    static constexpr qint64 kReactionNotifyWindowMs = 120000;
    bool m_notifySound{false};
    bool m_pinnedSectionCollapsed{false};
    bool m_pinnedSectionExpanded{false};
    bool m_antiPeeking{false};
    QString m_defaultReaction{QStringLiteral("like")};
    QString m_chatBackgroundMode{QStringLiteral("none")};
    qreal m_chatBackgroundOpacity{0.15};
    QString m_chatBackgroundImage;
    bool m_showLabelFolders{false};
    QString m_labelFolderStyle{QStringLiteral("classic")};
    QString m_labelFolderBadge{QStringLiteral("initials")};
    bool m_labelFolderShowCount{false};
    bool m_convertEmoticons{false};
    bool m_hardwareAcceleration{false};
    bool m_startupHardwareAcceleration{false};
    bool m_hardwareAccelerationFailed{false};
    QString m_renderBackendChoice{QStringLiteral("auto")};
    QString m_startupRenderBackendChoice{QStringLiteral("auto")};
    int m_vulkanSupport{0};
    bool m_vulkanProbeStarted{false};
    QVariantList m_groupInvites;
    QVariantList m_friendRecommendations;
    QVariantList m_profileRelatedGroups;
    quint64 m_blockedFetchGen{0};
    QSet<QString> m_blockedPendingIds;
    QVariantList m_cachedSystemSounds;
    bool m_systemSoundsLoaded{false};
    bool m_systemSoundsLoading{false};
    QHash<QString, QHash<QString, QVariantList>> m_serverSharedMedia;
    struct LastGroupSender {
        QString uid;
        qint64 ts{0};
    };
    QHash<QString, LastGroupSender> m_lastGroupSender;
    QSet<QString> m_bankCardFetching;
    bool m_startHiddenInTray{false};
    bool m_closeToTray{true};
    bool m_launchHidden{false};
    int m_trayAvailableOverride{-1};

    bool m_blockTyping{false};
    bool m_blockDelivered{false};
    bool m_blockSeen{false};

    QString m_selectedRingtone{"zalo"};
    QString m_selectedNotiSound{"pop"};
    bool m_isPreviewPlaying{false};
    QString m_currentPreviewSound{""};
    QString m_currentPreviewType{""};
    QTimer* m_previewTimer{nullptr};
    QNetworkAccessManager* m_gifNam{nullptr};
    QString m_appLanguage{"en"};

    Models::ConversationModel* m_conversationModel{nullptr};
    Models::MessageModel* m_messageModel{nullptr};
    Models::ContactModel* m_contactModel{nullptr};
    Offline::ZaloOfflineStore* m_offlineStore{nullptr};
    ZaloApiClient* m_apiClient{nullptr};
};

}
