// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <string_view>
#include <utility>
#include <lodepng.h>
#include "common/file_util.h"
#include "common/string_util.h"
#include "fusion/launcher/theme_file.h"
#include "fusion/launcher/wave_file.h"

namespace Fusion::Launcher {

namespace {

// Far more than a real theme needs. They keep a broken or hostile file from filling the memory.
constexpr u64 MaxContainer = u64{1} << 30;
constexpr u64 MaxBody = 16 << 20;
constexpr u64 MaxMusic = 64 << 20;
constexpr u64 MaxPicture = 16 << 20;
constexpr u64 MaxInnerZip = 128 << 20;
constexpr u64 MaxTable = 16 << 20;
constexpr u64 MaxTotal = 512 << 20; ///< Unpacked from one file, all in all
constexpr std::size_t MaxThemes = 256;
constexpr std::size_t MaxFiles = 65536;
constexpr std::size_t MaxPath = 512;

constexpr u8 Lz11 = 0x11; ///< What compressed data starts with
constexpr u64 BodyHeaderSize = 0xC4;
constexpr u64 InfoSize = 0x36C0;

bool Fits(u64 total, u64 position, u64 length) {
    return position <= total && length <= total - position;
}

/// Reads a little-endian number. What lies past the end reads as 0, so that no caller has to check
/// each field.
template <typename T>
T Get(std::span<const u8> data, u64 position) {
    if (!Fits(data.size(), position, sizeof(T))) {
        return 0;
    }
    u64 value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        value |= u64{data[static_cast<std::size_t>(position) + i]} << (8 * i);
    }
    return static_cast<T>(value);
}

/// The same for the big-endian numbers in a title's metadata.
template <typename T>
T GetBig(std::span<const u8> data, u64 position) {
    if (!Fits(data.size(), position, sizeof(T))) {
        return 0;
    }
    u64 value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        value = value << 8 | data[static_cast<std::size_t>(position) + i];
    }
    return static_cast<T>(value);
}

/// The part of `data` that is really there.
std::span<const u8> Part(std::span<const u8> data, u64 position, u64 length) {
    if (position >= data.size()) {
        return {};
    }
    const u64 left = data.size() - position;
    return data.subspan(static_cast<std::size_t>(position),
                        static_cast<std::size_t>(std::min(left, length)));
}

constexpr u32 Magic(const char (&name)[5]) {
    u32 value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value |= u32{static_cast<u8>(name[i])} << (8 * i);
    }
    return value;
}

// Compression

std::optional<std::vector<u8>> Unpack(std::span<const u8> data, u64 limit) {
    if (data.empty()) {
        return std::nullopt;
    }
    if (data[0] != Lz11) {
        if (data.size() > limit) {
            return std::nullopt;
        }
        return std::vector<u8>(data.begin(), data.end());
    }
    std::size_t in = 4;
    u64 size = Get<u32>(data, 0) >> 8;
    if (size == 0) {
        size = Get<u32>(data, 4);
        in = 8;
    }
    if (size == 0 || size > limit) {
        return std::nullopt;
    }
    std::vector<u8> result(static_cast<std::size_t>(size));
    std::size_t out = 0;
    while (out < result.size()) {
        if (in >= data.size()) {
            return std::nullopt;
        }
        const u8 flags = data[in++];
        for (u32 bit = 0x80; bit != 0 && out < result.size(); bit >>= 1) {
            if ((flags & bit) == 0) {
                if (in >= data.size()) {
                    return std::nullopt;
                }
                result[out++] = data[in++];
                continue;
            }
            const u32 kind = Get<u8>(data, in) >> 4;
            const std::size_t bytes = kind == 0 ? 3 : kind == 1 ? 4 : 2;
            if (!Fits(data.size(), in, bytes)) {
                return std::nullopt;
            }
            u32 token = 0;
            for (std::size_t i = 0; i < bytes; ++i) {
                token = token << 8 | data[in++];
            }
            const std::size_t distance = (token & 0xFFF) + 1;
            std::size_t length = token >> 12;
            if (kind == 0) {
                length += 0x11;
            } else if (kind == 1) {
                length = (length & 0xFFFF) + 0x111;
            } else {
                length += 1;
            }
            if (distance > out) {
                return std::nullopt;
            }
            length = std::min(length, result.size() - out);
            // What is copied may start with what this copy has just written.
            for (; length != 0; --length, ++out) {
                result[out] = result[out - distance];
            }
        }
    }
    return result;
}

// The body

/// Takes one colour after the other.
class ColorReader {
public:
    ColorReader(std::span<const u8> data_, u64 position_) : data{data_}, position{position_} {}

    Color Rgb() {
        const Color color{Get<u8>(data, position), Get<u8>(data, position + 1),
                          Get<u8>(data, position + 2), 255};
        position += 3;
        return color;
    }

    Color Rgba() {
        Color color = Rgb();
        color.a = Get<u8>(data, position++);
        return color;
    }

private:
    std::span<const u8> data;
    u64 position;
};

/// Where a block of the body is, if the theme has it and it is really there.
std::optional<u64> FindBlock(std::span<const u8> body, u64 offset_field, u64 size) {
    const u64 position = Get<u32>(body, offset_field);
    if (position < BodyHeaderSize || !Fits(body.size(), position, size)) {
        return std::nullopt;
    }
    return position;
}

/// The same for a block with a field that switches it on.
std::optional<u64> FindBlock(std::span<const u8> body, u64 flag_field, u64 offset_field, u64 size) {
    return Get<u32>(body, flag_field) == 0 ? std::nullopt : FindBlock(body, offset_field, size);
}

std::optional<ConsoleTheme::Shaded> ReadShaded(std::span<const u8> body, std::optional<u64> at) {
    if (!at) {
        return std::nullopt;
    }
    ColorReader colors{body, *at};
    return ConsoleTheme::Shaded{colors.Rgb(), colors.Rgb(), colors.Rgb(), colors.Rgba()};
}

std::optional<ConsoleTheme::Button> ReadButton(std::span<const u8> body, std::optional<u64> at) {
    if (!at) {
        return std::nullopt;
    }
    ConsoleTheme::Button button;
    const float shadow_position = std::bit_cast<float>(Get<u32>(body, *at));
    button.text_shadow_position = std::isfinite(shadow_position) ? shadow_position : 0.0f;
    ColorReader colors{body, *at + 4};
    button.dark = colors.Rgb();
    button.main = colors.Rgb();
    button.light = colors.Rgb();
    button.shadow = colors.Rgba();
    button.glow = colors.Rgb();
    button.text_shadow = colors.Rgb();
    button.text = colors.Rgb();
    button.text_selected = colors.Rgb();
    return button;
}

