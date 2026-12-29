// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <map>
#include <nihstro/shader_bytecode.h>

#include "fusion/gfx/exact_position.h"
#include "video_core/pica/regs_internal.h"

namespace Fusion {

using nihstro::DestRegister;
using nihstro::Instruction;
using nihstro::OpCode;
using nihstro::RegisterType;
using nihstro::SourceRegister;
using nihstro::SwizzlePattern;

namespace {

/// Four bits for a register, x in bit 0. A set bit stands for a number that may differ.
using Parts = u8;

struct Registers {
    std::array<Parts, 16> temporaries{};
    std::array<Parts, 16> outputs{};

    bool operator==(const Registers&) const = default;
};

/// The registers when the program comes to a place. Nothing when it does not.
using State = std::optional<Registers>;

void Join(State& into, const State& other) {
    if (!other) {
        return;
    }
    if (!into) {
        into = other;
        return;
    }
    for (std::size_t i = 0; i < into->temporaries.size(); ++i) {
        into->temporaries[i] |= other->temporaries[i];
        into->outputs[i] |= other->outputs[i];
    }
}

class Program {
public:
    Program(const Pica::ProgramCode& code_, const Pica::SwizzleData& swizzles_)
        : code{code_}, swizzles{swizzles_} {}

    std::optional<u64> Run(u32 entry) {
        // What runs past the end of the memory ends there, as in the JIT.
        Join(final, Walk(entry, Pica::MAX_PROGRAM_CODE_LENGTH, Registers{}));
        if (is_unknown || !final) {
            return std::nullopt;
        }
        u64 exact = 0;
        for (std::size_t i = 0; i < final->outputs.size(); ++i) {
            exact |= static_cast<u64>(~final->outputs[i] & 0xF) << (i * 4);
        }
        return exact;
    }

private:
    /// Follows the program from `begin` to before `end`. Returns the registers at `end`.
    State Walk(u32 begin, u32 end, State state) {
        if (begin > end || end > Pica::MAX_PROGRAM_CODE_LENGTH) {
            is_unknown = true;
            return state;
        }
        // What jumps bring to later places of this block
        std::map<u32, State> arrivals;
        for (u32 at = begin; at < end && !is_unknown;) {
            if (const auto it = arrivals.find(at); it != arrivals.end()) {
                Join(state, it->second);
            }
            const u32 next = After(at);
            if (state) {
                is_unknown |= ++steps > MostSteps || next > end;
                Step(at, end, state, arrivals);
            }
            // The JIT and GLSL do not agree about where a block ends that a jump goes into, or one
            // that is longer than what it is in.
            const auto skipped = arrivals.upper_bound(at);
            is_unknown |= skipped != arrivals.end() && skipped->first < next;
            at = next;
        }
        return state;
    }

    /// Where the program goes on after an instruction and the blocks that belong to it
    u32 After(u32 at) const {
        const Instruction instr = {code[at]};
        const u32 target = instr.flow_control.dest_offset;
        switch (instr.opcode.Value().EffectiveOpCode()) {
        case OpCode::Id::IFU:
        case OpCode::Id::IFC:
            return std::max(at + 1, target + instr.flow_control.num_instructions);
        case OpCode::Id::LOOP:
            return std::max(at + 1, target + 1);
        default:
            return at + 1;
        }
    }

