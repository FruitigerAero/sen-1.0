#pragma once

#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <algorithm>

namespace Sen::Core::Network {

inline bool isBareMediaUrl(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return false;
    if (std::any_of(s.begin(), s.end(), [](QChar c) { return c.isSpace(); })) return false;
    if (s.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
        || s.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)
        || s.startsWith(QLatin1String("file://"), Qt::CaseInsensitive)
        || s.startsWith(QLatin1String("www."), Qt::CaseInsensitive)) {
        return true;
    }
    for (const QLatin1String host : {
             QLatin1String("zdn.vn"),
             QLatin1String("zadn.vn"),
             QLatin1String("zaloapp.com"),
             QLatin1String("zalo.me"),
             QLatin1String("dlmd.me"),
             QLatin1String("dlfl.vn"),
             QLatin1String("dlfl.me"),
         }) {
        if (s.contains(host, Qt::CaseInsensitive)) return true;
    }
    static const QRegularExpression domainPath(
        QStringLiteral("^[a-z0-9-]+(\\.[a-z0-9-]+)*\\.[a-z]{2,}/\\S*$"),
        QRegularExpression::CaseInsensitiveOption);
    return domainPath.match(s).hasMatch();
}

inline bool isBareLocalMediaPath(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty() || s.contains(QLatin1Char('\n')) || s.contains(QLatin1Char('\r'))) return false;
    const bool noSpaces = !std::any_of(s.begin(), s.end(), [](QChar c) { return c.isSpace(); });
    if (noSpaces) {
        for (const QLatin1String scheme : {
                 QLatin1String("file://"),
                 QLatin1String("content://"),
                 QLatin1String("android.resource://"),
                 QLatin1String("assets-library://"),
                 QLatin1String("ph://"),
             }) {
            if (s.startsWith(scheme, Qt::CaseInsensitive)) return true;
        }
    }
    auto hasMediaOrCacheExt = [](const QString& p) {
        for (const QLatin1String ext : {
                 QLatin1String(".jpg"), QLatin1String(".jpeg"), QLatin1String(".png"),
                 QLatin1String(".webp"), QLatin1String(".gif"), QLatin1String(".heic"),
                 QLatin1String(".heif"), QLatin1String(".jxl"), QLatin1String(".avif"),
                 QLatin1String(".jfif"), QLatin1String(".bmp"), QLatin1String(".mp4"),
                 QLatin1String(".mov"), QLatin1String(".webm"), QLatin1String(".mkv"),
                 QLatin1String(".avi"), QLatin1String(".3gp"), QLatin1String(".m4v"),
                 QLatin1String(".tmp"), QLatin1String(".dat"), QLatin1String(".enc"),
             }) {
            if (p.endsWith(ext, Qt::CaseInsensitive)) return true;
        }
        return false;
    };
    auto hasDeviceAppMarker = [](const QString& p) {
        for (const QLatin1String marker : {
                 QLatin1String("com.zing.zalo"),
                 QLatin1String("/semicache/"),
                 QLatin1String("/chat_small_file_dl/"),
                 QLatin1String("/android/data/"),
                 QLatin1String("/android/media/"),
                 QLatin1String("/containers/data/application/"),
                 QLatin1String("zalopc"),
             }) {
            if (p.contains(marker, Qt::CaseInsensitive)) return true;
        }
        return false;
    };
    if (s.startsWith(QLatin1Char('/'))) {
        if (s.count(QLatin1Char('/')) < 2) return false;
        if (hasDeviceAppMarker(s)) return true;
        if (noSpaces && hasMediaOrCacheExt(s)) return true;
        for (const QLatin1String prefix : {
                 QLatin1String("/storage/"),
                 QLatin1String("/sdcard/"),
                 QLatin1String("/mnt/sdcard/"),
                 QLatin1String("/data/user/"),
                 QLatin1String("/data/data/"),
                 QLatin1String("/var/mobile/"),
                 QLatin1String("/private/var/"),
                 QLatin1String("/users/"),
                 QLatin1String("/home/"),
                 QLatin1String("/tmp/"),
                 QLatin1String("/dcim/"),
                 QLatin1String("/pictures/"),
             }) {
            if (s.startsWith(prefix, Qt::CaseInsensitive) && (noSpaces || hasMediaOrCacheExt(s))) return true;
        }
        return false;
    }
    if (s.size() >= 4 && s[0].isLetter() && s[1] == QLatin1Char(':')
        && (s[2] == QLatin1Char('\\') || s[2] == QLatin1Char('/'))) {
        return hasDeviceAppMarker(s) || hasMediaOrCacheExt(s);
    }
    return false;
}

inline QString sanitizeMediaCaption(const QString& raw, const QStringList& mediaUrls = {}) {
    auto isJunkWhole = [&](const QString& s) -> bool {
        if (s.isEmpty()) return true;
        if (s.startsWith(QLatin1Char('{')) && s.endsWith(QLatin1Char('}'))) return true;
        if (s == QLatin1String("sendBubbleMessage") || s == QLatin1String("renewMedia")) return true;
        for (const QString& ph : {
                 QStringLiteral("[Hình ảnh]"),
                 QStringLiteral("[Photo]"),
                 QStringLiteral("[Video]"),
                 QStringLiteral("[GIF]"),
                 QStringLiteral("[Sticker]"),
                 QStringLiteral("[Ảnh]"),
                 QStringLiteral("[Tệp]"),
                 QStringLiteral("[File]"),
                 QStringLiteral("[Voice]"),
                 QStringLiteral("[Tin nhắn thoại]"),
             }) {
            if (s.compare(ph, Qt::CaseInsensitive) == 0) return true;
        }
        for (const QString& u : mediaUrls) {
            const QString ut = u.trimmed();
            if (!ut.isEmpty() && s.compare(ut, Qt::CaseInsensitive) == 0) return true;
        }
        return false;
    };

    const QString trimmed = raw.trimmed();
    if (isJunkWhole(trimmed)) return {};

    auto isUrlLine = [&](const QString& line) -> bool {
        const QString s = line.trimmed();
        if (s.isEmpty()) return false;
        for (const QString& u : mediaUrls) {
            const QString ut = u.trimmed();
            if (!ut.isEmpty() && s.compare(ut, Qt::CaseInsensitive) == 0) return true;
        }
        return isBareMediaUrl(s) || isBareLocalMediaPath(s);
    };

    const QStringList lines = trimmed.split(QLatin1Char('\n'));
    QStringList kept;
    kept.reserve(lines.size());
    for (const QString& line : lines) {
        if (!isUrlLine(line)) kept.append(line);
    }
    const QString joined = kept.join(QLatin1Char('\n')).trimmed();
    if (isJunkWhole(joined)) return {};
    return joined;
}

}
