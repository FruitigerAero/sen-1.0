#pragma once

#include <QByteArray>
#include <QDate>
#include <QString>

namespace Sen::Core::UserAgent {

inline constexpr int kAnchorChromeMajor = 159;
inline constexpr int kAnchorYear = 2026;
inline constexpr int kAnchorMonth = 12;
inline constexpr int kAnchorDay = 8;
inline constexpr int kReleaseIntervalDays = 14;
inline constexpr int kSafetyLag = 1;

int estimatedChromeMajor(const QDate& today);
int chromeMajorFromVersionFile(const QByteArray& contents, const QDate& today);
QString chromeLinux(int major);
QByteArray secChUa(int major);
QString forDate(const QDate& today);
QString current();

}
