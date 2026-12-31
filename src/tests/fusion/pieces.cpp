// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cmath>
#include <random>
#include <string>
#include <tuple>
#include <INIReader.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>
#include "common/settings.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/framebuffer_layout.h"
#include "core/frontend/input.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/ready_pieces.h"

using namespace Fusion::Pieces;
using Settings::values;
using Stereo = Settings::StereoRenderOption;

namespace {

constexpr const char* Example =
    "page=Map small=hidden | lower=54:13:128:168 at=bottom-right x=-400 y=-400 size=8000 "
    "opacity=90 | lower=160:212:159:28 at=bottom-left of=window x=0 y=0 size=10000 | "
    "upper=172:17:50:30 at=top x=0 y=1200 size=15000 | page=Large_map big=lower | "
    "lower=0:0:320:240 at=middle x=0 y=0 size=5000 taps=off";

class Window : public Frontend::EmuWindow {
public:
    void PollEvents() override {}
};

/// Settings of the layout, which are again as they were at the end
class KeptLayout {
public:
    KeptLayout() {
        values.layout_option = Settings::LayoutOption::Overlay;
        values.swap_screen = false;
        values.upright_screen = false;
        values.hide_overlay = false;
        values.small_screen_place = std::string{"usual"};
        values.render_3d = Stereo::Off;
        values.graphics_api = Settings::GraphicsAPI::Vulkan;
        ShowPage(0);
    }
    ~KeptLayout() {
        const auto& [option, swap, upright, hide, place, pieces, render_3d, api] = kept;
        values.layout_option = option;
        values.swap_screen = swap;
        values.upright_screen = upright;
        values.hide_overlay = hide;
        values.small_screen_place = place;
        values.screen_pieces = pieces;
        values.render_3d = render_3d;
        values.graphics_api = api;
        ShowPage(0);
    }

private:
    const std::tuple<Settings::LayoutOption, bool, bool, bool, std::string, std::string, Stereo,
                     Settings::GraphicsAPI>
        kept{values.layout_option.GetValue(),      values.swap_screen.GetValue(),
             values.upright_screen.GetValue(),     values.hide_overlay.GetValue(),
             values.small_screen_place.GetValue(), values.screen_pieces.GetValue(),
             values.render_3d.GetValue(),          values.graphics_api.GetValue()};
};

/// The pixel of the window where a point of the lower screen is drawn for that eye. The point is
/// in the console's pixels.
std::pair<float, float> PixelOf(const Layout::FramebufferLayout& layout, const Shown& piece,
                                u32 eye, float x, float y) {
    const auto screen = Layout::DrawingsOf(layout, piece).drawings[eye].screen;
    float along = x / 320.0f;
    float down = y / 240.0f;
    if (!layout.is_rotated) {
        std::tie(along, down) = std::pair{down, 1.0f - along};
    }
    return {screen.left + along * (screen.right - screen.left),
            screen.top + down * (screen.bottom - screen.top)};
}

} // Anonymous namespace

