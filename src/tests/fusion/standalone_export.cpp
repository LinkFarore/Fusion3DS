// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "fusion/import/import_files.h"
#include "fusion/standalone/export.h"
#include "fusion/standalone/program_icon.h"
#include "fusion/standalone/standalone.h"

namespace fs = std::filesystem;
namespace Import = Fusion::Import;
using namespace Fusion::Standalone;

namespace {

constexpr u64 TITLE = 0x00040000000EC300;
const std::string ZERO(32, '0');
const std::string CARD = "sdmc/Nintendo 3DS/" + ZERO + '/' + ZERO + '/';
const std::string CONSOLE = "nand/data/" + ZERO + '/';
#ifdef _WIN32
const std::string PROGRAM = ".exe";
#else
const std::string PROGRAM;
#endif

const std::string SETTINGS = R"([Audio]
output_device=Loudspeaker of this room
output_device\default=false
volume=0.5
volume\default=false

[Miscellaneous]
check_for_update_on_start=true
check_for_update_on_start\default=true

[Renderer]
physical_device=1
physical_device\default=false
resolution_factor=4
resolution_factor\default=false

[UI]
GameList\favorites\1\program_id=1125899907040256
GameList\favorites\size=1
Paths\recentFiles=/somewhere/other game.cci
Paths\gamedirs\1\path=/somewhere
Paths\gamedirs\size=1
UILayout\geometry=@ByteArray(abc)
fullscreen=false
fullscreen\default=true

[WebService]
network_token=secret
)";

class World {
public:
    World() {
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() /
               Import::FromText("fusion3ds-export-" + std::to_string(now) + "-ó-任天堂");
        fs::create_directories(root);
        root = fs::canonical(root);

        Put("app/fusion3ds" + PROGRAM, "program");
        Put("app/Qt6Core.dll", "qt");
        Put("app/qt.conf", "conf");
        Put("app/LICENSE.txt", "licence");
        Put("app/README.txt", "about the whole program");
        Put("app/plugins/platforms/qwindows.dll", "plugin");
        Put("app/licences/boost/LICENSE", "licence");
        Put("app/recompiler/3dsrecomp.exe", "recompiler");

        Put("games/Zelda.CCI", "the game");
        PutOurs("recompiled/00040000000EC300.dll", "code");
        PutOurs("recompiled/00040000000EC300.made", "7");
        PutOurs("recompiled/0004000000030800.dll", "other code");
        PutOurs(CARD + "title/00040000/000ec300/data/00000001/save.dat", "save");
        PutOurs(CARD + "title/00040000/000ec300/content/00000000.app", "installed");
        PutOurs(CARD + "title/0004000e/000ec300/content/00000000.app", "update");
        PutOurs(CARD + "title/0004008c/000ec300/content/00000000.app", "dlc");
        PutOurs(CARD + "title/00040000/00030800/data/00000001/save.dat", "other save");
        PutOurs(CARD + "extdata/00000000/00000ec3/user/photo", "extra");
        PutOurs(CARD + "extdata/00000000/0000055d/user/photo", "shared extra");
        PutOurs(CARD + "extdata/00000000/00000308/user/photo", "other extra");
        PutOurs(CONSOLE + "sysdata/00010017/00000000/config", "name and birthday");
        PutOurs(CONSOLE + "sysdata/00010032/00000000/friends", "friends");
        PutOurs(CONSOLE + "extdata/00048000/f000000b/user/gamecoin.dat", "coins");
        PutOurs("nand/" + ZERO + "/title/00040030/00008f02/content/00000000.app", "home menu");
        PutOurs("sysdata/aes_keys.txt", "keys");
        PutOurs("sysdata/play_time.bin", std::string(16, '\1'));
        PutOurs("load/textures/00040000000EC300/tex.png", "picture");
        PutOurs("load/textures/0004000000030800/tex.png", "other picture");
        PutOurs("load/mods/00040000000EC300/romfs/level", "mod");
        PutOurs("cheats/00040000000EC300.txt", "[Hearts]\n00000000 00000000\n");
        PutOurs("config/qt-config.ini", SETTINGS);
        PutOurs("config/custom/00040000000EC300.ini",
                "[Renderer]\nphysical_device=1\nphysical_device\\use_global=false\n"
                "resolution_factor=2\nresolution_factor\\use_global=false\n");
        PutOurs("shaders/vulkan/transferable/00040000000EC300_vs.bin", "shaders");
        PutOurs("shaders/vulkan/transferable/0004000000030800_vs.bin", "other shaders");
        PutOurs("shaders/vulkan/pipeline/cache.bin", "of one card");
        PutOurs("states/00040000000EC300.01.cst", "state");
        PutOurs("log/fusion3ds_log.txt", "log");
    }
    ~World() {
        std::error_code error;
        fs::remove_all(root, error);
    }

