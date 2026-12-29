// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <numeric>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>
#ifndef _WIN32
#include <csignal>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <boost/crc.hpp>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include "common/common_types.h"
#include "fusion/import/import_folder.h"
#include "fusion/import/running.h"
#include "fusion/mii/mii_file.h"

namespace fs = std::filesystem;
using namespace Fusion::Import;
using namespace std::chrono_literals;

namespace {

constexpr Choice Everything{true, true, true, true, true, true};
constexpr std::string_view PartSuffix = ".f3ds-part";
constexpr std::string_view SwapFile = "import_unfinished";
constexpr std::string_view PartsFile = "import_parts";

const std::string Zero(32, '0');
const std::string Card = "sdmc/Nintendo 3DS/" + Zero + '/' + Zero + '/';
const std::string Console = "nand/data/" + Zero + '/';
const std::string Zelda = Card + "title/00040000/00030800/data";
const std::string Mario = Card + "title/00040000/00054000/data";
const std::string ZeldaExtra = Card + "extdata/00000000/00000308";
constexpr u64 ZeldaId = 0x0004000000030800;

/// A path that is written with "/"
fs::path At(const fs::path& folder, std::string_view name) {
    return (folder / FromText(name)).make_preferred();
}

/// So that all functions take it, however long it is
fs::path Long(const fs::path& path) {
#ifdef _WIN32
    return WithLongPrefix(path.wstring());
#else
    return path;
#endif
}

/// Returns whether there is one now.
bool MakeLink(const fs::path& to, const fs::path& link, bool is_folder) {
    std::error_code error;
    if (is_folder) {
        fs::create_directory_symlink(to, link, error);
    } else {
        fs::create_symlink(to, link, error);
    }
    return !error && fs::is_symlink(link, error);
}

void Write(const fs::path& folder, std::string_view name, std::string_view text,
           std::chrono::minutes age = 60min) {
    const fs::path path = At(folder, name);
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
    // Whole seconds, so that every file system keeps them
    fs::last_write_time(
        path, std::chrono::floor<std::chrono::seconds>(fs::file_time_type::clock::now() - age));
}

std::string Read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

std::string Read(const fs::path& folder, std::string_view name) {
    return Read(At(folder, name));
}

/// Everything in a folder: names, contents, times and links
using Picture = std::map<std::string, std::string>;
Picture TakePicture(const fs::path& folder, bool with_times = true) {
    Picture picture;
    const auto time = [&](const fs::path& path) {
        return with_times ? fmt::format(" {}", fs::last_write_time(path).time_since_epoch().count())
                          : std::string{};
    };
    if (!fs::exists(folder)) {
        return picture;
    }
    picture["."] = time(folder);
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        const std::string name = ToText(entry.path().lexically_relative(folder));
        if (entry.is_symlink()) {
            picture[name] = "link " + ToText(fs::read_symlink(entry.path()));
        } else if (entry.is_directory()) {
            picture[name] = "folder" + time(entry.path());
        } else if (entry.is_regular_file()) {
            picture[name] = Read(entry.path()) + time(entry.path());
        } else {
            picture[name] = "other";
        }
    }
    return picture;
}

/// The part of a picture that is in one folder
Picture PartOfPicture(const fs::path& folder, std::string_view name) {
    return TakePicture(At(folder, name), false);
}

std::string PlayTimes(const std::vector<std::array<u64, 2>>& times) {
    std::string data(times.size() * 16, '\0');
    std::memcpy(data.data(), times.data(), data.size());
    return data;
}

const std::string TheirSettings = R"([Audio]
output_device=auto
output_device\default=true
volume=0.5
volume\default=false

[Controls]
profile=1
profile\default=false
profiles\1\button_a="code:65,engine:keyboard"
profiles\1\button_a\default=true
profiles\1\name=default
profiles\1\name\default=true
profiles\2\button_a="button:0,engine:sdl,guid:030000005e0400008e02000014010000,port:0"
profiles\2\button_a\default=false
profiles\2\name=Pad
profiles\2\name\default=false
profiles\size=2

[Data%20Storage]
nand_directory=/somewhere/nand/
nand_directory\default=false
sdmc_directory=/somewhere/sdmc/
sdmc_directory\default=false
use_custom_storage=false
use_custom_storage\default=true
use_virtual_sd=true
use_virtual_sd\default=true

[Debugging]
use_gdbstub=true
use_gdbstub\default=false

[Miscellaneous]
check_for_update_on_start=true
check_for_update_on_start\default=false
log_filter=*:Trace
log_filter\default=false

[Renderer]
resolution_factor=4
resolution_factor\default=false
use_vsync=false
use_vsync\default=true

[UI]
GameList\favorites\1\program_id=1125899907040256
GameList\favorites\size=1
Multiplayer\nickname=Somebody
Multiplayer\nickname\default=false
Paths\gamedirs\1\deep_scan=false
Paths\gamedirs\1\deep_scan\default=true
Paths\gamedirs\1\expanded=true
Paths\gamedirs\1\expanded\default=true
Paths\gamedirs\1\path=INSTALLED
Paths\gamedirs\2\path=SYSTEM
Paths\gamedirs\3\deep_scan=true
Paths\gamedirs\3\deep_scan\default=false
Paths\gamedirs\3\path=/games/3ds
Paths\gamedirs\size=3
Paths\language=de
Paths\language\default=false
Shortcuts\Main%20Window\Fullscreen\KeySeq=Alt+Return
Shortcuts\Main%20Window\Fullscreen\KeySeq\default=false
UILayout\geometry=@ByteArray(abc)
UILayout\geometry\default=false
confirmClose=false
confirmClose\default=false
fullscreen=true
fullscreen\default=false
theme=colorful
theme\default=false

[WebService]
network_token=secret
network_token\default=false
web_api_token=secret
web_api_url=https://example.invalid
)";

/// Two emulators in a temporary folder with letters that are not in English.
class World {
public:
    World() {
        const auto temporary = fs::temp_directory_path();
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int i = 0;; ++i) {
            root = temporary / FromText(fmt::format("fusion3ds-import-{}-{}-ó-任天堂", now, i));
            if (fs::create_directory(root)) {
                break;
            }
        }
        // The system can have links in the way to its temporary folder
        root = fs::canonical(root);
        theirs = root / "Azahar";
        ours = root / "Fusion3DS";
        fs::create_directory(theirs);
        fs::create_directory(ours);
    }
    ~World() {
#ifndef _WIN32
        for (const fs::path& path : closed) {
            chmod(path.c_str(), 0700);
        }
#endif
        std::error_code error;
        fs::remove_all(Long(root), error);
    }

    /// What somebody has who has played for a while
    void FillTheirs() const {
        Write(theirs, Zelda + "/00000001/save.dat", "zelda save", 90min);
        Write(theirs, Zelda + "/00000001/slots/two.dat", "zelda slot two", 100min);
        Write(theirs, Zelda + "/00000001.metadata", "zelda metadata", 200min);
        Write(theirs, Mario + "/00000001/save.dat", "mario save", 300min);
        Write(theirs, Card + "title/0004000e/00030800/content/00000000.tmd", "update tmd");
        Write(theirs, Card + "title/0004000e/00030800/content/00000000.app", "update app");
        Write(theirs, ZeldaExtra + "/user/photo", "zelda extra");
        Write(theirs, ZeldaExtra + "/metadata", "zelda extra metadata");
        Write(theirs, "sdmc/3ds/tool/tool.3dsx", "homebrew");
        Write(theirs, "sdmc/Nintendo 3DS/Private/00020400/photo", "photo");
        Write(theirs, Console + "sysdata/00010017/00000000/config", "console settings");
        Write(theirs, Console + "sysdata/00010017/00000000.metadata", "console metadata");
        Write(theirs, Console + "extdata/00048000/f000000b/user/gamecoin.dat", "coins");
        Write(theirs, "nand/" + Zero + "/title/00040030/00008f02/content/00000000.app", "home");
        Write(theirs, "nand/rw/sys/SecureInfo_A", "secure info");
        Write(theirs, "nand/private/movable.sed", "movable");
        Write(theirs, "nand/dbs/ticket.db/0004000000030800.0000000000000000.tik", "ticket");
        Write(theirs, "sysdata/seeddb.bin", "seeds");
        Write(theirs, "sysdata/play_time.bin", PlayTimes({{ZeldaId, 5000}, {0x42, 70}}));
        Write(theirs, "load/textures/0004000000030800/tex.png", "picture");
        Write(theirs, "load/textures/0004000000030800/ポケモン ó/ü.png", "other picture");
        Write(theirs, "load/mods/0004000000054000/romfs/level", "mod");
        Write(theirs, "cheats/0004000000030800.txt", "[Hearts]\n00000000 00000000\n");
        Write(theirs, "config/qt-config.ini", TheirSettings);
        Write(theirs, "config/custom/0004000000030800.ini",
              "[Renderer]\nresolution_factor=2\nresolution_factor\\use_global=false\n");
        Write(theirs, "shaders/my filter.glsl", "filter");
        Write(theirs, "shaders/anaglyph/red.glsl", "red filter");
        // What nobody needs
        Write(theirs, "shaders/opengl/transferable/0004000000030800.bin", "cache");
        Write(theirs, "shaders/vulkan/pipeline/cache.bin", "cache");
        Write(theirs, "states/0004000000030800.01.cst", "state");
        Write(theirs, "states/0004000000030800.02.cst", "state");
        Write(theirs, "log/azahar_log.txt", "log");
        Write(theirs, "dump/textures/0004000000030800/tex.png", "dump");
        Write(theirs, "sdmc/3ds/.DS_Store", "junk");
        Write(theirs, Zelda + ".before-20260101-120000/00000001/save.dat", "put aside");
        Write(theirs, Console + "sysdata/00010017.before-20260101-120000/00000000/config", "x");
        fs::create_directories(At(theirs, "load/textures/0004000000099900"));
    }

    Source Theirs() const {
        auto source = OpenSource(theirs, {});
        REQUIRE(source);
        return *source;
    }
    Folders Ours() const {
        return {ours, ours / "config", ours / "sdmc", ours / "nand"};
    }
    Plan MakePlan() const {
        return Fusion::Import::MakePlan(Theirs(), Ours());
    }

    /// Takes away the right to read it. Returns false where that has no effect.
    bool Close([[maybe_unused]] const fs::path& path) {
#ifdef _WIN32
        return false;
#else
        chmod(path.c_str(), 0);
        closed.push_back(path);
        return geteuid() != 0;
#endif
    }

    fs::path root;
    fs::path theirs;
    fs::path ours;

