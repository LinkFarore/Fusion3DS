// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/exclusive_monitor.h>
#include <fmt/format.h>
#include "common/dynamic_library.h"
#include "common/file_util.h"
#include "common/scope_exit.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/process.h"
#include "core/hle/kernel/thread.h"
#include "core/loader/loader.h"
#include "core/memory.h"
#include "fusion/cpu/arm_recomp.h"
#include "fusion/cpu/recomp_library.h"
#include "fusion/cpu/recomp_store.h"
#include "tests/core/arm/random_code.h"
#include "tests/core/test_console.h"

// Makes a "game" out of random instructions, recompiles it like a player would, and runs every
// piece of it beside the JIT. Both have to end with the same registers, flags, memory and time.
//
// It needs the recompiler and minutes of a C compiler's time, so nobody runs it by accident:
//     FUSION3DS_RECOMPILER=.../3dsrecomp tests "[.recompiled]"
// FUSION3DS_KEEP names a folder for the "game" and its code. What is there is used again.

namespace {

using namespace RandomCode;

/// Where every piece ends: a jump to where no code is.
constexpr u32 End = 0xF000'0000;

struct Piece {
    std::string name;
    std::vector<u32> program;
    bool thumb;
    bool real_numbers; ///< Whether FPSCR matters to it
    u32 address = 0;   ///< The first instruction
};

std::string Listing(const Piece& piece) {
    std::string listing = piece.thumb ? "Thumb" : "ARM";
    for (const u32 word : piece.program) {
        listing += fmt::format(" {:0{}X}", word, piece.thumb ? 4 : 8);
    }
    return listing;
}

/// Every kind of instruction alone, and then several behind each other
std::vector<Piece> MakePieces(Generator& generator, u32 of_each, u32 blocks) {
    std::vector<Piece> pieces;
    const auto usable = [](const Pattern& pattern, u32 instruction, bool thumb) {
        if (thumb) {
            return (instruction & 0xFE00) != 0xDE00; // no calls of the kernel
        }
        // Recompiled code knows only little endian memory, and no game changes that.
        const bool big_endian = pattern.name.starts_with("MSR") && (instruction & 0x20000);
        // Only the JIT collects in FPSCR what went wrong in calculations.
        const bool reads_errors = pattern.name == "VMRS" && (instruction >> 12 & 0xF) != 15;
        return !big_endian && !reads_errors && ExistsOnArm11(instruction);
    };
    const auto add_all = [&](const auto& patterns, bool thumb) {
        for (const Pattern& pattern : patterns) {
            const bool has_condition = pattern.bits.starts_with("cccc");
            for (u32 i = 0; i < of_each; i++) {
                u32 instruction = generator.Instruction(pattern);
                if (has_condition) {
                    const u32 condition = i % 4 ? Always : generator.Random(15) << 28;
                    instruction = (instruction & 0x0FFFFFFF) | condition;
                }
                if (usable(pattern, instruction, thumb)) {
                    pieces.push_back({std::string(pattern.name),
                                      {instruction},
                                      thumb,
                                      pattern.name.starts_with('V')});
                }
            }
        }
    };
    add_all(Arm, false);
    add_all(Thumb, true);
    const auto pick = [&generator](const auto& from) {
        return from[generator.Random(static_cast<u32>(std::size(from)))];
    };
    for (u32 i = 0; i < blocks; i++) {
        // One in three has only calculations with real numbers and what moves them.
        const u32 kind = generator.Random(3);
        const bool thumb = kind == 0;
        Piece piece{thumb       ? "Thumb block"
                    : kind == 1 ? "ARM block"
                                : "VFP block",
                    {},
                    thumb,
                    kind == 2};
        const u32 length = 2 + generator.Random(8);
        while (piece.program.size() < length) {
            const Pattern& pattern = thumb ? pick(Thumb) : pick(Arm);
            if ((kind == 2) != pattern.name.starts_with('V') || pattern.name.starts_with("STREX") ||
                (pattern.name.starts_with('B') && !pattern.name.starts_with("BIC"))) {
                continue;
            }
            u32 instruction = generator.Instruction(pattern);
            if (pattern.bits.starts_with("cccc")) {
                const u32 condition = generator.Random(3) ? Always : generator.Random(15) << 28;
                instruction = (instruction & 0x0FFFFFFF) | condition;
            }
            const bool writes_pc =
                thumb ? (instruction & 0xFF00) == 0xBD00 ||
                            ((instruction & 0xFC87) == 0x4487 && (instruction & 0xFF00) != 0x4500)
                      : kind == 1 &&
                            ((instruction >> 12 & 0xF) == 0xF || (instruction & 0x8000) != 0);
            if (!writes_pc && usable(pattern, instruction, thumb)) {
                piece.program.push_back(instruction);
            }
        }
        pieces.push_back(std::move(piece));
    }
    // Calculations on few registers, so that one goes on with what another made. A compiler joins
    // such instructions, and may round in another order then.
    std::vector<Pattern> real_numbers;
    std::copy_if(std::begin(Arm), std::end(Arm), std::back_inserter(real_numbers),
                 [](const Pattern& pattern) { return pattern.name.starts_with('V'); });
    const auto any_condition = [&generator](u32 instruction) {
        return (instruction & 0x0FFFFFFF) | generator.Random(14) << 28;
    };
    for (u32 i = 0; i < blocks; i++) {
        Piece piece{"VFP chain", {}, false, true};
        const u32 length = 2 + generator.Random(7);
        while (piece.program.size() < length) {
            if (generator.Random(6) == 0) {
                // A number that a compiler knows: MOV of an immediate, sometimes of another one on
                // a condition, and VMOV to s0 to s3
                const u32 core = generator.Random(8);
                const u32 to = generator.Random(4);
                piece.program.push_back(0xE3A00000 | core << 12 | generator.Random(0x1000));
                if (generator.Random(2)) {
                    piece.program.push_back(
                        any_condition(0x03A00000 | core << 12 | generator.Random(0x1000)));
                }
                piece.program.push_back(0xEE000A10 | core << 12 | to >> 1 << 16 | (to & 1) << 7);
                continue;
            }
            const Pattern& pattern = pick(real_numbers);
            u32 instruction = generator.Instruction(pattern);
            instruction = (instruction & 0x0FFFFFFF) | Always;
            if ((instruction & 0x0F000E10) != 0x0E000A00) {
                continue;
            }
            // With one operand, a part of the kind is where the first register would be
            const bool has_two = (instruction & 0x00B00000) != 0x00B00000;
            instruction &= has_two ? ~0x000EE00Eu : ~0x0000E00Eu;
            if (!usable(pattern, instruction, false)) {
                continue;
            }
            if (generator.Random(4) == 0) {
                instruction = any_condition(instruction);
            }
            piece.program.push_back(instruction);
            if (pattern.name.starts_with("VCMP")) {
                piece.program.push_back(0xEEF1FA10); // VMRS APSR_nzcv, for the conditions
            }
        }
        pieces.push_back(std::move(piece));
    }
    return pieces;
}

/// What begins at a halfword of the code
enum Kind : u8 { IsNothing, IsArm, IsThumb };

/// Puts the pieces behind each other. The code begins with a call of each, so that the recompiler
/// finds them.
std::vector<u8> MakeCode(std::vector<Piece>& pieces, std::vector<u8>& kinds) {
    std::vector<u32> words(pieces.size() + 1, 0);
    words.back() = 0xEAFFFFFE; // B to itself
    const auto are = [&kinds, &words](Kind kind) {
        for (std::size_t i = kinds.size() / 2; i < words.size(); i++) {
            kinds.push_back(kind);
            kinds.push_back(kind == IsThumb ? IsThumb : IsNothing);
        }
    };
    are(IsArm);
    for (std::size_t i = 0; i < pieces.size(); i++) {
        Piece& piece = pieces[i];
        const u32 here = static_cast<u32>(words.size());
        piece.address = Code + here * 4;
        const u32 distance = here - static_cast<u32>(i) - 2;
        words[i] = (piece.thumb ? 0xFA000000 : 0xEB000000) | (distance & 0xFFFFFF); // BLX or BL
        if (piece.thumb) {
            std::vector<u32> program = piece.program;
            if (program.size() % 2) {
                program.push_back(0x46C0); // NOP
            }
            program.push_back(0x4778); // BX pc, on in ARM code
            program.push_back(0x46C0);
            for (std::size_t j = 0; j < program.size(); j += 2) {
                words.push_back(program[j] | program[j + 1] << 16);
            }
            are(IsThumb);
        } else {
            words.insert(words.end(), piece.program.begin(), piece.program.end());
        }
        words.push_back(0xE51FF004); // LDR pc, [pc, #-4]
        are(IsArm);
        words.push_back(End);
        are(IsNothing);
    }
    words.resize((words.size() + PageSize / 4 - 1) / (PageSize / 4) * (PageSize / 4), 0);
    are(IsNothing);
    std::vector<u8> code(words.size() * 4);
    std::memcpy(code.data(), words.data(), code.size());
    return code;
}

/// The signed division of the C library that every game brings. The recompiler knows it, and the
/// computer divides instead.
constexpr u32 SignedDivision[] = {
    0xE1903001, 0x4A00004D, 0xE07130A0, 0x3A000044, 0xE3B02000, 0xE0713220, 0x3A000034, 0xE0713420,
    0x3A000026, 0xE0713620, 0x3A000017, 0xE0713820, 0x3A000009, 0xE1A01401, 0xE0713820, 0xE38224FF,
    0x238228FF, 0x21A01401, 0xE0713620, 0x3A00000E, 0xE2713000, 0x2A000070, 0x21A01421, 0xE07137A0,
    0x20400781, 0xE0B22002, 0xE0713720, 0x20400701, 0xE0B22002, 0xE07136A0, 0x20400681, 0xE0B22002,
    0xE0713620, 0x20400601, 0xE0B22002, 0xE07135A0, 0x20400581, 0xE0B22002, 0xE0713520, 0x20400501,
    0xE0B22002, 0xE07134A0, 0x20400481, 0xE0B22002, 0xE0713420, 0x20400401, 0xE0B22002, 0x2AFFFFE5,
    0xE07133A0, 0x20400381, 0xE0B22002, 0xE0713320, 0x20400301, 0xE0B22002, 0xE07132A0, 0x20400281,
    0xE0B22002, 0xE0713220, 0x20400201, 0xE0B22002, 0xE07131A0, 0x20400181, 0xE0B22002, 0xE0713120,
    0x20400101, 0xE0B22002, 0xE07130A0, 0x20400081, 0xE0B22002, 0xE0501001, 0x31A01000, 0xE0A20002,
    0xE12FFF1E, 0xE0501001, 0x3A000001, 0xE3B00001, 0xE12FFF1E, 0xE1A01000, 0xE3B00000, 0xE12FFF1E,
    0xE2112102, 0x42611000, 0xE032C040, 0x22600000, 0xE0713220, 0x3A00001D, 0xE0713420, 0x3A00000F,
    0xE1A01301, 0xE0713420, 0xE382233F, 0x3A00000B, 0xE1A01301, 0xE0713420, 0xE382263F, 0x3A000007,
    0xE1A01301, 0xE0713420, 0xE382293F, 0x21A01301, 0x23822C3F, 0xE2713000, 0x2A00001D, 0x21A01321,
    0xE07133A0, 0x20400381, 0xE0B22002, 0xE0713320, 0x20400301, 0xE0B22002, 0xE07132A0, 0x20400281,
    0xE0B22002, 0xE0713220, 0x20400201, 0xE0B22002, 0xE07131A0, 0x20400181, 0xE0B22002, 0xE0713120,
    0x20400101, 0xE0B22002, 0x2AFFFFEB, 0xE07130A0, 0x20400081, 0xE0B22002, 0xE0501001, 0x31A01000,
    0xE0A20002, 0xE1B0CFCC, 0x42600000, 0x22611000, 0xE12FFF1E, 0xE1B0CFCC, 0x42600000, 0xE92D4001,
    0xE3B00000, 0xEBFFFFFE, 0xE8BD8002,
};
/// Its call of what a game does about a division by zero
constexpr u32 DivisionByZero = 548 / 4;

constexpr u64 ProgramId = 0x0004'0000'00F1'5300;

/// A CXI with nothing but code
void WriteGame(const std::string& path, const std::vector<u8>& code) {
    const auto put = [](std::vector<u8>& bytes, std::size_t at, auto value) {
        std::memcpy(&bytes[at], &value, sizeof(value));
    };
    const u32 code_size = static_cast<u32>(code.size());
    std::vector<u8> exefs(0x200);
    std::memcpy(exefs.data(), ".code", 5);
    put(exefs, 12, code_size);
    exefs.insert(exefs.end(), code.begin(), code.end());
    std::vector<u8> exheader(0x800);
    std::memcpy(exheader.data(), "random", 6);
    put(exheader, 0x10, Code);
    put(exheader, 0x14, code_size / PageSize);
    put(exheader, 0x18, code_size);
    put(exheader, 0x1C, u32{0x4000});
    put(exheader, 0x20, Code + code_size);
    put(exheader, 0x30, Code + code_size);
    put(exheader, 0x1C8, ProgramId);
    put(exheader, 0x200, ProgramId);
    std::vector<u8> header(0x200);
    std::memcpy(&header[0x100], "NCCH", 4);
    put(header, 0x104, static_cast<u32>((0xA00 + exefs.size()) / 0x200));
    put(header, 0x108, ProgramId);
    put(header, 0x112, u16{2});
    put(header, 0x118, ProgramId);
    std::memcpy(&header[0x150], "CTR-P-TEST", 10);
    put(header, 0x180, u32{0x400});
    header[0x18C] = 1; // for a 3DS
    header[0x18D] = 3; // a program
    header[0x18F] = 6; // without encryption and RomFS
    header[0x18E] = 0;
    put(header, 0x1A0, u32{0xA00 / 0x200});
    put(header, 0x1A4, static_cast<u32>(exefs.size() / 0x200));
    FileUtil::IOFile file(path, "wb");
    for (const auto& part : {header, exheader, exefs}) {
        REQUIRE(file.WriteBytes(part.data(), part.size()) == part.size());
    }
}

class Comparison : public Generator {
public:
    Comparison(u32 seed, const std::vector<u8>& code_, const std::vector<u8>& kinds_,
               std::shared_ptr<Fusion::Recomp::Library> lib)
        : Generator(seed), text(code_), kinds(kinds_),
          code(std::make_shared<BufferMem>(code_.size() + Spare)),
          callbacks(memory, static_cast<u32>(code_.size())) {
        auto& vm = process->vm_manager;
        const u32 size = static_cast<u32>(text.size());
        REQUIRE(vm.MapBackingMemory(Code, MemoryRef{code}, size, Kernel::MemoryState::Code)
                    .Succeeded());
        for (u32 page = 0; page < 0x10'0000; page++) {
            if (page * PageSize - Code >= size) {
                vm.page_table->pointers[page] = MemoryRef{data, page % 4 * PageSize};
                vm.page_table->attributes[page] = Memory::PageType::Memory;
            }
        }
        memory.SetCurrentPageTable(vm.page_table);
        std::memcpy(code->GetPtr(), text.data(), text.size());
        recompiled = std::make_unique<Fusion::Recomp::ARM_Recomp>(system, memory, 0, timer);
        recompiled->UseLibrary(std::move(lib));
        Dynarmic::A32::UserConfig config;
        config.callbacks = &callbacks;
        config.global_monitor = &monitor;
        config.processor_id = 0;
        jit = std::make_unique<Dynarmic::A32::Jit>(config);
    }

