#include "api_config.h"
#include "zalo_client_internal.h"
#include "zalo_session_helpers.h"
#include "platform/print_portal.h"
#include "platform/private_temp.h"
#include "platform/vulkan_probe.h"
#include "fs/file_utils.h"

#include <QGuiApplication>
#include <QProcess>
#include <QTimer>

#include <QCoreApplication>
#include <QCursor>
#include <QDate>
#include <QDateTime>
#include <QSysInfo>
#include <QTimeZone>
#include <QUrl>

namespace Sen::Core::Network {

using namespace Detail;

namespace {
// Full raw Zalo JSON is kept for reply/forward/undo.  Keeping thousands of
// these objects resident was the largest single heap item in a long session.
constexpr int kRawMessageCacheMax = 1200;
constexpr int kRawMessageCacheTarget = 900;
constexpr qint64 kAutoSyncIntervalMs = 6LL * 60 * 60 * 1000;
constexpr qint64 kAutoSyncRetryCooldownMs = 15LL * 60 * 1000;
QString lastIncrementalSyncKey(const QString& uid) {
    return QStringLiteral("mobileSync/lastIncremental/") + uid;
}
QString lastAutoSyncKey(const QString& uid) {
    return QStringLiteral("mobileSync/lastAuto/") + uid;
}
QString partialSyncKey(const QString& uid) {
    return QStringLiteral("mobileSync/partial/") + uid;
}
QString sanitizeAvatarUrl(const QString& value) {
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty()) return {};
    if (trimmed.startsWith('/') || trimmed.startsWith('\\') || trimmed.startsWith('~') || trimmed.startsWith('.'))
        return {};
    const QUrl url(trimmed);
    const QString scheme = url.scheme().toLower();
    if (scheme.isEmpty()) {
        const QUrl guessed = QUrl::fromUserInput(trimmed);
        if (guessed.isValid() && guessed.host().contains('.')
            && (guessed.scheme() == QLatin1String("http") || guessed.scheme() == QLatin1String("https")))
            return guessed.toString();
        return {};
    }
    if (!url.isValid() || url.isLocalFile() || (scheme != QLatin1String("http") && scheme != QLatin1String("https")))
        return {};
    if (url.host().isEmpty()) return {};
    return trimmed;
}
} // namespace

void ZaloClient::setShowSettingsModal(bool show) {
    if (m_showSettingsModal != show) {
        m_showSettingsModal = show;
        emit settingsModalChanged();
    }
}

void ZaloClient::openSettings(const QString& initialTab) {
    m_settingsInitialTab = initialTab.isEmpty() ? "appearance" : initialTab;
    m_showSettingsModal = true;
    m_showUserProfileModal = false;
    loadServerSettings();
    emit settingsModalChanged();
}

void ZaloClient::closeSettings() {
    m_showSettingsModal = false;
    emit settingsModalChanged();
}

void ZaloClient::setShowUserProfileModal(bool show) {
    if (m_showUserProfileModal != show) {
        m_showUserProfileModal = show;
        emit userProfileModalChanged();
    }
}

QString ZaloClient::profileUserId() const { return m_activeProfile.userId; }
bool ZaloClient::profileIsSelf() const { return m_activeProfile.userId.isEmpty() || m_activeProfile.userId == m_myUid; }
bool ZaloClient::profileIsOnline() const {
    return !m_activeProfile.userId.isEmpty() && m_onlineIds.contains(m_activeProfile.userId);
}
QString ZaloClient::profileDisplayName() const { return m_activeProfile.displayName; }
QString ZaloClient::profileZaloName() const { return m_activeProfile.zaloName; }
QString ZaloClient::profileAvatar() const { return m_activeProfile.avatar; }
QString ZaloClient::profileFullAvatar() const { return m_activeProfile.fullAvatar; }
QString ZaloClient::profileCover() const { return m_activeProfile.cover; }
int ZaloClient::profileGender() const { return m_activeProfile.gender; }
QString ZaloClient::profileDob() const {
    if (!m_activeProfile.sdob.isEmpty()
        && !(m_activeProfile.sdob == QLatin1String("01/01/1970") && m_activeProfile.dob == 0)) {
        return m_activeProfile.sdob;
    }
    if (m_activeProfile.dob > 0) {
        return QDateTime::fromSecsSinceEpoch(m_activeProfile.dob, QTimeZone::utc())
            .toString(QStringLiteral("dd/MM/yyyy"));
    }
    return {};
}
QString ZaloClient::profileBio() const { return m_activeProfile.status; }
QString ZaloClient::profilePhone() const { return m_activeProfile.phoneNumber; }
bool ZaloClient::profileIsFriend() const { return m_activeProfile.isFriend; }
bool ZaloClient::profileIsOfficial() const {
    return isOfficialOrSystemAccount(m_activeProfile.userId, m_activeProfile.displayName);
}
bool ZaloClient::isOfficialAccountForTesting(const QJsonObject& user) { return isOfficialAccount(user); }
bool ZaloClient::profileIsBlocked() const { return m_activeProfile.isBlocked; }
bool ZaloClient::profileIsInactive() const { return m_inactiveIds.contains(m_activeProfile.userId); }

bool ZaloClient::currentConversationBlocked() const {
    return !m_currentConvId.isEmpty() && !isGroupThread(m_currentConvId) && m_blockedIds.contains(m_currentConvId);
}

void ZaloClient::noteAccountFlags(const QString& uid, const QJsonObject& profile) {
    if (uid.isEmpty() || uid.startsWith('g')) return;
    if (isOfficialAccount(profile)) m_officialIds.insert(uid);
    else if (profile.contains("type") || profile.contains("oaInfo") || profile.contains("bizPkg")) m_officialIds.remove(uid);
    bool changed = false;
    if (const QJsonValue status = profile.value("accountStatus"); !status.isUndefined() && !status.isNull()) {
        const bool inactive = status.toVariant().toInt() != 0;
        changed |= inactive ? !m_inactiveIds.contains(uid) : m_inactiveIds.contains(uid);
        if (inactive) m_inactiveIds.insert(uid);
        else m_inactiveIds.remove(uid);
    }
    if (const QJsonValue blocked = profile.value("isBlocked"); !blocked.isUndefined() && !blocked.isNull()) {
        const bool on = blocked.toVariant().toInt() == 1 || blocked.toBool();
        changed |= on ? !m_blockedIds.contains(uid) : m_blockedIds.contains(uid);
        if (on) m_blockedIds.insert(uid);
        else m_blockedIds.remove(uid);
    }
    if (changed && uid == m_currentConvId) {
        emit composerStateChanged();
        emit conversationStatusChanged();
    }
}

QString ZaloClient::listAvatarOf(const QString& threadId) const {
    return isGroupThread(threadId) ? m_groups.value(threadId).avatar : avatarOf(threadId);
}

bool ZaloClient::knowsFullAvatar(const QString& threadId) const {
    const auto it = m_fullAvatars.constFind(threadId);
    return it != m_fullAvatars.cend() && (it->thumb.isEmpty() || it->thumb == listAvatarOf(threadId));
}

QString ZaloClient::fullAvatarOf(const QString& threadId) const {
    return knowsFullAvatar(threadId) ? m_fullAvatars.value(threadId).url : QString();
}

void ZaloClient::rememberFullAvatar(const QString& threadId, const QString& url, const QString& thumb) {
    m_fullAvatars.insert(threadId, {sanitizeAvatarUrl(url), thumb});
    emit fullAvatarChanged(threadId);
}

void ZaloClient::requestFullAvatar(const QString& threadId) {
    if (threadId.isEmpty() || threadId == myCloudId() || !m_isLoggedIn || !m_apiClient || !m_apiClient->session())
        return;
    if (knowsFullAvatar(threadId) || m_fullAvatarPending.contains(threadId)) return;
    if (isGroupThread(threadId)) {
        requestFullGroupAvatar(threadId);
        return;
    }
    m_fullAvatarPending.insert(threadId);
    const quint64 gen = m_accountLoadGen;
    const QString thumb = listAvatarOf(threadId);
    m_apiClient->session()->fetchFullAvatar(threadId, [this, threadId, thumb, gen](bool ok, const QJsonValue& data,
                                                                                   const QString&, int) {
        if (gen != m_accountLoadGen) return;
        m_fullAvatarPending.remove(threadId);
        if (!ok) return;
        const QJsonObject obj = data.toObject();
        QString url = obj.value("full_avatar").toString().trimmed();
        if (url.isEmpty()) url = obj.value("avatar").toString().trimmed();
        if (sanitizeAvatarUrl(url).isEmpty()) return;
        rememberFullAvatar(threadId, url, thumb);
        emit currentConversationBackgroundChanged();
    });
}

void ZaloClient::requestFullGroupAvatar(const QString& groupId) {
    if (listAvatarOf(groupId).isEmpty()) return;
    m_fullAvatarPending.insert(groupId);
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->fetchGroupInfo({groupId}, [this, groupId, gen](bool ok, const QJsonValue& data,
                                                                           const QString&, int) {
        if (gen != m_accountLoadGen) return;
        m_fullAvatarPending.remove(groupId);
        if (ok) applyGroupInfo(data.toObject().value("gridInfoMap").toObject());
    });
}

void ZaloClient::openUserProfile() {
    viewProfile(m_myUid);
}

