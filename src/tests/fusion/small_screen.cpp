// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cmath>
#include <string>
#include <tuple>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>
#include "common/settings.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/framebuffer_layout.h"
#include "core/frontend/input.h"
#include "fusion/screens/small_screen.h"

using namespace Fusion::SmallScreen;
using Kind = Place::Kind;

namespace {

constexpr Space Wide{1920, 1080, 400, 240, 320, 240};

Place Free(float x, float y, float size) {
    return {.kind = Kind::Free, .x = x, .y = y, .size = size};
}

s32 Away(u32 a, u32 b) {
    return std::abs(static_cast<s32>(a) - static_cast<s32>(b));
}

bool IsSame(const Rect& a, const Rect& b, s32 most = 1) {
    return Away(a.left, b.left) <= most && Away(a.top, b.top) <= most &&
           Away(a.right, b.right) <= most && Away(a.bottom, b.bottom) <= most;
}

std::string Text(const Rect& rect) {
    return fmt::format("{} {} {} {}", rect.left, rect.top, rect.right, rect.bottom);
}

bool IsInside(const Rect& rect, const Space& space) {
    return rect.left < rect.right && rect.top < rect.bottom && rect.right <= space.width &&
           rect.bottom <= space.height;
}

/// Settings of the layout, which are again as they were at the end
class KeptLayout {
public:
    KeptLayout() {
        auto& v = Settings::values;
        v.layout_option = Settings::LayoutOption::Overlay;
        v.swap_screen = false;
        v.upright_screen = false;
        v.hide_overlay = false;
        v.small_screen_place = std::string{"usual"};
        v.small_screen_position = Settings::SmallScreenPosition::BottomRight;
        v.large_screen_proportion = 4.0f;
        v.render_3d = Settings::StereoRenderOption::Off;
        v.graphics_api = Settings::GraphicsAPI::Vulkan;
        v.use_integer_scaling = false;
    }
    ~KeptLayout() {
        auto& v = Settings::values;
        v.layout_option = layout_option;
        v.swap_screen = swap_screen;
        v.upright_screen = upright_screen;
        v.hide_overlay = hide_overlay;
        v.small_screen_place = place;
        v.small_screen_position = position;
        v.large_screen_proportion = proportion;
        v.render_3d = render_3d;
        v.graphics_api = graphics_api;
        v.use_integer_scaling = use_integer_scaling;
    }

private:
    const Settings::LayoutOption layout_option = Settings::values.layout_option.GetValue();
    const bool swap_screen = Settings::values.swap_screen.GetValue();
    const bool upright_screen = Settings::values.upright_screen.GetValue();
    const bool hide_overlay = Settings::values.hide_overlay.GetValue();
    const std::string place = Settings::values.small_screen_place.GetValue();
    const Settings::SmallScreenPosition position =
        Settings::values.small_screen_position.GetValue();
    const float proportion = Settings::values.large_screen_proportion.GetValue();
    const Settings::StereoRenderOption render_3d = Settings::values.render_3d.GetValue();
    const Settings::GraphicsAPI graphics_api = Settings::values.graphics_api.GetValue();
    const bool use_integer_scaling = Settings::values.use_integer_scaling.GetValue();
};

class Window : public Frontend::EmuWindow {
public:
    void PollEvents() override {}
};

} // Anonymous namespace

TEST_CASE("The place of the small screen as text", "[fusion]") {
    for (const char* const text : {"usual", "usual opacity=60", "x=9850 y=9700 size=4000",
                                   "x=0 y=10000 size=1500 opacity=20", "beside=left size=2600",
                                   "beside=right size=5000 opacity=80"}) {
        INFO(text);
        const auto place = Parse(text);
        REQUIRE(place);
        CHECK(ToText(*place) == text);
        CHECK(Parse(ToText(*place)) == place);
    }
    CHECK(Parse("usual") == Place{});
    // Other orders, unknown words, limits
    CHECK(ToText(*Parse(" size=99999 new=3  y=-5 x=20000 ")) == "x=10000 y=0 size=9500");
    CHECK(ToText(*Parse("beside=right size=1")) == "beside=right size=1200");
    CHECK(ToText(*Parse("beside=right")) == "beside=right size=2600");
    CHECK(ToText(*Parse("x=1 y=2 opacity=0")) == "x=1 y=2 size=4000 opacity=20");
    // Not a place
    for (const char* const text : {"", " ", "off", "x=5", "x=5 size=3000", "beside=top",
                                   "x= y=", "x=1a y=2b", "x=99999999999999999999 y=1"}) {
        INFO(text);
        CHECK(!Parse(text));
    }
}

