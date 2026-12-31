// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The tests with the tags [.vulkan] and [.opengl] play made-up draws, fills and copies on the real
// rasterizer cache and compare the memory with what plain copies of the bytes give. They need a
// graphics card or Mesa's drivers without one, and are run with `tests "[.vulkan]"` and
// `tests "[.opengl]"`.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>
#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/image_interface.h"
#include "core/memory.h"
#include "fusion/gfx/readbacks.h"
#include "video_core/custom_textures/custom_tex_manager.h"
#include "video_core/pica/regs_external.h"
#include "video_core/pica/regs_internal.h"
#include "video_core/rasterizer_cache/surface_params.h"
#include "video_core/rasterizer_cache/utils.h"
#ifdef ENABLE_VULKAN
#include "video_core/rasterizer_cache/rasterizer_cache.h"
#include "video_core/renderer_vulkan/vk_descriptor_update_queue.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_render_manager.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_texture_runtime.h"
#endif
#ifdef ENABLE_OPENGL
#include "tests/fusion/picture_bench_window.h"
#include "video_core/renderer_opengl/gl_driver.h"
#include "video_core/renderer_opengl/gl_texture_runtime.h"
#endif

namespace {

using VideoCore::PixelFormat;
using VideoCore::SurfaceParams;

SurfaceParams Picture(PAddr address, u32 width, u32 height, PixelFormat format, bool is_tiled) {
    SurfaceParams params;
    params.addr = address;
    params.width = width;
    params.height = height;
    params.pixel_format = format;
    params.is_tiled = is_tiled;
    params.UpdateParams();
    return params;
}

/// A texture with smaller levels, which lie after it.
SurfaceParams Texture(PAddr address, u32 width, u32 height, PixelFormat format, u32 levels) {
    SurfaceParams params = Picture(address, width, height, format, true);
    params.levels = levels;
    params.UpdateParams();
    return params;
}

TEST_CASE("Readbacks: a piece of a picture is written as it is in the whole", "[video_core]") {
    const auto format = GENERATE(PixelFormat::RGBA8, PixelFormat::RGB8, PixelFormat::RGB5A1,
                                 PixelFormat::RGB565, PixelFormat::RGBA4);
    const bool is_tiled = GENERATE(false, true);
    // The graphics card has RGBA8 in place of the picture's own format
    const bool convert = GENERATE(false, true);
    const auto picture = Picture(0x18000000, 16, 24, format, is_tiled);
    const u32 pixel_bytes = picture.GetFormatBpp() / 8;

    std::mt19937 random{1};
    std::vector<u8> read_back(16 * 24 * (convert ? 4 : pixel_bytes));
    std::generate(read_back.begin(), read_back.end(), [&] { return static_cast<u8>(random()); });
    std::vector<u8> whole(picture.size);
    VideoCore::EncodeTexture(picture, picture.addr, picture.end, read_back, whole, convert);

    u32 wrong_whole_pixels = 0;
    u32 wrong_cut_pixels = 0;
    for (u32 start = 0; start < picture.size; start++) {
        for (const u32 size : {1u, 2u, 3u, 4u, 12u, 16u, 48u, 50u, 100u, 192u, 500u}) {
            const u32 end = start + size;
            if (end > picture.size) {
                break;
            }
            // What is read back is made of whole rows if the piece does not lie in one, and of
            // whole pixels or tiles if it does
            const VideoCore::SurfaceInterval interval{picture.addr + start, picture.addr + end};
            const SurfaceParams part = picture.FromInterval(interval);
            const auto rect = picture.GetSubRect(part);
            std::vector<u8> part_read_back;
            for (u32 y = std::min(rect.bottom, rect.top); y < std::max(rect.bottom, rect.top);
                 y++) {
                const std::size_t row_bytes = 16 * (convert ? 4 : pixel_bytes);
                const auto row = read_back.begin() + y * row_bytes;
                part_read_back.insert(part_read_back.end(), row + rect.left * row_bytes / 16,
                                      row + rect.right * row_bytes / 16);
            }
            std::vector<u8> written(size);
            VideoCore::EncodeTexture(part, boost::icl::first(interval),
                                     boost::icl::last_next(interval), part_read_back, written,
                                     convert);
            if (!std::equal(written.begin(), written.end(), whole.begin() + start)) {
                const bool is_cut = start % pixel_bytes != 0 || end % pixel_bytes != 0;
                (is_cut ? wrong_cut_pixels : wrong_whole_pixels)++;
            }
        }
    }
    CAPTURE(VideoCore::PixelFormatAsString(format), is_tiled, convert);
    CHECK(wrong_whole_pixels == 0);
    CHECK(wrong_cut_pixels == 0);
}

TEST_CASE("Readbacks: the summary says how many there were and why", "[video_core]") {
    using namespace Fusion::Readbacks;
    using namespace std::chrono_literals;
    static_cast<void>(Take(0));
    const auto newest = Picture(0x18000000, 256, 128, PixelFormat::RGBA8, true);
    const auto other = Picture(0x18000000, 240, 128, PixelFormat::RGB565, false);

    NoteAccess(4, false);
    Note(newest, 0x800, 1ms);
    {
        const Scope outer{Cause::ColorTarget};
        const Scope cause{Cause::TextureCopyGap};
        const Wanted wanted{other};
        Note(newest, 0x20000, 3ms);
        Note(newest, 0x20000, 5ms);
        Note(other, 0x100, 500us);
    }
    NoteAccess(0x1000, true);
    Note(newest, 0x1000, 1ms);

    const Summary summary = Take(2);
    CHECK(summary.count == 2.5);
    CHECK(summary.kibibytes == (0x800 + 2 * 0x20000 + 0x100 + 0x1000) / 2.0 / 1024.0);
    CHECK(summary.milliseconds == 5.25);
    CHECK(summary.causes ==
          "1.00 x between the rows of a texture copy, one is tiled, the other is not: "
          "256x128 RGBA8 tiled for 240x128 RGB565 linear, 128 KiB, 4.00 ms; "
          "0.50 x memory access, a service or a block copy writes: 256x128 RGBA8 tiled, "
          "2 KiB, 0.50 ms; "
          "0.50 x memory access, the game's code reads: 256x128 RGBA8 tiled, 1 KiB, 0.50 ms; "
          "0.50 x between the rows of a texture copy, its own other parts, to load what is "
          "missing: 240x128 RGB565 linear for 240x128 RGB565 linear, 0 KiB, 0.25 ms");
    CHECK(Take(2).count == 0);
    CHECK(Take(2).causes.empty());
}

#ifdef ENABLE_VULKAN

using Fusion::Readbacks::Count;
using Fusion::Readbacks::GetOptions;
using Fusion::Readbacks::Options;

constexpr Options OLD_WAY{.keeps_columns = false, .skips_old_fills = false};
constexpr Options NEW_WAY{.keeps_columns = true, .skips_old_fills = false};
constexpr Options OLD_FILLS_SKIPPED{.keeps_columns = true, .skips_old_fills = true};

class OptionsFor {
public:
    explicit OptionsFor(const Options& options) : outer{std::exchange(GetOptions(), options)} {}
    ~OptionsFor() {
        GetOptions() = outer;
    }

private:
    Options outer;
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

struct VulkanCard {
    using Cache = Vulkan::RasterizerCache;