    /// Changes an instruction of the code, as an update of a game or a mod does
    void Change(u32 address, u32 word) {
        std::memcpy(&text[address - Code], &word, sizeof(word));
        std::memcpy(code->GetPtr() + (address - Code), &word, sizeof(word));
        jit->ClearCache();
        recompiled->InvalidateCacheRange(address, sizeof(word));
    }

    enum class Result { Same, Different, SaysNothing, NoCode };

    /// Runs a piece in both. Without enough time the interpreter has to finish what recompiled
    /// code cannot pay for.
    Result Run(const Piece& piece, u32 fpscr, bool enough_time, std::string& difference) {
        if (runs++ % 64 == 0) {
            for (std::size_t i = 0; i < before.size(); i += 4) {
                const u32 word = Random();
                std::memcpy(&before[i], &word, 4);
            }
        }
        // Its table of blocks takes gigabytes when most of them differ only in the mode of FPSCR.
        if (runs % 8192 == 0) {
            jit->ClearCache();
        }
        const auto first = Registers(piece.address, piece.thumb, fpscr);

        // First only to see that it stays away from the code and comes to an end
        RunJit(first, 1000);
        if (callbacks.no_use || InCode(jit->Regs()[15])) {
            return Result::SaysNothing;
        }

        // The JIT goes on in Thumb code when a calculation with pc says so, an ARM11 does not.
        const u32 last = piece.program.back();
        if (!piece.thumb && (last & 0x0C00F000) == 0xF000 && (jit->Cpsr() & 0x20) &&
            (last & 0x0FFFFFC0) != 0x012FFF00) {
            return Result::SaysNothing;
        }

        const s64 slice = enough_time ? 100'000 : 1 + Random(static_cast<u32>(callbacks.ticks));
        std::memcpy(data->GetPtr(), before.data(), before.size());
        timer->SetNextSlice(slice);
        recompiled->ClearExclusiveState();
        recompiled->LoadContext(first);
        if (!recompiled->RunOnce()) {
            return Result::NoCode;
        }
        const s64 ticks = slice - timer->GetDowncount();
        Core::ARM_Interface::ThreadContext got{};
        recompiled->SaveContext(got);
        std::memcpy(after.data(), data->GetPtr(), after.size());

        // A jump to the middle of another piece ends recompiled code earlier than the JIT.
        RunJit(first, ticks);
        if (callbacks.no_use) {
            return Result::SaysNothing;
        }

        std::string text_;
        const auto compare = [&text_](std::string_view name, u32 value, u32 wanted) {
            if (value != wanted) {
                text_ += fmt::format(" {} {:08X} instead of {:08X}", name, value, wanted);
            }
        };
        for (u32 i = 0; i < 15; i++) {
            compare(fmt::format("r{}", i), got.cpu_registers[i], jit->Regs()[i]);
        }
        const u32 whole = jit->Cpsr() & 0x20 ? ~1u : ~3u;
        compare("pc", got.cpu_registers[15] & whole, jit->Regs()[15]);
        for (u32 i = 0; i < 32; i++) {
            compare(fmt::format("s{}", i), got.fpu_registers[i], jit->ExtRegs()[i]);
        }
        compare("cpsr", got.cpsr & 0xF80F0220, jit->Cpsr() & 0xF80F0220);
        compare("fpscr", got.fpscr & ~0x9F, jit->Fpscr() & ~0x9F);
        compare("ticks", static_cast<u32>(ticks), static_cast<u32>(callbacks.ticks));
        if (std::memcmp(after.data(), data->GetPtr(), after.size()) != 0) {
            text_ += " other memory";
        }
        if (text_.empty()) {
            return Result::Same;
        }
        std::memcpy(code->GetPtr(), text.data(), text.size());
        difference = fmt::format("{} FPSCR {:08X}:{}", Listing(piece), first.fpscr, text_);
        return Result::Different;
    }

private:
    bool InCode(u32 address) const {
        return address - Code < text.size();
    }

