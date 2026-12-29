// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <string>
#include <string_view>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "fusion/news/news.h"

using namespace Fusion::News;

namespace {

struct Case {
    std::string_view name;
    Stored stored;
    std::string_view newest;
    Seen seen;
    /// The pages about releases that the player has not seen, of 0.2, 0.3 and so on up to newest
    std::vector<std::string_view> news;
};

/// Settings are read again at the next start, from what was saved at the last one
Stored Save(const Seen& seen) {
    return {seen.setup ? "true" : "false", seen.news, true};
}

} // namespace

TEST_CASE("What a player has seen", "[fusion][news]") {
    const std::vector<Case> cases{
        // With 0.2, which shows nothing yet
        {"new, 0.2", {{}, {}, false}, "0.2", {false, "0.2"}, {}},
        {"beta 3's file, 0.2", {{}, {}, true}, "0.2", {true, "0.1"}, {"0.2"}},
        {"Azahar's file, 0.2", {{}, {}, false}, "0.2", {false, "0.2"}, {}},
        // With 0.3, coming from any of them
        {"new, 0.3", {{}, {}, false}, "0.3", {false, "0.3"}, {}},
        {"began with 0.2", {"false", "0.2", true}, "0.3", {false, "0.2"}, {"0.3"}},
        {"beta, then 0.2", {"true", "0.1", true}, "0.3", {true, "0.1"}, {"0.2", "0.3"}},
        {"beta, 0.2 skipped", {{}, {}, true}, "0.3", {true, "0.1"}, {"0.2", "0.3"}},
        // Later ones
        {"same release", {"true", "0.3", true}, "0.3", {true, "0.3"}, {}},
        {"one skipped", {"true", "0.2", true}, "0.4", {true, "0.2"}, {"0.3", "0.4"}},
        {"two skipped", {"true", "0.2", true}, "0.5", {true, "0.2"}, {"0.3", "0.4", "0.5"}},
        {"back to an older one", {"true", "0.5", true}, "0.3", {true, "0.5"}, {}},
        // Damaged, or only one of the two
        {"news damaged", {"true", "0.x", true}, "0.3", {true, "0.1"}, {"0.2", "0.3"}},
        {"news empty", {"false", "", true}, "0.2", {false, "0.1"}, {"0.2"}},
        {"setup damaged", {"maybe", "0.2", true}, "0.2", {true, "0.2"}, {}},
        {"only setup", {"true", {}, true}, "0.2", {true, "0.1"}, {"0.2"}},
        {"only news", {{}, "0.2", true}, "0.2", {true, "0.2"}, {}},
    };
    for (const Case& entry : cases) {
        INFO(entry.name);
        const Seen seen = Decide(entry.stored, entry.newest);
        CHECK(seen.setup == entry.seen.setup);
        CHECK(seen.news == entry.seen.news);

        std::vector<std::string_view> news;
        for (const std::string_view release : {"0.2", "0.3", "0.4", "0.5"}) {
            if (IsNewer(release, seen.news) && !IsNewer(release, entry.newest)) {
                news.push_back(release);
            }
        }
        CHECK(news == entry.news);

        // Nothing changes at the next starts, with this version or another
        for (const std::string_view newest : {"0.2", "0.3", "0.9"}) {
            CHECK(Decide(Save(seen), newest) == seen);
        }
    }
}

TEST_CASE("Releases in order", "[fusion][news]") {
    CHECK(IsNewer("0.3", "0.2"));
    CHECK(IsNewer("0.10", "0.9"));
    CHECK(IsNewer("1.0", "0.99"));
    CHECK_FALSE(IsNewer("0.2", "0.2"));
    CHECK_FALSE(IsNewer("0.2", "0.3"));
    for (const std::string_view damaged : {"", ".", "0", "0.", ".2", "0.2.1", "v0.2", "0.2 ",
                                           "-1.2", "0.99999999999999999999", "6d95c2f"}) {
        INFO(damaged);
        CHECK_FALSE(IsNewer(damaged, "0.1"));
        CHECK_FALSE(IsNewer("0.1", damaged));
    }
    CHECK(IsNewer(Newest, Beta));
}
