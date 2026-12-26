// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <filesystem>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>

#include "common/common_types.h"
#include "common/file_util.h"
#include "fusion/launcher/arrangement.h"

using namespace Fusion::Launcher;

namespace {

using File = Arrangement::GameFile;
using Entry = Arrangement::Entry;
using Files = std::vector<File>;

Entry Game(int game) {
    return {.folder = 0, .game = game};
}

Entry Folder(int folder) {
    return {.folder = folder, .game = -1};
}

std::vector<int> InOrder(std::size_t count) {
    std::vector<int> order(count);
    std::iota(order.begin(), order.end(), 0);
    return order;
}

bool Update(Arrangement& arrangement, const Files& files, bool complete = true) {
    return arrangement.Update(files, InOrder(files.size()), complete);
}

/// The grid as text: "a b [c d] e" with the names of the files.
std::string Show(const Arrangement& arrangement, const Files& files) {
    const auto name = [&files](int game) {
        return std::string(FileUtil::GetFilename(files.at(static_cast<std::size_t>(game)).path));
    };
    std::string text;
    for (const Entry& entry : arrangement.Grid()) {
        text += text.empty() ? "" : " ";
        if (entry.folder == 0) {
            text += name(entry.game);
            continue;
        }
        text += '[';
        bool first = true;
        for (const int game : arrangement.GamesIn(entry.folder)) {
            text += (first ? "" : " ") + name(game);
            first = false;
        }
        text += ']';
    }
    return text;
}

Files MakeFiles(std::string_view names, u64 first_id = 0x0004000000010000) {
    Files files;
    for (const char name : names) {
        files.push_back(
            {fmt::format("/games/{}", name), first_id + static_cast<u64>(name) * 0x100});
    }
    return files;
}

/// What the next start of the program makes of it.
Arrangement Again(const Arrangement& arrangement) {
    Arrangement next;
    REQUIRE(next.Read(arrangement.Write()) == Arrangement::ReadResult::Good);
    return next;
}

struct TemporaryFolder {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() / fmt::format("fusion_{}", std::random_device{}());

    TemporaryFolder() {
        std::filesystem::create_directories(path);
    }
    ~TemporaryFolder() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    std::string In(std::string_view name) const {
        return (path / name).string();
    }
};

} // Anonymous namespace

TEST_CASE("Arrangement: new games go to the end", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files files = MakeFiles("abc");
    REQUIRE(arrangement.Grid().empty());
    REQUIRE(arrangement.Update(files, std::vector{2, 0, 1}, true));
    CHECK(Show(arrangement, files) == "c a b");
    CHECK_FALSE(arrangement.Ordered());
    CHECK_FALSE(arrangement.WorthWriting());
    CHECK_FALSE(Update(arrangement, files));

    REQUIRE(arrangement.Move(Game(2), Arrangement::GRID, 2));
    CHECK(Show(arrangement, files) == "a b c");
    Files more = MakeFiles("xaybc");
    REQUIRE(arrangement.Update(more, std::vector{2, 0, 1, 3, 4}, true));
    CHECK(Show(arrangement, more) == "a b c y x");
}

TEST_CASE("Arrangement: an order that names too little or too much", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files files = MakeFiles("abcd");
    REQUIRE(arrangement.Update(files, std::vector{3, 3, 99, -1, 1}, true));
    CHECK(Show(arrangement, files) == "d b a c");
}

