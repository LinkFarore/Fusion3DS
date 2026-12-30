// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <type_traits>
#include <utility>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/settings.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/profile/game_profile.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/small_screen.h"

namespace Fusion::Profile {

namespace {

using Settings::values;

constexpr std::string_view Headline = "Fusion3DS game profile";
constexpr u32 Format = 1;

template <typename T>
struct Name {
    T value;
    std::string_view name;
};

// Own layouts are not here, because their places are not part of the settings of one game.
constexpr std::array Layouts{
    Name{Settings::LayoutOption::Default, "original"},
    Name{Settings::LayoutOption::SingleScreen, "single"},
    Name{Settings::LayoutOption::LargeScreen, "large"},
    Name{Settings::LayoutOption::SideScreen, "side by side"},
#ifndef ANDROID
    Name{Settings::LayoutOption::SeparateWindows, "separate windows"},
#endif
    Name{Settings::LayoutOption::HybridScreen, "hybrid"},
    Name{Settings::LayoutOption::Overlay, "overlay"},
};

constexpr std::array Positions{
    Name{Settings::SmallScreenPosition::TopRight, "top right"},
    Name{Settings::SmallScreenPosition::MiddleRight, "middle right"},
    Name{Settings::SmallScreenPosition::BottomRight, "bottom right"},
    Name{Settings::SmallScreenPosition::TopLeft, "top left"},
    Name{Settings::SmallScreenPosition::MiddleLeft, "middle left"},
    Name{Settings::SmallScreenPosition::BottomLeft, "bottom left"},
    Name{Settings::SmallScreenPosition::AboveLarge, "above"},
    Name{Settings::SmallScreenPosition::BelowLarge, "below"},
};

constexpr std::array AspectRatios{
    Name{Settings::AspectRatio::Default, "original"},
    Name{Settings::AspectRatio::R16_9, "16:9"},
    Name{Settings::AspectRatio::R4_3, "4:3"},
    Name{Settings::AspectRatio::R21_9, "21:9"},
    Name{Settings::AspectRatio::R16_10, "16:10"},
    Name{Settings::AspectRatio::Stretch, "stretch"},
};

constexpr std::array TextureFilters{
    Name{Settings::TextureFilter::NoFilter, "off"},
    Name{Settings::TextureFilter::Anime4K, "anime4k"},
    Name{Settings::TextureFilter::Bicubic, "bicubic"},
    Name{Settings::TextureFilter::ScaleForce, "scaleforce"},
    Name{Settings::TextureFilter::xBRZ, "xbrz"},
    Name{Settings::TextureFilter::MMPX, "mmpx"},
};

constexpr std::array TextureSamplings{
    Name{Settings::TextureSampling::GameControlled, "game"},
    Name{Settings::TextureSampling::NearestNeighbor, "nearest"},
    Name{Settings::TextureSampling::Linear, "linear"},
};

constexpr std::array AntiAliasings{
    Name{Settings::AntiAliasingMethod::None, "off"},
    Name{Settings::AntiAliasingMethod::MSAAx2, "2x"},
    Name{Settings::AntiAliasingMethod::MSAAx4, "4x"},
    Name{Settings::AntiAliasingMethod::MSAAx8, "8x"},
    Name{Settings::AntiAliasingMethod::MSAAx16, "16x"},
};

constexpr std::array Widescreens{
    Name{Settings::Widescreen::Off, "off"},
    Name{Settings::Widescreen::R16_9, "16:9"},
    Name{Settings::Widescreen::R21_9, "21:9"},
};

template <typename T>
constexpr std::array Strengths{
    Name{T::Off, "off"},
    Name{T::Normal, "normal"},
    Name{T::Strong, "strong"},
};

/// The whole text has to be a number.
template <typename T>
std::optional<T> Number(std::string_view text) {
    T number{};
    if constexpr (std::is_floating_point_v<T>) {
        // Not from_chars, which some of our compilers do not have for these
        if (text.empty() || text.size() > 32 ||
            text.find_first_not_of("0123456789.") != std::string_view::npos ||
            std::ranges::count(text, '.') > 1) {
            return {};
        }
        double sum = 0;
        double place = 0;
        bool has_digit = false;
        for (const char c : text) {
            if (c == '.') {
                place = 1;
                continue;
            }
            has_digit = true;
            if (place == 0) {
                sum = sum * 10 + (c - '0');
            } else {
                place /= 10;
                sum += (c - '0') * place;
            }
        }
        if (!has_digit) {
            return {};
        }
        number = static_cast<T>(sum);
    } else {
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
        if (error != std::errc{} || end != text.data() + text.size()) {
            return {};
        }
    }
    return number;
}

// Each kind of setting has four functions: from and to the text of a profile, and from and to that
// in the files of the settings.

struct Switch {
    using Type = bool;
    static std::string ToText(bool value) {
        return value ? "on" : "off";
    }
    static std::optional<bool> FromText(std::string_view text) {
        return text == "on"    ? std::optional{true}
               : text == "off" ? std::optional{false}
                               : std::nullopt;
    }
    static std::string ToStored(bool value) {
        return value ? "true" : "false";
    }
    static std::optional<bool> FromStored(std::string_view text) {
        return text == "true" || text == "1"    ? std::optional{true}
               : text == "false" || text == "0" ? std::optional{false}
                                                : std::nullopt;
    }
};

template <const auto& names>
struct Choice {
    using Type = decltype(names[0].value);
    using Base = std::underlying_type_t<std::remove_const_t<Type>>;
    static std::string ToText(Type value) {
        const auto found = std::ranges::find(names, value, [](const auto& it) { return it.value; });
        return found == names.end() ? std::string{} : std::string{found->name};
    }
    static std::optional<std::remove_const_t<Type>> FromText(std::string_view text) {
        const auto found = std::ranges::find(names, text, [](const auto& it) { return it.name; });
        return found == names.end() ? std::nullopt : std::optional{found->value};
    }
    static std::string ToStored(Type value) {
        return fmt::to_string(static_cast<Base>(value));
    }
    static std::optional<std::remove_const_t<Type>> FromStored(std::string_view text) {
        const auto number = Number<Base>(text);
        return number ? std::optional{static_cast<std::remove_const_t<Type>>(*number)}
                      : std::nullopt;
    }
};

template <typename T, s32 min, s32 max>
struct Range {
    using Type = T;
    static std::string ToText(T value) {
        if constexpr (std::is_floating_point_v<T>) {
            // Hundredths are finer than the sliders
            return fmt::format("{:g}", std::round(value * 100) / 100);
        } else {
            return fmt::to_string(value);
        }
    }
    static std::optional<T> FromText(std::string_view text) {
        const auto number = Number<T>(text);
        return number && *number >= static_cast<T>(min) && *number <= static_cast<T>(max)
                   ? number
                   : std::nullopt;
    }
    static std::string ToStored(T value) {
        return ToText(value);
    }
    static std::optional<T> FromStored(std::string_view text) {
        return FromText(text);
    }
};

/// 0 is "Auto (Window Size)", which only computers have
struct Resolution : Range<u32, 0, 18> {
    static std::string ToText(u32 value) {
        return value == 0 ? "auto" : fmt::format("{}x", value);
    }
    static std::optional<u32> FromText(std::string_view text) {
#ifndef ANDROID
        if (text == "auto") {
            return 0;
        }
#endif
        if (!text.ends_with('x')) {
            return {};
        }
        text.remove_suffix(1);
        const auto number = Range::FromText(text);
        return number && *number > 0 ? number : std::nullopt;
    }
    static std::string ToStored(u32 value) {
        return fmt::to_string(value);
    }
};

struct Look {
    using Type = std::string;
    static std::string ToText(const std::string& value) {
        return Fusion::Look::ToText(Fusion::Look::Parse(value));
    }
    static std::optional<std::string> FromText(std::string_view text) {
        return Fusion::Look::HasLook(text) ? std::optional{ToText(std::string{text})}
                                           : std::nullopt;
    }
    static std::string ToStored(const std::string& value) {
        return value;
    }
    static std::optional<std::string> FromStored(std::string_view text) {
        return ToText(std::string{text});
    }
};

struct Place {
    using Type = std::string;
    static std::string ToText(const std::string& value) {
        return Fusion::SmallScreen::ToText(
            Fusion::SmallScreen::Parse(value).value_or(Fusion::SmallScreen::Place{}));
    }
    static std::optional<std::string> FromText(std::string_view text) {
        const auto place = Fusion::SmallScreen::Parse(text);
        return place ? std::optional{Fusion::SmallScreen::ToText(*place)} : std::nullopt;
    }
    static std::string ToStored(const std::string& value) {
        return value;
    }
    static std::optional<std::string> FromStored(std::string_view text) {
        return ToText(std::string{text});
    }
};

struct Pieces {
    using Type = std::string;
    static std::string ToText(const std::string& value) {
        return Fusion::Pieces::ToText(
            Fusion::Pieces::Parse(value).value_or(Fusion::Pieces::Pages{}));
    }
    static std::optional<std::string> FromText(std::string_view text) {
        const auto pages = Fusion::Pieces::Parse(text);
        return pages ? std::optional{Fusion::Pieces::ToText(*pages)} : std::nullopt;
    }
    static std::string ToStored(const std::string& value) {
        return value;
    }
    static std::optional<std::string> FromStored(std::string_view text) {
        return ToText(std::string{text});
    }
};

template <typename Kind, auto member>
constexpr Field Make(std::string_view key, Group group) {
    return {
        .key = key,
        .group = group,
        .from_stored = [](std::string_view stored) -> std::string {
            const auto value = Kind::FromStored(stored);
            return value ? Kind::ToText(*value) : std::string{};
        },
        .to_stored = [](std::string_view text) -> std::string {
            const auto value = Kind::FromText(text);
            return value ? Kind::ToStored(*value) : std::string{};
        },
        .get = []() -> std::string { return Kind::ToText((values.*member).GetValue()); },
        .set =
            [](std::string_view text) {
                if (const auto value = Kind::FromText(text)) {
                    (values.*member).SetGlobal(false);
                    (values.*member).SetValue(*value);
                }
            },
    };
}

using V = Settings::Values;

constexpr std::array AllFields{
    Make<Choice<Layouts>, &V::layout_option>("layout_option", Group::Screens),
    Make<Switch, &V::swap_screen>("swap_screen", Group::Screens),
    Make<Switch, &V::upright_screen>("upright_screen", Group::Screens),
    Make<Choice<Positions>, &V::small_screen_position>("small_screen_position", Group::Screens),
    Make<Place, &V::small_screen_place>("small_screen_place", Group::Screens),
    Make<Pieces, &V::screen_pieces>("screen_pieces", Group::Screens),
    Make<Range<float, 1, 16>, &V::large_screen_proportion>("large_screen_proportion",
                                                           Group::Screens),
    Make<Range<int, 0, 720>, &V::screen_gap>("screen_gap", Group::Screens),
#ifdef ANDROID // Computers do not keep it
    Make<Choice<AspectRatios>, &V::aspect_ratio>("aspect_ratio", Group::Screens),
#endif
    Make<Switch, &V::use_integer_scaling>("use_integer_scaling", Group::Screens),

    Make<Look, &V::screen_look>("screen_look", Group::Look),
    Make<Choice<TextureFilters>, &V::texture_filter>("texture_filter", Group::Look),
    Make<Choice<TextureSamplings>, &V::texture_sampling>("texture_sampling", Group::Look),
    Make<Switch, &V::filter_mode>("filter_mode", Group::Look),

    Make<Switch, &V::smooth_motion>("smooth_motion", Group::Effects),
    Make<Switch, &V::smooth_models>("smooth_models", Group::Effects),
    Make<Choice<Widescreens>, &V::widescreen>("widescreen", Group::Effects),
    Make<Choice<Strengths<Settings::AmbientOcclusion>>, &V::ambient_occlusion>("ambient_occlusion",
                                                                               Group::Effects),
    Make<Choice<Strengths<Settings::RimLight>>, &V::rim_light>("rim_light", Group::Effects),
    Make<Choice<Strengths<Settings::SunShadows>>, &V::sun_shadows>("sun_shadows", Group::Effects),
    Make<Range<s32, 0, 360>, &V::sun_direction>("sun_direction", Group::Effects),
    Make<Range<s32, -40, 30>, &V::sun_height>("sun_height", Group::Effects),
    Make<Range<s32, 50, 150>, &V::sun_darkness>("sun_darkness", Group::Effects),
    // The effects do not work with it
    Make<Choice<AntiAliasings>, &V::antialiasing>("antialiasing", Group::Effects),

    Make<Switch, &V::is_new_3ds>("is_new_3ds", Group::Running),
    Make<Range<s32, 5, 400>, &V::cpu_clock_percentage>("cpu_clock_percentage", Group::Running),
    Make<Switch, &V::use_hw_shader>("use_hw_shader", Group::Running),
    Make<Switch, &V::shaders_accurate_mul>("shaders_accurate_mul", Group::Running),
    Make<Switch, &V::disable_right_eye_render>("disable_right_eye_render", Group::Running),
    Make<Switch, &V::simulate_3ds_gpu_timings>("simulate_3ds_gpu_timings", Group::Running),
    Make<Range<u16, 0, 65000>, &V::delay_game_render_thread_us>("delay_game_render_thread_us",
                                                                Group::Running),

    Make<Resolution, &V::resolution_factor>("resolution_factor", Group::Resolution),
};

std::string_view Trimmed(std::string_view text) {
    // Also what a message can bring along: a quote, or the marks of a block of code
    constexpr std::string_view Around = " \t\r`>";
    const auto begin = text.find_first_not_of(Around);
    if (begin == std::string_view::npos) {
        return {};
    }
    return text.substr(begin, text.find_last_not_of(" \t\r`") - begin + 1);
}

/// The length of the character that begins here, or 0 if it is broken or could change how the text
/// around it is shown.
std::size_t CharacterAt(std::string_view text) {
    const auto byte = [text](std::size_t i) { return static_cast<u8>(text[i]); };
    const u8 first = byte(0);
    if (first < 0x80) {
        return first >= 0x20 && first != 0x7F ? 1 : 0;
    }
    const std::size_t length = first >= 0xC2 && first <= 0xDF   ? 2
                               : first >= 0xE0 && first <= 0xEF ? 3
                               : first >= 0xF0 && first <= 0xF4 ? 4
                                                                : 0;
    if (length == 0 || text.size() < length) {
        return 0;
    }
    u32 code = first & (0x7F >> length);
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xC0) != 0x80) {
            return 0;
        }
        code = code << 6 | (byte(i) & 0x3F);
    }
    constexpr std::array<u32, 5> Smallest{0, 0, 0x80, 0x800, 0x10000};
    const bool is_control = code < 0xA0;
    const bool is_direction = (code >= 0x200E && code <= 0x200F) ||
                              (code >= 0x2028 && code <= 0x202E) ||
                              (code >= 0x2066 && code <= 0x2069) || code == 0xFEFF;
    const bool is_surrogate = code >= 0xD800 && code <= 0xDFFF;
    if (code < Smallest[length] || code > 0x10FFFF || is_control || is_direction || is_surrogate) {
        return 0;
    }
    return length;
}

