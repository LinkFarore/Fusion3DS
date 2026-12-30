// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cstring>
#include <limits>
#include "common/arch.h"
#include "common/logging/log.h"
#if CITRA_ARCH(x86_64) || CITRA_ARCH(arm64)
#include "core/arm/dynarmic/arm_dynarmic.h"
#endif
#include "core/arm/dyncom/arm_dyncom.h"
#include "core/arm/exclusive_monitor.h"
#include "core/arm/fastinterp/fastinterp.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/process.h"
#include "core/hle/kernel/svc.h"
#include "core/memory.h"
#include "fusion/cpu/arm_recomp.h"
#include "fusion/cpu/recomp_library.h"
#include "fusion/cpu/recomp_store.h"

namespace Fusion::Recomp {

namespace {

constexpr u32 PageSize = Memory::CITRA_PAGE_SIZE;
constexpr u32 PageMask = Memory::CITRA_PAGE_MASK;

/// How much host stack recompiled code may use before it unwinds. Windows gives threads 1 MiB
/// unless told otherwise, and the kernel's code needs some of it.
constexpr std::uintptr_t RecompiledStack = 384 * 1024;

constexpr u32 FlagN = 1u << 31;
constexpr u32 FlagZ = 1u << 30;
constexpr u32 FlagC = 1u << 29;
constexpr u32 FlagV = 1u << 28;
constexpr u32 FlagQ = 1u << 27;
constexpr u32 MaskGE = 0xFu << 16;
constexpr u32 FlagT = 1u << 5;
constexpr u32 ContextBits = FlagN | FlagZ | FlagC | FlagV | FlagQ | MaskGE | FlagT;

u32 PackCpsr(const Context& ctx, u32 other) {
    return other | (ctx.n ? FlagN : 0) | (ctx.z ? FlagZ : 0) | (ctx.c ? FlagC : 0) |
           (ctx.v ? FlagV : 0) | (ctx.q ? FlagQ : 0) | (static_cast<u32>(ctx.ge & 0xF) << 16) |
           (ctx.thumb ? FlagT : 0);
}

void UnpackCpsr(Context& ctx, u32& other, u32 cpsr) {
    ctx.n = (cpsr & FlagN) != 0;
    ctx.z = (cpsr & FlagZ) != 0;
    ctx.c = (cpsr & FlagC) != 0;
    ctx.v = (cpsr & FlagV) != 0;
    ctx.q = (cpsr & FlagQ) != 0;
    ctx.ge = static_cast<u8>((cpsr & MaskGE) >> 16);
    ctx.thumb = (cpsr & FlagT) != 0;
    other = cpsr & ~ContextBits;
}

/// Reads through a page table without changing anything or reporting unmapped memory.
GuestReader MakeReader(Memory::MemorySystem& memory, Memory::PageTable& table) {
    return [&memory, &table](u32 address, void* out, std::size_t size) {
        auto* bytes = static_cast<u8*>(out);
        while (size > 0) {
            const u32 page = address >> Memory::CITRA_PAGE_BITS;
            const std::size_t chunk = std::min<std::size_t>(size, PageSize - (address & PageMask));
            if (const u8* pointer = table.GetPointerArray()[page]) {
                std::memcpy(bytes, pointer + (address & PageMask), chunk);
            } else if (table.attributes[page] == Memory::PageType::Unmapped) {
                return false;
            } else {
                for (std::size_t i = 0; i < chunk; ++i) {
                    bytes[i] = memory.Read8(address + static_cast<u32>(i));
                }
            }
            bytes += chunk;
            address += static_cast<u32>(chunk);
            size -= chunk;
        }
        return true;
    };
}

} // namespace

struct ARM_Recomp::Callbacks {
    static ARM_Recomp& Self(Context* ctx) {
        return *static_cast<ARM_Recomp*>(ctx->user);
    }

    /// Recompiled code calculates in the game's mode, and everything that it calls in ours.
    struct InOurMode {
        explicit InOurMode(ARM_Recomp& self_) : self(self_) {
            self.our_float.Use();
        }
        ~InOurMode() {
            self.game_float.Use();
        }
        ARM_Recomp& self;
    };

    static bool CrossesPage(u32 address, u32 size) {
        return (address & PageMask) > PageSize - size;
    }

    static u8 Read8(Context* ctx, u32 address) {
        const InOurMode mode(Self(ctx));
        return Self(ctx).memory.Read8(address);
    }