private:
    std::vector<fs::path> closed;
};

#ifndef _WIN32
/// The system lets root write everywhere. So that a closed folder has an effect, this gives the
/// files to somebody else, and is that one until it ends.
class AsOrdinaryUser {
public:
    explicit AsOrdinaryUser(const fs::path& folder) {
        if (!is_root) {
            return;
        }
        constexpr uid_t nobody = 65534;
        std::vector<fs::path> paths{folder};
        for (const auto& entry : fs::recursive_directory_iterator(folder)) {
            paths.push_back(entry.path());
        }
        for (const fs::path& path : paths) {
            REQUIRE(lchown(path.c_str(), nobody, nobody) == 0);
        }
        REQUIRE(seteuid(nobody) == 0);
    }
    ~AsOrdinaryUser() {
        if (is_root && seteuid(0) != 0) {
            std::abort();
        }
    }

private:
    const bool is_root = geteuid() == 0;
};
#endif

const Item* Find(const Plan& plan, std::string_view name) {
    const auto it = std::ranges::find(plan.items, name, &Item::name);
    return it == plan.items.end() ? nullptr : &*it;
}

std::string TitleItem(std::string_view id) {
    return fmt::format("title/00040000/{}/data", id);
}

/// Nothing that is unfinished may be left anywhere.
bool IsClean(const fs::path& folder) {
    for (const auto& [name, unused] : TakePicture(folder, false)) {
        if (name.find(PartSuffix) != std::string::npos || name == SwapFile || name == PartsFile ||
            name == "import_lock") {
            return false;
        }
    }
    return true;
}

} // Anonymous namespace

TEST_CASE("Import: everything arrives and nothing changes over there", "[fusion][import]") {
    World world;
    world.FillTheirs();
    const Picture before = TakePicture(world.theirs);

    Plan plan = world.MakePlan();
    CHECK(plan.problems.empty());
    CHECK(plan.Count(Kind::Save, State::New) == 2);
    CHECK(plan.Count(Kind::ExtraData, State::New) == 1);
    CHECK(plan.Count(Kind::SystemSave, State::New) == 1);
    CHECK(plan.Count(Kind::ConsoleSettings, State::New) == 1);
    CHECK_FALSE(plan.ours_has_saves);
    CHECK(plan.Count(Kind::Title, State::New) == 1);
    CHECK(plan.Count(Kind::Textures, State::New) == 1);
    CHECK(plan.Count(Kind::Mod, State::New) == 1);
    CHECK(plan.Count(Kind::Filter, State::New) == 2);
    CHECK(plan.Count(Kind::Cheats, State::New) == 1);
    CHECK(plan.Count(Kind::GameSettings, State::New) == 1);
    CHECK(plan.Count(Kind::PlayTime, State::New) == 1);
    CHECK(plan.states == 2);
    CHECK(TakePicture(world.ours, false).size() == 1); // Looking makes nothing

    u64 last = 0;
    u64 total = 0;
    const Outcome outcome = Run(plan, Everything, {.progress = [&](const Progress& progress) {
                                    CHECK(progress.done >= last);
                                    CHECK(progress.done <= progress.total);
                                    last = progress.done;
                                    total = progress.total;
                                    return true;
                                }});
    CHECK(outcome.problems.empty());
    CHECK_FALSE(outcome.stopped);
    CHECK_FALSE(outcome.shortage);
    CHECK(last == total);
    CHECK(std::ranges::all_of(plan.items,
                              [](const Item& item) { return item.state == State::Done; }));

    for (const std::string& name :
         {Zelda, Mario, ZeldaExtra, Card + "title/0004000e/00030800/content",
          std::string{"sdmc/3ds/tool"}, std::string{"sdmc/Nintendo 3DS/Private"},
          Console + "sysdata/00010017", Console + "extdata/00048000", "nand/" + Zero,
          std::string{"nand/rw"}, std::string{"nand/private"}, std::string{"nand/dbs"},
          std::string{"load/textures/0004000000030800"}, std::string{"load/mods"},
          std::string{"cheats"}, std::string{"shaders/anaglyph"}}) {
        INFO(name);
        CHECK_FALSE(PartOfPicture(world.ours, name).empty());
        CHECK(PartOfPicture(world.ours, name) == PartOfPicture(world.theirs, name));
    }
    CHECK(Read(world.ours, "sysdata/seeddb.bin") == "seeds");
    CHECK(Read(world.ours, "sysdata/play_time.bin") == PlayTimes({{0x42, 70}, {ZeldaId, 5000}}));
    CHECK(Read(world.ours, "shaders/my filter.glsl") == "filter");
    CHECK(Read(world.ours, "config/custom/0004000000030800.ini") ==
          "[Renderer]\nresolution_factor=2\nresolution_factor\\use_global=false\n");
    // The time says when somebody has played last
    // In brackets, because Catch cannot print the time of every library
    CHECK((fs::last_write_time(At(world.ours, Zelda + "/00000001/save.dat")) ==
           fs::last_write_time(At(world.theirs, Zelda + "/00000001/save.dat"))));

    for (const char* const name :
         {"shaders/opengl", "shaders/vulkan", "states", "log", "dump", "sdmc/3ds/.DS_Store",
          "config/qt-config.ini", "load/textures/0004000000099900"}) {
        INFO(name);
        CHECK_FALSE(fs::exists(At(world.ours, name)));
    }
    for (const auto& [name, unused] : TakePicture(world.ours, false)) {
        CHECK(name.find(".before-") == std::string::npos);
    }
    CHECK(IsClean(world.ours));
    CHECK(TakePicture(world.theirs) == before);

    // The second time there is nothing left to do
    const Plan again = world.MakePlan();
    CHECK(std::ranges::all_of(again.items, [](const Item& item) {
        const bool save = item.kind != Kind::PlayTime && SectionOf(item.kind) == Section::Saves;
        return item.state == (save ? State::Same : State::Kept);
    }));
}

TEST_CASE("Import: only what is chosen", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Plan plan = world.MakePlan();
    Choice choice{};
    choice[static_cast<std::size_t>(Section::Cheats)] = true;
    CHECK(Run(plan, choice).problems.empty());
    CHECK(fs::exists(At(world.ours, "cheats/0004000000030800.txt")));
    CHECK_FALSE(fs::exists(At(world.ours, "sdmc")));
    CHECK_FALSE(fs::exists(At(world.ours, "load")));
}

TEST_CASE("Import: our own saves stay, whether newer or older", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Write(world.ours, Zelda + "/00000001/save.dat", "our zelda", 1min);
    // Older than theirs, and with other files, so that mixing would show
    Write(world.ours, Mario + "/00000001/other.dat", "our mario", 9000min);
    // The same number in capital letters is the same save
    Write(world.theirs, Card + "extdata/00000000/0000030c/user/file", "their extra");
    Write(world.ours, Card + "extdata/00000000/0000030C/user/file", "our extra");
    Write(world.ours, "cheats/0004000000030800.txt", "our cheats");
    Write(world.ours, "load/textures/0004000000030800/ours.png", "our picture");
    Write(world.ours, "sysdata/play_time.bin", PlayTimes({{ZeldaId, 9000}, {0x43, 1}}));
    Write(world.ours, "sdmc/3ds/tool2/tool2.3dsx", "our homebrew");
    // An empty folder is no save
    fs::create_directories(At(world.ours, "load/mods/0004000000054000/romfs"));
    const Picture before = TakePicture(world.ours);

    Plan plan = world.MakePlan();
    const Item* const zelda = Find(plan, TitleItem("00030800"));
    REQUIRE(zelda);
    CHECK(zelda->state == State::Kept);
    CHECK(zelda->title_id == ZeldaId);
    CHECK((zelda->our_time > zelda->time));
    CHECK(plan.Count(Kind::Save, State::Kept) == 2);
    CHECK(plan.Count(Kind::ExtraData, State::Kept) == 1);
    CHECK(plan.Count(Kind::ExtraData, State::New) == 1);
    CHECK(Run(plan, Everything).problems.empty());

    const Picture after = TakePicture(world.ours);
    for (const auto& [name, contents] : before) {
        const fs::path path = At(world.ours, name);
        if (fs::is_regular_file(path) && path.filename() != "play_time.bin") {
            INFO(name);
            REQUIRE(after.contains(name));
            CHECK(after.at(name) == contents);
        }
    }
    CHECK(PartOfPicture(world.ours, Zelda).size() == 3); // The folder, one more, and our file
    CHECK(PartOfPicture(world.ours, Mario).size() == 3);
    CHECK_FALSE(fs::exists(At(world.ours, "load/textures/0004000000030800/tex.png")));
    CHECK(Read(world.ours, "sdmc/3ds/tool/tool.3dsx") == "homebrew");
    CHECK(Read(world.ours, "load/mods/0004000000054000/romfs/level") == "mod");
    CHECK(Read(world.ours, "sysdata/play_time.bin") ==
          PlayTimes({{0x42, 70}, {0x43, 1}, {ZeldaId, 9000}}));
}