TEST_CASE("The pieces of a screen as text", "[fusion]") {
    const auto pages = Parse(Example);
    REQUIRE(pages);
    CHECK(ToText(*pages) == Example);
    CHECK(Parse(ToText(*pages)) == pages);
    REQUIRE(pages->size() == 2);
    const Page& map = pages->front();
    CHECK(map.name == "Map");
    CHECK(map.hides_small_screen);
    CHECK(!map.is_lower_big);
    REQUIRE(map.pieces.size() == 3);
    CHECK(map.pieces[0].from == Rect{54, 13, 182, 181});
    CHECK(map.pieces[1].is_in_window);
    CHECK(map.pieces[2].is_upper);
    CHECK(!map.pieces[2].takes_taps);
    CHECK((*pages)[1].name == "Large map");
    CHECK((*pages)[1].is_lower_big);
    CHECK(!(*pages)[1].pieces[0].takes_taps);

    CHECK(Parse("none") == Pages{});
    CHECK(ToText({}) == "none");
    for (const char* const text : {"", " ", "usual", "page=A", "lower=1:2:3", "lower=1:2:3:4:5",
                                   "lower=", "lower=a:b:c:d", "|||", "x=1 y=2"}) {
        INFO(text);
        CHECK(!Parse(text));
    }
    // Without a page, other orders, unknown words, limits
    CHECK(ToText(*Parse(" size=9999999 new=3 y=-5 lower=300:-4:50:999 glow=5 at=nowhere")) ==
          "page= | lower=300:0:20:240 at=top-left x=0 y=-5 size=60000");
    CHECK(ToText(*Parse("lower=1:1:5:5 | upper=390:0:50:5 opacity=-3 taps=on")) ==
          "page= | lower=1:1:5:5 at=top-left x=0 y=0 size=10000 | "
          "upper=390:0:10:5 at=top-left x=0 y=0 size=10000 opacity=0");
    // Too many
    std::string many;
    for (int page = 0; page < 20; ++page) {
        many += "page=P | ";
        for (int piece = 0; piece < 30; ++piece) {
            many += "lower=1:1:5:5 | ";
        }
    }
    const auto cut = Parse(many);
    REQUIRE(cut);
    CHECK(cut->size() == MostPages);
    for (const Page& page : *cut) {
        CHECK(page.pieces.size() == MostPieces);
    }
    // Signs that a file with settings could take for something else
    CHECK(Parse("page=a;\"b#,\\c_d | lower=1:1:5:5")->front().name == "abc d");
    // A name that would end in the middle of a letter
    const auto named = Parse("page=" + std::string(39, 'a') + "\xC3\xA9 | lower=1:1:5:5");
    REQUIRE(named);
    CHECK(named->front().name == std::string(39, 'a'));
}

TEST_CASE("Damaged texts of pieces do no harm", "[fusion]") {
    std::mt19937 random{7};
    const std::string good = Example;
    const std::string signs = "0123456789-:=| abz\n\xC3\xFF";
    const Space space{.window = {0, 0, 1920, 1080}, .picture = {60, 0, 1860, 1080}};
    for (int i = 0; i < 100'000; ++i) {
        std::string text = good;
        for (u32 changes = 1 + random() % 12; changes > 0; --changes) {
            const std::size_t at = random() % text.size();
            switch (random() % 3) {
            case 0:
                text[at] = signs[random() % signs.size()];
                break;
            case 1:
                text.erase(at, 1 + random() % 9);
                break;
            default:
                text.insert(at, 1, signs[random() % signs.size()]);
                break;
            }
            if (text.empty()) {
                text = "|";
            }
        }
        const auto pages = Parse(text);
        if (!pages) {
            continue;
        }
        bool is_good = Parse(ToText(*pages)) == pages;
        for (const Page& page : *pages) {
            for (const Piece& piece : page.pieces) {
                is_good &= piece.from.left < piece.from.right &&
                           piece.from.top < piece.from.bottom && piece.from.bottom <= 240 &&
                           piece.from.right <= (piece.is_upper ? 400u : 320u);
                const auto rect = Arrange(space, piece).rect;
                is_good &= rect.left < rect.right && rect.top < rect.bottom && rect.right <= 1920 &&
                           rect.bottom <= 1080;
            }
        }
        if (!is_good) {
            FAIL(text);
        }
    }
}

