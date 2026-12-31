// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <atomic>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <fmt/format.h>
#include <fmt/ranges.h>
#include "audio_core/dsp_interface.h"
#if defined(ANDROID) && !defined(HAVE_LIBRETRO)
#include "common/android_utils.h"
#endif
#include "common/file_util.h"
#include "common/settings.h"

namespace Settings {

namespace {

std::string_view GetAudioEmulationName(AudioEmulation emulation) {
    switch (emulation) {
    case AudioEmulation::HLE:
        return "HLE";
    case AudioEmulation::LLE:
        return "LLE";
    case AudioEmulation::LLEMultithreaded:
        return "LLE Multithreaded";
    default:
        return "Invalid";
    }
};

std::string_view GetGraphicsAPIName(GraphicsAPI api) {
    switch (api) {
    case GraphicsAPI::Software:
        return "Software";
    case GraphicsAPI::OpenGL:
        return "OpenGL";
    case GraphicsAPI::Vulkan:
        return "Vulkan";
    default:
        return "Invalid";
    }
}

std::string_view GetTextureFilterName(TextureFilter filter) {
    switch (filter) {
    case TextureFilter::NoFilter:
        return "None";
    case TextureFilter::Anime4K:
        return "Anime4K";
    case TextureFilter::Bicubic:
        return "Bicubic";
    case TextureFilter::ScaleForce:
        return "ScaleForce";
    case TextureFilter::xBRZ:
        return "xBRZ";
    case TextureFilter::MMPX:
        return "MMPX";
    default:
        return "Invalid";
    }
}

std::string_view GetTextureSamplingName(TextureSampling sampling) {
    switch (sampling) {
    case TextureSampling::GameControlled:
        return "GameControlled";
    case TextureSampling::NearestNeighbor:
        return "NearestNeighbor";
    case TextureSampling::Linear:
        return "Linear";
    default:
        return "Invalid";
    }
}

} // Anonymous namespace

Values values = {};
static bool configuring_global = true;
bool is_temporary_frame_limit;
double temporary_frame_limit;
bool is_fast_forward;

u32 GetTopScreenWidth() {
    switch (values.widescreen.GetValue()) {
    case Widescreen::R16_9:
        return 427;
    case Widescreen::R21_9:
        return 560;
    default:
        return 400;
    }
}

bool HasSceneEffects() {
    return values.ambient_occlusion.GetValue() != AmbientOcclusion::Off ||
           values.rim_light.GetValue() != RimLight::Off || GetSun().shadows != SunShadows::Off;
}

/// The sun that is tried, in one number, so that no thread ever sees half of it. 0 if there is
/// none.
static std::atomic<u64> tried_sun = 0;

Sun GetSun() {
    if (const u64 tried = tried_sun; tried != 0) {
        const auto part = [tried](int place) { return static_cast<s16>(tried >> (place * 16)); };
        return {static_cast<SunShadows>(part(0) - 1), part(1), part(2), part(3)};
    }
    return {values.sun_shadows.GetValue(), values.sun_direction.GetValue(),
            values.sun_height.GetValue(), values.sun_darkness.GetValue()};
}

void TrySun(const std::optional<Sun>& sun) {
    const auto part = [](s32 value, int place) {
        return static_cast<u64>(static_cast<u16>(value)) << (place * 16);
    };
    tried_sun = sun ? part(static_cast<s32>(sun->shadows) + 1, 0) | part(sun->direction, 1) |
                          part(sun->height, 2) | part(sun->darkness, 3)
                    : 0;
}

bool IsTryingSun() {
    return tried_sun != 0;
}

std::vector<std::string> GetSlowSettings() {
    std::vector<std::string> slow;
    const auto add = [&slow](bool is_slow, std::string name) {
        if (is_slow) {
            slow.push_back(std::move(name));
        }
    };
    // These make a game slow by themselves
    add(GetWorkingGraphicsAPI() == GraphicsAPI::Software, "software renderer");
    add(!values.use_cpu_jit, "CPU JIT off");
    add(!values.use_hw_shader.GetValue(), "hardware shaders off");
    add(!values.use_shader_jit, "shader JIT off");
    add(values.renderer_debug.GetValue(), "debug renderer");
    add(values.pica_debugging.GetValue(), "PICA debugging");
    add(values.dump_command_buffers.GetValue(), "dumping command buffers");
    add(values.instant_debug_log.GetValue(), "instant debug log");
    add(values.use_gdbstub.GetValue(), "GDB stub");
    add(values.delay_game_render_thread_us.GetValue() != 0, "delayed render thread");
    add(values.simulate_3ds_gpu_timings.GetValue(), "simulated GPU timings");
    add(values.dump_textures.GetValue(), "dumping textures");
    if (const s32 clock = values.cpu_clock_percentage.GetValue(); clock != 100) {
        add(true, fmt::format("CPU clock {} %", clock));
    }
    // And these give the graphics card more to do
    if (const u32 factor = values.resolution_factor.GetValue(); factor != 1) {
        add(true, factor == 0 ? "resolution of the window" : fmt::format("resolution {}x", factor));
    }
    add(values.antialiasing.GetValue() != AntiAliasingMethod::None, "antialiasing");
    add(values.render_3d.GetValue() != StereoRenderOption::Off, "3D");
    add(values.smooth_motion.GetValue(), "Smooth Motion");
    add(values.ambient_occlusion.GetValue() != AmbientOcclusion::Off, "Ambient Occlusion");
    add(values.rim_light.GetValue() != RimLight::Off, "Rim Light");
    add(GetSun().shadows != SunShadows::Off, "Sun Shadows");
    return slow;
}

void LogSettings() {
    const auto log_setting = [](std::string_view name, const auto& value) {
        LOG_INFO(Config, "{}: {}", name, value);
    };

    LOG_INFO(Config, "Fusion3DS Configuration:");
    log_setting("Core_UseCpuJit", values.use_cpu_jit.GetValue());
    log_setting("Core_UseFastInterp", values.use_fastinterp.GetValue());
    log_setting("Core_CPUClockPercentage", values.cpu_clock_percentage.GetValue());
    log_setting("Controller_UseArticController", values.use_artic_base_controller.GetValue());
    log_setting("Renderer_UseGLES", values.use_gles.GetValue());
    log_setting("Renderer_GraphicsAPI", GetGraphicsAPIName(values.graphics_api.GetValue()));
    log_setting("Renderer_AsyncShaders", values.async_shader_compilation.GetValue());
    log_setting("Renderer_ProcessorFirst", values.processor_first.GetValue());
    log_setting("Renderer_AsyncPresentation", values.async_presentation.GetValue());
    log_setting("Renderer_SpirvShaderGen", values.spirv_shader_gen.GetValue());
    log_setting("Renderer_DisableSpirvOptimizer", values.disable_spirv_optimizer.GetValue());
    log_setting("Renderer_Debug", values.renderer_debug.GetValue());
    log_setting("Renderer_PicaDebugging", values.pica_debugging.GetValue());
    log_setting("Renderer_UseHwShader", values.use_hw_shader.GetValue());
    log_setting("Renderer_ShadersAccurateMul", values.shaders_accurate_mul.GetValue());
    log_setting("Renderer_UseShaderJit", values.use_shader_jit.GetValue());
    log_setting("Renderer_UseResolutionFactor", values.resolution_factor.GetValue());
    log_setting("Renderer_SampleCount", values.antialiasing.GetValue());
    log_setting("Renderer_UseIntegerScaling", values.use_integer_scaling.GetValue());
    log_setting("Renderer_FrameLimit", values.frame_limit.GetValue());
    log_setting("Renderer_VSyncNew", values.use_vsync.GetValue());
    log_setting("Renderer_SkipDuplicateFrames", values.use_skip_duplicate_frames.GetValue());
    log_setting("Renderer_UseLimitFramesAheadOfGPU",
                values.use_limit_frames_ahead_of_gpu.GetValue());
    log_setting("Renderer_PostProcessingShader", values.pp_shader_name.GetValue());
    log_setting("Renderer_FilterMode", values.filter_mode.GetValue());
    log_setting("Renderer_TextureFilter", GetTextureFilterName(values.texture_filter.GetValue()));
    log_setting("Renderer_TextureSampling",
                GetTextureSamplingName(values.texture_sampling.GetValue()));
    log_setting("Renderer_DelayGameRenderThreadUs", values.delay_game_render_thread_us.GetValue());
    log_setting("Renderer_Simulate3DSGPUTimings", values.simulate_3ds_gpu_timings.GetValue());
    log_setting("Renderer_DisableRightEyeRender", values.disable_right_eye_render.GetValue());
    log_setting("Renderer_SmoothMotion", values.smooth_motion.GetValue());
    log_setting("Renderer_SmoothModels", values.smooth_models.GetValue());
    log_setting("Renderer_Widescreen", values.widescreen.GetValue());
    log_setting("Renderer_AmbientOcclusion", values.ambient_occlusion.GetValue());
    log_setting("Renderer_RimLight", values.rim_light.GetValue());
    log_setting("Renderer_SunShadows", values.sun_shadows.GetValue());
    log_setting("Renderer_LighterEffects", values.lighter_effects.GetValue());
    log_setting("Renderer_SunDirection", values.sun_direction.GetValue());
    log_setting("Renderer_SunHeight", values.sun_height.GetValue());
    log_setting("Renderer_SunDarkness", values.sun_darkness.GetValue());
    log_setting("Renderer_ScreenLook", values.screen_look.GetValue());
    log_setting("Stereoscopy_Render3d", values.render_3d.GetValue());
    log_setting("Stereoscopy_Factor3d", values.factor_3d.GetValue());
    log_setting("Stereoscopy_Swap_Eyes", values.swap_eyes_3d.GetValue());
    log_setting("Stereoscopy_Render_3d_to_which_display",
                values.render_3d_which_display.GetValue());
    log_setting("Stereoscopy_MonoRenderOption", values.mono_render_option.GetValue());
    if (values.render_3d.GetValue() == StereoRenderOption::Anaglyph) {
        log_setting("Renderer_AnaglyphShader", values.anaglyph_shader_name.GetValue());
    }
    log_setting("Layout_LayoutOption", values.layout_option.GetValue());
    log_setting("Layout_PortraitLayoutOption", values.portrait_layout_option.GetValue());
    log_setting("Layout_SecondaryDisplayLayout", values.secondary_display_layout.GetValue());
    log_setting("Layout_SwapScreen", values.swap_screen.GetValue());
    log_setting("Layout_UprightScreen", values.upright_screen.GetValue());
    log_setting("Layout_ScreenGap", values.screen_gap.GetValue());
    log_setting("Layout_LargeScreenProportion", values.large_screen_proportion.GetValue());
    log_setting("Layout_SmallScreenPosition", values.small_screen_position.GetValue());
    log_setting("Layout_SmallScreenPlace", values.small_screen_place.GetValue());
    log_setting("Layout_ScreenPieces", values.screen_pieces.GetValue());
    // log_setting("Layout_LayoutsToCycle",values.layouts_to_cycle.GetValue());
    log_setting("Utility_DumpTextures", values.dump_textures.GetValue());
    log_setting("Utility_CustomTextures", values.custom_textures.GetValue());
    log_setting("Utility_PreloadTextures", values.preload_textures.GetValue());
    log_setting("Utility_AsyncCustomLoading", values.async_custom_loading.GetValue());
    log_setting("Utility_UseDiskShaderCache", values.use_disk_shader_cache.GetValue());
    log_setting("Audio_Emulation", GetAudioEmulationName(values.audio_emulation.GetValue()));
    log_setting("Audio_OutputType", values.output_type.GetValue());
    log_setting("Audio_OutputDevice", values.output_device.GetValue());
#ifdef ENABLE_QT
    log_setting("Audio_BypassAudioEffects", values.bypass_audio_effects.GetValue());
#endif
    log_setting("Audio_InputType", values.input_type.GetValue());
    log_setting("Audio_InputDevice", values.input_device.GetValue());
    log_setting("Audio_EnableAudioStretching", values.enable_audio_stretching.GetValue());
    log_setting("Audio_EnableRealtime", values.enable_realtime_audio.GetValue());
    using namespace Service::CAM;
    log_setting("Camera_OuterRightName", values.camera_name[OuterRightCamera]);
    log_setting("Camera_OuterRightConfig", values.camera_config[OuterRightCamera]);
    log_setting("Camera_OuterRightFlip", values.camera_flip[OuterRightCamera]);
    log_setting("Camera_InnerName", values.camera_name[InnerCamera]);
    log_setting("Camera_InnerConfig", values.camera_config[InnerCamera]);
    log_setting("Camera_InnerFlip", values.camera_flip[InnerCamera]);
    log_setting("Camera_OuterLeftName", values.camera_name[OuterLeftCamera]);
    log_setting("Camera_OuterLeftConfig", values.camera_config[OuterLeftCamera]);
    log_setting("Camera_OuterLeftFlip", values.camera_flip[OuterLeftCamera]);
    log_setting("DataStorage_UseVirtualSd", values.use_virtual_sd.GetValue());
    log_setting("DataStorage_UseCustomStorage", values.use_custom_storage.GetValue());
    if (values.use_custom_storage) {
        log_setting("DataStorage_SdmcDir", FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir));
        log_setting("DataStorage_NandDir", FileUtil::GetUserPath(FileUtil::UserPath::NANDDir));
    }
    log_setting("System_IsNew3ds", values.is_new_3ds.GetValue());
    log_setting("System_LLEApplets", values.lle_applets.GetValue());
    log_setting("System_RegionValue", values.region_value.GetValue());
    log_setting("System_PluginLoader", values.plugin_loader_enabled.GetValue());
    log_setting("System_PluginLoaderAllowed", values.allow_plugin_loader.GetValue());
    log_setting("System_ApplyRegionFreePatch", values.apply_region_free_patch.GetValue());
    log_setting("Debugging_DelayStartForLLEModules", values.delay_start_for_lle_modules.GetValue());
    log_setting("Debugging_DeterministicAsyncOperations",
                values.deterministic_async_operations.GetValue());
    log_setting("Debugging_UseGdbstub", values.use_gdbstub.GetValue());
    log_setting("Debugging_GdbstubPort", values.gdbstub_port.GetValue());
    log_setting("Debugging_InstantDebugLog", values.instant_debug_log.GetValue());
    log_setting("Debugging_ToggleUniqueDataConsoleType",
                values.toggle_unique_data_console_type.GetValue());
    log_setting("Debugging_EnableExceptionHandler", values.enable_exception_handler.GetValue());
    const std::vector<std::string> slow = GetSlowSettings();
    LOG_INFO(Config, "Settings that cost speed: {}",
             slow.empty() ? "none" : fmt::format("{}", fmt::join(slow, ", ")));
}

