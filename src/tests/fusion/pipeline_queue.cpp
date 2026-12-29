// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Loads, switches and closes the lists of known pipelines while a slow driver still builds them.
// Needs a graphics card or lavapipe, and is run with `tests "[.vulkan]"`.

#include <catch2/catch_test_macros.hpp>

#ifdef ENABLE_VULKAN

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/emu_window.h"
#include "tests/fusion/picture_bench.h"
#include "video_core/gpu.h"
#include "video_core/pica/regs_internal.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_base.h"
#include "video_core/renderer_vulkan/vk_descriptor_update_queue.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_render_manager.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr u64 GAME = 0x0004000000FF0100;
constexpr u64 OTHER_GAME = 0x0004000000FF0200;
constexpr u64 APPLET = 0x00040030000FF300;

/// As many as the cache has
const u32 WORKERS = std::max(std::thread::hardware_concurrency(), 2U) / 2;

milliseconds Since(Clock::time_point start) {
    return std::chrono::duration_cast<milliseconds>(Clock::now() - start);
}

/// Stands between the renderer and the driver. It makes the driver slow, and notes when one of the
/// driver's caches is used after it was destroyed.
class SlowDriver {
public:
    SlowDriver() {
        driver = this;
        Watch();
    }

    /// A new renderer asks the driver for its functions again. The caches of the old one are gone,
    /// and one of the new renderer may have the same name.
    void Watch() {
        {
            std::scoped_lock lock{mutex};
            users.clear();
            gone.clear();
        }
        auto& functions = VULKAN_HPP_DEFAULT_DISPATCHER;
        create_pipelines = std::exchange(functions.vkCreateGraphicsPipelines, &OnCreatePipelines);
        create_shader = std::exchange(functions.vkCreateShaderModule, &OnCreateShader);
        create_cache = std::exchange(functions.vkCreatePipelineCache, &OnCreateCache);
        destroy_cache = std::exchange(functions.vkDestroyPipelineCache, &OnDestroyCache);
        read_cache = std::exchange(functions.vkGetPipelineCacheData, &OnReadCache);
    }

    ~SlowDriver() {
        auto& functions = VULKAN_HPP_DEFAULT_DISPATCHER;
        functions.vkCreateGraphicsPipelines = create_pipelines;
        functions.vkCreateShaderModule = create_shader;
        functions.vkCreatePipelineCache = create_cache;
        functions.vkDestroyPipelineCache = destroy_cache;
        functions.vkGetPipelineCacheData = read_cache;
        driver = nullptr;
    }

    std::atomic<milliseconds> pipeline_time{};
    std::atomic<milliseconds> shader_time{};
    std::atomic<milliseconds> cache_read_time{};
    std::atomic<u32> pipelines_made{};
    std::atomic<u32> pipelines_running{};
    std::atomic<u32> shaders_running{};
    /// How often one of the driver's caches was used that was gone, or went while it was used
    std::atomic<u32> faults{};
    /// Called when it is asked whether it has a pipeline already, as for each one of a list
    std::function<void()> on_question;

private:
    static VKAPI_ATTR VkResult VKAPI_CALL OnCreatePipelines(
        VkDevice device, VkPipelineCache cache, u32 count, const VkGraphicsPipelineCreateInfo* info,
        const VkAllocationCallbacks* allocator, VkPipeline* pipelines) {
        if ((info->flags & VK_PIPELINE_CREATE_FAIL_ON_PIPELINE_COMPILE_REQUIRED_BIT) != 0) {
            if (driver->on_question) {
                driver->on_question();
            }
            pipelines[0] = {};
            return VK_PIPELINE_COMPILE_REQUIRED;
        }
        ++driver->pipelines_running;
        driver->Use(cache, 1);
        std::this_thread::sleep_for(driver->pipeline_time.load());
        if (!driver->Use(cache, -1)) {
            cache = {};
        }
        const VkResult result =
            driver->create_pipelines(device, cache, count, info, allocator, pipelines);
        ++driver->pipelines_made;
        --driver->pipelines_running;
        return result;
    }

