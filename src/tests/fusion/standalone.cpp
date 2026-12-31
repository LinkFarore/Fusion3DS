// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <filesystem>
#include <fstream>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "fusion/standalone/standalone.h"

namespace fs = std::filesystem;
using namespace Fusion::Standalone;

namespace {

struct Folder {
    Folder() {
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~Folder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    void Put(const std::string& text) const {
        std::ofstream(path / FILE_NAME, std::ios::binary) << text;
    }

    const fs::path path = fs::temp_directory_path() / "fusion3ds-standalone-test";
};

} // namespace

TEST_CASE("A folder without a description starts the normal program", "[fusion][standalone]") {
    const Folder folder;
    REQUIRE_FALSE(Read(folder.path));

    for (const char* const text :
         {"", "{", "[]", "7", "{}", R"({"title_id": 7})", R"({"title_id": "0000000000000000"})",
          R"({"title_id": "00040000000EC30"})", R"({"title_id": "00040000000EC30g"})",
          R"({"title_id": "-0040000000EC300"})"}) {
        INFO(text);
        folder.Put(text);
        REQUIRE_FALSE(Read(folder.path));
    }
}

TEST_CASE("The description of a game comes back as it was written", "[fusion][standalone]") {
    const Folder folder;
    const Game game{.title_id = 0x000400000000ABCD, .name = "Pokémon \"X\"\nü", .file = "game.cci"};
    REQUIRE(Write(folder.path, game));
    REQUIRE(Read(folder.path) == game);

    const Game other{.title_id = 0x0004000000001234};
    REQUIRE(Write(folder.path, other));
    REQUIRE(Read(folder.path) == other);
    // Nothing else stays behind
    REQUIRE(std::distance(fs::directory_iterator(folder.path), fs::directory_iterator()) == 1);

    REQUIRE_FALSE(Write(folder.path / "missing", game));
}

TEST_CASE("The game is still found when its folder was moved", "[fusion][standalone]") {
    const fs::path here = fs::temp_directory_path() / "a game";
    const fs::path there = fs::temp_directory_path() / "moved";

    Game game;
    REQUIRE(FileOf(here, game).empty());

    game.file = PlaceOf(here, here / "files" / fs::path(u8"spiel ü.cci"));
    REQUIRE(FileOf(there, game) == there / "files" / fs::path(u8"spiel ü.cci"));

    // A file outside of the folder keeps its place, also beside a folder with a similar name
    const fs::path outside = fs::temp_directory_path() / "a game 2" / "game.cci";
    game.file = PlaceOf(here, outside);
    REQUIRE(FileOf(there, game) == outside);
}