TEST_CASE("Where a piece lies", "[fusion]") {
    const Space space{.window = {0, 0, 1920, 1080}, .picture = {60, 0, 1860, 1080}};
    Piece piece{.from = {40, 20, 80, 40}};
    CHECK(Arrange(space, piece).rect == Rect{60, 0, 240, 90}); // 4.5 pixels for each
    const auto screen = Arrange(space, piece).screen;
    CHECK(screen == Common::Rectangle<float>{60 - 180, -90, 60 - 180 + 1440, -90 + 1080});
    piece.is_in_window = true;
    CHECK(Arrange(space, piece).rect == Rect{0, 0, 180, 90});
    piece.corner = Corner::BottomRight;
    piece.x = -1000;
    piece.y = -200;
    CHECK(Arrange(space, piece).rect == Rect{1920 - 180 - 45, 1080 - 90 - 9, 1920 - 45, 1071});
    piece.x = piece.y = 0;
    piece.corner = Corner::Middle;
    piece.size = 20000;
    CHECK(Arrange(space, piece).rect == Rect{780, 450, 1140, 630});
    // It stays in the window
    piece.x = 100'000;
    piece.y = -100'000;
    CHECK(Arrange(space, piece).rect == Rect{1560, 0, 1920, 180});
    piece.from = {0, 0, 320, 240};
    piece.size = 60000;
    CHECK(Arrange(space, piece).rect == Rect{480, 0, 1920, 1080});
    // In a wide picture the upper screen has more pixels, but the same share of them is the piece
    const Space wide{
        .window = {0, 0, 1920, 1080}, .picture = {0, 0, 1920, 1080}, .upper_width = 427};
    const Piece upper{.from = {100, 0, 200, 100}, .is_upper = true, .corner = Corner::Top};
    CHECK(Arrange(wide, upper).rect == Rect{720, 0, 1200, 450});
}

TEST_CASE("A piece that is dragged keeps its place", "[fusion]") {
    const Space space{.window = {0, 0, 1920, 1080}, .picture = {60, 0, 1860, 1080}};
    std::mt19937 random{5};
    u32 wrong = 0;
    for (int i = 0; i < 20'000; ++i) {
        const u32 width = 1 + random() % 320;
        const u32 height = 1 + random() % 240;
        Piece piece{.from = {0, 0, width, height}};
        const float scale = 0.45f + static_cast<float>(random() % 100) / 25.0f;
        const u32 w = std::max(1u, static_cast<u32>(std::lround(width * scale)));
        const u32 h = std::max(1u, static_cast<u32>(std::lround(height * scale)));
        if (w > 1920 || h > 1080) {
            continue;
        }
        const u32 left = random() % (1920 - w + 1);
        const u32 top = random() % (1080 - h + 1);
        const Rect rect{left, top, left + w, top + h};
        piece = Placed(space, piece, rect);
        const Rect got = Arrange(space, piece).rect;
        const auto away = [](u32 a, u32 b) {
            return std::abs(static_cast<s32>(a) - static_cast<s32>(b));
        };
        // A very low piece can have another width, as its shape stays
        const s32 most = 1 + static_cast<s32>(width / height);
        wrong += away(got.left, left) > most || away(got.top, top) > 1 ||
                 away(got.right, left + w) > most || away(got.bottom, top + h) > 1;
        // Nothing gets lost in the text
        const Pages pages{{.name = "A", .pieces = {piece}}};
        wrong += Parse(ToText(pages)) != pages;
    }
    CHECK(wrong == 0);

    // What it holds on to
    const Piece piece{.from = {0, 0, 40, 20}};
    const Piece corner = Placed(space, piece, {1660, 990, 1840, 1080});
    CHECK(corner.corner == Corner::BottomRight);
    CHECK(!corner.is_in_window);
    CHECK(corner.size == 10000);
    CHECK(corner.y == 0);
    const Piece beside = Placed(space, piece, {0, 500, 180, 590});
    CHECK(beside.is_in_window);
    CHECK(beside.corner == Corner::Left);
    CHECK(Placed(space, piece, {870, 0, 1050, 90}).corner == Corner::Top);
}

