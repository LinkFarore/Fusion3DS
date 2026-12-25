//! what each instruction costs in Azahar's ticks, so recompiled code keeps the same time as its JIT and interpreter
//! the tables are generated from Azahar's src/core/arm/dynarmic/arm_tick_counts.cpp (GPLv2 or later)
//! run tools/recompiler/update-ticks.py after merging an Azahar release that changes that file

use std::sync::OnceLock;

use Cost::*;

#[derive(Clone, Copy)]
enum Cost {
    Fixed(u32),
    /// a flag field picks one of two costs
    Flag(char, u32, u32),
    Data,
    DataShifted,
    Move,
    LoadImm,
    LoadLiteral,
    LoadReg,
    StoreReg,
    Multiple,
    VfpTransfer,
    /// a branch through a register, a return when it's lr
    Indirect,
    Status,
}

/// refilling the pipeline after a write to pc nothing predicts
const FLUSH: u32 = 7;
const INDIRECT_BRANCH: u32 = 4;

struct Matcher {
    pattern: &'static [u8],
    mask: u32,
    expect: u32,
    cost: Cost,
}

impl Matcher {
    fn new(pattern: &'static str, cost: Cost) -> Matcher {
        let pattern = pattern.as_bytes();
        let bits = |wanted: &[u8]| pattern.iter().fold(0, |bits, c| bits << 1 | wanted.contains(c) as u32);
        Matcher { pattern, mask: bits(b"01"), expect: bits(b"1"), cost }
    }

    /// the bits a letter marks, packed together
    fn field(&self, op: u32, letter: char) -> u32 {
        let width = self.pattern.len();
        self.pattern
            .iter()
            .enumerate()
            .filter(|(_, c)| **c == letter as u8)
            .fold(0, |value, (i, _)| value << 1 | (op >> (width - 1 - i)) & 1)
    }

    fn cost(&self, op: u32) -> u32 {
        let get = |letter| self.field(op, letter);
        let unshifted = || get('v') == 0 && get('r') == 0;
        match self.cost {
            Fixed(cost) => cost,
            Flag(letter, set, clear) => if get(letter) != 0 { set } else { clear },
            Data => if get('d') == 15 { FLUSH } else { 1 },
            DataShifted => if get('d') == 15 { FLUSH + 1 } else { 2 },
            Move => if get('d') == 15 && !(get('m') == 14 && unshifted()) { FLUSH } else { 1 },
            LoadImm => if get('t') == 15 && get('n') != 13 { FLUSH - 1 } else { 1 },
            LoadLiteral => if get('t') == 15 { FLUSH - 1 } else { 1 },
            LoadReg if get('t') == 15 => FLUSH - 1,
            LoadReg | StoreReg => if unshifted() { 1 } else { 2 },
            Multiple => 1 + get('x').count_ones() / 2,
            VfpTransfer if get('p') == 0 && get('u') == 0 => 2,
            VfpTransfer if get('p') == 1 && get('w') == 0 => 1,
            VfpTransfer => 1 + get('v') / 2,
            Indirect => if get('m') == 14 { 1 } else { INDIRECT_BRANCH },
            Status => if get('m') == 0b1000 { 1 } else { 4 },
        }
    }
}

fn cost_in(matchers: &[Matcher], op: u32) -> u32 {
    matchers.iter().find(|matcher| op & matcher.mask == matcher.expect).map_or(1, |matcher| matcher.cost(op))
}

/// the ticks an ARM instruction costs
pub fn arm(op: u32) -> u32 {
    static MATCHERS: OnceLock<Vec<Matcher>> = OnceLock::new();
    cost_in(MATCHERS.get_or_init(|| ARM.iter().map(|&(pattern, cost)| Matcher::new(pattern, cost)).collect()), op)
}

