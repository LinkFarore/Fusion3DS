// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fmt/format.h>
#include "fusion/screens/small_screen.h"

namespace Fusion::SmallScreen {

namespace {

constexpr float Whole = 10000.0f;

constexpr float LeastFree = 0.15f;
constexpr float MostFree = 0.95f;
constexpr float LeastBeside = 0.12f;
constexpr float MostBeside = 0.5f;
/// Of the window's width, if the picture leaves less room than this
constexpr float UsualBeside = 0.26f;

/// In pixels of the system
constexpr float BarHeight = 18.0f;
constexpr float CornerSize = 10.0f;
constexpr float SnapDistance = 10.0f;
constexpr float SideDistance = 8.0f;
constexpr float ClickDistance = 4.0f;
constexpr float Reach = 8.0f;
constexpr float NearDistance = 28.0f;
constexpr float EdgeGripHeight = 44.0f;
constexpr float FrameWidth = 2.0f;

constexpr u32 Blue = 0x1558C9;
constexpr u32 White = 0xFFFFFF;

s32 Pixels(float size, float scale, s32 least = 1) {
    return std::max(static_cast<s32>(std::lround(size * scale)), least);
}

float Limit(const Place& place, float size) {
    return place.IsBeside() ? std::clamp(size, LeastBeside, MostBeside)
                            : std::clamp(size, LeastFree, MostFree);
}

int ToNumber(float value) {
    return static_cast<int>(std::lround(value * Whole));
}

/// The largest rectangle with the shape of width x height that fits into room_x x room_y
std::pair<float, float> Fit(float room_x, float room_y, u32 width, u32 height,
                            bool whole_numbers = false) {
    float scale = std::min(room_x / width, room_y / height);
    if (whole_numbers && scale >= 1.0f) {
        // Half a pixel too little is only the rounding of the room
        scale = std::floor(std::min((room_x + 0.5f) / width, (room_y + 0.5f) / height));
    }
    return {width * scale, height * scale};
}

Rect MakeRect(float left, float top, float width, float height, const Space& space) {
    const u32 w = std::clamp(static_cast<u32>(std::lround(width)), 1u, space.width);
    const u32 h = std::clamp(static_cast<u32>(std::lround(height)), 1u, space.height);
    const u32 x = std::min(static_cast<u32>(std::lround(std::max(left, 0.0f))), space.width - w);
    const u32 y = std::min(static_cast<u32>(std::lround(std::max(top, 0.0f))), space.height - h);
    return {x, y, x + w, y + h};
}

bool IsIn(const Rect& rect, s32 x, s32 y, s32 grow = 0) {
    return x >= static_cast<s32>(rect.left) - grow && x < static_cast<s32>(rect.right) + grow &&
           y >= static_cast<s32>(rect.top) - grow && y < static_cast<s32>(rect.bottom) + grow;
}

/// A small rectangle around a point, but inside of the window
Rect Around(s32 x, s32 y, s32 width, s32 height, const Space& space) {
    const s32 most_x = static_cast<s32>(space.width);
    const s32 most_y = static_cast<s32>(space.height);
    width = std::min(width, most_x);
    height = std::min(height, most_y);
    const s32 left = std::clamp(x - width / 2, 0, most_x - width);
    const s32 top = std::clamp(y - height / 2, 0, most_y - height);
    return Rect{static_cast<u32>(left), static_cast<u32>(top), static_cast<u32>(left + width),
                static_cast<u32>(top + height)};
}

/// The part of it that is in the window. It can be empty.
Rect Cut(s32 left, s32 top, s32 right, s32 bottom, const Space& space) {
    const auto cut = [](s32 value, u32 most) {
        return static_cast<u32>(std::clamp(value, 0, static_cast<s32>(most)));
    };
    return Rect{cut(left, space.width), cut(top, space.height), cut(right, space.width),
                cut(bottom, space.height)};
}

/// A frame around a rectangle. A negative width is inside of it.
void AddFrame(Marks& marks, const Rect& rect, s32 width, u32 color, const Space& space) {
    const s32 left = static_cast<s32>(rect.left);
    const s32 top = static_cast<s32>(rect.top);
    const s32 right = static_cast<s32>(rect.right);
    const s32 bottom = static_cast<s32>(rect.bottom);
    const auto [out, in] = std::minmax({-width, 0});
    marks.Add(Cut(left + out, top + out, right - out, top + in, space), color);
    marks.Add(Cut(left + out, bottom - in, right - out, bottom - out, space), color);
    marks.Add(Cut(left + out, top + in, left + in, bottom - in, space), color);
    marks.Add(Cut(right - in, top + in, right - out, bottom - in, space), color);
}

/// The nearest of the wanted positions, if one is near enough
float Snap(float value, std::initializer_list<float> wanted, float distance) {
    float best = value;
    float nearest = distance;
    for (const float position : wanted) {
        if (const float away = std::abs(position - value); away <= nearest) {
            nearest = away;
            best = position;
        }
    }
    return best;
}

} // Anonymous namespace

std::optional<Place> Parse(std::string_view text) {
    Place place;
    bool is_known = false;
    bool has_x = false;
    bool has_y = false;
    std::optional<float> size;
    while (!text.empty()) {
        const std::size_t begin = text.find_first_not_of(" \t\r\n");
        if (begin == text.npos) {
            break;
        }
        text.remove_prefix(begin);
        const std::string_view word = text.substr(0, text.find_first_of(" \t\r\n"));
        text.remove_prefix(word.size());

        if (word == "usual") {
            is_known = true;
            continue;
        }
        const std::size_t equals = word.find('=');
        if (equals == word.npos) {
            continue;
        }
        const std::string_view name = word.substr(0, equals);
        const std::string_view value = word.substr(equals + 1);
        if (name == "beside") {
            if (value == "left" || value == "right") {
                place.kind = value == "left" ? Place::Kind::Left : Place::Kind::Right;
                is_known = true;
            }
            continue;
        }
        int number = 0;
        const auto [end, error] =
            std::from_chars(value.data(), value.data() + value.size(), number);
        if (error != std::errc{} || end != value.data() + value.size()) {
            continue;
        }
        if (name == "x") {
            place.x = std::clamp(number / Whole, 0.0f, 1.0f);
            has_x = true;
        } else if (name == "y") {
            place.y = std::clamp(number / Whole, 0.0f, 1.0f);
            has_y = true;
        } else if (name == "size") {
            size = number / Whole;
        } else if (name == "opacity") {
            place.opacity = std::clamp(number, LeastOpacity, 100);
            is_known = true;
        }
    }
    if (!place.IsBeside() && has_x && has_y) {
        place.kind = Place::Kind::Free;
        is_known = true;
    }
    if (!is_known) {
        return std::nullopt;
    }
    if (place.kind != Place::Kind::Free) {
        place.x = place.y = 1.0f;
    }
    if (place.kind == Place::Kind::Usual) {
        size.reset();
    }
    const float usual_size = place.IsBeside() ? UsualBeside : Place{}.size;
    place.size = size ? Limit(place, *size) : usual_size;
    return place;
}

std::string ToText(const Place& place) {
    std::string text;
    switch (place.kind) {
    case Place::Kind::Usual:
        text = "usual";
        break;
    case Place::Kind::Free:
        text = fmt::format("x={} y={} size={}", ToNumber(place.x), ToNumber(place.y),
                           ToNumber(place.size));
        break;
    case Place::Kind::Left:
    case Place::Kind::Right:
        text = fmt::format("beside={} size={}", place.kind == Place::Kind::Left ? "left" : "right",
                           ToNumber(place.size));
        break;
    }
    if (place.opacity != 100) {
        text += fmt::format(" opacity={}", place.opacity);
    }
    return text;
}

Screens Arrange(const Space& space, const Place& place) {
    const float width = static_cast<float>(space.width);
    const float height = static_cast<float>(space.height);
    if (!place.IsBeside()) {
        const auto [big_width, big_height] =
            Fit(width, height, space.big_width, space.big_height, space.whole_numbers);
        const auto [small_width, small_height] =
            Fit(width, height * Limit(place, place.size), space.small_width, space.small_height);
        return {MakeRect((width - big_width) / 2, (height - big_height) / 2, big_width, big_height,
                         space),
                MakeRect((width - small_width) * place.x, (height - small_height) * place.y,
                         small_width, small_height, space)};
    }

    const auto [small_width, small_height] =
        Fit(width * Limit(place, place.size), height, space.small_width, space.small_height);
    const auto [big_width, big_height] =
        Fit(width - small_width, height, space.big_width, space.big_height, space.whole_numbers);
    // Both together in the middle, without a gap or an overlap of one pixel between them
    const float big_pixels = std::round(big_width);
    const float small_pixels = std::min(std::round(small_width), width - big_pixels);
    const float start = std::floor((width - big_pixels - small_pixels) / 2);
    const bool is_left = place.kind == Place::Kind::Left;
    const Rect big = MakeRect(is_left ? start + small_pixels : start, (height - big_height) / 2,
                              big_pixels, big_height, space);
    const Rect small = MakeRect(is_left ? start : start + big_pixels, (height - small_height) / 2,
                                small_pixels, small_height, space);
    return {big, small};
}

u32 WidthBeside(const Space& big, const Place& place) {
    const float width = static_cast<float>(big.big_width);
    const float most = static_cast<float>(big.big_height) * big.small_width / big.small_height;
    const float size = Limit(place, place.size);
    return big.big_width +
           static_cast<u32>(std::lround(std::min(width * size / (1.0f - size), most)));
}

Place PlaceOf(const Space& space, const Rect& small) {
    Place place;
    place.kind = Place::Kind::Free;
    const u32 free_x = space.width - std::min(small.GetWidth(), space.width);
    const u32 free_y = space.height - std::min(small.GetHeight(), space.height);
    place.x = free_x == 0 ? 0.5f : std::min(static_cast<float>(small.left) / free_x, 1.0f);
    place.y = free_y == 0 ? 0.5f : std::min(static_cast<float>(small.top) / free_y, 1.0f);
    place.size = Limit(place, static_cast<float>(small.GetHeight()) / space.height);
    return place;
}

Place Beside(const Space& space, Place::Kind side) {
    Place place;
    place.kind = side;
    const float width = static_cast<float>(space.width);
    const auto [big_width, big_height] =
        Fit(width, static_cast<float>(space.height), space.big_width, space.big_height,
            space.whole_numbers);
    place.size = Limit(place, std::max((width - big_width) / width, UsualBeside));
    return place;
}

Grip Handles::At(s32 x, s32 y, float scale) const {
    const s32 reach = Pixels(Reach, scale);
    if (is_beside) {
        if (IsIn(corners[0], x, y, reach)) {
            return Grip::Edge;
        }
    } else {
        for (std::size_t i = 0; i < corners.size(); ++i) {
            if (IsIn(corners[i], x, y)) {
                return static_cast<Grip>(static_cast<std::size_t>(Grip::TopLeft) + i);
            }
        }
    }
    if (IsIn(bar, x, y)) {
        return Grip::Move;
    }
    // Outside of the corners, but never on the small screen itself: that belongs to the game.
    if (!is_beside &&
        !IsIn(Rect{corners[0].left, corners[0].top, corners[3].right, corners[3].bottom}, x, y)) {
        for (std::size_t i = 0; i < corners.size(); ++i) {
            if (IsIn(corners[i], x, y, reach)) {
                return static_cast<Grip>(static_cast<std::size_t>(Grip::TopLeft) + i);
            }
        }
    }
    return Grip::None;
}

Handles HandlesOf(const Space& space, const Place& place, const Rect& small, float scale) {
    Handles handles;
    handles.is_beside = place.IsBeside();
    const u32 height =
        std::min(static_cast<u32>(std::lround(BarHeight * scale)), small.GetHeight() / 2);
    handles.bar = small;
    if (small.top >= height) {
        handles.bar.top = small.top - height;
        handles.bar.bottom = small.top;
    } else if (small.bottom + height <= space.height) {
        handles.bar.top = small.bottom;
        handles.bar.bottom = small.bottom + height;
    } else {
        handles.bar.bottom = small.top + height;
    }

    const s32 size = Pixels(CornerSize, scale, 4);
    if (handles.is_beside) {
        const u32 edge = place.kind == Place::Kind::Left ? small.right : small.left;
        handles.corners.fill(Around(static_cast<s32>(edge),
                                    static_cast<s32>((small.top + small.bottom) / 2), size,
                                    Pixels(EdgeGripHeight, scale, 8), space));
    } else {
        for (std::size_t i = 0; i < handles.corners.size(); ++i) {
            handles.corners[i] =
                Around(static_cast<s32>(i % 2 == 0 ? small.left : small.right),
                       static_cast<s32>(i < 2 ? small.top : small.bottom), size, size, space);
        }
    }
    return handles;
}

bool IsNear(const Handles& handles, const Rect& small, s32 x, s32 y, float scale, bool is_touch,
            bool is_shown) {
    if (is_touch && IsIn(small, x, y)) {
        return is_shown && handles.At(x, y, scale) != Grip::None;
    }
    return IsIn(small, x, y, Pixels(NearDistance, scale)) ||
           IsIn(handles.bar, x, y, Pixels(NearDistance, scale));
}

Marks MarksOf(const Space& space, const Place& place, const Rect& small,
              std::optional<Place::Kind> side, float scale) {
    Marks marks;
    if (side) {
        const Rect beside = Arrange(space, Beside(space, *side)).small;
        AddFrame(marks, beside, -Pixels(FrameWidth * 2, scale, 2), Blue, space);
    }
    const s32 line = Pixels(FrameWidth, scale);
    AddFrame(marks, small, line, Blue, space);

    const Handles handles = HandlesOf(space, place, small, scale);
    marks.Add(handles.bar, Blue);
    // Three dots show that it can be taken
    const s32 dot = Pixels(4.0f, scale, 2);
    const s32 middle_x = static_cast<s32>((handles.bar.left + handles.bar.right) / 2);
    const s32 middle_y = static_cast<s32>((handles.bar.top + handles.bar.bottom) / 2);
    for (s32 i = -1; i <= 1; ++i) {
        marks.Add(Around(middle_x + i * dot * 2, middle_y, dot, dot, space), White);
    }
    const u32 count = handles.is_beside ? 1 : 4;
    for (u32 i = 0; i < count; ++i) {
        const Rect& corner = handles.corners[i];
        marks.Add(corner, Blue);
        marks.Add(Cut(static_cast<s32>(corner.left) + line, static_cast<s32>(corner.top) + line,
                      static_cast<s32>(corner.right) - line, static_cast<s32>(corner.bottom) - line,
                      space),
                  White);
    }
    return marks;
}

Drag::Drag(const Space& space_, const Place& place, const Rect& small_, Grip grip_, s32 x, s32 y,
           float scale_)
    : space{space_}, start{place}, now{place}, small{small_}, grip{grip_}, start_x{x}, start_y{y},
      scale{scale_} {
    Place free;
    free.kind = Place::Kind::Free;
    big = Arrange(space, free).big;
}

Place Drag::To(s32 x, s32 y) {
    if (!has_moved &&
        std::max(std::abs(x - start_x), std::abs(y - start_y)) < ClickDistance * scale) {
        return now;
    }
    has_moved = true;
    side.reset();

    const float window_width = static_cast<float>(space.width);
    const float window_height = static_cast<float>(space.height);
    const float width = static_cast<float>(small.GetWidth());
    const float height = static_cast<float>(small.GetHeight());

    if (grip == Grip::Move) {
        const s32 distance = Pixels(SideDistance, scale);
        if (x < distance) {
            side = Place::Kind::Left;
        } else if (x >= static_cast<s32>(space.width) - distance) {
            side = Place::Kind::Right;
        }
        const float margin = std::min(window_width, window_height) / 40.0f;
        const float near = std::min(SnapDistance * scale, margin / 2.0f);
        const float left =
            Snap(static_cast<float>(small.left) + static_cast<float>(x - start_x),
                 {margin, static_cast<float>(big.left) + margin, (window_width - width) / 2.0f,
                  static_cast<float>(big.right) - margin - width, window_width - margin - width},
                 near);
        const float top =
            Snap(static_cast<float>(small.top) + static_cast<float>(y - start_y),
                 {margin, (window_height - height) / 2.0f, window_height - margin - height}, near);
        now = PlaceOf(space, MakeRect(std::min(left, window_width - width),
                                      std::min(top, window_height - height), width, height, space));
    } else if (grip == Grip::Edge) {
        const float edge = static_cast<float>(x);
        now.size = Limit(start, (start.kind == Place::Kind::Left ? edge : window_width - edge) /
                                    window_width);
    } else if (grip != Grip::None) {
        const bool left = grip == Grip::TopLeft || grip == Grip::BottomLeft;
        const bool top = grip == Grip::TopLeft || grip == Grip::TopRight;
        // The opposite corner stays where it is. The wider one of the two ways counts.
        const float fixed_x = static_cast<float>(left ? small.right : small.left);
        const float fixed_y = static_cast<float>(top ? small.bottom : small.top);
        const float shape = height / width;
        const float by_x = width + static_cast<float>(left ? start_x - x : x - start_x);
        const float by_y = (height + static_cast<float>(top ? start_y - y : y - start_y)) / shape;
        const float room_x = left ? fixed_x : window_width - fixed_x;
        const float room_y = (top ? fixed_y : window_height - fixed_y) / shape;
        const float least = LeastFree * window_height / shape;
        const float most =
            std::max(std::min({room_x, room_y, MostFree * window_height / shape}), least);
        const float new_width = std::clamp(std::max(by_x, by_y), least, most);
        const float new_height = new_width * shape;
        now = PlaceOf(space,
                      MakeRect(left ? fixed_x - new_width : fixed_x,
                               top ? fixed_y - new_height : fixed_y, new_width, new_height, space));
    }
    now.opacity = start.opacity;
    return now;
}

Place Drag::End() const {
    if (!side) {
        return now;
    }
    Place place = Beside(space, *side);
    if (start.IsBeside()) {
        place.size = start.size; // It only changes the side
    }
    place.opacity = start.opacity;
    return place;
}

} // namespace Fusion::SmallScreen
