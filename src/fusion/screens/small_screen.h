// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include "common/common_types.h"
#include "common/math_util.h"

// Headers of Windows (rpcndr.h) make this name a macro for char
#undef small

// Playing on one screen: the small screen of the Overlay layout goes where the player drags it, or
// beside the big picture. This is only arithmetic. The windows give it the mouse, and
// core/frontend/framebuffer_layout.cpp makes a layout of it.
//
// All positions are pixels of the window with the console held normally. If it is held by its side,
// the caller turns them.
namespace Fusion::SmallScreen {

using Rect = Common::Rectangle<u32>;

/// Where the player wants the small screen. It fits windows of any size and shape.
struct Place {
    enum class Kind : u8 {
        Usual, ///< Not moved: "Small Screen Position" and the proportion decide
        Free,  ///< On top of the big picture
        Left,  ///< Beside it, so that nothing is covered
        Right,
    };
    Kind kind = Kind::Usual;
    /// Only for Free, 0 to 1: how much of the room that is left lies before it. With 1 it touches
    /// the right or the lower edge in every window.
    float x = 1.0f;
    float y = 1.0f;
    /// For Free: its height, compared to the window's. Beside the picture: its width, compared to
    /// the window's.
    float size = 0.4f;
    /// In percent
    int opacity = 100;

    [[nodiscard]] bool IsBeside() const {
        return kind == Kind::Left || kind == Kind::Right;
    }
    bool operator==(const Place&) const = default;
};

constexpr int LeastOpacity = 20;

/// The text of the setting, such as "x=9850 y=9700 size=4000 opacity=80", "beside=right size=2600"
/// or "usual". The numbers are ten-thousandths. What it does not know is skipped, and numbers
/// outside of their limits are moved into them. Gives nothing if there is no place in it at all.
std::optional<Place> Parse(std::string_view text);
std::string ToText(const Place& place);

/// The window and both screens as the console has them
struct Space {
    u32 width;
    u32 height;
    u32 big_width;
    u32 big_height;
    u32 small_width;
    u32 small_height;
    bool whole_numbers = false; ///< The big picture grows only by whole numbers
};

struct Screens {
    Rect big;
    Rect small;
};

/// Not for Kind::Usual.
Screens Arrange(const Space& space, const Place& place);

/// How wide a picture has to be for both screens beside each other, with the big one in this size
u32 WidthBeside(const Space& big, const Place& place);

/// The place where Arrange puts the small screen onto this one, give or take a pixel. The opacity
/// is not touched.
Place PlaceOf(const Space& space, const Rect& small);

/// Beside the picture, as wide as fits without making the picture smaller, but never tiny.
Place Beside(const Space& space, Place::Kind side);

enum class Grip : u8 {
    None,
    Move,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
    Edge, ///< Between the small screen and the picture beside it
};

/// What the player can take hold of
struct Handles {
    Rect bar;
    /// In the order of Grip. If the small screen is beside the picture, only the first one is used,
    /// for Grip::Edge.
    std::array<Rect, 4> corners;
    bool is_beside = false;

    [[nodiscard]] Grip At(s32 x, s32 y, float scale) const;
};

/// `scale` is how many pixels the window has for one of the system's.
Handles HandlesOf(const Space& space, const Place& place, const Rect& small, float scale);

/// Whether the mouse is so near to the small screen that its handles should show. If that is the
/// touch screen, it belongs to the game: on it, the handles only stay if the mouse is on one of
/// them and came from outside, so that they show already.
bool IsNear(const Handles& handles, const Rect& small, s32 x, s32 y, float scale, bool is_touch,
            bool is_shown);

/// A rectangle in one color that is drawn over the picture
struct Mark {
    Rect rect;
    u32 color; ///< 0xRRGGBB
    bool operator==(const Mark&) const = default;
};

struct Marks {
    std::array<Mark, 24> marks{};
    u32 count = 0;

    void Add(const Rect& rect, u32 color) {
        if (count < marks.size() && rect.left < rect.right && rect.top < rect.bottom) {
            marks[count++] = {rect, color};
        }
    }
    [[nodiscard]] const Mark* begin() const {
        return marks.data();
    }
    [[nodiscard]] const Mark* end() const {
        return marks.data() + count;
    }
    bool operator==(const Marks&) const = default;
};

/// The handles as they are drawn. With a side, also where the small screen goes there.
Marks MarksOf(const Space& space, const Place& place, const Rect& small,
              std::optional<Place::Kind> side, float scale);

/// From the press of the button to its release
class Drag {
public:
    /// `small` is where the small screen is now, also for Kind::Usual.
    Drag(const Space& space, const Place& place, const Rect& small, Grip grip, s32 x, s32 y,
         float scale);

    /// Where the small screen is with the mouse there. The mouse can be outside of the window.
    Place To(s32 x, s32 y);

    /// Whether it goes beside the picture, and on which side, if the button is released now
    [[nodiscard]] std::optional<Place::Kind> Side() const {
        return side;
    }
    /// The place after the release
    [[nodiscard]] Place End() const;

    /// Whether the mouse has moved so far that this is no click
    [[nodiscard]] bool HasMoved() const {
        return has_moved;
    }

private:
    Space space;
    Place start;
    Place now;
    Rect small;
    Rect big;
    Grip grip;
    s32 start_x;
    s32 start_y;
    float scale;
    bool has_moved = false;
    std::optional<Place::Kind> side;
};

} // namespace Fusion::SmallScreen