static std::atomic_bool repeatable = false;

void SetRepeatable(bool is_repeatable) {
    repeatable = is_repeatable;
    if (is_repeatable) {
        LOG_INFO(Config,
                 "A movie: what the game does in the background takes the same time always");
    }
}

bool HasDeterministicAsyncOperations() {
    return repeatable || values.deterministic_async_operations.GetValue();
}

bool HasAsyncFsOperations() {
    return !repeatable && values.async_fs_operations.GetValue();
}

bool IsConfiguringGlobal() {
    return configuring_global;
}

void SetConfiguringGlobal(bool is_global) {
    configuring_global = is_global;
}

float Volume() {
    if (values.audio_muted) {
        return 0.0f;
    }
    return values.volume.GetValue();
}

void RestoreGlobalState(bool is_powered_on) {
    // If a game is running, DO NOT restore the global settings state
    if (is_powered_on) {
        return;
    }

    // Audio
    values.audio_emulation.SetGlobal(true);
    values.enable_audio_stretching.SetGlobal(true);
    values.enable_realtime_audio.SetGlobal(true);
    values.simulate_headphones_plugged.SetGlobal(true);
    values.volume.SetGlobal(true);

    // Core
    values.cpu_clock_percentage.SetGlobal(true);
    values.is_new_3ds.SetGlobal(true);
    values.lle_applets.SetGlobal(true);
    values.enable_required_online_lle_modules.SetGlobal(true);
    values.region_value.SetGlobal(true);

    // Renderer
    values.graphics_api.SetGlobal(true);
    values.physical_device.SetGlobal(true);
    values.spirv_shader_gen.SetGlobal(true);
    values.disable_spirv_optimizer.SetGlobal(true);
    values.async_shader_compilation.SetGlobal(true);
    values.processor_first.SetGlobal(true);
    values.async_presentation.SetGlobal(true);
    values.use_hw_shader.SetGlobal(true);
    values.use_disk_shader_cache.SetGlobal(true);
    values.shaders_accurate_mul.SetGlobal(true);
    values.use_vsync.SetGlobal(true);
    values.use_skip_duplicate_frames.SetGlobal(true);
    values.use_limit_frames_ahead_of_gpu.SetGlobal(true);
    values.use_display_refresh_rate_detection.SetGlobal(true);
    values.resolution_factor.SetGlobal(true);
    values.antialiasing.SetGlobal(true);
    values.use_integer_scaling.SetGlobal(true);
    values.frame_limit.SetGlobal(true);
    values.turbo_limit.SetGlobal(true);
    values.texture_filter.SetGlobal(true);
    values.texture_sampling.SetGlobal(true);
    values.delay_game_render_thread_us.SetGlobal(true);
    values.simulate_3ds_gpu_timings.SetGlobal(true);
    values.layout_option.SetGlobal(true);
    values.portrait_layout_option.SetGlobal(true);
    values.secondary_display_layout.SetGlobal(true);
    values.layouts_to_cycle.SetGlobal(true);
    values.swap_screen.SetGlobal(true);
    values.upright_screen.SetGlobal(true);
    values.large_screen_proportion.SetGlobal(true);
    values.screen_gap.SetGlobal(true);
    values.small_screen_position.SetGlobal(true);
    values.small_screen_place.SetGlobal(true);
    values.screen_pieces.SetGlobal(true);
    values.bg_red.SetGlobal(true);
    values.bg_green.SetGlobal(true);
    values.bg_blue.SetGlobal(true);
    values.render_3d.SetGlobal(true);
    values.swap_eyes_3d.SetGlobal(true);
    values.factor_3d.SetGlobal(true);
    values.filter_mode.SetGlobal(true);
    values.pp_shader_name.SetGlobal(true);
    values.anaglyph_shader_name.SetGlobal(true);
    values.dump_textures.SetGlobal(true);
    values.custom_textures.SetGlobal(true);
    values.preload_textures.SetGlobal(true);
    values.async_custom_loading.SetGlobal(true);
    values.disable_right_eye_render.SetGlobal(true);
    values.smooth_motion.SetGlobal(true);
    values.smooth_models.SetGlobal(true);
    values.widescreen.SetGlobal(true);
    values.ambient_occlusion.SetGlobal(true);
    values.rim_light.SetGlobal(true);
    values.sun_shadows.SetGlobal(true);
    values.lighter_effects.SetGlobal(true);
    values.sun_direction.SetGlobal(true);
    values.sun_height.SetGlobal(true);
    values.sun_darkness.SetGlobal(true);
    values.screen_look.SetGlobal(true);
}

