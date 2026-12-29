// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// These tests draw with the real renderers, so they need a driver for Vulkan and OpenGL. One that
// draws on the processor will do (lavapipe and llvmpipe on Linux). They are hidden, because most
// build machines have none:
//     tests "[.driver]"
// With a folder in the environment variable FUSION3DS_PICTURES they also save what they drew.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>

#include "common/file_util.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "core/core.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/gfx/screen_look_reference.h"
#include "tests/fusion/picture_bench.h"
#include "video_core/gpu.h"
#include "video_core/renderer_base.h"

using namespace Fusion::Bench;
using Settings::values;
namespace Look = Fusion::Look;
using ShownPicture = Look::Reference::Picture;

namespace {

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

Difference Compare(const Picture& a, const Picture& b) {
    REQUIRE(a.width == b.width);
    REQUIRE(a.height == b.height);
    REQUIRE(!a.pixels.empty());
    Difference difference;
    u64 sum = 0;
    u64 far = 0;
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
            far += most > 2;
            if (most > difference.largest) {
                difference.largest = most;
                difference.x = x;
                difference.y = y;
            }
        }
    }
    const double pixels = static_cast<double>(a.width) * a.height;
    difference.average = static_cast<double>(sum) / (pixels * 3);
    difference.share = static_cast<double>(far) / pixels;
    return difference;
}

void Save(const Picture& picture, const std::string& name) {
    if (const char* const folder = std::getenv("FUSION3DS_PICTURES")) {
        CHECK(picture.Save(fmt::format("{}/{}.png", folder, name)));
    }
}

std::unique_ptr<Bench> MakeBench(Api api, bool present_thread = false) {
    std::string problem;
    auto bench = Bench::Create(api, problem, present_thread);
    if (!bench) {
        SKIP(NameOf(api) << ": " << problem);
    }
    return bench;
}

/// What players can choose about the window's picture
struct Scene {
    std::string name;
    u32 width;
    u32 height;
    std::function<void()> choose;
    bool with_cursor = false;

    /// Whether both eyes are mixed into one picture, where there are no looks
    [[nodiscard]] bool MixesEyes() const {
        return name == "anaglyph" || name.starts_with("interlaced");
    }
};

const std::vector<Scene>& Scenes() {
    using enum Settings::LayoutOption;
    using Settings::StereoRenderOption;
    static const std::vector<Scene> scenes{
        {"default", 1000, 1200, [] {}},
        {"large", 1400, 700, [] { values.layout_option = LargeScreen; }},
        {"side", 1500, 500, [] { values.layout_option = SideScreen; }},
        {"overlay", 1280, 720,
         [] {
             values.layout_option = Overlay;
             values.custom_second_layer_opacity = 70;
         }},
        {"rotated", 960, 800, [] { values.upright_screen = true; }},
        {"single", 1200, 720, [] { values.layout_option = SingleScreen; }},
        {"wide", 1280, 720,
         [] {
             values.layout_option = SingleScreen;
             values.widescreen = Settings::Widescreen::R16_9;
         }},
        {"hybrid", 1200, 700, [] { values.layout_option = HybridScreen; }},
        {"swapped", 1000, 1200, [] { values.swap_screen = true; }},
        {"background", 900, 1200,
         [] {
             values.bg_red = 0.6f;
             values.bg_green = 0.2f;
             values.bg_blue = 0.4f;
         }},
        {"nearest", 1000, 1200, [] { values.filter_mode = false; }},
        {"cursor", 1000, 1200, [] {}, true},
        {"both eyes", 1600, 960, [] { values.render_3d = StereoRenderOption::SideBySide; }},
        {"both eyes full", 1600, 960,
         [] { values.render_3d = StereoRenderOption::SideBySideFull; }},
        {"cardboard", 1600, 960, [] { values.render_3d = StereoRenderOption::CardboardVR; }},
        {"anaglyph", 1000, 1200, [] { values.render_3d = StereoRenderOption::Anaglyph; }},
        {"interlaced", 1000, 1200, [] { values.render_3d = StereoRenderOption::Interlaced; }},
        {"interlaced reversed", 1000, 1200,
         [] { values.render_3d = StereoRenderOption::ReverseInterlaced; }},
    };
    return scenes;
}

