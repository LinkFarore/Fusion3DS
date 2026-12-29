//! lowers VFPv2 to C following `zakuro-cpu`'s VFP
//! singles as f32 and doubles as f64 rounding once, w/ the host's cpu set to round and flush like fpscr says

use std::fmt::Write;

use super::hoist::{Covered, read, write};
use super::{Scope, words};

macro_rules! emit {
    ($out:expr, $($arg:tt)*) => {
        writeln!($out, $($arg)*).unwrap()
    };
}

fn interpret(out: &mut String, scope: &Scope, a: u32, op: u32) -> bool {
    emit!(out, "    INTERPRET({}, 0x{op:08X}u);", scope.at(a));
    scope.interpreted.borrow_mut().push(a);
    true
}

fn sreg(vd: u32, extra: bool) -> u32 {
    ((vd << 1) | extra as u32) & 31
}

fn dreg(vd: u32, extra: bool) -> u32 {
    ((extra as u32) << 4) | vd
}

/// a reg of either size as C, doubles take the two singles at 2N
fn get(double: bool, register: u32) -> String {
    if double { format!("vfp_d(ctx, {})", register & 15) } else { format!("vfp_s(ctx, {register})") }
}

fn set(double: bool, register: u32, value: &str) -> String {
    if double { format!("vfp_set_d(ctx, {}, {value});", register & 15) } else { format!("vfp_set_s(ctx, {register}, {value});") }
}

/// expression as ARM has it when it's a NaN, operation numbers the math like vfp_vector does, b is its other operand
fn result(double: bool, operation: u32, expression: &str, a: &str, acc: &str) -> String {
    let size = if double { 'd' } else { 's' };
    format!("vfp_result_{size}(*ctx->fpscr, {operation}, {expression}, {a}, b, {acc})")
}

/// writes body, or the loop over a short vector when fpscr says so (only a dest past the first bank can)
/// operation numbers the math like vfp_vector does, regs are d, n and m
fn scalar(out: &mut String, double: bool, operation: u32, registers: (u32, u32, u32), body: &str) -> bool {
    let (d, n, m) = registers;
    let bank = if double { 4 } else { 8 };
    if d < bank {
        emit!(out, "    {{ {body} }}");
    } else {
        emit!(
            out,
            "    if (UNLIKELY(*ctx->fpscr & FPSCR_LEN)) vfp_vector(ctx, {operation}, {}, {d}, {n}, {m}); else {{ {body} }}",
            double as u8
        );
    }
    true
}

/// cdp space of coprocs 10 and 11, the math, unary ops, compares and conversions
pub fn data_processing(out: &mut String, scope: &Scope, a: u32, op: u32) -> bool {
    let coprocessor = (op >> 8) & 0xF;
    if coprocessor != 10 && coprocessor != 11 {
        return interpret(out, scope, a, op);
    }
    let double = coprocessor == 11;
    let (vd, vn, vm) = ((op >> 12) & 0xF, (op >> 16) & 0xF, op & 0xF);
    let (d_bit, n_bit, m_bit) = (op & (1 << 22) != 0, op & (1 << 7) != 0, op & (1 << 5) != 0);
    let (rd, rn, rm) = if double {
        (dreg(vd, d_bit), dreg(vn, n_bit), dreg(vm, m_bit))
    } else {
        (sreg(vd, d_bit), sreg(vn, n_bit), sreg(vm, m_bit))
    };
    let negate = op & (1 << 6) != 0;
    let (operation, expression) = match ((op >> 20) & 0b1011, negate) {
        (0b0000, false) => (0, if double { "acc + vfp_product_d(a, b)" } else { "acc + vfp_product_s(a, b)" }),
        (0b0000, true) => (1, if double { "acc - vfp_product_d(a, b)" } else { "acc - vfp_product_s(a, b)" }),
        (0b0001, false) => (2, if double { "-acc + vfp_product_d(a, b)" } else { "-acc + vfp_product_s(a, b)" }),
        (0b0001, true) => (3, if double { "-acc - vfp_product_d(a, b)" } else { "-acc - vfp_product_s(a, b)" }),
        (0b0010, false) => (4, "a * b"),
        (0b0010, true) => (5, if double { "-vfp_product_d(a, b)" } else { "-vfp_product_s(a, b)" }),
        (0b0011, false) => (6, "a + b"),
        (0b0011, true) => (7, if double { "vfp_minus_d(a, b)" } else { "vfp_minus_s(a, b)" }),
        (0b1000, false) => (8, "a / b"),
        (0b1011, true) => return extension(out, scope, a, op, double, rd, rm),
        _ => return interpret(out, scope, a, op),
    };
    let kind = if double { "double" } else { "float" };
    // only the multiply accumulates read their dest
    let acc = if operation < 4 { format!(", acc = {}", get(double, rd)) } else { String::new() };
    let body = format!(
        "{kind} a = {}, b = {}{acc}; {}",
        get(double, rn),
        get(double, rm),
        set(double, rd, &result(double, operation, expression, "a", if operation < 4 { "acc" } else { "0" }))
    );
    scalar(out, double, operation, (rd, rn, rm), &body)
}

