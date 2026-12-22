#include "test_isolation.h"
#include <QtTest>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <openssl/evp.h>

#include "platform/browser_session_reader.h"

using namespace Sen::Core::Platform;

// Test hook for the private crypto/parse helpers. Fixtures below are generated
// at runtime: no real browser profile or cookie ever leaves the disk.
namespace Sen::Core::Platform {
struct BrowserSessionReaderTestAccess {
    static QByteArray deriveAesKey(const QByteArray& password) { return BrowserSessionReader::deriveAesKey(password); }
    static QByteArray decryptAesCbc(const QByteArray& key, const QByteArray& ciphertext, bool* ok = nullptr) {
        return BrowserSessionReader::decryptAesCbc(key, ciphertext, ok);
    }
};
}

class TestBrowserSession : public QObject {
    Q_OBJECT

    static constexpr const char* kImei =
        "01234567-89ab-cdef-0123-456789abcdef-0123456789abcdef0123456789abcdef";
    static constexpr const char* kPeanuts = "peanuts";

    struct Cookie {
        QString host{"chat.zalo.me"};
        QString name{"zpsid"};
        QString value;
        QByteArray encrypted;
        QString path{"/"};
        qint64 expires{0};
    };

    static QByteArray key(const QByteArray& password) {
        return BrowserSessionReaderTestAccess::deriveAesKey(password);
    }

    // Chrome on Linux: AES-128-CBC, IV of 16 spaces, PKCS#7 padding.
    static QByteArray encrypt(const QByteArray& aesKey, const QByteArray& plain) {
        const QByteArray iv(16, ' ');
        QByteArray out(plain.size() + 16, Qt::Uninitialized);
        EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
        int n1 = 0;
        int n2 = 0;
        EVP_EncryptInit_ex(ctx, EVP_aes_128_cbc(), nullptr,
                           reinterpret_cast<const unsigned char*>(aesKey.constData()),
                           reinterpret_cast<const unsigned char*>(iv.constData()));
        EVP_EncryptUpdate(ctx, reinterpret_cast<unsigned char*>(out.data()), &n1,
                          reinterpret_cast<const unsigned char*>(plain.constData()), plain.size());
        EVP_EncryptFinal_ex(ctx, reinterpret_cast<unsigned char*>(out.data()) + n1, &n2);
        EVP_CIPHER_CTX_free(ctx);
        out.resize(n1 + n2);
        return out;
    }

    static QByteArray hostHash(const QString& host) {
        return QCryptographicHash::hash(host.toUtf8(), QCryptographicHash::Sha256);
    }

    // keep == nullptr: closed (data checkpointed into Cookies).
    // keep != nullptr: left open so the rows stay in Cookies-wal only.
    static void writeDb(const QString& path, int version, const QVector<Cookie>& cookies,
                        QSqlDatabase* keep = nullptr) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        const QString conn = QStringLiteral("fixture_%1").arg(QRandomGenerator::global()->generate());
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn);
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("PRAGMA journal_mode=WAL"));
        QVERIFY(q.exec("CREATE TABLE meta(key TEXT, value TEXT)"));
        QVERIFY(q.exec("CREATE TABLE cookies(host_key TEXT, name TEXT, value TEXT, "
                       "encrypted_value BLOB, path TEXT, expires_utc INTEGER)"));
        q.prepare("INSERT INTO meta VALUES('version', ?)");
        q.addBindValue(QString::number(version));
        QVERIFY(q.exec());
        for (const Cookie& c : cookies) {
            q.prepare("INSERT INTO cookies VALUES(?, ?, ?, ?, ?, ?)");
            q.addBindValue(c.host);
            q.addBindValue(c.name);
            q.addBindValue(c.value);
            q.addBindValue(c.encrypted);
            q.addBindValue(c.path);
            q.addBindValue(c.expires);
            QVERIFY(q.exec());
        }
        if (keep) {
            *keep = db;
            return;
        }
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(conn);
    }

    static void writeLeveldb(const QString& profileDir, const QByteArray& content) {
        const QString dir = profileDir + "/Local Storage/leveldb";
        QDir().mkpath(dir);
        QFile f(dir + "/000003.log");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content);
        f.close();
    }

    QVector<QTemporaryDir*> m_roots;

    // Builds $XDG_CONFIG_HOME/chromium/Default and points readSession() at it.
    void makeProfile(int version, const QVector<Cookie>& cookies,
                     const QByteArray& leveldb = QByteArray(kImei),
                     QSqlDatabase* keep = nullptr) {
        auto* root = new QTemporaryDir;
        if (!root->isValid()) {
            delete root;
            qFatal("cannot create temp dir");
        }
        m_roots.append(root);
        const QString base = root->path();
        const QString profile = base + "/chromium/Default";
        writeDb(profile + "/Network/Cookies", version, cookies, keep);
        writeLeveldb(profile, leveldb);
        qputenv("XDG_CONFIG_HOME", base.toUtf8());
    }