    static VKAPI_ATTR VkResult VKAPI_CALL OnCreateShader(VkDevice device,
                                                         const VkShaderModuleCreateInfo* info,
                                                         const VkAllocationCallbacks* allocator,
                                                         VkShaderModule* shader) {
        ++driver->shaders_running;
        std::this_thread::sleep_for(driver->shader_time.load());
        const VkResult result = driver->create_shader(device, info, allocator, shader);
        --driver->shaders_running;
        return result;
    }

    static VKAPI_ATTR VkResult VKAPI_CALL OnCreateCache(VkDevice device,
                                                        const VkPipelineCacheCreateInfo* info,
                                                        const VkAllocationCallbacks* allocator,
                                                        VkPipelineCache* cache) {
        const VkResult result = driver->create_cache(device, info, allocator, cache);
        std::scoped_lock lock{driver->mutex};
        // The driver may give the same name again.
        driver->gone.erase(*cache);
        driver->users[*cache] = 0;
        return result;
    }

    static VKAPI_ATTR void VKAPI_CALL OnDestroyCache(VkDevice device, VkPipelineCache cache,
                                                     const VkAllocationCallbacks* allocator) {
        {
            std::scoped_lock lock{driver->mutex};
            driver->faults += driver->users[cache];
            driver->gone.insert(cache);
        }
        driver->destroy_cache(device, cache, allocator);
    }

    static VKAPI_ATTR VkResult VKAPI_CALL OnReadCache(VkDevice device, VkPipelineCache cache,
                                                      std::size_t* size, void* data) {
        driver->Use(cache, 1);
        std::this_thread::sleep_for(driver->cache_read_time.load());
        if (!driver->Use(cache, -1)) {
            *size = 0;
            return VK_SUCCESS;
        }
        return driver->read_cache(device, cache, size, data);
    }

    bool Use(VkPipelineCache cache, int more_users) {
        std::scoped_lock lock{mutex};
        if (gone.contains(cache)) {
            faults += more_users == 1 ? 1 : 0;
            return false;
        }
        users[cache] += more_users;
        return true;
    }

    static inline SlowDriver* driver{};

    PFN_vkCreateGraphicsPipelines create_pipelines{};
    PFN_vkCreateShaderModule create_shader{};
    PFN_vkCreatePipelineCache create_cache{};
    PFN_vkDestroyPipelineCache destroy_cache{};
    PFN_vkGetPipelineCacheData read_cache{};
    std::mutex mutex;
    std::unordered_map<VkPipelineCache, int> users;
    std::unordered_set<VkPipelineCache> gone;
};

/// Its own folder for the lists.
class Folder {
public:
    Folder() {
        std::filesystem::create_directories(path);
        // Who asks first for a path decides about all of them. The folder of the bench keeps the
        // player's own files out of this.
        FileUtil::SetUserPath(
            (std::filesystem::temp_directory_path() / "fusion3ds-picture-bench/").string());
        old_path = FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir);
        Choose();
    }

    ~Folder() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::ShaderDir, old_path);
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    void Choose() const {
        FileUtil::UpdateUserPath(FileUtil::UserPath::ShaderDir, path.string());
        Settings::values.use_disk_shader_cache = true;
    }

    /// The files next to the lists whose names begin with the title
    std::vector<std::filesystem::path> FilesOf(u64 title) const {
        std::vector<std::filesystem::path> files;
        for (const auto& file : std::filesystem::directory_iterator{path / "vulkan/pipeline"}) {
            if (file.path().filename().string().starts_with(fmt::format("{:016X}", title))) {
                files.push_back(file.path());
            }
        }
        std::ranges::sort(files);
        return files;
    }

    bool HasFile(u64 title, const std::string& end) const {
        return std::ranges::any_of(FilesOf(title), [&end](const std::filesystem::path& file) {
            return file.string().ends_with(end);
        });
    }

    std::filesystem::path DriverCache(u64 title) const {
        const auto files = FilesOf(title);
        const auto found = std::ranges::find(files, ".bin", &std::filesystem::path::extension);
        REQUIRE(found != files.end());
        return *found;
    }

    const std::filesystem::path path = std::filesystem::temp_directory_path() /
                                       fmt::format("fusion3ds_shaders_{}", std::random_device{}());

