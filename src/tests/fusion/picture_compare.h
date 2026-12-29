// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "tests/fusion/picture_bench.h"

/// What the tests that draw have in common
namespace Fusion::Bench {

/// How far two pictures are from each other, in steps of 255
struct Difference {
    int largest = 0;
    double average = 0;
    /// The share of the pixels that are more than two steps off
    double share = 0;
    u32 x = 0;
    u32 y = 0;

    [[nodiscard]] std::string Text() const {
        return fmt::format("largest {} at {} {}, average {:.3f}, more than 2: {:.3f} %", largest, x,
                           y, average, share * 100);
    }
};

inline Difference Compare(const Picture& a, const Picture& b) {
    REQUIRE(a.width == b.width);
    REQUIRE(a.height == b.height);
    REQUIRE(!a.pixels.empty());
    Difference difference;
    u64 sum = 0;
    u64 beyond = 0;
    for (u32 y = 0; y < a.height; ++y) {
        for (u32 x = 0; x < a.width; ++x) {
            const auto p = a.At(x, y);
            const auto q = b.At(x, y);
            int most = 0;
            for (int i = 0; i < 3; ++i) {
                const int apart = std::abs(int{p[i]} - int{q[i]});
                sum += apart;
                most = std::max(most, apart);
            }
            beyond += most > 2;
            if (most > difference.largest) {
                difference.largest = most;
                difference.x = x;
                difference.y = y;
            }
        }
    }
    const double pixels = static_cast<double>(a.width) * a.height;
    difference.average = static_cast<double>(sum) / (pixels * 3);
    difference.share = static_cast<double>(beyond) / pixels;
    return difference;
}

/// The share of the pixels where a color is more than so many steps of 255 off
inline double Changed(const Picture& a, const Picture& b, int by) {
    REQUIRE(a.pixels.size() == b.pixels.size());
    REQUIRE(!a.pixels.empty());
    std::size_t changed = 0;
    for (std::size_t at = 0; at < a.pixels.size(); at += 3) {
        int most = 0;
        for (std::size_t i = at; i < at + 3; ++i) {
            most = std::max(most, std::abs(int{a.pixels[i]} - int{b.pixels[i]}));
        }
        changed += most > by;
    }
    return static_cast<double>(changed) / static_cast<double>(a.pixels.size() / 3);
}

/// Writes a picture into the folder that the environment variable FUSION3DS_PICTURES names, if any
inline void Save(const Picture& picture, const std::string& name) {
    if (const char* const folder = std::getenv("FUSION3DS_PICTURES")) {
        CHECK(picture.Save(fmt::format("{}/{}.png", folder, name)));
    }
}

/// Skips the test if there is no driver.
inline std::unique_ptr<Bench> MakeBench(Api api, bool present_thread = false,
                                        const PlayedProgram* played = nullptr) {
    std::string problem;
    auto bench = Bench::Create(api, problem, present_thread, played);
    if (!bench) {
        SKIP(NameOf(api) << ": " << problem);
    }
    return bench;
}

} // namespace Fusion::Bench
