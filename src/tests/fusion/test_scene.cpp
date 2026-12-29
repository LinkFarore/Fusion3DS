// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// These tests play Lantern Isle (tools/lantern-isle), a small 3DS program of our own, with the real
// renderers. They need a driver for Vulkan and OpenGL, but no game and no window:
//     tests "[.driver]"
// The environment variable FUSION3DS_SCENE names the program if the source is not on this machine.

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "common/file_util.h"
#include "common/settings.h"
#include "fusion/gfx/rounder.h"
#include "tests/fusion/picture_bench.h"
#include "tests/fusion/picture_compare.h"

using namespace Fusion::Bench;
using Settings::values;

namespace {

// The values of Fusion::Presets. These two shall call it once src/fusion/presets is here.

void ChooseOriginal() {
    values.resolution_factor = 1;
    values.smooth_motion = false;
    values.smooth_models = false;
    values.ambient_occlusion = Settings::AmbientOcclusion::Off;
    values.rim_light = Settings::RimLight::Off;
    values.sun_shadows = Settings::SunShadows::Off;
}

void ChooseEnhanced(u32 resolution) {
    values.resolution_factor = resolution;
    values.smooth_motion = true;
    values.smooth_models = true;
    values.ambient_occlusion = Settings::AmbientOcclusion::Normal;
    values.rim_light = Settings::RimLight::Normal;
    values.sun_shadows = Settings::SunShadows::Normal;
}

/// Without any button, the camera goes on a trip around the isle.
constexpr const char* Trip = "";
/// To the third still view, the fox in front of the house. It is there long before refresh 240.
constexpr const char* House = "40 press right 4\n140 press right 4\n200 press right 4\n";

/// Starts the scene. Smooth Models gets as much time as it needs, so that all machines draw the
/// same, unless choose changes that.
std::unique_ptr<Bench> Start(Api api, const char* buttons, const std::function<void()>& choose) {
    const char* const own = std::getenv("FUSION3DS_SCENE");
    const PlayedProgram isle{own ? own : FUSION3DS_TEST_SCENE, buttons};
    if (!FileUtil::Exists(isle.path)) {
        SKIP("the test scene is not there: " << isle.path);
    }
    auto bench = MakeBench(api, false, &isle);
    Fusion::Rounder::most_time = 1e9f;
    choose();
    bench->ApplySettings();
    return bench;
}

/// The upper screen at each of these refreshes, in the console's own size
std::vector<Picture> Play(Bench& bench, u64 first, u64 last) {
    bench.PlayTo(first - 1);
    std::vector<Picture> pictures;
    while (bench.Refreshes() < last) {
        pictures.push_back(bench.Capture(WholeScreen(false, 400, 240)));
    }
    return pictures;
}

} // Anonymous namespace

TEST_CASE("The picture bench leaves no setting changed", "[.driver]") {
    const auto text = [] {
        const auto number = [](const auto& setting) {
            return std::to_string(static_cast<double>(setting.GetValue())) + ' ';
        };
        std::string all;
        const auto add = [&](const auto&... settings) { ((all += number(settings)), ...); };
        add(values.graphics_api, values.use_gles, values.use_disk_shader_cache, values.use_cpu_jit,
            values.frame_limit, values.async_presentation, values.output_type, values.input_type,
            values.async_fs_operations, values.init_clock, values.init_ticks_type,
            values.init_ticks_override, values.deterministic_async_operations,
            values.async_shader_compilation, values.lle_applets, values.audio_emulation,
            values.layout_option, values.filter_mode, values.resolution_factor,
            values.smooth_motion, values.smooth_models, values.ambient_occlusion, values.rim_light,
            values.sun_shadows);
        const auto& input = Settings::values.current_input_profile;
        for (const auto& button : input.buttons) {
            all += button + ' ';
        }
        return all + input.analogs[0] + ' ' + input.touch_device + ' ' +
               std::to_string(values.lle_modules.size()) + ' ' +
               std::to_string(Fusion::Rounder::most_time);
    };
    // None of these is the default, as it is not enough to give the defaults back.
    values.filter_mode = false;
    values.rim_light = Settings::RimLight::Strong;
    values.resolution_factor = 3;
    values.frame_limit = 150;
    const std::string before = text();
    Start(Api::Vulkan, Trip, [] { ChooseEnhanced(2); })->PlayTo(2);
    CHECK(text() == before);
    const auto reset = [](auto&... settings) { ((settings = settings.GetDefault()), ...); };
    reset(values.filter_mode, values.rim_light, values.resolution_factor, values.frame_limit);
}

TEST_CASE("The test scene is the same each time", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    INFO(NameOf(api));
    const auto once = Play(*Start(api, Trip, ChooseOriginal), 60, 99);
    const auto again = Play(*Start(api, Trip, ChooseOriginal), 60, 99);
    REQUIRE(once.size() == 40);
    // The scene draws 30 pictures a second.
    CHECK(once[0] != once[2]);
    CHECK(once == again);
}

