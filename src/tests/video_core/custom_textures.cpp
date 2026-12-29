// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Shows made-up texture packs through the real rasterizer cache and compares the image a game would
// get with the pictures of the pack. The tests with [.vulkan] and [.opengl] need a graphics card or
// Mesa's drivers without one, and are run with `tests "[vulkan]"` and `tests "[opengl]"`.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>
#include <lodepng.h>
#include "common/file_util.h"
#include "common/hash.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/image_interface.h"
#include "core/memory.h"
#include "fusion/gfx/pack_files.h"
#include "video_core/custom_textures/custom_tex_manager.h"
#include "video_core/pica/regs_internal.h"
#include "video_core/rasterizer_cache/rasterizer_cache.h"
#include "video_core/texture/texture_decode.h"
#if defined(ENABLE_OPENGL) && defined(__linux__)
#define HAS_OPENGL_BENCH
#include <dlfcn.h>
#include <glad/glad.h>
#include "video_core/renderer_opengl/gl_driver.h"
#include "video_core/renderer_opengl/gl_texture_runtime.h"
#endif
#ifdef ENABLE_VULKAN
#include "video_core/renderer_vulkan/vk_descriptor_update_queue.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_render_manager.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_stream_buffer.h"
#include "video_core/renderer_vulkan/vk_texture_runtime.h"
#endif

namespace {

using Pica::TexturingRegs;
using Settings::TextureFilter;

constexpr u64 TITLE_ID = 0x0004000000FF0000;
constexpr PAddr ADDRESS = 0x18000000;
constexpr u32 SIZE = 64;
constexpr u32 LEVELS = 4;

struct Picture {
    u32 width;
    u32 height;
    std::vector<u8> pixels;
};

/// A picture that is different at every place and on every level.
Picture MakePicture(u32 width, u32 height, u32 level) {
    Picture picture{width, height, std::vector<u8>(width * height * 4)};
    for (u32 y = 0; y < height; y++) {
        for (u32 x = 0; x < width; x++) {
            u8* const pixel = &picture.pixels[(y * width + x) * 4];
            pixel[0] = static_cast<u8>(255 * x / width);
            pixel[1] = static_cast<u8>(255 * y / height);
            pixel[2] = static_cast<u8>(50 + 50 * level);
            pixel[3] = 255;
        }
    }
    return picture;
}

/// A DDS file with a square picture of one color, compressed as BC1.
std::string MakeDDS(u32 size, u16 color) {
    std::array<u32, 32> header{};
    header[0] = 0x20534444; // "DDS "
    header[1] = 124;
    header[2] = 0x1007;
    header[3] = size;
    header[4] = size;
    header[19] = 32;
    header[20] = 4;
    header[21] = 0x31545844; // "DXT1"
    header[27] = 0x1000;
    std::string file(reinterpret_cast<const char*>(header.data()), sizeof(header));
    const std::array<u16, 4> block{color, color, 0, 0};
    for (u32 i = 0; i < size / 4 * (size / 4); i++) {
        file.append(reinterpret_cast<const char*>(block.data()), sizeof(block));
    }
    return file;
}

/// How far two pictures are from each other at the worst place, 256 when the sizes differ.
int Difference(const Picture& a, const Picture& b) {
    if (a.width != b.width || a.height != b.height || a.pixels.size() != b.pixels.size()) {
        return 256;
    }
    int worst = 0;
    for (std::size_t i = 0; i < a.pixels.size(); i++) {
        worst = std::max(worst, std::abs(int(a.pixels[i]) - int(b.pixels[i])));
    }
    return worst;
}

/// An empty user folder with a pack in it. The player's own folders come back at the end.
class Folder {
public:
    Folder() {
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(PackPath());
        old_load = FileUtil::GetUserPath(FileUtil::UserPath::LoadDir);
        FileUtil::UpdateUserPath(FileUtil::UserPath::LoadDir, (root / "load").string());
    }

