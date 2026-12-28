#include "app_updater.h"

#include <QFileInfo>
#include <QRegularExpression>

namespace Sen::Core::Platform {

QString packageKindKey(PackageKind kind) {
    switch (kind) {
    case PackageKind::AppImage: return QStringLiteral("appimage");
    case PackageKind::Deb: return QStringLiteral("deb");
    case PackageKind::Rpm: return QStringLiteral("rpm");
    case PackageKind::Nix: return QStringLiteral("nix");
    case PackageKind::Unknown:
    default: return QStringLiteral("unknown");
    }
}

QString parseSha256ForFile(const QByteArray& sha256SumsContent, const QString& fileName) {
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

}
