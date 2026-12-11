#include "api_config.h"
#include "gif_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrlQuery>
#include <QUuid>

namespace Sen::Core::Network {

namespace {

const QString kApiBase = apiUrl("host.klipy");
constexpr auto kUserAgent = "Sen/1.0 (Linux)";

// KLIPY returns each item as file.{hd,md,sm,xs}.gif|webp|mp4|webm|jpg.
QJsonObject pickGifFormat(const QJsonObject& file, const QStringList& sizes) {
    for (const QString& size : sizes) {
        const QJsonObject format = file.value(size).toObject().value(QStringLiteral("gif")).toObject();
        if (!format.value(QStringLiteral("url")).toString().isEmpty()) return format;
    }
    return {};
}

QString pickGifUrl(const QJsonObject& file, const QStringList& sizes) {
    return pickGifFormat(file, sizes).value(QStringLiteral("url")).toString();
}

} // namespace

GifStore::GifStore(QObject* parent) : QObject(parent) {
    m_apiKey = QSettings("Sen", "SenApp").value("integrations/klipyApiKey").toString().trimmed();
}

void GifStore::setApiKey(const QString& key) {
    const QString trimmed = key.trimmed();
    if (m_apiKey == trimmed) return;
    m_apiKey = trimmed;
    QSettings("Sen", "SenApp").setValue("integrations/klipyApiKey", trimmed);
    emit apiKeyChanged();
    if (trimmed.isEmpty()) {
        m_results.clear();
        m_error.clear();
        emit resultsChanged();
    } else {
        loadTrending();
    }
}

void GifStore::setLoading(bool on) {
    if (m_loading == on) return;
    m_loading = on;
    emit loadingChanged();
}

void GifStore::fail(const QString& message) {
    m_error = message;
    m_results.clear();
    setLoading(false);
    emit resultsChanged();
}

QString GifStore::customerId() {
    QSettings settings("Sen", "SenApp");
    QString id = settings.value("integrations/klipyCustomerId").toString().trimmed();
    if (id.isEmpty()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue("integrations/klipyCustomerId", id);
    }
    return id;
}

QString GifStore::localeCode() {
    const QString name = QLocale::system().name(); // e.g. en_US
    const QString country = name.section(QLatin1Char('_'), 1, 1).toLower();
    return country.size() == 2 ? country : QStringLiteral("us");
}

void GifStore::loadTrending() {
    request(QStringLiteral("trending"), QString());
}

void GifStore::search(const QString& keyword) {
    const QString q = keyword.trimmed();
    m_query = q;
    if (q.isEmpty()) {
        loadTrending();
        return;
    }
    request(QStringLiteral("search"), q);
}

void GifStore::request(const QString& path, const QString& query) {
    if (m_apiKey.isEmpty()) {
        fail(QStringLiteral("missing_key"));
        return;
    }
    m_error.clear();
    m_query = query;
    const quint64 seq = ++m_seq;
    setLoading(true);

    QUrl url(kApiBase + QString::fromLatin1(QUrl::toPercentEncoding(m_apiKey))
             + QStringLiteral("/gifs/") + path);
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("page"), QStringLiteral("1"));
    q.addQueryItem(QStringLiteral("per_page"), QStringLiteral("30"));
    q.addQueryItem(QStringLiteral("customer_id"), customerId());
    q.addQueryItem(QStringLiteral("locale"), localeCode());
    q.addQueryItem(QStringLiteral("content_filter"), QStringLiteral("high"));
    q.addQueryItem(QStringLiteral("format_filter"), QStringLiteral("gif"));
    if (!query.isEmpty()) q.addQueryItem(QStringLiteral("q"), query);
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
    req.setTransferTimeout(12000);
    QNetworkReply* reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, seq]() {
        reply->deleteLater();
        if (seq != m_seq) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            // KLIPY answers an unknown/invalid app key with HTTP 404 and
            // {"result":false,"errors":{"message":["The provided API key is invalid."]}}.
            if (status == 400 || status == 401 || status == 403 || status == 404) fail(QStringLiteral("invalid_key"));
            else if (status == 429) fail(QStringLiteral("rate_limited"));
            else fail(QStringLiteral("network"));
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
        if (!root.value(QStringLiteral("result")).toBool(true)) {
            fail(QStringLiteral("invalid_key"));
            return;
        }
        const QJsonValue data = root.value(QStringLiteral("data"));
        const QJsonArray items = data.isArray() ? data.toArray()
                                                : data.toObject().value(QStringLiteral("data")).toArray();
        QVariantList out;
        for (const QJsonValue& value : items) {
            const QJsonObject item = value.toObject();
            const QJsonObject file = item.value(QStringLiteral("file")).toObject();
            const QString full = pickGifUrl(file, {QStringLiteral("hd"), QStringLiteral("md"),
                                                   QStringLiteral("sm"), QStringLiteral("xs")});
            if (full.isEmpty()) continue;
            const QString preview = pickGifUrl(file, {QStringLiteral("xs"), QStringLiteral("sm"),
                                                      QStringLiteral("md"), QStringLiteral("hd")});
            const QJsonObject format = pickGifFormat(file, {QStringLiteral("hd"), QStringLiteral("md"),
                                                            QStringLiteral("sm"), QStringLiteral("xs")});
            QString title = item.value(QStringLiteral("title")).toString().trimmed();
            if (title.isEmpty()) title = item.value(QStringLiteral("slug")).toString();
            out.append(QVariantMap{
                {QStringLiteral("id"), item.value(QStringLiteral("slug")).toString()},
                {QStringLiteral("slug"), item.value(QStringLiteral("slug")).toString()},
                {QStringLiteral("url"), full},
                {QStringLiteral("preview"), preview.isEmpty() ? full : preview},
                {QStringLiteral("title"), title},
                {QStringLiteral("width"), format.value(QStringLiteral("width")).toInt()},
                {QStringLiteral("height"), format.value(QStringLiteral("height")).toInt()},
            });
        }
        m_results = out;
        if (out.isEmpty()) m_error = QStringLiteral("empty");
        setLoading(false);
        emit resultsChanged();
    });
}

void GifStore::triggerShare(const QString& slug) {
    if (m_apiKey.isEmpty() || slug.isEmpty()) return;
    QUrl url(kApiBase + QString::fromLatin1(QUrl::toPercentEncoding(m_apiKey))
             + QStringLiteral("/gifs/share/") + QString::fromLatin1(QUrl::toPercentEncoding(slug)));
    QJsonObject body{{QStringLiteral("customer_id"), customerId()}};
    if (!m_query.isEmpty()) body.insert(QStringLiteral("q"), m_query);
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
    req.setTransferTimeout(8000);
    QNetworkReply* reply = m_nam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, reply, &QNetworkReply::deleteLater);
}

void GifStore::send(const QVariantMap& gif) {
    const QString url = gif.value(QStringLiteral("url")).toString();
    if (url.isEmpty()) return;
    triggerShare(gif.value(QStringLiteral("slug")).toString());
    emit sendRequested(url, gif.value(QStringLiteral("title")).toString());
}

} // namespace Sen::Core::Network
