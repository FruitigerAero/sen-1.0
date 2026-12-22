#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QUrl>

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
inline constexpr qint64 kMaxChecksumBytes = 1024LL * 1024;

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

inline QJsonValue parseMaybeJsonString(const QJsonValue& value) {
    if (!value.isString()) return value;
    const QJsonDocument doc = QJsonDocument::fromJson(value.toString().toUtf8());
    if (doc.isObject()) return doc.object();
    if (doc.isArray()) return doc.array();
    return value;
}

} // namespace Sen::Core::Network::Detail