std::optional<ConsoleTheme::TopColor> ReadTopColor(std::span<const u8> body, bool with_pattern) {
    const auto at = FindBlock(body, 0x14, with_pattern ? 7 : 5);
    if (!at) {
        return std::nullopt;
    }
    ConsoleTheme::TopColor top;
    top.color = ColorReader{body, *at}.Rgb();
    top.gradient = Get<u8>(body, *at + 3);
    top.pattern_opacity = Get<u8>(body, *at + 4);
    if (with_pattern) {
        top.alternate_opacity = Get<u8>(body, *at + 5);
        top.gradient_color = Get<u8>(body, *at + 6);
    }
    // All of them are percentages to one source and bytes to another. A color over 100 can only be
    // a byte.
    if (std::max({top.color.r, top.color.g, top.color.b}) <= 100) {
        for (u8* value : {&top.color.r, &top.color.g, &top.color.b, &top.gradient,
                          &top.pattern_opacity, &top.alternate_opacity, &top.gradient_color}) {
            *value = static_cast<u8>(std::min(*value * 255 / 100, 255));
        }
    }
    return top;
}

/// The number is that of the bytes for a pixel.
enum class PixelFormat : u32 { A8 = 1, RGB565 = 2, BGR888 = 3 };

/// Reads the left upper part of a texture. Textures are made of tiles of 8x8 pixels, in which the
/// pixels follow a Z-shaped curve.
Picture ReadPicture(std::span<const u8> body, u64 offset_field, PixelFormat format,
                    u32 texture_width, u32 width, u32 height) {
    const u32 pixel_size = static_cast<u32>(format);
    const u32 tile_size = 64 * pixel_size;
    const u32 row_size = texture_width / 8 * tile_size;
    const auto at = FindBlock(body, offset_field, u64{(height + 7) / 8} * row_size);
    if (!at) {
        return {};
    }
    const u8* const texture = body.data() + *at;
    Picture picture{width, height, std::vector<u8>(std::size_t{width} * height * 3)};
    u8* out = picture.rgb.data();
    for (u32 y = 0; y < height; ++y) {
        for (u32 x = 0; x < width; ++x) {
            const u32 in_tile =
                (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3;
            const u8* const pixel =
                texture + y / 8 * row_size + x / 8 * tile_size + in_tile * pixel_size;
            switch (format) {
            case PixelFormat::A8:
                out[0] = out[1] = out[2] = pixel[0];
                break;
            case PixelFormat::RGB565: {
                const u32 r = pixel[1] >> 3;
                const u32 g = (pixel[1] & 7u) << 3 | pixel[0] >> 5;
                const u32 b = pixel[0] & 31u;
                out[0] = static_cast<u8>(r << 3 | r >> 2);
                out[1] = static_cast<u8>(g << 2 | g >> 4);
                out[2] = static_cast<u8>(b << 3 | b >> 2);
                break;
            }
            case PixelFormat::BGR888:
                out[0] = pixel[2];
                out[1] = pixel[1];
                out[2] = pixel[0];
                break;
            }
            out += 3;
        }
    }
    return picture;
}

SoundBank ReadSounds(std::span<const u8> body) {
    constexpr u64 ScrollParameters = 9 * 4;
    SoundBank bank;
    bank.effect_volumes.fill(1.0f);
    if (Get<u32>(body, 0xB8) == 0) {
        return bank;
    }
    const auto sounds = Part(body, Get<u32>(body, 0xC0), Get<u32>(body, 0xBC));
    if (Get<u32>(body, 0xC0) < BodyHeaderSize || sounds.size() < 8) {
        return bank;
    }
    const auto volume = [&](u64 position) {
        return static_cast<float>(std::min<u32>(Get<u32>(sounds, position), 100)) / 100.0f;
    };
    bank.music_volume = volume(4);
    u64 position = 8;
    for (std::size_t i = 0; i < NUM_EFFECTS && Fits(sounds.size(), position, 8); ++i) {
        const u32 size = Get<u32>(sounds, position);
        bank.effect_volumes[i] = volume(position + 4);
        position += 8;
        if (i == static_cast<std::size_t>(Effect::Scroll)) {
            position += ScrollParameters;
        }
        if (auto sound = DecodeWave(Part(sounds, position, size))) {
            bank.effects[i] = std::make_shared<const Sound>(std::move(*sound));
        }
        position += size;
    }
    return bank;
}

bool ReadTop(std::span<const u8> body, ConsoleTheme& theme) {
    using Draw = ConsoleTheme::Draw;
    using Frame = ConsoleTheme::TopFrame;
    const u32 frame = Get<u32>(body, 0x10);
    if (frame == static_cast<u32>(Frame::Scroll) || frame == static_cast<u32>(Frame::SlowScroll)) {
        theme.top_frame = static_cast<Frame>(frame);
    }
    switch (Get<u32>(body, 0xC)) {
    case static_cast<u32>(Draw::Color):
        theme.top_color = ReadTopColor(body, false);
        theme.top_draw = theme.top_color ? Draw::Color : Draw::None;
        return true;
    case static_cast<u32>(Draw::ColorAndPattern):
        theme.top_color = ReadTopColor(body, true);
        if (theme.top_color) {
            theme.top_draw = Draw::ColorAndPattern;
            theme.top = ReadPicture(body, 0x18, PixelFormat::A8, 64, 64, 64);
            theme.top_pattern = ReadPicture(body, 0x1C, PixelFormat::A8, 64, 64, 64);
        }
        return true;
    case static_cast<u32>(Draw::Picture): {
        const bool wide = theme.top_frame != Frame::Single;
        theme.top_draw = Draw::Picture;
        theme.top =
            ReadPicture(body, 0x18, PixelFormat::RGB565, wide ? 1024 : 512, wide ? 1008 : 412, 240);
        return !theme.top.Empty();
    }
    default:
        return true;
    }
}

bool ReadBottom(std::span<const u8> body, ConsoleTheme& theme) {
    using Draw = ConsoleTheme::Draw;
    using Frame = ConsoleTheme::BottomFrame;
    const u32 frame = Get<u32>(body, 0x24);
    if (frame <= static_cast<u32>(Frame::Bounce)) {
        theme.bottom_frame = static_cast<Frame>(frame);
    }
    switch (Get<u32>(body, 0x20)) {
    case static_cast<u32>(Draw::Color):
        theme.bottom_draw = Draw::Color;
        return true;
    case static_cast<u32>(Draw::Picture): {
        u32 width = 1008;
        if (theme.bottom_frame == Frame::Single) {
            width = 320;
        } else if (theme.bottom_frame == Frame::Flip || theme.bottom_frame == Frame::Bounce) {
            width = 960;
        }
        theme.bottom_draw = Draw::Picture;
        theme.bottom =
            ReadPicture(body, 0x28, PixelFormat::RGB565, width == 320 ? 512 : 1024, width, 240);
        return !theme.bottom.Empty();
    }
    default:
        return true;
    }
}

void ReadColors(std::span<const u8> body, ConsoleTheme& theme) {
    if (const auto at = FindBlock(body, 0x2C, 0x30, 12)) {
        ColorReader colors{body, *at};
        theme.cursor = ConsoleTheme::Cursor{colors.Rgb(), colors.Rgb(), colors.Rgb(), colors.Rgb()};
    }
    // The only shadow of its kind without an alpha value. The byte after it is always 0.
    if (const auto at = FindBlock(body, 0x34, 0x38, 12)) {
        ColorReader colors{body, *at};
        theme.folder = ConsoleTheme::Shaded{colors.Rgb(), colors.Rgb(), colors.Rgb(), colors.Rgb()};
    }
    theme.file = ReadShaded(body, FindBlock(body, 0x48, 0x4C, 13));
    theme.arrow_button = ReadShaded(body, FindBlock(body, 0x5C, 0x60, 13));
    if (const auto at = FindBlock(body, 0x64, 0x68, 9)) {
        ColorReader colors{body, *at};
        theme.arrow = ConsoleTheme::Arrow{colors.Rgb(), colors.Rgb(), colors.Rgb()};
    }
    theme.open_button = ReadButton(body, FindBlock(body, 0x6C, 0x70, 29));
    theme.close_button = ReadButton(body, FindBlock(body, 0x6C, 0x74, 29));
    if (Get<u32>(body, 0x78) == static_cast<u32>(ConsoleTheme::TitleText::Hidden)) {
        theme.title_text = ConsoleTheme::TitleText::Hidden;
    } else if (const auto at = FindBlock(body, 0x78, 0x7C, 13)) {
        ColorReader colors{body, *at};
        theme.title_text = ConsoleTheme::TitleText::Colored;
        theme.title = ConsoleTheme::Title{colors.Rgb(), colors.Rgb(), colors.Rgba(), colors.Rgb()};
    }
    theme.bottom_inner = ReadShaded(body, FindBlock(body, 0x80, 0x84, 13));
    if (const auto at = FindBlock(body, 0x88, 0x8C, 9)) {
        ColorReader colors{body, *at};
        theme.bottom_outer = ConsoleTheme::Outer{colors.Rgb(), colors.Rgb(), colors.Rgb()};
    }
    theme.folder_background = ReadShaded(body, FindBlock(body, 0x90, 0x94, 13));
    theme.folder_arrow = ReadButton(body, FindBlock(body, 0x98, 0x9C, 29));
    if (const auto at = FindBlock(body, 0xA0, 0xA4, 21)) {
        ColorReader colors{body, *at};
        theme.bottom_corner =
            ConsoleTheme::BottomCorner{colors.Rgb(), colors.Rgb(), colors.Rgb(), colors.Rgb(),
                                       colors.Rgb(), colors.Rgb(), colors.Rgb()};
    }
    if (const auto at = FindBlock(body, 0xA8, 0xAC, 12)) {
        ColorReader colors{body, *at};
        theme.top_corner =
            ConsoleTheme::TopCorner{colors.Rgb(), colors.Rgb(), colors.Rgb(), colors.Rgb()};
    }
    if (const auto at = FindBlock(body, 0xB0, 0xB4, 6)) {
        ColorReader colors{body, *at};
        theme.demo = ConsoleTheme::Demo{colors.Rgb(), colors.Rgb()};
    }
}

bool HasHeader(std::span<const u8> body) {
    return body.size() >= BodyHeaderSize && Get<u32>(body, 0) == 1;
}

/// Whether ParseThemeBody can read it.
bool IsBody(const std::optional<std::vector<u8>>& body) {
    ConsoleTheme theme;
    return body && HasHeader(*body) && ReadTop(*body, theme) && ReadBottom(*body, theme);
}

// Text

bool IsUtf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const u8 lead = static_cast<u8>(text[i++]);
        const int more = lead < 0x80                   ? 0
                         : lead >= 0xC2 && lead < 0xE0 ? 1
                         : lead >= 0xE0 && lead < 0xF0 ? 2
                         : lead >= 0xF0 && lead < 0xF5 ? 3
                                                       : -1;
        if (more < 0) {
            return false;
        }
        for (int k = 0; k < more; ++k, ++i) {
            if (i >= text.size() || (static_cast<u8>(text[i]) & 0xC0) != 0x80) {
                return false;
            }
        }
    }
    return true;
}