    VulkanCard(Window& window, NoRenderer&) : instance{window, 0} {
        scheduler.RegisterOnDispatch([this] { update_queue.Flush(); });
        scheduler.RegisterOnSubmit([this] { render_manager.EndRendering(); });
    }
    void Finish() {
        scheduler.Finish();
    }
    /// Some drivers cannot draw to RGB5A1, such as NVIDIA's. The picture goes by way of the memory
    /// then, as in version 0.1.0.
    bool CanConvert(PixelFormat from, PixelFormat to) const {
        return from == PixelFormat::D24S8 || (!instance.GetTraits(from).needs_conversion &&
                                              !instance.GetTraits(to).needs_conversion);
    }

    Vulkan::Instance instance;
    Vulkan::Scheduler scheduler{instance};
    Vulkan::RenderManager render_manager{instance, scheduler};
    Vulkan::DescriptorUpdateQueue update_queue{instance};
    Vulkan::TextureRuntime runtime{instance, scheduler, render_manager, update_queue, 3};
};

#ifdef ENABLE_OPENGL
template <bool IS_GLES>
struct OpenGLCard {
    using Cache = OpenGL::RasterizerCache;

    /// The context has to be there before the driver is asked.
    struct Context {
        Context() {
            std::string problem;
            window = Fusion::Bench::MakeOpenGLWindow(IS_GLES, problem);
            INFO(problem);
            REQUIRE(window);
            window->MakeCurrent();
        }
        ~Context() {
            window->DoneCurrent();
        }
        std::unique_ptr<Fusion::Bench::BenchWindow> window;
    };

    OpenGLCard(Window&, NoRenderer& renderer) : runtime{driver, renderer} {}
    void Finish() {
        OpenGL::OpenGLState{}.Apply();
    }
    bool CanConvert(PixelFormat, PixelFormat) const {
        return true;
    }

    Context context;
    OpenGL::Driver driver;
    OpenGL::TextureRuntime runtime;
};
#endif

/// The rasterizer cache on a graphics card without a game, and a memory that is always right.
template <class Card>
class BenchOn {
public:
    explicit BenchOn(u16 scale) : scale{scale} {
        Settings::values.resolution_factor.SetValue(scale);
        cache = std::make_unique<typename Card::Cache>(memory, custom_textures, card.runtime, *regs,
                                                       renderer);
        right.resize(SIZE);
        std::generate(right.begin(), right.end(), [this] { return Random(); });
        std::memcpy(memory.GetPhysicalPointer(START), right.data(), SIZE);
    }

    ~BenchOn() {
        card.Finish();
        cache.reset();
        card.Finish();
        Settings::values.resolution_factor.SetValue(1);
    }

    /// Whether the graphics card converts a picture without the memory.
    [[nodiscard]] bool CanConvert(PixelFormat from, PixelFormat to) const {
        return card.CanConvert(from, to);
    }

    /// Fills a picture with new content that is only on the graphics card.
    void Draw(const SurfaceParams& picture) {
        std::generate_n(right.begin() + (picture.addr - START), picture.size,
                        [this] { return Random(); });
        cache->InvalidateRegion(picture.addr, picture.size);
        std::memcpy(memory.GetPhysicalPointer(picture.addr), &right[picture.addr - START],
                    picture.size);
        SurfaceParams scaled = picture;
        scaled.res_scale = scale;
        scaled.sample_count = renderer.GetSampleCount();
        const auto id = cache->GetSurface(scaled, VideoCore::ScaleMatch::Exact, true);
        cache->InvalidateRegion(picture.addr, picture.size, id);
        // What the memory has is old from now on
        std::memset(memory.GetPhysicalPointer(picture.addr), 0xEE, picture.size);
    }

    void Fill(PAddr address, u32 size, u32 value) {
        Pica::MemoryFillConfig config{};
        config.address_start = address >> 3;
        config.address_end = (address + size) >> 3;
        config.value_32bit = value;
        config.fill_32bit.Assign(1);
        for (u32 i = 0; i < size; i++) {
            right[address - START + i] = static_cast<u8>(value >> (i % 4 * 8));
        }
        REQUIRE(cache->AccelerateFill(config));
    }

    /// The game's code writes something.
    void Write(PAddr address, u32 size) {
        cache->FlushRegion(address, size);
        cache->InvalidateRegion(address, size);
        for (u32 i = 0; i < size; i++) {
            const u8 value = Random();
            right[address - START + i] = value;
            *memory.GetPhysicalPointer(address + i) = value;
        }
    }

    /// Copies all of `source` into the rows of `target`, from the pixel `start` of each row on.
    void CopyColumn(const SurfaceParams& source, const SurfaceParams& target, u32 start) {
        const u32 unit = source.is_tiled ? 8 : 1;
        const u32 width = source.BytesInPixels(source.width) * unit;
        const u32 row = target.BytesInPixels(target.width) * unit;
        const PAddr output = target.addr + source.BytesInPixels(start) * unit;
        Pica::DisplayTransferConfig config{};
        config.input_address = source.addr >> 3;
        config.output_address = output >> 3;
        config.texture_copy.size = source.size;
        config.texture_copy.input_width.Assign(width / 16);
        config.texture_copy.output_width.Assign(width / 16);
        config.texture_copy.output_gap.Assign((row - width) / 16);
        config.is_texture_copy.Assign(1);
        const auto for_each_row = [&](auto&& func) {
            for (u32 i = 0; i < source.size / width; i++) {
                func(source.addr + i * width, output + i * row);
            }
        };
        for_each_row([&](PAddr from, PAddr to) {
            std::memcpy(&right[to - START], &right[from - START], width);
        });
        if (cache->AccelerateTextureCopy(config)) {
            return;
        }
        // As SwRenderer::SwBlitter::TextureCopy does it
        const u32 output_size = source.size / width * row;
        cache->FlushRegion(source.addr, source.size);
        if (row != width) {
            cache->FlushRegion(output, output_size);
        }
        cache->InvalidateRegion(output, output_size);
        for_each_row([&](PAddr from, PAddr to) {
            std::memcpy(memory.GetPhysicalPointer(to), memory.GetPhysicalPointer(from), width);
        });
    }