void Choose(Bench& bench, const Scene& scene) {
    bench.ResetSettings();
    scene.choose();
    bench.ApplySettings();
    bench.Resize(scene.width, scene.height);
    bench.SetCursor(scene.with_cursor, 700, 300);
}

/// The three screens as the renderer holds them, for the reference
struct Sources {
    std::array<ShownPicture, 3> screens;
};

Sources ReadSources(Bench& bench, u32 resolution) {
    const std::string look{values.screen_look.GetValue()};
    Look::Show("off");
    const bool filter = values.filter_mode.GetValue();
    const auto eye = values.mono_render_option.GetValue();
    values.filter_mode = false;
    Sources sources;
    for (u32 screen = 0; screen < 3; ++screen) {
        values.mono_render_option = static_cast<Settings::MonoRenderOption>(screen % 2);
        const Picture picture = bench.Capture(
            WholeScreen(screen == 2, (screen == 2 ? 320 : 400) * resolution, 240 * resolution));
        // In memory a screen lies on its side.
        auto& turned = sources.screens[screen];
        turned = ShownPicture{picture.height, picture.width};
        for (u32 y = 0; y < picture.height; ++y) {
            for (u32 x = 0; x < picture.width; ++x) {
                const auto color = picture.At(x, y);
                turned.At(y, x) = {color.x / 255.0f, color.y / 255.0f, color.z / 255.0f};
            }
        }
    }
    values.filter_mode = filter;
    values.mono_render_option = eye;
    Look::Show(look);
    return sources;
}

/// What the renderers have to show with a layout, worked out without them
Picture Expect(const Look::ScreenLook& look, const Sources& sources,
               const Layout::FramebufferLayout& layout) {
    std::vector<Common::Vec3f> pixels(
        static_cast<std::size_t>(layout.width) * layout.height,
        {values.bg_red.GetValue(), values.bg_green.GetValue(), values.bg_blue.GetValue()});

    const auto draw = [&](u32 screen, float left, float top, float width, float height,
                          float opacity) {
        const float along = layout.is_rotated ? width : height;
        const float down = layout.is_rotated ? height : width;
        ShownPicture shown =
            Look::Reference::Draw(look, sources.screens[screen],
                                  {Look::CellsOf(screen == 2),
                                   Common::Rectangle<f32>{0.0f, 1.0f, 1.0f, 0.0f}, along, down},
                                  values.filter_mode.GetValue());
        const u32 w = static_cast<u32>(width);
        const u32 h = static_cast<u32>(height);
        for (u32 y = 0; y < h; ++y) {
            for (u32 x = 0; x < w; ++x) {
                const u32 px = static_cast<u32>(left) + x;
                const u32 py = static_cast<u32>(top) + y;
                if (px >= layout.width || py >= layout.height) {
                    continue;
                }
                auto& pixel = pixels[static_cast<std::size_t>(py) * layout.width + px];
                const auto color = layout.is_rotated ? shown.At(x, y) : shown.At(h - 1 - y, x);
                pixel = color * opacity + pixel * (1.0f - opacity);
            }
        }
    };
    const auto draw_screen = [&](bool is_bottom, const Common::Rectangle<u32>& at, float opacity) {
        if (is_bottom ? !layout.bottom_screen_enabled : !layout.top_screen_enabled) {
            return;
        }
        const float left = static_cast<float>(at.left);
        const float top = static_cast<float>(at.top);
        const float width = static_cast<float>(at.GetWidth());
        const float height = static_cast<float>(at.GetHeight());
        const float half = static_cast<float>(layout.width / 2);
        const u32 first = is_bottom ? 2 : 0;
        const u32 second = is_bottom ? 2 : 1;
        switch (layout.render_3d_mode) {
        case Settings::StereoRenderOption::SideBySide:
            draw(first, left / 2, top, width / 2, height, opacity);
            draw(second, left / 2 + half, top, width / 2, height, opacity);
            break;
        case Settings::StereoRenderOption::SideBySideFull:
            draw(first, left, top, width, height, opacity);
            draw(second, left + half, top, width, height, opacity);
            break;
        case Settings::StereoRenderOption::CardboardVR:
            draw(first, left, top, width, height, opacity);
            draw(second,
                 half + static_cast<float>(is_bottom ? layout.cardboard.bottom_screen_right_eye
                                                     : layout.cardboard.top_screen_right_eye),
                 top, width, height, opacity);
            break;
        default:
            draw(first, left, top, width, height, opacity);
            break;
        }
    };
    const bool swapped = values.swap_screen.GetValue();
    draw_screen(swapped, swapped ? layout.bottom_screen : layout.top_screen, 1.0f);
    const float opacity = swapped ? layout.top_opacity : layout.bottom_opacity;
    draw_screen(!swapped, swapped ? layout.top_screen : layout.bottom_screen, opacity);
    if (layout.additional_screen_enabled) {
        draw_screen(layout.additional_screen_is_bottom, layout.additional_screen, opacity);
    }

    Picture picture{layout.width, layout.height, {}};
    picture.pixels.reserve(pixels.size() * 3);
    for (const auto& pixel : pixels) {
        for (const float value : {pixel.x, pixel.y, pixel.z}) {
            picture.pixels.push_back(
                static_cast<u8>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)));
        }
    }
    return picture;
}

} // Anonymous namespace

