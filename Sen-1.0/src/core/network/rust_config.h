#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class QLibrary;

namespace Sen::Core::Network {

// Thin C ABI bridge to the staged Rust core.  When the shared library is not
// present the Qt implementation remains fully functional.
class RustConfig {
public:
    static RustConfig& instance();

    bool available() const { return m_available; }
    void init(const QByteArray& defaultJson, const QByteArray& overrideJson);

    QString route(const QString& key) const;
    QString value(const QString& key) const;
    // Generic JSON-in / JSON-out FFI call for migrated modules.
    QByteArray callJson(const QString& symbol, const QByteArray& json);

private:
    RustConfig();

    using LoadFn = int (*)(const char*, const char*);
    using StringFn = char* (*)(const char*);
    using FreeFn = void (*)(char*);

    LoadFn m_loadJson{nullptr};
    LoadFn m_load{nullptr};
    StringFn m_route{nullptr};
    StringFn m_value{nullptr};
    FreeFn m_free{nullptr};
    QLibrary* m_lib{nullptr};
    bool m_available{false};
};

} // namespace Sen::Core::Network