    /// Loads a picture as a texture or for the display.
    void Load(const SurfaceParams& picture) {
        const auto [id, rect] = cache->GetShownSurface(picture);
        REQUIRE(id);
    }

    /// Loads a picture and returns whether it is right. It is the newest version from then on.
    bool SeesRight(const SurfaceParams& picture) {
        return SeesWrong(picture, 0) == 0;
    }

    /// The same, but returns how many pixels are off by more than `allowed` as a number.
    u32 SeesWrong(const SurfaceParams& picture, u32 allowed) {
        const auto id = cache->GetSurface(picture, VideoCore::ScaleMatch::Ignore, true);
        cache->InvalidateRegion(picture.addr, picture.size, id);
        cache->FlushRegion(picture.addr, picture.size);
        const u32 pixel_bytes = picture.GetFormatBpp() / 8;
        u32 wrong = 0;
        for (u32 i = 0; i < picture.size; i += pixel_bytes) {
            u32 is = 0;
            u32 should_be = 0;
            std::memcpy(&is, memory.GetPhysicalPointer(picture.addr + i), pixel_bytes);
            std::memcpy(&should_be, &right[picture.addr - START + i], pixel_bytes);
            wrong += std::max(is, should_be) - std::min(is, should_be) > allowed;
        }
        return wrong;
    }

    /// Begins and ends a draw to a tiled picture that changes nothing in it.
    void Target(const SurfaceParams& picture) {
        auto& framebuffer = regs->framebuffer.framebuffer;
        framebuffer.width.Assign(picture.width);
        framebuffer.height.Assign(picture.height - 1);
        framebuffer.color_buffer_address.Assign(picture.addr / 8);
        // The numbers of the color formats are those of the first pixel formats
        framebuffer.color_format.Assign(
            static_cast<Pica::FramebufferRegs::ColorFormat>(picture.pixel_format));
        const auto float24 = [](float value) {
            const int exponent = std::ilogb(value);
            const float mantissa = std::scalbn(value, -exponent) - 1.0f;
            return static_cast<u32>(exponent + 63) << 16 | static_cast<u32>(mantissa * 65536.0f);
        };
        regs->rasterizer.viewport_size_x.Assign(float24(picture.width / 2.0f));
        regs->rasterizer.viewport_size_y.Assign(float24(picture.height / 2.0f));
        static_cast<void>(cache->GetFramebufferSurfaces(true, false));
    }

    /// The game's code reads something. Returns whether it is right.
    bool Read(PAddr address, u32 size) {
        cache->FlushRegion(address, size);
        return IsRight(address, size);
    }

    /// Compares all of the memory after everything was written back to it.
    bool IsRight() {
        cache->FlushAll();
        return IsRight(START, SIZE);
    }

private:
    static constexpr PAddr START = 0x18000000;
    static constexpr u32 SIZE = 0x400000;

    struct System : Core::System {
        System() {
            RegisterImageInterface(std::make_shared<Frontend::ImageInterface>());
        }
    };

    u8 Random() {
        return static_cast<u8>(random());
    }

    bool IsRight(PAddr address, u32 size) {
        return std::memcmp(memory.GetPhysicalPointer(address), &right[address - START], size) == 0;
    }

