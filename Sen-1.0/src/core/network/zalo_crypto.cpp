#include "zalo_crypto.h"
#include "rust_config.h"
#include "api_config.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>
#include <QRandomGenerator>
#include <QUrl>
#include <QUuid>

#include <openssl/evp.h>
#include <zlib.h>

#include <algorithm>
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

QByteArray rustCrypto(const QJsonObject& request) {
    if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG")) {
        // Log shape only: key/plain/cipher payloads must not reach stderr.
        QJsonObject redacted = request;
        for (auto it = redacted.begin(); it != redacted.end(); ++it) {
            const QString key = it.key();
            if (key.contains(QStringLiteral("key"), Qt::CaseInsensitive)
                || key.contains(QStringLiteral("plain"), Qt::CaseInsensitive)
                || key.contains(QStringLiteral("cipher"), Qt::CaseInsensitive)
                || key.contains(QStringLiteral("data"), Qt::CaseInsensitive)
                || key.contains(QStringLiteral("iv"), Qt::CaseInsensitive)) {
                it.value() = QStringLiteral("***");
            }
        }
        fprintf(stderr, "[rust-crypto] %s\n", QJsonDocument(redacted).toJson(QJsonDocument::Compact).constData());
    }
    const QByteArray response = Sen::Core::Network::RustConfig::instance().callJson(
        QStringLiteral("cp_crypto_call"), QJsonDocument(request).toJson(QJsonDocument::Compact));
    if (response.isEmpty()) return {};
    const QJsonObject obj = QJsonDocument::fromJson(response).object();
    if (obj.contains(QStringLiteral("hex")))
        return QByteArray::fromHex(obj.value(QStringLiteral("hex")).toString().toLatin1());
    if (obj.contains(QStringLiteral("b64")))
        return obj.value(QStringLiteral("b64")).toString().toLatin1();
    if (obj.contains(QStringLiteral("value")))
        return obj.value(QStringLiteral("value")).toString().toUtf8();
    return {};
}

QByteArray fromBase64Lenient(const QString& data) {
    const QString decoded = data.contains('%') ? QUrl::fromPercentEncoding(data.toLatin1()) : data;
    return QByteArray::fromBase64(decoded.toLatin1());
}

}

QByteArray aesCbcEncrypt(const QByteArray& key, const QByteArray& plain) {
    const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("aes_cbc_encrypt")},
                                        {QStringLiteral("keyHex"), QString::fromLatin1(key.toHex())},
                                        {QStringLiteral("plainHex"), QString::fromLatin1(plain.toHex())}});
    if (!rust.isEmpty()) return rust;
    const EVP_CIPHER* cipher = cbcCipherForKey(key.size());
    if (!cipher) return {};

    CipherCtx ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    const unsigned char iv[16] = {0};
    if (!ctx || EVP_EncryptInit_ex(ctx.get(), cipher, nullptr,
                                   reinterpret_cast<const unsigned char*>(key.constData()), iv) != 1) {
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

QByteArray aesCbcDecrypt(const QByteArray& key, const QByteArray& cipherText, bool* ok) {
    setOk(ok, false);
    const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("aes_cbc_decrypt")},
                                        {QStringLiteral("keyHex"), QString::fromLatin1(key.toHex())},
                                        {QStringLiteral("cipherHex"), QString::fromLatin1(cipherText.toHex())}});
    if (!rust.isEmpty()) { setOk(ok, true); return rust; }
    const EVP_CIPHER* cipher = cbcCipherForKey(key.size());
    if (!cipher || cipherText.isEmpty()) return {};

    CipherCtx ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    const unsigned char iv[16] = {0};
    if (!ctx || EVP_DecryptInit_ex(ctx.get(), cipher, nullptr,
                                   reinterpret_cast<const unsigned char*>(key.constData()), iv) != 1) {
        return {};
    }

    QByteArray out(cipherText.size() + 16, Qt::Uninitialized);
    int len1 = 0;
    int len2 = 0;
    if (EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &len1,
                          reinterpret_cast<const unsigned char*>(cipherText.constData()), cipherText.size()) != 1 ||
        EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(out.data()) + len1, &len2) != 1) {
        return {};
    }
    out.resize(len1 + len2);
    setOk(ok, true);
    return out;
}

