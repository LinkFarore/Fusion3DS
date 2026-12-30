// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <utility>
#include <fmt/format.h>
#include "fusion/screens/pieces.h"

namespace Fusion::Pieces {

namespace {

constexpr std::string_view None = "none";

constexpr u32 LowerWidth = 320;
constexpr u32 UpperWidth = 400;
constexpr u32 Height = 240;

/// Longer texts are cut there. All pages full of pieces are shorter.
constexpr std::size_t LongestText = 32 * 1024;
constexpr std::size_t LongestName = 40;
constexpr s32 MostAway = 100 * 1000;
constexpr s32 LeastSize = 1000;
constexpr s32 MostSize = 60000;

constexpr std::array<std::string_view, 9> CornerNames{"top-left",    "top",    "top-right",
                                                      "left",        "middle", "right",
                                                      "bottom-left", "bottom", "bottom-right"};

std::atomic<u32> current_page{0};

/// Takes the text before the separator away from the front
std::string_view Take(std::string_view& text, std::string_view separators) {
    const std::size_t end = text.find_first_of(separators);
    const std::string_view part = text.substr(0, end);
    text.remove_prefix(end == text.npos ? text.size() : end + 1);
    return part;
}

std::optional<s32> ToNumber(std::string_view text) {
    s32 number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return number;
}

/// left:top:width:height, inside of the screen
std::optional<Rect> ToRect(std::string_view text, u32 width) {
    std::array<s32, 4> numbers;
    for (auto& number : numbers) {
        const auto read = ToNumber(Take(text, ":"));
        if (!read) {
            return std::nullopt;
        }
        number = *read;
    }
    if (!text.empty()) {
        return std::nullopt;
    }
    const auto along = [](s32 start, s32 size, u32 most) {
        const u32 from = static_cast<u32>(std::clamp(start, 0, static_cast<s32>(most) - 1));
        return std::pair{
            from, from + static_cast<u32>(std::clamp(size, 1, static_cast<s32>(most - from)))};
    };
    const auto [left, right] = along(numbers[0], numbers[2], width);
    const auto [top, bottom] = along(numbers[1], numbers[3], Height);
    return Rect{left, top, right, bottom};
}

/// Signs with a meaning in this text or in a file with settings
constexpr std::string_view Reserved = "|;,\"\\#%<>`";

/// Names are shown to players and come from files of others, so they are short and have no control
/// characters. The spaces are written as _.
std::string ToName(std::string_view text) {
    std::string name;
    for (const char c : text) {
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F &&
            Reserved.find(c) == Reserved.npos) {
            name.push_back(c == '_' ? ' ' : c);
        }
    }
    if (name.size() > LongestName) {
        std::size_t end = LongestName;
        while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) {
            --end; // Not in the middle of a letter
        }
        name.resize(end);
    }
    return name;
}

/// 0, 1 or 2 for the start, the middle and the end
std::pair<u32, u32> StepsOf(Corner corner) {
    const u32 index = static_cast<u32>(corner);
    return {index % 3, index / 3};
}

} // Anonymous namespace

std::optional<Pages> Parse(std::string_view text) {
    text = text.substr(0, LongestText);
    if (text == None) {
        return Pages{};
    }
    Pages pages;
    while (!text.empty()) {
        std::string_view part = Take(text, "|");
        std::optional<Page> page;
        std::optional<Piece> piece;
        // The words of a part can have any order.
        const auto page_here = [&]() -> Page& { return page ? *page : page.emplace(); };
        Piece words;
        while (!part.empty()) {
            std::string_view value = Take(part, " \t\r\n");
            if (value.find('=') == value.npos) {
                continue;
            }
            const std::string_view name = Take(value, "=");
            if (name == "page") {
                page_here().name = ToName(value);
            } else if (name == "big" && (value == "lower" || value == "upper")) {
                page_here().is_lower_big = value == "lower";
            } else if (name == "small" && (value == "hidden" || value == "shown")) {
                page_here().hides_small_screen = value == "hidden";
            } else if (name == "lower" || name == "upper") {
                const bool is_upper = name == "upper";
                if (const auto from = ToRect(value, is_upper ? UpperWidth : LowerWidth)) {
                    words.from = *from;
                    words.is_upper = is_upper;
                    piece.emplace();
                }
            } else if (name == "at") {
                const auto corner = std::find(CornerNames.begin(), CornerNames.end(), value);
                if (corner != CornerNames.end()) {
                    words.corner = static_cast<Corner>(corner - CornerNames.begin());
                }
            } else if (name == "of") {
                words.is_in_window = value == "window";
            } else if (name == "taps") {
                words.takes_taps = value != "off";
            } else if (const auto number = ToNumber(value)) {
                if (name == "x") {
                    words.x = std::clamp(*number, -MostAway, MostAway);
                } else if (name == "y") {
                    words.y = std::clamp(*number, -MostAway, MostAway);
                } else if (name == "size") {
                    words.size = std::clamp(*number, LeastSize, MostSize);
                } else if (name == "opacity") {
                    words.opacity = std::clamp(*number, 0, 100);
                }
            }
        }
        if (piece) {
            words.takes_taps = words.takes_taps && !words.is_upper;
            if (pages.empty()) {
                pages.emplace_back();
            }
            if (pages.back().pieces.size() < MostPieces) {
                pages.back().pieces.push_back(words);
            }
        } else if (page) {
            if (pages.size() == MostPages) {
                break;
            }
            pages.push_back(std::move(*page));
        }
    }
    if (std::all_of(pages.begin(), pages.end(),
                    [](const Page& page) { return page.pieces.empty(); })) {
        return std::nullopt;
    }
    return pages;
}