TEST_CASE("A piece snaps to what is near", "[fusion]") {
    const Space space{.window = {0, 0, 1920, 1080}, .picture = {60, 0, 1860, 1080}};
    CHECK(Snapped(space, {65, 300, 165, 400}, {}, 10) == Rect{60, 300, 160, 400});
    CHECK(Snapped(space, {1755, 985, 1855, 1085 - 9}, {}, 10) == Rect{1760, 989, 1860, 1080});
    CHECK(Snapped(space, {75, 16, 175, 116}, {}, 10) == Rect{78, 18, 178, 118}); // The gap
    CHECK(Snapped(space, {913, 494, 1013, 594}, {}, 10) == Rect{910, 490, 1010, 590});
    CHECK(Snapped(space, {300, 300, 400, 400}, {}, 10) == Rect{300, 300, 400, 400});
    CHECK(Snapped(space, {304, 595, 404, 695}, {{300, 500, 380, 600}}, 10) ==
          Rect{300, 600, 400, 700});
}

TEST_CASE("Taps on the pieces reach the right place", "[fusion]") {
    const KeptLayout kept;
    const Stereo stereo = GENERATE(Stereo::Off, Stereo::SideBySide, Stereo::SideBySideFull,
                                   Stereo::CardboardVR, Stereo::Anaglyph);
    const bool is_upright = GENERATE(false, true);
    const bool is_big_lower = GENERATE(false, true);
    if (stereo == Stereo::CardboardVR && is_upright) {
        return; // Nobody puts a phone into the glasses that way.
    }
    INFO("3D mode " << static_cast<int>(stereo) << (is_upright ? ", upright" : "")
                    << (is_big_lower ? ", lower screen big" : ""));
    values.render_3d = stereo;
    values.upright_screen = is_upright;
    values.swap_screen = is_big_lower;
    values.screen_pieces =
        fmt::format("page=A small=hidden big={} | lower=54:13:128:168 at=bottom-right x=-400 "
                    "y=-400 size=4000 | lower=160:212:159:28 at=top-left x=0 y=0 size=7000",
                    is_big_lower ? "lower" : "upper");

    for (auto [width, height] : {std::pair{1920u, 1080u}, {2400u, 1080u}, {1280u, 1024u}}) {
        if (is_upright) {
            std::swap(width, height);
        }
        if (stereo == Stereo::SideBySideFull) {
            width *= 2;
        }
        INFO(width << " x " << height);
        Window window;
        const auto touch = Input::CreateDevice<Input::TouchDevice>("engine:emu_window");
        window.UpdateCurrentFramebufferLayout(width, height);
        const auto& layout = window.GetFramebufferLayout();
        REQUIRE(layout.width == width);
        REQUIRE(layout.pieces.count == 2);
        CHECK((is_big_lower ? !layout.top_screen_enabled : !layout.bottom_screen_enabled));
        for (u32 index = 0; index < 2; ++index) {
            const Shown& piece = layout.pieces.pieces[index];
            const auto drawings = Layout::DrawingsOf(layout, piece);
            const auto [left, top, right, bottom] =
                index == 0 ? std::tuple{54, 13, 182, 181} : std::tuple{160, 212, 319, 240};
            for (u32 eye = 0; eye < drawings.count; ++eye) {
                const auto& [screen, clip, is_right] = drawings.drawings[eye];
                CHECK(is_right == (eye == 1));
                CHECK(clip.right <= width);
                CHECK(clip.bottom <= height);
                for (const auto& [x, y] : {std::pair{left + 2, top + 2},
                                           {right - 3, bottom - 3},
                                           {(left + right) / 2, (top + bottom) / 2}}) {
                    INFO("piece " << index << ", eye " << eye << ", " << x << " " << y);
                    const auto [at_x, at_y] = PixelOf(layout, piece, eye, x + 0.5f, y + 0.5f);
                    CHECK(at_x >= clip.left);
                    CHECK(at_x < clip.right);
                    CHECK(at_y >= clip.top);
                    CHECK(at_y < clip.bottom);
                    REQUIRE(window.TouchPressed(static_cast<unsigned>(at_x),
                                                static_cast<unsigned>(at_y)));
                    const auto [touch_x, touch_y, is_pressed] = touch->GetStatus();
                    CHECK(is_pressed);
                    // One pixel of the window can be more than one of the console's.
                    const float most_x = 320.0f / std::abs(is_upright ? screen.bottom - screen.top
                                                                      : screen.right - screen.left);
                    const float most_y = 240.0f / std::abs(is_upright ? screen.right - screen.left
                                                                      : screen.bottom - screen.top);
                    CHECK(std::abs(touch_x * 320 - (x + 0.5f)) <= most_x + 0.01f);
                    CHECK(std::abs(touch_y * 240 - (y + 0.5f)) <= most_y + 0.01f);
                    window.TouchReleased();
                }
            }
        }
    }
}