TEST_CASE("The small screen on top of the picture", "[fusion]") {
    const auto [big, small] = Arrange(Wide, Free(1.0f, 1.0f, 0.4f));
    CHECK(big == Rect{60, 0, 1860, 1080});
    CHECK(small == Rect{1344, 648, 1920, 1080});
    CHECK(Arrange(Wide, Free(0.0f, 0.5f, 0.4f)).small == Rect{0, 324, 576, 756});

    // Windows of every shape, also tiny ones
    for (const auto& [width, height] : {std::pair{1920u, 1080u},
                                        {2400u, 1080u},
                                        {1080u, 1920u},
                                        {400u, 240u},
                                        {1u, 1u},
                                        {5000u, 3u},
                                        {1279u, 777u}}) {
        Space space = Wide;
        space.width = width;
        space.height = height;
        for (const bool is_swapped : {false, true}) {
            if (is_swapped) {
                std::swap(space.big_width, space.small_width);
            }
            for (const float x : {0.0f, 0.3f, 1.0f}) {
                for (const float size : {0.15f, 0.5f, 0.95f}) {
                    INFO(width << " x " << height << ", at " << x << ", size " << size);
                    const Place place = Free(x, 1.0f - x, size);
                    const auto screens = Arrange(space, place);
                    CHECK(IsInside(screens.big, space));
                    CHECK(IsInside(screens.small, space));
                    if (height >= 240) {
                        // It stays there if the place is written down and read again
                        auto read = Parse(ToText(PlaceOf(space, screens.small)));
                        REQUIRE(read);
                        const auto again = Arrange(space, *read).small;
                        if (width >= height) { // Else the width limits it
                            CHECK(IsSame(again, screens.small));
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("The small screen beside the picture", "[fusion]") {
    for (const auto& [width, height] :
         {std::pair{1920u, 1080u}, {2400u, 1080u}, {1080u, 1920u}, {400u, 240u}, {1279u, 777u}}) {
        Space space = Wide;
        space.width = width;
        space.height = height;
        for (const float size : {0.12f, 0.2f, 0.26f, 0.5f}) {
            INFO(width << " x " << height << ", size " << size);
            const auto left = Arrange(space, {.kind = Kind::Left, .size = size});
            const auto right = Arrange(space, {.kind = Kind::Right, .size = size});
            for (const auto& screens : {left, right}) {
                CHECK(IsInside(screens.big, space));
                CHECK(IsInside(screens.small, space));
                // In the middle together, and in their shapes
                const u32 from = std::min(screens.big.left, screens.small.left);
                const u32 to = std::max(screens.big.right, screens.small.right);
                CHECK(Away(from, width - to) <= 2);
                CHECK(std::abs(screens.big.GetHeight() * 400.0f / 240 - screens.big.GetWidth()) <
                      2);
                CHECK(std::abs(screens.small.GetHeight() * 320.0f / 240 -
                               screens.small.GetWidth()) < 2);
            }
            CHECK(left.small.right == left.big.left);
            CHECK(right.big.right == right.small.left);
        }
    }
    // A wide window has room for it, so the picture stays as large as it was
    const Space phone{2400, 1080, 400, 240, 320, 240};
    CHECK(Arrange(phone, Beside(phone, Kind::Right)).big.GetHeight() >= 1064);
    const Space widest{3440, 1080, 400, 240, 320, 240};
    CHECK(Arrange(widest, Beside(widest, Kind::Right)).big.GetHeight() == 1080);

    // The picture of a screenshot has both in full size
    for (const float size : {0.12f, 0.26f, 0.5f}) {
        Space screenshot{0, 480, 800, 480, 320, 240, true};
        const Place place{.kind = Kind::Right, .size = size};
        screenshot.width = WidthBeside(screenshot, place);
        const auto screens = Arrange(screenshot, place);
        CHECK(screens.big.GetWidth() == 800);
        CHECK(screens.big.GetHeight() == 480);
        CHECK(screenshot.width - 800 - screens.small.GetWidth() <= 2);
    }
}

TEST_CASE("The handles of the small screen", "[fusion]") {
    const Place place = Free(0.5f, 0.5f, 0.4f);
    const Rect small = Arrange(Wide, place).small;
    const Handles handles = HandlesOf(Wide, place, small, 1.0f);
    const s32 left = static_cast<s32>(small.left);
    const s32 right = static_cast<s32>(small.right);
    const s32 top = static_cast<s32>(small.top);
    const s32 bottom = static_cast<s32>(small.bottom);
    CHECK(handles.At(left + 100, top - 5, 1.0f) == Grip::Move);
    CHECK(handles.At(left - 3, top - 3, 1.0f) == Grip::TopLeft);
    CHECK(handles.At(right + 8, top - 8, 1.0f) == Grip::TopRight);
    CHECK(handles.At(left - 8, bottom + 8, 1.0f) == Grip::BottomLeft);
    CHECK(handles.At(right + 3, bottom + 3, 1.0f) == Grip::BottomRight);
    // The touch screen stays free, apart from a few pixels in its corners
    CHECK(handles.At(left + 6, top + 6, 1.0f) == Grip::None);
    CHECK(handles.At(left + 200, top, 1.0f) == Grip::None);
    CHECK(handles.At(left - 3, top + 200, 1.0f) == Grip::None);

    // They show near it, but not while the player is on the touch screen
    for (const bool is_shown : {false, true}) {
        CHECK(IsNear(handles, small, left - 20, top + 50, 1.0f, true, is_shown));
        CHECK(IsNear(handles, small, left + 50, top - 40, 1.0f, true, is_shown));
        CHECK(!IsNear(handles, small, left - 60, top + 50, 1.0f, true, is_shown));
        CHECK(!IsNear(handles, small, left + 50, top + 50, 1.0f, true, is_shown));
        CHECK(IsNear(handles, small, left + 50, top + 50, 1.0f, false, is_shown));
        CHECK(IsNear(handles, small, left + 1, top + 1, 1.0f, true, is_shown) == is_shown);
    }

    // Without room above it, the bar is below, and else inside
    const Place high = Free(0.5f, 0.0f, 0.4f);
    const Rect high_small = Arrange(Wide, high).small;
    CHECK(HandlesOf(Wide, high, high_small, 1.0f).bar.top == high_small.bottom);
    const Rect full{100, 0, 1540, 1080};
    CHECK(HandlesOf(Wide, high, full, 1.0f).bar.top == 0);

    const Place beside = Beside(Wide, Kind::Right);
    const Rect beside_small = Arrange(Wide, beside).small;
    CHECK(HandlesOf(Wide, beside, beside_small, 1.0f)
              .At(static_cast<s32>(beside_small.left), 540, 1.0f) == Grip::Edge);

    // Everything that is drawn is in the window, also in tiny ones
    for (const auto& [width, height] : {std::pair{1920u, 1080u}, {400u, 240u}, {3u, 2u}}) {
        Space space = Wide;
        space.width = width;
        space.height = height;
        for (const Place& at : {Free(0, 0, 0.95f), Free(1, 1, 0.15f), Beside(space, Kind::Left)}) {
            for (const float scale : {1.0f, 2.5f}) {
                const auto marks = MarksOf(space, at, Arrange(space, at).small, Kind::Right, scale);
                CHECK(marks.count > 0);
                CHECK(marks.count < marks.marks.size());
                for (const Mark& mark : marks) {
                    CHECK(IsInside(mark.rect, space));
                }
            }
        }
    }
}

TEST_CASE("Dragging the small screen", "[fusion]") {
    const Place place = Free(0.5f, 0.5f, 0.4f);
    const Rect small = Arrange(Wide, place).small; // 576 x 432 at 672, 324
    REQUIRE(small == Rect{672, 324, 1248, 756});
    const auto drag = [&](Grip grip) { return Drag{Wide, place, small, grip, 700, 320, 1.0f}; };
    const auto rect = [](const Place& at) { return Arrange(Wide, at).small; };

    SECTION("A click moves nothing") {
        Drag click = drag(Grip::Move);
        CHECK(click.To(702, 318) == place);
        CHECK(!click.HasMoved());
        CHECK(click.End() == place);
    }
    SECTION("Moving") {
        Drag move = drag(Grip::Move);
        CHECK(IsSame(rect(move.To(500, 220)), {472, 224, 1048, 656}));
        CHECK(move.HasMoved());
        // It is still a move if it comes back
        CHECK(IsSame(rect(move.To(700, 320)), small));
        CHECK(move.HasMoved());
        // It never leaves the window, and near an edge of the picture it snaps to the usual margin
        CHECK(IsSame(rect(move.To(1800, 5000)), {1344, 648, 1920, 1080}));
        CHECK(IsSame(rect(move.To(700, 320 + 300)), {672, 621, 1248, 1053}));
        CHECK(IsSame(rect(move.To(118, 320)), {87, 324, 663, 756}));
        CHECK(!move.Side());
        CHECK(IsSame(rect(move.End()), {87, 324, 663, 756}));
    }
    SECTION("Beside the picture") {
        Drag move = drag(Grip::Move);
        move.To(1919, 500);
        CHECK(move.Side() == Kind::Right);
        CHECK(move.End() == Beside(Wide, Kind::Right));
        move.To(-300, 500);
        CHECK(move.Side() == Kind::Left);
        CHECK(move.End().kind == Kind::Left);
        // Back from the edge
        move.To(700, 500);
        CHECK(!move.Side());
        CHECK(move.End().kind == Kind::Free);
    }
    SECTION("From beside the picture") {
        Place beside{.kind = Kind::Right, .size = 0.3f, .opacity = 60};
        const Rect at = rect(beside);
        const s32 x = static_cast<s32>(at.left) + 50;
        const s32 y = static_cast<s32>(at.top) - 5;
        Drag move{Wide, beside, at, Grip::Move, x, y, 1.0f};
        const Place moved = move.To(x - 300, y);
        CHECK(moved.kind == Kind::Free);
        CHECK(moved.opacity == 60);
        CHECK(IsSame(rect(moved), {at.left - 300, at.top, at.right - 300, at.bottom}, 2));
        // The other side keeps its size
        move.To(0, y);
        CHECK(move.End() == Place{.kind = Kind::Left, .size = 0.3f, .opacity = 60});

        Drag edge{Wide, beside, at, Grip::Edge, static_cast<s32>(at.left), 540, 1.0f};
        CHECK(std::abs(edge.To(1440, 540).size - 0.25f) < 0.001f);
        CHECK(edge.To(10, 540).size == 0.5f);
        CHECK(edge.To(1919, 540).size == 0.12f);
        CHECK(edge.End().kind == Kind::Right);
    }
    SECTION("Its size") {
        for (const Grip grip :
             {Grip::TopLeft, Grip::TopRight, Grip::BottomLeft, Grip::BottomRight}) {
            const bool left = grip == Grip::TopLeft || grip == Grip::BottomLeft;
            const bool top = grip == Grip::TopLeft || grip == Grip::TopRight;
            for (const s32 change : {-160, 80, 100000, -100000}) {
                INFO(static_cast<int>(grip) << ", " << change);
                Drag size = drag(grip);
                const Rect now =
                    rect(size.To(700 + (left ? -change : change), 320 + (top ? -change : change)));
                // The opposite corner stays, and the shape too
                CHECK(Away(left ? now.right : now.left, left ? small.right : small.left) <= 1);
                CHECK(Away(top ? now.bottom : now.top, top ? small.bottom : small.top) <= 1);
                CHECK(std::abs(now.GetHeight() * 4.0f / 3 - now.GetWidth()) < 2);
                CHECK((change > 0) == (now.GetWidth() > small.GetWidth()));
                CHECK(now.GetHeight() >= 161);
            }
        }
    }
}

TEST_CASE("Overlay layouts with a place", "[fusion]") {
    const KeptLayout kept;
    using Position = Settings::SmallScreenPosition;
    const auto layout = [](bool swapped, bool upright, const Place& place, bool hidden = false) {
        return Layout::OverlayLayout(1920, 1080, swapped, upright, 4.0f, Position::BottomRight,
                                     hidden, place);
    };
    // The usual place is the one of before
    CHECK(layout(false, false, {}).bottom_screen == Rect{1533, 783, 1893, 1053});
    CHECK(layout(false, false, {}).bottom_opacity == 1.0f);

    const Place place{.kind = Kind::Free, .x = 0.25f, .y = 0.5f, .size = 0.5f, .opacity = 50};
    const auto free = layout(false, false, place);
    CHECK(free.bottom_screen ==
          Arrange(Layout::OverlaySpace(1920, 1080, false, false), place).small);
    CHECK(free.bottom_opacity == 0.5f);
    CHECK(free.top_opacity == 1.0f);
    const auto swapped = layout(true, false, place);
    CHECK(swapped.top_opacity == 0.5f);
    CHECK(swapped.bottom_opacity == 1.0f);
    CHECK(swapped.top_screen.GetHeight() == 540);

    // Beside the picture nothing shines through, and hidden the picture is large again
    const Place beside{.kind = Kind::Left, .size = 0.3f, .opacity = 50};
    CHECK(layout(false, false, beside).bottom_opacity == 1.0f);
    CHECK(layout(false, false, beside, true).top_screen == Rect{60, 0, 1860, 1080});
    CHECK(!layout(false, false, beside, true).bottom_screen_enabled);

    // Held by its side
    const auto upright = layout(false, true, place);
    const auto space = Layout::OverlaySpace(1920, 1080, false, true);
    CHECK(space.width == 1080);
    CHECK(upright.width == 1920);
    CHECK(upright.bottom_screen ==
          Layout::TurnedToUpright(Arrange(space, place).small, upright.height));

    // Screenshots
    Settings::values.small_screen_place = std::string{"beside=right size=2600"};
    const auto screenshot = Layout::FrameLayoutFromResolutionScale(2, false, false, true);
    CHECK(screenshot.top_screen == Rect{0, 0, 800, 480});
    CHECK(screenshot.width == screenshot.bottom_screen.right);
    CHECK(screenshot.marks.count == 0);
}

TEST_CASE("The window lets the player drag the small screen", "[fusion]") {
    const KeptLayout kept;
    const bool is_upright = GENERATE(false, true);
    const bool is_swapped = GENERATE(false, true);
    Settings::values.upright_screen = is_upright;
    Settings::values.swap_screen = is_swapped;
    INFO((is_upright ? "upright " : "") << (is_swapped ? "swapped" : ""));

    Window window;
    window.UpdateCurrentFramebufferLayout(1920, 1080);
    const auto small = [&] {
        const auto layout = window.GetFramebufferLayout();
        return is_swapped ? layout.top_screen : layout.bottom_screen;
    };
    const Rect before = small();
    window.TakeLayoutChange();

    // The bar is above the screen as the player sees it: held by its side, that is on the left
    const s32 x = static_cast<s32>(is_upright ? before.left - 5 : before.left + 100);
    const s32 y = static_cast<s32>(is_upright ? before.top + 100 : before.top - 5);
    CHECK(window.SmallScreenGripAt(x, y) == Grip::None);
    CHECK(!window.HoldSmallScreen(x, y));
    REQUIRE(window.IsNearSmallScreen(x, y));
    CHECK(!window.IsNearSmallScreen(960, 100));
    window.ShowSmallScreenHandles(true);
    CHECK(window.TakeLayoutChange());
    CHECK(!window.TakeLayoutChange());
    CHECK(small() == before);
    REQUIRE(window.GetFramebufferLayout().marks.count > 0);
    // The bar is drawn where it can be taken
    bool is_drawn = false;
    for (const Mark& mark : window.GetFramebufferLayout().marks) {
        is_drawn |= x >= static_cast<s32>(mark.rect.left) &&
                    x < static_cast<s32>(mark.rect.right) && y >= static_cast<s32>(mark.rect.top) &&
                    y < static_cast<s32>(mark.rect.bottom);
    }
    CHECK(is_drawn);

    // A finger can also take the screen itself, but nothing beside it
    const s32 middle_x = static_cast<s32>(before.left + before.right) / 2;
    const s32 middle_y = static_cast<s32>(before.top + before.bottom) / 2;
    CHECK(!window.HoldSmallScreen(middle_x, middle_y));
    CHECK(!window.HoldSmallScreen(960, 100, true));
    REQUIRE(window.HoldSmallScreen(middle_x, middle_y, true));
    window.DropSmallScreen();
    CHECK(small() == before);

    CHECK(window.SmallScreenGripAt(x, y) == Grip::Move);
    REQUIRE(window.HoldSmallScreen(x, y));
    // Its usual place is at the bottom right of the console, which is at the top right here
    const s32 down = is_upright ? 160 : -120; // 120 would snap to the middle
    window.DragSmallScreen(x - 200, y + down);
    const Rect moved{before.left - 200, before.top + down, before.right - 200,
                     before.bottom + down};
    INFO("wanted " << Text(moved) << ", got " << Text(small()));
    CHECK(IsSame(small(), moved, 2));
    CHECK(window.TakeLayoutChange());
    // A window that is updated meanwhile leaves it in the player's hand
    window.UpdateCurrentFramebufferLayout(1920, 1080);
    CHECK(IsSame(small(), moved, 2));

    SECTION("It stays where it is let go") {
        const auto place = window.ReleaseSmallScreen();
        REQUIRE(place);
        Settings::values.small_screen_place = ToText(*place);
        window.UpdateCurrentFramebufferLayout(1920, 1080);
        CHECK(IsSame(small(), moved, 2));
        window.ShowSmallScreenHandles(false);
        CHECK(window.GetFramebufferLayout().marks.count == 0);
        // The game's touch screen is there now
        const auto at = window.GetFramebufferLayout().bottom_screen;
        CHECK(window.TouchPressed(at.left + 3, at.top + 3) ==
              window.GetFramebufferLayout().IsWithinTouchscreen(at.left + 3, at.top + 3));
        window.TouchReleased();
    }
    SECTION("It goes back if it is dropped") {
        window.DropSmallScreen();
        CHECK(small() == before);
        CHECK(!window.ReleaseSmallScreen());
    }
    SECTION("A key hides it meanwhile") {
        Settings::values.hide_overlay = true;
        window.DragSmallScreen(x, y);
        CHECK(!window.HoldsSmallScreen());
        CHECK(!window.CanMoveSmallScreen());
        CHECK(window.GetFramebufferLayout().marks.count == 0);
    }
    SECTION("Not in other layouts, and not with both eyes side by side") {
        window.DropSmallScreen();
        Settings::values.render_3d = Settings::StereoRenderOption::SideBySide;
        CHECK(!window.CanMoveSmallScreen());
        Settings::values.render_3d = Settings::StereoRenderOption::Off;
        CHECK(window.CanMoveSmallScreen());
        Settings::values.layout_option = Settings::LayoutOption::LargeScreen;
        CHECK(!window.CanMoveSmallScreen());
        CHECK(!window.IsNearSmallScreen(x, y));
    }
}

TEST_CASE("The whole lower screen large over the picture", "[fusion]") {
    const KeptLayout kept;
    // 90 % of the window, as far as its shape allows
    const auto plain = Layout::LargeFrameLayout(1920, 1080, false, false, 4.0f,
                                                Settings::SmallScreenPosition::BottomRight);
    const auto large = Layout::WithLargeBottomScreen(plain);
    CHECK(large.top_screen == plain.top_screen);
    CHECK(large.GetScalingRatio() == plain.GetScalingRatio());
    CHECK(large.bottom_screen == Rect{312, 54, 1608, 1026});
    CHECK(large.bottom_screen_is_last);
    CHECK(large.top_opacity < 1.0f);
    // A narrow window, where 90 % of the height would be wider than the window
    const auto narrow =
        Layout::WithLargeBottomScreen(Layout::DefaultFrameLayout(400, 480, false, false));
    CHECK(narrow.bottom_screen == Rect{20, 105, 380, 375});
    // Held by its side
    const auto upright =
        Layout::WithLargeBottomScreen(Layout::DefaultFrameLayout(1080, 1920, false, true));
    CHECK(upright.bottom_screen == Rect{54, 312, 1026, 1608});
    // The small copy of the Hybrid layout would lie on top of it
    CHECK(!Layout::WithLargeBottomScreen(Layout::HybridScreenLayout(1920, 1080, false, false))
               .additional_screen_enabled);
    // It is there as well where the layout has none
    CHECK(Layout::WithLargeBottomScreen(Layout::SingleFrameLayout(1920, 1080, false, false))
              .bottom_screen_enabled);
    // Already as large
    const auto swapped = Layout::SingleFrameLayout(1920, 1080, true, false);
    const auto same = Layout::WithLargeBottomScreen(swapped);
    CHECK(same.bottom_screen == swapped.bottom_screen);
    CHECK(!same.bottom_screen_is_last);
}

TEST_CASE("The window shows the whole lower screen large", "[fusion]") {
    const KeptLayout kept;
    const bool is_hidden = GENERATE(false, true);
    Settings::values.hide_overlay = is_hidden;
    Window window;
    window.UpdateCurrentFramebufferLayout(1920, 1080);
    const auto touch = Input::CreateDevice<Input::TouchDevice>("engine:emu_window");
    const auto is_touched = [&] {
        touch->GetStatus(); // A short touch is seen once, also if it is over already
        return std::get<2>(touch->GetStatus());
    };
    const auto before = window.GetFramebufferLayout();
    window.ShowSmallScreenHandles(true);
    window.TakeLayoutChange();

    window.ShowLowerScreenLarge(true);
    CHECK(window.TakeLayoutChange());
    const auto large = window.GetFramebufferLayout();
    CHECK(large.bottom_screen == Rect{312, 54, 1608, 1026});
    CHECK(large.top_screen == before.top_screen);
    CHECK(large.marks.count == 0);
    CHECK(!window.CanMoveSmallScreen());
    // The middle of the screen is the middle of the touch screen
    REQUIRE(window.TouchPressed(960, 540));
    const auto [x, y, pressed] = touch->GetStatus();
    CHECK(pressed);
    CHECK(std::abs(x - 0.5f) < 0.001f);
    CHECK(std::abs(y - 0.5f) < 0.001f);
    CHECK(!window.TouchPressed(300, 540));
    // It stays in another window size
    window.UpdateCurrentFramebufferLayout(1280, 720);
    CHECK(window.GetFramebufferLayout().bottom_screen == Rect{208, 36, 1072, 684});
    window.UpdateCurrentFramebufferLayout(1920, 1080);

    // No touch stays when it goes, and moving on with the button down makes none
    CHECK(is_touched());
    window.ShowLowerScreenLarge(false);
    CHECK(!is_touched());
    window.TouchMoved(960, 540);
    CHECK(!is_touched());
    const auto after = window.GetFramebufferLayout();
    CHECK(after.bottom_screen == before.bottom_screen);
    CHECK(after.bottom_screen_enabled == !is_hidden);
    CHECK(after.top_opacity == before.top_opacity);
    CHECK(!after.bottom_screen_is_last);

    if (!is_hidden) {
        // One on the small screen ends when it comes
        const auto at = after.bottom_screen;
        REQUIRE(window.TouchPressed(at.left + 9, at.top + 9));
        CHECK(is_touched());
        window.ShowLowerScreenLarge(true);
        CHECK(!is_touched());
        window.ShowLowerScreenLarge(false);
        // And so does moving the small screen
        const s32 bar_x = static_cast<s32>(at.left) + 100;
        const s32 bar_y = static_cast<s32>(at.top) - 5;
        window.ShowSmallScreenHandles(true);
        REQUIRE(window.HoldSmallScreen(bar_x, bar_y));
        window.DragSmallScreen(bar_x - 300, bar_y - 200);
        window.ShowLowerScreenLarge(true);
        CHECK(!window.HoldsSmallScreen());
        window.ShowLowerScreenLarge(false);
        CHECK(window.GetFramebufferLayout().bottom_screen == at);
    }

    // The lower screen has a window of its own
    Settings::values.layout_option = Settings::LayoutOption::SeparateWindows;
    window.UpdateCurrentFramebufferLayout(1920, 1080);
    window.ShowLowerScreenLarge(true);
    CHECK(!window.GetFramebufferLayout().bottom_screen_is_last);
}