QByteArray aesGcmDecrypt(const QByteArray& key, const QByteArray& iv, const QByteArray& aad,
                         const QByteArray& cipherWithTag, bool* ok) {
    setOk(ok, false);
    const EVP_CIPHER* cipher = gcmCipherForKey(key.size());
    if (!cipher || cipherWithTag.size() < 16 || iv.isEmpty()) return {};

    const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("aes_gcm_decrypt")},
                                        {QStringLiteral("keyHex"), QString::fromLatin1(key.toHex())},
                                        {QStringLiteral("ivHex"), QString::fromLatin1(iv.toHex())},
                                        {QStringLiteral("aadHex"), QString::fromLatin1(aad.toHex())},
                                        {QStringLiteral("cipherHex"), QString::fromLatin1(cipherWithTag.toHex())}});
    if (!rust.isEmpty()) { setOk(ok, true); return rust; }
    const QByteArray body = cipherWithTag.left(cipherWithTag.size() - 16);
    QByteArray tag = cipherWithTag.right(16);

    CipherCtx ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!ctx || EVP_DecryptInit_ex(ctx.get(), cipher, nullptr, nullptr, nullptr) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, iv.size(), nullptr) != 1 ||
        EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr,
                           reinterpret_cast<const unsigned char*>(key.constData()),
                           reinterpret_cast<const unsigned char*>(iv.constData())) != 1) {
        return {};
    }

    int len = 0;
    if (!aad.isEmpty() &&
        EVP_DecryptUpdate(ctx.get(), nullptr, &len, reinterpret_cast<const unsigned char*>(aad.constData()), aad.size()) != 1) {
        return {};
    }

    QByteArray out(body.size() + 16, Qt::Uninitialized);
    int len1 = 0;
    if (EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char*>(out.data()), &len1,
                          reinterpret_cast<const unsigned char*>(body.constData()), body.size()) != 1) {
        return {};
    }
    if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, 16, tag.data()) != 1) {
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

QByteArray zlibInflate(const QByteArray& compressed, bool* ok) {
    setOk(ok, false);
    if (compressed.isEmpty()) return {};
    const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("inflate")},
                                        {QStringLiteral("compressedHex"), QString::fromLatin1(compressed.toHex())}});
    if (!rust.isEmpty()) { setOk(ok, true); return rust; }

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
    const QByteArray rust = Sen::Core::Network::RustConfig::instance().callJson(
        QStringLiteral("cp_crypto_md5_hex"), data.toHex());
    if (!rust.isEmpty()) {
        if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG"))
            fprintf(stderr, "[rust-core] md5 from Rust\n");
        return QString::fromUtf8(rust);
    }
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex());
}

QString encodeAES(const QString& secretKeyB64, const QByteArray& plain) {
    const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("encode_aes")},
                                        {QStringLiteral("key"), secretKeyB64},
                                        {QStringLiteral("plainHex"), QString::fromLatin1(plain.toHex())}});
    if (!rust.isEmpty()) return QString::fromLatin1(rust);
    const QByteArray key = QByteArray::fromBase64(secretKeyB64.toLatin1());
    return QString::fromLatin1(aesCbcEncrypt(key, plain).toBase64());
}

QByteArray decodeAES(const QString& secretKeyB64, const QString& dataB64, bool* ok) {
    const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("decode_aes")},
                                        {QStringLiteral("key"), secretKeyB64},
                                        {QStringLiteral("data"), dataB64}});
    if (!rust.isEmpty()) { setOk(ok, true); return rust; }
    const QByteArray key = QByteArray::fromBase64(secretKeyB64.toLatin1());
    return aesCbcDecrypt(key, fromBase64Lenient(dataB64), ok);
}

