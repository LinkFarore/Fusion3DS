// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <string_view>
#include <vector>
#include <boost/crc.hpp>
#include <catch2/catch_test_macros.hpp>
#include "common/common_types.h"
#include "core/file_sys/patch.h"

using FileSys::Patch::ApplyBpsPatch;
using FileSys::Patch::ApplyIpsPatch;
using Loader::ResultStatus;

namespace {

void Add(std::vector<u8>& bytes, std::string_view text) {
    bytes.insert(bytes.end(), text.begin(), text.end());
}

void AddNumber(std::vector<u8>& bytes, u32 number) {
    while (true) {
        const u8 low = number & 0x7F;
        number >>= 7;
        if (number == 0) {
            bytes.push_back(low | 0x80);
            return;
        }
        bytes.push_back(low);
        --number;
    }
}

u32 Checksum(const std::vector<u8>& bytes) {
    boost::crc_32_type result;
    result.process_bytes(bytes.data(), bytes.size());
    return result.checksum();
}

void AddChecksum(std::vector<u8>& bytes, u32 checksum) {
    for (int i = 0; i < 4; ++i) {
        bytes.push_back(static_cast<u8>(checksum >> (8 * i)));
    }
}

/// A patch that takes `kept` bytes of the source and then has the rest of the target in it
std::vector<u8> MakeBps(const std::vector<u8>& source, const std::vector<u8>& target, u32 kept) {
    std::vector<u8> patch;
    Add(patch, "BPS1");
    AddNumber(patch, static_cast<u32>(source.size()));
    AddNumber(patch, static_cast<u32>(target.size()));
    AddNumber(patch, 0);
    AddNumber(patch, (kept - 1) << 2 | 0);
    AddNumber(patch, static_cast<u32>(target.size() - kept - 1) << 2 | 1);
    patch.insert(patch.end(), target.begin() + kept, target.end());
    AddChecksum(patch, Checksum(source));
    AddChecksum(patch, Checksum(target));
    AddChecksum(patch, Checksum(patch));
    return patch;
}

} // namespace

TEST_CASE("An IPS patch changes the code", "[core][file_sys]") {
    std::vector<u8> patch;
    Add(patch, "PATCH");
    patch.insert(patch.end(), {0, 0, 2, 0, 3, 7, 8, 9});     // three bytes
    patch.insert(patch.end(), {0, 0, 10, 0, 0, 0, 6, 0x5A}); // one byte, six times
    std::vector<u8> code(16);
    const std::vector<u8> expected{0, 0, 7,    8,    9,    0,    0,    0,
                                   0, 0, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A, 0x5A};

    SECTION("with its end") {
        Add(patch, "EOF");
        REQUIRE(ApplyIpsPatch(patch, code) == ResultStatus::Success);
        REQUIRE(code == expected);
    }
    SECTION("with a size behind its end") {
        Add(patch, "EOF");
        patch.insert(patch.end(), {0, 0, 16});
        REQUIRE(ApplyIpsPatch(patch, code) == ResultStatus::Success);
        REQUIRE(code == expected);
    }
    SECTION("without the letters at its end") {
        REQUIRE(ApplyIpsPatch(patch, code) == ResultStatus::Success);
        REQUIRE(code == expected);
    }
    SECTION("but not behind the end of the memory") {
        code.resize(15);
        REQUIRE(ApplyIpsPatch(patch, code) == ResultStatus::ErrorPatches);
    }
}

TEST_CASE("An IPS patch that was cut off is refused", "[core][file_sys]") {
    std::vector<u8> patch;
    Add(patch, "PATCH");
    patch.insert(patch.end(), {0, 0, 2, 0, 3, 7, 8, 9});
    const std::size_t first = patch.size();
    patch.insert(patch.end(), {0, 0, 10, 0, 0, 0, 6, 0x5A});
    const std::size_t second = patch.size();
    for (std::size_t size = 0; size <= second; ++size) {
        CAPTURE(size);
        // A copy, so that a memory checker sees what is read behind its end
        const std::vector<u8> cut(patch.begin(), patch.begin() + size);
        std::vector<u8> code(16);
        const bool is_whole = size == 5 || size == first || size == second;
        REQUIRE((ApplyIpsPatch(cut, code) == ResultStatus::Success) == is_whole);
    }
}

TEST_CASE("A BPS patch may make the code longer", "[core][file_sys]") {
    const std::vector<u8> source{1, 2, 3, 4, 5, 6, 7, 8};
    const std::vector<u8> target{1, 2, 3, 4, 15, 16, 17, 18, 19, 20};
    const std::vector<u8> patch = MakeBps(source, target, 4);

    // The code comes with the game's empty memory behind it, and that has to stay
    std::vector<u8> code = source;
    code.resize(32);
    REQUIRE(ApplyBpsPatch(patch, code) == ResultStatus::Success);
    std::vector<u8> expected = target;
    expected.resize(32);
    REQUIRE(code == expected);

    // Without any there, it grows
    code = source;
    REQUIRE(ApplyBpsPatch(patch, code) == ResultStatus::Success);
    REQUIRE(code == target);

    // Another version of the game
    code.assign(32, 9);
    REQUIRE(ApplyBpsPatch(patch, code) == ResultStatus::ErrorPatchesInvalidTitle);
}

TEST_CASE("A damaged BPS patch is refused", "[core][file_sys]") {
    const std::vector<u8> source{1, 2, 3, 4, 5, 6, 7, 8};
    const std::vector<u8> target{1, 2, 3, 4, 15, 16, 17, 18, 19, 20};
    const std::vector<u8> patch = MakeBps(source, target, 4);
    for (std::size_t size = 0; size < patch.size(); ++size) {
        CAPTURE(size);
        const std::vector<u8> cut(patch.begin(), patch.begin() + size);
        std::vector<u8> code = source;
        REQUIRE(ApplyBpsPatch(cut, code) != ResultStatus::Success);
    }

    const auto make = [&source](u32 target_size, const std::vector<u8>& commands) {
        std::vector<u8> bytes;
        Add(bytes, "BPS1");
        AddNumber(bytes, static_cast<u32>(source.size()));
        AddNumber(bytes, target_size);
        AddNumber(bytes, 0);
        bytes.insert(bytes.end(), commands.begin(), commands.end());
        AddChecksum(bytes, Checksum(source));
        AddChecksum(bytes, 0);
        AddChecksum(bytes, 0);
        return bytes;
    };
    std::vector<u8> code = source;
    // Asks for nearly 4 GiB
    REQUIRE(ApplyBpsPatch(make(0xFFFFFFF0, {}), code) == ResultStatus::ErrorPatches);
    // Copies from four bytes before the beginning of what it has made
    std::vector<u8> commands;
    AddNumber(commands, (8 - 1) << 2 | 3);
    AddNumber(commands, 4 << 1 | 1);
    REQUIRE(ApplyBpsPatch(make(8, commands), code) == ResultStatus::ErrorPatches);
}
