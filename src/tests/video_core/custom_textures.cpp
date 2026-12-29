// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Shows made-up texture packs through the real rasterizer cache and compares the image a game would
// get with the pictures of the pack. The tests with [.vulkan] and [.opengl] need a graphics card or
// Mesa's drivers without one, and are run with `tests "[vulkan]"` and `tests "[opengl]"`.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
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
#include "video_core/pica/regs_external.h"
#include "video_core/pica/regs_internal.h"
#include "video_core/rasterizer_cache/rasterizer_cache.h"
#include "video_core/texture/texture_decode.h"
#if defined(ENABLE_OPENGL) && (defined(__linux__) || defined(_WIN32))
#define HAS_OPENGL_BENCH
#ifdef _WIN32
#include "tests/fusion/picture_bench_win.h"
#else
#include <dlfcn.h>
#endif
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

/// Makes a picture larger or smaller, as a graphics card does it without smoothing.
Picture Resize(const Picture& picture, u32 width, u32 height) {
    Picture resized{width, height, std::vector<u8>(width * height * 4)};
    for (u32 y = 0; y < height; y++) {
        for (u32 x = 0; x < width; x++) {
            const u32 from_x = (2 * x + 1) * picture.width / (2 * width);
            const u32 from_y = (2 * y + 1) * picture.height / (2 * height);
            std::memcpy(&resized.pixels[(y * width + x) * 4],
                        &picture.pixels[(from_y * picture.width + from_x) * 4], 4);
        }
    }
    return resized;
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
        std::filesystem::create_directories(root / "dump");
        old_load = FileUtil::GetUserPath(FileUtil::UserPath::LoadDir);
        old_dump = FileUtil::GetUserPath(FileUtil::UserPath::DumpDir);
        FileUtil::UpdateUserPath(FileUtil::UserPath::LoadDir, (root / "load").string());
        FileUtil::UpdateUserPath(FileUtil::UserPath::DumpDir, (root / "dump").string());
    }

    ~Folder() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::LoadDir, old_load);
        FileUtil::UpdateUserPath(FileUtil::UserPath::DumpDir, old_dump);
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }

    std::filesystem::path PackPath() const {
        return root / "load/textures" / fmt::format("{:016X}", TITLE_ID);
    }

    std::filesystem::path DumpPath() const {
        return root / "dump/textures" / fmt::format("{:016X}", TITLE_ID);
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
    std::string old_dump;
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

    static Pica::Texture::TextureInfo Texture(
        PAddr address = ADDRESS,
        TexturingRegs::TextureFormat format = TexturingRegs::TextureFormat::RGBA8) {
        Pica::Texture::TextureInfo info{};
        info.physical_address = address;
        info.width = SIZE;
        info.height = SIZE;
        info.format = format;
        info.SetDefaultStride();
        return info;
    }

    Core::System& GetSystem() {
        return system;
    }

    u8* At(PAddr address) {
        return memory.GetPhysicalPointer(address);
    }

    /// The name of a picture that takes the place of what is there now.
    std::string NameOf(PAddr address, u32 bytes) {
        return fmt::format("tex1_{0}x{0}_{1:016X}_0_mip0.png", SIZE,
                           Common::ComputeHash64<Common::HashAlgo64::CityHash>(At(address), bytes));
    }

    /// Has the next draws go to a picture as large as the texture, with a depth buffer.
    void SetTargets(PAddr color, PAddr depth) {
        auto& framebuffer = regs->framebuffer.framebuffer;
        framebuffer.width.Assign(SIZE);
        framebuffer.height.Assign(SIZE - 1);
        framebuffer.color_buffer_address.Assign(color / 8);
        framebuffer.color_format.Assign(Pica::FramebufferRegs::ColorFormat::RGBA8);
        framebuffer.depth_buffer_address.Assign(depth / 8);
        framebuffer.depth_format.Assign(Pica::FramebufferRegs::DepthFormat::D24S8);
        // Half the size, as the console's own kind of number
        const u32 half = std::bit_cast<u32>(SIZE / 2.0f);
        const u32 number = ((half >> 23) - 127 + 63) << 16 | (half & 0x7FFFFF) >> 7;
        regs->rasterizer.viewport_size_x.Assign(number);
        regs->rasterizer.viewport_size_y.Assign(number);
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
auto& ShowTexture(Bench& bench, u32 refreshes = 20, u32 levels = LEVELS) {
    using namespace std::chrono_literals;
    VideoCore::SurfaceId id{};
    for (u32 refresh = 0; refresh < refreshes; refresh++) {
        bench.cache->TickFrame();
        id = bench.cache->GetTextureSurface(Bench::Texture(), levels - 1);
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

TEST_CASE("Texture packs: the first dump of a game is a pack", "[video_core]") {
    const Choices choices{TextureFilter::NoFilter, 1, false};
    const Folder folder;
    Reader reader;
    // The hash that names the files is the one that pack.json says
    const auto dump = [&](bool is_pack_read, bool is_new) {
        VideoCore::CustomTexManager manager{reader.GetSystem()};
        manager.PrepareDumping(TITLE_ID);
        if (is_pack_read) {
            manager.FindCustomTextures(TITLE_ID);
        }
        CHECK(manager.UseNewHash() == is_new);
        std::string text;
        FileUtil::ReadFileToString(true, (folder.DumpPath() / "pack.json").string(), text);
        const auto config = Fusion::PackFiles::ReadConfig(text);
        CHECK(config.problem.empty());
        CHECK(config.has_options);
        CHECK(config.options.use_new_hash == is_new);
        CHECK(config.options.flip_png_files);
        CHECK_FALSE(config.options.skip_mipmap);
    };

    const bool is_pack_read = GENERATE(false, true);
    CAPTURE(is_pack_read);
    SECTION("without a folder for a pack") {
        std::filesystem::remove_all(folder.PackPath());
        dump(is_pack_read, true);
        dump(is_pack_read, true);
    }
    SECTION("with an empty folder") {
        dump(is_pack_read, true);
        dump(is_pack_read, true);
    }
    SECTION("with a pack") {
        folder.Write("pack.json", PACK_CONFIG);
        folder.Write(reader.Name(0, "png"), MakePicture(8, 8, 0));
        dump(is_pack_read, true);
    }
    SECTION("with an old pack") {
        folder.Write(reader.Name(0, "png"), MakePicture(8, 8, 0));
        dump(is_pack_read, false);
    }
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

/// Has the data of a picture long before it says whether that is good.
class SlowReader final : public Frontend::ImageInterface {
public:
    explicit SlowReader(bool is_good_) : is_good{is_good_} {}

    bool DecodePNG(std::vector<u8>& dst, u32& width, u32& height, std::span<const u8>) override {
        dst = {1, 1, 1, 1, 2, 2, 2, 2};
        width = 1;
        height = 2;
        is_reading = true;
        WaitFor(may_finish);
        return is_good;
    }

    static void WaitFor(const std::atomic<bool>& value) {
        while (!value) {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
    }

    std::atomic<bool> is_reading{};
    std::atomic<bool> may_finish{};

private:
    bool is_good;
};

TEST_CASE("Texture packs: a file for two textures is ready for both or for none", "[video_core]") {
    const bool is_good = GENERATE(true, false);
    CAPTURE(is_good);
    const Folder folder;
    folder.Write("shared.png", std::string{"?"});
    SlowReader reader{is_good};
    VideoCore::CustomTexture file{reader};
    file.path = (folder.PackPath() / "shared.png").string();
    file.file_format = VideoCore::CustomFileFormat::PNG;
    std::array<VideoCore::Material, 2> materials{};
    for (auto& material : materials) {
        material.AddMapTexture(&file);
    }

    std::thread first{[&] { materials[0].LoadFromDisk(true); }};
    reader.WaitFor(reader.is_reading);
    std::thread second{[&] { materials[1].LoadFromDisk(true); }};
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    CHECK(materials[1].IsUnloaded());
    reader.may_finish = true;
    first.join();
    second.join();

    CHECK(materials[0].IsDecoded() == is_good);
    CHECK(materials[1].IsDecoded() == is_good);
    CHECK(file.data == (is_good ? std::vector<u8>{2, 2, 2, 2, 1, 1, 1, 1} : std::vector<u8>{}));
    // The memory for it is counted once
    CHECK(materials[0].size + materials[1].size == file.data.size());
}

#ifdef HAS_OPENGL_BENCH

/// An OpenGL context without a window. EGL is looked up at run time, as nothing else here uses it.
class Context {
public:
    Context() {
#ifdef _WIN32
        const auto look_up = &Fusion::Bench::FindEglFunction;
#else
        void* const library = dlopen("libEGL.so.1", RTLD_NOW);
        REQUIRE(library);
        const auto look_up = [library](const char* name) { return dlsym(library, name); };
#endif
        const auto get = [&look_up]<typename Function>(Function*& function, const char* name) {
            function = reinterpret_cast<Function*>(look_up(name));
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

    /// What a game sees of a level of the texture, or of a face of a cube map.
    Picture Read(OpenGL::Surface& surface, u32 level, u32 face = 0) {
        const bool is_cube = surface.texture_type == VideoCore::TextureType::CubeMap;
        const GLenum texture = is_cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        const GLenum image = is_cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + face : GL_TEXTURE_2D;
        glActiveTexture(GL_TEXTURE20);
        glBindTexture(texture, surface.Handle());
        GLint width = 0;
        GLint height = 0;
        glGetTexLevelParameteriv(image, level, GL_TEXTURE_WIDTH, &width);
        glGetTexLevelParameteriv(image, level, GL_TEXTURE_HEIGHT, &height);
        Picture picture{static_cast<u32>(width), static_cast<u32>(height), {}};
        picture.pixels.resize(picture.width * picture.height * 4);
        glGetTexImage(image, level, GL_RGBA, GL_UNSIGNED_BYTE, picture.pixels.data());
        glBindTexture(texture, 0);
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

    /// What a game sees of a level of the texture, or of a face of a cube map.
    Picture Read(Vulkan::Surface& surface, u32 level, u32 face = 0) {
        const auto& shown = surface.handles[surface.current];
        const bool is_565 =
            !surface.IsCustom() && surface.pixel_format == VideoCore::PixelFormat::RGB565;
        Picture picture{shown.width >> level, shown.height >> level, {}};
        const u32 bytes = picture.width * picture.height * (is_565 ? 2 : 4);
        const auto [mapped, offset, invalidate] = readback.Map(bytes, 16);
        const vk::BufferImageCopy copy{
            .bufferOffset = offset,
            .imageSubresource{
                .aspectMask = vk::ImageAspectFlagBits::eColor,
                .mipLevel = level,
                .baseArrayLayer = face,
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
        if (!is_565) {
            picture.pixels.assign(mapped, mapped + bytes);
            return picture;
        }
        for (u32 i = 0; i < bytes; i += 2) {
            const u32 pixel = mapped[i] | mapped[i + 1] << 8;
            for (const u32 color : {(pixel >> 11) * 255 / 31, (pixel >> 5 & 63) * 255 / 63,
                                    (pixel & 31) * 255 / 31, 255u}) {
                picture.pixels.push_back(static_cast<u8>(color));
            }
        }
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

/// Gives a place in the memory to a draw, in the resolution that the player chose.
template <typename Bench>
void DrawTo(Bench& bench, PAddr address, u32 height, VideoCore::PixelFormat format) {
    VideoCore::SurfaceParams target;
    target.addr = address;
    target.width = SIZE;
    target.height = height;
    target.res_scale = Settings::values.resolution_factor.GetValue();
    target.is_tiled = true;
    target.pixel_format = format;
    target.UpdateParams();
    static_cast<void>(bench.cache->GetSurface(target, VideoCore::ScaleMatch::Exact, true));
}

/// The game uses the memory of a texture for something else, and the pack's picture stays.
template <typename Bench>
void TestOtherUse() {
    const Choices choices{TextureFilter::NoFilter, 3, false};
    const Folder folder;
    Bench bench;
    const Picture picture = MakePicture(SIZE * 2, SIZE * 2, 0);
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), picture);
    bench.Start();
    REQUIRE(ShowTexture(bench).IsCustom());
    DrawTo(bench, ADDRESS, SIZE / 2, VideoCore::PixelFormat::D24S8);
    CHECK(Difference(bench.Read(ShowTexture(bench), 0), picture) == 0);
}

/// The first face of a cube has a picture of another size than the cube, and fills it.
template <typename Bench>
void TestCube() {
    VideoCore::TextureCubeConfig config{};
    config.px = ADDRESS;
    config.width = SIZE;
    config.levels = 2;
    config.format = TexturingRegs::TextureFormat::RGBA8;
    const Choices choices{TextureFilter::NoFilter, 3, false};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", OLD_PACK_CONFIG);

    SECTION("from a pack") {
        const u32 size = GENERATE(SIZE * 2, SIZE, SIZE / 2);
        CAPTURE(size);
        folder.Write(bench.Name(0, "png"), MakePicture(size, size, 0));
        bench.Start();
        auto& cube = bench.cache->GetTextureCube(config);
        for (const u32 level : {0, 1}) {
            CAPTURE(level);
            const u32 shown = SIZE >> level;
            CHECK(Difference(bench.Read(cube, level), MakePicture(shown, shown, 0)) < CLOSE);
        }
    }
    SECTION("because the game drew only the second face") {
        config.nx = ADDRESS + 0x10000;
        bench.Start();
        DrawTo(bench, config.nx, SIZE, VideoCore::PixelFormat::RGBA8);
        const Picture cube = bench.Read(bench.cache->GetTextureCube(config), 0);
        const Picture face = bench.Read(ShowTexture(bench), 0);
        REQUIRE(face.width == SIZE);
        Picture large{SIZE * 3, SIZE * 3, {}};
        for (u32 i = 0; i < large.width * large.height; i++) {
            const u8* const pixel =
                &face.pixels[(i / large.width / 3 * SIZE + i % large.width / 3) * 4];
            large.pixels.insert(large.pixels.end(), pixel, pixel + 4);
        }
        CHECK(Difference(cube, large) == 0);
    }
}

/// The empty memory of a picture that the game draws to is the same data as an empty texture, which
/// is in most packs. No picture of a pack may take the place of a draw target or a depth buffer.
template <typename Bench>
void TestEmptyTargets(u16 scale, bool async) {
    using namespace std::chrono_literals;
    CAPTURE(scale, async);
    const Choices choices{TextureFilter::NoFilter, scale, async};
    const Folder folder;
    Bench bench;
    constexpr u32 BYTES = SIZE * SIZE * 4;
    constexpr std::array TARGETS{ADDRESS + 0x100000, ADDRESS + 0x200000};
    for (const PAddr address : {ADDRESS, TARGETS[0], TARGETS[1]}) {
        std::memset(bench.At(address), 0, BYTES);
    }
    const Picture picture = MakePicture(SIZE, SIZE, 0);
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.NameOf(ADDRESS, BYTES), picture);
    bench.Start();

    auto& surface = ShowTexture(bench);
    REQUIRE(surface.IsCustom());
    CHECK(Difference(bench.Read(surface, 0), picture) == 0);

    bench.SetTargets(TARGETS[0], TARGETS[1]);
    for (u32 draw = 0; draw < 4; draw++) {
        CAPTURE(draw);
        bench.cache->TickFrame();
        const auto targets = bench.cache->GetFramebufferSurfaces(true, true);
        const auto* const framebuffer = targets.Framebuffer();
        for (const auto id : {framebuffer->color_id, framebuffer->depth_id}) {
            REQUIRE(id);
            CHECK_FALSE(bench.cache->GetSurface(id).IsCustom());
        }
        CHECK(targets.DrawRect().GetWidth() == SIZE * scale);
        std::this_thread::sleep_for(10ms);
    }
}

/// The game empties some rows of a texture. They are the same data as a smaller texture.
template <typename Bench>
void TestEmptyRows() {
    const Choices choices{TextureFilter::NoFilter, 1, false};
    const Folder folder;
    Bench bench;
    constexpr u32 ROWS = SIZE * 16 * 4;
    constexpr PAddr AGAIN = ADDRESS + 0x100000;
    std::memset(bench.At(AGAIN), 0, ROWS);
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.NameOf(AGAIN, ROWS), MakePicture(SIZE / 2, SIZE / 2, 0));
    bench.Start();
    static_cast<void>(bench.cache->GetTextureSurface(Bench::Texture(), 0));
    bench.cache->InvalidateRegion(ADDRESS + ROWS, ROWS);
    std::memset(bench.At(ADDRESS + ROWS), 0, ROWS);
    auto& surface = bench.cache->GetSurface(bench.cache->GetTextureSurface(Bench::Texture(), 0));
    REQUIRE_FALSE(surface.IsCustom());
    const Picture shown = bench.Read(surface, 0);
    // The same texture at another place shows how it looks
    std::memcpy(bench.At(AGAIN), bench.At(ADDRESS), SIZE * SIZE * 4);
    const auto again = bench.cache->GetTextureSurface(Bench::Texture(AGAIN), 0);
    CHECK(Difference(shown, bench.Read(bench.cache->GetSurface(again), 0)) == 0);
}

/// The game draws to a texture whose picture is still being read.
template <typename Bench>
void TestLatePicture() {
    using namespace std::chrono_literals;
    const Choices choices{TextureFilter::NoFilter, 1, true};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), MakePicture(SIZE, SIZE, 0));
    bench.Start();
    bench.cache->TickFrame();
    static_cast<void>(bench.cache->GetTextureSurface(Bench::Texture(), 0));
    bench.SetTargets(ADDRESS, ADDRESS + 0x100000);
    const auto id = bench.cache->GetFramebufferSurfaces(true, true).Framebuffer()->color_id;
    for (u32 refresh = 0; refresh < 20; refresh++) {
        std::this_thread::sleep_for(10ms);
        bench.cache->TickFrame();
        const auto shown = bench.cache->GetTextureSurface(Bench::Texture(), 0);
        REQUIRE_FALSE(bench.cache->GetSurface(shown).IsCustom());
        REQUIRE(bench.cache->GetFramebufferSurfaces(true, true).Framebuffer()->color_id == id);
    }
}

/// The game fills the upper half of a texture whose picture is still being read.
template <typename Bench>
void TestLatePictureOverFill() {
    using namespace std::chrono_literals;
    const Choices choices{TextureFilter::NoFilter, 1, true};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), MakePicture(SIZE, SIZE, 0));
    bench.Start();
    bench.cache->TickFrame();
    static_cast<void>(bench.cache->GetTextureSurface(Bench::Texture(), 0));
    constexpr u32 HALF = SIZE * SIZE * 4 / 2;
    Pica::MemoryFillConfig fill{};
    fill.address_start = ADDRESS / 8;
    fill.address_end = (ADDRESS + HALF) / 8;
    // Alpha is in the lowest byte
    fill.value_32bit = 0x102030FF;
    fill.fill_32bit.Assign(1);
    REQUIRE(bench.cache->AccelerateFill(fill));
    VideoCore::SurfaceId id{};
    for (u32 refresh = 0; refresh < 20; refresh++) {
        std::this_thread::sleep_for(10ms);
        bench.cache->TickFrame();
        id = bench.cache->GetTextureSurface(Bench::Texture(), 0);
    }
    auto& surface = bench.cache->GetSurface(id);
    REQUIRE_FALSE(surface.IsCustom());
    const Picture shown = bench.Read(surface, 0);
    const u8* const upper = &shown.pixels[(SIZE - 1) * SIZE * 4];
    CHECK(std::vector<u8>(upper, upper + 4) == std::vector<u8>{0x10, 0x20, 0x30, 0xFF});
}

/// The game copies a column of another picture into the left or right half of a texture that shows
/// a picture of a pack.
template <typename Bench>
void TestCopyIntoTexture(u32 size, bool is_right, bool async) {
    CAPTURE(size, is_right, async);
    const Choices choices{TextureFilter::NoFilter, 1, async};
    const Folder folder;
    Bench bench;
    constexpr u32 BYTES = SIZE * SIZE * 4;
    constexpr u32 ROW = SIZE * 8 * 4;
    const u32 start = is_right ? ROW / 2 : 0;
    constexpr PAddr SOURCE = ADDRESS + 0x100000;
    constexpr PAddr AGAIN = ADDRESS + 0x200000;
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), MakePicture(size, size, 0));
    std::vector<u8> right{bench.At(ADDRESS), bench.At(ADDRESS) + BYTES};
    for (u32 i = 0; i < BYTES; i++) {
        bench.At(SOURCE)[i] = static_cast<u8>(i * 7);
        if (i % ROW < ROW / 2) {
            right[start + i] = bench.At(SOURCE)[i];
        }
    }
    bench.Start();
    REQUIRE(ShowTexture(bench, 20, 1).IsCustom());

    // What is copied is only on the graphics card
    VideoCore::SurfaceParams source{};
    source.addr = SOURCE;
    source.width = SIZE;
    source.height = SIZE;
    source.is_tiled = true;
    source.pixel_format = VideoCore::PixelFormat::RGBA8;
    source.UpdateParams();
    const auto source_id = bench.cache->GetSurface(source, VideoCore::ScaleMatch::Exact, true);
    bench.cache->InvalidateRegion(SOURCE, BYTES, source_id);
    Pica::DisplayTransferConfig copy{};
    copy.is_texture_copy.Assign(1);
    copy.input_address = SOURCE / 8;
    copy.output_address = (ADDRESS + start) / 8;
    copy.texture_copy.size = BYTES / 2;
    copy.texture_copy.input_width.Assign(ROW / 2 / 16);
    copy.texture_copy.input_gap.Assign(ROW / 2 / 16);
    copy.texture_copy.output_width.Assign(ROW / 2 / 16);
    copy.texture_copy.output_gap.Assign(ROW / 2 / 16);
    REQUIRE(bench.cache->AccelerateTextureCopy(copy));

    auto& surface = ShowTexture(bench, 20, 1);
    REQUIRE_FALSE(surface.IsCustom());
    const Picture shown = bench.Read(surface, 0);
    bench.cache->FlushRegion(ADDRESS, BYTES);
    CHECK(std::memcmp(bench.At(ADDRESS), right.data(), BYTES) == 0);
    // The same texture at another place shows how it looks
    std::memcpy(bench.At(AGAIN), right.data(), BYTES);
    const auto again = bench.cache->GetTextureSurface(Bench::Texture(AGAIN), 0);
    CHECK(Difference(shown, bench.Read(bench.cache->GetSurface(again), 0)) == 0);
}

/// The pictures for a cube map can have any size, and the cube map any format.
template <typename Bench>
void TestCubeMap(TexturingRegs::TextureFormat format, u32 size, bool async) {
    using namespace std::chrono_literals;
    CAPTURE(format, size, async);
    const Choices choices{TextureFilter::NoFilter, 1, async};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", OLD_PACK_CONFIG);
    constexpr u32 CUBE_LEVELS = 2;
    constexpr u32 APART = 0x10000;
    const u32 bytes = SIZE * SIZE * TexturingRegs::NibblesPerPixel(format) / 2;
    for (u32 face = 0; face < 6; face++) {
        u8* const data = bench.At(ADDRESS + face * APART);
        std::mt19937 random{face + 1};
        std::generate_n(data, APART, [&] { return static_cast<u8>(random()); });
        folder.Write(bench.NameOf(ADDRESS + face * APART, bytes), MakePicture(size, size, face));
    }
    bench.Start();
    const VideoCore::TextureCubeConfig config = {
        .px = ADDRESS,
        .nx = ADDRESS + APART,
        .py = ADDRESS + 2 * APART,
        .ny = ADDRESS + 3 * APART,
        .pz = ADDRESS + 4 * APART,
        .nz = ADDRESS + 5 * APART,
        .width = SIZE,
        .levels = CUBE_LEVELS,
        .format = format,
    };
    for (u32 refresh = 0; async && refresh < 20; refresh++) {
        bench.cache->TickFrame();
        static_cast<void>(bench.cache->GetTextureCube(config));
        std::this_thread::sleep_for(10ms);
    }
    auto& cube = bench.cache->GetTextureCube(config);
    for (u32 face = 0; face < 6; face++) {
        for (u32 level = 0; level < CUBE_LEVELS; level++) {
            CAPTURE(face, level);
            const u32 shown = SIZE >> level;
            CHECK(Difference(bench.Read(cube, level, face),
                             Resize(MakePicture(size, size, face), shown, shown)) < CLOSE);
        }
    }
}

/// Pictures of any size in the places where the game's own would be cut out of its image.
template <typename Bench>
void TestWholePictures(u32 size, bool async) {
    CAPTURE(size, async);
    const Choices choices{TextureFilter::NoFilter, 1, async};
    const Folder folder;
    Bench bench;
    const Picture picture = MakePicture(size, size, 0);
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), picture);
    bench.Start();

    SECTION("a texture whose size is no multiple of 8") {
        ShowTexture(bench);
        // It is a part of the one of the next size
        constexpr u32 PART = SIZE - 4;
        auto texture = Bench::Texture();
        texture.width = PART;
        texture.height = PART;
        const auto id = bench.cache->GetTextureSurface(texture, 0);
        const Picture whole = Resize(picture, SIZE, SIZE);
        Picture right{PART, PART, {}};
        for (u32 y = SIZE - PART; y < SIZE; y++) {
            const auto row = whole.pixels.begin() + y * SIZE * 4;
            right.pixels.insert(right.pixels.end(), row, row + PART * 4);
        }
        CHECK(Difference(bench.Read(bench.cache->GetSurface(id), 0), right) < CLOSE);
    }

    SECTION("a texture that the game copies to a screen") {
        ShowTexture(bench);
        constexpr PAddr SCREEN = ADDRESS + 0x100000;
        Pica::DisplayTransferConfig transfer{};
        transfer.input_address = ADDRESS / 8;
        transfer.output_address = SCREEN / 8;
        transfer.input_width.Assign(SIZE);
        transfer.input_height.Assign(SIZE);
        transfer.output_width.Assign(SIZE);
        transfer.output_height.Assign(SIZE);
        REQUIRE(bench.cache->AccelerateDisplayTransfer(transfer));
        VideoCore::SurfaceParams screen{};
        screen.addr = SCREEN;
        screen.width = SIZE;
        screen.height = SIZE;
        screen.pixel_format = VideoCore::PixelFormat::RGBA8;
        screen.UpdateParams();
        const auto id = bench.cache->GetSurface(screen, VideoCore::ScaleMatch::Ignore, true);
        Picture upright = Resize(picture, SIZE, SIZE);
        for (u32 y = 0; y < SIZE / 2; y++) {
            const auto row = upright.pixels.begin() + y * SIZE * 4;
            std::swap_ranges(row, row + SIZE * 4,
                             upright.pixels.begin() + (SIZE - 1 - y) * SIZE * 4);
        }
        CHECK(Difference(bench.Read(bench.cache->GetSurface(id), 0), upright) < CLOSE);
    }
}

/// What a shadow map has in it are no colors, and its data is no picture.
template <typename Bench>
void TestShadowMap() {
    const Choices choices{TextureFilter::NoFilter, 1, false};
    const Folder folder;
    Bench bench;
    folder.Write("pack.json", OLD_PACK_CONFIG);
    folder.Write(bench.Name(0, "png"), MakePicture(SIZE, SIZE, 0));
    bench.Start();
    auto shadow = Bench::Texture();
    shadow.is_shadow_source = true;
    const auto id = bench.cache->GetTextureSurface(shadow, 0);
    CHECK_FALSE(bench.cache->GetSurface(id).IsCustom());
    // The same data as a texture
    bench.cache->InvalidateRegion(ADDRESS, SIZE * SIZE * 4);
    CHECK(ShowTexture(bench).IsCustom());
}

/// The formats of cube maps with which a picture of a pack has more or as many bytes.
#define GENERATE_FORMATS()                                                                         \
    GENERATE(TexturingRegs::TextureFormat::RGBA8, TexturingRegs::TextureFormat::RGB565)

#ifdef HAS_OPENGL_BENCH

TEST_CASE("Texture packs: a picture stays when its memory has another use on OpenGL", "[.opengl]") {
    TestOtherUse<OpenGLBench>();
}

TEST_CASE("Texture packs: a cube has faces of another size on OpenGL", "[.opengl]") {
    TestCube<OpenGLBench>();
}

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

TEST_CASE("Texture packs: the game draws to its own empty pictures on OpenGL", "[.opengl]") {
    TestEmptyTargets<OpenGLBench>(GENERATE(as<u16>{}, 1, 3), GENERATE(false, true));
}

TEST_CASE("Texture packs: some empty rows are no picture on OpenGL", "[.opengl]") {
    TestEmptyRows<OpenGLBench>();
}

TEST_CASE("Texture packs: a late picture does not cover what was drawn on OpenGL", "[.opengl]") {
    TestLatePicture<OpenGLBench>();
}

TEST_CASE("Texture packs: a late picture does not cover a fill on OpenGL", "[.opengl]") {
    TestLatePictureOverFill<OpenGLBench>();
}

TEST_CASE("Texture packs: a copy into a texture is shown and kept on OpenGL", "[.opengl]") {
    TestCopyIntoTexture<OpenGLBench>(GENERATE(SIZE / 2, SIZE, SIZE * 2), GENERATE(false, true),
                                     GENERATE(false, true));
}

TEST_CASE("Texture packs: cube maps show whole pictures on OpenGL", "[.opengl]") {
    TestCubeMap<OpenGLBench>(GENERATE_FORMATS(), GENERATE(SIZE / 2, SIZE, SIZE * 2),
                             GENERATE(false, true));
}

TEST_CASE("Texture packs: pictures of another size are shown whole on OpenGL", "[.opengl]") {
    TestWholePictures<OpenGLBench>(GENERATE(SIZE / 2, SIZE, SIZE * 2), GENERATE(false, true));
}

TEST_CASE("Texture packs: a shadow map stays the game's own on OpenGL", "[.opengl]") {
    TestShadowMap<OpenGLBench>();
}

#endif

#ifdef ENABLE_VULKAN

TEST_CASE("Texture packs: a picture stays when its memory has another use on Vulkan", "[.vulkan]") {
    TestOtherUse<VulkanBench>();
}

TEST_CASE("Texture packs: a cube has faces of another size on Vulkan", "[.vulkan]") {
    TestCube<VulkanBench>();
}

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

TEST_CASE("Texture packs: the game draws to its own empty pictures on Vulkan", "[.vulkan]") {
    TestEmptyTargets<VulkanBench>(GENERATE(as<u16>{}, 1, 3), GENERATE(false, true));
}

TEST_CASE("Texture packs: some empty rows are no picture on Vulkan", "[.vulkan]") {
    TestEmptyRows<VulkanBench>();
}

TEST_CASE("Texture packs: a late picture does not cover what was drawn on Vulkan", "[.vulkan]") {
    TestLatePicture<VulkanBench>();
}

TEST_CASE("Texture packs: a late picture does not cover a fill on Vulkan", "[.vulkan]") {
    TestLatePictureOverFill<VulkanBench>();
}

TEST_CASE("Texture packs: a copy into a texture is shown and kept on Vulkan", "[.vulkan]") {
    TestCopyIntoTexture<VulkanBench>(GENERATE(SIZE / 2, SIZE, SIZE * 2), GENERATE(false, true),
                                     GENERATE(false, true));
}

TEST_CASE("Texture packs: cube maps show whole pictures on Vulkan", "[.vulkan]") {
    TestCubeMap<VulkanBench>(GENERATE_FORMATS(), GENERATE(SIZE / 2, SIZE, SIZE * 2),
                             GENERATE(false, true));
}

TEST_CASE("Texture packs: pictures of another size are shown whole on Vulkan", "[.vulkan]") {
    TestWholePictures<VulkanBench>(GENERATE(SIZE / 2, SIZE, SIZE * 2), GENERATE(false, true));
}

TEST_CASE("Texture packs: a shadow map stays the game's own on Vulkan", "[.vulkan]") {
    TestShadowMap<VulkanBench>();
}

#endif

} // Anonymous namespace
