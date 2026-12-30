// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <unordered_map>
#include "core/arm/arm_interface.h"
#include "fusion/cpu/host_float.h"
#include "fusion/cpu/interpreted_share.h"
#include "fusion/cpu/recomp_abi.h"

namespace Core {
class ARM_DynCom;
class ExclusiveMonitor;
class System;
namespace FastInterp {
class ARM_FastInterp;
}
} // namespace Core

namespace Kernel {
class SVCContext;
}

namespace Memory {
class MemorySystem;
}

namespace Fusion::Recomp {

class Library;

/// What the hybrid CPU did, for tests and the performance overlay.
struct Statistics {
    u64 recompiled_ticks = 0;
    u64 interpreted_ticks = 0;
    u64 jit_ticks = 0;
    u64 recompiled_runs = 0;
    u64 interpreted_blocks = 0;
    u64 single_instructions = 0;
    u64 svcs_in_place = 0;
    u64 svcs_stopped = 0;
};

/**
 * The hybrid CPU. It runs a title's recompiled code wherever there is any, and FastInterp
 * everywhere else, one block at a time until execution is back in recompiled code. Where too much
 * has none, as in a plugin, the JIT takes over for good.
 */
class ARM_Recomp final : public Core::ARM_Interface {
public:
    ARM_Recomp(Core::System& system, Memory::MemorySystem& memory, u32 id,
               std::shared_ptr<Core::Timing::Timer> timer,
               Core::ExclusiveMonitor* exclusive_monitor = nullptr);
    ~ARM_Recomp() override;

    void Run() override;
    void Step() override;
    void ClearInstructionCache() override;
    void InvalidateCacheRange(u32 start_address, std::size_t length) override;
    void ClearExclusiveState() override;
    void SetPageTable(const std::shared_ptr<Memory::PageTable>& page_table) override;

    void SetPC(u32 addr) override;
    u32 GetPC() const override;
    u32 GetReg(int index) const override;
    void SetReg(int index, u32 value) override;
    u32 GetVFPReg(int index) const override;
    void SetVFPReg(int index, u32 value) override;
    u32 GetVFPSystemReg(VFPSystemRegister reg) const override;
    void SetVFPSystemReg(VFPSystemRegister reg, u32 value) override;
    u32 GetCPSR() const override;
    void SetCPSR(u32 cpsr) override;
    u32 GetCP15Register(CP15Register reg) const override;
    void SetCP15Register(CP15Register reg, u32 value) override;

    void SaveContext(ThreadContext& ctx) override;
    void LoadContext(const ThreadContext& ctx) override;
    void PrepareReschedule() override;

    bool HasSingleInstructionBreakAccuracy() override {
        return false;
    }

    /// Uses this library for whatever runs. For tests, which have no title.
    void UseLibrary(std::shared_ptr<Library> library);

    /// Whether the JIT took over, because too much of what runs here has no recompiled code.
    bool IsOnJit() const {
        return on_jit;
    }

    /// Runs recompiled code until it comes back. Returns false when there is none for where the
    /// CPU is. For tests.
    bool RunOnce();

    const Statistics& GetStatistics() const {
        return statistics;
    }

    /// Addresses the interpreter had to take over at, with bit 0 set for Thumb, and how often.
    const std::unordered_map<u32, u64>& GetMissedAddresses() const {
        return missed;
    }

    /// The ticks the interpreter ran from each address it took over at, odd for Thumb
    const std::unordered_map<u32, u64>& GetMissedTicks() const {
        return missed_ticks;
    }

protected:
    std::shared_ptr<Memory::PageTable> GetPageTable() const override;

private:
    struct Callbacks;

    /// Finds the library for the process that is about to run.
    void SelectLibrary();
    void RunRecompiled(Code code);
    void RunInterpreter();
    void RunJit();
    /// Hands over to the JIT when recompiled code does not pay. Does nothing without a JIT.
    void ChooseProcessor();
    void CheckExecutable();
    /// Adds what recompiled code ran since the last call to the timer.
    void FlushTicks();

    Core::System& system;
    Memory::MemorySystem& memory;
    /// What the cores of a JIT share. There is none when the player turned the JIT off.
    Core::ExclusiveMonitor* exclusive_monitor;
    std::unique_ptr<Core::FastInterp::ARM_FastInterp> interpreter;
    std::unique_ptr<Core::ARM_DynCom> single_step;
    std::unique_ptr<Core::ARM_Interface> jit; ///< Made when it is first needed
    std::unique_ptr<Kernel::SVCContext> svc_context;

    std::shared_ptr<Memory::PageTable> page_table;
    std::shared_ptr<Library> library;
    bool library_selected = false;

    Context context{};
    std::array<u32, 64> vfp{};
    u32 fpscr = 0;
    HostFloat our_float = HostFloat::Now();
    HostFloat game_float = our_float;
    u32 fpexc = 0;
    u32 cpsr_other = 0x10; ///< The bits of CPSR that Context has no field for
    u32 thread_uprw = 0;

    /// The interpreter or the JIT while it runs. The registers live there then, because it handles
    /// SVCs itself.
    Core::ARM_Interface* inner = nullptr;
    InterpretedShare interpreted_share;
    std::atomic_bool on_jit = false; ///< The window asks for it too
    bool halted = false;
    /// Goes up whenever something outside the running code changes where it continues.
    u32 context_epoch = 0;
    s32 budget_start = 0;

    Statistics statistics;
    u64 title_id = 0;
    std::unordered_map<u32, u64> missed;
    std::unordered_map<u32, u64> missed_ticks;
};

/// Whether the running game uses recompiled code. No longer once the JIT took over.
bool IsRunning(const Core::System& system);

/// Whether the running game began with recompiled code and the JIT took over.
bool HasJitTakenOver(const Core::System& system);

} // namespace Fusion::Recomp