/// the ticks a 16 bit Thumb instruction costs, bl and blx pairs always cost 1
pub fn thumb(op: u16) -> u32 {
    static MATCHERS: OnceLock<Vec<Matcher>> = OnceLock::new();
    cost_in(MATCHERS.get_or_init(|| THUMB.iter().map(|&(pattern, cost)| Matcher::new(pattern, cost)).collect()), op as u32)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn costs_match_azahar() {
        assert_eq!(arm(0xE12F_FF1E), 1); // bx lr
        assert_eq!(arm(0xE12F_FF13), 4); // bx r3
        assert_eq!(arm(0xE8BD_80F0), 3); // pop {r4-r7, pc}
        assert_eq!(arm(0xE1A0_F00E), 1); // mov pc, lr
        assert_eq!(arm(0xE1A0_F003), 7); // mov pc, r3
        assert_eq!(arm(0xE790_0101), 2); // ldr r0, [r0, r1, lsl #2]
        assert_eq!(arm(0xE790_0001), 1); // ldr r0, [r0, r1]
        assert_eq!(arm(0xEE80_0A81), 15); // vdiv.f32 s0, s1, s2
        assert_eq!(arm(0xEF00_0028), 8); // svc 0x28
        assert_eq!(thumb(0x4770), 1); // bx lr
        assert_eq!(thumb(0xB5F0), 3); // push {r4-r7, lr}
    }
}

