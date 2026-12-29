// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <string>
#include <string_view>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "fusion/news/entries.h"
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
    /// What opens by itself
    Page page;
};

/// Settings are read again at the next start, from what was saved at the last one
Stored Save(const Seen& seen) {
    return {seen.setup ? "true" : "false", seen.news, true};
}

} // namespace

TEST_CASE("What a player has seen", "[fusion][news]") {
    const std::vector<Case> cases{
        // With 0.2, if it had shown anything
        {"new, 0.2", {{}, {}, false}, "0.2", {false, "0.2"}, {}, Page::FirstSteps},
        {"beta 3's file, 0.2", {{}, {}, true}, "0.2", {true, "0.1"}, {"0.2"}, Page::News},
        {"Azahar's file, 0.2", {{}, {}, false}, "0.2", {false, "0.2"}, {}, Page::FirstSteps},
        // With 0.3, coming from any of them
        {"new, 0.3", {{}, {}, false}, "0.3", {false, "0.3"}, {}, Page::FirstSteps},
        {"began with 0.2", {"false", "0.2", true}, "0.3", {false, "0.2"}, {"0.3"}, Page::News},
        {"beta, then 0.2", {"true", "0.1", true}, "0.3", {true, "0.1"}, {"0.2", "0.3"}, Page::News},
        {"beta, 0.2 skipped", {{}, {}, true}, "0.3", {true, "0.1"}, {"0.2", "0.3"}, Page::News},
        // Later ones
        {"same release", {"true", "0.3", true}, "0.3", {true, "0.3"}, {}, Page::None},
        {"one skipped", {"true", "0.2", true}, "0.4", {true, "0.2"}, {"0.3", "0.4"}, Page::News},
        {"two skipped",
         {"true", "0.2", true},
         "0.5",
         {true, "0.2"},
         {"0.3", "0.4", "0.5"},
         Page::News},
        {"back to an older one", {"true", "0.5", true}, "0.3", {true, "0.5"}, {}, Page::None},
        // Damaged, or only one of the two
        {"news damaged", {"true", "0.x", true}, "0.3", {true, "0.1"}, {"0.2", "0.3"}, Page::News},
        {"news empty", {"false", "", true}, "0.2", {false, "0.1"}, {"0.2"}, Page::News},
        {"setup damaged", {"maybe", "0.2", true}, "0.2", {true, "0.2"}, {}, Page::None},
        {"only setup", {"true", {}, true}, "0.2", {true, "0.1"}, {"0.2"}, Page::News},
        {"only news", {{}, "0.2", true}, "0.2", {true, "0.2"}, {}, Page::None},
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

        CHECK(AtStart(seen, entry.newest) == entry.page);
        // Once is enough, for both pages
        const Seen afterwards = Shown(seen, entry.newest);
        CHECK(afterwards.setup);
        CHECK(AtStart(afterwards, entry.newest) == Page::None);
        CHECK(Decide(Save(afterwards), entry.newest) == afterwards);
        CHECK_FALSE(IsNewer(seen.news, afterwards.news)); // Never back to an older one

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

TEST_CASE("The first starts of 0.3", "[fusion][news]") {
    const auto after = [](const Stored& stored) {
        const Seen seen = Shown(Decide(stored, "0.3"), "0.3");
        return Save(seen);
    };
    const auto is = [](const Stored& stored, std::string_view setup, std::string_view news) {
        return stored.setup_seen == setup && stored.news_seen == news;
    };
    CHECK(is(after({{}, {}, false}), "true", "0.3"));
    CHECK(is(after({"false", "0.2", true}), "true", "0.3"));
    CHECK(is(after({"true", "0.1", true}), "true", "0.3"));
    CHECK(is(after({{}, {}, true}), "true", "0.3"));
    CHECK(is(after({"true", "0.x", true}), "true", "0.3"));
    CHECK(is(after({"true", "0.4", true}), "true", "0.4"));

    // Whoever starts a game by its file at first gets the first steps later. Whoever has seen the
    // news without looking at them does not.
    const Seen with_game = Decide({{}, {}, false}, "0.3");
    CHECK(AtStart(Decide(Save(with_game), "0.3"), "0.3") == Page::FirstSteps);
    const Seen with_news = Decide(after({"false", "0.2", true}), "0.3");
    CHECK(AtStart(with_news, "0.3") == Page::None);
}

TEST_CASE("Texts about releases", "[fusion][news]") {
    const auto all = All();
    REQUIRE_FALSE(all.empty());
    CHECK(all.front().number == Newest);
    CHECK(all.back().number == "0.2");
    for (std::size_t i = 0; i < all.size(); ++i) {
        INFO(all[i].number);
        CHECK_FALSE(all[i].entries.empty());
        if (i > 0) {
            CHECK(IsNewer(all[i - 1].number, all[i].number));
        }
        for (const Entry& entry : all[i].entries) {
            CHECK_FALSE(std::string_view{entry.title}.empty());
            CHECK_FALSE(std::string_view{entry.text}.empty());
            CHECK((entry.button == nullptr || entry.target != Target::None));
        }
    }
    CHECK(Unseen(Beta).size() == all.size());
    CHECK(Unseen(Beta).data() == all.data());
    CHECK(Unseen("0.2").size() == all.size() - 1);
    CHECK(Unseen(Newest).empty());
    CHECK(Unseen("99.0").empty());
}