    void RunJit(const Core::ARM_Interface::ThreadContext& first, s64 ticks) {
        std::memcpy(data->GetPtr(), before.data(), before.size());
        jit->ClearExclusiveState();
        jit->Regs() = first.cpu_registers;
        jit->ExtRegs() = first.fpu_registers;
        jit->SetCpsr(first.cpsr);
        jit->SetFpscr(first.fpscr);
        callbacks.no_use = false;
        callbacks.ticks = 0;
        while (callbacks.ticks < ticks && !callbacks.no_use && InCode(jit->Regs()[15])) {
            // A jump can lead to the middle of something, and the JIT stops for good at some words
            // that are no instructions.
            const u32 kind = jit->Cpsr() & 0x20 ? IsThumb : IsArm;
            callbacks.no_use = kinds[(jit->Regs()[15] - Code) / 2] != kind;
            if (!callbacks.no_use) {
                jit->Step();
            }
        }
    }

    u32 runs = 0;
    std::vector<u8> text;
    std::vector<u8> kinds;
    std::vector<u8> before = std::vector<u8>(DataSize + Spare);
    std::vector<u8> after = std::vector<u8>(DataSize + Spare);

    Core::Timing timing{1, 100};
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel{memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1};
    std::shared_ptr<Kernel::Process> process = kernel.CreateProcess(kernel.CreateCodeSet("", 0));
    std::shared_ptr<BufferMem> code;
    std::shared_ptr<BufferMem> data = std::make_shared<BufferMem>(DataSize + Spare);
    // One of its own, because the kernel's events would end every slice at once
    Core::Timing time_of_code{1, 100};
    std::shared_ptr<Core::Timing::Timer> timer = time_of_code.GetTimer(0);
    std::unique_ptr<Fusion::Recomp::ARM_Recomp> recompiled;
    Callbacks callbacks;
    Dynarmic::ExclusiveMonitor monitor{1};
    std::unique_ptr<Dynarmic::A32::Jit> jit;
};

const char* Recompiler() {
    const char* recompiler = std::getenv("FUSION3DS_RECOMPILER");
    if (!recompiler) {
        SKIP("FUSION3DS_RECOMPILER does not name a recompiler");
    }
    return recompiler;
}

/// Makes a "game" of the code and recompiles it, unless the folder has it already. Returns the
/// path of the library.
std::string Recompile(const std::filesystem::path& folder, const std::vector<u8>& code) {
    const auto find_library = [&folder]() -> std::string {
        for (const auto& file : std::filesystem::directory_iterator(folder)) {
            const auto extension = file.path().extension();
            if (extension == ".so" || extension == ".dll" || extension == ".dylib") {
                return file.path().string();
            }
        }
        return "";
    };
    std::filesystem::create_directories(folder);
    if (find_library().empty()) {
        const std::string game = (folder / "random.cxi").string();
        WriteGame(game, code);
        std::string command =
            fmt::format("\"{}\" build \"{}\" \"{}\"", Recompiler(), game, folder.string());
#ifdef _WIN32
        command = '"' + command + '"'; // The shell takes away the first and the last one.
#endif
        INFO(command);
        REQUIRE(std::system(command.c_str()) == 0);
    }
    return find_library();
}

} // namespace

