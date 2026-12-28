#include "draft_and_reply_later_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

#include <algorithm>

namespace Sen::Core::Network {

DraftAndReplyLaterStore::DraftAndReplyLaterStore(Hooks hooks, QObject* parent)
    : QObject(parent), m_hooks(std::move(hooks)) {}

QString DraftAndReplyLaterStore::account() const {
    return m_hooks.myUid ? m_hooks.myUid() : QString();
}

bool DraftAndReplyLaterStore::hidden(const QString& convId) const {
    return m_hooks.isHiddenThread && m_hooks.isHiddenThread(convId);
}

QString DraftAndReplyLaterStore::t(const QString& vi, const QString& en) const {
    return m_hooks.tr ? m_hooks.tr(vi, en) : vi;
}

void DraftAndReplyLaterStore::notice(const QString& text) const {
    if (m_hooks.notice) m_hooks.notice(text);
}

void DraftAndReplyLaterStore::loadReplyLater() {
    const QString uid = account();
    if (uid.isEmpty()) {
        if (!m_replyLaterAccount.isEmpty()) {
            m_replyLaterAccount.clear();
            m_replyLater.clear();
            emit replyLaterChanged();
        }
        return;
    }
    if (uid == m_replyLaterAccount) return;
    m_replyLaterAccount = uid;
    m_replyLater.clear();
    const QString json = QSettings().value(QStringLiteral("replyLater/") + uid).toString();
    const QJsonArray arr = QJsonDocument::fromJson(json.toUtf8()).array();
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("msgId")).toString().isEmpty()) continue;
        if (hidden(o.value(QStringLiteral("convId")).toString())) continue;
        m_replyLater.append(QVariantMap{{"msgId", o.value(QStringLiteral("msgId")).toString()},
                                        {"convId", o.value(QStringLiteral("convId")).toString()},
                                        {"convName", o.value(QStringLiteral("convName")).toString()},
                                        {"avatar", o.value(QStringLiteral("avatar")).toString()},
                                        {"isGroup", o.value(QStringLiteral("isGroup")).toBool()},
                                        {"senderName", o.value(QStringLiteral("senderName")).toString()},
                                        {"text", o.value(QStringLiteral("text")).toString()},
                                        {"ts", o.value(QStringLiteral("ts")).toDouble()}});
    }
    emit replyLaterChanged();
}