/// What Windows writes into a zip, unless a name needs more letters than this has.
std::string FromCodePage437(std::string_view text) {
    static constexpr std::u16string_view Upper =
        u"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜ¢£¥₧ƒáíóúñÑªº¿⌐¬½¼¡«»░▒▓│┤╡╢╖╕╣║╗╝╜╛┐"
        u"└┴┬├─┼╞╟╚╔╩╦╠═╬╧╨╤╥╙╘╒╓╫╪┘┌█▄▌▐▀αßΓπΣσµτΦΘΩδ∞φε∩≡±≥≤⌠⌡÷≈°∙·√ⁿ²■ ";
    static_assert(Upper.size() == 128);
    std::u16string wide;
    for (const char c : text) {
        const u8 byte = static_cast<u8>(c);
        wide += byte < 0x80 ? static_cast<char16_t>(byte) : Upper[byte - 0x80];
    }
    return Common::UTF16ToUTF8(wide);
}

/// Makes text fit for one line, whatever bytes it has.
std::string OneLine(std::string_view text) {
    // Goes there and back to leave out what is not UTF-8.
    std::string result = Common::UTF16ToUTF8(Common::UTF8ToUTF16(text));
    for (char& c : result) {
        if (static_cast<u8>(c) < 0x20 || c == 0x7F) {
            c = ' ';
        }
    }
    const std::size_t first = result.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    return result.substr(first, result.find_last_not_of(' ') - first + 1);
}

std::string FirstLine(std::span<const u8> text) {
    const std::string_view all{reinterpret_cast<const char*>(text.data()), text.size()};
    return OneLine(all.substr(0, all.find_first_of("\r\n")));
}

std::string FromUtf16(std::span<const u8> data) {
    std::u16string text;
    for (std::size_t i = 0; i + 1 < data.size(); i += 2) {
        const auto c = static_cast<char16_t>(Get<u16>(data, i));
        if (c == 0) {
            break;
        }
        text.push_back(c);
    }
    return OneLine(Common::UTF16ToUTF8(text));
}

