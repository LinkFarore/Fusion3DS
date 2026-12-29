// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <bit>
#include <random>
#include <catch2/catch_test_macros.hpp>
#include "core/arm/fastinterp/fastinterp_math.h"
#include "fusion/cpu/host_float.h"

// Recompiled code calculates with the instructions of the host, in the mode of HostFloat. The
// interpreter works out most of the same by hand, and is compared with the JIT elsewhere.

namespace {

template <typename F>
void Compare() {
    using Core::FastInterp::VfpOp;
    using V = Core::FastInterp::Vfp<F>;
    using Bits = typename V::Bits;
    std::mt19937_64 random(3);
    const auto number = [&random] {
        switch (random() % 6) {
        case 0: // zero, or close to it
            return static_cast<Bits>(random()) & (V::Sign | (V::QuietBit - 1));
        case 1: // the smallest and largest that are not
            return static_cast<Bits>(random()) & ~(V::Exponent >> 1 & ~(V::Exponent >> 2));
        case 2: {
            const Bits bits = static_cast<Bits>(random());
            return V::IsNan(bits) ? Bits{} : bits;
        }
        default:
            return std::bit_cast<Bits>(static_cast<F>(static_cast<s64>(random() % 200001) - 100000) /
                                       F(64));
        }
    };
    for (const u32 fpscr : {0x00000000u, 0x00400000u, 0x00800000u, 0x00C00000u, 0x03000000u,
                            0x03400000u, 0x03800000u, 0x03C00000u}) {
        CAPTURE(fpscr);
        int wrong = 0;
        for (int i = 0; i < 20000; i++) {
            const Bits a = number();
            const Bits b = number();
            Core::FastInterp::InterpreterState& state = *[] {
                static auto one = std::make_unique<Core::FastInterp::InterpreterState>();
                return one.get();
            }();
            state.fpscr = fpscr | 1u << 16; // on its slow way, which knows every mode
            const auto wanted = [&](VfpOp op) {
                V::Set(state, 1, a);
                V::Set(state, 2, b);
                Core::FastInterp::RunUnusualVfp<F>(state, op, 0, 1, 2);
                return V::Get(state, 0);
            };
            const volatile F x = std::bit_cast<F>(a);
            const volatile F y = std::bit_cast<F>(b);
            volatile F sum, product, quotient;
            volatile bool less;
            {
                const Fusion::HostFloatScope mode(fpscr);
                sum = x + y;
                product = x * y;
                quotient = x / y;
                less = x < y;
            }
            const auto same = [](F value, Bits bits) {
                return value != value ? V::IsNan(bits) : std::bit_cast<Bits>(value) == bits;
            };
            wrong += !same(sum, wanted(VfpOp::Add));
            wrong += !same(product, wanted(VfpOp::Mul));
            wrong += !same(quotient, wanted(VfpOp::Div));
            wrong += less != (V::Compare(a, b, fpscr) == 0x80000000);
        }
        CHECK(wrong == 0);
        const volatile F third = F(1);
        CHECK(third / F(3) == F(1) / F(3)); // and we are back in our own mode
    }
}

} // namespace

TEST_CASE("The host calculates as the game's FPSCR says", "[fusion][cpu]") {
    Compare<float>();
    Compare<double>();
}
