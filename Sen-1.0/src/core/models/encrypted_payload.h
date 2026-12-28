#pragma once

#include <QByteArray>
#include <QString>

namespace Sen::Core::Models {

inline bool isEncryptedPayload(const QString& text) {
    const QString trimmed = text.trimmed();
    if (trimmed.size() < 64 || trimmed.size() % 4 != 0) return false;
    const auto decoded = QByteArray::fromBase64Encoding(trimmed.toLatin1());
    if (decoded.decodingStatus != QByteArray::Base64DecodingStatus::Ok) return false;
    const QByteArray& bytes = decoded.decoded;
    if (bytes.size() < 48) return false;
    const auto byteAt = [&bytes](int index) { return static_cast<unsigned char>(bytes.at(index)); };
    const bool ratchetHeader = byteAt(2) == 0x0a && byteAt(3) == 0x21;
    const bool preKeyHeader = byteAt(2) == 0x08 && bytes.size() >= 64;
    return byteAt(0) <= 0x03 && byteAt(1) == 0x33 && (ratchetHeader || preKeyHeader);
}

}
