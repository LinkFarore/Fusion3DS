// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <functional>
#include <random>
#include <string_view>
#include <vector>
#include "fusion/gfx/pica_program.h"

/// Writes programs for vertex shaders that nobody would write, with everything that ExactOutputs
/// has to follow.
class RandomProgram {
public:
    explicit RandomProgram(std::mt19937& random_) : random{random_} {}

    struct Kind {
        int arithmetic = 24; ///< About how many instructions that calculate
        bool has_inexact = true;
        bool has_flow = true;
        u32 compares = 1; ///< How many of 20 instructions compare
    };

    /// Returns the program. It begins at 0. `finish` can add what comes last. The program uses the
    /// first 6 temporary registers, the first 4 of the input and the first 3 of the output.
    Fusion::PicaProgram Write(const Kind& kind_,
                              const std::function<void(Fusion::PicaProgram&)>& finish = {}) {
        kind = kind_;
        program = {};
        calls.clear();
        Block(kind.arithmetic, 0);
        // All parts of the first registers are written, some of them again
        for (u32 out = 0; out < 3; ++out) {
            Calculate(Fusion::PicaRegisters::Out(out));
        }
        if (finish) {
            finish(program);
        }
        program.Flow(Op::END);
        // Calls are written here, and may call what comes after them
        for (std::size_t i = 0; i < calls.size(); ++i) {
            const u32 begin = program.Here();
            Block(4, calls[i].depth + 1);
            program.SetFlow(calls[i].at, begin, program.Here() - begin);
        }
        return program;
    }

private:
    using Op = Fusion::PicaProgram::Op;
    using Source = Fusion::PicaProgram::Source;
    using Target = Fusion::PicaProgram::Target;

    u32 Number(u32 count) {
        return std::uniform_int_distribution<u32>{0, count - 1}(random);
    }

    std::string_view Swizzle() {
        static constexpr std::array All = {"xyzw", "x",    "y",    "z",    "w",   "xyzw",
                                           "wzyx", "xxyy", "yzwx", "xyww", "zzxy"};
        return Pick(All[Number(static_cast<u32>(All.size()))]);
    }

    /// A long program takes whole registers from some place on.
    std::string_view Pick(std::string_view parts) const {
        return HasPatterns() ? parts : "xyzw";
    }

    bool HasPatterns() const {
        return program.PatternsLeft() > 30;
    }

    std::string_view Mask() {
        static constexpr std::array All = {"xyzw", "xyzw", "x",  "y",  "z",
                                           "w",    "xyz",  "xy", "zw", "xw"};
        return Pick(All[Number(static_cast<u32>(All.size()))]);
    }

    Source Operand(bool can_be_uniform) {
        const u32 what = Number(can_be_uniform ? 10 : 6);
        Source source = what < 4   ? Fusion::PicaRegisters::Temp(Number(6), Swizzle())
                        : what < 6 ? Fusion::PicaRegisters::In(Number(4), Swizzle())
                                   : Fusion::PicaRegisters::Uniform(Number(32), Swizzle());
        source.negate = Number(4) == 0 && HasPatterns();
        return source;
    }

    Fusion::PicaProgram::Address Address(const Source& source) {
        using Address = Fusion::PicaProgram::Address;
        return source.reg >= 0x20 && Number(3) == 0 ? static_cast<Address>(1 + Number(3))
                                                    : Address::None;
    }