    System system;
    Memory::MemorySystem memory{system};
    Window window;
    NoRenderer renderer{system, window, nullptr};
    VideoCore::CustomTexManager custom_textures{system};
    std::unique_ptr<Pica::RegsInternal> regs = std::make_unique<Pica::RegsInternal>();
    Card card{window, renderer};
    std::unique_ptr<typename Card::Cache> cache;
    std::vector<u8> right;
    std::mt19937 random{7};
    u16 scale;
};

using Bench = BenchOn<VulkanCard>;

using enum PixelFormat;

/// Where the pictures of the tests are, and what is copied to them.
constexpr PAddr PLACE = 0x18200000;
constexpr PAddr SOURCE = 0x18000000;

/// What a way of the cache has to give.
struct Outcome {
    u32 waits;     ///< For each refresh after the first
    bool is_right; ///< The memory at the end, and what `play` compared
};

using Play = std::function<bool(Bench&, u32 refresh)>;

/// Plays the same for some refreshes and checks how often it waited for the graphics card.
void Check(const Options& options, u16 scale, const Outcome& expected, const Play& play) {
    const OptionsFor way{options};
    CAPTURE(options.keeps_columns, options.skips_old_fills, scale);
    Bench bench{scale};
    bool is_right = true;
    constexpr u32 REFRESHES = 4;
    u64 before = 0;
    for (u32 refresh = 0; refresh < REFRESHES; refresh++) {
        is_right &= play(bench, refresh);
        before = refresh == 0 ? Count() : before;
    }
    CHECK(Count() - before == expected.waits * (REFRESHES - 1));
    is_right &= bench.IsRight();
    CHECK(is_right == expected.is_right);
}

/// Draws a picture and copies it into the rows of `target`, from the pixel `start` on.
template <class Card>
void DrawColumn(BenchOn<Card>& bench, const SurfaceParams& target, u32 start, u32 width) {
    const auto source = Picture(SOURCE, width, target.height, target.pixel_format, target.is_tiled);
    bench.Draw(source);
    bench.CopyColumn(source, target, start);
}

TEST_CASE("Readbacks: columns put together to a picture need none", "[.vulkan]") {
    // Like Luigi's Mansion: Dark Moon makes its pictures
    enum class Before { Nothing, Fill, SameRows, OtherRows, SomeRows };
    const auto before = GENERATE(Before::Nothing, Before::Fill, Before::SameRows, Before::OtherRows,
                                 Before::SomeRows);
    const auto format = GENERATE(RGBA8, RGB565);
    const bool is_tiled = GENERATE(false, true);
    const bool right_first = GENERATE(false, true);
    const u16 scale = GENERATE(as<u16>{}, 1, 3);
    CAPTURE(static_cast<int>(before), VideoCore::PixelFormatAsString(format), is_tiled,
            right_first);

    const auto whole = Picture(PLACE, 240, 416, format, is_tiled);
    const Play play = [&](Bench& bench, u32 refresh) {
        if (before == Before::Fill) {
            bench.Fill(PLACE, whole.size, 0x12345678 + refresh);
        } else if (before != Before::Nothing) {
            bench.Draw(Picture(PLACE, before == Before::OtherRows ? 256 : 240,
                               before == Before::SomeRows ? 200 : 416, RGBA8, true));
        }
        DrawColumn(bench, whole, right_first ? 120 : 0, 120);
        DrawColumn(bench, whole, right_first ? 0 : 120, 120);
        bench.Load(Picture(PLACE + whole.BytesInPixels(240 * 16), 240, 400, format, is_tiled));
        return true;
    };
    Check(NEW_WAY, scale, {.waits = 0, .is_right = true}, play);
    if (before == Before::SameRows && !(format == RGBA8 && is_tiled)) {
        Check(OLD_WAY, scale, {.waits = right_first ? 3u : 1u, .is_right = true}, play);
    }
}

TEST_CASE("Readbacks: a column alone needs at most one", "[.vulkan]") {
    const u16 scale = GENERATE(as<u16>{}, 1, 3);
    const u32 start = GENERATE(0, 120);
    const auto whole = Picture(PLACE, 240, 416, RGBA8, false);
    const auto old = Picture(PLACE, 240, 416, RGBA8, true);
    CAPTURE(start);

    SECTION("when nothing looks at the rest") {
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(old);
            DrawColumn(bench, whole, start, 120);
            return true;
        };
        Check(NEW_WAY, scale, {.waits = 0, .is_right = true}, play);
        Check(OLD_WAY, scale, {.waits = 1, .is_right = true}, play);
    }
    SECTION("when all of the picture is shown") {
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(old);
            DrawColumn(bench, whole, start, 120);
            return bench.SeesRight(whole);
        };
        // Comparing what is seen takes one more
        Check(NEW_WAY, scale, {.waits = 2, .is_right = true}, play);
        Check(OLD_WAY, scale, {.waits = start == 0 ? 2u : 4u, .is_right = true}, play);
    }
    SECTION("when the game's code reads some of its bytes") {
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(old);
            DrawColumn(bench, whole, start, 120);
            const PAddr inside = PLACE + whole.BytesInPixels(start + 240 * 100);
            return bench.Read(inside, 4) && bench.Read(inside + 960 * 200, 4);
        };
        Check(NEW_WAY, scale, {.waits = 1, .is_right = true}, play);
        Check(OLD_WAY, scale, {.waits = 2, .is_right = true}, play);
    }
}

TEST_CASE("Readbacks: a column over a part of another picture", "[.vulkan]") {
    const auto whole = Picture(PLACE, 240, 416, RGBA8, false);

    SECTION("in the console's size, when the other one is larger") {
        const auto play = [&](Bench& bench, u32) {
            // What lies between the rows comes from here, and makes the new picture larger
            bench.Draw(Picture(PLACE + 960 * 200, 240, 300, RGBA8, false));
            const auto source = Picture(SOURCE, 120, 416, RGBA8, false);
            bench.Write(source.addr, source.size);
            bench.Load(source);
            bench.CopyColumn(source, whole, 0);
            return true;
        };
        const OptionsFor way{NEW_WAY};
        Bench bench{3};
        play(bench, 0);
        CHECK(bench.IsRight());
    }
    SECTION("with a small one between two rows") {
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(Picture(PLACE, 240, 416, RGBA8, true));
            bench.Draw(Picture(PLACE + 960 * 7 + 4 * 160, 16, 1, RGBA8, false));
            DrawColumn(bench, whole, 0, 120);
            return true;
        };
        Check(NEW_WAY, 1, {.waits = 0, .is_right = true}, play);
    }
    SECTION("of which first only the middle of the rows is needed") {
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(whole);
            bench.Draw(Picture(PLACE, 240, 200, RGBA8, true));
            SurfaceParams middle = whole;
            middle.addr += middle.BytesInPixels(240 * 10 + 60);
            middle.width = 120;
            middle.height = 90;
            middle.stride = 240;
            middle.UpdateParams();
            bench.Load(middle);
            return bench.SeesRight(whole);
        };
        // One for the other rows, and comparing what is seen takes one more
        Check(NEW_WAY, 1, {.waits = 3, .is_right = true}, play);
    }
}

TEST_CASE("Readbacks: memory is used for a picture of another kind", "[.vulkan]") {
    // Rows of 960 bytes a pixel high, in pictures of 240x256 and 480x256
    const auto old = Picture(PLACE, 240, 256, RGBA8, true);
    const auto same_bytes = Picture(PLACE, 480, 256, RGB565, true);

    SECTION("with rows that are as long in bytes") {
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(old);
            return bench.SeesRight(same_bytes);
        };
        // Comparing what is seen takes one more
        Check(NEW_WAY, 1, {.waits = 2, .is_right = true}, play);
        Check(OLD_WAY, 1, {.waits = 1, .is_right = false}, play);
    }
    SECTION("and only a part of it has rows that are as long") {
        const auto other_rows = Picture(PLACE, 256, 120, RGBA8, true);
        const auto same_rows = Picture(PLACE + other_rows.size, 480, 128, RGB565, true);
        const auto swapped_same_rows = Picture(PLACE, 480, 128, RGB565, true);
        const auto swapped_other_rows =
            Picture(PLACE + swapped_same_rows.size, 256, 120, RGBA8, true);
        const bool is_swapped = GENERATE(false, true);
        CAPTURE(is_swapped);
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(is_swapped ? swapped_same_rows : other_rows);
            bench.Draw(is_swapped ? swapped_other_rows : same_rows);
            return bench.SeesRight(old);
        };
        // One for each of the two, and one to compare
        Check(NEW_WAY, 1, {.waits = 3, .is_right = true}, play);
        Check(OLD_WAY, 1, {.waits = 1, .is_right = false}, play);
    }
    SECTION("and the draw covers all of it") {
        // The price of the check: version 0.1.0 did without, but could not know that it may
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(old);
            bench.Target(same_bytes);
            bench.Draw(same_bytes);
            return true;
        };
        Check(NEW_WAY, 1, {.waits = 1, .is_right = true}, play);
        Check(OLD_WAY, 1, {.waits = 0, .is_right = true}, play);

        static_cast<void>(Fusion::Readbacks::Take(0));
        const OptionsFor way{NEW_WAY};
        Bench bench{1};
        play(bench, 0);
        const auto summary = Fusion::Readbacks::Take(1);
        CHECK(summary.causes.starts_with(
            "1.00 x color target of a draw, pixels of another size, not in 0.1.0: "
            "240x256 RGBA8 tiled for 480x256 RGB565 tiled, 240 KiB, "));
    }
    SECTION("with rows of another length") {
        // An old fault that stays: what is there is taken for something else and not loaded
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(Picture(PLACE, 256, 256, RGBA8, true));
            return bench.SeesRight(Picture(PLACE, 128, 256, RGBA8, true));
        };
        Check(NEW_WAY, 1, {.waits = 1, .is_right = false}, play);
        Check(OLD_WAY, 1, {.waits = 1, .is_right = false}, play);
    }
    SECTION("with rows of another length, after a column alone") {
        // The same fault. The old way hid it here, as it had waited for the column before
        const Play play = [&](Bench& bench, u32) {
            bench.Draw(Picture(PLACE, 256, 56, RGBA8, true));
            DrawColumn(bench, Picture(PLACE + 0x1000, 256, 56, RGB565, true), 128, 96);
            bench.Target(Picture(PLACE + 0x1C00, 240, 40, RGBA8, true));
            return true;
        };
        Check(NEW_WAY, 1, {.waits = 0, .is_right = false}, play);
        Check(OLD_WAY, 1, {.waits = 3, .is_right = true}, play);
    }
}