TEST_CASE("Arrangement: moving in the grid", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files files = MakeFiles("abcde");
    Update(arrangement, files);
    // Places count what is there without the thing that moves
    REQUIRE(arrangement.Move(Game(0), Arrangement::GRID, 4));
    CHECK(Show(arrangement, files) == "b c d e a");
    REQUIRE(arrangement.Move(Game(0), Arrangement::GRID, 0));
    CHECK(Show(arrangement, files) == "a b c d e");
    REQUIRE(arrangement.Move(Game(3), Arrangement::GRID, 1));
    CHECK(Show(arrangement, files) == "a d b c e");
    REQUIRE(arrangement.Move(Game(3), Arrangement::GRID, 1));
    CHECK(Show(arrangement, files) == "a d b c e");
    REQUIRE(arrangement.Move(Game(1), Arrangement::GRID, 1000));
    CHECK(Show(arrangement, files) == "a d c e b");
    REQUIRE(arrangement.Move(Game(1), Arrangement::GRID, -5));
    CHECK(Show(arrangement, files) == "b a d c e");
    CHECK_FALSE(arrangement.Move(Game(5), Arrangement::GRID, 0));
    CHECK_FALSE(arrangement.Move(Game(-1), Arrangement::GRID, 0));
    CHECK_FALSE(arrangement.Move(Folder(1), Arrangement::GRID, 0));
    CHECK_FALSE(arrangement.Move(Game(0), 1, 0));
    CHECK(Show(arrangement, files) == "b a d c e");
}

TEST_CASE("Arrangement: folders", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files files = MakeFiles("abcdef");
    Update(arrangement, files);
    const int first = arrangement.MakeFolder("  Role\tplaying \n", 2);
    CHECK(arrangement.WorthWriting());
    CHECK(arrangement.Name(first) == "Role playing");
    CHECK(Show(arrangement, files) == "a b [] c d e f");
    REQUIRE(arrangement.Move(Game(4), first, 0));
    REQUIRE(arrangement.Move(Game(0), first, 0));
    REQUIRE(arrangement.Move(Game(5), first, 9));
    CHECK(Show(arrangement, files) == "b [a e f] c d");
    CHECK(arrangement.FolderOf(4) == first);
    CHECK(arrangement.FolderOf(1) == Arrangement::GRID);
    REQUIRE(arrangement.Move(Game(0), first, 2)); // Within it
    CHECK(Show(arrangement, files) == "b [e f a] c d");

    const int second = arrangement.MakeFolder("Second", 100);
    CHECK(Show(arrangement, files) == "b [e f a] c d []");
    CHECK_FALSE(arrangement.Move(Folder(first), second, 0));
    CHECK_FALSE(arrangement.Move(Folder(first), first, 0));
    REQUIRE(arrangement.Move(Game(5), second, 0)); // From one to the other
    REQUIRE(arrangement.Move(Folder(second), Arrangement::GRID, 0));
    CHECK(Show(arrangement, files) == "[f] b [e a] c d");
    CHECK(arrangement.Folders() == std::vector{second, first});
    REQUIRE(arrangement.Move(Game(4), Arrangement::GRID, 1)); // Out again
    CHECK(Show(arrangement, files) == "[f] e b [a] c d");

    arrangement.Rename(second, "Zwei\u00E9");
    CHECK(arrangement.Name(second) == "Zwei\u00E9");
    arrangement.RemoveFolder(first);
    CHECK_FALSE(arrangement.HasFolder(first));
    CHECK(Show(arrangement, files) == "[f] e b a c d");
    arrangement.RemoveFolder(first);
    arrangement.RemoveFolder(Arrangement::GRID);
    arrangement.RemoveFolder(77);
    CHECK(arrangement.FolderOf(0) == Arrangement::GRID);
    CHECK(Show(arrangement, files) == "[f] e b a c d");

    const Arrangement next = Again(arrangement);
    REQUIRE(next.Folders().size() == 1);
    CHECK(next.Name(next.Folders().front()) == "Zwei\u00E9");
}

TEST_CASE("Arrangement: long names are cut between letters", "[fusion][launcher]") {
    Arrangement arrangement;
    std::string name = "x";
    for (int i = 0; i < 200; ++i) {
        name += "\u3042";
    }
    const std::string& cut = arrangement.Name(arrangement.MakeFolder(name, 0));
    CHECK(cut.size() <= 200);
    CHECK(cut.size() % 3 == 1);
    CHECK(name.starts_with(cut));
}