TEST_CASE("Import: the files that say which console it is are not mixed", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Write(world.ours, "sysdata/otp.bin", "our otp");
    Plan plan = world.MakePlan();
    CHECK(Run(plan, Everything).problems.empty());
    CHECK_FALSE(fs::exists(At(world.ours, "nand/rw/sys/SecureInfo_A")));
    CHECK_FALSE(fs::exists(At(world.ours, "nand/private/movable.sed")));
    CHECK(Read(world.ours, "sysdata/seeddb.bin") == "seeds");

    // The rest of the same console does come
    fs::remove_all(world.ours / "nand");
    Write(world.theirs, "sysdata/otp.bin", "our otp");
    plan = world.MakePlan();
    CHECK(Run(plan, Everything).problems.empty());
    CHECK(Read(world.ours, "nand/rw/sys/SecureInfo_A") == "secure info");
    CHECK(Read(world.ours, "nand/private/movable.sed") == "movable");
}

TEST_CASE("Import: a stop at any moment leaves whole saves", "[fusion][import]") {
    World world;
    world.FillTheirs();
    const Picture zelda = PartOfPicture(world.theirs, Zelda);
    const Picture mario = PartOfPicture(world.theirs, Mario);
    const Picture before = TakePicture(world.theirs);
    std::size_t stopped = 0;
    for (int calls = 1;; ++calls) {
        fs::remove_all(world.ours);
        Plan plan = world.MakePlan();
        int left = calls;
        const Outcome outcome =
            Run(plan, Everything, {.progress = [&left](const Progress&) { return --left > 0; }});
        INFO(calls);
        for (const auto& [name, whole] :
             {std::pair{Zelda, zelda}, std::pair{Mario, mario},
              std::pair{ZeldaExtra, PartOfPicture(world.theirs, ZeldaExtra)}}) {
            const Picture there = PartOfPicture(world.ours, name);
            CHECK((there.empty() || there == whole));
        }
        CHECK(IsClean(world.ours));
        CHECK(outcome.problems.empty());
        if (!outcome.stopped) {
            break;
        }
        ++stopped;

        // The rest comes the next time
        plan = world.MakePlan();
        CHECK(Run(plan, Everything).problems.empty());
        CHECK(PartOfPicture(world.ours, Zelda) == zelda);
        CHECK(PartOfPicture(world.ours, Mario) == mario);
        for (const std::string& name : {Console + "sysdata/00010017", Console + "extdata",
                                        std::string{"nand/rw"}, std::string{"nand/private"}}) {
            CHECK(PartOfPicture(world.ours, name) == PartOfPicture(world.theirs, name));
        }
    }
    CHECK(stopped > 40);
    CHECK(TakePicture(world.theirs) == before);
}

TEST_CASE("Import: what cannot be read is listed, and the rest comes over", "[fusion][import]") {
    World world;
    world.FillTheirs();
    // One picture of a pack, and one file of a save
    if (!MakeLink("nowhere", At(world.theirs, "load/textures/0004000000030800/gone.png"), false)) {
        SKIP("No links here");
    }
    REQUIRE(MakeLink("nowhere", At(world.theirs, Mario + "/00000001/gone.dat"), false));
    REQUIRE(MakeLink("..", At(world.theirs, "load/textures/0004000000030800/loop"), true));
    const bool closed = world.Close(At(world.theirs, "cheats/0004000000030800.txt"));

    Plan plan = world.MakePlan();
    const Outcome outcome = Run(plan, Everything);
    const auto has = [&outcome](std::string_view name, Reason reason) {
        return std::ranges::any_of(outcome.problems, [&](const Problem& problem) {
            return problem.path.find(name) != std::string::npos && problem.reason == reason;
        });
    };
    CHECK(has("gone.png", Reason::LinkBroken));
    CHECK(has("gone.dat", Reason::LinkBroken));
    CHECK(has("loop", Reason::LinkLoops));
    CHECK(outcome.problems.size() == (closed ? 4 : 3));
    // A save with a hole is worse than none, a pack is not
    CHECK_FALSE(fs::exists(At(world.ours, Mario)));
    CHECK(Find(plan, TitleItem("00054000"))->state == State::Failed);
    CHECK(Read(world.ours, "load/textures/0004000000030800/tex.png") == "picture");
    CHECK_FALSE(fs::exists(At(world.ours, "load/textures/0004000000030800/loop")));
    CHECK(PartOfPicture(world.ours, Zelda) == PartOfPicture(world.theirs, Zelda));
    if (closed) {
        CHECK(has("0004000000030800.txt", Reason::NoAccess));
        CHECK_FALSE(fs::exists(At(world.ours, "cheats/0004000000030800.txt")));
    }
    CHECK(IsClean(world.ours));
}

#ifndef _WIN32
TEST_CASE("Import: a pipe does not hold it up", "[fusion][import]") {
    World world;
    world.FillTheirs();
    REQUIRE(mkfifo(At(world.theirs, "sdmc/3ds/tool/pipe").c_str(), 0600) == 0);
    REQUIRE(mkfifo(At(world.theirs, "cheats/pipe.txt").c_str(), 0600) == 0);
    Plan plan = world.MakePlan();
    const Outcome outcome = Run(plan, Everything);
    CHECK(outcome.problems.size() == 2);
    CHECK(Read(world.ours, "sdmc/3ds/tool/tool.3dsx") == "homebrew");
}
#endif

TEST_CASE("Import: links to other folders are followed", "[fusion][import]") {
    World world;
    world.FillTheirs();
    fs::rename(world.theirs / "sdmc", world.root / "other drive");
    if (!MakeLink(world.root / "other drive", world.theirs / "sdmc", true)) {
        SKIP("No links here");
    }
    Plan plan = world.MakePlan();
    CHECK(Run(plan, Everything).problems.empty());
    CHECK(Read(world.ours, Zelda + "/00000001/save.dat") == "zelda save");
    CHECK_FALSE(fs::is_symlink(world.ours / "sdmc"));
}

TEST_CASE("Import: nothing is written if our folder is theirs", "[fusion][import]") {
    World world;
    world.FillTheirs();
    // Somebody lets both use the same saves, and has linked the packs
    Folders ours = world.Ours();
    ours.sdmc = world.theirs / "sdmc";
    const bool linked = MakeLink(world.theirs / "load", world.ours / "load", true);
    fs::remove_all(world.theirs / "load/mods");
    const Picture before = TakePicture(world.theirs);

    Plan plan = MakePlan(world.Theirs(), ours);
    CHECK(plan.Count(Kind::Save, State::Shared) == 2);
    CHECK(plan.Count(Kind::Textures, State::Shared) == (linked ? 1 : 0));
    CHECK(Run(plan, Everything).problems.empty());
    CHECK(TakePicture(world.theirs) == before);
    CHECK(Read(world.ours, "cheats/0004000000030800.txt").starts_with("[Hearts]"));
}

TEST_CASE("Import: saves in another folder", "[fusion][import]") {
    World world;
    world.FillTheirs();
    const fs::path moved = world.root / FromText("Speicher, ó");
    fs::create_directory(moved);
    fs::rename(world.theirs / "sdmc", moved / "card");
    fs::rename(world.theirs / "nand", moved / "console");
    // What was there before the folder was changed is old
    Write(world.theirs, Zelda + "/00000001/save.dat", "old zelda", 9000min);
    const std::string folder = ToText(moved);
    std::string escaped;
    for (const char letter : folder) {
        escaped += letter == '\\' ? "\\\\" : std::string{letter};
    }
    Write(world.theirs, "config/qt-config.ini",
          fmt::format("[Data%20Storage]\nuse_custom_storage=true\n"
                      "use_custom_storage\\default=false\nsdmc_directory=\"{0}/card/\"\n"
                      "nand_directory=\"{0}/console/\"\n",
                      escaped));

    const Source source = world.Theirs();
    CHECK(source.missing.empty());
    CHECK(IsSameFolder(source.folders.sdmc, moved / "card"));
    CHECK(IsSameFolder(source.folders.nand, moved / "console"));
    const Picture before = TakePicture(world.root / "Azahar");
    const Picture moved_before = TakePicture(moved);
    Plan plan = world.MakePlan();
    CHECK(Run(plan, Everything).problems.empty());
    CHECK(Read(world.ours, Zelda + "/00000001/save.dat") == "zelda save");
    CHECK(Read(world.ours, Console + "sysdata/00010017/00000000/config") == "console settings");

    // Our own settings do not lead there afterwards
    Write(world.ours, "config/qt-config.ini",
          "[Data%20Storage]\nnand_directory=/ours/nand/\nnand_directory\\default=false\n"
          "sdmc_directory=/ours/sdmc/\nsdmc_directory\\default=false\n");
    std::vector<Problem> problems;
    TakeSettings(source, world.Ours(), AllSettings, problems);
    CHECK(problems.empty());
    const std::string settings = Read(world.ours, "config/qt-config.ini");
    CHECK(settings.find("nand_directory=/ours/nand/") != std::string::npos);
    CHECK(settings.find("use_custom_storage") == std::string::npos);
    CHECK(settings.find("card") == std::string::npos);
    CHECK(TakePicture(world.root / "Azahar") == before);
    CHECK(TakePicture(moved) == moved_before);

    // Only the part of the console is not there
    CHECK_FALSE(source.only_console_missing);
    fs::rename(moved / "console", moved / "gone");
    const Source half = world.Theirs();
    CHECK(half.missing == ToText(moved / "console"));
    CHECK(half.only_console_missing);

    // On a drive that is not there. The old saves must not come in place of the right ones.
    fs::rename(moved, world.root / "unplugged");
    const Source missing = world.Theirs();
    CHECK(missing.missing == ToText(moved / "card"));
    CHECK_FALSE(missing.only_console_missing);
    CHECK(MakePlan(missing, world.Ours()).Count(Kind::Save, State::New) == 0);
    CHECK(MakePlan(missing, world.Ours()).Count(Kind::Save, State::Kept) == 0);
}

