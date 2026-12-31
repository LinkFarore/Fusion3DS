// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// These tests play Lantern Isle (tools/lantern-isle), a small 3DS program of our own, with the real
// renderers. They need a driver for Vulkan and OpenGL, but no game and no window:
//     tests "[.driver]"
// The environment variable FUSION3DS_SCENE names the program if the source is not on this machine.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>

#include "common/file_util.h"
#include "common/settings.h"
#include "fusion/gfx/rounder.h"
#include "fusion/presets/presets.h"
#include "tests/fusion/picture_bench.h"
#include "tests/fusion/picture_compare.h"

using namespace Fusion::Bench;
using Settings::values;

namespace {

void ChooseOriginal() {
    Fusion::Presets::Apply(Fusion::Presets::Original());
}

void ChooseEnhanced(u32 resolution) {
    Fusion::Presets::Apply(Fusion::Presets::Enhanced(resolution, 1));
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

namespace {

/// Where the shadows are that a picture has and the one without them has not
struct Shade {
    double amount = 0.0; ///< How dark all of them are together, in steps of 255 for each pixel
    double x = 0.0;      ///< Where they are on average, from the left and the top
    double y = 0.0;
    double share = 0.0; ///< Of the pixels, in percent
};

Shade ShadeIn(const Picture& with, const Picture& without) {
    Shade shade{.share = Changed(with, without, 8) * 100};
    for (u32 y = 0; y < with.height; ++y) {
        for (u32 x = 0; x < with.width; ++x) {
            const auto a = without.At(x, y);
            const auto b = with.At(x, y);
            const double darker = (a[0] + a[1] + a[2] - b[0] - b[1] - b[2]) / 3.0;
            shade.amount += darker;
            shade.x += darker * x;
            shade.y += darker * y;
        }
    }
    shade.x /= shade.amount;
    shade.y /= shade.amount;
    shade.amount /= with.width * with.height;
    return shade;
}

} // Anonymous namespace

TEST_CASE("The sliders move the sun of the test scene", "[.driver]") {
    // The first still view, from the front of the isle. Nothing but the fox and the sails moves.
    constexpr const char* Isle = "40 press right 4\n";
    struct Choice {
        s32 direction;
        s32 height;
        s32 darkness;
    };
    // The isle's own x axis points to the right here, where the directions begin. From there they
    // go clockwise: 90 is behind the camera, 180 on the left.
    enum : std::size_t { Right, Behind, Left, Ahead, Low, High, Dark, Light, Usual };
    static constexpr std::array choices{
        Choice{360, 0, 100}, Choice{90, 0, 100},    Choice{180, 0, 100},
        Choice{270, 0, 100}, Choice{180, -30, 100}, Choice{180, 25, 100},
        Choice{180, 0, 150}, Choice{180, 0, 50},    Choice{0, 0, 100},
    };
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    INFO(NameOf(api));
    // Each choice is made while the game runs, and is there a few pictures later.
    const auto draw = [&](const char* name, Settings::SunShadows shadows, bool with_choices) {
        const auto bench = Start(api, Isle, [&] {
            ChooseOriginal();
            values.sun_shadows = shadows;
        });
        std::vector<Picture> pictures;
        for (std::size_t i = 0; i < choices.size(); ++i) {
            const u64 then = 100 + i * 6;
            bench->PlayTo(then - 6);
            if (with_choices) {
                values.sun_direction = choices[i].direction;
                values.sun_height = choices[i].height;
                values.sun_darkness = choices[i].darkness;
                bench->ApplySettings();
            }
            pictures.push_back(Play(*bench, then, then).front());
            Save(pictures.back(), fmt::format("sun-{}-{}-{}-{}-{}", name, choices[i].direction,
                                              choices[i].height, choices[i].darkness, NameOf(api)));
        }
        return pictures;
    };
    const auto off = draw("off", Settings::SunShadows::Off, false);
    const auto usual = draw("usual", Settings::SunShadows::Normal, false);
    const auto moved = draw("moved", Settings::SunShadows::Normal, true);

    // With zeros it is back where it was, as if nobody had touched it.
    CHECK(moved[Usual] == usual[Usual]);
    CHECK(moved[Left] != usual[Left]);

    std::array<Shade, choices.size()> shades;
    for (std::size_t i = 0; i < shades.size(); ++i) {
        shades[i] = ShadeIn(moved[i], off[i]);
        UNSCOPED_INFO(choices[i].direction << ", " << choices[i].height << ", "
                                           << choices[i].darkness << ": " << shades[i].share
                                           << " % darker by " << shades[i].amount << " around "
                                           << shades[i].x << ", " << shades[i].y);
    }
    // Shadows fall to the other side.
    CHECK(shades[Right].x + 5 < shades[Left].x);
    CHECK(shades[Behind].y + 2 < shades[Ahead].y);
    // A low sun throws longer shadows, a high one shorter ones.
    CHECK(shades[Low].share > shades[Left].share * 1.1);
    CHECK(shades[High].share < shades[Left].share * 0.9);
    CHECK(shades[Low].amount > shades[Left].amount * 1.3); // Those of the fox and the trees too
    CHECK(std::abs(shades[Dark].amount / shades[Left].amount - 1.5) < 0.1);
    CHECK(std::abs(shades[Light].amount / shades[Left].amount - 0.5) < 0.05);
}

TEST_CASE("A direction of the sun is the same, whatever the camera saw first", "[.driver]") {
    // Both end in the first still view. One goes there at once, the other one looks at the pond
    // first, from 39 degrees farther to the right.
    constexpr const char* AtOnce = "40 press right 4\n";
    constexpr const char* FirstThePond = "40 press left 4\n160 press right 4\n";
    constexpr u64 Then = 260;
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL);
    INFO(NameOf(api));
    const auto draw = [&](const char* buttons, s32 direction) {
        const auto bench = Start(api, buttons, ChooseOriginal);
        bench->PlayTo(100);
        values.sun_shadows = Settings::SunShadows::Normal;
        values.sun_direction = direction;
        bench->ApplySettings();
        const Picture picture = Play(*bench, Then, Then).front();
        Save(picture, fmt::format("sun-first-{}-{}-{}", buttons == AtOnce ? "isle" : "pond",
                                  direction, NameOf(api)));
        return picture;
    };
    for (const s32 direction : {30, 200, 330}) {
        const double off = Changed(draw(AtOnce, direction), draw(FirstThePond, direction), 8);
        INFO("direction " << direction << ": " << off * 100 << " % differ");
        CHECK(off < 0.005);
    }
    // Automatic is about the camera.
    const double automatic = Changed(draw(AtOnce, 0), draw(FirstThePond, 0), 8);
    INFO("automatic: " << automatic * 100 << " % differ");
    CHECK(automatic > 0.02);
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

TEST_CASE("Lighter effects look like the full ones", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    INFO(NameOf(api));
    const auto draw = [&](const std::string& name, bool effects, bool lighter) {
        const auto bench = Start(api, House, [&] {
            ChooseOriginal();
            if (effects) {
                values.ambient_occlusion = Settings::AmbientOcclusion::Normal;
                values.rim_light = Settings::RimLight::Normal;
                values.sun_shadows = Settings::SunShadows::Normal;
                values.lighter_effects = lighter;
            }
        });
        bench->PlayTo(200);
        values.resolution_factor = 2;
        bench->PlayTo(239);
        Picture picture = bench->Capture(WholeScreen(false, 800, 480));
        Save(picture, fmt::format("effects-{}-{}", name, NameOf(api)));
        return picture;
    };
    const Picture off = draw("off", false, false);
    const Picture full = draw("full", true, false);
    const Picture lighter = draw("lighter", true, true);
    // With the drivers of Mesa, the effects change 33 % of the pixels, and lighter ones differ from
    // the full ones in 9 % of them.
    CHECK(Changed(full, off, 8) > 0.25);
    CHECK(Changed(full, lighter, 8) < 0.15);
    CHECK(Changed(full, lighter, 16) < 0.06);
    CHECK(full != lighter);
    // They make the picture as dark on the whole.
    const auto shade = [&off](const Picture& picture) { return Compare(off, picture).average; };
    CHECK(std::abs(shade(lighter) / shade(full) - 1.0) < 0.05);
}

TEST_CASE("The effects are right after the resolution changed", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const u32 to = GENERATE(1, 2);
    INFO(NameOf(api) << " to " << to);
    const auto draw = [&](u32 first) {
        const auto bench = Start(api, House, [first] {
            ChooseEnhanced(2);
            values.smooth_motion = false;
            values.resolution_factor = first;
        });
        bench->PlayTo(200);
        values.resolution_factor = to;
        bench->ApplySettings();
        bench->PlayTo(239);
        return bench->Capture(WholeScreen(false, 800, 480));
    };
    // The shade reads a copy of the picture, which once kept the size that it had before.
    const Picture never_changed = draw(to);
    CHECK(Changed(draw(3 - to), never_changed, 8) < 0.001);
    CHECK(Changed(draw(3), never_changed, 8) < 0.001);
}

TEST_CASE("What the effects cost", "[.speed]") {
    struct Chosen {
        const char* name;
        bool occlusion;
        bool rim;
        bool sun;
    };
    static constexpr std::array all{
        Chosen{"Ambient Occlusion", true, false, false}, Chosen{"Rim Light", false, true, false},
        Chosen{"Sun Shadows", false, false, true}, Chosen{"all three", true, true, true}};
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL);
    const u32 resolution = GENERATE(2, 4);
    const auto time = [&](const Chosen& chosen, bool lighter) {
        const auto bench = Start(api, House, [&] {
            ChooseOriginal();
            if (chosen.occlusion) {
                values.ambient_occlusion = Settings::AmbientOcclusion::Normal;
            }
            if (chosen.rim) {
                values.rim_light = Settings::RimLight::Normal;
            }
            if (chosen.sun) {
                values.sun_shadows = Settings::SunShadows::Normal;
            }
            values.lighter_effects = lighter;
        });
        bench->PlayTo(200);
        values.resolution_factor = resolution;
        bench->PlayTo(230);
        (void)bench->Capture(WholeScreen(false, 400, 240)); // The card has done all of it
        const auto start = std::chrono::steady_clock::now();
        bench->PlayTo(290);
        (void)bench->Capture(WholeScreen(false, 400, 240));
        const std::chrono::duration<double, std::milli> taken =
            std::chrono::steady_clock::now() - start;
        return taken.count() / 60;
    };
    const double off = time({}, false);
    std::string text =
        fmt::format("{} at {}x, milliseconds for each refresh: {:.2f} without effects", NameOf(api),
                    resolution, off);
    for (const Chosen& chosen : all) {
        const double full = time(chosen, false) - off;
        const double lighter = time(chosen, true) - off;
        text += fmt::format("; {} {:.2f} more, lighter {:.2f}", chosen.name, full, lighter);
    }
    WARN(text);
}
