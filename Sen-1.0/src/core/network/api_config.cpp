#include "api_config.h"
#include "rust_config.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QJsonValue>
#include <QSettings>

#include <cstdio>

namespace Sen::Core::Network {

namespace {
// Returned by value on purpose: a namespace-scope QString would be
// dynamically initialised and could still be empty when ApiConfig::instance()
// is constructed during early startup (static initialisation order fiasco).
QString defaultConfigPath() {
    return QStringLiteral(":/Sen/assets/config/api.json");
}

constexpr char kOverrideEnv[] = "SEN_API_CONFIG";
} // namespace

ApiConfig::ApiConfig() {
    reload();
}

ApiConfig& ApiConfig::instance() {
    static ApiConfig config;
    return config;
}

bool ApiConfig::loadFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (path != defaultConfigPath()) qWarning() << "[api-config] cannot read" << path;
        return false;
    }
    const QByteArray bytes = file.readAll();
    const QJsonDocument document = QJsonDocument::fromJson(bytes);
    const QJsonObject root = document.object();
    const QJsonObject values = root.value(QStringLiteral("values")).toObject();
    const QJsonObject routes = root.value(QStringLiteral("routes")).toObject();
    for (auto it = values.constBegin(); it != values.constEnd(); ++it)
        m_values.insert(it.key(), it.value());
    for (auto it = routes.constBegin(); it != routes.constEnd(); ++it)
        m_routes.insert(it.key(), it.value());
    if (!qEnvironmentVariableIsEmpty("SEN_API_DEBUG")) {
        fprintf(stderr, "[api-config] loaded %s: %d bytes, %d values, %d routes\n",
                qPrintable(path), int(bytes.size()), int(values.size()), int(routes.size()));
    }
    return true;
}

void ApiConfig::applySettings() {
    QSettings settings;
    settings.beginGroup(QStringLiteral("api/routes"));
    const auto routeKeys = settings.allKeys();
    for (const QString& key : routeKeys) m_routes.insert(key, settings.value(key).toString());
    settings.endGroup();
    settings.beginGroup(QStringLiteral("api/values"));
    const auto valueKeys = settings.allKeys();
    for (const QString& key : valueKeys) m_values.insert(key, settings.value(key).toString());
    settings.endGroup();
}

void ApiConfig::reload() {
    m_loading = true;
    m_loaded = false;
    m_values = QJsonObject();
    m_routes = QJsonObject();
    bool loaded = loadFile(defaultConfigPath());
    const QString override = qEnvironmentVariable(kOverrideEnv);
    if (!override.isEmpty()) loaded = loadFile(override) || loaded;
    m_loaded = loaded;
    applySettings();

    // Hand the config bytes to the staged Rust core — no paths or secrets
    // are embedded in either language.
    QFile resource(defaultConfigPath());
    QByteArray defaultBytes;
    if (resource.open(QIODevice::ReadOnly)) defaultBytes = resource.readAll();
    QByteArray overrideBytes;
    if (!override.isEmpty()) {
        QFile overrideFile(override);
        if (overrideFile.open(QIODevice::ReadOnly)) overrideBytes = overrideFile.readAll();
    }
    RustConfig::instance().init(defaultBytes, overrideBytes);
    if (!qEnvironmentVariableIsEmpty("SEN_API_DEBUG")) {
        fprintf(stderr, "[api-config] host.chat=%s message.sms=%s\n",
                qPrintable(value(QStringLiteral("host.chat"))),
                qPrintable(route(QStringLiteral("message.sms"))));
    }
    m_loading = false;
}

void ApiConfig::ensureLoaded() const {
    // The singleton can be constructed during static initialization, before
    // Qt resources are registered; retry the load on first real use.
    if (m_loaded || m_loading) return;
    if (!QFile::exists(defaultConfigPath()) && qEnvironmentVariableIsEmpty(kOverrideEnv)) return;
    const_cast<ApiConfig*>(this)->reload();
}

QString ApiConfig::route(const QString& name) const {
    ensureLoaded();
    // The C++ maps hold the bundled defaults, the SEN_API_CONFIG file and
    // the QSettings overrides (applied last), so they must win over Rust,
    // whose route() always returns a derived path for unknown keys.
    const QJsonValue configured = m_routes.value(name);
    if (configured.isString()) return configured.toString();
    const QString rust = RustConfig::instance().route(name);
    if (!rust.isEmpty()) {
        if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG"))
            fprintf(stderr, "[rust-core] route hit: %s = %s\n", qPrintable(name), qPrintable(rust));
        return rust;
    }
    // Deterministic fallback keeps a typo from silently hitting an empty URL.
    QString derived = name;
    derived.replace(QLatin1Char('.'), QLatin1Char('/'));
    return QStringLiteral("/api/") + derived;
}

QString ApiConfig::value(const QString& key) const {
    ensureLoaded();
    // As in route(): bundled/file/QSettings values in the C++ map win over
    // the Rust copy, which never sees the QSettings overrides.
    const QJsonValue configured = m_values.value(key);
    if (configured.isString()) return configured.toString();
    return RustConfig::instance().value(key);
}

} // namespace Sen::Core::Network