bool EqualNames(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [&](char x, char y) { return lower(x) == lower(y); });
}

bool HasName(std::string_view name, std::initializer_list<std::string_view> names) {
    return std::any_of(names.begin(), names.end(),
                       [&](std::string_view other) { return EqualNames(name, other); });
}

bool EndsWith(std::string_view name, std::string_view end) {
    return name.size() >= end.size() && EqualNames(name.substr(name.size() - end.size()), end);
}

/// Whether the text in the brackets at the end of a dump's name is a version or a region.
bool IsDumpTag(std::string_view tag) {
    if (tag.size() >= 2 && (tag[0] == 'v' || tag[0] == 'V') && tag[1] >= '0' && tag[1] <= '9') {
        return true;
    }
    return HasName(tag, {"W", "U", "E", "J", "K", "USA", "EUR", "JPN", "KOR", "World", "Europe",
                         "Japan", "Korea", "decrypted"});
}

/// Makes a title from the name of a file or folder: "Lantern_ Two Worlds (CTR-N-THEME) (v0.0.0)
/// (W)-decrypted" becomes "Lantern: Two Worlds".
std::string TitleFromName(std::string_view file_name) {
    std::string name = OneLine(file_name);
    name.resize(std::min(name.find(" (CTR-"), name.size()));
    for (;;) {
        if (EndsWith(name, "-decrypted") || EndsWith(name, "_decrypted")) {
            name.resize(name.size() - 10);
            continue;
        }
        const std::size_t open = name.rfind('(');
        if (!name.ends_with(')') || open == std::string::npos ||
            !IsDumpTag(std::string_view{name}.substr(open + 1, name.size() - open - 2))) {
            break;
        }
        name.resize(open);
        name.resize(name.find_last_not_of(' ') + 1);
    }
    // Windows has no ':' in file names, so programs write "_" instead.
    for (std::size_t at = 1; (at = name.find("_ ", at)) != std::string::npos; ++at) {
        if (name[at - 1] != ' ') {
            name[at] = ':';
        }
    }
    return OneLine(name);
}

std::string_view WithoutExtension(std::string_view name) {
    constexpr std::size_t LongestExtension = 5;
    const std::size_t dot = name.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || name.size() - dot > LongestExtension) {
        return name;
    }
    return name.substr(0, dot);
}

struct Titles {
    std::string name;
    std::string description;
    std::string author;
};

Titles ReadInfo(std::span<const u8> info) {
    constexpr std::size_t Languages = 16;
    constexpr std::size_t English = 1;
    constexpr u64 TitleSize = 0x200;
    const auto read = [&](std::size_t language) {
        const u64 title = 8 + language * TitleSize;
        return Titles{FromUtf16(Part(info, title, 0x80)),
                      FromUtf16(Part(info, title + 0x80, 0x100)),
                      FromUtf16(Part(info, title + 0x180, 0x80))};
    };
    if (Get<u32>(info, 0) != Magic("SMDH")) {
        return {};
    }
    Titles titles = read(English);
    for (std::size_t i = 0; i < Languages && titles.name.empty(); ++i) {
        titles = read(i);
    }
    return titles;
}

// Containers

/// Bytes that are read when they are needed: a file, memory, or a part of them.
class Source {
public:
    static std::optional<Source> Open(const std::string& path) {
        auto file = std::make_shared<FileUtil::IOFile>(path, "rb");
        if (!file->IsOpen()) {
            return std::nullopt;
        }
        Source source;
        source.size = file->GetSize();
        source.file = std::move(file);
        return source;
    }

    explicit Source(std::vector<u8> data)
        : memory{std::make_shared<const std::vector<u8>>(std::move(data))}, size{memory->size()} {}

    u64 Size() const {
        return size;
    }

    /// How much memory it takes, 0 for a file.
    u64 InMemory() const {
        return memory ? memory->size() : 0;
    }

    bool Read(u64 position, std::span<u8> out) const {
        if (!Fits(size, position, out.size())) {
            return false;
        }
        if (memory) {
            std::copy_n(memory->data() + start + position, out.size(), out.data());
            return true;
        }
        return file->ReadAtBytes(out.data(), out.size(),
                                 static_cast<std::size_t>(start + position)) == out.size();
    }

    std::optional<std::vector<u8>> Read(u64 position, u64 length, u64 limit) const {
        if (length > limit || !Fits(size, position, length)) {
            return std::nullopt;
        }
        std::vector<u8> data(static_cast<std::size_t>(length));
        if (!Read(position, data)) {
            return std::nullopt;
        }
        return data;
    }

    /// Reads as much as there is and leaves the rest 0.
    template <std::size_t N>
    std::array<u8, N> ReadHeader(u64 position = 0) const {
        std::array<u8, N> header{};
        if (position < size) {
            const std::size_t length = static_cast<std::size_t>(std::min<u64>(N, size - position));
            if (!Read(position, std::span{header}.first(length))) {
                header.fill(0);
            }
        }
        return header;
    }

    /// The part of it that is really there.
    Source Part(u64 position, u64 length) const {
        Source part = *this;
        position = std::min(position, size);
        part.start += position;
        part.size = std::min(length, size - position);
        return part;
    }

private:
    Source() = default;

    std::shared_ptr<FileUtil::IOFile> file;
    std::shared_ptr<const std::vector<u8>> memory;
    u64 start = 0;
    u64 size = 0;
};

/// A file in a folder, a zip or a title.
struct Entry {
    std::string path; ///< With '/' between the folders
    /// Fails if the file is damaged, or larger than the limit after unpacking.
    std::function<std::optional<Source>(u64 limit)> open;

    std::string_view Name() const {
        return std::string_view{path}.substr(path.rfind('/') + 1);
    }

    std::string_view Folder() const {
        return std::string_view{path}.substr(0, path.rfind('/') + 1);
    }
};

void ListFolder(const std::string& folder, const std::string& prefix, u32 depth,
                std::vector<Entry>& entries) {
    FileUtil::ForeachDirectoryEntry(
        nullptr, folder, [&](u64*, const std::string& directory, const std::string& name) {
            if (entries.size() >= MaxFiles) {
                return false;
            }
            const std::string path = directory + "/" + name;
            if (!FileUtil::IsDirectory(path)) {
                entries.push_back({prefix + name, [path](u64) { return Source::Open(path); }});
            } else if (depth > 0) {
                ListFolder(path, prefix + name + "/", depth - 1, entries);
            }
            return true;
        });
    // The system lists them in any order.
    if (prefix.empty()) {
        std::sort(entries.begin(), entries.end(),
                  [](const Entry& a, const Entry& b) { return a.path < b.path; });
    }
}