void ZaloClient::viewProfile(const QString& userId) {
    const QPoint origin = QCursor::pos();
    m_profileOriginGlobalX = origin.x();
    m_profileOriginGlobalY = origin.y();
    m_profileRelatedGroups.clear();
    if (userId.isEmpty() || userId == m_myUid) {
        if (m_myProfile.userId.isEmpty()) {
            m_myProfile.userId = m_myUid;
            m_myProfile.displayName = m_userName;
            m_myProfile.avatar = m_userAvatar;
            m_myProfile.phoneNumber = m_userPhone;
        }
        m_myProfile.fullAvatar.clear();
        m_activeProfile = m_myProfile;
        m_activeProfile.fullAvatar.clear();
        m_profileLoading = false;
        m_showUserProfileModal = true;
        emit currentProfileChanged();
        emit userProfileModalChanged();
        return;
    }

    m_profileLoading = true;
    m_activeProfile = UserProfileData{};
    m_activeProfile.userId = userId;
    m_activeProfile.fullAvatar = fullAvatarOf(userId);
    if (m_users.contains(userId)) {
        m_activeProfile.displayName = m_users[userId].name;
        m_activeProfile.avatar = m_users[userId].avatar;
    }
    m_activeProfile.isFriend = m_friendIds.contains(userId);
    m_activeProfile.isBlocked = false;
    m_showUserProfileModal = true;
    emit currentProfileChanged();
    emit userProfileModalChanged();

    if (m_isLoggedIn && m_apiClient->session()) {
        requestFullAvatar(userId);
        const quint64 gen = m_accountLoadGen;
        if (userId != myCloudId()) {
            m_apiClient->session()->fetchRelatedFriendGroups({userId}, [this, userId, gen](bool ok, const QJsonValue& data, const QString&, int) {
                if (gen != m_accountLoadGen || !ok || !m_showUserProfileModal || m_activeProfile.userId != userId) return;
                const QJsonObject relMap = data.toObject().value("groupRelateds").toObject();
                const QJsonArray arr = relMap.value(userId).toArray();
                QVariantList groups;
                for (const QJsonValue& v : arr) {
                    const QString gid = v.isObject() ? v.toObject().value("grid").toString() : v.toString();
                    if (gid.isEmpty()) continue;
                    const Profile gp = m_groups.value(gid);
                    groups.append(QVariantMap{
                        {"id", gid},
                        {"name", gp.name.isEmpty() ? gid : gp.name},
                        {"avatar", gp.avatar},
                        {"memberCount", gp.memberCount},
                    });
                }
                m_profileRelatedGroups = groups;
                emit currentProfileChanged();
            });
        }
        auto applyProfileJson = [this, userId, gen](const QJsonObject& p) {
            if (gen != m_accountLoadGen || p.isEmpty() || !m_showUserProfileModal || m_activeProfile.userId != userId) return;
            const QString name = pickName(p);
            if (!name.isEmpty()) m_activeProfile.displayName = name;
            m_activeProfile.zaloName = p.value("zaloName").toString(m_activeProfile.displayName);
            m_activeProfile.avatar = p.value("avatar").toString(m_activeProfile.avatar);
            m_activeProfile.cover = backgroundOf(p);
            m_activeProfile.gender = p.value("gender").toInt(0);
            m_activeProfile.dob = p.value("dob").toVariant().toLongLong();
            m_activeProfile.sdob = p.value("sdob").toString();
            m_activeProfile.status = p.value("status").toString();
            m_activeProfile.phoneNumber = p.value("phoneNumber").toString();
            m_activeProfile.isFriend = p.value("isFr").toInt() == 1 || m_friendIds.contains(userId);
            m_activeProfile.isBlocked = p.value("isBlocked").toInt() == 1 || m_blockedIds.contains(userId);
            if (!name.isEmpty()) {
                m_users[userId] = {name, m_activeProfile.avatar, 0};
                persistProfile(userId, false);
                if (m_conversationModel->contains(userId)) applyProfileToConversation(userId);
                m_groupMembersCache.clear();
            m_messageModel->refreshSenders();
            }
            m_activeProfile.fullAvatar = fullAvatarOf(userId);
            requestFullAvatar(userId);
            noteAccountFlags(userId, p);
        };
        m_apiClient->session()->fetchUserInfo({userId}, [this, userId, gen, applyProfileJson](bool ok, const QJsonValue& data,
                                                                                         const QString&, int) {
            if (gen != m_accountLoadGen) return;
            QJsonObject p;
            if (ok) {
                const QJsonObject changed = data.toObject().value("changed_profiles").toObject();
                if (changed.contains(userId)) {
                    p = changed.value(userId).toObject();
                } else if (changed.contains(userId + "_0")) {
                    p = changed.value(userId + "_0").toObject();
                } else if (!changed.isEmpty()) {
                    p = changed.begin().value().toObject();
                }
            }
            if (!p.isEmpty()) {
                m_profileLoading = false;
                applyProfileJson(p);
                emit currentProfileChanged();
                return;
            }
            if (!m_isLoggedIn || !m_apiClient->session()) {
                m_profileLoading = false;
                emit currentProfileChanged();
                return;
            }
            m_apiClient->session()->fetchGroupMembersInfo({userId}, [this, userId, gen, applyProfileJson](bool ok2,
                                                                                                     const QJsonValue& d2,
                                                                                                     const QString&, int) {
                if (gen != m_accountLoadGen) return;
                m_profileLoading = false;
                if (ok2) {
                    const QJsonObject profiles = d2.toObject().value("profiles").toObject();
                    QJsonObject p2;
                    if (profiles.contains(userId)) p2 = profiles.value(userId).toObject();
                    else if (profiles.contains(userId + "_0")) p2 = profiles.value(userId + "_0").toObject();
                    else if (!profiles.isEmpty()) p2 = profiles.begin().value().toObject();
                    if (!p2.isEmpty()) applyProfileJson(p2);
                }
                emit currentProfileChanged();
            });
        });
    }
}

void ZaloClient::closeUserProfile() {
    m_showUserProfileModal = false;
    emit userProfileModalChanged();
}

void ZaloClient::updateMyProfile(const QString& name, int gender, const QString& dob, const QString& bio) {
    if (name.trimmed().isEmpty()) {
        emit notice(L("Tên hiển thị không được để trống", "Display name cannot be empty"));
        return;
    }
    const QString cleanName = name.trimmed();
    const QString cleanBio = bio.trimmed();
    const QString rawDob = dob.trimmed();
    QString apiDob;
    QString displayDob;
    qint64 dobSecs = m_myProfile.dob;
    if (!rawDob.isEmpty()) {
        QDate parsed = QDate::fromString(rawDob, QStringLiteral("dd/MM/yyyy"));
        if (!parsed.isValid()) parsed = QDate::fromString(rawDob, QStringLiteral("d/M/yyyy"));
        if (!parsed.isValid()) parsed = QDate::fromString(rawDob, QStringLiteral("dd-MM-yyyy"));
        if (!parsed.isValid()) parsed = QDate::fromString(rawDob, QStringLiteral("yyyy-MM-dd"));
        if (!parsed.isValid() || parsed.year() < 1900 || parsed > QDate::currentDate()) {
            emit notice(L("Ngày sinh không hợp lệ (dùng định dạng dd/MM/yyyy)",
                          "Invalid birthday (use dd/MM/yyyy format)"));
            return;
        }
        apiDob = parsed.toString(QStringLiteral("yyyy-MM-dd"));
        displayDob = parsed.toString(QStringLiteral("dd/MM/yyyy"));
        dobSecs = parsed.startOfDay(QTimeZone::utc()).toSecsSinceEpoch();
    } else if (m_myProfile.dob > 0) {
        const QDate existing = QDateTime::fromSecsSinceEpoch(m_myProfile.dob, QTimeZone::utc()).date();
        if (existing.isValid()) {
            apiDob = existing.toString(QStringLiteral("yyyy-MM-dd"));
            displayDob = existing.toString(QStringLiteral("dd/MM/yyyy"));
        }
    }
    const bool bioChanged = cleanBio != m_myProfile.status;

    m_myProfile.displayName = cleanName;
    m_myProfile.gender = gender;
    m_myProfile.dob = dobSecs;
    m_myProfile.sdob = displayDob;
    m_myProfile.status = cleanBio;
    m_userName = cleanName;
    m_activeProfile = m_myProfile;

    emit userProfileChanged();
    emit currentProfileChanged();
    saveSession();

    if (m_isLoggedIn && m_apiClient->session()) {
        const quint64 gen = m_accountLoadGen;
        auto pending = std::make_shared<int>(bioChanged ? 2 : 1);
        auto failed = std::make_shared<bool>(false);
        QPointer<ZaloClient> self(this);
        auto settle = [self, gen, pending, failed]() {
            if (!self || gen != self->m_accountLoadGen || *failed) return;
            if (--(*pending) == 0) emit self->notice(self->L("Đã cập nhật thông tin cá nhân", "Profile updated successfully"));
        };
        m_apiClient->session()->updateProfile(cleanName, gender, apiDob,
            [self, gen, settle, failed](bool ok, const QJsonValue&, const QString& err, int code) {
                if (!self || gen != self->m_accountLoadGen) return;
                if (!ok) {
                    *failed = true;
                    emit self->notice(self->L("Không thể cập nhật hồ sơ: ", "Failed to update profile: ") + self->friendlyError(err, code));
                }
                settle();
            });
        if (bioChanged) {
            m_apiClient->session()->updateProfileBio(cleanBio,
                [self, gen, settle, failed](bool ok, const QJsonValue&, const QString& err, int code) {
                    if (!self || gen != self->m_accountLoadGen) return;
                    if (!ok) {
                        *failed = true;
                        emit self->notice(self->L("Không thể cập nhật trạng thái: ", "Failed to update status: ") + self->friendlyError(err, code));
                    }
                    settle();
                });
        }
    } else {
        emit notice(L("Đã cập nhật thông tin cá nhân", "Profile updated successfully"));
    }
}

void ZaloClient::updateMyStatus(const QString& status) {
    const QString clean = status.trimmed();
    if (clean == m_myProfile.status) return;
    const QString previous = m_myProfile.status;
    m_myProfile.status = clean;
    if (m_activeProfile.userId == m_myUid || m_activeProfile.userId.isEmpty()) m_activeProfile.status = clean;
    emit userProfileChanged();
    emit currentProfileChanged();
    saveSession();
    if (!m_isLoggedIn || !m_apiClient->session()) return;
    const quint64 gen = m_accountLoadGen;
    QPointer<ZaloClient> self(this);
    m_apiClient->session()->updateProfileBio(clean, [self, gen, previous](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!self || gen != self->m_accountLoadGen) return;
        if (ok) {
            emit self->notice(self->L("Đã cập nhật trạng thái", "Status updated"));
            return;
        }
        self->m_myProfile.status = previous;
        if (self->m_activeProfile.userId == self->m_myUid || self->m_activeProfile.userId.isEmpty()) self->m_activeProfile.status = previous;
        emit self->userProfileChanged();
        emit self->currentProfileChanged();
        emit self->notice(self->L("Không thể cập nhật trạng thái: ", "Failed to update status: ") + self->friendlyError(err, code));
    });
}

void ZaloClient::blockUser(const QString& userId) {
    if (userId.isEmpty() || userId == m_myUid) return;
    const bool wasBlocked = m_blockedIds.contains(userId)
        || (m_activeProfile.userId == userId && m_activeProfile.isBlocked);
    auto restore = [this, userId, wasBlocked]() {
        if (wasBlocked) {
            m_blockedIds.insert(userId);
            if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = true;
        } else {
            m_blockedIds.remove(userId);
            if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = false;
        }
        emit currentProfileChanged();
        emit composerStateChanged();
    };
    if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = true;
    m_blockedIds.insert(userId);
    emit currentProfileChanged();
    emit composerStateChanged();
    if (!m_isLoggedIn || !m_apiClient->session()) {
        restore();
        emit notice(L("Không thể chặn: ", "Failed to block: ") + friendlyError(QStringLiteral("not_logged_in")));
        return;
    }
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->blockUser(userId, [this, userId, gen, restore](bool ok, const QJsonValue&, const QString& err, int code) {
        if (gen != m_accountLoadGen) return;
        if (ok) {
            refreshBlockedUsers();
            emit notice(L("Bạn đã chặn tin nhắn và cuộc gọi từ người này", "You blocked messages and calls from this person"));
            return;
        }
        restore();
        emit notice(L("Không thể chặn: ", "Failed to block: ") + friendlyError(err, code));
    });
}

void ZaloClient::unblockUser(const QString& userId) {
    if (userId.isEmpty() || userId == m_myUid) return;
    const bool wasBlocked = m_blockedIds.contains(userId)
        || (m_activeProfile.userId == userId && m_activeProfile.isBlocked);
    auto restore = [this, userId, wasBlocked]() {
        if (wasBlocked) {
            m_blockedIds.insert(userId);
            if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = true;
        } else {
            m_blockedIds.remove(userId);
            if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = false;
        }
        emit currentProfileChanged();
        emit composerStateChanged();
    };
    if (m_activeProfile.userId == userId) m_activeProfile.isBlocked = false;
    m_blockedIds.remove(userId);
    emit currentProfileChanged();
    emit composerStateChanged();
    if (!m_isLoggedIn || !m_apiClient->session()) {
        restore();
        emit notice(L("Không thể bỏ chặn: ", "Failed to unblock: ") + friendlyError(QStringLiteral("not_logged_in")));
        return;
    }
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->unblockUser(userId, [this, userId, gen, restore](bool ok, const QJsonValue&, const QString& err, int code) {
        if (gen != m_accountLoadGen) return;
        if (ok) {
            refreshBlockedUsers();
            emit notice(L("Đã bỏ chặn người dùng này", "User unblocked"));
            return;
        }
        restore();
        emit notice(L("Không thể bỏ chặn: ", "Failed to unblock: ") + friendlyError(err, code));
    });
}