private:
    std::string old_path;
};

class Window final : public Frontend::EmuWindow {
public:
    Window() {
        window_info.type = Frontend::WindowSystemType::Headless;
        UpdateCurrentFramebufferLayout(400, 480);
    }
    void PollEvents() override {}
};

/// The part of the renderer that makes the pipelines, without a game.
class Renderer {
public:
    Renderer() {
        scheduler.RegisterOnSubmit([this] { render_manager.EndRendering(); });
        cache = std::make_unique<Vulkan::PipelineCache>(instance, scheduler, render_manager,
                                                        update_queue);
        for (const auto type :
             {Vulkan::DescriptorHeapType::Buffer, Vulkan::DescriptorHeapType::Texture,
              Vulkan::DescriptorHeapType::Utility}) {
            cache->Acquire(type);
        }
    }

    ~Renderer() {
        if (cache) {
            Close();
        }
    }

    /// Loads the lists of a title, as at the start of a game.
    void Load(u64 title, const VideoCore::DiskResourceLoadCallback& callback = {},
              const std::atomic_bool& stop = std::atomic_bool{false},
              milliseconds most_time = 10s) {
        cache->SetProgramID(title);
        cache->LoadCache(stop, callback, most_time);
    }

    /// Sets what the thing with this number is drawn with.
    void UseShaders(u32 number) {
        using Operation = Pica::TexturingRegs::TevStageConfig::Operation;
        regs->texturing.tev_stage0.color_op.Assign(static_cast<Operation>(number % 6));
        regs->texturing.tev_stage0.alpha_op.Assign(static_cast<Operation>(number / 6 % 6));
        cache->UseTrivialVertexShader();
        cache->UseTrivialGeometryShader();
        cache->UseFragmentShader(*regs, {});
    }

    /// Binds the pipeline of the thing with this number, as a draw does. There are 3 for each
    /// shader. Returns false if the draw would be left out.
    bool Use(u32 number, bool wait = true) {
        UseShaders(number / 3);
        Vulkan::PipelineInfo info{};
        auto& state = info.state;
        state.vertex_layout.binding_count = 1;
        state.vertex_layout.attribute_count = 8;
        state.vertex_layout.bindings[0].byte_count.Assign(4 * 22);
        u32 offset = 0;
        for (u32 i = 0; i < 8; i++) {
            constexpr std::array SIZES = {4, 4, 2, 2, 2, 1, 4, 3};
            auto& attribute = state.vertex_layout.attributes[i];
            attribute.location.Assign(i);
            attribute.offset.Assign(offset);
            attribute.type.Assign(Pica::PipelineRegs::VertexAttributeFormat::FLOAT);
            attribute.size.Assign(SIZES[i]);
            offset += SIZES[i] * sizeof(float);
        }
        state.attachments = {VideoCore::PixelFormat::RGBA8, VideoCore::PixelFormat::D24S8, 1};
        state.blending.blend_enable = 1;
        state.blending.color_write_mask = 0xF >> (number % 3);
        info.dynamic_info.viewport = {0, 0, 8, 8};
        info.dynamic_info.scissor = {0, 8, 8, 0};
        return cache->BindPipeline(info, wait);
    }

    /// Closes like the renderer does.
    void Close() {
        scheduler.Finish();
        cache.reset();
        // The one of the cache is gone.
        scheduler.RegisterOnDispatch([] {});
    }

    Window window;
    Vulkan::Instance instance{window, 0};
    SlowDriver driver;
    Vulkan::Scheduler scheduler{instance};
    Vulkan::RenderManager render_manager{instance, scheduler};
    Vulkan::DescriptorUpdateQueue update_queue{instance};
    std::unique_ptr<Vulkan::PipelineCache> cache;
    std::unique_ptr<Pica::RegsInternal> regs = std::make_unique<Pica::RegsInternal>();
};

