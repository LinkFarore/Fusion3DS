// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cmath>
#include <cstdlib>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>
#include "common/settings.h"
#include "core/frontend/emu_window.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/screens/pieces.h"
#include "tests/fusion/picture_bench.h"
#include "tests/fusion/picture_compare.h"

using namespace Fusion::Bench;
using Settings::values;
using Stereo = Settings::StereoRenderOption;

namespace {

/// The largest difference between a piece in the picture and the same part of the whole screen
int AwayFromScreen(const Picture& picture, const Picture& screen,
                   const Layout::PieceDrawing& drawing) {
    const s32 left = static_cast<s32>(std::lround(drawing.screen.left));
    const s32 top = static_cast<s32>(std::lround(drawing.screen.top));
    int largest = 0;
    for (u32 y = drawing.clip.top; y < drawing.clip.bottom; ++y) {
        for (u32 x = drawing.clip.left; x < drawing.clip.right; ++x) {
            const auto a = picture.At(x, y);
            const auto b = screen.At(static_cast<u32>(static_cast<s32>(x) - left),
                                     static_cast<u32>(static_cast<s32>(y) - top));
            largest = std::max({largest, std::abs(int{a.x} - int{b.x}),
                                std::abs(int{a.y} - int{b.y}), std::abs(int{a.z} - int{b.z})});
        }
    }
    return largest;
}

} // Anonymous namespace

TEST_CASE("A piece looks like its part of the screen", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const std::string look = GENERATE("off", "pattern=lcd", "pattern=crt colors=3ds");
    const auto bench = MakeBench(api);
    INFO(NameOf(api) << ", " << look);
    bench->ResetSettings();
    bench->ShowDrawing(2);
    values.layout_option = Settings::LayoutOption::Overlay;
    values.bg_blue = 0.5f;
    Fusion::Pieces::ShowPage(0);
    // At these sizes and places, the whole screen begins at a full pixel of the window.
    constexpr const char* Pieces =
        "page=A small=hidden | lower=52:12:128:168 at=bottom-right x=0 y=0 size=5000 | "
        "lower=160:212:160:28 at=bottom-left of=window x=0 y=0 size=10000 | "
        "upper=172:16:50:30 at=top-left x=2000 y=1000 size=20000";

    for (const Stereo stereo :
         {Stereo::Off, Stereo::SideBySide, Stereo::SideBySideFull, Stereo::CardboardVR}) {
        for (const bool is_upright : {false, true}) {
            if (stereo == Stereo::CardboardVR && is_upright) {
                continue; // Nobody puts a phone into the glasses that way.
            }
            INFO("3D mode " << static_cast<int>(stereo) << (is_upright ? ", upright" : ""));
            values.render_3d = stereo;
            values.upright_screen = is_upright;
            values.screen_pieces = std::string{Pieces};
            bench->ApplySettings();
            Fusion::Look::Show(look);
            const u32 pictures = stereo == Stereo::SideBySideFull ? 2 : 1;
            is_upright ? bench->Resize(720 * pictures, 1280) : bench->Resize(1280 * pictures, 720);
            bench->Refresh();
            const Picture window = bench->Window();
            const auto layout = bench->WindowLayout();
            REQUIRE(layout.pieces.count == 3);
            CHECK(!layout.bottom_screen_enabled);
            Save(window, fmt::format("pieces {} {} {}{}", NameOf(api), look,
                                     static_cast<int>(stereo), is_upright ? " upright" : ""));
            CHECK(Compare(bench->Capture(layout), window).largest <= 1);

            auto without = layout;
            without.pieces = {};
            const Picture plain = bench->Capture(without);
            for (const auto& piece : layout.pieces) {
                if (stereo == Stereo::CardboardVR) {
                    break; // The player chooses the size, so the pixels never fit.
                }
                const auto drawings = Layout::DrawingsOf(layout, piece);
                for (u32 i = 0; i < drawings.count; ++i) {
                    const auto& drawing = drawings.drawings[i];
                    // The whole screen, as large as the piece has it, alone in a window
                    auto whole = layout;
                    whole.pieces = {};
                    whole.render_3d_mode = Stereo::Off;
                    whole.width =
                        static_cast<u32>(std::lround(drawing.screen.right - drawing.screen.left));
                    whole.height =
                        static_cast<u32>(std::lround(drawing.screen.bottom - drawing.screen.top));
                    whole.top_screen = whole.bottom_screen = {0, 0, whole.width, whole.height};
                    whole.top_screen_enabled = piece.is_upper;
                    whole.bottom_screen_enabled = !piece.is_upper;
                    values.mono_render_option = piece.is_upper && drawing.is_right_eye
                                                    ? Settings::MonoRenderOption::RightEye
                                                    : Settings::MonoRenderOption::LeftEye;
                    const Picture screen = bench->Capture(whole);
                    values.mono_render_option = Settings::MonoRenderOption::LeftEye;
                    INFO("upper: " << piece.is_upper << ", eye " << i << ", screen "
                                   << drawing.screen.left << " " << drawing.screen.top << " "
                                   << drawing.screen.right << " " << drawing.screen.bottom);
                    CHECK(AwayFromScreen(window, screen, drawing) <= 2);
                }
            }
            // Nothing beside the pieces changes
            u32 changed = 0;
            for (u32 y = 0; y < window.height; ++y) {
                for (u32 x = 0; x < window.width; ++x) {
                    bool is_in = false;
                    for (const auto& piece : layout.pieces) {
                        const auto drawings = Layout::DrawingsOf(layout, piece);
                        for (u32 i = 0; i < drawings.count; ++i) {
                            const auto& clip = drawings.drawings[i].clip;
                            is_in |= x >= clip.left && x < clip.right && y >= clip.top &&
                                     y < clip.bottom;
                        }
                    }
                    changed += !is_in && window.At(x, y) != plain.At(x, y);
                }
            }
            CHECK(changed == 0);
        }
    }
    Fusion::Look::Show("off");
}

