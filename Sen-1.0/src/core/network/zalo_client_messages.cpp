#include "api_config.h"
#include "models/encrypted_payload.h"
#include "models/text_fold.h"
#include "zalo_client_internal.h"

#include <QScopeGuard>

namespace Sen::Core::Network {

namespace Detail {

int leadingSpaces(const QString& text) {
    int lead = 0;
    while (lead < text.size() && text.at(lead).isSpace()) ++lead;
    return lead;
}

QJsonArray composerMentions(const QVariantList& mentionList, int lead, qsizetype length) {
    QJsonArray mentions;
    for (const QVariant& v : mentionList) {
        const QVariantMap m = v.toMap();
        const QString uid = m.value("uid").toString();
        const int pos = m.value("pos").toInt() - lead;
        const int len = m.value("len").toInt();
        if (uid.isEmpty() || pos < 0 || len <= 0 || pos + len > length) continue;
        mentions.append(QJsonObject{{"uid", uid}, {"pos", pos}, {"len", len}});
    }
    return mentions;
}

} // namespace Detail

using namespace Detail;

namespace {

constexpr qint64 kReadPointMaxWaitMs = 15000;

bool isProtocolName(const QString& text) {
    static const QRegularExpression re(QStringLiteral(R"(^(?:[a-z]+[A-Z][A-Za-z0-9]*|[A-Za-z][A-Za-z0-9]*_[A-Za-z0-9_]+)$)"));
    return re.match(text.trimmed()).hasMatch();
}

QString displayServerText(const QString& text) {
    return isProtocolName(text) ? QString() : text;
}

QString localizedServerNotice(const QString& text, bool english) {
    static const QRegularExpression strangers(
        QStringLiteral(R"(^(.+?)\s+doesn['’]?t want to receive (calls|messages) from strangers\.?$)"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = strangers.match(text.trimmed());
    if (!m.hasMatch()) return text;
    const QString who = m.captured(1);
    if (m.captured(2).compare(QLatin1String("calls"), Qt::CaseInsensitive) == 0) {
        return english ? QStringLiteral("%1 doesn't want to receive calls from strangers.").arg(who)
                       : QStringLiteral("%1 không muốn nhận cuộc gọi từ người lạ.").arg(who);
    }
    return english ? QStringLiteral("%1 doesn't want to receive messages from strangers.").arg(who)
                   : QStringLiteral("%1 không muốn nhận tin nhắn từ người lạ.").arg(who);
}

bool isGroupCallEndedText(const QString& text) {
    const QString t = text.trimmed();
    return t.compare(QLatin1String("Group call ended"), Qt::CaseInsensitive) == 0
        || t.compare(QLatin1String("Group call end"), Qt::CaseInsensitive) == 0;
}

bool isGroupCallStartTitle(const QString& title) {
    return title.trimmed().compare(QLatin1String("sendGroupCallMessage"), Qt::CaseInsensitive) == 0;
}

void applyGroupCallCard(Models::MessageItem& item, QString& label, bool ended, bool english) {
    if (ended) {
        item.text = english ? QStringLiteral("Group call ended") : QStringLiteral("Cuộc gọi nhóm đã kết thúc");
    } else if (item.isMine) {
        item.text = english ? QStringLiteral("Outgoing group call") : QStringLiteral("Cuộc gọi nhóm đi");
    } else {
        item.text = english ? QStringLiteral("Incoming group call") : QStringLiteral("Cuộc gọi nhóm đến");
    }
    item.messageType = QStringLiteral("call");
    item.mediaUrl.clear();
    item.href.clear();
    item.extra = {{"video", false}, {"missed", false}, {"outgoing", item.isMine}, {"seconds", 0},
                  {"duration", QString()}, {"group", true}};
    label = item.text;
}

QString draftMentionsGroup(const QString& uid) { return QStringLiteral("draftMentions/") + uid; }

QVariantList cleanDraftMentions(const QString& draft, const QVariantList& mentions) {
    QVariantList out;
    for (const QVariant& v : mentions) {
        const QVariantMap m = v.toMap();
        const QString uid = m.value(QStringLiteral("uid")).toString();
        const int pos = m.value(QStringLiteral("pos"), -1).toInt();
        const int len = m.value(QStringLiteral("len")).toInt();
        if (uid.isEmpty() || pos < 0 || len < 2 || pos > draft.size() - len || draft.at(pos) != QLatin1Char('@')) continue;
        out.append(QVariantMap{{QStringLiteral("uid"), uid}, {QStringLiteral("pos"), pos}, {QStringLiteral("len"), len}});
    }
    return out;
}

QString draftMentionsJson(const QString& draft, const QVariantList& mentions) {
    QJsonArray out;
    for (const QVariant& v : mentions) {
        const QVariantMap m = v.toMap();
        const int pos = m.value(QStringLiteral("pos")).toInt();
        out.append(QJsonObject{{QStringLiteral("uid"), m.value(QStringLiteral("uid")).toString()},
                               {QStringLiteral("pos"), pos},
                               {QStringLiteral("label"), draft.mid(pos, m.value(QStringLiteral("len")).toInt())}});
    }
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

QVariantList draftMentionsFromJson(const QString& draft, const QString& json) {
    QVariantList out;
    for (const QJsonValue& v : QJsonDocument::fromJson(json.toUtf8()).array()) {
        const QJsonObject o = v.toObject();
        const int pos = o.value(QStringLiteral("pos")).toInt(-1);
        const QString label = o.value(QStringLiteral("label")).toString();
        if (pos < 0 || label.isEmpty() || draft.mid(pos, label.size()) != label) continue;
        out.append(QVariantMap{{QStringLiteral("uid"), o.value(QStringLiteral("uid")).toString()},
                               {QStringLiteral("pos"), pos}, {QStringLiteral("len"), int(label.size())}});
    }
    return cleanDraftMentions(draft, out);
}

QJsonObject parseNestedJsonObject(const QJsonValue& raw) {
    if (raw.isObject()) return raw.toObject();
    if (!raw.isString()) return {};
    const QString s = raw.toString().trimmed();
    if (!s.startsWith(QLatin1Char('{'))) return {};
    return QJsonDocument::fromJson(s.toUtf8()).object();
}

void storeDeclaredMediaSize(Models::MessageItem* item, const QJsonObject& params, const char* wKey, const char* hKey) {
    const qint64 w = params.value(QLatin1String(wKey)).toVariant().toLongLong();
    const qint64 h = params.value(QLatin1String(hKey)).toVariant().toLongLong();
    if (w <= 0 || h <= 0 || w > 20000 || h > 20000) return;
    item->extra.insert(QStringLiteral("mediaW"), int(w));
    item->extra.insert(QStringLiteral("mediaH"), int(h));
}

QString quoteTypeOf(const QJsonObject& quote) {
    for (const char* key : {"cliMsgType", "msgType", "type"}) {
        const QJsonValue v = quote.value(QLatin1String(key));
        bool numeric = v.isDouble();
        qint64 code = numeric ? qint64(v.toDouble()) : 0;
        if (v.isString()) code = v.toString().trimmed().toLongLong(&numeric);
        if (numeric) {
            switch (code) {
            case 1: return QStringLiteral("chat.text");
            case 2: case 11: case 32: return QStringLiteral("chat.photo");
            case 3: case 31: return QStringLiteral("chat.voice");
            case 4: case 13: case 36: case 401: case 402: case 403: case 404: return QStringLiteral("chat.sticker");
            case 5: case 37: return QStringLiteral("chat.doodle");
            case 6: case 38: return QStringLiteral("chat.contact");
            case 7: case 23: case 49: return QStringLiteral("chat.gif");
            case 17: case 24: case 43: return QStringLiteral("chat.location");
            case 18: case 44: return QStringLiteral("chat.video");
            case 19: case 46: return QStringLiteral("chat.file");
            case 20: case 45: return QStringLiteral("chat.undo");
            case 40: return QStringLiteral("chat.link");
            default: break;
            }
        } else if (v.isString() && !v.toString().trimmed().isEmpty()) {
            return v.toString().trimmed().toLower();
        }
    }
    return {};
}

bool isJsonLiteral(const QString& s) {
    const QString t = s.trimmed();
    if (!((t.startsWith(QLatin1Char('{')) && t.endsWith(QLatin1Char('}')))
          || (t.startsWith(QLatin1Char('[')) && t.endsWith(QLatin1Char(']'))))) return false;
    QJsonParseError err;
    QJsonDocument::fromJson(t.toUtf8(), &err);
    return err.error == QJsonParseError::NoError;
}

bool isWebUrl(const QString& s) {
    return s.startsWith(QLatin1String("http://"), Qt::CaseInsensitive) || s.startsWith(QLatin1String("https://"), Qt::CaseInsensitive);
}

bool isVideoUrl(const QString& s) {
    if (!isWebUrl(s)) return false;
    const QString l = s.trimmed().toLower();
    for (const char* ext : {".mp4", ".mov", ".webm", ".mkv", ".avi"}) if (l.endsWith(QLatin1String(ext))) return true;
    return l.contains(QLatin1String("/video/")) || l.contains(QLatin1String("videomedia")) || l.contains(QLatin1String(".dlmd.me"));
}

bool isImageUrlOrName(const QString& s) {
    const QString l = s.trimmed().toLower();
    QString path = l;
    if (isWebUrl(l)) {
        path = QUrl(l).path();
        if (l.contains(QLatin1String("zdn.vn")) || l.contains(QLatin1String("zadn.vn"))) return !isVideoUrl(l);
    }
    for (const char* ext : {".png", ".jpg", ".jpeg", ".webp", ".gif", ".bmp", ".jfif", ".heic", ".avif"})
        if (path.endsWith(QLatin1String(ext))) return true;
    return false;
}

QString cleanQuoteText(const QString& raw) {
    const QString t = raw.trimmed();
    if (t.isEmpty() || t == QLatin1String("sendBubbleMessage") || isJsonLiteral(t)) return {};
    return t;
}

QString quoteCaption(const QString& raw) {
    const QString t = cleanQuoteText(raw);
    if (t.isEmpty() || isWebUrl(t) || isImageUrlOrName(t)) return {};
    if (t.size() > 20 && !t.contains(QLatin1Char(' ')) && !t.contains(QLatin1Char('.'))) return {};
    return t;
}

QString firstNonEmpty(std::initializer_list<QString> values) {
    for (const QString& v : values) if (!v.trimmed().isEmpty()) return v.trimmed();
    return {};
}

}

QString ZaloClient::quotePreviewText(const QJsonObject& quote) const {
    const QString type = quoteTypeOf(quote);
    const QJsonValue msgVal = quote.value(QLatin1String("msg"));
    const QString msgRaw = msgVal.isString() ? msgVal.toString().trimmed() : QString();
    QJsonObject meta = parseNestedJsonObject(quote.value(QLatin1String("attach")));
    if (meta.isEmpty()) meta = msgVal.isObject() ? msgVal.toObject() : parseNestedJsonObject(msgVal);
    const QJsonObject params = parseNestedJsonObject(meta.value(QLatin1String("params")));
    const QString msgText = cleanQuoteText(msgRaw);
    const QString action = meta.value(QLatin1String("action")).toString().toLower();
    const QString href = pickString(meta, {"href", "hdUrl", "oriUrl", "normalUrl", "url"});
    const QString title = pickString(meta, {"fileName", "name", "title"});
    const QString desc = pickString(meta, {"description", "caption", "desc"});
    auto withDetail = [](const QString& label, const QString& detail) {
        return detail.isEmpty() ? label : label + QLatin1Char(' ') + detail;
    };

    if ((type == QLatin1String("chat.text") || type == QLatin1String("webchat")) && !msgText.isEmpty()) return msgText;
    if (type == QLatin1String("chat.undo") || type == QLatin1String("undo")) return L("[Tin nhắn đã thu hồi]", "[Recalled message]");
    if (type == QLatin1String("chat.sticker") || type == QLatin1String("sticker") || action == QLatin1String("recommened.stickerset")
        || (meta.contains(QLatin1String("catId")) && meta.contains(QLatin1String("id")) && !meta.contains(QLatin1String("href"))))
        return L("[Nhãn dán]", "[Sticker]");
    if (type == QLatin1String("chat.voice") || type == QLatin1String("voice") || params.contains(QLatin1String("m4a"))
        || params.contains(QLatin1String("waveform")))
        return L("[Tin nhắn thoại]", "[Voice message]");
    if (type == QLatin1String("chat.video") || type == QLatin1String("chat.video.msg") || type == QLatin1String("video")
        || params.contains(QLatin1String("video_width")) || meta.contains(QLatin1String("videoUrl"))
        || isVideoUrl(href) || isVideoUrl(msgRaw))
        return withDetail(L("[Video]", "[Video]"), firstNonEmpty({quoteCaption(msgRaw), quoteCaption(desc)}));
    if (type == QLatin1String("chat.contact") || type == QLatin1String("contact")) {
        if (action == QLatin1String("recommened.misscall")) return L("[Cuộc gọi nhỡ]", "[Missed call]");
        if (action.startsWith(QLatin1String("recommened.calling")) || action.startsWith(QLatin1String("recommened.receivecall"))
            || action.startsWith(QLatin1String("recommened.calltime")))
            return L("[Cuộc gọi]", "[Call]");
        if (action == QLatin1String("recommened.link"))
            return firstNonEmpty({msgText, cleanQuoteText(title), cleanQuoteText(desc)}).isEmpty()
                       ? L("[Liên kết]", "[Link]") : firstNonEmpty({msgText, cleanQuoteText(title), cleanQuoteText(desc)});
        return withDetail(L("[Danh thiếp]", "[Contact card]"), firstNonEmpty({quoteCaption(msgRaw), quoteCaption(title)}));
    }
    if (type.startsWith(QLatin1String("chat.location")) || type == QLatin1String("location"))
        return withDetail(L("[Vị trí]", "[Location]"), firstNonEmpty({quoteCaption(msgRaw), quoteCaption(title), quoteCaption(desc)}));
    const bool photoType = type == QLatin1String("chat.photo") || type == QLatin1String("photo") || type == QLatin1String("chat.doodle")
                           || type == QLatin1String("chat.gif") || type == QLatin1String("gif");
    const bool fileMeta = meta.contains(QLatin1String("fileName")) || meta.contains(QLatin1String("fileExt"))
                          || meta.contains(QLatin1String("fileSize")) || params.contains(QLatin1String("fileName"))
                          || params.contains(QLatin1String("fileExt")) || params.contains(QLatin1String("fileSize"));
    if (type == QLatin1String("chat.file") || type == QLatin1String("file") || type == QLatin1String("share.file") || (!photoType && fileMeta)) {
        if (msgText.startsWith(L("[Tập tin]", "[File]"))) return msgText;
        const QString name = firstNonEmpty({meta.value(QLatin1String("fileName")).toString(), params.value(QLatin1String("fileName")).toString(),
                                            meta.value(QLatin1String("title")).toString(), params.value(QLatin1String("mediaTitle")).toString()});
        return withDetail(L("[Tập tin]", "[File]"), isWebUrl(name) ? QString() : name);
    }
    if (photoType || isImageUrlOrName(msgRaw) || (msgText.isEmpty() && isImageUrlOrName(href)))
        return withDetail(L("[Hình ảnh]", "[Photo]"), firstNonEmpty({quoteCaption(msgRaw), quoteCaption(desc)}));
    if (type == QLatin1String("chat.link") || type == QLatin1String("chat.recommended")) {
        const QString text = firstNonEmpty({msgText, cleanQuoteText(title), cleanQuoteText(href)});
        return text.isEmpty() ? L("[Liên kết]", "[Link]") : text;
    }
    if (!msgText.isEmpty()) return msgText;
    if (!cleanQuoteText(title).isEmpty()) return cleanQuoteText(title);
    return meta.isEmpty() && quote.value(QLatin1String("attach")).toString().isEmpty() ? L("[Tin nhắn]", "[Message]")
                                                                                     : L("[Tệp đính kèm]", "[Attachment]");
}

void ZaloClient::callLogItem(const QJsonObject& obj, bool missed, Models::MessageItem* item, QString* label) const {
    const QJsonObject params = parseNestedJsonObject(obj.value(QLatin1String("params")));
    const int ct = params.contains("calltype") ? params.value("calltype").toInt() : params.value("callType").toInt();
    const bool video = (ct == 1 || ct == 3 || ct == 6 || params.value("video").toBool() || params.value("isVideo").toBool());
    const bool hasCallerFlag = params.contains("isCaller") || params.contains("is_caller");
    const bool outgoing = hasCallerFlag
        ? (params.value("isCaller").toInt() == 1 || params.value("is_caller").toBool())
        : (obj.value("action").toString() == QLatin1String("recommened.calling"));
    const int seconds = params.contains("duration") ? params.value("duration").toInt()
                                                    : obj.value("duration").toInt();
    item->messageType = QStringLiteral("call");
    if (missed) {
        if (outgoing) {
            item->text = seconds == 0
                ? (video ? L("Cuộc gọi video đi đã hủy", "Canceled outgoing video call")
                         : L("Cuộc gọi thoại đi đã hủy", "Canceled outgoing voice call"))
                : (video ? L("Cuộc gọi video đi không được trả lời", "Unanswered outgoing video call")
                         : L("Cuộc gọi thoại đi không được trả lời", "Unanswered outgoing voice call"));
        } else {
            item->text = video ? L("Cuộc gọi video nhỡ", "Missed video call")
                               : L("Cuộc gọi thoại nhỡ", "Missed voice call");
        }
    } else {
        item->text = outgoing ? (video ? L("Cuộc gọi video đi", "Outgoing video call") : L("Cuộc gọi thoại đi", "Outgoing voice call"))
                              : (video ? L("Cuộc gọi video đến", "Incoming video call") : L("Cuộc gọi thoại đến", "Incoming voice call"));
    }
    QString duration;
    if (!missed && seconds > 0) {
        duration = seconds >= 60 ? L("%1 phút %2 giây", "%1 min %2 s").arg(seconds / 60).arg(seconds % 60)
                                 : L("%1 giây", "%1 s").arg(seconds);
    }
    item->extra = {{"video", video}, {"missed", missed}, {"outgoing", outgoing}, {"seconds", seconds},
                   {"duration", duration}};
    *label = "[" + item->text + "]";
}

Models::MessageItem ZaloClient::toMessageItem(const QJsonObject& msg, bool isGroup, QString* threadId, QString* preview) const {
    Models::MessageItem item;
    const QString uidFrom = idOf(msg.value("uidFrom"));
    const QString idTo = idOf(msg.value("idTo"));
    const bool isSelf = uidFrom == "0" || (!m_myUid.isEmpty() && uidFrom == m_myUid);
    *threadId = isGroup ? idTo : (isSelf ? idTo : uidFrom);

    item.id = idOf(msg.value("msgId"));
    item.cliMsgId = idOf(msg.value("cliMsgId"));
    if (item.id.isEmpty()) item.id = item.cliMsgId;
    const QJsonObject quote = msg.value("quote").toObject();
    if (!quote.isEmpty()) {
        item.quoteMsgId = idOf(quote.value("globalMsgId"));
        if (item.quoteMsgId.isEmpty() || item.quoteMsgId == QLatin1String("0")) {
            item.quoteMsgId = idOf(quote.value("msgId"));
        }
        if (item.quoteMsgId.isEmpty() || item.quoteMsgId == QLatin1String("0")) {
            item.quoteMsgId = idOf(quote.value("cliMsgId"));
        }
        const QString owner = idOf(quote.value("ownerId"));
        QString qSender;
        if (!m_myUid.isEmpty() && owner == m_myUid) {
            qSender = L("Bạn", "You");
        } else {
            qSender = displayNameOf(owner);
            if (qSender.isEmpty()) qSender = quote.value("fromD").toString();
        }
        item.quoteSender = qSender;
        item.quoteText = quotePreviewText(quote);
        if ((item.quoteText == L("[Tin nhắn]", "[Message]") || item.quoteText == L("[Tệp đính kèm]", "[Attachment]"))
            && !item.quoteMsgId.isEmpty()) {
            const Models::MessageItem original = m_messageModel->message(*threadId, item.quoteMsgId);
            if (!original.id.isEmpty() && !original.isRecalled) {
                if (original.messageType == QLatin1String("image")) item.quoteText = L("[Hình ảnh]", "[Photo]");
                else if (original.messageType == QLatin1String("video")) item.quoteText = L("[Video]", "[Video]");
                else if (original.messageType == QLatin1String("voice")) item.quoteText = L("[Tin nhắn thoại]", "[Voice message]");
                else if (original.messageType == QLatin1String("sticker")) item.quoteText = L("[Nhãn dán]", "[Sticker]");
                else if (original.messageType == QLatin1String("file")) item.quoteText = L("[Tập tin] ", "[File] ") + original.text;
                else if (!original.text.trimmed().isEmpty()) item.quoteText = original.text.trimmed();
            }
        }
    }
    {
        int urgency = msg.value("urgency").toVariant().toInt();
        if (urgency == 0) urgency = parseNestedJsonObject(msg.value("metaData")).value("urgency").toVariant().toInt();
        if (urgency == 0) urgency = parseNestedJsonObject(msg.value("propertyExt")).value("urgency").toVariant().toInt();
        if (urgency == 1 || urgency == 2) item.extra.insert(QStringLiteral("urgency"), urgency);
    }
    item.ts = msg.value("ts").toVariant().toLongLong();
    item.timeStr = item.ts >= kMinPlausibleEpochMs ? QDateTime::fromMSecsSinceEpoch(item.ts).toString("HH:mm") : QString();
    item.isMine = isSelf;
    item.status = isSelf ? QStringLiteral("sent") : QString();
    item.senderId = isSelf ? m_myUid : uidFrom;
    const Profile sender = m_users.value(item.senderId);
    if (!isSelf) {
        const QString alias = m_aliases.value(item.senderId);
        const QString dName = msg.value("dName").toString().simplified();
        if (!alias.isEmpty()) item.senderName = alias;
        else if (!m_users.contains(item.senderId) || (!dName.isEmpty() && dName != sender.name)) item.senderName = dName.isEmpty() ? sender.name : dName;
        if (!m_users.contains(item.senderId)) item.senderAvatar = sender.avatar;
    }

    const QString type = msg.value("msgType").toString();
    QJsonValue content = msg.value("content");
    if (content.isString() && !type.isEmpty()) {
        const QString trimmed = content.toString().trimmed();
        if (trimmed.startsWith(QLatin1Char('{')) || trimmed.startsWith(QLatin1Char('['))) {
            const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8());
            if (type != QLatin1String("webchat")) {
                if (doc.isObject()) content = doc.object();
                else if (doc.isArray()) content = doc.array();
            } else if (doc.isObject() && doc.object().value("action").toString() == QLatin1String("msginfo.actionlist")) {
                content = doc.object();
            }
        }
    }
    const QJsonObject obj = content.toObject();
    const QJsonObject objParams = obj.isEmpty() ? QJsonObject() : parseNestedJsonObject(obj.value(QLatin1String("params")));
    QString label;
    MessageParseContext ctx{msg, obj, objParams, content, type, isGroup, item, label};
    if (content.isString()) {
        parseTextContent(ctx);
    } else if (!obj.isEmpty() && obj.value("action").toString() == QLatin1String("msginfo.actionlist")) {
        item.messageType = QStringLiteral("system");
        const QJsonObject msgMap = objParams.value("msg").toObject().isEmpty()
            ? objParams.value("customMsg").toObject().value("msg").toObject()
            : objParams.value("msg").toObject();
        const QString langKey = m_appLanguage == QLatin1String("en") ? QStringLiteral("en") : QStringLiteral("vi");
        QString localized = msgMap.value(langKey).toString();
        if (localized.isEmpty()) localized = msgMap.value("vi").toString(msgMap.value("en").toString());
        if (!localized.isEmpty()) {
            const QJsonArray hl = !objParams.value("highLightsV2").toArray().isEmpty()
                ? objParams.value("highLightsV2").toArray()
                : (!objParams.value("highLights").toArray().isEmpty()
                       ? objParams.value("highLights").toArray()
                       : objParams.value("customMsg").toObject().value("highLightsV2").toArray());
            localized = fillHighlights(localized, hl);
        }
        QString text = localized.trimmed();
        if (text.isEmpty()) text = obj.value("title").toString().trimmed();
        if (text.isEmpty()) text = obj.value("description").toString().trimmed();
        item.text = displayServerText(localizedServerNotice(text, m_appLanguage == QLatin1String("en")));
        if (item.text.isEmpty()) item.text = L("Thông báo hệ thống", "System notice");
        label = item.text;
    } else if (type == "chat.photo" || type == "chat.gif" || type == "chat.doodle") {
        parsePhotoContent(ctx);
    } else if (type == "share.file") {
        parseFileContent(ctx);
    } else if (type == "chat.sticker") {
        parseStickerContent(ctx);
    } else if (type == "chat.voice") {
        parseVoiceContent(ctx);
    } else if (type == "chat.video.msg") {
        parseVideoContent(ctx);
    } else if (type == "chat.location.new") {
        parseLocationContent(ctx);
    } else if (type == "chat.ecard") {
        parseEcardContent(ctx);
    } else if (type == "chat.list.action") {
        parseListActionContent(ctx);
    } else if (type == "chat.webcontent" || type == "chat.webcontent.v2") {
        parseWebcontentContent(ctx);
    } else if (type == QLatin1String("chat.todo")) {
        parseTodoContent(ctx);
    } else if (type == "chat.recommended" || type == "chat.link") {
        parseRecommendedContent(ctx);
    } else if (type == "group.poll" || type == "chat.poll" || obj.contains("poll_id")) {
        parsePollContent(ctx);
    } else if (type == "chat.contact" || msg.value("msgType").toInt() == 6 || obj.contains("contactUid")) {
        parseContactContent(ctx);
    } else {
        parseFallbackContent(ctx);
    }
    if (item.messageType == QLatin1String("text") && isGroupCallEndedText(item.text)) {
        applyGroupCallCard(item, label, true, m_appLanguage == QLatin1String("en"));
    }
    finishMessageItem(msg, type, threadId, preview, item, label);
    return item;
}

void ZaloClient::parseTextContent(MessageParseContext& ctx) const {
    const QJsonObject& msg = ctx.msg;
    const QJsonValue& content = ctx.content;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    item.text = content.toString();
    label = item.text;
    if (!msg.contains(QLatin1String("quote")) && isFriendSystemNoticeText(item.text))
        item.messageType = QStringLiteral("system");
    for (const char* key : {"textProperties", "params", "propertyExt"}) {
        const QJsonObject props = parseNestedJsonObject(msg.value(QLatin1String(key)));
        QVariantList styles;
        for (const QJsonValue& v : props.value("styles").toArray()) {
            const QJsonObject o = v.toObject();
            const int start = o.value("start").toInt(-1);
            const int len = o.value("len").toInt();
            if (start < 0 || len <= 0 || start + len > item.text.size()) continue;
            styles.append(QVariantMap{{"start", start}, {"len", len}, {"st", o.value("st").toString()}});
        }
        if (!styles.isEmpty()) {
            item.extra.insert("styles", styles);
            break;
        }
    }
}

void ZaloClient::parsePhotoContent(MessageParseContext& ctx) const {
    const QString& type = ctx.type;
    const QJsonObject& obj = ctx.obj;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    const QJsonObject photoProps = parseNestedJsonObject(obj.value(QLatin1String("properties")));
    const QJsonObject photoExt = parseNestedJsonObject(photoProps.value(QLatin1String("ext")));
    const QJsonObject jcp = parseNestedJsonObject(obj.value(QLatin1String("jcp")));
    const bool customSticker = photoExt.value(QLatin1String("sSrcStr")).toString().contains(QLatin1String("STICKER"),
                                                                                          Qt::CaseInsensitive)
                               || jcp.value(QLatin1String("pStickerType")).toInt() > 0;
    if (customSticker) {
        item.messageType = QStringLiteral("sticker");
        const QString still = pickString(obj, {"thumb", "thumbUrl", "hd"});
        const QString animated = pickString(obj, {"oriUrl", "hdUrl", "href", "normalUrl", "url"});
        const QJsonObject webp = parseNestedJsonObject(obj.value(QLatin1String("webp")));
        QString animUrl = webp.value(QLatin1String("url")).toString();
        if (animUrl.isEmpty()) animUrl = animated;
        item.mediaUrl = still.isEmpty() ? animUrl : still;
        item.href = animUrl;
        item.extra.insert(QStringLiteral("sticker"),
                          QVariantMap{{QStringLiteral("url"), item.mediaUrl},
                                      {QStringLiteral("animatedUrl"), animUrl}});
        item.text = L("[Sticker]", "[Sticker]");
        label = L("[Sticker]", "[Sticker]");
    } else {
        item.messageType = QStringLiteral("image");
        item.mediaUrl = pickString(obj, {"thumb", "thumbUrl", "hd"});
        item.href = pickString(obj, {"href", "hdUrl", "oriUrl", "normalUrl", "url"});
        if (item.mediaUrl.isEmpty()) item.mediaUrl = item.href;
        if (item.href.isEmpty()) item.href = item.mediaUrl;
        item.text = captionOf(obj);
        storeDeclaredMediaSize(&item, ctx.objParams, "width", "height");
        if (const QString layout = ctx.objParams.value("group_layout_id").toVariant().toString(); !layout.isEmpty() && layout != QLatin1String("0"))
            item.extra.insert(QStringLiteral("groupLayoutId"), layout);
        if (Offline::ZaloOfflineStore::isAnimatedImageHref(type, item.href))
            item.extra.insert("animatedUrl", item.href);
        label = L("[Hình ảnh]", "[Photo]");
    }
}

void ZaloClient::parseFileContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    item.messageType = QStringLiteral("file");
    item.mediaUrl = obj.value("href").toString();
    item.href = item.mediaUrl;
    const QJsonObject& params = objParams;
    QString title = obj.value("title").toString().trimmed();
    QString ext = params.value("fileExt").toString().trimmed();
    while (ext.startsWith('.')) ext.remove(0, 1);
    if (title.isEmpty() || title.compare(QLatin1String("renewMedia"), Qt::CaseInsensitive) == 0) {
        const QString urlFile = QUrl(item.href).fileName();
        if (!urlFile.isEmpty() && urlFile.compare(QLatin1String("renewMedia"), Qt::CaseInsensitive) != 0) {
            title = urlFile;
        } else {
            title = QStringLiteral("attachment-%1").arg(item.id.isEmpty() ? QString::number(item.ts) : item.id);
        }
    }
    if (!ext.isEmpty() && !title.endsWith(QLatin1Char('.') + ext, Qt::CaseInsensitive)) {
        title += QLatin1Char('.') + ext;
    }
    item.text = title;
    item.fileSize = params.value("fileSize").toVariant().toLongLong();
    label = L("[Tệp] ", "[File] ") + item.text;
}

void ZaloClient::parseStickerContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    item.messageType = QStringLiteral("sticker");
    QVariantMap info = m_stickerStore->info(idOf(obj.value("id")));
    if (info.isEmpty()) {
        // Custom stickers sent through photo_url have no catalog id.
        const QString still = pickString(obj, {"thumb", "thumbUrl", "hd", "normalUrl", "oriUrl"});
        const QJsonObject webp = parseNestedJsonObject(obj.value(QLatin1String("webp")));
        QString animated = webp.value(QLatin1String("url")).toString();
        if (animated.isEmpty()) animated = pickString(obj, {"oriUrl", "hdUrl", "href", "url"});
        if (!still.isEmpty() || !animated.isEmpty()) {
            info = QVariantMap{{QStringLiteral("url"), still.isEmpty() ? animated : still},
                               {QStringLiteral("animatedUrl"), animated}};
        }
    }
    if (!info.isEmpty()) {
        item.mediaUrl = info.value("url").toString();
        item.extra.insert("sticker", info);
    }
    label = L("[Sticker]", "[Sticker]");
}

void ZaloClient::parseVoiceContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    const QJsonObject& params = objParams;
    item.messageType = QStringLiteral("voice");
    item.href = params.value("m4a").toString();
    if (item.href.isEmpty()) item.href = obj.value("href").toString();
    item.fileSize = params.value("fileSize").toVariant().toLongLong();
    item.extra = {{"durationMs", params.value("duration").toVariant().toLongLong()}};
    item.text = L("Tin nhắn thoại", "Voice message");
    label = L("[Tin nhắn thoại]", "[Voice message]");
}

