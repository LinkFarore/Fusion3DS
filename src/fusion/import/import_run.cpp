// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <ctime>
#include <map>
#include <span>
#include <system_error>
#include <tuple>
#include <utility>
#include <fmt/format.h>
#include "common/logging/log.h"
#include "fusion/import/import_files.h"
#include "fusion/import/import_folder.h"
#include "fusion/mii/mii_file.h"

namespace fs = std::filesystem;

namespace Fusion::Import {

namespace {

/// Says which saves are being exchanged. In our user folder. More than one only if some could not
/// be ended, such as those on a drive that is not there.
constexpr std::string_view SwapFile = "import_unfinished";
/// Says what can be left half copied if the program is killed. In our user folder.
constexpr std::string_view PartsFile = "import_parts";
/// Is there while something is brought over. In our user folder.
constexpr std::string_view LockFile = "import_lock";

constexpr std::size_t BufferSize = 1 << 20;
/// What a file costs beside its bytes, for the progress
constexpr u64 FileCost = 16 << 10;
/// What a file can take on the drive beyond its bytes
constexpr u64 FileWaste = 4 << 10;
/// Is left free, because the system and the program need some room as well
constexpr u64 SpareRoom = 64 << 20;

struct Swap {
    fs::path to;
    fs::path part;
    fs::path aside;
};

/// Paths with a zero byte after each
std::string JoinPaths(const std::vector<fs::path>& paths) {
    std::string text;
    for (const fs::path& path : paths) {
        text += ToText(path);
        text += '\0';
    }
    return text;
}

std::vector<fs::path> ReadPaths(const fs::path& file) {
    const std::string text = ReadText(file).value_or(std::string{});
    std::vector<fs::path> paths;
    std::size_t at = 0;
    for (auto end = text.find('\0'); end != std::string::npos; end = text.find('\0', at)) {
        paths.push_back(FromText(std::string_view{text}.substr(at, end - at)));
        at = end + 1;
    }
    return paths;
}

std::vector<Swap> ReadSwaps(const fs::path& file) {
    const auto paths = ReadPaths(file);
    std::vector<Swap> swaps;
    for (std::size_t i = 0; i + 2 < paths.size(); i += 3) {
        const Swap swap{paths[i], paths[i + 1], paths[i + 2]};
        // Nothing else may be touched, whatever the file says
        if (swap.part == WithSuffix(swap.to, PartSuffix) &&
            swap.aside.parent_path() == swap.to.parent_path() && swap.to.is_absolute()) {
            swaps.push_back({Root(swap.to), Root(swap.part), Root(swap.aside)});
        }
    }
    return swaps;
}

std::error_code WriteSwaps(const fs::path& file, const std::vector<Swap>& swaps) {
    std::error_code error;
    if (swaps.empty()) {
        fs::remove(file, error);
        return error;
    }
    std::vector<fs::path> paths;
    for (const Swap& swap : swaps) {
        paths.insert(paths.end(), {swap.to, swap.part, swap.aside});
    }
    return WriteText(file, JoinPaths(paths));
}

void RemoveAll(const fs::path& path) {
    std::error_code error;
    fs::remove_all(path, error);
}

/// After an exchange that was interrupted, puts the new save or ours in its place. Returns false if
/// that has to wait.
bool EndSwap(const Swap& swap) {
    if (IsThere(swap.to)) {
        RemoveAll(swap.part); // Ours has not been moved yet, or it was finished
        return true;
    }
    if (!IsFolder(swap.to.parent_path())) {
        return false; // Its drive is not there
    }
    std::error_code error;
    if (IsThere(swap.part) && Move(swap.part, swap.to, error)) { // It is complete
        return true;
    }
    if (IsThere(swap.aside) && Move(swap.aside, swap.to, error)) {
        RemoveAll(swap.part);
        return true;
    }
    return !error;
}

/// Ends what a killed program has begun in this folder.
void CleanUp(const fs::path& user) {
    const fs::path file = user / FromText(SwapFile);
    std::vector<Swap> left;
    for (const Swap& swap : ReadSwaps(file)) {
        if (!EndSwap(swap)) {
            LOG_ERROR(Frontend, "The save {} could not be put back", ToText(swap.to));
            left.push_back(swap); // At a later start
        }
    }
    WriteSwaps(file, left);

    const fs::path list = user / FromText(PartsFile);
    for (const fs::path& part : ReadPaths(list)) {
        // Nothing else may be touched, whatever the file says
        if (part.is_absolute() && ToText(part.filename()).ends_with(PartSuffix) &&
            std::ranges::find(left, Root(part), &Swap::part) == left.end()) {
            RemoveAll(Root(part));
        }
    }
    std::error_code error;
    fs::remove(list, error);
    fs::remove(WithSuffix(list, PartSuffix), error);
}

/// Copies the items one after the other.
class Runner {
public:
    Runner(Plan& plan_, const RunOptions& options_, Outcome& outcome_)
        : plan{plan_}, options{options_}, outcome{outcome_}, buffer(BufferSize),
          swap_file{plan_.ours.user / FromText(SwapFile)}, swaps{ReadSwaps(swap_file)} {}

