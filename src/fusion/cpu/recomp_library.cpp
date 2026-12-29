// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cstring>
#include "common/dynamic_library.h"
#include "common/logging/log.h"
#include "core/memory.h"
#include "fusion/cpu/recomp_library.h"

namespace Fusion::Recomp {

namespace {

constexpr u32 CroMagicOffset = 0x80;
constexpr u32 CroNameOffset = 0xC0;
constexpr u32 CroMagic = 0x304F5243; // "CRO0"
constexpr u32 CroMagicFixed =
    0x44584946; // "FIXD", once the loader has dropped what it no longer needs
constexpr u32 CroHeaderSize = 0x138;
constexpr std::size_t MaxModuleName = 64;

bool IsModule(u32 magic) {
    return magic == CroMagic || magic == CroMagicFixed;
}

u64 HashBytes(const u8* data, std::size_t size) {
    u64 hash = 0xCBF29CE484222325ULL;
    for (std::size_t i = 0; i < size; ++i) {
        hash = (hash ^ data[i]) * 0x100000001B3ULL;
    }
    return hash;
}

} // namespace

Library::Library() = default;

Library::~Library() {
    for (Unit& unit : modules) {
        *unit.host_base = 0;
    }
}

void Library::Unit::FindNatives() {
    for (u32 i = 0; i < count; ++i) {
        if (origins->owners[i] != NoOrigin) {
            continue;
        }
        const u32 address = entries[i].address & ~1u;
        const auto* const pieces_end = origins->pieces + origins->piece_count;
        const auto* const found =
            std::partition_point(origins->pieces, pieces_end,
                                 [address](const Piece& piece) { return piece.end <= address; });
        Native native{.entry = i, .functions = {}};
        const u32 piece = static_cast<u32>(found - origins->pieces);
        for (u32 f = 0; f < origins->count && found != pieces_end; ++f) {
            const auto* const runs = origins->runs + origins->functions[f].first;
            if (std::any_of(runs, runs + origins->functions[f].count, [piece](const PieceRun& run) {
                    return run.first <= piece && piece < run.end;
                })) {
                native.functions.push_back(f);
            }
        }
        natives.push_back(std::move(native));
    }
}

void Library::Unit::BuildTables() {
    const auto offset_of = [this](const Entry& entry) { return entry.address - bias; };
    u32 last = 0;
    for (u32 i = 0; i < count; ++i) {
        last = std::max(last, offset_of(entries[i]));
    }
    span = count == 0 ? 0 : (last | 3) + 1;
    arm.assign(span / 4, nullptr);
    thumb.assign(span / 2, nullptr);
    for (u32 i = 0; i < count; ++i) {
        const u32 offset = offset_of(entries[i]);
        if (origins->owners[i] != NoOrigin && origins->stale[origins->owners[i]] != 0) {
            continue;
        }
        if (offset & 1) {
            thumb[offset >> 1] = entries[i].code;
        } else if ((offset & 2) == 0) {
            arm[offset >> 2] = entries[i].code;
        }
    }
    // Our own code leaves some cases to the game's, which hands back the same address when it has
    // changed. Then the address must not lead here again. Which function has the game's code, the
    // library does not say: often the biggest of those that jump there.
    changed_natives = false;
    for (const Native& native : natives) {
        if (std::any_of(native.functions.begin(), native.functions.end(),
                        [this](u32 function) { return origins->stale[function] != 0; })) {
            changed_natives = true;
            const u32 offset = offset_of(entries[native.entry]);
            ((offset & 1) ? thumb[offset >> 1] : arm[offset >> 2]) = nullptr;
        }
    }
}

void Library::Unit::CheckPieces(std::size_t first, std::size_t last, const GuestReader& read) {
    std::vector<u8> bytes;
    for (std::size_t i = first; i < last; ++i) {
        const Piece& piece = origins->pieces[i];
        bytes.resize(piece.end - piece.start);
        const bool readable = read(base + (piece.start - bias), bytes.data(), bytes.size());
        piece_changed[i] = !readable || HashBytes(bytes.data(), bytes.size()) != piece.hash;
    }
}

u32 Library::Unit::UpdateFunctions() {
    u32 stale = 0;
    for (u32 i = 0; i < origins->count; ++i) {
        const Origin& function = origins->functions[i];
        bool changed = false;
        for (u32 r = function.first; r < function.first + function.count && !changed; ++r) {
            const PieceRun& run = origins->runs[r];
            changed = std::any_of(piece_changed.begin() + run.first,
                                  piece_changed.begin() + run.end, [](u8 flag) { return flag; });
        }
        origins->stale[i] = changed ? 1 : 0;
        origins->starts[i] = changed ? NoStart : function.start;
        stale += changed ? 1 : 0;
    }
    BuildTables();
    return stale;
}

u32 Library::Update(Unit& unit) {
    const u32 stale = unit.UpdateFunctions();
    if (natives) {
        // The library's own code calls them without looking them up here.
        const bool changed = main.changed_natives ||
                             std::any_of(placed.begin(), placed.end(),
                                         [](const Unit* other) { return other->changed_natives; });
        *natives = changed || unit.changed_natives ? 0 : 1;
    }
    return stale;
}

std::shared_ptr<Library> Library::Open(const std::string& path, std::string& error) {
    auto handle = std::make_unique<Common::DynamicLibrary>();
    if (!handle->Load(path)) {
        error = "it could not be loaded: " + std::string{handle->GetLoadError()};
        return nullptr;
    }
    const auto value = [&handle](const char* name) -> const u32* {
        return handle->GetSymbol<const u32*>(name);
    };
    const u32* abi = value("recomp_abi");
    const u32* generation = value("recomp_generation");
    if (!abi || *abi != AbiVersion || !generation || *generation < 3) {
        error = "it was made for another version of Fusion3DS";
        return nullptr;
    }
    const u32* entry_count = value("recomp_entry_count");
    const u32* module_count = value("recomp_module_count");
    const auto* entries = handle->GetSymbol<const Entry*>("recomp_entries");
    const auto* module_list = handle->GetSymbol<const Module*>("recomp_modules");
    const auto* origins = handle->GetSymbol<const Origins*>("recomp_origins");
    if (!entry_count || *entry_count == 0 || !entries || !origins || !module_count ||
        (*module_count != 0 && !module_list)) {
        error = "it is incomplete";
        return nullptr;
    }

    std::shared_ptr<Library> library{new Library};
    library->natives = handle->GetSymbol<u8*>("recomp_natives");
    library->handle = std::move(handle);

    Unit& main = library->main;
    main.name = "executable";
    main.entries = entries;
    main.count = *entry_count;
    main.bias = main.base = entries[0].address & ~0xFFFu;
    main.origins = &origins[0];
    main.piece_changed.assign(origins[0].piece_count, 0);
    main.FindNatives();

    library->modules.resize(*module_count);
    for (u32 i = 0; i < *module_count; ++i) {
        Unit& unit = library->modules[i];
        unit.name = module_list[i].name;
        unit.host_base = module_list[i].base;
        unit.size = module_list[i].size;
        unit.entries = module_list[i].entries;
        unit.count = module_list[i].count;
        unit.origins = &origins[i + 1];
        unit.piece_changed.assign(origins[i + 1].piece_count, 0);
        unit.FindNatives();
        *unit.host_base = 0;
        library->module_index.emplace(unit.name, i);
    }
    return library;
}

u32 Library::FunctionCount() const {
    return main.origins->count;
}

u32 Library::CheckExecutable(const GuestReader& read) {
    needs_check = false;
    main.CheckPieces(0, main.origins->piece_count, read);
    return Update(main);
}

u32 Library::CountStale(std::span<const u8> code) {
    needs_check = true;
    main.CheckPieces(
        0, main.origins->piece_count, [this, code](u32 address, void* out, std::size_t size) {
            const std::size_t offset = address - main.base;
            if (address < main.base || offset > code.size() || size > code.size() - offset) {
                return false;
            }
            std::memcpy(out, code.data() + offset, size);
            return true;
        });
    return Update(main);
}

void Library::Remove(Unit& unit) {
    *unit.host_base = 0;
    unit.base = 0;
    std::erase(placed, &unit);
}

bool Library::Place(u32 address, const GuestReader& read) {
    // The loader maps modules here. The files a game read them from stay in its heap, and look the
    // same.
    if (address < Memory::PROCESS_IMAGE_VADDR || address >= Memory::PROCESS_IMAGE_VADDR_END) {
        return false;
    }
    std::array<u8, CroHeaderSize> header;
    if (!read(address, header.data(), header.size())) {
        return false;
    }
    u32 magic;
    u32 name_address;
    std::memcpy(&magic, header.data() + CroMagicOffset, sizeof(magic));
    std::memcpy(&name_address, header.data() + CroNameOffset, sizeof(name_address));
    if (!IsModule(magic)) {
        return false;
    }
    // The loader turns the header's offsets into addresses.
    if (name_address < address) {
        name_address += address;
    }
    std::string name;
    char c;
    while (name.size() < MaxModuleName &&
           read(name_address + static_cast<u32>(name.size()), &c, 1) && c != '\0') {
        name.push_back(c);
    }
    const auto found = module_index.find(name);
    if (found == module_index.end()) {
        LOG_INFO(Core_ARM11, "Module \"{}\" at {:08X} has no recompiled code", name, address);
        return false;
    }
    Unit& unit = modules[found->second];
    Remove(unit);
    unit.base = address;
    unit.CheckPieces(0, unit.origins->piece_count, read);
    const u32 stale = Update(unit);
    *unit.host_base = address;
    placed.push_back(&unit);
    LOG_INFO(Core_ARM11, "Recompiled module \"{}\" placed at {:08X}, {} of {} functions changed",
             name, address, stale, unit.origins->count);
    return true;
}

void Library::OnCodeChanged(u32 start, std::size_t size, const GuestReader& read) {
    const u64 end = static_cast<u64>(start) + size;

    const auto recheck = [&](Unit& unit) {
        const auto* pieces = unit.origins->pieces;
        const auto* pieces_end = pieces + unit.origins->piece_count;
        const auto address = [&unit](u32 offset) {
            return static_cast<u64>(unit.base) + (offset - unit.bias);
        };
        const auto* first = std::partition_point(
            pieces, pieces_end, [&](const Piece& piece) { return address(piece.end) <= start; });
        const auto* last = std::partition_point(
            first, pieces_end, [&](const Piece& piece) { return address(piece.start) < end; });
        if (first == last) {
            return;
        }
        const std::vector<u8> before = unit.piece_changed;
        unit.CheckPieces(first - pieces, last - pieces, read);
        if (before != unit.piece_changed) {
            const u32 stale = Update(unit);
            LOG_INFO(Core_ARM11, "Code changed in \"{}\", {} functions are now emulated", unit.name,
                     stale);
        }
    };

    if (start < main.base + static_cast<u64>(main.span) && end > main.base) {
        recheck(main);
    }
    const std::vector<Unit*> current = placed;
    for (Unit* unit : current) {
        if (start >= unit->base + static_cast<u64>(unit->size) || end <= unit->base) {
            continue;
        }
        if (start <= unit->base) {
            // The whole module was loaded, unloaded or replaced.
            Remove(*unit);
        } else {
            recheck(*unit);
        }
    }
    if (size >= CroHeaderSize && !modules.empty()) {
        Place(start, read);
    }
}

void Library::FindModules(const std::vector<std::pair<u32, u32>>& regions,
                          const GuestReader& read) {
    const std::vector<Unit*> current = placed;
    for (Unit* unit : current) {
        Remove(*unit);
    }
    if (modules.empty()) {
        return;
    }
    for (const auto& [start, size] : regions) {
        for (u32 offset = 0; offset < size; offset += 0x1000) {
            u32 magic = 0;
            if (read(start + offset + CroMagicOffset, &magic, sizeof(magic)) && IsModule(magic)) {
                Place(start + offset, read);
            }
        }
    }
}

} // namespace Fusion::Recomp
