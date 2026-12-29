// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include <memory>
#include <optional>
#include <thread>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "core/perf_stats.h"
#include "fusion/presets/slow_game.h"

using namespace std::chrono_literals;
using Catch::Approx;
using Core::PerfStats;
using Fusion::Presets::SlowGame;

namespace {

/// A game that makes up its sums. They are asked for once a second, as the programs do.
class Game {
public:
    std::optional<double> Play(double speed, double waited = 0.0, double limit = 100.0) {
        std::optional<double> result;
        for (int second = 1; second <= 10; ++second) {
            now += 1s;
            if (second == 10) {
                sum = {.start = now - 10s, .end = now, .speed = speed, .waited = waited};
            }
            if (const auto asks = check.Add(sum, limit, now)) {
                CHECK_FALSE(result);
                result = asks;
            }
        }
        return result;
    }

    /// Until sums count
    void PlayFirstMinute(double speed) {
        for (int i = 0; i < 6; ++i) {
            CHECK_FALSE(Play(speed));
        }
    }

    SlowGame::Clock::time_point now{1000s};
    PerfStats::TenSeconds sum;
    SlowGame check{now};
};

} // Anonymous namespace

TEST_CASE("A slow game", "[fusion][slow_game]") {
    Game game;

    SECTION("asks once, after a minute and three sums") {
        game.PlayFirstMinute(0.5);
        CHECK_FALSE(game.Play(0.7));
        CHECK_FALSE(game.Play(0.8));
        const auto speed = game.Play(0.75);
        REQUIRE(speed);
        CHECK(*speed == Approx(0.75));
        for (int i = 0; i < 20; ++i) {
            CHECK_FALSE(game.Play(0.5));
        }
        game.check.Restart(game.now);
        for (int i = 0; i < 20; ++i) {
            CHECK_FALSE(game.Play(0.5));
        }
    }

    SECTION("just below the line") {
        game.PlayFirstMinute(1.0);
        CHECK_FALSE(game.Play(0.89));
        CHECK_FALSE(game.Play(0.89));
        CHECK(game.Play(0.89));
    }

    SECTION("not at the line") {
        for (int i = 0; i < 20; ++i) {
            CHECK_FALSE(game.Play(0.9));
        }
    }

    SECTION("not with two of three") {
        game.PlayFirstMinute(1.0);
        for (int i = 0; i < 10; ++i) {
            CHECK_FALSE(game.Play(0.5));
            CHECK_FALSE(game.Play(0.5));
            CHECK_FALSE(game.Play(1.0));
        }
    }

    SECTION("another minute after a state was loaded") {
        game.PlayFirstMinute(1.0);
        CHECK_FALSE(game.Play(0.5));
        CHECK_FALSE(game.Play(0.5));
        game.check.Restart(game.now);
        game.PlayFirstMinute(0.5);
        CHECK_FALSE(game.Play(0.5));
        CHECK_FALSE(game.Play(0.5));
        CHECK(game.Play(0.5));
    }

    SECTION("a state that was loaded in the middle of a sum") {
        game.check.Restart(game.now + 5s);
        CHECK_FALSE(game.Play(0.5)); // Not one of the six
        game.PlayFirstMinute(0.5);
        CHECK_FALSE(game.Play(0.5));
        CHECK_FALSE(game.Play(0.5));
        CHECK(game.Play(0.5));
    }

    SECTION("a pause that nobody told of") {
        game.PlayFirstMinute(1.0);
        for (int i = 0; i < 10; ++i) {
            CHECK_FALSE(game.Play(0.5));
            CHECK_FALSE(game.Play(0.5));
            game.now += 3s; // PerfStats begins anew
        }
    }

    SECTION("fast forward, a recompile and the like") {
        game.PlayFirstMinute(1.0);
        CHECK_FALSE(game.Play(0.5));
        CHECK_FALSE(game.Play(0.5));
        game.check.Skip(game.now + 1ms); // A moment of the next sum is enough
        for (int i = 0; i < 3; ++i) {
            CHECK_FALSE(game.Play(0.5));
        }
        CHECK(game.Play(0.5)); // The third one after it
    }

    SECTION("waits for shaders") {
        game.PlayFirstMinute(1.0);
        for (int i = 0; i < 10; ++i) {
            CHECK_FALSE(game.Play(0.7, 3.0)); // Full speed in the other seven seconds
            CHECK_FALSE(game.Play(0.1, 9.0)); // Too little left
            CHECK_FALSE(game.Play(0.1, 11.0));
        }
        CHECK_FALSE(game.Play(0.4, 2.0)); // Half speed in the other eight
        CHECK_FALSE(game.Play(0.4, 2.0));
        const auto speed = game.Play(0.4, 2.0);
        REQUIRE(speed);
        CHECK(*speed == Approx(0.5));
    }

    SECTION("a limit") {
        game.PlayFirstMinute(1.0);
        for (int i = 0; i < 10; ++i) {
            CHECK_FALSE(game.Play(0.5, 0.0, 50.0)); // The player wants it slow
        }
        CHECK_FALSE(game.Play(1.5, 0.0, 200.0)); // Not as fast as wanted, but not slow either
        CHECK_FALSE(game.Play(1.5, 0.0, 200.0));
        CHECK_FALSE(game.Play(1.5, 0.0, 200.0));
        CHECK_FALSE(game.Play(0.8, 0.0, 200.0));
        CHECK_FALSE(game.Play(0.8, 0.0, 0.0)); // No limit
        CHECK(game.Play(0.8, 0.0, 0.0));
    }

    SECTION("a limit that was there for a moment") {
        game.PlayFirstMinute(1.0);
        for (int i = 0; i < 10; ++i) {
            CHECK_FALSE(game.Play(0.8));
            CHECK_FALSE(game.Play(0.8));
            game.check.Add(game.sum, 50.0, game.now + 1ms);
        }
    }

    SECTION("nothing yet") {
        for (int i = 0; i < 1000; ++i) {
            CHECK_FALSE(game.check.Add({}, 100.0, game.now));
        }
    }
}