TEST_CASE("Each effect is in every picture of the test scene", "[.driver]") {
    struct Effect {
        const char* name;
        std::function<void()> choose;
        /// The share of the pixels that it changes, in percent. The drivers of Mesa differ by less
        /// than 0.1. The rest is for drivers that nobody has tried yet.
        double least;
        double most;
    };
    static const std::array effects{
        Effect{"Ambient Occlusion",
               [] { values.ambient_occlusion = Settings::AmbientOcclusion::Normal; }, 7, 13},
        Effect{"Rim Light", [] { values.rim_light = Settings::RimLight::Normal; }, 3.5, 7},
        Effect{"Sun Shadows", [] { values.sun_shadows = Settings::SunShadows::Normal; }, 6, 11},
        Effect{"Smooth Models", [] { values.smooth_models = true; }, 0.4, 1.5},
    };
    constexpr u64 First = 60;
    constexpr u64 Last = 179;

    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    INFO(NameOf(api));
    const auto off = Play(*Start(api, Trip, ChooseOriginal), First, Last);
    for (const Effect& effect : effects) {
        const auto on = Play(*Start(api, Trip, effect.choose), First, Last);
        REQUIRE(on.size() == off.size());
        std::vector<double> shares;
        for (std::size_t i = 0; i < on.size(); ++i) {
            shares.push_back(Changed(on[i], off[i], 8) * 100);
        }
        const double mean =
            std::accumulate(shares.begin(), shares.end(), 0.0) / static_cast<double>(shares.size());
        const auto [lowest, highest] = std::ranges::minmax(shares);
        INFO(effect.name << " changes " << mean << " % on average, " << lowest << " to "
                         << highest);
        // An effect that is left out for a picture blinks.
        for (std::size_t i = 0; i < shares.size(); ++i) {
            INFO("refresh " << First + i << ": " << shares[i] << " %");
            CHECK(shares[i] > std::max(effect.least, mean * 0.8));
            CHECK(shares[i] < std::min(effect.most, mean * 1.2));
        }
    }
}

TEST_CASE("Original after Enhanced is as before", "[.driver]") {
    constexpr u64 First = 100;
    constexpr u64 On = 110;
    constexpr u64 Off = 140;
    constexpr u64 Last = 179;

    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    INFO(NameOf(api));
    const auto never = Play(*Start(api, Trip, ChooseOriginal), First, Last);
    const auto bench = Start(api, Trip, ChooseOriginal);
    auto switched = Play(*bench, First, On - 1);
    const auto play_with = [&](const std::function<void()>& choose, u64 last) {
        choose();
        bench->ApplySettings();
        std::ranges::move(Play(*bench, bench->Refreshes() + 1, last), std::back_inserter(switched));
    };
    play_with([] { ChooseEnhanced(3); }, Off - 1);
    play_with(ChooseOriginal, Last);
    REQUIRE(switched.size() == never.size());
    for (u64 refresh = First; refresh <= Last; ++refresh) {
        INFO("refresh " << refresh);
        const std::size_t i = refresh - First;
        // Enhanced is there from the second picture on, and gone from the second one on.
        if (refresh < On || refresh > Off) {
            CHECK(switched[i] == never[i]);
        } else if (refresh > On && refresh < Off) {
            CHECK(Changed(switched[i], never[i], 8) > 0.1);
        }
    }
}

// Draws the pictures for the choice between Original and Enhanced. tools/choice-pictures/make.py
// runs it and makes the files in dist/choice from them.
TEST_CASE("The pictures for Original and Enhanced", "[.choice]") {
    if (!std::getenv("FUSION3DS_PICTURES")) {
        FAIL("the environment variable FUSION3DS_PICTURES has to name a folder");
    }
    const auto draw = [](const std::string& name, u32 resolution,
                         const std::function<void()>& choose) {
        const auto bench = Start(Api::Vulkan, House, choose);
        // Until the camera is there, a low resolution saves most of the time.
        values.resolution_factor = 1;
        bench->PlayTo(200);
        values.resolution_factor = resolution;
        // Refresh 240 is one of the scene's own pictures, also with Smooth Motion. The size is that
        // of the upper screen on a monitor or phone with 1080 rows.
        bench->PlayTo(239);
        Save(bench->Capture(WholeScreen(false, 1800, 1080)), name);
    };
    // Enhanced takes 4x for such a monitor with a graphics card, and 2x on Android.
    constexpr u32 ForComputers = 4;
    constexpr u32 ForAndroid = 2;
    // Smooth Models gets no time. It could make the fox's head round, but in this view that takes
    // 21 ms for each refresh on a processor with 3 GHz, and players have 4.
    const float players_time = Fusion::Rounder::most_time;
    const auto enhanced = [](u32 resolution, float time) {
        return [=] {
            ChooseEnhanced(resolution);
            Fusion::Rounder::most_time = time;
        };
    };
    draw("choice-original", 1, ChooseOriginal);
    draw("choice-enhanced", ForComputers, enhanced(ForComputers, 0));
    draw("choice-enhanced-android", ForAndroid, enhanced(ForAndroid, 0));
    // With the time that players have. On a computer that is fast enough to make the head round, it
    // is not the same as choice-enhanced.
    draw("choice-enhanced-limited", ForComputers, enhanced(ForComputers, players_time));
}
