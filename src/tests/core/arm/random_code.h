// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <bit>
#include <iterator>
#include <random>
#include <string_view>
#include <dynarmic/interface/A32/a32.h>
#include "common/common_types.h"
#include "core/arm/arm_interface.h"
#include "core/arm/dynarmic/arm_tick_counts.h"
#include "core/memory.h"

// Random code and random registers, for tests that run the same code in the JIT and in something
// else.

namespace RandomCode {

struct Pattern {
    std::string_view name;
    std::string_view bits;
};

inline constexpr Pattern Arm[] = {
#define ARM(name, bits) {name, bits},
#define THUMB(name, bits)
#include "arm11_instructions.inc"
#undef ARM
#undef THUMB
};

inline constexpr Pattern Thumb[] = {
#define ARM(name, bits)
#define THUMB(name, bits) {name, bits},
#include "arm11_instructions.inc"
#undef ARM
#undef THUMB
};

inline constexpr u32 PageSize = 0x1000;
inline constexpr u32 Code = 0x0010'0000;
inline constexpr u32 Data = 0x0800'0000;
inline constexpr u32 DataSize = 4 * PageSize;
/// An access to the last address reaches a few bytes behind the pages.
inline constexpr u32 Spare = 16;

/// What the JIT asks for. It notes when a case says nothing about real games.
struct Callbacks final : Dynarmic::A32::UserCallbacks {
    Callbacks(Memory::MemorySystem& memory_, u32 code_size_)
        : memory(memory_), code_size(code_size_) {}

    bool InCode(u32 address) const {
        return address - Code < code_size;
    }

    /// Whether something may be written there
    template <typename T>
    bool Check(u32 address) {
        // The pages of this test do not follow each other in the host's memory, and code that
        // changes itself has to say so first.
        no_use |= (address & (PageSize - 1)) + sizeof(T) > PageSize || InCode(address);
        return !InCode(address);
    }

    u8 MemoryRead8(u32 address) override {
        return memory.Read8(address);
    }
    u16 MemoryRead16(u32 address) override {
        no_use |= (address & (PageSize - 1)) + 2 > PageSize;
        return memory.Read16(address);
    }
    u32 MemoryRead32(u32 address) override {
        no_use |= (address & (PageSize - 1)) + 4 > PageSize;
        return memory.Read32(address);
    }
    u64 MemoryRead64(u32 address) override {
        no_use |= (address & (PageSize - 1)) + 8 > PageSize;
        return memory.Read64(address);
    }
    void MemoryWrite8(u32 address, u8 value) override {
        if (Check<u8>(address)) {
            memory.Write8(address, value);
        }
    }
    void MemoryWrite16(u32 address, u16 value) override {
        if (Check<u16>(address)) {
            memory.Write16(address, value);
        }
    }
    void MemoryWrite32(u32 address, u32 value) override {
        if (Check<u32>(address)) {
            memory.Write32(address, value);
        }
    }
    void MemoryWrite64(u32 address, u64 value) override {
        if (Check<u64>(address)) {
            memory.Write64(address, value);
        }
    }
    bool MemoryWriteExclusive8(u32 address, u8 value, u8) override {
        MemoryWrite8(address, value);
        return true;
    }
    bool MemoryWriteExclusive16(u32 address, u16 value, u16) override {
        MemoryWrite16(address, value);
        return true;
    }
    bool MemoryWriteExclusive32(u32 address, u32 value, u32) override {
        MemoryWrite32(address, value);
        return true;
    }
    bool MemoryWriteExclusive64(u32 address, u64 value, u64) override {
        MemoryWrite64(address, value);
        return true;
    }
    void InterpreterFallback(u32, std::size_t) override {
        no_use = true;
    }
    void CallSVC(u32) override {
        no_use = true;
    }
    void ExceptionRaised(u32, Dynarmic::A32::Exception exception) override {
        using enum Dynarmic::A32::Exception;
        switch (exception) {
        case Yield:
        case SendEvent:
        case WaitForEvent:
        case WaitForInterrupt:
            break;
        default: // not an instruction, or one whose result nobody knows
            no_use = true;
        }
    }
    void AddTicks(u64 count) override {
        ticks += static_cast<s64>(count);
    }
    u64 GetTicksRemaining() override {
        return 1;
    }
    u64 GetTicksForCode(bool is_thumb, u32, u32 instruction) override {
        return Core::TicksForInstruction(is_thumb, instruction);
    }

    Memory::MemorySystem& memory;
    u32 code_size;
    s64 ticks = 0;
    bool no_use = false;
};

/// Instructions, and values for registers that games would have or that are special
class Generator {
public:
    explicit Generator(u32 seed) : random(seed) {}

    u32 Random() {
        return static_cast<u32>(random());
    }
    u32 Random(u32 below) {
        return Random() % below;
    }

