#pragma once

#include <QString>

namespace Sen::Core::Network {

struct DeepLink {
    enum class Kind { None, Phone, Username, Thread, GroupInvite, CreateGroup };

    Kind kind{Kind::None};
    QString value;
    bool openChat{false};

    bool isValid() const { return kind != Kind::None; }

    static DeepLink parse(const QString& raw);
    static bool isLaunchUrl(const QString& raw);
};

}
