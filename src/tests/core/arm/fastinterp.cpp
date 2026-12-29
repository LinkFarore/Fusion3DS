// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/exclusive_monitor.h>
#include <fmt/format.h>
#include "core/arm/dynarmic/arm_tick_counts.h"
#include "core/arm/fastinterp/fastinterp.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/process.h"
#include "core/memory.h"

// The fast interpreter also runs what a recompiled game has no time left for in its slice, so an
// instruction it gets wrong can hit any game at any moment. Here it runs random code beside the
// JIT, and both have to end with the same registers, flags, memory and time.

namespace {

struct Pattern {
    std::string_view name;
    std::string_view bits;
};

constexpr Pattern Arm[] = {
#define ARM(name, bits) {name, bits},
#define THUMB(name, bits)
#include "arm11_instructions.inc"
#undef ARM
#undef THUMB
};

constexpr Pattern Thumb[] = {
#define ARM(name, bits)
#define THUMB(name, bits) {name, bits},
#include "arm11_instructions.inc"
#undef ARM
#undef THUMB
};

constexpr u32 PageSize = 0x1000;
constexpr u32 Code = 0x0010'0000;
constexpr u32 Data = 0x0800'0000;
constexpr u32 DataSize = 4 * PageSize;
constexpr u32 SlotSize = 128;
constexpr u32 Slots = PageSize / SlotSize;

/// What the JIT asks for. It notes when a case says nothing about real games.
struct Callbacks final : Dynarmic::A32::UserCallbacks {
    explicit Callbacks(Memory::MemorySystem& memory_) : memory(memory_) {}