    ~Folder() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::LoadDir, old_load);
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }

    std::filesystem::path PackPath() const {
        return root / "load/textures" / fmt::format("{:016X}", TITLE_ID);
    }

    void Write(const std::string& name, const std::string& text) const {
        FileUtil::WriteStringToFile(false, (PackPath() / name).string(), text);
    }

    void Write(const std::string& name, const Picture& picture) const {
        REQUIRE(lodepng::encode((PackPath() / name).string(), picture.pixels, picture.width,
                                picture.height) == 0);
    }

private:
    std::filesystem::path root{std::filesystem::temp_directory_path() / "fusion3ds-test-packs"};
    std::string old_load;
};

/// Sets what the tests change and puts it back.
class Choices {
public:
    Choices(TextureFilter filter, u16 scale, bool async) {
        Settings::values.texture_filter.SetValue(filter);
        Settings::values.resolution_factor.SetValue(scale);
        Settings::values.async_custom_loading.SetValue(async);
        Settings::values.custom_textures.SetValue(true);
    }

    ~Choices() {
        Settings::values.texture_filter.SetValue(old_filter);
        Settings::values.resolution_factor.SetValue(old_scale);
        Settings::values.async_custom_loading.SetValue(old_async);
        Settings::values.custom_textures.SetValue(old_custom);
    }

private:
    TextureFilter old_filter = Settings::values.texture_filter.GetValue();
    u16 old_scale = Settings::values.resolution_factor.GetValue();
    bool old_async = Settings::values.async_custom_loading.GetValue();
    bool old_custom = Settings::values.custom_textures.GetValue();
};

class Window final : public Frontend::EmuWindow {
public:
    Window() {
        window_info.type = Frontend::WindowSystemType::Headless;
        UpdateCurrentFramebufferLayout(400, 480);
    }
    void PollEvents() override {}
};

class NoRenderer final : public VideoCore::RendererBase {
public:
    using RendererBase::RendererBase;
    VideoCore::RasterizerInterface* Rasterizer() override {
        return nullptr;
    }
    void SwapBuffers() override {}
    void TryPresent(int, bool) override {}
};

/// The memory of a 3DS with one texture and its smaller copies in it, and what finds packs.
class Console {
public:
    Console() {
        FillMemory(0);
    }

    /// Puts the texture with a number into the memory.
    void FillMemory(u32 number) {
        std::mt19937 random{number};
        u32 offset = 0;
        for (u32 level = 0; level < LEVELS; level++) {
            const u32 level_size = (SIZE >> level) * (SIZE >> level) * 4;
            u8* const data = memory.GetPhysicalPointer(ADDRESS + offset);
            std::generate_n(data, level_size, [&] { return static_cast<u8>(random()); });
            hashes[level] = Common::ComputeHash64<Common::HashAlgo64::CityHash>(data, level_size);
            offset += level_size;
        }
    }

    /// The name of a picture that takes the place of a level.
    std::string Name(u32 level, const std::string& ending) const {
        return fmt::format("tex1_{0}x{0}_{1:016X}_0_mip{2}.{3}", SIZE >> level, hashes[level],
                           level, ending);
    }

    static Pica::Texture::TextureInfo Texture() {
        Pica::Texture::TextureInfo info{};
        info.physical_address = ADDRESS;
        info.width = SIZE;
        info.height = SIZE;
        info.format = TexturingRegs::TextureFormat::RGBA8;
        info.SetDefaultStride();
        return info;
    }

    std::array<u64, LEVELS> hashes{};

protected:
    struct System : Core::System {
        System() {
            RegisterImageInterface(std::make_shared<Frontend::ImageInterface>());
        }
    };

    System system;
    Memory::MemorySystem memory{system};
    Window window;
    NoRenderer renderer{system, window, nullptr};
    std::unique_ptr<Pica::RegsInternal> regs = std::make_unique<Pica::RegsInternal>();
};

constexpr const char* PACK_CONFIG = R"({"options": {"skip_mipmap": false, "flip_png_files": false,
                                                    "use_new_hash": true}})";
constexpr const char* OLD_PACK_CONFIG = R"({"options": {"skip_mipmap": true,
                                            "flip_png_files": false, "use_new_hash": true}})";