TEST_CASE("The ten seconds that PerfStats hands out", "[fusion][slow_game]") {
    // In real time, because PerfStats looks at the clock itself
    using Clock = PerfStats::Clock;
    // It keeps an hour of frame times, more than the stack of Windows' first thread can take.
    const auto on_heap = std::make_unique<PerfStats>(0);
    PerfStats& stats = *on_heap;
    int frames = 0;
    const auto play = [&] {
        stats.BeginSystemFrame();
        std::this_thread::sleep_for(50ms);
        stats.EndSystemFrame();
        ++frames;
    };
    static_cast<void>(stats.GetAndResetStats(0us));
    const auto start = Clock::now();
    while (frames < 20) {
        play();
    }
    CHECK(stats.GetLastTenSeconds().end == Clock::time_point{});
    PerfStats::pipeline_wait_us += 2'500'000;
    while (stats.GetLastTenSeconds().end == Clock::time_point{}) {
        play();
    }
    const auto sum = stats.GetLastTenSeconds();
    const double length = std::chrono::duration<double>(sum.end - sum.start).count();
    CHECK(length >= 10.0);
    CHECK(length < 12.0);
    CHECK(sum.waited == Approx(2.5));
    // 20 refreshes a second at the most, where the console has 59.8
    CHECK(sum.speed > 0.0);
    CHECK(sum.speed < 0.34);

    // The overlay's numbers do not begin anew with it, and it stays when they do
    const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
    const auto results = stats.GetAndResetStats(1'000'000us);
    CHECK(results.system_fps * seconds == Approx(frames).epsilon(0.01));
    CHECK(stats.GetLastTenSeconds().end == sum.end);
}
