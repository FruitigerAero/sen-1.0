#pragma once

#include <QByteArray>
#include <QString>

namespace Sen::Core::Platform {

class SecretStore {
public:
    static QByteArray read(const QString& account,
                           const QString& purpose = QStringLiteral("sync_v2_identity"));
    static bool write(const QString& account, const QByteArray& value,
                      const QString& purpose = QStringLiteral("sync_v2_identity"));
};

}
