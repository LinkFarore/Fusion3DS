// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <utility>
#include "common/logging/log.h"
#include "fusion/import/import_files.h"
#include "fusion/update/replace.h"

namespace fs = std::filesystem;

namespace Fusion::Update {

namespace {

constexpr std::string_view FirstLine = "Fusion3DS update 1";
constexpr std::string_view LastLine = "end";

struct Step {
    enum Kind : char {
        Exchange = '=', ///< The old and the new version have this file
        Add = '+',      ///< Only the new one
        Remove = '-',   ///< Only the old one
    };
    Kind kind;
    std::string name;
};

/// What work/steps holds
struct Steps {
    std::string program; ///< Checksum of the old fusion3ds.exe
    std::vector<Step> steps;
};

fs::path List(const fs::path& work) {
    return work / "steps";
}

/// The list after the last step
fs::path DoneList(const fs::path& work) {
    return work / "done";
}

std::string Write(const Steps& steps) {
    std::string text = std::string{FirstLine} + '\n' + steps.program + '\n';
    for (const Step& step : steps.steps) {
        text += static_cast<char>(step.kind) + step.name + '\n';
    }
    return text + std::string{LastLine} + '\n';
}

/// Nothing if it is not whole
std::optional<Steps> Parse(std::string_view text) {
    std::vector<std::string> lines;
    for (std::size_t end; (end = text.find('\n')) != text.npos; text.remove_prefix(end + 1)) {
        lines.emplace_back(text.substr(0, end));
    }
    if (lines.size() < 3 || lines.front() != FirstLine || lines.back() != LastLine) {
        return std::nullopt;
    }
    Steps steps{.program = lines[1]};
    for (const std::string& line : std::vector(lines.begin() + 2, lines.end() - 1)) {
        if (line.size() < 2 || std::string_view{"=+-"}.find(line[0]) == std::string_view::npos) {
            return std::nullopt;
        }
        steps.steps.push_back({static_cast<Step::Kind>(line[0]), line.substr(1)});
    }
    return steps;
}

/// See replace.h: what is late here is missed most
int Rank(std::string_view name) {
    if (name == WindowsProgram) {
        return 2;
    }
    return name.find('/') == name.npos || name.starts_with("plugins/") ? 1 : 0;
}

/// Files of the old version that the new one does not have, in the folders that are only ours
std::vector<std::string> Leftovers(const fs::path& root, const std::vector<std::string>& files) {
    std::set<std::string> known;
    for (const std::string& file : files) {
        known.insert(Import::Lower(file));
    }
    std::vector<std::string> leftovers;
    // Not from "recompiler" itself: players may keep something beside 3dsrecomp.exe
    for (const std::string folder : {"licences", "plugins", "recompiler/compiler"}) {
        const fs::path path = Inside(root, folder);
        std::error_code error;
        if (fs::symlink_status(path, error).type() != fs::file_type::directory) {
            continue;
        }
        // Does not go into links, whatever they lead to is not ours
        fs::recursive_directory_iterator entries(path, error);
        for (; !error && entries != fs::recursive_directory_iterator{}; entries.increment(error)) {
            std::error_code ignored;
            if (entries->symlink_status(ignored).type() != fs::file_type::regular) {
                continue;
            }
            // Not every library can take long paths apart, so without lexically_relative()
            const fs::path inside{entries->path().native().substr(path.native().size() + 1)};
            std::string name = folder + '/' + Import::ToText(inside);
            std::ranges::replace(name, '\\', '/');
            // What cannot be written down stays
            if (!known.contains(Import::Lower(name)) && name.find('\n') == name.npos &&
                Import::IsThere(Inside(root, name))) {
                leftovers.push_back(std::move(name));
            }
        }
    }
    return leftovers;
}

Steps Plan(const fs::path& root, const fs::path& work, const std::vector<std::string>& files) {
    Steps plan{.program = Sha256(Inside(root, WindowsProgram))};
    for (const std::string& file : files) {
        const fs::path old = Inside(root, file);
        const fs::path fresh = Inside(work / "new", file);
        if (!Import::IsThere(old)) {
            plan.steps.push_back({Step::Add, file});
        } else if (file == WindowsProgram || !Import::AreAlike(old, fresh, ~u64{0})) {
            plan.steps.push_back({Step::Exchange, file});
        }
    }
    for (std::string& file : Leftovers(root, files)) {
        plan.steps.push_back({Step::Remove, std::move(file)});
    }
    std::ranges::stable_sort(plan.steps, {}, [](const Step& step) { return Rank(step.name); });
    return plan;
}

bool MoveInto(const fs::path& from, const fs::path& to, const MoveFunction& move) {
    std::error_code error;
    if (!Import::MakeFolders(to.parent_path(), error) || !move(from, to)) {
        LOG_ERROR(Frontend, "Could not move {} to {}", Import::ToText(from), Import::ToText(to));
        return false;
    }
    return true;
}

/// Undoes the steps, whichever of them were done. What is on the drive tells that, so this can be
/// cut off itself and done again.
bool GoBack(const fs::path& root, const fs::path& work, const std::vector<Step>& steps,
            const MoveFunction& move) {
    bool is_back = true;
    for (auto step = steps.rbegin(); step != steps.rend(); ++step) {
        const fs::path place = Inside(root, step->name);
        const fs::path old = Inside(work / "old", step->name);
        const fs::path fresh = Inside(work / "new", step->name);
        const bool has_old = step->kind != Step::Add && !IsGone(old);
        const bool is_added = step->kind == Step::Add && IsGone(fresh);
        if ((has_old || is_added) && !IsGone(place)) {
            is_back = MoveInto(place, fresh, move) && is_back;
        }
        if (has_old) {
            is_back = MoveInto(old, place, move) && is_back;
        }
    }
    if (!is_back || Import::HasFiles(work / "old")) {
        return false; // The list stays, and with it the old files
    }
    std::error_code error;
    fs::remove(List(work), error);
    return !error;
}

} // Anonymous namespace

bool IsOurs(const fs::path& root) {
    const auto is_file = [&root](std::string_view name) {
        std::error_code error;
        return fs::is_regular_file(Inside(root, name), error);
    };
    // The files below are gone for a moment while they are exchanged. The work folder has to be
    // looked for first, because the clean-up may bring them back right now.
    return Import::IsFolder(root / "update.tmp") ||
           // A folder that was built by hand has no licences.
           (is_file("recompiler/3dsrecomp.exe") && Import::IsFolder(root / "licences") &&
            is_file("plugins/platforms/qwindows.dll"));
}

bool Replace(const fs::path& root, const fs::path& work, const std::vector<std::string>& files,
             const MoveFunction& move) {
    const Steps plan = Plan(root, work, files);
    if (plan.program.empty() || Import::WriteText(List(work), Write(plan))) {
        return false;
    }
    for (const Step& step : plan.steps) {
        const fs::path place = Inside(root, step.name);
        const bool is_done =
            (step.kind == Step::Add || MoveInto(place, Inside(work / "old", step.name), move)) &&
            (step.kind == Step::Remove || MoveInto(Inside(work / "new", step.name), place, move));
        if (!is_done) {
            GoBack(root, work, plan.steps, move);
            return false;
        }
    }
    std::error_code error;
    // If not, SettleSteps() sees that nothing is left to do
    fs::rename(List(work), DoneList(work), error);
    LOG_INFO(Frontend, "{} files exchanged", plan.steps.size());
    return true;
}

bool SettleSteps(const fs::path& root, const fs::path& work, const MoveFunction& move) {
    if (IsGone(List(work))) {
        return true;
    }
    const auto text = Import::ReadText(List(work));
    if (!text) {
        return false;
    }
    const auto steps = Parse(*text); // It is whole before the first file is moved
    const fs::path program = Inside(root, WindowsProgram);
    bool is_over = !steps || (Import::IsThere(program) &&
                              Import::IsThere(Inside(work / "old", WindowsProgram)) &&
                              IsGone(Inside(work / "new", WindowsProgram)));
    if (!is_over && !IsGone(program)) {
        const std::string sum = Sha256(program);
        if (sum.empty()) {
            return false;
        }
        // Somebody has unpacked another version by hand since then. Nothing of that may be moved.
        is_over = sum != steps->program;
    }
    if (is_over) {
        std::error_code error;
        fs::remove(List(work), error);
        return !error;
    }
    LOG_WARNING(Frontend, "The last update was cut off, going back to the version before it");
    return GoBack(root, work, steps->steps, move);
}

bool UndoSteps(const fs::path& root, const fs::path& work, const MoveFunction& move) {
    const auto text = Import::ReadText(DoneList(work));
    const auto steps = text ? Parse(*text) : std::nullopt;
    // If this is cut off, the next start goes on with it
    const fs::path program = Inside(root, WindowsProgram);
    return steps && !Import::WriteText(List(work), *text) &&
           // If the new program cannot be taken away, all of the new version stays
           (IsGone(program) || MoveInto(program, Inside(work / "new", WindowsProgram), move)) &&
           GoBack(root, work, steps->steps, move);
}

} // namespace Fusion::Update