void ZaloClient::refreshBlockedUsers() {
    if (!m_isLoggedIn || !m_apiClient->session()) return;
    constexpr int kCount = 100;
    constexpr int kMaxPages = 100;
    const quint64 gen = ++m_blockedFetchGen;
    m_blockedPendingIds.clear();
    auto requestPage = std::make_shared<std::function<void(int)>>();
    const std::weak_ptr<std::function<void(int)>> weakRequest = requestPage;
    *requestPage = [this, gen, weakRequest](int page) {
        if (!m_isLoggedIn || !m_apiClient->session()) return;
        m_apiClient->session()->fetchBlockedUsers(page, kCount, [this, gen, page, keep = weakRequest.lock()](bool ok, const QJsonValue& data, const QString&, int) {
            if (!m_isLoggedIn || gen != m_blockedFetchGen) return;
            const QJsonObject obj = data.toObject();
            const bool wellFormed = ok && (obj.contains("profiles") || data.isArray());
            if (!wellFormed) {
                m_blockedPendingIds.clear();
                return;
            }
            const QJsonArray arr = obj.contains("profiles") ? obj.value("profiles").toArray() : data.toArray();
            for (const QJsonValue& v : arr) {
                const QJsonObject u = v.toObject();
                const QString uid = idOf(u.value("userId"));
                if (uid.isEmpty() || m_blockedPendingIds.contains(uid)) continue;
                m_blockedPendingIds.insert(uid);
                const QString name = pickName(u);
                const QString avatar = pickAvatar(u);
                if (!name.isEmpty() || !avatar.isEmpty()) {
                    Profile p = m_users.value(uid);
                    if (!name.isEmpty()) p.name = name;
                    if (!avatar.isEmpty()) p.avatar = avatar;
                    m_users.insert(uid, p);
                }
            }
            if (arr.size() >= kCount && page < kMaxPages && keep) {
                (*keep)(page + 1);
                return;
            }
            if (m_blockedIds != m_blockedPendingIds) {
                m_blockedIds = m_blockedPendingIds;
                emit composerStateChanged();
                emit currentProfileChanged();
            }
            m_blockedPendingIds.clear();
        });
    };
    (*requestPage)(1);
}

void ZaloClient::removeFriend(const QString& userId) {
    if (userId.isEmpty() || userId == m_myUid) return;
    if (!m_isLoggedIn || !m_apiClient->session()) {
        emit notice(L("Không thể xóa bạn bè: ", "Failed to remove friend: ") + friendlyError(QStringLiteral("not_logged_in")));
        return;
    }
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->removeFriend(userId, [this, userId, gen](bool ok, const QJsonValue&, const QString& err, int code) {
        if (gen != m_accountLoadGen || !m_isLoggedIn) return;
        if (!ok) {
            emit notice(L("Không thể xóa bạn bè: ", "Failed to remove friend: ") + friendlyError(err, code));
            return;
        }
        m_friendIds.remove(userId);
        persistProfile(userId, false);
        if (m_activeProfile.userId == userId) m_activeProfile.isFriend = false;
        rebuildContacts();
        emit currentProfileChanged();
        emit notice(L("Đã xóa khỏi danh sách bạn bè", "Removed from friends list"));
    });
}

void ZaloClient::setShowAddFriendModal(bool show) {
    if (m_showAddFriendModal != show) {
        m_showAddFriendModal = show;
        emit addFriendModalChanged();
    }
}

void ZaloClient::openAddFriend() {
    m_showAddFriendModal = true;
    m_showCreateGroupModal = false;
    emit addFriendModalChanged();
}

void ZaloClient::closeAddFriend() {
    m_showAddFriendModal = false;
    emit addFriendModalChanged();
}

void ZaloClient::setShowCreateGroupModal(bool show) {
    if (m_showCreateGroupModal != show) {
        m_showCreateGroupModal = show;
        emit createGroupModalChanged();
    }
}

void ZaloClient::openCreateGroup() {
    m_showCreateGroupModal = true;
    m_showAddFriendModal = false;
    emit createGroupModalChanged();
}

void ZaloClient::closeCreateGroup() {
    m_showCreateGroupModal = false;
    emit createGroupModalChanged();
}

void ZaloClient::setShowConversationInfo(bool show) {
    if (m_showConversationInfo != show) {
        m_showConversationInfo = show;
        emit conversationInfoChanged();
    }
}

void ZaloClient::toggleConversationInfo() {
    m_showConversationInfo = !m_showConversationInfo;
    emit conversationInfoChanged();
}

void ZaloClient::setShowForwardModal(bool show) {
    if (m_showForwardModal != show) {
        m_showForwardModal = show;
        emit forwardModalChanged();
    }
}

void ZaloClient::openShareCard(const QString& userId, const QString& name) {
    if (userId.isEmpty()) return;
    m_forwardMode = QStringLiteral("card");
    m_forwardCardUid = userId;
    m_forwardSourceMsgId.clear();
    m_forwardSourcePreview = name.isEmpty() ? displayNameOf(userId) : name;
    m_showForwardModal = true;
    emit forwardModalChanged();
}

void ZaloClient::openSendCardPicker() {
    if (m_currentConvId.isEmpty()) return;
    m_forwardMode = QStringLiteral("pickContact");
    m_forwardCardUid.clear();
    m_forwardSourceMsgId.clear();
    m_forwardSourcePreview = L("Gửi danh thiếp tới ", "Send a contact card to ") + m_currentConvName;
    m_showForwardModal = true;
    emit forwardModalChanged();
}

QVariantList ZaloClient::friendsForCard(const QString& query) const {
    const QStringList terms = Models::foldTerms(query.trimmed());
    QVariantList out;
    for (const QString& id : m_friendIds) {
        const QString name = displayNameOf(id);
        if (name.isEmpty()) continue;
        if (!terms.isEmpty() && !Models::containsAllTerms(Models::foldForSearch(name), terms)) continue;
        out.append(QVariantMap{{"id", id}, {"name", name}, {"avatar", m_users.value(id).avatar}});
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return QString::localeAwareCompare(a.toMap().value("name").toString(), b.toMap().value("name").toString()) < 0;
    });
    return out;
}

QVariantList ZaloClient::conversationsForForward(const QString& query) const {
    const QString trimmed = query.trimmed();
    const QStringList terms = Models::foldTerms(trimmed);
    const bool revealHidden = m_conversationModel->hiddenPinReveal();
    QVector<const Models::ConversationItem*> matched;
    const auto& items = m_conversationModel->conversations();
    matched.reserve(items.size());
    for (const auto& c : items) {
        if (!revealHidden && m_hiddenThreads.contains(c.id)) continue;
        if (!terms.isEmpty()) {
            const QString foldedName = c.foldedName.isEmpty() ? Models::foldForSearch(c.name) : c.foldedName;
            if (!Models::containsAllTerms(foldedName, terms)) continue;
        }
        matched.append(&c);
    }
    std::sort(matched.begin(), matched.end(), [](const Models::ConversationItem* a, const Models::ConversationItem* b) {
        if (a->isPinned != b->isPinned) return a->isPinned;
        return a->lastTs > b->lastTs;
    });
    QVariantList out;
    out.reserve(matched.size());
    for (const auto* c : matched) {
        out.append(QVariantMap{
            {QStringLiteral("id"), c->id},
            {QStringLiteral("name"), c->name},
            {QStringLiteral("avatarUrl"), c->avatarUrl},
            {QStringLiteral("isGroup"), c->isGroup},
            {QStringLiteral("memberCount"), c->memberCount},
            {QStringLiteral("memberAvatars"), m_conversationModel->memberAvatars(c->id)},
            {QStringLiteral("lastMessage"), c->lastMessage},
        });
    }
    return out;
}

void ZaloClient::openForwardModal(const QString& msgId, const QString& previewText) {
    if (!(m_messageModel->getMessageById(msgId).value(QStringLiteral("actions")).toInt() & Models::MessageModel::ActionForward)) {
        emit notice(L("Không thể chuyển tiếp tin nhắn này", "This message can't be forwarded"));
        return;
    }
    m_forwardMode = QStringLiteral("message");
    m_forwardCardUid.clear();
    m_forwardSourceMsgId = msgId;
    m_forwardSourcePreview = previewText;
    m_showForwardModal = true;
    emit forwardModalChanged();
}

void ZaloClient::closeForwardModal() {
    m_showForwardModal = false;
    m_forwardSourceMsgIds.clear();
    m_forwardSourceMsgId.clear();
    m_forwardSourcePreview.clear();
    m_forwardCardUid.clear();
    m_forwardMode = QStringLiteral("message");
    emit forwardModalChanged();
}

void ZaloClient::setShowCreatePollModal(bool show) {
    if (m_showCreatePollModal != show) {
        m_showCreatePollModal = show;
        emit createPollModalChanged();
    }
}

void ZaloClient::openCreatePollModal() {
    m_showCreatePollModal = true;
    emit createPollModalChanged();
}

void ZaloClient::closeCreatePollModal() {
    m_showCreatePollModal = false;
    emit createPollModalChanged();
}

void ZaloClient::createPoll(const QString& groupId, const QString& question, const QStringList& options,
                            const QVariantMap& settings) {
    if (groupId.isEmpty()) return;
    const QString problem = pollDraftError(question, options);
    if (!problem.isEmpty()) {
        emit notice(problem);
        return;
    }
    if (!m_isLoggedIn) {
        emit notice(L("Cần kết nối để tạo bình chọn", "Creating a poll needs a connection"));
        return;
    }
    QStringList clean;
    for (const QString& o : options) {
        if (!o.trimmed().isEmpty()) clean.append(o.trimmed());
    }
    m_apiClient->session()->createPoll(groupId, question.trimmed(), clean, settings,
        [this, groupId](bool ok, const QJsonValue& data, const QString& err, int code) {
            if (!ok) {
                emit notice(pollErrorText(L("Tạo bình chọn thất bại: ", "Couldn't create the poll: "), err, code));
                return;
            }
            const QJsonObject detail = data.toObject();
            const qint64 pollId = detail.value("poll_id").toVariant().toLongLong();
            if (pollId > 0) {
                m_pollGroups.insert(pollId, groupId);
                storePollDetail(pollId, detail);
            }
            closeCreatePollModal();
        });
}

void ZaloClient::openPollDialog(qint64 pollId, const QString& groupId, bool voters) {
    if (pollId <= 0) return;
    if (!groupId.isEmpty()) m_pollGroups.insert(pollId, groupId);
    m_pollDialogId = pollId;
    m_pollDialogGroupId = groupId.isEmpty() ? m_pollGroups.value(pollId) : groupId;
    m_pollDialogVoters = voters;
    emit pollDialogChanged();
    refreshPoll(pollId, true);
}

void ZaloClient::closePollDialog() {
    if (m_pollDialogId == 0) return;
    m_pollDialogId = 0;
    m_pollDialogVoters = false;
    emit pollDialogChanged();
}

void ZaloClient::submitPollChoices(qint64 pollId, const QVariantList& selectedIds, const QStringList& newOptions,
                                   const QVariantList& newVoted) {
    if (pollId <= 0) return;
    if (!m_isLoggedIn) {
        emit notice(L("Cần kết nối để bình chọn", "Voting needs a connection"));
        return;
    }
    const QJsonObject detail = m_pollDetails.value(pollId);
    const bool multi = detail.value("allow_multi_choices").toBool();
    QList<int> ids;
    for (const QVariant& v : selectedIds) {
        const int id = v.toInt();
        if (id > 0 && !ids.contains(id)) ids.append(id);
    }
    QSet<QString> existing;
    const QJsonArray currentOptions = detail.value("options").toArray();
    for (const QJsonValue& v : currentOptions)
        existing.insert(v.toObject().value("content").toString().simplified().toCaseFolded());
    QJsonArray added;
    int newVotedCount = 0;
    for (int i = 0; i < newOptions.size(); ++i) {
        const QString text = newOptions.at(i).trimmed();
        if (text.isEmpty()) continue;
        const QString key = text.simplified().toCaseFolded();
        if (text.size() > 120) {
            emit notice(L("Mỗi phương án tối đa 120 ký tự.", "Each option can be at most 120 characters."));
            return;
        }
        if (existing.contains(key)) {
            emit notice(L("Phương án được thêm đã tồn tại", "That option already exists"));
            return;
        }
        existing.insert(key);
        const bool voted = i < newVoted.size() && newVoted.at(i).toBool();
        if (voted) ++newVotedCount;
        added.append(QJsonObject{{"voted", voted}, {"content", text}});
    }
    if (currentOptions.size() + added.size() > 30) {
        emit notice(L("Bạn đã tạo quá số lựa chọn cho phép (30).", "A poll can have at most 30 options."));
        return;
    }
    if (!multi && ids.size() + newVotedCount > 1) {
        emit notice(L("Bình chọn này chỉ cho chọn một phương án.", "This poll allows only one choice."));
        return;
    }
    const bool wasJoined = detail.value("joined").toBool();
    if (ids.isEmpty() && added.isEmpty() && !wasJoined) {
        emit notice(selectedIds.isEmpty()
                        ? L("Hãy chọn một phương án trước khi bình chọn", "Choose an option before voting")
                        : L("Không xác định được phương án đã chọn, vui lòng thử lại", "Couldn't identify the selected option, please try again"));
        return;
    }
    auto done = [this, pollId, ids](bool ok, const QJsonValue& data, const QString& err, int code) {
        if (!ok) {
            emit notice(pollErrorText(L("Bình chọn thất bại: ", "Vote failed: "), err, code));
            refreshPoll(pollId, true);
            return;
        }
        const QJsonArray options = data.toObject().value("options").toArray();
        if (m_pollDetails.contains(pollId)) {
            QJsonObject merged = m_pollDetails.value(pollId);
            if (!options.isEmpty()) {
                merged["options"] = options;
            } else {
                QJsonArray marked;
                for (const QJsonValue& v : merged.value("options").toArray()) {
                    QJsonObject o = v.toObject();
                    o["voted"] = ids.contains(o.value("option_id").toInt());
                    marked.append(o);
                }
                merged["options"] = marked;
            }
            bool joined = false;
            for (const QJsonValue& v : merged.value("options").toArray()) joined = joined || v.toObject().value("voted").toBool();
            merged["joined"] = joined;
            storePollDetail(pollId, merged);
        }
        refreshPoll(pollId, true);
        QTimer::singleShot(2000, this, [this, pollId]() { refreshPoll(pollId, true); });
    };
    if (!added.isEmpty()) m_apiClient->session()->addPollOptions(pollId, added, ids, done);
    else m_apiClient->session()->votePoll(pollId, ids, done);
}