TEST_CASE("Import: not enough space", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Plan plan = world.MakePlan();
    const auto drive = [](u64 available) {
        return [available](const fs::path&) { return Space{1ULL << 40, available}; };
    };
    CHECK(FindShortage(plan, Everything, drive(1 << 20)));
    CHECK_FALSE(FindShortage(plan, Everything, drive(1ULL << 30)));
    CHECK_FALSE(FindShortage(plan, Choice{}, drive(0)));
    CHECK_FALSE(FindShortage(plan, Everything, [](const fs::path&) { return std::nullopt; }));

    const Outcome outcome = Run(plan, Everything, {.space_of = drive(1 << 20)});
    REQUIRE(outcome.shortage);
    CHECK(outcome.shortage->needed > outcome.shortage->available);
    CHECK(TakePicture(world.ours, false).size() == 1);
}

TEST_CASE("Import: a drive that gets full on the way", "[fusion][import]") {
    World world;
    world.FillTheirs();
    const Picture before = TakePicture(world.theirs);
    Write(world.ours, Mario + "/00000001/save.dat", "our mario");
    std::size_t full = 0;
    for (u64 room = 0;; room += 7) {
        fs::remove_all(At(world.ours, Zelda));
        fs::remove_all(world.ours / "nand");
        fs::remove_all(world.ours / "load");
        Plan plan = world.MakePlan();
        const Outcome outcome =
            Run(plan, Everything,
                {.fail_write = [room](u64 written) { return written > room ? ENOSPC : 0; }});
        const Picture there = PartOfPicture(world.ours, Zelda);
        CHECK((there.empty() || there == PartOfPicture(world.theirs, Zelda)));
        CHECK(Read(world.ours, Mario + "/00000001/save.dat") == "our mario");
        CHECK(IsClean(world.ours));
        if (!outcome.drive_full) {
            CHECK(outcome.problems.empty());
            break;
        }
        ++full;
        CHECK(outcome.problems.size() == 1);
        CHECK(outcome.problems.front().reason == Reason::NoRoom);
    }
    CHECK(full > 10);
    CHECK(TakePicture(world.theirs) == before);
}

TEST_CASE("Import: another program writes to a save meanwhile", "[fusion][import]") {
    World world;
    world.FillTheirs();
    const fs::path file = At(world.theirs, Zelda + "/00000001/save.dat");
    Choice saves{};
    saves[static_cast<std::size_t>(Section::Saves)] = true;

    // Once: the second try gets the new one
    Plan plan = world.MakePlan();
    bool changed = false;
    Outcome outcome =
        Run(plan, saves, {.fail_write = [&](u64) {
                if (!changed && Read(file) == "zelda save") {
                    changed = true;
                    Write(world.theirs, Zelda + "/00000001/save.dat", "new save", 1min);
                }
                return 0;
            }});
    CHECK(changed);
    CHECK(outcome.problems.empty());
    CHECK(PartOfPicture(world.ours, Zelda) == PartOfPicture(world.theirs, Zelda));

    // Always: it does not come over
    fs::remove_all(At(world.ours, Zelda));
    plan = world.MakePlan();
    int minutes = 1000;
    outcome = Run(plan, saves, {.fail_write = [&](u64) {
                      Write(world.theirs, Zelda + "/00000001/save.dat", "x",
                            std::chrono::minutes(++minutes));
                      return 0;
                  }});
    REQUIRE(outcome.problems.size() == 1);
    CHECK(outcome.problems.front().reason == Reason::Changed);
    CHECK_FALSE(fs::exists(At(world.ours, Zelda)));
    CHECK(IsClean(world.ours));
}

TEST_CASE("Import: their save in place of ours", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Write(world.ours, Zelda + "/00000001/ours.dat", "our zelda", 1min);
    Write(world.ours, Mario + "/00000001/ours.dat", "our mario", 1min);
    const Picture our_zelda = PartOfPicture(world.ours, Zelda);
    Plan plan = world.MakePlan();
    for (Item& item : plan.items) {
        item.replace = item.title_id == ZeldaId;
    }
    CHECK(Run(plan, Everything).problems.empty());
    CHECK(PartOfPicture(world.ours, Zelda) == PartOfPicture(world.theirs, Zelda));
    CHECK(Read(world.ours, Mario + "/00000001/ours.dat") == "our mario");
    CHECK_FALSE(fs::exists(At(world.ours, Mario + "/00000001/save.dat")));
    // Ours is still there, beside it
    const Item* const item = Find(plan, TitleItem("00030800"));
    REQUIRE(item);
    CHECK(item->state == State::Done);
    CHECK(TakePicture(item->aside, false) == our_zelda);
    CHECK(item->aside.parent_path().filename() == "00030800");
    CHECK(IsClean(world.ours));
}

TEST_CASE("Import: a save and its extra data stay together", "[fusion][import]") {
    World world;
    world.FillTheirs();
    const auto extra = [](Plan& plan) {
        return std::ranges::find(plan.items, Kind::ExtraData, &Item::kind);
    };
    const auto save = [](Plan& plan) {
        return std::ranges::find(plan.items, TitleItem("00030800"), &Item::name);
    };
    // As the window does it, with one tick for both
    const auto tick = [](Plan& plan) {
        for (Item& item : plan.items) {
            item.replace = item.title_id == ZeldaId && item.CanReplace();
        }
    };
    const auto is_theirs = [&world](const std::string& name) {
        return PartOfPicture(world.ours, name) == PartOfPicture(world.theirs, name);
    };

    SECTION("only our save is here") {
        Write(world.ours, Zelda + "/00000001/ours.dat", "our zelda");
        Plan plan = world.MakePlan();
        CHECK(extra(plan)->state == State::New);
        CHECK(extra(plan)->CanReplace());
        CHECK(Run(plan, Everything).problems.empty());
        CHECK_FALSE(fs::exists(At(world.ours, ZeldaExtra)));
        CHECK(Read(world.ours, Zelda + "/00000001/ours.dat") == "our zelda");

        // Also if the other saves are not chosen
        plan = world.MakePlan();
        tick(plan);
        CHECK(Run(plan, Choice{}).problems.empty());
        CHECK(is_theirs(Zelda));
        CHECK(is_theirs(ZeldaExtra));
    }
    SECTION("only our extra data is here") {
        Write(world.ours, ZeldaExtra + "/user/ours", "our extra");
        Plan plan = world.MakePlan();
        CHECK(save(plan)->state == State::New);
        CHECK(save(plan)->CanReplace());
        CHECK(Run(plan, Everything).problems.empty());
        CHECK_FALSE(fs::exists(At(world.ours, Zelda)));
        CHECK(is_theirs(Mario));

        plan = world.MakePlan();
        tick(plan);
        CHECK(Run(plan, Everything).problems.empty());
        CHECK(is_theirs(Zelda));
        CHECK(is_theirs(ZeldaExtra));
        CHECK(Read(extra(plan)->aside / "user" / "ours") == "our extra");
    }
    SECTION("our save, and theirs is only extra data") {
        fs::remove_all(At(world.theirs, Zelda));
        Write(world.ours, Zelda + "/00000001/ours.dat", "our zelda");
        Plan plan = world.MakePlan();
        CHECK(Run(plan, Everything).problems.empty());
        CHECK_FALSE(fs::exists(At(world.ours, ZeldaExtra)));
    }
    SECTION("the save has come over, but not the extra data") {
        // So it is if the player has stopped between them
        fs::create_directories(At(world.ours, Zelda).parent_path());
        fs::copy(At(world.theirs, Zelda), At(world.ours, Zelda), fs::copy_options::recursive);
        Plan plan = world.MakePlan();
        CHECK(save(plan)->state == State::Same);
        CHECK(Run(plan, Everything).problems.empty());
        CHECK(is_theirs(ZeldaExtra));

        // Or when a save was exchanged
        Write(world.ours, ZeldaExtra + "/user/ours", "our extra");
        plan = world.MakePlan();
        CHECK(save(plan)->state == State::Same);
        CHECK(extra(plan)->CanReplace());
    }
    SECTION("one right after the other") {
        Plan plan = world.MakePlan();
        std::vector<std::size_t> order;
        Run(plan, Everything, {.progress = [&order](const Progress& progress) {
                if (order.empty() || order.back() != progress.item) {
                    order.push_back(progress.item);
                }
                return true;
            }});
        const auto it = std::ranges::find(order, save(plan) - plan.items.begin());
        REQUIRE(it != order.end());
        REQUIRE(it + 1 != order.end());
        CHECK(plan.items[*(it + 1)].name == extra(plan)->name);
    }
    SECTION("their save cannot be read") {
        Write(world.ours, Zelda + "/00000001/ours.dat", "our zelda");
        Write(world.ours, ZeldaExtra + "/user/ours", "our extra");
        if (!MakeLink("nowhere", At(world.theirs, Zelda + "/00000001/gone.dat"), false)) {
            SKIP("No links here");
        }
        Plan plan = world.MakePlan();
        tick(plan);
        CHECK(Run(plan, Everything).problems.size() == 1);
        CHECK(Read(world.ours, Zelda + "/00000001/ours.dat") == "our zelda");
        CHECK(Read(world.ours, ZeldaExtra + "/user/ours") == "our extra");
        CHECK(PartOfPicture(world.ours, ZeldaExtra).size() == 3);
        CHECK(IsClean(world.ours));
    }
    CHECK(IsClean(world.ours));
}