TEST_CASE("Recompiled code runs like the JIT", "[.recompiled]") {
    Recompiler();
    const char* keep = std::getenv("FUSION3DS_KEEP");
    const std::filesystem::path folder =
        keep ? std::filesystem::path(keep)
             : std::filesystem::temp_directory_path() / "fusion3ds-recompiled-code";

    Generator generator(3);
    std::vector<Piece> pieces = MakePieces(generator, 16, 2400);
    std::vector<u8> kinds;
    const std::vector<u8> code = MakeCode(pieces, kinds);
    std::string error;
    const auto library = Fusion::Recomp::Library::Open(Recompile(folder, code), error);
    INFO(error);
    REQUIRE(library);

    Comparison comparison(4, code, kinds, library);
    struct Count {
        u32 same = 0, different = 0, says_nothing = 0, no_code = 0;
        std::vector<std::string> examples;
    };
    std::map<std::string, Count> counts;
    for (const Piece& piece : pieces) {
        Count& count = counts[(piece.thumb ? "Thumb " : "ARM ") + piece.name];
        for (const u32 fpscr : {0x03000000u, 0x03C00000u, 0x00000000u, 0x01400000u, 0x02800000u,
                                0x03030000u, 0x03310000u}) {
            if (!piece.real_numbers && fpscr != 0x03000000) {
                continue;
            }
            for (int i = 0; i < 20; i++) {
                std::string difference;
                switch (comparison.Run(piece, fpscr, i % 4 != 3, difference)) {
                case Comparison::Result::Same:
                    count.same++;
                    break;
                case Comparison::Result::Different:
                    count.different++;
                    if (count.examples.size() < 4) {
                        count.examples.push_back(difference);
                    }
                    break;
                case Comparison::Result::SaysNothing:
                    count.says_nothing++;
                    break;
                case Comparison::Result::NoCode:
                    if (count.no_code++ % 20 == 0 && count.examples.size() < 4) {
                        count.examples.push_back(
                            fmt::format("{} at {:08X}: no code", Listing(piece), piece.address));
                    }
                    break;
                }
            }
        }
    }
    u32 same = 0;
    u32 no_code = 0;
    for (const auto& [name, count] : counts) {
        std::string text =
            fmt::format("{}: {} same, {} different, {} without code, {} left out", name, count.same,
                        count.different, count.no_code, count.says_nothing);
        for (const std::string& example : count.examples) {
            text += "\n  " + example;
        }
        INFO(text);
        CHECK(count.different == 0);
        CHECK(count.same > 0);
        same += count.same;
        no_code += count.no_code;
    }
    // The recompiler takes a few of the pieces for data, and the interpreter runs those.
    CHECK(no_code * 100 < same);
}

