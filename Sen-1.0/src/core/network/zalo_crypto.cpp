#include "zalo_crypto.h"
#include "api_config.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QRandomGenerator>
#include <QUrl>
#include <QUuid>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <memory>

namespace Sen::Core::Network::ZaloCrypto {

namespace {

using CipherCtx = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

const EVP_CIPHER* cbcCipherForKey(int keyLen) {
    switch (keyLen) {
        case 16: return EVP_aes_128_cbc();
        case 24: return EVP_aes_192_cbc();
        case 32: return EVP_aes_256_cbc();
        default: return nullptr;
    }
}

const EVP_CIPHER* gcmCipherForKey(int keyLen) {
    switch (keyLen) {
        case 16: return EVP_aes_128_gcm();
        case 24: return EVP_aes_192_gcm();
        case 32: return EVP_aes_256_gcm();
        default: return nullptr;
    }
}

void setOk(bool* ok, bool value) {
    if (ok) *ok = value;
}

QByteArray fromBase64Lenient(const QString& data) {
    const QString decoded = data.contains('%') ? QUrl::fromPercentEncoding(data.toLatin1()) : data;
    return QByteArray::fromBase64(decoded.toLatin1());
}

}

QByteArray aesCbcEncrypt(QByteArrayView key, const QByteArray& plain) {
    const EVP_CIPHER* cipher = cbcCipherForKey(key.size());
    if (!cipher) return {};

    CipherCtx ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    const unsigned char iv[16] = {0};
    if (!ctx || EVP_EncryptInit_ex(ctx.get(), cipher, nullptr,
                                   reinterpret_cast<const unsigned char*>(key.data()), iv) != 1) {
        return {};
    }

    QByteArray out(plain.size() + 16, Qt::Uninitialized);
    int len1 = 0;
    int len2 = 0;
    if (EVP_EncryptUpdate(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &len1,
                          reinterpret_cast<const unsigned char*>(plain.constData()), plain.size()) != 1 ||
        EVP_EncryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(out.data()) + len1, &len2) != 1) {
        return {};
    }
    out.resize(len1 + len2);
    return out;
}

QByteArray aesCbcEncrypt(const QByteArray& key, const QByteArray& plain) {
    return aesCbcEncrypt(QByteArrayView(key), plain);
}

QByteArray aesCbcDecrypt(QByteArrayView key, const QByteArray& cipherText, bool* ok) {
    setOk(ok, false);
    const EVP_CIPHER* cipher = cbcCipherForKey(key.size());
    if (!cipher || cipherText.isEmpty()) return {};

    CipherCtx ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    const unsigned char iv[16] = {0};
    if (!ctx || EVP_DecryptInit_ex(ctx.get(), cipher, nullptr,
                                   reinterpret_cast<const unsigned char*>(key.data()), iv) != 1) {
        return {};
    }

    QByteArray out(cipherText.size() + 16, Qt::Uninitialized);
    int len1 = 0;
    int len2 = 0;
    if (EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &len1,
                          reinterpret_cast<const unsigned char*>(cipherText.constData()), cipherText.size()) != 1 ||
        EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(out.data()) + len1, &len2) != 1) {
        OPENSSL_cleanse(out.data(), size_t(out.size()));
        return {};
    }
    out.resize(len1 + len2);
    setOk(ok, true);
    return out;
}

QByteArray aesCbcDecrypt(const QByteArray& key, const QByteArray& cipherText, bool* ok) {
    return aesCbcDecrypt(QByteArrayView(key), cipherText, ok);
}

QByteArray aesGcmEncrypt(const QByteArray& key, const QByteArray& iv, const QByteArray& aad,
                         const QByteArray& plain, bool* ok) {
    setOk(ok, false);
    const EVP_CIPHER* cipher = gcmCipherForKey(key.size());
    if (!cipher || iv.isEmpty()) return {};

    CipherCtx ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!ctx || EVP_EncryptInit_ex(ctx.get(), cipher, nullptr, nullptr, nullptr) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, iv.size(), nullptr) != 1 ||
        EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr,
                           reinterpret_cast<const unsigned char*>(key.constData()),
                           reinterpret_cast<const unsigned char*>(iv.constData())) != 1) {
        return {};
    }

    int len = 0;
    if (!aad.isEmpty() &&
        EVP_EncryptUpdate(ctx.get(), nullptr, &len, reinterpret_cast<const unsigned char*>(aad.constData()), aad.size()) != 1) {
        return {};
    }

    QByteArray out(plain.size() + 16, Qt::Uninitialized);
    int len1 = 0;
    if (EVP_EncryptUpdate(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &len1,
                          reinterpret_cast<const unsigned char*>(plain.constData()), plain.size()) != 1) {
        return {};
    }
    int len2 = 0;
    if (EVP_EncryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(out.data()) + len1, &len2) != 1) {
        return {};
    }
    QByteArray tag(16, Qt::Uninitialized);
    if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, 16, tag.data()) != 1) {
        return {};
    }
    out.resize(len1 + len2);
    out.append(tag);
    setOk(ok, true);
    return out;
}