void DraftAndReplyLaterStore::persistReplyLater() {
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
    const QString uid = account();
    if (uid.isEmpty()) return;
    QSettings().setValue(QStringLiteral("replyLater/") + uid,
                         QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
}

bool DraftAndReplyLaterStore::isReplyLater(const QString& msgId) const {
    for (const QVariant& v : m_replyLater)
        if (v.toMap().value(QStringLiteral("msgId")).toString() == msgId) return true;
    return false;
}

bool DraftAndReplyLaterStore::saveReplyLater(const QString& msgId) {
    if (msgId.isEmpty() || isReplyLater(msgId)) return false;
    const QVariantMap msg = m_hooks.messageById ? m_hooks.messageById(msgId) : QVariantMap();
    if (msg.isEmpty()) return false;
    QString convId = m_hooks.messageConvId ? m_hooks.messageConvId(msgId) : QString();
    if (convId.isEmpty() && m_hooks.currentConvId) convId = m_hooks.currentConvId();
    if (convId.isEmpty() || hidden(convId)) return false;
    const QVariantMap conv = m_hooks.conversation ? m_hooks.conversation(convId) : QVariantMap();
    const bool hasConv = !conv.value(QStringLiteral("id")).toString().isEmpty();
    const QVariantMap current = m_hooks.currentConversation ? m_hooks.currentConversation() : QVariantMap();
    QString text = msg.value(QStringLiteral("text")).toString();
    if (text.isEmpty()) {
        const QString type = msg.value(QStringLiteral("messageType")).toString();
        text = type == QLatin1String("image") ? t("[Hình ảnh]", "[Photo]")
             : type == QLatin1String("sticker") ? t("[Sticker]", "[Sticker]")
             : type == QLatin1String("file") ? t("[Tệp]", "[File]") : t("[Tin nhắn]", "[Message]");
    }
    QString sender = msg.value(QStringLiteral("isMine")).toBool()
                         ? t("Bạn", "You")
                         : msg.value(QStringLiteral("senderName")).toString();
    if (sender.isEmpty() && m_hooks.userName) {
        sender = m_hooks.userName(msg.value(QStringLiteral("senderId")).toString());
    }
    m_replyLater.append(QVariantMap{{"msgId", msgId},
                                    {"convId", convId},
                                    {"convName", hasConv ? conv.value(QStringLiteral("name")).toString()
                                                         : current.value(QStringLiteral("name")).toString()},
                                    {"avatar", hasConv ? conv.value(QStringLiteral("avatar")).toString()
                                                       : current.value(QStringLiteral("avatar")).toString()},
                                    {"isGroup", hasConv ? conv.value(QStringLiteral("isGroup")).toBool()
                                                        : current.value(QStringLiteral("isGroup")).toBool()},
                                    {"senderName", sender},
                                    {"text", text},
                                    {"ts", msg.value(QStringLiteral("ts")).toDouble()}});
    persistReplyLater();
    emit replyLaterChanged();
    notice(t("Đã lưu để trả lời sau.", "Saved to reply later."));
    return true;
}

bool DraftAndReplyLaterStore::removeReplyLater(const QString& msgId) {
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

void DraftAndReplyLaterStore::dropHiddenThreads(const QSet<QString>& hidden) {
    const qsizetype before = m_replyLater.size();
    m_replyLater.erase(std::remove_if(m_replyLater.begin(), m_replyLater.end(), [&hidden](const QVariant& v) {
        return hidden.contains(v.toMap().value(QStringLiteral("convId")).toString());
    }), m_replyLater.end());
    if (m_replyLater.size() != before) {
        persistReplyLater();
        emit replyLaterChanged();
    }
}

void DraftAndReplyLaterStore::setDraft(const QString& convId, const QString& text) {
    if (convId.isEmpty()) return;
    const QString clean = text.trimmed().isEmpty() ? QString() : text;
    const QString current = m_hooks.draft ? m_hooks.draft(convId) : QString();
    if (current == clean) return;
    if (m_hooks.applyDraft) m_hooks.applyDraft(convId, clean);
    const QString uid = account();
    if (uid.isEmpty()) return;
    QSettings settings;
    settings.beginGroup(QStringLiteral("drafts/") + uid);
    if (clean.isEmpty()) settings.remove(convId);
    else settings.setValue(convId, clean);
}

QString DraftAndReplyLaterStore::draftFor(const QString& convId) const {
    return m_hooks.draft ? m_hooks.draft(convId) : QString();
}

void DraftAndReplyLaterStore::loadDrafts() {
    if (m_hooks.clearDrafts) m_hooks.clearDrafts();
    const QString uid = account();
    if (uid.isEmpty()) return;
    QSettings settings;
    settings.beginGroup(QStringLiteral("drafts/") + uid);
    for (const QString& convId : settings.childKeys()) {
        if (m_hooks.applyDraft) m_hooks.applyDraft(convId, settings.value(convId).toString());
    }
}

void DraftAndReplyLaterStore::clearForLogout() {
    const QString uid = account();
    {
        QSettings settings;
        if (!uid.isEmpty()) {
            settings.remove(QStringLiteral("drafts/") + uid);
            settings.remove(QStringLiteral("replyLater/") + uid);
        }
        settings.remove(QStringLiteral("replyLater/anon"));
        settings.sync();
    }
    if (!m_replyLater.isEmpty()) {
        m_replyLater.clear();
        emit replyLaterChanged();
    }
    m_replyLaterAccount.clear();
    if (m_hooks.clearDrafts) m_hooks.clearDrafts();
}

}