TEST_CASE("A division that an update changes comes to an end", "[.recompiled]") {
    Recompiler();
    // A function that ends with a jump to the division has the division's code too, and so does one
    // that jumps to that function. Then the division has no function of its own.
    const bool has_jumps = GENERATE(false, true);
    INFO("With jumps: " << has_jumps);
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "fusion3ds-recompiled-division";
    std::filesystem::remove_all(folder);
    SCOPE_EXIT({ std::filesystem::remove_all(folder); });

    // Behind the division is what it calls when somebody divides by zero: BX lr
    std::vector<u32> division{std::begin(SignedDivision), std::end(SignedDivision)};
    const u32 distance = static_cast<u32>(division.size()) - DivisionByZero - 2;
    division[DivisionByZero] = 0xEB000000 | distance;
    division.push_back(0xE12FFF1E);
    // The calls: BL, then MOV r2, r3 and r12 and CMP, because the computer's own division leaves
    // behind only the result. Before the second is MOV r1, #0, which it leaves to the game's code.
    const std::vector<u32> calls{0xEBFFFFFE, 0xE3A02000, 0xE3A03000, 0xE3A0C000, 0xE1500001};
    std::vector<u32> calls_with_zero = calls;
    calls_with_zero.insert(calls_with_zero.begin(), 0xE3A01000);
    std::vector<Piece> pieces{{"Division", division, false, false},
                              {"Division", calls, false, false},
                              {"Division by zero", calls_with_zero, false, false}};
    if (has_jumps) {
        pieces.push_back({"Jump", {0xE1A00000, 0xE1A00000}, false, false}); // NOP, then B
        pieces.push_back({"Jump to the jump", {0xE1A00000, 0xE1A00000}, false, false});
    }
    std::vector<u8> kinds;
    std::vector<u8> code = MakeCode(pieces, kinds);
    const auto lead = [&code](u32 from, u32 to, u32 instruction) {
        instruction |= ((to - from - 8) >> 2) & 0xFFFFFF;
        std::memcpy(&code[from - Code], &instruction, sizeof(instruction));
    };
    lead(pieces[1].address, pieces[0].address, 0xEB000000);
    lead(pieces[2].address + 4, pieces[0].address, 0xEB000000);
    if (has_jumps) {
        lead(pieces[3].address + 4, pieces[0].address, 0xEA000000);
        lead(pieces[4].address + 4, pieces[3].address, 0xEA000000);
    }

    const std::string path = Recompile(folder, code);
    std::string error;
    const auto library = Fusion::Recomp::Library::Open(path, error);
    INFO(error);
    REQUIRE(library);
    Common::DynamicLibrary opened;
    REQUIRE(opened.Load(path));
    const u8* natives = opened.GetSymbol<const u8*>("recomp_natives");
    REQUIRE(natives);

    Comparison comparison(6, code, kinds, library);
    const auto run = [&] {
        int same = 0;
        for (int i = 0; i < 400; i++) {
            std::string difference;
            const auto result = comparison.Run(pieces[1 + i % 2], 0x03000000, true, difference);
            INFO(difference);
            REQUIRE(result != Comparison::Result::Different);
            REQUIRE(result != Comparison::Result::NoCode);
            same += result == Comparison::Result::Same;
        }
        CHECK(same > 300); // In the others sp leads to the code, for example.
    };
    run();
    CHECK(library->Lookup(pieces[0].address));
    CHECK(*natives == 1);

    // The first instruction, which looks at the signs, becomes one that does the same.
    comparison.Change(pieces[0].address, 0xE1913000); // ORRS r3, r1, r0 instead of r0, r1
    run();
    CHECK_FALSE(library->Lookup(pieces[0].address));
    CHECK(*natives == 0);

    comparison.Change(pieces[0].address, SignedDivision[0]);
    run();
    CHECK(library->Lookup(pieces[0].address));
    CHECK(*natives == 1);

    if (has_jumps) {
        comparison.Change(pieces[3].address, 0xE1A01001); // MOV r1, r1 instead of MOV r0, r0
        run();
        CHECK_FALSE(library->Lookup(pieces[0].address));
        CHECK(*natives == 0);
    }
}