TEST_CASE("The Android app reads long pieces to their end", "[fusion]") {
    const auto read = [](const std::string& text) {
        const std::string file = "[Layout]\r\nlayout_option = 7\r\nscreen_pieces = " + text +
                                 "\r\n\r\n[Core]\r\nlast = 5";
        const INIReader reader(file.c_str(), file.size());
        CHECK(reader.ParseError() == 0);
        CHECK(reader.GetInteger("Core", "last", 0) == 5);
        return reader.Get("Layout", "screen_pieces", "");
    };
    for (const u64 title : {0x0004000000030800ull, 0x000400000F700100ull, 0x00040000000EC300ull}) {
        const std::string text = ToText(ReadyFor(title));
        CHECK(read(text) == text);
    }
    // Around the sizes at which the reader takes more memory
    for (std::size_t length = 150; length < 900; ++length) {
        const std::string text(length, 'x');
        REQUIRE(read(text) == text);
    }
    // As many as there can be
    Pages pages;
    for (std::size_t i = 0; i < MostPages; ++i) {
        pages.push_back(Parse(Example)->front());
        pages.back().pieces.resize(MostPieces, pages.back().pieces.front());
    }
    const std::string text = ToText(pages);
    CHECK(read(text) == text);
    CHECK(Parse(read(text)) == pages);
}

TEST_CASE("Fingers on the pieces", "[fusion]") {
    const KeptLayout kept;
    Window window;
    const auto touch = Input::CreateDevice<Input::TouchDevice>("engine:emu_window");
    const auto at = [&touch] {
        const auto [x, y, is_pressed] = touch->GetStatus();
        return is_pressed ? fmt::format("{:.0f} {:.0f}", x * 320, y * 240) : std::string{"none"};
    };
    // Twice as large as the console's pixels: 800 x 480, and the picture fills the window
    const auto show = [&window](const char* pieces) {
        values.screen_pieces = std::string{pieces};
        window.UpdateCurrentFramebufferLayout(800, 480);
        return window.GetFramebufferLayout();
    };
    CHECK(show("lower=100:100:50:50 at=top-left").bottom_screen_enabled);
    CHECK(window.TouchPressed(20, 40));
    CHECK(at() == "110 120");
    // A finger slides off the piece, but not off the lower screen
    window.TouchMoved(300, 40);
    CHECK(at() == "250 120");
    window.TouchMoved(799, 479);
    CHECK(at() == "320 240");
    // The piece stays in the hand if another page comes
    window.TouchMoved(20, 40);
    show("lower=0:0:50:50 at=top-left");
    window.TouchMoved(22, 40);
    CHECK(at() == "111 120");
    window.TouchReleased();
    CHECK(at() == "none");
    CHECK(window.TouchPressed(20, 40));
    CHECK(at() == "10 20");
    window.TouchReleased();

    // Off the pieces, only the small screen takes taps
    CHECK(!window.TouchPressed(400, 100));
    const auto small = window.GetFramebufferLayout().bottom_screen;
    CHECK(window.TouchPressed((small.left + small.right) / 2, (small.top + small.bottom) / 2));
    CHECK(at() == "160 120");
    window.TouchReleased();
    show("page=A small=hidden | lower=0:0:50:50 at=top-left");
    CHECK(!window.TouchPressed((small.left + small.right) / 2, (small.top + small.bottom) / 2));

    // The later one is on top. Pieces without taps and those of the upper screen are only seen.
    const auto pieces =
        show("lower=0:0:50:50 | lower=200:0:50:50 | upper=0:0:50:50 | lower=9:9:50:50 taps=off")
            .pieces;
    CHECK(pieces.IsSeenAt(20, 40));
    CHECK(!pieces.IsSeenAt(400, 100));
    CHECK(!show("lower=0:0:50:50 at=top-left opacity=0").pieces.IsSeenAt(20, 40));
    show("lower=0:0:50:50 | lower=200:0:50:50 | upper=0:0:50:50 | lower=9:9:50:50 taps=off");
    CHECK(window.TouchPressed(20, 40));
    CHECK(at() == "210 20");
    window.TouchReleased();
    show("lower=0:0:50:50 taps=off");
    CHECK(!window.TouchPressed(20, 40));
    // One that is not seen can be tapped
    show("lower=0:0:50:50 opacity=0");
    CHECK(window.TouchPressed(20, 40));
    window.TouchReleased();
}