void ZaloClient::sharePoll(qint64 pollId) {
    if (pollId <= 0 || !m_isLoggedIn) return;
    m_apiClient->session()->sharePoll(pollId, [this](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!ok) {
            emit notice(L("Không chia sẻ được bình chọn: ", "Failed to share poll: ") + friendlyError(err, code));
            return;
        }
        emit notice(L("Đã chia sẻ bình chọn vào nhóm", "Poll shared to the group"));
    });
}

void ZaloClient::lockPoll(qint64 pollId) {
    if (pollId <= 0 || !m_isLoggedIn) return;
    if (m_pollDetails.contains(pollId) && !canManagePoll(pollId, m_pollDetails.value(pollId))) {
        emit notice(L("Bạn không có quyền khóa bình chọn này", "You can't close this poll"));
        return;
    }
    m_apiClient->session()->lockPoll(pollId, [this, pollId](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!ok) {
            emit notice(pollErrorText(L("Không khóa được bình chọn: ", "Couldn't close the poll: "), err, code));
            return;
        }
        refreshPoll(pollId, true);
        emit notice(L("Đã khóa bình chọn", "Poll closed"));
    });
}

void ZaloClient::changeGroupName(const QString& groupId, const QString& newName) {
    if (groupId.isEmpty() || newName.trimmed().isEmpty()) return;
    const QString cleanName = newName.trimmed();
    if (m_currentConvId == groupId) {
        m_currentConvName = cleanName;
        emit currentConversationChanged();
    }
    m_conversationModel->updateProfile(groupId, cleanName, QString());
    if (m_isLoggedIn && m_apiClient->session()) {
        const quint64 gen = m_accountLoadGen;
        m_apiClient->session()->changeGroupName(groupId, cleanName, [this, gen](bool ok, const QJsonValue&, const QString& err, int code) {
            if (gen != m_accountLoadGen) return;
            if (!ok) {
                emit notice(L("Không đổi được tên nhóm: ", "Failed to rename group: ") + friendlyError(err, code));
            } else {
                emit notice(L("Đã đổi tên nhóm thành công", "Group name updated successfully"));
            }
        });
    }
}

void ZaloClient::removeMemberFromGroup(const QString& groupId, const QString& memberId) {
    if (groupId.isEmpty() || memberId.isEmpty()) return;
    if (m_isLoggedIn && m_apiClient->session()) {
        const quint64 gen = m_accountLoadGen;
        m_apiClient->session()->removeUserFromGroup(groupId, memberId, [this, groupId, gen](bool ok, const QJsonValue&, const QString& err, int code) {
            if (gen != m_accountLoadGen) return;
            if (!ok) {
                emit notice(L("Xóa thành viên thất bại: ", "Failed to remove member: ") + friendlyError(err, code));
                return;
            }
            loadGroupInfo({groupId});
            emit notice(L("Đã xóa thành viên khỏi nhóm", "Member removed from group"));
        });
    }
}

void ZaloClient::leaveGroup(const QString& groupId, bool silent) {
    if (groupId.isEmpty()) return;
    if (m_isLoggedIn && m_apiClient->session()) {
        const quint64 gen = m_accountLoadGen;
        QPointer<ZaloClient> self(this);
        m_apiClient->session()->leaveGroup(groupId, silent, [self, groupId, gen](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!self || gen != self->m_accountLoadGen) return;
            if (!ok) {
                emit self->notice(self->L("Rời nhóm thất bại: ", "Failed to leave group: ") + self->friendlyError(err, code));
            } else {
                emit self->notice(self->L("Đã rời nhóm thành công", "Left group successfully"));
                if (self->m_currentConvId == groupId) {
                    self->openWelcomeScreen();
                }
            }
        });
    }
}

QVariantMap ZaloClient::fileInfoForUrl(const QString& fileUrlOrPath) {
    const QUrl url(fileUrlOrPath);
    const QString path = url.isLocalFile() ? url.toLocalFile() : fileUrlOrPath;
    const QFileInfo fi(path);
    const QString ext = fi.suffix().toLower();
    const bool isImg = (ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "webp" || ext == "gif" || ext == "bmp");
    const bool isVid = (ext == "mp4" || ext == "mov" || ext == "webm" || ext == "mkv" || ext == "avi");
    QVariantMap item;
    item["url"] = url.isLocalFile() ? url.toString() : QUrl::fromLocalFile(path).toString();
    item["path"] = path;
    item["name"] = fi.fileName();
    item["isImage"] = isImg;
    item["isVideo"] = isVid;
    item["size"] = fi.size();
    return item;
}

static bool pastesAsText(const QMimeData& mime) {
    if (mime.hasUrls() || !mime.hasFormat(QStringLiteral("text/plain"))) return false;
    const QString text = mime.text().trimmed();
    if (text.isEmpty() || text.startsWith(u'/')) return false;
    if (std::any_of(text.cbegin(), text.cend(), [](QChar c) { return c.isSpace(); })) return true;
    static const QStringList references{QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("file"),
                                        QStringLiteral("ftp"), QStringLiteral("data"), QStringLiteral("blob")};
    return !references.contains(QUrl(text).scheme());
}

void ZaloClient::parkDraftAttachments(const QString& convId, const QVariantList& rows) {
    if (convId.isEmpty() || m_myUid.isEmpty()) return;
    if (rows.isEmpty() || !composerLockReasonFor(convId).isEmpty()) m_parkedAttachments.remove(convId);
    else m_parkedAttachments.insert(convId, rows);
}

QVariantList ZaloClient::takeParkedAttachments(const QString& convId) {
    return m_parkedAttachments.take(convId);
}

bool ZaloClient::pasteClipboardToDraft() {
    QClipboard* clip = QGuiApplication::clipboard();
    if (!clip) return false;
    const QMimeData* mime = clip->mimeData();
    if (!mime) return false;

    if (mime->hasImage() && !pastesAsText(*mime)) {
        const QImage img = qvariant_cast<QImage>(mime->imageData());
        if (!img.isNull()) {
            const QString tempPath = Platform::privateTempFilePath(QStringLiteral("sen_paste"),
                                                                   QStringLiteral(".png"));
            QPointer<ZaloClient> self(this);
            const QString convId = m_currentConvId;
            QThreadPool::globalInstance()->start([self, img, tempPath, convId]() {
                if (!img.save(tempPath, "PNG")) return;
                QObject* app = QCoreApplication::instance();
                if (!app) {
                    QFile::remove(tempPath);
                    return;
                }
                QMetaObject::invokeMethod(app, [self, tempPath, convId]() {
                    if (!self || self->m_currentConvId != convId) {
                        QFile::remove(tempPath);
                        if (self) emit self->notice(self->L("Đã huỷ dán ảnh vì bạn đã chuyển cuộc trò chuyện",
                                                            "Paste cancelled because you switched conversations"));
                        return;
                    }
                    emit self->clipboardAttachmentsReady({self->fileInfoForUrl(tempPath)});
                }, Qt::QueuedConnection);
            });
            return true;
        }
    }

    if (mime->hasUrls()) {
        QVariantList list;
        for (const QUrl& url : mime->urls()) {
            const QString path = url.toLocalFile();
            if (path.isEmpty() || !QFileInfo::exists(path)) continue;
            list.append(fileInfoForUrl(path));
        }
        if (!list.isEmpty()) {
            emit clipboardAttachmentsReady(list);
            return true;
        }
    }
    return false;
}

void ZaloClient::changeFriendAlias(const QString& friendId, const QString& newAlias) {
    if (friendId.isEmpty() || !m_isLoggedIn) return;
    const QString clean = newAlias.simplified();
    if (clean.isEmpty()) {
        if (!m_aliases.contains(friendId)) return;
        m_apiClient->session()->removeFriendAlias(friendId, [this, friendId](bool ok, const QJsonValue&,
                                                                             const QString& err, int code) {
            if (!ok) {
                emit notice(L("Không xóa được biệt danh: ", "Failed to remove alias: ") + friendlyError(err, code));
                return;
            }
            QHash<QString, QString> next = m_aliases;
            next.remove(friendId);
            m_groupMembersCache.clear();
            applyAliases(next);
            emit notice(L("Đã xóa biệt danh", "Alias removed"));
        });
        return;
    }
    m_apiClient->session()->changeFriendAlias(friendId, clean, [this, friendId, clean](bool ok, const QJsonValue&,
                                                                                       const QString& err, int code) {
        if (!ok) {
            emit notice(L("Không đổi được biệt danh: ", "Failed to change alias: ") + friendlyError(err, code));
            return;
        }
        QHash<QString, QString> next = m_aliases;
        next.insert(friendId, clean);
        m_groupMembersCache.clear();
        applyAliases(next);
        emit notice(L("Đã cập nhật biệt danh bạn bè", "Friend alias updated"));
    });
}

void ZaloClient::sendContactCard(const QString& targetThreadId, const QString& contactId, const QString& contactName, const QString& phone) {
    if (targetThreadId.isEmpty() || contactId.isEmpty()) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool isGroup = isGroupThread(targetThreadId);
    QString name = contactName.isEmpty() ? displayNameOf(contactId) : contactName;
    if (contactId == m_myUid) name = m_userName;
    const QString avatar = contactId == m_myUid ? m_userAvatar : m_users.value(contactId).avatar;

    Models::MessageItem local = newLocalOutgoingItem(targetThreadId, now);
    local.text = name.isEmpty() ? L("Danh thiếp", "Contact card") : name;
    local.messageType = QStringLiteral("card");
    local.mediaUrl = avatar;
    local.extra = {{"uid", contactId}, {"phone", phone}};
    local.senderAvatar = m_userAvatar;
    m_messageModel->mergeMessages(targetThreadId, {local});
    m_conversationModel->recordMessage(targetThreadId, L("[Danh thiếp] ", "[Contact card] ") + local.text,
                                       L("Bạn: ", "You: "), local.ts, false);

    if (!m_isLoggedIn) {
        m_messageModel->setStatus(targetThreadId, local.id, QStringLiteral("failed"));
        emit notice(L("Cần kết nối tới Zalo để gửi danh thiếp", "Connect to Zalo to send a contact card"));
        return;
    }
    const QString localId = local.id;
    const QString cliMsgId = local.cliMsgId;
    auto fail = [this, targetThreadId, localId](const QString& why) {
        m_messageModel->setStatus(targetThreadId, localId, QStringLiteral("failed"));
        emit notice(L("Không gửi được danh thiếp: ", "Contact card not sent: ") + why);
    };
    QPointer<ZaloSession> session(m_apiClient->session());
    const quint64 gen = m_accountLoadGen;
    session->fetchUserQr({contactId}, [this, session, gen, targetThreadId, isGroup, contactId, phone, localId, cliMsgId, fail](
                                          bool ok, const QJsonValue& data, const QString& error, int code) {
        if (!session || gen != m_accountLoadGen) return;
        const QString qr = ok ? data.toObject().value(contactId).toString() : QString();
        if (qr.isEmpty()) {
            fail(ok ? L("máy chủ không trả về mã QR của người này", "the server returned no QR code for this person")
                    : friendlyError(error, code));
            return;
        }
        session->sendContactCard(targetThreadId, isGroup, contactId, qr, phone, cliMsgId,
            [this, gen, targetThreadId, localId, fail](bool sent, const QJsonValue& reply, const QString& err, int errCode) {
                if (gen != m_accountLoadGen) return;
                if (!sent) {
                    fail(friendlyError(err, errCode));
                    return;
                }
                m_messageModel->setStatus(targetThreadId, localId, QStringLiteral("sent"));
                const QString serverId = idOf(reply.toObject().value("msgId"));
                if (!serverId.isEmpty()) m_messageModel->confirmMessage(targetThreadId, localId, serverId);
            });
    });
}

