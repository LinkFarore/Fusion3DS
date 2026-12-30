// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include <exception>
#include <utility>
#include "common/logging/log.h"
#include "common/thread.h"
#include "core/arm/arm_interface.h"
#include "core/loader/loader.h"
#include "fusion/cpu/arm_recomp.h"
#include "fusion/cpu/change_over.h"
#include "fusion/cpu/recomp_library.h"
#include "fusion/cpu/recomp_store.h"

namespace Fusion::Recomp {

namespace {

std::shared_ptr<Library> Open(u64 title_id, const std::string& game_path) try {
    Common::SetCurrentThreadName("ChangeOver");
    // Its own loader, because the game reads its files through the other one all the time
    const auto loader = Loader::GetLoader(game_path);
    if (!loader) {
        return nullptr;
    }
    auto library = OpenForTitle(title_id);
    return library && ShouldRun(title_id, *loader) ? library : nullptr;
} catch (const std::exception& error) {
    LOG_ERROR(Core_ARM11, "The new recompiled code was not used, {}", error.what());
    return nullptr;
}

} // namespace

ChangeOver::ChangeOver(u64 title_id, std::string game_path)
    : opening{std::async(std::launch::async, Open, title_id, std::move(game_path))} {}

ChangeOver::~ChangeOver() = default;

std::optional<bool> ChangeOver::TakeResult() {
    if (!opening.valid() ||
        opening.wait_for(std::chrono::seconds{0}) != std::future_status::ready) {
        return std::nullopt;
    }
    library = opening.get();
    return library != nullptr;
}

std::vector<std::shared_ptr<Core::ARM_Interface>> MakeSuccessors(
    const std::vector<std::shared_ptr<Core::ARM_Interface>>& cores, Core::System& system,
    Memory::MemorySystem& memory, Core::ExclusiveMonitor* exclusive_monitor) {
    std::vector<std::shared_ptr<Core::ARM_Interface>> successors;
    successors.reserve(cores.size());
    for (const auto& core : cores) {
        auto next = std::make_shared<ARM_Recomp>(system, memory, core->GetID(),
                                                 core->GetSharedTimer(), exclusive_monitor);
        // The same as in a save state
        next->SetPageTable(core->GetPageTable());
        Core::ARM_Interface::ThreadContext context;
        core->SaveContext(context);
        next->LoadContext(context);
        for (const CP15Register reg : {CP15_THREAD_UPRW, CP15_THREAD_URO}) {
            next->SetCP15Register(reg, core->GetCP15Register(reg));
        }
        successors.push_back(std::move(next));
    }
    return successors;
}

} // namespace Fusion::Recomp