    /// Does one instruction, with the blocks that belong to it.
    void Step(u32 at, u32 end, State& state, std::map<u32, State>& arrivals) {
        const Instruction instr = {code[at]};
        const u32 target = instr.flow_control.dest_offset;
        const u32 count = instr.flow_control.num_instructions;
        switch (instr.opcode.Value().EffectiveOpCode()) {
        case OpCode::Id::NOP:
            return;
        case OpCode::Id::END:
            Join(final, state);
            state.reset();
            return;
        case OpCode::Id::IFU:
        case OpCode::Id::IFC: {
            State other = state;
            state = Walk(at + 1, target, state);
            if (count != 0) {
                other = Walk(target, target + count, other);
            }
            Join(state, other);
            return;
        }
        case OpCode::Id::CALL:
            state = Call(target, target + count, state);
            return;
        case OpCode::Id::CALLU:
        case OpCode::Id::CALLC:
            Join(state, Call(target, target + count, state));
            return;
        case OpCode::Id::LOOP: {
            // The JIT and GLSL do not agree about the counter of a loop around another one
            is_unknown |= is_in_loop;
            is_in_loop = true;
            State before;
            do {
                before = state;
                Join(state, Walk(at + 1, target + 1, state));
            } while (state != before && !is_unknown);
            is_in_loop = false;
            return;
        }
        case OpCode::Id::JMPU:
        case OpCode::Id::JMPC:
            // The JIT does not return when a jump goes to the end of what was called
            if (target <= at || target >= end) {
                is_unknown = true;
                return;
            }
            Join(arrivals[target], state);
            return;
        default:
            Calculate(instr, *state);
            return;
        }
    }

    State Call(u32 begin, u32 end, const State& state) {
        // The PICA200 can go no deeper
        constexpr int MostCalls = 8;
        if (depth >= MostCalls || begin >= end) {
            is_unknown = true;
            return state;
        }
        ++depth;
        const State after = Walk(begin, end, state);
        --depth;
        return after;
    }

    static Parts Read(const Registers& registers, SourceRegister source) {
        // Attributes and uniforms are the same on both sides
        return source.GetRegisterType() == RegisterType::Temporary
                   ? registers.temporaries[source.GetIndex()]
                   : Parts{0};
    }

    /// Returns the four parts of an operand in the order that the instruction reads them.
    template <SwizzlePattern::Selector (SwizzlePattern::*Selector)(int) const>
    static Parts Read(const Registers& registers, SourceRegister source,
                      const SwizzlePattern& swizzle) {
        const Parts from = Read(registers, source);
        Parts parts = 0;
        for (int i = 0; i < 4; ++i) {
            parts |= ((from >> static_cast<u32>((swizzle.*Selector)(i))) & 1) << i;
        }
        return parts;
    }

    static void Write(Registers& registers, DestRegister to, const SwizzlePattern& swizzle,
                      Parts parts) {
        const u32 index = static_cast<u32>(to.GetIndex());
        Parts& reg = to.GetRegisterType() == RegisterType::Output ? registers.outputs[index]
                                                                  : registers.temporaries[index];
        for (int i = 0; i < 4; ++i) {
            if (swizzle.DestComponentEnabled(i)) {
                reg = static_cast<Parts>((reg & ~(1 << i)) | (parts & (1 << i)));
            }
        }
    }