/// Sees a picture as one of another format with pixels of the same size. The graphics card converts
/// what it has of the picture, and the rest of the memory has to be loaded.
template <class Card>
void TestConversion(PixelFormat format, PixelFormat seen_as, u32 allowed = 0) {
    enum class Case { BothColumns, LeftColumn, RightColumn, OldStrip, LeftReplaced, LowerIsSeen };
    // How often it waits, and whether version 0.1.0 did without after a conversion. No game is
    // known that does those that wait
    const auto [play, waits, is_marked] =
        GENERATE(table<Case, u32, bool>({{Case::BothColumns, 0, false},
                                         {Case::LeftColumn, 2, true},
                                         {Case::RightColumn, 2, false},
                                         {Case::OldStrip, 2, true},
                                         {Case::LeftReplaced, 1, true},
                                         {Case::LowerIsSeen, 0, false}}));
    const u16 scale = GENERATE(as<u16>{}, 1, 3);
    const bool is_new_way = GENERATE(false, true);
    CAPTURE(VideoCore::PixelFormatAsString(format), VideoCore::PixelFormatAsString(seen_as),
            static_cast<int>(play), scale, is_new_way);

    const OptionsFor way{is_new_way ? NEW_WAY : OLD_WAY};
    BenchOn<Card> bench{scale};
    const auto picture = Picture(PLACE, 256, 128, format, true);
    const auto seen = Picture(PLACE, 256, 128, seen_as, true);
    // What was there before, with as many bytes
    bench.Draw(Picture(PLACE, 256, picture.size / 1024, RGBA8, false));
    switch (play) {
    case Case::BothColumns:
        DrawColumn(bench, picture, 0, 128);
        DrawColumn(bench, picture, 128, 128);
        break;
    case Case::LeftColumn:
        DrawColumn(bench, picture, 0, 128);
        break;
    case Case::RightColumn:
        DrawColumn(bench, picture, 128, 128);
        break;
    case Case::OldStrip:
        DrawColumn(bench, picture, 0, 112);
        DrawColumn(bench, picture, 112, 112);
        break;
    case Case::LeftReplaced: {
        bench.Draw(picture);
        const bool is_small = picture.GetFormatBpp() == 16;
        const u32 width = is_small ? 128 : 512;
        DrawColumn(bench, Picture(PLACE, width, 128, is_small ? RGBA8 : RGB565, true), 0,
                   width / 2);
        break;
    }
    case Case::LowerIsSeen:
        bench.Draw(picture);
        bench.Draw(Picture(PLACE + seen.size / 2, 256, 64, seen_as, true));
        break;
    }
    const u64 before = Count();
    static_cast<void>(Fusion::Readbacks::Take(0));
    const bool is_right = bench.SeesWrong(seen, allowed) == 0;
    // The old way takes a column whose rows have another number of pixels for something else
    CHECK(is_right == (is_new_way || play != Case::LeftReplaced));
    if (is_new_way && bench.CanConvert(format, seen_as)) {
        // Comparing what is seen takes one more
        CHECK(Count() - before == waits + 1);
        const std::string causes = Fusion::Readbacks::Take(1).causes;
        CHECK((causes.find("not in 0.1.0") != std::string::npos) == is_marked);
    }
}

/// The same for a picture in the console's size, which came from the memory, and a draw target.
template <class Card>
void TestSmallSource(PixelFormat format, PixelFormat seen_as) {
    const OptionsFor way{GENERATE(OLD_WAY, NEW_WAY)};
    BenchOn<Card> bench{3};
    const auto source = Picture(SOURCE, 256, 128, format, true);
    const auto seen = Picture(PLACE, 256, 128, seen_as, true);
    bench.Write(source.addr, source.size);
    bench.Load(source);
    bench.CopyColumn(source, Picture(PLACE, 256, 128, format, true), 0);
    const u64 before = Count();
    bench.Target(seen);
    if (bench.CanConvert(format, seen_as)) {
        CHECK(Count() == before);
    }
    CHECK(bench.SeesRight(seen));
}

/// How far a color can be off that the graphics card makes of a depth with 24 bits.
constexpr u32 DEPTH_ROUNDING = 3;

TEST_CASE("Readbacks: a picture is seen in another format on Vulkan", "[.vulkan]") {
    SECTION("RGB565 as RGB5A1") {
        TestConversion<VulkanCard>(RGB565, RGB5A1);
    }
    SECTION("RGB5A1 as RGB565") {
        TestConversion<VulkanCard>(RGB5A1, RGB565);
    }
    SECTION("D24S8 as RGBA8") {
        TestConversion<VulkanCard>(D24S8, RGBA8, DEPTH_ROUNDING);
    }
    SECTION("when it is smaller") {
        TestSmallSource<VulkanCard>(RGB565, RGB5A1);
    }
}

