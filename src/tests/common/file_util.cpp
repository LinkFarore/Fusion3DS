// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <random>
#include <string>
#include <thread>
#include <vector>
#ifdef __linux__
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>

#include "common/file_util.h"
#include "common/string_util.h"

namespace {

namespace fs = std::filesystem;

/// A folder of its own, as several tests may run at the same time
class OwnFolder {
public:
    OwnFolder() {
        fs::create_directories(path);
    }
    ~OwnFolder() {
        std::error_code error;
        fs::remove_all(path, error);
    }

    const fs::path path =
        fs::temp_directory_path() / fmt::format("fusion3ds_file_util_{}", std::random_device{}());
};

std::vector<u8> ReadAll(const std::string& path) {
    std::vector<u8> data(FileUtil::GetSize(path));
    FileUtil::IOFile file{path, "rb"};
    data.resize(file.ReadBytes(data.data(), data.size()));
    return data;
}

} // Anonymous namespace

TEST_CASE("Files in folders with a long path", "[common]") {
    const OwnFolder own;
    // Close to and far beyond the 260 letters that Windows takes without more ado. The slashes are
    // mixed, as those of the saves are.
    const std::size_t letters = GENERATE(225, 236, 245, 250, 400);
    CAPTURE(letters);
#ifdef _WIN32
    const std::string top = Common::UTF16ToUTF8(own.path.u16string()) + "\\/a";
#else
    const std::string top = own.path.string() + "//a";
#endif
    std::string folder = top;
    while (folder.size() < letters) {
        folder += '/' + std::string(std::min<std::size_t>(30, letters - folder.size()), 'x');
    }
    folder += '/';
    REQUIRE(FileUtil::CreateFullPath(folder));
    CHECK(FileUtil::IsDirectory(folder));

    const std::string file = folder + "Save_0.bin";
    CHECK_FALSE(FileUtil::Exists(file));
    REQUIRE(FileUtil::CreateEmptyFile(file));
    {
        FileUtil::IOFile out{file, "wb"};
        CHECK(out.WriteBytes("save", 4) == 4);
    }
    CHECK(FileUtil::Exists(file));
    CHECK_FALSE(FileUtil::IsDirectory(file));
    CHECK(FileUtil::GetSize(file) == 4);

    const std::string second = folder + "Second save with a longer name.bin";
    REQUIRE(FileUtil::Copy(file, second));
    REQUIRE(FileUtil::Delete(file));
    CHECK_FALSE(FileUtil::Exists(file));
    REQUIRE(FileUtil::Rename(second, file));
    CHECK(ReadAll(file) == std::vector<u8>{'s', 'a', 'v', 'e'});

    std::vector<std::string> names;
    CHECK(FileUtil::ForeachDirectoryEntry(
        nullptr, folder, [&names](u64*, const std::string&, const std::string& name) {
            names.push_back(name);
            return true;
        }));
    CHECK(names == std::vector<std::string>{"Save_0.bin"});

    CHECK(FileUtil::DeleteDirRecursively(top));
    CHECK_FALSE(FileUtil::Exists(top));
}

TEST_CASE("SplitFilename83 Sanity", "[common]") {
    std::string filename = "long_ass_file_name.cci";
    std::array<char, 9> short_name;
    std::array<char, 4> extension;

    FileUtil::SplitFilename83(filename, short_name, extension);

    filename = Common::ToUpper(filename);
    std::string expected_short_name = filename.substr(0, 6).append("~1");
    std::string expected_extension = filename.substr(filename.find('.') + 1, 3);

    REQUIRE(std::memcmp(short_name.data(), expected_short_name.data(), short_name.size()) == 0);
    REQUIRE(std::memcmp(extension.data(), expected_extension.data(), extension.size()) == 0);
}