void ZaloClient::forwardMessage(const QString& targetThreadId, const QString& msgId) {
    sendForward(targetThreadId, msgId, true);
}

void ZaloClient::sendForward(const QString& targetThreadId, const QString& msgId, bool notifySuccess,
                             std::function<void(bool ok)> done) {
    if (targetThreadId.isEmpty() || msgId.isEmpty()) {
        if (done) done(false);
        return;
    }
    const QVariantMap item = m_messageModel->getMessageById(msgId);
    if (item.isEmpty()) {
        emit notice(L("Không tìm thấy tin nhắn cần chuyển tiếp", "Message to forward not found"));
        if (done) done(false);
        return;
    }
    if (!(item.value(QStringLiteral("actions")).toInt() & Models::MessageModel::ActionForward)) {
        emit notice(L("Không thể chuyển tiếp tin nhắn này", "This message can't be forwarded"));
        if (done) done(false);
        return;
    }

    const QString text = item.value("text").toString();
    const QString href = item.value("href").toString().trimmed();
    const QString msgType = item.value("messageType").toString();
    const QString mediaUrl = item.value("mediaUrl").toString();
    const bool isMediaForward = (msgType == "image" || msgType == "file" || msgType == "video");
    const QString resolvedText = (!isMediaForward && text.isEmpty() && !href.isEmpty()) ? href : text;
    const bool isGroup = isGroupThread(targetThreadId);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Models::MessageItem local = newLocalOutgoingItem(targetThreadId, now);
    const QString cliId = local.cliMsgId;
    local.text = resolvedText;
    local.messageType = msgType.isEmpty() ? QStringLiteral("text") : msgType;
    local.mediaUrl = mediaUrl;
    local.isForwarded = true;
    local.senderAvatar = m_userAvatar;

    m_messageModel->mergeMessages(targetThreadId, {local});
    m_conversationModel->recordMessage(targetThreadId, text.isEmpty() ? L("[Tệp đính kèm]", "[Attachment]") : text, L("Bạn: ", "You: "), local.ts, false);

    closeForwardModal();

    if (!m_isLoggedIn || !m_apiClient->session()) {
        m_messageModel->setStatus(targetThreadId, local.id, QStringLiteral("failed"));
        emit notice(L("Không chuyển tiếp được tin nhắn: chưa đăng nhập", "Couldn't forward message: not logged in"));
        if (done) done(false);
        return;
    }

    const QString localId = local.id;
    QPointer<ZaloClient> guard(this);
    auto finish = [guard, targetThreadId, localId, notifySuccess, msgType, done](bool ok, const QJsonValue& res, const QString& err, int code = 0) {
        if (!guard) return;
        guard->m_messageModel->setStatus(targetThreadId, localId, ok ? QStringLiteral("sent") : QStringLiteral("failed"));
        if (ok) {
            // Same swap as sendFile: replace any local-file URL with the
            // uploaded server URL before temp copies are cleaned up.
            const QJsonObject out = res.toObject();
            const QString serverUrl = pickString(out, {"mediaUrl", "normalUrl", "hdUrl", "fileUrl", "url"});
            const QString thumbUrl = out.value(QStringLiteral("thumbUrl")).toString();
            if (msgType == QLatin1String("video")) {
                const QString videoUrl = pickString(out, {"videoUrl", "mediaUrl", "fileUrl", "url"});
                if (!videoUrl.isEmpty()) guard->m_messageModel->setHref(targetThreadId, localId, videoUrl);
                if (!thumbUrl.isEmpty()) guard->m_messageModel->setMedia(targetThreadId, localId, thumbUrl);
            } else if (msgType == QLatin1String("file")) {
                if (!serverUrl.isEmpty()) guard->m_messageModel->setHref(targetThreadId, localId, serverUrl);
            } else if (!serverUrl.isEmpty()) {
                guard->m_messageModel->setMedia(targetThreadId, localId, serverUrl);
            } else if (!thumbUrl.isEmpty()) {
                guard->m_messageModel->setMedia(targetThreadId, localId, thumbUrl);
            }
            const QString serverId = idOf(out.value("msgId"));
            if (!serverId.isEmpty()) {
                guard->m_messageModel->confirmMessage(targetThreadId, localId, serverId);
                guard->persistMessage(targetThreadId, serverId);
            }
            if (notifySuccess) emit guard->notice(guard->L("Đã chuyển tiếp tin nhắn thành công", "Message forwarded successfully"));
        } else {
            emit guard->notice(guard->L("Không chuyển tiếp được tin nhắn: ", "Couldn't forward message: ") + guard->friendlyError(err, code));
        }
        if (done) done(ok);
    };

    if (msgType == "image" || msgType == "file" || msgType == "video") {
        const QString cleanCaption = msgType == QLatin1String("file")
            ? QString()
            : sanitizeMediaCaption(text, {mediaUrl, href});
        const QString sourceUrl = ((msgType == QLatin1String("file") || msgType == QLatin1String("image")
                                    || msgType == QLatin1String("video"))
                                   && href.startsWith(QLatin1String("http")))
            ? href
            : mediaUrl;
        const QString localPath = item.value(QStringLiteral("isMine")).toBool() ? forwardableLocalPath(mediaUrl) : QString();
        if (!localPath.isEmpty()) {
            m_apiClient->session()->sendAttachment(targetThreadId, isGroup, localPath, cleanCaption,
                [finish](bool ok, const QJsonValue& data, const QString& err, int code) { finish(ok, data, err, code); },
                cliId);
        } else if (!sourceUrl.isEmpty() && (sourceUrl.startsWith("http://") || sourceUrl.startsWith("https://"))) {
            QString name = msgType == QLatin1String("file") ? QFileInfo(text.trimmed()).fileName() : QString();
            if (name.isEmpty()) name = suggestedMediaFileName(sourceUrl);
            if (QFileInfo(name).suffix().isEmpty()) {
                name += msgType == QLatin1String("image") ? QStringLiteral(".jpg")
                      : msgType == QLatin1String("video") ? QStringLiteral(".mp4")
                                                          : QString();
            }
            const QString tempDir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                        .filePath(QStringLiteral("sen_fwd_%1_%2").arg(now).arg(++m_localSeq));
            QDir().mkpath(tempDir);
            const QString tempPath = QDir(tempDir).filePath(name);
            downloadToFile(sourceUrl, tempPath, 512LL * 1024 * 1024,
                         [this, targetThreadId, isGroup, cleanCaption, tempDir, tempPath, cliId, finish, msgType](const QString& err) {
                if (!err.isEmpty()) {
                    QDir(tempDir).removeRecursively();
                    finish(false, {}, err);
                    return;
                }
                if (!m_apiClient || !m_apiClient->session()) {
                    QDir(tempDir).removeRecursively();
                    finish(false, {}, QStringLiteral("not_logged_in"));
                    return;
                }
                const QString readyPath = msgType == QLatin1String("image")
                    ? Sen::Core::Media::MediaUtils::matchPhotoToSuffix(tempPath) : tempPath;
                m_apiClient->session()->sendAttachment(targetThreadId, isGroup, readyPath, cleanCaption,
                    [finish, tempDir](bool ok, const QJsonValue& res, const QString& sErr, int code) {
                        QDir(tempDir).removeRecursively();
                        finish(ok, res, sErr, code);
                    },
                    cliId);
            });
        } else if (msgType == QLatin1String("file") && !text.trimmed().isEmpty()
                   && !isBareMediaUrl(text.trimmed()) && !isBareLocalMediaPath(text.trimmed())) {
            m_apiClient->session()->sendText(targetThreadId, isGroup, text.trimmed(),
                [finish](bool ok, const QJsonValue& data, const QString& err, int code) { finish(ok, data, err, code); },
                cliId);
        } else {
            finish(false, {}, QStringLiteral("media_unavailable"));
        }
        } else {
        const QString href = item.value("href").toString().trimmed();
        QString forwardText = text;
        if (!href.isEmpty() && !forwardText.contains(href)) {
            forwardText = forwardText.isEmpty() ? href : (forwardText + QStringLiteral("\n") + href);
        }
        m_apiClient->session()->sendText(targetThreadId, isGroup, forwardText,
            [finish](bool ok, const QJsonValue& data, const QString& err, int) { finish(ok, data, err); },
            cliId);
    }
}

void ZaloClient::setMobileSyncState(int state, const QString& status, int progress) {
    m_mobileSyncState = state;
    m_mobileSyncStatus = status;
    m_mobileSyncProgress = progress;
    // Only a sync that reaches Done counts as the last successful one; a deny,
    // timeout, cancel or partial stall must stay retryable after a short cooldown.
    m_autoSyncFailed = state == Sync::MobileHistorySync::Failed || state == Sync::MobileHistorySync::PartialDone;
    if (state == Sync::MobileHistorySync::Failed || state == Sync::MobileHistorySync::PartialDone
        || state == Sync::MobileHistorySync::Idle) {
        m_autoSyncAttempted = false;
        m_autoSyncRetryAfterMs = QDateTime::currentMSecsSinceEpoch() + kAutoSyncRetryCooldownMs;
    }
    // A partial first sync leaves messages behind but no phone_history_synced
    // flag, so persist a marker the prompt/auto-sync can retry from after a
    // restart; only a full Done clears it.
    if (state == Sync::MobileHistorySync::PartialDone && !m_myUid.isEmpty()) {
        QSettings().setValue(partialSyncKey(m_myUid), true);
    }
    if (state == Sync::MobileHistorySync::Done) {
        m_gapUnresolved.clear();
        m_autoSyncRetryAfterMs = 0;
        if (!m_myUid.isEmpty()) {
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            QSettings settings;
            settings.setValue(lastIncrementalSyncKey(m_myUid), nowMs);
            settings.setValue(lastAutoSyncKey(m_myUid), nowMs);
            settings.remove(partialSyncKey(m_myUid));
        }
    }
    emit mobileSyncStateChanged();
    emit mobileSyncProgressChanged();
    if (m_autoSyncFailed) maybeOfferGapSync();
}

bool ZaloClient::hasPartialSyncMarker() const {
    return !m_myUid.isEmpty() && QSettings().value(partialSyncKey(m_myUid)).toBool();
}

bool ZaloClient::shouldOfferMobileSync() const {
    if (!m_isLoggedIn || m_myUid.isEmpty() || m_showSyncPrompt) return false;
    QSettings settings;
    if (m_syncPromptDismissedThisSession) return false;
    if (settings.value(QStringLiteral("mobileSync/neverAsk/") + m_myUid).toBool()) return false;
    if (m_mobileSyncState != 0 && m_mobileSyncState != 5
        && m_mobileSyncState != Sync::MobileHistorySync::PartialDone) return false;
    // A restarted partial sync is Idle with imported messages already present;
    // the marker alone keeps the prompt coming until a sync finishes.
    if (settings.value(partialSyncKey(m_myUid)).toBool()) return true;
    if (!m_offlineStore || !m_offlineStore->isDatabaseOpen()) return false;

    const QString cloudId = myCloudId();
    int threads = 0;
    for (const auto& conv : m_conversationModel->conversations()) {
        if (!cloudId.isEmpty() && conv.id == cloudId) continue;
        ++threads;
    }
    if (threads == 0) return false;
    return m_offlineStore->countMessagesUpTo(threads + 1) <= threads;
}

