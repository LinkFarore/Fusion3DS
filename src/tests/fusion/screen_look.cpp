// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#ifdef ENABLE_VULKAN
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#endif

#include "common/settings.h"
#include "core/core.h"
#include "core/frontend/framebuffer_layout.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/gfx/screen_look_reference.h"
#include "video_core/host_shaders/screen_look_frag.h"
#include "video_core/host_shaders/screen_shrink_frag.h"

using namespace Fusion::Look;
using Common::Vec3f;
using Reference::Picture;

namespace {

ScreenLook RandomLook(std::mt19937& random) {
    ScreenLook look;
    look.pattern = static_cast<Pattern>(random() % Patterns.size());
    look.colors = static_cast<Colors>(random() % ColorKinds.size());
    for (const SliderInfo& info : Sliders) {
        // Every second one stays at its start.
        if (random() % 2 != 0) {
            look[info.slider] =
                static_cast<s16>(info.min + static_cast<int>(random() % (info.max - info.min + 1)));
        }
    }
    return look;
}

bool IsInsideLimits(const ScreenLook& look) {
    return std::ranges::all_of(Sliders, [&look](const SliderInfo& info) {
        return look[info.slider] >= info.min && look[info.slider] <= info.max;
    });
}

double FromSrgb(double c) {
    return c < 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double Brightness(const Vec3f& light) {
    return light.x * 0.2126 + light.y * 0.7152 + light.z * 0.0722;
}

/// A picture as it is in the console's memory: 240 wide, its first column is the top of the screen.
Picture Plain(const Vec3f& color, u32 scale = 1) {
    Picture picture{240 * scale, 400 * scale};
    std::ranges::fill(picture.pixels, color);
    return picture;
}

/// The same with something to see in it.
Picture Colorful(u32 scale = 1) {
    Picture picture{240 * scale, 400 * scale};
    for (u32 v = 0; v < picture.height; ++v) {
        for (u32 u = 0; u < picture.width; ++u) {
            const float x = static_cast<float>(v / scale);
            const float y = static_cast<float>(u / scale);
            picture.At(u,
                       v) = {0.5f + 0.5f * std::sin(x * 0.05f), y / 239.0f,
                             (static_cast<u32>(x) / 8 + static_cast<u32>(y) / 8) % 2 ? 0.9f : 0.1f};
        }
    }
    return picture;
}

ShownScreen Upper(float pixels, Cells cells = {400, 240}) {
    // The texture coordinates as the renderers have them when a picture fills its texture.
    return {cells,
            {0.0f, 1.0f, 1.0f, 0.0f},
            static_cast<float>(cells.width) * pixels,
            static_cast<float>(cells.height) * pixels};
}

/// The average light of a part of a picture, for each channel. Undoes the last step of the shader.
std::array<double, 3> AverageLight(const Picture& picture, u32 left, u32 top, u32 size) {
    std::array<double, 3> sum{};
    for (u32 y = top; y < top + size; ++y) {
        for (u32 x = left; x < left + size; ++x) {
            const Vec3f& pixel = picture.At(x, y);
            sum[0] += FromSrgb(pixel.x);
            sum[1] += FromSrgb(pixel.y);
            sum[2] += FromSrgb(pixel.z);
        }
    }
    for (double& value : sum) {
        value /= static_cast<double>(size) * size;
    }
    return sum;
}

/// The light of a gray in the middle of a plain picture, shown with some look.
Vec3f GrayWith(std::string_view text, float gray) {
    const ScreenLook look = Parse(text);
    const Picture plain = Plain({gray, gray, gray});
    const ShownScreen shown = Upper(2.0f);
    // The noise is up to half a step up or down, so take many pixels.
    Vec3f sum{0.0f, 0.0f, 0.0f};
    const LookBlock block = MakeLookBlock(look, shown);
    const auto shrunk = Reference::ShrinkAll(plain, shown, LevelsNeeded(look));
    constexpr int Count = 2000;
    for (int i = 0; i < Count; ++i) {
        const float u = (static_cast<float>(i / 50) + 200.5f) / 480.0f;
        const float v = (static_cast<float>(i % 50) + 300.5f) / 800.0f;
        sum += Reference::Shade(block, plain, shrunk, u, v);
    }
    return sum * (1.0f / Count);
}

/// Puts the setting back at the end of a test.
struct KeepSettings {
    std::string look = Settings::values.screen_look.GetValue();
    Settings::Widescreen widescreen = Settings::values.widescreen.GetValue();
    Settings::LayoutOption layout = Settings::values.layout_option.GetValue();
    Settings::StereoRenderOption stereo = Settings::values.render_3d.GetValue();
    ~KeepSettings() {
        Settings::values.screen_look.SetValue(look);
        Settings::values.widescreen.SetValue(widescreen);
        Settings::values.layout_option.SetValue(layout);
        Settings::values.render_3d.SetValue(stereo);
        EndTrial();
        ShowSetting();
    }
};

} // Anonymous namespace

TEST_CASE("Screen look: text and back", "[fusion][look]") {
    std::mt19937 random{20261228};
    for (int i = 0; i < 1000; ++i) {
        const ScreenLook look = RandomLook(random);
        const std::string text = ToText(look);
        INFO(text);
        REQUIRE(Parse(text) == look);
        REQUIRE(text.size() < 160);
        REQUIRE(std::ranges::all_of(text, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '=' || c == '-' ||
                   c == ' ';
        }));
    }
    REQUIRE(ToText({}) == "off");
    REQUIRE(Parse("off") == ScreenLook{});
    REQUIRE(ToText(Parse("pattern=lcd colors=3ds gap=18")) == "pattern=lcd colors=3ds gap=18");
}

