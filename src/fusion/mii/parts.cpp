// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <string_view>
#include "common/logging/log.h"
#include "fusion/mii/parts.h"

namespace Fusion::Miis {

namespace {

constexpr u32 NumLists = static_cast<u32>(PartList::Count);

/// How many parts each list has. Games count on it.
constexpr std::array<u16, NumLists> NumParts{4,  264, 12, 264, 1,  264, 12, 18, 18, 132,
                                             62, 24,  3,  12,  12, 9,   2,  37, 6,  18};

constexpr std::u16string_view FileName = u"CFL_Res.dat";

/// Reads little-endian values from a place on. Past the end it returns zeros, and says so.
class Reader {
public:
    explicit Reader(std::span<const u8> data_, std::size_t at_ = 0) : data{data_}, at{at_} {}

    template <typename T>
    T Get() {
        T value{};
        if (at > data.size() || data.size() - at < sizeof(T)) {
            is_good = false;
            return value;
        }
        std::memcpy(&value, data.data() + at, sizeof(T));
        at += sizeof(T);
        return value;
    }
    Common::Vec3f GetVec3f() {
        const float x = Get<float>();
        const float y = Get<float>();
        const float z = Get<float>();
        return {x, y, z};
    }
    Common::Vec3f GetShort3(float scale) {
        const float x = Get<s16>() * scale;
        const float y = Get<s16>() * scale;
        const float z = Get<s16>() * scale;
        return {x, y, z};
    }
    Common::Vec2f GetShort2(float scale) {
        const float x = Get<s16>() * scale;
        const float y = Get<s16>() * scale;
        return {x, y};
    }
    bool IsGood() const {
        return is_good;
    }
    std::span<const u8> Rest() const {
        return at < data.size() ? data.subspan(at) : std::span<const u8>{};
    }

private:
    std::span<const u8> data;
    std::size_t at;
    bool is_good = true;
};

/// The place of a pixel in a tile of 8 x 8.
constexpr u32 InTile(u32 x, u32 y) {
    u32 at = 0;
    for (u32 bit = 0; bit < 3; bit++) {
        at |= ((x >> bit) & 1) << (bit * 2) | ((y >> bit) & 1) << (bit * 2 + 1);
    }
    return at;
}

/// Bits of a pixel in the formats of the graphics chip that such files can use. 0: not supported.
constexpr std::array<u32, 14> BitsPerPixel{4, 4, 4, 8, 8, 8, 16, 0, 0, 0, 16, 32, 0, 0};

Common::Vec4f ReadPixel(std::span<const u8> data, u32 format, u32 index) {
    const auto part = [](u32 value, u32 shift, u32 bits) {
        const u32 max = (1u << bits) - 1;
        return static_cast<float>(value >> shift & max) / static_cast<float>(max);
    };
    u32 value = 0;
    switch (BitsPerPixel[format]) {
    case 4:
        value = data[index / 2] >> (index % 2 * 4) & 0xF;
        break;
    case 8:
        value = data[index];
        break;
    case 16:
        value = data[index * 2] | data[index * 2 + 1] << 8;
        break;
    case 32:
        std::memcpy(&value, data.data() + index * 4, sizeof(value));
        break;
    }
    const auto gray = [](float light, float alpha) {
        return Common::Vec4f{light, light, light, alpha};
    };
    switch (format) {
    case 0: // L4
    case 1:
        return gray(part(value, 0, 4), 1.0f);
    case 2: // A4
        return gray(1.0f, part(value, 0, 4));
    case 3: // A8
        return gray(1.0f, part(value, 0, 8));
    case 4: // IA4
        return gray(part(value, 4, 4), part(value, 0, 4));
    case 5: // I8
        return gray(part(value, 0, 8), 1.0f);
    case 6: // IA8
        return gray(part(value, 8, 8), part(value, 0, 8));
    case 10: // RGBA4
        return {part(value, 12, 4), part(value, 8, 4), part(value, 4, 4), part(value, 0, 4)};
    default: // RGBA8
        return {part(value, 24, 8), part(value, 16, 8), part(value, 8, 8), part(value, 0, 8)};
    }
}

} // namespace

Common::Vec4f Picture::Sample(float u, float v) const {
    if (pixels.empty()) {
        return {};
    }
    const float x = u * static_cast<float>(width) - 0.5f;
    const float y = v * static_cast<float>(height) - 0.5f;
    if (!(x > -1.0f && y > -1.0f && x < static_cast<float>(width) &&
          y < static_cast<float>(height))) {
        return {};
    }
    const float left = std::floor(x);
    const float top = std::floor(y);
    const auto at = [this](float px, float py) {
        const s32 ix = static_cast<s32>(px);
        const s32 iy = static_cast<s32>(py);
        if (ix < 0 || iy < 0 || ix >= static_cast<s32>(width) || iy >= static_cast<s32>(height)) {
            return Common::Vec4f{};
        }
        return pixels[static_cast<std::size_t>(iy) * width + ix];
    };
    const float fx = x - left;
    const float fy = y - top;
    return (at(left, top) * (1.0f - fx) + at(left + 1.0f, top) * fx) * (1.0f - fy) +
           (at(left, top + 1.0f) * (1.0f - fx) + at(left + 1.0f, top + 1.0f) * fx) * fy;
}

Common::Vec4f Picture::SampleOnSurface(float u, float v) const {
    const auto inside = [](float value, Wrap wrap, u32 size) {
        if (wrap == Wrap::Repeat) {
            value -= std::floor(value);
        } else if (wrap == Wrap::Mirror) {
            value = 1.0f - std::abs(value - std::floor(value * 0.5f) * 2.0f - 1.0f);
        }
        // Not beyond the middle of the outermost pixels, or the edge would fade away.
        const float half = 0.5f / static_cast<float>(std::max(size, 1u));
        return std::clamp(value, half, 1.0f - half);
    };
    return Sample(inside(u, wraps[0], width), inside(v, wraps[1], height));
}

std::optional<Parts> Parts::Read(std::vector<u8> file) {
    Reader reader{file};
    if (reader.Get<u16>() != NumLists) {
        return std::nullopt;
    }
    reader.Get<u16>(); // A mark, 0x0509
    for (u32 i = 0; i < NumLists; i++) {
        const u64 start = reader.Get<u32>();
        Reader list{file, static_cast<std::size_t>(start)};
        if (list.Get<u16>() != NumParts[i]) {
            return std::nullopt;
        }
        list.Get<u16>();
        // Each entry is the place of a part, or the number of another part with the same contents.
        // One more tells where the last part ends.
        const u64 contents = start + 4 + (NumParts[i] + u64{1}) * 4;
        for (u32 entry = 0; entry <= NumParts[i]; entry++) {
            const u32 value = list.Get<u32>();
            const u32 other = entry < NumParts[i] ? value >> 22 : 0;
            if (other > NumParts[i] ||
                (other == 0 && contents + (value & 0x3FFFFF) > file.size())) {
                return std::nullopt;
            }
        }
        if (!list.IsGood()) {
            return std::nullopt;
        }
    }
    if (!reader.IsGood()) {
        return std::nullopt;
    }
    Parts parts;
    parts.data = std::move(file);
    return parts;
}

std::vector<u8> Parts::ToRomFS() const {
    constexpr u32 None = 0xFFFFFFFF;
    std::vector<u8> romfs;
    const auto add = [&romfs]<typename... T>(T... values) {
        (romfs.insert(romfs.end(), reinterpret_cast<const u8*>(&values),
                      reinterpret_cast<const u8*>(&values) + sizeof(values)),
         ...);
    };
    // A header as in ReadRomFS, one folder, one file, and a hash table of one entry for each
    constexpr u32 NameSize = static_cast<u32>(FileName.size() * sizeof(char16_t));
    constexpr u32 FolderHash = 0x28;
    constexpr u32 Folder = FolderHash + 4;
    constexpr u32 FileHash = Folder + 0x18;
    constexpr u32 File = FileHash + 4;
    constexpr u32 FileSize = 0x20 + ((NameSize + 3) & ~3u);
    constexpr u32 Contents = (File + FileSize + 15) & ~15u;
    add(FolderHash, FolderHash, 4u, Folder, 0x18u, FileHash, 4u, File, FileSize, Contents);
    add(0u);                           // The hash table's entry for the folder
    add(0u, None, None, 0u, None, 0u); // No other folders, the first file, no name
    add(0u);                           // The hash table's entry for the file
    add(0u, None, u64{0}, u64{data.size()}, None, NameSize);
    for (const char16_t letter : FileName) {
        add(letter);
    }
    romfs.resize(Contents);
    romfs.insert(romfs.end(), data.begin(), data.end());
    return romfs;
}

std::optional<Parts> Parts::ReadRomFS(std::span<const u8> romfs) {
    // The header is ten numbers: its size, then place and size of the folders' hashes, folders,
    // files' hashes and files, then the place of the contents. Before it may be the hashes that a
    // console checks.
    std::size_t start = 0;
    if (romfs.size() >= 4 && std::memcmp(romfs.data(), "IVFC", 4) == 0) {
        start = 0x1000;
    }
    Reader header{romfs, start};
    std::array<u32, 10> values;
    for (u32& value : values) {
        value = header.Get<u32>();
    }
    if (!header.IsGood() || values[0] != 0x28) {
        return std::nullopt;
    }
    const u64 files = start + values[7];
    const u64 files_end = files + values[8];
    for (u64 at = files; at + 0x20 <= files_end && at < romfs.size();) {
        Reader entry{romfs, static_cast<std::size_t>(at)};
        entry.Get<u32>(); // Folder
        entry.Get<u32>(); // Next file in it
        const u64 place = entry.Get<u64>();
        const u64 size = entry.Get<u64>();
        entry.Get<u32>(); // Next file with this hash
        const u32 name_size = entry.Get<u32>();
        if (!entry.IsGood()) {
            break;
        }
        bool is_it = name_size == FileName.size() * sizeof(char16_t);
        for (std::size_t i = 0; is_it && i < FileName.size(); i++) {
            is_it = entry.Get<char16_t>() == FileName[i];
        }
        const u64 contents = start + values[9] + place;
        if (is_it && contents <= romfs.size() && size <= romfs.size() - contents) {
            const auto begin = romfs.begin() + static_cast<std::ptrdiff_t>(contents);
            return Read({begin, begin + static_cast<std::ptrdiff_t>(size)});
        }
        at += 0x20 + ((static_cast<u64>(name_size) + 3) & ~u64{3});
    }
    return std::nullopt;
}

u32 Parts::Count(PartList list) const {
    Reader lists{data, 4 + static_cast<std::size_t>(list) * 4};
    return Reader{data, lists.Get<u32>()}.Get<u16>();
}

std::span<const u8> Parts::Find(PartList list, u32 index) const {
    Reader lists{data, 4 + static_cast<std::size_t>(list) * 4};
    const std::size_t start = lists.Get<u32>();
    const u32 count = Reader{data, start}.Get<u16>();
    // An entry can point to another one, which has the same contents.
    for (u32 hops = 0; index < count && hops < 8; hops++) {
        Reader table{data, start + 4 + static_cast<std::size_t>(index) * 4};
        const u32 entry = table.Get<u32>();
        const u32 next = table.Get<u32>();
        if (const u32 other = entry >> 22; other != 0) {
            index = other - 1;
            continue;
        }
        const std::size_t base = start + 4 + (static_cast<std::size_t>(count) + 1) * 4;
        const std::size_t begin = base + (entry & 0x3FFFFF);
        const std::size_t end = std::min(base + (next & 0x3FFFFF), data.size());
        if (!table.IsGood() || begin >= end) {
            return {};
        }
        return std::span{data}.subspan(begin, end - begin);
    }
    return {};
}

Model Parts::GetModel(PartList list, u32 index) const {
    const auto bytes = Find(list, index);
    if (bytes.empty() || static_cast<u32>(list) >= FirstPicture) {
        return {};
    }
    Model model;
    Reader reader{bytes};
    if (list == PartList::Head) {
        for (auto& place : model.places) {
            place = reader.GetVec3f();
        }
    } else if (list == PartList::Hair) {
        for (u32 i = 0; i < 18; i++) {
            reader.Get<float>(); // Where hats are
        }
    }
    const u32 num_points = reader.Get<u16>();
    const u32 num_normals = reader.Get<u16>();
    const u32 num_coords = reader.Get<u16>();
    const u32 num_groups = reader.Get<u16>();
    constexpr float Unit = 1.0f / 256.0f;
    constexpr float CoordUnit = 1.0f / 8192.0f;
    for (u32 i = 0; i < num_points && reader.IsGood(); i++) {
        model.points.push_back(reader.GetShort3(Unit));
        if (num_normals > 1) {
            model.normals.push_back(reader.GetShort3(Unit));
        }
        if (num_coords > 1) {
            model.coords.push_back(reader.GetShort2(CoordUnit));
        }
    }
    if (num_normals == 1) {
        model.normals.assign(num_points, reader.GetShort3(Unit));
    } else if (num_normals == 0) {
        model.normals.assign(num_points, {0.0f, 0.0f, 1.0f});
    }
    if (num_coords == 1) {
        model.coords.assign(num_points, reader.GetShort2(CoordUnit));
    }
    // Far more than games have room for. A damaged file could keep the drawing busy for hours.
    constexpr std::size_t MaxIndices = 4096 * 3;
    for (u32 group = 0; group < num_groups && reader.IsGood() && model.indices.size() <= MaxIndices;
         group++) {
        const u32 kind = reader.Get<u16>();
        const u32 count = reader.Get<u16>();
        std::vector<u16> in(count);
        for (u16& i : in) {
            i = reader.Get<u8>();
        }
        const auto add = [&](u16 a, u16 b, u16 c) {
            if (a < num_points && b < num_points && c < num_points) {
                model.indices.insert(model.indices.end(), {a, b, c});
            }
        };
        for (u32 i = 0; i + 2 < count; i += kind == 4 ? 3 : 1) {
            if (kind == 6) { // A fan
                add(in[0], in[i + 1], in[i + 2]);
            } else if (kind == 5 && i % 2 == 1) { // A strip: every second one is the other way
                add(in[i + 1], in[i], in[i + 2]);
            } else {
                add(in[i], in[i + 1], in[i + 2]);
            }
        }
    }
    if (!reader.IsGood() || model.indices.size() > MaxIndices) {
        LOG_ERROR(Frontend, "Mii model {} of list {} is damaged", index, static_cast<u32>(list));
        return {};
    }
    return model;
}

Picture Parts::GetPicture(PartList list, u32 index) const {
    const auto bytes = Find(list, index);
    if (bytes.empty() || static_cast<u32>(list) < FirstPicture) {
        return {};
    }
    Reader reader{bytes};
    const u32 width = reader.Get<u16>();
    const u32 height = reader.Get<u16>();
    reader.Get<u8>(); // Levels
    const u32 format = reader.Get<u8>();
    const auto get_wrap = [&reader] {
        const u8 wrap = reader.Get<u8>();
        return wrap <= static_cast<u8>(Picture::Wrap::Mirror) ? static_cast<Picture::Wrap>(wrap)
                                                              : Picture::Wrap::Edge;
    };
    const Picture::Wrap across = get_wrap();
    const Picture::Wrap down = get_wrap();
    constexpr u32 MaxSize = 1024;
    if (!reader.IsGood() || width == 0 || height == 0 || width > MaxSize || height > MaxSize ||
        format >= BitsPerPixel.size() || BitsPerPixel[format] == 0) {
        return {};
    }
    // The picture can be smaller than what is stored, which has sides of 2^n.
    const u32 full_width = std::max(std::bit_ceil(width), 8u);
    const u32 full_height = std::max(std::bit_ceil(height), 8u);
    const auto pixels = reader.Rest();
    if (pixels.size() <
        static_cast<std::size_t>(full_width) * full_height * BitsPerPixel[format] / 8) {
        return {};
    }
    Picture picture{.width = width, .height = height, .wraps = {across, down}, .pixels = {}};
    picture.pixels.reserve(static_cast<std::size_t>(width) * height);
    for (u32 y = 0; y < height; y++) {
        for (u32 x = 0; x < width; x++) {
            const u32 at = y / 8 * full_width * 8 + x / 8 * 64 + InTile(x % 8, y % 8);
            const Common::Vec4f color = ReadPixel(pixels, format, at);
            picture.pixels.push_back(
                {color.x * color.w, color.y * color.w, color.z * color.w, color.w});
        }
    }
    return picture;
}

} // namespace Fusion::Miis
