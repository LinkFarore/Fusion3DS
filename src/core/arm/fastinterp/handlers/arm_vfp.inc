// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

// VFP (Floating Point) handlers: Register transfers (VmovArmToS, etc.),
//     Single precision (VaddS, VsubS, etc.), Double precision (VaddD, etc.),
//     Comparison (VcmpS, VcmpD, etc.), Conversion (VcvtSToInt, etc.),
//     Load/Store (VldrS, VstrS, VldrD, VstrD)

// Helper macros for VFP register access.
// #undef'd at the bottom of this file.
#define VFP_S_READ_U32(idx) (state_.vfp_regs[(idx)])
#define VFP_S_WRITE_U32(idx, val) (state_.vfp_regs[(idx)] = (val))

// VFP Register Transfer: VMOV ARM to single VFP
handle_VmovArmToS:
    CHECK_COND();
    VFP_S_WRITE_U32(inst->vfp.sd, state_.regs[inst->vfp.rt]);
    ADVANCE_AND_DISPATCH();

handle_VmovSToArm:
    CHECK_COND();
    state_.regs[inst->vfp.rt] = VFP_S_READ_U32(inst->vfp.sd);
    ADVANCE_AND_DISPATCH();

handle_VmovArmToD:
    CHECK_COND();
    state_.vfp_regs[inst->vfp.sd * 2] = state_.regs[inst->vfp.rt];
    state_.vfp_regs[inst->vfp.sd * 2 + 1] = state_.regs[inst->vfp.rt2];
    ADVANCE_AND_DISPATCH();

handle_VmovDToArm:
    CHECK_COND();
    state_.regs[inst->vfp.rt] = state_.vfp_regs[inst->vfp.sd * 2];
    state_.regs[inst->vfp.rt2] = state_.vfp_regs[inst->vfp.sd * 2 + 1];
    ADVANCE_AND_DISPATCH();

// Two singles in a row can start at an odd one. S31 has none after it: that is not a valid
// instruction, and goes on at S0 like in recompiled code.
handle_VmovArmToSS:
    CHECK_COND();
    state_.vfp_regs[inst->vfp.sd] = state_.regs[inst->vfp.rt];
    state_.vfp_regs[(inst->vfp.sd + 1) & 31] = state_.regs[inst->vfp.rt2];
    ADVANCE_AND_DISPATCH();

handle_VmovSSToArm:
    CHECK_COND();
    state_.regs[inst->vfp.rt] = state_.vfp_regs[inst->vfp.sd];
    state_.regs[inst->vfp.rt2] = state_.vfp_regs[(inst->vfp.sd + 1) & 31];
    ADVANCE_AND_DISPATCH();

handle_Vmrs:
    CHECK_COND();
    if (inst->vfp.rt == 15) {
        // Move FPSCR flags to CPSR (APSR_nzcv); SetPacked masks to bits 31-28
        state_.lazy_flags.SetPacked(state_.fpscr);
    } else {
        state_.regs[inst->vfp.rt] = state_.fpscr;
    }
    ADVANCE_AND_DISPATCH();

handle_Vmsr:
    CHECK_COND();
    state_.fpscr = state_.regs[inst->vfp.rt] & 0xFFF7009F; // Fusion3DS: without what an ARM11 lacks
    ADVANCE_AND_DISPATCH();

// Fusion3DS: the arithmetic is in fastinterp_math.h, which gives the same results as the JIT also
// for numbers close to zero, NaN, other ways to round, and FPSCR.LEN.
#define VFP_ARITHMETIC(type, op)                                                                   \
    CHECK_COND();                                                                                  \
    if (state_.fpscr & FpscrUnusual) [[unlikely]] {                                                \
        RunUnusualVfp<type>(state_, op, inst->vfp.sd, inst->vfp.sn, inst->vfp.sm);                 \
    } else {                                                                                       \
        using V = Vfp<type>;                                                                       \
        V::Set(state_, inst->vfp.sd,                                                               \
               V::Apply(op, V::Get(state_, inst->vfp.sd), V::Get(state_, inst->vfp.sn),            \
                        V::Get(state_, inst->vfp.sm), state_.fpscr));                              \
    }                                                                                              \
    ADVANCE_AND_DISPATCH()

handle_VaddS: {
    VFP_ARITHMETIC(float, VfpOp::Add);
}
handle_VsubS: {
    VFP_ARITHMETIC(float, VfpOp::Sub);
}
handle_VmulS: {
    VFP_ARITHMETIC(float, VfpOp::Mul);
}
handle_VdivS: {
    VFP_ARITHMETIC(float, VfpOp::Div);
}
handle_VmlaS: {
    VFP_ARITHMETIC(float, VfpOp::Mla);
}
handle_VmlsS: {
    VFP_ARITHMETIC(float, VfpOp::Mls);
}
handle_VnmlaS: {
    VFP_ARITHMETIC(float, VfpOp::Nmla);
}
handle_VnmlsS: {
    VFP_ARITHMETIC(float, VfpOp::Nmls);
}
handle_VnmulS: {
    VFP_ARITHMETIC(float, VfpOp::Nmul);
}
handle_VabsS: {
    VFP_ARITHMETIC(float, VfpOp::Abs);
}
handle_VnegS: {
    VFP_ARITHMETIC(float, VfpOp::Neg);
}
handle_VsqrtS: {
    VFP_ARITHMETIC(float, VfpOp::Sqrt);
}
handle_VmovS: {
    VFP_ARITHMETIC(float, VfpOp::Mov);
}