    void Run(const Choice& choice) {
        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < plan.items.size(); ++i) {
            if (Takes(plan.items[i], choice)) {
                order.push_back(i);
                progress.total += Cost(plan.items[i]);
            }
        }
        WriteParts(order);
        // Small and important things first, and the extra data of a game right after its save, so
        // that a stop parts them only seldom
        std::ranges::stable_sort(order, {}, [this](std::size_t i) {
            const Item& item = plan.items[i];
            const bool of_game = item.kind == Kind::Save || item.kind == Kind::ExtraData;
            return std::tuple{SectionOf(item.kind), !of_game, of_game ? item.title_id : 0};
        });
        for (const std::size_t i : order) {
            progress.item = i;
            const u64 before = progress.done;
            if (!Tell()) {
                break;
            }
            Bring(plan.items[i]);
            if (outcome.stopped || outcome.drive_full) {
                break;
            }
            // Also if it was larger or smaller than expected
            progress.done = before + Cost(plan.items[i]);
        }
        Tell();
        std::error_code ignored;
        fs::remove(plan.ours.user / FromText(PartsFile), ignored);
    }

    static bool Takes(const Item& item, const Choice& choice) {
        // A save that is chosen by itself comes also without the others
        return item.CanReplace() ? item.replace
                                 : item.state == State::New &&
                                       choice[static_cast<std::size_t>(SectionOf(item.kind))];
    }

private:
    static u64 Cost(const Item& item) {
        return item.bytes + item.files * FileCost;
    }

    /// So that `Recover` finds what a killed program has left
    void WriteParts(const std::vector<std::size_t>& order) {
        std::vector<fs::path> parts{WithSuffix(swap_file, PartSuffix)};
        for (const std::size_t i : order) {
            parts.push_back(WithSuffix(plan.items[i].to, PartSuffix));
        }
        // If this fails, then so does the rest, and that says why
        WriteText(plan.ours.user / FromText(PartsFile), JoinPaths(parts));
    }

    bool Tell() {
        if (!outcome.stopped && options.progress && !options.progress(progress)) {
            outcome.stopped = true;
        }
        return !outcome.stopped;
    }

    void Problem(const fs::path& path, Reason reason, int code = 0) {
        LOG_WARNING(Frontend, "Not brought over: {} (reason {}, code {})", ToText(path),
                    static_cast<int>(reason), code);
        outcome.problems.push_back({ToText(path), reason, code});
        outcome.drive_full = outcome.drive_full || reason == Reason::NoRoom;
    }