/// The loading screen. Notes what it is told about the known pipelines.
struct LoadingScreen {
    VideoCore::DiskResourceLoadCallback Callback() {
        return [this](VideoCore::LoadCallbackStage stage, std::size_t value, std::size_t total,
                      const std::string& object) {
            if (stage != VideoCore::LoadCallbackStage::Build || object != VideoCore::KnownShaders) {
                return;
            }
            only_grows = only_grows && value >= ready && (known == 0 || known == total);
            ready = value;
            known = total;
            if (on_change) {
                on_change();
            }
        };
    }

    std::size_t ready = 0;
    std::size_t known = 0;
    bool only_grows = true;
    std::function<void()> on_change;
};

/// Whether it comes true in that time
bool Eventually(milliseconds time, const std::function<bool()>& is_true) {
    const auto start = Clock::now();
    while (!is_true()) {
        if (Since(start) > time) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

/// Plays a title until so many of its pipelines are known.
void Know(u64 title, u32 pipelines) {
    Renderer renderer;
    renderer.Load(title);
    for (u32 i = 0; i < pipelines; i++) {
        renderer.Use(i);
    }
    renderer.scheduler.WaitWorker();
    REQUIRE(renderer.driver.pipelines_made == pipelines);
}

TEST_CASE("Pipelines: a game closes while hundreds are built", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 60);

    Renderer renderer;
    renderer.driver.pipeline_time = 100ms;
    renderer.Load(GAME);
    std::this_thread::sleep_for(50ms);
    const auto start = Clock::now();
    renderer.Close();
    const auto time = Since(start);
    CAPTURE(time.count(), renderer.driver.pipelines_made.load());
    CHECK(time < 1s);
    CHECK(renderer.driver.pipelines_made <= 2 * WORKERS);
    CHECK(renderer.driver.faults == 0);
}

TEST_CASE("Pipelines: one that is needed at once does not wait for the others", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 60);

    Renderer renderer;
    renderer.driver.pipeline_time = 100ms;
    renderer.Load(GAME);
    std::this_thread::sleep_for(50ms);
    const auto start = Clock::now();
    CHECK(renderer.Use(59));
    renderer.scheduler.WaitWorker();
    const auto time = Since(start);
    CAPTURE(time.count(), renderer.driver.pipelines_made.load());
    CHECK(time < 400ms);
}

TEST_CASE("Pipelines: a title changes while shaders are made", "[.vulkan]") {
    const Folder folder;
    Renderer renderer;
    renderer.Load(GAME);
    renderer.cache->SwitchCache(APPLET);
    renderer.driver.shader_time = 100ms;
    for (u32 i = 0; i < 3 * WORKERS; i++) {
        renderer.UseShaders(i);
    }
    // The applet's shaders go together with its list
    renderer.cache->SwitchCache(GAME);
    CHECK(renderer.driver.shaders_running == 0);
    std::this_thread::sleep_for(300ms);
    CHECK(renderer.driver.shaders_running == 0);
}

TEST_CASE("Pipelines: a title changes while they are built", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 30);
    Know(APPLET, 12);
    Know(OTHER_GAME, 12);

    Renderer renderer;
    renderer.driver.pipeline_time = 30ms;
    renderer.Load(GAME);
    for (const u64 title : {APPLET, GAME, OTHER_GAME, APPLET, OTHER_GAME, GAME}) {
        renderer.cache->SwitchCache(title);
        CHECK(renderer.driver.faults == 0);
        CHECK(renderer.Use(11));
        CHECK(renderer.Use(100 + static_cast<u32>(title >> 8 & 0xF)));
        CHECK(renderer.Use(5));
        std::this_thread::sleep_for(20ms);
    }
    renderer.scheduler.WaitWorker();
    renderer.Close();
    CHECK(renderer.driver.faults == 0);
}

TEST_CASE("Pipelines: the start waits for the known ones", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 40);

    Renderer renderer;
    renderer.driver.pipeline_time = 50ms;
    LoadingScreen screen;
    bool had_load_flag = false;
    bool had_build_flag = true;
    screen.on_change = [&] {
        had_load_flag = had_load_flag || folder.HasFile(GAME, "-loading.flag");
        had_build_flag = had_build_flag &&
                         (screen.ready == screen.known || folder.HasFile(GAME, "-building.flag"));
    };
    renderer.Load(GAME, screen.Callback());
    CHECK(renderer.driver.pipelines_made == 40);
    CHECK(screen.ready == 40);
    CHECK(screen.known == 40);
    CHECK(screen.only_grows);
    CHECK_FALSE(had_load_flag);
    CHECK(had_build_flag);
    CHECK(Eventually(2s, [&] { return !folder.HasFile(GAME, ".flag"); }));

    // All are there, so the game leaves out no draw, and the driver has nothing to do.
    for (u32 i = 0; i < 40; i++) {
        CHECK(renderer.Use(i, false));
    }
    CHECK(renderer.driver.pipelines_made == 40);
}

