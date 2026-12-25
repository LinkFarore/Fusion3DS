import re
from pathlib import Path
here=Path(__file__).resolve().parent
s=(here/'../../src/core/arm/dynarmic/arm_tick_counts.cpp').read_text()
def table(name):
    a=s.index('const std::array '+name); b=s.index('\n};',a)
    out=[]
    for m in re.finditer(r'INST\("([^"]*)",\s*"([^"]*)",\s*(.*?)\)(?:\s*//.*)?$',s[a:b],re.M):
        n,p,c=m.groups(); c=c.strip()
        if c.startswith('(') and c.endswith(')') and c[1:-1].isdigit(): c=c[1:-1]
        t=re.match(r'\(i\.template Get<"(.)">\(\) \? (\d+) : (\d+)\)$',c)
        if c.isdigit(): k=f'Fixed({c})'
        elif t: k=f"Flag('{t[1]}', {t[2]}, {t[3]})"
        elif 'indirect_branch_cycles' in c: k='Indirect'
        elif '0b1000' in c: k='Status'
        else: k={'DataProcessing_imm(i)':'Data','DataProcessing_reg(i)':'Data','DataProcessing_rsr(i)':'DataShifted','MovReg(i)':'Move','Load_imm(i)':'LoadImm','Load_lit(i)':'LoadLiteral','Load_reg(i)':'LoadReg','Load_reg_noshift(i)':'LoadLiteral','Store_imm(i)':'Fixed(1)','Store_reg(i)':'StoreReg','Store_reg_noshift(i)':'Fixed(1)','LoadStoreMultiple(i)':'Multiple','VfpLoadStore(i)':'VfpTransfer'}[c]
        out.append(f'    ("{p}", {k}), // {n}')
    n=s[a:b].count('INST('); assert n==len(out),(name,n,len(out))
    return '\n'.join(out)
r='''//! what each instruction costs in Azahar's ticks, so recompiled code keeps the same time as its JIT and interpreter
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
'''+table('arm_matchers')+'''
];

#[rustfmt::skip]
const THUMB: &[(&str, Cost)] = &[
'''+table('thumb16_matchers')+'''
];
'''

(here/'src/ticks.rs').write_text(r)
