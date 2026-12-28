#include "conversation_memory.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

#include <algorithm>
#include <utility>

namespace Sen::Core::Network {

ConversationMemory::ConversationMemory(Hooks hooks, QObject* parent)
    : QObject(parent)
    , m_hooks(std::move(hooks)) {
}

void ConversationMemory::loadReplyLater() {
    const QString account = m_hooks.account ? m_hooks.account() : QString();
    if (account.isEmpty()) {
        if (!m_replyLaterAccount.isEmpty()) {
            m_replyLaterAccount.clear();
            m_replyLater.clear();
            emit replyLaterChanged();
        }
        return;
    }
    if (account == m_replyLaterAccount) return;
    m_replyLaterAccount = account;
    m_replyLater.clear();
    const QString json = QSettings().value(QStringLiteral("replyLater/") + account).toString();
    const QJsonArray arr = QJsonDocument::fromJson(json.toUtf8()).array();
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("msgId")).toString().isEmpty()) continue;
        const QString convId = o.value(QStringLiteral("convId")).toString();
        if (m_hooks.isHidden && m_hooks.isHidden(convId)) continue;
        m_replyLater.append(QVariantMap{{"msgId", o.value(QStringLiteral("msgId")).toString()},
                                        {"convId", convId},
                                        {"convName", o.value(QStringLiteral("convName")).toString()},
                                        {"avatar", o.value(QStringLiteral("avatar")).toString()},
                                        {"isGroup", o.value(QStringLiteral("isGroup")).toBool()},
                                        {"senderName", o.value(QStringLiteral("senderName")).toString()},
                                        {"text", o.value(QStringLiteral("text")).toString()},
                                        {"ts", o.value(QStringLiteral("ts")).toDouble()}});
    }
    emit replyLaterChanged();
}

