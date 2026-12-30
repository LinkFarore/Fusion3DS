// Copyright 2019-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <codecvt>
#include <functional>
#include <optional>
#include <thread>
#include <utility>
#include <dlfcn.h>

#include <android/api-level.h>
#include <android/native_window_jni.h>
#include <core/hw/aes/key.h>
#include <core/loader/smdh.h>
#include <core/system_titles.h>

#include <core/hle/service/cfg/cfg.h>
#include "audio_core/dsp_interface.h"
#include "common/arch.h"

#if CITRA_ARCH(arm64)
#include "common/aarch64/cpu_detect.h"
#elif CITRA_ARCH(x86_64)
#include "common/x64/cpu_detect.h"
#endif

#include "common/common_paths.h"
#include "common/dynamic_library.h"
#include "common/file_derived.h"
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "common/logging/log.h"
#include "common/microprofile.h"
#include "common/play_time_manager.h"
#include "common/scm_rev.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "common/string_util.h"
#include "common/thread.h"
#include "core/core.h"
#include "core/frontend/applets/default_applets.h"
#include "core/frontend/camera/factory.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "core/hle/service/nfc/nfc.h"
#include "core/hw/unique_data.h"
#include "core/loader/loader.h"
#include "core/savestate.h"
#include "core/system_titles.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/small_screen.h"
#include "fusion/setup/console_setup.h"
#include "jni/android_common/android_common.h"
#include "jni/applets/mii_selector.h"
#include "jni/applets/swkbd.h"
#include "jni/camera/ndk_camera.h"
#include "jni/camera/still_image_camera.h"
#include "jni/config.h"
#include "jni/game_loop.h"
#include "jni/game_runs.h"
#include "network/announce_multiplayer_session.h"

#ifdef ENABLE_OPENGL
#include "jni/emu_window/emu_window_gl.h"
#endif

#ifdef ENABLE_VULKAN
#include "jni/emu_window/emu_window_vk.h"
#if CITRA_ARCH(arm64)
#include <adrenotools/driver.h>
#endif
#endif

#include "common/android_utils.h"
#include "jni/id_cache.h"
#include "jni/input_manager.h"
#include "jni/ndk_motion.h"
#include "multiplayer.h"
#include "video_core/debug_utils/debug_utils.h"
#include "video_core/gpu.h"
#include "video_core/renderer_base.h"

namespace {

ANativeWindow* s_surface;
ANativeWindow* s_secondary_surface;

enum class CompressionStatus : jint {
    Success = 0,
    Compress_Unsupported = 1,
    Compress_AlreadyCompressed = 2,
    Compress_Failed = 3,
    Decompress_Unsupported = 4,
    Decompress_NotCompressed = 5,
    Decompress_Failed = 6,
    Installed_Application = 7,
};

std::shared_ptr<Common::DynamicLibrary> vulkan_library{};
std::unique_ptr<EmuWindow_Android> window;
std::unique_ptr<EmuWindow_Android> secondary_window;
// Fusion3DS: held while one of the two pointers above changes, and while the UI thread hands over a
// touch or a stop. A finger can still be on the screen when the game has ended.
std::mutex window_mutex;

std::unique_ptr<PlayTime::PlayTimeManager> play_time_manager;
jlong ptm_current_title_id = std::numeric_limits<jlong>::max(); // Arbitrary default value

// Fusion3DS: which start of a game the app means, and the loop of its thread. The two flags are
// only read here.
GameRuns runs;
GameLoop game_loop{runs};
const std::atomic<bool>& stop_run = runs.stop;
const std::atomic<bool>& pause_emulation = runs.pause;

std::mutex running_mutex;

// Fusion3DS: a menu chose another look while the game is paused, but there was nothing to draw on.
// Guarded by surface_mutex.
bool look_waits_for_surface = false;
// Fusion3DS: present_thread has to show a picture although the game is paused.
std::atomic<bool> present_paused{false};

// Guards the lifetime of s_surface/s_secondary_surface and the (re)creation of the
// EmuWindow_Android and renderer objects that consume them. Android may destroy or replace the
// Surface passed to us (on rotation, or if the fragment hosting the SurfaceView is torn
// down and recreated) from the UI thread at any time, including while the renderer is still
// being constructed on the emulation thread in RunCitra(). Without this lock, the UI thread can
// release/replace the ANativeWindow while it is concurrently being used to create the
// initial Vulkan/EGL surface, resulting in a use-after-free. A recursive mutex is needed
// due to the locking pattern used in RunCitra().
std::recursive_mutex surface_mutex;

// Signalled whenever s_surface or s_secondary_surface goes from null to non-null. Used by the
// System::Init() callback to block the renderer (re)creation (initial boot or a
// savestate load) until a surface actually exists, instead of giving
// VideoCore a null ANativeWindow.
std::condition_variable_any surface_cv;

std::string inserted_cartridge;

// OpenGL only: presents each frame as soon as the emulation thread has drawn it.
std::jthread present_thread;

// Android Multiplayer which can be initialized with parameters
std::unique_ptr<AndroidMultiplayer> multiplayer{nullptr};
std::shared_ptr<Network::AnnounceMultiplayerSession> announce_multiplayer_session;

} // Anonymous namespace

static jobject ToJavaCoreError(Core::System::ResultStatus result) {
    static const std::map<Core::System::ResultStatus, const char*> CoreErrorNameMap{
        {Core::System::ResultStatus::ErrorSystemFiles, "ErrorSystemFiles"},
        {Core::System::ResultStatus::ErrorSavestate, "ErrorSavestate"},
        {Core::System::ResultStatus::ErrorArticDisconnected, "ErrorArticDisconnected"},
        {Core::System::ResultStatus::ErrorN3DSApplication, "ErrorN3DSApplication"},
        {Core::System::ResultStatus::ErrorCoreExceptionRaised, "ErrorCoreExceptionRaised"},
        {Core::System::ResultStatus::ErrorSavestateBuildMismatch, "ErrorSavestateBuildMismatch"},
        {Core::System::ResultStatus::ErrorShaderCacheCrash, "ErrorShaderCacheCrash"},
        {Core::System::ResultStatus::ErrorUnknown, "ErrorUnknown"},
    };

    const auto name = CoreErrorNameMap.count(result) ? CoreErrorNameMap.at(result) : "ErrorUnknown";

    JNIEnv* env = IDCache::GetEnvForThread();
    const jclass core_error_class = IDCache::GetCoreErrorClass();
    return env->GetStaticObjectField(
        core_error_class, env->GetStaticFieldID(core_error_class, name,
                                                "Lorg/citra/citra_emu/NativeLibrary$CoreError;"));
}

static bool HandleCoreError(Core::System::ResultStatus result, const std::string& details) {
    JNIEnv* env = IDCache::GetEnvForThread();
    return env->CallStaticBooleanMethod(IDCache::GetNativeLibraryClass(), IDCache::GetOnCoreError(),
                                        ToJavaCoreError(result),
                                        env->NewStringUTF(details.c_str())) != JNI_FALSE;
}

static void LoadDiskCacheProgress(VideoCore::LoadCallbackStage stage, int progress, int max,
                                  const std::string& object) {
    JNIEnv* env = IDCache::GetEnvForThread();
    env->CallStaticVoidMethod(IDCache::GetDiskCacheProgressClass(),
                              IDCache::GetDiskCacheLoadProgress(),
                              IDCache::GetJavaLoadCallbackStage(stage), static_cast<jint>(progress),
                              static_cast<jint>(max), env->NewStringUTF(object.c_str()));
}

static Camera::NDK::Factory* g_ndk_factory{};

bool EmuWindow_Android::WithSurface(const std::function<void()>& use) {
    std::scoped_lock lock(surface_mutex);
    if (!window_info.render_surface) {
        return false;
    }
    use();
    return true;
}

/// Fusion3DS: the old window is destroyed when the lock is free again.
static void SetWindow(std::unique_ptr<EmuWindow_Android>& where,
                      std::unique_ptr<EmuWindow_Android> new_window) {
    std::scoped_lock lock{window_mutex};
    where.swap(new_window);
}

