#include "url_policy.h"

#include <QCoreApplication>
#include <QHostInfo>

namespace Sen::Core::Network {

namespace {

bool isPublicIPv4Bits(quint32 value) {
    struct Net {
        quint32 base;
        int bits;
    };
    static constexpr Net kBlocked[] = {
        {0x00000000u, 8},  {0x0A000000u, 8},  {0x64400000u, 10}, {0x7F000000u, 8},
        {0xA9FE0000u, 16}, {0xAC100000u, 12}, {0xC0000000u, 24}, {0xC0A80000u, 16},
        {0xC6120000u, 15}, {0xE0000000u, 4},  {0xF0000000u, 4},
    };
    for (const Net& net : kBlocked) {
        const quint32 mask = ~quint32(0) << (32 - net.bits);
        if ((value & mask) == (net.base & mask)) return false;
    }
    return true;
}

bool isReservedName(const QString& host) {
    return host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost"))
        || host.endsWith(QLatin1String(".local")) || host.endsWith(QLatin1String(".internal"))
        || host.endsWith(QLatin1String(".lan")) || host.endsWith(QLatin1String(".home.arpa"))
        || !host.contains(QLatin1Char('.'));
}

}

bool UrlPolicy::isWebUrl(const QUrl& url) {
    if (!url.isValid() || url.host().isEmpty()) return false;
    const QString scheme = url.scheme().toLower();
    return scheme == QLatin1String("http") || scheme == QLatin1String("https");
}

namespace {

bool startsLikePath(const QString& t) {
    return t.startsWith(QLatin1Char('/')) || t.startsWith(QLatin1Char('\\')) || t.startsWith(QLatin1Char('~'))
        || t.startsWith(QLatin1Char('.'));
}

bool isInternalScheme(const QString& scheme) {
    return scheme == QLatin1String("file") || scheme == QLatin1String("qrc") || scheme == QLatin1String("image")
        || scheme.size() == 1;
}

}

QString UrlPolicy::sanitizeRemoteReference(const QString& value) {
    const QString t = value.trimmed();
    if (t.isEmpty()) return {};
    if (startsLikePath(t)) return {};
    const QUrl u(t);
    const QString scheme = u.scheme().toLower();
    if (scheme.isEmpty()) {
        const QUrl guessed = QUrl::fromUserInput(t);
        if (isWebUrl(guessed) && guessed.host().contains(QLatin1Char('.'))) return guessed.toString();
        return {};
    }
    if (!u.isValid() || u.isLocalFile() || isInternalScheme(scheme)) return {};
    return t;
}

bool UrlPolicy::isLocalReference(const QString& value) {
    const QString t = value.trimmed();
    return !t.isEmpty() && sanitizeRemoteReference(t).isEmpty();
}

void UrlPolicy::sanitizeRemoteReferences(QString* mediaUrl, QString* href, QVariantMap* extra) {
    if (mediaUrl) *mediaUrl = sanitizeRemoteReference(*mediaUrl);
    if (href) *href = sanitizeRemoteReference(*href);
    if (!extra) return;
    const QString animatedKey = QStringLiteral("animatedUrl");
    if (!extra->contains(animatedKey)) return;
    const QString animated = sanitizeRemoteReference(extra->value(animatedKey).toString());
    if (animated.isEmpty()) extra->remove(animatedKey);
    else extra->insert(animatedKey, animated);
}

bool UrlPolicy::isPublicAddress(const QHostAddress& address) {
    if (address.isNull()) return false;
    if (address.protocol() == QAbstractSocket::IPv4Protocol) return isPublicIPv4Bits(address.toIPv4Address());
    if (address.protocol() != QAbstractSocket::IPv6Protocol) return false;

    const Q_IPV6ADDR v6 = address.toIPv6Address();
    auto allZero = [&v6](int from, int to) {
        for (int i = from; i < to; ++i) {
            if (v6[i] != 0) return false;
        }
        return true;
    };
    const bool mapped = v6[10] == 0xff && v6[11] == 0xff && allZero(0, 10);
    const bool nat64 = v6[0] == 0x00 && v6[1] == 0x64 && v6[2] == 0xff && v6[3] == 0x9b && allZero(4, 12);
    if (mapped || nat64) {
        const quint32 embedded = (quint32(v6[12]) << 24) | (quint32(v6[13]) << 16) | (quint32(v6[14]) << 8) | quint32(v6[15]);
        return isPublicIPv4Bits(embedded);
    }
    if (allZero(0, 15)) return false;
    if ((v6[0] & 0xFE) == 0xFC) return false;
    if (v6[0] == 0xFE && (v6[1] & 0xC0) == 0x80) return false;
    if (v6[0] == 0xFF) return false;
    if (v6[0] == 0x20 && v6[1] == 0x01 && v6[2] == 0x0D && v6[3] == 0xB8) return false;
    return true;
}

bool UrlPolicy::isAllowedRemoteLiteral(const QUrl& url) {
    if (!isWebUrl(url)) return false;
    const QString host = url.host().toLower();
    QHostAddress literal;
    if (literal.setAddress(host)) return isPublicAddress(literal);
    return !isReservedName(host);
}

void UrlPolicy::verifyRemoteHost(const QUrl& url, std::function<void(bool allowed)> done) {
    if (!isAllowedRemoteLiteral(url)) {
        done(false);
        return;
    }
    QHostAddress literal;
    if (literal.setAddress(url.host())) {
        done(true);
        return;
    }
    QObject* context = QCoreApplication::instance();
    if (!context) {
        done(false);
        return;
    }
    QHostInfo::lookupHost(url.host(), context, [done](const QHostInfo& info) {
        if (info.error() != QHostInfo::NoError || info.addresses().isEmpty()) {
            done(false);
            return;
        }
        for (const QHostAddress& address : info.addresses()) {
            if (!isPublicAddress(address)) {
                done(false);
                return;
            }
        }
        done(true);
    });
}

QUrl UrlPolicy::upgradeToHttps(const QUrl& url) {
    if (url.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) != 0) return url;
    QUrl out(url);
    out.setScheme(QStringLiteral("https"));
    if (out.port() == 80) out.setPort(-1);
    return out;
}

}
