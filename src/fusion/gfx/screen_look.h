// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include "common/common_types.h"
#include "common/math_util.h"

namespace Layout {
struct FramebufferLayout;
}

/**
 * How the finished picture of the console's screens looks in the window: a pattern such as an LCD
 * grid, and colors. This part holds the looks and their numbers and needs no graphics API.
 * host_shaders/screen_look.frag draws them, and screen_look_reference.h does the same in C++ for
 * tests.
 *
 * A look is kept as text in Settings::values.screen_look: "off", or for example
 * "pattern=lcd colors=3ds gap=18".
 */
namespace Fusion::Look {

// ---- What a look is ----

enum class Pattern : u8 {
    None,
    Sharp, ///< The console's own pixels with clean edges
    Lcd,   ///< The same with a grid between them
    Panel, ///< Red, green and blue lines in each pixel, as on the console's upper screen
    Crt,   ///< Scan lines, phosphor stripes, curved glass and glow
};

enum class Colors : u8 {
    Original,
    Console,  ///< Close to a real 3DS. Grays stay neutral
    Measured, ///< The same as it was measured, which turns grays a little blue
    New3dsXl, ///< A New 3DS XL with an IPS screen, as measured
};

enum class Slider : u8 {
    Strength,
    Gap,
    Keep,
    Detail,
    Scan,
    Mask,
    Curve,
    Glow,
    ColorStrength,
    Saturation,
    Brightness,
    Contrast,
    Warmth,
};

/// A pattern or a kind of colors, in the order of its enum.
struct Choice {
    const char* name;  ///< In the text of a look
    const char* label; ///< For people
};

inline constexpr std::array<Choice, 5> Patterns{{
    {"none", "None"},
    {"sharp", "Sharp pixels"},
    {"lcd", "LCD grid"},
    {"panel", "3DS panel"},
    {"crt", "CRT"},
}};

inline constexpr std::array<Choice, 4> ColorKinds{{
    {"original", "Original"},
    {"3ds", "3DS"},
    {"measured", "3DS, as measured"},
    {"new3dsxl", "New 3DS XL, as measured"},
}};

struct SliderInfo {
    Slider slider;
    const char* name;  ///< In the text of a look
    const char* label; ///< For people
    int min;
    int max;
    int step;
    int start;
    u8 patterns;     ///< Bit n: it belongs to the pattern n. 0: it is about colors
    bool is_percent; ///< Whether to show a % after the number
};

namespace Detail {
constexpr u8 For(std::initializer_list<Pattern> patterns) {
    u8 bits = 0;
    for (const Pattern pattern : patterns) {
        bits |= static_cast<u8>(1 << static_cast<int>(pattern));
    }
    return bits;
}
inline constexpr u8 Pixels = For({Pattern::Lcd, Pattern::Panel});
inline constexpr u8 Tube = For({Pattern::Crt});
} // namespace Detail

/// All sliders, in the order of their enum.
inline constexpr std::array<SliderInfo, 13> Sliders{{
    {Slider::Strength, "strength", "Strength", 0, 100, 1, 70, Detail::Pixels, true},
    {Slider::Gap, "gap", "Gap between pixels", 5, 45, 1, 22, Detail::Pixels, true},
    {Slider::Keep, "keep", "Keep the brightness", 0, 100, 1, 90, Detail::Pixels, true},
    {Slider::Detail, "detail", "Keep the extra resolution", 0, 100, 1, 0, Detail::Pixels, true},
    {Slider::Scan, "scan", "Scanline depth", 0, 100, 1, 75, Detail::Tube, true},
    {Slider::Mask, "mask", "Phosphor stripes", 0, 100, 1, 25, Detail::Tube, true},
    {Slider::Curve, "curve", "Curved glass", 0, 100, 1, 25, Detail::Tube, true},
    {Slider::Glow, "glow", "Glow", 0, 100, 1, 30, Detail::Tube, true},
    {Slider::ColorStrength, "colstr", "Console colors", 0, 100, 1, 100, 0, true},
    {Slider::Saturation, "sat", "Saturation", 0, 200, 1, 100, 0, true},
    {Slider::Brightness, "bright", "Brightness", 50, 150, 1, 100, 0, true},
    {Slider::Contrast, "contrast", "Contrast", 50, 150, 1, 100, 0, true},
    {Slider::Warmth, "warm", "Warmth", -100, 100, 1, 0, 0, false},
}};

/// A look. A new one is "off". Values are inside the limits of their sliders.
struct ScreenLook {
    Pattern pattern = Pattern::None;
    Colors colors = Colors::Original;
    /// In the order of Sliders.
    std::array<s16, Sliders.size()> values = [] {
        std::array<s16, Sliders.size()> start{};
        for (std::size_t i = 0; i < start.size(); ++i) {
            start[i] = static_cast<s16>(Sliders[i].start);
        }
        return start;
    }();