TEST_CASE("The picture bench draws the console's screens", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    values.filter_mode = false;

    for (const u32 resolution : {1, 2, 3}) {
        INFO("at " << resolution << " times the console's resolution");
        bench->ShowDrawing(resolution);
        const Picture top = bench->Capture(WholeScreen(false, 400 * resolution, 240 * resolution));
        Save(top, fmt::format("bench {} {}x", NameOf(api), resolution));
        const u32 last = resolution;
        // The marks in the corners say that nothing is turned, mirrored or cut off.
        CHECK(top.At(0, 0) == Common::Vec3<u8>{255, 0, 0});
        CHECK(top.At(top.width - last, 0) == Common::Vec3<u8>{0, 255, 0});
        CHECK(top.At(0, top.height - last) == Common::Vec3<u8>{0, 0, 255});
        CHECK(top.At(top.width - last, top.height - last) == Common::Vec3<u8>{255, 255, 0});
        // A line one pixel wide is as wide as the resolution, and its neighbors stay bright.
        CHECK(top.At(158 * resolution, 160 * resolution).x < 20);
        CHECK(top.At(159 * resolution - 1, 160 * resolution).x < 20);
        CHECK(top.At(159 * resolution, 160 * resolution).x > 235);
        CHECK(top.At(158 * resolution - 1, 160 * resolution).x > 235);
        // Turned by a quarter, the console held by its side
        const Picture upright =
            bench->Capture(WholeScreen(false, 240 * resolution, 400 * resolution, true));
        CHECK(upright.At(0, upright.height - 1) == Common::Vec3<u8>{255, 0, 0});
        CHECK(upright.At(0, 0) == Common::Vec3<u8>{0, 255, 0});
    }
}

TEST_CASE("The window shows what a screenshot does", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    bench->ShowDrawing(2);
    for (const Scene& scene : Scenes()) {
        INFO(scene.name);
        Choose(*bench, scene);
        const Picture picture = bench->Capture(bench->WindowLayout());
        Save(picture, fmt::format("off {} {}", NameOf(api), scene.name));
        CHECK(Compare(picture, bench->Window()).largest <= 1);
    }
}

