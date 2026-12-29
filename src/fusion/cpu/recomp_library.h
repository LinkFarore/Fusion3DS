// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>
#include "common/common_types.h"
#include "fusion/cpu/recomp_abi.h"

namespace Common {
class DynamicLibrary;
}

namespace Fusion::Recomp {

/// Reads guest memory. Returns false when any byte of the range is not mapped.
using GuestReader = std::function<bool(u32 address, void* out, std::size_t size)>;

/**
 * A title's recompiled code. It checks the code against what is in guest memory, so functions
 * that a mod or an update changed are never run, and it tracks where run-time modules (CROs) are.
 */
class Library {
public:
    /// Loads a library. Returns nullptr and fills in `error` when it cannot be used.
    static std::shared_ptr<Library> Open(const std::string& path, std::string& error);

    ~Library();

    /// Finds the code for an address, with bit 0 set for Thumb. Returns nullptr when there is none.
    Code Lookup(u32 address) const {
        const u32 offset = address - main.base;
        if (offset < main.span) {
            return main.Find(offset);
        }
        for (const Unit* unit : placed) {
            const u32 in_module = address - unit->base;
            if (in_module < unit->span) {
                return unit->Find(in_module);
            }
        }
        return nullptr;
    }

    /// Checks the executable's code against guest memory. Returns the number of stale functions.
    u32 CheckExecutable(const GuestReader& read);

    /// Called when guest code in a range may have changed, or a module was loaded or unloaded.
    void OnCodeChanged(u32 start, std::size_t size, const GuestReader& read);

    /// Finds every loaded module again, for example after a save state was loaded.
    void FindModules(const std::vector<std::pair<u32, u32>>& regions, const GuestReader& read);

    /// Asks for the whole check again before the code runs next, after a save state was loaded.
    void RequestCheck() {
        needs_check = true;
    }
    bool NeedsCheck() const {
        return needs_check;
    }

    /// How many functions would be stale with this code, without changing what runs. `code` is what
    /// the executable has from its first address on.
    u32 CountStale(std::span<const u8> code);

    u32 EntryCount() const {
        return static_cast<u32>(main.count);
    }
    u32 FunctionCount() const;
    std::size_t ModuleCount() const {
        return modules.size();
    }
    std::size_t PlacedModuleCount() const {
        return placed.size();
    }

private:
    /// The executable or one module.
    struct Unit {
        std::string name;
        u32 base = 0; ///< Guest address that offset 0 stands for
        u32 span = 0; ///< Offsets at or past this hold no code
        u32 size = 0;
        u32* host_base = nullptr; ///< Where the library reads a module's address, or nullptr
        const Entry* entries = nullptr;
        u32 count = 0;
        u32 bias = 0; ///< What to subtract from an entry's address to get an offset
        const Origins* origins = nullptr;
        std::vector<Code> arm;   ///< Indexed by offset / 4
        std::vector<Code> thumb; ///< Indexed by offset / 2
        std::vector<u8> piece_changed;
        bool changed_natives = false; ///< Whether the code behind one of `natives` has changed

        /// An entry that runs our own code in place of the game's, such as a division
        struct Native {
            u32 entry;
            std::vector<u32> functions; ///< All that have the game's code for it
        };
        std::vector<Native> natives;

        void FindNatives();
        Code Find(u32 offset) const {
            return (offset & 1) ? thumb[offset >> 1] : (offset & 2) ? nullptr : arm[offset >> 2];
        }
        void BuildTables();
        void CheckPieces(std::size_t first, std::size_t last, const GuestReader& read);
        u32 UpdateFunctions();
    };

    Library();

    u32 Update(Unit& unit);

    bool Place(u32 address, const GuestReader& read);
    void Remove(Unit& unit);

    std::unique_ptr<Common::DynamicLibrary> handle;
    Unit main;
    std::vector<Unit> modules;
    std::unordered_map<std::string, std::size_t> module_index;
    std::vector<Unit*> placed;
    u8* natives = nullptr; ///< Whether the library may run functions of its own, or nullptr
    bool needs_check = true;
};

} // namespace Fusion::Recomp
