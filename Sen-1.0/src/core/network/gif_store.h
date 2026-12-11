#pragma once

#include <QtQml/qqmlregistration.h>

#include <QNetworkAccessManager>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

namespace Sen::Core::Network {

// KLIPY GIF browser (https://docs.klipy.com). GIFs are downloaded and sent as
// normal Zalo image/GIF attachments so recipients see them inline without any
// special client.
class GifStore : public QObject {
    Q_OBJECT
    QML_ANONYMOUS

    Q_PROPERTY(QString apiKey READ apiKey WRITE setApiKey NOTIFY apiKeyChanged FINAL)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged FINAL)
    Q_PROPERTY(QString query READ query NOTIFY resultsChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY resultsChanged FINAL)
    Q_PROPERTY(bool hasKey READ hasKey NOTIFY apiKeyChanged FINAL)

public:
    explicit GifStore(QObject* parent = nullptr);

    QString apiKey() const { return m_apiKey; }
    void setApiKey(const QString& key);
    bool hasKey() const { return !m_apiKey.trimmed().isEmpty(); }

    QVariantList results() const { return m_results; }
    bool loading() const { return m_loading; }
    QString query() const { return m_query; }
    QString error() const { return m_error; }

    Q_INVOKABLE void loadTrending();
    Q_INVOKABLE void search(const QString& keyword);
    Q_INVOKABLE void send(const QVariantMap& gif);

signals:
    void apiKeyChanged();
    void resultsChanged();
    void loadingChanged();
    void sendRequested(const QString& url, const QString& title);

private:
    void request(const QString& path, const QString& query);
    void setLoading(bool on);
    void fail(const QString& message);
    void triggerShare(const QString& slug);
    QString customerId();
    static QString localeCode();

    QNetworkAccessManager m_nam;
    QString m_apiKey;
    QVariantList m_results;
    QString m_query;
    QString m_error;
    bool m_loading{false};
    quint64 m_seq{0};
};

} // namespace Sen::Core::Network
