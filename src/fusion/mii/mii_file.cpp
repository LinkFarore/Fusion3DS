// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include "fusion/mii/mii_file.h"

namespace Fusion::MiiFile {

namespace {

/// Of the part with the slots and the list behind them. Stored with its high byte first.
constexpr std::size_t Checksum = 0xC81E;

// Within a Mii
constexpr std::size_t Options = 0x1;
constexpr std::size_t Place = 0x2; ///< In the Mii Maker: the page and, in the high half, the place
constexpr std::size_t SystemId = 0x4, SystemIdSize = 8;
constexpr std::size_t MiiId = 0xC, MiiIdSize = 4;
constexpr std::size_t Mac = 0x10, MacSize = 6;
constexpr std::size_t NumPages = 10;

using Mii = std::array<u8, MiiSize>;

/// What the emulator puts into a new file, see AddMiiIfNone in ptm.cpp. Its console and whether it
/// may be copied can differ.
constexpr Mii Made{
    0x03, 0x01, 0x10, 0x30, 0,    0,    0,    0,    0,    0,    0,    0,    0x98, 0x39, 0x1E, 0xE4,
    0,    0,    0,    0,    0,    0,    0,    0,    0xA6, 0x00, 'F',  0,    'u',  0,    's',  0,
    'i',  0,    'o',  0,    'n',  0,    0,    0,    0,    0,    0,    0,    0,    0,    0x40, 0x40,
    0x00, 0x00, 0x21, 0x01, 0x02, 0x68, 0x44, 0x18, 0x26, 0x34, 0x46, 0x14, 0x81, 0x12, 0x17, 0x68,
    0x0D, 0x00, 0x00, 0x29, 0x00, 0x52, 0x48, 0x50, 'F',  0,    'u',  0,    's',  0,    'i',  0,
    'o',  0,    'n',  0,    0,    0,    0,    0,    0,    0,    0,    0,
};

/// CRC-16 with the polynomial 0x1021
u16 SumUp(std::span<const u8> data) {
    u16 sum = 0;
    for (const u8 byte : data) {
        sum = static_cast<u16>(sum ^ (byte << 8));
        for (int bit = 0; bit < 8; ++bit) {
            sum = static_cast<u16>((sum & 0x8000) != 0 ? (sum << 1) ^ 0x1021 : sum << 1);
        }
    }
    return sum;
}

std::array<Mii, NumSlots> ReadSlots(std::span<const u8> file) {
    std::array<Mii, NumSlots> slots;
    std::memcpy(slots.data(), &file[FirstSlot], sizeof(slots));
    return slots;
}

bool HasMii(const Mii& slot) {
    return std::any_of(&slot[MiiId], &slot[MiiId] + MiiIdSize, [](u8 byte) { return byte != 0; });
}

bool IsMade(Mii mii) {
    mii[Options] = Made[Options];
    std::copy_n(&Made[SystemId], SystemIdSize, &mii[SystemId]);
    std::copy_n(&Made[Mac], MacSize, &mii[Mac]);
    return mii == Made;
}

/// Games tell Miis apart by these
bool IsSame(const Mii& a, const Mii& b) {
    return std::equal(&a[MiiId], &a[MiiId] + MiiIdSize, &b[MiiId]) &&
           std::equal(&a[Mac], &a[Mac] + MacSize, &b[Mac]);
}

/// Two Miis cannot stand on one place in the Mii Maker.
std::optional<u8> FindPlace(const std::array<Mii, NumSlots>& slots, u8 wanted) {
    const auto is_free = [&slots](u8 place) {
        return std::ranges::none_of(
            slots, [place](const Mii& mii) { return HasMii(mii) && mii[Place] == place; });
    };
    if (is_free(wanted)) {
        return wanted;
    }
    for (std::size_t i = 0; i < NumSlots; ++i) {
        const u8 place = static_cast<u8>(i / NumPages | (i % NumPages) << 4);
        if (is_free(place)) {
            return place;
        }
    }
    return std::nullopt;
}

} // Anonymous namespace

bool IsWhole(std::span<const u8> file) {
    return file.size() == FileSize && std::memcmp(file.data(), "CFOG", 4) == 0 &&
           SumUp(file.first(Checksum)) == (file[Checksum] << 8 | file[Checksum + 1]);
}

bool HasMiis(std::span<const u8> file) {
    return std::ranges::any_of(ReadSlots(file),
                               [](const Mii& mii) { return HasMii(mii) && !IsMade(mii); });
}

Merged Merge(std::span<const u8> ours, std::span<const u8> theirs) {
    Merged merged;
    const auto others = ReadSlots(theirs);
    if (!HasMiis(ours)) {
        merged.file.assign(theirs.begin(), theirs.end());
        merged.added = static_cast<std::size_t>(std::ranges::count_if(others, HasMii));
        return merged;
    }

    merged.file.assign(ours.begin(), ours.end());
    auto slots = ReadSlots(ours);
    // The first slot is that of the player's own Mii. Nobody else gets it.
    std::size_t next = 1;
    for (Mii mii : others) {
        if (!HasMii(mii) || IsMade(mii) || std::ranges::any_of(slots, [&mii](const Mii& slot) {
                return HasMii(slot) && IsSame(slot, mii);
            })) {
            continue;
        }
        while (next < NumSlots && HasMii(slots[next])) {
            ++next;
        }
        if (next == NumSlots) {
            ++merged.left_out;
            continue;
        }
        mii[Place] = FindPlace(slots, mii[Place]).value_or(mii[Place]);
        slots[next] = mii;
        ++merged.added;
    }
    std::memcpy(&merged.file[FirstSlot], slots.data(), sizeof(slots));
    const u16 sum = SumUp(std::span{merged.file}.first(Checksum));
    merged.file[Checksum] = static_cast<u8>(sum >> 8);
    merged.file[Checksum + 1] = static_cast<u8>(sum);
    return merged;
}

} // namespace Fusion::MiiFile
