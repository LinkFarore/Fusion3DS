// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "common/assert.h"
#include "fusion/gfx/pica_program.h"

namespace Fusion {

using nihstro::Instruction;
using nihstro::OpCode;
using nihstro::SwizzlePattern;

namespace {

constexpr u32 FirstUniform = 0x20;

SwizzlePattern::Selector Selector(std::string_view swizzle, int part) {
    // One letter stands for all four
    const char letter = swizzle.size() == 1 ? swizzle[0] : swizzle[part];
    return static_cast<SwizzlePattern::Selector>(std::string_view{"xyzw"}.find(letter));
}

} // Anonymous namespace

u32 PicaProgram::Pattern(Target to, Source a, Source b, Source c, bool is_mad) {
    SwizzlePattern pattern{};
    for (int i = 0; i < 4; ++i) {
        pattern.SetSelectorSrc1(i, Selector(a.swizzle, i));
        pattern.SetSelectorSrc2(i, Selector(b.swizzle, i));
        pattern.SetSelectorSrc3(i, Selector(c.swizzle, i));
        if (to.mask.find("xyzw"[i]) != std::string_view::npos) {
            pattern.dest_mask = pattern.dest_mask | (1U << (3 - i));
        }
    }
    pattern.negate_src1 = a.negate;
    pattern.negate_src2 = b.negate;
    pattern.negate_src3 = c.negate;

    // The others are written from the end, so that there is room at the start for those of MAD.
    for (u32 i = 0; i < low_patterns; ++i) {
        if (swizzles[i] == pattern.hex) {
            return i;
        }
    }
    if (!is_mad) {
        for (u32 i = AllPatterns - high_patterns; i < AllPatterns; ++i) {
            if (swizzles[i] == pattern.hex) {
                return i;
            }
        }
        ++high_patterns;
        ASSERT(high_patterns <= AllPatterns - LowPatterns);
        swizzles[AllPatterns - high_patterns] = pattern.hex;
        return AllPatterns - high_patterns;
    }
    ASSERT(low_patterns < LowPatterns);
    swizzles[low_patterns] = pattern.hex;
    return low_patterns++;
}

void PicaProgram::Add(Op op, Target to, Source a, Source b, Address address) {
    Instruction instr{};
    instr.opcode = OpCode{op};
    instr.common.operand_desc_id = Pattern(to, a, b, {0}, false);
    instr.common.address_register_index = address;
    instr.common.dest = to.reg;
    const bool is_inverted =
        (instr.opcode.Value().GetInfo().subtype & OpCode::Info::SrcInversed) != 0;
    if (is_inverted) {
        ASSERT(a.reg < FirstUniform);
        instr.common.src1i = a.reg;
        instr.common.src2i = b.reg;
    } else {
        ASSERT(b.reg < FirstUniform);
        instr.common.src1 = a.reg;
        instr.common.src2 = b.reg;
    }
    code[size++] = instr.hex;
}

void PicaProgram::Mad(Target to, Source a, Source b, Source c, Address address) {
    Instruction instr{};
    const bool is_inverted = c.reg >= FirstUniform;
    instr.opcode = OpCode{is_inverted ? OpCode::Id::MADI : OpCode::Id::MAD};
    instr.mad.operand_desc_id = Pattern(to, a, b, c, true);
    instr.mad.address_register_index = address;
    instr.mad.dest = to.reg;
    ASSERT(a.reg < FirstUniform);
    instr.mad.src1 = a.reg;
    if (is_inverted) {
        ASSERT(b.reg < FirstUniform);
        instr.mad.src2i = b.reg;
        instr.mad.src3i = c.reg;
    } else {
        instr.mad.src2 = b.reg;
        instr.mad.src3 = c.reg;
    }
    code[size++] = instr.hex;
}

void PicaProgram::Compare(Instruction::Common::CompareOpType::Op x,
                          Instruction::Common::CompareOpType::Op y, Source a, Source b) {
    Instruction instr{};
    instr.opcode = OpCode{OpCode::Id::CMP};
    instr.common.operand_desc_id = Pattern({0, ""}, a, b, {0}, false);
    ASSERT(b.reg < FirstUniform);
    instr.common.src1 = a.reg;
    instr.common.src2 = b.reg;
    instr.common.compare_op.x = x;
    instr.common.compare_op.y = y;
    code[size++] = instr.hex;
}

void PicaProgram::Flow(Op op, u32 target, u32 count, u32 condition) {
    Instruction instr{};
    instr.opcode = OpCode{op};
    instr.flow_control.bool_uniform_id = condition;
    code[size++] = instr.hex;
    SetFlow(size - 1, target, count);
}

void PicaProgram::SetFlow(u32 at, u32 target, u32 count) {
    Instruction instr = {code[at]};
    instr.flow_control.dest_offset = target;
    instr.flow_control.num_instructions = count;
    code[at] = instr.hex;
}

} // namespace Fusion