    void Bring(Item& item) {
        if (item.kind == Kind::ExtraData && item.title_id != 0 && HasOtherSave(item.title_id)) {
            item.state = State::Failed; // The save has said why
            return;
        }
        // Looked at again, because time has passed since the plan was made
        if (IsInside(item.to, plan.source.folders)) {
            item.state = State::Shared;
            return;
        }
        if (IsLink(item.to)) {
            std::error_code error;
            if (const fs::path real = fs::canonical(item.to, error); !error) {
                item.to = Root(real);
            }
        }
        if (std::ranges::find(swaps, item.to, &Swap::to) != swaps.end()) {
            // What is there now is a whole save, which `Recover` still has to put in its place
            Problem(item.to, Reason::CannotWrite);
            item.state = State::Failed;
            return;
        }
        std::error_code error;
        if (!MakeFolders(item.to.parent_path(), error)) {
            Problem(item.to.parent_path(), ReasonOf(error, true), error.value());
            item.state = State::Failed;
            return;
        }
        if (item.kind == Kind::PlayTime) {
            BringPlayTime(item);
        } else if (item.kind == Kind::Miis) {
            BringMiis(item);
        } else if (item.kind == Kind::GameSettings) {
            BringGameSettings(item);
        } else {
            BringFiles(item);
        }
    }

    /// Whether the save of a game did not come over now, so that extra data would not fit to it
    bool HasOtherSave(u64 title_id) const {
        return std::ranges::any_of(plan.items, [title_id](const Item& item) {
            return item.kind == Kind::Save && item.title_id == title_id &&
                   (item.state == State::Failed || item.state == State::Kept);
        });
    }

    void Finish(Item& item, const std::error_code& error) {
        if (error) {
            Problem(item.to, ReasonOf(error, true), error.value());
        }
        item.state = error ? State::Failed : State::Done;
        progress.done += Cost(item);
    }

    void BringPlayTime(Item& item) {
        int code = 0;
        const auto theirs = ReadText(item.from, &code);
        if (!theirs) {
            Problem(item.from, ReasonOf(FromErrno(code), false), code);
            item.state = State::Failed;
            return;
        }
        const auto mine = ReadText(item.to, &code);
        if (!mine && IsThere(item.to)) {
            // Writing only theirs would delete ours
            Problem(item.to, ReasonOf(FromErrno(code), false), code);
            item.state = State::Failed;
            return;
        }
        PlayTimes times = ParsePlayTimes(mine.value_or(std::string{}));
        AddPlayTimes(times, ParsePlayTimes(*theirs));
        Finish(item, WriteText(item.to, WritePlayTimes(times)));
    }

    /// No game runs meanwhile, because the window that starts this is in the way.
    void BringMiis(Item& item) {
        int code = 0;
        const auto theirs = ReadText(item.from, &code);
        if (!theirs || !MiiFile::IsWhole(BytesOf(*theirs))) {
            Problem(item.from, theirs ? Reason::Changed : ReasonOf(FromErrno(code), false), code);
            item.state = State::Failed;
            return;
        }
        const auto mine = ReadText(item.to, &code);
        if (!mine && IsThere(item.to)) {
            Problem(item.to, ReasonOf(FromErrno(code), false), code);
            item.state = State::Failed;
            return;
        }
        std::string text = *theirs;
        std::error_code error;
        if (mine) {
            item.aside = FreeName(item.to);
            error = WriteText(item.aside, *mine);
            if (MiiFile::IsWhole(BytesOf(*mine))) {
                const auto merged = MiiFile::Merge(BytesOf(*mine), BytesOf(*theirs));
                text.assign(merged.file.begin(), merged.file.end());
                LOG_INFO(Frontend, "{} Miis came over, {} had no room", merged.added,
                         merged.left_out);
            }
        }
        if (!error) {
            error = WriteText(item.to, text);
        }
        if (error && !item.aside.empty()) {
            std::error_code ignored;
            fs::remove(item.aside, ignored); // Ours is still in its place
            item.aside.clear();
        }
        Finish(item, error);
    }

    static std::span<const u8> BytesOf(const std::string& text) {
        return {reinterpret_cast<const u8*>(text.data()), text.size()};
    }