TEST_CASE("Arrangement: a whole order", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files files = MakeFiles("abcdef");
    Update(arrangement, files);
    const int folder = arrangement.MakeFolder("F", 0);
    arrangement.Move(Game(0), folder, 0);
    arrangement.Move(Game(1), folder, 1);
    CHECK_FALSE(arrangement.Ordered());
    arrangement.SetOrder(std::vector{Game(5), Folder(folder), Game(4), Game(3), Game(2)});
    arrangement.SetOrder(folder, std::vector{1, 0});
    CHECK(arrangement.Ordered());
    CHECK(Show(arrangement, files) == "f [b a] e d c");
    // What is not named stays behind the thing before it, and strange things do not matter
    arrangement.SetOrder(
        std::vector{Game(2), Game(2), Game(0), Folder(9), Game(-1), Game(70), Game(5)});
    CHECK(Show(arrangement, files) == "c f [b a] e d");
    CHECK(Again(arrangement).Ordered());
}

TEST_CASE("Arrangement: missing games come back to their places", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files all = MakeFiles("abcdefgh");
    Update(arrangement, all);
    const int folder = arrangement.MakeFolder("F", 1);
    for (const int game : {5, 6, 7}) {
        arrangement.Move(Game(game), folder, 9);
    }
    arrangement.SetOrder(arrangement.Grid());
    REQUIRE(Show(arrangement, all) == "a [f g h] b c d e");

    arrangement = Again(arrangement);
    const Files few = MakeFiles("bdg");
    CHECK_FALSE(Update(arrangement, few, false));
    CHECK_FALSE(Update(arrangement, few));
    CHECK(Show(arrangement, few) == "[g] b d");
    CHECK(arrangement.MissingIn(arrangement.Folders().front()) == 2);
    arrangement = Again(arrangement);
    CHECK_FALSE(Update(arrangement, all));
    CHECK(Show(arrangement, all) == "a [f g h] b c d e");

    // Those that are left can move in the meantime
    Update(arrangement, few);
    arrangement.Move(Game(1), Arrangement::GRID, 0);
    CHECK(Show(arrangement, few) == "d [g] b");
    Update(arrangement, all);
    CHECK(arrangement.Grid().size() == 6);
    CHECK(Show(arrangement, all) == "a d [f g h] b c e");

    // A folder that goes gives back the missing ones, too
    Update(arrangement, few);
    arrangement.RemoveFolder(arrangement.Folders().front());
    CHECK(Show(arrangement, few) == "d g b");
    Update(arrangement, all);
    CHECK(Show(arrangement, all) == "a d f g h b c e");
}

TEST_CASE("Arrangement: no games at all for a while", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files files = MakeFiles("abc");
    Update(arrangement, files);
    arrangement.Move(Game(2), arrangement.MakeFolder("F", 0), 0);
    CHECK_FALSE(Update(arrangement, {}, false));
    CHECK_FALSE(Update(arrangement, {}));
    CHECK(Show(arrangement, {}) == "[]");
    Update(arrangement, files);
    CHECK(Show(arrangement, files) == "[c] a b");
}

TEST_CASE("Arrangement: while the list is being read", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files old = MakeFiles("abc");
    Update(arrangement, old);
    arrangement.SetOrder(std::vector{Game(2), Game(1), Game(0)});
    arrangement = Again(arrangement);

    // Only known ones have a place, and others may still turn out to be known ones that moved
    Files part{{"/games/x", 0x100}, old[1]};
    CHECK_FALSE(Update(arrangement, part, false));
    CHECK(Show(arrangement, part) == "b x");
    part.push_back({"/other/a", old[0].program_id});
    CHECK_FALSE(Update(arrangement, part, false));
    CHECK(Show(arrangement, part) == "b x a");
    part.push_back(old[2]);
    CHECK(Update(arrangement, part));
    CHECK(Show(arrangement, part) == "c b a x");

    // Nothing gets lost if something moves before the end
    arrangement = Again(arrangement);
    const Files start{old[1], {"/games/y", 0x300}, {"/games/z", 0x400}};
    Update(arrangement, start, false);
    REQUIRE(arrangement.Move(Game(2), Arrangement::GRID, 0));
    CHECK(Show(arrangement, start) == "z b y");
    Update(arrangement, start);
    CHECK(Show(arrangement, start) == "z b y");
}