/// Gets the graphics API that should be used; not necessarily one set in settings
Settings::GraphicsAPI GetWorkingGraphicsAPI() {
    auto graphics_api = Settings::values.graphics_api.GetValue();
#if defined(ANDROID) && !defined(HAVE_LIBRETRO)
    if (AndroidUtils::IsUsingAngleForOpenGL()) {
        graphics_api = Settings::GraphicsAPI::Vulkan;
    }
#endif
    return graphics_api;
}

void LoadProfile(int index) {
    Settings::values.current_input_profile = Settings::values.input_profiles[index];
    Settings::values.current_input_profile_index = index;
}

void SaveProfile(int index) {
    Settings::values.input_profiles[index] = Settings::values.current_input_profile;
}

void CreateProfile(std::string name) {
    Settings::InputProfile profile = values.current_input_profile;
    profile.name = std::move(name);
    Settings::values.input_profiles.push_back(std::move(profile));
    Settings::values.current_input_profile_index =
        static_cast<int>(Settings::values.input_profiles.size()) - 1;
    Settings::LoadProfile(Settings::values.current_input_profile_index);
}

void DeleteProfile(int index) {
    Settings::values.input_profiles.erase(Settings::values.input_profiles.begin() + index);
    Settings::LoadProfile(0);
}

void RenameCurrentProfile(std::string new_name) {
    Settings::values.current_input_profile.name = std::move(new_name);
}
} // namespace Settings