    void Put(std::string_view name, std::string_view text) const {
        const fs::path path = root / Import::FromText(name);
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }
    void PutOurs(const std::string& name, std::string_view text) const {
        Put("app/user/" + name, text);
    }
    std::string Get(std::string_view name) const {
        std::ifstream file(root / Import::FromText(name), std::ios::binary);
        return {std::istreambuf_iterator<char>(file), {}};
    }

    /// The names of all files in a folder
    std::set<std::string> Files(std::string_view name) const {
        std::set<std::string> files;
        const fs::path folder = root / Import::FromText(name);
        for (const auto& entry : fs::recursive_directory_iterator(folder)) {
            if (entry.is_regular_file()) {
                std::string file = Import::ToText(entry.path().lexically_relative(folder));
                std::ranges::replace(file, '\\', '/'); // Windows
                files.insert(std::move(file));
            }
        }
        return files;
    }

    Request MakeRequest() const {
        const fs::path user = root / "app/user";
        return {
            .title_id = TITLE,
            .name = "Zelda: Two\nWorlds",
            .game = root / "games/Zelda.CCI",
            .extra_data = {0x55d},
            .ours = {user, user / "config", user / "sdmc", user / "nand"},
            .program = root / ("app/fusion3ds" + PROGRAM),
            .library = user / "recompiled/00040000000EC300.dll",
            .folder = root / "exported/Zelda",
        };
    }

    fs::path root;
};

const std::string NAME = "Zelda - Two Worlds" + PROGRAM;

} // namespace

