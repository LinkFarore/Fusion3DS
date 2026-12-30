// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>
#include "common/polyfill_thread.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/emu_window.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/screens/small_screen.h"
#include "tests/fusion/picture_bench.h"
#include "tests/fusion/picture_compare.h"
#include "video_core/gpu.h"
#include "video_core/renderer_base.h"

using namespace Fusion::Bench;
using Settings::values;

namespace {

/// The color that a mark has at its middle, unless a later one covers that
void CheckMarks(const Picture& window, const Layout::FramebufferLayout& layout) {
    const auto& marks = layout.marks;
    REQUIRE(marks.count > 0);
    for (u32 i = 0; i < marks.count; ++i) {
        const auto& [rect, color] = marks.marks[i];
        const u32 x = (rect.left + rect.right) / 2;
        const u32 y = (rect.top + rect.bottom) / 2;
        u32 expected = color;
        for (u32 later = i + 1; later < marks.count; ++later) {
            const auto& over = marks.marks[later];
            if (x >= over.rect.left && x < over.rect.right && y >= over.rect.top &&
                y < over.rect.bottom) {
                expected = over.color;
            }
        }
        const auto at = window.At(x, y);
        INFO("mark " << i << " at " << x << " " << y);
        CHECK(std::abs(at.x - static_cast<int>(expected >> 16)) <= 1);
        CHECK(std::abs(at.y - static_cast<int>((expected >> 8) & 0xFF)) <= 1);
        CHECK(std::abs(at.z - static_cast<int>(expected & 0xFF)) <= 1);
    }
}

} // Anonymous namespace

TEST_CASE("The small screen and its handles are drawn", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const std::string look = GENERATE("off", "pattern=lcd");
    const auto bench = MakeBench(api);
    INFO(NameOf(api) << ", " << look);
    bench->ResetSettings();
    bench->ShowDrawing(2);
    auto& window = bench->EmuWindow();
    values.layout_option = Settings::LayoutOption::Overlay;
    values.bg_red = 0.25f;

    for (const bool is_swapped : {false, true}) {
        for (const bool is_upright : {false, true}) {
            for (const char* const place :
                 {"usual", "x=5000 y=3000 size=5000", "x=5000 y=3000 size=5000 opacity=60",
                  "beside=left size=3000"}) {
                INFO(place << (is_swapped ? ", swapped" : "") << (is_upright ? ", upright" : ""));
                values.swap_screen = is_swapped;
                values.upright_screen = is_upright;
                values.small_screen_place = std::string{place};
                window.ShowSmallScreenHandles(false);
                bench->ApplySettings();
                Fusion::Look::Show(look);
                is_upright ? bench->Resize(720, 1280) : bench->Resize(1280, 720);
                bench->Refresh();
                const Picture without = bench->Window();
                const auto layout = bench->WindowLayout();
                CHECK(layout.marks.count == 0);
                CHECK(Compare(bench->Capture(layout), without).largest <= 1);

                window.ShowSmallScreenHandles(true);
                const auto with_marks = bench->WindowLayout();
                CHECK(with_marks.top_screen == layout.top_screen);
                CHECK(with_marks.bottom_screen == layout.bottom_screen);
                bench->Refresh();
                const Picture with = bench->Window();
                Save(with, fmt::format("small screen {} {} {}{}{}", NameOf(api), look, place,
                                       is_swapped ? " swapped" : "", is_upright ? " upright" : ""));
                CheckMarks(with, with_marks);
                // Nothing else changes
                u32 changed = 0;
                for (u32 y = 0; y < with.height; ++y) {
                    for (u32 x = 0; x < with.width; ++x) {
                        bool is_in = false;
                        for (const auto& [rect, color] : with_marks.marks) {
                            is_in |= x >= rect.left && x < rect.right && y >= rect.top &&
                                     y < rect.bottom;
                        }
                        changed += !is_in && with.At(x, y) != without.At(x, y);
                    }
                }
                CHECK(changed == 0);
                // And they are gone again
                window.ShowSmallScreenHandles(false);
                bench->Refresh();
                CHECK(bench->Window() == without);
            }
        }
    }
    Fusion::Look::Show("off");
}