TEST_CASE("Every ready look is drawn as its numbers say", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);

    for (const u32 resolution : {1, 2, 3}) {
        bench->ResetSettings();
        bench->ShowDrawing(resolution);
        const Sources sources = ReadSources(*bench, resolution);
        for (const auto& ready : Look::ReadyLooks) {
            for (const u32 height : {720, 1080, 1440}) {
                const auto layout = WholeScreen(false, height * 400 / 240, height);
                Look::Show(Look::ToText(ready.look));
                const Picture picture = bench->Capture(layout);
                const Difference difference = Compare(picture, Expect(ready.look, sources, layout));
                Save(picture,
                     fmt::format("look {} {} {}x {}", ready.id, NameOf(api), resolution, height));
                INFO(NameOf(api) << ", " << ready.id << ", " << resolution
                                 << " times the console's resolution, " << height
                                 << " lines: " << difference.Text());
                CHECK(difference.average < 0.3);
                CHECK(difference.share < 0.01);
                CHECK(difference.largest <= 16);
            }
        }
    }
}

TEST_CASE("Looks are drawn in every layout and leave nothing behind", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    bench->ShowDrawing(3);
    const Sources sources = ReadSources(*bench, 3);

    for (const Scene& scene : Scenes()) {
        INFO(scene.name);
        Choose(*bench, scene);
        const auto& layout = bench->WindowLayout();
        const Picture off = bench->Capture(layout);
        for (const char* const text : {"pattern=lcd gap=30", "pattern=crt colors=3ds"}) {
            INFO(text);
            Look::Show(text);
            const Picture picture = bench->Capture(layout);
            Save(picture, fmt::format("layout {} {} {}", scene.name, NameOf(api),
                                      std::string_view{text}.substr(8, 3)));
            CHECK(Compare(picture, bench->Window()).largest <= 1);
            if (scene.MixesEyes()) {
                CHECK(picture == off);
                continue;
            }
            CHECK(picture != off);
            if (scene.with_cursor) {
                // The cross turns the colors below it around, also those of the look. In its middle
                // it does so twice.
                bench->SetCursor(false);
                const Picture without = bench->Capture(layout);
                const u32 x = layout.bottom_screen.left + 706;
                const u32 y = layout.bottom_screen.top + 300;
                if (api == Api::Vulkan) {
                    CHECK(std::abs(picture.At(x, y).x + without.At(x, y).x - 255) <= 1);
                }
                CHECK(picture.At(x + 60, y) == without.At(x + 60, y));
                bench->SetCursor(true, 700, 300);
                continue;
            }
            const Difference difference =
                Compare(picture, Expect(Look::Parse(text), sources, layout));
            INFO(difference.Text());
            CHECK(difference.average < 0.3);
            CHECK(difference.share < 0.002);
        }
        // Off is off again, to the last bit.
        Look::Show("off");
        CHECK(bench->Capture(layout) == off);
    }
}

TEST_CASE("A pattern sits on the console's pixels at any resolution", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));

    // Only gray, so that nothing but the pattern is to be seen
    constexpr float Width = 400;
    const Common::Vec3f gray{0.6f, 0.6f, 0.6f};
    const Drawing drawing{{{{{0, 0, gray}, {Width * 2, 0, gray}, {0, 480, gray}}}}};
    constexpr u32 Cell = 5;
    for (const char* const text :
         {"pattern=lcd", "pattern=panel gap=30", "pattern=crt curve=0 mask=0"}) {
        INFO(text);
        std::vector<Picture> pictures;
        for (const u32 resolution : {1, 2, 3, 6}) {
            bench->Show(drawing, drawing, drawing, resolution);
            Look::Show(text);
            pictures.push_back(bench->Capture(WholeScreen(false, 400 * Cell, 240 * Cell)));
            const Picture& picture = pictures.back();
            CHECK(picture == pictures.front());

            // The console held by its side: the same picture, turned
            const Picture upright =
                bench->Capture(WholeScreen(false, 240 * Cell, 400 * Cell, true));
            int largest = 0;
            for (u32 y = 0; y < picture.height; ++y) {
                for (u32 x = 0; x < picture.width; ++x) {
                    const auto a = picture.At(x, y);
                    const auto b = upright.At(y, picture.width - 1 - x);
                    for (int i = 0; i < 3; ++i) {
                        largest = std::max(largest, std::abs(int{a[i]} - int{b[i]}));
                    }
                }
            }
            CHECK(largest <= 1);
        }
        // Every pixel of the console looks the same, and is darker at its lower edge than in its
        // middle: the pattern begins where the pixel does.
        const Picture& picture = pictures.front();
        int largest = 0;
        for (u32 y = Cell; y < picture.height - Cell; ++y) {
            for (u32 x = Cell; x < picture.width - Cell; ++x) {
                largest = std::max(largest,
                                   std::abs(int{picture.At(x, y).y} -
                                            int{picture.At(Cell + x % Cell, Cell + y % Cell).y}));
            }
        }
        CHECK(largest <= 1);
        CHECK(picture.At(Cell + 2, 2 * Cell - 1).y + 5 < picture.At(Cell + 2, Cell + 2).y);
    }
}

