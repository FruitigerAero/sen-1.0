#include "app_updater.h"

#include "core/network/rust_config.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace Sen::Core::Platform {

namespace {

namespace {
QJsonObject rustUpdaterCall(const QString& op, const QString& value,
                            const QJsonObject& extra = QJsonObject{}) {
    QJsonObject request = extra;
    request.insert(QStringLiteral("op"), op);
    request.insert(QStringLiteral("value"), value);
    return QJsonDocument::fromJson(Sen::Core::Network::RustConfig::instance().callJson(
        "cp_updater_helper", QJsonDocument(request).toJson(QJsonDocument::Compact))).object();
}
QString jstr(const QJsonObject& o, const char* k) { return o.value(QLatin1String(k)).toString(); }
ReleaseAsset assetFromJson(const QJsonValue& v) {
    const QJsonObject o = v.toObject();
    return ReleaseAsset{jstr(o, "name"), jstr(o, "url"), o.value(QStringLiteral("size")).toVariant().toLongLong()};
}
}
QString appImageArchTag(const QString& cpuArch) {
    const QString fromRust = jstr(rustUpdaterCall(QStringLiteral("appimage_arch"), cpuArch), "value");
    if (!fromRust.isEmpty()) return fromRust;
    const QString a = cpuArch.trimmed().toLower();
    if (a == QLatin1String("arm64") || a == QLatin1String("aarch64")) return QStringLiteral("aarch64");
    if (a == QLatin1String("x86_64") || a == QLatin1String("amd64")) return QStringLiteral("x86_64");
    return a;
}

QString debArchTag(const QString& cpuArch) {
    const QString fromRust = jstr(rustUpdaterCall(QStringLiteral("deb_arch"), cpuArch), "value");
    if (!fromRust.isEmpty()) return fromRust;
    const QString a = cpuArch.trimmed().toLower();
    if (a == QLatin1String("arm64") || a == QLatin1String("aarch64")) return QStringLiteral("arm64");
    if (a == QLatin1String("x86_64") || a == QLatin1String("amd64")) return QStringLiteral("amd64");
    return a;
}

bool probeInstalledDpkg() {
    if (QStandardPaths::findExecutable(QStringLiteral("dpkg-query")).isEmpty()) return false;
    QProcess p;
    p.start(QStringLiteral("dpkg-query"), {QStringLiteral("-W"), QStringLiteral("-f=${Status}"), QStringLiteral("sen")});
    if (!p.waitForFinished(1500)) return false;
    return p.exitCode() == 0 && QString::fromUtf8(p.readAllStandardOutput()).contains(QLatin1String("install ok installed"));
}

bool probeInstalledRpm() {
    if (QStandardPaths::findExecutable(QStringLiteral("rpm")).isEmpty()) return false;
    QProcess p;
    p.start(QStringLiteral("rpm"), {QStringLiteral("-q"), QStringLiteral("sen")});
    if (!p.waitForFinished(1500)) return false;
    return p.exitCode() == 0;
}

}

PackageKind detectPackageKind(const QString& appImageEnv,
                              const QString& exePath,
                              bool hasDpkg,
                              bool hasRpm) {
    if (!appImageEnv.trimmed().isEmpty()) return PackageKind::AppImage;
    if (exePath.startsWith(QLatin1String("/nix/store/"))) return PackageKind::Nix;
    if (hasDpkg) return PackageKind::Deb;
    if (hasRpm) return PackageKind::Rpm;
    return PackageKind::Unknown;
}

PackageKind detectRuntimePackageKind() {
    static const PackageKind cached = []() {
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        const QString exe = QCoreApplication::applicationFilePath();
        if (!appImage.trimmed().isEmpty()) return PackageKind::AppImage;
        if (exe.startsWith(QLatin1String("/nix/store/"))) return PackageKind::Nix;
        return detectPackageKind(appImage, exe, probeInstalledDpkg(), probeInstalledRpm());
    }();
    return cached;
}