fn extension(out: &mut String, scope: &Scope, a: u32, op: u32, double: bool, rd: u32, rm: u32) -> bool {
    let top = op & (1 << 7) != 0;
    match ((op >> 16) & 0xF, top) {
        // vmov, vabs, vneg and vsqrt, moves and sign ops leave bits untouched
        // even a double's, which can be two singles reading as a subnormal
        (0b0000 | 0b0001, _) => {
            let second = (op >> 16) & 1 != 0;
            let body = if double {
                let (d, m) = (2 * (rd & 15), 2 * (rm & 15));
                let high = match (second, top) {
                    (false, false) => format!("ctx->vfp[{}]", m + 1),
                    (false, true) => format!("ctx->vfp[{}] & 0x7FFFFFFFu", m + 1),
                    (true, false) => format!("vfp_whole(ctx->vfp[{}] ^ 0x80000000u)", m + 1),
                    (true, true) => String::new(),
                };
                if high.is_empty() {
                    format!("double b = {}; {}", get(true, rm), set(true, rd, &result(true, 12, "sqrt(b)", "b", "0")))
                } else {
                    format!("uint32_t low = ctx->vfp[{m}], high = {high}; ctx->vfp[{d}] = low; ctx->vfp[{}] = high;", d + 1)
                }
            } else {
                match (second, top) {
                    (false, false) => format!("ctx->vfp[{rd}] = ctx->vfp[{rm}];"),
                    (false, true) => format!("ctx->vfp[{rd}] = ctx->vfp[{rm}] & 0x7FFFFFFFu;"),
                    (true, false) => format!("ctx->vfp[{rd}] = vfp_whole(ctx->vfp[{rm}] ^ 0x80000000u);"),
                    (true, true) => {
                        format!("float b = {}; {}", get(false, rm), set(false, rd, &result(false, 12, "sqrtf(b)", "b", "0")))
                    }
                }
            };
            scalar(out, double, 9 + ((second as u32) << 1 | top as u32), (rd, rd, rm), &body)
        }
        // vcmp against a reg or zero, singles compared as doubles
        (0b0100, _) => {
            emit!(out, "    vfp_compare(ctx, {}, {});", get(double, rd), get(double, rm));
            true
        }
        (0b0101, _) => {
            emit!(out, "    vfp_compare(ctx, {}, 0.0);", get(double, rd));
            true
        }
        // vcvt between single and double
        (0b0111, true) => {
            let (vd, vm) = ((op >> 12) & 0xF, op & 0xF);
            let (d_bit, m_bit) = (op & (1 << 22) != 0, op & (1 << 5) != 0);
            if double {
                emit!(out, "    {}", set(false, sreg(vd, d_bit), &format!("vfp_narrow(*ctx->fpscr, {})", get(true, rm))));
            } else {
                emit!(out, "    {}", set(true, dreg(vd, d_bit), &format!("vfp_widen(*ctx->fpscr, {})", get(false, sreg(vm, m_bit)))));
            }
            true
        }
        // vcvt from an int, bit 7 set means signed
        (0b1000, _) => {
            let source = sreg(op & 0xF, op & (1 << 5) != 0);
            let integer = if top { format!("(double)(int32_t)vfp_whole(ctx->vfp[{source}])") } else { format!("(double)vfp_whole(ctx->vfp[{source}])") };
            let value = if double { integer } else { format!("(float){integer}") };
            emit!(out, "    {}", set(double, rd, &value));
            true
        }
        // vcvt to an int rounding toward zero, and vcvtr rounding like fpscr says
        (0b1100 | 0b1101, _) => {
            let source = if double { get(true, rm) } else { format!("(double){}", get(false, rm)) };
            let source = if top { source } else { format!("vfp_rounded({source})") };
            let convert = if (op >> 16) & 1 != 0 { "vfp_to_s32" } else { "vfp_to_u32" };
            let destination = sreg((op >> 12) & 0xF, op & (1 << 22) != 0);
            emit!(out, "    ctx->vfp[{destination}] = vfp_whole({convert}({source}));");
            true
        }
        _ => interpret(out, scope, a, op),
    }
}