#ifdef ENABLE_OPENGL
TEST_CASE("Readbacks: a picture is seen in another format on OpenGL", "[.opengl]") {
    // Each on the kind of OpenGL where Mesa's driver is right when all of it is converted
    SECTION("RGBA4 as RGB5A1") {
        TestConversion<OpenGLCard<false>>(RGBA4, RGB5A1);
    }
    SECTION("D24S8 as RGBA8, on OpenGL ES") {
        TestConversion<OpenGLCard<true>>(D24S8, RGBA8, DEPTH_ROUNDING);
    }
    SECTION("when it is smaller") {
        TestSmallSource<OpenGLCard<false>>(RGBA4, RGB5A1);
    }
}
#endif

TEST_CASE("Readbacks: a fill that was drawn over is in the way of a target", "[.vulkan]") {
    // The fill reaches further than the picture, so it is never used up
    const auto picture = Picture(PLACE, 256, 256, RGBA8, true);
    const auto draw_over_fill = [&](Bench& bench, u32 refresh) {
        bench.Fill(PLACE, picture.size + 0x2000, 0x01020304 * (refresh + 1));
        bench.Draw(picture);
    };

    SECTION("that the draw covers") {
        // Like Kid Icarus: Uprising, as far as is known
        const auto target = Picture(PLACE, 240, 256, RGBA8, true);
        const Play play = [&](Bench& bench, u32 refresh) {
            draw_over_fill(bench, refresh);
            bench.Target(target);
            bench.Draw(target);
            return true;
        };
        Check(OLD_WAY, 1, {.waits = 1, .is_right = true}, play);
        Check(NEW_WAY, 1, {.waits = 1, .is_right = true}, play);
        Check(OLD_FILLS_SKIPPED, 1, {.waits = 0, .is_right = true}, play);
    }
    SECTION("that the draw does not cover") {
        // The price of skipping them. It is the same without a fill, whether they are skipped or
        // not
        const Play without_fill = [&](Bench& bench, u32 refresh) {
            bench.Draw(picture);
            bench.Target(Picture(PLACE, 240, 256, RGBA8, true));
            return true;
        };
        Check(NEW_WAY, 1, {.waits = 0, .is_right = false}, without_fill);
        Check(OLD_FILLS_SKIPPED, 1, {.waits = 0, .is_right = false}, without_fill);
        const Play play = [&](Bench& bench, u32 refresh) {
            draw_over_fill(bench, refresh);
            bench.Target(Picture(PLACE, 240, 256, RGBA8, true));
            return true;
        };
        Check(OLD_WAY, 1, {.waits = 1, .is_right = true}, play);
        Check(NEW_WAY, 1, {.waits = 1, .is_right = true}, play);
        Check(OLD_FILLS_SKIPPED, 1, {.waits = 0, .is_right = false}, play);
    }
    SECTION("of two that share memory") {
        // Like Paper Mario: Sticker Star, which fills all of it only once, at the start
        const auto upper = Picture(PLACE, 512, 400, RGBA8, true);
        const auto lower = Picture(PLACE + 0x64000, 256, 320, RGB5A1, true);
        const Play play = [&](Bench& bench, u32 refresh) {
            if (refresh == 0) {
                bench.Fill(PLACE, upper.size + 0x2000, 0x01020304);
            }
            for (const auto& target : {upper, lower}) {
                bench.Target(target);
                bench.Draw(target);
            }
            return true;
        };
        Check(OLD_WAY, 1, {.waits = 2, .is_right = true}, play);
        Check(NEW_WAY, 1, {.waits = 2, .is_right = true}, play);
        Check(OLD_FILLS_SKIPPED, 1, {.waits = 0, .is_right = true}, play);
    }
    SECTION("but not of what is read") {
        const auto check = [](const Play& play) {
            // Comparing what is seen takes one more
            Check(NEW_WAY, 1, {.waits = 2, .is_right = true}, play);
            Check(OLD_FILLS_SKIPPED, 1, {.waits = 2, .is_right = true}, play);
        };
        SECTION("a texture with rows of another length") {
            check([&](Bench& bench, u32 refresh) {
                draw_over_fill(bench, refresh);
                return bench.SeesRight(Picture(PLACE, 128, 256, RGBA8, true));
            });
        }
        SECTION("a texture that has a part of the fill too") {
            check([&](Bench& bench, u32 refresh) {
                bench.Fill(PLACE, picture.size, 0x01020304 * (refresh + 1));
                bench.Draw(Picture(PLACE, 256, 128, RGBA8, true));
                return bench.SeesRight(Picture(PLACE, 128, 512, RGBA8, true));
            });
        }
        SECTION("a texture that has a part of a second fill too") {
            check([&](Bench& bench, u32 refresh) {
                bench.Fill(PLACE, 0x20000, 0x01020304 * (refresh + 1));
                bench.Fill(PLACE + 0x20000, 0x20000, 0x11223344 * (refresh + 1));
                bench.Draw(Picture(PLACE, 256, 120, RGBA8, true));
                return bench.SeesRight(Picture(PLACE, 128, 512, RGBA8, true));
            });
        }
    }
}

TEST_CASE("Readbacks: a fill reaches the smaller levels of a texture", "[.vulkan]") {
    const auto texture = Texture(PLACE, 64, 64, GENERATE(RGBA8, RGB565), 3);
    CAPTURE(VideoCore::PixelFormatAsString(texture.pixel_format));

    const OptionsFor way{NEW_WAY};
    Bench bench{1};
    bench.Fill(PLACE, texture.size, 0x56785678);
    const u64 before = Count();
    CHECK(bench.SeesRight(texture));
    // Comparing what is seen takes one for each level
    CHECK(Count() - before == texture.levels);
}