void ZaloClient::parseVideoContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    item.messageType = QStringLiteral("video");
    item.mediaUrl = obj.value("thumb").toString();
    item.href = obj.value("href").toString();
    item.text = captionOf(obj);
    item.fileSize = objParams.value("fileSize").toVariant().toLongLong();
    storeDeclaredMediaSize(&item, objParams, "video_width", "video_height");
    label = L("[Video]", "[Video]");
}

void ZaloClient::parseLocationContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    const QJsonObject& params = objParams;
    auto field = [&](const char* key) {
        const QString v = params.value(QLatin1String(key)).toVariant().toString();
        return v.isEmpty() ? obj.value(QLatin1String(key)).toVariant().toString() : v;
    };
    bool latOk = false, lngOk = false;
    const double lat = field("latitude").toDouble(&latOk);
    const double lng = field("longitude").toDouble(&lngOk);
    const bool hasCoords = latOk && lngOk && qAbs(lat) <= 90 && qAbs(lng) <= 180 && !(lat == 0 && lng == 0);
    const QString coords = hasCoords ? QStringLiteral("%1, %2").arg(lat, 0, 'f', 6).arg(lng, 0, 'f', 6) : QString();
    const QString title = field("title");
    const QString thumb = field("thumb");
    item.messageType = QStringLiteral("location");
    item.text = !title.isEmpty() ? title : L("Vị trí được chia sẻ", "Shared location");
    if (!thumb.isEmpty()) item.mediaUrl = thumb;
    if (hasCoords) {
        item.href = apiUrl("url.maps").arg(lat, 0, 'f', 6).arg(lng, 0, 'f', 6);
    } else {
        const QString rawHref = field("href");
        if (!rawHref.isEmpty()) item.href = rawHref;
    }
    item.extra = {{"desc", field("description")},
                  {"coords", coords},
                  {"lat", hasCoords ? lat : 0.0},
                  {"lng", hasCoords ? lng : 0.0},
                  {"hasCoords", hasCoords}};
    label = L("[Vị trí] ", "[Location] ") + item.text;
}

void ZaloClient::parseEcardContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    item.messageType = QStringLiteral("ecard");
    const QJsonObject& params = objParams;
    const QString ecardType = obj.value("type").toVariant().toString();
    QVariantList stickers;
    const QJsonArray actions = params.value("actions").toArray();
    if (!actions.isEmpty()) {
        const QJsonObject data = parseNestedJsonObject(actions.first().toObject().value(QLatin1String("data")));
        for (const QJsonValue& v : data.value("stickerList").toArray()) {
            const QJsonObject s = v.toObject();
            const QString sid = idOf(s.value("id"));
            if (sid.isEmpty()) continue;
            stickers.append(QVariantMap{{"id", sid},
                                        {"cateId", s.value("catId").toVariant().toLongLong()},
                                        {"type", s.value("type").toInt(7)}});
        }
    }
    const QString title = obj.value("title").toString();
    const QString who = resolvedSenderName(item);
    if (ecardType == QLatin1String("1") && !who.isEmpty()) {
        item.text = L("Hôm nay là sinh nhật của %1", "Today is %1's birthday").arg(who);
    } else {
        item.text = title.isEmpty() ? L("Thiệp", "Card") : title;
    }
    const QString desc = obj.value("description").toString();
    item.extra = {{"ecardType", ecardType},
                  {"desc", ecardType == QLatin1String("1") && !stickers.isEmpty()
                               ? L("Gửi ngay sticker dưới đây thay lời chúc mừng",
                                   "Send one of these stickers as your wishes")
                               : (desc == title ? QString() : desc)},
                  {"thumb", obj.value("thumb").toString()},
                  {"stickers", stickers}};
    label = L("[Thiệp] ", "[Card] ") + item.text;
}

void ZaloClient::parseListActionContent(MessageParseContext& ctx) const {
    const QJsonValue& content = ctx.content;
    const QJsonObject& obj = ctx.obj;
    const bool isGroup = ctx.isGroup;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    if ((content.isArray() ? content.toArray().at(0).toObject() : obj).value("href").toString().isEmpty()) {
        const QJsonObject first = content.isArray() ? content.toArray().at(0).toObject() : obj;
        const QString title = first.value("title").toString();
        const QString desc = first.value("description").toString();
        if (isGroup) {
            item.messageType = QStringLiteral("system");
            item.text = !title.isEmpty() ? title : desc;
        } else {
            item.messageType = QStringLiteral("link");
            item.text = !title.isEmpty() ? title : desc;
            item.mediaUrl = first.value("thumb").toString();
            item.extra = {{"desc", desc == item.text ? QString() : desc}, {"domain", QString()}, {"template", true}};
        }
        if (item.text.isEmpty())
            item.text = L("Tin nhắn chưa hỗ trợ hiển thị trên phiên bản hiện tại", "This message isn't supported in the current version");
        label = item.text;
    } else {
        const QJsonArray cards = content.toArray();
        const QJsonObject first = cards.isEmpty() ? obj : cards.first().toObject();
        const QString title = first.value("title").toString();
        const QString href = first.value("href").toString();
        item.messageType = QStringLiteral("link");
        item.href = href;
        item.mediaUrl = first.value("thumb").toString();
        item.text = title.isEmpty() ? href : title;
        const QString desc = first.value("description").toString();
        item.extra = {{"desc", desc == title ? QString() : desc}, {"domain", QUrl(href).host()}, {"template", true}};
        label = L("[Liên kết] ", "[Link] ") + item.text;
    }
}

void ZaloClient::parseWebcontentContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    const bool isGroup = ctx.isGroup;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    const bool english = m_appLanguage == QLatin1String("en");
    const QString title = displayServerText(localizedServerNotice(obj.value("title").toString(), english));
    const QString href = obj.value("href").toString();
    const QJsonObject& params = objParams;
    const QJsonObject custom = params.value("customMsg").toObject().value("msg").toObject();
    QString localized = custom.value(english ? "en" : "vi").toString();
    if (localized.isEmpty()) localized = custom.value("en").toString();
    if (localized.isEmpty()) localized = custom.value("vi").toString();
    localized = localizedServerNotice(fillHighlights(localized, params.value("customMsg").toObject().value("highLightsV2").toArray()), english);
    const QString templateId = params.value("item").toObject().value("zinstantdata_id").toString();
    const int webType = params.value("type").toVariant().toInt();
    const bool birthday = webType == 11 || templateId == QLatin1String("templateId=14030");
    const bool bankCard = templateId == QLatin1String("templateId=11845")
                          || obj.value("action").toString() == QLatin1String("zinstant.bankcard")
                          || params.value("action").toString() == QLatin1String("zinstant.bankcard");
    if (bankCard) {
        item.messageType = QStringLiteral("bankcard");
        item.text = !localized.isEmpty() ? localized : (!title.isEmpty() ? title : L("Thông tin chuyển khoản", "Bank transfer details"));
        const QJsonObject rootObj{{"obj", obj}, {"params", params}};
        const BankCardFields card = extractBankCardFields(rootObj, item.text);
        const QString dataUrl = params.value("item").toObject().value("data_url").toString(obj.value("data_url").toString());
        QString desc = L("Mở Zalo trên điện thoại để xem chi tiết và chuyển khoản",
                         "Open Zalo on your phone to see the details and transfer");
        if (!card.accountNumber.isEmpty() && !card.accountHolder.isEmpty()) {
            desc = card.accountHolder;
        }
        item.extra = {{"desc", desc},
                      {"binBank", card.binBank},
                      {"bankName", card.bankName},
                      {"accountNumber", card.accountNumber},
                      {"accountHolder", card.accountHolder},
                      {"dataUrl", dataUrl}};
        label = L("[Chuyển khoản] ", "[Bank transfer] ") + item.text;
    } else if (birthday) {
        item.messageType = QStringLiteral("ecard");
        const QString who = resolvedSenderName(item);
        item.text = !localized.isEmpty() ? localized
                  : (!who.isEmpty() ? L("Hôm nay là sinh nhật của %1", "Today is %1's birthday").arg(who)
                                    : title);
        item.extra = {{"ecardType", QStringLiteral("1")},
                      {"desc", L("Gửi ngay sticker dưới đây thay lời chúc mừng", "Send one of these stickers as your wishes")},
                      {"thumb", QString()},
                      {"stickers", QVariantList{}},
                      {"suggestStickers", true}};
        label = L("[Sinh nhật] ", "[Birthday] ") + item.text;
    } else if (!localized.isEmpty() && !isGroup && webType != 9
               && !isFriendSystemNoticeText(localized)
               && params.value("customMsg").toObject().value("highLightsV2").toArray().isEmpty()
               && templateId != QLatin1String("templateId=11366") && templateId != QLatin1String("templateId=10709")
               && templateId != QLatin1String("templateId=10667")) {
        const QString body = localized.trimmed();
        const qsizetype cut = body.indexOf(QLatin1Char('\n'));
        item.messageType = QStringLiteral("link");
        item.text = cut > 0 ? body.left(cut).trimmed() : body;
        item.mediaUrl = obj.value("thumb").toString();
        QString buttonLabel = params.value("actionTitle").toString();
        QString buttonUrl = href;
        for (const QJsonValue& a : params.value("actions").toArray()) {
            const QJsonObject act = a.toObject();
            const QString at = act.value("actionTitle").toString(act.value("title").toString());
            const QString au = act.value("actionUrl").toString(act.value("href").toString());
            if (!at.isEmpty()) { buttonLabel = at; if (!au.isEmpty()) buttonUrl = au; break; }
        }
        if (buttonUrl.isEmpty() && !href.isEmpty()) buttonUrl = href;
        item.href = buttonUrl;
        item.extra = {{"desc", cut > 0 ? body.mid(cut + 1).trimmed() : QString()},
                      {"domain", buttonUrl.isEmpty() ? QString() : QUrl(buttonUrl).host()},
                      {"actionLabel", buttonLabel},
                      {"template", true}};
        label = item.text;
    } else if (!localized.isEmpty()) {
        item.messageType = QStringLiteral("system");
        item.text = localized;
        for (const QJsonValue& a : params.value("actions").toArray()) {
            const QJsonObject act = a.toObject();
            if (act.value("actionType").toString() != QLatin1String("action.open.calendar.event")) continue;
            const QJsonObject data = parseNestedJsonObject(act.value(QLatin1String("actionData")));
            const QString eventId = idOf(data.value("eventId"));
            if (!eventId.isEmpty()) item.extra.insert("reminderEventId", eventId);
        }
        label = item.text;
    } else if (!href.isEmpty()) {
        item.messageType = QStringLiteral("link");
        item.href = href;
        item.mediaUrl = obj.value("thumb").toString();
        item.text = title.isEmpty() ? L("Nội dung web của Zalo", "Zalo web content") : title;
        const QString desc = obj.value("description").toString();
        item.extra = {{"desc", desc == title ? QString() : desc}, {"domain", QUrl(href).host()}, {"template", true}};
        label = L("[Liên kết] ", "[Link] ") + item.text;
    } else if (!isGroup && webType != 6 && webType != 16 && webType != 19 && !isFriendSystemNoticeText(title)) {
        item.messageType = QStringLiteral("link");
        item.mediaUrl = obj.value("thumb").toString();
        const QString desc = webType == 34 && !title.isEmpty() ? title : obj.value("description").toString();
        item.text = webType == 34 ? L("Zalo gửi thông báo về an toàn tài khoản của bạn", "Zalo sent an account safety notice")
                  : !title.isEmpty() ? title
                  : (!desc.isEmpty() ? desc
                                     : L("Tin nhắn chưa hỗ trợ hiển thị trên phiên bản hiện tại",
                                         "This message isn't supported in the current version"));
        item.extra = {{"desc", desc == item.text ? QString() : desc}, {"domain", QString()}, {"template", true}};
        label = item.text;
    } else {
        item.messageType = QStringLiteral("system");
        if (webType == 6) {
            item.text = title.contains(QLatin1String("created"), Qt::CaseInsensitive)
                            ? L("Bạn vừa tạo nhóm", "You just created the group")
                            : L("Bạn đã trở thành thành viên của nhóm", "You became a member of the group");
        } else if (webType == 19) {
            item.text = L("Bạn được bổ nhiệm làm trưởng nhóm", "You were appointed as the group owner");
        } else if (webType == 34) {
            item.text = L("Zalo gửi thông báo về an toàn tài khoản của bạn", "Zalo sent an account safety notice");
        } else if (!title.isEmpty()) {
            item.text = localizedServerNotice(title, m_appLanguage == QLatin1String("en"));
        } else {
            item.text = L("Tin nhắn chưa hỗ trợ hiển thị trên phiên bản hiện tại",
                          "This message isn't supported in the current version");
        }
        label = item.text;
    }
}