    void BringGameSettings(Item& item) {
        int code = 0;
        const auto theirs = ReadText(item.from, &code);
        if (!theirs) {
            Problem(item.from, ReasonOf(FromErrno(code), false), code);
            item.state = State::Failed;
            return;
        }
        if (IsThere(item.to)) {
            item.state = State::Kept;
            return;
        }
        Finish(item,
               WriteText(item.to, FilterGameSettings(*theirs, ForbiddenFolders(plan.source))));
    }

    void BringFiles(Item& item) {
        const fs::path part = WithSuffix(item.to, PartSuffix);
        RemoveAll(part); // Of a run that was killed
        bool copied = false;
        // A second try if another program has written to it in the meantime
        for (int tries = 0; tries < 2 && !copied; ++tries) {
            const auto before = item.whole ? ListFiles(item.from) : std::vector<FoundFile>{};
            const std::size_t problems = outcome.problems.size();
            const u64 done = progress.done;
            copied = Copy(item, part);
            if (outcome.stopped || outcome.drive_full) {
                break;
            }
            if (copied && item.whole && ListFiles(item.from) != before) {
                copied = false;
                Problem(item.from, Reason::Changed);
            }
            if (!copied) {
                RemoveAll(part);
                if (outcome.problems.back().reason != Reason::Changed) {
                    break;
                }
                if (tries == 0) {
                    outcome.problems.resize(problems);
                    progress.done = done;
                }
            }
        }
        if (!copied || outcome.stopped) {
            RemoveAll(part);
            if (!outcome.stopped) {
                item.state = State::Failed;
            }
            return;
        }
        PutInPlace(item, part);
    }

    /// Copies to the temporary name. Returns whether it is good for use.
    bool Copy(const Item& item, const fs::path& part) {
        std::error_code error;
        const fs::file_status status = fs::status(item.from, error);
        if (status.type() == fs::file_type::regular) {
            FoundFile file{{}, fs::file_size(item.from, error), {}};
            file.time = fs::last_write_time(item.from, error);
            return CopyFile(item.from, part, file, true);
        }
        if (status.type() != fs::file_type::directory) {
            Problem(item.from,
                    status.type() == fs::file_type::not_found ? Reason::LinkBroken : Reason::NoFile,
                    error.value());
            return false;
        }
        if (!fs::create_directory(part, error)) {
            Problem(part, ReasonOf(error, true), error.value());
            return false;
        }
        bool good = true;
        std::size_t copied = 0;
        const auto go_on = [&] {
            return !outcome.stopped && !outcome.drive_full && (good || !item.whole);
        };
        const Visitor visitor{
            .file =
                [&](const FoundFile& file) {
                    const bool done =
                        CopyFile(item.from / file.relative, part / file.relative, file, item.whole);
                    copied += done ? 1 : 0;
                    good = good && done;
                    return go_on();
                },
            .folder =
                [&](const fs::path& relative) {
                    std::error_code make_error;
                    fs::create_directory(part / relative, make_error);
                    if (make_error) {
                        Problem(part / relative, ReasonOf(make_error, true), make_error.value());
                        good = false;
                    }
                    return go_on();
                },
            .problem =
                [&](const fs::path& path, Reason reason, int code) {
                    Problem(path, reason, code);
                    good = false;
                },
        };
        Walk(item.from, visitor);
        return go_on() && (good || copied != 0);
    }