/// All of them, one after the other.
#define GENERATE_FILTERS()                                                                         \
    GENERATE(TextureFilter::NoFilter, TextureFilter::Anime4K, TextureFilter::Bicubic,              \
             TextureFilter::ScaleForce, TextureFilter::xBRZ, TextureFilter::MMPX)

/// Asks for the texture as a game does it for each refresh, until the pack's pictures are there.
template <typename Bench>
auto& ShowTexture(Bench& bench, u32 refreshes = 20) {
    using namespace std::chrono_literals;
    VideoCore::SurfaceId id{};
    for (u32 refresh = 0; refresh < refreshes; refresh++) {
        bench.cache->TickFrame();
        id = bench.cache->GetTextureSurface(Bench::Texture(), LEVELS - 1);
        if (Settings::values.async_custom_loading.GetValue()) {
            std::this_thread::sleep_for(10ms);
        }
    }
    return bench.cache->GetSurface(id);
}

/// Finds a pack and reads its pictures, and shows nothing.
class Reader : public Console {
public:
    void Start() {
        custom_textures = std::make_unique<VideoCore::CustomTexManager>(system);
        custom_textures->FindCustomTextures(TITLE_ID);
    }

    /// Whether the picture for a level of the texture gets as far as the graphics card.
    bool Reads(u32 level) {
        using namespace std::chrono_literals;
        VideoCore::Material* const material = custom_textures->GetMaterial(hashes[level]);
        REQUIRE(material);
        bool is_uploaded = false;
        custom_textures->Decode(material, [&] { return is_uploaded = true; });
        while (material->IsPending()) {
            std::this_thread::sleep_for(1ms);
        }
        custom_textures->TickFrame();
        return is_uploaded;
    }

    std::unique_ptr<VideoCore::CustomTexManager> custom_textures;
};

TEST_CASE("Texture packs: a damaged pack.json is like none, and is reported once", "[video_core]") {
    const Choices choices{TextureFilter::NoFilter, 1, false};
    const Folder folder;
    Reader reader;
    folder.Write(reader.Name(0, "png"), MakePicture(8, 8, 0));
    Fusion::PackFiles::TakeDamaged();

    const std::string damaged =
        GENERATE(as<std::string>{}, "", "{", "{}", R"({"options": {"skip_mipmap": 0}})");
    CAPTURE(damaged);
    folder.Write("pack.json", damaged);
    reader.custom_textures.reset();
    reader.Start();
    CHECK(reader.custom_textures->SkipMipmaps());
    CHECK_FALSE(reader.custom_textures->UseNewHash());
    CHECK(reader.custom_textures->GetMaterial(reader.hashes[0]));
    CHECK(Fusion::PackFiles::TakeDamaged().ends_with("pack.json"));
    CHECK_FALSE(reader.custom_textures->ReadConfig(TITLE_ID));
    CHECK(Fusion::PackFiles::TakeDamaged().empty());
}

TEST_CASE("Texture packs: files with odd names and damaged pictures do no harm", "[video_core]") {
    const bool async = GENERATE(false, true);
    const Choices choices{TextureFilter::NoFilter, 1, async};
    const Folder folder;
    Reader reader;
    folder.Write("pack.json", PACK_CONFIG);
    for (const char* const name : {"png", ".png", "..png", "dds", ".ktx", "a.b.c.png", "tex1_.png",
                                   "tex1_8x8_ZZ_0.png", "readme.txt", "no ending"}) {
        folder.Write(name, std::string{"?"});
    }
    folder.Write(reader.Name(0, "png"), MakePicture(SIZE, SIZE, 0));
    folder.Write(reader.Name(1, "png"), std::string{"\x89PNG\r\n\x1A\n"});
    folder.Write(reader.Name(2, "dds"), std::string{"DDS "});
    folder.Write(reader.Name(3, "png"), std::string{});
    reader.Start();
    for (u32 repeat = 0; repeat < 2; repeat++) {
        CHECK(reader.Reads(0));
        CHECK_FALSE(reader.Reads(1));
        CHECK_FALSE(reader.Reads(2));
        CHECK_FALSE(reader.Reads(3));
    }
}

