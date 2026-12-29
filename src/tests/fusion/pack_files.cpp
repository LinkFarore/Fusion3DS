// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Reads damaged files of texture packs. Nothing here needs a graphics card.

#include <cstring>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <lodepng.h>
#include "common/common_types.h"
#include "core/frontend/image_interface.h"
#include "fusion/gfx/pack_files.h"

namespace {

using Fusion::PackFiles::Config;
using Fusion::PackFiles::ReadConfig;

const std::string GOOD = R"({
    "author": "somebody",
    "options": {"skip_mipmap": false, "flip_png_files": false, "use_new_hash": true},
    "textures": { // Comments are allowed
        "0123456789ABCDEF": "grass.png",
        "fedcba9876543210": ["water.png", "folder/grass.png"]
    }
})";

bool HasDefaults(const Config& config) {
    return !config.has_options && config.options.skip_mipmap && config.options.flip_png_files &&
           !config.options.use_new_hash && config.hashes.empty() && !config.problem.empty();
}

std::string WithOptions(const std::string& options) {
    return R"({"options": )" + options + R"(, "textures": {"12": "a.png"}})";
}

std::string WithTextures(const std::string& textures) {
    return R"({"options": {"skip_mipmap": false, "flip_png_files": false, "use_new_hash": true},
               "textures": )" +
           textures + "}";
}

TEST_CASE("Pack files: a good pack.json is read", "[fusion]") {
    const Config config = ReadConfig(GOOD);
    CHECK(config.problem.empty());
    CHECK(config.has_options);
    CHECK_FALSE(config.options.skip_mipmap);
    CHECK_FALSE(config.options.flip_png_files);
    CHECK(config.options.use_new_hash);
    REQUIRE(config.hashes.size() == 2);
    CHECK(config.hashes.at("grass.png") ==
          std::vector<u64>{0x0123456789ABCDEF, 0xFEDCBA9876543210});
    CHECK(config.hashes.at("water.png") == std::vector<u64>{0xFEDCBA9876543210});

    CHECK(ReadConfig("\xEF\xBB\xBF" + GOOD).problem.empty());
    for (const std::string textures : {"{}", "null", "[]", "\"\""}) {
        CAPTURE(textures);
        const Config empty = ReadConfig(WithTextures(textures));
        CHECK(empty.has_options);
        CHECK(empty.hashes.empty());
    }
}

TEST_CASE("Pack files: a pack.json that ends too early counts as none", "[fusion]") {
    for (std::size_t size = 0; size < GOOD.size(); size++) {
        CAPTURE(size);
        REQUIRE(HasDefaults(ReadConfig(GOOD.substr(0, size))));
        // What a copy that broke off often leaves
        REQUIRE(HasDefaults(ReadConfig(GOOD.substr(0, size) + std::string(16, '\0'))));
    }
}

TEST_CASE("Pack files: a pack.json without usable options counts as none", "[fusion]") {
    for (const std::string text :
         {"null", "1", "true", "\"options\"", "[]", "[{\"options\": {}}]", "{}",
          "{\"textures\": {\"12\": \"a.png\"}}", "{\"Options\": {}}", "\xFF\xFE{\0}\0", "<html>"}) {
        CAPTURE(text);
        CHECK(HasDefaults(ReadConfig(text)));
    }
    for (const std::string options :
         {"null", "[]", "3", "\"skip_mipmap\"", "{}", "[true, true, true]",
          R"({"skip_mipmap": 0, "flip_png_files": false, "use_new_hash": true})",
          R"({"skip_mipmap": false, "flip_png_files": 1, "use_new_hash": true})",
          R"({"skip_mipmap": false, "flip_png_files": false, "use_new_hash": "true"})",
          R"({"skip_mipmap": false, "flip_png_files": false, "use_new_hash": null})",
          R"({"skip_mipmap": false, "flip_png_files": false, "use_new_hash": [true]})",
          R"({"skip_mipmap": false, "flip_png_files": false})",
          R"({"skip_mipmap": false, "use_new_hash": true})",
          R"({"flip_png_files": false, "use_new_hash": true})"}) {
        CAPTURE(options);
        CHECK(HasDefaults(ReadConfig(WithOptions(options))));
    }
}