TEST_CASE("Screen look: the longest text fits", "[fusion][look]") {
    ScreenLook look;
    for (const SliderInfo& info : Sliders) {
        std::size_t longest = 0;
        for (int value = info.min; value <= info.max; ++value) {
            if (value != info.start && std::to_string(value).size() > longest) {
                longest = std::to_string(value).size();
                look[info.slider] = static_cast<s16>(value);
            }
        }
    }
    std::size_t longest = 0;
    for (std::size_t pattern = 0; pattern < Patterns.size(); ++pattern) {
        for (std::size_t colors = 0; colors < ColorKinds.size(); ++colors) {
            look.pattern = static_cast<Pattern>(pattern);
            look.colors = static_cast<Colors>(colors);
            const std::string text = ToText(look);
            REQUIRE(Parse(text) == look);
            longest = std::max(longest, text.size());
        }
    }
    CAPTURE(longest);
    REQUIRE(longest < 160);
}

TEST_CASE("Screen look: broken text is off", "[fusion][look]") {
    using namespace std::string_literals;
    for (const std::string& text : {""s,
                                    " "s,
                                    "0"s,
                                    "asdf"s,
                                    "="s,
                                    "=="s,
                                    "pattern"s,
                                    "pattern="s,
                                    "=lcd"s,
                                    "pattern=foo"s,
                                    "pattern==lcd"s,
                                    "pattern lcd"s,
                                    "colors=red"s,
                                    "gap=22"s,
                                    "gap="s,
                                    "gap=abc"s,
                                    "gap=1x"s,
                                    "gap=--5"s,
                                    "gap=0x10"s,
                                    "gap=18.5"s,
                                    "gap=99999999999999999999"s,
                                    "none=pattern"s,
                                    "pattern\0=lcd"s,
                                    "\xff\xfe\x80"s,
                                    "{\"a\": [1, 2"s,
                                    std::string(100000, '='),
                                    std::string(100000, 'a')}) {
        INFO(text.substr(0, 40));
        REQUIRE(Parse(text) == ScreenLook{});
    }

    // What is right in it counts, and values come into their limits.
    REQUIRE(Parse("gap=9999 pattern=lcd hello=1 strength=-3 colors=nothing") ==
            Parse("pattern=lcd gap=45 strength=0"));
    // As it may come out of a chat or a file.
    REQUIRE(Parse(" \"Pattern=LCD,\tcolors=3DS\r\ngap=18 %\"; ") ==
            Parse("pattern=lcd colors=3ds gap=18"));
    // As somebody may type it.
    REQUIRE(Parse(" pattern = lcd colors\t=  3ds gap= 18 ") ==
            Parse("pattern=lcd colors=3ds gap=18"));
    REQUIRE(HasLook("pattern = lcd"));

    // Any bytes at all.
    std::mt19937 random{1};
    const std::string good = "pattern=panel colors=new3dsxl strength=80 gap=18 warm=-100 off";
    for (int i = 0; i < 20000; ++i) {
        std::string text = good;
        for (u32 changes = random() % 12; changes > 0; --changes) {
            const std::size_t at = random() % text.size();
            switch (random() % 3) {
            case 0:
                text[at] = static_cast<char>(random());
                break;
            case 1:
                text.erase(at, 1 + random() % 5);
                break;
            default:
                text.insert(at, 1, static_cast<char>("0123456789=- "[random() % 13]));
                break;
            }
            if (text.empty()) {
                text = "x";
            }
        }
        const ScreenLook look = Parse(text);
        REQUIRE(IsInsideLimits(look));
        REQUIRE(static_cast<std::size_t>(look.pattern) < Patterns.size());
        REQUIRE(static_cast<std::size_t>(look.colors) < ColorKinds.size());
        REQUIRE(Parse(ToText(look)) == look);
    }
}

