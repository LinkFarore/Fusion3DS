// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The binary interface of recompiled code, version 8.
//
// This mirrors recomp.h from 3dsrecomp (https://github.com/fearkov/3dsrecomp),
// Copyright (c) 2026 fearkov, MIT License. The layout must match it exactly.

#pragma once

#include <cstddef>
#include <cstdint>

namespace Fusion::Recomp {

constexpr uint32_t AbiVersion = 8;

/// What the recompiler's code does by now (recomp_abi::GENERATION). Older code still runs, and
/// recompiling the game again brings what was added.
constexpr uint32_t Generation = 7;
constexpr uint32_t TrailLength = 64;
/// Marks an entry that runs handwritten code, which has no guest code to check.
constexpr uint32_t NoOrigin = 0xFFFFFFFF;
/// What a stale function compares its entry address with; no code starts there.
constexpr uint32_t NoStart = 0xFFFFFFFF;

struct Context;
/// Runs guest code from Context::r[15].
using Code = uint32_t (*)(Context*);

struct Host {
    uint8_t (*read8)(Context*, uint32_t);
    uint16_t (*read16)(Context*, uint32_t);
    uint32_t (*read32)(Context*, uint32_t);
    void (*write8)(Context*, uint32_t, uint8_t);
    void (*write16)(Context*, uint32_t, uint16_t);
    void (*write32)(Context*, uint32_t, uint32_t);
    void (*interpret)(Context*, uint32_t address, uint32_t opcode);
    Code (*lookup)(Context*, uint32_t address);
    void (*svc)(Context*, uint32_t number);
};

enum Exit : uint32_t {
    ExitNone,
    ExitSvc,
    ExitBudget,
    ExitUnwind,
};

struct Context {
    uint32_t r[16];
    uint8_t n, z, c, v, q, thumb, ge;
    uint8_t exclusive;
    int32_t budget;
    uint32_t exit;
    uint32_t svc;
    uint32_t depth;
    uint32_t exclusive_address;
    uint32_t tls;
    uint8_t* const* read_pages;
    uint8_t* const* write_pages;
    uint32_t* vfp;
    uint32_t* fpscr;
    const Host* host;
    void* user;
    uintptr_t stack_limit;
    uint64_t tick_end;
    uint64_t tick_last;
    int32_t tick_floor;
    int32_t tick_cost;
    uint32_t tick_at;
    uint32_t ticks;
    uint32_t wait_at;
    uint32_t release_at;
    uint32_t held;
    uint32_t holding;
    int32_t held_floor;
    uint32_t done;
    uint32_t trail[TrailLength];
};

struct Entry {
    uint32_t address; ///< Bit 0 is set for Thumb code
    Code code;
};

struct Module {
    const char* name;
    uint32_t* base;
    uint32_t size;
    uint32_t count;
    const Entry* entries;
};

struct Piece {
    uint32_t start;
    uint32_t end;
    uint64_t hash;
};

struct PieceRun {
    uint32_t first;
    uint32_t end;
};

struct Origin {
    uint32_t first;
    uint32_t count;
    uint32_t start;
};

struct Origins {
    uint32_t count;
    uint32_t piece_count;
    const Piece* pieces;
    const Origin* functions;
    const PieceRun* runs;
    const uint32_t* owners;
    uint8_t* stale;
    uint32_t* starts;
};

static_assert(sizeof(void*) != 8 || offsetof(Context, read_pages) == 96);
static_assert(sizeof(void*) != 8 || offsetof(Context, tick_end) == 152);
static_assert(sizeof(void*) != 8 || sizeof(Context) == 464);

} // namespace Fusion::Recomp
