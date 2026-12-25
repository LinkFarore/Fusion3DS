// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <lodepng.h>

#include "common/common_types.h"
#include "common/file_util.h"
#include "fusion/launcher/theme_file.h"
#include "fusion/launcher/wave_file.h"

using namespace Fusion::Launcher;

namespace {

using Bytes = std::vector<u8>;

/// Writes a number at a place, and makes room for it.
template <typename T>
void Put(Bytes& data, std::size_t position, T value) {
    if (data.size() < position + sizeof(T)) {
        data.resize(position + sizeof(T));
    }
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        data[position + i] = static_cast<u8>(static_cast<u64>(value) >> (8 * i));
    }
}

template <typename T>
void PutBig(Bytes& data, std::size_t position, T value) {
    if (data.size() < position + sizeof(T)) {
        data.resize(position + sizeof(T));
    }
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        data[position + i] = static_cast<u8>(static_cast<u64>(value) >> (8 * (sizeof(T) - 1 - i)));
    }
}

void PutBytes(Bytes& data, std::size_t position, std::span<const u8> bytes) {
    if (data.size() < position + bytes.size()) {
        data.resize(position + bytes.size());
    }
    std::copy(bytes.begin(), bytes.end(), data.begin() + static_cast<std::ptrdiff_t>(position));
}

void PutText(Bytes& data, std::size_t position, std::string_view text) {
    PutBytes(data, position, {reinterpret_cast<const u8*>(text.data()), text.size()});
}

void PutWide(Bytes& data, std::size_t position, std::string_view text) {
    for (const char c : text) {
        Put<u16>(data, position, static_cast<u8>(c));
        position += 2;
    }
}

void Append(Bytes& data, std::span<const u8> bytes) {
    PutBytes(data, data.size(), bytes);
}

Bytes FromText(std::string_view text) {
    return {text.begin(), text.end()};
}

// Sounds

struct WaveOptions {
    u8 encoding = 1;
    u32 rate = 32000;
    u32 frames = 0;
    bool looped = false;
    u32 loop_start = 0;
    Bytes adpcm; ///< What the decoder starts with, the same for all channels
};

void PutBlocks(Bytes& wave, std::string_view magic, u16 info_kind, u16 data_kind,
               std::size_t data_start) {
    PutText(wave, 0, magic);
    Put<u16>(wave, 4, 0xFEFF);
    Put<u16>(wave, 6, 0x40);
    Put<u16>(wave, 0x10, 2);
    Put<u16>(wave, 0x14, info_kind);
    Put<u32>(wave, 0x18, 0x40);
    Put<u16>(wave, 0x20, data_kind);
    Put<u32>(wave, 0x24, static_cast<u32>(data_start));
    PutText(wave, 0x40, "INFO");
    PutText(wave, data_start, "DATA");
}

/// A CWAV. All channels have the same number of bytes.
Bytes MakeWave(const WaveOptions& options, const std::vector<Bytes>& channels) {
    constexpr std::size_t Info = 0x40;
    constexpr std::size_t Table = Info + 0x1C;
    constexpr std::size_t Data = 0x200;
    Bytes wave;
    PutBlocks(wave, "CWAV", 0x7000, 0x7001, Data);
    wave[Info + 8] = options.encoding;
    wave[Info + 9] = options.looped;
    Put<u32>(wave, Info + 0xC, options.rate);
    Put<u32>(wave, Info + 0x10, options.loop_start);
    Put<u32>(wave, Info + 0x14, options.frames);
    Put<u32>(wave, Table, static_cast<u32>(channels.size()));
    std::size_t samples = 0x18;
    for (std::size_t i = 0; i < channels.size(); ++i) {
        const std::size_t entry = 0x40 + i * 0x50;
        Put<u16>(wave, Table + 4 + i * 8, 0x7100);
        Put<u32>(wave, Table + 8 + i * 8, static_cast<u32>(entry));
        Put<u16>(wave, Table + entry, 0x1F00);
        Put<u32>(wave, Table + entry + 4, static_cast<u32>(samples));
        Put<u32>(wave, Table + entry + 12, 0x14);
        PutBytes(wave, Table + entry + 0x14, options.adpcm);
        PutBytes(wave, Data + 8 + samples, channels[i]);
        samples += channels[i].size();
    }
    Put<u32>(wave, 0xC, static_cast<u32>(wave.size()));
    return wave;
}

Bytes FromSamples(std::initializer_list<s16> samples) {
    Bytes data;
    for (const s16 sample : samples) {
        Put<s16>(data, data.size(), sample);
    }
    return data;
}

/// Coefficients of a DSP-ADPCM channel: predictor 0 repeats, predictor 1 halves the last sample and
/// predictor 2 goes on in a line.
Bytes MakeDspInfo(s16 last = 0, s16 older = 0) {
    Bytes info(0x2E);
    Put<s16>(info, 0, 2048);
    Put<s16>(info, 4, 1024);
    Put<s16>(info, 8, 4096);
    Put<s16>(info, 10, -2048);
    Put<s16>(info, 0x22, last);
    Put<s16>(info, 0x24, older);
    return info;
}

/// A CSTM with PCM16 in blocks of four frames. Channel c has the samples c * 1000 + frame.
Bytes MakeStream(u32 channels, u32 frames, u32 loop_start) {
    constexpr std::size_t Info = 0x40;
    constexpr std::size_t Stream = Info + 8 + 0x18;
    constexpr std::size_t Table = Stream + 0x40;
    constexpr std::size_t Data = 0x200;
    constexpr u32 BlockFrames = 4;
    constexpr u32 LastPadding = 6;
    const u32 blocks = (frames + BlockFrames - 1) / BlockFrames;
    const u32 last_frames = frames - (blocks - 1) * BlockFrames;
    Bytes wave;
    PutBlocks(wave, "CSTM", 0x4000, 0x4002, Data);
    Put<u32>(wave, Info + 0xC, 0x18);
    Put<u32>(wave, Info + 0x1C, 0x58);
    wave[Stream] = 1;
    wave[Stream + 1] = 1;
    wave[Stream + 2] = static_cast<u8>(channels);
    Put<u32>(wave, Stream + 4, 32728);
    Put<u32>(wave, Stream + 8, loop_start);
    Put<u32>(wave, Stream + 0xC, frames);
    Put<u32>(wave, Stream + 0x10, blocks);
    Put<u32>(wave, Stream + 0x14, BlockFrames * 2);
    Put<u32>(wave, Stream + 0x18, BlockFrames);
    Put<u32>(wave, Stream + 0x1C, last_frames * 2);
    Put<u32>(wave, Stream + 0x20, last_frames);
    Put<u32>(wave, Stream + 0x24, last_frames * 2 + LastPadding);
    Put<u32>(wave, Stream + 0x34, 0x18);
    Put<u32>(wave, Table, channels);
    std::size_t at = Data + 0x20;
    for (u32 block = 0; block < blocks; ++block) {
        const bool last = block + 1 == blocks;
        for (u32 channel = 0; channel < channels; ++channel) {
            const u32 count = last ? last_frames : BlockFrames;
            for (u32 i = 0; i < count; ++i) {
                Put<s16>(wave, at, static_cast<s16>(channel * 1000 + block * BlockFrames + i));
                at += 2;
            }
            at += last ? LastPadding : 0;
        }
    }
    wave.resize(at);
    Put<u32>(wave, 0xC, static_cast<u32>(wave.size()));
    return wave;
}