struct ZippedFile {
    u16 method = 0;
    u32 crc = 0;
    u32 packed_size = 0;
    u32 size = 0;
    u64 header = 0;
};

std::optional<Source> OpenZipped(const Source& zip, const ZippedFile& file, u64 limit) {
    constexpr u16 Stored = 0;
    constexpr u16 Deflated = 8;
    const auto header = zip.ReadHeader<30>(file.header);
    // Deflate makes nothing much larger, so more than this is not needed for the size it claims.
    const u64 packed_limit = u64{file.size} + file.size / 256 + 1024;
    if (file.size > limit || Get<u32>(header, 0) != Magic("PK\3\4")) {
        return std::nullopt;
    }
    const u64 start = file.header + header.size() + Get<u16>(header, 26) + Get<u16>(header, 28);
    auto packed = zip.Read(start, file.packed_size, packed_limit);
    if (!packed) {
        return std::nullopt;
    }
    if (file.method == Deflated && file.size != 0) {
        LodePNGDecompressSettings settings;
        lodepng_decompress_settings_init(&settings);
        settings.max_output_size = file.size;
        unsigned char* data = nullptr;
        std::size_t size = 0;
        const unsigned error =
            lodepng_inflate(&data, &size, packed->data(), packed->size(), &settings);
        const std::unique_ptr<unsigned char, decltype(&std::free)> owner{data, &std::free};
        if (error != 0) {
            return std::nullopt;
        }
        packed->assign(data, data + size);
    } else if (file.method != Stored && file.method != Deflated) {
        return std::nullopt;
    } else if (file.size == 0) {
        packed->clear();
    }
    if (packed->size() != file.size || lodepng_crc32(packed->data(), packed->size()) != file.crc) {
        return std::nullopt;
    }
    return Source{std::move(*packed)};
}

/// Lists a zip by the directory at its end, which has the sizes also where the files' own headers
/// leave them out.
std::optional<std::vector<Entry>> ListZip(const Source& zip) {
    constexpr u64 EndSize = 22;
    constexpr u64 LongestComment = 0xFFFF;
    constexpr u64 FileSize = 46;
    constexpr u16 EncryptedFlag = 1;
    constexpr u16 Utf8Flag = 0x800;
    const u64 tail_size = std::min(zip.Size(), EndSize + LongestComment);
    const auto tail = zip.Read(zip.Size() - tail_size, tail_size, tail_size);
    if (!tail || tail_size < EndSize) {
        return std::nullopt;
    }
    u64 end = tail_size - EndSize;
    while (Get<u32>(*tail, end) != Magic("PK\5\6")) {
        if (end-- == 0) {
            return std::nullopt;
        }
    }
    const u64 directory_size = Get<u32>(*tail, end + 12);
    const u64 directory_start = Get<u32>(*tail, end + 16);
    const u64 directory_end = zip.Size() - tail_size + end;
    if (directory_start + directory_size > directory_end) {
        return std::nullopt;
    }
    // Something may stand before the zip that its offsets do not count.
    const u64 base = directory_end - directory_size - directory_start;
    const auto directory = zip.Read(base + directory_start, directory_size, MaxTable);
    if (!directory) {
        return std::nullopt;
    }
    std::vector<Entry> entries;
    for (u64 at = 0; Get<u32>(*directory, at) == Magic("PK\1\2") && entries.size() < MaxFiles;) {
        const u64 name_size = Get<u16>(*directory, at + 28);
        const auto name = Part(*directory, at + FileSize, name_size);
        const ZippedFile file{
            .method = Get<u16>(*directory, at + 10),
            .crc = Get<u32>(*directory, at + 16),
            .packed_size = Get<u32>(*directory, at + 20),
            .size = Get<u32>(*directory, at + 24),
            .header = base + Get<u32>(*directory, at + 42),
        };
        const u16 flags = Get<u16>(*directory, at + 8);
        at += FileSize + name_size + Get<u16>(*directory, at + 30) + Get<u16>(*directory, at + 32);
        if ((flags & EncryptedFlag) != 0 || name.size() > MaxPath) {
            continue;
        }
        std::string path(name.begin(), name.end());
        if ((flags & Utf8Flag) == 0 && !IsUtf8(path)) {
            path = FromCodePage437(path);
        }
        std::replace(path.begin(), path.end(), '\\', '/');
        entries.push_back(
            {std::move(path), [zip, file](u64 limit) { return OpenZipped(zip, file, limit); }});
    }
    return entries;
}

/// Lists the files in the RomFS of a title. Follows only as many links as its tables have room for,
/// so that links in a circle come to an end.
std::optional<std::vector<Entry>> ListRomFS(const Source& romfs) {
    constexpr u64 Level3 = 0x1000; ///< The hashes before it take less than a block
    constexpr u32 HeaderSize = 0x28;
    constexpr u32 MaxDepth = 8;
    const auto header = romfs.ReadHeader<HeaderSize>(Level3);
    if (Get<u32>(header, 0) != HeaderSize) {
        return std::nullopt;
    }
    const auto folders =
        romfs.Read(Level3 + Get<u32>(header, 0xC), Get<u32>(header, 0x10), MaxTable);
    const auto files =
        romfs.Read(Level3 + Get<u32>(header, 0x1C), Get<u32>(header, 0x20), MaxTable);
    if (!folders || !files) {
        return std::nullopt;
    }
    const u64 data = Level3 + Get<u32>(header, 0x24);
    std::size_t files_left = std::min(files->size() / 0x20, MaxFiles);
    std::size_t folders_left = std::min(folders->size() / 0x18, MaxFiles);

    struct Folder {
        u32 offset;
        u32 depth;
        std::string path;
    };
    const auto read_name = [](std::span<const u8> table, u64 at,
                              u32 size) -> std::optional<std::string> {
        // Not even read if it is too long, because every link may lead to the same long name
        if (size > MaxPath * 2) {
            return std::nullopt;
        }
        return FromUtf16(Part(table, at, size));
    };
    std::vector<Entry> entries;
    std::vector<Folder> open{{0, 0, ""}};
    while (!open.empty()) {
        const Folder folder = std::move(open.back());
        open.pop_back();
        u32 file = Get<u32>(*folders, u64{folder.offset} + 0xC);
        for (; file < files->size() && files_left != 0; --files_left) {
            const u64 at = file;
            file = Get<u32>(*files, at + 4);
            const u64 start = Get<u64>(*files, at + 8);
            const u64 size = Get<u64>(*files, at + 0x10);
            const auto name = read_name(*files, at + 0x20, Get<u32>(*files, at + 0x1C));
            std::string path = folder.path + name.value_or("");
            if (!name || path.size() > MaxPath || start > MaxContainer) {
                continue;
            }
            entries.push_back(
                {std::move(path),
                 [romfs, position = data + start, size](u64 limit) -> std::optional<Source> {
                     if (size > limit || !Fits(romfs.Size(), position, size)) {
                         return std::nullopt;
                     }
                     return romfs.Part(position, size);
                 }});
        }
        u32 child = Get<u32>(*folders, u64{folder.offset} + 8);
        for (; child < folders->size() && folders_left != 0; --folders_left) {
            const u64 at = child;
            child = Get<u32>(*folders, at + 4);
            const auto name = read_name(*folders, at + 0x18, Get<u32>(*folders, at + 0x14));
            std::string path = folder.path + name.value_or("") + "/";
            if (name && path.size() <= MaxPath && folder.depth < MaxDepth) {
                open.push_back({static_cast<u32>(at), folder.depth + 1, std::move(path)});
            }
        }
    }
    return entries;
}