void ConversationMemory::persistReplyLater() {
    QJsonArray arr;
    for (const QVariant& v : m_replyLater) {
        const QVariantMap m = v.toMap();
        arr.append(QJsonObject{{"msgId", m.value(QStringLiteral("msgId")).toString()},
                               {"convId", m.value(QStringLiteral("convId")).toString()},
                               {"convName", m.value(QStringLiteral("convName")).toString()},
                               {"avatar", m.value(QStringLiteral("avatar")).toString()},
                               {"isGroup", m.value(QStringLiteral("isGroup")).toBool()},
                               {"senderName", m.value(QStringLiteral("senderName")).toString()},
                               {"text", m.value(QStringLiteral("text")).toString()},
                               {"ts", m.value(QStringLiteral("ts")).toDouble()}});
    }
    const QString account = m_hooks.account ? m_hooks.account() : QString();
    if (account.isEmpty()) return;
    QSettings().setValue(QStringLiteral("replyLater/") + account,
                         QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
}

bool ConversationMemory::isReplyLater(const QString& msgId) const {
    for (const QVariant& v : m_replyLater)
        if (v.toMap().value(QStringLiteral("msgId")).toString() == msgId) return true;
    return false;
}

bool ConversationMemory::saveReplyLater(const QString& msgId) {
    if (msgId.isEmpty() || isReplyLater(msgId)) return false;
    const QVariantMap msg = m_hooks.messageById ? m_hooks.messageById(msgId) : QVariantMap{};
    if (msg.isEmpty()) return false;
    QString convId = m_hooks.conversationIdForMessage ? m_hooks.conversationIdForMessage(msgId) : QString();
    if (convId.isEmpty()) convId = m_hooks.currentConvId ? m_hooks.currentConvId() : QString();
    if (convId.isEmpty() || (m_hooks.isHidden && m_hooks.isHidden(convId))) return false;
    const QVariantMap conv = m_hooks.conversation ? m_hooks.conversation(convId) : QVariantMap{};
    const bool convFound = conv.value(QStringLiteral("found")).toBool();
    QString text = msg.value(QStringLiteral("text")).toString();
    if (text.isEmpty()) {
        const QString type = msg.value(QStringLiteral("messageType")).toString();
        text = type == QLatin1String("image") ? t("[Hình ảnh]", "[Photo]")
             : type == QLatin1String("sticker") ? t("[Sticker]", "[Sticker]")
             : type == QLatin1String("file") ? t("[Tệp]", "[File]")
             : t("[Tin nhắn]", "[Message]");
    }
    QString sender = msg.value(QStringLiteral("isMine")).toBool()
                         ? t("Bạn", "You")
                         : msg.value(QStringLiteral("senderName")).toString();
    if (sender.isEmpty() && m_hooks.userName)
        sender = m_hooks.userName(msg.value(QStringLiteral("senderId")).toString());
    m_replyLater.append(QVariantMap{
        {"msgId", msgId},
        {"convId", convId},
        {"convName", convFound ? conv.value(QStringLiteral("name")).toString()
                               : (m_hooks.currentConvName ? m_hooks.currentConvName() : QString())},
        {"avatar", convFound ? conv.value(QStringLiteral("avatar")).toString()
                             : (m_hooks.currentConvAvatar ? m_hooks.currentConvAvatar() : QString())},
        {"isGroup", convFound ? conv.value(QStringLiteral("isGroup")).toBool()
                              : (m_hooks.currentConvIsGroup && m_hooks.currentConvIsGroup())},
        {"senderName", sender},
        {"text", text},
        {"ts", msg.value(QStringLiteral("ts")).toDouble()}});
    persistReplyLater();
    emit replyLaterChanged();
    if (m_hooks.notice) m_hooks.notice(t("Đã lưu để trả lời sau.", "Saved to reply later."));
    return true;
}

bool ConversationMemory::removeReplyLater(const QString& msgId) {
    for (int i = 0; i < m_replyLater.size(); ++i) {
        if (m_replyLater.at(i).toMap().value(QStringLiteral("msgId")).toString() == msgId) {
            m_replyLater.removeAt(i);
            persistReplyLater();
            emit replyLaterChanged();
            return true;
        }
    }
    return false;
}

void ConversationMemory::pruneHiddenThreads(const QSet<QString>& hidden) {
    const int before = m_replyLater.size();
    m_replyLater.erase(std::remove_if(m_replyLater.begin(), m_replyLater.end(), [&hidden](const QVariant& v) {
        return hidden.contains(v.toMap().value(QStringLiteral("convId")).toString());
    }), m_replyLater.end());
    if (m_replyLater.size() != before) {
        persistReplyLater();
        emit replyLaterChanged();
    }
}

void ConversationMemory::setDraft(const QString& convId, const QString& text) {
    if (convId.isEmpty()) return;
    const QString clean = text.trimmed().isEmpty() ? QString() : text;
    if (draftFor(convId) == clean) return;
    if (m_hooks.setDraft) m_hooks.setDraft(convId, clean);
    const QString account = m_hooks.account ? m_hooks.account() : QString();
    if (account.isEmpty()) return;
    QSettings settings;
    settings.beginGroup(QStringLiteral("drafts/") + account);
    if (clean.isEmpty()) settings.remove(convId);
    else settings.setValue(convId, clean);
}

QString ConversationMemory::draftFor(const QString& convId) const {
    return m_hooks.draft ? m_hooks.draft(convId) : QString();
}

void ConversationMemory::loadDrafts() {
    if (m_hooks.clearDrafts) m_hooks.clearDrafts();
    const QString account = m_hooks.account ? m_hooks.account() : QString();
    if (account.isEmpty()) return;
    QSettings settings;
    settings.beginGroup(QStringLiteral("drafts/") + account);
    for (const QString& convId : settings.childKeys()) {
        if (m_hooks.setDraft) m_hooks.setDraft(convId, settings.value(convId).toString());
    }
}

void ConversationMemory::clearOnLogout() {
    const QString account = m_hooks.account ? m_hooks.account() : QString();
    QSettings settings;
    if (!account.isEmpty()) {
        settings.remove(QStringLiteral("drafts/") + account);
        settings.remove(QStringLiteral("replyLater/") + account);
    }
    settings.remove(QStringLiteral("replyLater/anon"));
    settings.sync();
    if (!m_replyLater.isEmpty()) {
        m_replyLater.clear();
        emit replyLaterChanged();
    } else {
        m_replyLater.clear();
    }
    m_replyLaterAccount.clear();
    if (m_hooks.clearDrafts) m_hooks.clearDrafts();
}

} // namespace Sen::Core::Network