TEST_CASE("Screen look: the ready looks are those of the trial page", "[fusion][look]") {
    // Name, pattern, colors and values as the page has them (PRE and P in it). Its colors 1 are the
    // measured ones; the program shows them with neutral grays.
    struct FromPage {
        std::string_view name;
        int pattern;
        int colors;
        std::array<int, 13> values;
    };
    constexpr std::array<FromPage, 7> Page{{
        {"LCD grid", 2, 0, {70, 22, 90, 0, 75, 25, 25, 30, 100, 100, 100, 100, 0}},
        {"3DS panel", 3, 1, {80, 18, 90, 0, 75, 25, 25, 30, 100, 100, 100, 100, 0}},
        {"3DS colors", 0, 1, {70, 22, 90, 0, 75, 25, 25, 30, 100, 100, 100, 100, 0}},
        {"CRT", 4, 0, {70, 22, 90, 0, 75, 25, 25, 30, 100, 100, 100, 100, 0}},
        {"Sharp pixels", 1, 0, {70, 22, 90, 0, 75, 25, 25, 30, 100, 100, 100, 100, 0}},
        {"Vivid", 0, 0, {70, 22, 90, 0, 75, 25, 25, 30, 100, 130, 100, 108, 0}},
        {"Black and white", 0, 0, {70, 22, 90, 0, 75, 25, 25, 30, 100, 0, 100, 110, 0}},
    }};
    REQUIRE(ReadyLooks.size() == Page.size() + 1);
    std::set<std::string_view> ids;
    for (const ReadyLook& ready : ReadyLooks) {
        INFO(ready.name);
        REQUIRE(ids.insert(ready.id).second);
        REQUIRE(FindReady(ready.look) == &ready);
        REQUIRE(FindReady(Parse(ToText(ready.look))) == &ready);
        REQUIRE(IsOff(ready.look) == (&ready == &ReadyLooks[0]));
    }
    for (std::size_t i = 0; i < Page.size(); ++i) {
        const ReadyLook& ready = ReadyLooks[i + 1];
        INFO(ready.name);
        REQUIRE(ready.name == Page[i].name);
        REQUIRE(static_cast<int>(ready.look.pattern) == Page[i].pattern);
        REQUIRE(static_cast<int>(ready.look.colors) == Page[i].colors);
        REQUIRE(std::ranges::equal(ready.look.values, Page[i].values));
    }

    // Names, limits and steps of the sliders.
    struct SliderFromPage {
        std::string_view name;
        std::string_view label;
        int min;
        int max;
        int start;
    };
    constexpr std::array<SliderFromPage, 13> PageSliders{{
        {"strength", "Strength", 0, 100, 70},
        {"gap", "Gap between pixels", 5, 45, 22},
        {"keep", "Keep the brightness", 0, 100, 90},
        {"detail", "Keep the extra resolution", 0, 100, 0},
        {"scan", "Scanline depth", 0, 100, 75},
        {"mask", "Phosphor stripes", 0, 100, 25},
        {"curve", "Curved glass", 0, 100, 25},
        {"glow", "Glow", 0, 100, 30},
        {"colstr", "Console colors", 0, 100, 100},
        {"sat", "Saturation", 0, 200, 100},
        {"bright", "Brightness", 50, 150, 100},
        {"contrast", "Contrast", 50, 150, 100},
        {"warm", "Warmth", -100, 100, 0},
    }};
    for (std::size_t i = 0; i < Sliders.size(); ++i) {
        REQUIRE(Sliders[i].name == PageSliders[i].name);
        REQUIRE(Sliders[i].label == PageSliders[i].label);
        REQUIRE(Sliders[i].min == PageSliders[i].min);
        REQUIRE(Sliders[i].max == PageSliders[i].max);
        REQUIRE(Sliders[i].start == PageSliders[i].start);
        REQUIRE(Sliders[i].step == 1);
    }
}

TEST_CASE("Screen look: which look a text is", "[fusion][look]") {
    const auto id_of = [](std::string_view text) -> std::string_view {
        const ReadyLook* ready = FindReady(Parse(text));
        return ready ? ready->id : "own";
    };
    CHECK(id_of("off") == "off");
    CHECK(id_of("pattern=lcd colors=original") == "lcd");
    CHECK(id_of("pattern=panel colors=3ds strength=80 gap=18") == "panel");
    CHECK(id_of("pattern=lcd gap=23") == "own");
    // What the pattern does not use makes no difference.
    CHECK(id_of("pattern=lcd scan=3 colstr=20") == "lcd");
    CHECK(id_of("gap=30 glow=0") == "off");
    CHECK(id_of("colors=3ds colstr=0") == "off");
    CHECK(id_of("colors=measured") == "own");
    CHECK(id_of("bright=101") == "own");

    CHECK(IsOff(Parse("pattern=none colors=original gap=30")));
    CHECK_FALSE(IsOff(Parse("pattern=sharp")));
    CHECK_FALSE(IsOff(Parse("warm=1")));

    CHECK(Applies(Parse("pattern=lcd"), Slider::Gap));
    CHECK_FALSE(Applies(Parse("pattern=lcd"), Slider::Scan));
    CHECK_FALSE(Applies(Parse("pattern=lcd"), Slider::ColorStrength));
    CHECK(Applies(Parse("colors=3ds"), Slider::ColorStrength));
    CHECK(Applies(Parse("off"), Slider::Warmth));
}