private slots:
    void cleanup() {
        qDeleteAll(m_roots);
        m_roots.clear();
    }

    void deriveKeyIsPbkdf2Sha1KnownAnswer() {
        QCOMPARE(key(kPeanuts).toHex(), QByteArray("fd621fe5a2b402539dfa147ca9272778"));
    }

    void aesCbcDecryptRoundTrip() {
        const QByteArray k = key(kPeanuts);
        QCOMPARE(k.size(), 16);
        const QByteArray plain("zalo-session-token");
        const QByteArray cipher = encrypt(k, plain);
        QCOMPARE(BrowserSessionReaderTestAccess::decryptAesCbc(k, cipher), plain);
    }

    void aesCbcDecryptStripsPaddingFromExactBlock() {
        const QByteArray k = key(kPeanuts);
        const QByteArray plain(16, 'a');
        const QByteArray cipher = encrypt(k, plain);
        QCOMPARE(cipher.size(), 32); // full padding block
        QCOMPARE(BrowserSessionReaderTestAccess::decryptAesCbc(k, cipher), plain);
    }

    void aesCbcDecryptRejectsShortOrGarbageCiphertext() {
        const QByteArray k = key(kPeanuts);
        bool ok = true;
        QVERIFY(BrowserSessionReaderTestAccess::decryptAesCbc(k, QByteArray(15, 'x'), &ok).isEmpty());
        QVERIFY(!ok);
        const QByteArray cipher = encrypt(k, "hello zalo");
        const QByteArray wrongKey = key("notpeanuts");
        QVERIFY(BrowserSessionReaderTestAccess::decryptAesCbc(wrongKey, cipher, &ok) != QByteArray("hello zalo"));
        QVERIFY(!ok);
    }

    void aesCbcDecryptReportsEmptyPlaintextAsSuccess() {
        bool ok = false;
        const QByteArray plain = BrowserSessionReaderTestAccess::decryptAesCbc(key(kPeanuts), encrypt(key(kPeanuts), QByteArray()), &ok);
        QVERIFY(ok);
        QVERIFY(plain.isEmpty());
    }

    void v10CookieDecryptsWithPeanutsKey() {
        Cookie c;
        c.encrypted = "v10" + encrypt(key(kPeanuts), "zpsid=abc123");
        makeProfile(20, {c});
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY2(r.success, qPrintable(r.reason));
        QCOMPARE(r.browser, QStringLiteral("Chromium"));
        QCOMPARE(r.cookies.size(), 1);
        QCOMPARE(r.cookies.at(0).toObject().value("value").toString(), QStringLiteral("zpsid=abc123"));
        QCOMPARE(r.cookies.at(0).toObject().value("domain").toString(), QStringLiteral("chat.zalo.me"));
        QCOMPARE(r.imei, QString::fromLatin1(kImei));
    }

    void v11CookieDecrypts() {
        Cookie c;
        c.name = "zalb_remember";
        c.encrypted = "v11" + encrypt(key(kPeanuts), "remember=1");
        makeProfile(20, {c});
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY2(r.success, qPrintable(r.reason));
        QCOMPARE(r.cookies.at(0).toObject().value("value").toString(), QStringLiteral("remember=1"));
    }

    void v24HostHashIsStrippedOnMatch() {
        Cookie c;
        c.encrypted = "v10" + encrypt(key(kPeanuts), hostHash(c.host) + "zpsid=v24ok");
        makeProfile(24, {c});
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY2(r.success, qPrintable(r.reason));
        QCOMPARE(r.cookies.at(0).toObject().value("value").toString(), QStringLiteral("zpsid=v24ok"));
    }

    void v24WrongKeyIsRejectedByHostHash() {
        Cookie c;
        c.encrypted = "v10" + encrypt(key("notpeanuts"), hostHash(c.host) + "zpsid=forged");
        makeProfile(24, {c});
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY(!r.success);
        QCOMPARE(r.reason, QStringLiteral("no_browser_session"));
    }

    void v24MismatchedHostHashIsRejected() {
        Cookie c;
        c.encrypted = "v10" + encrypt(key(kPeanuts), hostHash("evil.example") + "zpsid=otherhost");
        makeProfile(24, {c});
        QVERIFY(!BrowserSessionReader::readSession().success);
    }

    void emptyCookieValueIsKept() {
        Cookie c; // value and encrypted_value both empty
        Cookie plain;
        plain.name = "zalo_ver";
        plain.value = QString();
        makeProfile(20, {c, plain});
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY2(r.success, qPrintable(r.reason));
        QCOMPARE(r.cookies.size(), 2);
        QCOMPARE(r.cookies.at(0).toObject().value("value").toString(), QString());
    }

    void malformedCiphertextRejectsSession() {
        Cookie notBlockSized;
        notBlockSized.encrypted = "v10" + QByteArray(20, '\xab');
        makeProfile(24, {notBlockSized});
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY(!r.success);
        QCOMPARE(r.reason, QStringLiteral("no_browser_session"));
    }

    void v20UndecryptableSingleBlockIsRejected() {
        Cookie c;
        c.encrypted = "v10" + QByteArray(16, '\xff'); // wrong key and invalid padding
        makeProfile(20, {c});
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY(!r.success);
        QCOMPARE(r.reason, QStringLiteral("no_browser_session"));
    }

    void v20EncryptedEmptyValueIsAccepted() {
        Cookie c;
        c.encrypted = "v10" + encrypt(key(kPeanuts), QByteArray()); // 16 bytes, decrypts to ""
        makeProfile(20, {c});
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY2(r.success, qPrintable(r.reason));
        QCOMPARE(r.cookies.at(0).toObject().value("value").toString(), QString());
    }

    void truncatedCiphertextRejectsSession() {
        Cookie tiny;
        tiny.encrypted = "v10" + QByteArray(5, '\x01');
        makeProfile(24, {tiny});
        QVERIFY(!BrowserSessionReader::readSession().success);
    }

    void walSnapshotCarriesUncheckpointedCookies() {
        Cookie c;
        c.encrypted = "v10" + encrypt(key(kPeanuts), "zpsid=fromwal");
        QSqlDatabase keep;
        makeProfile(20, {c}, QByteArray(kImei), &keep);
        const QString base = QString::fromUtf8(qgetenv("XDG_CONFIG_HOME"));
        QVERIFY(QFile::exists(base + "/chromium/Default/Network/Cookies-wal"));
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        keep.close();
        QVERIFY2(r.success, qPrintable(r.reason));
        QCOMPARE(r.cookies.at(0).toObject().value("value").toString(), QStringLiteral("zpsid=fromwal"));
    }

    void missingImeiMeansNotSignedIn() {
        Cookie c;
        c.encrypted = "v10" + encrypt(key(kPeanuts), "zpsid=abc123");
        makeProfile(20, {c}, QByteArray("no imei here"));
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY(!r.success);
        QCOMPARE(r.reason, QStringLiteral("zalo_not_signed_in"));
    }

    void imeiIsExtractedFromLeveldb() {
        Cookie c;
        c.encrypted = "v10" + encrypt(key(kPeanuts), "zpsid=abc123");
        makeProfile(20, {c}, QByteArray("junk\x00""prefix ") + kImei + " suffix");
        const BrowserSessionResult r = BrowserSessionReader::readSession();
        QVERIFY2(r.success, qPrintable(r.reason));
        QCOMPARE(r.imei, QString::fromLatin1(kImei));
    }
};

QTEST_MAIN(TestBrowserSession)
#include "test_browser_session.moc"
