#include "rust_config.h"

#include <QCoreApplication>
#include <QDir>
#include <QLibrary>
#include <QStandardPaths>
#include <QFileInfo>
#include <cstdio>
#include <unistd.h>

namespace Sen::Core::Network {

namespace {

using LoadFn = int (*)(const char*, const char*);
using StringFn = char* (*)(const char*);
using FreeFn = void (*)(char*);

} // namespace

RustConfig::RustConfig() {
    QString path = qEnvironmentVariable("CHATPLUS_RUST_LIB");
    if (path.isEmpty()) {
        // ApiConfig can be touched during static init, before QCoreApplication
        // exists — resolve our own binary path from /proc instead.
        QString dir;
        char exe[4096];
        const ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if (n > 0) {
            exe[n] = '\0';
            dir = QFileInfo(QString::fromLocal8Bit(exe)).absolutePath();
        }
        if (dir.isEmpty()) dir = QCoreApplication::applicationDirPath();
        for (const QString& name : {QStringLiteral("libchatplus_core.so"), QStringLiteral("libchatplus_core.dylib"),
                                    QStringLiteral("chatplus_core.dll")}) {
            const QString candidate = dir + QLatin1Char('/') + name;
            if (QFile::exists(candidate)) {
                path = candidate;
                break;
            }
        }
    }
    if (path.isEmpty()) {
        if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG"))
            fprintf(stderr, "[rust-core] no library found (env=%s dir=%s)\n", qPrintable(path),
                    qPrintable(QCoreApplication::applicationDirPath()));
        return;
    }

    static QLibrary lib(path);
    m_lib = &lib;
    if (!lib.load()) {
        if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG"))
            fprintf(stderr, "[rust-core] load failed: %s\n", qPrintable(lib.errorString()));
        return;
    }
    m_loadJson = reinterpret_cast<LoadFn>(lib.resolve("cp_config_load_json"));
    m_route = reinterpret_cast<StringFn>(lib.resolve("cp_config_route"));
    m_value = reinterpret_cast<StringFn>(lib.resolve("cp_config_value"));
    m_free = reinterpret_cast<FreeFn>(lib.resolve("cp_free_string"));
    // Gate on the symbols actually called; the cp_*_call dispatchers are
    // resolved lazily per call in callJson() and fail soft when missing.
    m_available = m_route && m_value && m_free;
    if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG"))
        fprintf(stderr, "[rust-core] loaded=%d path=%s\n", m_available ? 1 : 0, qPrintable(path));
}

RustConfig& RustConfig::instance() {
    static RustConfig config;
    return config;
}

void RustConfig::init(const QByteArray& defaultJson, const QByteArray& overrideJson) {
    if (!m_available || !m_loadJson) return;
    m_loadJson(defaultJson.constData(), overrideJson.constData());
}

QString RustConfig::route(const QString& key) const {
    if (!m_available) return QString();
    const QByteArray k = key.toUtf8();
    char* raw = m_route(k.constData());
    const QString out = raw ? QString::fromUtf8(raw) : QString();
    if (raw) m_free(raw);
    return out;
}

QString RustConfig::value(const QString& key) const {
    if (!m_available) return QString();
    const QByteArray k = key.toUtf8();
    char* raw = m_value(k.constData());
    const QString out = raw ? QString::fromUtf8(raw) : QString();
    if (raw) m_free(raw);
    return out;
}

QByteArray RustConfig::callJson(const QString& symbol, const QByteArray& json) {
    if (!m_lib || !m_available) return {};
    auto fn = reinterpret_cast<StringFn>(m_lib->resolve(symbol.toUtf8().constData()));
    if (!fn) return {};
    char* raw = fn(json.constData());
    const QByteArray out = raw ? QByteArray(raw) : QByteArray();
    if (raw && m_free) m_free(raw);
    return out;
}

} // namespace Sen::Core::Network