TEST_CASE("An exported folder holds one game and nothing of the others", "[fusion][standalone]") {
    const World world;
    const Request request = world.MakeRequest();
    REQUIRE_FALSE(IsThereAlready(request));
    const auto ours = world.Files("app");
    u64 last = 0, total = 0;
    const Result result = Export(request, {.progress = [&](u64 done, u64 all) {
                                     last = done;
                                     total = all;
                                     return true;
                                 }});
    CHECK(result.done);
    CHECK(result.problems.empty());
    CHECK(result.program == Import::Root(request.folder) / Import::FromText(NAME));
    CHECK(last == total);
    CHECK(total > 0);

    const std::set<std::string> expected{
        NAME,
        "Qt6Core.dll",
        "qt.conf",
        "LICENSE.txt",
        "README.txt",
        "standalone.json",
        "game.cci",
        "licences/boost/LICENSE",
        "plugins/platforms/qwindows.dll",
        "user/recompiled/00040000000EC300.dll",
        "user/recompiled/00040000000EC300.made",
        "user/" + CARD + "title/00040000/000ec300/data/00000001/save.dat",
        "user/" + CARD + "title/0004000e/000ec300/content/00000000.app",
        "user/" + CARD + "title/0004008c/000ec300/content/00000000.app",
        "user/" + CARD + "extdata/00000000/00000ec3/user/photo",
        "user/" + CARD + "extdata/00000000/0000055d/user/photo",
        "user/" + CONSOLE + "sysdata/00010017/00000000/config",
        "user/" + CONSOLE + "extdata/00048000/f000000b/user/gamecoin.dat",
        "user/load/textures/00040000000EC300/tex.png",
        "user/load/mods/00040000000EC300/romfs/level",
        "user/cheats/00040000000EC300.txt",
        "user/config/qt-config.ini",
        "user/config/custom/00040000000EC300.ini",
        "user/shaders/vulkan/transferable/00040000000EC300_vs.bin",
    };
    CHECK(world.Files("exported/Zelda") == expected);
    CHECK(world.Get("exported/Zelda/" + NAME) == "program");
    CHECK(world.Get("exported/Zelda/README.txt").find("Keep it to yourself") != std::string::npos);

    const auto game = Read(request.folder);
    REQUIRE(game);
    CHECK(*game == Game{TITLE, request.name, "game.cci"});
    CHECK(world.Get("exported/Zelda/game.cci") == "the game");

    const auto settings = Import::Ini::Parse(world.Get("exported/Zelda/user/config/qt-config.ini"));
    CHECK(settings.IsTrue("UI", "fullscreen"));
    REQUIRE(settings.Find("Miscellaneous", "check_for_update_on_start"));
    CHECK(*settings.Find("Miscellaneous", "check_for_update_on_start") == "false");
    REQUIRE(settings.Find("Renderer", "resolution_factor"));
    CHECK(*settings.Find("Renderer", "resolution_factor") == "4");
    REQUIRE(settings.Find("Audio", "volume"));
    const std::string text = settings.Text();
    for (const char* const word : {"physical_device", "output_device", "recentFiles", "favorites",
                                   "gamedirs", "secret", "geometry", "somewhere"}) {
        CAPTURE(word);
        CHECK(text.find(word) == std::string::npos);
    }
    const std::string own = world.Get("exported/Zelda/user/config/custom/00040000000EC300.ini");
    CHECK(own.find("resolution_factor=2") != std::string::npos);
    CHECK(own.find("physical_device") == std::string::npos);

    CHECK(world.Files("app") == ours);
}

TEST_CASE("An installed game is exported where it is installed", "[fusion][standalone]") {
    const World world;
    Request request = world.MakeRequest();
    const std::string content = CARD + "title/00040000/000ec300/content/00000000.app";
    request.game = world.root / Import::FromText("app/user/" + content);
    REQUIRE(Export(request).done);
    CHECK(Read(request.folder)->file == "user/" + content);
    CHECK(world.Get("exported/Zelda/user/" + content) == "installed");
    CHECK_FALSE(world.Files("exported/Zelda").contains("game.app"));
}

TEST_CASE("Exporting again brings the new parts and keeps the save", "[fusion][standalone]") {
    const World world;
    Request request = world.MakeRequest();
    REQUIRE(Export(request).done);

    const std::string save = CARD + "title/00040000/000ec300/data/00000001/save.dat";
    const std::string update = CARD + "title/0004000e/000ec300/content/00000000.app";
    world.Put("exported/Zelda/user/" + save, "played further");
    world.Put("exported/Zelda/user/config/qt-config.ini", "[UI]\nfullscreen=false\n");
    world.Put("exported/Zelda/my notes.txt", "mine");
    world.PutOurs(save, "ours");
    world.PutOurs(update, "newer update");
    world.PutOurs("recompiled/00040000000EC300.dll", "newer code");
    world.Put("app/fusion3ds" + PROGRAM, "newer program");

    SECTION("with the same file") {}
    SECTION("with another file and name") {
        world.Put("games/Zelda.zcci", "compressed");
        request.game = world.root / "games/Zelda.zcci";
        request.name = "Zelda";
    }
    REQUIRE(IsThereAlready(request));
    const Result result = Export(request);
    CHECK(result.done);
    CHECK(world.Get("exported/Zelda/user/" + save) == "played further");
    CHECK(world.Get("exported/Zelda/user/config/qt-config.ini") == "[UI]\nfullscreen=false\n");
    CHECK(world.Get("exported/Zelda/my notes.txt") == "mine");
    CHECK(world.Get("exported/Zelda/user/" + update) == "newer update");
    CHECK(world.Get("exported/Zelda/user/recompiled/00040000000EC300.dll") == "newer code");
    const auto files = world.Files("exported/Zelda");
    if (request.name == "Zelda") {
        CHECK(world.Get("exported/Zelda/Zelda" + PROGRAM) == "newer program");
        CHECK_FALSE(files.contains(NAME));
        CHECK(world.Get("exported/Zelda/game.zcci") == "compressed");
        CHECK_FALSE(files.contains("game.cci"));
    } else {
        CHECK(world.Get("exported/Zelda/" + NAME) == "newer program");
    }
    CHECK(std::ranges::none_of(files, [](const std::string& name) {
        return name.find(".before-") != std::string::npos || name.ends_with(".f3ds-part");
    }));
}

