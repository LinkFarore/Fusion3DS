// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <charconv>
#include <compare>
#include "fusion/news/news.h"

namespace Fusion::News {

namespace {

struct Release {
    unsigned major = 0;
    unsigned minor = 0;

    auto operator<=>(const Release&) const = default;
};

std::optional<unsigned> ToNumber(std::string_view text) {
    unsigned number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return number;
}

std::optional<Release> ToRelease(std::string_view text) {
    const std::size_t dot = text.find('.');
    if (dot == std::string_view::npos) {
        return std::nullopt;
    }
    const auto major = ToNumber(text.substr(0, dot));
    const auto minor = ToNumber(text.substr(dot + 1));
    if (!major || !minor) {
        return std::nullopt;
    }
    return Release{*major, *minor};
}

} // namespace

bool IsNewer(std::string_view release, std::string_view than) {
    const auto first = ToRelease(release);
    const auto second = ToRelease(than);
    return first && second && *first > *second;
}

Seen Decide(const Stored& stored, std::string_view newest) {
    Seen seen;
    if (stored.setup_seen == "true" || stored.setup_seen == "false") {
        seen.setup = stored.setup_seen == "true";
    } else {
        seen.setup = stored.from_fusion;
    }
    if (stored.news_seen && ToRelease(*stored.news_seen)) {
        seen.news = *stored.news_seen;
    } else {
        seen.news = stored.from_fusion ? Beta : newest;
    }
    return seen;
}

} // namespace Fusion::News
