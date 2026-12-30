// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <filesystem>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "fusion/profile/game_profile.h"

using namespace Fusion::Profile;

namespace {

constexpr u64 Zelda = 0x00040000000EC300;

std::string With(std::string_view lines) {
    return fmt::format("Fusion3DS game profile\nformat = 1\ngame = 00040000000EC300\n{}", lines);
}

/// The text of a setting in a profile, or "-" if it is not in it
std::string In(const Found& found, std::string_view key) {
    const auto it = std::ranges::find_if(
        found.profile.values, [key](const Value& value) { return value.field->key == key; });
    return it == found.profile.values.end() ? "-" : it->text;
}

std::string After(std::string_view line) {
    const std::string_view key = line.substr(0, line.find(" ="));
    return In(Parse(With(line)), key);
}

} // Anonymous namespace

TEST_CASE("A game profile comes back as it was", "[fusion][profile]") {
    Profile profile{
        .game = Zelda,
        .title = "The Legend of Zelda: A Link Between Worlds",
        .name = "Steam Deck",
        .note = "Runs at full speed. Größe 2 ゼルダ",
        .made_with = "0.4.0",
        .values = CurrentValues(),
    };
    // All of them have a value that can be in a profile when nothing is set
    CHECK(profile.values.size() == Fields().size());

    const Found found = Parse(ToText(profile));
    CHECK(found.problem == Problem::None);
    CHECK(found.skipped == 0);
    CHECK(found.profile == profile);
}

TEST_CASE("Every setting of a game profile is known to the settings files", "[fusion][profile]") {
    for (const Value& value : CurrentValues()) {
        INFO(value.field->key);
        const std::string stored = value.field->to_stored(value.text);
        CHECK(!stored.empty());
        CHECK(value.field->from_stored(stored) == value.text);
        CHECK(FindField(value.field->key) == value.field);
        // Nothing gets through that is not checked
        for (const std::string_view wrong : {"", "-1000", "99999999999999999999", "on off", "nan",
                                             "../../a", "1e5", "\x01", "off\n", " "}) {
            INFO(wrong);
            const std::string made = value.field->to_stored(wrong);
            CHECK((made.empty() || !value.field->from_stored(made).empty()));
        }
    }
    CHECK(FindField("volume") == nullptr);
    CHECK(FindField("physical_device") == nullptr);
    CHECK(FindField("resolution_factor")->group == Group::Resolution);
}

TEST_CASE("Values in a game profile are checked", "[fusion][profile]") {
    CHECK(After("smooth_motion = on") == "on");
    CHECK(After("smooth_motion = 1") == "-");
    CHECK(After("layout_option = overlay") == "overlay");
    CHECK(After("layout_option = 6") == "-");
    CHECK(After("cpu_clock_percentage = 400") == "400");
    CHECK(After("cpu_clock_percentage = 401") == "-");
    CHECK(After("cpu_clock_percentage = 100 ") == "100");
    CHECK(After("cpu_clock_percentage = 1e2") == "-");
    CHECK(After("sun_height = -40") == "-40");
    CHECK(After("sun_height = -41") == "-");
    CHECK(After("large_screen_proportion = 2.25") == "2.25");
    CHECK(After("large_screen_proportion = 0.5") == "-");
    CHECK(After("large_screen_proportion = 2.2.5") == "-");
    CHECK(After("large_screen_proportion = .") == "-");
    CHECK(After("resolution_factor = 4x") == "4x");
    CHECK(After("resolution_factor = auto") == "auto");
    CHECK(After("resolution_factor = 0x") == "-");
    CHECK(After("resolution_factor = 19x") == "-");
    CHECK(After("screen_look = /etc/passwd") == "-");
    CHECK(After("screen_look = pattern=lcd <b>colors=3ds") == "pattern=lcd colors=3ds");
    CHECK(After("small_screen_place = usual") == "usual");
    CHECK(After("small_screen_place = beside=right size=2600 x") == "beside=right size=2600");
    CHECK(After("small_screen_place = nowhere") == "-");
    CHECK(After("screen_pieces = none") == "none");
    CHECK(After("screen_pieces = page=Map | lower=1:2:3:4 at=left x=5 new=6") ==
          "page=Map | lower=1:2:3:4 at=left x=5 y=0 size=10000");
    CHECK(After("screen_pieces = page=Map") == "-");
    CHECK(After("delay_game_render_thread_us = 65001") == "-");

    const Found found = Parse(With("smooth_motion = on\nvolume = 0\nsmooth_models = maybe\n"
                                   "smooth_motion = off\n"));
    CHECK(found.problem == Problem::None);
    CHECK(In(found, "smooth_motion") == "on");
    CHECK(found.profile.values.size() == 1);
    CHECK(found.skipped == 2);
}

