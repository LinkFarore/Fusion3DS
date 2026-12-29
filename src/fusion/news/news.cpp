// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <charconv>
#include <compare>
#include "fusion/news/entries.h"
#include "fusion/news/news.h"

namespace Fusion::News {

namespace {

struct Number {
    unsigned major = 0;
    unsigned minor = 0;

    auto operator<=>(const Number&) const = default;
};

std::optional<unsigned> ToUnsigned(std::string_view text) {
    unsigned number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return number;
}

std::optional<Number> ToNumber(std::string_view text) {
    const std::size_t dot = text.find('.');
    if (dot == std::string_view::npos) {
        return std::nullopt;
    }
    const auto major = ToUnsigned(text.substr(0, dot));
    const auto minor = ToUnsigned(text.substr(dot + 1));
    if (!major || !minor) {
        return std::nullopt;
    }
    return Number{*major, *minor};
}

} // namespace

bool IsNewer(std::string_view release, std::string_view than) {
    const auto first = ToNumber(release);
    const auto second = ToNumber(than);
    return first && second && *first > *second;
}

Seen Decide(const Stored& stored, std::string_view newest) {
    Seen seen;
    if (stored.setup_seen == "true" || stored.setup_seen == "false") {
        seen.setup = stored.setup_seen == "true";
    } else {
        seen.setup = stored.from_fusion;
    }
    if (stored.news_seen && ToNumber(*stored.news_seen)) {
        seen.news = *stored.news_seen;
    } else {
        seen.news = stored.from_fusion ? Beta : newest;
    }
    return seen;
}

Page AtStart(const Seen& seen, std::string_view newest) {
    if (IsNewer(newest, seen.news)) {
        return Page::News;
    }
    return seen.setup ? Page::None : Page::FirstSteps;
}

Seen Shown(Seen seen, std::string_view newest) {
    seen.setup = true;
    if (IsNewer(newest, seen.news)) {
        seen.news = newest;
    }
    return seen;
}

std::span<const Release> Unseen(std::string_view seen) {
    const auto all = All();
    const auto first_seen = std::ranges::find_if_not(
        all, [seen](const Release& release) { return IsNewer(release.number, seen); });
    return {all.begin(), first_seen};
}

} // namespace Fusion::News