TEST_CASE("Import: only the same bytes are the same save", "[fusion][import]") {
    World world;
    const std::string file = Zelda + "/00000001/main";
    const auto state = [&world] {
        const Plan plan = world.MakePlan();
        const Item* const item = Find(plan, TitleItem("00030800"));
        REQUIRE(item);
        return item->state;
    };
    // Many saves have a fixed size, and a backup can set all times anew
    Write(world.theirs, file, "level 40", 60min);
    Write(world.ours, file, "level 02", 60min);
    CHECK(state() == State::Kept);
    Write(world.ours, file, "level 40", 90min);
    CHECK(state() == State::Same);
    const std::string large(300000, 'a');
    Write(world.theirs, file, large + 'b');
    Write(world.ours, file, large + 'c');
    CHECK(state() == State::Kept);
    Write(world.ours, file, large + 'b');
    CHECK(state() == State::Same);

    // Comparing this would take too long
    fs::resize_file(At(world.theirs, file), 65 << 20);
    fs::resize_file(At(world.ours, file), 65 << 20);
    CHECK(state() == State::Kept);
}

TEST_CASE("Import: the settings of the console in place of ours", "[fusion][import]") {
    World world;
    world.FillTheirs();
    // The emulator makes these at its first start
    Write(world.ours, Console + "sysdata/00010017/00000000/config", "made by itself");
    Plan plan = world.MakePlan();
    CHECK(plan.Count(Kind::ConsoleSettings, State::Kept) == 1);
    CHECK_FALSE(plan.ours_has_saves);
    for (Item& item : plan.items) {
        item.replace = item.kind == Kind::ConsoleSettings;
    }
    // Also if the other saves are not chosen
    CHECK(Run(plan, Choice{}).problems.empty());
    CHECK(PartOfPicture(world.ours, Console + "sysdata/00010017") ==
          PartOfPicture(world.theirs, Console + "sysdata/00010017"));
    CHECK_FALSE(fs::exists(world.ours / "sdmc"));

    Write(world.ours, Mario + "/00000001/ours.dat", "our mario");
    CHECK(world.MakePlan().ours_has_saves);
}

namespace {

const std::string MiiFolder = Console + "extdata/00048000/f000000b";
const std::string Miis = MiiFolder + "/user/CFL_DB.dat";

/// The list of Miis of a console on which these were made. They have a number and nothing else.
std::string MiiList(const std::vector<u8>& miis, u8 console) {
    using namespace Fusion::MiiFile;
    std::string file(FileSize, '\0');
    file.replace(0, 4, "CFOG");
    for (std::size_t i = 0; i < miis.size(); ++i) {
        char* const mii = &file[FirstSlot + i * MiiSize];
        mii[2] = static_cast<char>(i / 10 | (i % 10) << 4);
        mii[0xC] = static_cast<char>(miis[i]);
        mii[0x10] = static_cast<char>(console);
    }
    constexpr std::size_t checksum = 0xC81E;
    boost::crc_optimal<16, 0x1021, 0, 0, false, false> crc;
    crc.process_bytes(file.data(), checksum);
    file[checksum] = static_cast<char>(crc.checksum() >> 8);
    file[checksum + 1] = static_cast<char>(crc.checksum());
    return file;
}

/// The numbers of the Miis in a list, in their order
std::vector<u8> MiisIn(const std::string& file) {
    using namespace Fusion::MiiFile;
    REQUIRE(IsWhole({reinterpret_cast<const u8*>(file.data()), file.size()}));
    std::vector<u8> miis;
    for (std::size_t i = 0; i < NumSlots; ++i) {
        if (const char id = file[FirstSlot + i * MiiSize + 0xC]; id != 0) {
            miis.push_back(static_cast<u8>(id));
        }
    }
    return miis;
}

/// What was put aside, or nothing
std::vector<fs::path> AsideOf(const fs::path& folder, std::string_view name) {
    std::vector<fs::path> paths;
    const fs::path path = At(folder, name);
    for (const auto& entry : fs::directory_iterator(path.parent_path())) {
        if (ToText(entry.path().filename()).starts_with(ToText(path.filename()) + ".before-")) {
            paths.push_back(entry.path());
        }
    }
    return paths;
}

} // Anonymous namespace

TEST_CASE("Import: Miis come over although the emulator has made its files", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Write(world.theirs, Miis, MiiList({1, 2}, 7));
    // Both are there after the first start.
    const std::string empty = MiiList({}, 1);
    Write(world.ours, Miis, empty);
    Write(world.ours, MiiFolder + "/user/gamecoin.dat", "our coins");
    Write(world.theirs, MiiFolder + "/user/other.dat", "other");

    Plan plan = world.MakePlan();
    CHECK(plan.problems.empty());
    CHECK(plan.brings_miis);
    CHECK(plan.Count(Kind::Miis, State::New) == 1);
    CHECK(Run(plan, Everything).problems.empty());
    CHECK((Read(world.ours, Miis) == Read(world.theirs, Miis)));
    CHECK(Read(world.ours, MiiFolder + "/user/gamecoin.dat") == "our coins");
    CHECK(Read(world.ours, MiiFolder + "/user/other.dat") == "other");
    const auto aside = AsideOf(world.ours, Miis);
    REQUIRE(aside.size() == 1);
    CHECK((Read(aside[0]) == empty));
    CHECK(IsClean(world.ours));

    plan = world.MakePlan();
    CHECK(plan.Count(Kind::Miis, State::Same) == 1);
    CHECK_FALSE(plan.brings_miis);
    CHECK(Run(plan, Everything).problems.empty());
    CHECK(AsideOf(world.ours, Miis).size() == 1);
}

TEST_CASE("Import: Miis come to those that are here", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Write(world.theirs, Miis, MiiList({1, 2, 3}, 7));
    const std::string mine = MiiList({4, 5}, 1);
    Write(world.ours, Miis, mine);

    SECTION("and ours stay") {
        Plan plan = world.MakePlan();
        CHECK(plan.Count(Kind::Miis, State::New) == 1);
        CHECK(plan.miis_without_room == 0);
        CHECK(Run(plan, Everything).problems.empty());
        CHECK(MiisIn(Read(world.ours, Miis)) == std::vector<u8>{4, 5, 1, 2, 3});
        const auto aside = AsideOf(world.ours, Miis);
        REQUIRE(aside.size() == 1);
        CHECK((Read(aside[0]) == mine));
        CHECK(Read(world.ours, MiiFolder + "/user/gamecoin.dat") == "coins");
    }
    SECTION("only with the other saves") {
        Plan plan = world.MakePlan();
        CHECK(Run(plan, Choice{}).problems.empty());
        CHECK((Read(world.ours, Miis) == mine));
    }
    SECTION("until there is no more room") {
        std::vector<u8> many(98);
        std::iota(many.begin(), many.end(), u8{100});
        Write(world.ours, Miis, MiiList(many, 1));
        Plan plan = world.MakePlan();
        CHECK(plan.Count(Kind::Miis, State::New) == 1);
        CHECK(plan.miis_without_room == 1);
        CHECK(Run(plan, Everything).problems.empty());
        CHECK(MiisIn(Read(world.ours, Miis)).size() == 100);
        plan = world.MakePlan();
        CHECK(plan.Count(Kind::Miis, State::Kept) == 1);
        CHECK(plan.miis_without_room == 1);
    }
    SECTION("but not from a damaged list") {
        std::string damaged = Read(world.theirs, Miis);
        damaged[500] ^= 1;
        Write(world.theirs, Miis, damaged);
        Plan plan = world.MakePlan();
        REQUIRE(plan.problems.size() == 1);
        CHECK(plan.problems[0].reason == Reason::CannotRead);
        CHECK_FALSE(plan.brings_miis);
        CHECK(Run(plan, Everything).problems.empty());
        CHECK((Read(world.ours, Miis) == mine));
        CHECK(AsideOf(world.ours, Miis).empty());
    }
    SECTION("but not if their list has changed since") {
        Plan plan = world.MakePlan();
        Write(world.theirs, Miis, "something else");
        const auto problems = Run(plan, Everything).problems;
        REQUIRE(problems.size() == 1);
        CHECK(problems[0].reason == Reason::Changed);
        CHECK((Read(world.ours, Miis) == mine));
        CHECK(AsideOf(world.ours, Miis).empty());
    }
}