TEST_CASE("Screen look: patterns keep the brightness at every size", "[fusion][look]") {
    // What the lines take away and `keep` does not bring back, and what the glow adds.
    const auto expected = [](const ScreenLook& look, double light) {
        const double gap = look[Slider::Gap] / 100.0;
        const double share = look.pattern == Pattern::Lcd
                                 ? (1.0 - gap) * (1.0 - gap)
                                 : (1.0 - gap * 1.4) * (1.0 - gap * 0.6) / 3.0;
        const double strength = look[Slider::Strength] / 100.0;
        const double lost = strength * (1.0 - look[Slider::Keep] / 100.0) * (1.0 - share);
        switch (look.pattern) {
        case Pattern::Lcd:
        case Pattern::Panel:
            return light * (1.0 - lost);
        case Pattern::Crt:
            return light * (1.0 + 0.35 * look[Slider::Glow] / 100.0);
        default:
            return light;
        }
    };
    for (const std::string_view text :
         {"pattern=sharp", "pattern=lcd", "pattern=lcd strength=100 gap=45 keep=100",
          "pattern=lcd strength=100 gap=40 keep=0", "pattern=panel",
          "pattern=panel strength=80 gap=18", "pattern=panel strength=100 gap=45 keep=100",
          "pattern=panel strength=100 keep=30", "pattern=crt curve=0",
          "pattern=crt curve=0 mask=100 scan=100 glow=0",
          "pattern=crt curve=0 mask=0 scan=0 glow=0"}) {
        const ScreenLook look = Parse(text);
        for (const float gray : {0.2f, 0.5f, 0.65f}) {
            const Picture plain = Plain({gray, gray, gray});
            // What the small picture holds, in 8 bits.
            const double light = FromSrgb(std::round(gray * 255.0) / 255.0);
            for (const float pixels : {2.25f, 3.0f, 4.5f, 6.0f, 9.0f}) {
                const ShownScreen shown = Upper(pixels);
                const LookBlock block = MakeLookBlock(look, shown);
                const auto shrunk = Reference::ShrinkAll(plain, shown, LevelsNeeded(look));
                // 36 pixels are whole cells and whole phosphor stripes at all of these sizes. The
                // place is in the middle, where the glow is even.
                Picture part{36, 36};
                for (u32 y = 0; y < 36; ++y) {
                    for (u32 x = 0; x < 36; ++x) {
                        const float along = static_cast<float>(x) + 0.5f + 160.0f * pixels;
                        const float down = static_cast<float>(y) + 0.5f + 100.0f * pixels;
                        part.At(x, y) = Reference::Shade(block, plain, shrunk, down / shown.height,
                                                         along / shown.width);
                    }
                }
                const auto average = AverageLight(part, 0, 0, 36);
                const double wanted = expected(look, light);
                // The bell curve of a scan line is cut off where the next but one begins.
                const double allowed = look.pattern == Pattern::Crt ? 0.025 : 0.01;
                CAPTURE(text, gray, pixels, wanted, average[0], average[1], average[2]);
                for (const double value : average) {
                    CHECK(std::abs(value - wanted) < allowed * wanted + 0.0005);
                }
            }
        }
    }
}

TEST_CASE("Screen look: a pattern fades out when it gets too few pixels", "[fusion][look]") {
    const auto contrast = [](std::string_view text, float pixels) {
        const Picture drawn =
            Reference::Draw(Parse(text), Plain({0.5f, 0.5f, 0.5f}), Upper(pixels));
        float least = 1.0f;
        float most = 0.0f;
        for (u32 y = 100; y < 160; ++y) {
            for (u32 x = 100; x < 160; ++x) {
                least = std::min(least, drawn.At(x, y).y);
                most = std::max(most, drawn.At(x, y).y);
            }
        }
        return most - least;
    };
    for (const std::string_view text :
         {"pattern=lcd", "pattern=panel", "pattern=crt mask=0 curve=0"}) {
        const float needed = PixelsNeeded(Parse(text).pattern);
        INFO(text);
        // One step of noise is left. The three lines of the CRT are a little uneven by themselves.
        CHECK(contrast(text, needed * 0.5f) < 0.02f);
        CHECK(contrast(text, 2.0f) < 0.02f);
        CHECK(contrast(text, needed) > 0.1f);
        CHECK(contrast(text, needed * 2.0f) > 0.15f);
        CHECK(PatternLeft(Parse(text).pattern, needed) == 1.0f);
        CHECK(PatternLeft(Parse(text).pattern, needed * 0.5f) == 0.0f);
        CHECK(HasRoom(Parse(text), needed));
        CHECK_FALSE(HasRoom(Parse(text), needed * 0.7f));
    }
    CHECK(PixelsNeeded(Pattern::Lcd) == 3.0f);
    CHECK(PixelsNeeded(Pattern::Panel) == 6.0f);
    CHECK(HasRoom(Parse("pattern=sharp"), 1.0f));
    CHECK(HasRoom(Parse("off"), 0.0f));
}