#ifdef HAS_OPENGL_BENCH

/// An OpenGL context without a window. EGL is looked up at run time, as nothing else here uses it.
class Context {
public:
    Context() {
        library = dlopen("libEGL.so.1", RTLD_NOW);
        REQUIRE(library);
        const auto get = [this]<typename Function>(Function*& function, const char* name) {
            function = reinterpret_cast<Function*>(dlsym(library, name));
            REQUIRE(function);
        };
        void* (*get_display)(int, void*, const std::intptr_t*);
        unsigned (*initialize)(void*, int*, int*);
        unsigned (*bind_api)(unsigned);
        void* (*create_context)(void*, void*, void*, const int*);
        void* (*get_function)(const char*);
        get(get_display, "eglGetPlatformDisplay");
        get(initialize, "eglInitialize");
        get(bind_api, "eglBindAPI");
        get(create_context, "eglCreateContext");
        get(get_function, "eglGetProcAddress");
        get(make_current, "eglMakeCurrent");
        get(destroy_context, "eglDestroyContext");

        constexpr int SURFACELESS_MESA = 0x31DD;
        constexpr unsigned OPENGL_API = 0x30A2;
        // Version 4.3 of the core profile
        constexpr int ATTRIBUTES[]{0x3098, 4, 0x30FB, 3, 0x30FD, 1, 0x3038};
        display = get_display(SURFACELESS_MESA, nullptr, nullptr);
        REQUIRE(initialize(display, nullptr, nullptr));
        REQUIRE(bind_api(OPENGL_API));
        context = create_context(display, nullptr, nullptr, ATTRIBUTES);
        REQUIRE(make_current(display, nullptr, nullptr, context));
        REQUIRE(gladLoadGLLoader(get_function));
    }

    ~Context() {
        make_current(display, nullptr, nullptr, nullptr);
        destroy_context(display, context);
    }

private:
    void* library = nullptr;
    void* display = nullptr;
    void* context = nullptr;
    unsigned (*make_current)(void*, void*, void*, void*) = nullptr;
    unsigned (*destroy_context)(void*, void*) = nullptr;
};

/// The rasterizer cache on OpenGL without a game.
class OpenGLBench : public Console {
public:
    ~OpenGLBench() {
        cache.reset();
        OpenGL::OpenGLState{}.Apply();
    }

    void Start() {
        custom_textures = std::make_unique<VideoCore::CustomTexManager>(system);
        custom_textures->FindCustomTextures(TITLE_ID);
        cache = std::make_unique<OpenGL::RasterizerCache>(memory, *custom_textures, runtime, *regs,
                                                          renderer);
    }

    /// What a game sees of a level of the texture.
    Picture Read(OpenGL::Surface& surface, u32 level) {
        glActiveTexture(GL_TEXTURE20);
        glBindTexture(GL_TEXTURE_2D, surface.Handle());
        GLint width = 0;
        GLint height = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_WIDTH, &width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_HEIGHT, &height);
        Picture picture{static_cast<u32>(width), static_cast<u32>(height), {}};
        picture.pixels.resize(picture.width * picture.height * 4);
        glGetTexImage(GL_TEXTURE_2D, level, GL_RGBA, GL_UNSIGNED_BYTE, picture.pixels.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        CHECK(glGetError() == GL_NO_ERROR);
        return picture;
    }

private:
    Context context;
    OpenGL::Driver driver;
    OpenGL::TextureRuntime runtime{driver, renderer};
    std::unique_ptr<VideoCore::CustomTexManager> custom_textures;

public:
    std::unique_ptr<OpenGL::RasterizerCache> cache;
};

#endif

#ifdef ENABLE_VULKAN

/// The rasterizer cache on a graphics card without a game.
class VulkanBench : public Console {
public:
    VulkanBench() {
        scheduler.RegisterOnDispatch([this] { update_queue.Flush(); });
        scheduler.RegisterOnSubmit([this] { render_manager.EndRendering(); });
    }

