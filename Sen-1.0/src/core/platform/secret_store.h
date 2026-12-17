#pragma once

#include <QByteArray>
#include <QString>

namespace Sen::Core::Platform {

class SecretStore {
public:
    static QByteArray read(const QString& account);
    static bool write(const QString& account, const QByteArray& value);
};

}
