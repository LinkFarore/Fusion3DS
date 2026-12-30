// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/file_util.h"
#include "core/frontend/applets/mii_selector.h"
#include "fusion/mii/choices.h"
#include "fusion/mii/parts.h"
#include "fusion/mii/picture.h"

using namespace Fusion::Miis;

namespace {

/// Lists of parts, how many there must be, and the first one that must show something. Our heads
/// need no foreheads, and only a few hairstyles have something that is not hair.
struct Expected {
    PartList list;
    u32 count;
    u32 first;
};
constexpr Expected Models[]{
    {PartList::Beard, 4, 1},        {PartList::HairExtra, 264, 264}, {PartList::Head, 12, 0},
    {PartList::Forehead, 264, 264}, {PartList::Glasses, 1, 0},       {PartList::Hair, 264, 0},
    {PartList::Face, 12, 0},        {PartList::NoseLine, 18, 0},     {PartList::Nose, 18, 0},
};
constexpr Expected Pictures[]{
    {PartList::HairExtraPicture, 132, 0},
    {PartList::Eye, 62, 0},
    {PartList::Brow, 24, 0},
    {PartList::Stubble, 3, 1},
    {PartList::Wrinkle, 12, 1},
    {PartList::Makeup, 12, 1},
    {PartList::GlassesPicture, 9, 1},
    {PartList::Mole, 2, 1},
    {PartList::Mouth, 37, 0},
    {PartList::Mustache, 6, 1},
    {PartList::NoseLinePicture, 18, 0},
};

/// Whatever is in the file, a model must be safe to draw.
bool IsSafe(const Model& model) {
    return model.normals.size() == model.points.size() &&
           (model.coords.empty() || model.coords.size() == model.points.size()) &&
           model.indices.size() % 3 == 0 && std::ranges::all_of(model.indices, [&](u16 index) {
               return index < model.points.size();
           });
}

bool IsSafe(const Picture& picture) {
    return picture.pixels.size() == static_cast<std::size_t>(picture.width) * picture.height;
}

/// What stands for "none" is a triangle without a size, or a clear picture.
bool ShowsSomething(const Model& model) {
    for (std::size_t i = 0; i + 2 < model.indices.size(); i += 3) {
        const auto& a = model.points[model.indices[i]];
        const auto& b = model.points[model.indices[i + 1]];
        const auto& c = model.points[model.indices[i + 2]];
        if (Common::Cross(b - a, c - a).Length() > 1e-6f) {
            return true;
        }
    }
    return false;
}

bool ShowsSomething(const Picture& picture) {
    return std::ranges::any_of(picture.pixels, [](const auto& pixel) { return pixel.w > 0.0f; });
}

/// An ordinary face
Mii::MiiData SomeMii() {
    Mii::MiiData mii{};
    mii.hair_style = 33;
    mii.eye_details.type.Assign(2);
    mii.eye_details.scale.Assign(4);
    mii.eye_details.aspect.Assign(3);
    mii.eye_details.rotate.Assign(4);
    mii.eye_details.x.Assign(2);
    mii.eye_details.y.Assign(12);
    mii.eyebrow_details.style.Assign(6);
    mii.eyebrow_details.scale.Assign(4);
    mii.eyebrow_details.aspect.Assign(3);
    mii.eyebrow_details.rotate.Assign(6);
    mii.eyebrow_details.x.Assign(2);
    mii.eyebrow_details.y.Assign(10);
    mii.nose_details.type.Assign(1);
    mii.nose_details.scale.Assign(4);
    mii.nose_details.y.Assign(9);
    mii.mouth_details.type.Assign(23);
    mii.mouth_details.scale.Assign(4);
    mii.mouth_details.aspect.Assign(3);
    mii.mustache_details.mouth_y.Assign(13);
    mii.beard_details.scale.Assign(4);
    mii.beard_details.y.Assign(10);
    mii.glasses_details.scale.Assign(4);
    mii.glasses_details.y.Assign(10);
    mii.mole_details.scale.Assign(4);
    mii.mole_details.x.Assign(2);
    mii.mole_details.y.Assign(20);
    return mii;
}

Mii::MiiData RandomMii(std::mt19937& random) {
    std::array<u8, sizeof(Mii::MiiData)> bytes;
    std::ranges::generate(bytes, [&] { return static_cast<u8>(random()); });
    Mii::MiiData mii;
    std::memcpy(&mii, bytes.data(), sizeof(mii));
    return mii;
}

} // namespace

