// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cstring>
#include <optional>
#include <string>
#include <vector>
#include <boost/crc.hpp>
#include <catch2/catch_test_macros.hpp>
#include "common/file_util.h"
#include "common/swap.h"
#include "core/frontend/applets/mii_selector.h"
#include "core/hle/applets/mii_selector.h"
#include "core/hle/mii.h"
#include "core/hle/service/cfg/cfg.h"
#include "fusion/mii/mii_file.h"
#include "tests/core/test_console.h"

using namespace Fusion::MiiFile;

namespace {

constexpr std::size_t Checksum = 0xC81E;
constexpr std::size_t EndOfSlots = 0x23F8;

/// Every byte behind the slots has a value, so that a change is seen.
std::vector<u8> EmptyFile() {
    std::vector<u8> file(FileSize);
    std::memcpy(file.data(), "CFOG\0\1\0\0", 8);
    for (std::size_t i = EndOfSlots; i < file.size(); ++i) {
        file[i] = static_cast<u8>(i * 7);
    }
    return file;
}

/// As the console does it, and not with the code that is tested
void FixChecksum(std::vector<u8>& file) {
    const u16_be sum = boost::crc<16, 0x1021, 0, 0, false, false>(file.data(), Checksum);
    std::memcpy(&file[Checksum], &sum, sizeof(sum));
}

Mii::MiiData MakeMii(u32 id, u8 mac, u8 place) {
    Mii::MiiData mii = HLE::Applets::MiiSelector::GetStandardMiiResult().selected_mii_data;
    mii.mii_id = id;
    mii.mac = {1, 2, 3, 4, 5, mac};
    mii.mii_pos.raw = place;
    mii.mii_name = {u'M', u'i', static_cast<char16_t>(u'A' + id % 26)};
    return mii;
}

void Put(std::vector<u8>& file, std::size_t slot, const Mii::MiiData& mii) {
    std::memcpy(&file[FirstSlot + slot * MiiSize], &mii, sizeof(mii));
}

Mii::MiiData Get(const std::vector<u8>& file, std::size_t slot) {
    Mii::MiiData mii;
    std::memcpy(&mii, &file[FirstSlot + slot * MiiSize], sizeof(mii));
    return mii;
}

bool AreSame(const Mii::MiiData& a, const Mii::MiiData& b) {
    return std::memcmp(&a, &b, sizeof(a)) == 0;
}

} // Anonymous namespace

TEST_CASE("Miis: theirs go to free places, and ours stay", "[fusion][mii]") {
    auto ours = EmptyFile();
    ours[4] = 9; // Nobody knows for sure what it is for, so it stays
    Put(ours, 0, MakeMii(1, 1, 0x00));
    Put(ours, 2, MakeMii(2, 1, 0x10));
    FixChecksum(ours);
    REQUIRE(IsWhole(ours));
    REQUIRE(HasMiis(ours));

    auto theirs = EmptyFile();
    Put(theirs, 0, MakeMii(3, 1, 0x00)); // Our first one stands on this place
    Put(theirs, 1, MakeMii(2, 1, 0x30)); // The same as ours, on another place
    Put(theirs, 5, MakeMii(2, 2, 0x40)); // Another one: it is from another console
    FixChecksum(theirs);

    const auto merged = Merge(ours, theirs);
    CHECK(merged.added == 2);
    CHECK(merged.left_out == 0);
    CHECK(IsWhole(merged.file));
    CHECK(AreSame(Get(merged.file, 0), Get(ours, 0)));
    CHECK(AreSame(Get(merged.file, 1), MakeMii(3, 1, 0x20)));
    CHECK(AreSame(Get(merged.file, 2), Get(ours, 2)));
    CHECK(AreSame(Get(merged.file, 3), MakeMii(2, 2, 0x40)));
    for (std::size_t i = 4; i < NumSlots; ++i) {
        CHECK(Get(merged.file, i).mii_id == 0u);
    }
    // Nothing else changes but the checksum
    auto rest = merged.file;
    std::copy(ours.begin(), ours.begin() + EndOfSlots, rest.begin() + 0);
    std::copy_n(&ours[Checksum], 2, &rest[Checksum]);
    CHECK((rest == ours));
    CHECK(std::equal(ours.begin(), ours.begin() + FirstSlot, merged.file.begin()));

    // A second time, there is nothing left to do.
    const auto again = Merge(merged.file, theirs);
    CHECK(again.added == 0);
    CHECK((again.file == merged.file));
}

