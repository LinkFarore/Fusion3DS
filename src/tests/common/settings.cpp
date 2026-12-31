// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <string>
#include <tuple>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/settings.h"

namespace {

/// Every setting that the desktop program reads from a game's own settings file
auto PerGameSettings() {
    auto& v = Settings::values;
    return std::tie(
        // Audio
        v.audio_emulation, v.enable_audio_stretching, v.enable_realtime_audio,
        v.simulate_headphones_plugged, v.volume,
        // Core and system
        v.cpu_clock_percentage, v.is_new_3ds, v.lle_applets, v.enable_required_online_lle_modules,
        v.region_value,
        // Renderer
        v.graphics_api, v.physical_device, v.spirv_shader_gen, v.disable_spirv_optimizer,
        v.async_shader_compilation, v.processor_first, v.async_presentation, v.use_hw_shader,
        v.shaders_accurate_mul, v.use_disk_shader_cache, v.use_vsync,
        v.use_limit_frames_ahead_of_gpu, v.use_skip_duplicate_frames,
        v.use_display_refresh_rate_detection, v.resolution_factor, v.antialiasing,
        v.use_integer_scaling, v.frame_limit, v.turbo_limit, v.bg_red, v.bg_green, v.bg_blue,
        v.texture_filter, v.texture_sampling, v.delay_game_render_thread_us,
        v.disable_right_eye_render, v.smooth_motion, v.smooth_models, v.widescreen,
        v.ambient_occlusion, v.rim_light, v.sun_shadows, v.sun_direction, v.sun_height,
        v.sun_darkness, v.lighter_effects, v.screen_look, v.simulate_3ds_gpu_timings,
        // Layout
        v.render_3d, v.swap_eyes_3d, v.factor_3d, v.filter_mode, v.pp_shader_name,
        v.anaglyph_shader_name, v.layout_option, v.swap_screen, v.upright_screen,
        v.large_screen_proportion, v.screen_gap, v.small_screen_position, v.small_screen_place,
        v.screen_pieces, v.layouts_to_cycle,
        // Texture packs
        v.dump_textures, v.custom_textures, v.preload_textures, v.async_custom_loading);
}

/// The names of the settings that use a game's own value now
std::vector<std::string> OwnSettings() {
    std::vector<std::string> names;
    std::apply(
        [&names](auto&... setting) {
            ((setting.UsingGlobal() ? void() : names.push_back(setting.GetLabel())), ...);
        },
        PerGameSettings());
    return names;
}

} // namespace

TEST_CASE("A game's own settings end with the game", "[common]") {
    REQUIRE(OwnSettings().empty());

    std::apply([](auto&... setting) { (setting.SetGlobal(false), ...); }, PerGameSettings());
    const auto all = OwnSettings();
    REQUIRE(all.size() == std::tuple_size_v<decltype(PerGameSettings())>);

    // While the game runs, it keeps them
    Settings::RestoreGlobalState(true);
    CHECK(OwnSettings() == all);

    Settings::RestoreGlobalState(false);
    CHECK(OwnSettings() == std::vector<std::string>{});

    std::apply([](auto&... setting) { (setting.SetGlobal(true), ...); }, PerGameSettings());
}

TEST_CASE("The value for all games comes back after a game with its own", "[common]") {
    auto& loading = Settings::values.async_custom_loading;
    auto& region = Settings::values.region_value;
    const bool old_loading = loading.GetValue();
    const s32 old_region = region.GetValue();

    loading.SetGlobal(false);
    loading.SetValue(!old_loading);
    region.SetGlobal(false);
    region.SetValue(old_region + 1);
    CHECK(loading.GetValue() == !old_loading);
    CHECK(region.GetValue() == old_region + 1);

    Settings::RestoreGlobalState(false);
    CHECK(loading.GetValue() == old_loading);
    CHECK(region.GetValue() == old_region);
}

TEST_CASE("A game with a movie goes the same way each time", "[common]") {
    auto& deterministic = Settings::values.deterministic_async_operations;
    auto& async_files = Settings::values.async_fs_operations;
    REQUIRE_FALSE(deterministic.GetValue());
    REQUIRE(async_files.GetValue());
    CHECK_FALSE(Settings::HasDeterministicAsyncOperations());
    CHECK(Settings::HasAsyncFsOperations());

    Settings::SetRepeatable(true);
    CHECK(Settings::HasDeterministicAsyncOperations());
    CHECK_FALSE(Settings::HasAsyncFsOperations());
    // The settings themselves stay, and are what is stored
    CHECK_FALSE(deterministic.GetValue());
    CHECK(async_files.GetValue());

    Settings::SetRepeatable(false);
    CHECK_FALSE(Settings::HasDeterministicAsyncOperations());
    CHECK(Settings::HasAsyncFsOperations());
}

TEST_CASE("A sun that is tried changes no setting", "[common]") {
    using Settings::Sun;
    using Settings::SunShadows;
    auto& v = Settings::values;
    REQUIRE(Settings::GetSun() == Sun{SunShadows::Off, 0, 0, 100});
    REQUIRE_FALSE(Settings::HasSceneEffects());

    // The limits, too
    for (const Sun& sun : {Sun{SunShadows::Strong, 360, -40, 150},
                           Sun{SunShadows::Normal, 1, 30, 50}, Sun{SunShadows::Off, 0, 0, 100}}) {
        Settings::TrySun(sun);
        CHECK(Settings::IsTryingSun());
        CHECK(Settings::GetSun() == sun);
        CHECK(Settings::HasSceneEffects() == (sun.shadows != SunShadows::Off));
        CHECK(v.sun_shadows.GetValue() == SunShadows::Off);
        CHECK(v.sun_direction.GetValue() == 0);
        CHECK(v.sun_height.GetValue() == 0);
        CHECK(v.sun_darkness.GetValue() == 100);
    }
    Settings::TrySun({});
    CHECK_FALSE(Settings::IsTryingSun());
    CHECK(Settings::GetSun() == Sun{});

    // Without a trial it is that of the settings, and those keep to their limits.
    v.sun_shadows = SunShadows::Normal;
    v.sun_direction = 400;
    v.sun_height = -90;
    v.sun_darkness = 0;
    CHECK(Settings::GetSun() == Sun{SunShadows::Normal, 360, -40, 50});
    const auto reset = [](auto&... settings) { ((settings = settings.GetDefault()), ...); };
    reset(v.sun_shadows, v.sun_direction, v.sun_height, v.sun_darkness);
}

TEST_CASE("The log names the settings that cost speed", "[common]") {
    auto& v = Settings::values;
    REQUIRE(Settings::GetSlowSettings().empty());

    v.use_hw_shader = false;
    v.resolution_factor = 0;
    v.cpu_clock_percentage = 200;
    v.smooth_motion = true;
    CHECK(Settings::GetSlowSettings() ==
          std::vector<std::string>{"hardware shaders off", "CPU clock 200 %",
                                   "resolution of the window", "Smooth Motion"});
    v.resolution_factor = 3;
    CHECK(Settings::GetSlowSettings()[2] == "resolution 3x");

    const auto reset = [](auto&... settings) { ((settings = settings.GetDefault()), ...); };
    reset(v.use_hw_shader, v.resolution_factor, v.cpu_clock_percentage, v.smooth_motion);
    CHECK(Settings::GetSlowSettings().empty());
}