TEST_CASE("Pieces can be seen through, or not at all", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const std::string look = GENERATE("off", "pattern=lcd");
    const bool is_swapped = GENERATE(false, true);
    const auto bench = MakeBench(api);
    INFO(NameOf(api) << ", " << look << (is_swapped ? ", swapped" : ""));
    bench->ResetSettings();
    values.layout_option = Settings::LayoutOption::Overlay;
    values.swap_screen = is_swapped;
    Fusion::Pieces::ShowPage(0);
    const auto with_opacity = [&](int opacity) {
        values.screen_pieces =
            fmt::format("page=A small=hidden big={} | {}=100:100:50:50 at=middle opacity={}",
                        is_swapped ? "lower" : "upper", is_swapped ? "upper" : "lower", opacity);
        bench->ApplySettings();
        Fusion::Look::Show(look);
        bench->Resize(1280, 720);
        bench->Refresh();
        return bench->Window();
    };
    bench->ShowDrawing(1);
    const Picture zero = with_opacity(0);
    const Picture full = with_opacity(100);
    const Picture some = with_opacity(40);
    const auto layout = bench->WindowLayout();
    REQUIRE(layout.pieces.count == 1);
    const auto rect = layout.pieces.pieces[0].rect;
    int largest = 0;
    u32 changed = 0;
    for (u32 y = rect.top; y < rect.bottom; ++y) {
        for (u32 x = rect.left; x < rect.right; ++x) {
            changed += zero.At(x, y) != full.At(x, y);
            for (int i = 0; i < 3; ++i) {
                const float expected = 0.6f * zero.At(x, y)[i] + 0.4f * full.At(x, y)[i];
                largest = std::max(largest, std::abs(static_cast<int>(std::lround(expected)) -
                                                     static_cast<int>(some.At(x, y)[i])));
            }
        }
    }
    CHECK(changed > 1000);
    CHECK(largest <= 2);
    Fusion::Look::Show("off");
}

