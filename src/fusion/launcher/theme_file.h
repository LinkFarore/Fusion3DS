// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "fusion/launcher/sound.h"

namespace Fusion::Launcher {

struct Color {
    u8 r = 0;
    u8 g = 0;
    u8 b = 0;
    u8 a = 255;
};

/// RGB, 8 bits each, rows from the top without padding. Only the part that a 3DS shows.
struct Picture {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> rgb;

    bool Empty() const {
        return rgb.empty();
    }
};

/// The HOME Menu theme of a 3DS (body_LZ.bin). Parts that a theme leaves as they are on the console
/// are missing here.
struct ConsoleTheme {
    enum class Draw : u32 { None = 0, Color = 1, ColorAndPattern = 2, Picture = 3 };
    enum class TopFrame : u32 { Scroll = 0, Single = 1, SlowScroll = 3 };
    enum class BottomFrame : u32 { Scroll = 0, Single = 1, Flip = 2, SlowScroll = 3, Bounce = 4 };
    enum class TitleText : u32 { Default = 0, Colored = 1, Hidden = 2 };

    struct Cursor {
        Color dark, main, light, glow;
    };
    struct Shaded {
        Color dark, main, light, shadow;
    };
    struct Arrow {
        Color border, normal, pressed;
    };
    struct Button {
        float text_shadow_position = 0;
        Color dark, main, light, shadow, glow, text_shadow, text, text_selected;
    };
    struct Title {
        Color main, light, shadow, text;
    };
    struct Outer {
        Color dark, main, light;
    };
    struct BottomCorner {
        Color dark, main, light, shadow, icon_main, icon_light, icon_text;
    };
    struct TopCorner {
        Color main, light, shadow, text;
    };
    struct Demo {
        Color main, text;
    };
    struct TopColor {
        Color color;
        // 0 to 255
        u8 gradient = 0;
        u8 pattern_opacity = 0;
        u8 alternate_opacity = 0; ///< Only with Draw::ColorAndPattern
        u8 gradient_color = 0;    ///< Only with Draw::ColorAndPattern
    };

    u8 preferred_rows = 0; ///< 0: none, otherwise 1 to 6 rows of tiles

    Draw top_draw = Draw::None;
    TopFrame top_frame = TopFrame::Single;
    std::optional<TopColor> top_color;
    Picture top;         ///< 412x240 or 1008x240. 64x64 grey with ColorAndPattern.
    Picture top_pattern; ///< 64x64 grey, only with ColorAndPattern, and optional there

    Draw bottom_draw = Draw::None;
    BottomFrame bottom_frame = BottomFrame::Single;
    Picture bottom; ///< 320x240, 1008x240, or 960x240 (three pictures side by side)

    std::optional<Cursor> cursor;
    std::optional<Shaded> folder;
    std::optional<Shaded> file; ///< The frame of a tile
    std::optional<Shaded> arrow_button;
    std::optional<Arrow> arrow;
    std::optional<Button> open_button;
    std::optional<Button> close_button;
    TitleText title_text = TitleText::Default;
    std::optional<Title> title;
    std::optional<Shaded> bottom_inner;
    std::optional<Outer> bottom_outer;
    std::optional<Shaded> folder_background;
    std::optional<Button> folder_arrow;
    std::optional<BottomCorner> bottom_corner;
    std::optional<TopCorner> top_corner;
    std::optional<Demo> demo;

    Picture folder_closed; ///< 74x64
    Picture folder_open;   ///< 82x64
    Picture file_large;    ///< 36x72: the right half of a tile, the left one is its mirror picture
    Picture file_small;    ///< 25x50: the same for small tiles

    bool uses_music = false;
    /// Effects and their volumes, and the volume of the music. The music itself is in another file.
    SoundBank sounds;
};

/// Undoes LZ11 compression. Data that is not compressed (a body starts with 1) comes back as it is.
std::optional<std::vector<u8>> DecompressLZ11(std::span<const u8> data);

/// Reads body_LZ.bin, compressed or not.
std::optional<ConsoleTheme> ParseThemeBody(std::span<const u8> data);

/// A theme as it was found in a file: its parts, not decoded yet.
struct ThemePackage {
    std::string name;        ///< UTF-8, from info.smdh, the title's list of themes or the file name
    std::string author;      ///< UTF-8, may be empty
    std::string description; ///< UTF-8, may be empty
    std::vector<u8> body;    ///< body_LZ.bin
    std::vector<u8> music;   ///< bgm.bcstm, may be empty
    std::vector<u8> info;    ///< info.smdh, may be empty
    std::vector<u8> preview; ///< preview.png, may be empty
};

enum class ThemeFileError {
    None,
    NotFound,  ///< Cannot be opened or read
    NotATheme, ///< Holds no theme
    Encrypted, ///< Holds a title that is still encrypted
    Damaged,   ///< Holds a theme that cannot be read
};

struct ThemeFileResult {
    ThemeFileError error = ThemeFileError::None;
    std::vector<ThemePackage> themes; ///< Theme titles from the console can hold more than one
    int damaged = 0;                  ///< Themes that cannot be read, also beside good ones
};

/// Finds the themes in what a player may have: a folder or zip with body_LZ.bin in it (homebrew
/// themes), body_LZ.bin itself, a dump of the console's saved theme (BodyCache.bin with
/// BgmCache.bin), or a decrypted theme title (.cia, .cci, .3ds, .cxi, .app). `path` is UTF-8.
ThemeFileResult OpenThemeFile(const std::string& path);

struct ThemeNames {
    std::string name;
    std::string author;
};

/// Only the names of an unpacked theme, which takes a lot less than OpenThemeFile(). `folder` is
/// UTF-8.
ThemeNames ReadThemeNames(const std::string& folder);

} // namespace Fusion::Launcher