TEST_CASE("Arrangement: files that were moved or renamed", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files old = MakeFiles("abcd");
    Update(arrangement, old);
    arrangement.Move(Game(1), arrangement.MakeFolder("F", 0), 0);
    arrangement.SetOrder(arrangement.Grid());
    arrangement = Again(arrangement);

    Files moved{{"/new/other name", old[1].program_id}, old[0], old[2], {"/d2", old[3].program_id}};
    CHECK(Update(arrangement, moved));
    CHECK(Show(arrangement, moved) == "[other name] a c d2");
    // From now on it is known by its new path
    arrangement = Again(arrangement);
    CHECK_FALSE(Update(arrangement, moved));
    CHECK(Show(arrangement, moved) == "[other name] a c d2");
    // The old file comes back beside it: a new game
    moved.push_back(old[1]);
    CHECK(Update(arrangement, moved));
    CHECK(Show(arrangement, moved) == "[other name] a c d2 b");
}

TEST_CASE("Arrangement: two games with the same program id", "[fusion][launcher]") {
    constexpr u64 ID = 0x0004000000030800;
    Arrangement arrangement;
    const Files old{{"/a/one.cci", ID}, {"/a/two.cci", ID}, {"/a/three.3dsx", 0}, {"/a/four", 0}};
    Update(arrangement, old);
    const int folder = arrangement.MakeFolder("F", 0);
    arrangement.Move(Game(0), folder, 0);
    arrangement.Move(Game(2), folder, 1);
    REQUIRE(Show(arrangement, old) == "[one.cci three.3dsx] two.cci four");

    SECTION("one is gone, and the other one does not take its place") {
        const Files now{old[1], old[2], old[3]};
        CHECK_FALSE(Update(arrangement, now));
        CHECK(Show(arrangement, now) == "[three.3dsx] two.cci four");
    }
    SECTION("both moved: the names tell them apart") {
        const Files now{{"/b/two.cci", ID}, {"/b/one.cci", ID}, old[2], old[3]};
        CHECK(Update(arrangement, now));
        CHECK(Show(arrangement, now) == "[one.cci three.3dsx] two.cci four");
    }
    SECTION("one moved and renamed") {
        const Files now{{"/b/new.cci", ID}, old[1], old[2], old[3]};
        CHECK(Update(arrangement, now));
        CHECK(Show(arrangement, now) == "[new.cci three.3dsx] two.cci four");
    }
    SECTION("both renamed: nobody knows which is which") {
        const Files now{{"/b/1", ID}, {"/b/2", ID}, old[2], old[3]};
        CHECK(Update(arrangement, now));
        CHECK(Show(arrangement, now) == "[three.3dsx] four 1 2");
        Update(arrangement, old);
        CHECK(Show(arrangement, old) == "[one.cci three.3dsx] two.cci four");
    }
    SECTION("one missing, two new ones") {
        const Files now{{"/b/1", ID}, {"/b/2", ID}, old[1], old[2], old[3]};
        CHECK(Update(arrangement, now));
        CHECK(Show(arrangement, now) == "[three.3dsx] two.cci four 1 2");
    }
    SECTION("without an id, a file that moved is a new one") {
        const Files now{old[0], old[1], {"/b/three.3dsx", 0}, old[3]};
        CHECK(Update(arrangement, now));
        CHECK(Show(arrangement, now) == "[one.cci] two.cci four three.3dsx");
    }
}