QByteArray aesGcmDecrypt(QByteArrayView key, QByteArrayView iv, QByteArrayView aad,
                         QByteArrayView cipherWithTag, bool* ok) {
    setOk(ok, false);
    const EVP_CIPHER* cipher = gcmCipherForKey(key.size());
    if (!cipher || cipherWithTag.size() < 16 || iv.isEmpty()) return {};

    const qsizetype bodyLen = cipherWithTag.size() - 16;
    unsigned char tag[16];
    std::memcpy(tag, cipherWithTag.constData() + bodyLen, 16);

    CipherCtx ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!ctx || EVP_DecryptInit_ex(ctx.get(), cipher, nullptr, nullptr, nullptr) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, int(iv.size()), nullptr) != 1 ||
        EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr,
                           reinterpret_cast<const unsigned char*>(key.constData()),
                           reinterpret_cast<const unsigned char*>(iv.constData())) != 1) {
        return {};
    }

    int len = 0;
    if (!aad.isEmpty() &&
        EVP_DecryptUpdate(ctx.get(), nullptr, &len, reinterpret_cast<const unsigned char*>(aad.constData()), int(aad.size())) != 1) {
        return {};
    }

    QByteArray out(bodyLen + 16, Qt::Uninitialized);
    int len1 = 0;
    if (EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &len1,
                          reinterpret_cast<const unsigned char*>(cipherWithTag.constData()), int(bodyLen)) != 1) {
        return {};
    }
    if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, 16, tag) != 1) {
        return {};
    }
    int len2 = 0;
    if (EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(out.data()) + len1, &len2) != 1) {
        return {};
    }
    out.resize(len1 + len2);
    setOk(ok, true);
    return out;
}

QByteArray aesGcmDecrypt(const QByteArray& key, const QByteArray& iv, const QByteArray& aad,
                         const QByteArray& cipherWithTag, bool* ok) {
    return aesGcmDecrypt(QByteArrayView(key), QByteArrayView(iv), QByteArrayView(aad),
                         QByteArrayView(cipherWithTag), ok);
}

QByteArray zlibInflate(const QByteArray& compressed, bool* ok) {
    setOk(ok, false);
    if (compressed.isEmpty()) return {};

    z_stream stream{};
    if (inflateInit2(&stream, 15 + 32) != Z_OK) return {};

    constexpr qsizetype kMaxInflateBytes = 32 * 1024 * 1024;
    const char* src = compressed.constData();
    qsizetype remaining = compressed.size();
    QByteArray out;
    char buffer[16384];
    int ret = Z_OK;
    while (true) {
        if (stream.avail_in == 0 && remaining > 0) {
            const qsizetype chunk = qMin<qsizetype>(remaining, 0x7fffffff);
            stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(src));
            stream.avail_in = static_cast<uInt>(chunk);
            src += chunk;
            remaining -= chunk;
        }
        stream.next_out = reinterpret_cast<Bytef*>(buffer);
        stream.avail_out = sizeof(buffer);
        const uInt prevIn = stream.avail_in;
        const uInt prevOut = stream.avail_out;
        ret = inflate(&stream, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&stream);
            return {};
        }
        const qsizetype produced = static_cast<qsizetype>(sizeof(buffer) - stream.avail_out);
        if (out.size() + produced > kMaxInflateBytes) {
            inflateEnd(&stream);
            return {};
        }
        if (produced > 0) out.append(buffer, produced);
        if (ret == Z_STREAM_END) break;
        if (stream.avail_in == prevIn && stream.avail_out == prevOut && remaining == 0) {
            inflateEnd(&stream);
            return {};
        }
    }

    inflateEnd(&stream);
    setOk(ok, true);
    return out;
}

QString md5Hex(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex());
}

QString encodeAES(const QString& secretKeyB64, const QByteArray& plain) {
    const QByteArray key = QByteArray::fromBase64(secretKeyB64.toLatin1());
    return encodeAES(QByteArrayView(key), plain);
}