void ZaloClient::parseTodoContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    const QJsonValue rawMessage = obj.value("message");
    QString msg = rawMessage.isString() ? rawMessage.toString() : rawMessage.toObject().value("message").toString();
    if (msg.isEmpty()) msg = obj.value("title").toString();
    if (msg.isEmpty()) msg = obj.value("description").toString();
    item.messageType = QStringLiteral("system");
    item.text = msg.isEmpty() ? L("Nhắc nhở", "Reminder") : msg;
    const QJsonObject& params = objParams;
    const QString topicId = idOf(params.value("topicId").isUndefined() ? params.value("id") : params.value("topicId"));
    if (!topicId.isEmpty()) item.extra.insert("reminderEventId", topicId);
    label = item.text;
}

void ZaloClient::parseRecommendedContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    const QString action = obj.value("action").toString();
    if (action == QLatin1String("recommened.misscall")) {
        callLogItem(obj, true, &item, &label);
    } else if (action == QLatin1String("recommened.calltime") || action == QLatin1String("recommened.calling")
               || action == QLatin1String("recommened.receivecall")) {
        callLogItem(obj, false, &item, &label);
    } else if (action == QLatin1String("recommened.user") || action == QLatin1String("recommened.vip")) {
        item.messageType = QStringLiteral("card");
        item.text = obj.value("title").toString();
        item.mediaUrl = obj.value("thumb").toString();
        const QJsonObject desc = parseNestedJsonObject(obj.value(QLatin1String("description")));
        const QJsonValue params = obj.value("params");
        QString uid = params.isString() ? params.toString() : idOf(params);
        if (uid.startsWith('{')) uid = idOf(objParams.value("uid"));
        item.href = obj.value("href").toString();
        item.extra = {{"uid", uid}, {"phone", desc.value("phone").toVariant().toString()},
                      {"qrCodeUrl", desc.value("qrCodeUrl").toString()},
                      {"official", obj.value("action").toString() == QLatin1String("recommened.vip")}};
        if (item.text.isEmpty()) item.text = L("Danh thiếp", "Contact card");
        label = L("[Danh thiếp] ", "[Contact card] ") + item.text;
    } else if (isGroupCallStartTitle(obj.value("title").toString())) {
        applyGroupCallCard(item, label, false, m_appLanguage == QLatin1String("en"));
    } else {
        const bool english = m_appLanguage == QLatin1String("en");
        const QString title = displayServerText(localizedServerNotice(obj.value("title").toString(), english));
        const QString href = linkHrefOf(obj, objParams);
        const QString mediaTitle = objParams.value("mediaTitle").toString().trimmed();
        const QString src = objParams.value("src").toString().trimmed();
        item.messageType = QStringLiteral("link");
        item.href = href;
        item.mediaUrl = obj.value("thumb").toString();
        item.text = title.isEmpty() ? (mediaTitle.isEmpty() ? localizedServerNotice(href, english) : mediaTitle) : title;
        const QString cardTitle = mediaTitle.isEmpty() ? item.text : mediaTitle;
        const QString desc = obj.value("description").toString();
        item.extra = {{"desc", desc == cardTitle ? QString() : desc},
                      {"domain", src.isEmpty() || src.contains('/') ? QUrl(href).host() : src},
                      {"template", true}};
        if (cardTitle != item.text) item.extra.insert("linkTitle", cardTitle);
        label = L("[Liên kết] ", "[Link] ") + cardTitle;
    }
}

void ZaloClient::parsePollContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    const QJsonObject& objParams = ctx.objParams;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    const QJsonObject& params = objParams;
    const QString action = obj.value("action").toString();
    item.messageType = QStringLiteral("poll");
    const QString q = obj.value("question").toString(params.value("question").toString());
    item.text = q.isEmpty() ? L("Cuộc bình chọn", "Poll") : q;
    label = L("[Bình chọn] ", "[Poll] ") + item.text;
    qint64 pollId = obj.value("poll_id").toVariant().toLongLong();
    if (pollId <= 0) pollId = params.value("pollId").toVariant().toLongLong();
    if (pollId <= 0) pollId = params.value("poll_id").toVariant().toLongLong();
    item.pollData = QVariantMap{{"poll_id", pollId}, {"question", item.text}, {"loaded", false}};
    const bool created = action.isEmpty() || action == QLatin1String("create");
    const QJsonObject templates = params.value("msg").toObject();
    QString vi = templates.value("vi").toString();
    QString en = templates.value("en").toString();
    if (vi.isEmpty()) vi = en;
    if (en.isEmpty()) en = vi;
    const bool anonymousActor = params.value("isAnonymous").toBool() && !vi.contains(QStringLiteral("%1$s"))
                                && !en.contains(QStringLiteral("%1$s"));
    QString viText = pollTemplateText(vi);
    QString enText = pollTemplateText(en);
    viText.remove(QStringLiteral("Có thành viên"));
    enText.remove(QStringLiteral("A member"));
    if (viText.trimmed().isEmpty()) viText = created ? QStringLiteral("tạo cuộc bình chọn mới") : QStringLiteral("cập nhật cuộc bình chọn");
    if (enText.trimmed().isEmpty()) enText = created ? QStringLiteral("created a new poll") : QStringLiteral("updated the poll");
    item.extra.insert(QStringLiteral("pollTextVi"), viText.simplified());
    item.extra.insert(QStringLiteral("pollTextEn"), enText.simplified());
    item.extra.insert(QStringLiteral("pollAnonActor"), anonymousActor);
    if (!created) item.extra.insert(QStringLiteral("pollEvent"), action);
}

void ZaloClient::parseContactContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    item.messageType = QStringLiteral("card");
    const QString uid = idOf(obj.value("contactUid"));
    QString cName = obj.value("contactName").toString();
    if (cName.isEmpty()) cName = displayNameOf(uid);
    item.text = cName.isEmpty() ? L("Danh thiếp", "Contact card") : cName;
    item.mediaUrl = m_users.value(uid).avatar;
    item.extra = {{"uid", uid}, {"phone", obj.value("phone").toVariant().toString()},
                  {"qrCodeUrl", obj.value("qrCodeUrl").toString()}};
    label = L("[Danh thiếp] ", "[Contact Card] ") + item.text;
}

void ZaloClient::parseFallbackContent(MessageParseContext& ctx) const {
    const QJsonObject& obj = ctx.obj;
    Models::MessageItem& item = ctx.item;
    QString& label = ctx.label;
    const bool english = m_appLanguage == QLatin1String("en");
    item.text = displayServerText(localizedServerNotice(obj.value("title").toString(), english));
    if (item.text.isEmpty()) item.text = displayServerText(localizedServerNotice(obj.value("description").toString(), english));
    if (item.text.isEmpty())
        item.text = L("[Tin nhắn chưa hỗ trợ ở phiên bản hiện tại]", "[Message not supported in this version]");
    label = item.text;
}

void ZaloClient::applyPinNotice(Models::MessageItem& item, QString& label) const {
    // Pin/unpin notices ("<name> pinned a message") arrive as webcontent or
    // plain text in the server's language; normalize them to a translated
    // system notice so they render small and centred like other notices.
    if (item.messageType == QLatin1String("text") || item.messageType == QLatin1String("system")
        || item.messageType == QLatin1String("link")) {
        static const QRegularExpression pinNoticeRe(
            QString::fromUtf8(R"(^(?:(.+?)\s+)?(?:đã ghim\s+(?:một\s+|1\s+)?tin nhắn|pinned\s+(?:a\s+|1\s+)?message)\.?$)"),
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression unpinNoticeRe(
            QString::fromUtf8(R"(^(?:(.+?)\s+)?(?:đã bỏ ghim\s+(?:một\s+|1\s+)?tin nhắn|unpinned\s+(?:a\s+|1\s+)?message)\.?$)"),
            QRegularExpression::CaseInsensitiveOption);
        const QString body = item.text.trimmed();
        // Cheap guard first: the regexes run per incoming text/link message,
        // so bulk history import must not pay for them on ordinary messages.
        const bool maybePinNotice = body.contains(QStringLiteral("ghim"), Qt::CaseInsensitive)
            || body.contains(QStringLiteral("pinned"), Qt::CaseInsensitive);
        const QRegularExpressionMatch pinMatch = maybePinNotice ? pinNoticeRe.match(body) : QRegularExpressionMatch();
        const QRegularExpressionMatch unpinMatch = maybePinNotice ? unpinNoticeRe.match(body) : QRegularExpressionMatch();
        if (pinMatch.hasMatch() || unpinMatch.hasMatch()) {
            const bool pinned = pinMatch.hasMatch();
            const QString actor = (pinned ? pinMatch : unpinMatch).captured(1).trimmed();
            item.messageType = QStringLiteral("system");
            item.mediaUrl.clear();
            item.href.clear();
            item.text = actor.isEmpty()
                ? (pinned ? L("Đã ghim tin nhắn", "Pinned a message") : L("Đã bỏ ghim tin nhắn", "Unpinned a message"))
                : (pinned ? L("%1 đã ghim một tin nhắn", "%1 pinned a message").arg(actor)
                          : L("%1 đã bỏ ghim tin nhắn", "%1 unpinned a message").arg(actor));
            label = item.text;
        }
    }
}

void ZaloClient::applyUndoOverride(const QString& type, Models::MessageItem& item, QString& label) const {
    if (type == QLatin1String("chat.undo") || type == QLatin1String("chat.delete.everyone")) {
        item.isRecalled = true;
        item.messageType = QStringLiteral("text");
        item.mediaUrl.clear();
        item.href.clear();
        item.extra.clear();
        item.extra.insert(QStringLiteral("recall"), type == QLatin1String("chat.undo") ? QStringLiteral("undo") : QStringLiteral("delete"));
        item.text = type == QLatin1String("chat.undo") ? L("Tin nhắn đã thu hồi", "Message recalled")
                                                       : L("Tin nhắn đã bị xóa", "Message deleted");
        label = item.text;
    }
}

void ZaloClient::finishMessageItem(const QJsonObject& msg, const QString& type, QString* threadId, QString* preview,
                                   Models::MessageItem& item, QString label) const {
    applyPinNotice(item, label);
    applyUndoOverride(type, item, label);
    for (const QJsonValue& v : msg.value("mentions").toArray()) {
        const QJsonObject m = v.toObject();
        Models::MessageMention mention;
        mention.uid = idOf(m.value("uid"));
        mention.pos = m.value("pos").toInt(-1);
        mention.len = m.value("len").toInt();
        if (mention.pos >= 0 && mention.len > 0 && mention.pos + mention.len <= item.text.size()) {
            item.mentions.append(mention);
        }
    }

    if (preview) {
        *preview = Models::leftWhole(label.simplified(), 200);
    }
    if (const qint64 expireOn = Offline::ZaloOfflineStore::expiryOf(msg, item.ts); expireOn > 0) {
        item.extra.insert(QStringLiteral("expireOn"), expireOn);
        item.expireOn = expireOn;
    } else if (item.extra.contains(QStringLiteral("expireOn"))) {
        item.expireOn = item.extra.value(QStringLiteral("expireOn")).toLongLong();
    }

    const QJsonObject decorLog = parseNestedJsonObject(msg.value(QLatin1String("decorLog")));
    const QJsonObject ref = parseNestedJsonObject(msg.value(QLatin1String("reference")));
    item.isForwarded = decorLog.contains(QLatin1String("fw")) || ref.contains(QLatin1String("fw"))
        || msg.contains(QLatin1String("forwardRefLog")) || msg.value(QLatin1String("isForward")).toBool();

    item.isE2EE = msg.value(QLatin1String("e2eeStatus")).toInt() > 0 || msg.value(QLatin1String("e2ee")).toBool()
        || msg.contains(QLatin1String("e2eeExt")) || msg.value(QLatin1String("msgType")).toString() == QLatin1String("chat.e2ee.replace")
        || (msg.contains(QLatin1String("params")) && msg.value(QLatin1String("params")).toString().contains(QLatin1String("e2ee")));
    if (item.isE2EE && (item.messageType.isEmpty() || item.messageType == QLatin1String("text"))
        && (item.text.trimmed().isEmpty() || Models::isEncryptedPayload(item.text))) {
        item.text = L("Tin nhắn này được mã hóa đầu cuối nên chưa hiển thị được trên Sen.",
                      "This message is end-to-end encrypted, so Sen can't show it yet.");
        label = item.text;
    }

    const QString snapshotReaction = parseReactionSnapshot(msg);
    if (!snapshotReaction.isEmpty()) item.reaction = snapshotReaction;

    const QJsonArray seenUids = msg.value(QLatin1String("seenUids")).toArray();
    QSet<QString> seenHave(item.seenUids.cbegin(), item.seenUids.cend());
    for (const QJsonValue& v : seenUids) {
        const QString u = idOf(v);
        if (!u.isEmpty() && u != QLatin1String("0") && !seenHave.contains(u)) {
            seenHave.insert(u);
            item.seenUids.append(u);
        }
    }
    if (!item.seenUids.isEmpty() && item.isMine && item.status.isEmpty()) item.status = QStringLiteral("seen");

    if (!item.isMine) UrlPolicy::sanitizeRemoteReferences(&item.mediaUrl, &item.href, &item.extra);

    if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG")
        && (!item.mediaUrl.isEmpty() || !item.href.isEmpty()
            || item.messageType == QLatin1String("image") || item.messageType == QLatin1String("video")
            || item.messageType == QLatin1String("file"))) {
        fprintf(stderr, "[attach] parse conv=%s msgId=%s cliMsgId=%s type=%s mediaUrl=%s href=%s\n",
                qPrintable(*threadId), qPrintable(item.id), qPrintable(item.cliMsgId),
                qPrintable(item.messageType), qPrintable(stripUrlQueryForDebug(item.mediaUrl)),
                qPrintable(stripUrlQueryForDebug(item.href)));
    }
}

void ZaloClient::handleIncomingMessages(const QJsonArray& messages, bool isGroup, bool isOld) {
    if (isOld) setSyncing(false);
    if (!isOld && m_readPointSyncTimer && m_readPointSyncTimer->isActive()) {
        const qint64 untilDeadline = kReadPointMaxWaitMs - m_readPointSyncFirstAsk.elapsed();
        if (untilDeadline > 0)
            m_readPointSyncTimer->start(static_cast<int>(qMin<qint64>(m_readPointSyncTimer->interval(), untilDeadline)));
    }
    m_conversationModel->beginBatch();
    struct BatchGuard {
        Models::ConversationModel* model;
        ~BatchGuard() { model->endBatch(); }
    } batchGuard{m_conversationModel};
    QHash<QString, QVector<Models::MessageItem>> byThread;
    QHash<QString, QJsonObject> batchRaws;
    QHash<QString, QVector<QPair<Models::MessageItem, QJsonObject>>> coldThreads;
    QJsonArray receiptCandidates;
    struct RecallEntry {
        QString thread;
        QString placeholder;
        QString actor;
        QString kind;
    };
    QHash<QString, RecallEntry> recalls;
    struct PendingNotice {
        QString title;
        QString body;
        QString msgId;
    };
    QHash<QString, PendingNotice> pendingNotices;
    bool pendingSound = false;
    if (m_offlineStore) m_offlineStore->beginBatch();
    for (const QJsonValue& v : messages) {
        const QJsonObject msg = v.toObject();
        const QString target = undoTargetOf(msg);
        if (target.isEmpty()) continue;
        const QString uidFrom = idOf(msg.value("uidFrom"));
        const bool own = uidFrom == "0" || (!m_myUid.isEmpty() && uidFrom == m_myUid);
        const QString thread = isGroup || own ? idOf(msg.value("idTo")) : uidFrom;
        const bool deleted = msg.value("msgType").toString() == QLatin1String("chat.delete.everyone");
        recalls.insert(target, RecallEntry{thread,
                                           deleted ? L("Tin nhắn đã bị xóa", "Message deleted")
                                                   : L("Tin nhắn đã được thu hồi", "Message recalled"),
                                           own ? m_myUid : uidFrom,
                                           deleted ? QStringLiteral("delete") : QStringLiteral("undo")});
    }

    for (const QJsonValue& v : messages) {
        const QJsonObject msg = v.toObject();
        const QJsonValue content = msg.value("content");

        if (msg.value("msgType").toString() == QLatin1String("chat.delete")) {
            handleRemoteDeletes(content.isArray() ? content.toArray() : QJsonArray{content},
                                idOf(msg.value("uidFrom")), isGroup);
            ++m_ingestDrops[QStringLiteral("remote_delete")];
            continue;
        }

        if (!undoTargetOf(msg).isEmpty()) {
            ++m_ingestDrops[QStringLiteral("undo_target")];
            continue;
        }

        QString threadId;
        QString preview;
        Models::MessageItem item = toMessageItem(msg, isGroup, &threadId, &preview);
        if (threadId.isEmpty() || item.id.isEmpty()) {
            ++m_ingestDrops[QStringLiteral("no_thread_or_id")];
            continue;
        }
        if (!m_phoneImporting && item.ts >= kMinPlausibleEpochMs) item.tsOrigin = Models::TsOrigin::Server;
        if (const auto recall = recalls.constFind(item.id); recall != recalls.cend()
            && !item.senderId.isEmpty() && item.senderId == recall->actor) {
            item.isRecalled = true;
            item.text = recall->placeholder;
            item.extra.insert(QStringLiteral("recall"), recall->kind);
            item.messageType = "text";
            item.mediaUrl.clear();
            item.href.clear();
            preview = recall->placeholder;
            recalls.erase(recall);
        }
        if (const qint64 expireOn = item.extra.value(QStringLiteral("expireOn")).toLongLong();
            expireOn > 0 && expireOn <= QDateTime::currentMSecsSinceEpoch()) {
            if (m_offlineStore) m_offlineStore->deleteMessage(item.id);
            ++m_ingestDrops[QStringLiteral("expired_ttl")];
            continue;
        }
        if (item.messageType == QLatin1String("poll")) {
            const qint64 pollId = item.pollData.value(QStringLiteral("poll_id")).toLongLong();
            if (pollId > 0) {
                m_pollGroups.insert(pollId, threadId);
                if (m_pollDetails.contains(pollId)) item.pollData = pollView(pollId);
                if (item.extra.contains(QStringLiteral("pollEvent")) && !isOld) refreshPoll(pollId, true);
            }
        }
        const bool alreadySeen = m_messageThread.contains(item.id) || m_recentIds.contains(item.id);
        rememberMessageId(item.id);
        if (storeOnlyIngest(isThreadResident(threadId), cacheUsable(), m_phoneImporting)) {
            coldThreads[threadId].append(qMakePair(item, msg));
        } else {
            byThread[threadId].append(item);
            batchRaws.insert(item.id, msg);
            if (!cacheUsable()) m_rawMessages.insert(item.id, msg);
            m_messageThread.insert(item.id, threadId);
            if (item.messageType == "sticker" && !item.extra.contains("sticker")) {
                resolveSticker(threadId, item.id, content.toObject().value("id").toVariant().toLongLong());
            } else if (item.messageType == "bankcard" && item.extra.value("accountNumber").toString().isEmpty()) {
                const QString dataUrl = item.extra.value("dataUrl").toString();
                if (!dataUrl.isEmpty()) resolveZInstantBankCard(threadId, item.id, dataUrl);
            }
        }
        if (!isOld && !item.isMine) {
            const bool wasTyping = m_typingUntil.remove(threadId) > 0;
            m_typingUser.remove(threadId);
            m_conversationModel->setTyping(threadId, false);
            if (wasTyping && threadId == m_currentConvId) emit conversationStatusChanged();
        }

        ensureConversation(threadId, isGroup);
        if (!item.isMine && !item.senderId.isEmpty() && !m_users.contains(item.senderId)) {
            m_pendingUserLookups.insert(item.senderId);
            m_userLookupTimer->start();
        }

        const QString senderDisplay = resolvedSenderName(item);
        const QString prefix = previewPrefixFor(item, isGroup);
        if (item.isMine && item.tsOrigin == Models::TsOrigin::Server && m_conversationModel->lastTsOf(threadId) > item.ts) {
            m_conversationModel->replaceLastTs(
                threadId, m_messageModel->provisionalTsOf(threadId, item.id, item.cliMsgId), item.ts);
        }
        const qint64 prevLastTs = m_conversationModel->lastTsOf(threadId);
        if (isGroup && item.ts >= prevLastTs) {
            if (!item.isMine && item.messageType != QLatin1String("system") && !item.senderId.isEmpty()) {
                m_lastGroupSender.insert(threadId, {item.senderId, item.ts});
            } else {
                m_lastGroupSender.remove(threadId);
            }
        }
        const bool fresh = !isOld && !item.isMine && !alreadySeen;
        if (fresh) receiptCandidates.append(msg);
        const bool quiet = isQuietMessageType(msg.value("msgType").toString())
                           || item.extra.contains(QStringLiteral("pollEvent"));
        bool numericId = false;
        const qulonglong numericMsgId = item.id.toULongLong(&numericId);
        const bool alreadyRead = numericId && numericMsgId > 0 && numericMsgId <= readPointOf(threadId);
        const bool viewing = threadId == m_currentConvId && m_windowViewing;
        const bool unread = fresh && !quiet && !viewing && !alreadyRead;
        if (fresh && viewing && numericId && numericMsgId > 0) {
            advanceReadPoint(threadId, item.id);
        }
        bool hasMention = false;
        if (unread && !m_myUid.isEmpty()) {
            for (const auto& men : item.mentions) {
                if (men.uid == m_myUid || men.uid == QLatin1String("-1")) {
                    hasMention = true;
                    break;
                }
            }
        }
        m_conversationModel->recordMessage(threadId, preview, prefix, item.ts, unread, hasMention);
        if (fresh && quiet) {
        } else if (fresh && !alreadyRead && m_hiddenThreads.contains(threadId)) {
            if (threadId != m_currentConvId && !isThreadMuted(threadId)) markHiddenUnread(item.ts);
        } else if (fresh && !alreadyRead && !isThreadMuted(threadId)) {
            const auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
            const bool focused = app && app->focusWindow();
            const bool callRinging = m_calls
                && (m_calls->phase() == QLatin1String("incoming") || m_calls->phase() == QLatin1String("outgoing"));
            if (threadId != m_currentConvId || !focused) {
                if (m_notifySound && !callRinging) pendingSound = true;
                if (m_notifyNewMessage && !focused) {
                    const QString title = isGroup ? m_groups.value(threadId).name : senderDisplay;
                    const QString body = (isGroup && item.messageType != QLatin1String("system") && !senderDisplay.isEmpty())
                                             ? (senderDisplay + QStringLiteral(": ") + preview)
                                             : preview;
                    pendingNotices.insert(threadId, PendingNotice{title, body, item.id});
                }
            }
        }
    }
    if (pendingSound) m_sound->play("notification", m_selectedNotiSound);
    for (auto it = pendingNotices.cbegin(); it != pendingNotices.cend(); ++it) {
        showMessageNotification(it.key(), it->title, it->body);
        m_notifiedMsgIds.insert(it.key(), it->msgId);
    }

    for (auto it = coldThreads.cbegin(); it != coldThreads.cend(); ++it) {
        if (m_phoneImporting && isThreadResident(it.key())) m_phoneImportedResident.insert(it.key());
        QVector<Models::MessageItem> rows;
        QHash<QString, QJsonObject> raws;
        for (const auto& [item, raw] : it.value()) {
            m_offlineStore->saveMessage(it.key(), item, raw, isGroup);
            rows.append(item);
            raws.insert(item.id, raw);
        }
        m_offlineStore->saveConversation(m_conversationModel->conversation(it.key()));
        // Messages that arrived while the thread was closed used to be saved
        // to disk only and never reached the in-memory model.  Always merge
        // them: mergeMessages keeps per-thread rows even for closed threads.
        mergeCacheRows(it.key(), rows, raws);
    }
    for (auto it = byThread.begin(); it != byThread.end(); ++it) {
        mergeCachedThread(it.key());
        touchResidentThread(it.key());
        m_messageModel->mergeMessages(it.key(), it.value());
        for (const auto& item : it.value()) {
            if (m_offlineStore) m_offlineStore->saveMessage(it.key(), item, batchRaws.value(item.id), isGroup);
            if (hasReactions(item.id)) refreshReactionSummary(it.key(), item.id);
        }
        if (m_offlineStore) {
            m_offlineStore->saveConversation(m_conversationModel->conversation(it.key()));
        }
    }
    QHash<QString, QString> shownSenders;
    QStringList unknownSenders;
    for (auto it = recalls.cbegin(); it != recalls.cend(); ++it) {
        const Models::MessageItem target = m_messageModel->message(it->thread, it.key());
        if (!target.id.isEmpty()) shownSenders.insert(it.key(), target.senderId);
        else unknownSenders.append(it.key());
    }
    QHash<QString, QString> savedSenders;
    if (m_offlineStore && !unknownSenders.isEmpty()) savedSenders = m_offlineStore->savedMessageSenders(unknownSenders);
    for (auto it = recalls.cbegin(); it != recalls.cend(); ++it) {
        const QString& msgId = it.key();
        const QString& thread = it->thread;
        const bool shown = shownSenders.contains(msgId);
        if (!shown && !savedSenders.contains(msgId)) continue;
        const QString rawSender = shown ? shownSenders.value(msgId) : savedSenders.value(msgId);
        const QString sender = rawSender == QLatin1String("0") ? m_myUid : rawSender;
        if (sender.isEmpty() || sender != it->actor) continue;
        m_messageModel->markRecalled(thread, msgId, it->placeholder, it->kind);
        if (m_notifiedMsgIds.value(thread) == msgId) {
            m_notifiedMsgIds.remove(thread);
            m_notifications->close(QStringLiteral("thread:") + thread);
        }
        forgetRecalledContent(msgId);
        if (isThreadResident(thread) && !m_messageModel->message(thread, msgId).id.isEmpty()) persistMessage(thread, msgId);
        else if (m_offlineStore) m_offlineStore->markRecalled(thread, msgId, it->placeholder);
        if (m_offlineStore) m_offlineStore->removeUnreadReactions(msgId);
    }
    if (m_offlineStore) m_offlineStore->endBatch();
    refreshUnreadReactions();
    scheduleExpiry();
    if (!byThread.isEmpty()) evictColdThreads();
    trimMessageCaches();
    sendDeliveredReceipts(receiptCandidates, isGroup);
    if (m_windowViewing && byThread.contains(m_currentConvId)) {
        sendSeenForCurrent();
        emit conversationStatusChanged();
    }
}

