// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "common/math_util.h"

// Playing on one screen: parts of a screen, such as a map or a button of the lower one, that lie on
// the big picture of the Overlay layout. This is only the text of the setting and the arithmetic.
// core/frontend/framebuffer_layout.cpp puts the pieces into the layout, and the renderers draw each
// one as the whole screen at the piece's size, of which only the piece may be seen.
//
// All positions are pixels of the window with the console held normally. If it is held by its side,
// the caller turns them.
namespace Fusion::Pieces {

using Rect = Common::Rectangle<u32>;

enum class Corner : u8 {
    TopLeft,
    Top,
    TopRight,
    Left,
    Middle,
    Right,
    BottomLeft,
    Bottom,
    BottomRight,
};

struct Piece {
    /// The part of the screen, in the console's pixels: 320 x 240, or 400 x 240 for the upper one
    Rect from{0, 0, 32, 32};
    bool is_upper = false;
    /// This point of the piece lies on the same point of the picture, or of the window
    Corner corner = Corner::TopLeft;
    /// The window can be wider or higher than the picture.
    bool is_in_window = false;
    /// How far away from there, in hundredths of the console's pixels in the big picture
    s32 x = 0;
    s32 y = 0;
    /// In ten-thousandths. With 10000 its pixels are as large as those of the big picture.
    s32 size = 10000;
    /// In percent. With 0 it is only a place to tap.
    s32 opacity = 100;
    /// Whether taps on it reach the game. Only pieces of the lower screen can do that.
    bool takes_taps = true;
    /// After a tap, the player is on this page, counted from 1. With 0 nothing changes. So a button
    /// that opens a menu of the game can bring the whole lower screen along.
    u32 next_page = 0;

    bool operator==(const Piece&) const = default;
};

/// What is on the big picture at a time. The player can go from page to page.
struct Page {
    std::string name;
    /// Which screen has to be the big one. If the player swaps them, the page is not shown.
    bool is_lower_big = false;
    /// Whether the whole small screen is left out while the pieces are there
    bool hides_small_screen = false;
    /// Later ones are on top.
    std::vector<Piece> pieces;

    bool operator==(const Page&) const = default;
};

using Pages = std::vector<Page>;

constexpr std::size_t MostPieces = 16; ///< In a page
constexpr std::size_t MostPages = 8;

/// The text of the setting, with a | between its parts:
///   page=Map small=hidden | lower=54:13:128:168 at=bottom-right x=-400 y=-400 | upper=...
/// or "none". What it does not know is skipped, and numbers outside of their limits are moved into
/// them. Gives nothing if there is not a single piece in it.
std::optional<Pages> Parse(std::string_view text);
std::string ToText(const Pages& pages);

/// A piece in a window
struct Shown {
    Rect rect;
    /// Where the whole screen would lie at this size. Most of it can be outside of the window.
    Common::Rectangle<float> screen;
    float opacity = 1.0f;
    bool is_upper = false;
    bool takes_taps = false;
    u32 next_page = 0;

    bool operator==(const Shown&) const = default;
};

/// They are a part of the layout, which two threads copy, so they have a fixed size.
struct ShownPieces {
    std::array<Shown, MostPieces> pieces{};
    u32 count = 0;

    void Add(const Shown& piece) {
        if (count < pieces.size()) {
            pieces[count++] = piece;
        }
    }
    [[nodiscard]] const Shown* begin() const {
        return pieces.data();
    }
    [[nodiscard]] const Shown* end() const {
        return pieces.data() + count;
    }
    /// The uppermost one there that does something when it is tapped
    [[nodiscard]] const Shown* At(float x, float y) const;
    /// Whether the player sees a piece there
    [[nodiscard]] bool IsSeenAt(float x, float y) const;
    [[nodiscard]] bool Has(bool is_upper) const;

    bool operator==(const ShownPieces&) const = default;
};

struct Space {
    Rect window;
    Rect picture;
    /// How many of the console's pixels the picture has from top to bottom
    u32 picture_height = 240;
    /// How wide the upper screen is drawn. Games in a wide picture have more than 400.
    u32 upper_width = 400;
};

/// The piece never leaves the window, so in a very small one it can become smaller.
Shown Arrange(const Space& space, const Piece& piece);

/// The other way round: the piece, but at this place in the window and as high as the rectangle. It
/// holds on to what is nearest there, so that it keeps its place in windows of other shapes: an
/// edge or the middle of the picture, or of the window if it is not all in the picture.
Piece Placed(const Space& space, Piece piece, const Rect& rect);

/// Moves a rectangle of the window a little, so that it lies at an edge or in the middle of the
/// window or the picture, a small gap away from an edge, or in line with one of the others.
Rect Snapped(const Space& space, const Rect& rect, const std::vector<Rect>& others, float distance);

/// Which page the player has chosen. A new game starts with the first.
u32 CurrentPage();
void ShowPage(u32 page);

/// The page to show: the one at this place, or the next one for the screen that is the big one now.
/// Gives nothing if there is none.
std::optional<u32> FindPage(const Pages& pages, u32 from, bool is_lower_big);

} // namespace Fusion::Pieces