    constexpr s16& operator[](Slider slider) {
        return values[static_cast<std::size_t>(slider)];
    }
    constexpr s16 operator[](Slider slider) const {
        return values[static_cast<std::size_t>(slider)];
    }
    bool operator==(const ScreenLook&) const = default;
};

/// Reads a look. Words that it does not know are left out, so broken text is "off". Never throws.
ScreenLook Parse(std::string_view text);

/// Whether a text says anything about a look, "off" included. Otherwise Parse returns "off" because
/// it found nothing, which menus should say after somebody has pasted a text.
bool HasLook(std::string_view text);

/// "off", or the pattern, the colors and all values that differ from their start. At most 160
/// characters, only a-z, 0-9, '=', '-' and spaces. Parse gives the same look again.
std::string ToText(const ScreenLook& look);

/// Whether the picture stays as it is, so that the usual shader can draw it.
bool IsOff(const ScreenLook& look);

/// Whether a slider does something with the pattern and colors of a look. Menus hide the others.
bool Applies(const ScreenLook& look, Slider slider);

// ---- The ready looks ----

struct ReadyLook {
    const char* id; ///< Stays the same in all versions
    const char* name;
    const char* description;
    ScreenLook look;
};

namespace Detail {
constexpr ScreenLook Mix(Pattern pattern, Colors colors,
                         std::initializer_list<std::pair<Slider, int>> values = {}) {
    ScreenLook look;
    look.pattern = pattern;
    look.colors = colors;
    for (const auto& [slider, value] : values) {
        look[slider] = static_cast<s16>(value);
    }
    return look;
}
} // namespace Detail

/// The looks to choose from, in the order of the menus. The first one is "off".
inline constexpr std::array<ReadyLook, 8> ReadyLooks{{
    {"off", "Off", "The picture without any change.", {}},
    {"lcd", "LCD grid", "A soft grid between the console's own pixels, like on a handheld.",
     Detail::Mix(Pattern::Lcd, Colors::Original)},
    {"panel", "3DS panel",
     "Red, green and blue lines in each pixel and colors close to a real 3DS screen.",
     Detail::Mix(Pattern::Panel, Colors::Console, {{Slider::Strength, 80}, {Slider::Gap, 18}})},
    {"colors", "3DS colors", "Colors close to those of a real 3DS screen, without a pattern.",
     Detail::Mix(Pattern::None, Colors::Console)},
    {"crt", "CRT", "Like an old TV: scan lines, a soft glow and slightly curved glass.",
     Detail::Mix(Pattern::Crt, Colors::Original)},
    {"sharp", "Sharp pixels", "The console's own pixels with clean edges at any size.",
     Detail::Mix(Pattern::Sharp, Colors::Original)},
    {"vivid", "Vivid", "Stronger colors and a little more contrast.",
     Detail::Mix(Pattern::None, Colors::Original,
                 {{Slider::Saturation, 130}, {Slider::Contrast, 108}})},
    {"mono", "Black and white", "Only shades of gray, with a little more contrast.",
     Detail::Mix(Pattern::None, Colors::Original,
                 {{Slider::Saturation, 0}, {Slider::Contrast, 110}})},
}};

/// What menus call a look that is none of the ready ones.
inline constexpr const char* OwnLookName = "Your own";

/// The ready look that gives the same picture, or nullptr for "Your own".
const ReadyLook* FindReady(const ScreenLook& look);

// ---- From the window's thread to the emulation thread ----

/// Shows a look from the next picture on, also while a game runs. For the thread of the window, or
/// any other. This does not change the setting, and ShowSetting brings the setting's look back.
/// While a look is tried out, that one stays until EndTrial.
void Show(std::string_view text);

/// Shows the look of the setting. Called by System::ApplySettings, so that the settings dialog, a
/// game's own settings and a reload on Android need nothing else. Only for the thread that writes
/// the settings, as the setting is a string.
void ShowSetting();

/// Has a function called after each Show, Try and EndTrial, from the same thread. For a program
/// whose emulation thread sleeps while the game is paused: it can wake it up, and
/// RendererBase::Redraw then shows the look.
void OnShow(std::function<void()> callback);

/// Tries a look out: it shows until EndTrial, also if the settings are applied meanwhile, and the
/// setting stays as it is. So a look that nobody has kept cannot get into a file. For the window
/// that chooses looks while a game runs and for hotkeys, on any thread.
void Try(const ScreenLook& look);

/// Brings the look of the setting back, as ShowSetting has last seen it.
void EndTrial();

/// The look that is tried out, if there is one.
std::optional<ScreenLook> Tried();

/// The look that shows now.
ScreenLook Shown();

/// The look that a hotkey goes to from `look`: through the ready ones, then the one that is kept if
/// it is none of them, and then from the start.
ScreenLook NextLook(const ScreenLook& look, const ScreenLook& kept);

/// For the emulation thread, once for each refresh: puts the look to show in `look` and returns
/// true if it is another one. Never waits: while the other side is just writing, `look` stays and
/// the next call gets the new one.
bool Take(ScreenLook& look);

/// For the renderers: the driver could not draw a look, so all of them stay off as long as the
/// renderer is there. Each new renderer starts with false.
void SetDriverFailed(bool failed);

/// Whether that has happened to the last renderer. Menus should say so. For any thread.
bool DriverFailed();

// ---- Whether the picture is large enough for a pattern ----

/// Pixels of a screen of the console.
struct Cells {
    u32 width;
    u32 height;
};

/// 400, 427 or 560 by 240 for the upper screen, 320 by 240 for the lower one.
Cells CellsOf(bool is_bottom_screen);

/// How many monitor pixels a pixel of the console needs for all of a pattern. 0 if it needs none.
float PixelsNeeded(Pattern pattern);

/// How much of a pattern is left at a number of monitor pixels, from 0 to 1. A pattern fades out
/// when it gets too few, because it would make false stripes.
float PatternLeft(Pattern pattern, float pixels);

/// How many monitor pixels a pixel of the console gets in a window, on the larger screen.
float PixelsPerCell(const Layout::FramebufferLayout& layout);

/// False if so little of the pattern is left that menus should say so.
bool HasRoom(const ScreenLook& look, float pixels);

/// The scale that a screenshot or a video needs at least, so that the pattern that is shown just
/// now has room. 1 if there is none. For any thread.
u32 ScaleNeeded();

// ---- The numbers for the shaders ----

/// Where a screen of the console is and how it is shown.
struct ShownScreen {
    Cells cells;
    /// Its place in the texture, as the renderers' ScreenInfo has it. The texture is turned: its u
    /// goes down the screen, from `bottom` to `top`, and its v goes along it, from `left` to
    /// `right`.
    Common::Rectangle<f32> texcoords;
    /// Its size in monitor pixels along the console's own width and height. In DrawSingleScreen
    /// of both renderers these are `w` and `h` after the switch.
    f32 width;
    f32 height;
};

/// The uniform block of screen_look.frag (std140), at binding 2 on Vulkan and 3 on OpenGL. The full
/// picture is at binding 0 and the small one at 1. The vertex shader is that of the usual picture.
struct LookBlock {
    std::array<s32, 4> kind;    ///< Pattern, whether the colors change
    std::array<f32, 4> place;   ///< Start in the texture (v, u) and cells for each step in it
    std::array<f32, 4> cells;   ///< Width and height in cells, monitor pixels for one cell
    std::array<f32, 4> shown;   ///< How much of the pattern is left along and down, colstr
    std::array<f32, 4> pixel;   ///< strength, gap, keep, detail
    std::array<f32, 4> tube;    ///< scan, mask, curve, glow
    std::array<f32, 4> tint;    ///< sat, bright, contrast, warm
    std::array<f32, 12> mixing; ///< Three columns of the color matrix, each with one unused
    std::array<f32, 44> gammas; ///< Exponents for 0, 0.1 ... 1 of red, green, blue, one unused
};
static_assert(sizeof(LookBlock) == 336);

LookBlock MakeLookBlock(const ScreenLook& look, const ShownScreen& screen);

/// The small picture that the patterns read beside the full one: one texel for each pixel of the
/// console, upright, with smaller levels for the glow. Returns how many levels a look needs: 0 for
/// no small picture at all, 1, or 5.
u32 LevelsNeeded(const ScreenLook& look);

/// The numbers of screen_shrink.frag, which goes with full_screen_triangle.vert: push constants on
/// Vulkan, on OpenGL uniforms, six vec2 at the locations 0 to 5.
struct ShrinkBlock {
    std::array<f32, 2> tex_scale{1.0f, 1.0f}; ///< For the vertex shader. Not used
    std::array<f32, 2> tex_offset{};          ///< The same
    std::array<f32, 2> origin;                ///< Texture coordinates of the upper left corner
    std::array<f32, 2> along;                 ///< The way to the upper right corner
    std::array<f32, 2> down;                  ///< The way to the lower left corner
    std::array<f32, 2> size;                  ///< Width and height of the picture that is drawn
};
static_assert(sizeof(ShrinkBlock) == 48);

/// For level 0, which is as large as `cells`.
ShrinkBlock MakeShrinkBlock(const Common::Rectangle<f32>& texcoords, Cells cells);

/// For level 1 and up, which are drawn from the one before.
ShrinkBlock MakeShrinkBlock(Cells cells, u32 level);

/// The size of a level: half as large each time, rounded down, and at least 1.
Cells LevelSize(Cells cells, u32 level);

} // namespace Fusion::Look