void ZaloClient::resetHistoryLoading() {
    if (!m_loadingHistory) return;
    m_loadingHistory = false;
    emit historyLoadingChanged();
}

void ZaloClient::openWelcomeScreen() {
    resetHistoryLoading();
    m_currentConvId.clear();
    m_currentConvName.clear();
    m_currentConvAvatar.clear();
    m_messageModel->loadConversation(QString());
    collectCurrentMentions(QString(), 0);
    emit currentConversationChanged();
}

void ZaloClient::selectConversation(const QString& id, const QString& name, const QString& avatar) {
    if (needsHiddenPin(id)) {
        requestHiddenFlow(QStringLiteral("open"), id, false);
        return;
    }
    if (id != m_currentConvId) resetHistoryLoading();
    m_currentConvId = id;
    if (!id.isEmpty() && id != myCloudId()) m_lastChatId = id;
    const Models::ConversationItem existing = m_conversationModel->conversation(id);
    const Profile known = isGroupThread(id) ? m_groups.value(id) : m_users.value(id);
    m_currentConvName = !name.isEmpty() ? name : (!existing.name.isEmpty() ? existing.name : known.name);
    m_currentConvAvatar = !avatar.isEmpty() ? avatar : (!existing.avatarUrl.isEmpty() ? existing.avatarUrl : known.avatar);
    mergeCachedThread(id);
    touchResidentThread(id);
    evictColdThreads();
    trimMessageCaches();
    m_messageModel->loadConversation(id);
    m_messageModel->setUnreadMarker(id, m_conversationModel->conversation(id).unreadCount);
    collectCurrentMentions(id, m_conversationModel->conversation(id).hasUnreadMention
                                   ? m_conversationModel->conversation(id).unreadCount : 0);
    qulonglong newestRead = 0;
    for (const auto& m : m_messageModel->threadOf(id)) {
        bool ok = false;
        const qulonglong mid = m.id.toULongLong(&ok);
        if (ok && mid > newestRead) newestRead = mid;
    }
    if (newestRead > 0) advanceReadPoint(id, QString::number(newestRead));
    m_conversationModel->clearUnread(id);
    if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(id));
    m_notifications->close(QStringLiteral("thread:") + id);
    if (m_markedUnread.contains(id)) toggleUnreadMark(id);
    m_currentLastOnline = 0;
    emit currentConversationChanged();
    emit conversationStatusChanged();
    emit composerStateChanged();

    if (m_isLoggedIn && !id.isEmpty()) {
        sendSeenForCurrent();
        refreshStrangerRank(id);
        if (!currentConversationIsGroup() && id != myCloudId()) {
            m_apiClient->session()->fetchLastOnline(id, [this, id](bool ok, const QJsonValue& data, const QString&, int) {
                if (!ok || id != m_currentConvId) return;
                const QJsonObject obj = data.toObject();
                if (!obj.value("settings").toObject().value("show_online_status").toBool(true)) {
                    m_hiddenPresenceIds.insert(id);
                    m_presenceKnownIds.remove(id);
                    m_onlineIds.remove(id);
                    m_onlinePlatforms.remove(id);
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
                m_currentLastOnline = ts > 0 && ts < kMinPlausibleEpochMs ? -1 : ts;
                emit conversationStatusChanged();
            });
        }
    }

    fetchInitialConversationHistory(id);
}

void ZaloClient::fetchMessageById(const QString& msgId, const QString& convId) {
    const QString conv = convId.isEmpty() ? m_currentConvId : convId;
    if (!m_isLoggedIn || conv.isEmpty() || msgId.isEmpty()) {
        emit messageFetchFinished(msgId, false);
        return;
    }
    const bool isGroup = isGroupThread(conv);
    const QString id = msgId;
    m_apiClient->session()->fetchMessageById(conv, id, [this, id, conv, isGroup](bool ok, const QJsonValue& data,
                                                                                const QString& err, int code) {
        if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
            fprintf(stderr, "[sync] fetchById ok=%d code=%d err=%s raw=%s\n", ok ? 1 : 0, code,
                    qPrintable(err), qPrintable(QJsonDocument(data.toObject()).toJson(QJsonDocument::Compact).left(800)));
        if (!ok) {
            // Cloud history is unavailable for some sessions (error 604).
            // Fall back to the shorter last-messages / group-history endpoints
            // and look for the requested id there.
            const auto fromFallback = [this, id, conv, isGroup](bool fbOk, const QJsonValue& fbData,
                                                               const QString&, int) {
                if (!fbOk) {
                    emit messageFetchFinished(id, false);
                    return;
                }
                QJsonArray fbMsgs;
                unwrapCloudHistoryPayload(fbData, &fbMsgs);
                if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
                    fprintf(stderr, "[sync] fetchById fallback ok=%d msgs=%d\n", fbOk ? 1 : 0, fbMsgs.size());
                // Merge everything the server gave us — even when the exact
                // target is absent, these are messages missing from local DB.
                handleIncomingMessages(fbMsgs, isGroup, true);
                const bool nowPresent = m_messageModel->rowOfMessage(id) >= 0;
                if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG"))
                    fprintf(stderr, "[sync] fetchById target present after merge=%d\n", nowPresent ? 1 : 0);
                emit messageFetchFinished(id, nowPresent);
            };
            // Empty-thread snapshot works even when per-thread/cold-storage
            // endpoints are rejected; it is how the sidebar gets its previews.
            m_apiClient->session()->fetchLastMessages({}, {}, fromFallback);
            return;
        }
        QJsonArray msgs;
        unwrapCloudHistoryPayload(data, &msgs);
        if (msgs.isEmpty()) {
            emit messageFetchFinished(id, false);
            return;
        }
        handleIncomingMessages(msgs, isGroup, true);
        emit messageFetchFinished(id, true);
    });
}

void ZaloClient::fetchInitialConversationHistory(const QString& id) {
    if (id.isEmpty() || !m_isLoggedIn || m_historyLoaded.contains(id)) return;
    m_historyLoaded.insert(id);
    // Realtime/old messages that arrived while this thread was closed were
    // stored in the offline cache only.  Merge them before any network fetch so
    // a cold start shows messages from other people immediately, not just the
    // ones sent in this session.
    mergeCachedThread(id);
    // Remember how new the cache was before the startup/reconnect sync began:
    // if the first history page does not reach back to it, keep paging until
    // the ranges overlap (see the gap-fill in fetchCloudHistoryPage) or
    // messages received while Sen was closed stay missing between the fetched
    // page and the cache.  Never use the post-preload snapshot as the target.
    m_gapFillPages.remove(id);
    qint64 gapTarget = m_gapFillBaseline.value(id, 0);
    if (gapTarget <= 0 && !m_gapFillBaseline.contains(id) && cacheUsable()) {
        const auto cached = m_offlineStore->loadMessages(id, nullptr, 1);
        if (!cached.isEmpty() && cached.first().ts > 0) gapTarget = cached.first().ts;
    }
    if (gapTarget > 0) {
        m_gapFillTarget.insert(id, gapTarget);
    } else {
        m_gapFillTarget.remove(id);
    }
    const bool isGroup = isGroupThread(id) || m_conversationModel->conversation(id).isGroup;
    const bool isMyCloud = (id == myCloudId());
    if (isGroup || isMyCloud) {
        m_loadingHistory = true;
        emit historyLoadingChanged();
        fetchCloudHistoryPage(id, isGroup, isMyCloud, QString(), false, true, true);
    } else {
        // 1:1 chats used to rely exclusively on the realtime socket.  If it
        // was not connected yet, nothing arrived.  Use the same HTTP cloud
        // history path groups use, then keep the old-message request.
        m_loadingHistory = true;
        emit historyLoadingChanged();
        fetchCloudHistoryPage(id, false, false, QString(), false, true, true);
        if (m_apiClient->session()->isRealtimeConnected()) m_apiClient->session()->requestOldMessages(false);
    }
}

void ZaloClient::fetchCloudHistoryPage(const QString& convId, bool isGroup, bool isMyCloud, const QString& cursor,
                                       bool useOld, bool initialOpen, bool allowOldFollowup) {
    ZaloSession* session = m_apiClient->session();
    const quint64 gen = m_logoutGen;
    QPointer<ZaloClient> guard(this);
    session->fetchCloudHistory(convId, isMyCloud, cursor, 50,
        [guard, this, convId, isGroup, isMyCloud, session, cursor, useOld, initialOpen, allowOldFollowup, gen](
            bool ok, const QJsonValue& data, const QString&, int errorCode) {
            if (!guard) return;
            if (gen != guard->m_logoutGen) {
                guard->m_loadingHistory = false;
                emit guard->historyLoadingChanged();
                return;
            }
            if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG")) {
                const QJsonObject d = data.toObject();
                fprintf(stderr, "[sync] cloud conv=%s group=%d ok=%d code=%d msgs=%d groupMsgs=%d keys=%s\n",
                        qPrintable(convId), isGroup ? 1 : 0, ok ? 1 : 0, errorCode,
                        d.value("msgs").toArray().size(), d.value("groupMsgs").toArray().size(),
                        qPrintable(d.keys().join(QLatin1Char(','))));
            }
            const bool current = convId == m_currentConvId;
            if (!ok) {
                if (m_gapFillTarget.contains(convId)) {
                    recordGapUnresolved(convId);
                    m_gapFillTarget.remove(convId);
                    m_gapFillPages.remove(convId);
                }
                if (errorCode == -69) {
                    m_historyExhausted.insert(convId);
                    if (current) { m_loadingHistory = false; emit historyLoadingChanged(); }
                    return;
                }
                if (initialOpen) m_historyLoaded.remove(convId);
                if (initialOpen) {
                    if (current) { m_loadingHistory = false; emit historyLoadingChanged(); }
                    maybeFallbackToPhoneSync();
                    return;
                }
                m_cloudPageState[convId].cloudFailed = true;
                if (current) { m_loadingHistory = false; emit historyLoadingChanged(); }
                if (!current || loadOlderFromCache(convId)) return;
                if (session->isRealtimeConnected()) {
                    session->requestOldMessages(isGroup, m_messageModel->oldestMessageId(convId));
                }
                maybeFallbackToPhoneSync();
                return;
            }

            QJsonArray msgs;
            const QJsonObject obj = unwrapCloudHistoryPayload(data, &msgs);
            const bool hasMorePresent = obj.contains("hasMore");
            const bool hasMore = obj.value("hasMore").toVariant().toInt() != 0;
            const bool isFiltered = obj.value("isFiltered").toVariant().toInt() != 0;
            const bool isOldPresent = obj.contains("isOld");
            const bool isOld = isOldPresent ? (obj.value("isOld").toVariant().toInt() != 0) : useOld;
            const QString nextCursor = idOf(obj.value("lastMsgId"));
            if (hasMorePresent || isOldPresent || !nextCursor.isEmpty()) {
                CloudPageState& st = m_cloudPageState[convId];
                st.initialized = true;
                st.useOld = isOld;
                if (!nextCursor.isEmpty() && nextCursor != QLatin1String("0")) st.lastMsgId = nextCursor;
            }
            const int before = m_messageModel->threadSize(convId);
            handleIncomingMessages(msgs, isGroup, true);
            const int after = m_messageModel->threadSize(convId);

            const bool exhaustedByMore = hasMorePresent && !hasMore && (!initialOpen || !msgs.isEmpty() || !isOld);
            const bool emptyStop = !initialOpen && msgs.isEmpty() && hasMorePresent
                && (isFiltered || nextCursor.isEmpty() || nextCursor == cursor);
            if (exhaustedByMore || emptyStop) {
                m_historyExhausted.insert(convId);
            }

            // Gap-fill: the first page holds only the newest messages. If it
            // does not reach back to the newest cached message, everything in
            // between (sent while Sen was closed) is still missing — fetch
            // the next older page and repeat until the ranges overlap.
            if (const auto gapIt = m_gapFillTarget.constFind(convId);
                gapIt != m_gapFillTarget.constEnd()) {
                const int pages = ++m_gapFillPages[convId];
                qint64 oldestTs = 0;
                QString oldestId;
                for (const QJsonValue& v : msgs) {
                    const QJsonObject m = v.toObject();
                    const qint64 ts = m.value(QStringLiteral("ts")).toVariant().toLongLong();
                    if (ts > 0 && (oldestTs == 0 || ts < oldestTs)) {
                        oldestTs = ts;
                        oldestId = idOf(m.value(QStringLiteral("msgId")));
                        if (oldestId.isEmpty()) oldestId = idOf(m.value(QStringLiteral("cliMsgId")));
                    }
                }
                if (!oldestId.isEmpty()
                    && shouldContinueGapFill(oldestTs, gapIt.value(), pages, m_gapFillFollowUpsTotal,
                                             m_historyExhausted.contains(convId))) {
                    const bool gapUseOld = m_cloudPageState.value(convId).useOld;
                    ++m_gapFillFollowUpsTotal;
                    QTimer::singleShot(kGapFillDelayMs, this,
                                       [this, convId, isGroup, isMyCloud, oldestId, gapUseOld]() {
                                           if (m_gapFillTarget.contains(convId)) {
                                               fetchCloudHistoryPage(convId, isGroup, isMyCloud, oldestId,
                                                                     gapUseOld, false, false);
                                           }
                                       });
                    return;
                }
                const qint64 targetTs = gapIt.value();
                m_gapFillTarget.remove(convId);
                m_gapFillPages.remove(convId);
                if (msgs.isEmpty()) {
                    // A successful empty page has no oldest message to prove
                    // overlap (oldestTs stays 0), so it must not read as
                    // "gap filled" — unless the cache already ends at the
                    // conversation's latest message and nothing is missing.
                    qint64 cachedNewestTs = targetTs;
                    if (cacheUsable()) {
                        const auto cached = m_offlineStore->loadMessages(convId, nullptr, 1);
                        if (!cached.isEmpty()) cachedNewestTs = qMax(cachedNewestTs, cached.first().ts);
                    }
                    if (m_conversationModel->conversation(convId).lastTs > cachedNewestTs) {
                        recordGapUnresolved(convId);
                    }
                } else if (oldestTs > targetTs && targetTs > 0) {
                    recordGapUnresolved(convId);
                }
            }

            const CloudPageState stAfter = m_cloudPageState.value(convId);
            const bool needInitialOld = initialOpen && msgs.size() < 20 && (stAfter.useOld || msgs.size() <= 1);
            const bool needScrollOld = !initialOpen && !useOld && stAfter.useOld && hasMore && after == before;
            if (allowOldFollowup && !m_historyExhausted.contains(convId) && (needInitialOld || needScrollOld)) {
                const QString nextOldCursor = (!stAfter.lastMsgId.isEmpty() && stAfter.lastMsgId != QLatin1String("0"))
                    ? stAfter.lastMsgId
                    : m_messageModel->oldestMessageId(convId);
                fetchCloudHistoryPage(convId, isGroup, isMyCloud, nextOldCursor, true, false, false);
                return;
            }

            if (current) { m_loadingHistory = false; emit historyLoadingChanged(); }
        },
        useOld);
}

void ZaloClient::loadOlderMessages() {
    if (m_currentConvId.isEmpty() || m_loadingHistory) return;
    const QString convId = m_currentConvId;
    mergeCachedThread(convId);
    const bool isGroup = currentConversationIsGroup();
    const bool isMyCloud = convId == myCloudId();
    const CloudPageState st = m_cloudPageState.value(convId);
    if (!m_isLoggedIn || st.initialized || st.cloudFailed) {
        if (loadOlderFromCache(convId)) return;
    }
    if (!m_isLoggedIn) return;
    ZaloSession* session = m_apiClient->session();
    if (st.cloudFailed) {
        if (session->isRealtimeConnected()) session->requestOldMessages(isGroup, m_messageModel->oldestMessageId(convId));
        maybeFallbackToPhoneSync();
        return;
    }
    if (m_historyExhausted.contains(convId)) return;
    const QString cursor = (!st.lastMsgId.isEmpty() && st.lastMsgId != QLatin1String("0"))
        ? st.lastMsgId
        : m_messageModel->oldestMessageId(convId);
    const bool useOld = st.initialized ? st.useOld : true;
    m_loadingHistory = true;
    emit historyLoadingChanged();
    fetchCloudHistoryPage(convId, isGroup, isMyCloud, cursor, useOld, false, !useOld);
}