TEST_CASE("Screen look: gray stays gray and white stays white", "[fusion][look]") {
    for (const std::string_view text :
         {"colors=3ds", "colors=3ds pattern=lcd", "colors=3ds pattern=panel gap=18",
          "colors=3ds colstr=40"}) {
        for (const float gray : {0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f}) {
            const Vec3f shown = GrayWith(text, gray);
            CAPTURE(text, gray, shown.x, shown.y, shown.z);
            // The lines of the panel are not neutral each, only together.
            const float allowed = text.find("panel") == text.npos ? 0.001f : 0.02f;
            CHECK(std::abs(shown.x - shown.y) < allowed);
            CHECK(std::abs(shown.z - shown.y) < allowed);
        }
    }
    for (const std::string_view text :
         {"colors=3ds", "colors=measured", "colors=new3dsxl", "pattern=sharp colors=3ds"}) {
        const Vec3f white = GrayWith(text, 1.0f);
        CAPTURE(text, white.x, white.y, white.z);
        // The noise takes away at most half a step where nothing can get brighter.
        CHECK(std::min({white.x, white.y, white.z}) > 0.998f);
        const Vec3f black = GrayWith(text, 0.0f);
        CHECK(std::max({black.x, black.y, black.z}) < 0.002f);
    }

    // As measured, a middle gray is clearly blue. That is why "3ds" is another choice.
    const Vec3f measured = GrayWith("colors=measured", 0.5f);
    CHECK(measured.z - measured.y > 0.08f);
    // Both are as bright as the console's screen, and brighter than a monitor.
    for (const float gray : {0.1f, 0.2f, 0.35f, 0.5f, 0.65f, 0.8f, 0.95f}) {
        const auto light = [gray](std::string_view text) {
            const Vec3f shown = GrayWith(text, gray);
            return Brightness({static_cast<float>(FromSrgb(shown.x)),
                               static_cast<float>(FromSrgb(shown.y)),
                               static_cast<float>(FromSrgb(shown.z))});
        };
        const double neutral = light("colors=3ds");
        CAPTURE(gray, neutral, light("colors=measured"), light("off"));
        CHECK(std::abs(neutral - light("colors=measured")) < 0.004);
        CHECK(neutral > light("off") + 0.005);
    }
}

TEST_CASE("Screen look: colors as measured are right", "[fusion][look]") {
    // Worked out in double precision with the numbers of tools/look-colors/from_readings.py, for
    // the colors 0.8, 0.4, 0.3 and 0.25, 0.55, 0.95.
    struct Known {
        std::string_view text;
        Vec3f color;
        Vec3f shown;
    };
    const std::array<Known, 4> known{{
        {"colors=measured", {0.8f, 0.4f, 0.3f}, {0.8193f, 0.5264f, 0.4826f}},
        {"colors=measured", {0.25f, 0.55f, 0.95f}, {0.3102f, 0.6529f, 1.0000f}},
        {"colors=new3dsxl", {0.8f, 0.4f, 0.3f}, {0.7384f, 0.4658f, 0.4188f}},
        {"colors=new3dsxl", {0.25f, 0.55f, 0.95f}, {0.2333f, 0.6180f, 0.9816f}},
    }};
    for (const Known& one : known) {
        const LookBlock block = MakeLookBlock(Parse(one.text), Upper(1.0f));
        const Picture plain = Plain(one.color);
        // The noise of the first pixel adds 0.0017.
        const Vec3f shown = Reference::Shade(block, plain, {}, 0.5f / 240.0f, 0.5f / 400.0f);
        CAPTURE(one.text, shown.x, shown.y, shown.z);
        CHECK(std::abs(shown.x - one.shown.x) < 0.0025f);
        CHECK(std::abs(shown.y - one.shown.y) < 0.0025f);
        CHECK(std::abs(shown.z - one.shown.z) < 0.0025f);
    }
}

TEST_CASE("Screen look: the grid sits on the console's pixels", "[fusion][look]") {
    // The same look at every internal resolution.
    for (const std::string_view text : {"pattern=lcd", "pattern=panel colors=3ds", "pattern=crt"}) {
        const ScreenLook look = Parse(text);
        const ShownScreen shown = Upper(3.0f);
        const Picture first = Reference::Draw(look, Colorful(1), shown);
        for (const u32 scale : {2u, 3u}) {
            const Picture other = Reference::Draw(look, Colorful(scale), shown);
            float most = 0.0f;
            for (std::size_t i = 0; i < first.pixels.size(); ++i) {
                const Vec3f difference = first.pixels[i] - other.pixels[i];
                most = std::max(
                    {most, std::abs(difference.x), std::abs(difference.y), std::abs(difference.z)});
            }
            CAPTURE(text, scale, most);
            CHECK(most < 0.02f);
        }
    }

    // The gap between two pixels is where a pixel of the console ends, also in a part of a texture
    // and when the texture is the other way round.
    const ScreenLook look = Parse("pattern=lcd strength=100 gap=30 keep=0");
    for (const Common::Rectangle<f32> texcoords :
         {Common::Rectangle<f32>{0.0f, 1.0f, 1.0f, 0.0f},
          Common::Rectangle<f32>{0.25f, 0.9f, 0.75f, 0.3f},
          Common::Rectangle<f32>{1.0f, 0.0f, 0.0f, 1.0f}}) {
        ShownScreen shown = Upper(10.0f, {320, 240});
        shown.texcoords = texcoords;
        const Picture drawn = Reference::Draw(look, Plain({1.0f, 1.0f, 1.0f}), shown);
        for (const u32 cell : {0u, 1u, 100u, 319u}) {
            INFO("cell " << cell);
            CHECK(drawn.At(cell * 10, 75u).x < 0.1f);
            CHECK(drawn.At(cell * 10 + 5, 75u).x > 0.99f);
            CHECK(drawn.At(cell * 10 + 9, 75u).x < 0.1f);
        }
    }
}