    bool CopyFile(const fs::path& from, const fs::path& to, const FoundFile& expected, bool sync) {
        File source(from, false);
        if (!source) {
            Problem(from, ReasonOf(FromErrno(source.Error()), false), source.Error());
            return false;
        }
        File target(to, true);
        if (!target) {
            Problem(to, ReasonOf(FromErrno(target.Error()), true), target.Error());
            return false;
        }
        u64 size = 0;
        for (bool more = true; more;) {
            const std::size_t bytes = source.Read(buffer);
            if (!source) {
                Problem(from, ReasonOf(FromErrno(source.Error()), false), source.Error());
                break;
            }
            if (bytes != 0) {
                const int fault = options.fail_write ? options.fail_write(written) : 0;
                if (fault != 0 || !target.Write(buffer.data(), bytes)) {
                    const int code = fault != 0 ? fault : target.Error();
                    Problem(to, ReasonOf(FromErrno(code), true), code);
                    break;
                }
            }
            size += bytes;
            written += bytes;
            progress.done += bytes;
            more = bytes == buffer.size();
            if (!Tell()) {
                break;
            }
            if (!more) {
                progress.done += FileCost;
                if ((sync && !target.Sync()) || !target.Close()) {
                    Problem(to, ReasonOf(FromErrno(target.Error()), true), target.Error());
                    break;
                }
                if (size != expected.bytes) {
                    Problem(from, Reason::Changed);
                    break;
                }
                std::error_code error;
                fs::last_write_time(to, expected.time, error); // Not worth a word if it fails
                return true;
            }
        }
        target.Close();
        std::error_code error;
        fs::remove(to, error);
        return false;
    }

    void PutInPlace(Item& item, const fs::path& part) {
        std::error_code error;
        if (item.state == State::New) {
            if (IsThere(item.to)) {
                if (HasFiles(item.to) || !RemoveEmptyFolders(item.to)) {
                    // It has come up in the meantime
                    RemoveAll(part);
                    item.state = State::Kept;
                    return;
                }
            }
            if (!Move(part, item.to, error)) {
                RemoveAll(part);
                Problem(item.to, ReasonOf(error, true), error.value());
                item.state = State::Failed;
                return;
            }
            SyncFolder(item.to.parent_path());
            item.state = State::Done;
            return;
        }

        const Swap swap{item.to, part, FreeName(item.to)};
        const auto step = [this](int number) {
            if (options.before_exchange) {
                options.before_exchange(number);
            }
        };
        step(0);
        // From here on, `Recover` knows what to do
        swaps.push_back(swap);
        error = WriteSwaps(swap_file, swaps);
        if (!error) {
            step(1);
            if (Move(swap.to, swap.aside, error)) {
                step(2);
                if (!Move(swap.part, swap.to, error)) {
                    std::error_code back;
                    Move(swap.aside, swap.to, back);
                }
            }
        }
        const bool ended = IsThere(swap.to);
        if (error) {
            if (ended) {
                RemoveAll(part); // Otherwise `Recover` needs it whole
            } else {
                item.aside = swap.aside;
            }
            Problem(item.to, ReasonOf(error, true), error.value());
            item.state = State::Failed;
        } else {
            SyncFolder(item.to.parent_path());
            item.aside = swap.aside;
            item.state = State::Done;
        }
        if (ended) {
            swaps.pop_back();
            WriteSwaps(swap_file, swaps);
        }
    }

    /// For our own save, beside the other one
    static fs::path FreeName(const fs::path& path) {
        const std::time_t now = std::time(nullptr);
        std::array<char, 32> date{};
        std::strftime(date.data(), date.size(), "%Y%m%d-%H%M%S", std::localtime(&now));
        for (int i = 0;; ++i) {
            const fs::path name =
                WithSuffix(path, i == 0 ? fmt::format("{}{}", AsideMark, date.data())
                                        : fmt::format("{}{}-{}", AsideMark, date.data(), i));
            if (!IsThere(name)) {
                return name;
            }
        }
    }

    Plan& plan;
    const RunOptions& options;
    Outcome& outcome;
    std::vector<u8> buffer;
    const fs::path swap_file;
    std::vector<Swap> swaps; ///< Those that are not ended
    Progress progress;
    u64 written = 0;
};

} // Anonymous namespace

std::optional<Space> SpaceOnDrive(const fs::path& folder) {
    std::error_code error;
    fs::path there = folder;
    while (!fs::exists(there, error)) {
        const fs::path parent = there.parent_path();
        if (parent.empty() || parent == there) {
            return std::nullopt;
        }
        there = parent;
    }
    const fs::space_info info = fs::space(there, error);
    if (error || info.available == static_cast<std::uintmax_t>(-1)) {
        return std::nullopt;
    }
    return Space{info.capacity, info.available};
}