// Themes

constexpr u32 TopStart = 0xD0;
constexpr u32 TopSize = 512 * 256 * 2;
constexpr u32 BottomStart = TopStart + TopSize;
constexpr u32 ColorStart = BottomStart + TopSize;

/// A body with single pictures and no colours.
Bytes MakeBody() {
    Bytes body(ColorStart);
    Put<u32>(body, 0, 1);
    Put<u32>(body, 0xC, 3);
    Put<u32>(body, 0x10, 1);
    Put<u32>(body, 0x18, TopStart);
    Put<u32>(body, 0x20, 3);
    Put<u32>(body, 0x24, 1);
    Put<u32>(body, 0x28, BottomStart);
    return body;
}

/// Adds a block at the end and sets its fields. The bytes of the block count up from `first`.
void AddColors(Bytes& body, std::size_t flag, std::size_t offset, u8 first, std::size_t size) {
    Put<u32>(body, flag, 1);
    Put<u32>(body, offset, static_cast<u32>(body.size()));
    for (std::size_t i = 0; i < size; ++i) {
        body.push_back(static_cast<u8>(first + i));
    }
}

/// Packs without looking for anything that repeats.
Bytes PackLZ11(const Bytes& data) {
    Bytes packed;
    Put<u32>(packed, 0, static_cast<u32>(data.size()) << 8 | 0x11);
    for (std::size_t i = 0; i < data.size(); i += 8) {
        packed.push_back(0);
        const std::size_t count = std::min<std::size_t>(8, data.size() - i);
        Append(packed, std::span{data}.subspan(i, count));
    }
    return packed;
}

Bytes MakeInfo(std::size_t language, std::string_view name, std::string_view author = "") {
    Bytes info(0x36C0);
    PutText(info, 0, "SMDH");
    PutWide(info, 8 + language * 0x200, name);
    PutWide(info, 8 + language * 0x200 + 0x80, name.empty() ? "" : "About it");
    PutWide(info, 8 + language * 0x200 + 0x180, author);
    return info;
}

// Containers

struct File {
    std::string name;
    Bytes data;
};

enum class Packing { Stored, Deflated, Descriptor };

Bytes MakeZip(const std::vector<File>& files, Packing packing = Packing::Stored) {
    Bytes zip;
    Bytes directory;
    for (const File& file : files) {
        Bytes packed = file.data;
        if (packing != Packing::Stored) {
            LodePNGCompressSettings settings;
            lodepng_compress_settings_init(&settings);
            unsigned char* out = nullptr;
            std::size_t size = 0;
            REQUIRE(lodepng_deflate(&out, &size, file.data.data(), file.data.size(), &settings) ==
                    0);
            packed.assign(out, out + size);
            std::free(out);
        }
        const bool descriptor = packing == Packing::Descriptor;
        const u32 crc = lodepng_crc32(file.data.data(), file.data.size());
        const auto method = static_cast<u16>(packing == Packing::Stored ? 0 : 8);
        const u32 start = static_cast<u32>(zip.size());
        PutText(zip, start, "PK\3\4");
        Put<u16>(zip, start + 6, descriptor ? 8 : 0);
        Put<u16>(zip, start + 8, method);
        Put<u32>(zip, start + 14, descriptor ? 0 : crc);
        Put<u32>(zip, start + 18, descriptor ? 0 : static_cast<u32>(packed.size()));
        Put<u32>(zip, start + 22, descriptor ? 0 : static_cast<u32>(file.data.size()));
        Put<u16>(zip, start + 26, static_cast<u16>(file.name.size()));
        Put<u16>(zip, start + 28, 4);
        PutText(zip, start + 30, file.name);
        Put<u32>(zip, zip.size(), 0);
        Append(zip, packed);
        if (descriptor) {
            const std::size_t end = zip.size();
            PutText(zip, end, "PK\7\10");
            Put<u32>(zip, end + 4, crc);
            Put<u32>(zip, end + 8, static_cast<u32>(packed.size()));
            Put<u32>(zip, end + 12, static_cast<u32>(file.data.size()));
        }
        const std::size_t entry = directory.size();
        PutText(directory, entry, "PK\1\2");
        Put<u16>(directory, entry + 8, descriptor ? 8 : 0);
        Put<u16>(directory, entry + 10, method);
        Put<u32>(directory, entry + 16, crc);
        Put<u32>(directory, entry + 20, static_cast<u32>(packed.size()));
        Put<u32>(directory, entry + 24, static_cast<u32>(file.data.size()));
        Put<u16>(directory, entry + 28, static_cast<u16>(file.name.size()));
        Put<u32>(directory, entry + 42, start);
        PutText(directory, entry + 46, file.name);
    }
    const std::size_t start = zip.size();
    Append(zip, directory);
    const std::size_t end = zip.size();
    PutText(zip, end, "PK\5\6");
    Put<u16>(zip, end + 8, static_cast<u16>(files.size()));
    Put<u16>(zip, end + 10, static_cast<u16>(files.size()));
    Put<u32>(zip, end + 12, static_cast<u32>(directory.size()));
    Put<u32>(zip, end + 16, static_cast<u32>(start));
    Put<u16>(zip, end + 20, 0);
    return zip;
}

/// A RomFS with all files in the folder "sub".
Bytes MakeRomFS(const std::vector<File>& files) {
    constexpr std::size_t Level3 = 0x1000;
    constexpr std::size_t FolderTable = 0x28;
    constexpr std::size_t FileTable = 0x100;
    constexpr u32 None = 0xFFFFFFFF;
    Bytes folders;
    const auto add_folder = [&](u32 child, u32 file, std::string_view name) {
        const std::size_t at = folders.size();
        Put<u32>(folders, at + 4, None);
        Put<u32>(folders, at + 8, child);
        Put<u32>(folders, at + 0xC, file);
        Put<u32>(folders, at + 0x10, None);
        Put<u32>(folders, at + 0x14, static_cast<u32>(name.size() * 2));
        PutWide(folders, at + 0x18, name);
        folders.resize((folders.size() + 3) & ~std::size_t{3});
    };
    add_folder(0x18, None, "");
    add_folder(None, files.empty() ? None : 0, "sub");
    Bytes table;
    Bytes data;
    for (std::size_t i = 0; i < files.size(); ++i) {
        const std::size_t at = table.size();
        Put<u32>(table, at, 0x18);
        Put<u64>(table, at + 8, data.size());
        Put<u64>(table, at + 0x10, files[i].data.size());
        Put<u32>(table, at + 0x18, None);
        Put<u32>(table, at + 0x1C, static_cast<u32>(files[i].name.size() * 2));
        PutWide(table, at + 0x20, files[i].name);
        table.resize((table.size() + 3) & ~std::size_t{3});
        Put<u32>(table, at + 4, i + 1 == files.size() ? None : static_cast<u32>(table.size()));
        Append(data, files[i].data);
        data.resize((data.size() + 15) & ~std::size_t{15});
    }
    Bytes romfs;
    PutText(romfs, 0, "IVFC");
    Put<u32>(romfs, Level3, 0x28);
    Put<u32>(romfs, Level3 + 0xC, FolderTable);
    Put<u32>(romfs, Level3 + 0x10, static_cast<u32>(folders.size()));
    Put<u32>(romfs, Level3 + 0x1C, FileTable);
    Put<u32>(romfs, Level3 + 0x20, static_cast<u32>(table.size()));
    Put<u32>(romfs, Level3 + 0x24, static_cast<u32>(FileTable + table.size()));
    PutBytes(romfs, Level3 + FolderTable, folders);
    PutBytes(romfs, Level3 + FileTable, table);
    Append(romfs, data);
    romfs.resize((romfs.size() + 0x1FF) & ~std::size_t{0x1FF});
    return romfs;
}

