#pragma once

#include <QByteArray>
#include <QString>

namespace Sen::Core::Platform {

enum class PackageKind {
    Unknown,
    AppImage,
    Deb,
    Rpm,
    Nix
};

QString packageKindKey(PackageKind kind);
QString parseSha256ForFile(const QByteArray& sha256SumsContent, const QString& fileName);

}