QString packageKindKey(PackageKind kind) {
    const QJsonObject request{{QStringLiteral("op"), QStringLiteral("package_kind")},
                              {QStringLiteral("value"), static_cast<int>(kind)}};
    const QByteArray rust = Sen::Core::Network::RustConfig::instance().callJson(
        "cp_ui_helper", QJsonDocument(request).toJson(QJsonDocument::Compact));
    const QString fromRust = QJsonDocument::fromJson(rust).object()
                                 .value(QStringLiteral("value")).toString();
    if (!fromRust.isEmpty()) return fromRust;
    switch (kind) {
    case PackageKind::AppImage: return QStringLiteral("appimage");
    case PackageKind::Deb: return QStringLiteral("deb");
    case PackageKind::Rpm: return QStringLiteral("rpm");
    case PackageKind::Nix: return QStringLiteral("nix");
    case PackageKind::Unknown:
    default: return QStringLiteral("unknown");
    }
}

SelectedAssets selectAssetsForKind(PackageKind kind,
                                   const QString& cpuArch,
                                   const QJsonArray& assets) {
    const QJsonObject rust = rustUpdaterCall(QStringLiteral("select_assets"), cpuArch,
        QJsonObject{{QStringLiteral("kind"), static_cast<int>(kind)},
                    {QStringLiteral("assets"), assets}});
    if (rust.contains(QStringLiteral("package"))) {
        const QJsonObject pkg = rust.value(QStringLiteral("package")).toObject();
        const QJsonObject sums = rust.value(QStringLiteral("sums")).toObject();
        if (!jstr(pkg, "url").isEmpty()) {
            return SelectedAssets{assetFromJson(pkg), assetFromJson(sums)};
        }
    }
    SelectedAssets out;
    const QString arch64 = appImageArchTag(cpuArch);
    const QString debArch = debArchTag(cpuArch);

    for (const QJsonValue& v : assets) {
        const QJsonObject obj = v.toObject();
        const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
        const QString url = obj.value(QStringLiteral("browser_download_url")).toString().trimmed();
        const qint64 size = obj.value(QStringLiteral("size")).toInteger();
        if (name.isEmpty() || url.isEmpty()) continue;

        if (name == QLatin1String("SHA256SUMS")) {
            out.sha256Sums = {name, url, size};
            continue;
        }

        if (out.package.url.isEmpty()) {
            if (kind == PackageKind::AppImage
                && name.endsWith(QStringLiteral("-%1.AppImage").arg(arch64), Qt::CaseSensitive)
                && !name.endsWith(QLatin1String(".zsync"))) {
                out.package = {name, url, size};
            } else if (kind == PackageKind::Deb
                       && name.endsWith(QStringLiteral("_%1.deb").arg(debArch), Qt::CaseSensitive)) {
                out.package = {name, url, size};
            } else if (kind == PackageKind::Rpm
                       && name.endsWith(QStringLiteral(".%1.rpm").arg(arch64), Qt::CaseSensitive)) {
                out.package = {name, url, size};
            }
        }
    }
    return out;
}

QString parseSha256ForFile(const QByteArray& sha256SumsContent, const QString& fileName) {
    const QString fromRust = jstr(rustUpdaterCall(QStringLiteral("sha256_for_file"), fileName,
        QJsonObject{{QStringLiteral("sums"), QString::fromUtf8(sha256SumsContent)}}), "value");
    if (!fromRust.isEmpty()) return fromRust;
    if (fileName.isEmpty()) return QString();
    const QString text = QString::fromUtf8(sha256SumsContent);
    const QStringList lines = text.split(QLatin1Char('\n'));
    static const QRegularExpression lineRe(QStringLiteral("^([0-9a-fA-F]{64})\\s+[\\* ]?(.+)$"));
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        const auto m = lineRe.match(line);
        if (!m.hasMatch()) continue;
        const QString entryName = QFileInfo(m.captured(2).trimmed()).fileName();
        if (entryName == fileName) {
            return m.captured(1).toLower();
        }
    }
    return QString();
}