void ZaloClient::maybeOfferMobileSync() {
    if (!shouldOfferMobileSync()) return;
    m_showSyncPrompt = true;
    emit syncPromptChanged();
}

void ZaloClient::acceptSyncPrompt() {
    m_showSyncPrompt = false;
    m_gapSyncPromptActive = false;
    emit syncPromptChanged();
    openSettings(QStringLiteral("sync"));
    requestMobileSync();
}

void ZaloClient::dismissSyncPrompt(bool permanently) {
    m_syncPromptDismissedThisSession = true;
    if (permanently && !m_gapSyncPromptActive && !m_myUid.isEmpty()) {
        QSettings().setValue(QStringLiteral("mobileSync/neverAsk/") + m_myUid, true);
    }
    m_showSyncPrompt = false;
    m_gapSyncPromptActive = false;
    emit syncPromptChanged();
}

bool ZaloClient::shouldAutoStartMobileSync(bool enabled, bool loggedIn, bool syncRunning, bool alreadyAttempted,
                                            bool phoneSynced, bool hasGap, qint64 lastSyncMs,
                                            qint64 lastAutoSyncMs, qint64 retryAfterMs, qint64 nowMs) {
    if (!enabled || !loggedIn || syncRunning || alreadyAttempted || !phoneSynced) return false;
    if (retryAfterMs > nowMs) return false;
    // A real gap is missing history, so the 6h window must not delay it.
    if (hasGap) return true;
    if (lastAutoSyncMs > 0 && nowMs - lastAutoSyncMs < kAutoSyncIntervalMs) return false;
    return lastSyncMs <= 0 || nowMs - lastSyncMs >= kAutoSyncIntervalMs;
}

void ZaloClient::maybeAutoStartMobileSync() {
    const bool phoneSynced = hasPartialSyncMarker()
        || (cacheUsable() && m_offlineStore
            && m_offlineStore->metaValue(QStringLiteral("phone_history_synced")) == QLatin1String("1"));
    const bool syncRunning = (m_historySync && m_historySync->isBusy())
        || (m_mobileSyncState >= Sync::MobileHistorySync::WaitingConfirm
            && m_mobileSyncState <= Sync::MobileHistorySync::Importing);
    QSettings settings;
    const qint64 lastSyncMs = m_myUid.isEmpty()
        ? 0 : settings.value(lastIncrementalSyncKey(m_myUid), 0).toLongLong();
    const qint64 lastAutoSyncMs = m_myUid.isEmpty()
        ? 0 : settings.value(lastAutoSyncKey(m_myUid), 0).toLongLong();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (!shouldAutoStartMobileSync(m_autoSyncOnStartup, m_isLoggedIn, syncRunning, m_autoSyncAttempted,
                                   phoneSynced, !m_gapUnresolved.isEmpty(), lastSyncMs,
                                   lastAutoSyncMs, m_autoSyncRetryAfterMs, nowMs)) {
        return;
    }
    m_autoSyncAttempted = true;
    requestMobileSync();
    emit notice(L("Đang chờ bạn bấm Cho phép trên điện thoại", "Waiting for you to tap Allow on your phone"));
}

void ZaloClient::maybeFallbackToPhoneSync() {
    if (!m_isLoggedIn || m_myUid.isEmpty()) return;
    if (m_mobileSyncState != 0 && m_mobileSyncState != 5
        && m_mobileSyncState != Sync::MobileHistorySync::PartialDone) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (m_autoSyncAttempted || nowMs < m_autoSyncRetryAfterMs) return;
    QSettings settings;
    if (settings.value(QStringLiteral("mobileSync/neverAsk/") + m_myUid).toBool()) return;
    m_autoSyncAttempted = true;
    m_showSyncPrompt = false;
    m_gapSyncPromptActive = false;
    emit syncPromptChanged();
    requestMobileSync();
    emit notice(L("Không tải được lịch sử cũ từ máy chủ. Đang chờ bạn bấm Cho phép trên điện thoại",
                  "Couldn't load older history from Zalo's servers. Waiting for you to tap Allow on your phone"));
}

void ZaloClient::requestMobileSync() {
    if (!m_isLoggedIn) {
        setMobileSyncState(5, L("Bạn cần đăng nhập trước khi đồng bộ.", "Sign in before syncing."), 0);
        return;
    }
    if (!m_myUid.isEmpty()) QSettings().remove(QStringLiteral("mobileSync/neverAsk/") + m_myUid);
    const QString host = QHostInfo::localHostName();
    m_historySync->setLanguage(m_appLanguage);
    m_historySync->start(m_myUid, host.isEmpty() ? QStringLiteral("sen") : host);
}

void ZaloClient::cancelMobileSync() {
    m_historySync->cancel();
    setMobileSyncState(0, QString(), 0);
}

void ZaloClient::handleMobileSyncControl(const QJsonObject& content) {
    m_historySync->handleControl(content);
}

void ZaloClient::setCurrentNavigationTab(const QString& tab) {
    if (m_currentNavigationTab != tab) {
        m_currentNavigationTab = tab;
        emit navigationTabChanged();
    }
}

void ZaloClient::setNotifyNewMessage(bool val) {
    if (m_notifyNewMessage != val) {
        m_notifyNewMessage = val;
        saveSession();
        emit settingsChanged();
    }
}

void ZaloClient::setAntiPeeking(bool val) {
    if (m_antiPeeking == val) return;
    // Anti-peeking is protected by Zalo's hidden-conversation PIN. Both
    // enabling and disabling require it; if no PIN exists, the popup creates
    // one first.
    emit hiddenFlowRequested(val ? QStringLiteral("antiPeekOn") : QStringLiteral("antiPeekOff"),
                             QString(), QString(), false);
    return;
}

void ZaloClient::confirmAntiPeeking(bool val) {
    if (m_antiPeeking == val) return;
    m_antiPeeking = val;
    saveSession();
    emit settingsChanged();
}

void ZaloClient::setNotifySound(bool val) {
    if (m_notifySound != val) {
        m_notifySound = val;
        saveSession();
        emit settingsChanged();
    }
}

void ZaloClient::setPinnedSectionCollapsed(bool val) {
    if (m_pinnedSectionCollapsed != val) {
        m_pinnedSectionCollapsed = val;
        saveSession();
        emit settingsChanged();
    }
}

void ZaloClient::setPinnedSectionExpanded(bool val) {
    if (m_pinnedSectionExpanded != val) {
        m_pinnedSectionExpanded = val;
        saveSession();
        emit settingsChanged();
    }
}

void ZaloClient::setChatBackgroundMode(const QString& mode) {
    const QString normalized = mode == QLatin1String("avatar") || mode == QLatin1String("custom")
                                  ? mode : QStringLiteral("none");
    if (m_chatBackgroundMode != normalized) {
        m_chatBackgroundMode = normalized;
        saveSession();
        emit settingsChanged();
        emit currentConversationBackgroundChanged();
        if (m_chatBackgroundMode == QLatin1String("avatar") && !m_currentConvId.isEmpty()
            && !currentConversationIsGroup())
            requestFullAvatar(m_currentConvId);
    }
}

void ZaloClient::setChatBackgroundOpacity(qreal opacity) {
    const qreal bounded = qBound(0.05, opacity, 0.80);
    if (!qFuzzyCompare(m_chatBackgroundOpacity, bounded)) {
        m_chatBackgroundOpacity = bounded;
        saveSession();
        emit settingsChanged();
    }
}

QString ZaloClient::currentConversationBackground() const {
    if (m_chatBackgroundMode == QLatin1String("avatar")) {
        if (!currentConversationIsGroup()) {
            const QString full = fullAvatarOf(m_currentConvId);
            if (!full.isEmpty()) return full;
        }
        return m_currentConvAvatar;
    }
    if (m_chatBackgroundMode == QLatin1String("custom") && !m_chatBackgroundImage.isEmpty())
        return QUrl::fromLocalFile(m_chatBackgroundImage).toString();
    return QString();
}

void ZaloClient::setChatBackgroundImage(const QString& urlOrPath) {
    const QString source = urlOrPath.startsWith(QLatin1String("file:"))
                              ? QUrl(urlOrPath).toLocalFile() : urlOrPath;
    if (source.isEmpty() || !QFileInfo::exists(source)) return;

    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    const QString previous = m_chatBackgroundImage;
    QString target = QFileInfo(source).absoluteFilePath();
    if (previous.isEmpty() || target != QFileInfo(previous).absoluteFilePath()) {
        const QString suffix = QFileInfo(source).suffix().toLower();
        target = dir + QStringLiteral("/background-") + QString::number(QDateTime::currentMSecsSinceEpoch()) + QLatin1Char('.')
                 + (suffix.isEmpty() ? QStringLiteral("png") : suffix);
        if (!QFile::copy(source, target)) return;
        if (!previous.isEmpty() && QFileInfo(previous).absolutePath() == QFileInfo(target).absolutePath()) QFile::remove(previous);
    }

    m_chatBackgroundImage = target;
    m_chatBackgroundMode = QStringLiteral("custom");
    saveSession();
    emit settingsChanged();
    emit chatBackgroundImageChanged();
    emit currentConversationBackgroundChanged();
}

void ZaloClient::clearChatBackgroundImage() {
    bool changed = false;
    if (!m_chatBackgroundImage.isEmpty()) {
        QFile::remove(m_chatBackgroundImage);
        m_chatBackgroundImage.clear();
        changed = true;
        emit chatBackgroundImageChanged();
    }
    if (m_chatBackgroundMode == QLatin1String("custom")) {
        m_chatBackgroundMode = QStringLiteral("none");
        changed = true;
    }
    if (changed) {
        saveSession();
        emit settingsChanged();
        emit currentConversationBackgroundChanged();
    }
}

void ZaloClient::setConvertEmoticons(bool val) {
    if (m_convertEmoticons == val) return;
    m_convertEmoticons = val;
    Models::MessageModel::setEmoticonsEnabled(val);
    if (m_messageModel) m_messageModel->clearRichTextCache();
    saveSession();
    emit settingsChanged();
}

void ZaloClient::setShowLabelFolders(bool val) {
    if (m_showLabelFolders != val) {
        m_showLabelFolders = val;
        saveSession();
        emit settingsChanged();
    }
}

void ZaloClient::setLabelFolderStyle(const QString& style) {
    if (style != QLatin1String("classic") && style != QLatin1String("squircle")
        && style != QLatin1String("outline") && style != QLatin1String("glass")) {
        return;
    }
    if (m_labelFolderStyle != style) {
        m_labelFolderStyle = style;
        saveSession();
        emit settingsChanged();
    }
}

void ZaloClient::setLabelFolderBadge(const QString& badge) {
    if (badge != QLatin1String("initials") && badge != QLatin1String("folder")
        && badge != QLatin1String("tag")) {
        return;
    }
    if (m_labelFolderBadge != badge) {
        m_labelFolderBadge = badge;
        saveSession();
        emit settingsChanged();
    }
}

void ZaloClient::setLabelFolderShowCount(bool val) {
    if (m_labelFolderShowCount != val) {
        m_labelFolderShowCount = val;
        saveSession();
        emit settingsChanged();
    }
}

QString ZaloClient::currentDeviceSummary() const {
    const QString os = QSysInfo::prettyProductName().trimmed();
    const QString host = QSysInfo::machineHostName().trimmed();
    if (!os.isEmpty() && !host.isEmpty()) return os + QStringLiteral(" · ") + host;
    if (!os.isEmpty()) return os;
    if (!host.isEmpty()) return host;
    return QStringLiteral("Linux");
}

