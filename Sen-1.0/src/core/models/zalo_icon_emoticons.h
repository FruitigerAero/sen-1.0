// SPDX-License-Identifier: MIT
#pragma once

#include <QLatin1StringView>

#include <iterator>

namespace Sen::Core::Models {

struct ZaloIconEmoticon {
    const char* code;
    QLatin1StringView icon;
};

inline constexpr ZaloIconEmoticon kZaloIconEmoticons[] = {
    {":v", QLatin1StringView("pacman")},
    {":))", QLatin1StringView("cool-laugh")},
    {":+", QLatin1StringView("bandit")},
    {":3", QLatin1StringView("cat-smile")},
    {":~", QLatin1StringView("wobbly")},
    {"x-)", QLatin1StringView("evil-grin")},
    {";?", QLatin1StringView("question")},
    {";xx", QLatin1StringView("hammered")},
    {":l", QLatin1StringView("annoyed")},
    {":-bye", QLatin1StringView("bye")},
    {":wipe", QLatin1StringView("wipe")},
    {":!", QLatin1StringView("panic")},
    {":-dig", QLatin1StringView("nose-pick")},
    {":handclap", QLatin1StringView("clapping")},
    {":-l", QLatin1StringView("glare")},
    {":-r", QLatin1StringView("sulk")},
    {";-/", QLatin1StringView("slapped")},
    {";-s", QLatin1StringView("shout")},
    {"8*)", QLatin1StringView("nosebleed")},
    {";!", QLatin1StringView("charred")},
    {";f", QLatin1StringView("headband")},
    {":;", QLatin1StringView("smoking")},
    {";-a", QLatin1StringView("horror")},
    {"/-showlove", QLatin1StringView("shy")},
    {":-|", QLatin1StringView("embarrassed")},
};

inline constexpr int kZaloIconEmoticonCount = int(std::size(kZaloIconEmoticons));
inline constexpr char16_t kZaloIconMarkerBase = 0xFDD0;
static_assert(kZaloIconEmoticonCount <= 32);

}