TEST_CASE("Our own Mii parts are complete", "[fusion][mii]") {
    const auto parts = OwnParts();
    REQUIRE(parts);
    // The size of the console's own file, with 0x90 bytes of folders. Games set aside room for it:
    // with 2.6 MB there were no heads in Mario Kart 7
    CHECK(parts->ToRomFS().size() <= 1083400 + 0x90);
    for (const auto& [list, count, first] : Models) {
        INFO("Models " << static_cast<u32>(list));
        REQUIRE(parts->Count(list) == count);
        for (u32 i = 0; i < count; i++) {
            INFO("Number " << i);
            const Model model = parts->GetModel(list, i);
            CHECK(IsSafe(model));
            // Games have room for this many
            CHECK(model.points.size() <= 256);
            // Hairstyle 30 is a bald head
            const bool is_none = i < first || (list == PartList::Hair && i / 2 == 30);
            CHECK((is_none || ShowsSomething(model)));
        }
        CHECK(parts->GetModel(list, count).IsEmpty());
    }
    for (const auto& [list, count, first] : Pictures) {
        INFO("Pictures " << static_cast<u32>(list));
        REQUIRE(parts->Count(list) == count);
        for (u32 i = 0; i < count; i++) {
            INFO("Number " << i);
            const Picture picture = parts->GetPicture(list, i);
            CHECK(IsSafe(picture));
            // Brow 23 is a face without brows
            const bool is_none = i < first || (list == PartList::Brow && i == 23);
            CHECK((is_none || ShowsSomething(picture)));
        }
        CHECK(parts->GetPicture(list, count).IsEmpty());
    }
    // Hats and hair ties
    u32 extras = 0;
    for (u32 i = 0; i < 264; i++) {
        extras += ShowsSomething(parts->GetModel(PartList::HairExtra, i)) ? 1 : 0;
    }
    CHECK(extras == 12);
}

TEST_CASE("Damaged Mii parts are safe to read", "[fusion][mii]") {
    const std::vector<u8> romfs = OwnParts()->ToRomFS();
    REQUIRE(Parts::ReadRomFS(romfs));
    std::mt19937 random{20};
    const auto read_all = [](const std::vector<u8>& file) {
        const auto parts = Parts::ReadRomFS(file);
        if (!parts) {
            return true;
        }
        bool is_safe = true;
        for (const auto& entry : Models) {
            for (u32 i = 0; i < parts->Count(entry.list); i += 7) {
                is_safe &= IsSafe(parts->GetModel(entry.list, i));
            }
        }
        for (const auto& entry : Pictures) {
            for (u32 i = 0; i < parts->Count(entry.list); i += 7) {
                is_safe &= IsSafe(parts->GetPicture(entry.list, i));
            }
        }
        return is_safe;
    };
    CHECK(read_all({}));
    for (int i = 0; i < 12; i++) {
        std::vector<u8> cut{romfs.begin(), romfs.begin() + random() % romfs.size()};
        CHECK(read_all(cut));
        std::vector<u8> changed = romfs;
        for (int change = 0; change < 40; change++) {
            // Most of them in the tables at the beginning
            changed[random() % (change % 2 == 0 ? 0x400 : changed.size())] =
                static_cast<u8>(random());
        }
        CHECK(read_all(changed));
    }
}

TEST_CASE("Any Mii can be drawn", "[fusion][mii]") {
    const auto parts = OwnParts();
    REQUIRE(parts);
    const auto check = [&](const Mii::MiiData& mii, const Parts& from) {
        const auto drawn = DrawMii(from, mii, {.width = 48, .height = 40, .turn = 0.4f});
        CHECK(drawn.width == 48);
        CHECK(drawn.height == 40);
        REQUIRE(drawn.pixels.size() == 48 * 40 * 4);
        return drawn;
    };
    Mii::MiiData mii{};
    const auto drawn = check(mii, *parts);
    CHECK(drawn.pixels[3] == 0); // Nothing in the corner
    const std::span middle{drawn.pixels.data() + (20 * 48 + 24) * 4, 4};
    CHECK(middle[3] == 255); // and a face in the middle, not the inside of the hair
    CHECK(middle[0] > 200);
    CHECK(middle[0] > middle[2] + 40);
    std::memset(&mii, 0xFF, sizeof(mii));
    check(mii, *parts);
    std::mt19937 random{3};
    for (int i = 0; i < 60; i++) {
        check(RandomMii(random), *parts);
    }
    check(mii, Parts{});
}