TEST_CASE("Pipelines: the start waits only with a loading screen", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 40);

    Renderer renderer;
    renderer.driver.pipeline_time = 50ms;
    renderer.Load(GAME);
    CHECK(renderer.driver.pipelines_made < 40);
    CHECK(Eventually(10s, [&] { return renderer.driver.pipelines_made == 40; }));
}

TEST_CASE("Pipelines: the start waits no longer than it may", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 20);

    Renderer renderer;
    // They take 2 s for each of 10
    renderer.driver.pipeline_time = 200ms * WORKERS;
    LoadingScreen screen;
    Clock::time_point start{};
    screen.on_change = [&] { start = start == Clock::time_point{} ? Clock::now() : start; };
    renderer.Load(GAME, screen.Callback(), std::atomic_bool{false}, 1s);
    const auto time = Since(start);
    CAPTURE(time.count());
    CHECK(time >= 900ms);
    CHECK(time < 1500ms);
    CHECK(screen.known == 20);
    CHECK(screen.ready < 20);
    // The rest is built during the game.
    CHECK(Eventually(20s, [&] { return renderer.driver.pipelines_made == 20; }));
    CHECK(Eventually(2s, [&] { return !folder.HasFile(GAME, ".flag"); }));
}

TEST_CASE("Pipelines: a game is stopped while it loads", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 40);

    Renderer renderer;
    renderer.driver.pipeline_time = 200ms;
    LoadingScreen screen;
    std::atomic_bool stop{false};
    Clock::time_point stopped{};
    screen.on_change = [&] {
        if (screen.ready > 0 && !stop) {
            stop = true;
            stopped = Clock::now();
        }
    };
    renderer.Load(GAME, screen.Callback(), stop);
    renderer.Close();
    const auto time = Since(stopped);
    CAPTURE(time.count(), screen.ready);
    CHECK(stop);
    CHECK(time < 1s);
    CHECK(renderer.driver.pipelines_made <= 3 * WORKERS);
    CHECK(renderer.driver.faults == 0);
    CHECK_FALSE(folder.HasFile(GAME, ".flag"));
}

TEST_CASE("Pipelines: the program is ended while the start waits", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 20);

    const auto files = folder.path / "vulkan/pipeline";
    const auto files_then = folder.path / "then";
    const auto end_during_start = [&] {
        {
            Renderer renderer;
            renderer.driver.pipeline_time = 50ms;
            REQUIRE_FALSE(renderer.cache->LoadCacheCrashed(GAME));
            LoadingScreen screen;
            screen.on_change = [&] {
                if (screen.ready == 0) {
                    std::filesystem::remove_all(files_then);
                    std::filesystem::copy(files, files_then);
                }
            };
            renderer.Load(GAME, screen.Callback());
        }
        // This is what the next start finds if the program was killed.
        std::filesystem::remove_all(files);
        std::filesystem::rename(files_then, files);
    };

    // Once can be the player, so the game starts again.
    end_during_start();
    SECTION("and the next start is well") {
        {
            Renderer renderer;
            CHECK_FALSE(renderer.cache->LoadCacheCrashed(GAME));
            renderer.Load(GAME);
        }
        CHECK_FALSE(folder.HasFile(GAME, ".flag"));
        end_during_start();
        Renderer renderer;
        CHECK_FALSE(renderer.cache->LoadCacheCrashed(GAME));
    }
    // Twice in a row can be a driver that crashes each time.
    SECTION("and the next one ends too") {
        end_during_start();
        Renderer renderer;
        CHECK(renderer.cache->LoadCacheCrashed(GAME));
        CHECK_FALSE(renderer.cache->LoadCacheCrashed(OTHER_GAME));
    }
}