Bytes MakeNcch(const Bytes& romfs, bool encrypted = false) {
    Bytes ncch;
    PutText(ncch, 0x100, "NCCH");
    Put<u8>(ncch, 0x18F, encrypted ? 0 : 4);
    Put<u32>(ncch, 0x1B0, 1);
    Put<u32>(ncch, 0x1B4, static_cast<u32>(romfs.size() / 0x200));
    PutBytes(ncch, 0x200, romfs);
    if (encrypted) {
        for (std::size_t i = 0x200; i < ncch.size(); ++i) {
            ncch[i] ^= static_cast<u8>(i * 167 + 13);
        }
    }
    return ncch;
}

Bytes MakeNcsd(const Bytes& ncch) {
    Bytes ncsd;
    PutText(ncsd, 0x100, "NCSD");
    Put<u32>(ncsd, 0x120, 1);
    Put<u32>(ncsd, 0x124, static_cast<u32>(ncch.size() / 0x200));
    PutBytes(ncsd, 0x200, ncch);
    return ncsd;
}

struct Content {
    u16 index;
    Bytes data;
    bool present = true;
};

Bytes MakeCia(const std::vector<Content>& contents) {
    constexpr std::size_t Metadata = 0x140;
    const auto align = [](std::size_t size) { return (size + 63) & ~std::size_t{63}; };
    Bytes tmd;
    PutBig<u32>(tmd, 0, 0x10004);
    PutBig<u16>(tmd, Metadata + 0x9E, static_cast<u16>(contents.size()));
    Bytes cia(0x2020);
    Bytes all;
    for (std::size_t i = 0; i < contents.size(); ++i) {
        const std::size_t record = Metadata + 0x9C4 + i * 0x30;
        const Content& content = contents[i];
        PutBig<u16>(tmd, record + 4, content.index);
        PutBig<u64>(tmd, record + 8, content.data.size());
        tmd.resize(record + 0x30);
        if (content.present) {
            cia[0x20 + content.index / 8] |= static_cast<u8>(0x80 >> (content.index % 8));
            Append(all, content.data);
        }
    }
    Put<u32>(cia, 0, 0x2020);
    Put<u32>(cia, 8, 0x50);
    Put<u32>(cia, 0xC, 0x30);
    Put<u32>(cia, 0x10, static_cast<u32>(tmd.size()));
    Put<u64>(cia, 0x18, all.size());
    const std::size_t start = align(0x2020) + align(0x50) + align(0x30);
    PutBytes(cia, start, tmd);
    PutBytes(cia, start + align(tmd.size()), all);
    return cia;
}

/// A folder for files that is gone after the test.
class TemporaryFolder {
public:
    TemporaryFolder() {
        const auto root = std::filesystem::temp_directory_path();
        for (int i = 0;; ++i) {
            folder = root / ("fusion_launcher_test_" + std::to_string(i));
            if (std::filesystem::create_directory(folder)) {
                break;
            }
        }
    }

    ~TemporaryFolder() {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }

    /// `name` may have folders.
    std::string Path(const std::string& name) const {
        const std::u8string path = folder.generic_u8string();
        return std::string(path.begin(), path.end()) + "/" + name;
    }

    std::string Write(const std::string& name, const Bytes& data) const {
        const std::string path = Path(name);
        REQUIRE(FileUtil::CreateFullPath(path));
        FileUtil::IOFile file{path, "wb"};
        REQUIRE(file.WriteBytes(data.data(), data.size()) == data.size());
        return path;
    }

private:
    std::filesystem::path folder;
};

bool Same(const Color& color, u8 first) {
    return color.r == first && color.g == first + 1 && color.b == first + 2 && color.a == 255;
}

bool SameWithAlpha(const Color& color, u8 first) {
    return color.r == first && color.g == first + 1 && color.b == first + 2 && color.a == first + 3;
}

std::array<u8, 3> PixelOf(const Picture& picture, u32 x, u32 y) {
    const std::size_t at = (std::size_t{y} * picture.width + x) * 3;
    return {picture.rgb[at], picture.rgb[at + 1], picture.rgb[at + 2]};
}

} // Anonymous namespace

TEST_CASE("DecodeWave: PCM", "[fusion][launcher]") {
    const Bytes left = FromSamples({1, -2, 32767, -32768});
    const Bytes right = FromSamples({5, 6, 7, 8});

    SECTION("one channel") {
        const auto sound = DecodeWave(MakeWave({.frames = 4}, {left}));
        REQUIRE(sound);
        REQUIRE(sound->sample_rate == 32000);
        REQUIRE(sound->channels == 1);
        REQUIRE(sound->Frames() == 4);
        REQUIRE_FALSE(sound->looped);
        REQUIRE(sound->samples == std::vector<s16>{1, -2, 32767, -32768});
    }

    SECTION("only the first two of three channels are kept") {
        const auto sound = DecodeWave(MakeWave({.frames = 4}, {left, right, left}));
        REQUIRE(sound);
        REQUIRE(sound->channels == 2);
        REQUIRE(sound->samples == std::vector<s16>{1, 5, -2, 6, 32767, 7, -32768, 8});
    }

    SECTION("a loop ends the sound") {
        const auto sound =
            DecodeWave(MakeWave({.frames = 3, .looped = true, .loop_start = 1}, {left}));
        REQUIRE(sound);
        REQUIRE(sound->Frames() == 3);
        REQUIRE(sound->looped);
        REQUIRE(sound->loop_start == 1);
    }

    SECTION("a loop that starts after the end is none") {
        const auto sound =
            DecodeWave(MakeWave({.frames = 4, .looped = true, .loop_start = 4}, {left}));
        REQUIRE(sound);
        REQUIRE_FALSE(sound->looped);
        REQUIRE(sound->loop_start == 0);
    }

    SECTION("8 bits") {
        const auto sound = DecodeWave(MakeWave({.encoding = 0, .frames = 3}, {{0, 0x7F, 0x80}}));
        REQUIRE(sound);
        REQUIRE(sound->samples == std::vector<s16>{0, 32512, -32768});
    }

    SECTION("a sound that claims more than there is ends with the file") {
        const auto sound = DecodeWave(MakeWave({.frames = 0xFFFFFFFF}, {left}));
        REQUIRE(sound);
        REQUIRE(sound->Frames() == 4);
    }

    SECTION("nothing that could be played") {
        REQUIRE_FALSE(DecodeWave({}));
        REQUIRE_FALSE(DecodeWave(FromText("RIFF")));
        REQUIRE_FALSE(DecodeWave(MakeWave({.frames = 0}, {left})));
        REQUIRE_FALSE(DecodeWave(MakeWave({.rate = 0, .frames = 4}, {left})));
        REQUIRE_FALSE(DecodeWave(MakeWave({.encoding = 4, .frames = 4}, {left})));
        REQUIRE_FALSE(DecodeWave(MakeWave({.frames = 4}, {})));
    }
}