TEST_CASE("Vulkan and OpenGL draw the same looks", "[.driver]") {
    const auto draw = [](Api api) {
        const auto bench = MakeBench(api);
        std::vector<Picture> pictures;
        for (const u32 resolution : {1, 3}) {
            bench->ShowDrawing(resolution);
            for (const auto& ready : Look::ReadyLooks) {
                Look::Show(Look::ToText(ready.look));
                pictures.push_back(bench->Capture(WholeScreen(false, 1800, 1080)));
            }
        }
        return pictures;
    };
    const std::vector<Picture> vulkan = draw(Api::Vulkan);
    for (const Api api : {Api::OpenGL, Api::OpenGLES}) {
        const std::vector<Picture> other = draw(api);
        for (std::size_t i = 0; i < vulkan.size(); ++i) {
            const Difference difference = Compare(vulkan[i], other[i]);
            INFO(NameOf(api) << " " << Look::ReadyLooks[i % Look::ReadyLooks.size()].id << ": "
                             << difference.Text());
            CHECK(difference.average < 0.3);
            CHECK(difference.share < 0.002);
        }
    }
}

TEST_CASE("Saved pictures have room for the pattern", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    bench->ShowDrawing(1);
    const Sources sources = ReadSources(*bench, 1);
    for (const char* const text : {"pattern=lcd", "pattern=crt", "colors=3ds"}) {
        INFO(text);
        Look::Show(text);
        const auto layout = Layout::FrameLayoutFromResolutionScale(1);
        CHECK(layout.width == (text[0] == 'p' ? 1200 : 400));
        const Picture screenshot = bench->Capture(layout);
        const Difference difference =
            Compare(screenshot, Expect(Look::Parse(text), sources, layout));
        INFO(difference.Text());
        CHECK(difference.average < 0.3);
        CHECK(difference.share < 0.002);
        // Videos can only be recorded with OpenGL.
        if (api == Api::OpenGL) {
            CHECK(Compare(bench->Video(layout), screenshot).largest <= 1);
        }
    }
}

