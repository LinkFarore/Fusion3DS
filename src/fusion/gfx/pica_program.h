// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string_view>
#include <nihstro/shader_bytecode.h>

#include "common/common_types.h"
#include "video_core/pica/shader_setup.h"

namespace Fusion {

/**
 * Writes a program for the vertex shaders of the 3DS, one instruction after the other. For checks
 * that need programs which are not a game's.
 */
class PicaProgram {
public:
    using Op = nihstro::OpCode::Id;

    /// What an instruction reads. The letters say which part of the register each part comes from.
    struct Source {
        u32 reg;
        std::string_view swizzle = "xyzw";
        bool negate = false;

        Source operator-() const {
            return {reg, swizzle, !negate};
        }
    };

    /// What an instruction writes. The letters say which parts of the register.
    struct Target {
        u32 reg;
        std::string_view mask = "xyzw";
    };

    /// Registers whose number is added to that of a uniform
    enum Address : u32 { None = 0, A0x = 1, A0y = 2, Loop = 3 };

    /// Adds an instruction that calculates. Only the first operand can be a uniform. The one of
    /// SGEI, SLTI and DPHI is the second, which `address` then belongs to.
    void Add(Op op, Target to, Source a, Source b, Address address = None);
    void Add(Op op, Target to, Source a) {
        Add(op, to, a, Source{0});
    }

    /// Adds `to = a * b + c`. Either `b` or `c` can be a uniform, which `address` belongs to.
    void Mad(Target to, Source a, Source b, Source c, Address address = None);

    /// Adds CMP, which sets the two conditions. Only `a` can be a uniform.
    void Compare(nihstro::Instruction::Common::CompareOpType::Op x,
                 nihstro::Instruction::Common::CompareOpType::Op y, Source a, Source b);

    /// Adds an instruction that goes elsewhere, or END or NOP. `condition` is the number of the
    /// uniform, or as nihstro has it in FlowControlType: op, then the values it asks for.
    void Flow(Op op, u32 target = 0, u32 count = 0, u32 condition = 0);

    /// Changes where an instruction goes that was added before the place was known.
    void SetFlow(u32 at, u32 target, u32 count);

    /// Where the next instruction goes
    u32 Here() const {
        return size;
    }

    /// How many more ways to pick parts of registers there is room for
    u32 PatternsLeft() const {
        return AllPatterns - LowPatterns - high_patterns;
    }

    const Pica::ProgramCode& Code() const {
        return code;
    }
    const Pica::SwizzleData& Swizzles() const {
        return swizzles;
    }

private:
    /// Returns the number of a pattern. Instructions with three operands know only the first 32.
    u32 Pattern(Target to, Source a, Source b, Source c, bool is_mad);

    static constexpr u32 LowPatterns = 32;
    static constexpr u32 AllPatterns = 128;

    Pica::ProgramCode code{};
    Pica::SwizzleData swizzles{};
    u32 size = 0;
    u32 low_patterns = 0;
    u32 high_patterns = 0;
};

/// The registers by their names
namespace PicaRegisters {
constexpr PicaProgram::Source In(u32 index, std::string_view swizzle = "xyzw") {
    return {index, swizzle};
}
constexpr PicaProgram::Source Temp(u32 index, std::string_view swizzle = "xyzw") {
    return {0x10 + index, swizzle};
}
constexpr PicaProgram::Source Uniform(u32 index, std::string_view swizzle = "xyzw") {
    return {0x20 + index, swizzle};
}
constexpr PicaProgram::Target Out(u32 index, std::string_view mask = "xyzw") {
    return {index, mask};
}
constexpr PicaProgram::Target ToTemp(u32 index, std::string_view mask = "xyzw") {
    return {0x10 + index, mask};
}
} // namespace PicaRegisters

} // namespace Fusion