TEST_CASE("DecodeWave: DSP-ADPCM", "[fusion][launcher]") {
    const auto decode = [](const Bytes& info, const Bytes& data, u32 frames) {
        const auto sound =
            DecodeWave(MakeWave({.encoding = 2, .frames = frames, .adpcm = info}, {data}));
        REQUIRE(sound);
        return sound->samples;
    };

    // Steps of 1: +1 +2 -1 -8 +7 0
    REQUIRE(decode(MakeDspInfo(), {0x00, 0x12, 0xF8, 0x70}, 6) ==
            std::vector<s16>{1, 3, 2, -6, 1, 1});
    // It goes on from the last sample, and steps have a scale.
    REQUIRE(decode(MakeDspInfo(100), {0x04, 0x1F}, 2) == std::vector<s16>{116, 100});
    // Halves are rounded up.
    REQUIRE(decode(MakeDspInfo(5), {0x10, 0x00, 0x00}, 4) == std::vector<s16>{3, 2, 1, 1});
    // Both of the last samples count.
    REQUIRE(decode(MakeDspInfo(30, 20), {0x20, 0x00}, 2) == std::vector<s16>{40, 50});
    // It stops at the largest value.
    REQUIRE(decode(MakeDspInfo(32000), {0x0C, 0x77}, 2) == std::vector<s16>{32767, 32767});
    // Each 14 samples have a header.
    REQUIRE(decode(MakeDspInfo(), {0x00, 0x10, 0, 0, 0, 0, 0, 0, 0x04, 0x10}, 15) ==
            std::vector<s16>{1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 17});
}

TEST_CASE("DecodeWave: IMA-ADPCM", "[fusion][launcher]") {
    // The low half of a byte comes first. The steps are 7, 7, 16 and 14.
    const auto sound =
        DecodeWave(MakeWave({.encoding = 3, .frames = 4, .adpcm = {100, 0, 0, 0}}, {{0x70, 0x08}}));
    REQUIRE(sound);
    REQUIRE(sound->samples == std::vector<s16>{100, 113, 111, 112});
}

TEST_CASE("DecodeWave: streamed music", "[fusion][launcher]") {
    for (const u32 channels : {1u, 2u, 4u}) {
        const auto sound = DecodeWave(MakeStream(channels, 11, 5));
        REQUIRE(sound);
        REQUIRE(sound->sample_rate == 32728);
        REQUIRE(sound->channels == std::min(channels, 2u));
        REQUIRE(sound->looped);
        REQUIRE(sound->loop_start == 5);
        REQUIRE(sound->Frames() == 11);
        for (std::size_t i = 0; i < sound->samples.size(); ++i) {
            const std::size_t channel = i % sound->channels;
            REQUIRE(sound->samples[i] == static_cast<s16>(channel * 1000 + i / sound->channels));
        }
    }

    // Blocks that take no room would never end.
    Bytes endless = MakeStream(2, 11, 5);
    Put<u32>(endless, 0x60 + 0xC, 0xFFFFFFFF);
    Put<u32>(endless, 0x60 + 0x14, 0);
    REQUIRE_FALSE(DecodeWave(endless));
}

TEST_CASE("DecodeWave: files that were cut off", "[fusion][launcher]") {
    for (const Bytes& whole :
         {MakeWave({.encoding = 2, .frames = 28, .adpcm = MakeDspInfo()}, {Bytes(16, 0x11)}),
          MakeStream(2, 11, 5)}) {
        const std::size_t frames = DecodeWave(whole)->Frames();
        for (std::size_t size = 0; size < whole.size(); ++size) {
            // Memory of just this size, so that a sanitizer sees each step past it.
            const Bytes cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size));
            const auto sound = DecodeWave(cut);
            REQUIRE((!sound || sound->Frames() <= frames));
        }
    }
}

TEST_CASE("DecompressLZ11", "[fusion][launcher]") {
    SECTION("all three ways to repeat something") {
        // A literal, then 16 bytes, 17 bytes and 273 bytes of the same
        const Bytes packed{0x11, 0x33, 0x01, 0x00, 0x70, 0xAB, 0xF0, 0x00,
                           0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00};
        const auto data = DecompressLZ11(packed);
        REQUIRE(data);
        REQUIRE(*data == Bytes(1 + 16 + 17 + 273, 0xAB));
    }

    SECTION("a distance of more than one") {
        const auto data = DecompressLZ11(Bytes{0x11, 0x06, 0x00, 0x00, 0x20, 'a', 'b', 0x30, 0x01});
        REQUIRE(data);
        REQUIRE(*data == FromText("ababab"));
    }

    SECTION("a long size, and padding at the end") {
        const Bytes packed{0x11, 0, 0, 0, 3, 0, 0, 0, 0x00, 1, 2, 3, 0, 0, 0, 0, 0, 0, 0};
        const auto data = DecompressLZ11(packed);
        REQUIRE(data);
        REQUIRE(*data == Bytes{1, 2, 3});
    }

    SECTION("data that is not compressed") {
        const Bytes plain{1, 0, 0, 0, 5};
        REQUIRE(DecompressLZ11(plain) == plain);
    }

    SECTION("damaged data") {
        REQUIRE_FALSE(DecompressLZ11({}));
        REQUIRE_FALSE(DecompressLZ11(Bytes{0x11}));
        // Goes back to before the start
        REQUIRE_FALSE(DecompressLZ11(Bytes{0x11, 0x06, 0x00, 0x00, 0x40, 'a', 0x30, 0x01}));
        // Claims 4 GiB
        REQUIRE_FALSE(DecompressLZ11(Bytes{0x11, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0, 1}));
        const Bytes packed = PackLZ11(Bytes(100, 7));
        for (std::size_t size = 0; size < packed.size(); ++size) {
            REQUIRE_FALSE(DecompressLZ11(
                Bytes(packed.begin(), packed.begin() + static_cast<std::ptrdiff_t>(size))));
        }
    }
}