TEST_CASE("Pack files: only the entries of a pack.json that make no sense are left out",
          "[fusion]") {
    for (const std::string entry :
         {R"("grass": "b.png")", R"("": "b.png")", R"("-": "b.png")", R"("mip": ["b.png"])",
          R"("10000000000000000": "b.png")", R"("34": [5])", R"("34": [null, {}, []])"}) {
        CAPTURE(entry);
        const Config config = ReadConfig(WithTextures("{" + entry + R"(, "12": "a.png"})"));
        CHECK_FALSE(config.problem.empty());
        CHECK(config.has_options);
        CHECK(config.options.use_new_hash);
        REQUIRE(config.hashes.size() == 1);
        CHECK(config.hashes.at("a.png") == std::vector<u64>{0x12});
    }
    // These never stopped a game, so nobody is told
    for (const std::string entry : {R"("34": 5)", R"("34": null)", R"("34": {"a": "b.png"})"}) {
        CAPTURE(entry);
        const Config config = ReadConfig(WithTextures("{" + entry + R"(, "12": "a.png"})"));
        CHECK(config.problem.empty());
        CHECK(config.hashes.size() == 1);
    }
    for (const std::string textures : {"5", "true", "\"a.png\"", "[\"a.png\"]"}) {
        CAPTURE(textures);
        const Config config = ReadConfig(WithTextures(textures));
        CHECK(config.has_options);
        CHECK(config.hashes.empty());
    }
}

TEST_CASE("Pack files: no pack.json ends the program", "[fusion]") {
    constexpr std::size_t DEPTH = 1'000'000;
    CHECK(HasDefaults(ReadConfig(std::string(DEPTH, '['))));
    CHECK(HasDefaults(ReadConfig(std::string(DEPTH, '[') + std::string(DEPTH, ']'))));
    CHECK(ReadConfig(WithTextures(std::string(DEPTH, '[') + std::string(DEPTH, ']'))).has_options);

    std::mt19937 random{1};
    for (u32 i = 0; i < 20000; i++) {
        std::string text = GOOD;
        for (u32 change = random() % 4 + 1; change > 0; change--) {
            const std::size_t place = random() % text.size();
            switch (random() % 3) {
            case 0:
                text[place] = static_cast<char>(random());
                break;
            case 1:
                text.erase(place, random() % 20 + 1);
                break;
            default:
                text.insert(place, GOOD.substr(random() % GOOD.size(), random() % 20));
            }
        }
        const Config config = ReadConfig(text);
        REQUIRE((config.has_options || HasDefaults(config)));
    }
}

TEST_CASE("Pack files: the window hears of a damaged file once", "[fusion]") {
    Fusion::PackFiles::TakeDamaged();
    CHECK(Fusion::PackFiles::TakeDamaged().empty());
    Fusion::PackFiles::ReportDamaged("pack.json");
    CHECK(Fusion::PackFiles::TakeDamaged() == "pack.json");
    CHECK(Fusion::PackFiles::TakeDamaged().empty());
}

struct Decoded {
    bool is_read;
    std::vector<u8> data;
    u32 width = 0;
    u32 height = 0;
    ddsktx_format format{};
};

/// Reads a file from memory that ends exactly where the file does.
Decoded DecodeDDS(std::span<const u8> file) {
    const auto exact = std::make_unique<u8[]>(file.size());
    std::memcpy(exact.get(), file.data(), file.size());
    Decoded decoded;
    decoded.is_read = Frontend::ImageInterface{}.DecodeDDS(
        decoded.data, decoded.width, decoded.height, decoded.format, {exact.get(), file.size()});
    return decoded;
}

void Put(std::vector<u8>& file, std::size_t place, u32 value) {
    std::memcpy(&file[place], &value, sizeof(value));
}

constexpr u32 FourCC(const char (&name)[5]) {
    return static_cast<u32>(name[0]) | static_cast<u32>(name[1]) << 8 |
           static_cast<u32>(name[2]) << 16 | static_cast<u32>(name[3]) << 24;
}