/// Fusion3DS: ends a game, or a start of one. Only that one, so it may come late. Its thread writes
/// the save state that was asked for last and shuts the console down, while the app goes on.
/// Returns false if the game was not meant, or had not begun. Must not wait for surface_mutex,
/// which the thread of a game holds as long as it loads.
static bool StopRun(int run) {
    const bool had_begun = runs.Stop(run);
    surface_cv.notify_all();
    if (!had_begun) {
        return false;
    }
    {
        std::scoped_lock lock{window_mutex};
        if (window) {
            window->StopPresenting();
        }
        if (secondary_window) {
            secondary_window->StopPresenting();
        }
    }
    // The game may stand still, because the app has no window for its pictures any more. If the
    // lock is taken, it does not.
    if (std::unique_lock lock{surface_mutex, std::try_to_lock}) {
        auto& system = Core::System::GetInstance();
        if (const auto powered_on = system.KeepPoweredOn()) {
            system.GPU().Renderer().WaitForSurface(false);
        }
    }
    game_loop.Wake();
    return true;
}

static void PresentLoop(std::stop_token stop_token) {
    Common::SetCurrentThreadName("GLPresent");
    while (!stop_token.stop_requested()) {
        if (!window->WaitForFrame(std::chrono::milliseconds(100))) {
            continue;
        }
        std::scoped_lock lock(surface_mutex);
        if (stop_run || (pause_emulation && !present_paused.exchange(false))) {
            continue;
        }
        window->TryPresenting();
        if (secondary_window) {
            secondary_window->TryPresenting();
        }
    }
    window->DonePresenting();
    if (secondary_window) {
        secondary_window->DonePresenting();
    }
}

/// Fusion3DS: wakes up the emulation thread of a paused game, so that it calls RedrawPaused.
static void WakeForLook() {
    game_loop.WakeForLook();
}

/// Fusion3DS: shows the picture of a paused game again if a menu chose another look. Only for the
/// emulation thread.
static void RedrawPaused() {
    {
        std::scoped_lock lock(surface_mutex);
        if (!s_surface) {
            // The app shows another page just now, such as the settings.
            look_waits_for_surface = true;
            return;
        }
    }
    if (!Core::System::GetInstance().GPU().Renderer().Redraw()) {
        return;
    }
    // With OpenGL this wakes up present_thread. It also takes over another surface.
    present_paused = true;
    window->PollEvents();
    if (secondary_window) {
        secondary_window->PollEvents();
    }
}

static void TryShutdown() {
    if (present_thread.joinable()) {
        present_thread.request_stop();
        present_thread.join();
    }

    std::scoped_lock surface_lock(surface_mutex);

    if (!window) {
        return;
    }

    window->DoneCurrent();
    if (secondary_window) {
        secondary_window->DoneCurrent();
    }

    Core::System& system{Core::System::GetInstance()};

    system.Shutdown();
    system.EjectCartridge();

    SetWindow(window, nullptr);
    SetWindow(secondary_window, nullptr);

    InputManager::Shutdown();
    MicroProfileShutdown();
}

static bool CheckMicPermission() {
    return IDCache::GetEnvForThread()->CallStaticBooleanMethod(IDCache::GetNativeLibraryClass(),
                                                               IDCache::GetRequestMicPermission());
}

/// Returns false if `goes_on` says so before there is a surface.
static bool WaitForEmulationSurfaces(std::unique_lock<std::recursive_mutex>& surface_lock,
                                     const std::function<bool()>& goes_on) {
    // Fusion3DS: when the app comes back to the front, both are on their way. The first one may go
    // again meanwhile. Without the second one the game starts all the same.
    constexpr auto check_interval = std::chrono::milliseconds(100);
    std::optional<std::chrono::steady_clock::time_point> first_came;
    while (goes_on()) {
        if (!s_surface) {
            first_came.reset();
        } else {
            const auto now = std::chrono::steady_clock::now();
            if (!first_came) {
                first_came = now;
            }
            if (s_secondary_surface || now - *first_came >= std::chrono::seconds(2)) {
                return true;
            }
        }
        surface_cv.wait_for(surface_lock, check_interval);
    }
    return false;
}