TEST_CASE("A file is replaced as a whole or not at all", "[common]") {
    const OwnFolder folder;
    const std::string path = (folder.path / "state.cst").generic_string();
    const std::string beside = path + ".new";
    const std::vector<u8> old{1, 2, 3, 4};
    const std::vector<u8> front{5, 6, 7};
    const std::vector<u8> rest(3'000'000, 8); // Longer than what is compared at a time
    std::vector<u8> both = front;
    both.insert(both.end(), rest.begin(), rest.end());

    // Nothing was there
    CHECK(FileUtil::ReplaceWhole(path, {old}));
    CHECK(ReadAll(path) == old);
    CHECK_FALSE(fs::exists(beside));

    SECTION("The new one takes its place") {
        CHECK(FileUtil::ReplaceWhole(path, {front, {}, rest}));
        CHECK((ReadAll(path) == both)); // In brackets, so that Catch does not print it all
        CHECK_FALSE(fs::exists(beside));
    }
    SECTION("What an ended program has left does not matter") {
        FileUtil::IOFile{beside, "wb"}.WriteBytes(both.data(), both.size());
        CHECK(FileUtil::ReplaceWhole(path, {front}));
        CHECK(ReadAll(path) == front);
        CHECK_FALSE(fs::exists(beside));
    }
    SECTION("It cannot be opened") {
        fs::create_directory(beside);
        CHECK_FALSE(FileUtil::ReplaceWhole(path, {front, rest}));
        CHECK(ReadAll(path) == old);
    }
    SECTION("It cannot take the place") {
        fs::remove(path);
        fs::create_directories(fs::path{path} / "full");
        CHECK_FALSE(FileUtil::ReplaceWhole(path, {front, rest}));
        CHECK(fs::exists(fs::path{path} / "full"));
        CHECK_FALSE(fs::exists(beside));
    }
#ifdef __linux__
    SECTION("The drive is full") {
        // Everything can be written to this, but nothing arrives.
        fs::create_symlink("/dev/full", beside);
        CHECK_FALSE(FileUtil::ReplaceWhole(path, {front}));
        CHECK(ReadAll(path) == old);
        CHECK_FALSE(fs::is_symlink(beside));
        fs::create_symlink("/dev/full", beside);
        CHECK_FALSE(FileUtil::ReplaceWhole(path, {front, rest}));
        CHECK(ReadAll(path) == old);
        CHECK_FALSE(fs::is_symlink(beside));
    }
#endif
}

#ifdef __linux__
TEST_CASE("A program that is killed while it replaces a file leaves a whole one", "[common]") {
    const OwnFolder folder;
    const std::string path = (folder.path / "state.cst").generic_string();
    constexpr std::size_t Size = 8 * 1024 * 1024;
    REQUIRE(FileUtil::ReplaceWhole(path, {std::vector<u8>(Size, 0)}));

    std::mt19937 random{1};
    for (int turn = 0; turn < 30; ++turn) {
        INFO(turn);
        const pid_t child = fork();
        REQUIRE(child >= 0);
        if (child == 0) {
            std::vector<u8> data(Size);
            for (u8 value = 0;; ++value) {
                std::ranges::fill(data, value);
                static_cast<void>(FileUtil::ReplaceWhole(path, {data}));
            }
        }
        std::this_thread::sleep_for(std::chrono::microseconds{random() % 60'000});
        REQUIRE(kill(child, SIGKILL) == 0);
        int status = 0;
        REQUIRE(waitpid(child, &status, 0) == child);
        REQUIRE(WIFSIGNALED(status));

        const auto data = ReadAll(path);
        REQUIRE(data.size() == Size);
        const bool one_value = std::ranges::all_of(data, [&](u8 byte) { return byte == data[0]; });
        CHECK(one_value);
    }
}
#endif

#if defined(__APPLE__)

TEST_CASE("NormalizeNFDToNFC Sanity", "[common]") {
    const std::string decomposed = "i\xCC\x81";
    const std::string composed = "\xC3\xAD";

    REQUIRE(Common::NormalizeNFDToNFC(decomposed) == composed);
}
#endif