TEST_CASE("A game that a mod changes much runs without recompiled code", "[.recompiled]") {
    using Fusion::Recomp::Refusal;
    using Fusion::Recomp::ShouldRun;
    using Fusion::Recomp::WhyRefused;
    Recompiler();
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "fusion3ds-recompiled-mod";
    std::filesystem::remove_all(folder);
    Generator generator(5);
    std::vector<Piece> pieces = MakePieces(generator, 1, 20);
    std::vector<u8> kinds;
    const std::vector<u8> code = MakeCode(pieces, kinds);
    const std::filesystem::path library = Recompile(folder, code);
    const std::filesystem::path mods = folder / "load" / "mods" / fmt::format("{:016X}", ProgramId);
    std::filesystem::create_directories(mods);
    std::filesystem::create_directories(folder / "recompiled");
    Fusion::Recomp::SetLibraryDirectory((folder / "recompiled").generic_string() + '/');
    const std::string load = FileUtil::GetUserPath(FileUtil::UserPath::LoadDir);
    FileUtil::UpdateUserPath(FileUtil::UserPath::LoadDir, (folder / "load").generic_string() + '/');
    SCOPE_EXIT({
        Fusion::Recomp::SetLibraryDirectory({});
        FileUtil::UpdateUserPath(FileUtil::UserPath::LoadDir, load);
        std::filesystem::remove_all(folder);
    });
    std::filesystem::copy_file(library, Fusion::Recomp::LibraryPath(ProgramId));

    const auto runs = [&folder] {
        const auto loader = Loader::GetLoader((folder / "random.cxi").string());
        REQUIRE(loader);
        loader->LoadKernelMemoryMode(); // Reads the headers, as a start does
        return ShouldRun(ProgramId, *loader);
    };
    const auto write = [&mods](const char* name, const std::vector<u8>& bytes) {
        FileUtil::IOFile file((mods / name).string(), "wb");
        REQUIRE(file.WriteBytes(bytes.data(), bytes.size()) == bytes.size());
    };
    CHECK(runs());
    CHECK(WhyRefused(ProgramId) == Refusal::None);

    // The whole code from somewhere else
    write("code.bin", std::vector<u8>(code.size(), 0x5A));
    CHECK_FALSE(runs());
    CHECK(WhyRefused(ProgramId) == Refusal::Mod);
    std::filesystem::remove(mods / "code.bin");
    CHECK(runs());
    CHECK(WhyRefused(ProgramId) == Refusal::None);

    // A patch that writes over everything, a page at a time
    std::vector<u8> patch{'P', 'A', 'T', 'C', 'H'};
    for (std::size_t at = 0; at < code.size(); at += 0x1000) {
        for (const std::size_t byte : {at >> 16, at >> 8, at, std::size_t{0}, std::size_t{0},
                                       std::size_t{0x10}, std::size_t{0}, std::size_t{0x5A}}) {
            patch.push_back(static_cast<u8>(byte));
        }
    }
    patch.insert(patch.end(), {'E', 'O', 'F'});
    write("code.ips", patch);
    CHECK_FALSE(runs());
    CHECK(WhyRefused(ProgramId) == Refusal::Mod);

    // One that changes a word
    write("code.ips", {'P', 'A', 'T', 'C', 'H', 0, 0x10, 0, 0, 4, 1, 2, 3, 4, 'E', 'O', 'F'});
    CHECK(runs());
    CHECK(WhyRefused(ProgramId) == Refusal::None);

    // The same one, but the game got other code since it was recompiled. Recompiling helps then.
    std::vector<u8> other_code = code;
    for (std::size_t at = 0; at < other_code.size(); at += 2) {
        other_code[at] ^= 0x5A;
    }
    WriteGame((folder / "random.cxi").string(), other_code);
    CHECK_FALSE(runs());
    CHECK(WhyRefused(ProgramId) == Refusal::DoesNotFit);
}