/// The files of one folder.
using Siblings = std::vector<const Entry*>;

const Entry* Find(const Siblings& files, std::string_view name) {
    const auto file = std::find_if(files.begin(), files.end(), [&](const Entry* entry) {
        return EqualNames(entry->Name(), name);
    });
    return file == files.end() ? nullptr : *file;
}

/// Looks for themes in all kinds of files and keeps what it finds.
class Finder {
public:
    void SearchFile(const std::string& path) {
        const auto source = Source::Open(path);
        if (!source) {
            result.error = ThemeFileError::NotFound;
            return;
        }
        if (source->Size() > MaxContainer) {
            return;
        }
        const std::string_view file_name = FileUtil::GetFilename(path);
        std::string name = TitleFromName(WithoutExtension(file_name));
        if (EqualNames(name, "theme") && path.size() > file_name.size() + 1) {
            // Dumps have the name of the theme on the folder that holds theme.zip
            name = TitleFromName(FileUtil::GetFilename(
                std::string_view{path}.substr(0, path.size() - file_name.size() - 1)));
        }
        const auto header = source->ReadHeader<0x200>();
        const u32 magic = Get<u32>(header, 0);
        if (magic == Magic("PK\3\4") || magic == Magic("PK\5\6")) {
            SearchZip(*source, name, 1);
        } else if (Get<u32>(header, 0x100) == Magic("NCSD")) {
            SearchNcsd(*source, name);
        } else if (Get<u32>(header, 0x100) == Magic("NCCH")) {
            if (const auto entries = ListNcch(*source)) {
                SearchEntries(*entries, name, 1);
            }
        } else if (magic == CiaHeaderSize && Get<u32>(header, 4) == 0) {
            SearchCia(*source, name);
        } else if (magic == 1 || header[0] == Lz11 ||
                   HasName(file_name, {"body_LZ.bin", "BodyCache.bin"})) {
            SearchBody(path, *source);
        }
    }

    void SearchFolder(const std::string& path) {
        constexpr u32 Depth = 3;
        std::vector<Entry> entries;
        ListFolder(path, "", Depth, entries);
        SearchEntries(entries, TitleFromName(FileUtil::GetFilename(path)), 1);
    }

    ThemeFileResult Finish() {
        if (!result.themes.empty()) {
            result.error = ThemeFileError::None;
        } else if (result.error == ThemeFileError::None) {
            result.error = encrypted ? ThemeFileError::Encrypted
                           : damaged ? ThemeFileError::Damaged
                                     : ThemeFileError::NotATheme;
        }
        return std::move(result);
    }

private:
    static constexpr u32 CiaHeaderSize = 0x2020;

    std::optional<Source> Open(const Entry& entry, u64 limit) {
        auto source = entry.open(std::min(limit, MaxTotal - loaded));
        if (!source) {
            // Unpacking a damaged file takes time too, so there must not be too many.
            loaded += std::min(MaxTotal - loaded, MaxTotal / 16);
        }
        return source;
    }

    /// Reads a whole file, unless it all gets too much.
    std::optional<std::vector<u8>> Load(const Entry& entry, u64 limit) {
        const auto source = Open(entry, limit);
        if (!source || source->Size() > MaxTotal - loaded) {
            return std::nullopt;
        }
        loaded += source->Size();
        return source->Read(0, source->Size(), limit);
    }

    /// Empty if there is no such file or it is damaged.
    std::vector<u8> Load(const Siblings& files, std::string_view name, u64 limit) {
        const Entry* const file = Find(files, name);
        return file ? Load(*file, limit).value_or(std::vector<u8>{}) : std::vector<u8>{};
    }

    std::vector<u8> LoadMusic(const Siblings& files) {
        std::vector<u8> music;
        for (const std::string_view name : {"bgm.bcstm", "BgmCache.bin", "bgm_LZ.bin", "bgm.bin"}) {
            if (music.empty()) {
                music = Load(files, name, MaxMusic);
            }
        }
        if (Get<u8>(music, 0) == Lz11) {
            music = Unpack(music, MaxMusic).value_or(std::vector<u8>{});
        }
        const u32 magic = Get<u32>(music, 0);
        if (magic != Magic("CSTM") && magic != Magic("CWAV")) {
            return {};
        }
        // The console keeps the music in a file of a fixed size, with zeros after it.
        const auto padding =
            std::find_if(music.rbegin(), music.rend(), [](u8 b) { return b != 0; });
        const std::size_t used = static_cast<std::size_t>(music.rend() - padding);
        music.resize(std::min(music.size(), std::max<std::size_t>(used, Get<u32>(music, 0xC))));
        return music;
    }

