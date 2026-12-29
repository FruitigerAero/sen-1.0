#include "deep_link.h"

#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

namespace Sen::Core::Network {

namespace {

constexpr qsizetype kMaxLinkLength = 2048;

bool isZaloHost(const QString& host) {
    static const QSet<QString> hosts{QStringLiteral("zalo.me"), QStringLiteral("www.zalo.me"),
                                     QStringLiteral("chat.zalo.me"), QStringLiteral("zaloapp.com"),
                                     QStringLiteral("chat.zaloapp.com")};
    return hosts.contains(host);
}

QString phoneDigits(QString value) {
    value.remove(QLatin1Char(' ')).remove(QLatin1Char('-')).remove(QLatin1Char('.'));
    if (value.startsWith(QLatin1Char('+'))) value.remove(0, 1);
    static const QRegularExpression re(QStringLiteral(R"(^\d{8,15}$)"));
    return re.match(value).hasMatch() ? value : QString();
}

QString username(const QString& value) {
    static const QRegularExpression re(QStringLiteral(R"(^[\p{L}\p{N}._-]{1,64}$)"));
    const QString trimmed = value.trimmed();
    return re.match(trimmed).hasMatch() ? trimmed : QString();
}

QString threadId(const QString& value) {
    static const QRegularExpression re(QStringLiteral(R"(^\d{1,24}$)"));
    return re.match(value.trimmed()).hasMatch() ? value.trimmed() : QString();
}

QString groupCode(const QString& value) {
    static const QRegularExpression re(QStringLiteral(R"(^[A-Za-z0-9_-]{4,64}$)"));
    return re.match(value).hasMatch() ? value : QString();
}

DeepLink make(DeepLink::Kind kind, const QString& value, bool openChat) {
    if (value.isEmpty()) return {};
    return DeepLink{kind, value, openChat};
}

QString cleanPath(const QUrl& url) {
    QString path = url.path(QUrl::FullyDecoded);
    while (path.startsWith(QStringLiteral("//"))) path.remove(0, 1);
    while (path.size() > 1 && path.endsWith(QLatin1Char('/'))) path.chop(1);
    return path;
}

DeepLink parseHosted(const QUrl& url) {
    const QString path = cleanPath(url);
    static const QRegularExpression typed(QStringLiteral(R"(^/(g|phone)[/=]([^/]+)$)"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (const auto m = typed.match(path); m.hasMatch()) {
        const QString type = m.captured(1).toLower();
        if (type == QLatin1String("g")) {
            const QString code = groupCode(m.captured(2));
            return make(DeepLink::Kind::GroupInvite, code.isEmpty() ? QString() : QStringLiteral("https://zalo.me/g/") + code,
                        false);
        }
        return make(DeepLink::Kind::Phone, phoneDigits(m.captured(2)), false);
    }
    static const QRegularExpression createGroup(QStringLiteral(R"(^/creategroup$)"), QRegularExpression::CaseInsensitiveOption);
    if (createGroup.match(path).hasMatch()) return DeepLink{DeepLink::Kind::CreateGroup, QString(), false};
    static const QRegularExpression numeric(QStringLiteral(R"(^/\+?(\d{8,13})$)"));
    if (const auto m = numeric.match(path); m.hasMatch()) return make(DeepLink::Kind::Phone, m.captured(1), false);
    return {};
}

DeepLink parseConversation(const QUrl& url) {
    const QUrlQuery query(url);
    if (query.hasQueryItem(QStringLiteral("phone")))
        return make(DeepLink::Kind::Phone, phoneDigits(query.queryItemValue(QStringLiteral("phone"), QUrl::FullyDecoded)), true);
    if (query.hasQueryItem(QStringLiteral("username")))
        return make(DeepLink::Kind::Username, username(query.queryItemValue(QStringLiteral("username"), QUrl::FullyDecoded)),
                    true);
    if (query.hasQueryItem(QStringLiteral("id")))
        return make(DeepLink::Kind::Thread, threadId(query.queryItemValue(QStringLiteral("id"), QUrl::FullyDecoded)), true);
    return {};
}

QString singleSegment(const QUrl& url) {
    const QString path = cleanPath(url);
    if (!path.startsWith(QLatin1Char('/'))) return QString();
    const QString segment = path.mid(1);
    return segment.contains(QLatin1Char('/')) ? QString() : segment;
}

}

DeepLink DeepLink::parse(const QString& raw) {
    const QString text = raw.trimmed();
    if (text.isEmpty() || text.size() > kMaxLinkLength) return {};
    const QUrl url(text, QUrl::StrictMode);
    if (!url.isValid() || !url.userInfo().isEmpty() || url.port() != -1) return {};
    const QString scheme = url.scheme().toLower();
    const QString host = url.host().toLower();
    if (scheme == QLatin1String("zalo")) {
        if (host == QLatin1String("conversation")) return parseConversation(url);
        if (host == QLatin1String("phone")) return make(Kind::Phone, phoneDigits(singleSegment(url)), false);
        if (host == QLatin1String("username")) return make(Kind::Username, username(singleSegment(url)), true);
        if (isZaloHost(host)) return parseHosted(url);
        return {};
    }
    if (scheme == QLatin1String("http") || scheme == QLatin1String("https")) {
        if (isZaloHost(host)) return parseHosted(url);
    }
    return {};
}

bool DeepLink::isLaunchUrl(const QString& raw) {
    const QString text = raw.trimmed();
    if (text.startsWith(QStringLiteral("zalo:"), Qt::CaseInsensitive)) return text.size() <= kMaxLinkLength;
    return parse(text).isValid();
}

}