    ~VulkanBench() {
        scheduler.Finish();
        cache.reset();
        scheduler.Finish();
    }

    void Start() {
        custom_textures = std::make_unique<VideoCore::CustomTexManager>(system);
        custom_textures->FindCustomTextures(TITLE_ID);
        cache = std::make_unique<Vulkan::RasterizerCache>(memory, *custom_textures, runtime, *regs,
                                                          renderer);
    }

    /// What a game sees of a level of the texture.
    Picture Read(Vulkan::Surface& surface, u32 level) {
        const auto& shown = surface.handles[surface.current];
        Picture picture{shown.width >> level, shown.height >> level, {}};
        const u32 bytes = picture.width * picture.height * 4;
        const auto [mapped, offset, invalidate] = readback.Map(bytes, 16);
        const vk::BufferImageCopy copy{
            .bufferOffset = offset,
            .imageSubresource{
                .aspectMask = vk::ImageAspectFlagBits::eColor,
                .mipLevel = level,
                .layerCount = 1,
            },
            .imageExtent{picture.width, picture.height, 1},
        };
        render_manager.EndRendering();
        scheduler.Record(
            [image = surface.Image(), buffer = readback.Handle(), copy](vk::CommandBuffer cmdbuf) {
                const vk::MemoryBarrier barrier{
                    .srcAccessMask = vk::AccessFlagBits::eMemoryWrite,
                    .dstAccessMask = vk::AccessFlagBits::eTransferRead,
                };
                cmdbuf.pipelineBarrier(vk::PipelineStageFlagBits::eAllCommands,
                                       vk::PipelineStageFlagBits::eTransfer, {}, barrier, {}, {});
                cmdbuf.copyImageToBuffer(image, vk::ImageLayout::eGeneral, buffer, copy);
            });
        readback.Commit(bytes);
        scheduler.Finish();
        picture.pixels.assign(mapped, mapped + bytes);
        return picture;
    }

private:
    Vulkan::Instance instance{window, 0};
    Vulkan::Scheduler scheduler{instance};
    Vulkan::RenderManager render_manager{instance, scheduler};
    Vulkan::DescriptorUpdateQueue update_queue{instance};
    Vulkan::TextureRuntime runtime{instance, scheduler, render_manager, update_queue, 3};
    Vulkan::StreamBuffer readback{instance, scheduler, vk::BufferUsageFlagBits::eTransferDst,
                                  16 * 1024 * 1024, Vulkan::BufferType::Download};
    std::unique_ptr<VideoCore::CustomTexManager> custom_textures;

public:
    std::unique_ptr<Vulkan::RasterizerCache> cache;
};

TEST_CASE("Texture packs: a picture is shown with every filter and resolution", "[.vulkan]") {
    const auto filter =
        GENERATE(TextureFilter::NoFilter, TextureFilter::Anime4K, TextureFilter::Bicubic,
                 TextureFilter::ScaleForce, TextureFilter::xBRZ, TextureFilter::MMPX);
    const u16 scale = GENERATE(as<u16>{}, 1, 3);
    const bool async = GENERATE(false, true);
    CAPTURE(filter, scale, async);

    const Choices choices{filter, scale, async};
    const Folder folder;
    VulkanBench bench;
    const Picture picture = MakePicture(SIZE * 2, SIZE * 2, 0);
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), picture);
    bench.Start();

    auto& surface = ShowTexture(bench);
    REQUIRE(surface.IsCustom());
    CHECK(Difference(bench.Read(surface, 0), picture) == 0);
}