QString encodeAES(QByteArrayView secretKeyBytes, const QByteArray& plain) {
    return QString::fromLatin1(aesCbcEncrypt(secretKeyBytes, plain).toBase64());
}

QByteArray decodeAES(const QString& secretKeyB64, const QString& dataB64, bool* ok) {
    const QByteArray key = QByteArray::fromBase64(secretKeyB64.toLatin1());
    return decodeAES(QByteArrayView(key), dataB64, ok);
}

QByteArray decodeAES(QByteArrayView secretKeyBytes, const QString& dataB64, bool* ok) {
    return aesCbcDecrypt(secretKeyBytes, fromBase64Lenient(dataB64), ok);
}

QByteArray decodeRespAES(const QByteArray& utf8Key, const QString& dataB64, bool* ok) {
    return aesCbcDecrypt(utf8Key, fromBase64Lenient(dataB64), ok);
}

QString signKey(const QString& type, const QMap<QString, QString>& params) {
    QString material = QStringLiteral("zsecure") + type;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        material += it.value();
    }
    return md5Hex(material.toUtf8());
}

QByteArray decodeEventData(const QString& data, int encryptType, QByteArrayView cipherKeyBytes, bool* ok) {
    setOk(ok, false);
    if (encryptType == 0) {
        setOk(ok, true);
        return data.toUtf8();
    }
    if (encryptType < 0 || encryptType > 3) return {};

    const QByteArray decoded = encryptType == 1 ? QByteArray::fromBase64(data.toLatin1()) : fromBase64Lenient(data);
    QByteArray plain = decoded;

    if (encryptType != 1) {
        if (cipherKeyBytes.isEmpty() || decoded.size() < 48) return {};
        bool decrypted = false;
        const QByteArrayView view(decoded);
        plain = aesGcmDecrypt(cipherKeyBytes, view.first(16), view.sliced(16, 16), view.sliced(32), &decrypted);
        if (!decrypted) return {};
    }

    if (encryptType == 3) {
        setOk(ok, true);
        return plain;
    }
    return zlibInflate(plain, ok);
}

QByteArray decodeEventData(const QString& data, int encryptType, const QString& cipherKeyB64, bool* ok) {
    return decodeEventData(data, encryptType, QByteArrayView(QByteArray::fromBase64(cipherKeyB64.toLatin1())), ok);
}

QString generateImei(const QString& userAgent) {
    return QUuid::createUuid().toString(QUuid::WithoutBraces) + "-" + md5Hex(userAgent.toUtf8());
}

ParamsEncryptor::ParamsEncryptor(int apiType, const QString& imei, qint64 firstLaunchTime, const QString& zcidExt)
    : m_zcidExt(zcidExt.isEmpty() ? randomHex() : zcidExt) {
    const QString zcidKeyHex = Sen::Core::Network::ApiConfig::instance()
                                   .value(QStringLiteral("crypto.zcidKey"));
    // The configured key is a 32-character ASCII string (AES-256), not hex.
    const QByteArray kZcidKey = zcidKeyHex.toLatin1();
    const QByteArray msg = QStringLiteral("%1,%2,%3").arg(apiType).arg(imei).arg(firstLaunchTime).toUtf8();
    m_zcid = QString::fromLatin1(aesCbcEncrypt(kZcidKey, msg).toHex().toUpper());

    auto split = [](const QString& s, QString& even, QString& odd) {
        for (int i = 0; i < s.size(); ++i) {
            (i % 2 == 0 ? even : odd).append(s.at(i));
        }
    };
    QString extEven, extOdd, zcidEven, zcidOdd;
    split(md5Hex(m_zcidExt.toUtf8()).toUpper(), extEven, extOdd);
    split(m_zcid, zcidEven, zcidOdd);
    std::reverse(zcidOdd.begin(), zcidOdd.end());
    m_encryptKey = extEven.left(8) + zcidEven.left(12) + zcidOdd.left(12);
}

QString ParamsEncryptor::encrypt(const QByteArray& plain) const {
    return QString::fromLatin1(aesCbcEncrypt(m_encryptKey.toUtf8(), plain).toBase64());
}

QString ParamsEncryptor::randomHex(int minLen, int maxLen) {
    static const char kHex[] = "0123456789abcdef";
    const int len = minLen + QRandomGenerator::global()->bounded(maxLen - minLen + 1);
    QString out;
    out.reserve(len);
    for (int i = 0; i < len; ++i) {
        out.append(QLatin1Char(kHex[QRandomGenerator::global()->bounded(16)]));
    }
    return out;
}

}