TEST_CASE("A tap on a piece leads to another page", "[fusion]") {
    const KeptLayout kept;
    Window window;
    const auto touch = Input::CreateDevice<Input::TouchDevice>("engine:emu_window");
    const auto is_pressed = [&touch] { return std::get<2>(touch->GetStatus()); };
    values.screen_pieces =
        std::string{"page=A small=hidden | lower=0:0:50:50 at=top-left goes=2 | "
                    "page=B small=hidden | upper=0:0:50:50 at=top-left goes=1 | "
                    "lower=50:0:50:50 at=top-right goes=3 | lower=0:0:50:50 at=bottom-left goes=7 |"
                    "page=C big=lower | upper=0:0:50:50"};
    ShowPage(0);
    window.UpdateCurrentFramebufferLayout(800, 480);
    CHECK(window.TouchPressed(20, 40));
    CHECK(is_pressed());
    CHECK(CurrentPage() == 0); // The game has to see the tap first.
    window.TouchReleased();
    CHECK(!is_pressed());
    CHECK(CurrentPage() == 1);
    CHECK(window.GetFramebufferLayout().pieces.count == 3);
    // Neither to a page for swapped screens nor to one that is not there
    for (const unsigned x : {780u, 20u}) {
        CHECK(window.TouchPressed(x, x == 20 ? 460 : 40));
        CHECK(is_pressed());
        window.TouchReleased();
        CHECK(CurrentPage() == 1);
    }
    // One that the game does not feel
    CHECK(window.TouchPressed(20, 40));
    CHECK(!is_pressed());
    window.TouchReleased();
    CHECK(CurrentPage() == 0);
    // Letting go once more changes nothing.
    window.TouchReleased();
    CHECK(CurrentPage() == 0);
    // A finger that slides from the small screen onto a piece stays on the small screen.
    values.screen_pieces = std::string{"page=A | lower=0:0:50:50 at=top-left goes=2 | page=B"};
    window.UpdateCurrentFramebufferLayout(800, 480);
    const auto small = window.GetFramebufferLayout().bottom_screen;
    CHECK(window.TouchPressed(small.left + 5, small.top + 5));
    window.TouchMoved(20, 40);
    window.TouchReleased();
    CHECK(CurrentPage() == 0);
}