/// A texture is cached with its levels, and the game uses their memory for something else.
template <class Card>
void TestLevels() {
    const OptionsFor way{GENERATE(OLD_WAY, NEW_WAY)};
    BenchOn<Card> bench{GENERATE(as<u16>{}, 1, 3)};
    const auto texture = Texture(PLACE, 128, 64, RGBA8, 4);
    const auto level = Picture(texture.mipmap_offsets[1], 64, 32, RGBA8, true);
    // Begins in the lower half of the largest level and ends after the smallest
    const auto across = Picture(PLACE + 0x4000, 128, 64, RGBA8, true);
    bench.Load(texture);
    const u64 before = Count();

    SECTION("a picture across two of them is seen") {
        CHECK(bench.SeesRight(across));
        // Comparing what is seen takes one
        CHECK(Count() - before == 1);
    }
    SECTION("a column is copied across two of them") {
        DrawColumn(bench, across, 0, 64);
        CHECK(Count() == before);
    }
    SECTION("a draw goes across two of them") {
        bench.Target(across);
        bench.Draw(across);
        CHECK(Count() == before);
    }
    SECTION("a draw goes to a smaller one") {
        bench.Target(level);
        bench.Draw(level);
        CHECK(Count() == before);
    }
    SECTION("one of them is copied") {
        const bool is_smaller = GENERATE(false, true);
        const auto source = is_smaller ? level : Picture(PLACE, 128, 64, RGBA8, true);
        const u32 width = GENERATE(1, 2) * source.width;
        CAPTURE(is_smaller, width);
        bench.CopyColumn(source, Picture(SOURCE, width, source.height, RGBA8, true), 0);
    }
    CHECK(bench.IsRight());
}

/// A smaller level of a texture is made of a picture in another format.
template <class Card>
void TestLevelConversion(PixelFormat format, PixelFormat seen_as, u32 allowed = 0) {
    const OptionsFor way{NEW_WAY};
    BenchOn<Card> bench{1};
    const auto texture = Texture(PLACE, 128, 128, seen_as, 2);
    bench.Draw(Picture(texture.mipmap_offsets[1], 64, 64, format, true));
    CAPTURE(VideoCore::PixelFormatAsString(format), VideoCore::PixelFormatAsString(seen_as));
    CHECK(bench.SeesWrong(texture, allowed) == 0);
}

/// What was drawn as a depth comes back with its own pixels, at any size.
template <class Card>
void TestDepth() {
    const auto [width, height] = GENERATE(table<u32, u32>({{240, 400}, {240, 320}, {256, 512}}));
    const u16 scale = GENERATE(as<u16>{}, 1, 2, 3);
    CAPTURE(width, height, scale);
    BenchOn<Card> bench{scale};
    const auto depth = Picture(PLACE, width, height, D24S8, true);
    bench.Draw(depth);
    CHECK(bench.SeesWrong(depth, DEPTH_ROUNDING) == 0);
}

TEST_CASE("Readbacks: the memory of a texture's levels is used again on Vulkan", "[.vulkan]") {
    TestLevels<VulkanCard>();
}

TEST_CASE("Readbacks: a smaller level is seen in another format on Vulkan", "[.vulkan]") {
    TestLevelConversion<VulkanCard>(RGB565, RGB5A1);
    TestLevelConversion<VulkanCard>(D24S8, RGBA8, DEPTH_ROUNDING);
}

TEST_CASE("Readbacks: a depth comes back as it is on Vulkan", "[.vulkan]") {
    TestDepth<VulkanCard>();
}

#ifdef ENABLE_OPENGL
TEST_CASE("Readbacks: the memory of a texture's levels is used again on OpenGL", "[.opengl]") {
    TestLevels<OpenGLCard<false>>();
}

TEST_CASE("Readbacks: a smaller level is seen in another format on OpenGL", "[.opengl]") {
    TestLevelConversion<OpenGLCard<false>>(RGBA4, RGB5A1);
    // Each on the kind of OpenGL where Mesa's driver is right, as above
    TestLevelConversion<OpenGLCard<true>>(D24S8, RGBA8, DEPTH_ROUNDING);
}

TEST_CASE("Readbacks: a depth comes back as it is on OpenGL", "[.opengl]") {
    TestDepth<OpenGLCard<false>>();
}
#endif

TEST_CASE("Readbacks: a fill reaches only a part of a texture", "[.vulkan]") {
    const auto texture = Texture(PLACE, 64, 64, GENERATE(RGBA8, RGB565), 3);
    const PAddr second = texture.mipmap_offsets[1];
    CAPTURE(VideoCore::PixelFormatAsString(texture.pixel_format));
    const OptionsFor way{NEW_WAY};
    u64 before = 0;

    SECTION("that ends inside of a smaller level") {
        Bench bench{1};
        bench.Fill(PLACE, second - PLACE + texture.BytesInPixels(32 * 8), 0x56785678);
        before = Count();
        CHECK(bench.SeesRight(texture));
    }
    SECTION("that is a smaller level, after a draw with anti-aliasing") {
        Settings::values.antialiasing.SetValue(Settings::AntiAliasingMethod::MSAAx4);
        Bench bench{1};
        bench.Draw(Picture(PLACE, 64, 64, texture.pixel_format, true));
        bench.Fill(second, texture.BytesInPixels(32 * 32), 0x56785678);
        before = Count();
        CHECK(bench.SeesRight(texture));
        Settings::values.antialiasing.SetValue(Settings::AntiAliasingMethod::None);
    }
    // Comparing what is seen takes one for each level
    CHECK(Count() - before == texture.levels);
}

/// Which pictures the random tests make.
enum class Mix {
    SameRows,   ///< Rows of all formats have 960 bytes. Only the memory is compared
    OtherRows,  ///< 128, 240 or 256 pixels wide. What a texture would show is compared too
    Uncovered,  ///< The same, and half of the draws leave their target as it was
    SamePixels, ///< All 256 pixels wide, in two formats that Vulkan makes of each other
};

struct Step {
    enum Kind { Draw, DrawNothing, DrawSmall, Fill, Write, Read, Load, CopyColumn };
    Kind kind;
    SurfaceParams picture;
    u32 offset = 0; ///< In bytes, for writes, reads and small pictures
    u32 size = 0;   ///< In bytes for reads, in pixels for small pictures
    u32 start = 0;  ///< The first pixel of the column in each row
    u32 width = 0;
    bool is_from_memory = false;
};