bool verifyFileSha256(const QString& filePath, const QString& expectedHex) {
    if (expectedHex.size() != 64) return false;
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buf;
    buf.resize(65536);
    while (!f.atEnd()) {
        const qint64 n = f.read(buf.data(), buf.size());
        if (n < 0) return false;
        if (n > 0) hash.addData(QByteArrayView(buf.constData(), n));
    }
    return QString::fromLatin1(hash.result().toHex()).compare(expectedHex, Qt::CaseInsensitive) == 0;
}

bool replaceAppImageFile(const QString& targetPath, const QString& downloadedPath,
                         const QString& expectedHash, QString* errorOut) {
    if (expectedHash.size() != 64) {
        if (errorOut) *errorOut = QStringLiteral("invalid expected hash");
        return false;
    }
    const QFileInfo targetInfo(targetPath);
    QByteArray stagedBytes = QFile::encodeName(targetPath + QStringLiteral(".XXXXXX"));
    int fd = ::mkstemp(stagedBytes.data());
    if (fd < 0) {
        if (errorOut) *errorOut = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    auto cleanup = [&](const QString& message) {
        if (fd >= 0) ::close(fd);
        ::unlink(stagedBytes.constData());
        if (errorOut) *errorOut = message;
        return false;
    };

    QFile src(downloadedPath);
    if (!src.open(QIODevice::ReadOnly)) return cleanup(src.errorString());

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buf;
    buf.resize(65536);
    while (!src.atEnd()) {
        const qint64 n = src.read(buf.data(), buf.size());
        if (n < 0) return cleanup(src.errorString());
        if (n == 0) continue;
        hash.addData(QByteArrayView(buf.constData(), n));
        qint64 written = 0;
        while (written < n) {
            const ssize_t w = ::write(fd, buf.constData() + written, size_t(n - written));
            if (w < 0) {
                if (errno == EINTR) continue;
                return cleanup(QString::fromLocal8Bit(std::strerror(errno)));
            }
            written += w;
        }
    }
    src.close();

    const QString actualHash = QString::fromLatin1(hash.result().toHex());
    if (actualHash.compare(expectedHash, Qt::CaseInsensitive) != 0)
        return cleanup(QStringLiteral("hash mismatch"));

    QFileDevice::Permissions perms = targetInfo.exists()
        ? targetInfo.permissions()
        : (QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
           | QFileDevice::ReadGroup | QFileDevice::ExeGroup
           | QFileDevice::ReadOther | QFileDevice::ExeOther);
    perms |= QFileDevice::ExeOwner | QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    mode_t mode = 0;
    if (perms & QFileDevice::ReadOwner) mode |= S_IRUSR;
    if (perms & QFileDevice::WriteOwner) mode |= S_IWUSR;
    if (perms & QFileDevice::ExeOwner) mode |= S_IXUSR;
    if (perms & QFileDevice::ReadGroup) mode |= S_IRGRP;
    if (perms & QFileDevice::WriteGroup) mode |= S_IWGRP;
    if (perms & QFileDevice::ExeGroup) mode |= S_IXGRP;
    if (perms & QFileDevice::ReadOther) mode |= S_IROTH;
    if (perms & QFileDevice::WriteOther) mode |= S_IWOTH;
    if (perms & QFileDevice::ExeOther) mode |= S_IXOTH;
    if (::fchmod(fd, mode) != 0)
        return cleanup(QString::fromLocal8Bit(std::strerror(errno)));
    if (::fsync(fd) != 0)
        return cleanup(QString::fromLocal8Bit(std::strerror(errno)));
    if (::close(fd) != 0) {
        fd = -1;
        return cleanup(QString::fromLocal8Bit(std::strerror(errno)));
    }
    fd = -1;

    if (::rename(stagedBytes.constData(), QFile::encodeName(targetPath).constData()) != 0)
        return cleanup(QString::fromLocal8Bit(std::strerror(errno)));
    return true;
}

}