TEST_CASE("Texture packs: a picture stays until the next one is read", "[.vulkan]") {
    const auto filter = GENERATE(TextureFilter::NoFilter, TextureFilter::xBRZ);
    CAPTURE(filter);

    const Choices choices{filter, 3, true};
    const Folder folder;
    VulkanBench bench;
    const std::array pictures{MakePicture(SIZE * 2, SIZE * 2, 0), MakePicture(SIZE, SIZE, 1)};
    folder.Write("pack.json", OLD_PACK_CONFIG);
    for (const u32 number : {1, 0}) {
        bench.FillMemory(number);
        folder.Write(bench.Name(0, "png"), pictures[number]);
    }
    bench.Start();
    REQUIRE(Difference(bench.Read(ShowTexture(bench), 0), pictures[0]) == 0);

    // The game changes the texture but not its smaller copies, so its image is kept
    bench.FillMemory(1);
    bench.cache->InvalidateRegion(ADDRESS, SIZE * SIZE * 4);
    const auto id = bench.cache->GetTextureSurface(VulkanBench::Texture(), LEVELS - 1);
    CHECK(Difference(bench.Read(bench.cache->GetSurface(id), 0), pictures[0]) == 0);
    CHECK(Difference(bench.Read(ShowTexture(bench), 0), pictures[1]) == 0);
}

TEST_CASE("Texture packs: the game's own picture is shown for a damaged one", "[.vulkan]") {
    const bool async = GENERATE(false, true);
    const Choices choices{TextureFilter::xBRZ, 2, async};
    const Folder folder;
    VulkanBench bench;
    folder.Write("pack.json", PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), std::string{"\x89PNG\r\n\x1A\n"});
    bench.Start();
    auto& surface = ShowTexture(bench);
    CHECK_FALSE(surface.IsCustom());
    CHECK(bench.Read(surface, 0).width == SIZE * 2);
}

#endif

/// The levels have different colors, and a filter changes them by less than that.
constexpr int CLOSE = 24;

/// A pack with a picture for each level, in the way that packs for this emulator are made.
template <typename Bench>
void TestLevels(TextureFilter filter, u16 scale, bool async) {
    CAPTURE(filter, scale, async);
    const Choices choices{filter, scale, async};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", PACK_CONFIG);
    std::vector<Picture> pictures;
    for (u32 level = 0; level < LEVELS; level++) {
        const u32 size = SIZE * 2 >> level;
        pictures.push_back(MakePicture(size, size, level));
        folder.Write(bench.Name(level, "png"), pictures.back());
    }
    bench.Start();
    auto& surface = ShowTexture(bench);
    REQUIRE(surface.IsCustom());
    for (u32 level = 0; level < LEVELS; level++) {
        CAPTURE(level);
        CHECK(Difference(bench.Read(surface, level), pictures[level]) < CLOSE);
    }
}

/// The smaller pictures are read long before the largest, and have to wait for it.
template <typename Bench>
void TestSlowPicture() {
    const Choices choices{TextureFilter::NoFilter, 1, true};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", PACK_CONFIG);
    std::vector<Picture> pictures;
    for (u32 level = 0; level < LEVELS; level++) {
        const u32 size = SIZE * 16 >> level;
        pictures.push_back(MakePicture(size, size, level));
        folder.Write(bench.Name(level, "png"), pictures.back());
    }
    bench.Start();
    auto& surface = ShowTexture(bench, 100);
    REQUIRE(surface.IsCustom());
    for (u32 level = 0; level < LEVELS; level++) {
        CAPTURE(level);
        CHECK(Difference(bench.Read(surface, level), pictures[level]) == 0);
    }
}

/// A pack that has only some of the levels. The others are made from the largest.
template <typename Bench>
void TestMissingLevels(TextureFilter filter, bool async) {
    CAPTURE(filter, async);
    const Choices choices{filter, 3, async};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), MakePicture(SIZE * 2, SIZE * 2, 0));
    folder.Write(bench.Name(2, "png"), MakePicture(SIZE / 2, SIZE / 2, 2));
    bench.Start();
    auto& surface = ShowTexture(bench);
    REQUIRE(surface.IsCustom());
    for (u32 level = 0; level < LEVELS; level++) {
        CAPTURE(level);
        const u32 size = SIZE * 2 >> level;
        CHECK(Difference(bench.Read(surface, level), MakePicture(size, size, level == 2 ? 2 : 0)) <
              CLOSE);
    }
}