std::optional<Shortage> FindShortage(const Plan& plan, const Choice& choice,
                                     const SpaceOf& space_of) {
    std::map<fs::path, std::optional<Space>> known;
    struct Drive {
        Space space;
        u64 needed;
    };
    std::vector<Drive> drives;
    for (const Item& item : plan.items) {
        if (!Runner::Takes(item, choice)) {
            continue;
        }
        const fs::path folder = item.to.parent_path();
        const auto [it, is_new] = known.try_emplace(folder);
        if (is_new) {
            it->second = space_of(folder);
        }
        if (!it->second) {
            continue; // It is noticed when it is full
        }
        // Folders with the same numbers are on the same drive
        auto drive = std::ranges::find(drives, *it->second, &Drive::space);
        if (drive == drives.end()) {
            drive = drives.insert(drives.end(), {*it->second, SpareRoom});
        }
        drive->needed += item.bytes + item.files * FileWaste;
    }
    for (const Drive& drive : drives) {
        if (drive.needed > drive.space.available) {
            return Shortage{drive.needed, drive.space.available};
        }
    }
    return std::nullopt;
}

Outcome Run(Plan& plan, const Choice& choice, const RunOptions& options) {
    Outcome outcome;
    std::error_code error;
    MakeFolders(plan.ours.user, error);
    const Lock lock(plan.ours.user / FromText(LockFile));
    if (lock.IsBusy()) {
        outcome.stopped = true;
        outcome.problems.push_back({ToText(plan.ours.user), Reason::Changed});
        return outcome;
    }
    CleanUp(plan.ours.user);
    if (auto shortage = FindShortage(plan, choice, options.space_of)) {
        outcome.shortage = shortage;
        return outcome;
    }
    Runner(plan, options, outcome).Run(choice);
    return outcome;
}

void Recover(const fs::path& our_user_folder) {
    const fs::path user = Root(our_user_folder);
    if (!IsThere(user / FromText(SwapFile)) && !IsThere(user / FromText(PartsFile))) {
        return;
    }
    const Lock lock(user / FromText(LockFile));
    if (!lock.IsBusy()) {
        CleanUp(user);
    }
}

std::vector<std::string> TakeSettings(const Source& source, const Folders& ours, u32 parts,
                                      std::vector<Problem>& problems) {
    const fs::path from = Root(source.folders.config) / FromText(ConfigFile);
    fs::path to = Root(ours.config) / FromText(ConfigFile);
    int code = 0;
    const auto theirs = ReadText(from, &code);
    if (!theirs) {
        problems.push_back({ToText(from), ReasonOf(FromErrno(code), false), code});
        return {};
    }
    if (IsInside(to, source.folders)) {
        problems.push_back({ToText(to), Reason::CannotWrite});
        return {};
    }
    std::error_code error;
    if (IsLink(to)) {
        // The file that it leads to is the one to change, and the link stays
        if (const fs::path real = fs::canonical(to, error); !error) {
            to = Root(real);
        }
    }
    MakeFolders(to.parent_path(), error);
    const auto before = ReadText(to, &code);
    if (!before && IsThere(to)) {
        problems.push_back({ToText(to), ReasonOf(FromErrno(code), false), code});
        return {};
    }
    Ini settings = Ini::Parse(before.value_or(std::string{}));
    auto left_out = MergeSettings(settings, Ini::Parse(*theirs), parts, ForbiddenFolders(source));
    error = WriteText(to, settings.Text());
    if (error) {
        problems.push_back({ToText(to), ReasonOf(error, true), error.value()});
        return {};
    }
    return left_out;
}

bool HasOwnSettings(const Folders& ours) {
    return HasOwnSettings(ReadIni(Root(ours.config) / FromText(ConfigFile)));
}

} // namespace Fusion::Import