TEST_CASE("The JIT takes over from an interpreter that has too much to do", "[.recompiled]") {
    Recompiler();
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "fusion3ds-recompiled-plugin";
    std::filesystem::remove_all(folder);
    Generator generator(7);
    std::vector<Piece> pieces = MakePieces(generator, 1, 20);
    std::vector<u8> kinds;
    const std::string library = Recompile(folder, MakeCode(pieces, kinds));
    // The library of another game, so nothing that runs has recompiled code, as in a plugin
    Fusion::Recomp::SetLibraryOverride(library);
    SCOPE_EXIT({
        Fusion::Recomp::SetLibraryOverride({});
        std::filesystem::remove_all(folder);
    });

    constexpr u32 Rounds = 100'000;
    // for (r4 = 0, r6 = 1;; r4++, sleep 1 ms) for (r5 = Rounds; r5; r5--) r6 = r6 * 5 + r5
    constexpr std::array<u32, 14> program{
        0xE3A04000, 0xE3A06001, 0xE59F5020, 0xE0866106, 0xE0866005, 0xE2555001, 0x1AFFFFFB,
        0xE2844001, 0xE59F000C, 0xE3A01000, 0xEF00000A, 0xEAFFFFF5, Rounds,     1'000'000};
    const bool has_jit = GENERATE(true, false);
    CAPTURE(has_jit);
    Tests::Console console{program, has_jit};
    const auto* core = dynamic_cast<const Fusion::Recomp::ARM_Recomp*>(&console.system.GetCore(0));
    REQUIRE(core);
    REQUIRE(Fusion::Recomp::IsRunning(console.system));

    const auto run_until_asleep = [&](u32 count) {
        for (int i = 0; i < 2'000'000; ++i) {
            REQUIRE(console.system.RunLoop() == Core::System::ResultStatus::Success);
            for (const auto& thread : console.system.Kernel().GetThreadManager(0).GetThreadList()) {
                const auto& registers = thread->context.cpu_registers;
                if (thread->status == Kernel::ThreadStatus::WaitSleep && registers[4] >= count) {
                    return registers;
                }
            }
        }
        FAIL("The program stands still");
        return std::array<u32, 16>{};
    };
    const auto expected = [&](u32 count) {
        u32 value = 1;
        for (u32 i = 0; i < count; ++i) {
            for (u32 round = Rounds; round != 0; --round) {
                value = value * 5 + round;
            }
        }
        return value;
    };

    // The first second is the interpreter's
    auto registers = run_until_asleep(100);
    CHECK_FALSE(core->IsOnJit());
    CHECK(registers[6] == expected(registers[4]));
    // More than enough for the windows of InterpretedShare
    registers = run_until_asleep(4000);
    CHECK(core->IsOnJit() == has_jit);
    CHECK(Fusion::Recomp::IsRunning(console.system) != has_jit);
    CHECK(Fusion::Recomp::HasJitTakenOver(console.system) == has_jit);
    CHECK((core->GetStatistics().jit_ticks != 0) == has_jit);
    CHECK(registers[6] == expected(registers[4]));

    // The same program costs the same time whoever runs it
    const auto& statistics = core->GetStatistics();
    CHECK(statistics.recompiled_ticks == 0);
    CAPTURE(statistics.interpreted_ticks, statistics.jit_ticks, registers[4]);
    const u64 ticks = statistics.interpreted_ticks + statistics.jit_ticks;
    CHECK(ticks / registers[4] / 1000 == 563);

    // A state from then has everything, and goes on
    if (has_jit) {
        for (const auto signal : {Core::System::Signal::Save, Core::System::Signal::Load}) {
            console.system.SendSignal(signal, 1);
            REQUIRE(console.system.RunLoop() == Core::System::ResultStatus::Success);
        }
        registers = run_until_asleep(registers[4] + 10);
        CHECK(registers[6] == expected(registers[4]));
    }
}