TEST_CASE("A paused game shows another look at once", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const bool skips_duplicates = GENERATE(false, true);
    const auto bench = MakeBench(api, true);
    INFO(NameOf(api) << (skips_duplicates ? ", without duplicate frames" : ""));
    auto& system = bench->System();
    auto& renderer = system.GPU().Renderer();
    const auto wait_for = [&](u64 count) {
        for (int i = 0; i < 2000 && bench->WindowCount() < count; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
        }
    };
    // Before the game has shown anything, there is nothing to show again.
    Look::Show("pattern=crt");
    CHECK(!renderer.Redraw());

    // The change of the resolution shows a picture, which can arrive in the window late.
    const u64 at_start = bench->WindowCount();
    bench->ShowDrawing(2);
    wait_for(at_start + 1);
    bench->Resize(1000, 1200);
    const std::array texts{"pattern=lcd", "pattern=lcd gap=40", "pattern=crt colors=3ds", "off"};
    std::vector<Picture> expected;
    for (const char* const text : texts) {
        Look::Show(text);
        const u64 before = bench->WindowCount();
        bench->Refresh();
        wait_for(before + 1);
        expected.push_back(bench->Window());
    }
    CHECK(expected[0] != expected[3]);

    // This is how the desktop program pauses: the refresh does not end. Meanwhile the thread of the
    // window goes on.
    values.use_skip_duplicate_frames = skips_duplicates;
    const u64 frame = renderer.GetCurrentFrame();
    const u64 before = bench->WindowCount();
    std::vector<Picture> paused;
    std::vector<u64> counts;
    system.frame_limiter.SetFrameAdvancing(true);
    std::jthread menu{[&] {
        const auto rest = std::chrono::milliseconds{100};
        std::this_thread::sleep_for(rest);
        counts.push_back(bench->WindowCount());
        for (const char* const text : texts) {
            Look::Show(text);
            wait_for(counts.back() + 1);
            // The same look once more is nothing new.
            Look::Show(text);
            std::this_thread::sleep_for(rest);
            counts.push_back(bench->WindowCount());
            paused.push_back(bench->Window());
        }
        system.frame_limiter.SetFrameAdvancing(false);
    }};
    bench->Refresh();
    menu.join();

    // The refresh shows its picture only if duplicates are not left out. Then each look adds one.
    const u64 shown_before = before + (skips_duplicates ? 0 : 1);
    for (std::size_t i = 0; i < counts.size(); ++i) {
        CHECK(counts[i] == shown_before + i);
    }
    REQUIRE(paused.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        INFO(texts[i]);
        CHECK(paused[i] == expected[i]);
    }
    CHECK(renderer.GetCurrentFrame() == frame + 1);

    // A picture that the game has just finished is still a new one for the next refresh.
    Core::PerfStats::game_frames_updated = true;
    Look::Show("pattern=lcd");
    CHECK(renderer.Redraw());
    CHECK(Core::PerfStats::game_frames_updated);
}

TEST_CASE("A paused game shows another look after its state was saved", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    bench->ShowDrawing(1);
    bench->Resize(1000, 1200);
    Look::Show("pattern=crt");
    bench->Refresh();
    const Picture expected = bench->Window();
    Look::Show("off");
    bench->Refresh();
    // Saving writes the screens back to the console's memory and forgets the graphics card's.
    bench->System().GPU().ClearAll(true);
    Look::Show("pattern=crt");
    CHECK(bench->System().GPU().Renderer().Redraw());
    CHECK(bench->Window() == expected);
    bench->Refresh();
    CHECK(bench->Window() == expected);
}

TEST_CASE("The first look can come while a game is paused", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const bool with_cube = GENERATE(false, true);
    const auto bench = MakeBench(api);
    INFO(NameOf(api) << (with_cube ? ", after a drawing with a cube map" : ""));
    auto& renderer = bench->System().GPU().Renderer();
    bench->Resize(1000, 1200);
    if (with_cube) {
        bench->DrawWithCube();
    }
    bench->Refresh();
    const Picture off = bench->Window();
    // Outside of a refresh the driver is as the game's last drawing left it. The other size of the
    // screen needs other small pictures.
    for (const auto widescreen : {Settings::Widescreen::Off, Settings::Widescreen::R16_9}) {
        values.widescreen = widescreen;
        for (const char* const text : {"pattern=crt", "pattern=lcd"}) {
            INFO(text);
            Look::Show(text);
            CHECK(renderer.Redraw());
            const Picture paused = bench->Window();
            CHECK(paused != off);
            bench->Refresh();
            CHECK(bench->Window() == paused);
        }
    }
    Look::Show("off");
    CHECK(renderer.Redraw());
    CHECK(bench->Window() == off);
}

TEST_CASE("Looks work on a screen that a game fills with one color", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    const auto layout = WholeScreen(false, 1200, 720);
    // Games fill with black or white. Of other colors the usual OpenGL picture swaps red and blue.
    const Common::Vec3f color{0.6f, 0.6f, 0.6f};
    const Drawing drawing{{{{{0, 0, color}, {800, 0, color}, {0, 480, color}}}}};
    bench->Show(drawing, drawing, drawing, 2);
    for (const char* const text : {"pattern=sharp", "pattern=lcd", "pattern=crt colors=3ds"}) {
        INFO(text);
        Look::Show(text);
        const Picture drawn = bench->Capture(layout);
        bench->Fill(true, true, {153, 153, 153});
        const Picture filled = bench->Capture(layout);
        const Difference difference = Compare(drawn, filled);
        INFO(difference.Text());
        CHECK(difference.largest <= 1);
        bench->Show(drawing, drawing, drawing, 2);
    }
}