#[rustfmt::skip]
const ARM: &[(&str, Cost)] = &[
    ("1111101hvvvvvvvvvvvvvvvvvvvvvvvv", Fixed(1)), // BLX (imm)
    ("cccc000100101111111111110011mmmm", Fixed(2)), // BLX (reg)
    ("cccc1010vvvvvvvvvvvvvvvvvvvvvvvv", Fixed(1)), // B
    ("cccc1011vvvvvvvvvvvvvvvvvvvvvvvv", Fixed(1)), // BL
    ("cccc000100101111111111110001mmmm", Indirect), // BX
    ("cccc000100101111111111110010mmmm", Fixed(1)), // BXJ
    ("cccc11101-00--------101z-0-0----", Flag('z', 29, 15)), // VDIV
    ("cccc11101-110001----101z11-0----", Flag('z', 29, 15)), // VSQRT
    ("cccc1110------------101z---0----", Flag('z', 2, 1)), // VFP DP op
    ("cccc110pu-w---------101-vvvvvvvv", VfpTransfer), // VFP load/store
    ("cccc1110ooooNNNNDDDDppppooo0MMMM", Fixed(1)), // CDP
    ("cccc110pudw1nnnnDDDDppppvvvvvvvv", Fixed(1)), // LDC
    ("cccc1110ooo0NNNNttttppppooo1MMMM", Fixed(2)), // MCR
    ("cccc11000100uuuuttttppppooooMMMM", Fixed(2)), // MCRR
    ("cccc1110ooo1NNNNttttppppooo1MMMM", Fixed(2)), // MRC
    ("cccc11000101uuuuttttppppooooMMMM", Fixed(2)), // MRRC
    ("cccc110pudw0nnnnDDDDppppvvvvvvvv", Fixed(1)), // STC
    ("cccc0010101Snnnnddddrrrrvvvvvvvv", Data), // ADC (imm)
    ("cccc0000101Snnnnddddvvvvvrr0mmmm", Data), // ADC (reg)
    ("cccc0000101Snnnnddddssss0rr1mmmm", DataShifted), // ADC (rsr)
    ("cccc0010100Snnnnddddrrrrvvvvvvvv", Data), // ADD (imm)
    ("cccc0000100Snnnnddddvvvvvrr0mmmm", Data), // ADD (reg)
    ("cccc0000100Snnnnddddssss0rr1mmmm", DataShifted), // ADD (rsr)
    ("cccc0010000Snnnnddddrrrrvvvvvvvv", Data), // AND (imm)
    ("cccc0000000Snnnnddddvvvvvrr0mmmm", Data), // AND (reg)
    ("cccc0000000Snnnnddddssss0rr1mmmm", DataShifted), // AND (rsr)
    ("cccc0011110Snnnnddddrrrrvvvvvvvv", Data), // BIC (imm)
    ("cccc0001110Snnnnddddvvvvvrr0mmmm", Data), // BIC (reg)
    ("cccc0001110Snnnnddddssss0rr1mmmm", DataShifted), // BIC (rsr)
    ("cccc00110111nnnn0000rrrrvvvvvvvv", Data), // CMN (imm)
    ("cccc00010111nnnn0000vvvvvrr0mmmm", Data), // CMN (reg)
    ("cccc00010111nnnn0000ssss0rr1mmmm", DataShifted), // CMN (rsr)
    ("cccc00110101nnnn0000rrrrvvvvvvvv", Data), // CMP (imm)
    ("cccc00010101nnnn0000vvvvvrr0mmmm", Data), // CMP (reg)
    ("cccc00010101nnnn0000ssss0rr1mmmm", DataShifted), // CMP (rsr)
    ("cccc0010001Snnnnddddrrrrvvvvvvvv", Data), // EOR (imm)
    ("cccc0000001Snnnnddddvvvvvrr0mmmm", Data), // EOR (reg)
    ("cccc0000001Snnnnddddssss0rr1mmmm", DataShifted), // EOR (rsr)
    ("cccc0011101S0000ddddrrrrvvvvvvvv", Data), // MOV (imm)
    ("cccc0001101S0000ddddvvvvvrr0mmmm", Move), // MOV (reg)
    ("cccc0001101S0000ddddssss0rr1mmmm", DataShifted), // MOV (rsr)
    ("cccc0011111S0000ddddrrrrvvvvvvvv", Data), // MVN (imm)
    ("cccc0001111S0000ddddvvvvvrr0mmmm", Data), // MVN (reg)
    ("cccc0001111S0000ddddssss0rr1mmmm", DataShifted), // MVN (rsr)
    ("cccc0011100Snnnnddddrrrrvvvvvvvv", Data), // ORR (imm)
    ("cccc0001100Snnnnddddvvvvvrr0mmmm", Data), // ORR (reg)
    ("cccc0001100Snnnnddddssss0rr1mmmm", DataShifted), // ORR (rsr)
    ("cccc0010011Snnnnddddrrrrvvvvvvvv", Data), // RSB (imm)
    ("cccc0000011Snnnnddddvvvvvrr0mmmm", Data), // RSB (reg)
    ("cccc0000011Snnnnddddssss0rr1mmmm", DataShifted), // RSB (rsr)
    ("cccc0010111Snnnnddddrrrrvvvvvvvv", Data), // RSC (imm)
    ("cccc0000111Snnnnddddvvvvvrr0mmmm", Data), // RSC (reg)
    ("cccc0000111Snnnnddddssss0rr1mmmm", DataShifted), // RSC (rsr)
    ("cccc0010110Snnnnddddrrrrvvvvvvvv", Data), // SBC (imm)
    ("cccc0000110Snnnnddddvvvvvrr0mmmm", Data), // SBC (reg)
    ("cccc0000110Snnnnddddssss0rr1mmmm", DataShifted), // SBC (rsr)
    ("cccc0010010Snnnnddddrrrrvvvvvvvv", Data), // SUB (imm)
    ("cccc0000010Snnnnddddvvvvvrr0mmmm", Data), // SUB (reg)
    ("cccc0000010Snnnnddddssss0rr1mmmm", DataShifted), // SUB (rsr)
    ("cccc00110011nnnn0000rrrrvvvvvvvv", Data), // TEQ (imm)
    ("cccc00010011nnnn0000vvvvvrr0mmmm", Data), // TEQ (reg)
    ("cccc00010011nnnn0000ssss0rr1mmmm", DataShifted), // TEQ (rsr)
    ("cccc00110001nnnn0000rrrrvvvvvvvv", Data), // TST (imm)
    ("cccc00010001nnnn0000vvvvvrr0mmmm", Data), // TST (reg)
    ("cccc00010001nnnn0000ssss0rr1mmmm", DataShifted), // TST (rsr)
    ("cccc00010010vvvvvvvvvvvv0111vvvv", Fixed(8)), // BKPT
    ("cccc1111vvvvvvvvvvvvvvvvvvvvvvvv", Fixed(8)), // SVC
    ("111001111111------------1111----", Fixed(8)), // UDF
    ("cccc011010101111ddddrr000111mmmm", Fixed(1)), // SXTB
    ("cccc011010001111ddddrr000111mmmm", Fixed(1)), // SXTB16
    ("cccc011010111111ddddrr000111mmmm", Fixed(1)), // SXTH
    ("cccc01101010nnnnddddrr000111mmmm", Fixed(1)), // SXTAB
    ("cccc01101000nnnnddddrr000111mmmm", Fixed(1)), // SXTAB16
    ("cccc01101011nnnnddddrr000111mmmm", Fixed(1)), // SXTAH
    ("cccc011011101111ddddrr000111mmmm", Fixed(1)), // UXTB
    ("cccc011011001111ddddrr000111mmmm", Fixed(1)), // UXTB16
    ("cccc011011111111ddddrr000111mmmm", Fixed(1)), // UXTH
    ("cccc01101110nnnnddddrr000111mmmm", Fixed(1)), // UXTAB
    ("cccc01101100nnnnddddrr000111mmmm", Fixed(1)), // UXTAB16
    ("cccc01101111nnnnddddrr000111mmmm", Fixed(1)), // UXTAH
    ("11110101uz01nnnn1111iiiiiiiiiiii", Fixed(1)), // PLD (imm)
    ("11110111uz01nnnn1111iiiiitt0mmmm", Fixed(1)), // PLD (reg)
    ("----0011001000001111000000000100", Fixed(1)), // SEV
    ("----0011001000001111000000000010", Fixed(1)), // WFE
    ("----0011001000001111000000000011", Fixed(1)), // WFI
    ("----0011001000001111000000000001", Fixed(1)), // YIELD
    ("11110101011111111111000000011111", Fixed(1)), // CLREX
    ("cccc00010000nnnntttt00001001uuuu", Fixed(4)), // SWP
    ("cccc00010100nnnntttt00001001uuuu", Fixed(4)), // SWPB
    ("cccc00011000nnnndddd11111001mmmm", Fixed(2)), // STREX
    ("cccc00011001nnnndddd111110011111", Fixed(2)), // LDREX
    ("cccc00011010nnnndddd11111001mmmm", Fixed(2)), // STREXD
    ("cccc00011011nnnndddd111110011111", Fixed(2)), // LDREXD
    ("cccc00011100nnnndddd11111001mmmm", Fixed(2)), // STREXB
    ("cccc00011101nnnndddd111110011111", Fixed(2)), // LDREXB
    ("cccc00011110nnnndddd11111001mmmm", Fixed(2)), // STREXH
    ("cccc00011111nnnndddd111110011111", Fixed(2)), // LDREXH
    ("----0100-111--------------------", Fixed(1)), // LDRBT (A1)
    ("----0110-111---------------0----", Fixed(1)), // LDRBT (A2)
    ("----0100-011--------------------", Fixed(1)), // LDRT (A1)
    ("----0110-011---------------0----", Fixed(1)), // LDRT (A2)
    ("----0100-110--------------------", Fixed(1)), // STRBT (A1)
    ("----0110-110---------------0----", Fixed(1)), // STRBT (A2)
    ("----0100-010--------------------", Fixed(1)), // STRT (A1)
    ("----0110-010---------------0----", Fixed(1)), // STRT (A2)
    ("cccc0101u0011111ttttvvvvvvvvvvvv", LoadLiteral), // LDR (lit)
    ("cccc010pu0w1nnnnttttvvvvvvvvvvvv", LoadImm), // LDR (imm)
    ("cccc011pu0w1nnnnttttvvvvvrr0mmmm", LoadReg), // LDR (reg)
    ("cccc0101u1011111ttttvvvvvvvvvvvv", LoadLiteral), // LDRB (lit)
    ("cccc010pu1w1nnnnttttvvvvvvvvvvvv", LoadImm), // LDRB (imm)
    ("cccc011pu1w1nnnnttttvvvvvrr0mmmm", LoadReg), // LDRB (reg)
    ("cccc0001u1001111ttttvvvv1101vvvv", Fixed(1)), // LDRD (lit)
    ("cccc000pu1w0nnnnttttvvvv1101vvvv", Fixed(1)), // LDRD (imm)
    ("cccc000pu0w0nnnntttt00001101mmmm", Fixed(1)), // LDRD (reg)
    ("cccc000pu1w11111ttttvvvv1011vvvv", LoadLiteral), // LDRH (lit)
    ("cccc000pu1w1nnnnttttvvvv1011vvvv", LoadLiteral), // LDRH (imm)
    ("cccc000pu0w1nnnntttt00001011mmmm", LoadLiteral), // LDRH (reg)
    ("cccc0001u1011111ttttvvvv1101vvvv", LoadLiteral), // LDRSB (lit)
    ("cccc000pu1w1nnnnttttvvvv1101vvvv", LoadLiteral), // LDRSB (imm)
    ("cccc000pu0w1nnnntttt00001101mmmm", LoadLiteral), // LDRSB (reg)
    ("cccc0001u1011111ttttvvvv1111vvvv", LoadLiteral), // LDRSH (lit)
    ("cccc000pu1w1nnnnttttvvvv1111vvvv", LoadLiteral), // LDRSH (imm)
    ("cccc000pu0w1nnnntttt00001111mmmm", LoadLiteral), // LDRSH (reg)
    ("cccc010pu0w0nnnnttttvvvvvvvvvvvv", Fixed(1)), // STR (imm)
    ("cccc011pu0w0nnnnttttvvvvvrr0mmmm", StoreReg), // STR (reg)
    ("cccc010pu1w0nnnnttttvvvvvvvvvvvv", Fixed(1)), // STRB (imm)
    ("cccc011pu1w0nnnnttttvvvvvrr0mmmm", StoreReg), // STRB (reg)
    ("cccc000pu1w0nnnnttttvvvv1111vvvv", Fixed(1)), // STRD (imm)
    ("cccc000pu0w0nnnntttt00001111mmmm", Fixed(1)), // STRD (reg)
    ("cccc000pu1w0nnnnttttvvvv1011vvvv", Fixed(1)), // STRH (imm)
    ("cccc000pu0w0nnnntttt00001011mmmm", Fixed(1)), // STRH (reg)
    ("cccc100010w1nnnnxxxxxxxxxxxxxxxx", Multiple), // LDM
    ("cccc100000w1nnnnxxxxxxxxxxxxxxxx", Multiple), // LDMDA
    ("cccc100100w1nnnnxxxxxxxxxxxxxxxx", Multiple), // LDMDB
    ("cccc100110w1nnnnxxxxxxxxxxxxxxxx", Multiple), // LDMIB
    ("----100--101--------------------", Fixed(1)), // LDM (usr reg)
    ("----100--1-1----1---------------", Fixed(1)), // LDM (exce ret)
    ("cccc100010w0nnnnxxxxxxxxxxxxxxxx", Multiple), // STM
    ("cccc100000w0nnnnxxxxxxxxxxxxxxxx", Multiple), // STMDA
    ("cccc100100w0nnnnxxxxxxxxxxxxxxxx", Multiple), // STMDB
    ("cccc100110w0nnnnxxxxxxxxxxxxxxxx", Multiple), // STMIB
    ("----100--100--------------------", Fixed(1)), // STM (usr reg)
    ("cccc000101101111dddd11110001mmmm", Fixed(1)), // CLZ
    ("----0011001000001111000000000000", Fixed(1)), // NOP
    ("cccc01101000nnnndddd11111011mmmm", Fixed(1)), // SEL
    ("cccc01111000dddd1111mmmm0001nnnn", Fixed(1)), // USAD8
    ("cccc01111000ddddaaaammmm0001nnnn", Fixed(1)), // USADA8
    ("cccc01101000nnnnddddvvvvv001mmmm", Fixed(1)), // PKHBT
    ("cccc01101000nnnnddddvvvvv101mmmm", Fixed(1)), // PKHTB
    ("cccc011010111111dddd11110011mmmm", Fixed(1)), // REV
    ("cccc011010111111dddd11111011mmmm", Fixed(1)), // REV16
    ("cccc011011111111dddd11111011mmmm", Fixed(1)), // REVSH
    ("cccc0110101vvvvvddddvvvvvr01nnnn", Fixed(1)), // SSAT
    ("cccc01101010vvvvdddd11110011nnnn", Fixed(1)), // SSAT16
    ("cccc0110111vvvvvddddvvvvvr01nnnn", Fixed(1)), // USAT
    ("cccc01101110vvvvdddd11110011nnnn", Fixed(1)), // USAT16
    ("cccc0000001Sddddaaaammmm1001nnnn", Flag('S', 5, 2)), // MLA
    ("cccc0000000Sdddd0000mmmm1001nnnn", Flag('S', 5, 2)), // MUL
    ("cccc0000111Sddddaaaammmm1001nnnn", Flag('S', 6, 3)), // SMLAL
    ("cccc0000110Sddddaaaammmm1001nnnn", Flag('S', 6, 3)), // SMULL
    ("cccc00000100ddddaaaammmm1001nnnn", Fixed(3)), // UMAAL
    ("cccc0000101Sddddaaaammmm1001nnnn", Flag('S', 6, 3)), // UMLAL
    ("cccc0000100Sddddaaaammmm1001nnnn", Flag('S', 6, 3)), // UMULL
    ("cccc00010100ddddaaaammmm1xy0nnnn", Fixed(2)), // SMLALXY
    ("cccc00010000ddddaaaammmm1xy0nnnn", Fixed(1)), // SMLAXY
    ("cccc00010110dddd0000mmmm1xy0nnnn", Fixed(1)), // SMULXY
    ("cccc00010010ddddaaaammmm1y00nnnn", Fixed(1)), // SMLAWY
    ("cccc00010010dddd0000mmmm1y10nnnn", Fixed(1)), // SMULWY
    ("cccc01110101dddd1111mmmm00R1nnnn", Fixed(2)), // SMMUL
    ("cccc01110101ddddaaaammmm00R1nnnn", Fixed(2)), // SMMLA
    ("cccc01110101ddddaaaammmm11R1nnnn", Fixed(2)), // SMMLS
    ("cccc01110000ddddaaaammmm00M1nnnn", Fixed(2)), // SMLAD
    ("cccc01110100ddddaaaammmm00M1nnnn", Fixed(2)), // SMLALD
    ("cccc01110000ddddaaaammmm01M1nnnn", Fixed(2)), // SMLSD
    ("cccc01110100ddddaaaammmm01M1nnnn", Fixed(2)), // SMLSLD
    ("cccc01110000dddd1111mmmm00M1nnnn", Fixed(2)), // SMUAD
    ("cccc01110000dddd1111mmmm01M1nnnn", Fixed(2)), // SMUSD
    ("cccc01100001nnnndddd11111001mmmm", Fixed(1)), // SADD8
    ("cccc01100001nnnndddd11110001mmmm", Fixed(1)), // SADD16
    ("cccc01100001nnnndddd11110011mmmm", Fixed(1)), // SASX
    ("cccc01100001nnnndddd11110101mmmm", Fixed(1)), // SSAX
    ("cccc01100001nnnndddd11111111mmmm", Fixed(1)), // SSUB8
    ("cccc01100001nnnndddd11110111mmmm", Fixed(1)), // SSUB16
    ("cccc01100101nnnndddd11111001mmmm", Fixed(1)), // UADD8
    ("cccc01100101nnnndddd11110001mmmm", Fixed(1)), // UADD16
    ("cccc01100101nnnndddd11110011mmmm", Fixed(1)), // UASX
    ("cccc01100101nnnndddd11110101mmmm", Fixed(1)), // USAX
    ("cccc01100101nnnndddd11111111mmmm", Fixed(1)), // USUB8
    ("cccc01100101nnnndddd11110111mmmm", Fixed(1)), // USUB16
    ("cccc01100010nnnndddd11111001mmmm", Fixed(1)), // QADD8
    ("cccc01100010nnnndddd11110001mmmm", Fixed(1)), // QADD16
    ("cccc01100010nnnndddd11110011mmmm", Fixed(1)), // QASX
    ("cccc01100010nnnndddd11110101mmmm", Fixed(1)), // QSAX
    ("cccc01100010nnnndddd11111111mmmm", Fixed(1)), // QSUB8
    ("cccc01100010nnnndddd11110111mmmm", Fixed(1)), // QSUB16
    ("cccc01100110nnnndddd11111001mmmm", Fixed(1)), // UQADD8
    ("cccc01100110nnnndddd11110001mmmm", Fixed(1)), // UQADD16
    ("cccc01100110nnnndddd11110011mmmm", Fixed(1)), // UQASX
    ("cccc01100110nnnndddd11110101mmmm", Fixed(1)), // UQSAX
    ("cccc01100110nnnndddd11111111mmmm", Fixed(1)), // UQSUB8
    ("cccc01100110nnnndddd11110111mmmm", Fixed(1)), // UQSUB16
    ("cccc01100011nnnndddd11111001mmmm", Fixed(1)), // SHADD8
    ("cccc01100011nnnndddd11110001mmmm", Fixed(1)), // SHADD16
    ("cccc01100011nnnndddd11110011mmmm", Fixed(1)), // SHASX
    ("cccc01100011nnnndddd11110101mmmm", Fixed(1)), // SHSAX
    ("cccc01100011nnnndddd11111111mmmm", Fixed(1)), // SHSUB8
    ("cccc01100011nnnndddd11110111mmmm", Fixed(1)), // SHSUB16
    ("cccc01100111nnnndddd11111001mmmm", Fixed(1)), // UHADD8
    ("cccc01100111nnnndddd11110001mmmm", Fixed(1)), // UHADD16
    ("cccc01100111nnnndddd11110011mmmm", Fixed(1)), // UHASX
    ("cccc01100111nnnndddd11110101mmmm", Fixed(1)), // UHSAX
    ("cccc01100111nnnndddd11111111mmmm", Fixed(1)), // UHSUB8
    ("cccc01100111nnnndddd11110111mmmm", Fixed(1)), // UHSUB16
    ("cccc00010000nnnndddd00000101mmmm", Fixed(1)), // QADD
    ("cccc00010010nnnndddd00000101mmmm", Fixed(1)), // QSUB
    ("cccc00010100nnnndddd00000101mmmm", Fixed(1)), // QDADD
    ("cccc00010110nnnndddd00000101mmmm", Fixed(1)), // QDSUB
    ("111100010000---00000000---0-----", Fixed(1)), // CPS
    ("1111000100000001000000e000000000", Fixed(1)), // SETEND
    ("cccc000100001111dddd000000000000", Fixed(1)), // MRS
    ("cccc00110010mmmm1111rrrrvvvvvvvv", Status), // MSR (imm)
    ("cccc00010010mmmm111100000000nnnn", Status), // MSR (reg)
    ("1111100--0-1----0000101000000000", Fixed(9)), // RFE
    ("1111100--1-0110100000101000-----", Fixed(1)), // SRS
];