    template <typename T>
    void Check(u32 address) {
        // The pages of this test do not follow each other in the host's memory, and code that
        // changes itself has to say so first.
        no_use |= (address & (PageSize - 1)) + sizeof(T) > PageSize ||
                  address / PageSize == Code / PageSize;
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
        Check<u8>(address);
        memory.Write8(address, value);
    }
    void MemoryWrite16(u32 address, u16 value) override {
        Check<u16>(address);
        memory.Write16(address, value);
    }
    void MemoryWrite32(u32 address, u32 value) override {
        Check<u32>(address);
        memory.Write32(address, value);
    }
    void MemoryWrite64(u32 address, u64 value) override {
        Check<u64>(address);
        memory.Write64(address, value);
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
    void AddTicks(u64) override {}
    u64 GetTicksRemaining() override {
        return 1;
    }

    Memory::MemorySystem& memory;
    bool no_use = false;
};

class Comparison {
public:
    explicit Comparison(u32 seed) : random(seed) {
        auto& vm = process->vm_manager;
        REQUIRE(vm.MapBackingMemory(Code, MemoryRef{code}, PageSize, Kernel::MemoryState::Code)
                    .Succeeded());
        // A random address has to lead somewhere, so every other page is one of four.
        for (u32 page = 0; page < 0x10'0000; page++) {
            if (page != Code / PageSize) {
                vm.page_table->pointers[page] = MemoryRef{data, page % 4 * PageSize};
                vm.page_table->attributes[page] = Memory::PageType::Memory;
            }
        }
        memory.SetCurrentPageTable(vm.page_table);
        timer->SetNextSlice(1'000'000'000);
        interpreter = std::make_unique<Core::FastInterp::ARM_FastInterp>(system, memory, 0, timer);
        interpreter->SetPageTable(vm.page_table);
        Dynarmic::A32::UserConfig config;
        config.callbacks = &callbacks;
        config.global_monitor = &monitor;
        config.processor_id = 0;
        jit = std::make_unique<Dynarmic::A32::Jit>(config);
    }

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

    /// Runs the code once in the interpreter, and in the JIT for as long. Returns whether that
    /// says something about games.
    bool Run(const std::vector<u32>& program, bool thumb, u32 fpscr, u32 repeats = 1) {
        const u32 slot = ++runs % Slots;
        const u32 start = Code + slot * SlotSize;
        const u32 size = thumb ? 2 : 4;
        if (slot == 0) {
            interpreter->ClearInstructionCache();
            jit->ClearCache();
        }
        if (runs % 64 == 1) {
            for (std::size_t i = 0; i < before.size(); i += 4) {
                const u32 word = Random();
                std::memcpy(&before[i], &word, 4);
            }
        }
        std::array<u8, SlotSize> words;
        for (u32 i = 0; i < SlotSize / size; i++) {
            const u32 word = i < program.size() ? program[i] : thumb ? 0x46C0 : 0xE1A00000; // NOP
            std::memcpy(&words[i * size], &word, size);
        }

        Core::ARM_Interface::ThreadContext first{};
        for (u32& value : first.cpu_registers) {
            value = Integer();
        }
        for (u32 i = 0; i < 32; i++) {
            first.fpu_registers[i] = Real();
        }
        first.cpu_registers[15] = start;
        first.cpsr = (Random() & 0xF80F0000) | (thumb ? 0x30 : 0x10);
        first.fpscr = fpscr | (Random() & 0xF0000000);

        s64 ticks = 0;
        // A block that runs often is decoded again to be faster.
        for (u32 i = 0; i < repeats; i++) {
            std::memcpy(code->GetPtr() + slot * SlotSize, words.data(), words.size());
            std::memcpy(data->GetPtr(), before.data(), before.size());
            interpreter->ClearExclusiveState();
            interpreter->LoadContext(first);
            ticks = timer->GetDowncount();
            interpreter->RunSingleBlock();
            ticks -= timer->GetDowncount();
        }
        Core::ARM_Interface::ThreadContext got{};
        interpreter->SaveContext(got);
        std::memcpy(after.data(), data->GetPtr(), after.size());

        std::memcpy(code->GetPtr() + slot * SlotSize, words.data(), words.size());
        std::memcpy(data->GetPtr(), before.data(), before.size());
        jit->ClearExclusiveState();
        jit->Regs() = first.cpu_registers;
        jit->ExtRegs() = first.fpu_registers;
        jit->SetCpsr(first.cpsr);
        jit->SetFpscr(first.fpscr);
        callbacks.no_use = false;
        s64 wanted_ticks = 0;
        while (wanted_ticks < ticks && !callbacks.no_use) {
            const u32 pc = jit->Regs()[15];
            if (pc / PageSize != Code / PageSize) {
                break; // the interpreter has gone on for too long
            }
            u32 instruction = 0;
            std::memcpy(&instruction, code->GetPtr() + pc % PageSize, 4);
            if (thumb && (instruction & 0xF800) < 0xE800) {
                instruction &= 0xFFFF;
            }
            wanted_ticks += Core::TicksForInstruction(thumb, instruction);
            jit->Step();
        }
        if (callbacks.no_use) {
            return false;
        }

        std::string text;
        const auto compare = [&text](std::string_view name, u32 value, u32 wanted) {
            if (value != wanted) {
                text += fmt::format(" {} {:08X} instead of {:08X}", name, value, wanted);
            }
        };
        for (u32 i = 0; i < 15; i++) {
            compare(fmt::format("r{}", i), got.cpu_registers[i], jit->Regs()[i]);
        }
        // Nobody knows what ARM code does at an address between two instructions.
        const u32 whole = jit->Cpsr() & 0x20 ? ~1u : ~3u;
        compare("pc", got.cpu_registers[15] & whole, jit->Regs()[15]);
        for (u32 i = 0; i < 32; i++) {
            compare(fmt::format("s{}", i), got.fpu_registers[i], jit->ExtRegs()[i]);
        }
        compare("cpsr", got.cpsr & 0xF80F0220, jit->Cpsr() & 0xF80F0220);
        // The interpreter does not record what went wrong in a calculation.
        compare("fpscr", got.fpscr & ~0x9F, jit->Fpscr() & ~0x9F);
        compare("ticks", static_cast<u32>(ticks), static_cast<u32>(wanted_ticks));
        if (std::memcmp(after.data(), data->GetPtr(), after.size()) != 0) {
            text += " other memory";
        }
        if (!text.empty()) {
            std::string listing;
            for (const u32 word : program) {
                listing += fmt::format(" {:0{}X}", word, size * 2);
            }
            UNSCOPED_INFO((thumb ? "Thumb" : "ARM") << listing << ":" << text);
            wrong++;
        }
        return true;
    }

    int wrong = 0;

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
                                 0x40000000, 0x7FF00000};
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
    u32 runs = 0;
    std::vector<u8> before = std::vector<u8>(DataSize);
    std::vector<u8> after = std::vector<u8>(DataSize);

