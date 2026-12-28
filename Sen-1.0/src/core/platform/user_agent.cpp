#include "user_agent.h"

#include <algorithm>

namespace Sen::Core::UserAgent {

namespace {

constexpr int kFloorChromeMajor = kAnchorChromeMajor - kSafetyLag;
constexpr int kMinPlausibleMajor = 100;
constexpr int kMaxLeadOverEstimate = 4;

}

int estimatedChromeMajor(const QDate& today) {
    const QDate anchor(kAnchorYear, kAnchorMonth, kAnchorDay);
    if (!today.isValid() || today <= anchor) return kFloorChromeMajor;
    const qint64 releases = anchor.daysTo(today) / kReleaseIntervalDays;
    return std::max(kFloorChromeMajor, static_cast<int>(kAnchorChromeMajor + releases - kSafetyLag));
}

int chromeMajorFromVersionFile(const QByteArray& contents, const QDate& today) {
    const QByteArray head = contents.trimmed().split('.').value(0);
    bool ok = false;
    const int major = head.toInt(&ok);
    if (!ok || major < kMinPlausibleMajor || major > estimatedChromeMajor(today) + kMaxLeadOverEstimate) return 0;
    return major;
}

QString chromeLinux(int major) {
    return QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/%1.0.0.0 "
                          "Safari/537.36")
        .arg(major);
}

QByteArray secChUa(int major) {
    const QByteArray v = QByteArray::number(major);
    return "\"Chromium\";v=\"" + v + "\", \"Google Chrome\";v=\"" + v + "\", \"Not?A_Brand\";v=\"99\"";
}

QString forDate(const QDate& today) {
    return chromeLinux(estimatedChromeMajor(today));
}

QString current() {
    return forDate(QDate::currentDate());
}

}