    /// `title` is what the list of themes in the same file says, if there is one. `fallback` is for
    /// themes without any name.
    void AddTheme(const Siblings& files, const Entry& body_entry, const Titles& title,
                  const std::string& fallback) {
        auto body = Load(body_entry, MaxBody);
        if (!IsBody(body ? Unpack(*body, MaxBody) : std::nullopt)) {
            // The console fills the file with zeros when it has no theme.
            const bool is_empty =
                body && std::all_of(body->begin(), body->end(), [](u8 b) { return b == 0; });
            damaged |= !is_empty;
            result.damaged += is_empty ? 0 : 1;
            return;
        }
        const std::string_view folder = body_entry.Folder();
        ThemePackage theme;
        theme.body = std::move(*body);
        theme.music = LoadMusic(files);
        theme.preview = Load(files, "preview.png", MaxPicture);
        if (Get<u32>(theme.preview, 0) != Magic("\x89PNG")) {
            theme.preview.clear();
        }
        theme.info = Load(files, "info.smdh", MaxPicture);
        const Titles info = ReadInfo(theme.info);
        if (Get<u32>(theme.info, 0) == Magic("SMDH") && theme.info.size() >= InfoSize) {
            theme.info.resize(InfoSize);
        } else {
            theme.info.clear();
        }

        const auto text = Load(files, "name.txt", MaxPath);
        if (loaded == MaxTotal) {
            // Something of this theme may not have fitted any more
            damaged = true;
            ++result.damaged;
            return;
        }
        const std::string long_name = FirstLine(text);
        const Titles& known = info.name.empty() ? title : info;
        theme.name = known.name;
        theme.author = known.author;
        theme.description = known.description;
        // The list of themes on the console has 32 letters for a name, and dumps took it from
        // there.
        if (long_name.starts_with(theme.name)) {
            theme.name = long_name;
        }
        if (theme.name.empty() && !folder.empty()) {
            theme.name = TitleFromName(FileUtil::GetFilename(folder.substr(0, folder.size() - 1)));
        }
        if (theme.name.empty()) {
            theme.name = fallback.empty() ? "Theme" : fallback;
            if (const int number = ++unnamed[theme.name]; number > 1) {
                theme.name += " " + std::to_string(number);
            }
        }
        result.themes.push_back(std::move(theme));
    }

    void SearchEntries(const std::vector<Entry>& entries, const std::string& name, u32 zips_deep,
                       const Titles& title = {}) {
        std::map<std::string_view, Siblings> folders;
        for (const Entry& entry : entries) {
            folders[entry.Folder()].push_back(&entry);
        }
        bool found = false;
        for (const auto& [folder, files] : folders) {
            const Entry* body = Find(files, "body_LZ.bin");
            if (body == nullptr) {
                body = Find(files, "BodyCache.bin");
            }
            if (body != nullptr) {
                if (tried++ < MaxThemes) {
                    AddTheme(files, *body, title, name);
                } else {
                    ++result.damaged;
                }
                found = true;
            }
        }
        if (found || zips_deep == 0) {
            return;
        }
        for (const Entry& entry : entries) {
            // macOS puts a small file "._name" beside each one
            if (!EndsWith(entry.Name(), ".zip") || entry.Name().starts_with("._")) {
                continue;
            }
            if (zips_tried++ >= MaxThemes) {
                ++result.damaged;
                continue;
            }
            const auto zip = Open(entry, MaxInnerZip);
            if (!zip) {
                damaged = true;
                ++result.damaged;
                continue;
            }
            const u64 in_memory = std::min(MaxTotal - loaded, zip->InMemory());
            loaded += in_memory;
            const std::size_t found_before = result.themes.size();
            std::string zip_name = TitleFromName(WithoutExtension(entry.Name()));
            if (EqualNames(zip_name, "theme")) {
                zip_name = name;
            }
            SearchZip(*zip, zip_name, zips_deep - 1);
            if (result.themes.size() > found_before) {
                loaded -= in_memory; // Its themes have been taken out of it
            }
        }
    }

    void SearchZip(const Source& zip, const std::string& name, u32 zips_deep) {
        if (const auto entries = ListZip(zip)) {
            // Many names take time, too
            u64 names = 0;
            for (const Entry& entry : *entries) {
                names += entry.path.size();
            }
            loaded += std::min(MaxTotal - loaded, names);
            SearchEntries(*entries, name, zips_deep);
        } else {
            damaged = true;
            ++result.damaged;
        }
    }

    /// The body itself was given: takes the files next to it too.
    void SearchBody(const std::string& path, const Source& source) {
        const std::string file_name{FileUtil::GetFilename(path)};
        std::string folder = path.substr(0, path.size() - file_name.size());
        if (folder.empty()) {
            folder = ".";
        }
        const bool is_named = HasName(file_name, {"body_LZ.bin", "BodyCache.bin"});
        const auto body = source.Read(0, source.Size(), MaxBody);
        if (!IsBody(body ? Unpack(*body, MaxBody) : std::nullopt)) {
            // The console fills the file with zeros when it has no theme.
            damaged = is_named && (!body || std::any_of(body->begin(), body->end(),
                                                        [](u8 b) { return b != 0; }));
            return;
        }
        std::vector<Entry> entries;
        ListFolder(folder, "", 0, entries);
        const std::string name =
            is_named ? TitleFromName(FileUtil::GetFilename(FileUtil::RemoveTrailingSlash(folder)))
                     : TitleFromName(WithoutExtension(file_name));
        Siblings files;
        for (const Entry& entry : entries) {
            files.push_back(&entry);
        }
        AddTheme(files, {file_name, [&](u64) { return source; }}, {}, name);
    }

    /// Lists the files of a title's part. Nothing if it has none or cannot be read.
    std::optional<std::vector<Entry>> ListNcch(const Source& ncch) {
        constexpr u8 NoCrypto = 4;
        constexpr u32 LargestUnit = 16;
        const auto header = ncch.ReadHeader<0x200>();
        const u32 unit = 9 + std::min<u32>(header[0x18E], LargestUnit);
        const Source romfs =
            ncch.Part(u64{Get<u32>(header, 0x1B0)} << unit, u64{Get<u32>(header, 0x1B4)} << unit);
        if (Get<u32>(header, 0x1B4) == 0) {
            return std::nullopt;
        }
        if (Get<u32>(romfs.ReadHeader<4>(), 0) != Magic("IVFC")) {
            ((header[0x18F] & NoCrypto) == 0 ? encrypted : damaged) = true;
            return std::nullopt;
        }
        auto entries = ListRomFS(romfs);
        damaged |= !entries;
        return entries;
    }

    void SearchNcsd(const Source& ncsd, const std::string& name) {
        constexpr u64 Parts = 8;
        constexpr u32 LargestUnit = 16;
        const auto header = ncsd.ReadHeader<0x200>();
        const u32 unit = 9 + std::min<u32>(header[0x18E], LargestUnit);
        for (u64 i = 0; i < Parts; ++i) {
            const u64 start = u64{Get<u32>(header, 0x120 + i * 8)} << unit;
            const u64 size = u64{Get<u32>(header, 0x124 + i * 8)} << unit;
            const Source part = ncsd.Part(start, size);
            if (size == 0) {
                continue;
            }
            if (Get<u32>(part.ReadHeader<4>(0x100), 0) != Magic("NCCH")) {
                damaged = true;
            } else if (const auto entries = ListNcch(part)) {
                SearchEntries(*entries, name, 1);
            }
        }
    }

