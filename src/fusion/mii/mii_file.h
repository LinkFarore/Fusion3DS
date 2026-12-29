// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <cstddef>
#include <span>
#include <vector>
#include "common/common_types.h"

/// CFL_DB.dat, where a console keeps its Miis: in the shared extra data F000000B. Games write to
/// it, too, so it may only be changed while none runs.
namespace Fusion::MiiFile {

constexpr std::size_t FileSize = 0x4BD20;
constexpr std::size_t NumSlots = 100;
constexpr std::size_t FirstSlot = 0x8;
constexpr std::size_t MiiSize = 0x5C;

/// Whether it has the right size, mark and checksum
bool IsWhole(std::span<const u8> file);

/// Whether somebody has made a Mii there. The one that the emulator makes so that games go on does
/// not count.
bool HasMiis(std::span<const u8> file);

struct Merged {
    std::vector<u8> file;
    std::size_t added = 0;
    /// They found no room
    std::size_t left_out = 0;
};

/// Our file with their Miis. If nobody has made one here, that is their whole file. Otherwise
/// theirs go to free slots, and all of ours stay where they are. A Mii that we have already does
/// not come twice.
Merged Merge(std::span<const u8> ours, std::span<const u8> theirs);

} // namespace Fusion::MiiFile