TEST_CASE("ParseThemeBody: pictures", "[fusion][launcher]") {
    Bytes body = MakeBody();
    body[4] = 3;
    body[5] = 1;
    const auto put_pixel = [&](u32 start, u32 x, u32 y, u16 value) {
        constexpr std::array<u32, 8> spread{0, 1, 4, 5, 16, 17, 20, 21};
        const u32 tile = y / 8 * (512 / 8) + x / 8;
        Put<u16>(body, start + (tile * 64 + spread[x % 8] + spread[y % 8] * 2) * 2, value);
    };
    put_pixel(TopStart, 0, 0, 0xF800);
    put_pixel(TopStart, 13, 6, 0x07E0);
    put_pixel(TopStart, 411, 239, 0x001F);
    put_pixel(BottomStart, 319, 239, 0x8410);

    SECTION("one picture for each screen") {
        for (const Bytes& data : {body, PackLZ11(body)}) {
            const auto theme = ParseThemeBody(data);
            REQUIRE(theme);
            REQUIRE(theme->preferred_rows == 3);
            REQUIRE(theme->uses_music);
            REQUIRE(theme->top_draw == ConsoleTheme::Draw::Picture);
            REQUIRE(theme->top.width == 412);
            REQUIRE(theme->top.height == 240);
            REQUIRE(theme->top.rgb.size() == 412 * 240 * 3);
            REQUIRE(PixelOf(theme->top, 0, 0) == std::array<u8, 3>{255, 0, 0});
            REQUIRE(PixelOf(theme->top, 13, 6) == std::array<u8, 3>{0, 255, 0});
            REQUIRE(PixelOf(theme->top, 411, 239) == std::array<u8, 3>{0, 0, 255});
            REQUIRE(theme->bottom.width == 320);
            REQUIRE(PixelOf(theme->bottom, 319, 239) == std::array<u8, 3>{132, 130, 132});
            REQUIRE_FALSE(theme->cursor);
            REQUIRE(theme->file_large.Empty());
        }
    }

    SECTION("wide pictures") {
        body.resize(BottomStart + 1024 * 256 * 2);
        using Frame = ConsoleTheme::BottomFrame;
        const std::vector<std::pair<Frame, u32>> widths{{Frame::Scroll, 1008},
                                                        {Frame::Single, 320},
                                                        {Frame::Flip, 960},
                                                        {Frame::SlowScroll, 1008},
                                                        {Frame::Bounce, 960}};
        for (const auto& [frame, width] : widths) {
            Put<u32>(body, 0x10, frame == Frame::Single ? 1 : 3);
            Put<u32>(body, 0x24, static_cast<u32>(frame));
            const auto theme = ParseThemeBody(body);
            REQUIRE(theme);
            REQUIRE(theme->bottom_frame == frame);
            REQUIRE(theme->bottom.width == width);
            REQUIRE(theme->top.width == (frame == Frame::Single ? 412u : 1008u));
        }
    }

    SECTION("folders and tiles") {
        const u32 folders = static_cast<u32>(body.size());
        constexpr u32 Size = 128 * 64 * 3;
        body.resize(folders + Size * 4);
        Put<u32>(body, 0x3C, 1);
        Put<u32>(body, 0x40, folders);
        Put<u32>(body, 0x44, folders + Size);
        Put<u32>(body, 0x50, 1);
        Put<u32>(body, 0x54, folders + Size * 2);
        Put<u32>(body, 0x58, folders + Size * 3);
        PutBytes(body, folders + Size * 2, Bytes{1, 2, 3});
        const auto theme = ParseThemeBody(body);
        REQUIRE(theme);
        REQUIRE(theme->folder_closed.width == 74);
        REQUIRE(theme->folder_open.width == 82);
        REQUIRE(theme->folder_open.height == 64);
        REQUIRE(theme->file_large.width == 36);
        REQUIRE(theme->file_large.height == 72);
        REQUIRE(theme->file_small.width == 25);
        REQUIRE(theme->file_small.height == 50);
        REQUIRE(PixelOf(theme->file_large, 0, 0) == std::array<u8, 3>{3, 2, 1});
    }

    SECTION("a colour instead of a picture") {
        const u32 at = static_cast<u32>(body.size());
        Put<u32>(body, 0xC, 1);
        Put<u32>(body, 0x14, at);
        PutBytes(body, at, Bytes{100, 50, 0, 80, 20, 60, 90});
        auto theme = ParseThemeBody(body);
        REQUIRE(theme);
        REQUIRE(theme->top_draw == ConsoleTheme::Draw::Color);
        REQUIRE(theme->top.Empty());
        REQUIRE(theme->top_color);
        REQUIRE(theme->top_color->color.r == 255);
        REQUIRE(theme->top_color->color.g == 127);
        REQUIRE(theme->top_color->color.b == 0);
        REQUIRE(theme->top_color->gradient == 204);
        REQUIRE(theme->top_color->pattern_opacity == 51);
        REQUIRE(theme->top_color->alternate_opacity == 0);

        Put<u32>(body, 0xC, 2);
        body[at] = 200;
        body[TopStart + 1] = 77;
        theme = ParseThemeBody(body);
        REQUIRE(theme);
        REQUIRE(theme->top_draw == ConsoleTheme::Draw::ColorAndPattern);
        REQUIRE(theme->top_color->color.r == 200);
        REQUIRE(theme->top_color->color.g == 50);
        REQUIRE(theme->top_color->alternate_opacity == 60);
        REQUIRE(theme->top_color->gradient_color == 90);
        REQUIRE(theme->top.width == 64);
        REQUIRE(PixelOf(theme->top, 1, 0) == std::array<u8, 3>{77, 77, 77});
        REQUIRE(theme->top_pattern.Empty());
    }

    SECTION("damaged bodies") {
        REQUIRE_FALSE(ParseThemeBody({}));
        REQUIRE_FALSE(ParseThemeBody(Bytes(body.begin(), body.begin() + BottomStart)));
        REQUIRE_FALSE(ParseThemeBody(Bytes(body.begin(), body.begin() + 0x40)));
        Put<u32>(body, 0x28, 0xFFFFFFF0);
        REQUIRE_FALSE(ParseThemeBody(body));
        Put<u32>(body, 0, 2);
        REQUIRE_FALSE(ParseThemeBody(body));
    }
}