static Core::System::ResultStatus RunCitra(const std::string& filepath, int run) {
    // Citra core only supports a single running instance
    std::scoped_lock lock(running_mutex);

    // Fusion3DS: the game before may have taken a while to end
    if (!runs.IsWanted(run)) {
        return Core::System::ResultStatus::Success;
    }

    LOG_INFO(Frontend, "Fusion3DS starting...");
    Fusion::Pieces::ShowPage(0);

    MicroProfileOnThreadCreate("EmuThread");

    if (filepath.empty()) {
        LOG_CRITICAL(Frontend, "Failed to load ROM: No ROM specified");
        return Core::System::ResultStatus::ErrorLoader;
    }

    Core::System& system{Core::System::GetInstance()};

    // Acquired for the whole window/renderer construction below (and released again once
    // system.Load() has finished setting up the renderer), so that a concurrent
    // surfaceChanged/surfaceDestroyed callback from the UI thread cannot release or replace
    // s_surface/s_secondary_surface while they're still being used.
    std::unique_lock<std::recursive_mutex> surface_lock(surface_mutex);

    // Fusion3DS: the player may leave before there is one, and open another game. This one must not
    // take the windows of that.
    if (!WaitForEmulationSurfaces(surface_lock, [run] { return runs.IsWanted(run); })) {
        return Core::System::ResultStatus::Success;
    }

    if (!inserted_cartridge.empty()) {
        system.InsertCartridge(inserted_cartridge);
    }

    // We also need to lock the surface mutex when System::Init() is called.
    // This is because save state saving and loading may call System::Init
    // on its own which does GPU reinitialization.
    // This is why a recursive mutex is needed, as System::Load() also calls
    // System::Init() which in this RunCitra() function would result in a deadlock.
    system.RegisterOnInitCallback([](bool init_start) {
        if (init_start) {
            surface_mutex.lock();
            // A savestate load re-enters here later, well after surface_lock in RunCitra() has
            // already been released. If a rotation destroyed s_surface just before this callback
            // acquired the lock, wait here for surfaceChanged() to hand us a new one rather than
            // proceeding into CreateSurface() with a null window. During the very first call
            // (initial boot) this never actually blocks, since surfaceChanged/surfaceDestroyed
            // cannot run concurrently here, this same thread still holds surface_lock above
            // for the whole boot sequence.
            // Fusion3DS: the same for the second window, which goes together with the first one
            // when the player leaves the app. stop_run is still set during the initial boot.
            if (!s_surface || (!s_secondary_surface && !stop_run)) {
                std::unique_lock<std::recursive_mutex> wait_lock(surface_mutex, std::adopt_lock);
                // It cannot give up, as the renderer would be made without a window. A game that
                // was stopped meanwhile gets the windows of the next one, and ends then.
                WaitForEmulationSurfaces(wait_lock, [] { return true; });
                wait_lock.release();
            }
        } else {
            surface_mutex.unlock();
        }
    });

    EGLContext* shared_context;

    // Load game-specific settings overlay if available
    u64 program_id{};
    FileUtil::SetCurrentRomPath(filepath);
    auto app_loader = Loader::GetLoader(filepath);
    if (app_loader) {
        app_loader->ReadProgramId(program_id);
        system.RegisterAppLoaderEarly(app_loader);
    }

    // Forces a config reload on game boot, if the user changed settings in the UI
    Config game_config(program_id);
    system.ApplySettings();
    Settings::LogSettings();

    bool opengl_windows = false;
    switch (Settings::GetWorkingGraphicsAPI()) {
#ifdef ENABLE_OPENGL
    case Settings::GraphicsAPI::OpenGL:
        SetWindow(window, std::make_unique<EmuWindow_Android_OpenGL>(system, s_surface, false));
        opengl_windows = true;
        shared_context = window->GetEGLContext();
        SetWindow(secondary_window, std::make_unique<EmuWindow_Android_OpenGL>(
                                        system, s_secondary_surface, true, shared_context));
        break;
#endif
#ifdef ENABLE_VULKAN
    case Settings::GraphicsAPI::Vulkan:
        SetWindow(window,
                  std::make_unique<EmuWindow_Android_Vulkan>(s_surface, vulkan_library, false));
        SetWindow(secondary_window, std::make_unique<EmuWindow_Android_Vulkan>(
                                        s_secondary_surface, vulkan_library, true));
        break;
#endif
    default:
        LOG_CRITICAL(Frontend,
                     "Unknown or unsupported graphics API {}, falling back to available default",
                     Settings::GetWorkingGraphicsAPI());
#ifdef ENABLE_OPENGL
        SetWindow(window, std::make_unique<EmuWindow_Android_OpenGL>(system, s_surface, false));
        opengl_windows = true;
        shared_context = window->GetEGLContext();
        SetWindow(secondary_window, std::make_unique<EmuWindow_Android_OpenGL>(
                                        system, s_secondary_surface, true, shared_context));

#elif ENABLE_VULKAN
        SetWindow(window,
                  std::make_unique<EmuWindow_Android_Vulkan>(s_surface, vulkan_library, false));
        SetWindow(secondary_window, std::make_unique<EmuWindow_Android_Vulkan>(
                                        s_secondary_surface, vulkan_library, true));
#else
        // TODO: Add a null renderer backend for this, perhaps.
#error "At least one renderer must be enabled."
#endif
        break;
    }

    Camera::RegisterFactory("image", std::make_unique<Camera::StillImage::Factory>());

    auto ndk_factory = std::make_unique<Camera::NDK::Factory>();
    g_ndk_factory = ndk_factory.get();
    Camera::RegisterFactory("ndk", std::move(ndk_factory));

    // Register frontend applets
    Frontend::RegisterDefaultApplets(system);
    system.RegisterMiiSelector(std::make_shared<MiiSelector::AndroidMiiSelector>());
    system.RegisterSoftwareKeyboard(std::make_shared<SoftwareKeyboard::AndroidKeyboard>());

    // Register microphone permission check
    system.RegisterMicPermissionCheck(&CheckMicPermission);

    // No PICA debugging on Android
    if (Settings::values.pica_debugging) {
        Pica::g_debug_context = Pica::DebugContext::Construct();
    } else {
        Pica::g_debug_context.reset();
    }

    InputManager::Init();

    window->MakeCurrent();

    const Core::System::ResultStatus load_result{
        system.Load(*window, filepath, secondary_window.get())};

    // At this point, the surface has already been used, so the mutex can be unlocked.
    surface_lock.unlock();

    if (load_result != Core::System::ResultStatus::Success) {
        return load_result;
    }

    if (!runs.Begin(run)) {
        TryShutdown();
        return Core::System::ResultStatus::Success;
    }

    // Fusion3DS: the player may have left the app meanwhile. The check afterwards is for one who
    // comes back just now.
    if (auto* handler = InputManager::NDKMotionHandler(); handler && pause_emulation) {
        handler->DisableSensors();
        if (!pause_emulation) {
            handler->EnableSensors();
        }
    }

    LoadDiskCacheProgress(VideoCore::LoadCallbackStage::Prepare, 0, 0, "");

    system.GPU().ApplyPerProgramSettings(program_id);

    std::unique_ptr<Frontend::GraphicsContext> cpu_context;
    system.GPU().Renderer().Rasterizer()->LoadDefaultDiskResources(stop_run,
                                                                   &LoadDiskCacheProgress);

    if (!stop_run) {
        LoadDiskCacheProgress(VideoCore::LoadCallbackStage::Complete, 0, 0, "");
    }

    SCOPE_EXIT({ TryShutdown(); });

    if (opengl_windows) {
        present_thread = std::jthread(PresentLoop);
    }

    system.RegisterCoreLoopThreadId();

    Fusion::Look::OnShow(&WakeForLook);

    const auto show_error = [&system](Core::System::ResultStatus result) {
        auto* handler = InputManager::NDKMotionHandler();
        if (handler) {
            handler->DisableSensors();
        }
        // False: the player wants the game to end
        const bool goes_on = HandleCoreError(result, system.GetStatusDetails());
        handler = InputManager::NDKMotionHandler();
        if (goes_on && handler && !pause_emulation) {
            handler->EnableSensors();
        }
        return goes_on;
    };
    const auto after_pause = [] {
        present_paused = false;
        window->PollEvents();
    };
    const auto wait_for_window = [&system](bool wait) {
        if (system.IsPoweredOn()) {
            system.GPU().Renderer().WaitForSurface(wait);
        }
    };

    // Start running emulation. ShutdownRequested also exits the emulation activity.
    return game_loop.Run(system, {show_error, &RedrawPaused, after_pause, wait_for_window});
}

void InitializeGpuDriver(const std::string& hook_lib_dir, const std::string& custom_driver_dir,
                         const std::string& custom_driver_name,
                         const std::string& file_redirect_dir) {
#if defined(ENABLE_VULKAN) && CITRA_ARCH(arm64)
    void* handle{};
    const char* file_redirect_dir_{};
    int featureFlags{};

    // Enable driver file redirection when renderer debugging is enabled.
    if (Settings::values.renderer_debug && file_redirect_dir.size()) {
        featureFlags |= ADRENOTOOLS_DRIVER_FILE_REDIRECT;
        file_redirect_dir_ = file_redirect_dir.c_str();
    }

    // Try to load a custom driver.
    if (custom_driver_name.size()) {
        handle = adrenotools_open_libvulkan(
            RTLD_NOW, featureFlags | ADRENOTOOLS_DRIVER_CUSTOM, nullptr, hook_lib_dir.c_str(),
            custom_driver_dir.c_str(), custom_driver_name.c_str(), file_redirect_dir_, nullptr);
    }

    // Try to load the system driver.
    if (!handle) {
        handle = adrenotools_open_libvulkan(RTLD_NOW, featureFlags, nullptr, hook_lib_dir.c_str(),
                                            nullptr, nullptr, file_redirect_dir_, nullptr);
    }

    // Without a handle the renderer opens the system driver itself.
    if (!handle) {
        LOG_ERROR(Frontend, "adrenotools could not open a Vulkan driver, using the system's");
        vulkan_library.reset();
        return;
    }

    vulkan_library = std::make_shared<Common::DynamicLibrary>(handle);
#endif
}