QString ZaloClient::cachedVideoThumbnail(const QString& key) const {
    return Media::MediaUtils::cachedVideoThumbPath(key);
}

void ZaloClient::setHardwareAcceleration(bool val) {
    if (m_hardwareAcceleration == val) return;
    m_hardwareAcceleration = val;
    if (val) m_hardwareAccelerationFailed = false;
    Platform::RenderGuard::setHardwareAccelerationEnabled(val);
    emit settingsChanged();
}

void ZaloClient::setRenderBackendChoice(const QString& choice) {
    const QString normalized = choice == QLatin1String("opengl") || choice == QLatin1String("vulkan") ? choice
                                                                                                       : QStringLiteral("auto");
    if (m_renderBackendChoice == normalized) return;
    m_renderBackendChoice = normalized;
    Platform::RenderGuard::setBackendChoice(normalized);
    emit settingsChanged();
}

void ZaloClient::probeVulkanSupport() {
    if (m_vulkanProbeStarted) return;
    m_vulkanProbeStarted = true;
    auto finish = [this](int state) {
        if (m_vulkanSupport == state) return;
        m_vulkanSupport = state;
        emit vulkanSupportChanged();
    };
#if !QT_CONFIG(vulkan)
    finish(-1);
#else
    const QString platform = QGuiApplication::platformName();
    if (const int cached = Platform::VulkanProbe::cachedVerdict(platform)) {
        finish(cached);
        return;
    }
    auto* proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    auto* timer = new QTimer(proc);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, proc, [proc]() { proc->kill(); });
    connect(proc, &QProcess::finished, this, [proc, finish, platform](int code, QProcess::ExitStatus status) {
        const bool ok = status == QProcess::NormalExit && code == 0;
        Platform::VulkanProbe::storeVerdict(platform, ok);
        finish(ok ? 1 : -1);
        proc->deleteLater();
    });
    connect(proc, &QProcess::errorOccurred, this, [proc, finish](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        finish(-1);
        proc->deleteLater();
    });
    timer->start(8000);
    proc->start(QCoreApplication::applicationFilePath(), {QStringLiteral("--probe-vulkan"), platform});
#endif
}

void ZaloClient::showRendererFallbackNotice(const QString& kind) {
    showNotice(kind == QLatin1String("crash")
                   ? L("Lần trước Sen gặp sự cố khi vẽ bằng card đồ họa nên đã chuyển về chế độ thường (không dùng GPU).",
                       "Sen ran into a problem drawing with the graphics card last time, so it switched back to normal mode (no GPU).")
                   : L("Máy này không dùng được Vulkan nên Sen đã chuyển về chế độ thường (không dùng GPU).",
                       "Vulkan is not available on this machine, so Sen switched back to normal mode (no GPU)."));
}

void ZaloClient::restartApp() {
    emit restartRequested();
}

bool ZaloClient::multimediaAvailable() const {
    return Platform::MultimediaSupport::available();
}

bool ZaloClient::effectsAvailable() const {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return true;
#else
    return false;
#endif
}

QString ZaloClient::rendererBackend() const {
    switch (QQuickWindow::graphicsApi()) {
    case QSGRendererInterface::Vulkan:
        return QStringLiteral("Vulkan");
    case QSGRendererInterface::OpenGL:
        return QStringLiteral("OpenGL");
    case QSGRendererInterface::Software:
        return L("Phần mềm (Software)", "Software");
    default:
        return L("Mặc định (OpenGL/Qt)", "Default (OpenGL/Qt)");
    }
}

void ZaloClient::trimMessageCaches() {
    if (m_rawMessages.size() <= kRawMessageCacheMax) return;
    QStringList removeIds;
    removeIds.reserve(m_rawMessages.size() - kRawMessageCacheTarget);
    for (auto it = m_rawMessages.constBegin(); it != m_rawMessages.constEnd(); ++it) {
        if (m_messageThread.value(it.key()) != m_currentConvId) {
            removeIds.append(it.key());
            if (m_rawMessages.size() - removeIds.size() <= kRawMessageCacheTarget) break;
        }
    }
    for (const QString& id : std::as_const(removeIds)) {
        m_rawMessages.remove(id);
        m_messageThread.remove(id);
        m_reactions.remove(id);
    }
}

void ZaloClient::setStartHiddenInTray(bool val) {
    if (m_startHiddenInTray != val) {
        m_startHiddenInTray = val;
        saveSession();
        emit settingsChanged();
    }
}

void ZaloClient::setAutoSyncOnStartup(bool val) {
    if (m_autoSyncOnStartup == val) return;
    m_autoSyncOnStartup = val;
    saveSession();
    emit settingsChanged();
}

void ZaloClient::setBlockTyping(bool val) {
    if (m_blockTyping != val) {
        m_blockTyping = val;
        saveSession();
        emit privacySettingsChanged();
    }
}

void ZaloClient::setBlockDelivered(bool val) {
    if (m_blockDelivered != val) {
        m_blockDelivered = val;
        saveSession();
        emit privacySettingsChanged();
    }
}

void ZaloClient::setBlockSeen(bool val) {
    if (m_blockSeen != val) {
        m_blockSeen = val;
        saveSession();
        emit privacySettingsChanged();
    }
}

void ZaloClient::setCloseToTray(bool val) {
    if (m_closeToTray == val) return;
    m_closeToTray = val;
    saveSession();
    emit settingsChanged();
}

bool ZaloClient::trayAvailable() const {
    if (m_trayAvailableOverride >= 0) return m_trayAvailableOverride != 0;
    if (Platform::SystemTrayController::s_instance
        && !Platform::SystemTrayController::s_instance->enabled()) {
        return false;
    }
    return Platform::SystemTrayController::isSystemTrayAvailable();
}

QString ZaloClient::autostartFilePath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/autostart/sen.desktop";
}

bool ZaloClient::startWithSystem() const {
    return QFile::exists(autostartFilePath());
}

void ZaloClient::setStartWithSystem(bool val) {
    const QString path = autostartFilePath();
    if (val == QFile::exists(path)) return;
    if (!val) {
        QFile::remove(path);
    } else {
        const QString trustedAppImage = Fs::FileUtils::trustedAppImagePath();
        const QString exe = trustedAppImage.isEmpty() ? QCoreApplication::applicationFilePath() : trustedAppImage;
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            emit notice(L("Không tạo được mục khởi động cùng hệ thống.", "Couldn't create the autostart entry."));
            return;
        }
        QString quoted = exe;
        quoted.replace('"', "\\\"");
        file.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=Sen\nComment=Zalo cho Linux\n"
                                  "Exec=\"%1\" --autostart\nIcon=sen\nTerminal=false\nStartupNotify=false\n"
                                  "X-GNOME-Autostart-enabled=true\n").arg(quoted).toUtf8());
    }
    emit settingsChanged();
}

void ZaloClient::setSelectedRingtone(const QString& val) {
    if (m_selectedRingtone != val) {
        m_selectedRingtone = val;
        saveSession();
        emit soundSettingsChanged();
    }
}

void ZaloClient::setSelectedNotiSound(const QString& val) {
    if (m_selectedNotiSound != val) {
        m_selectedNotiSound = val;
        saveSession();
        emit soundSettingsChanged();
    }
}

void ZaloClient::playSoundPreview(const QString& soundType, const QString& soundKey) {
    m_currentPreviewSound = soundKey;
    m_currentPreviewType = soundType;
    m_isPreviewPlaying = true;
    emit previewPlayingChanged();
    m_sound->play(soundType == "ringtone" ? "ringtone" : "notification", soundKey, false);

    if (!m_previewTimer) {
        m_previewTimer = new QTimer(this);
        m_previewTimer->setSingleShot(true);
        connect(m_previewTimer, &QTimer::timeout, this, [this]() {
            m_isPreviewPlaying = false;
            m_currentPreviewSound.clear();
            m_currentPreviewType.clear();
            emit previewPlayingChanged();
        });
    }
    m_previewTimer->start(Platform::SoundEngine::isSystemKey(soundKey) ? 8000
                                                                         : qMax(300, Platform::SoundEngine::durationMs(soundKey)));
}

void ZaloClient::stopSoundPreview() {
    if (m_previewTimer) m_previewTimer->stop();
    m_sound->stop();
    m_isPreviewPlaying = false;
    m_currentPreviewSound.clear();
    m_currentPreviewType.clear();
    emit previewPlayingChanged();
}

QVariantMap ZaloClient::getDiskUsage(const QString& path) {
    auto usage = Fs::FileUtils::getDiskUsage(path);
    QVariantMap map;
    map["available"] = usage.available;
    map["free"] = usage.free;
    map["total"] = usage.total;
    return map;
}

QVariantMap ZaloClient::getDirectorySize(const QString& path) {
    auto res = Fs::FileUtils::getDirectorySize(path);
    QVariantMap map;
    map["path"] = res.path;
    map["totalSize"] = res.totalSize;
    map["fileCount"] = res.fileCount;
    map["dirCount"] = res.dirCount;
    map["durationMs"] = res.durationMs;
    return map;
}

void ZaloClient::syncOfflineData() {
    m_offlineStore->startSyncRecovery();
    if (m_isLoggedIn) m_apiClient->session()->probeRealtime();
    else if (m_restoringSession && m_restoreRetryTimer->isActive()) m_restoreRetryTimer->start(0);
}

void ZaloClient::notifyIncomingCallDbus(const QString& callerName) {
    Platform::DesktopNotifications::Request request;
    request.title = m_antiPeeking || m_appLock->locked() ? L("Cuộc gọi đến", "Incoming call")
                                  : L("Cuộc gọi đến từ %1", "Incoming call from %1").arg(callerName);
    request.body = L("Đang đổ chuông...", "Ringing...");
    request.icon = QStringLiteral("call-start");
    request.category = QStringLiteral("call.incoming");
    request.actions = {{QStringLiteral("default"), L("Mở", "Open")},
                       {QStringLiteral("answer"), L("Trả lời", "Answer")},
                       {QStringLiteral("decline"), L("Từ chối", "Decline")}};
    request.urgency = 2;
    request.timeoutMs = 0;
    m_notifications->show(QStringLiteral("call"), request);
}

void ZaloClient::requestScreenshot(bool hideWindow) {
    if (m_currentConvId.isEmpty()) {
        const QString cloudId = myCloudId();
        if (!cloudId.isEmpty()) {
            openMyCloud();
        } else if (!m_conversationModel->conversations().isEmpty()) {
            const auto first = m_conversationModel->conversations().first();
            selectConversation(first.id, first.name, first.avatarUrl);
        }
    }
    m_screenshotTarget = m_currentConvId;
    if (hideWindow) {
        emit requestHideForScreenshot();
        QTimer::singleShot(350, this, [this]() { executeScreenshotCapture(); });
        return;
    }
    executeScreenshotCapture();
}