void ZaloClient::sendMessage(const QString& text) {
    sendMessageWithMentions(text, {});
}

void ZaloClient::sendMessageWithMentions(const QString& text, const QVariantList& mentionList) {
    sendCurrentChat(text, mentionList, {}, false);
}

void ZaloClient::sendComposedMessage(const QString& text, const QVariantList& mentionList, const QVariantList& styleList) {
    sendCurrentChat(text, mentionList, styleList, true);
}

void ZaloClient::sendCurrentChat(const QString& text, const QVariantList& mentionList,
                                 const QVariantList& styleList, bool clearDraft) {
    const QString cleanText = text.trimmed();
    if (cleanText.isEmpty() || m_currentConvId.isEmpty()) return;
    const int lead = leadingSpaces(text);
    const QJsonArray mentions = composerMentions(mentionList, lead, cleanText.size());
    QVector<Models::MessageMention> localMentions;
    for (const QJsonValue& v : mentions) {
        const QJsonObject o = v.toObject();
        Models::MessageMention mention;
        mention.uid = o.value("uid").toString();
        mention.pos = o.value("pos").toInt();
        mention.len = o.value("len").toInt();
        localMentions.append(mention);
    }

    QJsonArray styles;
    for (const QVariant& v : styleList) {
        const QVariantMap m = v.toMap();
        const QString st = m.value("st").toString();
        int start = m.value("start").toInt() - lead;
        int end = start + m.value("len").toInt();
        start = qMax(0, start);
        end = qMin(end, int(cleanText.size()));
        if (!Models::RichComposer::isKnownStyle(st) || end <= start) continue;
        styles.append(QJsonObject{{"start", start}, {"len", end - start}, {"st", st}});
    }
    revalidateReplyTarget();
    const QJsonObject quoted = m_replyTarget.isEmpty() ? QJsonObject()
                                                       : rawMessage(m_replyTarget.value("id").toString());
    const QString convId = m_currentConvId;
    sendTextTo(convId, currentConversationIsGroup(), cleanText, localMentions, mentions, quoted, styles);
    if (clearDraft) setDraft(convId, QString());
}

Models::MessageItem ZaloClient::newLocalOutgoingItem(const QString& convId, qint64 now) {
    Models::MessageItem local;
    local.id = QStringLiteral("local-%1-%2").arg(now).arg(++m_localSeq);
    m_lastClientId = qMax(now, m_lastClientId + 1);
    local.cliMsgId = QString::number(m_lastClientId);
    local.ts = qMax(now, qMax(m_messageModel->latestTimestamp(convId), m_conversationModel->lastTsOf(convId)) + 1);
    local.tsOrigin = Models::TsOrigin::Provisional;
    local.timeStr = QDateTime::fromMSecsSinceEpoch(local.ts).toString("HH:mm");
    local.isMine = true;
    local.senderId = m_myUid;
    local.senderName = m_userName;
    local.status = QStringLiteral("sending");
    return local;
}

void ZaloClient::sendTextTo(const QString& convId, bool isGroup, const QString& cleanText,
                            const QVector<Models::MessageMention>& localMentions, const QJsonArray& mentions,
                            const QJsonObject& quoted, const QJsonArray& styles) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Models::MessageItem local = newLocalOutgoingItem(convId, now);
    local.text = cleanText;
    local.senderAvatar = m_userAvatar;
    if (isGroup) local.mentions = localMentions;
    if (!styles.isEmpty()) local.extra.insert("styles", styles.toVariantList());
    if (m_composerUrgency > 0) {
        local.extra.insert(QStringLiteral("urgency"), m_composerUrgency);
        m_pendingUrgency.insert(local.cliMsgId, m_composerUrgency);
        setComposerUrgency(0);
    }
    if (!quoted.isEmpty()) {
        local.quoteMsgId = m_replyTarget.value("id").toString();
        local.quoteSender = m_replyTarget.value("senderName").toString();
        local.quoteText = m_replyTarget.value("text").toString();
    }
    m_messageModel->mergeMessages(convId, {local});
    m_conversationModel->recordMessage(convId, cleanText, L("Bạn: ", "You: "), local.ts, false);
    if (convId == m_currentConvId) m_messageModel->clearUnreadMarker();
    if (!quoted.isEmpty()) {
        const QString repliedId = m_replyTarget.value(QStringLiteral("id")).toString();
        clearReplyTarget();
        removeReplyLater(repliedId);
    }
    emit messageSent(cleanText);

    if (!m_isLoggedIn) {
        m_messageModel->setStatus(convId, local.id, QStringLiteral("failed"));
        if (m_isOfflineMode) {
            emit notice(L("Đang ngoại tuyến nên chưa gửi được tin nhắn. Hãy gửi lại khi đã kết nối.",
                          "You're offline, so the message wasn't sent. Send it again once connected."));
        }
        return;
    }
    sendTextNow(convId, isGroup, cleanText, isGroup ? mentions : QJsonArray(), quoted, local.id, local.cliMsgId, styles);
}