TEST_CASE("Pipelines: a state is loaded", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 60);

    // It gets a new renderer, which is told only of the title and shows no loading screen.
    Renderer renderer;
    renderer.driver.pipeline_time = 50ms;
    const auto start = Clock::now();
    renderer.cache->SwitchCache(GAME);
    CHECK(renderer.Use(59));
    renderer.scheduler.WaitWorker();
    renderer.Close();
    const auto time = Since(start);
    CAPTURE(time.count(), renderer.driver.pipelines_made.load());
    CHECK(time < 600ms);
    CHECK_FALSE(folder.HasFile(GAME, ".flag"));
}

TEST_CASE("Pipelines: canceled ones are built when the title comes back", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 30);

    Renderer renderer;
    renderer.driver.pipeline_time = 30ms;
    renderer.Load(GAME);
    renderer.cache->SwitchCache(APPLET);
    const u32 made = renderer.driver.pipelines_made;
    CHECK(made <= 2 * WORKERS);
    std::this_thread::sleep_for(100ms);
    CHECK(renderer.driver.pipelines_made == made);

    renderer.cache->SwitchCache(GAME);
    // One that was canceled does not keep its draw out for good.
    const bool is_there = renderer.Use(29, false);
    CHECK_FALSE(is_there);
    CHECK(Eventually(500ms, [&] { return renderer.Use(29, false); }));
    CHECK(Eventually(10s, [&] { return renderer.driver.pipelines_made == 30; }));
    CHECK(renderer.driver.faults == 0);
}

TEST_CASE("Pipelines: the driver's cache is replaced only when all of it is written", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 5);
    const auto file = folder.DriverCache(GAME);
    // A second name for the file as it is now. It would change too if the file was written over.
    const auto old_file = folder.path / "old";
    std::filesystem::create_hard_link(file, old_file);
    // As after a program that ended while it wrote
    std::filesystem::path unfinished = file;
    unfinished += ".new";
    std::ofstream{unfinished} << "half of it";

    Renderer renderer;
    renderer.Load(GAME);
    CHECK_FALSE(std::filesystem::exists(unfinished));
    renderer.cache->TickFrame(0s);
    std::this_thread::sleep_for(100ms);
    CHECK(std::filesystem::equivalent(file, old_file));

    // Written during the game, but only when there is something new
    for (u32 i = 5; i < 30; i++) {
        renderer.Use(i);
    }
    renderer.scheduler.WaitWorker();
    renderer.cache->TickFrame();
    std::this_thread::sleep_for(100ms);
    CHECK(std::filesystem::equivalent(file, old_file));
    renderer.cache->TickFrame(0s);
    CHECK(Eventually(2s, [&] { return !std::filesystem::equivalent(file, old_file); }));
    CHECK_FALSE(std::filesystem::exists(unfinished));
}

TEST_CASE("Pipelines: a title changes while the driver's cache is written", "[.vulkan]") {
    const Folder folder;
    Renderer renderer;
    renderer.Load(GAME);
    CHECK(renderer.Use(0));
    renderer.scheduler.WaitWorker();
    renderer.driver.cache_read_time = 100ms;
    for (const u64 title : {OTHER_GAME, GAME, APPLET}) {
        renderer.cache->TickFrame(0s);
        // The task reads the cache now, or is about to. The cache goes with its title.
        renderer.cache->SwitchCache(title);
        CHECK(renderer.driver.faults == 0);
        CHECK(renderer.Use(static_cast<u32>(title >> 8 & 0xF)));
        renderer.scheduler.WaitWorker();
    }
    std::this_thread::sleep_for(300ms);
    CHECK(renderer.driver.faults == 0);
    CHECK_FALSE(folder.HasFile(GAME, ".new"));
}