TEST_CASE("Screen look: the small picture is an exact average", "[fusion][look]") {
    std::mt19937 random{7};
    for (const u32 scale : {1u, 2u, 3u, 4u, 10u}) {
        Picture picture{240 * scale, 400 * scale};
        for (Vec3f& pixel : picture.pixels) {
            pixel = {static_cast<float>(random() % 256) / 255.0f,
                     static_cast<float>(random() % 256) / 255.0f, 1.0f};
        }
        const Picture small_one =
            Reference::Shrink(picture, MakeShrinkBlock({0.0f, 1.0f, 1.0f, 0.0f}, {400, 240}));
        REQUIRE(small_one.width == 400);
        REQUIRE(small_one.height == 240);
        float most = 0.0f;
        for (u32 y = 0; y < 240; y += 7) {
            for (u32 x = 0; x < 400; x += 7) {
                float sum = 0.0f;
                for (u32 j = 0; j < scale; ++j) {
                    for (u32 i = 0; i < scale; ++i) {
                        sum += picture.At(y * scale + i, x * scale + j).x;
                    }
                }
                most = std::max(
                    most, std::abs(small_one.At(x, y).x - sum / static_cast<float>(scale * scale)));
            }
        }
        CAPTURE(scale, most);
        CHECK(most <= 0.5f / 255.0f + 0.0005f);
    }

    // Widescreen: the texture is stretched to more pixels. The average of all stays.
    const Picture wide =
        Reference::Shrink(Colorful(2), MakeShrinkBlock({0.0f, 1.0f, 1.0f, 0.0f}, {427, 240}));
    REQUIRE(wide.width == 427);
    double before = 0.0;
    double after = 0.0;
    const Picture colorful = Colorful(2);
    for (const Vec3f& pixel : colorful.pixels) {
        before += pixel.z / static_cast<double>(colorful.pixels.size());
    }
    for (const Vec3f& pixel : wide.pixels) {
        after += pixel.z / static_cast<double>(wide.pixels.size());
    }
    CHECK(std::abs(before - after) < 0.002);

    const Cells cells{427, 240};
    CHECK(LevelSize(cells, 1).width == 213);
    CHECK(LevelSize(cells, 4).width == 26);
    CHECK(LevelSize(cells, 4).height == 15);
    CHECK(LevelSize(cells, 20).width == 1);
    CHECK(LevelsNeeded(Parse("off")) == 0);
    CHECK(LevelsNeeded(Parse("colors=3ds")) == 0);
    CHECK(LevelsNeeded(Parse("pattern=lcd")) == 1);
    CHECK(LevelsNeeded(Parse("pattern=crt")) == 5);
    CHECK(LevelsNeeded(Parse("pattern=crt glow=0")) == 1);
}

TEST_CASE("Screen look: pixels of the monitor", "[fusion][look]") {
    KeepSettings keep;
    Settings::values.widescreen.SetValue(Settings::Widescreen::Off);
    CHECK(CellsOf(false).width == 400);
    CHECK(CellsOf(true).width == 320);
    CHECK(CellsOf(false).height == 240);

    auto single = Layout::SingleFrameLayout(1920, 1080, false, false);
    single.render_3d_mode = Settings::StereoRenderOption::Off;
    CHECK(PixelsPerCell(single) == 4.5f);
    CHECK(HasRoom(Parse("pattern=panel"), PixelsPerCell(single)));
    auto both = Layout::DefaultFrameLayout(1920, 1080, false, false);
    both.render_3d_mode = Settings::StereoRenderOption::Off;
    CHECK(PixelsPerCell(both) == 2.25f);
    CHECK_FALSE(HasRoom(Parse("pattern=lcd"), PixelsPerCell(both)));
    both = Layout::DefaultFrameLayout(2560, 1440, false, false);
    both.render_3d_mode = Settings::StereoRenderOption::Off;
    CHECK(PixelsPerCell(both) == 3.0f);
    // A monitor that stands on its side.
    auto upright = Layout::SingleFrameLayout(1080, 1920, false, true);
    upright.render_3d_mode = Settings::StereoRenderOption::Off;
    CHECK(PixelsPerCell(upright) == 4.5f);

    Settings::values.widescreen.SetValue(Settings::Widescreen::R16_9);
    CHECK(CellsOf(false).width == 427);
    Settings::values.widescreen.SetValue(Settings::Widescreen::R21_9);
    CHECK(CellsOf(false).width == 560);
    CHECK(CellsOf(true).width == 320);
}