TEST_CASE("A running game changes over to its recompiled code", "[.recompiled]") {
    Recompiler();
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "fusion3ds-recompiled-change";
    std::filesystem::remove_all(folder);
    constexpr u32 Rounds = 100'000;
    // The same as above, but in a function of its own that is called
    constexpr std::array<u32, 17> program{
        0xE3A04000, 0xE3A06001, 0xEB000004, 0xE2844001, 0xE59F0024, 0xE3A01000,
        0xEF00000A, 0xEAFFFFF9, 0xE59F5010, 0xE0866106, 0xE0866005, 0xE2555001,
        0x1AFFFFFB, 0xE12FFF1E, Rounds,     1'000'000,  0};
    std::vector<u8> code(sizeof(program));
    std::memcpy(code.data(), program.data(), code.size());
    code.resize(0x1000);
    Fusion::Recomp::SetLibraryOverride(Recompile(folder, code));
    SCOPE_EXIT({
        Fusion::Recomp::SetEnabled(true);
        Fusion::Recomp::SetLibraryOverride({});
        std::filesystem::remove_all(folder);
    });

    struct Result {
        u32 value;
        s64 ticks;
    };
    // Changes over in the middle of the program, or keeps what it has from the start
    const auto run = [&](bool changes, bool recompiled = false) {
        Fusion::Recomp::SetEnabled(recompiled);
        Tests::Console console{program, true};
        auto& system = console.system;
        REQUIRE(Fusion::Recomp::IsRunning(system) == recompiled);
        // The clock begins at a random time
        const s64 start = system.CoreTiming().GetGlobalTicks();
        const auto step = [&]() -> std::optional<std::array<u32, 16>> {
            REQUIRE(system.RunLoop() == Core::System::ResultStatus::Success);
            for (const auto& thread : system.Kernel().GetThreadManager(0).GetThreadList()) {
                if (thread->status == Kernel::ThreadStatus::WaitSleep) {
                    return thread->context.cpu_registers;
                }
            }
            return std::nullopt;
        };
        const auto run_until = [&](u32 count) {
            for (int i = 0; i < 2'000'000; ++i) {
                if (const auto registers = step(); registers && (*registers)[4] >= count) {
                    return *registers;
                }
            }
            FAIL("The program stands still");
            return std::array<u32, 16>{};
        };
        run_until(50);
        if (changes) {
            Fusion::Recomp::SetEnabled(true);
            u64 title_id{};
            system.GetAppLoader().ReadProgramId(title_id);
            // Another title's code is not for this one
            CHECK_FALSE(system.UseNewRecompiledCode(title_id + 0x100));
            step();
            CHECK(system.UseNewRecompiledCode(title_id));
            for (int i = 0; i < 2'000'000 && !Fusion::Recomp::IsRunning(system); ++i) {
                step();
            }
            REQUIRE(Fusion::Recomp::IsRunning(system));
            // Once more changes nothing
            CHECK_FALSE(system.UseNewRecompiledCode(title_id));
        }
        const auto registers = run_until(10'000);
        CHECK(registers[4] == 10'000);
        if (changes) {
            const auto* core = dynamic_cast<const Fusion::Recomp::ARM_Recomp*>(&system.GetCore(0));
            REQUIRE(core);
            const auto& statistics = core->GetStatistics();
            CHECK(statistics.recompiled_ticks > 1000 * statistics.interpreted_ticks);
            CHECK(statistics.jit_ticks == 0);
        }
        return Result{registers[6], system.CoreTiming().GetGlobalTicks() - start};
    };
    const Result stayed = run(false);
    const Result changed = run(true);
    const Result recompiled = run(false, true);
    CHECK(changed.value == stayed.value);
    CHECK(changed.value == recompiled.value);
    // A system call takes recompiled code a few ticks more than the JIT. The change itself takes
    // none, so its run ends between the other two.
    CAPTURE(stayed.ticks, changed.ticks, recompiled.ticks);
    CHECK(changed.ticks >= stayed.ticks);
    CHECK(changed.ticks <= recompiled.ticks);
    CHECK(recompiled.ticks - stayed.ticks < 20 * 10'000);
}
