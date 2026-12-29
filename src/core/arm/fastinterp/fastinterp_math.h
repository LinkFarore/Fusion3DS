// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>
#include "common/common_types.h"
#include "core/arm/fastinterp/fastinterp_types.h"
#include "fusion/cpu/host_float.h"

// Fusion3DS: what the fast interpreter shares with nobody else: the instructions games rarely use,
// and floating point as an ARM11 calculates it. src/tests/core/arm/fastinterp.cpp compares both
// with the JIT.

namespace Core::FastInterp {

// ----------------------------------------------------------------------------
// Floating point
// ----------------------------------------------------------------------------
// The host adds, multiplies and rounds like the ARM11. What it does not share is what happens to
// numbers too small for the normal form, which become zero in the mode games choose, the one NaN
// that this mode knows, and conversions of numbers that do not fit into an integer.

constexpr u32 FpscrFlushToZero = 1u << 24;
constexpr u32 FpscrDefaultNan = 1u << 25;
constexpr u32 FpscrRounding = 3u << 22;
/// Rounding other than to the nearest, or instructions that work on several registers in a row
constexpr u32 FpscrUnusual = FpscrRounding | 7u << 16;

// An instruction of the interpreter takes a few nanoseconds, so a call would be felt.
#define FASTINTERP_INLINE [[gnu::always_inline]]

enum class VfpOp { Mla, Mls, Nmls, Nmla, Mul, Nmul, Add, Sub, Div, Mov, Abs, Neg, Sqrt };

template <typename F>
struct Vfp {
    static constexpr bool Double = std::is_same_v<F, double>;
    using Bits = std::conditional_t<Double, u64, u32>;
    static constexpr Bits Sign = Bits{1} << (sizeof(Bits) * 8 - 1);
    static constexpr Bits Exponent = Double ? Bits(0x7FF0'0000'0000'0000ull) : Bits(0x7F80'0000u);
    static constexpr Bits QuietBit = Double ? Bits(0x0008'0000'0000'0000ull) : Bits(0x0040'0000u);
    static constexpr Bits DefaultNan = Exponent | QuietBit;

    FASTINTERP_INLINE static bool IsNan(Bits bits) {
        return (bits & ~Sign) > Exponent;
    }

    FASTINTERP_INLINE static Bits Flush(Bits bits, u32 fpscr) {
        return (bits & Exponent) == 0 && (fpscr & FpscrFlushToZero) ? bits & Sign : bits;
    }

    FASTINTERP_INLINE static F In(Bits bits, u32 fpscr) {
        return std::bit_cast<F>(Flush(bits, fpscr));
    }

    /// The NaN an instruction with these operands ends with. The first signaling one goes on, or
    /// else the first quiet one.
    static Bits NanOf(Bits a, Bits b, u32 fpscr) {
        if (!(fpscr & FpscrDefaultNan)) {
            for (const Bits bits : {a, b}) {
                if (IsNan(bits) && !(bits & QuietBit)) {
                    return bits | QuietBit;
                }
            }
            for (const Bits bits : {a, b}) {
                if (IsNan(bits)) {
                    return bits;
                }
            }
        }
        return DefaultNan;
    }

    FASTINTERP_INLINE static Bits Out(F value, Bits a, Bits b, u32 fpscr) {
        if (value != value) [[unlikely]] {
            return NanOf(a, b, fpscr);
        }
        return Flush(std::bit_cast<Bits>(value), fpscr);
    }

    template <VfpOp Op>
    FASTINTERP_INLINE static F Calculate(F a, F b) {
        if constexpr (Op == VfpOp::Add) {
            return a + b;
        } else if constexpr (Op == VfpOp::Sub) {
            return a - b;
        } else if constexpr (Op == VfpOp::Mul) {
            return a * b;
        } else if constexpr (Op == VfpOp::Div) {
            return a / b;
        } else {
            static_assert(Op == VfpOp::Sqrt);
            return std::sqrt(a);
        }
    }

    /// With zero, infinity, NaN and numbers close to zero
    template <VfpOp Op>
    [[gnu::noinline]] static Bits RunAny(Bits a, Bits b, u32 fpscr) {
        const F value = Calculate<Op>(In(a, fpscr), In(b, fpscr));
        if (std::abs(value) == std::numeric_limits<F>::min() && (fpscr & FpscrFlushToZero)) {
            // The smallest number that does not become zero. Unless it was rounded up to that,
            // which only the host can tell.
            const volatile F x = std::bit_cast<F>(a);
            const volatile F y = std::bit_cast<F>(b);
            const Fusion::HostFloatScope mode(fpscr);
            const volatile F result = Calculate<Op>(x, y);
            return std::bit_cast<Bits>(static_cast<F>(result));
        }
        return Out(value, a, b, fpscr);
    }