/// A DDS file with one picture. With `dxgi` it has the longer header.
std::vector<u8> MakeDDS(u32 width, u32 height, u32 fourcc, u32 dxgi, std::size_t data_size) {
    std::vector<u8> file(dxgi != 0 ? 148 : 128);
    Put(file, 0, FourCC("DDS "));
    Put(file, 4, 124);
    Put(file, 8, 0x1 | 0x2 | 0x4 | 0x1000);
    Put(file, 12, height);
    Put(file, 16, width);
    Put(file, 28, 1);
    Put(file, 76, 32);
    if (dxgi != 0) {
        Put(file, 80, 4);
        Put(file, 84, FourCC("DX10"));
        Put(file, 128, dxgi);
        Put(file, 132, 3);
        Put(file, 140, 1);
    } else if (fourcc != 0) {
        Put(file, 80, 4);
        Put(file, 84, fourcc);
    } else {
        Put(file, 80, 0x41); // RGBA8
        Put(file, 88, 32);
        Put(file, 92, 0x000000FF);
        Put(file, 96, 0x0000FF00);
        Put(file, 100, 0x00FF0000);
        Put(file, 104, 0xFF000000);
    }
    Put(file, 108, 0x1000);
    for (std::size_t i = 0; i < data_size; i++) {
        file.push_back(static_cast<u8>(i * 7 + 1));
    }
    return file;
}

/// A KTX file with one picture.
std::vector<u8> MakeKTX(u32 width, u32 height, u32 format, u32 metadata, std::size_t data_size) {
    constexpr u8 ID[]{0xAB, 'K', 'T', 'X', ' ', '1', '1', 0xBB, '\r', '\n', 0x1A, '\n'};
    std::vector<u8> file(64 + metadata + 4);
    std::memcpy(file.data(), ID, sizeof(ID));
    Put(file, 12, 0x04030201);
    Put(file, 28, format);
    Put(file, 36, width);
    Put(file, 40, height);
    Put(file, 52, 1);
    Put(file, 56, 1);
    Put(file, 60, metadata);
    Put(file, 64 + metadata, static_cast<u32>(data_size));
    for (std::size_t i = 0; i < data_size; i++) {
        file.push_back(static_cast<u8>(i * 7 + 1));
    }
    return file;
}

constexpr u32 KTX_RGBA8 = 0x8058;
constexpr u32 KTX_BC7 = 0x8E8C;
constexpr u32 KTX_ASTC6x6 = 0x93B4;

TEST_CASE("Pack files: a DDS or KTX that is cut off anywhere is refused", "[fusion]") {
    struct Kind {
        const char* name;
        std::vector<u8> file;
        std::size_t data_size;
        ddsktx_format format;
    };
    const Kind kinds[]{
        {"DDS RGBA8", MakeDDS(20, 12, 0, 0, 960), 960, DDSKTX_FORMAT_RGBA8},
        {"DDS BC1", MakeDDS(20, 12, FourCC("DXT1"), 0, 120), 120, DDSKTX_FORMAT_BC1},
        {"DDS BC7", MakeDDS(20, 12, 0, 98, 240), 240, DDSKTX_FORMAT_BC7},
        {"KTX RGBA8", MakeKTX(20, 12, KTX_RGBA8, 0, 960), 960, DDSKTX_FORMAT_RGBA8},
        {"KTX BC7", MakeKTX(20, 12, KTX_BC7, 24, 240), 240, DDSKTX_FORMAT_BC7},
        // 4 times 2 blocks. The library takes 5 times 3 for it, which is more than the file has
        {"KTX ASTC 6x6", MakeKTX(20, 12, KTX_ASTC6x6, 0, 128), 128, DDSKTX_FORMAT_ASTC6x6},
    };
    for (const Kind& kind : kinds) {
        CAPTURE(kind.name);
        const Decoded whole = DecodeDDS(kind.file);
        REQUIRE(whole.is_read);
        CHECK(whole.width == 20);
        CHECK(whole.height == 12);
        CHECK(whole.format == kind.format);
        REQUIRE(whole.data == std::vector<u8>(kind.file.end() - kind.data_size, kind.file.end()));
        for (std::size_t size = 0; size < kind.file.size(); size++) {
            CAPTURE(size);
            REQUIRE_FALSE(DecodeDDS(std::span{kind.file}.first(size)).is_read);
        }
    }
}