TEST_CASE("Pieces are drawn in the mixed 3D modes and with sharp pixels", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const auto bench = MakeBench(api);
    bench->ResetSettings();
    bench->ShowDrawing(1);
    values.layout_option = Settings::LayoutOption::Overlay;
    values.screen_pieces = std::string{"page=A small=hidden | lower=54:12:128:168 at=bottom-right "
                                       "| upper=100:60:80:60 at=top-left"};
    Fusion::Pieces::ShowPage(0);
    for (const bool is_smooth : {true, false}) {
        for (const Stereo stereo : {Stereo::Off, Stereo::Anaglyph, Stereo::Interlaced}) {
            INFO(NameOf(api) << ", 3D mode " << static_cast<int>(stereo)
                             << (is_smooth ? "" : ", sharp"));
            values.filter_mode = is_smooth;
            values.render_3d = stereo;
            bench->ApplySettings();
            bench->Resize(1280, 720);
            const auto layout = bench->WindowLayout();
            const Picture window = bench->Capture(layout);
            Save(window, fmt::format("pieces mixed {} {}{}", NameOf(api), static_cast<int>(stereo),
                                     is_smooth ? "" : " sharp"));
            for (const auto& piece : layout.pieces) {
                // The same mode, but the whole screen
                auto whole = layout;
                whole.pieces = {};
                const auto drawing = Layout::DrawingsOf(layout, piece).drawings[0];
                const u32 width =
                    static_cast<u32>(std::lround(piece.screen.right - piece.screen.left));
                const u32 height =
                    static_cast<u32>(std::lround(piece.screen.bottom - piece.screen.top));
                // The modes with lines need the same lines of the window.
                const u32 down = static_cast<u32>(std::lround(piece.screen.top + 720.0f)) % 2;
                whole.width = width;
                whole.height = height + down;
                whole.top_screen = whole.bottom_screen = {0, down, width, height + down};
                whole.top_screen_enabled = piece.is_upper;
                whole.bottom_screen_enabled = !piece.is_upper;
                const Picture screen = bench->Capture(whole);
                auto moved = drawing;
                moved.screen.top -= static_cast<float>(down);
                CHECK(AwayFromScreen(window, screen, moved) <= 2);
            }
        }
    }
}

TEST_CASE("The workshop gets both screens without the look, also while paused", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    INFO(NameOf(api));
    const auto bench = MakeBench(api);
    bench->ResetSettings();
    bench->ShowDrawing(2);
    bench->ApplySettings();
    bench->Resize(1280, 720);
    Fusion::Look::Show("off");
    bench->Refresh();
    Layout::FramebufferLayout both{};
    both.width = 1200;
    both.height = 1440;
    both.top_screen_enabled = both.bottom_screen_enabled = true;
    both.top_screen = {0, 0, 1200, 720};
    both.bottom_screen = {0, 720, 960, 1440};
    both.render_3d_mode = Stereo::Off;
    const Picture expected = bench->Capture(both);
    REQUIRE(expected.width == 1200);

    Fusion::Look::Show("pattern=crt colors=3ds");
    bench->Refresh();
    const Picture window = bench->Window();
    CHECK(Compare(bench->Capture(both, true), expected).largest > 20); // With the look
    both.is_plain = true;
    const Picture plain = bench->Capture(both, true);
    REQUIRE(plain.width == 1200);
    Save(plain, fmt::format("workshop {}", NameOf(api)));
    CHECK(Compare(plain, expected).largest <= 1);
    CHECK(Compare(bench->Capture(both), expected).largest <= 1);
    // The window keeps its look
    CHECK(Compare(bench->Window(), window).largest <= 1);
    Fusion::Look::Show("off");
}