    static u16 Read16(Context* ctx, u32 address) {
        const InOurMode mode(Self(ctx));
        auto& memory = Self(ctx).memory;
        if (CrossesPage(address, 2)) [[unlikely]] {
            return static_cast<u16>(memory.Read8(address) | (memory.Read8(address + 1) << 8));
        }
        return memory.Read16(address);
    }

    static u32 Read32(Context* ctx, u32 address) {
        const InOurMode mode(Self(ctx));
        auto& memory = Self(ctx).memory;
        if (CrossesPage(address, 4)) [[unlikely]] {
            u32 value = 0;
            for (u32 i = 0; i < 4; ++i) {
                value |= static_cast<u32>(memory.Read8(address + i)) << (8 * i);
            }
            return value;
        }
        return memory.Read32(address);
    }

    static void Write8(Context* ctx, u32 address, u8 value) {
        const InOurMode mode(Self(ctx));
        Self(ctx).memory.Write8(address, value);
    }

    static void Write16(Context* ctx, u32 address, u16 value) {
        const InOurMode mode(Self(ctx));
        auto& memory = Self(ctx).memory;
        if (CrossesPage(address, 2)) [[unlikely]] {
            memory.Write8(address, static_cast<u8>(value));
            memory.Write8(address + 1, static_cast<u8>(value >> 8));
            return;
        }
        memory.Write16(address, value);
    }

    static void Write32(Context* ctx, u32 address, u32 value) {
        const InOurMode mode(Self(ctx));
        auto& memory = Self(ctx).memory;
        if (CrossesPage(address, 4)) [[unlikely]] {
            for (u32 i = 0; i < 4; ++i) {
                memory.Write8(address + i, static_cast<u8>(value >> (8 * i)));
            }
            return;
        }
        memory.Write32(address, value);
    }

    /// Runs one instruction the recompiler has no translation for. It is already paid for.
    static void Interpret(Context* ctx, u32 address, u32 opcode) {
        ARM_Recomp& self = Self(ctx);
        ++self.statistics.single_instructions;
        const u32 next = address + (ctx->thumb ? 2 : 4);
        if ((opcode & 0x0FFF0FFF) == 0x0EE10A10 && (opcode >> 12 & 0xF) != 15 && !ctx->thumb) {
            // VMSR FPSCR, which some games use often to work on several numbers at once. Whether
            // its condition holds is already clear.
            self.fpscr = ctx->r[opcode >> 12 & 0xF] & 0xFFF7009F;
            ctx->r[15] = next;
            self.game_float = self.our_float.Like(self.fpscr);
            self.game_float.Use();
            return;
        }
        const InOurMode mode(self);
        ctx->r[15] = address;
        ThreadContext state;
        self.SaveContext(state);
        self.single_step->ClearInstructionCache();
        self.single_step->LoadContext(state);
        self.single_step->SetCP15Register(CP15_THREAD_URO, ctx->tls);
        self.single_step->SetCP15Register(CP15_THREAD_UPRW, self.thread_uprw);
        self.single_step->Step();
        self.thread_uprw = self.single_step->GetCP15Register(CP15_THREAD_UPRW);
        self.single_step->SaveContext(state);
        const u32 epoch = self.context_epoch;
        self.LoadContext(state);
        self.game_float = self.our_float.Like(self.fpscr);
        self.context_epoch = epoch;
        if (ctx->r[15] != next) {
            ctx->exit = ExitUnwind;
        }
    }

    static Code Lookup(Context* ctx, u32 address) {
        return Self(ctx).library->Lookup(address);
    }

    static void Svc(Context* ctx, u32 number) {
        ARM_Recomp& self = Self(ctx);
        const InOurMode mode(self);
        self.FlushTicks();
        const u32 epoch = self.context_epoch;
        self.svc_context->CallSVC(number);
        const s64 remaining = self.timer->GetDowncount();
        if (self.halted || epoch != self.context_epoch || remaining <= 0) {
            ++self.statistics.svcs_stopped;
            ctx->exit = ExitUnwind;
            ctx->budget = self.budget_start = 0;
            return;
        }
        ++self.statistics.svcs_in_place;
        ctx->budget = self.budget_start =
            static_cast<s32>(std::min<s64>(remaining, std::numeric_limits<s32>::max()));
    }

