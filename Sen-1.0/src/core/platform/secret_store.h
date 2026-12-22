#pragma once

#include <QByteArray>
#include <QString>

#include <functional>

class QObject;

namespace Sen::Core::Platform {

class SecretStore {
public:
    enum class ReadStatus { Found, Missing, Unavailable };
    struct ReadResult {
        ReadStatus status{ReadStatus::Unavailable};
        QByteArray value;
    };

    static void readAsync(const QString& account, const QString& purpose, QObject* context,
                          std::function<void(ReadResult)> done, int timeoutMs = 1500);
    static void writeAsync(const QString& account, const QByteArray& value, const QString& purpose,
                           QObject* context, std::function<void(bool)> done, int timeoutMs = 1500);
    static void deleteAsync(const QString& account, const QString& purpose, QObject* context,
                            std::function<void(bool)> done, int timeoutMs = 1500);

#ifdef SEN_TESTING
    using ReadHook = std::function<ReadResult(const QString&, const QString&, int)>;
    using WriteHook = std::function<bool(const QString&, const QByteArray&, const QString&, int)>;
    using DeleteHook = std::function<bool(const QString&, const QString&, int)>;
    static void setBackendForTesting(ReadHook readHook, WriteHook writeHook, DeleteHook deleteHook = {});
    static void clearCacheForTesting();
#endif
};

}