TEST_CASE("Arrangement: files that were away for long do not get in the way",
          "[fusion][launcher]") {
    constexpr u64 ID = 0x0004000000030800;
    Arrangement arrangement;
    Files files{{"/a/one", ID}, {"/a/two", ID}, {"/a/other", 5}};
    Update(arrangement, files);
    const int folder = arrangement.MakeFolder("F", 0);
    arrangement.Move(Game(0), folder, 0);
    arrangement.Move(Game(1), folder, 1);
    // Both go, and nobody knows which one comes back
    files = {{"/a/other", 5}, {"/a/new", ID}};
    CHECK(Update(arrangement, files));
    CHECK(Show(arrangement, files) == "[] other new");
    // Once the player has put it into the folder, it stays there with any name
    arrangement.Move(Game(1), folder, 0);
    for (const std::string_view name : {"/a/newer", "/b/newest"}) {
        if (name == "/b/newest") {
            arrangement = Again(arrangement); // Also if it gets it while the program is closed
        }
        files[1].path = name;
        CHECK(Update(arrangement, files));
        CHECK(Show(arrangement, files) ==
              fmt::format("[{}] other", FileUtil::GetFilename(files[1].path)));
    }
    // The first ones still have their places
    files.push_back({"/a/two", ID});
    files.push_back({"/a/one", ID});
    CHECK_FALSE(Update(arrangement, files));
    CHECK(Show(arrangement, files) == "[one two newest] other");
}

TEST_CASE("Arrangement: a copy takes the place of a file that is deleted", "[fusion][launcher]") {
    constexpr u64 ID = 0x0004000000030800;
    Arrangement arrangement;
    const Files before{{"/c/a", ID}, {"/c/b", 5}, {"/c/x", 6}};
    Update(arrangement, before);
    arrangement.Move(Game(0), arrangement.MakeFolder("F", 2), 0);
    arrangement.SetOrder(arrangement.Grid());
    // Copied to another drive, and then deleted in the old place
    const Files both{{"/c/b", 5}, {"/c/x", 6}, {"/c/a", ID}, {"/d/a", ID}};
    CHECK(Update(arrangement, both));
    CHECK(Show(arrangement, both) == "b [a] x a");
    if (GENERATE(false, true)) {
        arrangement = Again(arrangement);
        Update(arrangement, both);
    }
    const Files after{{"/c/b", 5}, {"/c/x", 6}, {"/d/a", ID}};

    SECTION("it goes where the old one was") {
        CHECK(Update(arrangement, after));
        CHECK(Show(arrangement, after) == "b [a] x");
        CHECK(arrangement.MissingIn(arrangement.Folders().front()) == 0);
        CHECK_FALSE(Update(arrangement, after));
        CHECK(arrangement.Write().find("/c/a") == std::string::npos);
    }
    SECTION("not if the player has put it somewhere") {
        arrangement.Move(Game(3), Arrangement::GRID, 0);
        arrangement = Again(arrangement);
        CHECK_FALSE(Update(arrangement, after));
        CHECK(Show(arrangement, after) == "a b [] x");
    }
    SECTION("not while the list is still being read") {
        CHECK_FALSE(Update(arrangement, after, false));
        CHECK(Show(arrangement, after) == "b [] x a");
        CHECK_FALSE(Update(arrangement, both));
        CHECK(Show(arrangement, both) == "b [a] x a");
    }
    SECTION("not if its name is another one") {
        const Files other{{"/c/b", 5}, {"/c/x", 6}, {"/c/a", ID}, {"/d/hack", ID}};
        Update(arrangement, other);
        const Files left{{"/c/b", 5}, {"/c/x", 6}, {"/d/hack", ID}};
        CHECK_FALSE(Update(arrangement, left));
        CHECK(Show(arrangement, left) == "b [] x hack");
    }
}

TEST_CASE("Arrangement: the same path twice in the list", "[fusion][launcher]") {
    Arrangement arrangement;
    const Files files{{"/a", 1}, {"/a", 1}, {"/b", 2}, {"/a", 1}};
    Update(arrangement, files);
    CHECK(Show(arrangement, files) == "a b");
    arrangement.Move(Game(0), arrangement.MakeFolder("F", 0), 0);
    Update(arrangement, files);
    CHECK(Show(arrangement, files) == "[a] b");
    CHECK_FALSE(arrangement.Move(Game(1), Arrangement::GRID, 0));
}