TEST_CASE("Import: Miis are told with a whole folder, too", "[fusion][import]") {
    World world;
    world.FillTheirs();
    CHECK_FALSE(world.MakePlan().brings_miis);
    Write(world.theirs, Miis, MiiList({}, 7));
    CHECK_FALSE(world.MakePlan().brings_miis);
    // A damaged one comes as it is, so nobody hears that it stays behind.
    Write(world.theirs, Miis, "damaged");
    CHECK_FALSE(world.MakePlan().brings_miis);
    CHECK(world.MakePlan().problems.empty());
    Write(world.theirs, Miis, MiiList({1}, 7));
    Plan plan = world.MakePlan();
    CHECK(plan.brings_miis);
    CHECK(plan.Count(Kind::Miis, State::New) == 0);
    CHECK(Run(plan, Everything).problems.empty());
    CHECK(MiisIn(Read(world.ours, Miis)) == std::vector<u8>{1});
}

#ifndef _WIN32
namespace {

/// Runs something in a process of its own, which can be killed at any moment.
template <typename Function>
bool WasKilled(Function&& function) {
    const pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
        function();
        _exit(0);
    }
    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    return WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL;
}

} // Anonymous namespace

TEST_CASE("Import: a killed program leaves the old or the new save", "[fusion][import]") {
    World world;
    world.FillTheirs();
    const Picture theirs = PartOfPicture(world.theirs, Zelda);
    const auto fill_ours = [&world] {
        fs::remove_all(world.ours);
        Write(world.ours, Zelda + "/00000001/ours.dat", "our zelda", 1min);
        return PartOfPicture(world.ours, Zelda);
    };
    const auto run = [&world](RunOptions options) {
        Plan plan = world.MakePlan();
        for (Item& item : plan.items) {
            item.replace = item.title_id == ZeldaId;
        }
        Run(plan, Everything, options);
    };

    // While it exchanges a save
    for (int step = 0; step < 3; ++step) {
        INFO(step);
        const Picture ours = fill_ours();
        CHECK(WasKilled([&] {
            run({.before_exchange = [step](int now) {
                if (now == step) {
                    raise(SIGKILL);
                }
            }});
        }));
        Recover(world.ours);
        const Picture there = PartOfPicture(world.ours, Zelda);
        CHECK(there == (step == 2 ? theirs : ours));
        CHECK(IsClean(world.ours));
        if (step == 2) { // Ours is not lost
            const auto names = TakePicture(At(world.ours, Zelda).parent_path(), false);
            CHECK(std::ranges::any_of(names, [](const auto& entry) {
                return entry.first.starts_with("data.before-") && entry.second == "our zelda";
            }));
        }
        run({});
        CHECK(PartOfPicture(world.ours, Zelda) == theirs);
        CHECK(IsClean(world.ours));
    }

    // At any other time
    int killed = 0;
    for (int calls = 1;; calls += 3) {
        const Picture ours = fill_ours();
        const bool was_killed = WasKilled([&] {
            int left = calls;
            run({.progress = [&left](const Progress&) {
                if (--left <= 0) {
                    raise(SIGKILL);
                }
                return true;
            }});
        });
        Recover(world.ours);
        INFO(calls);
        const Picture there = PartOfPicture(world.ours, Zelda);
        CHECK((there == ours || there == theirs));
        const Picture mario = PartOfPicture(world.ours, Mario);
        CHECK((mario.empty() || mario == PartOfPicture(world.theirs, Mario)));
        CHECK(IsClean(world.ours));
        if (!was_killed) {
            break;
        }
        ++killed;
    }
    CHECK(killed > 10);
}
#endif

TEST_CASE("Import: a drive that goes away while a save is exchanged", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Write(world.ours, Zelda + "/00000001/ours.dat", "our zelda", 1min);
    Write(world.ours, Mario + "/00000001/ours.dat", "our mario", 1min);
    const fs::path game = At(world.ours, Zelda).parent_path();
    const fs::path away = world.root / "away";

    // Between its two steps. Then the save of the next game is exchanged.
    Plan plan = world.MakePlan();
    for (Item& item : plan.items) {
        item.replace = item.CanReplace();
    }
    bool is_away = false;
    const Outcome outcome = Run(plan, Everything, {.before_exchange = [&](int step) {
                                    if (step == 2 && !is_away) {
                                        is_away = true;
                                        fs::rename(game, away);
                                    }
                                }});
    REQUIRE(is_away);
    CHECK(outcome.problems.size() == 1);
    const Item* const zelda = Find(plan, TitleItem("00030800"));
    REQUIRE(zelda);
    CHECK(zelda->state == State::Failed);
    const fs::path aside = zelda->aside;
    CHECK_FALSE(aside.empty()); // The player is told where ours is
    CHECK(PartOfPicture(world.ours, Mario) == PartOfPicture(world.theirs, Mario));

    // It is not forgotten while the drive is not there, whatever else happens
    Recover(world.ours);
    fs::remove_all(At(world.ours, Mario));
    Write(world.ours, Mario + "/00000001/ours.dat", "our mario", 1min);
    plan = world.MakePlan();
    for (Item& item : plan.items) {
        item.replace = item.title_id != ZeldaId && item.CanReplace();
    }
    Choice cheats{};
    cheats[static_cast<std::size_t>(Section::Cheats)] = true;
    CHECK(Run(plan, cheats).problems.empty());
    CHECK(PartOfPicture(world.ours, Mario) == PartOfPicture(world.theirs, Mario));
    CHECK(fs::exists(world.ours / SwapFile));

    fs::rename(away, game);
    Recover(world.ours);
    CHECK(PartOfPicture(world.ours, Zelda) == PartOfPicture(world.theirs, Zelda));
    CHECK(Read(aside / "00000001" / "ours.dat") == "our zelda");
    CHECK(IsClean(world.ours));
}

#ifndef _WIN32
TEST_CASE("Import: a folder that is closed while a save is exchanged", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Write(world.ours, Zelda + "/00000001/ours.dat", "our zelda", 1min);
    const fs::path game = At(world.ours, Zelda).parent_path();
    const AsOrdinaryUser ordinary(world.root);

    Plan plan = world.MakePlan();
    for (Item& item : plan.items) {
        item.replace = item.CanReplace();
    }
    Run(plan, Everything, {.before_exchange = [&game](int step) {
            if (step == 2) {
                chmod(game.c_str(), 0500);
            }
        }});
    CHECK(Find(plan, TitleItem("00030800"))->state == State::Failed);
    CHECK_FALSE(fs::exists(At(world.ours, Zelda)));

    // Somebody tries again. What waits there must stay whole.
    plan = world.MakePlan();
    CHECK(Run(plan, Everything).problems.size() == 1);
    CHECK_FALSE(fs::exists(At(world.ours, Zelda)));

    chmod(game.c_str(), 0700);
    Recover(world.ours);
    CHECK(PartOfPicture(world.ours, Zelda) == PartOfPicture(world.theirs, Zelda));
    CHECK(IsClean(world.ours));
}

TEST_CASE("Import: our play times that cannot be read stay", "[fusion][import]") {
    World world;
    world.FillTheirs();
    const std::string ours = PlayTimes({{0x43, 1}, {0x44, 2}});
    Write(world.ours, "sysdata/play_time.bin", ours);
    const AsOrdinaryUser ordinary(world.root);
    const fs::path file = At(world.ours, "sysdata/play_time.bin");
    chmod(file.c_str(), 0);
    Plan plan = world.MakePlan();
    const Outcome outcome = Run(plan, Everything);
    chmod(file.c_str(), 0600);
    REQUIRE(outcome.problems.size() == 1);
    CHECK(outcome.problems.front().reason == Reason::NoAccess);
    CHECK(Read(file) == ours);
}
#endif

TEST_CASE("Import: only one at a time", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Plan plan = world.MakePlan();
    Plan second = world.MakePlan();
    std::size_t tries = 0;
    const Outcome outcome = Run(plan, Everything, {.progress = [&](const Progress&) {
                                    if (++tries % 10 == 0) {
                                        // Another copy of the program starts, and wants it as well
                                        Recover(world.ours);
                                        const Outcome other = Run(second, Everything);
                                        CHECK(other.stopped);
                                        CHECK(other.problems.size() == 1);
                                    }
                                    return true;
                                }});
    CHECK(tries > 20);
    CHECK_FALSE(outcome.stopped);
    CHECK(outcome.problems.empty());
    CHECK(PartOfPicture(world.ours, "load/mods") == PartOfPicture(world.theirs, "load/mods"));
    CHECK(PartOfPicture(world.ours, Zelda) == PartOfPicture(world.theirs, Zelda));
    CHECK(IsClean(world.ours));
}

