#pragma once

#include <QByteArray>
#include <QFileInfo>
#include <QJsonArray>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>
#include <utility>

namespace Sen::Core::Network::Detail {

// Small protocol helpers shared by the session core and the upload/media
// translation units.  They are header-inline so there is a single definition
// without introducing another linker-visible symbol.
inline QString compactJson(const QJsonObject& obj) {
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

inline QString compactJsonArray(const QJsonArray& arr) {
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

inline QByteArray encodeQuery(const QList<QPair<QString, QString>>& items) {
    QByteArray out;
    for (const auto& item : items) {
        if (!out.isEmpty()) out.append('&');
        out.append(QUrl::toPercentEncoding(item.first));
        out.append('=');
        out.append(QUrl::toPercentEncoding(item.second));
    }
    return out;
}

inline constexpr qint64 kMaxJsonReplyBytes = 32LL * 1024 * 1024;

inline bool replyTooLarge(qint64 received, qint64 total, qint64 cap) {
    return received > cap || (total > 0 && total > cap);
}

// Abort a reply whose body grows past cap instead of buffering it whole
// for readAll(); the failure surfaces as a normal reply error to callers.
inline void capReplySize(QNetworkReply* reply, qint64 cap) {
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, cap](qint64 received, qint64 total) {
        if (replyTooLarge(received, total, cap)) reply->abort();
    });
}

inline QString sanitizeUploadFilename(const QString& name) {
    QString out;
    out.reserve(name.size());
    for (const QChar c : name) {
        const ushort u = c.unicode();
        if (u < 0x20 || u == 0x7f || c == QLatin1Char('"') || c == QLatin1Char('\\')) continue;
        out.append(c);
    }
    return out.isEmpty() ? QStringLiteral("file") : out;
}

struct ApiBuild {
    int type{0};
    int version{0};
};

inline std::optional<ApiBuild> parseApiBuild(const QString& script, const QString& bundleName) {
    static const QRegularExpression versionRe(QStringLiteral(R"(\bapiVersion:(\d+))"));
    static const QRegularExpression typeRe(
        QStringLiteral(R"(\bapiType:(?:"embed"===__ZaBUNDLENAME__\?(\d+):(\d+)|(\d+)))"));
    const QRegularExpressionMatch versionMatch = versionRe.match(script);
    const QRegularExpressionMatch typeMatch = typeRe.match(script);
    if (!versionMatch.hasMatch() || !typeMatch.hasMatch()) return std::nullopt;
    const QString literal = typeMatch.captured(3);
    const bool embed = bundleName.toLower() == QLatin1String("embed");
    const QString picked = literal.isEmpty() ? (embed ? typeMatch.captured(1) : typeMatch.captured(2)) : literal;
    const ApiBuild build{picked.toInt(), versionMatch.captured(1).toInt()};
    if (build.type <= 0 || build.version <= 0) return std::nullopt;
    return build;
}

inline QStringList chatBundleUrls(const QString& html,
                                  const QString& baseUrl = QStringLiteral("https://chat.zalo.me/")) {
    static const QRegularExpression scriptRe(QStringLiteral(R"(<script[^>]+src=["']([^"']+\.js)["'])"));
    static const QRegularExpression configRe(QStringLiteral(R"(/default-embed-render\.[0-9a-f]+\.js$)"));
    const QUrl base(baseUrl);
    QStringList configFirst;
    QStringList others;
    QRegularExpressionMatchIterator it = scriptRe.globalMatch(html);
    while (it.hasNext()) {
        const QUrl url = base.resolved(QUrl(it.next().captured(1)));
        if (!url.host().startsWith(QLatin1String("zalo-chat-static."))) continue;
        const QString href = url.toString();
        (configRe.match(href).hasMatch() ? configFirst : others).append(href);
    }
    return configFirst + others;
}