/// Pictures in one of three places, which begin at one of their first rows.
std::vector<Step> MakeSteps(u32 seed, Mix mix) {
    std::mt19937 random{seed};
    const auto below = [&](u32 end) { return static_cast<u32>(random() % end); };
    std::vector<Step> steps(mix == Mix::SameRows ? 60 : mix == Mix::SamePixels ? 30 : 10);
    for (Step& step : steps) {
        const bool is_same = mix == Mix::SameRows;
        const auto formats = mix == Mix::SamePixels ? std::array{RGB565, RGB5A1, RGB565}
                                                    : std::array{RGBA8, RGB565, RGB8};
        const PixelFormat format = formats[below(3)];
        const bool is_tiled = is_same ? below(3) == 0 : below(4) != 0;
        const u32 width = is_same                  ? 960 / (VideoCore::GetFormatBpp(format) / 8)
                          : mix == Mix::SamePixels ? 256
                                                   : std::array{240u, 256u, 128u}[below(3)];
        const u32 unit = is_tiled ? 8 : 1;
        const u32 rows = 1 + below(64 / unit);
        SurfaceParams& picture = step.picture;
        picture = Picture(PLACE + below(3) * 0x20000, width, rows * unit, format, is_tiled);
        const u32 row_bytes = picture.BytesInPixels(width) * unit;
        picture =
            Picture(picture.addr + below(4) * row_bytes, width, rows * unit, format, is_tiled);

        const u32 kind = below(10);
        const bool is_reading = kind >= 2 && kind <= 4;
        if (kind == 0 || (is_reading && mix == Mix::Uncovered)) {
            step.kind =
                mix == Mix::Uncovered && is_tiled && below(2) ? Step::DrawNothing : Step::Draw;
        } else if (kind == 1) {
            step.kind = Step::Fill;
            step.offset = random();
        } else if (kind == 2) {
            step.kind = Step::Write;
            step.offset = below(row_bytes) & ~3u;
        } else if (kind == 3) {
            step.kind = Step::Read;
            step.offset = below(row_bytes) & ~3u;
            step.size = below(2) ? 4 : 0x1000;
        } else if (kind == 4) {
            step.kind = Step::Load;
        } else if (kind == 5 && mix != Mix::SamePixels) {
            step.kind = Step::DrawSmall;
            step.size = 16 * (1 + below(4));
            step.offset = picture.BytesInPixels(16 * below(width / 32) * unit);
        } else {
            step.kind = Step::CopyColumn;
            if (rows == 1) {
                picture = Picture(picture.addr, width, 2 * unit, format, is_tiled);
            }
            step.width = 16 * (1 + below(width / 16 - 1));
            step.start = 16 * below((width - step.width) / 16 + 1);
            step.is_from_memory = below(2) == 0;
        }
    }
    return steps;
}

std::string Describe(const Step& step) {
    static constexpr std::array names{"draw", "draw nothing to",  "draw a small picture into",
                                      "fill", "write 4 bytes to", "read from",
                                      "load", "copy a column to"};
    const SurfaceParams& picture = step.picture;
    return fmt::format("{} {}x{} {} {} at {:x} to {:x}, offset {:x}, size {}, column {} to {}{}",
                       names[step.kind], picture.width, picture.height,
                       VideoCore::PixelFormatAsString(picture.pixel_format),
                       picture.is_tiled ? "tiled" : "linear", picture.addr, picture.end,
                       step.kind == Step::Fill ? 0 : step.offset, step.size, step.start,
                       step.start + step.width, step.is_from_memory ? " from memory" : "");
}

/// Returns whether what the step looks at is right.
bool PlayStep(Bench& bench, const Step& step, Mix mix) {
    const SurfaceParams& picture = step.picture;
    switch (step.kind) {
    case Step::Draw:
        if (picture.is_tiled && mix != Mix::SameRows) {
            bench.Target(picture);
        }
        bench.Draw(picture);
        return true;
    case Step::DrawNothing:
        bench.Target(picture);
        return true;
    case Step::DrawSmall:
        bench.Draw(Picture(picture.addr + step.offset, step.size, picture.is_tiled ? 8 : 1,
                           picture.pixel_format, picture.is_tiled));
        return true;
    case Step::Fill:
        bench.Fill(picture.addr, picture.size, step.offset);
        return true;
    case Step::Write:
        bench.Write(picture.addr + step.offset, 4);
        return true;
    case Step::Read:
        return bench.Read(picture.addr + step.offset, step.size);
    case Step::Load:
        if (mix != Mix::SameRows) {
            return bench.SeesRight(picture);
        }
        bench.Load(picture);
        return true;
    case Step::CopyColumn: {
        const auto source =
            Picture(SOURCE, step.width, picture.height, picture.pixel_format, picture.is_tiled);
        if (step.is_from_memory) {
            bench.Write(source.addr, source.size);
            bench.Load(source);
        } else {
            bench.Draw(source);
        }
        bench.CopyColumn(source, picture, step.start);
        return true;
    }
    }
    return false;
}

TEST_CASE("Readbacks: anything in any order", "[.vulkan]") {
    const Mix mix = GENERATE(Mix::SameRows, Mix::OtherRows, Mix::Uncovered, Mix::SamePixels);
    const char* const mix_name =
        std::array{"rows as long in bytes", "rows of other lengths", "targets not covered",
                   "pixels of the same size"}[static_cast<u32>(mix)];
    constexpr u32 RUNS = 400;
    struct Result {
        u32 wrong = 0;
        std::string first; ///< What was played in the first run that went wrong
    };
    const auto run = [&](const char* name, const Options& options) {
        const OptionsFor way{options};
        const u64 before = Count();
        Result result;
        for (u32 seed = 0; seed < RUNS; seed++) {
            const auto steps = MakeSteps(seed, mix);
            Bench bench{static_cast<u16>(seed % 2 == 0 ? 1 : 3)};
            std::string text;
            for (u32 i = 0; i < steps.size(); i++) {
                text += fmt::format("  {}. {}\n", i + 1, Describe(steps[i]));
                const bool is_last = i + 1 == steps.size();
                if (PlayStep(bench, steps[i], mix) &&
                    (!(is_last || i % 20 == 19) || bench.IsRight())) {
                    continue;
                }
                if (result.wrong++ == 0) {
                    result.first = fmt::format("{}, seed {}:\n{}", name, seed, text);
                }
                break;
            }
        }
        fmt::print("{}, {}: {} of {} runs are wrong, {} readbacks\n", mix_name, name, result.wrong,
                   RUNS, Count() - before);
        return result;
    };
    const Result old_way = run("old way", OLD_WAY);
    const Result new_way = run("new way", NEW_WAY);
    const Result old_fills_skipped = run("new way, old fills skipped", OLD_FILLS_SKIPPED);
    INFO(new_way.first);
    if (mix == Mix::SameRows || mix == Mix::SamePixels) {
        CHECK((old_way.wrong != 0) == (mix == Mix::SameRows));
        CHECK(new_way.wrong == 0);
        CHECK(old_fills_skipped.wrong == 0);
    } else {
        CHECK(new_way.wrong < old_way.wrong);
    }
}

#endif // ENABLE_VULKAN

} // Anonymous namespace
