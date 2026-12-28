#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace Sen::Core::Network {

class ConversationMemory : public QObject {
    Q_OBJECT

public:
    struct Hooks {
        std::function<QString()> account;
        std::function<QVariantMap(const QString&)> messageById;
        std::function<QString(const QString&)> conversationIdForMessage;
        std::function<QVariantMap(const QString&)> conversation;
        std::function<QString()> currentConvId;
        std::function<QString()> currentConvName;
        std::function<QString()> currentConvAvatar;
        std::function<bool()> currentConvIsGroup;
        std::function<QString(const QString&)> userName;
        std::function<bool(const QString&)> isHidden;
        std::function<void(const QString&)> notice;
        std::function<QString(const QString&, const QString&)> tr;
        std::function<void(const QString&, const QString&)> setDraft;
        std::function<QString(const QString&)> draft;
        std::function<void()> clearDrafts;
    };

    explicit ConversationMemory(Hooks hooks, QObject* parent = nullptr);

    QVariantList replyLater() const { return m_replyLater; }

    void loadReplyLater();
    void loadDrafts();
    void setDraft(const QString& convId, const QString& text);
    QString draftFor(const QString& convId) const;
    bool saveReplyLater(const QString& msgId);
    bool removeReplyLater(const QString& msgId);
    bool isReplyLater(const QString& msgId) const;
    void pruneHiddenThreads(const QSet<QString>& hidden);
    void clearOnLogout();

signals:
    void replyLaterChanged();

private:
    QString t(const QString& vi, const QString& en) const { return m_hooks.tr ? m_hooks.tr(vi, en) : vi; }
    void persistReplyLater();

    Hooks m_hooks;
    QVariantList m_replyLater;
    QString m_replyLaterAccount;
};

} // namespace Sen::Core::Network