TEST_CASE("ParseThemeBody: colours", "[fusion][launcher]") {
    Bytes body = MakeBody();
    AddColors(body, 0x2C, 0x30, 10, 12);
    AddColors(body, 0x34, 0x38, 20, 16);
    AddColors(body, 0x48, 0x4C, 30, 16);
    AddColors(body, 0x5C, 0x60, 40, 16);
    AddColors(body, 0x64, 0x68, 50, 9);
    AddColors(body, 0x6C, 0x70, 60, 32);
    AddColors(body, 0x6C, 0x74, 100, 32);
    AddColors(body, 0x78, 0x7C, 140, 13);
    AddColors(body, 0x80, 0x84, 150, 13);
    AddColors(body, 0x88, 0x8C, 160, 9);
    AddColors(body, 0x90, 0x94, 170, 13);
    AddColors(body, 0x98, 0x9C, 180, 32);
    AddColors(body, 0xA0, 0xA4, 210, 21);
    AddColors(body, 0xA8, 0xAC, 230, 12);
    AddColors(body, 0xB0, 0xB4, 240, 6);
    const auto open_at = body[0x70] | body[0x71] << 8 | body[0x72] << 16;
    const auto close_at = body[0x74] | body[0x75] << 8 | body[0x76] << 16;
    Put<u32>(body, static_cast<std::size_t>(open_at), std::bit_cast<u32>(-1.25f));
    Put<u32>(body, static_cast<std::size_t>(close_at), 0x7FC00000); // Not a number

    auto theme = ParseThemeBody(body);
    REQUIRE(theme);
    REQUIRE(theme->cursor);
    REQUIRE(Same(theme->cursor->dark, 10));
    REQUIRE(Same(theme->cursor->glow, 19));
    // The only shadow of a frame without alpha
    REQUIRE(theme->folder);
    REQUIRE(Same(theme->folder->light, 26));
    REQUIRE(Same(theme->folder->shadow, 29));
    REQUIRE(theme->file);
    REQUIRE(Same(theme->file->main, 33));
    REQUIRE(SameWithAlpha(theme->file->shadow, 39));
    REQUIRE(SameWithAlpha(theme->arrow_button->shadow, 49));
    REQUIRE(Same(theme->arrow->border, 50));
    REQUIRE(Same(theme->arrow->pressed, 56));
    REQUIRE(theme->open_button->text_shadow_position == -1.25f);
    REQUIRE(Same(theme->open_button->dark, 64));
    REQUIRE(SameWithAlpha(theme->open_button->shadow, 73));
    REQUIRE(Same(theme->open_button->glow, 77));
    REQUIRE(Same(theme->open_button->text_shadow, 80));
    REQUIRE(Same(theme->open_button->text, 83));
    REQUIRE(Same(theme->open_button->text_selected, 86));
    REQUIRE(theme->close_button->text_shadow_position == 0.0f);
    REQUIRE(Same(theme->close_button->text_selected, 126));
    REQUIRE(theme->title_text == ConsoleTheme::TitleText::Colored);
    REQUIRE(SameWithAlpha(theme->title->shadow, 146));
    REQUIRE(Same(theme->title->text, 150));
    REQUIRE(SameWithAlpha(theme->bottom_inner->shadow, 159));
    REQUIRE(Same(theme->bottom_outer->light, 166));
    REQUIRE(SameWithAlpha(theme->folder_background->shadow, 179));
    REQUIRE(Same(theme->folder_arrow->text_selected, 206));
    REQUIRE(Same(theme->bottom_corner->shadow, 219));
    REQUIRE(Same(theme->bottom_corner->icon_text, 228));
    REQUIRE(Same(theme->top_corner->text, 239));
    REQUIRE(Same(theme->demo->text, 243));

    Put<u32>(body, 0x2C, 0);                                  // Switched off
    Put<u32>(body, 0x4C, static_cast<u32>(body.size() - 12)); // One byte too few
    Put<u32>(body, 0x78, 2);
    theme = ParseThemeBody(body);
    REQUIRE(theme);
    REQUIRE_FALSE(theme->cursor);
    REQUIRE_FALSE(theme->file);
    REQUIRE(theme->folder);
    REQUIRE(theme->title_text == ConsoleTheme::TitleText::Hidden);
    REQUIRE_FALSE(theme->title);
}

TEST_CASE("ParseThemeBody: sounds", "[fusion][launcher]") {
    Bytes body = MakeBody();
    Bytes sounds;
    Put<u32>(sounds, 0, 2);
    Put<u32>(sounds, 4, 40);
    // Sound i has i + 1 frames. The third one is missing.
    for (std::size_t i = 0; i < NUM_EFFECTS; ++i) {
        const u32 frames = static_cast<u32>(i) + 1;
        const Bytes wave =
            i == 2 ? Bytes{} : MakeWave({.frames = frames}, {Bytes(std::size_t{frames} * 2)});
        Put<u32>(sounds, sounds.size(), static_cast<u32>(wave.size()));
        Put<u32>(sounds, sounds.size(), static_cast<u32>(i == 1 ? 400 : i * 10));
        if (i == static_cast<std::size_t>(Effect::Scroll)) {
            sounds.resize(sounds.size() + 36, 0xFF);
        }
        Append(sounds, wave);
    }
    const u32 start = static_cast<u32>(body.size());
    Append(body, sounds);
    Put<u32>(body, 0xB8, 1);
    Put<u32>(body, 0xBC, static_cast<u32>(sounds.size()));
    Put<u32>(body, 0xC0, start);

    auto theme = ParseThemeBody(body);
    REQUIRE(theme);
    REQUIRE(theme->sounds.music_volume == 0.4f);
    for (std::size_t i = 0; i < NUM_EFFECTS; ++i) {
        const auto& sound = theme->sounds.effects[i];
        REQUIRE((sound ? sound->Frames() : 0) == (i == 2 ? 0 : i + 1));
        REQUIRE(theme->sounds.effect_volumes[i] ==
                (i == 1 ? 1.0f : static_cast<float>(i * 10) / 100.0f));
    }

    // A section that ends early keeps what came before.
    Put<u32>(body, 0xBC, 8 + 8 + 0x230);
    theme = ParseThemeBody(body);
    REQUIRE(theme);
    REQUIRE(theme->sounds.effects[0]);
    REQUIRE_FALSE(theme->sounds.effects[8]);
    REQUIRE(theme->sounds.effect_volumes[8] == 1.0f);

    Put<u32>(body, 0xB8, 0);
    theme = ParseThemeBody(body);
    REQUIRE(theme);
    REQUIRE_FALSE(theme->sounds.effects[0]);
    REQUIRE(theme->sounds.music_volume == 1.0f);
}

