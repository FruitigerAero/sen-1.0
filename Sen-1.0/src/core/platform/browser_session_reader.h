#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace Sen::Core::Platform {

struct BrowserSessionResult {
    bool success = false;
    QString reason;
    QString browser;
    QString imei;
    QString userAgent;
    QJsonArray cookies;
};

class BrowserSessionReader {
public:
    static BrowserSessionResult readSession();

private:
    friend struct BrowserSessionReaderTestAccess;
    static QByteArray readSafeStorageKey(const QString& appAttr, const QString& folderName);
    static QByteArray deriveAesKey(const QByteArray& password);
    // ok distinguishes a failed decrypt from a successfully decrypted empty value.
    static QByteArray decryptAesCbc(const QByteArray& key, const QByteArray& ciphertext, bool* ok = nullptr);
    static QString findImeiInDir(const QString& storageDir);
    static QString extractImeiFromBytes(const QByteArray& data);
};

}