void ZaloClient::sendTextNow(const QString& convId, bool isGroup, const QString& text, const QJsonArray& mentions,
                             const QJsonObject& quoted, const QString& localId, const QString& cliMsgId,
                             const QJsonArray& styles) {
    // Normal Zalo does not convert typed emoticons, so send real emoji glyphs
    // on the wire while the local bubble keeps the typed shortcode.
    const QString wireText = m_convertEmoticons ? Models::MessageModel::convertForSending(text) : text;
    auto done = [this, convId, localId, text](bool ok, const QJsonValue& data, const QString& error, int code) {
        if (ok) {
            const QString serverId = idOf(data.toObject().value("msgId"));
            m_messageModel->setStatus(convId, localId, QStringLiteral("sent"));
            if (!serverId.isEmpty()) m_messageModel->confirmMessage(convId, localId, serverId);
        } else {
            m_messageModel->setStatus(convId, localId, QStringLiteral("failed"));
            if (code == 164 && isGroupThread(convId)) {
                markThreadReadOnly(convId, QStringLiteral("removed"), QDateTime::currentMSecsSinceEpoch());
                return;
            }
            emit notice(L("Không gửi được tin nhắn (%1): ", "Message not sent (%1): ").arg(friendlyError(error, code))
                        + Models::leftWhole(text, 40));
        }
    };
    ZaloSession* session = m_apiClient->session();
    const qint64 ttl = m_autoDeleteTtl.value(convId, 0);
    const int urgency = m_pendingUrgency.take(cliMsgId);
    if (!quoted.isEmpty()) {
        session->setNextUrgency(urgency);
        session->sendQuote(convId, isGroup, wireText, quoted, done, cliMsgId, styles, mentions, ttl);
        return;
    }
    if (!mentions.isEmpty()) {
        session->setNextUrgency(urgency);
        session->sendMention(convId, wireText, mentions, done, cliMsgId, styles, ttl);
        return;
    }
    static const QRegularExpression urlRe(QStringLiteral(R"(https?://[^\s<>"']+)"));
    const QRegularExpressionMatch url = urlRe.match(wireText);
    if (!url.hasMatch() || !styles.isEmpty() || urgency > 0) {
        session->setNextUrgency(urgency);
        session->sendText(convId, isGroup, wireText, done, cliMsgId, styles, ttl);
        return;
    }
    QString link = url.captured(0);
    while (!link.isEmpty() && QStringLiteral(".,;:!?)]}").contains(link.back())) link.chop(1);
    QPointer<ZaloSession> guard(session);
    session->parseLink(link, [guard, convId, isGroup, wireText, done, cliMsgId, ttl](bool ok, const QJsonValue& data,
                                                                           const QString&, int) {
        if (!guard) return;
        const QJsonObject preview = data.toObject().value("data").toObject();
        if (!ok || preview.value("href").toString().isEmpty()) {
            guard->sendText(convId, isGroup, wireText, done, cliMsgId, QJsonArray(), ttl);
            return;
        }
        guard->sendLink(convId, isGroup, wireText, preview,
            [guard, convId, isGroup, wireText, done, cliMsgId, ttl](bool linkOk, const QJsonValue& linkData,
                                                                 const QString& linkErr, int linkCode) {
                if (linkOk || !guard) {
                    done(linkOk, linkData, linkErr, linkCode);
                    return;
                }
                guard->sendText(convId, isGroup, wireText, done, cliMsgId, QJsonArray(), ttl);
            },
            cliMsgId, ttl);
    });
}

void ZaloClient::setReplyTarget(const QString& msgId) {
    const QVariantMap msg = m_messageModel->getMessageById(msgId);
    if (msg.isEmpty() || rawMessage(msgId).isEmpty()
        || !(msg.value("actions").toInt() & Models::MessageModel::ActionReply)) {
        clearReplyTarget();
        return;
    }
    QString text = msg.value("text").toString();
    if (text.isEmpty()) {
        const QString type = msg.value("messageType").toString();
        text = type == "image" ? L("[Hình ảnh]", "[Photo]") : type == "sticker" ? L("[Sticker]", "[Sticker]")
             : type == "file" ? L("[Tệp]", "[File]") : L("[Tin nhắn]", "[Message]");
    }
    const QString senderId = msg.value("senderId").toString();
    QString sender = msg.value("isMine").toBool() ? L("Bạn", "You") : displayNameOf(senderId);
    if (sender.isEmpty()) sender = msg.value("senderName").toString();
    if (sender.isEmpty() && !currentConversationIsGroup()) sender = m_currentConvName;
    m_replyTarget = {{"id", msgId}, {"senderId", senderId}, {"senderName", sender}, {"text", text}};
    emit replyTargetChanged();
}

void ZaloClient::clearReplyTarget() {
    if (m_replyTarget.isEmpty()) return;
    m_replyTarget.clear();
    emit replyTargetChanged();
}

QString ZaloClient::stepReplyTarget(int direction) {
    QString from = m_replyTarget.value(QStringLiteral("id")).toString();
    for (QString next = m_messageModel->replyStep(from, direction); !next.isEmpty();
         next = m_messageModel->replyStep(from, direction)) {
        setReplyTarget(next);
        if (m_replyTarget.value(QStringLiteral("id")).toString() == next) return next;
        from = next;
    }
    if (direction > 0) clearReplyTarget();
    return m_replyTarget.value(QStringLiteral("id")).toString();
}

void ZaloClient::revalidateReplyTarget() {
    if (m_replyTarget.isEmpty()) return;
    const QString id = m_replyTarget.value(QStringLiteral("id")).toString();
    const QVariantMap msg = m_messageModel->getMessageById(id);
    if (msg.isEmpty() || rawMessage(id).isEmpty() || msg.value("isRecalled").toBool()) clearReplyTarget();
}

void ZaloClient::forgetRecalledContent(const QString& msgId) {
    if (auto raw = m_rawMessages.find(msgId); raw != m_rawMessages.end())
        *raw = Offline::ZaloOfflineStore::recalledRaw(*raw);
    revalidateReplyTarget();
}

bool ZaloClient::isReplyLater(const QString& msgId) const {
    return m_draftAndReplyLaterStore->isReplyLater(msgId);
}

bool ZaloClient::saveReplyLater(const QString& msgId) {
    return m_draftAndReplyLaterStore->saveReplyLater(msgId);
}

bool ZaloClient::removeReplyLater(const QString& msgId) {
    return m_draftAndReplyLaterStore->removeReplyLater(msgId);
}

void ZaloClient::sendAttachment(const QString& type, const QString& name, const QString& url) {
    Q_UNUSED(type);
    Q_UNUSED(name);
    if (url.isEmpty()) {
        emit notice(L("Hãy chọn một tệp để gửi.", "Choose a file to send."));
        return;
    }
    sendFile(url);
}

bool ZaloClient::currentConversationIsGroup() const {
    return !m_currentConvId.isEmpty() &&
           (m_groupIds.contains(m_currentConvId) || m_conversationModel->conversation(m_currentConvId).isGroup);
}

int ZaloClient::currentConversationMemberCount() const {
    return m_groups.value(m_currentConvId).memberCount;
}

bool ZaloClient::currentConversationPinned() const {
    return m_conversationModel->conversation(m_currentConvId).isPinned;
}

bool ZaloClient::currentConversationMuted() const {
    return m_mutedIds.contains(m_currentConvId);
}

QString ZaloClient::myCloudId() const {
    return m_apiClient->session()->send2meId();
}

void ZaloClient::openMyCloud() {
    const QString id = myCloudId();
    if (id.isEmpty()) {
        emit notice(L("My Documents chưa sẵn sàng.", "My Documents isn't available yet."));
        return;
    }
    openConversationWithContact(id, L("My Documents", "My Documents"), m_users.value(id).avatar);
}

void ZaloClient::openMessagesTab() {
    setCurrentNavigationTab(QStringLiteral("messages"));
    const QString cloud = myCloudId();
    if (m_currentConvId.isEmpty() || cloud.isEmpty() || m_currentConvId != cloud) return;
    if (!m_lastChatId.isEmpty() && m_lastChatId != cloud && m_conversationModel->contains(m_lastChatId)) {
        selectConversation(m_lastChatId, QString(), QString());
    } else {
        openWelcomeScreen();
    }
}

QVariantList ZaloClient::cloudSharedItems(const QString& kind) const {
    const QString cloudId = myCloudId();
    if (cloudId.isEmpty() || !m_isLoggedIn) {
        return {};
    }

    auto tagList = [](QVariantList list, const QString& type) {
        for (auto& item : list) {
            QVariantMap m = item.toMap();
            m[QStringLiteral("itemType")] = type;
            if (m.value(QStringLiteral("title")).toString().isEmpty()) {
                m[QStringLiteral("title")] = (type == QLatin1String("media"))
                    ? (m.value(QStringLiteral("isVideo")).toBool() ? QStringLiteral("Video") : QStringLiteral("Hình ảnh"))
                    : (type == QLatin1String("file") ? QStringLiteral("Tập tin") : QStringLiteral("Liên kết"));
            }
            item = m;
        }
        return list;
    };

    if (m_currentConvId == cloudId && m_messageModel) {
        if (kind == QLatin1String("media")) return tagList(m_messageModel->sharedItems(QStringLiteral("media"), 100), QStringLiteral("media"));
        if (kind == QLatin1String("file")) return tagList(m_messageModel->sharedItems(QStringLiteral("file"), 100), QStringLiteral("file"));
        if (kind == QLatin1String("link")) return tagList(m_messageModel->sharedItems(QStringLiteral("link"), 100), QStringLiteral("link"));
        QVariantList all;
        all.append(tagList(m_messageModel->sharedItems(QStringLiteral("media"), 50), QStringLiteral("media")));
        all.append(tagList(m_messageModel->sharedItems(QStringLiteral("file"), 50), QStringLiteral("file")));
        all.append(tagList(m_messageModel->sharedItems(QStringLiteral("link"), 50), QStringLiteral("link")));
        std::sort(all.begin(), all.end(), [](const QVariant& a, const QVariant& b) {
            return a.toMap().value("ts").toLongLong() > b.toMap().value("ts").toLongLong();
        });
        return all;
    }

    if (!m_offlineStore) return {};
    const auto msgs = m_offlineStore->loadMessages(cloudId, nullptr, 300);
    static const QRegularExpression urlRegex(QStringLiteral(R"(https?://[^\s<>"']+)"));

    QVariantList mediaList;
    QVariantList fileList;
    QVariantList linkList;

    for (int i = msgs.size() - 1; i >= 0; --i) {
        const auto& m = msgs.at(i);
        if (m.isRecalled) continue;
        QVariantMap e{
            {QStringLiteral("msgId"), m.id},
            {QStringLiteral("senderName"), resolvedSenderName(m)},
            {QStringLiteral("ts"), m.ts},
            {QStringLiteral("timeStr"), m.timeStr}
        };

        if (m.messageType == QLatin1String("image") || m.messageType == QLatin1String("video")) {
            if (m.mediaUrl.isEmpty()) continue;
            e[QStringLiteral("itemType")] = QStringLiteral("media");
            e[QStringLiteral("thumb")] = m.mediaUrl;
            e[QStringLiteral("url")] = m.href.isEmpty() ? m.mediaUrl : m.href;
            const bool isVid = (m.messageType == QLatin1String("video"));
            e[QStringLiteral("isVideo")] = isVid;
            e[QStringLiteral("title")] = m.text.isEmpty() ? (isVid ? QStringLiteral("Video") : QStringLiteral("Hình ảnh")) : m.text;
            mediaList.append(e);
        } else if (m.messageType == QLatin1String("file")) {
            e[QStringLiteral("itemType")] = QStringLiteral("file");
            e[QStringLiteral("title")] = m.text.isEmpty() ? QStringLiteral("Tập tin") : m.text;
            e[QStringLiteral("url")] = m.href.isEmpty() ? m.mediaUrl : m.href;
            e[QStringLiteral("fileSize")] = m.fileSize;
            fileList.append(e);
        } else if (m.messageType == QLatin1String("link")) {
            e[QStringLiteral("itemType")] = QStringLiteral("link");
            e[QStringLiteral("url")] = m.href;
            e[QStringLiteral("title")] = m.text.isEmpty() ? m.href : m.text;
            e[QStringLiteral("thumb")] = m.mediaUrl;
            linkList.append(e);
        } else {
            const auto match = urlRegex.match(m.text);
            if (match.hasMatch()) {
                QString link = match.captured(0);
                while (!link.isEmpty() && QStringLiteral(".,;:!?)]}").contains(link.back())) link.chop(1);
                e[QStringLiteral("itemType")] = QStringLiteral("link");
                e[QStringLiteral("url")] = link;
                e[QStringLiteral("title")] = link;
                linkList.append(e);
            }
        }
    }

    if (kind == QLatin1String("media")) return mediaList;
    if (kind == QLatin1String("file")) return fileList;
    if (kind == QLatin1String("link")) return linkList;

    QVariantList all = mediaList;
    all.append(fileList);
    all.append(linkList);
    std::sort(all.begin(), all.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value("ts").toLongLong() > b.toMap().value("ts").toLongLong();
    });
    return all;
}

void ZaloClient::openConversationWithContact(const QString& id, const QString& name, const QString& avatarUrl) {
    const bool isGroup = isGroupThread(id);
    if (!m_conversationModel->contains(id)) {
        ensureConversation(id, isGroup);
        m_conversationModel->updateProfile(id, name, avatarUrl);
    }
    setCurrentNavigationTab("messages");
    selectConversation(id, name, avatarUrl);
}

void ZaloClient::findUserByPhone(const QString& phone) {
    if (!m_isLoggedIn) {
        emit userSearchFinished(false, {}, L("Bạn cần đăng nhập trước.", "Please sign in first."));
        return;
    }
    const QString cleaned = phone.trimmed();
    m_apiClient->session()->findUserByPhone(cleaned, [this, cleaned](bool ok, const QJsonValue& data, const QString& error, int code) {
        const QJsonObject obj = data.toObject();
        const QString uid = idOf(obj.value("uid"));
        if (!ok || uid.isEmpty()) {
            QString msg;
            if (code == 312 || code == 313) {
                msg = L("Bạn đã vượt quá giới hạn tìm kiếm theo số điện thoại trong giờ. Vui lòng thử lại sau.",
                        "Hourly phone search limit reached. Please try again later.");
            } else if (code == 216 || ok) {
                msg = L("Số điện thoại chưa đăng ký Zalo hoặc không cho phép tìm kiếm.",
                        "This number isn't on Zalo or doesn't allow search.");
            } else {
                msg = L("Không tìm được: ", "Search failed: ") + friendlyError(error, code);
            }
            emit userSearchFinished(false, {}, msg);
            return;
        }
        QVariantMap profile;
        profile["uid"] = uid;
        profile["name"] = pickName(obj);
        profile["avatar"] = obj.value("avatar").toString();
        profile["isFriend"] = m_friendIds.contains(uid);
        profile["subtitle"] = cleaned;
        m_users[uid] = {profile["name"].toString(), profile["avatar"].toString(), 0};
        noteAccountFlags(uid, obj);
        emit userSearchFinished(true, profile, QString());
    });
}

void ZaloClient::sendFriendRequest(const QString& uid, const QString& message) {
    m_apiClient->session()->sendFriendRequest(uid, message, [this](bool ok, const QJsonValue&, const QString& error, int code) {
        emit friendRequestFinished(ok, ok ? L("Đã gửi lời mời kết bạn.", "Friend request sent.")
                                          : L("Không gửi được lời mời: ", "Couldn't send the request: ") + friendlyError(error, code));
    });
}

void ZaloClient::createGroup(const QString& name, const QStringList& members) {
    if (members.size() < 2) {
        emit groupCreateFinished(false, L("Nhóm cần ít nhất 3 thành viên (gồm cả bạn).",
                                          "A group needs at least 3 members including you."));
        return;
    }
    m_apiClient->session()->createGroup(name, members,
        [this, name](bool ok, const QJsonValue& data, const QString& error, int code) {
            if (!ok) {
                emit groupCreateFinished(false, L("Không tạo được nhóm: ", "Couldn't create the group: ") + friendlyError(error, code));
                return;
            }
            const QString groupId = idOf(data.toObject().value("groupId"));
            emit groupCreateFinished(true, L("Đã tạo nhóm.", "Group created."));
            if (!groupId.isEmpty()) {
                m_groupIds.insert(groupId);
                m_groups[groupId] = {name, QString(), 0};
                loadGroupInfo({groupId});
                openConversationWithContact(groupId, name, QString());
            }
        });
}

void ZaloClient::pinConversation(const QString& id) {
    if (id.isEmpty()) return;
    const bool pinned = !m_conversationModel->conversation(id).isPinned;
    const bool isGroup = isGroupThread(id);
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->apiPost("conversation", apiRoute("pinconvers.updatev2"),
        {{"actionType", pinned ? 1 : 2}, {"conversations", QJsonArray{(isGroup ? "g" : "u") + id}}},
        [this, id, pinned, gen](bool ok, const QJsonValue&, const QString&, int) {
            if (gen != m_accountLoadGen) return;
            if (!ok) {
                emit notice(L("Không thể cập nhật ghim hội thoại.", "Couldn't update the pinned state."));
                return;
            }
            m_conversationModel->setPinned(id, pinned);
            emit currentConversationChanged();
        });
}

void ZaloClient::muteConversation(const QString& id) {
    if (id.isEmpty()) return;
    muteConversationFor(id, isThreadMuted(id) ? 0 : -1);
}

void ZaloClient::muteConversationFor(const QString& id, int seconds) {
    if (id.isEmpty()) return;
    qint64 duration = seconds;
    if (seconds == -2) {
        const QDateTime now = QDateTime::currentDateTime();
        QDateTime next(now.date(), QTime(8, 0));
        if (now.time().hour() >= 8) next = next.addDays(1);
        duration = qMax<qint64>(60, now.secsTo(next));
    }
    const bool mute = duration != 0;
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->setMute(id, isGroupThread(id), duration,
        [this, id, mute, duration, gen](bool ok, const QJsonValue&, const QString& error, int code) {
            if (gen != m_accountLoadGen) return;
            if (!ok) {
                emit notice(L("Không thể thay đổi thông báo của hội thoại: ", "Couldn't change notifications for this chat: ")
                            + friendlyError(error, code));
                return;
            }
            ++m_muteSyncEpoch;
            if (mute) {
                m_mutedIds.insert(id);
                m_muteUntil.insert(id, duration > 0 ? QDateTime::currentMSecsSinceEpoch() + duration * 1000 : 0);
            } else {
                m_mutedIds.remove(id);
                m_muteUntil.remove(id);
            }
            m_conversationModel->setMuted(id, mute);
            emit currentConversationChanged();
        });
}

bool ZaloClient::isThreadMuted(const QString& threadId) {
    if (!m_mutedIds.contains(threadId)) return false;
    const qint64 until = m_muteUntil.value(threadId, 0);
    if (until > 0 && until <= QDateTime::currentMSecsSinceEpoch()) {
        m_mutedIds.remove(threadId);
        m_muteUntil.remove(threadId);
        m_conversationModel->setMuted(threadId, false);
        return false;
    }
    return true;
}

void ZaloClient::toggleUnreadMark(const QString& id) {
    if (id.isEmpty() || !m_isLoggedIn) return;
    const bool unread = !m_markedUnread.contains(id);
    const quint64 gen = m_accountLoadGen;
    QPointer<ZaloClient> guard(this);
    m_apiClient->session()->setUnreadMark(id, isGroupThread(id), unread,
        [guard, gen, id, unread](bool ok, const QJsonValue&, const QString& error, int code) {
            if (!guard || gen != guard->m_accountLoadGen) return;
            if (!ok) {
                emit guard->notice(guard->L("Không thể đánh dấu hội thoại: ", "Couldn't mark the conversation: ")
                                   + guard->friendlyError(error, code));
                return;
            }
            if (unread) {
                guard->m_markedUnread.insert(id);
                if (guard->m_conversationModel->conversation(id).unreadCount == 0) guard->m_conversationModel->setUnreadCount(id, 1);
            } else {
                guard->m_markedUnread.remove(id);
                guard->m_conversationModel->clearUnread(id);
            }
        });
}

void ZaloClient::deleteConversation(const QString& id) {
    if (id.isEmpty()) return;
    if (m_readOnlyThreads.contains(id)) {
        if (id == m_currentConvId) openWelcomeScreen();
        m_messageModel->clearThread(id);
        m_conversationModel->removeConversation(id);
        m_historyLoaded.remove(id);
        m_historyExhausted.remove(id);
        m_cloudPageState.remove(id);
        m_markedUnread.remove(id);
        m_groupIds.remove(id);
        m_groups.remove(id);
        m_groupVersions.remove(id);
        m_groupRosters.remove(id);
        m_groupMembersCache.remove(id);
        if (m_offlineStore) m_offlineStore->deleteConversation(id);
        m_readOnlyThreads.remove(id);
        saveReadOnlyThreads();
        rebuildContacts();
        emit notice(L("Đã xoá hội thoại.", "Conversation deleted."));
        return;
    }
    auto restore = [this, id]() {
        if (m_deleteRestore.contains(id)) m_conversationModel->upsertConversation(m_deleteRestore.take(id));
    };
    if (!m_isLoggedIn) {
        restore();
        return;
    }
    const QString lastId = m_messageModel->latestMessageId(id);
    const QJsonObject last = rawMessage(lastId);
    if (last.isEmpty()) {
        restore();
        emit notice(L("Chưa tải được tin nhắn mới nhất của hội thoại nên chưa thể xoá. Hãy mở hội thoại rồi thử lại.",
                      "The latest message of this chat isn't loaded yet. Open the chat and try again."));
        return;
    }
    m_apiClient->session()->deleteConversation(id, isGroupThread(id), last,
        [this, id, lastId, restore](bool ok, const QJsonValue&, const QString& error, int code) {
            if (!ok) {
                restore();
                emit notice(L("Không thể xoá hội thoại: ", "Couldn't delete the conversation: ") + friendlyError(error, code));
                return;
            }
            const bool undoFlow = m_deleteRestore.remove(id) > 0;
            m_messageModel->removeMessagesUpTo(id, lastId);
            bool localOk = !m_offlineStore || m_offlineStore->deleteMessagesUpTo(id, lastId);
            if (m_messageModel->threadSize(id) > 0) {
                if (!localOk) {
                    emit notice(L("Đã xoá trên Zalo nhưng chưa xoá được lịch sử trên máy.",
                                  "Deleted on Zalo, but its local history couldn't be cleared."));
                } else if (!undoFlow) {
                    emit notice(L("Đã xoá hội thoại.", "Conversation deleted."));
                }
                return;
            }
            if (id == m_currentConvId) openWelcomeScreen();
            m_messageModel->clearThread(id);
            m_conversationModel->removeConversation(id);
            m_historyLoaded.remove(id);
            m_historyExhausted.remove(id);
            m_cloudPageState.remove(id);
            m_markedUnread.remove(id);
            if (m_offlineStore && !m_offlineStore->deleteConversation(id)) localOk = false;
            if (!localOk) {
                emit notice(L("Đã xoá trên Zalo nhưng chưa xoá được lịch sử trên máy.",
                              "Deleted on Zalo, but its local history couldn't be cleared."));
            } else if (!undoFlow) {
                emit notice(L("Đã xoá hội thoại.", "Conversation deleted."));
            }
        });
}

void ZaloClient::deleteConversationWithUndo(const QString& id) {
    if (id.isEmpty() || !m_conversationModel->contains(id)) return;
    commitPendingDelete();
    m_pendingDeleteItem = m_conversationModel->conversation(id);
    m_pendingDeleteId = id;
    if (id == m_currentConvId) openWelcomeScreen();
    m_conversationModel->removeConversation(id);
    m_pendingDeleteTimer->start();
    emit pendingDeleteChanged();
}

void ZaloClient::undoDeleteConversation() {
    if (m_pendingDeleteId.isEmpty()) return;
    m_pendingDeleteTimer->stop();
    m_conversationModel->upsertConversation(m_pendingDeleteItem);
    m_pendingDeleteId.clear();
    m_pendingDeleteItem = {};
    emit pendingDeleteChanged();
}

void ZaloClient::commitPendingDelete() {
    if (m_pendingDeleteId.isEmpty()) return;
    m_pendingDeleteTimer->stop();
    const QString id = m_pendingDeleteId;
    m_deleteRestore.insert(id, m_pendingDeleteItem);
    m_pendingDeleteId.clear();
    m_pendingDeleteItem = {};
    emit pendingDeleteChanged();
    deleteConversation(id);
}

QString ZaloClient::undoTargetOf(const QJsonObject& msg) {
    const QJsonValue raw = msg.value("content");
    if (!raw.isObject()) return {};
    const QJsonObject content = raw.toObject();
    if (!content.contains(QLatin1String("deleteMsg"))) return {};
    const QString id = idOf(content.value(QLatin1String("globalMsgId")));
    if (id.isEmpty() || id == "0" || id == idOf(msg.value("msgId"))) return {};
    return id;
}

QString ZaloClient::linkHrefOf(const QJsonObject& obj, const QJsonObject& params) {
    static const QRegularExpression url(QStringLiteral(R"((?:https?://|www\.)[^\s<>"']+)"),
                                        QRegularExpression::CaseInsensitiveOption);
    QString href = pickString(obj, {"href", "url", "link"});
    if (href.isEmpty()) href = pickString(params, {"href", "url", "link", "src", "mediaUrl"});
    if (href.isEmpty()) {
        for (const QString& text : {obj.value(QLatin1String("title")).toString(),
                                    obj.value(QLatin1String("description")).toString(),
                                    params.value(QLatin1String("mediaTitle")).toString()}) {
            const QRegularExpressionMatch m = url.match(text);
            if (m.hasMatch()) {
                href = m.captured(0);
                break;
            }
        }
    }
    while (!href.isEmpty() && QStringLiteral(".,;:!?)]}").contains(href.back())) href.chop(1);
    if (href.startsWith(QLatin1String("www."), Qt::CaseInsensitive)) href.prepend(QStringLiteral("https://"));
    return href;
}

bool ZaloClient::isReparsedOnLoad(const QString& msgType) {
    static const QSet<QString> types{
        QStringLiteral("chat.recommended"), QStringLiteral("chat.voice"), QStringLiteral("group.poll"),
        QStringLiteral("chat.link"), QStringLiteral("chat.webcontent"), QStringLiteral("chat.webcontent.v2"),
        QStringLiteral("chat.ecard"), QStringLiteral("chat.list.action"), QStringLiteral("chat.location.new"),
        QStringLiteral("chat.photo"), QStringLiteral("chat.doodle"), QStringLiteral("chat.gif"),
        QStringLiteral("chat.video.msg"), QStringLiteral("share.file"),
        QStringLiteral("chat.undo"), QStringLiteral("chat.delete.everyone")};
    return types.contains(msgType);
}

bool ZaloClient::isQuietMessageType(const QString& msgType) {
    static const QSet<QString> quiet{QStringLiteral("chat.webcontent"), QStringLiteral("chat.webcontent.v2"),
                                     QStringLiteral("chat.livelocation"), QStringLiteral("chat.video.live.msg"),
                                     QStringLiteral("chat.list.action")};
    return quiet.contains(msgType);
}

QString ZaloClient::fillHighlights(const QString& text, const QJsonArray& highlights) const {
    static const QRegularExpression placeholder(QStringLiteral("%(\\d+)\\$s"));
    if (!text.contains(QLatin1Char('%'))) return text;
    QString out;
    qsizetype last = 0;
    auto it = placeholder.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += text.mid(last, m.capturedStart() - last);
        last = m.capturedEnd();
        const int index = m.captured(1).toInt() - 1;
        if (index < 0 || index >= highlights.size()) continue;
        const QJsonObject h = highlights.at(index).toObject();
        const QString uid = idOf(h.value("uid"));
        QString name;
        if (!uid.isEmpty() && uid == m_myUid) name = L("Bạn", "You");
        if (name.isEmpty() && !uid.isEmpty()) name = displayNameOf(uid);
        if (name.isEmpty()) name = h.value("dpn").toString();
        out += name;
    }
    out += text.mid(last);
    return out.simplified();
}

QString ZaloClient::displayNameOf(const QString& uid) const {
    if (!uid.isEmpty() && uid == myCloudId()) return L("My Documents", "My Documents");
    const QString alias = m_aliases.value(uid).simplified();
    return alias.isEmpty() ? m_users.value(uid).name.simplified() : alias;
}

QString ZaloClient::avatarOf(const QString& uid) const {
    if (!m_myUid.isEmpty() && uid == m_myUid) return m_userAvatar;
    return m_users.value(uid).avatar;
}

void ZaloClient::loadAliases(int page, QHash<QString, QString> collected) {
    if (!m_isLoggedIn) return;
    constexpr int kPage = 100;
    const quint64 gen = m_accountLoadGen;
    m_apiClient->session()->fetchAliasList(page, kPage, [this, page, collected, gen](bool ok, const QJsonValue& data,
                                                                               const QString&, int) mutable {
        if (!ok || gen != m_accountLoadGen) return;
        const QJsonArray items = data.toObject().value("items").toArray();
        for (const QJsonValue& v : items) {
            const QJsonObject o = v.toObject();
            const QString uid = idOf(o.value("userId"));
            const QString alias = o.value("alias").toString().simplified();
            if (!uid.isEmpty() && !alias.isEmpty()) collected.insert(uid, alias);
        }
        if (items.size() >= kPage && page < 50) {
            loadAliases(page + 1, collected);
            return;
        }
        applyAliases(collected);
    });
}

void ZaloClient::applyAliases(const QHash<QString, QString>& complete) {
    QSet<QString> touched;
    for (auto it = complete.cbegin(); it != complete.cend(); ++it) {
        if (m_aliases.value(it.key()) != it.value()) touched.insert(it.key());
    }
    for (auto it = m_aliases.cbegin(); it != m_aliases.cend(); ++it) {
        if (!complete.contains(it.key())) touched.insert(it.key());
    }
    m_aliases = complete;
    if (touched.isEmpty()) return;
    m_conversationModel->beginBatch();
    for (const QString& uid : touched) applyProfileToConversation(uid);
    refreshGroupSenderPrefixes(touched);
    m_conversationModel->endBatch();
    m_groupMembersCache.clear();
    if (isGroupThread(m_currentConvId)) emit groupMembersChanged(m_currentConvId);
    m_messageModel->refreshSenders();
    rebuildContacts();
    if (!m_replyTarget.isEmpty()) {
        const QString rid = m_replyTarget.value(QStringLiteral("senderId")).toString();
        if (!rid.isEmpty() && touched.contains(rid)) {
            const QString name = displayNameOf(rid);
            if (!name.isEmpty()) {
                m_replyTarget.insert(QStringLiteral("senderName"), name);
                emit replyTargetChanged();
            }
        }
    }
}

void ZaloClient::loadUnreadMarks() {
    if (!m_isLoggedIn) return;
    m_apiClient->session()->fetchUnreadMarks([this](bool ok, const QJsonValue& data, const QString&, int) {
        if (!ok) return;
        QJsonObject obj = data.toObject();
        if (obj.value("data").isObject()) obj = obj.value("data").toObject();
        QSet<QString> marked;
        for (const char* key : {"convsUser", "convsGroup"}) {
            for (const QJsonValue& v : obj.value(key).toArray()) {
                const QString id = idOf(v.isObject() ? v.toObject().value("id") : v);
                if (!id.isEmpty()) marked.insert(id);
            }
        }
        for (const QString& id : std::as_const(m_markedUnread)) {
            if (!marked.contains(id)) m_conversationModel->clearUnread(id);
        }
        m_markedUnread = marked;
        for (const QString& id : marked) {
            if (m_conversationModel->contains(id) && m_conversationModel->conversation(id).unreadCount == 0) {
                m_conversationModel->setUnreadCount(id, 1);
            }
        }
    });
}

void ZaloClient::resyncAfterReconnect() {
    if (!m_isLoggedIn) return;
    // On a true reconnect refresh what we already had before the preload adds
    // the newest snapshot; the initial socket connect after login keeps the
    // baseline captured there (preload may already have added the snapshot).
    if (m_realtimeWasUp) captureGapFillBaseline();
    loadAccountData();
    loadAliases();
    loadLabels();
    loadUnreadMarks();
    preloadRecentThreads();
    if (!m_currentConvId.isEmpty()) {
        const QString convId = m_currentConvId;
        // Re-open the current thread as if fresh: previous history state must
        // not block a refill after connectivity comes back.
        m_historyLoaded.remove(convId);
        m_historyExhausted.remove(convId);
        m_cloudPageState.remove(convId);
        m_cacheMerged.remove(convId);
        m_loadingHistory = false;
        emit historyLoadingChanged();
        // Groups AND 1:1 chats: real Zalo PC refetches both on reconnect.
        fetchInitialConversationHistory(convId);
    }
}

void ZaloClient::addSystemNotice(const QString& threadId, bool isGroup, const QString& text, qint64 ts) {
    if (threadId.isEmpty() || text.isEmpty()) return;
    if (ts < kMinPlausibleEpochMs) ts = QDateTime::currentMSecsSinceEpoch();
    Models::MessageItem notice;
    notice.id = QStringLiteral("sys-%1-%2-%3").arg(threadId).arg(ts).arg(qHash(text), 0, 16);
    notice.messageType = QStringLiteral("system");
    notice.senderId = QStringLiteral("system");
    notice.text = text;
    notice.ts = ts;
    notice.timeStr = QDateTime::fromMSecsSinceEpoch(ts).toString("HH:mm");
    if (isThreadResident(threadId) || !cacheUsable()) m_messageModel->mergeMessages(threadId, {notice});
    if (m_offlineStore) m_offlineStore->saveMessage(threadId, notice, {}, isGroup);
    m_conversationModel->recordMessage(threadId, text, QString(), ts, false);
}

void ZaloClient::handleRemoteDeletes(const QJsonArray& entries, const QString& actor, bool isGroup) {
    const bool ownActor = actor == QLatin1String("0") || (!m_myUid.isEmpty() && actor == m_myUid);
    for (const QJsonValue& v : entries) {
        const QJsonObject e = v.toObject();
        const QString from = idOf(e.value("uidFrom"));
        const QString to = idOf(e.value("uidTo"));
        const QString target = idOf(e.value("globalDelMsgId"));
        const QString thread = isGroup ? to : ((to == m_myUid || to == "0") ? from : to);
        if (thread.isEmpty() || target.isEmpty()) continue;
        const int type = e.value("type").toInt();
        if ((type == 2 || type == 4) && !ownActor) continue;
        if (type == 2 || type == 4) {
            m_messageModel->removeMessagesUpTo(thread, target);
            if (m_offlineStore) m_offlineStore->deleteMessagesUpTo(thread, target);
            revalidateReplyTarget();
            refreshUnreadReactions();
            const auto& shown = m_messageModel->threadOf(thread);
            const bool keeps = std::any_of(shown.cbegin(), shown.cend(), [](const Models::MessageItem& item) {
                return !item.id.startsWith(QLatin1String("sys-"));
            });
            if (keeps) continue;
            if (m_offlineStore && m_offlineStore->isDatabaseOpen()
                && !m_offlineStore->dropEmptyConversation(thread)) continue;
            if (thread == m_currentConvId) openWelcomeScreen();
            m_messageModel->clearThread(thread);
            m_conversationModel->removeConversation(thread);
            m_cacheMerged.remove(thread);
        } else {
            m_messageModel->removeMessage(thread, target);
            m_rawMessages.remove(target);
            if (m_offlineStore) m_offlineStore->deleteMessage(target);
            revalidateReplyTarget();
            refreshUnreadReactions();
        }
    }
}

void ZaloClient::handleGroupControl(const QString& act, const QJsonObject& data) {
    const QString gid = idOf(data.value("groupId").isUndefined() ? data.value("group_id") : data.value("groupId"));
    if (gid.isEmpty()) return;
    const QString actor = idOf(data.value("sourceId"));
    const QString actorName = actor == m_myUid ? L("Bạn", "You")
                              : (displayNameOf(actor).isEmpty() ? L("Một thành viên", "A member") : displayNameOf(actor));
    QStringList names;
    bool meAffected = false;
    for (const QJsonValue& v : data.value("updateMembers").toArray()) {
        const QJsonObject m = v.toObject();
        const QString id = idOf(m.value("id"));
        if (id == m_myUid) meAffected = true;
        QString n = id == m_myUid ? L("bạn", "you") : displayNameOf(id);
        if (n.isEmpty()) n = m.value("dName").toString();
        if (!n.isEmpty()) names << n;
    }
    const qint64 ts = data.value("time").toVariant().toLongLong() > 0 ? data.value("time").toVariant().toLongLong()
                                                                        : QDateTime::currentMSecsSinceEpoch();
    const QString who = names.join(", ");

    if (act == "update") {
        const QString name = data.value("groupName").toString();
        if (!name.isEmpty()) {
            m_groups[gid].name = name;
            applyProfileToConversation(gid);
            addSystemNotice(gid, true, L("%1 đã đổi tên nhóm thành \"%2\"", "%1 renamed the group to \"%2\"").arg(actorName, name), ts);
        }
    } else if (act == "update_avatar") {
        QString avatar = data.value("avt").toString();
        if (avatar.isEmpty()) avatar = data.value("fullAvt").toString();
        if (!avatar.isEmpty()) {
            m_groups[gid].avatar = avatar;
            if (const QString full = data.value("fullAvt").toString(); !full.isEmpty())
                rememberFullAvatar(gid, full, avatar);
            applyProfileToConversation(gid);
        }
        addSystemNotice(gid, true, L("%1 đã đổi ảnh đại diện nhóm", "%1 changed the group photo").arg(actorName), ts);
    } else if (act == "join") {
        if (meAffected) {
            ensureConversation(gid, true);
            if (m_readOnlyThreads.remove(gid) > 0) {
                saveReadOnlyThreads();
                if (gid == m_currentConvId) emit composerStateChanged();
            }
        }
        loadGroupInfo({gid});
        addSystemNotice(gid, true, actor.isEmpty() || names.contains(actorName)
                                       ? L("%1 đã tham gia nhóm", "%1 joined the group").arg(who)
                                       : L("%1 đã thêm %2 vào nhóm", "%1 added %2").arg(actorName, who), ts);
    } else if (act == "leave" || act == "remove_member" || act == "block_member") {
        if (meAffected && act != "leave") {
            markThreadReadOnly(gid, QStringLiteral("removed"), ts);
            return;
        }
        if (meAffected) {
            if (gid == m_currentConvId) openWelcomeScreen();
            m_conversationModel->removeConversation(gid);
            m_groupIds.remove(gid);
            m_groups.remove(gid);
            m_groupVersions.remove(gid);
            m_groupRosters.remove(gid);
            m_groupMembersCache.remove(gid);
            if (m_offlineStore) m_offlineStore->deleteConversation(gid);
            rebuildContacts();
            return;
        }
        loadGroupInfo({gid});
        addSystemNotice(gid, true, act == "leave" ? L("%1 đã rời nhóm", "%1 left the group").arg(who)
                                                  : L("%1 đã xóa %2 khỏi nhóm", "%1 removed %2").arg(actorName, who), ts);
    } else if (act == "add_admin" || act == "remove_admin") {
        if (m_groupRosters.contains(gid)) {
            for (const QJsonValue& v : data.value("updateMembers").toArray()) {
                const QString id = idOf(v.toObject().value("id"));
                if (act == "add_admin") m_groupRosters[gid].admins.insert(id);
                else m_groupRosters[gid].admins.remove(id);
            }
            m_groupMembersCache.remove(gid);
            dropLockedDraft(gid);
            emit groupMembersChanged(gid);
            if (gid == m_currentConvId) emit composerStateChanged();
        }
        addSystemNotice(gid, true, act == "add_admin"
                                       ? L("%1 đã thêm %2 làm phó nhóm", "%1 made %2 a deputy").arg(actorName, who)
                                       : L("%1 đã xóa quyền phó nhóm của %2", "%1 removed %2 as deputy").arg(actorName, who), ts);
    } else if (act == "update_board" || act == "new_pin_topic" || act == "update_pin_topic") {
        const QJsonValue rawParams = data.value("groupTopic").toObject().value("params");
        const QJsonObject params = rawParams.isString()
                                       ? QJsonDocument::fromJson(rawParams.toString().toUtf8()).object()
                                       : rawParams.toObject();
        const qint64 pollId = params.value("pollId").toVariant().toLongLong();
        if (pollId > 0) refreshPoll(pollId, true);
    } else if (act == "disperse" || act == "disband") {
        if (actor != m_myUid) markThreadReadOnly(gid, QStringLiteral("disbanded"), ts);
    } else if (act == "update_ttl") {
        QJsonValue raw = data.value("ttl");
        if (raw.isUndefined()) raw = data.value("data").toObject().value("ttl");
        qint64 ttl = raw.toVariant().toLongLong();
        if (ttl > 0 && ttl < 10000000) ttl *= 1000;
        if (ttl > 0) m_autoDeleteTtl.insert(gid, ttl);
        else m_autoDeleteTtl.remove(gid);
        emit conversationFlagsChanged();
        addSystemNotice(gid, true, ttl > 0
                                       ? L("%1 đã đặt thời gian tự xóa cho tin nhắn là %2", "%1 set disappearing messages to %2")
                                             .arg(actorName, ttlText(ttl))
                                       : L("%1 đã tắt tin nhắn tự xóa", "%1 turned off disappearing messages").arg(actorName), ts);
    } else if (act == "change_owner") {
        loadGroupInfo({gid});
        if (!who.isEmpty())
            addSystemNotice(gid, true, L("%1 đã chuyển quyền trưởng nhóm cho %2", "%1 made %2 the group owner")
                                           .arg(actorName, who), ts);
        if (gid == m_currentConvId) emit composerStateChanged();
    } else if (act == "update_setting" || act == "force_sync" || act == "group_type" || act == "new_link"
               || act == "invite_multi" || act == "remove_multi") {
        if (act == "update_setting") {
            QJsonValue raw = data.value("groupSetting");
            if (raw.isString()) raw = QJsonDocument::fromJson(raw.toString().toUtf8()).object();
            const QJsonObject setting = raw.toObject();
            if (!setting.isEmpty()) {
                m_groupAdmin->rememberSettings(gid, setting);
                if (gid == m_currentConvId) emit composerStateChanged();
            }
        }
        loadGroupInfo({gid});
    }
}

void ZaloClient::markThreadReadOnly(const QString& id, const QString& reason, qint64 ts) {
    if (id.isEmpty()) return;
    const bool fresh = m_readOnlyThreads.value(id) != reason;
    m_readOnlyThreads.insert(id, reason);
    saveReadOnlyThreads();
    dropLockedDraft(id);
    if (fresh) {
        addSystemNotice(id, true, reason == QLatin1String("disbanded")
                                      ? L("Trưởng nhóm đã giải tán nhóm", "The owner disbanded the group")
                                      : L("Bạn đã được xoá khỏi nhóm", "You were removed from the group"), ts);
    }
    if (id == m_currentConvId) emit composerStateChanged();
}

void ZaloClient::loadReadOnlyThreads() {
    m_readOnlyThreads.clear();
    if (m_myUid.isEmpty()) return;
    QSettings settings;
    const QVariantMap map = settings.value(QStringLiteral("readonlyThreads/") + m_myUid).toMap();
    for (auto it = map.cbegin(); it != map.cend(); ++it) m_readOnlyThreads.insert(it.key(), it.value().toString());
    m_strangerLocks.clear();
    const QVariantMap locks = settings.value(QStringLiteral("strangerLocks/") + m_myUid).toMap();
    for (auto it = locks.cbegin(); it != locks.cend(); ++it) m_strangerLocks.insert(it.key(), it.value().toLongLong());
    for (auto it = m_readOnlyThreads.cbegin(); it != m_readOnlyThreads.cend(); ++it) dropLockedDraft(it.key());
    scheduleStrangerUnlock();
    emit composerStateChanged();
}

void ZaloClient::saveReadOnlyThreads() const {
    if (m_myUid.isEmpty()) return;
    QVariantMap map;
    for (auto it = m_readOnlyThreads.cbegin(); it != m_readOnlyThreads.cend(); ++it) map.insert(it.key(), it.value());
    QSettings settings;
    settings.setValue(QStringLiteral("readonlyThreads/") + m_myUid, map);
}

bool ZaloClient::isStrangerLocked(const QString& id) const {
    const auto it = m_strangerLocks.constFind(id);
    return it != m_strangerLocks.cend() && *it > QDateTime::currentMSecsSinceEpoch() && !m_friendIds.contains(id);
}

bool ZaloClient::noteSendFailure(const QString& convId, int code, const QJsonValue& data) {
    if (code != 804 || convId.isEmpty() || isGroupThread(convId)) return false;
    const QJsonObject info = data.isString() ? QJsonDocument::fromJson(data.toString().toUtf8()).object() : data.toObject();
    const qint64 until = info.value("bannedExpireTimestamp").toVariant().toLongLong();
    if (until <= QDateTime::currentMSecsSinceEpoch()) return false;
    m_strangerLocks.insert(convId, until);
    saveStrangerLocks();
    scheduleStrangerUnlock();
    emit composerStateChanged();
    return true;
}

void ZaloClient::saveStrangerLocks() const {
    if (m_myUid.isEmpty()) return;
    QVariantMap map;
    for (auto it = m_strangerLocks.cbegin(); it != m_strangerLocks.cend(); ++it) map.insert(it.key(), it.value());
    QSettings settings;
    settings.setValue(QStringLiteral("strangerLocks/") + m_myUid, map);
}

void ZaloClient::scheduleStrangerUnlock() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    qint64 next = 0;
    for (auto it = m_strangerLocks.begin(); it != m_strangerLocks.end();) {
        if (it.value() <= now) {
            it = m_strangerLocks.erase(it);
            continue;
        }
        if (next == 0 || it.value() < next) next = it.value();
        ++it;
    }
    if (!m_strangerUnlockTimer) {
        m_strangerUnlockTimer = new QTimer(this);
        m_strangerUnlockTimer->setSingleShot(true);
        connect(m_strangerUnlockTimer, &QTimer::timeout, this, [this]() {
            scheduleStrangerUnlock();
            saveStrangerLocks();
            emit composerStateChanged();
        });
    }
    if (next == 0) {
        m_strangerUnlockTimer->stop();
        return;
    }
    m_strangerUnlockTimer->start(int(qBound<qint64>(1000, next - now + 500, 6LL * 60 * 60 * 1000)));
}

void ZaloClient::applyStrangerRank(const QString& id, const QJsonObject& data) {
    StrangerRank r;
    const QString rank = data.value("userRank").toString(data.value("rank_type").toString(data.value("rank").toString()));
    r.rank = rank == QLatin1String("BLACK") ? 2 : (rank == QLatin1String("GRAY") ? 1 : 0);
    const QJsonObject render = data.value("data_render").toObject();
    const QString lang = m_appLanguage == QLatin1String("en") ? QStringLiteral("en") : QStringLiteral("vi");
    r.title = render.value("title").toObject().value(lang).toString();
    r.text = render.value("desc").toObject().value(lang).toString();
    if (!m_strangerRanks.contains(id)) dropOldestIfFull(m_strangerRanks);
    m_strangerRanks.insert(id, r);
    if (id == m_currentConvId) emit composerStateChanged();
}

#ifdef SEN_TESTING
void ZaloClient::setStrangerRankForTesting(const QString& id, const QJsonObject& data) {
    applyStrangerRank(id, data);
}
#endif

void ZaloClient::refreshStrangerRank(const QString& convId) {
    if (!m_isLoggedIn || m_strangerRanks.contains(convId) || !m_conversationModel->isStranger(convId)) return;
    if (!m_strangerRanks.contains(convId)) dropOldestIfFull(m_strangerRanks);
    m_strangerRanks.insert(convId, StrangerRank{});
    QPointer<ZaloClient> guard(this);
    m_apiClient->session()->fetchProfileRank(convId, [guard, convId](bool ok, const QJsonValue& data, const QString&, int) {
        if (!guard) return;
        if (!ok) {
            guard->m_strangerRanks.remove(convId);
            return;
        }
        guard->applyStrangerRank(convId, data.toObject());
    });
}

void ZaloClient::syncFriendContext() {
    m_conversationModel->setFriendContext(m_friendIds, m_officialIds, m_myUid, m_friendsKnown);
    emit composerStateChanged();
}

QString ZaloClient::composerLockReason() const {
    if (m_currentConvId.isEmpty()) return {};
    if (isStrangerLocked(m_currentConvId))
        return friendlyError(QString(), 804) + QLatin1Char(' ')
               + L("Bạn có thể trả lời lại lúc %1.", "You can reply again at %1.")
                     .arg(QDateTime::fromMSecsSinceEpoch(m_strangerLocks.value(m_currentConvId)).toString("HH:mm dd/MM/yyyy"));
    return composerLockReasonFor(m_currentConvId);
}

QString ZaloClient::composerLockReasonFor(const QString& convId) const {
    if (convId.isEmpty()) return {};
    if (m_readOnlyThreads.contains(convId))
        return L("Bạn không thể gửi tin nhắn vào nhóm được nữa", "You can no longer send messages to this group");
    if (!isGroupThread(convId)) return {};
    if (m_groupAdmin->settingsOf(convId).value("lockSendMsg").toVariant().toInt() != 1) return {};
    const auto roster = m_groupRosters.constFind(convId);
    if (roster == m_groupRosters.cend() || roster->members.isEmpty()
        || roster->creator == m_myUid || roster->admins.contains(m_myUid)) return {};
    return L("Nhóm không cho phép thành viên gửi tin nhắn", "Only admins can send messages in this group");
}

QString ZaloClient::ttlText(qint64 ttlMs) const {
    const qint64 hours = ttlMs / 3600000;
    if (hours >= 24 && hours % 24 == 0) return L("%1 ngày", "%1 day(s)").arg(hours / 24);
    if (hours >= 1) return L("%1 giờ", "%1 hour(s)").arg(hours);
    return L("%1 phút", "%1 minute(s)").arg(qMax<qint64>(1, ttlMs / 60000));
}

void ZaloClient::handleSyncControl(const QString& actType, const QString& act, const QJsonValue& data, bool replayed) {
    const QJsonObject obj = data.toObject();
    if (actType == "hidden_chat") {
        auto threadOf = [](const QJsonValue& v) {
            QString id = idOf(v.toObject().value("thread_id"));
            if (id.size() > 1 && (id.startsWith('g') || id.startsWith('u')) && id.at(1).isDigit()) id.remove(0, 1);
            return id;
        };
        if (act == "add_remove") {
            QSet<QString> next = m_hiddenThreads;
            for (const QJsonValue& v : obj.value("add_items").toArray()) {
                const QString id = threadOf(v);
                if (!id.isEmpty()) next.insert(id);
            }
            for (const QJsonValue& v : obj.value("del_items").toArray()) next.remove(threadOf(v));
            applyHiddenSet(next);
        } else if (act == "reset") {
            const QSet<QString> dropped = m_hiddenThreads;
            m_hiddenPinHash.clear();
            emit hiddenPinChanged();
            dropHiddenConversationsLocally(dropped);
            applyHiddenSet({});
        } else if (act == "change_pin") {
            m_hiddenPinHash = obj.value("pin").toString().toLower();
            emit hiddenPinChanged();
        }
        return;
    }
    if (actType == "group" && act == "update_pin_topic") {
        const QJsonValue rawParams = obj.value(QStringLiteral("groupTopic")).toObject().value(QStringLiteral("params"));
        const QJsonObject params = rawParams.isString()
            ? QJsonDocument::fromJson(rawParams.toString().toUtf8()).object() : rawParams.toObject();
        const qint64 pollId = params.value(QStringLiteral("pollId")).toVariant().toLongLong();
        if (pollId > 0) refreshPoll(pollId, true);
    }
    if (m_pinBoard->handleControl(act, data)) return;
    if (actType == "group") {
        handleGroupControl(act, obj);
    } else if (actType == "alias") {
        loadAliases();
    } else if (actType == "profile") {
        if (act == "update") loadAccountData();
        else if (act == "online_status") refreshPresence();
    } else if (actType == "mute") {
        if (replayed) {
            requestMuteSnapshot();
            return;
        }
        QString id = normalizeMuteId(idOf(obj.value("toId")));
        if (id.isEmpty()) id = muteEntryId(obj);
        if (id.isEmpty()) return;
        const qint64 muteMode = jsonLong(obj.value("muteMode"));
        const qint64 duration = jsonLong(obj.value("duration"));
        ++m_muteSyncEpoch;
        const bool clears = act != "set" || (duration == 0 && muteMode != 2 && muteMode != 3);
        if (clears) {
            m_mutedIds.remove(id);
            m_muteUntil.remove(id);
        } else {
            const MuteWindow window = muteWindowFor(duration, muteMode, jsonLong(obj.value("startTime")),
                                                    jsonLong(obj.value("systemTime")), jsonLong(obj.value("currentTime")),
                                                    QDateTime::currentSecsSinceEpoch());
            if (!window.muted) return;
            m_mutedIds.insert(id);
            m_muteUntil.insert(id, window.untilMs);
        }
        m_conversationModel->setMuted(id, !clears);
        if (id == m_currentConvId) emit currentConversationChanged();
    } else if (actType == "pinned_convers") {
        const bool pin = obj.value("action").toInt() == 1;
        for (const QJsonValue& v : obj.value("pinIds").toArray()) {
            QString raw = idOf(v);
            const bool isGroup = raw.startsWith('g');
            if (raw.startsWith('g') || raw.startsWith('u')) raw.remove(0, 1);
            if (raw.isEmpty()) continue;
            if (pin) ensureConversation(raw, isGroup);
            m_conversationModel->setPinned(raw, pin);
        }
        emit currentConversationChanged();
    } else if (actType == "label_convers") {
        m_labelDebounce->start();
    } else if (actType == "mark_unread") {
        for (const char* key : {"convsUser", "convsGroup"}) {
            for (const QJsonValue& v : obj.value(key).toArray()) {
                const QString id = idOf(v.isObject() ? v.toObject().value("id") : v);
                if (id.isEmpty()) continue;
                if (act == "add") {
                    m_markedUnread.insert(id);
                    if (id != m_currentConvId && m_conversationModel->conversation(id).unreadCount == 0) {
                        m_conversationModel->setUnreadCount(id, 1);
                        if (m_offlineStore && m_conversationModel->contains(id))
                            m_offlineStore->saveConversation(m_conversationModel->conversation(id));
                    }
                } else if (m_markedUnread.remove(id)) {
                    m_conversationModel->clearUnread(id);
                }
            }
        }
    } else if (actType == "archived_chat") {
        loadArchivedChats();
    } else if (actType == "conv_settings") {
        loadAutoDeleteSettings();
    } else if (actType == "my_settings") {
        loadServerSettings();
    } else if (actType == "quick_message") {
        loadQuickMessages();
    }
}

bool ZaloClient::shouldContinueGapFill(qint64 oldestFetchedTs, qint64 newestCachedTs, int pagesFetched,
                                       int startupFollowUps, bool exhausted) {
    if (exhausted || newestCachedTs <= 0 || oldestFetchedTs <= 0) return false;
    if (pagesFetched > kGapFillMaxPagesPerChat) return false;
    if (startupFollowUps >= kGapFillMaxPagesPerStartup) return false;
    return oldestFetchedTs > newestCachedTs;
}

void ZaloClient::restoreFetchCursor() {
    m_gapFillFollowUpsTotal = 0;
    if (!cacheUsable() || !m_apiClient || !m_apiClient->session()) return;
    m_apiClient->session()->setFetchCursor(m_offlineStore->metaValue(QStringLiteral("last_action_id")),
                                           m_offlineStore->metaValue(QStringLiteral("last_action_id_other")));
}

void ZaloClient::captureGapFillBaseline() {
    m_gapFillBaseline.clear();
    if (!cacheUsable()) return;
    m_gapFillBaseline = m_offlineStore->latestMessageTimestamps();
}

void ZaloClient::preloadRecentThreads() {
    // Seed the request with the threads we know about.  An empty map makes
    // Zalo return only a snapshot, which misses messages sent while we were
    // closed.  Feed the persisted action cursor too so it replays the gap.
    QStringList threadIds;
    QSet<QString> groupIds;
    const int rows = m_conversationModel->rowCount();
    for (int i = 0; i < rows && threadIds.size() < 25; ++i) {
        const QModelIndex index = m_conversationModel->index(i, 0);
        const QString id = index.data(Models::ConversationModel::IdRole).toString();
        if (id.isEmpty() || id == myCloudId()) continue;
        threadIds.append(id);
        if (index.data(Models::ConversationModel::IsGroupRole).toBool()) groupIds.insert(id);
    }
    ZaloSession* session = m_apiClient ? m_apiClient->session() : nullptr;
    if (!session) return;
    preloadRecentThreadsPage(threadIds, groupIds, 0, session->fetchCursor(), session->fetchCursorOther());
}

void ZaloClient::preloadRecentThreadsPage(const QStringList& threadIds, const QSet<QString>& groupIds, int page,
                                          const QString& prevAction, const QString& prevOther, int retry) {
    ZaloSession* session = m_apiClient ? m_apiClient->session() : nullptr;
    if (!session) return;
    QPointer<ZaloClient> guard(this);
    const quint64 gen = m_accountLoadGen;
    session->fetchLastMessages(threadIds, groupIds,
        [guard, this, threadIds, groupIds, page, prevAction, prevOther, retry, gen](
            bool ok, const QJsonValue& data, const QString&, int) {
            if (!guard || gen != guard->m_accountLoadGen) return;
            const auto saveCursor = [this](const QString& action, const QString& other) {
                if (!m_offlineStore) return;
                if (!action.isEmpty()) m_offlineStore->setMetaValue(QStringLiteral("last_action_id"), action);
                if (!other.isEmpty()) m_offlineStore->setMetaValue(QStringLiteral("last_action_id_other"), other);
            };
            if (!qEnvironmentVariableIsEmpty("SEN_PRESENCE_DEBUG")) {
                const QJsonObject obj = data.toObject();
                fprintf(stderr, "[sync] preload page=%d ok=%d msgs=%d pageMsgs=%d groupMsgs=%d more=%d lastActionId=%s other=%s\n",
                        page, ok ? 1 : 0, obj.value("msgs").toArray().size(), obj.value("pageMsgs").toArray().size(),
                        obj.value("groupMsgs").toArray().size(), obj.value("more").toInt(),
                        qPrintable(idOf(obj.value("lastActionId"))),
                        qPrintable(idOf(obj.value("lastActionIdOther"))));
            }
            if (!ok) {
                // A failed follow-up page must not advance the cursor past it,
                // or the pages it carried are dropped for good.
                if (page > 0 && retry < kPreloadMaxRetries) {
                    QTimer::singleShot(1000 << retry, this,
                                       [guard, this, threadIds, groupIds, page, prevAction, prevOther, retry, gen]() {
                                           if (!guard || gen != guard->m_accountLoadGen) return;
                                           // Re-issue the same page from the same cursor.
                                           if (ZaloSession* curSession = m_apiClient ? m_apiClient->session() : nullptr) {
                                               curSession->setFetchCursor(prevAction, prevOther);
                                           }
                                           preloadRecentThreadsPage(threadIds, groupIds, page, prevAction, prevOther,
                                                                    retry + 1);
                                       });
                    return;
                }
                if (page > 0) {
                    // Keep the last page that was actually fetched as the resume point.
                    saveCursor(prevAction, prevOther);
                    if (ZaloSession* curSession = m_apiClient ? m_apiClient->session() : nullptr) {
                        curSession->setFetchCursor(prevAction, prevOther);
                    }
                    for (const QString& id : threadIds) recordGapUnresolved(id);
                }
                return;
            }
            QJsonObject obj = data.toObject();
            if (obj.value("data").isObject()) obj = obj.value("data").toObject();
            QJsonArray users = obj.value("msgs").toArray();
            for (const QJsonValue& v : obj.value("pageMsgs").toArray()) users.append(v);
            handleIncomingMessages(users, false, true);
            handleIncomingMessages(obj.value("groupMsgs").toArray(), true, true);
            applyReadPoints(obj.value("clearUnreads").toArray());
            maybeOfferMobileSync();

            const QString action = idOf(obj.value(QStringLiteral("lastActionId")));
            const QString other = idOf(obj.value(QStringLiteral("lastActionIdOther")));
            const QString nextAction = action.isEmpty() ? prevAction : action;
            const QString nextOther = other.isEmpty() ? prevOther : other;
            const bool hasMore = obj.value(QStringLiteral("more")).toInt() == 1;
            const bool cursorChanged = (!action.isEmpty() && action != prevAction)
                || (!other.isEmpty() && other != prevOther);
            ZaloSession* curSession = m_apiClient ? m_apiClient->session() : nullptr;
            // The cursor of a page is only safe once the page after it was
            // fetched, so a follow-up confirms the previous page's cursor.
            if (page > 0) saveCursor(prevAction, prevOther);
            if (hasMore && cursorChanged && page + 1 < kPreloadMaxPages && curSession) {
                curSession->setFetchCursor(nextAction, nextOther);
                preloadRecentThreadsPage(threadIds, groupIds, page + 1, nextAction, nextOther);
                return;
            }
            if (hasMore) {
                for (const QString& id : threadIds) recordGapUnresolved(id);
            }
            // Last successful page: persist its cursor even if the run ends partial.
            saveCursor(nextAction, nextOther);
            if ((!nextAction.isEmpty() || !nextOther.isEmpty()) && curSession) {
                curSession->setFetchCursor(nextAction, nextOther);
            }
        });
}

void ZaloClient::recordGapUnresolved(const QString& convId) {
    if (convId.isEmpty()) return;
    m_gapUnresolved.insert(convId);
    maybeAutoStartMobileSync();
    maybeOfferGapSync();
}

void ZaloClient::maybeOfferGapSync() {
    // With auto sync on, the gap prompt only appears once that attempt failed.
    if (m_autoSyncOnStartup && !m_autoSyncFailed) return;
    if (!m_isLoggedIn || m_myUid.isEmpty() || m_showSyncPrompt || m_gapSyncPromptShown) return;
    if (m_gapUnresolved.isEmpty()) return;
    if (m_mobileSyncState != 0 && m_mobileSyncState != 5
        && m_mobileSyncState != Sync::MobileHistorySync::PartialDone) return;
    if (!cacheUsable() || m_offlineStore->metaValue(QStringLiteral("phone_history_synced")) != QLatin1String("1")) {
        return;
    }
    m_gapSyncPromptShown = true;
    m_gapSyncPromptActive = true;
    m_showSyncPrompt = true;
    emit syncPromptChanged();
}

void ZaloClient::applyReadPoints(const QJsonArray& clearUnreads) {
    m_conversationModel->beginBatch();
    if (m_offlineStore) m_offlineStore->beginBatch();
    const auto batch = qScopeGuard([this]() {
        if (m_offlineStore) m_offlineStore->endBatch();
        m_conversationModel->endBatch();
    });
    for (const QJsonValue& v : clearUnreads) {
        const QJsonObject e = v.toObject();
        if (e.value("type").toInt() == 2 && e.contains("sct")) continue;
        const QString id = idOf(e.value("idTo"));
        const QString point = idOf(e.value("lastMsgId"));
        if (id.isEmpty() || id == "0" || point.isEmpty() || point == "0") continue;
        const QJsonValue g = e.value("isGroup");
        const bool isGroup = g.toBool() || g.toInt() == 1 || isGroupThread(id);
        advanceReadPoint(id, point);
        if (!m_conversationModel->contains(id)) {
            if (isGroup) continue;
            ensureConversation(id, false);
        }
        if (id == m_currentConvId || m_markedUnread.contains(id)) continue;

        const auto conv = m_conversationModel->conversation(id);
        const int serverIncoming = m_messageModel->countIncomingAfter(id, point);
        if (conv.unreadCount == 0) {
            if (serverIncoming > 0) sendSeenFor(id, isGroup);
            continue;
        }

        int unread = -1;
        if (m_messageModel->threadSize(id) > 0) {
            unread = m_messageModel->countIncomingAfter(id, QString::number(readPointOf(id)));
        } else if (m_offlineStore) {
            unread = m_offlineStore->countIncomingAfter(id, readPointOf(id));
        }
        if (unread < 0 || unread >= conv.unreadCount) continue;
        m_conversationModel->setUnreadCount(id, unread);
        if (unread == 0 && m_notifications) m_notifications->close(QStringLiteral("thread:") + id);
        if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(id));
    }
}

qulonglong ZaloClient::readPointOf(const QString& convId) {
    if (!m_readPointsLoaded) {
        m_readPointsLoaded = true;
        if (m_offlineStore) {
            const auto stored = m_offlineStore->loadReadPoints();
            for (auto it = stored.cbegin(); it != stored.cend(); ++it) {
                bool ok = false;
                const qulonglong point = it.value().toULongLong(&ok);
                if (ok && point > 0) m_readPoints.insert(it.key(), qMax(point, m_readPoints.value(it.key())));
            }
        }
    }
    return m_readPoints.value(convId, 0);
}

bool ZaloClient::advanceReadPoint(const QString& convId, const QString& msgId) {
    bool ok = false;
    const qulonglong point = msgId.toULongLong(&ok);
    if (convId.isEmpty() || !ok || point == 0 || point <= readPointOf(convId)) return false;
    m_readPoints.insert(convId, point);
    if (m_offlineStore) m_offlineStore->saveReadPoint(convId, QString::number(point));
    return true;
}

void ZaloClient::resetReadPoints() {
    m_readPoints.clear();
    m_readPointsLoaded = false;
    m_readPointSyncRetries = 0;
    m_readPointSyncInFlight = 0;
    m_readPointSyncPending = false;
    if (m_readPointSyncTimer) m_readPointSyncTimer->stop();
}

void ZaloClient::scheduleReadPointSync(int delayMs) {
    if (!m_readPointSyncTimer || !m_isLoggedIn) return;
    if (m_readPointSyncTimer->isActive() && m_readPointSyncTimer->remainingTime() <= delayMs) return;
    if (!m_readPointSyncTimer->isActive()) m_readPointSyncFirstAsk.start();
    m_readPointSyncTimer->start(delayMs);
}

void ZaloClient::syncReadPoints() {
    if (!m_isLoggedIn) return;
    if (m_readPointSyncInFlight > 0) {
        m_readPointSyncPending = true;
        return;
    }
    QStringList groups;
    QStringList users;
    const QString cloudId = myCloudId();
    for (const auto& c : m_conversationModel->conversations()) {
        if (c.unreadCount <= 0 || c.id.isEmpty() || c.id == QLatin1String("0") || m_markedUnread.contains(c.id)) continue;
        if (c.id == cloudId) continue;
        (c.isGroup || isGroupThread(c.id) ? groups : users).append(c.id);
    }
    if (groups.isEmpty() && users.isEmpty()) return;
    constexpr int kBatch = 50;
    const QString owner = m_myUid;
    const quint64 gen = m_logoutGen;
    for (int i = 0; i * kBatch < qMax(groups.size(), users.size()); ++i) {
        ++m_readPointSyncInFlight;
        m_apiClient->session()->fetchLastSeen(groups.mid(i * kBatch, kBatch), users.mid(i * kBatch, kBatch),
            [this, owner, gen](bool ok, const QJsonValue& data, const QString&, int) {
                if (owner != m_myUid || gen != m_logoutGen || !m_isLoggedIn) return;
                if (m_readPointSyncInFlight > 0) --m_readPointSyncInFlight;
                if (m_readPointSyncInFlight == 0 && m_readPointSyncPending) {
                    m_readPointSyncPending = false;
                    scheduleReadPointSync(0);
                }
                if (!ok) {
                    if (m_readPointSyncRetries < 3) {
                        ++m_readPointSyncRetries;
                        scheduleReadPointSync(30000);
                    }
                    return;
                }
                m_readPointSyncRetries = 0;
                QJsonObject obj = data.toObject();
                if (data.isString()) obj = QJsonDocument::fromJson(data.toString().toUtf8()).object();
                applyReadPoints(ZaloSession::readPointsOf(obj));
            });
    }
}

void ZaloClient::showMessageNotification(const QString& threadId, const QString& title, const QString& body) {
    Platform::DesktopNotifications::Request request;
    const bool hide = m_antiPeeking || m_appLock->locked();
    request.title = hide || title.isEmpty() ? QStringLiteral("Sen") : title;
    request.body = hide ? L("Bạn có tin nhắn mới", "You have a new message") : Models::leftWhole(body, 200);
    request.category = QStringLiteral("im.received");
    request.actions = {{QStringLiteral("default"), L("Mở", "Open")},
                       {QStringLiteral("mark-read"), L("Đánh dấu đã đọc", "Mark as read")}};
    request.inlineReply = !m_appLock->locked();
    request.replyPlaceholder = L("Trả lời…", "Reply…");
    m_notifications->show(QStringLiteral("thread:") + threadId, request);
}

void ZaloClient::onNotificationAction(const QString& key, const QString& action, const QString& activationToken) {
    const bool locked = m_appLock && m_appLock->locked();
    if (key == QLatin1String("call")) {
        if (action == QLatin1String("answer") && !locked) m_calls->accept();
        else if (action == QLatin1String("decline")) m_calls->reject();
        if (action != QLatin1String("decline")) emit windowActivationRequested(activationToken);
        return;
    }
    if (key.startsWith(QLatin1String("reaction:"))) {
        const QString rest = key.mid(9);
        const int split = rest.lastIndexOf(QLatin1Char(':'));
        if (split <= 0) return;
        const QString convId = rest.left(split);
        const QString msgId = rest.mid(split + 1);
        if (m_currentNavigationTab != QLatin1String("messages")) setCurrentNavigationTab(QStringLiteral("messages"));
        openConversationById(convId);
        emit windowActivationRequested(activationToken);
        QPointer<ZaloClient> self(this);
        QTimer::singleShot(300, this, [self, convId, msgId]() {
            if (self && self->m_currentConvId == convId) emit self->reactionJumpRequested(msgId);
        });
        return;
    }
    if (key.startsWith(QLatin1String("friend_request:"))) {
        const QString uid = key.mid(15);
        if (action == QLatin1String("accept") && !locked && !uid.isEmpty()) {
            acceptFriendRequest(uid);
        }
        openFriendRequests();
        emit windowActivationRequested(activationToken);
        return;
    }
    if (!key.startsWith(QLatin1String("thread:"))) return;
    const QString convId = key.mid(7);
    if (action == QLatin1String("mark-read")) {
        if (locked || needsHiddenPin(convId)) return;
        markThreadRead(convId);
        m_notifications->close(key);
        return;
    }
    if (m_currentNavigationTab != QLatin1String("messages")) setCurrentNavigationTab(QStringLiteral("messages"));
    openConversationById(convId);
    emit windowActivationRequested(activationToken);
}

void ZaloClient::sendVoiceMessage(const QString& convId, const QString& filePath, int durationMs) {
    if (convId.isEmpty() || filePath.isEmpty()) return;
    const bool isGroup = isGroupThread(convId);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Models::MessageItem local = newLocalOutgoingItem(convId, now);
    local.messageType = QStringLiteral("voice");
    local.text = L("Tin nhắn thoại", "Voice message");
    local.href = QUrl::fromLocalFile(filePath).toString();
    local.extra = QVariantMap{{"durationMs", durationMs}};
    local.senderAvatar = m_userAvatar;
    m_messageModel->mergeMessages(convId, {local});
    m_conversationModel->recordMessage(convId, L("[Tin nhắn thoại]", "[Voice message]"), L("Bạn: ", "You: "), local.ts, false);
    if (!m_isLoggedIn) {
        m_messageModel->setStatus(convId, local.id, QStringLiteral("failed"));
        emit notice(L("Đang ngoại tuyến nên chưa gửi được tin nhắn thoại.", "You're offline, so the voice message wasn't sent."));
        return;
    }
    const QString localId = local.id;
    const qint64 ttl = m_autoDeleteTtl.value(convId, 0);
    m_apiClient->session()->sendVoice(convId, isGroup, filePath, local.cliMsgId,
        [this, convId, localId](bool ok, const QJsonValue&, const QString& error, int code) {
            m_messageModel->setStatus(convId, localId, ok ? QStringLiteral("sent") : QStringLiteral("failed"));
            if (!ok) emit notice(L("Chưa gửi được tin nhắn thoại: ", "Voice message not sent: ") + friendlyError(error, code));
        }, ttl);
}

void ZaloClient::setDraft(const QString& convId, const QString& text) {
    setDraftWithMentions(convId, text, {});
}

void ZaloClient::setDraftWithMentions(const QString& convId, const QString& text, const QVariantList& mentions) {
    if (convId.isEmpty()) return;
    const QString clean = text.trimmed().isEmpty() || !composerLockReasonFor(convId).isEmpty() ? QString() : text;
    const QVariantList tags = cleanDraftMentions(clean, mentions);
    const bool sameText = draftFor(convId) == clean;
    const bool sameTags = m_draftMentions.value(convId) == tags;
    if (sameText && sameTags) return;
    if (!sameText) m_draftAndReplyLaterStore->setDraft(convId, clean);
    if (tags.isEmpty()) m_draftMentions.remove(convId);
    else m_draftMentions.insert(convId, tags);
    if (m_myUid.isEmpty() || (tags.isEmpty() && sameTags)) return;
    QSettings settings;
    settings.beginGroup(draftMentionsGroup(m_myUid));
    if (tags.isEmpty()) settings.remove(convId);
    else settings.setValue(convId, draftMentionsJson(clean, tags));
}

void ZaloClient::saveComposerDraft(const QString& convId, const QString& text) {
    setDraftWithMentions(convId, text, m_composer ? m_composer->mentionsFor(text) : QVariantList());
}

QVariantList ZaloClient::currentMembersOnly(const QString& convId, const QVariantList& mentions) const {
    const GroupRoster roster = m_groupRosters.value(convId);
    const int total = m_groups.value(convId).memberCount;
    if (mentions.isEmpty() || total <= 0 || roster.members.size() < total) return mentions;
    QVariantList out;
    for (const QVariant& v : mentions) {
        const QString uid = v.toMap().value(QStringLiteral("uid")).toString();
        if (uid == QLatin1String("-1") || roster.members.contains(uid)) out.append(v);
    }
    return out;
}

void ZaloClient::restoreDraftMentions(const QString& convId) {
    if (!m_composer) return;
    m_composer->setMentions(isGroupThread(convId) ? currentMembersOnly(convId, m_draftMentions.value(convId)) : QVariantList());
}

void ZaloClient::dropLockedDraft(const QString& convId) {
    if (!draftFor(convId).isEmpty() && !composerLockReasonFor(convId).isEmpty()) setDraft(convId, QString());
}

QString ZaloClient::draftFor(const QString& convId) const {
    return m_draftAndReplyLaterStore->draftFor(convId);
}

void ZaloClient::loadDrafts() {
    m_draftAndReplyLaterStore->loadDrafts();
    m_draftMentions.clear();
    if (m_myUid.isEmpty()) return;
    QSettings settings;
    settings.beginGroup(draftMentionsGroup(m_myUid));
    for (const QString& convId : settings.childKeys()) {
        const QVariantList tags = draftMentionsFromJson(draftFor(convId), settings.value(convId).toString());
        if (tags.isEmpty()) settings.remove(convId);
        else m_draftMentions.insert(convId, tags);
    }
}

void ZaloClient::selectAdjacentConversation(int delta) {
    const QString id = m_conversationModel->adjacentId(m_currentConvId, delta);
    if (!id.isEmpty() && id != m_currentConvId) openConversationById(id);
}

void ZaloClient::openPinnedConversation(int n) {
    const QStringList pinned = m_conversationModel->pinnedIds();
    if (n >= 1 && n <= pinned.size()) openConversationById(pinned.at(n - 1));
}

void ZaloClient::openConversationById(const QString& id) {
    if (id.isEmpty()) return;
    if (needsHiddenPin(id)) {
        requestHiddenFlow(QStringLiteral("open"), id, false);
        return;
    }
    const auto conv = m_conversationModel->conversation(id);
    const Profile p = m_users.value(id);
    const QString name = !conv.name.isEmpty() ? conv.name : p.name;
    const QString avatar = !conv.avatarUrl.isEmpty() ? conv.avatarUrl : p.avatar;
    selectConversation(id, name, avatar);
}

void ZaloClient::markConversationRead(const QString& convId) {
    if (convId.isEmpty()) return;
    mergeCachedThread(convId);
    markThreadRead(convId);
    m_notifications->close(QStringLiteral("thread:") + convId);
}

int ZaloClient::markAllConversationsRead() {
    const QStringList ids = m_conversationModel->visibleUnreadIds();
    m_conversationModel->beginBatch();
    if (m_offlineStore) m_offlineStore->beginBatch();
    const auto batch = qScopeGuard([this]() {
        if (m_offlineStore) m_offlineStore->endBatch();
        m_conversationModel->endBatch();
    });
    for (const QString& id : ids) {
        markThreadRead(id);
        m_notifications->close(QStringLiteral("thread:") + id);
    }
    return int(ids.size());
}

void ZaloClient::consumeMention(const QString& msgId) {
    if (m_currentMentionIds.removeAll(msgId) > 0) emit currentMentionsChanged();
}

void ZaloClient::collectCurrentMentions(const QString& convId, int unreadCount) {
    QStringList ids;
    if (unreadCount > 0 && !m_myUid.isEmpty()) {
        const auto& thread = m_messageModel->threadOf(convId);
        int seen = 0;
        for (auto it = thread.crbegin(); it != thread.crend() && seen < unreadCount; ++it) {
            if (it->isMine) continue;
            ++seen;
            for (const auto& men : it->mentions) {
                if (men.uid == m_myUid || men.uid == QLatin1String("-1")) {
                    ids.prepend(it->id);
                    break;
                }
            }
        }
    }
    if (ids != m_currentMentionIds) {
        m_currentMentionIds = ids;
        emit currentMentionsChanged();
    }
}

void ZaloClient::markThreadRead(const QString& convId) {
    if (convId.isEmpty()) return;
    QVector<Models::MessageItem> coldRows;
    QHash<QString, QJsonObject> coldRaws;
    const QVector<Models::MessageItem>* rows = &m_messageModel->threadOf(convId);
    const QHash<QString, QJsonObject>* raws = &m_rawMessages;
    if (rows->isEmpty() && cacheUsable()) {
        coldRows = m_offlineStore->loadMessages(convId, &coldRaws, 50);
        rows = &coldRows;
        raws = &coldRaws;
    }
    qulonglong newest = 0;
    for (const auto& m : *rows) {
        bool ok = false;
        const qulonglong id = m.id.toULongLong(&ok);
        if (ok && id > newest) newest = id;
    }
    if (newest > 0) advanceReadPoint(convId, QString::number(newest));
    m_conversationModel->clearUnread(convId);
    if (m_offlineStore) m_offlineStore->saveConversation(m_conversationModel->conversation(convId));
    if (m_markedUnread.contains(convId)) toggleUnreadMark(convId);
    sendSeenFor(convId, isGroupThread(convId), *rows, *raws);
}

QVariantList ZaloClient::scheduledMessages() const {
    return m_scheduler->entriesFor(m_currentConvId);
}

bool ZaloClient::scheduleMessage(const QString& text, qint64 sendAtMs) {
    const bool isGroup = currentConversationIsGroup();
    const QJsonArray mentions = isGroup && m_composer
        ? composerMentions(currentMembersOnly(m_currentConvId, m_composer->mentionCopyFor(text)), leadingSpaces(text),
                           text.trimmed().size())
        : QJsonArray();
    QString error;
    if (!m_scheduler->schedule(m_currentConvId, isGroup, text, sendAtMs, &error, mentions)) {
        if (error == QLatin1String("past")) emit notice(L("Hãy chọn thời điểm ở tương lai.", "Pick a time in the future."));
        return false;
    }
    emit notice(L("Đã hẹn giờ gửi lúc %1. Sen cần đang mở để gửi.", "Scheduled for %1. Sen must be running to send it.")
                    .arg(QDateTime::fromMSecsSinceEpoch(sendAtMs).toString("HH:mm dd/MM")));
    return true;
}

void ZaloClient::cancelScheduledMessage(const QString& id) {
    m_scheduler->cancel(id);
}

void ZaloClient::retryScheduledMessage(const QString& id) {
    m_scheduler->retry(id);
}

}