/// One line that is safe to show, with at most so many characters
std::string Line(std::string_view text, std::size_t most) {
    std::string line;
    std::size_t count = 0;
    while (!text.empty() && count < most) {
        std::size_t length = CharacterAt(text);
        if (length == 0) { // A line break becomes a space
            if (!line.empty() && line.back() != ' ' && static_cast<u8>(text.front()) < 0x80) {
                line += ' ';
                ++count;
            }
            length = 1;
        } else if (length > 1 || text.front() != ' ' || (!line.empty() && line.back() != ' ')) {
            line += text.substr(0, length);
            ++count;
        }
        text.remove_prefix(length);
    }
    while (line.ends_with(' ')) {
        line.pop_back();
    }
    return line;
}

std::optional<u64> GameFrom(std::string_view text) {
    u64 game = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), game, 16);
    if (text.size() != 16 || error != std::errc{} || end != text.data() + text.size() ||
        game == 0) {
        return {};
    }
    return game;
}

/// Only letters and digits, which are the same in every region
std::string Plain(std::string_view title) {
    std::string plain;
    for (const char c : title) {
        if (c >= 'A' && c <= 'Z') {
            plain += static_cast<char>(c - 'A' + 'a');
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || static_cast<u8>(c) >= 0x80) {
            plain += c;
        }
    }
    return plain;
}