    static constexpr Host Table{Read8,   Read16,    Read32, Write8, Write16,
                                Write32, Interpret, Lookup, Svc};
};

ARM_Recomp::ARM_Recomp(Core::System& system_, Memory::MemorySystem& memory_, u32 id_,
                       std::shared_ptr<Core::Timing::Timer> timer_,
                       Core::ExclusiveMonitor* exclusive_monitor_)
    : ARM_Interface(id_, timer_), system(system_), memory(memory_),
      exclusive_monitor(exclusive_monitor_),
      interpreter(
          std::make_unique<Core::FastInterp::ARM_FastInterp>(system_, memory_, id_, timer_)),
      single_step(std::make_unique<Core::ARM_DynCom>(system_, memory_, USER32MODE, id_, nullptr)),
      svc_context(system_.KernelRunning() ? std::make_unique<Kernel::SVCContext>(system_)
                                          : nullptr) {
    context.vfp = vfp.data();
    context.fpscr = &fpscr;
    context.host = &Callbacks::Table;
    context.user = this;
    // Nothing is lent to the code yet, so it asks for every tick and mutex.
    context.held_floor = std::numeric_limits<s32>::max();
    context.tick_floor = std::numeric_limits<s32>::max();
    SetPageTable(memory.GetCurrentPageTable());
}

ARM_Recomp::~ARM_Recomp() {
    SaveHints(title_id, missed);
}

void ARM_Recomp::SelectLibrary() {
    if (!library_selected) {
        library_selected = true;
        library.reset();
        if (const auto process = system.Kernel().GetCurrentProcess();
            page_table && process && process->codeset) {
            title_id = process->codeset->program_id;
            library = OpenForTitle(title_id);
        }
    }
    if (library && library->NeedsCheck()) {
        CheckExecutable();
    }
}

void ARM_Recomp::CheckExecutable() {
    const auto read = MakeReader(memory, *page_table);
    const u32 stale = library->CheckExecutable(read);
    LOG_INFO(Core_ARM11, "{} of {} recompiled functions do not match the game's code", stale,
             library->FunctionCount());
    std::vector<std::pair<u32, u32>> regions;
    if (library->ModuleCount() != 0) {
        const auto process = system.Kernel().GetCurrentProcess();
        for (const auto& [base, area] : process->vm_manager.vma_map) {
            if (area.type != Kernel::VMAType::Free &&
                (static_cast<u8>(area.permissions) &
                 static_cast<u8>(Kernel::VMAPermission::Read)) != 0) {
                regions.emplace_back(base, area.size);
            }
        }
    }
    library->FindModules(regions, read);
}

void ARM_Recomp::FlushTicks() {
    const s32 spent = budget_start - context.budget;
    budget_start = context.budget;
    if (spent > 0) {
        timer->AddTicks(static_cast<u64>(spent));
        statistics.recompiled_ticks += static_cast<u64>(spent);
    }
}

void ARM_Recomp::Run() {
    if (break_flag) [[unlikely]] {
        return;
    }
    halted = false;
    // Another core may have written to the reserved address since this one last ran.
    context.exclusive = 0;
    if (on_jit) {
        RunJit();
        return;
    }
    SelectLibrary();
    if (!library) {
        ThreadContext state;
        SaveContext(state);
        interpreter->LoadContext(state);
        inner = interpreter.get();
        interpreter->Run();
        interpreter->SaveContext(state);
        inner = nullptr;
        LoadContext(state);
        return;
    }
    while (!halted && timer->GetDowncount() > 0) {
        if (const Code code = library->Lookup(context.r[15] | context.thumb)) {
            RunRecompiled(code);
        } else {
            ++missed[context.r[15] | context.thumb];
            RunInterpreter();
        }
    }
    ChooseProcessor();
}

void ARM_Recomp::ChooseProcessor() {
#if CITRA_ARCH(x86_64) || CITRA_ARCH(arm64)
    if (!exclusive_monitor ||
        !interpreted_share.IsTooMuch(statistics.recompiled_ticks, statistics.interpreted_ticks)) {
        return;
    }
    LOG_INFO(
        Core_ARM11,
        "Core {}: too much of what runs has no recompiled code, {} % so far. The JIT takes over",
        GetID(),
        statistics.interpreted_ticks * 100 /
            (statistics.recompiled_ticks + statistics.interpreted_ticks));
    jit = std::make_unique<Core::ARM_Dynarmic>(system, memory, GetID(), timer, *exclusive_monitor);
    jit->SetPageTable(page_table);
    on_jit = true;
#endif
}

void ARM_Recomp::RunJit() {
    ThreadContext state;
    SaveContext(state);
    jit->LoadContext(state);
    jit->SetCP15Register(CP15_THREAD_URO, context.tls);
    jit->SetCP15Register(CP15_THREAD_UPRW, thread_uprw);
    const s64 before = timer->GetDowncount();
    inner = jit.get();
    jit->Run();
    inner = nullptr;
    statistics.jit_ticks += static_cast<u64>(std::max<s64>(before - timer->GetDowncount(), 0));
    thread_uprw = jit->GetCP15Register(CP15_THREAD_UPRW);
    jit->SaveContext(state);
    LoadContext(state);
}

void ARM_Recomp::RunRecompiled(Code code) {
    const s64 remaining = timer->GetDowncount();
    context.budget = budget_start =
        static_cast<s32>(std::min<s64>(remaining, std::numeric_limits<s32>::max()));
    context.exit = ExitNone;
    context.depth = 0;
    const char here = 0;
    context.stack_limit = reinterpret_cast<std::uintptr_t>(&here) - RecompiledStack;
    ++statistics.recompiled_runs;
    our_float = HostFloat::Now();
    game_float = our_float.Like(fpscr);
    game_float.Use();
    code(&context);
    our_float.Use();
    FlushTicks();
    if (context.exit == ExitBudget && timer->GetDowncount() > 0) {
        // The next block costs more than what is left. The interpreter runs a little past the end,
        // which the timer makes up for in the next slice.
        RunInterpreter();
    }
}

void ARM_Recomp::UseLibrary(std::shared_ptr<Library> library_) {
    library = std::move(library_);
    library_selected = true;
}

bool ARM_Recomp::RunOnce() {
    context.exclusive = 0;
    SelectLibrary();
    const Code code = library ? library->Lookup(context.r[15] | context.thumb) : nullptr;
    if (code) {
        RunRecompiled(code);
    }
    return code != nullptr;
}

void ARM_Recomp::RunInterpreter() {
    const u32 start = context.r[15] | context.thumb;
    const u64 ticks_before = statistics.interpreted_ticks;
    ThreadContext state;
    SaveContext(state);
    interpreter->LoadContext(state);
    inner = interpreter.get();
    bool running = true;
    while (running) {
        const s64 before = timer->GetDowncount();
        running = interpreter->RunSingleBlock() && !halted && timer->GetDowncount() > 0;
        ++statistics.interpreted_blocks;
        statistics.interpreted_ticks += std::max<s64>(before - timer->GetDowncount(), 0);
        if (library->Lookup(interpreter->GetPC() | ((interpreter->GetCPSR() & FlagT) ? 1 : 0))) {
            break;
        }
    }
    missed_ticks[start] += statistics.interpreted_ticks - ticks_before;
    interpreter->SaveContext(state);
    inner = nullptr;
    LoadContext(state);
}

void ARM_Recomp::Step() {
    ThreadContext state;
    SaveContext(state);
    interpreter->LoadContext(state);
    inner = interpreter.get();
    interpreter->Step();
    interpreter->SaveContext(state);
    inner = nullptr;
    LoadContext(state);
}

void ARM_Recomp::ClearInstructionCache() {
    interpreter->ClearInstructionCache();
    if (jit) {
        jit->ClearInstructionCache();
    }
    if (library) {
        library->RequestCheck();
    }
    library_selected = false;
    ++context_epoch;
}

void ARM_Recomp::InvalidateCacheRange(u32 start_address, std::size_t length) {
    interpreter->InvalidateCacheRange(start_address, length);
    if (jit) {
        jit->InvalidateCacheRange(start_address, length);
    }
    ++context_epoch;
    // Every core is told, but they share the library.
    if (library && GetID() == 0) {
        library->OnCodeChanged(start_address, length, MakeReader(memory, *page_table));
    }
}

void ARM_Recomp::ClearExclusiveState() {
    context.exclusive = 0;
    interpreter->ClearExclusiveState();
    if (jit) {
        jit->ClearExclusiveState();
    }
}

void ARM_Recomp::SetPageTable(const std::shared_ptr<Memory::PageTable>& page_table_) {
    // The kernel calls this on every context switch, almost always with the same table.
    if (page_table == page_table_ && page_table) {
        return;
    }
    page_table = page_table_;
    // Loading a state gives this core a new timer before it sets the table. An interpreter that
    // went on counting with the old one would never come to the end of a slice.
    interpreter->SetTimer(timer);
    interpreter->SetPageTable(page_table);
    if (jit) {
        jit->SetTimer(timer);
        jit->SetPageTable(page_table);
    }
    context.read_pages = context.write_pages =
        page_table ? page_table->GetPointerArray().data() : nullptr;
    library_selected = false;
    ++context_epoch;
}

std::shared_ptr<Memory::PageTable> ARM_Recomp::GetPageTable() const {
    return page_table;
}

void ARM_Recomp::SetPC(u32 addr) {
    ++context_epoch;
    if (inner) {
        inner->SetPC(addr);
        return;
    }
    context.thumb = addr & 1;
    context.r[15] = addr & ~1u;
}

u32 ARM_Recomp::GetPC() const {
    return inner ? inner->GetPC() : context.r[15];
}

u32 ARM_Recomp::GetReg(int index) const {
    return inner ? inner->GetReg(index) : context.r[index];
}

void ARM_Recomp::SetReg(int index, u32 value) {
    if (inner) {
        inner->SetReg(index, value);
    } else {
        context.r[index] = value;
    }
}

// The ARM11 has 32 single registers. The interface has room for 64.
u32 ARM_Recomp::GetVFPReg(int index) const {
    return inner ? inner->GetVFPReg(index) : vfp[index];
}

void ARM_Recomp::SetVFPReg(int index, u32 value) {
    if (inner) {
        inner->SetVFPReg(index, value);
    } else {
        vfp[index] = value;
    }
}

u32 ARM_Recomp::GetVFPSystemReg(VFPSystemRegister reg) const {
    if (inner) {
        return inner->GetVFPSystemReg(reg);
    }
    switch (reg) {
    case VFP_FPSCR:
        return fpscr;
    case VFP_FPEXC:
        return fpexc;
    default:
        return 0;
    }
}

void ARM_Recomp::SetVFPSystemReg(VFPSystemRegister reg, u32 value) {
    if (inner) {
        inner->SetVFPSystemReg(reg, value);
        return;
    }
    switch (reg) {
    case VFP_FPSCR:
        fpscr = value;
        break;
    case VFP_FPEXC:
        fpexc = value;
        break;
    default:
        break;
    }
}

u32 ARM_Recomp::GetCPSR() const {
    return inner ? inner->GetCPSR() : PackCpsr(context, cpsr_other);
}

void ARM_Recomp::SetCPSR(u32 cpsr) {
    if (inner) {
        inner->SetCPSR(cpsr);
        return;
    }
    UnpackCpsr(context, cpsr_other, cpsr);
}

u32 ARM_Recomp::GetCP15Register(CP15Register reg) const {
    switch (reg) {
    case CP15_THREAD_UPRW:
        return inner ? inner->GetCP15Register(reg) : thread_uprw;
    case CP15_THREAD_URO:
        return context.tls;
    default:
        return 0;
    }
}

void ARM_Recomp::SetCP15Register(CP15Register reg, u32 value) {
    interpreter->SetCP15Register(reg, value);
    if (jit) {
        jit->SetCP15Register(reg, value);
    }
    switch (reg) {
    case CP15_THREAD_UPRW:
        thread_uprw = value;
        break;
    case CP15_THREAD_URO:
        context.tls = value;
        break;
    default:
        break;
    }
}

void ARM_Recomp::SaveContext(ThreadContext& ctx) {
    if (inner) {
        inner->SaveContext(ctx);
        return;
    }
    std::copy_n(context.r, 16, ctx.cpu_registers.begin());
    ctx.cpsr = PackCpsr(context, cpsr_other);
    ctx.fpu_registers = vfp;
    ctx.fpscr = fpscr;
    ctx.fpexc = fpexc;
}

void ARM_Recomp::LoadContext(const ThreadContext& ctx) {
    ++context_epoch;
    if (inner) {
        inner->LoadContext(ctx);
        return;
    }
    std::copy_n(ctx.cpu_registers.begin(), 16, context.r);
    UnpackCpsr(context, cpsr_other, ctx.cpsr);
    vfp = ctx.fpu_registers;
    fpscr = ctx.fpscr;
    fpexc = ctx.fpexc;
}

void ARM_Recomp::PrepareReschedule() {
    halted = true;
    interpreter->PrepareReschedule();
    if (jit) {
        jit->PrepareReschedule();
    }
}

/// Most of a game runs on the first core. nullptr if the game does without recompiled code.
static const ARM_Recomp* FirstCore(const Core::System& system) {
    return system.IsPoweredOn() ? dynamic_cast<const ARM_Recomp*>(&system.GetCore(0)) : nullptr;
}

bool IsRunning(const Core::System& system) {
    const auto* core = FirstCore(system);
    return core && !core->IsOnJit();
}

bool HasJitTakenOver(const Core::System& system) {
    const auto* core = FirstCore(system);
    return core && core->IsOnJit();
}

} // namespace Fusion::Recomp