TEST_CASE("Vulkan allows how a screen is filled with one color", "[.driver]") {
    // The Khronos validation layer tells, if it is there.
    values.renderer_debug = true;
    values.instant_debug_log = true;
    SCOPE_EXIT({
        values.renderer_debug = false;
        values.instant_debug_log = false;
    });
    const auto bench = MakeBench(Api::Vulkan);
    if (bench->Log().rfind("VK_LAYER_KHRONOS_validation is not available") != std::string::npos) {
        SKIP("the validation layer is not installed");
    }
    const auto layout = WholeScreen(false, 400, 240);
    bench->Capture(layout);
    const std::size_t log_before = bench->Log().size();
    for (const u8 color : {0, 255, 0}) {
        bench->Fill(true, true, {color, color, color});
        CHECK(bench->Capture(layout).At(200, 120) == Common::Vec3<u8>{color, color, color});
    }
    bench->ShowDrawing(1);
    bench->Refresh();
    const std::string log = bench->Log().substr(log_before);
    INFO(log);
    CHECK(log.find("Validation Error") == std::string::npos);
}

TEST_CASE("A look goes before a shader file of one's own", "[.driver]") {
    const Api api = GENERATE(Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    const std::string folder = FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir);
    REQUIRE(FileUtil::CreateFullPath(folder));
    REQUIRE(FileUtil::WriteStringToFile(true, folder + "only red.glsl",
                                        "void main() { SetOutput(float4(1.0, 0.0, 0.0, 1.0)); }"));
    const auto layout = WholeScreen(false, 1200, 720);

    Look::Show("pattern=lcd");
    const Picture look = bench->Capture(layout);
    Look::Show("off");
    values.pp_shader_name = "only red";
    bench->ApplySettings();
    const Picture file = bench->Capture(layout);
    CHECK(file.At(600, 360) == Common::Vec3<u8>{255, 0, 0});
    Look::Show("pattern=lcd");
    CHECK(bench->Capture(layout) == look);
    // The file is still there afterwards.
    Look::Show("off");
    CHECK(bench->Capture(layout) == file);
}

TEST_CASE("With Vulkan and V-Sync, fast forward does not wait for the monitor", "[.driver]") {
    SCOPE_EXIT({
        Settings::ResetTemporaryFrameLimit();
        values.use_vsync = values.use_vsync.GetDefault();
        values.use_display_refresh_rate_detection =
            values.use_display_refresh_rate_detection.GetDefault();
    });
    // A virtual monitor may say 0 Hz. Below 60 Hz nothing waits for the monitor.
    values.use_display_refresh_rate_detection = false;
    const auto bench = MakeBench(Api::Vulkan);
    const auto waits_with = [&](bool vsync, double speed) {
        values.use_vsync = vsync;
        Settings::is_temporary_frame_limit = true; // The bench has no limit otherwise
        Settings::temporary_frame_limit = speed;
        bench->Refresh();
        const auto [times, waits] = bench->TimesMade();
        // The window's images are made once for a change, and not again
        for (int i = 0; i < 3; ++i) {
            bench->Refresh();
        }
        CHECK(bench->TimesMade().first == times);
        return waits;
    };
    CHECK(waits_with(true, 100));
    CHECK_FALSE(waits_with(true, 200));
    CHECK(waits_with(true, 100));
    // No limit at all
    CHECK_FALSE(waits_with(true, 0));
    // Slower than normal
    CHECK(waits_with(true, 50));
    const u32 times = bench->TimesMade().first;
    CHECK(waits_with(true, 100));
    CHECK(bench->TimesMade().first == times);
    CHECK_FALSE(waits_with(false, 100));
}