std::string ToText(const Pages& pages) {
    if (pages.empty()) {
        return std::string{None};
    }
    std::string text;
    for (const Page& page : pages) {
        if (!text.empty()) {
            text += " | ";
        }
        std::string name = ToName(page.name);
        std::replace(name.begin(), name.end(), ' ', '_');
        text += "page=" + name;
        if (page.is_lower_big) {
            text += " big=lower";
        }
        if (page.hides_small_screen) {
            text += " small=hidden";
        }
        for (const Piece& piece : page.pieces) {
            text += fmt::format(" | {}={}:{}:{}:{} at={}", piece.is_upper ? "upper" : "lower",
                                piece.from.left, piece.from.top, piece.from.GetWidth(),
                                piece.from.GetHeight(),
                                CornerNames[static_cast<std::size_t>(piece.corner)]);
            if (piece.is_in_window) {
                text += " of=window";
            }
            text += fmt::format(" x={} y={} size={}", piece.x, piece.y, piece.size);
            if (piece.opacity != 100) {
                text += fmt::format(" opacity={}", piece.opacity);
            }
            if (!piece.takes_taps && !piece.is_upper) {
                text += " taps=off";
            }
        }
    }
    return text;
}

const Shown* ShownPieces::At(float x, float y) const {
    for (u32 i = count; i > 0; --i) {
        const Shown& piece = pieces[i - 1];
        if (piece.takes_taps && x >= static_cast<float>(piece.rect.left) &&
            x < static_cast<float>(piece.rect.right) && y >= static_cast<float>(piece.rect.top) &&
            y < static_cast<float>(piece.rect.bottom)) {
            return &piece;
        }
    }
    return nullptr;
}

bool ShownPieces::Has(bool is_upper) const {
    return std::any_of(begin(), end(), [is_upper](const Shown& piece) {
        return piece.is_upper == is_upper && piece.opacity > 0.0f;
    });
}

Shown Arrange(const Space& space, const Piece& piece) {
    const float unit = static_cast<float>(space.picture.GetHeight()) / space.picture_height;
    // In a wide picture, a game stretches what it draws to the same share of the screen.
    const float stretch =
        piece.is_upper ? static_cast<float>(space.upper_width) / UpperWidth : 1.0f;
    const float window_width = static_cast<float>(space.window.GetWidth());
    const float window_height = static_cast<float>(space.window.GetHeight());
    const float from_width = static_cast<float>(piece.from.GetWidth());
    const float from_height = static_cast<float>(piece.from.GetHeight());

    float scale = unit * static_cast<float>(piece.size) / 10000.0f;
    scale = std::min({scale, window_width / (from_width * stretch), window_height / from_height});
    const float width = std::clamp(std::round(from_width * stretch * scale), 1.0f, window_width);
    const float height = std::clamp(std::round(from_height * scale), 1.0f, window_height);

    const Rect& in = piece.is_in_window ? space.window : space.picture;
    const auto [step_x, step_y] = StepsOf(piece.corner);
    const auto along = [unit](u32 start, u32 end, u32 step, float size, s32 away, u32 least,
                              u32 most) {
        const float room = static_cast<float>(end) - static_cast<float>(start) - size;
        const float wanted = static_cast<float>(start) + room * static_cast<float>(step) / 2.0f +
                             static_cast<float>(away) / 100.0f * unit;
        return std::clamp(std::round(wanted), static_cast<float>(least),
                          static_cast<float>(most) - size);
    };
    const float left =
        along(in.left, in.right, step_x, width, piece.x, space.window.left, space.window.right);
    const float top =
        along(in.top, in.bottom, step_y, height, piece.y, space.window.top, space.window.bottom);

    // Out of the rounded size, so that exactly the piece's pixels fill it
    const float scale_x = width / from_width;
    const float scale_y = height / from_height;
    const float screen_left = left - static_cast<float>(piece.from.left) * scale_x;
    const float screen_top = top - static_cast<float>(piece.from.top) * scale_y;
    const float screen_width = static_cast<float>(piece.is_upper ? UpperWidth : LowerWidth);
    return {
        .rect = {static_cast<u32>(left), static_cast<u32>(top), static_cast<u32>(left + width),
                 static_cast<u32>(top + height)},
        .screen = {screen_left, screen_top, screen_left + screen_width * scale_x,
                   screen_top + static_cast<float>(Height) * scale_y},
        .opacity = static_cast<float>(piece.opacity) / 100.0f,
        .is_upper = piece.is_upper,
        .takes_taps = piece.takes_taps && !piece.is_upper,
    };
}

u32 CurrentPage() {
    return current_page;
}

void ShowPage(u32 page) {
    current_page = page;
}

std::optional<u32> FindPage(const Pages& pages, u32 from, bool is_lower_big) {
    const u32 count = static_cast<u32>(pages.size());
    for (u32 i = 0; i < count; ++i) {
        const u32 index = (from % count + i) % count;
        if (pages[index].is_lower_big == is_lower_big) {
            return index;
        }
    }
    return std::nullopt;
}

} // namespace Fusion::Pieces