TEST_CASE("OpenThemeFile: folders and single files", "[fusion][launcher]") {
    const TemporaryFolder folder;
    const Bytes body = MakeBody();
    const Bytes music = MakeStream(2, 11, 5);

    SECTION("a folder with everything") {
        folder.Write("a/BODY_lz.bin", PackLZ11(body));
        folder.Write("a/bgm.bcstm", music);
        folder.Write("a/info.smdh", MakeInfo(1, "My theme", "Me"));
        folder.Write("a/preview.png", FromText("\x89PNG..."));
        const auto result = OpenThemeFile(folder.Path("a"));
        REQUIRE(result.error == ThemeFileError::None);
        REQUIRE(result.themes.size() == 1);
        const ThemePackage& theme = result.themes[0];
        REQUIRE(theme.name == "My theme");
        REQUIRE(theme.author == "Me");
        REQUIRE(theme.description == "About it");
        REQUIRE(theme.body == PackLZ11(body));
        REQUIRE(theme.music == music);
        REQUIRE(theme.info.size() == 0x36C0);
        REQUIRE(theme.preview.size() == 7);
        REQUIRE(ParseThemeBody(theme.body));

        // The same from the body itself, and with a '/' at the end
        REQUIRE(OpenThemeFile(folder.Path("a/BODY_lz.bin")).themes.at(0).music == music);
        REQUIRE(OpenThemeFile(folder.Path("a/")).themes.at(0).name == "My theme");
    }

    SECTION("names") {
        const auto name_of = [&](const std::string& name) {
            const auto result = OpenThemeFile(folder.Path(name));
            REQUIRE(result.themes.size() == 1);
            return result.themes[0].name;
        };
        folder.Write("Lantern_ One World (CTR-N-THEME) (v0.0.0) (W)-decrypted/body_LZ.bin", body);
        REQUIRE(name_of("Lantern_ One World (CTR-N-THEME) (v0.0.0) (W)-decrypted") ==
                "Lantern: One World");
        folder.Write("A theme (night) (v1.2) (USA)/body_LZ.bin", body);
        REQUIRE(name_of("A theme (night) (v1.2) (USA)") == "A theme (night)");
        // Another language, and an SMDH without any title
        folder.Write("french/body_LZ.bin", body);
        folder.Write("french/info.smdh", MakeInfo(2, "Bonjour"));
        REQUIRE(name_of("french") == "Bonjour");
        folder.Write("french/info.smdh", MakeInfo(2, ""));
        REQUIRE(name_of("french") == "french");
        // The list of themes on the console cuts names off.
        folder.Write("french/info.smdh", MakeInfo(1, "A name that was cut o"));
        folder.Write("french/name.txt", FromText("A name that was cut off\n"));
        REQUIRE(name_of("french") == "A name that was cut off");
        folder.Write("french/name.txt", FromText("Something else"));
        REQUIRE(name_of("french") == "A name that was cut o");
        folder.Write("mine/Caf\xC3\xA9_ Red.bin", PackLZ11(body));
        REQUIRE(name_of("mine/Caf\xC3\xA9_ Red.bin") == "Caf\xC3\xA9: Red");
    }

    SECTION("the console's saved theme") {
        Bytes padded_body = PackLZ11(body);
        padded_body.resize(padded_body.size() + 0x8000);
        Bytes padded_music = music;
        padded_music.resize(0x10000);
        folder.Write("saved/BodyCache.bin", padded_body);
        folder.Write("saved/BgmCache.bin", padded_music);
        const auto result = OpenThemeFile(folder.Path("saved/BodyCache.bin"));
        REQUIRE(result.error == ThemeFileError::None);
        REQUIRE(result.themes.at(0).name == "saved");
        REQUIRE(result.themes[0].music == music);
        REQUIRE(ParseThemeBody(result.themes[0].body));

        // No theme is active.
        folder.Write("saved/BodyCache.bin", Bytes(0x8000));
        REQUIRE(OpenThemeFile(folder.Path("saved")).error == ThemeFileError::NotATheme);
        REQUIRE(OpenThemeFile(folder.Path("saved/BodyCache.bin")).error ==
                ThemeFileError::NotATheme);
    }

    SECTION("errors") {
        REQUIRE(OpenThemeFile("").error == ThemeFileError::NotFound);
        REQUIRE(OpenThemeFile(folder.Path("missing")).error == ThemeFileError::NotFound);
        REQUIRE(OpenThemeFile(folder.Write("empty", {})).error == ThemeFileError::NotATheme);
        REQUIRE(OpenThemeFile(folder.Write("text.zip", FromText("Hello"))).error ==
                ThemeFileError::NotATheme);
        // Unpacks, but its pictures are not there
        REQUIRE(
            OpenThemeFile(folder.Write("short/body_LZ.bin", {body.begin(), body.begin() + 0xD0}))
                .error == ThemeFileError::Damaged);
        REQUIRE(OpenThemeFile(folder.Write("wrong/body_LZ.bin", FromText("Hello"))).error ==
                ThemeFileError::Damaged);
        Bytes cut = PackLZ11(body);
        cut.resize(cut.size() / 2);
        REQUIRE(OpenThemeFile(folder.Write("cut/body_LZ.bin", cut)).error ==
                ThemeFileError::Damaged);
    }
}

TEST_CASE("OpenThemeFile: zips", "[fusion][launcher]") {
    const TemporaryFolder folder;
    const Bytes body = MakeBody();
    const Bytes music = MakeStream(2, 11, 5);

    SECTION("each way of packing") {
        for (const Packing packing : {Packing::Stored, Packing::Deflated, Packing::Descriptor}) {
            Bytes zip = MakeZip(
                {{"readme.txt", FromText("Hi")}, {"body_LZ.bin", body}, {"bgm.bcstm", music}},
                packing);
            const auto result = OpenThemeFile(folder.Write("Space_ 1.zip", zip));
            REQUIRE(result.error == ThemeFileError::None);
            REQUIRE(result.themes.size() == 1);
            REQUIRE(result.themes[0].name == "Space: 1");
            REQUIRE(result.themes[0].body == body);
            REQUIRE(result.themes[0].music == music);
        }
    }

    SECTION("several themes, and a zip in a zip") {
        const Bytes zip = MakeZip({{"One/body_LZ.bin", body},
                                   {"One/bgm.bcstm", music},
                                   {"more\\Two_ 2\\body_LZ.bin", body}},
                                  Packing::Deflated);
        for (const Bytes& data : {zip, MakeZip({{"inner.zip", zip}})}) {
            const auto result = OpenThemeFile(folder.Write("all.zip", data));
            REQUIRE(result.themes.size() == 2);
            REQUIRE(result.themes[0].name == "One");
            REQUIRE(result.themes[0].music == music);
            REQUIRE(result.themes[1].name == "Two: 2");
            REQUIRE(result.themes[1].music.empty());
        }
    }

    SECTION("names of zips and in zips") {
        const Bytes one = MakeZip({{"body_LZ.bin", body}});
        const auto pack = OpenThemeFile(folder.Write(
            "pack.zip", MakeZip({{"A.zip", one}, {"B.zip", one}, {"more/B.zip", one}})));
        REQUIRE(pack.themes.size() == 3);
        REQUIRE(pack.themes[0].name == "A");
        REQUIRE(pack.themes[1].name == "B");
        REQUIRE(pack.themes[2].name == "B 2");
        // Windows writes the letters of old PCs, others UTF-8
        for (const std::string name : {"Caf\x82 Blue", "Caf\xC3\xA9 Blue"}) {
            const Bytes zip = MakeZip({{name + "/body_LZ.bin", body}});
            REQUIRE(OpenThemeFile(folder.Write("a.zip", zip)).themes.at(0).name ==
                    "Caf\xC3\xA9 Blue");
        }
    }

    SECTION("damaged and other files between zips") {
        const Bytes one = MakeZip({{"body_LZ.bin", body}});
        const Bytes cut{one.begin(), one.begin() + 100};
        const auto result = OpenThemeFile(folder.Write(
            "pack.zip",
            MakeZip({{"A.zip", one}, {"__MACOSX/._A.zip", FromText("Mac OS X")}, {"B.zip", cut}})));
        REQUIRE(result.themes.size() == 1);
        REQUIRE(result.damaged == 1);
    }

    SECTION("a damaged theme beside a good one") {
        const Bytes cut{body.begin(), body.begin() + 0xD0};
        const auto result = OpenThemeFile(folder.Write(
            "two.zip", MakeZip({{"One/body_LZ.bin", body}, {"Two/body_LZ.bin", cut}})));
        REQUIRE(result.error == ThemeFileError::None);
        REQUIRE(result.themes.size() == 1);
        REQUIRE(result.damaged == 1);
    }

    SECTION("damaged zips") {
        const Bytes zip = MakeZip({{"body_LZ.bin", body}});
        Bytes changed = zip;
        changed[1000] ^= 1;
        REQUIRE(OpenThemeFile(folder.Write("a.zip", changed)).error == ThemeFileError::Damaged);
        for (const std::size_t left : {std::size_t{100}, zip.size() / 2, zip.size() - 1}) {
            Bytes cut = zip;
            cut.resize(left);
            REQUIRE(OpenThemeFile(folder.Write("a.zip", cut)).error == ThemeFileError::Damaged);
        }
        // Claims to be far larger
        changed = zip;
        Put<u32>(changed, zip.size() - 22 - 57 + 24, 0xFFFFFFFF);
        REQUIRE(OpenThemeFile(folder.Write("a.zip", changed)).error == ThemeFileError::Damaged);
        REQUIRE(OpenThemeFile(folder.Write("a.zip", MakeZip({{"a.txt", FromText("a")}}))).error ==
                ThemeFileError::NotATheme);
    }
}