std::string SettingsFile(const std::string& name, std::string_view end) {
    return fmt::format("{}custom/{}{}", FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir), name,
                       end);
}

constexpr std::string_view OldEnd = ".before-profile";

/// Not longer than any real one
constexpr std::size_t MaxTitleLength = 128;

bool WriteWhole(const std::string& path, std::string_view text) {
    return FileUtil::CreateFullPath(path) &&
           FileUtil::ReplaceWhole(
               path, {std::span{reinterpret_cast<const u8*>(text.data()), text.size()}});
}

} // Anonymous namespace

std::span<const Field> Fields() {
    return AllFields;
}

const Field* FindField(std::string_view key) {
    const auto found = std::ranges::find(AllFields, key, &Field::key);
    return found == AllFields.end() ? nullptr : &*found;
}

std::vector<Value> CurrentValues() {
    std::vector<Value> current;
    for (const Field& field : AllFields) {
        if (std::string text = field.get(); !text.empty()) {
            current.push_back({&field, std::move(text)});
        }
    }
    return current;
}

std::string ToText(const Profile& profile) {
    std::string text =
        fmt::format("{}\nformat = {}\ngame = {:016X}\n", Headline, Format, profile.game);
    const auto add = [&text](std::string_view key, const std::string& value) {
        if (!value.empty()) {
            text += fmt::format("{} = {}\n", key, value);
        }
    };
    add("title", Line(profile.title, MaxTitleLength));
    add("name", Line(profile.name, MaxNameLength));
    add("note", Line(profile.note, MaxNoteLength));
    add("made with", Line(profile.made_with, MaxNameLength));
    for (const Value& value : profile.values) {
        add(value.field->key, value.text);
    }
    return text;
}