TEST_CASE("Arrangement: strange files", "[fusion][launcher]") {
    using Result = Arrangement::ReadResult;
    Arrangement arrangement;
    for (const std::string_view text :
         {"", " ", "{", "null", "[]", "12", "{}", "{\"version\":1}", "{\"version\":0,\"grid\":[]}",
          "{\"version\":\"1\",\"grid\":[]}", "{\"version\":1.5,\"grid\":[]}",
          "{\"version\":1,\"grid\":{}}", "{\"version\":1,\"grid\":[]} x",
          "{\"version\":1,\"grid\":[{\"path\":\"\xFF\xFE\"}]}"}) {
        CAPTURE(text);
        CHECK(arrangement.Read(text) == Result::Damaged);
        CHECK(arrangement.Grid().empty());
        CHECK_FALSE(arrangement.WorthWriting());
    }
    CHECK(arrangement.Read(std::string(100'000, '[')) == Result::Damaged);
    CHECK(arrangement.Read(std::string("\0\0\0\0", 4)) == Result::Damaged);

    REQUIRE(arrangement.Read(R"({"version":1,"own_order":"yes","more":{"a":[1]},"grid":[
        1, null, "x", [], {}, {"path":3}, {"path":""}, {"folder":7,"games":[{"path":"/lost"}]},
        {"path":"/a","id":"zz"}, {"path":"/a","id":"5"}, {"path":"/b","id":"12345678901234567"},
        {"folder":"","games":3}, {"folder":"Two","games":[{"path":"/a"},{"path":"/c","id":"1f"},
            {"folder":"in it","games":[{"path":"/d"}]}, 5, {"path":"/c"}]},
        {"path":"/c"}, {"path":"/e","id":9, "size":4}]})") == Result::Good);
    CHECK_FALSE(arrangement.Ordered());
    const Files files{{"/a", 1}, {"/b", 2}, {"/c", 3}, {"/d", 4}, {"/e", 5}};
    Update(arrangement, files);
    CHECK(Show(arrangement, files) == "a b [] [c] e d");
}

TEST_CASE("Arrangement: a file of a later version", "[fusion][launcher]") {
    Arrangement arrangement;
    REQUIRE(arrangement.Read(R"({"version":2,"own_order":true,"grid":[{"path":"/b"},
        {"stack":"new thing"},{"folder":"F","color":"red","games":[{"path":"/a"}]}]})") ==
            Arrangement::ReadResult::Newer);
    const Files files{{"/a", 1}, {"/b", 2}};
    Update(arrangement, files);
    CHECK(Show(arrangement, files) == "b [a]");
    CHECK(arrangement.Read(R"({"version":3,"tiles":[]})") == Arrangement::ReadResult::Newer);
    CHECK(arrangement.Grid().empty());
}

TEST_CASE("Arrangement: loading and saving", "[fusion][launcher]") {
    const TemporaryFolder folder;
    const std::string path = folder.In("config/home_screen.json");
    CHECK_FALSE(LoadArrangement(path).arrangement.WorthWriting());
    CHECK_FALSE(FileUtil::Exists(path));

    Arrangement arrangement;
    const Files files{{"/g/Pok\u00E9mon \"x\" \\ \u30DD.cci", 0xFFFFFFFFFFFFFFFF}, {"/g/b", 2}};
    Update(arrangement, files);
    arrangement.Move(Game(0), arrangement.MakeFolder("\u30B2\u30FC\u30E0", 1), 0);
    REQUIRE(SaveArrangement(path, arrangement.Write()));
    CHECK_FALSE(FileUtil::Exists(path + ".new"));
    ArrangementFile loaded = LoadArrangement(path);
    CHECK_FALSE(loaded.keep);
    CHECK(loaded.arrangement.Write() == arrangement.Write());
    CHECK_FALSE(Update(loaded.arrangement, files));
    CHECK(loaded.arrangement.Name(loaded.arrangement.Folders().front()) == "\u30B2\u30FC\u30E0");

    // Damaged: kept, and the next one is a new start
    std::string text = arrangement.Write();
    text.resize(text.size() / 2);
    REQUIRE(FileUtil::WriteStringToFile(false, path, text) == text.size());
    loaded = LoadArrangement(path);
    CHECK_FALSE(loaded.arrangement.WorthWriting());
    CHECK_FALSE(FileUtil::Exists(path));
    std::string bad;
    FileUtil::ReadFileToString(false, path + ".bad", bad);
    CHECK(bad == text);
    REQUIRE(SaveArrangement(path, arrangement.Write()));
    REQUIRE(FileUtil::WriteStringToFile(false, path, "again") == 5);
    LoadArrangement(path); // One more takes the place of the first one
    FileUtil::ReadFileToString(false, path + ".bad", bad);
    CHECK(bad == "again");

    // A later version stays beside the new one
    const std::string_view newer = R"({"version":9,"grid":[]})";
    REQUIRE(FileUtil::WriteStringToFile(false, path, newer) == newer.size());
    CHECK(LoadArrangement(path).keep);
    CHECK(FileUtil::Exists(path));
    REQUIRE(SaveArrangement(path, arrangement.Write(), true));
    std::string old;
    FileUtil::ReadFileToString(false, path + ".old", old);
    CHECK(old == newer);
    CHECK(LoadArrangement(path).arrangement.WorthWriting());

    // Nowhere to write
    CHECK_FALSE(SaveArrangement(path + "/no/folder", "x"));
}

TEST_CASE("Arrangement: a file that is in the way stays whole", "[fusion][launcher]") {
    const TemporaryFolder folder;
    const std::string path = folder.In("home_screen.json");
    const auto contents = [](const std::string& of) {
        std::string text;
        FileUtil::ReadFileToString(false, of, text);
        return text;
    };

    SECTION("damaged, and the name with .bad is taken by a folder") {
        std::filesystem::create_directories(path + ".bad/x");
        REQUIRE(FileUtil::WriteStringToFile(false, path, "damaged") == 7);
        const ArrangementFile loaded = LoadArrangement(path, 1);
        CHECK(loaded.keep);
        CHECK_FALSE(loaded.unread);
        CHECK(contents(path) == "damaged");
        REQUIRE(SaveArrangement(path, "new", loaded.keep));
        CHECK(contents(path) == "new");
        CHECK(contents(path + ".old") == "damaged");
    }
    SECTION("nothing is written if it cannot be kept") {
        std::filesystem::create_directories(path + ".old/x");
        REQUIRE(FileUtil::WriteStringToFile(false, path, "before") == 6);
        CHECK_FALSE(SaveArrangement(path, "new", true));
        CHECK(contents(path) == "before");
        CHECK_FALSE(FileUtil::Exists(path + ".new"));
    }
#ifdef __linux__
    SECTION("something that cannot be read as a whole") {
        const std::filesystem::path shorter = "/sys/devices/system/cpu/online"; // Than it says
        if (!std::filesystem::exists(shorter)) {
            return;
        }
        std::filesystem::create_symlink(shorter, path);
        const ArrangementFile loaded = LoadArrangement(path, 2);
        CHECK(loaded.keep);
        CHECK(loaded.unread);
        CHECK_FALSE(loaded.arrangement.WorthWriting());
        CHECK(std::filesystem::is_symlink(path));
        REQUIRE(SaveArrangement(path, "new", loaded.keep));
        CHECK(contents(path) == "new");
        CHECK(std::filesystem::is_symlink(path + ".old"));
    }
#endif
}

TEST_CASE("Arrangement: nothing gets lost or doubled", "[fusion][launcher]") {
    std::mt19937 random{20261225};
    const auto number = [&random](int below) {
        return below <= 0 ? 0 : static_cast<int>(random() % static_cast<u32>(below));
    };
    // Some share an id, some also the name, and some have none
    Files all;
    for (int i = 0; i < 400; ++i) {
        const int same = i % 10 == 1 ? i - 1 : i;
        all.push_back(
            {fmt::format("/games/{}/{}.cci", i % 7, same),
             same % 11 == 0 ? 0 : 0x1000 + static_cast<u64>(same / (same % 5 == 0 ? 10 : 1))});
    }
    Arrangement arrangement;
    Files files = all;
    Update(arrangement, files);

    const auto check = [&](const Files& there) {
        std::map<int, int> count;
        for (const Entry& entry : arrangement.Grid()) {
            if (entry.folder == 0) {
                ++count[entry.game];
                CHECK(arrangement.FolderOf(entry.game) == Arrangement::GRID);
                continue;
            }
            for (const int game : arrangement.GamesIn(entry.folder)) {
                ++count[game];
                CHECK(arrangement.FolderOf(game) == entry.folder);
            }
        }
        REQUIRE(count.size() == there.size());
        REQUIRE(count.begin()->first == 0);
        REQUIRE(count.rbegin()->first == static_cast<int>(there.size()) - 1);
        REQUIRE(std::ranges::all_of(count, [](const auto& pair) { return pair.second == 1; }));
    };
    check(files);

    for (int step = 0; step < 6000; ++step) {
        const std::vector<Entry> grid = arrangement.Grid();
        const std::vector<int> folders = arrangement.Folders();
        const int folder =
            folders.empty() ? 0 : folders[static_cast<std::size_t>(number(std::ssize(folders)))];
        const int games = static_cast<int>(files.size());
        const int place = number(static_cast<int>(grid.size()) + 4) - 2;
        switch (number(10)) {
        case 0:
            if (folders.size() < 25) {
                arrangement.MakeFolder(fmt::format("Folder {}", step), place);
            }
            break;
        case 1:
            if (number(3) == 0) {
                arrangement.RemoveFolder(folder);
            }
            break;
        case 2:
        case 3:
            arrangement.Move(Game(number(games)), folder, number(12));
            break;
        case 4:
            arrangement.Move(Game(number(games)), Arrangement::GRID, place);
            break;
        case 5:
            arrangement.Move(Folder(folder), Arrangement::GRID, place);
            break;
        case 6: {
            std::vector<Entry> order = grid;
            std::ranges::shuffle(order, random);
            order.resize(static_cast<std::size_t>(number(static_cast<int>(order.size()))));
            arrangement.SetOrder(order);
            std::vector<int> inside = arrangement.GamesIn(folder);
            std::ranges::shuffle(inside, random);
            arrangement.SetOrder(folder, inside);
            break;
        }
        case 7:
            // Some go, some come back, some get another name
            files.clear();
            for (const File& file : all) {
                if (number(6) != 0) {
                    files.push_back(file);
                    if (number(20) == 0) {
                        files.back().path += "x";
                    }
                }
            }
            std::ranges::shuffle(files, random);
            Update(arrangement, files, number(3) != 0);
            break;
        case 8:
            if (number(4) == 0) {
                const std::string text = arrangement.Write();
                arrangement = Again(arrangement);
                CHECK(arrangement.Write() == text);
                Update(arrangement, files, number(2) != 0);
            }
            break;
        default:
            arrangement.Rename(folder, "Other");
            break;
        }
        check(files);
    }

    // No path is in the file twice
    Update(arrangement, all);
    check(all);
    const std::string text = arrangement.Write();
    std::set<std::string> paths;
    for (std::size_t at = 0; (at = text.find("\"path\": \"", at)) != std::string::npos;) {
        at += 9;
        CHECK(paths.insert(text.substr(at, text.find('"', at) - at)).second);
    }
    CHECK(paths.size() >= all.size());
}

TEST_CASE("Arrangement: moves keep the rest in its order", "[fusion][launcher]") {
    std::mt19937 random{7};
    Files files;
    for (int i = 0; i < 500; ++i) {
        files.push_back({fmt::format("/{}", i), static_cast<u64>(i)});
    }
    Arrangement arrangement;
    Update(arrangement, files);
    std::vector<int> expected = InOrder(files.size());
    for (int step = 0; step < 2000; ++step) {
        const int from = static_cast<int>(random() % 500), to = static_cast<int>(random() % 500);
        const int game = expected[static_cast<std::size_t>(from)];
        expected.erase(expected.begin() + from);
        expected.insert(expected.begin() + to, game);
        REQUIRE(arrangement.Move(Game(game), Arrangement::GRID, to));
    }
    const std::vector<Entry> grid = arrangement.Grid();
    REQUIRE(grid.size() == expected.size());
    for (std::size_t i = 0; i < grid.size(); ++i) {
        REQUIRE(grid[i] == Game(expected[i]));
    }
}