TEST_CASE("Screen look: saved pictures have room for the pattern", "[fusion][look]") {
    KeepSettings keep;
    auto& values = Settings::values;
    const auto size = [](u32 scale, bool keeps_scale = false) {
        const auto layout =
            Layout::FrameLayoutFromResolutionScale(scale, false, false, keeps_scale);
        return std::pair{layout.width, layout.height};
    };
    using Size = std::pair<u32, u32>;

    // As before without a look, and with one that is only about colors
    for (const char* const text : {"off", "colors=3ds", "pattern=sharp", "colors=measured"}) {
        CAPTURE(text);
        Show(text);
        CHECK(size(1) == Size{400, 480});
        CHECK(size(4) == Size{1600, 1920});
    }
    Show("pattern=lcd");
    CHECK(size(1) == Size{1200, 1440});
    CHECK(size(3) == Size{1200, 1440});
    CHECK(size(4) == Size{1600, 1920});
    CHECK(size(1, true) == Size{400, 480});
    Show("pattern=panel");
    CHECK(size(2) == Size{2400, 2880});

    // A look that is only tried out counts too
    Try(Parse("pattern=lcd"));
    CHECK(size(2) == Size{1200, 1440});
    EndTrial();
    CHECK(size(2) == Size{2400, 2880});

    // Not larger than what encoders for videos take, but never smaller than what was asked for
    values.layout_option.SetValue(Settings::LayoutOption::SideScreen);
    CHECK(size(1) == Size{3600, 1200});
    CHECK(size(7) == Size{5040, 1680});

    // Its size does not depend on the scale.
    values.layout_option.SetValue(Settings::LayoutOption::CustomLayout);
    CHECK(size(1) == size(6));

    values.layout_option.SetValue(Settings::LayoutOption::Default);
    values.render_3d.SetValue(Settings::StereoRenderOption::Anaglyph);
    CHECK(size(1) == Size{400, 480});
}

TEST_CASE("Screen look: whether a text has a look in it", "[fusion][look]") {
    for (const char* text : {"off", " \"OFF\"\n", "pattern=lcd", "pattern=none", "colors=original",
                             "strength=70", "My look: pattern=lcd gap=18, have fun"}) {
        CHECK(HasLook(text));
    }
    for (const char* text : {"", " ", "office", "pattern=", "pattern=foo", "gap=", "gap=1x", "=18",
                             "https://example.com/?a=b", "\xff\xfe\x80"}) {
        CHECK_FALSE(HasLook(text));
        CHECK(IsOff(Parse(text)));
    }
}

TEST_CASE("Screen look: trying one out keeps the setting", "[fusion][look]") {
    KeepSettings keep;
    Settings::values.screen_look.SetValue("pattern=sharp");
    ShowSetting();
    ScreenLook look;
    Take(look);

    ScreenLook tried = Parse("pattern=lcd gap=30");
    Try(tried);
    REQUIRE(Take(look));
    CHECK(look == tried);
    CHECK(Shown() == tried);
    CHECK(Tried() == tried);
    CHECK(Settings::values.screen_look.GetValue() == "pattern=sharp");

    // A hotkey that changes the layout applies all settings. The look that is tried out stays.
    Core::System system;
    system.ApplySettings();
    CHECK_FALSE(Take(look));
    CHECK(Shown() == tried);

    // Cancel
    EndTrial();
    CHECK_FALSE(Tried());
    REQUIRE(Take(look));
    CHECK(look == Parse("pattern=sharp"));
    CHECK(Settings::values.screen_look.GetValue() == "pattern=sharp");

    // Settings that were changed meanwhile show at the end
    Try(tried);
    REQUIRE(Take(look));
    Settings::values.screen_look.SetValue("pattern=crt");
    ShowSetting();
    CHECK_FALSE(Take(look));
    EndTrial();
    REQUIRE(Take(look));
    CHECK(look == Parse("pattern=crt"));
}

TEST_CASE("Screen look: the hotkey goes through all of them", "[fusion][look]") {
    ScreenLook look;
    for (std::size_t i = 1; i < ReadyLooks.size(); ++i) {
        look = NextLook(look, {});
        CHECK(look == ReadyLooks[i].look);
    }
    CHECK(IsOff(NextLook(look, {})));

    // The player's own one comes last and is not lost
    const ScreenLook own = Parse("pattern=lcd gap=30");
    CHECK(NextLook(look, own) == own);
    CHECK(IsOff(NextLook(own, own)));
    CHECK(NextLook({}, own) == ReadyLooks[1].look);
}

TEST_CASE("Screen look: the Android app has the same ready looks", "[fusion][look]") {
    // After a change here, change src/android/app/src/main/java/org/citra/citra_emu/fusion/
    // ScreenLooks.kt too. tools/checks/android_settings.py compares both.
    constexpr std::array<std::string_view, ReadyLooks.size()> AndroidTexts{
        "off",
        "pattern=lcd colors=original",
        "pattern=panel colors=3ds strength=80 gap=18",
        "pattern=none colors=3ds",
        "pattern=crt colors=original",
        "pattern=sharp colors=original",
        "pattern=none colors=original sat=130 contrast=108",
        "pattern=none colors=original sat=0 contrast=110",
    };
    for (std::size_t i = 0; i < AndroidTexts.size(); ++i) {
        CHECK(ToText(ReadyLooks[i].look) == AndroidTexts[i]);
    }
}