#[rustfmt::skip]
const THUMB: &[(&str, Cost)] = &[
    ("00000vvvvvmmmddd", Fixed(1)), // LSL (imm)
    ("00001vvvvvmmmddd", Fixed(1)), // LSR (imm)
    ("00010vvvvvmmmddd", Fixed(1)), // ASR (imm)
    ("0001100mmmnnnddd", Fixed(1)), // ADD (reg, T1)
    ("0001101mmmnnnddd", Fixed(1)), // SUB (reg)
    ("0001110vvvnnnddd", Fixed(1)), // ADD (imm, T1)
    ("0001111vvvnnnddd", Fixed(1)), // SUB (imm, T1)
    ("00100dddvvvvvvvv", Fixed(1)), // MOV (imm)
    ("00101nnnvvvvvvvv", Fixed(1)), // CMP (imm)
    ("00110dddvvvvvvvv", Fixed(1)), // ADD (imm, T2)
    ("00111dddvvvvvvvv", Fixed(1)), // SUB (imm, T2)
    ("0100000000mmmddd", Fixed(1)), // AND (reg)
    ("0100000001mmmddd", Fixed(1)), // EOR (reg)
    ("0100000010mmmddd", Fixed(1)), // LSL (reg)
    ("0100000011mmmddd", Fixed(1)), // LSR (reg)
    ("0100000100mmmddd", Fixed(1)), // ASR (reg)
    ("0100000101mmmddd", Fixed(1)), // ADC (reg)
    ("0100000110mmmddd", Fixed(1)), // SBC (reg)
    ("0100000111sssddd", Fixed(1)), // ROR (reg)
    ("0100001000mmmnnn", Fixed(1)), // TST (reg)
    ("0100001001nnnddd", Fixed(1)), // RSB (imm)
    ("0100001010mmmnnn", Fixed(1)), // CMP (reg, T1)
    ("0100001011mmmnnn", Fixed(1)), // CMN (reg)
    ("0100001100mmmddd", Fixed(1)), // ORR (reg)
    ("0100001101nnnddd", Fixed(2)), // MUL (reg)
    ("0100001110mmmddd", Fixed(1)), // BIC (reg)
    ("0100001111mmmddd", Fixed(1)), // MVN (reg)
    ("01000100Dmmmmddd", Fixed(1)), // ADD (reg, T2)
    ("01000101Nmmmmnnn", Fixed(1)), // CMP (reg, T2)
    ("01000110Dmmmmddd", Fixed(1)), // MOV (reg)
    ("01001tttvvvvvvvv", Fixed(1)), // LDR (literal)
    ("0101000mmmnnnttt", Fixed(1)), // STR (reg)
    ("0101001mmmnnnttt", Fixed(1)), // STRH (reg)
    ("0101010mmmnnnttt", Fixed(1)), // STRB (reg)
    ("0101011mmmnnnttt", Fixed(1)), // LDRSB (reg)
    ("0101100mmmnnnttt", Fixed(1)), // LDR (reg)
    ("0101101mmmnnnttt", Fixed(1)), // LDRH (reg)
    ("0101110mmmnnnttt", Fixed(1)), // LDRB (reg)
    ("0101111mmmnnnttt", Fixed(1)), // LDRSH (reg)
    ("01100vvvvvnnnttt", Fixed(1)), // STR (imm, T1)
    ("01101vvvvvnnnttt", Fixed(1)), // LDR (imm, T1)
    ("01110vvvvvnnnttt", Fixed(1)), // STRB (imm)
    ("01111vvvvvnnnttt", Fixed(1)), // LDRB (imm)
    ("10000vvvvvnnnttt", Fixed(1)), // STRH (imm)
    ("10001vvvvvnnnttt", Fixed(1)), // LDRH (imm)
    ("10010tttvvvvvvvv", Fixed(1)), // STR (imm, T2)
    ("10011tttvvvvvvvv", Fixed(1)), // LDR (imm, T2)
    ("10100dddvvvvvvvv", Fixed(1)), // ADR
    ("10101dddvvvvvvvv", Fixed(1)), // ADD (SP plus imm, T1)
    ("101100000vvvvvvv", Fixed(1)), // ADD (SP plus imm, T2)
    ("101100001vvvvvvv", Fixed(1)), // SUB (SP minus imm)
    ("10111111--------", Fixed(1)), // NOP
    ("1011001000mmmddd", Fixed(1)), // SXTH
    ("1011001001mmmddd", Fixed(1)), // SXTB
    ("1011001010mmmddd", Fixed(1)), // UXTH
    ("1011001011mmmddd", Fixed(1)), // UXTB
    ("1011010xxxxxxxxx", Multiple), // PUSH
    ("1011110xxxxxxxxx", Multiple), // POP
    ("101101100101x000", Fixed(1)), // SETEND
    ("10110110011m0aif", Fixed(1)), // CPS
    ("1011101000mmmddd", Fixed(1)), // REV
    ("1011101001mmmddd", Fixed(1)), // REV16
    ("1011101011mmmddd", Fixed(1)), // REVSH
    ("10111110xxxxxxxx", Fixed(8)), // BKPT
    ("11000nnnxxxxxxxx", Multiple), // STMIA
    ("11001nnnxxxxxxxx", Multiple), // LDMIA
    ("010001110mmmm000", Indirect), // BX
    ("010001111mmmm000", Fixed(2)), // BLX (reg)
    ("11011110--------", Fixed(8)), // UDF
    ("11011111xxxxxxxx", Fixed(8)), // SVC
    ("1101ccccvvvvvvvv", Fixed(1)), // B (T1)
    ("11100vvvvvvvvvvv", Fixed(1)), // B (T2)
];