TEST_CASE("Import: recovering touches nothing else", "[fusion][import]") {
    World world;
    Write(world.ours, Zelda + "/00000001/save.dat", "our zelda");
    const Picture before = TakePicture(world.ours, false);
    Recover(world.ours);
    Recover(world.root / "nothing");
    CHECK(TakePicture(world.ours, false) == before);

    // A damaged file, or one that names other folders
    const std::string save = ToText(At(world.ours, Zelda));
    for (const std::string& text :
         {std::string{}, std::string{"abc"}, std::string{"/a\0/b\0/c\0", 9},
          save + '\0' + ToText(world.theirs) + '\0' + save + ".before" + '\0'}) {
        Write(world.ours, SwapFile, text);
        Recover(world.ours);
        CHECK(TakePicture(world.ours, false) == before);
        CHECK(fs::exists(world.theirs));
    }
    Write(world.ours, PartsFile,
          save + '\0' + ToText(world.theirs) + '\0' + "a" + std::string{PartSuffix} + '\0');
    Recover(world.ours);
    CHECK(TakePicture(world.ours, false) == before);
    CHECK(fs::exists(world.theirs));
}

TEST_CASE("Import: settings for somebody new", "[fusion][import]") {
    World world;
    world.FillTheirs();
    std::vector<Problem> problems;
    TakeSettings(world.Theirs(), world.Ours(), AllSettings, problems);
    CHECK(problems.empty());
    const Ini settings = Ini::Parse(Read(world.ours, "config/qt-config.ini"));
    const auto value = [&settings](std::string_view section, std::string_view key) {
        const std::string* const found = settings.Find(section, key);
        return found ? *found : std::string{"-"};
    };
    CHECK(value("Renderer", "resolution_factor") == "4");
    CHECK(value("Renderer", "use_vsync\\default") == "true");
    CHECK(value("Audio", "volume") == "0.5");
    CHECK(value("Controls", "profiles\\size") == "2");
    CHECK(value("Controls", "profiles\\2\\name") == "Pad");
    CHECK(value("UI", "Shortcuts\\Main%20Window\\Fullscreen\\KeySeq") == "Alt+Return");
    CHECK(value("UI", "Paths\\language") == "de");
    CHECK(value("UI", "GameList\\favorites\\size") == "1");
    CHECK(value("UI", "Paths\\gamedirs\\size") == "3");
    CHECK(value("UI", "Paths\\gamedirs\\1\\path") == "INSTALLED");
    CHECK(value("UI", "Paths\\gamedirs\\3\\path") == "/games/3ds");
    CHECK(value("UI", "Paths\\gamedirs\\3\\deep_scan") == "true");
    CHECK(value("Data%20Storage", "use_virtual_sd") == "true");

    const std::string text = settings.Text();
    for (const char* const never :
         {"nand_directory", "sdmc_directory", "use_custom_storage", "geometry", "token", "nickname",
          "web_api", "gdbstub", "log_filter", "update", "theme", "fullscreen="}) {
        INFO(never);
        CHECK(text.find(never) == std::string::npos);
    }
}

TEST_CASE("Import: settings for somebody who has some", "[fusion][import]") {
    const std::string before = "[Controls]\n"
                               "profile=2\n"
                               "profiles\\1\\button_a=\"code:66,engine:keyboard\"\n"
                               "profiles\\1\\button_a\\default=false\n"
                               "profiles\\2\\button_a=\"code:67,engine:keyboard\"\n"
                               "profiles\\3\\button_a=\"code:68,engine:keyboard\"\n"
                               "profiles\\size=3\n"
                               "\n[Renderer]\n"
                               "resolution_factor=1\n"
                               "resolution_factor\\default=true\n"
                               "sun_shadows=2\n"
                               "sun_shadows\\default=false\n"
                               "\n[System]\n"
                               "region_value=1\n"
                               "\n[UI]\n"
                               "Paths\\gamedirs\\1\\path=INSTALLED\n"
                               "Paths\\gamedirs\\2\\path=/my/games\n"
                               "Paths\\gamedirs\\size=2\n"
                               "launcher_theme=wood\n";
    const Ini theirs = Ini::Parse(TheirSettings);
    const auto merge = [&](u32 parts) {
        Ini ours = Ini::Parse(before);
        MergeSettings(ours, theirs, parts, {});
        return ours;
    };
    CHECK(Ini::Parse(before).Text() == before);
    CHECK(merge(0).Text() == before);

    Ini ours = merge(ControlSettings);
    CHECK(*ours.Find("Controls", "profiles\\size") == "2");
    CHECK_FALSE(ours.Find("Controls", "profiles\\3\\button_a"));
    CHECK(ours.Find("Controls", "profiles\\1\\button_a")->starts_with("\"code:65"));
    CHECK(*ours.Find("Renderer", "resolution_factor") == "1");

    ours = merge(PictureSettings);
    CHECK(*ours.Find("Renderer", "resolution_factor") == "4");
    CHECK(*ours.Find("Renderer", "resolution_factor\\default") == "false");
    CHECK(*ours.Find("Renderer", "sun_shadows") == "2"); // They have no such thing
    CHECK(*ours.Find("Controls", "profiles\\size") == "3");
    CHECK(*ours.Find("System", "region_value") == "1");

    ours = merge(GameFolders);
    CHECK(*ours.Find("UI", "Paths\\gamedirs\\size") == "3");
    CHECK(*ours.Find("UI", "Paths\\gamedirs\\2\\path") == "/my/games");
    CHECK(*ours.Find("UI", "Paths\\gamedirs\\3\\path") == "/games/3ds");
    CHECK(*ours.Find("UI", "launcher_theme") == "wood");
    CHECK(LookAtSettings(Ini::Parse(before), theirs, {}).game_folders ==
          std::vector<std::string>{"/games/3ds"});
    CHECK(LookAtSettings(ours, theirs, {}).game_folders.empty());
    CHECK((LookAtSettings(ours, theirs, {}).parts & GameFolders) == 0);
    // Twice is the same as once
    const std::string once = ours.Text();
    MergeSettings(ours, theirs, GameFolders, {});
    CHECK(ours.Text() == once);

    // A line without a mark must not get ours, which would make it worthless
    Ini old = Ini::Parse("[Renderer]\nresolution_factor=1\nresolution_factor\\default=true\n");
    MergeSettings(old, Ini::Parse("[Renderer]\nresolution_factor=5\n"), PictureSettings, {});
    CHECK(old.Text() == "[Renderer]\nresolution_factor=5\n");

    CHECK(HasOwnSettings(Ini::Parse(before)));
    CHECK_FALSE(HasOwnSettings(Ini::Parse("[Renderer]\nresolution_factor=1\n"
                                          "resolution_factor\\default=true\n[UI]\n"
                                          "GameList\\favorites\\size=0\n"
                                          "Paths\\gamedirs\\1\\deep_scan\\default=false\n"
                                          "Paths\\language\\default=false\n"
                                          "fullscreen\\default=false\n[Controls]\n"
                                          "profiles\\1\\name\\default=false\n")));
    // Everything that theirs would take the place of
    CHECK(HasOwnSettings(Ini::Parse("[UI]\nGameList\\favorites\\size=1\n")));
    CHECK(HasOwnSettings(Ini::Parse("[UI]\nhideInactiveMouse\\default=false\n")));
    CHECK(HasOwnSettings(Ini::Parse("[Core]\ncpu_clock_percentage\\default=false\n")));
}

TEST_CASE("Import: our settings are a link", "[fusion][import]") {
    World world;
    world.FillTheirs();
    Write(world.root, "elsewhere/my settings.ini", "[UI]\nlauncher_theme=wood\n");
    fs::create_directories(world.ours / "config");
    const fs::path link = At(world.ours, "config/qt-config.ini");
    if (!MakeLink(At(world.root, "elsewhere/my settings.ini"), link, false)) {
        SKIP("No links here");
    }
    std::vector<Problem> problems;
    TakeSettings(world.Theirs(), world.Ours(), PictureSettings, problems);
    CHECK(problems.empty());
    CHECK(fs::is_symlink(link));
    const std::string settings = Read(world.root, "elsewhere/my settings.ini");
    CHECK(settings.find("launcher_theme=wood") != std::string::npos);
    CHECK(settings.find("resolution_factor=4") != std::string::npos);
}

TEST_CASE("Import: no setting leads into their folder by a link", "[fusion][import]") {
    World world;
    world.FillTheirs();
    // As where /home is a link to /var/home
    const fs::path other = world.root / "other name";
    if (!MakeLink(world.root, other, true)) {
        SKIP("No links here");
    }
    std::string name = ToText(other);
    std::ranges::replace(name, '\\', '/');
    Write(world.theirs, "config/qt-config.ini",
          "[UI]\nPaths\\screenshotPath=" + name + "/Azahar/screens\n" +
              "Paths\\gamedirs\\1\\path=" + name + "/Azahar/roms\n" +
              "Paths\\gamedirs\\2\\path=" + name + "/games\n" + "Paths\\gamedirs\\size=2\n" +
              "[Camera]\ncamera_inner_config=" + name + "/face.png\n");
    const Plan plan = world.MakePlan();
    CHECK(plan.settings.game_folders == std::vector<std::string>{name + "/games"});
    CHECK(plan.settings.left_folders == std::vector<std::string>{name + "/Azahar/roms"});
    std::vector<Problem> problems;
    CHECK(TakeSettings(world.Theirs(), world.Ours(), AllSettings, problems).size() == 2);
    const std::string settings = Read(world.ours, "config/qt-config.ini");
    CHECK(settings.find("/Azahar/") == std::string::npos);
    CHECK(settings.find("/games") != std::string::npos);
    CHECK(settings.find("/face.png") != std::string::npos);
}