TEST_CASE("Screen look: from one thread to the other", "[fusion][look]") {
    KeepSettings keep;
    ScreenLook look;

    Show("pattern=crt");
    REQUIRE(Take(look));
    REQUIRE(look == Parse("pattern=crt"));
    REQUIRE_FALSE(Take(look));
    Show("off");
    REQUIRE(Take(look));
    REQUIRE(IsOff(look));

    // The setting shows only when it is told to.
    Settings::values.screen_look.SetValue("pattern=lcd gap=30");
    REQUIRE_FALSE(Take(look));
    ShowSetting();
    REQUIRE(Take(look));
    REQUIRE(ToText(look) == "pattern=lcd colors=original gap=30");

    // System::ApplySettings is where all settings come through, also without a game.
    Settings::values.screen_look.SetValue("pattern=sharp");
    Core::System system;
    system.ApplySettings();
    REQUIRE(Take(look));
    REQUIRE(look.pattern == Pattern::Sharp);

    // A program whose emulation thread sleeps hears of it. By then the look is there.
    int heard = 0;
    OnShow([&] {
        ++heard;
        Take(look);
    });
    Show("pattern=panel");
    CHECK(heard == 1);
    CHECK(look.pattern == Pattern::Panel);
    Try(Parse("pattern=lcd"));
    CHECK(heard == 2);
    CHECK(look.pattern == Pattern::Lcd);
    EndTrial();
    CHECK(heard == 3);
    CHECK(look.pattern == Pattern::Panel);
    OnShow({});
    Show("off");
    CHECK(heard == 3);

    // Never a mix of two looks, and in the end the last one.
    const std::array<std::string, 2> texts{
        "pattern=lcd colors=3ds strength=1 gap=10 sat=10 warm=-10",
        "pattern=crt colors=new3dsxl strength=99 gap=40 sat=190 warm=90"};
    const std::array<ScreenLook, 2> looks{Parse(texts[0]), Parse(texts[1])};
    Show(texts[0]);
    REQUIRE(Take(look));
    std::atomic_bool is_enough{false};
    std::thread window{[&] {
        while (!is_enough) {
            Show(texts[1]);
            Show(texts[0]);
        }
        Show(texts[1]);
    }};
    int changes = 0;
    bool is_whole = true;
    const auto start = std::chrono::steady_clock::now();
    while (changes < 1000 && std::chrono::steady_clock::now() - start < std::chrono::seconds{30}) {
        changes += Take(look) ? 1 : 0;
        is_whole = is_whole && (look == looks[0] || look == looks[1]);
    }
    is_enough = true;
    window.join();
    CHECK(is_whole);
    // It ends at 1,000. A busy computer sees fewer in the time that it has.
    CHECK(changes >= 100);
    Take(look);
    CHECK(look == looks[1]);
}

#ifdef ENABLE_VULKAN
TEST_CASE("Screen look: the shaders are right for all renderers", "[fusion][look]") {
    REQUIRE(glslang::InitializeProcess());
    struct Variant {
        std::string_view name;
        std::string_view preamble;
        EProfile profile;
        int version;
        EShMessages messages;
    };
    const std::array<Variant, 3> variants{{
        {"Vulkan", "#version 450 core\n", ECoreProfile, 450,
         static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules)},
        {"OpenGL", "#version 430 core\n", ECoreProfile, 430, EShMsgDefault},
        {"OpenGL ES", "#version 320 es\n", EEsProfile, 320, EShMsgDefault},
    }};
    for (const auto& [name, source] :
         {std::pair{"screen_look.frag", HostShaders::SCREEN_LOOK_FRAG},
          std::pair{"screen_shrink.frag", HostShaders::SCREEN_SHRINK_FRAG}}) {
        for (const Variant& variant : variants) {
            const std::string code = std::string{variant.preamble} + std::string{source};
            const char* text = code.c_str();
            glslang::TShader shader{EShLangFragment};
            shader.setStrings(&text, 1);
            const bool is_right = shader.parse(GetDefaultResources(), variant.version,
                                               variant.profile, false, false, variant.messages);
            INFO(variant.name << ", " << name << ": " << shader.getInfoLog());
            CHECK(is_right);
            glslang::TProgram program;
            program.addShader(&shader);
            REQUIRE(program.link(variant.messages));

            // The numbers are where the program puts them.
            if (name != "screen_look.frag") {
                continue;
            }
            REQUIRE(program.buildReflection());
            REQUIRE(program.getNumUniformBlocks() == 1);
            CHECK(program.getUniformBlock(0).size == static_cast<int>(sizeof(LookBlock)));
            const auto offset_of = [&program](const char* member) {
                const int index = program.getReflectionIndex(member);
                return index < 0 ? -1 : program.getUniform(index).offset;
            };
            CHECK(offset_of("kind") == offsetof(LookBlock, kind));
            CHECK(offset_of("place") == offsetof(LookBlock, place));
            CHECK(offset_of("cells") == offsetof(LookBlock, cells));
            CHECK(offset_of("shown") == offsetof(LookBlock, shown));
            CHECK(offset_of("pixel") == offsetof(LookBlock, pixel));
            CHECK(offset_of("tube") == offsetof(LookBlock, tube));
            CHECK(offset_of("tint") == offsetof(LookBlock, tint));
            CHECK(offset_of("mixing") == offsetof(LookBlock, mixing));
            CHECK(offset_of("gammas") == offsetof(LookBlock, gammas));
        }
    }
    glslang::FinalizeProcess();
}
#endif