TEST_CASE("Pipelines: a game is stopped while its list is read", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 40);
    const auto list = folder.path / "vulkan/transferable" / fmt::format("{:016X}_pl.vkch", GAME);
    const auto size = std::filesystem::file_size(list);

    {
        Renderer renderer;
        renderer.driver.pipeline_time = 50ms;
        std::atomic_bool stop{false};
        u32 asked = 0;
        // The first ones are built while the others are read.
        renderer.driver.on_question = [&] {
            std::this_thread::sleep_for(5ms);
            stop = ++asked == 10;
        };
        LoadingScreen screen;
        renderer.Load(GAME, screen.Callback(), stop);
        CHECK(stop);
        CHECK(renderer.driver.pipelines_running == 0);
        const u32 made = renderer.driver.pipelines_made;
        CHECK(made < 40);
        CHECK_FALSE(folder.HasFile(GAME, ".flag"));
        renderer.Close();
        CHECK(renderer.driver.pipelines_made == made);
        CHECK(renderer.driver.faults == 0);
    }

    // The list is still whole.
    CHECK(std::filesystem::file_size(list) == size);
    Renderer renderer;
    LoadingScreen screen;
    renderer.Load(GAME, screen.Callback());
    CHECK(renderer.driver.pipelines_made == 40);
}

TEST_CASE("Pipelines: a list is damaged", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 30);
    const auto list = folder.path / "vulkan/transferable" / fmt::format("{:016X}_pl.vkch", GAME);
    REQUIRE(std::filesystem::exists(list));
    {
        std::fstream file{list, std::ios::binary | std::ios::in | std::ios::out};
        file.seekp(static_cast<std::streamoff>(std::filesystem::file_size(list) / 2));
        for (int i = 0; i < 64; i++) {
            file.put('?');
        }
    }

    {
        Renderer renderer;
        renderer.driver.pipeline_time = 20ms;
        LoadingScreen screen;
        renderer.Load(GAME, screen.Callback());
        CHECK(renderer.driver.faults == 0);
        for (u32 i = 0; i < 30; i++) {
            CHECK(renderer.Use(i));
        }
        renderer.scheduler.WaitWorker();
    }

    // The new list has them all, also the ones that were read before the damaged place.
    Renderer renderer;
    LoadingScreen screen;
    renderer.Load(GAME, screen.Callback());
    CHECK(renderer.driver.pipelines_made == 30);
}

// The whole console with its threads, instead of only the part above
TEST_CASE("Pipelines: the pictures stay right while titles and renderers change", "[.vulkan]") {
    const Folder folder;
    Know(GAME, 60);
    Know(OTHER_GAME, 60);
    Know(APPLET, 20);

    std::string problem;
    auto bench = Fusion::Bench::Bench::Create(Fusion::Bench::Api::Vulkan, problem, true);
    INFO(problem);
    REQUIRE(bench);
    folder.Choose();
    auto& gpu = bench->System().GPU();
    const auto layout = Fusion::Bench::WholeScreen(false, 400, 240);
    const auto drawn = bench->Capture(layout);
    bench->DrawWithCube();

    SlowDriver driver;
    driver.pipeline_time = 30ms;
    driver.shader_time = 10ms;
    std::mt19937 random{3};
    const std::array titles{GAME, OTHER_GAME, APPLET};
    for (u32 round = 0; round < 24; round++) {
        CAPTURE(round);
        if (round % 6 == 5) {
            bench->RecreateRenderer();
            driver.Watch();
        }
        gpu.Renderer().Rasterizer()->SwitchDiskResources(titles[random() % titles.size()]);
        std::this_thread::sleep_for(milliseconds{random() % 40});
        if (round % 2 == 0) {
            // Its shaders and its pipeline may still be made when the title changes again.
            bench->DrawWithCube();
        }
        if (round % 4 == 0) {
            continue;
        }
        bench->ShowDrawing(1);
        CHECK(bench->Capture(layout) == drawn);
        CHECK(driver.faults == 0);
    }
    CHECK(driver.pipelines_made > 100);

    gpu.Renderer().Rasterizer()->SwitchDiskResources(random() % 2 == 0 ? GAME : OTHER_GAME);
    const auto start = Clock::now();
    bench.reset();
    const auto time = Since(start);
    CAPTURE(time.count());
    CHECK(time < 1s);
    CHECK(driver.faults == 0);
}

} // Anonymous namespace

#endif
