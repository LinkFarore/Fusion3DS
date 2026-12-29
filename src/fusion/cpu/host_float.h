// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <cfenv>
#include "common/common_types.h"

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace Fusion {

/// How this thread's processor calculates with floating point numbers. Games choose how theirs
/// rounds, and whether numbers close to zero become zero. Nothing of our own code may run in the
/// game's mode, so whoever changes it puts it back.
class HostFloat {
public:
#if defined(__x86_64__) || defined(_M_X64)
    static HostFloat Now() {
        return HostFloat(_mm_getcsr());
    }
    void Use() const {
        _mm_setcsr(state);
    }
    /// The same, but as the FPSCR of the game says
    HostFloat Like(u32 fpscr) const {
        // To the nearest, up, down, toward zero
        constexpr u32 Rounding[] = {_MM_ROUND_NEAREST, _MM_ROUND_UP, _MM_ROUND_DOWN,
                                    _MM_ROUND_TOWARD_ZERO};
        constexpr u32 SmallToZero = _MM_FLUSH_ZERO_ON | 0x40; // of results, and of operands
        return HostFloat((state & ~(_MM_ROUND_MASK | SmallToZero)) | Rounding[fpscr >> 22 & 3] |
                         (fpscr & FlushToZero ? SmallToZero : 0));
    }

private:
    explicit HostFloat(u32 state_) : state(state_) {}
    u32 state;
#elif defined(__aarch64__)
    static HostFloat Now() {
        u64 state;
        __asm__ volatile("mrs %0, fpcr" : "=r"(state));
        return HostFloat(state);
    }
    void Use() const {
        __asm__ volatile("msr fpcr, %0" : : "r"(state));
    }
    /// The same, but as the FPSCR of the game says. FPCR has the same bits in the same places.
    HostFloat Like(u32 fpscr) const {
        constexpr u64 Bits = 0x03C0'0000; // default NaN, flush to zero, rounding
        return HostFloat((state & ~Bits) | (fpscr & Bits));
    }

private:
    explicit HostFloat(u64 state_) : state(state_) {}
    u64 state;
#else
    static HostFloat Now() {
        return HostFloat(std::fegetround());
    }
    void Use() const {
        std::fesetround(state);
    }
    HostFloat Like(u32 fpscr) const {
        constexpr int Rounding[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
        return HostFloat(Rounding[fpscr >> 22 & 3]);
    }

private:
    explicit HostFloat(int state_) : state(state_) {}
    int state;
#endif

    static constexpr u32 FlushToZero = 1u << 24;
};

/// Uses a mode for as long as it lives
class HostFloatScope {
public:
    explicit HostFloatScope(u32 fpscr) : before(HostFloat::Now()) {
        before.Like(fpscr).Use();
    }
    ~HostFloatScope() {
        before.Use();
    }
    HostFloatScope(const HostFloatScope&) = delete;
    HostFloatScope& operator=(const HostFloatScope&) = delete;

private:
    HostFloat before;
};

} // namespace Fusion