TEST_CASE("The small screen can be dragged while the game is paused", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const bool skips_duplicates = GENERATE(false, true);
    const auto bench = MakeBench(api, true);
    INFO(NameOf(api) << (skips_duplicates ? ", without duplicate frames" : ""));
    bench->ResetSettings();
    values.layout_option = Settings::LayoutOption::Overlay;
    values.use_skip_duplicate_frames = skips_duplicates;
    const auto wait_for = [&](u64 count) {
        for (int i = 0; i < 2000 && bench->WindowCount() < count; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
        }
    };
    const u64 at_start = bench->WindowCount();
    bench->ShowDrawing(1);
    wait_for(at_start + 1);
    bench->Resize(1280, 720);
    bench->Refresh();
    std::this_thread::sleep_for(std::chrono::milliseconds{100});

    auto& window = bench->EmuWindow();
    auto& limiter = bench->System().frame_limiter;
    std::vector<u64> counts;
    std::vector<Picture> pictures;
    std::vector<Layout::FramebufferLayout> layouts;
    limiter.SetFrameAdvancing(true);
    std::jthread player{[&] {
        const auto step = [&](auto&& change) {
            const u64 before = bench->WindowCount();
            change();
            wait_for(before + 1);
            std::this_thread::sleep_for(std::chrono::milliseconds{100});
            counts.push_back(bench->WindowCount() - before);
            pictures.push_back(bench->Window());
            layouts.push_back(window.GetFramebufferLayout());
        };
        std::this_thread::sleep_for(std::chrono::milliseconds{100});
        const auto small = window.GetFramebufferLayout().bottom_screen;
        const s32 x = static_cast<s32>(small.left) + 40;
        const s32 y = static_cast<s32>(small.top) - 5;
        step([&] { window.ShowSmallScreenHandles(true); });
        window.HoldSmallScreen(x, y);
        step([&] { window.DragSmallScreen(x - 300, y - 200); });
        step([&] { window.DragSmallScreen(1279, y - 200); });
        step([&] {
            if (const auto place = window.ReleaseSmallScreen()) {
                values.small_screen_place = Fusion::SmallScreen::ToText(*place);
            }
            window.UpdateCurrentFramebufferLayout(1280, 720);
        });
        limiter.SetFrameAdvancing(false);
    }};
    bench->Refresh();
    player.join();

    REQUIRE(pictures.size() == 4);
    for (std::size_t i = 0; i < pictures.size(); ++i) {
        INFO("step " << i);
        CHECK(counts[i] == 1);
        CheckMarks(pictures[i], layouts[i]);
    }
    CHECK(layouts[3].top_screen.right == layouts[3].bottom_screen.left);
    CHECK(window.GetFramebufferLayout().bottom_screen.right > 1270);
}

TEST_CASE("The whole lower screen is drawn large over the picture", "[.driver]") {
    const Api api = GENERATE(Api::Vulkan, Api::OpenGL, Api::OpenGLES);
    const std::string look = GENERATE("off", "pattern=lcd");
    const auto bench = MakeBench(api);
    INFO(NameOf(api) << ", " << look);
    bench->ResetSettings();
    bench->ShowDrawing(2);
    auto& window = bench->EmuWindow();

    using Option = Settings::LayoutOption;
    for (const Option option :
         {Option::Overlay, Option::SingleScreen, Option::HybridScreen, Option::LargeScreen}) {
        for (const bool is_swapped : {false, true}) {
            for (const bool is_upright : {false, true}) {
                INFO("layout " << static_cast<int>(option) << (is_swapped ? ", swapped" : "")
                               << (is_upright ? ", upright" : ""));
                values.layout_option = option;
                values.swap_screen = is_swapped;
                values.upright_screen = is_upright;
                values.small_screen_place = std::string{"x=5000 y=3000 size=5000 opacity=60"};
                bench->ApplySettings();
                Fusion::Look::Show(look);
                is_upright ? bench->Resize(720, 1280) : bench->Resize(1280, 720);
                bench->Refresh();
                const Picture without = bench->Window();
                const auto before = bench->WindowLayout();

                window.ShowLowerScreenLarge(true);
                const auto layout = bench->WindowLayout();
                bench->Refresh();
                const Picture with = bench->Window();
                Save(with, fmt::format("large lower screen {} {} {}{}{}", NameOf(api), look,
                                       static_cast<int>(option), is_swapped ? " swapped" : "",
                                       is_upright ? " upright" : ""));
                CHECK(Compare(bench->Capture(layout), with).largest <= 1);
                if (!layout.bottom_screen_is_last) { // It is as large already
                    CHECK(is_swapped);
                    CHECK(with == without);
                    window.ShowLowerScreenLarge(false);
                    continue;
                }

                // Nothing covers it or shines through: it is as if it were alone there
                auto alone = layout;
                alone.top_screen_enabled = false;
                const Picture only = bench->Capture(alone);
                int largest = 0;
                const auto& large = layout.bottom_screen;
                for (u32 y = large.top; y < large.bottom; ++y) {
                    for (u32 x = large.left; x < large.right; ++x) {
                        const auto difference = with.At(x, y) - only.At(x, y);
                        largest = std::max({largest, std::abs(static_cast<int>(difference.x)),
                                            std::abs(static_cast<int>(difference.y)),
                                            std::abs(static_cast<int>(difference.z))});
                    }
                }
                CHECK(largest <= 1);

                window.ShowLowerScreenLarge(false);
                CHECK(bench->WindowLayout().bottom_screen == before.bottom_screen);
                bench->Refresh();
                CHECK(bench->Window() == without);
            }
        }
    }
    Fusion::Look::Show("off");
}