TEST_CASE("Texts that are no game profile", "[fusion][profile]") {
    CHECK(Parse("").problem == Problem::NoProfile);
    CHECK(Parse("smooth_motion = on").problem == Problem::NoProfile);
    CHECK(Parse("Fusion3DS game profile").problem == Problem::NoProfile);
    CHECK(Parse("Fusion3DS game profile\ngame = 00040000000EC300\nsmooth_motion = on").problem ==
          Problem::NoProfile);
    CHECK(Parse("Fusion3DS game profile\nformat = 1\ngame = EC300\nsmooth_motion = on").problem ==
          Problem::NoProfile);
    CHECK(Parse("Fusion3DS game profile\nformat = 2\n").problem == Problem::Newer);
    CHECK(Parse(With("")).problem == Problem::Empty);
    CHECK(Parse(With("later_setting = on")).problem == Problem::Empty);
    CHECK(Parse(With(std::string(MaxFileSize, ' '))).problem == Problem::NoProfile);
    // Cut off anywhere, it is still read without harm
    const std::string whole = With("name = Größe ゼルダ\nsmooth_motion = on\nsun_height = -12\n");
    for (std::size_t length = 0; length < whole.size(); ++length) {
        Parse(std::string_view{whole}.substr(0, length));
    }
}

TEST_CASE("A game profile out of a message", "[fusion][profile]") {
    const Found found =
        Parse("Try this one!\r\n```\r\n> Fusion3DS game profile\r\n> format = 1\r\n"
              ">  game = 00040000000EC300\r\n>\r\n> smooth_motion=on\r\n```\r\nBye");
    CHECK(found.problem == Problem::None);
    CHECK(found.skipped == 0);
    CHECK(In(found, "smooth_motion") == "on");
}

TEST_CASE("Names in a game profile are safe to show", "[fusion][profile]") {
    CHECK(Parse(With("name = a\x01\tb   c\nsmooth_motion = on")).profile.name == "a b c");
    CHECK(Parse(With("name = a\xE2\x80\xAE"
                     "b\xFF\xC3"))
              .profile.name == "ab");
    const std::string long_name = Parse(With("name = " + std::string(500, 'x'))).profile.name;
    CHECK(long_name.size() == MaxNameLength);

    // A line break in a note must not become a setting
    const Profile profile{.game = Zelda,
                          .note = "one\nsmooth_motion = on",
                          .values = {{FindField("sun_height"), "3"}}};
    const Found found = Parse(ToText(profile));
    CHECK(found.profile.note == "one smooth_motion = on");
    CHECK(In(found, "smooth_motion") == "-");

    CHECK(FileNameFor({.game = Zelda, .title = "Zelda: A/B?", .name = "1 < 2"}) ==
          "Zelda - AB - 1  2.fusionprofile");
    CHECK(FileNameFor({.game = Zelda, .title = "../.."}) == "Profile.fusionprofile");
    CHECK(FileNameFor({.game = Zelda}) == "00040000000EC300.fusionprofile");
}

TEST_CASE("A game profile fits its game in every region", "[fusion][profile]") {
    const Profile profile{.game = Zelda, .title = "Mario Kart 7"};
    CHECK(FitOf(profile, Zelda, "anything") == Fit::Same);
    CHECK(FitOf(profile, Zelda + 1, "MARIO KART\n7") == Fit::OtherRegion);
    CHECK(FitOf(profile, Zelda + 1, "Mario Kart 8") == Fit::OtherGame);
    CHECK(FitOf({.game = Zelda}, Zelda + 1, "") == Fit::OtherGame);
}

TEST_CASE("Setting a value of a game profile leaves the one for all games", "[fusion][profile]") {
    auto& setting = Settings::values.sun_height;
    SCOPE_EXIT({
        setting.SetGlobal(true);
        setting.SetValue(setting.GetDefault());
    });
    setting.SetGlobal(true);
    setting.SetValue(5);
    const Field* field = FindField("sun_height");
    field->set("wrong");
    CHECK(setting.UsingGlobal());
    field->set("-12");
    CHECK(!setting.UsingGlobal());
    CHECK(field->get() == "-12");
    CHECK(setting.GetValue(true) == 5);
}

TEST_CASE("The settings before a game profile come back", "[fusion][profile]") {
    const std::string before = FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir);
    const auto folder = std::filesystem::temp_directory_path() / "fusion3ds-profile-test";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    FileUtil::UpdateUserPath(FileUtil::UserPath::ConfigDir, folder.string() + "/");
    SCOPE_EXIT({
        FileUtil::UpdateUserPath(FileUtil::UserPath::ConfigDir, before);
        std::filesystem::remove_all(folder);
    });
    // Never in the folder of whoever runs the tests
    REQUIRE(FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir) != before);
    const std::string name = "00040000000EC300";
    const std::string file =
        FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir) + "custom/" + name + ".ini";
    const auto write = [&](std::string_view text) {
        REQUIRE(FileUtil::CreateFullPath(file));
        REQUIRE(FileUtil::WriteStringToFile(false, file, text) == text.size());
    };

    CHECK(!HasOldSettings(name));
    CHECK(!BringBackOldSettings(name));

    // The game had none
    REQUIRE(KeepOldSettings(name));
    write("[Renderer]\nnew=1\n");
    CHECK(HasOldSettings(name));
    CHECK(BringBackOldSettings(name));
    CHECK(!FileUtil::Exists(file));
    CHECK(!HasOldSettings(name));

    write("[Renderer]\nold=1\n");
    REQUIRE(KeepOldSettings(name));
    write("[Renderer]\nnew=1\n");
    CHECK(BringBackOldSettings(name));
    std::string text;
    FileUtil::ReadFileToString(false, file, text);
    CHECK(text == "[Renderer]\nold=1\n");
}