inline constexpr int kWsReconnectFirstMs = 5000;
inline constexpr int kWsReconnectMaxMs = 30000;
inline constexpr int kWsAuthCooldownFirstMs = 30000;
inline constexpr int kWsAuthCooldownMaxMs = 300000;
inline constexpr int kWsReconnectMaxShift = 3;
inline constexpr int kWsAuthCooldownMaxShift = 4;
inline constexpr int kWsHealthyResetMs = 10000;

inline QJsonObject expandVoiceUploadConfirmation(const QJsonObject& fileData) {
    QJsonObject out = fileData;
    if (!out.contains(QStringLiteral("amr")) && out.contains(QStringLiteral("5"))) {
        out.insert(QStringLiteral("amr"), out.value(QStringLiteral("5")));
    }
    if (!out.contains(QStringLiteral("aac")) && out.contains(QStringLiteral("6"))) {
        out.insert(QStringLiteral("aac"), out.value(QStringLiteral("6")));
    }
    return out;
}

inline bool isWsAuthRefusalCode(int code) {
    return code == 600 || code == -102;
}

inline int wsFrameErrorCode(const QJsonObject& frame) {
    const QJsonValue raw = frame.value(QStringLiteral("error_code"));
    if (raw.isDouble()) return int(raw.toInteger());
    if (raw.isString()) {
        bool ok = false;
        const int code = raw.toString().trimmed().toInt(&ok);
        return ok ? code : 0;
    }
    return 0;
}

inline int wsReconnectBaseMs(int attempt) {
    const int shift = qBound(0, attempt, kWsReconnectMaxShift);
    return qMin(kWsReconnectMaxMs, kWsReconnectFirstMs * (1 << shift));
}

inline int wsReconnectDelayMs(int attempt, int jitterMs) {
    const int half = wsReconnectBaseMs(attempt) / 2;
    return half + qBound(0, jitterMs, half);
}

inline int wsAuthCooldownMs(int refusals) {
    const int shift = qBound(0, refusals - 1, kWsAuthCooldownMaxShift);
    return qMin(kWsAuthCooldownMaxMs, kWsAuthCooldownFirstMs * (1 << shift));
}

inline bool hostMatchesDomain(const QString& host, QLatin1String domain) {
    return host == domain || (host.endsWith(domain) && host.size() > domain.size()
                              && host.at(host.size() - domain.size() - 1) == QLatin1Char('.'));
}

inline bool isAllowedCdnUrl(const QUrl& url) {
    if (!url.isValid() || !url.userInfo().isEmpty()) return false;
    const QString scheme = url.scheme().toLower();
    const QString host = url.host().toLower();
    if (host.isEmpty()) return false;
    const QString path = url.path().toLower();
    if (path.contains(QStringLiteral("/renewmedia"))) return false;
    if (scheme != QLatin1String("https")) return false;
    return hostMatchesDomain(host, QLatin1String("zdn.vn"))
        || hostMatchesDomain(host, QLatin1String("zadn.vn"))
        || hostMatchesDomain(host, QLatin1String("dlmd.me"))
        || hostMatchesDomain(host, QLatin1String("dlfl.vn"))
        || hostMatchesDomain(host, QLatin1String("dlfl.me"))
        || hostMatchesDomain(host, QLatin1String("zaloapp.com"))
        || hostMatchesDomain(host, QLatin1String("zalo.me"));
}

inline bool pathWithinRoots(const QString& path, const QStringList& roots) {
    const QString file = QFileInfo(path).canonicalFilePath();
    if (file.isEmpty()) return false;
    for (const QString& root : roots) {
        const QString base = QFileInfo(root).canonicalFilePath();
        if (!base.isEmpty() && file.startsWith(base + QLatin1Char('/'))) return true;
    }
    return false;
}

inline QJsonValue parseMaybeJsonString(const QJsonValue& value) {
    if (!value.isString()) return value;
    const QJsonDocument doc = QJsonDocument::fromJson(value.toString().toUtf8());
    if (doc.isObject()) return doc.object();
    if (doc.isArray()) return doc.array();
    return value;
}

} // namespace Sen::Core::Network::Detail