extern "C" {

void Java_org_citra_citra_1emu_NativeLibrary_surfaceChanged(JNIEnv* env,
                                                            [[maybe_unused]] jobject obj,
                                                            jobject surf) {
    std::scoped_lock lock(surface_mutex);

    if (s_surface) {
        ANativeWindow_release(s_surface);
        s_surface = nullptr;
    }
    s_surface = ANativeWindow_fromSurface(env, surf);
    if (!s_surface) {
        LOG_WARNING(Frontend, "Surface changed, but failed to acquire the native window");
        return;
    }
    // Wake up any System::Init() currently blocked waiting for a live surface
    // (can happen when loading savestates and the screen rotates).
    surface_cv.notify_all();

    bool notify = false;
    if (window) {
        notify = window->OnSurfaceChanged(s_surface);
    }

    auto& system = Core::System::GetInstance();
    if (const auto powered_on = system.KeepPoweredOn(); notify && powered_on) {
        system.GPU().Renderer().NotifySurfaceChanged(false);
    }
    if (std::exchange(look_waits_for_surface, false)) {
        WakeForLook();
    }

    LOG_INFO(Frontend, "Surface changed");
}

void Java_org_citra_citra_1emu_NativeLibrary_secondarySurfaceChanged(JNIEnv* env,
                                                                     [[maybe_unused]] jobject obj,
                                                                     jobject surf) {
    std::scoped_lock lock(surface_mutex);

    auto& system = Core::System::GetInstance();

    if (s_secondary_surface) {
        ANativeWindow_release(s_secondary_surface);
        s_secondary_surface = nullptr;
    }
    s_secondary_surface = ANativeWindow_fromSurface(env, surf);
    if (!s_secondary_surface) {
        return;
    }
    surface_cv.notify_all();

    bool notify = false;
    if (secondary_window) {
        // Second window already created, so update it
        notify = secondary_window->OnSurfaceChanged(s_secondary_surface);

        // Log the dimensions for debugging
        int32_t width = ANativeWindow_getWidth(s_secondary_surface);
        int32_t height = ANativeWindow_getHeight(s_secondary_surface);
        LOG_INFO(Frontend, "Secondary Surface changed to {}x{}", width, height);
    } else {
        LOG_WARNING(Frontend,
                    "Second Window does not exist in native.cpp but surface changed. Ignoring.");
    }

    if (const auto powered_on = system.KeepPoweredOn(); notify && powered_on) {
        system.GPU().Renderer().NotifySurfaceChanged(true);
    }

    LOG_INFO(Frontend, "Secondary Surface changed");
}

void Java_org_citra_citra_1emu_NativeLibrary_secondarySurfaceDestroyed(
    JNIEnv* env, [[maybe_unused]] jobject obj) {
    std::scoped_lock lock(surface_mutex);

    if (s_secondary_surface != nullptr) {
        ANativeWindow_release(s_secondary_surface);
        s_secondary_surface = nullptr;
        // Fusion3DS: a renderer that is made now, for a save state, must not use it any more
        if (secondary_window) {
            secondary_window->OnSurfaceChanged(nullptr);
        }
    }

    LOG_INFO(Frontend, "Secondary Surface Destroyed");
}

void Java_org_citra_citra_1emu_NativeLibrary_surfaceDestroyed([[maybe_unused]] JNIEnv* env,
                                                              [[maybe_unused]] jobject obj) {
    std::scoped_lock lock(surface_mutex);

    if (s_surface != nullptr) {
        ANativeWindow_release(s_surface);
        s_surface = nullptr;
        if (window) {
            window->OnSurfaceChanged(s_surface);
        }
    }
}

void JNICALL Java_org_citra_citra_1emu_NativeLibrary_initializeGpuDriver(
    JNIEnv* env, jobject obj, jstring hook_lib_dir, jstring custom_driver_dir,
    jstring custom_driver_name, jstring file_redirect_dir) {
    InitializeGpuDriver(GetJString(env, hook_lib_dir), GetJString(env, custom_driver_dir),
                        GetJString(env, custom_driver_name), GetJString(env, file_redirect_dir));
}

void Java_org_citra_citra_1emu_NativeLibrary_notifyOrientationChange([[maybe_unused]] JNIEnv* env,
                                                                     [[maybe_unused]] jobject obj,
                                                                     jint layout_option,
                                                                     jint rotation,
                                                                     jboolean portrait) {
    Settings::values.layout_option = static_cast<Settings::LayoutOption>(layout_option);
}
void Java_org_citra_citra_1emu_NativeLibrary_updateFramebuffer([[maybe_unused]] JNIEnv* env,
                                                               [[maybe_unused]] jobject obj,
                                                               jboolean is_portrait_mode) {
    auto& system = Core::System::GetInstance();
    if (const auto powered_on = system.KeepPoweredOn()) {
        system.GPU().Renderer().UpdateCurrentFramebufferLayout(is_portrait_mode);
    }
}

void Java_org_citra_citra_1emu_NativeLibrary_swapScreens([[maybe_unused]] JNIEnv* env,
                                                         [[maybe_unused]] jobject obj,
                                                         jboolean swap_screens, jint rotation) {
    Settings::values.swap_screen = swap_screens;
    auto& system = Core::System::GetInstance();
    if (const auto powered_on = system.KeepPoweredOn()) {
        system.GPU().Renderer().UpdateCurrentFramebufferLayout(AndroidUtils::IsPortraitMode());
    }
    InputManager::screen_rotation = rotation;
    Camera::NDK::g_rotation = rotation;
}

// Fusion3DS: the UI thread is the one that updates the layout, so only it calls these.
void Java_org_citra_citra_1emu_NativeLibrary_showLowerScreenLarge([[maybe_unused]] JNIEnv* env,
                                                                  [[maybe_unused]] jobject obj,
                                                                  jboolean shows) {
    std::scoped_lock lock{window_mutex};
    if (window) {
        window->ShowLowerScreenLarge(shows);
        WakeForLook();
    }
}

void Java_org_citra_citra_1emu_NativeLibrary_showScreenPage([[maybe_unused]] JNIEnv* env,
                                                            [[maybe_unused]] jobject obj,
                                                            jint page) {
    if (page >= 0) {
        Fusion::Pieces::ShowPage(static_cast<u32>(page));
    } else {
        Layout::ShowNextPage();
    }
    auto& system = Core::System::GetInstance();
    if (const auto powered_on = system.KeepPoweredOn()) {
        system.GPU().Renderer().UpdateCurrentFramebufferLayout(AndroidUtils::IsPortraitMode());
        WakeForLook();
    }
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_editSmallScreen([[maybe_unused]] JNIEnv* env,
                                                                 [[maybe_unused]] jobject obj,
                                                                 jboolean is_editing,
                                                                 jfloat scale) {
    std::scoped_lock lock{window_mutex};
    if (!window) {
        return JNI_FALSE;
    }
    window->DropSmallScreen();
    window->SetSmallScreenScale(scale);
    window->ShowSmallScreenHandles(is_editing);
    WakeForLook();
    return static_cast<jboolean>(window->CanMoveSmallScreen());
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_holdSmallScreen([[maybe_unused]] JNIEnv* env,
                                                                 [[maybe_unused]] jobject obj,
                                                                 jint x, jint y) {
    std::scoped_lock lock{window_mutex};
    // A finger is on the whole of it, because the game gets no touches meanwhile
    return static_cast<jboolean>(window && window->HoldSmallScreen(x, y, true));
}

void Java_org_citra_citra_1emu_NativeLibrary_dragSmallScreen([[maybe_unused]] JNIEnv* env,
                                                             [[maybe_unused]] jobject obj, jint x,
                                                             jint y) {
    std::scoped_lock lock{window_mutex};
    if (window) {
        window->DragSmallScreen(x, y);
        WakeForLook();
    }
}

jstring Java_org_citra_citra_1emu_NativeLibrary_releaseSmallScreen(JNIEnv* env,
                                                                   [[maybe_unused]] jobject obj) {
    std::scoped_lock lock{window_mutex};
    const auto place = window ? window->ReleaseSmallScreen() : std::nullopt;
    return ToJString(env, place ? Fusion::SmallScreen::ToText(*place) : std::string{});
}

void Java_org_citra_citra_1emu_NativeLibrary_placeSmallScreen(JNIEnv* env,
                                                              [[maybe_unused]] jobject obj,
                                                              jstring j_place) {
    Settings::values.small_screen_place = GetJString(env, j_place);
    auto& system = Core::System::GetInstance();
    if (const auto powered_on = system.KeepPoweredOn()) {
        system.GPU().Renderer().UpdateCurrentFramebufferLayout(AndroidUtils::IsPortraitMode());
        WakeForLook();
    }
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_areKeysAvailable([[maybe_unused]] JNIEnv* env,
                                                                  [[maybe_unused]] jobject obj) {
    HW::AES::InitKeys();
    return HW::AES::IsKeyXAvailable(HW::AES::KeySlotID::NCCHSecure1) &&
           HW::AES::IsKeyXAvailable(HW::AES::KeySlotID::NCCHSecure2);
}

jstring Java_org_citra_citra_1emu_NativeLibrary_getHomeMenuPath(JNIEnv* env,
                                                                [[maybe_unused]] jobject obj,
                                                                jint region) {
    const std::string path = Core::GetHomeMenuNcchPath(region);
    if (FileUtil::Exists(path)) {
        return ToJString(env, path);
    }
    return ToJString(env, "");
}

jint Java_org_citra_citra_1emu_NativeLibrary_compressFileNative(JNIEnv* env, jobject obj,
                                                                jstring j_input_path,
                                                                jstring j_output_path) {
    const std::string input_path = GetJString(env, j_input_path);
    const std::string output_path = GetJString(env, j_output_path);

    if (Service::FS::IsInstalledApplication(input_path)) {
        return static_cast<jint>(CompressionStatus::Installed_Application);
    }

    auto loader_info = Loader::GetLoaderFileInfo(input_path);
    if (!loader_info.is_valid || !loader_info.is_compress_supported) {
        LOG_ERROR(
            Frontend,
            "Error compressing file {}, the selected file is not a compatible 3DS ROM format or is "
            "encrypted.",
            input_path);
        return static_cast<jint>(CompressionStatus::Compress_Unsupported);
    }
    if (loader_info.is_compressed) {
        LOG_ERROR(Frontend, "Error compressing file {}, the selected file is already compressed",
                  input_path);
        return static_cast<jint>(CompressionStatus::Compress_AlreadyCompressed);
    }

    auto progress = [](std::size_t processed, std::size_t total) {
        JNIEnv* env = IDCache::GetEnvForThread();
        env->CallStaticVoidMethod(IDCache::GetNativeLibraryClass(),
                                  IDCache::GetCompressProgressMethod(), static_cast<jlong>(total),
                                  static_cast<jlong>(processed));
    };

    bool success = FileUtil::CompressZ3DSFile(input_path, output_path, loader_info.underlying_magic,
                                              loader_info.default_compress_frame_size, progress,
                                              loader_info.default_metadata);
    if (!success) {
        FileUtil::Delete(output_path);
        return static_cast<jint>(CompressionStatus::Compress_Failed);
    }

    return static_cast<jint>(CompressionStatus::Success);
}

jint Java_org_citra_citra_1emu_NativeLibrary_decompressFileNative(JNIEnv* env, jobject obj,
                                                                  jstring j_input_path,
                                                                  jstring j_output_path) {
    const std::string input_path = GetJString(env, j_input_path);
    const std::string output_path = GetJString(env, j_output_path);

    if (Service::FS::IsInstalledApplication(input_path)) {
        return static_cast<jint>(CompressionStatus::Installed_Application);
    }

    auto loader_info = Loader::GetLoaderFileInfo(input_path);
    if (!loader_info.is_valid || !loader_info.is_compress_supported) {
        LOG_ERROR(Frontend,
                  "Error decompressing file {}, the selected file is not a compatible 3DS ROM "
                  "format or is "
                  "encrypted.",
                  input_path);
        return static_cast<jint>(CompressionStatus::Decompress_Unsupported);
    }
    if (!loader_info.is_compressed) {
        LOG_ERROR(Frontend,
                  "Error decompressing file {}, the selected file is already decompressed",
                  input_path);
        return static_cast<jint>(CompressionStatus::Decompress_NotCompressed);
    }

    auto progress = [](std::size_t processed, std::size_t total) {
        JNIEnv* env = IDCache::GetEnvForThread();
        env->CallStaticVoidMethod(IDCache::GetNativeLibraryClass(),
                                  IDCache::GetCompressProgressMethod(), static_cast<jlong>(total),
                                  static_cast<jlong>(processed));
    };

    bool success = FileUtil::DeCompressZ3DSFile(input_path, output_path, progress);
    if (!success) {
        FileUtil::Delete(output_path);
        return static_cast<jint>(CompressionStatus::Decompress_Failed);
    }

    return static_cast<jint>(CompressionStatus::Success);
}

jstring Java_org_citra_citra_1emu_NativeLibrary_getRecommendedExtension(
    JNIEnv* env, jobject obj, jstring j_input_path, jboolean j_should_compress) {
    const std::string input_path = GetJString(env, j_input_path);

    std::string compressed_ext;
    std::string uncompressed_ext;

    auto loader = Loader::GetLoader(input_path);
    if (loader) {
        auto loader_info = loader->GetLoaderFileInfo();
        if (loader_info.is_valid && loader_info.is_compress_supported) {
            compressed_ext = loader_info.recommended_compressed_extension;
            uncompressed_ext = loader_info.recommended_plain_extension;
        }
    } else {
        bool is_compressed = false;
        bool is_bundled = false;
        if (Service::AM::CheckCIAToInstall(input_path, is_compressed, is_bundled) ==
            Service::AM::InstallStatus::Success) {
            compressed_ext = "zcia";
            uncompressed_ext = "cia";
        }
    }

    if (compressed_ext.empty()) {
        return env->NewStringUTF("");
    }

    return env->NewStringUTF(j_should_compress ? compressed_ext.c_str() : uncompressed_ext.c_str());
}

void Java_org_citra_citra_1emu_NativeLibrary_setUserDirectory(JNIEnv* env,
                                                              [[maybe_unused]] jobject obj,
                                                              jstring j_directory) {
    FileUtil::SetCurrentDir(GetJString(env, j_directory));
}

jobjectArray Java_org_citra_citra_1emu_NativeLibrary_getInstalledGamePathsImpl(
    JNIEnv* env, [[maybe_unused]] jclass clazz) {
    std::vector<std::string> games;
    Service::FS::MediaType media_type;
    const FileUtil::DirectoryEntryCallable ScanDir = [&games, &ScanDir, &media_type](
                                                         u64*, const std::string& directory,
                                                         const std::string& virtual_name) {
        std::string path = directory + virtual_name;
        if (FileUtil::IsDirectory(path)) {
            path += '/';
            FileUtil::ForeachDirectoryEntry(nullptr, path, ScanDir);
        } else {
            if (!FileUtil::Exists(path))
                return false;
            auto loader = Loader::GetLoader(path);
            if (loader) {
                bool executable{};
                const Loader::ResultStatus result = loader->IsExecutable(executable);
                if (Loader::ResultStatus::Success == result && executable) {
                    games.emplace_back(path + "|" + std::to_string(static_cast<int>(media_type)));
                }
            }
        }
        return true;
    };
    media_type = Service::FS::MediaType::SDMC;
    ScanDir(nullptr, "",
            FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir) +
                "Nintendo "
                "3DS/00000000000000000000000000000000/"
                "00000000000000000000000000000000/title/00040000");
    media_type = Service::FS::MediaType::NAND;
    ScanDir(nullptr, "",
            FileUtil::GetUserPath(FileUtil::UserPath::NANDDir) +
                "00000000000000000000000000000000/title/00040010");
    jobjectArray jgames = env->NewObjectArray(static_cast<jsize>(games.size()),
                                              env->FindClass("java/lang/String"), nullptr);
    for (jsize i = 0; i < games.size(); ++i)
        env->SetObjectArrayElement(jgames, i, env->NewStringUTF(games[i].c_str()));
    return jgames;
}

jlongArray Java_org_citra_citra_1emu_NativeLibrary_getSystemTitleIds(JNIEnv* env,
                                                                     [[maybe_unused]] jobject obj,
                                                                     jint system_type,
                                                                     jint region) {
    const auto mode = static_cast<Core::SystemTitleSet>(system_type);
    const std::vector<u64> titles = Core::GetSystemTitleIds(mode, region);
    jlongArray jTitles = env->NewLongArray(titles.size());
    env->SetLongArrayRegion(jTitles, 0, titles.size(),
                            reinterpret_cast<const jlong*>(titles.data()));
    return jTitles;
}

jbooleanArray Java_org_citra_citra_1emu_NativeLibrary_areSystemTitlesInstalled(
    JNIEnv* env, [[maybe_unused]] jobject obj) {
    const auto installed = Core::AreSystemTitlesInstalled();
    jbooleanArray jInstalled = env->NewBooleanArray(2);
    jboolean* elements = env->GetBooleanArrayElements(jInstalled, nullptr);

    elements[0] = installed.first ? JNI_TRUE : JNI_FALSE;
    elements[1] = installed.second ? JNI_TRUE : JNI_FALSE;

    env->ReleaseBooleanArrayElements(jInstalled, elements, 0);

    return jInstalled;
}

jstring Java_org_citra_citra_1emu_NativeLibrary_whySystemFilesCannotBeSetUp(
    JNIEnv* env, [[maybe_unused]] jobject obj, jboolean new3ds) {
    return ToJString(env, Fusion::Setup::WhyNotPossible(new3ds));
}

jstring Java_org_citra_citra_1emu_NativeLibrary_getErrorDetails(JNIEnv* env,
                                                                [[maybe_unused]] jobject obj) {
    return ToJString(env, Core::System::GetInstance().GetStatusDetails());
}

[[maybe_unused]] static bool CheckKgslPresent() {
    constexpr auto KgslPath{"/dev/kgsl-3d0"};

    return access(KgslPath, F_OK) == 0;
}

[[maybe_unused]] bool SupportsCustomDriver() {
    return android_get_device_api_level() >= 28;
}

jboolean JNICALL Java_org_citra_citra_1emu_utils_GpuDriverHelper_supportsCustomDriverLoading(
    JNIEnv* env, jobject instance) {
#ifdef CITRA_ARCH_arm64
    return SupportsCustomDriver();
#else
    return false;
#endif
}

jboolean JNICALL Java_org_citra_citra_1emu_utils_GpuDriverHelper_isAdrenoGpu(JNIEnv* env,
                                                                             jobject instance) {
    return CheckKgslPresent();
}

// TODO(xperia64): ensure these cannot be called in an invalid state (e.g. after StopEmulation)
void Java_org_citra_citra_1emu_NativeLibrary_unPauseEmulation([[maybe_unused]] JNIEnv* env,
                                                              [[maybe_unused]] jobject obj,
                                                              jint run) {
    if (!runs.SetPaused(run, false) || stop_run) {
        // Another game has begun meanwhile, or this one is still loading.
        return;
    }
    game_loop.Wake();
    auto* handler = InputManager::NDKMotionHandler();
    if (handler) {
        handler->EnableSensors();
    }
}

void Java_org_citra_citra_1emu_NativeLibrary_pauseEmulation([[maybe_unused]] JNIEnv* env,
                                                            [[maybe_unused]] jobject obj,
                                                            jint run) {
    if (!runs.SetPaused(run, true) || stop_run) {
        return;
    }
    auto* handler = InputManager::NDKMotionHandler();
    if (handler) {
        handler->DisableSensors();
    }
}

jint Java_org_citra_citra_1emu_NativeLibrary_prepareRun([[maybe_unused]] JNIEnv* env,
                                                        [[maybe_unused]] jobject obj) {
    StopRun(GameRuns::Any);
    return runs.Prepare();
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_stopEmulation([[maybe_unused]] JNIEnv* env,
                                                               [[maybe_unused]] jobject obj,
                                                               jint run) {
    return static_cast<jboolean>(StopRun(run));
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_isRunWanted([[maybe_unused]] JNIEnv* env,
                                                             [[maybe_unused]] jobject obj,
                                                             jint run) {
    return static_cast<jboolean>(runs.IsWanted(run));
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_isRunning([[maybe_unused]] JNIEnv* env,
                                                           [[maybe_unused]] jobject obj) {
    return static_cast<jboolean>(!stop_run);
}

jlong Java_org_citra_citra_1emu_NativeLibrary_getRunningTitleId([[maybe_unused]] JNIEnv* env,
                                                                [[maybe_unused]] jobject obj) {
    auto& system = Core::System::GetInstance();

    if (!system.IsPoweredOn()) {
        return 0;
    }

    u64 title_id{};
    system.GetAppLoader().ReadProgramId(title_id);
    return static_cast<jlong>(title_id);
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_onGamePadEvent([[maybe_unused]] JNIEnv* env,
                                                                [[maybe_unused]] jobject obj,
                                                                [[maybe_unused]] jstring j_device,
                                                                jint j_button, jint action) {
    bool consumed{};
    auto* const handler = InputManager::ButtonHandler();
    if (!handler) {
        return static_cast<jboolean>(false);
    }
    if (action) {
        consumed = handler->PressKey(j_button);
    } else {
        consumed = handler->ReleaseKey(j_button);
    }

    return static_cast<jboolean>(consumed);
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_onGamePadMoveEvent(
    [[maybe_unused]] JNIEnv* env, [[maybe_unused]] jobject obj, [[maybe_unused]] jstring j_device,
    jint axis, jfloat x, jfloat y) {
    // Clamp joystick movement to supported minimum and maximum
    // Citra uses an inverted y axis sent by the frontend
    x = std::clamp(x, -1.f, 1.f);
    y = std::clamp(-y, -1.f, 1.f);

    // Clamp the input to a circle (while touch input is already clamped in the frontend, gamepad is
    // unknown)
    float r = x * x + y * y;
    if (r > 1.0f) {
        r = std::sqrt(r);
        x /= r;
        y /= r;
    }
    auto* const handler = InputManager::AnalogHandler();
    return static_cast<jboolean>(handler && handler->MoveJoystick(axis, x, y));
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_onGamePadAxisEvent(
    [[maybe_unused]] JNIEnv* env, [[maybe_unused]] jobject obj, [[maybe_unused]] jstring j_device,
    jint axis_id, jfloat axis_val) {
    auto* const handler = InputManager::ButtonHandler();
    return static_cast<jboolean>(handler && handler->AnalogButtonEvent(axis_id, axis_val));
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_onTouchEvent([[maybe_unused]] JNIEnv* env,
                                                              [[maybe_unused]] jobject obj,
                                                              jfloat x, jfloat y,
                                                              jboolean pressed) {
    std::scoped_lock lock{window_mutex};
    return static_cast<jboolean>(
        window &&
        window->OnTouchEvent(static_cast<int>(x + 0.5), static_cast<int>(y + 0.5), pressed));
}

void Java_org_citra_citra_1emu_NativeLibrary_onTouchMoved([[maybe_unused]] JNIEnv* env,
                                                          [[maybe_unused]] jobject obj, jfloat x,
                                                          jfloat y) {
    std::scoped_lock lock{window_mutex};
    if (window) {
        window->OnTouchMoved((int)x, (int)y);
    }
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_onSecondaryTouchEvent([[maybe_unused]] JNIEnv* env,
                                                                       [[maybe_unused]] jobject obj,
                                                                       jfloat x, jfloat y,
                                                                       jboolean pressed) {
    std::scoped_lock lock{window_mutex};
    if (!secondary_window) {
        return JNI_FALSE;
    }
    return static_cast<jboolean>(secondary_window->OnTouchEvent(
        static_cast<int>(x + 0.5), static_cast<int>(y + 0.5), pressed));
}

void Java_org_citra_citra_1emu_NativeLibrary_onSecondaryTouchMoved([[maybe_unused]] JNIEnv* env,
                                                                   [[maybe_unused]] jobject obj,
                                                                   jfloat x, jfloat y) {
    std::scoped_lock lock{window_mutex};
    if (secondary_window) {
        secondary_window->OnTouchMoved((int)x, (int)y);
    }
}

jlong Java_org_citra_citra_1emu_NativeLibrary_getTitleId(JNIEnv* env, [[maybe_unused]] jobject obj,
                                                         jstring j_filename) {
    std::string filepath = GetJString(env, j_filename);
    const auto loader = Loader::GetLoader(filepath);

    u64 title_id{};
    if (loader) {
        loader->ReadProgramId(title_id);
    }
    return static_cast<jlong>(title_id);
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_getIsSystemTitle(JNIEnv* env,
                                                                  [[maybe_unused]] jobject obj,
                                                                  jstring path) {
    const std::string filepath = GetJString(env, path);
    const auto loader = Loader::GetLoader(filepath);

    // Since we also read through invalid file extensions, we have to check if the loader is valid
    if (loader == nullptr) {
        return false;
    }

    u64 program_id = 0;
    loader->ReadProgramId(program_id);
    return ((program_id >> 32) & 0xFFFFFFFF) == 0x00040010;
}

void Java_org_citra_citra_1emu_NativeLibrary_createConfigFile([[maybe_unused]] JNIEnv* env,
                                                              [[maybe_unused]] jobject obj) {
    Config{};
}

void Java_org_citra_citra_1emu_NativeLibrary_createLogFile([[maybe_unused]] JNIEnv* env,
                                                           [[maybe_unused]] jobject obj) {
    Common::Log::Initialize();
    Common::Log::Start();
    LOG_INFO(Frontend, "Logging backend initialised");
}

void Java_org_citra_citra_1emu_NativeLibrary_logUserDirectory(JNIEnv* env,
                                                              [[maybe_unused]] jobject obj,
                                                              jstring j_path) {
    std::string_view path = env->GetStringUTFChars(j_path, 0);
    LOG_INFO(Frontend, "User directory path: {}", path);
    env->ReleaseStringUTFChars(j_path, path.data());
}

void Java_org_citra_citra_1emu_NativeLibrary_reloadSettings([[maybe_unused]] JNIEnv* env,
                                                            [[maybe_unused]] jobject obj) {
    Core::System& system{Core::System::GetInstance()};
    u64 program_id{};
    if (system.IsPoweredOn()) {
        system.GetAppLoader().ReadProgramId(program_id);
    }
    Config cfg(program_id);
    // Load game-specific settings overlay (if a game is running)

    if (multiplayer) {
        multiplayer->UpdateCredentials();
    }

    system.ApplySettings();
}

jdoubleArray Java_org_citra_citra_1emu_NativeLibrary_getPerfStats(JNIEnv* env,
                                                                  [[maybe_unused]] jobject obj) {
    auto& core = Core::System::GetInstance();
    jdoubleArray j_stats = env->NewDoubleArray(9);

    if (core.IsPoweredOn()) {
        auto results = core.GetAndResetPerfStats();

        // Converting the structure into an array makes it easier to pass it to the frontend
        double stats[9] = {results.system_fps,      results.game_fps,
                           results.emulation_speed, results.time_vblank_interval,
                           results.time_hle_svc,    results.time_hle_ipc,
                           results.time_gpu,        results.time_swap,
                           results.time_remaining};

        env->SetDoubleArrayRegion(j_stats, 0, 9, stats);
    }

    return j_stats;
}

void Java_org_citra_citra_1emu_NativeLibrary_run(JNIEnv* env, [[maybe_unused]] jobject obj,
                                                 jstring j_path, jint run) {
    const std::string path = GetJString(env, j_path);

    const Core::System::ResultStatus result{RunCitra(path, run)};
    // Fusion3DS: the page of a game that the player has closed is gone, or shows the next game.
    if (runs.End(run) && result != Core::System::ResultStatus::Success) {
        env->CallStaticVoidMethod(IDCache::GetNativeLibraryClass(),
                                  IDCache::GetExitEmulationActivity(), run,
                                  static_cast<jint>(result));
    }
}

void Java_org_citra_citra_1emu_NativeLibrary_reloadCameraDevices([[maybe_unused]] JNIEnv* env,
                                                                 [[maybe_unused]] jobject obj) {
    if (g_ndk_factory) {
        g_ndk_factory->ReloadCameraDevices();
    }
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_loadAmiibo(JNIEnv* env,
                                                            [[maybe_unused]] jobject obj,
                                                            jstring j_file) {
    std::string filepath = GetJString(env, j_file);
    Core::System& system{Core::System::GetInstance()};
    Service::SM::ServiceManager& sm = system.ServiceManager();
    auto nfc = sm.GetService<Service::NFC::Module::Interface>("nfc:u");
    if (nfc == nullptr) {
        return static_cast<jboolean>(false);
    }

    return static_cast<jboolean>(nfc->LoadAmiibo(filepath));
}

void Java_org_citra_citra_1emu_NativeLibrary_removeAmiibo([[maybe_unused]] JNIEnv* env,
                                                          [[maybe_unused]] jobject obj) {
    Core::System& system{Core::System::GetInstance()};
    Service::SM::ServiceManager& sm = system.ServiceManager();
    auto nfc = sm.GetService<Service::NFC::Module::Interface>("nfc:u");
    if (nfc == nullptr) {
        return;
    }

    nfc->RemoveAmiibo();
}

// init multiplayer class
JNIEXPORT void JNICALL
Java_org_citra_citra_1emu_NativeLibrary_initMultiplayer(JNIEnv* env, [[maybe_unused]] jobject obj) {
    if (multiplayer) {
        return;
    }

    announce_multiplayer_session = std::make_shared<Network::AnnounceMultiplayerSession>(
        Service::CFG::GetUsername(Core::System::GetInstance()));

    multiplayer = std::make_unique<AndroidMultiplayer>(Core::System::GetInstance(),
                                                       announce_multiplayer_session);
    multiplayer->NetworkInit();
}

JNIEXPORT jobjectArray JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayGetPublicRooms(
    JNIEnv* env, [[maybe_unused]] jobject obj) {
    return ToJStringArray(env, multiplayer->NetPlayGetPublicRooms());
}

JNIEXPORT jint JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayCreateRoom(
    JNIEnv* env, [[maybe_unused]] jobject obj, jstring ipaddress, jint port, jstring username,
    jstring preferedGameName, jlong preferedGameId, jstring password, jstring room_name,
    jint max_players) {
    return static_cast<jint>(multiplayer->NetPlayCreateRoom(
        GetJString(env, ipaddress), port, GetJString(env, username),
        GetJString(env, preferedGameName), preferedGameId, GetJString(env, password),
        GetJString(env, room_name), max_players));
}

JNIEXPORT jint JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayJoinRoom(
    JNIEnv* env, [[maybe_unused]] jobject obj, jstring ipaddress, jint port, jstring username,
    jstring password) {
    return static_cast<jint>(multiplayer->NetPlayJoinRoom(
        GetJString(env, ipaddress), port, GetJString(env, username), GetJString(env, password)));
}

JNIEXPORT jobjectArray JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayRoomInfo(
    JNIEnv* env, [[maybe_unused]] jobject obj) {
    return ToJStringArray(env, multiplayer->NetPlayRoomInfo());
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayIsJoined(
    [[maybe_unused]] JNIEnv* env, [[maybe_unused]] jobject obj) {
    return multiplayer->NetPlayIsJoined();
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayIsHostedRoom(
    [[maybe_unused]] JNIEnv* env, [[maybe_unused]] jobject obj) {
    return multiplayer->NetPlayIsHostedRoom();
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlaySendMessage(
    JNIEnv* env, [[maybe_unused]] jobject obj, jstring msg) {
    multiplayer->NetPlaySendMessage(GetJString(env, msg));
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayKickUser(
    JNIEnv* env, [[maybe_unused]] jobject obj, jstring username) {
    multiplayer->NetPlayKickUser(GetJString(env, username));
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayLeaveRoom(
    [[maybe_unused]] JNIEnv* env, [[maybe_unused]] jobject obj) {
    multiplayer->NetPlayLeaveRoom();
}

JNIEXPORT jboolean JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayIsModerator(
    [[maybe_unused]] JNIEnv* env, [[maybe_unused]] jobject obj) {
    return multiplayer->NetPlayIsModerator();
}

JNIEXPORT jobjectArray JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayGetBanList(
    JNIEnv* env, [[maybe_unused]] jobject obj) {
    return ToJStringArray(env, multiplayer->NetPlayGetBanList());
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayBanUser(
    JNIEnv* env, [[maybe_unused]] jobject obj, jstring username) {
    multiplayer->NetPlayBanUser(GetJString(env, username));
}

JNIEXPORT void JNICALL Java_org_citra_citra_1emu_utils_NetPlayManager_netPlayUnbanUser(
    JNIEnv* env, [[maybe_unused]] jobject obj, jstring username) {
    multiplayer->NetPlayUnbanUser(GetJString(env, username));
}

JNIEXPORT jobject JNICALL Java_org_citra_citra_1emu_utils_CiaInstallWorker_installCIA(
    JNIEnv* env, jobject jobj, jstring jpath) {
    std::string path = GetJString(env, jpath);
    Service::AM::InstallStatus res = Service::AM::InstallCIA(
        path, [env, jobj](std::size_t total_bytes_read, std::size_t file_size) {
            env->CallVoidMethod(jobj, IDCache::GetCiaInstallHelperSetProgress(),
                                static_cast<jint>(file_size), static_cast<jint>(total_bytes_read));
        });

    return IDCache::GetJavaCiaInstallStatus(res);
}

jobjectArray Java_org_citra_citra_1emu_NativeLibrary_getSavestateInfo(
    JNIEnv* env, [[maybe_unused]] jobject obj) {
    const jclass date_class = env->FindClass("java/util/Date");
    const auto date_constructor = env->GetMethodID(date_class, "<init>", "(J)V");

    const jclass savestate_info_class = IDCache::GetSavestateInfoClass();
    const auto slot_field = env->GetFieldID(savestate_info_class, "slot", "I");
    const auto date_field = env->GetFieldID(savestate_info_class, "time", "Ljava/util/Date;");

    const Core::System& system{Core::System::GetInstance()};
    if (!system.IsPoweredOn()) {
        return nullptr;
    }

    u64 title_id;
    if (system.GetAppLoader().ReadProgramId(title_id) != Loader::ResultStatus::Success) {
        return nullptr;
    }

    const auto savestates = Core::ListSaveStates(title_id, system.Movie().GetCurrentMovieID());
    const jobjectArray array =
        env->NewObjectArray(static_cast<jsize>(savestates.size()), savestate_info_class, nullptr);
    for (std::size_t i = 0; i < savestates.size(); ++i) {
        const jobject object = env->AllocObject(savestate_info_class);
        env->SetIntField(object, slot_field, static_cast<jint>(savestates[i].slot));
        env->SetObjectField(object, date_field,
                            env->NewObject(date_class, date_constructor,
                                           static_cast<jlong>(savestates[i].time * 1000)));

        env->SetObjectArrayElement(array, i, object);
    }
    return array;
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_saveState([[maybe_unused]] JNIEnv* env,
                                                           [[maybe_unused]] jobject obj,
                                                           jint slot) {
    const bool is_taken = Core::System::GetInstance().SendSignal(Core::System::Signal::Save, slot);
    game_loop.Wake();
    return static_cast<jboolean>(is_taken);
}

void Java_org_citra_citra_1emu_NativeLibrary_loadState([[maybe_unused]] JNIEnv* env,
                                                       [[maybe_unused]] jobject obj, jint slot) {
    Core::System::GetInstance().SendSignal(Core::System::Signal::Load, slot);
}

void Java_org_citra_citra_1emu_NativeLibrary_logDeviceInfo([[maybe_unused]] JNIEnv* env,
                                                           [[maybe_unused]] jobject obj) {
    LOG_INFO(Frontend, "Fusion3DS Version: {} | {}-{}", Common::g_build_fullname,
             Common::g_scm_branch, Common::g_scm_desc);
    LOG_INFO(Frontend, "Host CPU: {}", Common::GetCPUCaps().cpu_string);
    // There is no decent way to get the OS version, so we log the API level instead.
    LOG_INFO(Frontend, "Host OS: Android API level {}", android_get_device_api_level());
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_isFullConsoleLinked(JNIEnv* env, jobject obj) {
    return HW::UniqueData::IsFullConsoleLinked();
}

void Java_org_citra_citra_1emu_NativeLibrary_unlinkConsole(JNIEnv* env, jobject obj) {
    HW::UniqueData::UnlinkConsole();
}

void Java_org_citra_citra_1emu_NativeLibrary_setTemporaryFrameLimit(JNIEnv* env, jobject obj,
                                                                    jdouble speed) {
    Settings::temporary_frame_limit = speed;
    Settings::is_temporary_frame_limit = true;
    Settings::is_fast_forward = true;
}

void Java_org_citra_citra_1emu_NativeLibrary_disableTemporaryFrameLimit(JNIEnv* env, jobject obj) {
    Settings::is_temporary_frame_limit = false;
    Settings::is_fast_forward = false;
}

void Java_org_citra_citra_1emu_NativeLibrary_playTimeManagerInit(JNIEnv* env, jobject obj) {
    play_time_manager = std::make_unique<PlayTime::PlayTimeManager>();
}

void Java_org_citra_citra_1emu_NativeLibrary_playTimeManagerStart(JNIEnv* env, jobject obj,
                                                                  jlong title_id) {
    ptm_current_title_id = title_id;
    if (play_time_manager) {
        play_time_manager->SetProgramId(static_cast<u64>(title_id));
        play_time_manager->Start();
    }
}

void Java_org_citra_citra_1emu_NativeLibrary_playTimeManagerStop(JNIEnv* env, jobject obj) {
    play_time_manager->Stop();
}

jlong Java_org_citra_citra_1emu_NativeLibrary_playTimeManagerGetPlayTime(JNIEnv* env, jobject obj,
                                                                         jlong title_id) {
    return static_cast<jlong>(play_time_manager->GetPlayTime(title_id));
}

jlong Java_org_citra_citra_1emu_NativeLibrary_playTimeManagerGetCurrentTitleId(JNIEnv* env,
                                                                               jobject obj) {
    return ptm_current_title_id;
}

void Java_org_citra_citra_1emu_NativeLibrary_setInsertedCartridge(JNIEnv* env, jobject obj,
                                                                  jstring path) {
    inserted_cartridge = GetJString(env, path);
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_uninstallTitle(JNIEnv* env, jobject obj,
                                                                jlong j_titleid, jint j_mediatype) {
    const auto titleid = static_cast<u64>(j_titleid);
    const auto result =
        Service::AM::UninstallProgram(static_cast<Service::FS::MediaType>(j_mediatype), titleid);
    if (result.IsError()) {
        LOG_ERROR(Frontend, "Failed to uninstall '{}': 0x{:08X}", std::to_string(titleid),
                  result.raw);
        return false;
    }
    return true;
}

jboolean Java_org_citra_citra_1emu_NativeLibrary_nativeFileExists(JNIEnv* env, jobject obj,
                                                                  jstring j_path) {
    const auto path = GetJString(env, j_path);
    return FileUtil::Exists(path);
}

void Java_org_citra_citra_1emu_NativeLibrary_deleteOpenGLShaderCache(JNIEnv* env, jobject obj,
                                                                     jlong title_id) {
    for (const std::string_view cache_type : {"separable", "conventional"}) {
        const std::string path =
            fmt::format("{}opengl/precompiled/{}/{:016X}.bin",
                        FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir), cache_type, title_id);
        LOG_INFO(Frontend, "Deleting shader file: {}", path);
        FileUtil::Delete(path);
    }
    const std::string path =
        fmt::format("{}opengl/transferable/{:016X}.bin",
                    FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir), title_id);
    LOG_INFO(Frontend, "Deleting shader file: {}", path);
    FileUtil::Delete(path);
}

void Java_org_citra_citra_1emu_NativeLibrary_deleteVulkanShaderCache(JNIEnv* env, jobject obj,
                                                                     jlong title_id) {
    for (const std::string_view cache_type : {"vs", "fs", "gs", "pl"}) {
        const std::string path =
            fmt::format("{}vulkan/transferable/{:016X}_{}.vkch",
                        FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir), title_id, cache_type);
        LOG_INFO(Frontend, "Deleting shader file: {}", path);
        FileUtil::Delete(path);
    }

    FileUtil::ForeachDirectoryEntry(
        nullptr,
        fmt::format("{}vulkan/pipeline", FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir)),
        [title_id]([[maybe_unused]] u64* num_entries_out, const std::string& directory,
                   const std::string& virtual_name) {
            if (virtual_name.starts_with(fmt::format("{:016X}", title_id))) {
                std::string path = directory + DIR_SEP + virtual_name;
                LOG_INFO(Frontend, "Deleting shader file: {}", path);
                FileUtil::Delete(path);
            }
            return true;
        });
}

void JNICALL Java_org_citra_citra_1emu_NativeLibrary_addDefaultSetting(JNIEnv* env, jobject obj,
                                                                       jstring key, jstring value) {
    Config::AddDefaultSettingValue(GetJString(env, key), GetJString(env, value));
}

} // extern "C"