TEST_CASE("An export that fails leaves no folder behind", "[fusion][standalone]") {
    const World world;
    Request request = world.MakeRequest();

    SECTION("because it was stopped") {
        const Result result =
            Export(request, {.progress = [](u64 done, u64) { return done == 0; }});
        CHECK(result.stopped);
        CHECK_FALSE(result.done);
        CHECK_FALSE(fs::exists(request.folder));
    }
    SECTION("because the drive is full on the way") {
        const Result result =
            Export(request, {.fail_write = [](u64 written) { return written > 60 ? ENOSPC : 0; }});
        CHECK_FALSE(result.done);
        REQUIRE_FALSE(result.problems.empty());
        CHECK(result.problems.back().reason == Import::Reason::NoRoom);
        CHECK_FALSE(fs::exists(request.folder));
    }
    SECTION("because it is known not to have room") {
        const Result result =
            Export(request, {.space_of = [](const fs::path&) { return Import::Space{100, 10}; }});
        CHECK(result.shortage);
        CHECK_FALSE(fs::exists(request.folder));
    }
    SECTION("and an empty folder stays") {
        fs::create_directories(request.folder);
        Export(request, {.fail_write = [](u64) { return ENOSPC; }});
        CHECK(fs::is_empty(request.folder));
    }
    SECTION("but one with a save stays, and can be completed") {
        REQUIRE(Export(request).done);
        const Result result = Export(request, {.fail_write = [](u64) { return ENOSPC; }});
        CHECK_FALSE(result.done);
        CHECK(result.is_incomplete);
        CHECK_FALSE(fs::exists(result.program));
        CHECK(world.Get("exported/Zelda/user/" + CARD +
                        "title/00040000/000ec300/data/00000001/save.dat") == "save");
        CHECK(Export(request).done);
        CHECK(world.Get("exported/Zelda/" + NAME) == "program");
    }
}

TEST_CASE("A folder with other things is never exported to", "[fusion][standalone]") {
    const World world;
    Request request = world.MakeRequest();
    const auto check = [&](Hindrance expected) {
        const auto before = world.Files("");
        CHECK(FindHindrance(request) == expected);
        CHECK(Export(request).hindrance == expected);
        CHECK(world.Files("") == before);
    };
    SECTION("something else") {
        world.Put("exported/Zelda/letter.txt", "dear");
        check(Hindrance::NotEmpty);
    }
    SECTION("another game") {
        fs::create_directories(request.folder);
        REQUIRE(Write(request.folder, {0x0004000000030800, "Other", "game.cci"}));
        check(Hindrance::NotEmpty);
    }
    SECTION("a file") {
        world.Put("exported/Zelda", "a file");
        check(Hindrance::NotEmpty);
    }
    SECTION("our own folders") {
        request.folder = world.root / "app/Zelda";
        check(Hindrance::InsideOurs);
        request.folder = world.root / "app/user/new/Zelda";
        check(Hindrance::InsideOurs);
    }
#ifdef _WIN32
    SECTION("a path without room for saves") {
        request.folder = world.root / std::string(110, 'x');
        check(Hindrance::TooLong);
    }
#endif
    SECTION("without the game") {
        request.game = world.root / "games/gone.cci";
        check(Hindrance::NoGame);
    }
    SECTION("without recompiled code") {
        request.library = world.root / "app/user/recompiled/gone.dll";
        check(Hindrance::NoCode);
    }
}

