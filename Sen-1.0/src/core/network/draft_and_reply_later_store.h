#pragma once

#include <QObject>
#include <QSet>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace Sen::Core::Network {

class DraftAndReplyLaterStore : public QObject {
    Q_OBJECT

public:
    struct Hooks {
        std::function<QString()> myUid;
        std::function<bool(const QString&)> isHiddenThread;
        std::function<QVariantMap(const QString&)> messageById;
        std::function<QString(const QString&)> messageConvId;
        std::function<QString()> currentConvId;
        std::function<QVariantMap(const QString&)> conversation;
        std::function<QVariantMap()> currentConversation;
        std::function<QString(const QString&)> userName;
        std::function<QString(const QString&, const QString&)> tr;
        std::function<void(const QString&)> notice;
        std::function<QString(const QString&)> draft;
        std::function<void(const QString&, const QString&)> applyDraft;
        std::function<void()> clearDrafts;
    };

    explicit DraftAndReplyLaterStore(Hooks hooks, QObject* parent = nullptr);

    QVariantList replyLater() const { return m_replyLater; }

    void loadReplyLater();
    bool saveReplyLater(const QString& msgId);
    bool removeReplyLater(const QString& msgId);
    bool isReplyLater(const QString& msgId) const;
    void dropHiddenThreads(const QSet<QString>& hidden);

    void loadDrafts();
    void setDraft(const QString& convId, const QString& text);
    QString draftFor(const QString& convId) const;
    void clearForLogout();

signals:
    void replyLaterChanged();

private:
    QString account() const;
    bool hidden(const QString& convId) const;
    QString t(const QString& vi, const QString& en) const;
    void notice(const QString& text) const;
    void persistReplyLater();

    Hooks m_hooks;
    QVariantList m_replyLater;
    QString m_replyLaterAccount;
};

}