/// A picture that is too small for all levels of the texture.
template <typename Bench>
void TestTinyPictures(TextureFilter filter, bool async) {
    CAPTURE(filter, async);
    const u32 size = GENERATE(1u, 4u);
    const Choices choices{filter, 3, async};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), MakePicture(size, size, 0));
    folder.Write(bench.Name(1, "png"), MakePicture(size, size, 1));
    folder.Write(bench.Name(3, "png"), MakePicture(1, 1, 3));
    bench.Start();
    auto& surface = ShowTexture(bench);
    REQUIRE(surface.IsCustom());
    const Picture shown = bench.Read(surface, 0);
    REQUIRE(shown.width == size);
    CHECK(shown.pixels[2] == 50);
    CHECK(shown.pixels[3] == 255);
}

/// A pack with compressed pictures of one color each. Only OpenGL gives them back uncompressed.
template <typename Bench>
void TestCompressed(TextureFilter filter, bool async) {
    CAPTURE(filter, async);
    const Choices choices{filter, 3, async};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", PACK_CONFIG);
    // Red, green, blue and white
    constexpr std::array<u16, LEVELS> COLORS{0xF800, 0x07E0, 0x001F, 0xFFFF};
    for (u32 level = 0; level < LEVELS; level++) {
        folder.Write(bench.Name(level, "dds"), MakeDDS(SIZE * 2 >> level, COLORS[level]));
    }
    bench.Start();
    auto& surface = ShowTexture(bench);
    REQUIRE(surface.IsCustom());
    for (u32 level = 0; level < LEVELS; level++) {
        CAPTURE(level);
        const Picture picture = bench.Read(surface, level);
        REQUIRE(picture.width == SIZE * 2 >> level);
        for (std::size_t i = 0; i < picture.pixels.size(); i += 4) {
            REQUIRE(picture.pixels[i] == (level == 0 || level == 3 ? 255 : 0));
            REQUIRE(picture.pixels[i + 1] == (level == 1 || level == 3 ? 255 : 0));
            REQUIRE(picture.pixels[i + 2] == (level == 2 || level == 3 ? 255 : 0));
        }
    }
}

#ifdef HAS_OPENGL_BENCH

TEST_CASE("Texture packs: a pack's own smaller pictures are shown on OpenGL", "[.opengl]") {
    TestLevels<OpenGLBench>(GENERATE_FILTERS(), GENERATE(as<u16>{}, 1, 3), GENERATE(false, true));
}

TEST_CASE("Texture packs: smaller pictures wait for the largest on OpenGL", "[.opengl]") {
    TestSlowPicture<OpenGLBench>();
}

TEST_CASE("Texture packs: missing smaller pictures are made on OpenGL", "[.opengl]") {
    TestMissingLevels<OpenGLBench>(GENERATE_FILTERS(), GENERATE(false, true));
}

TEST_CASE("Texture packs: tiny pictures do no harm on OpenGL", "[.opengl]") {
    TestTinyPictures<OpenGLBench>(GENERATE_FILTERS(), GENERATE(false, true));
}

TEST_CASE("Texture packs: compressed smaller pictures are shown on OpenGL", "[.opengl]") {
    TestCompressed<OpenGLBench>(GENERATE_FILTERS(), GENERATE(false, true));
}

#endif

#ifdef ENABLE_VULKAN

TEST_CASE("Texture packs: a pack's own smaller pictures are shown on Vulkan", "[.vulkan]") {
    TestLevels<VulkanBench>(GENERATE_FILTERS(), GENERATE(as<u16>{}, 1, 3), GENERATE(false, true));
}

TEST_CASE("Texture packs: smaller pictures wait for the largest on Vulkan", "[.vulkan]") {
    TestSlowPicture<VulkanBench>();
}

TEST_CASE("Texture packs: missing smaller pictures are made on Vulkan", "[.vulkan]") {
    TestMissingLevels<VulkanBench>(GENERATE_FILTERS(), GENERATE(false, true));
}

TEST_CASE("Texture packs: tiny pictures do no harm on Vulkan", "[.vulkan]") {
    TestTinyPictures<VulkanBench>(GENERATE_FILTERS(), GENERATE(false, true));
}

#endif

} // Anonymous namespace