    void SearchCia(const Source& cia, const std::string& name) {
        constexpr u32 MaxContents = 1024;
        constexpr u64 ContentRecord = 0x30;
        const auto align = [](u64 position) { return (position + 63) & ~u64{63}; };
        const auto header = cia.ReadHeader<CiaHeaderSize>();
        const u64 ticket = align(CiaHeaderSize) + align(Get<u32>(header, 8));
        const u64 metadata = ticket + align(Get<u32>(header, 0xC));
        const u64 metadata_size = Get<u32>(header, 0x10);
        const auto tmd = cia.Read(metadata, metadata_size, MaxTable);
        if (!tmd) {
            damaged = true;
            return;
        }
        // The signature comes first. Its size depends on its kind.
        u64 body = 0x140;
        switch (GetBig<u32>(*tmd, 0) & 0xF) {
        case 0:
        case 3:
            body = 0x240;
            break;
        case 2:
        case 5:
            body = 0x80;
            break;
        default:
            break;
        }

        std::map<u32, Titles> titles;
        u64 position = metadata + align(metadata_size);
        const u32 count = std::min<u32>(GetBig<u16>(*tmd, body + 0x9E), MaxContents);
        for (u32 i = 0; i < count; ++i) {
            const u64 record = body + 0x9C4 + i * ContentRecord;
            const u32 index = GetBig<u16>(*tmd, record + 4);
            const u64 size = GetBig<u64>(*tmd, record + 8);
            // A CIA may leave out contents that a title has.
            if ((header[0x20 + index / 8] & (0x80 >> (index % 8))) == 0) {
                continue;
            }
            const Source part = cia.Part(position, size);
            if (size > MaxContainer) {
                damaged = true;
                break;
            }
            position += size;
            if (Get<u32>(part.ReadHeader<4>(0x100), 0) != Magic("NCCH")) {
                encrypted = true;
                continue;
            }
            if (const auto entries = ListNcch(part)) {
                // The names come first, in a part of their own.
                ReadContentList(*entries, titles);
                SearchEntries(*entries, name, 1, titles[index]);
            }
        }
    }

    /// Reads the names that a title from the console's theme shop has for its contents.
    void ReadContentList(const std::vector<Entry>& entries, std::map<u32, Titles>& titles) {
        constexpr u64 HeaderSize = 8;
        constexpr u64 RecordSize = 0xC8;
        const Entry* best = nullptr;
        std::size_t best_rank = 0;
        constexpr std::array<std::string_view, 4> preferred{"_USA_en.bin", "_EUR_en.bin", "_en.bin",
                                                            ".bin"};
        for (const Entry& entry : entries) {
            if (!EqualNames(entry.Name().substr(0, 19), "ContentInfoArchive_")) {
                continue;
            }
            std::size_t rank = 0;
            while (rank < preferred.size() && !EndsWith(entry.Name(), preferred[rank])) {
                ++rank;
            }
            if (best == nullptr || rank < best_rank) {
                best = &entry;
                best_rank = rank;
            }
        }
        const auto list = best ? Load(*best, MaxTable) : std::nullopt;
        if (!list) {
            return;
        }
        for (u64 at = HeaderSize; Fits(list->size(), at, RecordSize); at += RecordSize) {
            Titles title{
                FromUtf16(Part(*list, at, 0x40)), FromUtf16(Part(*list, at + 0x40, 0x80)), {}};
            if (!title.name.empty()) {
                titles.try_emplace(Get<u32>(*list, at + 0xC0), std::move(title));
            }
        }
    }

    ThemeFileResult result;
    bool encrypted = false;
    bool damaged = false;
    u64 loaded = 0; ///< Bytes
    std::size_t tried = 0;
    std::size_t zips_tried = 0;
    std::map<std::string, int> unnamed; ///< How many themes got this name
};

} // Anonymous namespace

std::optional<std::vector<u8>> DecompressLZ11(std::span<const u8> data) try {
    return Unpack(data, MaxBody);
} catch (const std::exception&) {
    // Out of memory
    return std::nullopt;
}

std::optional<ConsoleTheme> ParseThemeBody(std::span<const u8> data) try {
    constexpr u8 MostRows = 6;
    const auto unpacked = Unpack(data, MaxBody);
    if (!unpacked || !HasHeader(*unpacked)) {
        return std::nullopt;
    }
    const std::span<const u8> body{*unpacked};
    ConsoleTheme theme;
    theme.preferred_rows = body[4] <= MostRows ? body[4] : u8{0};
    theme.uses_music = body[5] != 0;
    if (!ReadTop(body, theme) || !ReadBottom(body, theme)) {
        return std::nullopt;
    }
    ReadColors(body, theme);
    if (Get<u32>(body, 0x3C) != 0) {
        theme.folder_closed = ReadPicture(body, 0x40, PixelFormat::BGR888, 128, 74, 64);
        theme.folder_open = ReadPicture(body, 0x44, PixelFormat::BGR888, 128, 82, 64);
    }
    if (Get<u32>(body, 0x50) != 0) {
        theme.file_large = ReadPicture(body, 0x54, PixelFormat::BGR888, 64, 36, 72);
        theme.file_small = ReadPicture(body, 0x58, PixelFormat::BGR888, 32, 25, 50);
    }
    theme.sounds = ReadSounds(body);
    return theme;
} catch (const std::exception&) {
    return std::nullopt;
}

ThemeFileResult OpenThemeFile(const std::string& path) try {
    const std::string clean{FileUtil::RemoveTrailingSlash(path)};
    if (!FileUtil::Exists(path)) {
        return {ThemeFileError::NotFound, {}};
    }
    Finder finder;
    if (FileUtil::IsDirectory(path)) {
        finder.SearchFolder(clean);
    } else {
        finder.SearchFile(clean);
    }
    return finder.Finish();
} catch (const std::exception&) {
    return {ThemeFileError::Damaged, {}};
}

ThemeNames ReadThemeNames(const std::string& folder) try {
    const std::string clean{FileUtil::RemoveTrailingSlash(folder)};
    const auto load = [&clean](const char* name, u64 limit) {
        const auto source = Source::Open(clean + "/" + name);
        return source ? source->Read(0, source->Size(), limit).value_or(std::vector<u8>{})
                      : std::vector<u8>{};
    };
    const Titles info = ReadInfo(load("info.smdh", MaxPicture));
    ThemeNames names{info.name, info.author};
    const std::string long_name = FirstLine(load("name.txt", MaxPath));
    if (long_name.starts_with(names.name)) {
        names.name = long_name;
    }
    if (names.name.empty()) {
        names.name = TitleFromName(FileUtil::GetFilename(clean));
    }
    return names;
} catch (const std::exception&) {
    return {};
}

} // namespace Fusion::Launcher