TEST_CASE("The ready-made pieces", "[fusion]") {
    CHECK(ReadyFor(0x0004000000033500).empty());
    for (const u64 game : {0x0004000000030800, 0x000400000F700100, 0x00040000000EC300}) {
        const Pages pages = ReadyFor(game);
        INFO(fmt::format("{:016X}", game));
        REQUIRE(!pages.empty());
        CHECK(Parse(ToText(pages)) == pages);
        for (const auto& [width, height] :
             {std::pair{1280u, 720u}, {1920u, 1200u}, {2560u, 1080u}, {1024u, 768u}}) {
            const u32 picture_height = std::min(height, width * 3 / 5);
            const u32 picture_width = picture_height * 5 / 3;
            const u32 left = (width - picture_width) / 2;
            const u32 top = (height - picture_height) / 2;
            const Space space{.window = {0, 0, width, height},
                              .picture = {left, top, left + picture_width, top + picture_height}};
            for (const Page& page : pages) {
                CHECK(!page.name.empty());
                CHECK(!page.is_lower_big);
                CHECK(page.hides_small_screen);
                for (std::size_t i = 0; i < page.pieces.size(); ++i) {
                    const Piece& piece = page.pieces[i];
                    CHECK(piece.next_page <= pages.size());
                    const Rect rect = Arrange(space, piece).rect;
                    for (std::size_t other = 0; other < i; ++other) {
                        if (piece.opacity == 0) {
                            continue; // A place to tap lies on what it belongs to.
                        }
                        const Rect with = Arrange(space, page.pieces[other]).rect;
                        INFO(width << " x " << height << ", " << page.name << " " << other << " "
                                   << i);
                        CHECK((rect.right <= with.left || with.right <= rect.left ||
                               rect.bottom <= with.top || with.bottom <= rect.top));
                    }
                }
            }
        }
    }
}

TEST_CASE("When the pieces are shown", "[fusion]") {
    const KeptLayout kept;
    Window window;
    const auto count = [&window](bool is_portrait = false) {
        window.UpdateCurrentFramebufferLayout(1280, 720, is_portrait);
        return window.GetFramebufferLayout().pieces.count;
    };
    values.screen_pieces = std::string{
        "page=A | lower=0:0:50:50 | page=B big=lower | lower=0:0:50:50 | lower=5:5:50:50 | "
        "page=C small=hidden | lower=0:0:50:50 | lower=0:0:50:50 | upper=0:0:50:50"};
    CHECK(count() == 1);
    CHECK(count(true) == 0);
    CHECK(window.CanMoveSmallScreen() == false); // It is held upright now
    count();
    CHECK(window.CanMoveSmallScreen());

    // Only with the right screen as the big one
    values.swap_screen = true;
    CHECK(count() == 2);
    ShowPage(1);
    CHECK(count() == 2);
    values.swap_screen = false;
    CHECK(count() == 3);
    ShowPage(2);
    CHECK(count() == 3);
    CHECK(!window.GetFramebufferLayout().bottom_screen_enabled);
    CHECK(!window.CanMoveSmallScreen());
    ShowPage(3); // The first one again
    CHECK(count() == 1);

    values.screen_pieces = std::string{"page=A | lower=0:0:50:50"};
    values.swap_screen = true;
    CHECK(count() == 0);
    CHECK(window.GetFramebufferLayout().top_screen_enabled);
    values.swap_screen = false;

    // A screenshot has them too
    CHECK(Layout::FrameLayoutFromResolutionScale(2).pieces.count == 1);

    // Nothing of them with the whole lower screen large
    window.ShowLowerScreenLarge(true);
    CHECK(window.GetFramebufferLayout().pieces.count == 0);
    window.ShowLowerScreenLarge(false);
    CHECK(window.GetFramebufferLayout().pieces.count == 1);
    values.hide_overlay = true;
    CHECK(count() == 0);
    values.hide_overlay = false;
    values.layout_option = Settings::LayoutOption::LargeScreen;
    CHECK(count() == 0);
    values.layout_option = Settings::LayoutOption::Overlay;
    for (const char* const text : {"none", "", "nothing"}) {
        values.screen_pieces = std::string{text};
        CHECK(count() == 0);
        CHECK(window.GetFramebufferLayout().bottom_screen_enabled);
    }
}