Found Parse(std::string_view text) {
    Found found;
    const auto begin = text.find(Headline);
    if (text.size() > MaxFileSize || begin == std::string_view::npos) {
        return found;
    }
    text.remove_prefix(begin + Headline.size());

    Profile& profile = found.profile;
    std::optional<u32> format;
    while (!text.empty()) {
        const auto end = std::min(text.find('\n'), text.size());
        const std::string_view line = Trimmed(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        const auto equals = line.find('=');
        if (equals == std::string_view::npos) {
            if (line == Headline) {
                break; // Another one
            }
            continue;
        }
        const std::string_view key = Trimmed(line.substr(0, equals));
        const std::string_view value = Trimmed(line.substr(equals + 1));
        if (key == "format") {
            format = Number<u32>(value);
        } else if (key == "game") {
            profile.game = GameFrom(value).value_or(0);
        } else if (key == "title") {
            profile.title = Line(value, MaxTitleLength);
        } else if (key == "name") {
            profile.name = Line(value, MaxNameLength);
        } else if (key == "note") {
            profile.note = Line(value, MaxNoteLength);
        } else if (key == "made with") {
            profile.made_with = Line(value, MaxNameLength);
        } else if (const Field* field = FindField(key); field && !field->to_stored(value).empty()) {
            // Through the setting and back, so that nothing else of the text stays
            std::string known = field->from_stored(field->to_stored(value));
            if (std::ranges::find(profile.values, field, &Value::field) == profile.values.end()) {
                profile.values.push_back({field, std::move(known)});
            }
        } else {
            ++found.skipped;
        }
    }

    if (format && *format > Format) {
        found.problem = Problem::Newer;
    } else if (!format || *format == 0 || profile.game == 0) {
        found.problem = Problem::NoProfile;
    } else {
        found.problem = profile.values.empty() ? Problem::Empty : Problem::None;
    }
    return found;
}

Fit FitOf(const Profile& profile, u64 game, std::string_view title) {
    if (profile.game == game) {
        return Fit::Same;
    }
    const std::string plain = Plain(title);
    return !plain.empty() && plain == Plain(profile.title) ? Fit::OtherRegion : Fit::OtherGame;
}

std::string FileNameFor(const Profile& profile) {
    std::string name =
        Line(profile.title.empty() ? fmt::format("{:016X}", profile.game) : profile.title,
             MaxNameLength);
    if (!profile.name.empty()) {
        name += " - " + Line(profile.name, MaxNameLength);
    }
    std::string allowed;
    for (const char c : name) {
        if (c == ':' && !allowed.empty()) {
            allowed += " -";
        } else if (std::string_view{"<>:\"/\\|?*"}.find(c) == std::string_view::npos) {
            allowed += c;
        }
    }
    allowed.erase(0, allowed.find_first_not_of(" ."));
    return fmt::format("{}.{}", allowed.empty() ? "Profile" : allowed, Extension);
}

bool KeepOldSettings(const std::string& name) {
    const std::string now = SettingsFile(name, ".ini");
    std::string text;
    if (FileUtil::Exists(now) &&
        FileUtil::ReadFileToString(false, now, text) != FileUtil::GetSize(now)) {
        return false;
    }
    return WriteWhole(SettingsFile(name, OldEnd), text);
}

bool HasOldSettings(const std::string& name) {
    return FileUtil::Exists(SettingsFile(name, OldEnd));
}

bool BringBackOldSettings(const std::string& name) {
    const std::string now = SettingsFile(name, ".ini");
    const std::string old = SettingsFile(name, OldEnd);
    std::string text;
    if (!FileUtil::Exists(old) ||
        FileUtil::ReadFileToString(false, old, text) != FileUtil::GetSize(old)) {
        return false;
    }
    if (text.empty()) { // There were none
        if (FileUtil::Exists(now) && !FileUtil::Delete(now)) {
            return false;
        }
    } else if (!WriteWhole(now, text)) {
        return false;
    }
    return FileUtil::Delete(old);
}

} // namespace Fusion::Profile
