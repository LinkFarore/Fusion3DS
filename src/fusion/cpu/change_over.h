// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "common/common_types.h"

namespace Core {
class ARM_Interface;
class ExclusiveMonitor;
class System;
class Timing;
} // namespace Core

namespace Memory {
class MemorySystem;
}

namespace Fusion::Recomp {

class Library;

/// Opens a title's new library while its game goes on, and checks that it fits the game. Both read
/// large files, which must not hold up the game.
class ChangeOver {
public:
    ChangeOver(u64 title_id, std::string game_path);
    ~ChangeOver();

    /// Tells once whether the library can be used, as soon as that is known.
    std::optional<bool> TakeResult();

private:
    std::future<std::shared_ptr<Library>> opening;
    /// Keeps it open for the processors, which ask for it when they run next
    std::shared_ptr<Library> library;
};

/// Makes processors that run a title's library and go on exactly where these ones are.
std::vector<std::shared_ptr<Core::ARM_Interface>> MakeSuccessors(
    const std::vector<std::shared_ptr<Core::ARM_Interface>>& cores, Core::System& system,
    Memory::MemorySystem& memory, Core::Timing& timing, Core::ExclusiveMonitor* exclusive_monitor);

} // namespace Fusion::Recomp