    Core::Timing timing{1, 100};
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel{memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1};
    std::shared_ptr<Kernel::Process> process = kernel.CreateProcess(kernel.CreateCodeSet("", 0));
    std::shared_ptr<BufferMem> code = std::make_shared<BufferMem>(PageSize);
    std::shared_ptr<BufferMem> data = std::make_shared<BufferMem>(DataSize);
    std::shared_ptr<Core::Timing::Timer> timer = timing.GetTimer(0);
    std::unique_ptr<Core::FastInterp::ARM_FastInterp> interpreter;
    Callbacks callbacks{memory};
    Dynarmic::ExclusiveMonitor monitor{1};
    std::unique_ptr<Dynarmic::A32::Jit> jit;
};

constexpr u32 Always = 0xE0000000;

bool IsVfp(u32 instruction) {
    const u32 kind = instruction >> 24 & 0xF;
    return kind >= 0xC && kind <= 0xE && (instruction >> 9 & 7) == 5;
}

/// An ARM11 has the doubles d0 to d15, and LDREXD wants an even register.
bool ExistsOnArm11(u32 instruction) {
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

} // namespace

TEST_CASE("The fast interpreter runs every instruction like the JIT", "[core][arm][fastinterp]") {
    Comparison comparison(1);
    // Games turn on flush to zero and the default NaN. A thread starts with rounding toward zero.
    // The last two work on vectors of floating point numbers.
    for (const u32 fpscr : {0x03000000u, 0x03C00000u, 0x00000000u, 0x01400000u, 0x02800000u,
                            0x03030000u, 0x03310000u}) {
        CAPTURE(fpscr);
        const auto compare = [&](const Pattern& pattern, bool thumb) {
            constexpr int Wanted = 60;
            const bool has_condition = pattern.bits.starts_with("cccc");
            int compared = 0;
            for (int i = 0; i < Wanted * 100 && compared < Wanted; i++) {
                u32 instruction = comparison.Instruction(pattern);
                if (has_condition) {
                    const u32 condition = i % 4 ? Always : comparison.Random(15) << 28;
                    instruction = (instruction & 0x0FFFFFFF) | condition;
                }
                const bool calls_kernel = thumb && (instruction & 0xFE00) == 0xDE00;
                if (!calls_kernel && (thumb || ExistsOnArm11(instruction))) {
                    // Then on to somewhere else, so that too much time does not go unnoticed
                    const u32 branch = thumb ? 0xE003 : 0xEA000003;
                    compared += comparison.Run({instruction, branch}, thumb, fpscr);
                }
            }
            INFO(pattern.name);
            CHECK(comparison.wrong == 0);
            CHECK(compared == Wanted);
            comparison.wrong = 0;
        };
        // Whole numbers do not care about FPSCR.
        const bool all = fpscr == 0x03000000;
        for (const Pattern& pattern : Arm) {
            if (all || pattern.name.starts_with('V')) {
                compare(pattern, false);
            }
        }
        for (const Pattern& pattern : Thumb) {
            if (all) {
                compare(pattern, true);
            }
        }
    }
}

TEST_CASE("The fast interpreter runs blocks of code like the JIT", "[core][arm][fastinterp]") {
    Comparison comparison(2);
    const auto pick = [&comparison](const auto& from) {
        return from[comparison.Random(static_cast<u32>(std::size(from)))];
    };
    int compared = 0;
    int thumb_blocks = 0;
    for (int i = 0; i < 40000 && comparison.wrong < 5; i++) {
        const bool thumb = comparison.Random(2);
        std::vector<u32> program;
        const u32 length = comparison.Random(8);
        while (program.size() < length) {
            // Nothing here may leave the block, or read what the interpreter does not record.
            const Pattern& pattern = thumb ? pick(Thumb) : pick(Arm);
            const u32 instruction = comparison.Instruction(pattern);
            // What a STREX without its LDREX does is up to the CPU.
            if ((pattern.name.starts_with('B') && !pattern.name.starts_with("BIC")) ||
                pattern.name == "VMRS" || pattern.name.starts_with("STREX")) {
                continue;
            }
            if (thumb) {
                const bool writes_pc =
                    (instruction & 0xFF00) == 0xBD00 ||
                    ((instruction & 0xFC87) == 0x4487 && (instruction & 0xFF00) != 0x4500);
                if (!writes_pc) {
                    program.push_back(instruction);
                }
            } else if ((instruction >> 12 & 0xF) != 0xF && !(instruction & 0x8000) &&
                       ExistsOnArm11(instruction)) {
                const u32 condition = comparison.Random(3) ? Always : comparison.Random(15) << 28;
                program.push_back(pattern.bits.starts_with("cccc")
                                      ? (instruction & 0x0FFFFFFF) | condition
                                      : instruction);
            }
        }
        if (!thumb && comparison.Random(8) == 0) { // LDREX r0, [r3] and STREX r2, r0, [r3] or r4
            const u32 size = comparison.Random(4) << 21;
            const u32 base = 3 + (comparison.Random(8) == 0);
            program.push_back(0xE1930F9F | size);
            program.push_back(0xE1802F90 | size | base << 16);
        }
        // What the interpreter makes one instruction of: a comparison and the branch behind it
        if (comparison.Random(3)) {
            const u32 n = comparison.Random(thumb ? 8 : 13);
            const u32 m = comparison.Random(thumb ? 8 : 13);
            const u32 number = comparison.Random(256);
            if (thumb) {
                const u32 choices[] = {
                    0x2800 | n << 8 | number,              // CMP Rn, #number
                    0x3800 | n << 8 | number,              // SUBS Rn, #number
                    0x3000 | n << 8 | number,              // ADDS Rn, #number
                    0x4280 | m << 3 | n,                   // CMP Rn, Rm
                    0x4200 | m << 3 | n,                   // TST Rn, Rm
                    0x1E00 | number % 8 << 6 | n << 3 | m, // SUBS Rm, Rn, #number
                };
                program.push_back(pick(choices));
            } else {
                const u32 choices[] = {
                    0xE3500000 | n << 16 | number,           // CMP Rn, #number
                    0xE1500000 | n << 16 | m,                // CMP Rn, Rm
                    0xE2500000 | n << 16 | n << 12 | number, // SUBS Rn, Rn, #number
                    0xE0500000 | n << 16 | n << 12 | m,      // SUBS Rn, Rn, Rm
                    0xE3100000 | n << 16 | number,           // TST Rn, #number
                    0xE1100000 | n << 16 | m,                // TST Rn, Rm
                    0xE3300000 | n << 16 | number,           // TEQ Rn, #number
                    0xE1300000 | n << 16 | m,                // TEQ Rn, Rm
                };
                if (comparison.Random(4) == 0) { // ADD Rn, Rn, #number
                    program.push_back(0xE2800000 | n << 16 | n << 12 | number % 64);
                }
                program.push_back(pick(choices));
            }
        }
        // Back to the start or a bit on
        const u32 here = static_cast<u32>(program.size());
        const u32 offset = (comparison.Random(4) ? 1 : 0u - here - 2);
        const u32 condition = comparison.Random(14);
        program.push_back(thumb ? 0xD000 | condition << 8 | (offset & 0xFF)
                                : 0x0A000000 | condition << 28 | (offset & 0xFFFFFF));
        const u32 repeats = comparison.Random(8) ? 1 : 40;
        if (comparison.Run(program, thumb, 0x03000000, repeats)) {
            compared++;
            thumb_blocks += thumb;
        }
    }
    CHECK(comparison.wrong == 0);
    CHECK(compared > 20000);
    CHECK(thumb_blocks > 10000);
}