TEST_CASE("Miis: a console has room for 100, and one place is the player's own", "[fusion][mii]") {
    auto ours = EmptyFile();
    Put(ours, 7, MakeMii(1, 1, 0x00)); // The first place is free
    FixChecksum(ours);
    auto theirs = EmptyFile();
    for (u32 i = 0; i < NumSlots; ++i) {
        Put(theirs, i, MakeMii(1000 + i, 2, static_cast<u8>(i / 10 | (i % 10) << 4)));
    }
    FixChecksum(theirs);
    const auto merged = Merge(ours, theirs);
    CHECK(merged.added == 98);
    CHECK(merged.left_out == 2);
    CHECK(IsWhole(merged.file));
    CHECK(Get(merged.file, 0).mii_id == 0u);
    CHECK(Get(merged.file, 7).mii_id == 1u);
    std::vector<u8> places;
    for (std::size_t i = 1; i < NumSlots; ++i) {
        const auto mii = Get(merged.file, i);
        places.push_back(mii.mii_pos.raw);
        CHECK(mii.mii_pos.page_index < 10);
        CHECK(mii.mii_pos.slot_index < 10);
    }
    std::ranges::sort(places);
    CHECK(std::ranges::adjacent_find(places) == places.end());
}

TEST_CASE("Miis: a damaged file is no Mii file", "[fusion][mii]") {
    auto file = EmptyFile();
    Put(file, 0, MakeMii(1, 1, 0));
    CHECK_FALSE(IsWhole(file));
    FixChecksum(file);
    CHECK(IsWhole(file));
    file[100] ^= 1;
    CHECK_FALSE(IsWhole(file));
    file[100] ^= 1;
    file[0] = 'X';
    FixChecksum(file);
    CHECK_FALSE(IsWhole(file));
    CHECK_FALSE(IsWhole({}));
    CHECK_FALSE(IsWhole(std::vector<u8>(100)));
}

TEST_CASE("Miis: the one that the emulator makes belongs to this console", "[fusion][mii]") {
    const Tests::Console console;
    const std::string path = FileUtil::GetUserPath(FileUtil::UserPath::NANDDir) +
                             "data/00000000000000000000000000000000/extdata/00048000/F000000B/user/"
                             "CFL_DB.dat";
    std::vector<u8> file(FileUtil::GetSize(path));
    FileUtil::IOFile{path, "rb"}.ReadBytes(file.data(), file.size());
    REQUIRE(IsWhole(file));

    const auto mii = Get(file, 0);
    CHECK(mii.mii_id == 0x98391EE4u);
    CHECK(mii.mii_options.allow_copying == 1);
    const auto config = Service::CFG::GetModule(console.system);
    CHECK(Service::CFG::MacToString(mii.mac) == config->GetMacAddress());
    u64 id = 0;
    REQUIRE(config->GetTransferableId(0, id).IsSuccess());
    CHECK(id != 0);
    CHECK(std::memcmp(&mii.system_id, &id, sizeof(id)) == 0);
    CHECK(config->GetConsoleUniqueId() != 0);

    // It does not hold up the Miis of another emulator, and does not come over itself.
    CHECK_FALSE(HasMiis(file));
    auto theirs = EmptyFile();
    Put(theirs, 0, MakeMii(3, 1, 0));
    FixChecksum(theirs);
    CHECK((Merge(file, theirs).file == theirs));
    Put(theirs, 1, mii);
    FixChecksum(theirs);
    auto ours = EmptyFile();
    Put(ours, 0, MakeMii(4, 1, 0));
    FixChecksum(ours);
    CHECK(Merge(ours, theirs).added == 1);

    // One that somebody has changed is theirs. The older one of 0.2.0 counts as made, too.
    auto changed = mii;
    changed.hair_style = 3;
    Put(file, 0, changed);
    CHECK(HasMiis(file));
    auto older = mii;
    older.mii_options.raw = 0;
    older.system_id = 0xD285B6B300C8850A;
    older.mac = {0x40, 0xF4, 0x07, 0xB7, 0x37, 0x10};
    Put(file, 0, older);
    CHECK_FALSE(HasMiis(file));
}

TEST_CASE("Miis: games may copy the Standard Mii", "[fusion][mii]") {
    const Mii::MiiData mii = HLE::Applets::MiiSelector::GetStandardMiiResult().selected_mii_data;
    CHECK(mii.mii_options.allow_copying == 1);
    u8 options;
    std::memcpy(&options, reinterpret_cast<const u8*>(&mii) + 1, 1);
    CHECK(options == 1);
}

TEST_CASE("Miis: which one the selector shows first", "[fusion][mii]") {
    using Frontend::GetFirstChoice;
    // The Standard Mii stands before the others
    CHECK(GetFirstChoice(0, 3) == 1);
    CHECK(GetFirstChoice(2, 3) == 3);
    for (const u32 none : {3u, 100u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu}) {
        CHECK(GetFirstChoice(none, 3) == 1);
        CHECK(GetFirstChoice(none, 0) == 0);
    }
    CHECK(GetFirstChoice(0, 0) == 0);
}