    template <VfpOp Op>
    FASTINTERP_INLINE static Bits Run(Bits a, Bits b, u32 fpscr) {
        const Bits result =
            std::bit_cast<Bits>(Calculate<Op>(std::bit_cast<F>(a), std::bit_cast<F>(b)));
        const auto is_ordinary = [](Bits bits) {
            return (bits & Exponent) != 0 && (bits & Exponent) != Exponent;
        };
        if (is_ordinary(a) && is_ordinary(b) && is_ordinary(result) &&
            (result & ~Sign) != (Exponent & ~(Exponent << 1))) [[likely]] {
            return result;
        }
        return RunAny<Op>(a, b, fpscr);
    }

    /// The products of the first four are rounded before they are added.
    FASTINTERP_INLINE static Bits Apply(VfpOp op, Bits d, Bits n, Bits m, u32 fpscr) {
        switch (op) {
        case VfpOp::Mla:
            return Run<VfpOp::Add>(d, Run<VfpOp::Mul>(n, m, fpscr), fpscr);
        case VfpOp::Mls:
            return Run<VfpOp::Add>(d, Run<VfpOp::Mul>(n, m, fpscr) ^ Sign, fpscr);
        case VfpOp::Nmls:
            return Run<VfpOp::Add>(d ^ Sign, Run<VfpOp::Mul>(n, m, fpscr), fpscr);
        case VfpOp::Nmla:
            return Run<VfpOp::Add>(d ^ Sign, Run<VfpOp::Mul>(n, m, fpscr) ^ Sign, fpscr);
        case VfpOp::Mul:
            return Run<VfpOp::Mul>(n, m, fpscr);
        case VfpOp::Nmul:
            return Run<VfpOp::Mul>(n, m, fpscr) ^ Sign;
        case VfpOp::Add:
            return Run<VfpOp::Add>(n, m, fpscr);
        case VfpOp::Sub:
            return Run<VfpOp::Sub>(n, m, fpscr);
        case VfpOp::Div:
            return Run<VfpOp::Div>(n, m, fpscr);
        case VfpOp::Mov:
            return m;
        case VfpOp::Abs:
            return m & ~Sign;
        case VfpOp::Neg:
            return m ^ Sign;
        case VfpOp::Sqrt:
            return Run<VfpOp::Sqrt>(m, m, fpscr);
        }
        return 0;
    }

    /// The flags N, Z, C and V of a comparison, where FPSCR has them
    FASTINTERP_INLINE static u32 Compare(Bits a, Bits b, u32 fpscr) {
        const F x = In(a, fpscr);
        const F y = In(b, fpscr);
        return x == y ? 0x6000'0000 : x < y ? 0x8000'0000 : x > y ? 0x2000'0000 : 0x3000'0000;
    }

    FASTINTERP_INLINE static Bits Get(const InterpreterState& state, u32 index) {
        Bits bits;
        std::memcpy(&bits, &state.vfp_regs[index * (sizeof(Bits) / 4)], sizeof(Bits));
        return bits;
    }

    FASTINTERP_INLINE static void Set(InterpreterState& state, u32 index, Bits bits) {
        std::memcpy(&state.vfp_regs[index * (sizeof(Bits) / 4)], &bits, sizeof(Bits));
    }
};

/// A number that does not fit becomes the nearest one that does, and NaN becomes 0.
template <typename Int, typename F>
u32 SaturateToInt(F value) {
    using Limits = std::numeric_limits<Int>;
    if (value != value) {
        return 0;
    }
    const double wide = static_cast<double>(value);
    if (wide <= static_cast<double>(Limits::min())) {
        return static_cast<u32>(Limits::min());
    }
    if (wide >= static_cast<double>(Limits::max())) {
        return static_cast<u32>(Limits::max());
    }
    return static_cast<u32>(static_cast<Int>(value));
}

/// An instruction while FPSCR asks for unusual rounding or for several registers in a row
template <typename F>
void RunUnusualVfp(InterpreterState& state, VfpOp op, u32 d, u32 n, u32 m);

/// Rounds as FPSCR says, for the conversions to integers that do not cut off
float RoundVfp(float value, u32 fpscr);
double RoundVfp(double value, u32 fpscr);

/// Conversions to single precision have to round.
u32 IntToSingle(u32 bits, bool is_signed, u32 fpscr);
u32 DoubleToSingle(u64 bits, u32 fpscr);
u64 SingleToDouble(u32 bits, u32 fpscr);

// ----------------------------------------------------------------------------
// Rare instructions that work on registers alone
// ----------------------------------------------------------------------------

/// Whether RunRare knows this ARM instruction. Its condition does not matter.
bool IsRare(u32 instruction);
void RunRare(InterpreterState& state, u32 instruction);

} // namespace Core::FastInterp
