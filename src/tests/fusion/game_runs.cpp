// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <atomic>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include "common/polyfill_thread.h"
#include "jni/game_runs.h"

TEST_CASE("A game that is stopped while it loads does not begin", "[fusion]") {
    GameRuns runs;
    const int first = runs.Prepare();
    CHECK(runs.IsWanted(first));
    CHECK_FALSE(runs.Stop(first)); // It had not begun
    CHECK_FALSE(runs.IsWanted(first));
    CHECK_FALSE(runs.IsWanted(GameRuns::Any));
    CHECK_FALSE(runs.Begin(first));
    CHECK(runs.stop);
    CHECK_FALSE(runs.End(first)); // Its page is not told

    // The next one does.
    const int second = runs.Prepare();
    CHECK(second != first);
    REQUIRE(runs.Begin(second));
    CHECK_FALSE(runs.stop);
    CHECK(runs.Stop(second));
    CHECK(runs.stop);
}

TEST_CASE("The page of an old game does not touch the next one", "[fusion]") {
    GameRuns runs;
    const int first = runs.Prepare();
    REQUIRE(runs.Begin(first));
    const int second = runs.Prepare();
    CHECK(runs.stop); // The first one ends
    CHECK_FALSE(runs.IsWanted(first));

    // The old page goes away late, before and after the next game has begun.
    for (int i = 0; i < 2; ++i) {
        CHECK_FALSE(runs.SetPaused(first, true));
        CHECK_FALSE(runs.pause);
        CHECK_FALSE(runs.Stop(first));
        CHECK_FALSE(runs.End(first));
        CHECK(runs.IsWanted(second));
        if (i == 0) {
            REQUIRE(runs.Begin(second));
        }
        CHECK_FALSE(runs.stop);
    }

    // A page that Android has made anew only has to know the number.
    CHECK(runs.SetPaused(second, true));
    CHECK(runs.pause);
    CHECK(runs.Stop(second));
    CHECK(runs.stop);
    CHECK_FALSE(runs.pause);
}

TEST_CASE("A game that is paused while it loads begins paused", "[fusion]") {
    GameRuns runs;
    const int run = runs.Prepare();
    CHECK(runs.SetPaused(run, true));
    REQUIRE(runs.Begin(run));
    CHECK(runs.pause);
    CHECK(runs.SetPaused(run, false));
    CHECK_FALSE(runs.pause);

    // The pause of one game is not that of the next.
    CHECK(runs.SetPaused(run, true));
    const int next = runs.Prepare();
    CHECK_FALSE(runs.pause);
    REQUIRE(runs.Begin(next));
    CHECK_FALSE(runs.pause);
}

TEST_CASE("Only a game that ends by itself tells its page", "[fusion]") {
    GameRuns runs;
    int run = runs.Prepare();
    REQUIRE(runs.Begin(run));
    CHECK(runs.End(run));
    CHECK(runs.stop);
    CHECK_FALSE(runs.IsWanted(run));
    CHECK_FALSE(runs.End(run));

    // Neither loading nor the end can bring it back.
    CHECK_FALSE(runs.Begin(run));
    CHECK(runs.stop);

    // Before the first start there is nothing to stop, and 0 is no game.
    GameRuns unused;
    CHECK_FALSE(unused.Stop(GameRuns::Any));
    CHECK_FALSE(unused.IsWanted(GameRuns::Any));
    CHECK_FALSE(unused.IsWanted(0));
    CHECK_FALSE(unused.SetPaused(0, true));

    run = unused.Prepare();
    CHECK(unused.IsWanted(GameRuns::Any));
    REQUIRE(unused.Begin(run));
    CHECK(unused.Stop(GameRuns::Any));
}

TEST_CASE("After a stop a game never goes on", "[fusion]") {
    // One thread is the app, the other one loads and runs the games.
    GameRuns runs;
    constexpr int Rounds = 20'000;
    std::atomic_int prepared{};
    std::atomic_int reached{};
    std::atomic_int stopped{};
    std::atomic_int wrong{};
    std::jthread game{[&] {
        for (int run = 1; run <= Rounds; ++run) {
            while (prepared < run) {
                std::this_thread::yield();
            }
            reached = run;
            const bool was_stopped = stopped >= run;
            const bool began = runs.Begin(run);
            wrong += began && was_stopped;
            while (began && !runs.stop) {
                std::this_thread::yield();
            }
            wrong += !runs.stop;
            runs.End(run);
            wrong += runs.IsWanted(run);
        }
    }};
    for (int run = 1; run <= Rounds; ++run) {
        const int number = runs.Prepare();
        wrong += number != run;
        prepared = run;
        while (reached < run) {
            std::this_thread::yield();
        }
        if (run % 3 == 0) {
            std::this_thread::yield();
        }
        runs.Stop(run - 1); // The page before
        wrong += !runs.IsWanted(run);
        runs.Stop(run);
        wrong += !runs.stop;
        stopped = run;
    }
    game.join();
    CHECK(wrong == 0);
}