TEST_CASE("Each choice changes the picture of a Mii", "[fusion][mii]") {
    const auto parts = OwnParts();
    REQUIRE(parts);
    const auto draw = [&](const Mii::MiiData& mii) {
        return DrawMii(*parts, mii, {.width = 96, .height = 96, .turn = 0.3f}).pixels;
    };
    const auto usual = draw(SomeMii());
    const auto differs = [&](const char* what, auto&& change) {
        INFO(what);
        Mii::MiiData mii = SomeMii();
        change(mii);
        const auto drawn = draw(mii);
        int pixels = 0;
        for (std::size_t i = 0; i < usual.size(); i += 4) {
            pixels += !std::equal(&usual[i], &usual[i] + 4, &drawn[i]) ? 1 : 0;
        }
        CHECK(pixels > 5);
    };
    differs("Head", [](auto& mii) { mii.face_style.type.Assign(3); });
    differs("Skin", [](auto& mii) { mii.face_style.skin_color.Assign(4); });
    differs("Wrinkles", [](auto& mii) { mii.face_details.wrinkles.Assign(5); });
    differs("Makeup", [](auto& mii) { mii.face_details.makeup.Assign(5); });
    differs("Hair", [](auto& mii) { mii.hair_style = 40; });
    differs("Hair, flipped", [](auto& mii) { mii.hair_details.flip.Assign(1); });
    differs("Eyes", [](auto& mii) { mii.eye_details.type.Assign(8); });
    differs("Brows", [](auto& mii) { mii.eyebrow_details.style.Assign(0); });
    differs("Nose", [](auto& mii) { mii.nose_details.type.Assign(11); });
    differs("Mouth", [](auto& mii) { mii.mouth_details.type.Assign(9); });
    differs("Moustache", [](auto& mii) { mii.mustache_details.mustache_type.Assign(1); });
    differs("Beard", [](auto& mii) { mii.beard_details.type.Assign(2); });
    differs("Stubble", [](auto& mii) { mii.beard_details.type.Assign(4); });
    differs("Glasses", [](auto& mii) { mii.glasses_details.type.Assign(1); });
    differs("Mole", [](auto& mii) { mii.mole_details.type.Assign(1); });
    differs("Shirt", [](auto& mii) { mii.mii_details.favorite_color.Assign(5); });
}

TEST_CASE("The picture of a Mii holds all of its hair", "[fusion][mii]") {
    const auto parts = OwnParts();
    REQUIRE(parts);
    constexpr u32 Size = 80;
    for (u32 hair = 0; hair < 132; hair++) {
        for (const u32 head : {0u, 3u, 11u}) {
            INFO("Hair " << hair << " on head " << head);
            Mii::MiiData mii = SomeMii();
            mii.hair_style = static_cast<u8>(hair);
            mii.face_style.type.Assign(head);
            const auto drawn = DrawMii(*parts, mii, {.width = Size, .height = Size});
            u32 cut = 0;
            for (u32 i = 0; i < Size; i++) {
                cut += drawn.pixels[i * 4 + 3];                           // Above
                cut += i < Size / 2 ? drawn.pixels[i * Size * 4 + 3] : 0; // Left of the hair
            }
            CHECK(cut == 0);
        }
    }
}