void ZaloClient::executeScreenshotCapture() {
    const QString tempPath = Platform::privateTempFilePath(QStringLiteral("sen_shot"), QStringLiteral(".png"));

    auto onFinishedCapture = [this, tempPath](bool ok) {
        emit requestRestoreAfterScreenshot();
        if (ok && QFile::exists(tempPath) && QFileInfo(tempPath).size() > 500) {
            if (m_screenshotTarget.isEmpty()) m_screenshotTarget = m_currentConvId;
            if (m_screenshotTarget != m_currentConvId && !m_screenshotTarget.isEmpty()) {
                const auto conv = m_conversationModel->conversation(m_screenshotTarget);
                selectConversation(m_screenshotTarget, conv.name, conv.avatarUrl);
            }
            sendFile(tempPath);
            emit notice(L("Đã chụp và gửi ảnh màn hình thành công", "Screenshot captured and sent successfully"));
        }
    };

    auto runCapture = [this, onFinishedCapture](const QString& program, const QStringList& args) {
        auto* proc = new QProcess(this);
        auto settled = std::make_shared<bool>(false);
        connect(proc, &QProcess::errorOccurred, this, [proc, onFinishedCapture, settled](QProcess::ProcessError) {
            if (*settled) return;
            *settled = true;
            proc->deleteLater();
            onFinishedCapture(false);
        });
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [proc, onFinishedCapture, settled](int exitCode, QProcess::ExitStatus status) {
            if (*settled) return;
            *settled = true;
            proc->deleteLater();
            onFinishedCapture(status == QProcess::NormalExit && exitCode == 0);
        });
        proc->start(program, args);
    };

    const QString spectacle = QStandardPaths::findExecutable(QStringLiteral("spectacle"));
    if (!spectacle.isEmpty()) {
        runCapture(spectacle, {QStringLiteral("-r"), QStringLiteral("-b"), QStringLiteral("-n"), QStringLiteral("-o"), tempPath});
        return;
    }

    const QString gnomeShot = QStandardPaths::findExecutable(QStringLiteral("gnome-screenshot"));
    if (!gnomeShot.isEmpty()) {
        runCapture(gnomeShot, {QStringLiteral("-a"), QStringLiteral("-f"), tempPath});
        return;
    }

    const QString flameshot = QStandardPaths::findExecutable(QStringLiteral("flameshot"));
    if (!flameshot.isEmpty()) {
        runCapture(flameshot, {QStringLiteral("gui"), QStringLiteral("-r"), QStringLiteral("-p"), tempPath});
        return;
    }

    const QString grim = QStandardPaths::findExecutable(QStringLiteral("grim"));
    const QString slurp = QStandardPaths::findExecutable(QStringLiteral("slurp"));
    if (!grim.isEmpty()) {
        if (!slurp.isEmpty()) {
            runCapture(QStringLiteral("sh"),
                       {QStringLiteral("-c"), QStringLiteral("geom=$(\"$1\") || exit 1; exec \"$2\" -g \"$geom\" \"$3\""),
                        QStringLiteral("sh"), slurp, grim, tempPath});
        } else {
            runCapture(grim, {tempPath});
        }
        return;
    }

    const QString maim = QStandardPaths::findExecutable(QStringLiteral("maim"));
    if (!maim.isEmpty()) {
        runCapture(maim, {QStringLiteral("-s"), tempPath});
        return;
    }

    if (QGuiApplication::platformName().contains(QLatin1String("xcb"))) {
        QScreen* screen = QGuiApplication::primaryScreen();
        if (screen) {
            QPixmap pix = screen->grabWindow(0);
            if (!pix.isNull() && pix.save(tempPath, "PNG")) {
                onFinishedCapture(true);
                return;
            }
        }
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        emit requestRestoreAfterScreenshot();
        emit notice(L("Không tìm thấy công cụ chụp màn hình (cài đặt spectacle, gnome-screenshot hoặc flameshot)",
                      "No screenshot utility found (please install spectacle, gnome-screenshot, or flameshot)"));
        return;
    }
    if (!m_screenshotRequest.isEmpty())
        bus.disconnect(QStringLiteral("org.freedesktop.portal.Desktop"), m_screenshotRequest,
                       QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                       this, SLOT(onScreenshotResponse(uint,QVariantMap)));
    const QString token = QStringLiteral("sen_shot_%1").arg(QDateTime::currentMSecsSinceEpoch());
    QString sender = bus.baseService().mid(1);
    sender.replace('.', '_');
    m_screenshotRequest = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), m_screenshotRequest,
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(onScreenshotResponse(uint,QVariantMap)));

    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
                                                      QStringLiteral("/org/freedesktop/portal/desktop"),
                                                      QStringLiteral("org.freedesktop.portal.Screenshot"),
                                                      QStringLiteral("Screenshot"));
    QVariantMap options{{QStringLiteral("interactive"), true}, {QStringLiteral("modal"), true}, {QStringLiteral("handle_token"), token}};
    msg << QString() << options;
    auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, tempPath](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        if (!w->isError()) {
            QDBusPendingReply<QDBusObjectPath> reply = *w;
            if (reply.isValid() && !reply.value().path().isEmpty()) {
                const QString actualPath = reply.value().path();
                if (actualPath != m_screenshotRequest) {
                    QDBusConnection bus = QDBusConnection::sessionBus();
                    bus.disconnect(QStringLiteral("org.freedesktop.portal.Desktop"), m_screenshotRequest,
                                   QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                                   this, SLOT(onScreenshotResponse(uint,QVariantMap)));
                    m_screenshotRequest = actualPath;
                    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), m_screenshotRequest,
                                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                                this, SLOT(onScreenshotResponse(uint,QVariantMap)));
                }
            }
            return;
        }

        m_screenshotRequest.clear();
        // Portal call failed - notify user instead of sending full screen
        emit requestRestoreAfterScreenshot();
        emit notice(L("Không mở được công cụ chụp màn hình (hãy cài đặt spectacle, gnome-screenshot hoặc xdg-desktop-portal)",
                      "Couldn't open screenshot tool (needs spectacle, gnome-screenshot, or xdg-desktop-portal)"));
    });
}

void ZaloClient::onScreenshotResponse(uint response, const QVariantMap& results) {
    QDBusConnection::sessionBus().disconnect(QStringLiteral("org.freedesktop.portal.Desktop"), m_screenshotRequest,
                                             QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"), this,
                                             SLOT(onScreenshotResponse(uint,QVariantMap)));
    m_screenshotRequest.clear();
    emit requestRestoreAfterScreenshot();
    if (response == 1) return;
    // User cancelled the portal dialog or portal failed - do NOT send full screenshot
    // to prevent accidentally sending sensitive screen contents.
    if (response != 0) {
        emit notice(L("Screenshot cancelled", "Screenshot cancelled"));
        return;
    }
    const QString uri = results.value(QStringLiteral("uri")).toString();
    if (uri.isEmpty() || m_screenshotTarget.isEmpty()) return;
    if (m_screenshotTarget != m_currentConvId) {
        emit notice(L("Đã chuyển hội thoại nên ảnh chụp chưa được gửi", "The conversation changed; the screenshot was not sent"));
        return;
    }
    sendFile(uri);
}

void ZaloClient::printMedia(const QString& url) {
    if (url.isEmpty()) return;
    if (m_printPortal && m_printPortal->busy()) {
        emit notice(L("Đang chuẩn bị in, vui lòng đợi.", "Printing is already being prepared."));
        return;
    }
    fetchBytes(url, [this](const QByteArray& data, const QString& error) {
        const QImage image = error.isEmpty() ? QImage::fromData(data) : QImage();
        if (image.isNull()) {
            emit notice(L("Không tải được hình ảnh để in.", "Couldn't load picture for printing."));
            return;
        }
        if (!m_printPortal) {
            m_printPortal = new Platform::PrintPortal(this);
            connect(m_printPortal, &Platform::PrintPortal::finished, this, [this](Platform::PrintPortal::Result result) {
                switch (result) {
                case Platform::PrintPortal::Result::Sent:
                    emit notice(L("Đã gửi ảnh tới máy in.", "Picture sent to the printer."));
                    break;
                case Platform::PrintPortal::Result::Cancelled:
                    break;
                case Platform::PrintPortal::Result::NoPrinter:
                    emit notice(L("Chưa có máy in nào trên máy tính này. Hãy thêm máy in trong cài đặt hệ thống rồi thử lại.",
                                  "No printer is set up on this computer. Add one in your system settings and try again."));
                    break;
                case Platform::PrintPortal::Result::Failed:
                    emit notice(L("Không gửi được lệnh in. Hãy kiểm tra máy in rồi thử lại.",
                                  "Couldn't send the picture to the printer. Check the printer and try again."));
                    break;
                }
            });
        }
        if (m_printPortal->busy()) return;
        m_printPortal->print(image, L("Ảnh từ Sen", "Picture from Sen"));
    });
}

QVariantMap ZaloClient::windowGeometry() const {
    QSettings settings;
    const bool hasPos = settings.contains(QStringLiteral("window/x"))
                        && settings.contains(QStringLiteral("window/y"));
    int x = settings.value(QStringLiteral("window/x"), -1).toInt();
    int y = settings.value(QStringLiteral("window/y"), -1).toInt();
    int w = qMax(480, settings.value(QStringLiteral("window/width"), 1040).toInt());
    int h = qMax(440, settings.value(QStringLiteral("window/height"), 680).toInt());
    const bool maximized = settings.value(QStringLiteral("window/maximized"), false).toBool();

    QScreen* screen = nullptr;
    const QList<QScreen*> screens = QGuiApplication::screens();
    if (hasPos && !screens.isEmpty()) {
        const QRect saved(x, y, w, h);
        screen = QGuiApplication::screenAt(saved.center());
        if (!screen) {
            for (QScreen* s : screens) {
                if (s && s->availableGeometry().intersects(saved)) {
                    screen = s;
                    break;
                }
            }
        }
    }
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (screen) {
        const QRect avail = screen->availableGeometry();
        if (avail.isValid()) {
            w = qBound(qMin(480, avail.width()), w, avail.width());
            h = qBound(qMin(440, avail.height()), h, avail.height());
            if (hasPos) {
                x = qBound(avail.left(), x, avail.right() - w + 1);
                y = qBound(avail.top(), y, avail.bottom() - h + 1);
            }
        }
    }

    QVariantMap map;
    map[QStringLiteral("x")] = x;
    map[QStringLiteral("y")] = y;
    map[QStringLiteral("hasPosition")] = hasPos && screen != nullptr;
    map[QStringLiteral("width")] = w;
    map[QStringLiteral("height")] = h;
    map[QStringLiteral("maximized")] = maximized;
    return map;
}

void ZaloClient::saveWindowGeometry(int x, int y, int width, int height, bool maximized) {
    QSettings settings;
    if (!maximized && width > 0 && height > 0) {
        settings.setValue(QStringLiteral("window/x"), x);
        settings.setValue(QStringLiteral("window/y"), y);
        settings.setValue(QStringLiteral("window/width"), width);
        settings.setValue(QStringLiteral("window/height"), height);
    }
    settings.setValue(QStringLiteral("window/maximized"), maximized);
}

void ZaloClient::syncCallTrayState() {
    auto* tray = Platform::SystemTrayController::s_instance;
    if (!tray) return;
    if (m_boundTray != tray) {
        m_boundTray = tray;
        connect(tray, &Platform::SystemTrayController::showCallWindowRequested, this, [this]() {
            emit windowActivationRequested(QString());
        });
        connect(tray, &Platform::SystemTrayController::acceptCallRequested, this, [this](bool noCam) {
            if (m_calls) m_calls->accept(noCam);
        });
        connect(tray, &Platform::SystemTrayController::rejectCallRequested, this, [this]() {
            if (m_calls) m_calls->reject();
        });
        connect(tray, &Platform::SystemTrayController::hangupCallRequested, this, [this]() {
            if (m_calls) m_calls->hangup();
        });
        connect(tray, &Platform::SystemTrayController::toggleCallMuteRequested, this, [this]() {
            if (m_calls) m_calls->setMuted(!m_calls->muted());
        });
        connect(tray, &Platform::SystemTrayController::toggleCallSpeakerRequested, this, [this]() {
            if (m_calls) m_calls->setSpeakerOff(!m_calls->speakerOff());
        });
        connect(tray, &Platform::SystemTrayController::toggleCallCameraRequested, this, [this]() {
            if (m_calls) m_calls->setCamera(!m_calls->cameraOn());
        });
        connect(tray, &Platform::SystemTrayController::toggleCallScreenShareRequested, this, [this]() {
            if (m_calls) m_calls->setScreenShare(!m_calls->screenShareOn());
        });
    }
    if (m_calls) {
        tray->setCallState(m_calls->phase(), m_calls->peerName(), m_calls->isVideo(), m_calls->muted(),
                           m_calls->speakerOff(), m_calls->cameraOn(), m_calls->screenShareOn());
    }
}

void ZaloClient::notifyWindowVisibility(bool visible) {
    setWindowVisible(visible);
    if (Platform::SystemTrayController::s_instance) {
        Platform::SystemTrayController::s_instance->setWindowVisible(visible);
    }
    syncCallTrayState();
}

void ZaloClient::hideWindowToTray() {
    syncCallTrayState();
    emit hideWindowRequested();
}

}