    void Calculate(const Instruction instr, Registers& registers) {
        const auto info = instr.opcode.Value().GetInfo();
        const bool is_inverted = (info.subtype & OpCode::Info::SrcInversed) != 0;
        const auto id = instr.opcode.Value().EffectiveOpCode();
        if (id == OpCode::Id::MAD || id == OpCode::Id::MADI) {
            const SwizzlePattern swizzle = {swizzles[instr.mad.operand_desc_id]};
            const bool is_madi = id == OpCode::Id::MADI;
            Write(registers, instr.mad.dest.Value(), swizzle,
                  Read<&SwizzlePattern::GetSelectorSrc1>(registers, instr.mad.GetSrc1(is_madi),
                                                         swizzle) |
                      Read<&SwizzlePattern::GetSelectorSrc2>(registers, instr.mad.GetSrc2(is_madi),
                                                             swizzle) |
                      Read<&SwizzlePattern::GetSelectorSrc3>(registers, instr.mad.GetSrc3(is_madi),
                                                             swizzle));
            return;
        }

        const SwizzlePattern swizzle = {swizzles[instr.common.operand_desc_id]};
        const Parts src1 = Read<&SwizzlePattern::GetSelectorSrc1>(
            registers, instr.common.GetSrc1(is_inverted), swizzle);
        const Parts src2 = Read<&SwizzlePattern::GetSelectorSrc2>(
            registers, instr.common.GetSrc2(is_inverted), swizzle);
        const DestRegister dest = instr.common.dest.Value();
        constexpr Parts All = 0xF;
        switch (id) {
        case OpCode::Id::ADD:
        case OpCode::Id::MUL:
        case OpCode::Id::MIN:
        case OpCode::Id::MAX:
        case OpCode::Id::SGE:
        case OpCode::Id::SGEI:
        case OpCode::Id::SLT:
        case OpCode::Id::SLTI:
            Write(registers, dest, swizzle, src1 | src2);
            return;
        case OpCode::Id::MOV:
        case OpCode::Id::FLR:
            Write(registers, dest, swizzle, src1);
            return;
        case OpCode::Id::DP3:
            Write(registers, dest, swizzle, ((src1 | src2) & 0x7) != 0 ? All : Parts{0});
            return;
        case OpCode::Id::DP4:
            Write(registers, dest, swizzle, (src1 | src2) != 0 ? All : Parts{0});
            return;
        case OpCode::Id::DPH:
        case OpCode::Id::DPHI:
            Write(registers, dest, swizzle, ((src1 & 0x7) | src2) != 0 ? All : Parts{0});
            return;
        case OpCode::Id::RCP:
        case OpCode::Id::RSQ:
        case OpCode::Id::EX2:
        case OpCode::Id::LG2:
            Write(registers, dest, swizzle, All);
            return;
        case OpCode::Id::MOVA:
            for (int i = 0; i < 2; ++i) {
                is_unknown |= swizzle.DestComponentEnabled(i) && ((src1 >> i) & 1) != 0;
            }
            return;
        case OpCode::Id::CMP:
            is_unknown |= ((src1 | src2) & 0x3) != 0;
            return;
        default:
            // What GLSLGenerator cannot do either, and what geometry shaders have
            is_unknown = true;
            return;
        }
    }

    static constexpr u32 MostSteps = 1 << 16;

    const Pica::ProgramCode& code;
    const Pica::SwizzleData& swizzles;
    State final;
    u32 steps = 0;
    int depth = 0;
    bool is_in_loop = false;
    bool is_unknown = false;
};

} // Anonymous namespace

std::optional<u64> ExactOutputs(const Pica::ProgramCode& program, const Pica::SwizzleData& swizzles,
                                u32 entry) {
    return Program{program, swizzles}.Run(entry);
}

bool IsPositionExact(const Pica::RegsInternal& regs, u64 exact_outputs) {
    using Semantic = Pica::RasterizerRegs::VSOutputAttributes::Semantic;
    // The attributes are the registers of the mask, one after the other
    std::array<int, 16> attributes;
    attributes.fill(-1);
    int count = 0;
    for (int reg = 0; reg < 16; ++reg) {
        if (((regs.vs.output_mask >> reg) & 1) != 0) {
            attributes[count++] = reg;
        }
    }
    const auto is_exact = [&](Semantic semantic) {
        // What no attribute sets is 1. When two set it, the last one counts.
        bool exact = true;
        for (u32 i = 0; i < regs.rasterizer.vs_output_total; ++i) {
            const auto& map = regs.rasterizer.vs_output_attributes[i];
            const std::array parts{map.map_x.Value(), map.map_y.Value(), map.map_z.Value(),
                                   map.map_w.Value()};
            for (int part = 0; part < 4; ++part) {
                if (parts[part] == semantic) {
                    exact = attributes[i] >= 0 &&
                            ((exact_outputs >> (attributes[i] * 4 + part)) & 1) != 0;
                }
            }
        }
        return exact;
    };
    return is_exact(Semantic::POSITION_X) && is_exact(Semantic::POSITION_Y) &&
           is_exact(Semantic::POSITION_Z) && is_exact(Semantic::POSITION_W);
}

} // namespace Fusion