TEST_CASE("The player can bring the Mii parts of a console", "[fusion][mii]") {
    namespace fs = std::filesystem;
    const fs::path folder =
        fs::temp_directory_path() / ("fusion3ds-mii-" + std::to_string(std::random_device{}()));
    using FileUtil::UserPath;
    struct Restore {
        ~Restore() {
            FileUtil::UpdateUserPath(UserPath::SysDataDir, sysdata);
            FileUtil::UpdateUserPath(UserPath::NANDDir, nand);
            std::error_code error;
            fs::remove_all(folder, error);
        }
        fs::path folder;
        std::string sysdata = FileUtil::GetUserPath(UserPath::SysDataDir);
        std::string nand = FileUtil::GetUserPath(UserPath::NANDDir);
    } restore{.folder = folder};
    for (const char* name : {"sysdata", "nand"}) {
        fs::create_directories(folder / name);
    }
    FileUtil::UpdateUserPath(UserPath::SysDataDir, (folder / "sysdata").generic_string());
    FileUtil::UpdateUserPath(UserPath::NANDDir, (folder / "nand").generic_string());
    REQUIRE(FileUtil::GetUserPath(UserPath::SysDataDir).starts_with(folder.generic_string()));
    const auto write = [&](const char* name, std::span<const u8> bytes) {
        const fs::path path = folder / name;
        std::ofstream{path, std::ios::binary}.write(reinterpret_cast<const char*>(bytes.data()),
                                                    static_cast<std::streamsize>(bytes.size()));
        return path.string();
    };
    const auto own = OwnParts();
    REQUIRE(own);
    // Ours, with a difference far from the tables at the beginning
    std::vector<u8> bytes{own->File().begin(), own->File().end()};
    bytes.back() ^= 0xFF;

    CHECK(SourceInUse() == Source::Own);
    CHECK(ImportParts((folder / "missing").string()) == Import::WrongFile);
    CHECK(ImportParts(write("cut.dat", std::span{bytes}.first(1000))) == Import::WrongFile);
    // Only the last parts are missing
    CHECK(ImportParts(write("cut.dat", std::span{bytes}.first(bytes.size() - 1000))) ==
          Import::WrongFile);
    CHECK(ImportParts(write("other.app", std::vector<u8>(5000, 7))) == Import::WrongFile);
    CHECK(SourceInUse() == Source::Own);
    CHECK(std::ranges::equal(PartsInUse()->File(), own->File()));

    // Twice, because the second one replaces a file
    CHECK(ImportParts(write("CFL_Res.dat", own->File())) == Import::Done);
    CHECK(ImportParts(write("CFL_Res.dat", bytes)) == Import::Done);
    CHECK_FALSE(fs::exists(folder / "sysdata" / "CFL_Res.dat.new"));
    CHECK(SourceInUse() == Source::PlayersFile);
    CHECK(std::ranges::equal(PartsInUse()->File(), bytes));
    // A wrong file changes nothing
    CHECK(ImportParts((folder / "cut.dat").string()) == Import::WrongFile);
    CHECK(std::ranges::equal(PartsInUse()->File(), bytes));
    // A file that cannot be saved is not called a wrong one
    fs::create_directories(folder / "sysdata" / "CFL_Res.dat.new" / "in the way");
    CHECK(ImportParts((folder / "CFL_Res.dat").string()) == Import::NotSaved);
    CHECK(std::ranges::equal(PartsInUse()->File(), bytes));

    CHECK(SetPlayersPartsAside());
    CHECK(SourceInUse() == Source::Own);
    CHECK(fs::exists(folder / "sysdata" / "CFL_Res.dat.unused"));
    CHECK(SetPlayersPartsAside());
}

TEST_CASE("Which Miis a game lets the player choose", "[fusion][mii]") {
    const auto named = [](u32 slot, std::u16string_view name) {
        Frontend::StoredMii stored{.slot = slot, .mii = {}};
        std::ranges::copy(name, stored.mii.mii_name.begin());
        return stored;
    };
    const std::vector stored{named(0, u"Ada"), named(3, u"Bruno"), named(99, u"0123456789")};
    Frontend::MiiSelectorConfig config{};

    auto choices = ChoicesFor(config, {});
    REQUIRE(choices.list.size() == 1);
    CHECK(choices.first == 0);
    CHECK(choices.list[0].is_standard);

    // No list of allowed ones: all are
    choices = ChoicesFor(config, stored);
    REQUIRE(choices.list.size() == 4);
    CHECK(choices.first == 0);
    CHECK(choices.list[0].name == "Ada");
    CHECK(choices.list[2].name == "0123456789");
    CHECK(choices.list[3].is_standard);
    CHECK(std::ranges::all_of(choices.list, &Choice::is_allowed));

    // The number is the place in the console's list, not in ours
    config.initially_selected_mii_index = 3;
    CHECK(ChoicesFor(config, stored).first == 1);
    config.initially_selected_mii_index = 2;
    CHECK(ChoicesFor(config, stored).first == 0);
    config.initially_selected_mii_index = 0xFFFFFFFF;
    CHECK(ChoicesFor(config, stored).first == 0);

    config.allowed_miis[3] = true;
    config.initially_selected_mii_index = 0;
    choices = ChoicesFor(config, stored);
    CHECK(choices.first == 1);
    CHECK_FALSE(choices.list[0].is_allowed);
    CHECK(choices.list[1].is_allowed);
    CHECK_FALSE(choices.list[2].is_allowed);
    CHECK(choices.list[3].is_allowed);

    // All but those that the player has: only the Standard Mii is left
    config.allowed_miis.fill(true);
    config.allowed_miis[0] = config.allowed_miis[3] = config.allowed_miis[99] = false;
    choices = ChoicesFor(config, stored);
    CHECK(choices.first == 3);
    CHECK(std::ranges::count(choices.list, true, &Choice::is_allowed) == 1);
}