/// mrc and mcr space of coprocs 10 and 11, moves between core and VFP regs and to and from fpscr
pub fn register_transfer(out: &mut String, scope: &Scope, a: u32, op: u32) -> bool {
    let coprocessor = (op >> 8) & 0xF;
    let load = op & (1 << 20) != 0;
    let rt = (op >> 12) & 0xF;
    match (coprocessor, (op >> 21) & 7) {
        // vmrs and vmsr on fpscr
        (10 | 11, 7) if (op >> 16) & 0xF == 1 => {
            if !load {
                // it can change how the host has to round, and nothing calculated b4 or after may move across that
                return interpret(out, scope, a, op);
            } else if rt == 15 {
                emit!(out, "    {{ uint32_t f = *ctx->fpscr; ctx->n = f >> 31; ctx->z = (f >> 30) & 1; ctx->c = (f >> 29) & 1; ctx->v = (f >> 28) & 1; }}");
            } else {
                emit!(out, "    ctx->r[{rt}] = *ctx->fpscr;");
            }
            true
        }
        // vmov between a core reg and a single
        (10 | 11, 0) if rt != 15 => {
            let sn = sreg((op >> 16) & 0xF, op & (1 << 7) != 0);
            if load {
                emit!(out, "    ctx->r[{rt}] = ctx->vfp[{sn}];");
            } else {
                emit!(out, "    ctx->vfp[{sn}] = vfp_moved(ctx->r[{rt}]);");
            }
            true
        }
        _ => interpret(out, scope, a, op),
    }
}

/// ldc and stc space of coprocs 10 and 11, vldr, vstr, vldm and vstm, plus moves between two core regs and a double
pub fn load_store(out: &mut String, scope: &Scope, a: u32, op: u32) -> bool {
    let coprocessor = (op >> 8) & 0xF;
    if coprocessor != 10 && coprocessor != 11 {
        return interpret(out, scope, a, op);
    }
    let double = coprocessor == 11;
    if (op >> 21) & 0x7F == 0b110_0010 {
        return move_pair(out, scope, a, op, double);
    }
    let load = op & (1 << 20) != 0;
    let pre = op & (1 << 24) != 0;
    let up = op & (1 << 23) != 0;
    let writeback = op & (1 << 21) != 0;
    let rn = (op >> 16) & 0xF;
    if writeback && rn == 15 {
        return interpret(out, scope, a, op);
    }
    let offset = (op & 0xFF) * 4;
    let (vd, d_bit) = ((op >> 12) & 0xF, op & (1 << 22) != 0);
    let first = if double { dreg(vd, d_bit) } else { sreg(vd, d_bit) };
    let count = if pre && !writeback {
        1
    } else if double {
        (op & 0xFF) / 2
    } else {
        op & 0xFF
    };
    let base = if rn == 15 { scope.at(a + 8) } else { format!("ctx->r[{rn}]") };
    let start = match (up, pre && !writeback) {
        (true, true) => format!("base + 0x{offset:X}u"),
        (true, false) => "base".to_owned(),
        (false, _) => format!("base - 0x{offset:X}u"),
    };
    emit!(out, "    {{ uint32_t base = {base}, p = {start};");
    // a double is two words, the singles at 2N and 2N + 1
    let registers: Vec<String> = (0..count.max(1))
        .flat_map(|i| if double { vec![(first + i) * 2, (first + i) * 2 + 1] } else { vec![first + i] })
        .map(|word| format!("ctx->vfp[{}]", word & 31))
        .collect();
    // vldr and vstr at base plus const, spans off the base can cover them, a word at a time
    let covered: Vec<Option<Covered>> = if pre && !writeback && rn != 15 {
        let at = if up { offset as i32 } else { -(offset as i32) };
        (0..registers.len()).map(|i| scope.access(a, rn, at + 4 * i as i32, 4, !load)).collect()
    } else {
        Vec::new()
    };
    if covered.iter().any(Option::is_some) {
        for (i, (register, covered)) in registers.iter().zip(covered).enumerate() {
            let address = format!("p + {}u", 4 * i);
            if load {
                emit!(out, "    {register} = {};", read(covered, 4, &address));
            } else {
                emit!(out, "    {};", write(covered, 4, &address, register));
            }
        }
    } else {
        words(out, load, &registers);
    }
    if writeback {
        let sign = if up { '+' } else { '-' };
        emit!(out, "    ctx->r[{rn}] = base {sign} 0x{offset:X}u;");
    }
    emit!(out, "    (void)p; }}");
    true
}

/// vmov between two core regs and a double or two singles
fn move_pair(out: &mut String, scope: &Scope, a: u32, op: u32, double: bool) -> bool {
    let load = op & (1 << 20) != 0;
    let rt = (op >> 12) & 0xF;
    let rt2 = (op >> 16) & 0xF;
    if rt == 15 || rt2 == 15 {
        return interpret(out, scope, a, op);
    }
    let (vm, m_bit) = (op & 0xF, op & (1 << 5) != 0);
    let (low, high) = if double {
        let dm = dreg(vm, m_bit);
        ((dm * 2) & 31, (dm * 2 + 1) & 31)
    } else {
        let sm = sreg(vm, m_bit);
        (sm, (sm + 1) & 31)
    };
    if load {
        emit!(out, "    ctx->r[{rt}] = ctx->vfp[{low}]; ctx->r[{rt2}] = ctx->vfp[{high}];");
    } else {
        emit!(out, "    ctx->vfp[{low}] = vfp_moved(ctx->r[{rt}]); ctx->vfp[{high}] = vfp_moved(ctx->r[{rt2}]);");
    }
    true
}