TEST_CASE("The name of a game becomes that of a file", "[fusion][standalone]") {
    CHECK(FileName("Luigi's Mansion: Dark Moon") == "Luigi's Mansion - Dark Moon");
    CHECK(FileName("The Legend of Zelda\nA Link Between Worlds") ==
          "The Legend of Zelda A Link Between Worlds");
    CHECK(FileName("Pokémon  <Ω> \"Ruby\"?*") == "Pokémon Ω Ruby");
    CHECK(FileName("../../x\\y") == "x y");
    CHECK(FileName("Dr. Mario.") == "Dr. Mario");
    CHECK(FileName("???") == "Game");
    CHECK(FileName("") == "Game");
    CHECK(FileName("Con") == "Game Con");
    CHECK(FileName("com1.x") == "Game com1.x");
    CHECK(FileName("Contra") == "Contra");
    std::string long_name;
    for (int i = 0; i < 100; ++i) {
        long_name += "é";
    }
    CHECK(FileName(long_name) == long_name.substr(0, 100));
}

TEST_CASE("The picture of a game becomes the icon of a program", "[fusion][standalone]") {
    // Red on the left and blue on the right, the lower half lets half of the light through
    std::vector<u8> pixels;
    for (u32 y = 0; y < GAME_ICON_SIZE; ++y) {
        for (u32 x = 0; x < GAME_ICON_SIZE; ++x) {
            const u8 alpha = y < GAME_ICON_SIZE / 2 ? 255 : 128;
            if (x < GAME_ICON_SIZE / 2) {
                pixels.insert(pixels.end(), {255, 0, 0, alpha});
            } else {
                pixels.insert(pixels.end(), {0, 0, 255, alpha});
            }
        }
    }
    CHECK(MakeIconPictures(std::vector<u8>(7)).empty());
    const auto pictures = MakeIconPictures(pixels);
    REQUIRE(pictures.size() == 7);
    for (const IconPicture& picture : pictures) {
        const u32 size = picture.size;
        CAPTURE(size);
        REQUIRE(picture.data.size() == 40 + size * size * 4 + (size + 31) / 32 * 4 * size);
        const auto pixel = [&](u32 x, u32 y) {
            const auto at = picture.data.begin() + 40 + ((size - 1 - y) * size + x) * 4;
            return std::vector<u8>(at, at + 4);
        };
        CHECK(pixel(0, 0) == std::vector<u8>{0, 0, 255, 255});
        CHECK(pixel(size - 1, 0) == std::vector<u8>{255, 0, 0, 255});
        CHECK(pixel(0, size - 1) == std::vector<u8>{0, 0, 255, 128});
        CHECK(pixel(size / 2 - 1, size / 2) == std::vector<u8>{0, 0, 255, 128});
        CHECK(pixel(size / 2, size / 2 - 1) == std::vector<u8>{255, 0, 0, 255});
    }
    const auto group = MakeIconGroup(pictures, 1000);
    REQUIRE(group.size() == 6 + 14 * pictures.size());
    CHECK(std::vector<u8>(group.begin(), group.begin() + 8) ==
          std::vector<u8>{0, 0, 1, 0, 7, 0, 0, 0});
    CHECK(group[6 + 12] == (1000 & 0xFF));
    CHECK(group[6 + 13] == (1000 >> 8));
}