handle_VaddD: {
    VFP_ARITHMETIC(double, VfpOp::Add);
}
handle_VsubD: {
    VFP_ARITHMETIC(double, VfpOp::Sub);
}
handle_VmulD: {
    VFP_ARITHMETIC(double, VfpOp::Mul);
}
handle_VdivD: {
    VFP_ARITHMETIC(double, VfpOp::Div);
}
handle_VmlaD: {
    VFP_ARITHMETIC(double, VfpOp::Mla);
}
handle_VmlsD: {
    VFP_ARITHMETIC(double, VfpOp::Mls);
}
handle_VnmlaD: {
    VFP_ARITHMETIC(double, VfpOp::Nmla);
}
handle_VnmlsD: {
    VFP_ARITHMETIC(double, VfpOp::Nmls);
}
handle_VnmulD: {
    VFP_ARITHMETIC(double, VfpOp::Nmul);
}
handle_VabsD: {
    VFP_ARITHMETIC(double, VfpOp::Abs);
}
handle_VnegD: {
    VFP_ARITHMETIC(double, VfpOp::Neg);
}
handle_VsqrtD: {
    VFP_ARITHMETIC(double, VfpOp::Sqrt);
}
handle_VmovD: {
    VFP_ARITHMETIC(double, VfpOp::Mov);
}

#undef VFP_ARITHMETIC

// Expanded constant precomputed at decode into vimm.lo
handle_VmovImmS:
    CHECK_COND();
    VFP_S_WRITE_U32(inst->vimm.sd, inst->vimm.lo);
    ADVANCE_AND_DISPATCH();

// Expanded constant precomputed at decode into vimm.lo/hi
handle_VmovImmD:
    CHECK_COND();
    state_.vfp_regs[inst->vimm.sd * 2] = inst->vimm.lo;
    state_.vfp_regs[inst->vimm.sd * 2 + 1] = inst->vimm.hi;
    ADVANCE_AND_DISPATCH();

#define VFP_COMPARE(type, other)                                                                   \
    CHECK_COND();                                                                                  \
    using V = Vfp<type>;                                                                           \
    state_.fpscr = (state_.fpscr & 0x0FFFFFFF) |                                                   \
                   V::Compare(V::Get(state_, inst->vfp.sd), other, state_.fpscr);                  \
    ADVANCE_AND_DISPATCH()

handle_VcmpS: {
    VFP_COMPARE(float, V::Get(state_, inst->vfp.sm));
}
handle_VcmpD: {
    VFP_COMPARE(double, V::Get(state_, inst->vfp.sm));
}
handle_VcmpzS: {
    VFP_COMPARE(float, 0);
}
handle_VcmpzD: {
    VFP_COMPARE(double, 0);
}

#undef VFP_COMPARE

// Flags: bit 0 = unsigned, bit 2 = rounds as FPSCR says instead of toward zero
#define VFP_TO_INT(type)                                                                           \
    CHECK_COND();                                                                                  \
    using V = Vfp<type>;                                                                           \
    type value = V::In(V::Get(state_, inst->vfp.sm), state_.fpscr);                                \
    if (inst->vfp.flags & 4) [[unlikely]] {                                                        \
        value = RoundVfp(value, state_.fpscr);                                                     \
    }                                                                                              \
    VFP_S_WRITE_U32(inst->vfp.sd, (inst->vfp.flags & 1) ? SaturateToInt<u32>(value)                \
                                                        : SaturateToInt<s32>(value));              \
    ADVANCE_AND_DISPATCH()

handle_VcvtSToInt: {
    VFP_TO_INT(float);
}
handle_VcvtDToInt: {
    VFP_TO_INT(double);
}

#undef VFP_TO_INT

handle_VcvtIntToS:
    CHECK_COND();
    VFP_S_WRITE_U32(inst->vfp.sd, IntToSingle(VFP_S_READ_U32(inst->vfp.sm),
                                              !(inst->vfp.flags & 1), state_.fpscr));
    ADVANCE_AND_DISPATCH();

handle_VcvtDToS:
    CHECK_COND();
    VFP_S_WRITE_U32(inst->vfp.sd, DoubleToSingle(Vfp<double>::Get(state_, inst->vfp.sm),
                                                 state_.fpscr));
    ADVANCE_AND_DISPATCH();

handle_VcvtSToD:
    CHECK_COND();
    Vfp<double>::Set(state_, inst->vfp.sd,
                     SingleToDouble(VFP_S_READ_U32(inst->vfp.sm), state_.fpscr));
    ADVANCE_AND_DISPATCH();