TEST_CASE("Import: no setting leads into their folder", "[fusion][import]") {
    const Forbidden never{
        {"C:\\Users\\ó\\AppData\\Roaming\\Azahar", "/home/me/.local/share/azahar-emu"}, {}};
    const auto merge = [&never](const std::string& text) {
        Ini ours;
        MergeSettings(ours, Ini::Parse(text), AllSettings, never);
        return ours.Text();
    };
    const auto camera = [&merge](const std::string& value) {
        return !merge("[Camera]\ncamera_inner_config=" + value + "\n").empty();
    };
    CHECK_FALSE(camera("/home/me/.local/share/azahar-emu/face.png"));
    CHECK_FALSE(camera("/home/me/.local/share/azahar-emu"));
    CHECK_FALSE(camera("\"path:/home/me//.local/share/azahar-emu/face.png,x:1\""));
    CHECK_FALSE(camera("C:/Users/\\xf3/AppData/Roaming/Azahar/face.png"));
    CHECK_FALSE(camera("C:\\\\Users\\\\\xC3\xB3\\\\AppData\\\\Roaming\\\\azahar\\\\face.png"));
    CHECK(camera("/home/me/.local/share/azahar-emu-games/face.png"));
    CHECK(camera("/home/me/face.png"));

    const std::string folders =
        merge("[UI]\n"
              "Paths\\gamedirs\\1\\path=/home/me/.local/share/azahar-emu/g\n"
              "Paths\\gamedirs\\2\\path=\"/home/me/Azahar games, all\"\n"
              "Paths\\gamedirs\\size=2\n"
              "Paths\\screenshotPath=/home/me/.local/share/azahar-emu/s/\n"
              "Paths\\screenshotPath\\default=false\n");
    CHECK(folders == "[UI]\n"
                     "Paths\\gamedirs\\1\\path=\"/home/me/Azahar games, all\"\n"
                     "Paths\\gamedirs\\1\\deep_scan=false\n"
                     "Paths\\gamedirs\\1\\expanded=true\n"
                     "Paths\\gamedirs\\size=1\n");

    // Old versions of Citra had one folder for games
    CHECK(merge("[UI]\nPaths\\gameListRootDir=/games\nPaths\\gameListDeepScan=true\n") ==
          "[UI]\n"
          "Paths\\gamedirs\\1\\path=/games\n"
          "Paths\\gamedirs\\1\\deep_scan=true\n"
          "Paths\\gamedirs\\1\\expanded=true\n"
          "Paths\\gamedirs\\size=1\n");
}

TEST_CASE("Import: values as QSettings writes them", "[fusion][import]") {
    const auto decode = [](std::string_view text) { return Ini::Decode(text); };
    using Texts = std::vector<std::string>;
    CHECK(decode("plain text") == Texts{"plain text"});
    CHECK(decode("") == Texts{""});
    CHECK(decode("\"a, b\"") == Texts{"a, b"});
    CHECK(decode("a, b ,\" c \"") == Texts{"a", "b", " c "});
    CHECK(decode("C:\\\\Games\\\\x") == Texts{"C:\\Games\\x"});
    CHECK(decode("\\x30dd\\x30b1 \\xd83d\\xde00") == Texts{"ポケ \xF0\x9F\x98\x80"});
    CHECK(decode("tab\\there") == Texts{"tab\there"});
    CHECK(Ini::Parse("\xEF\xBB\xBF[A]\r\nx=1\r\n; no\r\n\r\n[A]\r\ny = 2 \r\n").Text() ==
          "[A]\nx=1\ny=2\n");
}

TEST_CASE("Import: finding other emulators", "[fusion][import]") {
    World world;
    const fs::path home = world.root / "home";
    fs::create_directory(home);
    const Places places{.home = home, .roaming = {}, .data = {}, .config = {}};
    CHECK(FindSources(places).empty());

    // Made by a first start, with nothing in them
    fs::create_directories(At(home, ".local/share/citra-emu/sdmc/Nintendo 3DS"));
    CHECK(FindSources(places).empty());

    Write(home, ".local/share/lime3ds-emu/" + Zelda + "/00000001/save.dat", "lime");
    Write(home, ".config/azahar-emu/qt-config.ini", "[UI]\n");
    Write(home, ".local/share/azahar-emu/cheats/x.txt", "cheat");
    Write(home, ".var/app/org.azahar_emu.Azahar/data/azahar-emu/sysdata/x", "x");
    Write(home, ".var/app/org.azahar_emu.Azahar/config/azahar-emu/qt-config.ini", "[UI]\n");
    Write(home, "Library/Application Support/Azahar/config/qt-config.ini", "[UI]\n");
    auto sources = FindSources(places);
    REQUIRE(sources.size() == 4);
    CHECK(sources[0].name == "Azahar");
    CHECK(ToText(sources[0].folders.user) == ToText(At(home, ".local/share/azahar-emu")));
    CHECK(ToText(sources[0].folders.config) == ToText(At(home, ".config/azahar-emu")));
    CHECK(ToText(sources[0].folders.sdmc) == ToText(At(home, ".local/share/azahar-emu/sdmc")));
    CHECK(ToText(sources[1].folders.config) ==
          ToText(At(home, "Library/Application Support/Azahar/config")));
    CHECK(ToText(sources[2].folders.config) ==
          ToText(At(home, ".var/app/org.azahar_emu.Azahar/config/azahar-emu")));
    CHECK(sources[3].name == "Lime3DS");

    // Windows
    Write(world.root, "Roaming/Azahar/config/qt-config.ini", "[UI]\n");
    Write(world.root, "Roaming/Citra/nand/x", "x");
    sources =
        FindSources({.home = {}, .roaming = world.root / "Roaming", .data = {}, .config = {}});
    REQUIRE(sources.size() == 2);
    CHECK(ToText(sources[0].folders.config) == ToText(At(world.root, "Roaming/Azahar/config")));
    CHECK(sources[1].name == "Citra");

    // Folders that the player has chosen
    Write(world.root, "stick/Azahar/user/nand/x", "x");
    Write(world.root, "stick/games/game.3ds", "game");
    const fs::path user = At(world.root, "stick/Azahar/user");
    for (const char* const name : {"stick/Azahar", "stick/Azahar/", "stick/Azahar/user",
                                   "stick/Azahar/user/", "stick/Azahar/user/nand"}) {
        INFO(name);
        const auto source = OpenSource(At(world.root, name), places);
        REQUIRE(source);
        CHECK(ToText(source->folders.user) == ToText(user));
    }
    CHECK_FALSE(OpenSource(At(world.root, "stick/games"), places));
    CHECK_FALSE(OpenSource(At(world.root, "nothing"), places));
    const auto split = OpenSource(At(home, ".local/share/azahar-emu"), places);
    REQUIRE(split);
    CHECK(ToText(split->folders.config) == ToText(At(home, ".config/azahar-emu")));
    REQUIRE(OpenSource(home, {}));

    CHECK(IsUnused(world.root / "nothing"));
    CHECK(IsUnused(At(home, ".local/share/citra-emu")));
    CHECK_FALSE(IsUnused(At(home, ".local/share/lime3ds-emu")));
    CHECK_FALSE(Fusion::Import::IsRunning("no such program"));
}

TEST_CASE("Import: who is new", "[fusion][import]") {
    World world;
    const Folders ours{world.ours, world.root / "settings", world.ours / "sdmc",
                       world.ours / "nand"};
    CHECK(IsNewUser(ours));
    fs::create_directories(At(world.ours, "sdmc/Nintendo 3DS"));
    Write(world.ours, "log/fusion3ds_log.txt", "log");
    CHECK(IsNewUser(ours));
    Write(world.ours, "sysdata/play_time.bin", "");
    CHECK_FALSE(IsNewUser(ours));
    fs::remove_all(world.ours / "sysdata");
    Write(world.root, "settings/qt-config.ini", "[UI]\n");
    CHECK_FALSE(IsNewUser(ours));
    // Somebody has deleted the folder to begin again
    fs::remove_all(world.ours);
    CHECK(IsNewUser(ours));
}

TEST_CASE("Import: long paths on Windows", "[fusion][import]") {
    CHECK(WithLongPrefix(L"C:/Users/me") == L"\\\\?\\C:\\Users\\me");
    CHECK(WithLongPrefix(L"\\\\?\\C:\\Users") == L"\\\\?\\C:\\Users");
    CHECK(WithLongPrefix(L"\\\\server\\share\\x") == L"\\\\?\\UNC\\server\\share\\x");
    CHECK(WithLongPrefix(L"relative\\x") == L"relative\\x");

    // Longer than the 260 letters that old functions of Windows know
    World world;
    fs::path theirs = Long(world.theirs);
    fs::path ours = Long(world.ours);
    std::vector<std::string> names{"load", "textures", "0004000000030800"};
    for (int i = 0; i < 12; ++i) {
        names.push_back(fmt::format("a folder with a long name {}", i));
    }
    for (const std::string& name : names) {
        theirs /= name;
        ours /= name;
        fs::create_directory(theirs);
    }
    std::ofstream(theirs / "picture.png") << "deep";
    Plan plan = world.MakePlan();
    CHECK(Run(plan, Everything).problems.empty());
    CHECK(Read(ours / "picture.png") == "deep");
}