    void Calculate(Target to) {
        static constexpr std::array Common = {Op::ADD, Op::DP3, Op::DP4, Op::DPH, Op::MUL,
                                              Op::SGE, Op::SLT, Op::MAX, Op::MIN, Op::MOV,
                                              Op::FLR, Op::ADD, Op::MUL, Op::DP4};
        static constexpr std::array Inverted = {Op::DPHI, Op::SGEI, Op::SLTI};
        static constexpr std::array Inexact = {Op::EX2, Op::LG2, Op::EX2,
                                               Op::LG2, Op::RCP, Op::RSQ};
        const u32 what = Number(kind.has_inexact ? 24 : 22);
        if (what < 15) {
            const Source a = Operand(true);
            program.Add(Common[Number(static_cast<u32>(Common.size()))], to, a, Operand(false),
                        Address(a));
        } else if (what < 17) {
            const Source b = Operand(true);
            program.Add(Inverted[Number(static_cast<u32>(Inverted.size()))], to, Operand(false), b,
                        Address(b));
        } else if (what < 22) {
            // There is only room for a few patterns
            const u32 pattern = Number(4);
            const auto operand = [&](bool can_be_uniform, std::string_view swizzle, bool negate) {
                Source source = Operand(can_be_uniform);
                source.swizzle = pattern == 1 ? swizzle : "xyzw";
                source.negate = pattern == 2 && negate;
                return source;
            };
            to.mask = pattern == 3 ? "xyz" : "xyzw";
            const bool is_second = Number(2) == 0;
            const Source a = operand(false, "wzyx", false);
            const Source b = operand(is_second, "x", true);
            const Source c = operand(!is_second, "yzwx", true);
            program.Mad(to, a, b, c, Address(is_second ? b : c));
        } else {
            program.Add(Inexact[Number(static_cast<u32>(Inexact.size()))], to, Operand(true));
        }
    }

    void Calculate() {
        const std::string_view mask = Mask();
        const u32 what = Number(20);
        if (what < kind.compares) {
            using CompareOp = nihstro::Instruction::Common::CompareOpType::Op;
            program.Compare(static_cast<CompareOp>(Number(6)), static_cast<CompareOp>(Number(6)),
                            Operand(true), Operand(false));
        } else if (what == kind.compares) {
            program.Add(Op::MOVA, {0, Number(2) == 0 ? "xy" : "x"}, Operand(true));
        } else if (what < 16) {
            Calculate(Fusion::PicaRegisters::ToTemp(Number(6), mask));
        } else {
            Calculate(Fusion::PicaRegisters::Out(Number(3), mask));
        }
    }

    void Block(int count, int depth) {
        while (count-- > 0) {
            Calculate();
            if (!kind.has_flow || depth > 2 || Number(6) != 0) {
                continue;
            }
            const u32 at = program.Here();
            // JMPC, IFC and CALLC have four bits for the condition, and uniforms 16
            const u32 condition = Number(16);
            switch (Number(6)) {
            case 0:
            case 1: {
                program.Flow(Number(2) == 0 ? Op::IFU : Op::IFC, 0, 0, condition);
                Block(1 + Number(3), depth + 1);
                const u32 middle = program.Here();
                if (Number(2) == 0) {
                    Block(1 + Number(3), depth + 1);
                }
                program.SetFlow(at, middle, program.Here() - middle);
                break;
            }
            case 2:
                if (!is_in_loop) {
                    is_in_loop = true;
                    program.Flow(Op::LOOP, 0, 0, Number(4));
                    Block(1 + Number(3), depth + 1);
                    // What a loop ends with may not be a part of an IF or a jump
                    Calculate();
                    program.SetFlow(at, program.Here() - 1, 0);
                    is_in_loop = false;
                }
                break;
            case 3: {
                const bool is_uniform = Number(2) == 0;
                program.Flow(is_uniform ? Op::JMPU : Op::JMPC, 0, 0, condition);
                Block(1 + Number(3), depth + 1);
                program.SetFlow(at, program.Here(), is_uniform ? Number(2) : 0);
                // Something has to be there that the jump goes to
                Calculate();
                break;
            }
            default:
                if (!is_in_loop) {
                    static constexpr std::array Calls = {Op::CALL, Op::CALLU, Op::CALLC};
                    program.Flow(Calls[Number(3)], 0, 0, condition);
                    calls.push_back({at, depth});
                }
                break;
            }
        }
    }

    struct Call {
        u32 at;
        int depth;
    };

    std::mt19937& random;
    Kind kind;
    Fusion::PicaProgram program;
    std::vector<Call> calls;
    bool is_in_loop = false;
};