    u32 Instruction(const Pattern& pattern) {
        u32 instruction = 0;
        for (const char c : pattern.bits) {
            instruction = instruction << 1 | (c == '0' ? 0 : c == '1' ? 1 : Random(2));
        }
        return instruction;
    }

    /// The registers before a piece of code runs
    Core::ARM_Interface::ThreadContext Registers(u32 pc, bool thumb, u32 fpscr) {
        Core::ARM_Interface::ThreadContext first{};
        for (u32& value : first.cpu_registers) {
            value = Integer();
        }
        for (u32 i = 0; i < 32; i++) {
            first.fpu_registers[i] = Real();
        }
        first.cpu_registers[15] = pc;
        first.cpsr = (Random() & 0xF80F0000) | (thumb ? 0x30 : 0x10);
        first.fpscr = fpscr | (Random() & 0xF0000000);
        return first;
    }

private:
    u32 Integer() {
        constexpr u32 Edges[] = {0,          1,          0x7FFFFFFF, 0x80000000,
                                 0xFFFFFFFF, 0x7FFF8000, 0x80007FFF, 0x00FF00FF,
                                 31,         32,         33,         0x100};
        switch (Random(8)) {
        case 0:
            return Random(64);
        case 1:
            return 0u - Random(64);
        case 2:
            return Edges[Random(static_cast<u32>(std::size(Edges)))];
        case 3:
        case 4:
            return Data + DataSize / 4 + Random(DataSize / 2) / 8 * 8;
        case 5:
            return Data + DataSize / 4 + Random(DataSize / 2);
        default:
            return Random();
        }
    }

    u32 Real() {
        constexpr u32 Edges[] = {0,          0x80000000, 0x3F800000, 0xBF800000, 0x7F800000,
                                 0xFF800000, 0x7FC00000, 0x7F800001, 0x4F000000, 0xCF000000,
                                 0x4F800000, 0x00000001, 0x007FFFFF, 0x00800000, 0x3FF00000,
                                 0x40000000, 0x7FF00000, 0x3F000000, 0xBF000000, 0x40200000};
        switch (Random(7)) {
        case 0:
            return Edges[Random(static_cast<u32>(std::size(Edges)))];
        case 1:
            return Random();
        case 2: // close to zero
            return Random() & 0x80FFFFFF;
        default: { // what games calculate with
            const float value = (static_cast<int>(Random(200001)) - 100000) / 64.0f;
            return std::bit_cast<u32>(value);
        }
        }
    }

    std::mt19937 random;
};

inline constexpr u32 Always = 0xE0000000;

inline bool IsVfp(u32 instruction) {
    const u32 kind = instruction >> 24 & 0xF;
    return kind >= 0xC && kind <= 0xE && (instruction >> 9 & 7) == 5;
}

/// An ARM11 has the doubles d0 to d15, and LDREXD wants an even register.
inline bool ExistsOnArm11(u32 instruction) {
    const u32 d = instruction >> 12 & 0xF;
    if ((instruction & 0x0FE00FF0) == 0x01A00F90) {
        const bool load = instruction >> 20 & 1;
        return load ? d % 2 == 0 && d != 14 : instruction % 2 == 0 && (instruction & 0xF) != 14;
    }
    if (!IsVfp(instruction)) {
        return true;
    }
    const bool is_double = instruction >> 8 & 1;
    if ((instruction >> 25 & 7) == 7) {
        const bool to_core = instruction >> 4 & 1;
        if (to_core) {
            return !is_double || !(instruction & 0x80);
        }
        const u32 kind = instruction >> 16 & 0xF;
        const bool one_operand = (instruction >> 20 & 0xB) == 0xB;
        // Conversions have one double and one single.
        const bool from_int = one_operand && kind == 8;
        const bool to_other = one_operand && (kind == 7 || kind >= 12);
        if (one_operand && kind == 7) {
            return !(instruction & (is_double ? 0x20 : 0x00400000));
        }
        if (!is_double) {
            return true;
        }
        return !(instruction & (from_int      ? 0x00400000
                                : to_other    ? 0x20
                                : one_operand ? 0x00400020
                                              : 0x004000A0));
    }
    if ((instruction & 0x0FE00000) == 0x0C400000) { // two core registers
        return is_double ? !(instruction & 0x20) : (instruction & 0x2F) != 0x2F;
    }
    const bool several = (instruction & 0x01200000) != 0x01000000;
    const u32 count = several ? instruction & 0xFF : is_double ? 2 : 1;
    const u32 first = is_double ? d * 2 : d * 2 + (instruction >> 22 & 1);
    return !(is_double && instruction & 0x00400000) &&
           first + (count & ~(is_double ? 1u : 0u)) <= 32;
}

} // namespace RandomCode