TEST_CASE("With Vulkan, fast forward does not wait for the window's images", "[.driver]") {
    using namespace std::chrono;
    SCOPE_EXIT({ Settings::ResetTemporaryFrameLimit(); });
    const auto bench = MakeBench(Api::Vulkan, true);
    // Shows a look and gives back the picture that arrives in the window
    const auto show = [&](const char* text) {
        Look::Show(text);
        const u64 before = bench->WindowCount();
        bench->Refresh();
        for (int i = 0; i < 2000 && bench->WindowCount() == before; ++i) {
            std::this_thread::sleep_for(milliseconds{5});
        }
        return bench->Window();
    };
    bench->Resize(500, 600);
    show("off");
    const Picture last = show("colors=3ds");
    CHECK(show("off") != last);

    static constexpr u64 Refreshes = 40;
    static constexpr milliseconds TimeForImage{100};
    bench->SetTimeForImage(TimeForImage);
    Settings::is_temporary_frame_limit = true;
    const auto play = [&](double speed) {
        Settings::temporary_frame_limit = speed;
        const u64 before = bench->WindowCount();
        const auto start = steady_clock::now();
        for (u64 i = 1; i < Refreshes; ++i) {
            bench->Refresh();
        }
        Look::Show("colors=3ds");
        bench->Refresh();
        const auto time = steady_clock::now() - start;
        std::this_thread::sleep_for(5 * TimeForImage);
        // The newest picture arrives, also if others were left out
        CHECK(bench->Window() == last);
        Look::Show("off");
        return std::pair{bench->WindowCount() - before, time};
    };
    const auto [shown, time] = play(0);
    CHECK(shown >= 2);
    CHECK(shown < Refreshes / 2);
    CHECK(time < Refreshes / 2 * TimeForImage);
    // At normal speed each picture is shown
    CHECK(play(100).first == Refreshes);
}

TEST_CASE("The time that the graphics card takes for the window is measured", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    bench->Resize(1000, 1200);
    const auto measure = [&](const char* text) {
        Look::Show(text);
        // Reading the window makes OpenGL wait for the card. Without that it would fall behind, and
        // most of the times would be left out or belong to the look before.
        const auto refresh = [&] {
            for (int i = 0; i < 20; ++i) {
                bench->Refresh();
                bench->Window();
            }
        };
        refresh();
        const u32 count = Core::PerfStats::presents_timed;
        const u64 time = Core::PerfStats::present_time_ns;
        refresh();
        const u32 counted = Core::PerfStats::presents_timed - count;
        // A time is left out when the card is too far behind.
        CHECK(counted > 0);
        CHECK(counted <= 20);
        return static_cast<double>(Core::PerfStats::present_time_ns - time) / 1e6 / counted;
    };
    // A card with little to do is many times slower than it can be, and speeds up at any moment. So
    // the two take turns, and one odd comparison does not count.
    std::array<double, 3> ratios{};
    for (double& ratio : ratios) {
        const double off = measure("off");
        const double crt = measure("pattern=crt");
        UNSCOPED_INFO("ms for a picture: " << off << " without a look, " << crt << " with the CRT");
        CHECK(off > 0);
        CHECK(crt < 10'000);
        ratio = crt / off;
    }
    std::ranges::sort(ratios);
    // The CRT is the most work for a card, and for a processor that does a card's work too.
    CHECK(ratios[1] > 1);

    // The log has a line about it every ten seconds.
    Look::Show("off");
    const std::size_t log_before = bench->Log().size();
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds{11}) {
        bench->Refresh();
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    const std::string log = bench->Log().substr(log_before);
    INFO(log);
    CHECK(log.find("window drawn in ") != std::string::npos);
}

TEST_CASE("A look that the driver cannot draw stays off", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    INFO(NameOf(api));
    const auto layout = WholeScreen(false, 1200, 720);
    const Picture off = bench->Capture(layout);
    CHECK(!Look::DriverFailed());
    bench->RefusePrograms(true);
    Look::Show("pattern=lcd");
    CHECK(bench->Capture(layout) == off);
    CHECK(bench->Capture(layout) == off);
    CHECK(Look::DriverFailed());
    bench->RefusePrograms(false);
    Look::Show("pattern=crt");
    CHECK(bench->Capture(layout) == off);
    CHECK(Look::DriverFailed());
}