TEST_CASE("Pack files: a DDS or KTX that lies in its header is refused", "[fusion]") {
    for (const u32 size : {0u, 21u, 4096u, 65536u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu}) {
        CAPTURE(size);
        CHECK_FALSE(DecodeDDS(MakeDDS(size, 12, 0, 0, 960)).is_read);
        CHECK_FALSE(DecodeDDS(MakeDDS(20, size, 0, 0, 960)).is_read);
        CHECK_FALSE(DecodeDDS(MakeDDS(size, size, FourCC("DXT1"), 0, 120)).is_read);
        CHECK_FALSE(DecodeDDS(MakeKTX(size, 12, KTX_RGBA8, 0, 960)).is_read);
        CHECK_FALSE(DecodeDDS(MakeKTX(20, size, KTX_RGBA8, 0, 960)).is_read);
    }
    for (const u32 metadata : {1025u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFC0u, 0xFFFFFFFFu}) {
        CAPTURE(metadata);
        auto file = MakeKTX(20, 12, KTX_RGBA8, 0, 960);
        Put(file, 60, metadata);
        CHECK_FALSE(DecodeDDS(file).is_read);
    }
    // A format that the library has only as a mark between two groups
    CHECK_FALSE(DecodeDDS(MakeKTX(20, 12, 0, 0, 960)).is_read);

    // The picture is there, whatever the header says of smaller ones
    auto no_mips = MakeDDS(20, 12, 0, 0, 960);
    Put(no_mips, 28, 0);
    Put(no_mips, 108, 0x401008);
    CHECK(DecodeDDS(no_mips).is_read);

    std::mt19937 random{1};
    for (u32 i = 0; i < 100000; i++) {
        auto file = i % 2 != 0 ? MakeDDS(20, 12, 0, 98, 240) : MakeKTX(20, 12, KTX_BC7, 24, 240);
        for (u32 change = random() % 3 + 1; change > 0; change--) {
            const u32 value = random() % 2 != 0 ? random() : random() % 64;
            Put(file, random() % 37 * 4, value);
        }
        file.resize(file.size() - random() % 3);
        const Decoded decoded = DecodeDDS(file);
        REQUIRE((!decoded.is_read || (decoded.data.size() <= file.size() && decoded.width > 0)));
    }
}

TEST_CASE("Pack files: a PNG that is cut off or lies is refused", "[fusion]") {
    std::vector<u8> pixels(24 * 16 * 4);
    std::mt19937 random{1};
    for (u8& pixel : pixels) {
        pixel = static_cast<u8>(random() % 8);
    }
    std::vector<u8> file;
    REQUIRE(lodepng::encode(file, pixels, 24, 16) == 0);

    const auto decode = [](std::span<const u8> source) {
        const auto exact = std::make_unique<u8[]>(source.size());
        std::memcpy(exact.get(), source.data(), source.size());
        Decoded decoded;
        decoded.is_read = Frontend::ImageInterface{}.DecodePNG(
            decoded.data, decoded.width, decoded.height, {exact.get(), source.size()});
        return decoded;
    };
    REQUIRE(decode(file).data == pixels);
    for (std::size_t size = 0; size < file.size(); size++) {
        CAPTURE(size);
        const Decoded decoded = decode(std::span{file}.first(size));
        REQUIRE((!decoded.is_read || decoded.data == pixels));
    }
    for (u32 i = 0; i < 20000; i++) {
        auto changed = file;
        for (u32 change = random() % 3 + 1; change > 0; change--) {
            const std::size_t end = random() % 2 != 0 ? 33 : changed.size();
            changed[random() % end] = static_cast<u8>(random());
        }
        // Put the sum right, or the change would be found by that alone
        const u32 sum = lodepng_crc32(&changed[12], 17);
        for (u32 byte = 0; byte < 4; byte++) {
            changed[29 + byte] = static_cast<u8>(sum >> (24 - 8 * byte));
        }
        const Decoded decoded = decode(changed);
        REQUIRE((!decoded.is_read ||
                 decoded.data.size() == std::size_t{decoded.width} * decoded.height * 4));
    }
}

} // Anonymous namespace