handle_VcvtIntToD:
    CHECK_COND();
    {
        u32 bits = VFP_S_READ_U32(inst->vfp.sm);
        double result;
        if (inst->vfp.flags & 1) {
            // Unsigned
            result = static_cast<double>(bits);
        } else {
            // Signed
            result = static_cast<double>(static_cast<s32>(bits));
        }
        Vfp<double>::Set(state_, inst->vfp.sd, std::bit_cast<u64>(result));
    }
    ADVANCE_AND_DISPATCH();

handle_VldrS:
    CHECK_COND();
    {
        u32 addr = state_.regs[inst->vfp.rn] + inst->vfp.offset;
        VFP_S_WRITE_U32(inst->vfp.sd, MemRead32(addr));
    }
    ADVANCE_AND_DISPATCH();

handle_VstrS:
    CHECK_COND();
    {
        u32 addr = state_.regs[inst->vfp.rn] + inst->vfp.offset;
        MemWrite32(addr, VFP_S_READ_U32(inst->vfp.sd));
    }
    ADVANCE_AND_DISPATCH();

handle_VldrD:
    CHECK_COND();
    {
        u32 addr = state_.regs[inst->vfp.rn] + inst->vfp.offset;
        state_.vfp_regs[inst->vfp.sd * 2] = MemRead32(addr);
        state_.vfp_regs[inst->vfp.sd * 2 + 1] = MemRead32(addr + 4);
    }
    ADVANCE_AND_DISPATCH();

handle_VstrD:
    CHECK_COND();
    {
        u32 addr = state_.regs[inst->vfp.rn] + inst->vfp.offset;
        MemWrite32(addr, state_.vfp_regs[inst->vfp.sd * 2]);
        MemWrite32(addr + 4, state_.vfp_regs[inst->vfp.sd * 2 + 1]);
    }
    ADVANCE_AND_DISPATCH();

// vfp.sd = first Sd register, vfp.sn = count, vfp.rn = base register
// vfp.flags: bit 0 = writeback, bit 1 = DB mode
handle_VldmS:
    CHECK_COND();
    {
        u32 count = inst->vfp.sn;
        u32 first_reg = inst->vfp.sd;
        bool writeback = inst->vfp.flags & 1;
        bool decrement = inst->vfp.flags & 2;
        u32 base = state_.regs[inst->vfp.rn];
        u32 addr = decrement ? (base - count * 4) : base;

        for (u32 i = 0; i < count; i++) {
            VFP_S_WRITE_U32(first_reg + i, MemRead32(addr));
            addr += 4;
        }

        if (writeback) {
            state_.regs[inst->vfp.rn] = decrement ? (base - count * 4) : (base + count * 4);
        }
    }
    ADVANCE_AND_DISPATCH();

handle_VstmS:
    CHECK_COND();
    {
        u32 count = inst->vfp.sn;
        u32 first_reg = inst->vfp.sd;
        bool writeback = inst->vfp.flags & 1;
        bool decrement = inst->vfp.flags & 2;
        u32 base = state_.regs[inst->vfp.rn];
        u32 addr = decrement ? (base - count * 4) : base;

        for (u32 i = 0; i < count; i++) {
            MemWrite32(addr, VFP_S_READ_U32(first_reg + i));
            addr += 4;
        }

        if (writeback) {
            state_.regs[inst->vfp.rn] = decrement ? (base - count * 4) : (base + count * 4);
        }
    }
    ADVANCE_AND_DISPATCH();

handle_VldmD:
    CHECK_COND();
    {
        u32 count = inst->vfp.sn;
        u32 first_reg = inst->vfp.sd;
        bool writeback = inst->vfp.flags & 1;
        bool decrement = inst->vfp.flags & 2;
        u32 base = state_.regs[inst->vfp.rn];
        u32 addr = decrement ? (base - inst->vfp.offset) : base;

        for (u32 i = 0; i < count; i++) {
            state_.vfp_regs[(first_reg + i) * 2] = MemRead32(addr);
            state_.vfp_regs[(first_reg + i) * 2 + 1] = MemRead32(addr + 4);
            addr += 8;
        }

        if (writeback) {
            state_.regs[inst->vfp.rn] = decrement ? (base - inst->vfp.offset) : (base + inst->vfp.offset);
        }
    }
    ADVANCE_AND_DISPATCH();

handle_VstmD:
    CHECK_COND();
    {
        u32 count = inst->vfp.sn;
        u32 first_reg = inst->vfp.sd;
        bool writeback = inst->vfp.flags & 1;
        bool decrement = inst->vfp.flags & 2;
        u32 base = state_.regs[inst->vfp.rn];
        u32 addr = decrement ? (base - inst->vfp.offset) : base;

        for (u32 i = 0; i < count; i++) {
            MemWrite32(addr, state_.vfp_regs[(first_reg + i) * 2]);
            MemWrite32(addr + 4, state_.vfp_regs[(first_reg + i) * 2 + 1]);
            addr += 8;
        }

        if (writeback) {
            state_.regs[inst->vfp.rn] = decrement ? (base - inst->vfp.offset) : (base + inst->vfp.offset);
        }
    }
    ADVANCE_AND_DISPATCH();

#undef VFP_S_READ_U32
#undef VFP_S_WRITE_U32
