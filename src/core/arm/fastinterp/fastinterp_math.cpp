// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cfenv>
#ifdef __SSE2__
#include <xmmintrin.h>
#endif
#include "core/arm/fastinterp/fastinterp_math.h"

namespace Core::FastInterp {

namespace {

/// Rounds as FPSCR says for as long as it lives
class HostRounding {
public:
    explicit HostRounding(u32 fpscr) {
        const u32 mode = (fpscr & FpscrRounding) >> 22;
#ifdef __SSE2__ // fesetround would also change the x87, which takes several times as long
        constexpr u32 Modes[] = {_MM_ROUND_NEAREST, _MM_ROUND_UP, _MM_ROUND_DOWN,
                                 _MM_ROUND_TOWARD_ZERO};
        before = _mm_getcsr();
        _mm_setcsr((before & ~_MM_ROUND_MASK) | Modes[mode]);
#else
        constexpr int Modes[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
        before = std::fegetround();
        std::fesetround(Modes[mode]);
#endif
    }
    ~HostRounding() {
#ifdef __SSE2__
        _mm_setcsr(before);
#else
        std::fesetround(before);
#endif
    }

private:
#ifdef __SSE2__
    u32 before;
#else
    int before;
#endif
};

/// Keeps the compiler from moving a calculation to where the host rounds differently
template <typename T>
T Pinned(T value) {
    volatile T pinned = value;
    return pinned;
}

} // namespace

template <typename F>
void RunUnusualVfp(InterpreterState& state, VfpOp op, u32 d, u32 n, u32 m) {
    using V = Vfp<F>;
    const u32 fpscr = state.fpscr;
    const HostRounding rounding(fpscr);
    // The registers are in banks of eight singles or four doubles. A result in the first bank means
    // one number, and an operand there is the same for all numbers.
    constexpr u32 Bank = V::Double ? 4 : 8;
    const u32 length = d % (Bank * 4) < Bank ? 1 : (fpscr >> 16 & 7) + 1;
    const u32 stride = (fpscr >> 20 & 3) == 3 ? 2 : 1;
    const auto next = [stride](u32 index) {
        return (index & ~(Bank - 1)) | ((index + stride) & (Bank - 1));
    };
    const bool same_m = m % (Bank * 4) < Bank;
    for (u32 i = 0; i < length; i++) {
        const auto result = V::Apply(op, Pinned(V::Get(state, d)), Pinned(V::Get(state, n)),
                                     Pinned(V::Get(state, m)), fpscr);
        V::Set(state, d, Pinned(result));
        d = next(d);
        n = next(n);
        m = same_m ? m : next(m);
    }
}

template void RunUnusualVfp<float>(InterpreterState&, VfpOp, u32, u32, u32);
template void RunUnusualVfp<double>(InterpreterState&, VfpOp, u32, u32, u32);

float RoundVfp(float value, u32 fpscr) {
    const HostRounding rounding(fpscr);
    return Pinned(std::nearbyint(Pinned(value)));
}

double RoundVfp(double value, u32 fpscr) {
    const HostRounding rounding(fpscr);
    return Pinned(std::nearbyint(Pinned(value)));
}

u32 IntToSingle(u32 bits, bool is_signed, u32 fpscr) {
    const HostRounding rounding(fpscr);
    const u32 value = Pinned(bits);
    const float result =
        is_signed ? static_cast<float>(static_cast<s32>(value)) : static_cast<float>(value);
    return std::bit_cast<u32>(Pinned(result));
}

// A NaN keeps its sign and its upper bits.
u32 DoubleToSingle(u64 bits, u32 fpscr) {
    using From = Vfp<double>;
    using To = Vfp<float>;
    if (From::IsNan(bits)) {
        return fpscr & FpscrDefaultNan ? To::DefaultNan
                                       : static_cast<u32>(bits >> 32 & To::Sign) | To::DefaultNan |
                                             static_cast<u32>(bits >> 29 & 0x3F'FFFF);
    }
    const HostRounding rounding(fpscr);
    const float result = static_cast<float>(Pinned(From::In(bits, fpscr)));
    return To::Flush(std::bit_cast<u32>(Pinned(result)), fpscr);
}

u64 SingleToDouble(u32 bits, u32 fpscr) {
    using From = Vfp<float>;
    using To = Vfp<double>;
    if (From::IsNan(bits)) {
        return fpscr & FpscrDefaultNan
                   ? To::DefaultNan
                   : u64{bits & From::Sign} << 32 | To::DefaultNan | u64{bits & 0x3F'FFFF} << 29;
    }
    return std::bit_cast<u64>(static_cast<double>(From::In(bits, fpscr)));
}

bool IsRare(u32 instruction) {
    const auto is = [instruction](u32 mask, u32 bits) { return (instruction & mask) == bits; };
    const u32 parallel = instruction >> 20 & 7;
    return is(0x0FF000F0, 0x00400090) || // UMAAL
           is(0x0FF00090, 0x07000010) || // SMLAD, SMLSD, SMUAD, SMUSD
           is(0x0FF00090, 0x07400010) || // SMLALD, SMLSLD
           is(0x0FF000D0, 0x07500010) || // SMMLA, SMMUL
           is(0x0FF000D0, 0x075000D0) || // SMMLS
           is(0x0FB00FF0, 0x06A00F30) || // SSAT16, USAT16
           ((is(0x0F800FF0, 0x06000F30) || is(0x0F800FF0, 0x06000F50)) && // ASX, SAX
            parallel != 0 && parallel != 4);
}

void RunRare(InterpreterState& state, u32 instruction) {
    auto& r = state.regs;
    const auto field = [instruction](u32 shift) { return instruction >> shift & 0xF; };
    const auto bit = [instruction](u32 index) { return (instruction >> index & 1) != 0; };
    const auto low = [](u32 value) { return static_cast<s32>(static_cast<s16>(value)); };
    const auto high = [](u32 value) { return static_cast<s32>(value) >> 16; };
    const auto halves = [](s32 upper, s32 lower) {
        return static_cast<u32>(upper) << 16 | (static_cast<u32>(lower) & 0xFFFF);
    };
    const auto set_q = [&state] { state.cpsr_other |= 1u << 27; };
    const u32 n = r[field(0)];

    if ((instruction & 0x0F000000) == 0) { // UMAAL
        const u64 result = u64{n} * r[field(8)] + r[field(12)] + r[field(16)];
        r[field(12)] = static_cast<u32>(result);
        r[field(16)] = static_cast<u32>(result >> 32);
        return;
    }

    if ((instruction & 0x0F000000) == 0x07000000) {
        const u32 m = r[field(8)];
        if ((instruction >> 20 & 0xF) == 5) { // SMMLA, SMMUL, SMMLS: the upper half of a product
            const u64 product = static_cast<u64>(s64{static_cast<s32>(n)} * static_cast<s32>(m));
            const u64 sum = field(12) == 15 ? 0 : u64{r[field(12)]} << 32;
            const u64 result = (bit(6) ? sum - product : sum + product) + (bit(5) ? 0x80000000 : 0);
            r[field(16)] = static_cast<u32>(result >> 32);
            return;
        }
        // Two products of halves
        const u32 turned = bit(5) ? std::rotl(m, 16) : m;
        const s64 first = low(n) * low(turned);
        const s64 second = s64{high(n)} * high(turned);
        const s64 both = bit(6) ? first - second : first + second;
        if ((instruction >> 20 & 0xF) == 4) { // SMLALD, SMLSLD
            const u64 sum = u64{r[field(16)]} << 32 | r[field(12)];
            const u64 result = sum + static_cast<u64>(both);
            r[field(12)] = static_cast<u32>(result);
            r[field(16)] = static_cast<u32>(result >> 32);
            return;
        }
        const s64 result = both + (field(12) == 15 ? 0 : s64{static_cast<s32>(r[field(12)])});
        if (result != static_cast<s32>(result)) {
            set_q();
        }
        r[field(16)] = static_cast<u32>(result);
        return;
    }

    const u32 type = instruction >> 20 & 0xF;
    if (type & 8) { // SSAT16, USAT16
        const s32 bits = static_cast<s32>(field(16));
        const s32 most = (1 << bits) - 1;
        const s32 least = type & 4 ? 0 : -(1 << bits);
        const s32 lower = std::clamp(low(n), least, most);
        const s32 upper = std::clamp(high(n), least, most);
        if (lower != low(n) || upper != high(n)) {
            set_q();
        }
        r[field(12)] = halves(upper, lower);
        return;
    }

    // One half is added and the other subtracted, with the halves of the second operand exchanged.
    const bool is_unsigned = (type & 4) != 0;
    const u32 a = r[field(16)];
    const s32 a_low = is_unsigned ? static_cast<s32>(a & 0xFFFF) : low(a);
    const s32 a_high = is_unsigned ? static_cast<s32>(a >> 16) : high(a);
    const s32 b_low = is_unsigned ? static_cast<s32>(n & 0xFFFF) : low(n);
    const s32 b_high = is_unsigned ? static_cast<s32>(n >> 16) : high(n);
    const bool adds_high = bit(5); // ASX, or else SAX
    s32 lower = adds_high ? a_low - b_high : a_low + b_high;
    s32 upper = adds_high ? a_high + b_low : a_high - b_low;
    switch (type & 3) {
    case 1: { // SASX, SSAX, UASX, USAX
        const auto passes = [is_unsigned](s32 value, bool added) {
            return is_unsigned && added ? value > 0xFFFF : value >= 0;
        };
        const u32 ge = (passes(lower, !adds_high) ? 0x3 : 0) | (passes(upper, adds_high) ? 0xC : 0);
        state.cpsr_other = (state.cpsr_other & ~0x000F0000u) | ge << 16;
        break;
    }
    case 2: { // QASX, QSAX, UQASX, UQSAX
        const s32 least = is_unsigned ? 0 : -0x8000;
        const s32 most = is_unsigned ? 0xFFFF : 0x7FFF;
        lower = std::clamp(lower, least, most);
        upper = std::clamp(upper, least, most);
        break;
    }
    default: // SHASX, SHSAX, UHASX, UHSAX
        lower >>= 1;
        upper >>= 1;
        break;
    }
    r[field(12)] = halves(upper, lower);
}

} // namespace Core::FastInterp
