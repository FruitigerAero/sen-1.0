#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>

namespace Sen::Core::Network {

// Single source of truth for every remote endpoint and external URL used by
// the client.  Defaults ship in assets/config/api.json (bundled as a Qt
// resource); deployments can replace them without recompiling by pointing
// SEN_API_CONFIG at a JSON file with the same schema, or by setting
// QSettings keys api/routes/<key> and api/values/<key>.
class ApiConfig : public QObject {
    Q_OBJECT
public:
    static ApiConfig& instance();

    // apiRoute("message.sms") style route, addressed by a symbolic key.
    Q_INVOKABLE QString route(const QString& key) const;
    // Full URL or template addressed by a symbolic key.
    Q_INVOKABLE QString value(const QString& key) const;
    QString url(const QString& key) const { return value(key); }

    void reload();

private:
    ApiConfig();
    bool loadFile(const QString& path);
    void applySettings();
    void ensureLoaded() const;

    QJsonObject m_values;
    QJsonObject m_routes;
    mutable bool m_loaded{false};
    mutable bool m_loading{false};
};

inline QString apiRoute(const char* key) { return ApiConfig::instance().route(QString::fromLatin1(key)); }
inline QString apiUrl(const char* key) { return ApiConfig::instance().value(QString::fromLatin1(key)); }

} // namespace Sen::Core::Network