TEST_CASE("OpenThemeFile: titles", "[fusion][launcher]") {
    const TemporaryFolder folder;
    const Bytes body = MakeBody();
    const Bytes music = MakeStream(2, 11, 5);
    const Bytes romfs = MakeRomFS({{"body_LZ.bin", body}, {"bgm.bcstm", music}});

    SECTION("a theme or a zip with a theme") {
        const Bytes zipped =
            MakeRomFS({{"config.ini", FromText("a=b")},
                       {"theme.zip", MakeZip({{"body_LZ.bin", body}, {"bgm.bcstm", music}})}});
        for (const bool in_zip : {false, true}) {
            const Bytes ncch = MakeNcch(in_zip ? zipped : romfs);
            for (const Bytes& file : {ncch, MakeNcsd(ncch), MakeCia({{0, ncch}})}) {
                const auto result = OpenThemeFile(folder.Write("Title.app", file));
                REQUIRE(result.error == ThemeFileError::None);
                REQUIRE(result.themes.size() == 1);
                REQUIRE(result.themes[0].body == body);
                REQUIRE(result.themes[0].music == music);
                REQUIRE(result.themes[0].name == (in_zip ? "Title" : "sub"));
            }
        }
    }

    SECTION("the console's theme shop") {
        const auto make_list = [](std::string_view prefix) {
            Bytes list(8 + 4 * 0xC8);
            for (u32 i = 1; i < 4; ++i) {
                const std::size_t at = 8 + i * 0xC8;
                PutWide(list, at, std::string{prefix} + std::to_string(i));
                PutWide(list, at + 0x40, "Text");
                Put<u32>(list, at + 0xC0, i);
                Put<u32>(list, at + 0xC4, 1);
            }
            return list;
        };
        const Bytes names = MakeRomFS({{"MetaDataContentHeader.bin", Bytes(16)},
                                       {"ContentInfoArchive_JPN_ja.bin", make_list("Ja ")},
                                       {"ContentInfoArchive_EUR_de.bin", make_list("De ")},
                                       {"ContentInfoArchive_EUR_en.bin", make_list("En ")}});
        const Bytes cia = MakeCia({{0, MakeNcch(names)},
                                   {1, MakeNcch(romfs)},
                                   {2, MakeNcch(romfs), false},
                                   {3, MakeNcch(romfs)}});
        const auto result = OpenThemeFile(folder.Write("shop.cia", cia));
        REQUIRE(result.error == ThemeFileError::None);
        REQUIRE(result.themes.size() == 2);
        REQUIRE(result.themes[0].name == "En 1");
        REQUIRE(result.themes[0].description == "Text");
        REQUIRE(result.themes[1].name == "En 3");
        REQUIRE(result.themes[1].music == music);
    }

    SECTION("titles that are still encrypted") {
        const Bytes ncch = MakeNcch(romfs, true);
        for (const Bytes& file :
             {ncch, MakeNcsd(ncch), MakeCia({{0, ncch}}), MakeCia({{0, Bytes(0x2000, 0x5A)}})}) {
            const auto result = OpenThemeFile(folder.Write("a.cia", file));
            REQUIRE(result.error == ThemeFileError::Encrypted);
            REQUIRE(result.themes.empty());
        }
        // Dumps do not always say that they were decrypted.
        Bytes decrypted = MakeNcch(romfs);
        decrypted[0x18F] = 0;
        REQUIRE(OpenThemeFile(folder.Write("a.app", decrypted)).themes.size() == 1);
    }

    SECTION("a RomFS that leads in circles") {
        constexpr std::size_t Folders = 0x200 + 0x1000 + 0x28;
        constexpr std::size_t Files = 0x200 + 0x1000 + 0x100;
        Bytes ncch = MakeNcch(MakeRomFS({{"a.txt", FromText("a")}}));
        Put<u32>(ncch, Folders + 0x18 + 8, 0);    // The folder holds the root
        Put<u32>(ncch, Folders + 0x18 + 4, 0x18); // and comes after itself.
        Put<u32>(ncch, Files + 4, 0);             // So does the file.
        REQUIRE(OpenThemeFile(folder.Write("a.app", ncch)).error == ThemeFileError::NotATheme);

        // A body that comes after itself is still one theme.
        ncch = MakeNcch(romfs);
        Put<u32>(ncch, Files + 4, 0);
        REQUIRE(OpenThemeFile(folder.Write("a.app", ncch)).themes.size() == 1);
    }

    SECTION("titles that were cut off") {
        const Bytes cia = MakeCia({{0, MakeNcch(romfs)}});
        for (const std::size_t left : {std::size_t{0x2100}, std::size_t{0x2A00}, cia.size() / 2}) {
            Bytes cut = cia;
            cut.resize(left);
            const auto result = OpenThemeFile(folder.Write("a.cia", cut));
            REQUIRE(result.error != ThemeFileError::None);
            REQUIRE(result.themes.empty());
        }
    }
}