QByteArray decodeRespAES(const QByteArray& utf8Key, const QString& dataB64, bool* ok) {
    const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("decode_resp")},
                                        {QStringLiteral("keyHex"), QString::fromLatin1(utf8Key.toHex())},
                                        {QStringLiteral("data"), dataB64}});
    if (!rust.isEmpty()) { setOk(ok, true); return rust; }
    return aesCbcDecrypt(utf8Key, fromBase64Lenient(dataB64), ok);
}

QString signKey(const QString& type, const QMap<QString, QString>& params) {
    const QJsonObject request{{QStringLiteral("type"), type},
                              {QStringLiteral("values"), QJsonArray::fromStringList(params.values())}};
    const QByteArray rust = Sen::Core::Network::RustConfig::instance().callJson(
        QStringLiteral("cp_crypto_sign_key"), QJsonDocument(request).toJson(QJsonDocument::Compact));
    if (!rust.isEmpty()) {
        if (!qEnvironmentVariableIsEmpty("SEN_RUST_DEBUG"))
            fprintf(stderr, "[rust-core] signKey from Rust\n");
        return QString::fromUtf8(rust);
    }
    QString material = QStringLiteral("zsecure") + type;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        material += it.value();
    }
    return md5Hex(material.toUtf8());
}

QByteArray decodeEventData(const QString& data, int encryptType, const QString& cipherKeyB64, bool* ok) {
    setOk(ok, false);
    if (encryptType != 0) {
        const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("decode_event")},
                                            {QStringLiteral("data"), data},
                                            {QStringLiteral("encryptType"), encryptType},
                                            {QStringLiteral("cipherKey"), cipherKeyB64}});
        if (!rust.isEmpty()) { setOk(ok, true); return rust; }
    }
    if (encryptType == 0) {
        setOk(ok, true);
        return data.toUtf8();
    }
    if (encryptType < 0 || encryptType > 3) return {};

    const QByteArray decoded = encryptType == 1 ? QByteArray::fromBase64(data.toLatin1()) : fromBase64Lenient(data);
    QByteArray plain = decoded;

    if (encryptType != 1) {
        if (cipherKeyB64.isEmpty() || decoded.size() < 48) return {};
        bool decrypted = false;
        plain = aesGcmDecrypt(QByteArray::fromBase64(cipherKeyB64.toLatin1()),
                              decoded.mid(0, 16), decoded.mid(16, 16), decoded.mid(32), &decrypted);
        if (!decrypted) return {};
    }

    if (encryptType == 3) {
        setOk(ok, true);
        return plain;
    }
    return zlibInflate(plain, ok);
}

QString generateImei(const QString& userAgent) {
    const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("generate_imei")},
                                        {QStringLiteral("userAgent"), userAgent}});
    if (!rust.isEmpty()) return QString::fromUtf8(rust);
    return QUuid::createUuid().toString(QUuid::WithoutBraces) + "-" + md5Hex(userAgent.toUtf8());
}

ParamsEncryptor::ParamsEncryptor(int apiType, const QString& imei, qint64 firstLaunchTime, const QString& zcidExt)
    : m_zcidExt(zcidExt.isEmpty() ? randomHex() : zcidExt) {
    const QString zcidKeyHex = Sen::Core::Network::ApiConfig::instance()
                                   .value(QStringLiteral("crypto.zcidKey"));
    if (!zcidKeyHex.isEmpty()) {
        const QByteArray rust = rustCrypto({{QStringLiteral("op"), QStringLiteral("params_encryptor")},
                                            {QStringLiteral("apiType"), apiType},
                                            {QStringLiteral("imei"), imei},
                                            {QStringLiteral("firstLaunch"), firstLaunchTime},
                                            {QStringLiteral("zcidExt"), m_zcidExt},
                                            {QStringLiteral("keyHex"), zcidKeyHex}});
        const QJsonObject obj = QJsonDocument::fromJson(rust).object();
        m_zcid = obj.value(QStringLiteral("zcid")).toString();
        m_encryptKey = obj.value(QStringLiteral("encryptKey")).toString();
        if (!m_zcid.isEmpty() && !m_encryptKey.isEmpty()) return;
    }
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