namespace Sen::Core::Network {

void ZaloClient::probeThreadHistory(const QString& threadId, const QString& cursor) {
    QJsonObject map;
    map.insert(threadId + QStringLiteral("_0"), cursor.isEmpty() ? QStringLiteral("1") : cursor);
    m_apiClient->session()->fetchLastMessagesWithMap(map, [threadId, cursor](bool ok, const QJsonValue& data,
                                                                            const QString& err, int code) {
        const QJsonObject obj = data.toObject();
        fprintf(stderr, "[sync] probe thread=%s cursor=%s ok=%d code=%d err=%s msgs=%d pageMsgs=%d groupMsgs=%d\n",
                qPrintable(threadId), qPrintable(cursor), ok ? 1 : 0, code, qPrintable(err),
                obj.value("msgs").toArray().size(), obj.value("pageMsgs").toArray().size(),
                obj.value("groupMsgs").toArray().size());
    });
}

} // namespace Sen::Core::Network

namespace Sen::Core::Network {

void ZaloClient::debugApiCall(const QString& service, const QString& path, const QString& paramsJson) {
    if (!m_isLoggedIn || !m_apiClient || !m_apiClient->session()) {
        emit debugApiResult(QStringLiteral("{\"error\":\"not_logged_in\"}"));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(paramsJson.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        emit debugApiResult(QStringLiteral("{\"error\":\"bad_json\"}"));
        return;
    }
    m_apiClient->session()->apiGet(service, path, doc.object(),
        [this](bool ok, const QJsonValue& data, const QString& error, int code) {
            QJsonObject out{
                {"ok", ok}, {"code", code}, {"error", error},
                {"data", QString::fromUtf8(QJsonDocument(data.toObject()).toJson(QJsonDocument::Compact))},
            };
            emit debugApiResult(QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
        });
}

} // namespace Sen::Core::Network
