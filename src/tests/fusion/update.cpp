// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>
#ifdef _WIN32
#include <process.h>
#include <share.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <boost/crc.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cryptopp/filters.h>
#include <cryptopp/zdeflate.h>
#include <fmt/format.h>
#include <json.hpp>

#include "common/common_types.h"
#include "fusion/import/import_files.h"
#include "fusion/update/parts.h"
#include "fusion/update/replace.h"
#include "fusion/update/zip.h"

namespace fs = std::filesystem;
using namespace Fusion::Update;
using namespace std::chrono_literals;

namespace {

std::string Read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

void Write(const fs::path& path, std::string_view text) {
    std::error_code error;
    REQUIRE(Fusion::Import::MakeFolders(path.parent_path(), error));
    std::ofstream(path, std::ios::binary) << text;
}

std::string FromEnvironment(const char* name) {
#ifdef _WIN32
    wchar_t* value = nullptr;
    std::size_t length = 0;
    _wdupenv_s(&value, &length, fs::path{name}.c_str());
    const std::string text = value ? Fusion::Import::ToText(value) : "";
    std::free(value);
    return text;
#else
    const char* const value = std::getenv(name);
    return value ? value : "";
#endif
}

/// A folder that is gone at the end
struct Temporary {
    Temporary() {
        static int count = 0;
        path = fs::canonical(fs::temp_directory_path()) /
               fmt::format("fusion3ds-update-{}-{}",
                           std::chrono::steady_clock::now().time_since_epoch().count(), ++count);
        path = Fusion::Import::Root(path);
        fs::create_directory(path);
    }
    ~Temporary() {
        std::error_code error;
        fs::remove_all(path, error);
    }
    fs::path path;
};

/// All files of a program and what is in them, without the work folder
using Files = std::map<std::string, std::string>;
Files TakePicture(const fs::path& folder) {
    Files files;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        const fs::path inside{entry.path().native().substr(folder.native().size() + 1)};
        std::string name = inside.generic_string();
        if (!entry.is_directory() && !name.starts_with("update.tmp/")) {
            files[name] = Read(entry.path());
        }
    }
    return files;
}

// Zip files as tools/packaging/package-windows.py makes them

struct ZipFile {
    std::string name;
    std::string data;
    bool is_deflated = true;
    u16 flags = 0;
    u16 method = 8;
    u32 type = 0100644;          ///< As Unix knows it
    std::string local_name = {}; ///< If it is another one than in the list
};

std::string Number(u64 value, int bytes) {
    std::string text;
    for (int i = 0; i < bytes; ++i) {
        text += static_cast<char>(value >> (8 * i));
    }
    return text;
}

std::string Deflate(const std::string& data) {
    std::string packed;
    CryptoPP::StringSource(data, true, new CryptoPP::Deflator(new CryptoPP::StringSink(packed)));
    return packed;
}

std::string MakeZip(const std::vector<ZipFile>& files) {
    std::string zip;
    std::string list;
    for (const ZipFile& file : files) {
        boost::crc_32_type crc;
        crc.process_bytes(file.data.data(), file.data.size());
        const std::string packed = file.is_deflated ? Deflate(file.data) : file.data;
        const std::string& local_name = file.local_name.empty() ? file.name : file.local_name;
        const auto start = [&](std::size_t name_size) {
            return Number(20, 2) + Number(file.flags, 2) +
                   Number(file.is_deflated ? file.method : 0, 2) + Number(0, 4) +
                   Number(crc.checksum(), 4) + Number(packed.size(), 4) +
                   Number(file.data.size(), 4) + Number(name_size, 2) + Number(0, 2);
        };
        list += "PK\1\2" + Number(20, 2) + start(file.name.size()) + Number(0, 2) + Number(0, 2) +
                Number(0, 2) + Number(u64{file.type} << 16, 4) + Number(zip.size(), 4) + file.name;
        zip += "PK\3\4" + start(local_name.size()) + local_name + packed;
    }
    return zip + list + "PK\5\6" + Number(0, 4) + Number(files.size(), 2) +
           Number(files.size(), 2) + Number(list.size(), 4) + Number(zip.size(), 4) + Number(0, 2);
}

/// Whether a package of these can be unpacked. Everything has to be as it was then.
bool CanUnpack(const std::string& data, const Files& expected) {
    const Temporary folder;
    Write(folder.path / "package", data);
    const auto zip = Zip::Open(folder.path / "package");
    const bool is_good = zip && zip->Unpack(folder.path / "new") == Problem::None;
    if (is_good) {
        CHECK(TakePicture(folder.path / "new") == expected);
    }
    // Nothing beside it, whatever it was
    for (const auto& entry : fs::directory_iterator(folder.path)) {
        const std::string name = entry.path().filename().string();
        CHECK((name == "package" || name == "new"));
    }
    return is_good;
}

bool CanUnpack(const std::vector<ZipFile>& files) {
    Files expected;
    for (const ZipFile& file : files) {
        if (!file.name.ends_with('/')) {
            expected[file.name.substr(file.name.find('/') + 1)] = file.data;
        }
    }
    return CanUnpack(MakeZip(files), expected);
}

std::string Noise(std::size_t size) {
    std::string text(size, '\0');
    u32 state = 1;
    for (char& letter : text) {
        state = state * 1103515245 + 12345;
        letter = static_cast<char>(state >> 16);
    }
    return text;
}

/// A file that begins like a program for Windows
std::string WindowsFile(const std::string& text, std::string_view machine = "\x64\x86") {
    std::string file(0x80, '\0');
    file.replace(0, 2, "MZ");
    file[0x3C] = 0x40;
    file.replace(0x40, 2, "PE");
    file.replace(0x44, 2, machine);
    return file + text;
}

/// A file that begins like an AppImage
std::string LinuxFile(const std::string& text) {
    std::string file(64, '\0');
    file.replace(0, 6,
                 "\x7F"
                 "ELF\2\1");
    file.replace(8, 3, "AI\2");
    file[18] = 62;
    return file + text;
}

/// A program on Windows as it could be on somebody's computer
Files OldProgram() {
    return {
        {"fusion3ds.exe", WindowsFile("old")},
        {"Qt6Core.dll", "old core"},
        {"Qt6Svg.dll", "the same"},
        {"README.txt", "old readme"},
        {"qt.conf", "conf"},
        {"plugins/platforms/qwindows.dll", "old windows"},
        {"plugins/styles/old.dll", "old style"},
        {"recompiler/3dsrecomp.exe", "old recompiler"},
        {"recompiler/compiler/bin/clang.exe", Noise(100000)},
        {"recompiler/compiler/lib/old.lib", "old library"},
        {"licences/third-party.md", "old licences"},
        {"licences/gone/LICENSE", "old licence"},
        {"user/config/qt-config.ini", "[UI]"},
        {"user/sdmc/save.bin", Noise(5000)},
        {"my own.txt", "a note"},
        {"old_tool.dll", "stays"},
    };
}

Files NewProgram() {
    return {
        {"fusion3ds.exe", WindowsFile("new")},
        {"Qt6Core.dll", "new core"},
        {"Qt6New.dll", "new library"},
        {"Qt6Svg.dll", "the same"},
        {"README.txt", "new readme"},
        {"qt.conf", "conf"},
        {"plugins/platforms/qwindows.dll", "new windows"},
        {"plugins/tls/new.dll", "new"},
        {"recompiler/3dsrecomp.exe", "new recompiler"},
        {"recompiler/compiler/bin/clang.exe", Noise(100001)},
        {"licences/third-party.md", "new licences"},
        {"licences/new/LICENSE", ""},
    };
}

/// What has to be there afterwards
Files UpdatedProgram() {
    Files files = NewProgram();
    for (const char* const name :
         {"user/config/qt-config.ini", "user/sdmc/save.bin", "my own.txt", "old_tool.dll"}) {
        files[name] = OldProgram().at(name);
    }
    return files;
}

std::vector<ZipFile> Pack(const Files& files) {
    std::vector<ZipFile> packed;
    for (const auto& [name, data] : files) {
        packed.push_back({"Fusion3DS-9.0.0-windows-x64/" + name, data});
    }
    return packed;
}

Release ReleaseOf(const fs::path& file) {
    return {"9.0.0", "file", "https://github.com/x", fs::file_size(file), Sha256(file)};
}

/// The program in a folder of its own, and what Download would have brought
struct World {
    explicit World(const std::string& package = MakeZip(Pack(NewProgram())),
                   const std::string& name = "Fusion3DS") {
        place = {Kind::Folder, folder.path / name, folder.path / name / "fusion3ds.exe"};
        for (const auto& [file, data] : OldProgram()) {
            Write(Inside(place.root, file), data);
        }
        Bring(package);
    }
    void Bring(const std::string& package) {
        Write(work() / "package", package);
        release = ReleaseOf(work() / "package");
    }
    fs::path work() const {
        return WorkFolder(place);
    }
    Files Picture() const {
        return TakePicture(place.root);
    }

    Temporary folder;
    Place place;
    Release release;
};

bool Rename(const fs::path& from, const fs::path& to) {
    // As on Windows, where a program that runs could not be overwritten
    REQUIRE_FALSE(Fusion::Import::IsThere(to));
    std::error_code error;
    fs::rename(from, to, error);
    return !error;
}

struct Ended {};

/// Ends the program at this move, counted from 0
MoveFunction EndAt(int step) {
    return [step, count = 0](const fs::path& from, const fs::path& to) mutable {
        if (count++ == step) {
            throw Ended{};
        }
        return Rename(from, to);
    };
}

} // Anonymous namespace

TEST_CASE("The rule for newer versions", "[update]") {
    CHECK(CompareVersions("0.3.0", "0.2.0") > 0);
    CHECK(CompareVersions("0.2.0", "0.3.0") < 0);
    CHECK(CompareVersions("0.10.0", "0.9.9") > 0);
    CHECK(CompareVersions("1.0", "1.0.0") == 0);
    CHECK(CompareVersions("v0.3.1", "0.3.0") > 0);
    // A finished version is newer than its betas
    CHECK(CompareVersions("0.1.0", "0.1.0-beta3") > 0);
    CHECK(CompareVersions("0.1.0-beta10", "0.1.0-beta2") > 0);
    CHECK(CompareVersions("0.1.0-beta1", "0.1.0-alpha2") > 0);
    CHECK(CompareVersions("0.1.0-rc1", "0.1.0-beta2") > 0);
    CHECK(CompareVersions("0.2.0-beta1", "0.1.0") > 0);
    // Nothing that could be a version
    CHECK(CompareVersions("latest", "0.1.0") < 0);
    CHECK(CompareVersions("", "") == 0);
}

namespace {

using Json = nlohmann::json;

/// What GitHub answered on December 30, 2026, without the text and most of the files
const std::string RealList = R"JSON([{
"url":"https://api.github.com/repos/LinkFarore/Fusion3DS/releases/502036660",
"assets_url":"https://api.github.com/repos/LinkFarore/Fusion3DS/releases/502036660/assets",
"upload_url":"https://uploads.github.com/repos/LinkFarore/Fusion3DS/releases/502036660/assets{?name,label}",
"html_url":"https://github.com/LinkFarore/Fusion3DS/releases/tag/0.2.0","id":502036660,
"author":{"login":"LinkFarore","id":363894647,"type":"User","site_admin":false},
"node_id":"RE_kwDOWfeGHM4d7Hi0","tag_name":"0.2.0","target_commitish":"main",
"name":"Fusion3DS 0.2.0","draft":false,"immutable":false,"prerelease":false,
"created_at":"2026-12-29T05:25:36Z","updated_at":"2026-12-29T07:49:39Z",
"published_at":"2026-12-29T07:49:39Z","assets":[
{"url":"https://api.github.com/repos/LinkFarore/Fusion3DS/releases/assets/963642816",
"id":963642816,"node_id":"RA_kwDOWfeGHM45cAXA","name":"Fusion3DS-0.2.0-android.apk","label":null,
"uploader":{"login":"LinkFarore","id":363894647,"type":"User","site_admin":false},
"content_type":"application/vnd.android.package-archive","state":"uploaded","size":105710652,
"digest":"sha256:e696faa22b9d639c66efd6951b482745bdb9a23e70e74c321a3cebab2350d83d",
"download_count":196,"created_at":"2026-12-29T07:48:40Z","updated_at":"2026-12-29T07:48:59Z",
"browser_download_url":"https://github.com/LinkFarore/Fusion3DS/releases/download/0.2.0/Fusion3DS-0.2.0-android.apk"},
{"name":"Fusion3DS-0.2.0-linux-x64.AppImage","label":null,"state":"uploaded","size":149912056,
"digest":"sha256:9a061f65515e7c99e3b069811ff29e880508c2a278c0cc2c42be6c0bcb473a81",
"browser_download_url":"https://github.com/LinkFarore/Fusion3DS/releases/download/0.2.0/Fusion3DS-0.2.0-linux-x64.AppImage"},
{"name":"Fusion3DS-0.2.0-mac-apple-silicon.zip","label":null,"state":"uploaded","size":141337701,
"digest":"sha256:1d9375cfca6a55ae15673fe8b656e1f160116be87884ff83e55be9e3308875f2",
"browser_download_url":"https://github.com/LinkFarore/Fusion3DS/releases/download/0.2.0/Fusion3DS-0.2.0-mac-apple-silicon.zip"},
{"name":"Fusion3DS-0.2.0-mac-intel.zip","label":null,"state":"uploaded","size":164358816,
"digest":"sha256:b26740fdb7fb19c3b2759393f556a43cfa68f221ca984ff8cc75f94c9f8e5c9e",
"browser_download_url":"https://github.com/LinkFarore/Fusion3DS/releases/download/0.2.0/Fusion3DS-0.2.0-mac-intel.zip"},
{"name":"Fusion3DS-0.2.0-windows-x64.zip","label":null,"state":"uploaded","size":96209983,
"digest":"sha256:4eed4a7d4b50841b5ef089563052c3a149962bcdfa38b22cfead70c4494705fb",
"browser_download_url":"https://github.com/LinkFarore/Fusion3DS/releases/download/0.2.0/Fusion3DS-0.2.0-windows-x64.zip"}],
"tarball_url":"https://api.github.com/repos/LinkFarore/Fusion3DS/tarball/0.2.0",
"zipball_url":"https://api.github.com/repos/LinkFarore/Fusion3DS/zipball/0.2.0","body":"..."},
{"html_url":"https://github.com/LinkFarore/Fusion3DS/releases/tag/0.1.0-beta1","tag_name":"0.1.0-beta1",
"draft":false,"prerelease":false,"assets":[
{"name":"Fusion3DS-0.1.0-beta1-windows-x64.zip","label":null,"state":"uploaded","size":95920291,
"digest":"sha256:d89acc961b06c9494d16d5d8421ef75b2b9539b116f1a71653b0675dc19520e2",
"browser_download_url":"https://github.com/LinkFarore/Fusion3DS/releases/download/0.1.0-beta1/Fusion3DS-0.1.0-beta1-windows-x64.zip"}]}])JSON";

/// A release as GitHub has it, with the files for all computers
Json MakeRelease(const std::string& tag) {
    Json release{
        {"tag_name", tag}, {"draft", false}, {"prerelease", false}, {"assets", Json::array()}};
    for (const char* const end :
         {"windows-x64.zip", "linux-x64.AppImage", "mac-apple-silicon.zip", "mac-intel.zip"}) {
        const std::string name = "Fusion3DS-" + tag + '-' + end;
        release["assets"].push_back({
            {"name", name},
            {"size", 1000},
            {"digest", "sha256:" + std::string(64, 'a')},
            {"browser_download_url",
             "https://github.com/LinkFarore/Fusion3DS/releases/download/" + tag + '/' + name},
        });
    }
    return release;
}

std::string NewestTag(const Json& list, bool include_prereleases = false,
                      const std::string& version = "0.3.0") {
    const auto newest = FindNewest(list.dump(), version, include_prereleases, System::Windows);
    return newest ? newest->version : "";
}

} // Anonymous namespace

TEST_CASE("The newest release in GitHub's list", "[update]") {
    const auto windows = FindNewest(RealList, "0.1.0", false, System::Windows);
    REQUIRE(windows);
    CHECK(windows->version == "0.2.0");
    CHECK(windows->file == "Fusion3DS-0.2.0-windows-x64.zip");
    CHECK(windows->url == "https://github.com/LinkFarore/Fusion3DS/releases/download/0.2.0/"
                          "Fusion3DS-0.2.0-windows-x64.zip");
    CHECK(windows->size == 96209983);
    CHECK(windows->sha256 == "4eed4a7d4b50841b5ef089563052c3a149962bcdfa38b22cfead70c4494705fb");
    CHECK(FindNewest(RealList, "0.1.0", false, System::Linux)->size == 149912056);
    CHECK(FindNewest(RealList, "0.1.0", false, System::MacApple)->size == 141337701);
    CHECK(FindNewest(RealList, "0.1.0", false, System::MacIntel)->size == 164358816);

    // Never the same or an older one
    CHECK_FALSE(FindNewest(RealList, "0.2.0", true, System::Windows));
    CHECK_FALSE(FindNewest(RealList, "0.3.0", true, System::Windows));

    // The order does not matter, and neither do others that are odd
    Json list{MakeRelease("0.3.1"), 5,       Json::object(),
              MakeRelease("0.4.0"), nullptr, MakeRelease("0.3.2")};
    CHECK(NewestTag(list) == "0.4.0");
    for (const char* const key : {"tag_name", "draft", "prerelease", "assets"}) {
        INFO(key);
        Json odd = list;
        odd[3].erase(key);
        CHECK(NewestTag(odd) == "0.3.2");
        odd[3][key] = 1;
        CHECK(NewestTag(odd) == "0.3.2");
    }

    Json draft = list;
    draft[3]["draft"] = true;
    CHECK(NewestTag(draft, true) == "0.3.2");
    Json prerelease = list;
    prerelease[3]["prerelease"] = true;
    CHECK(NewestTag(prerelease) == "0.3.2");
    CHECK(NewestTag(prerelease, true) == "0.4.0");

    // Not every release is for every system.
    Json without = list;
    without[3]["assets"].erase(0);
    CHECK(NewestTag(without) == "0.3.2");
    CHECK(FindNewest(without.dump(), "0.3.0", false, System::Linux)->version == "0.4.0");
    without[3]["assets"] = Json::array({1, nullptr, Json::object()});
    CHECK(NewestTag(without) == "0.3.2");

    // Also if the box "pre-release" was forgotten
    CHECK(NewestTag(Json::array({MakeRelease("0.5.0-rc.1"), MakeRelease("0.4.0")})) == "0.4.0");
    CHECK(NewestTag(Json::array({MakeRelease("0.5.0-rc.1")}), true) == "0.5.0-rc.1");
    for (const char* const tag : {"", "0.5.0/../../x", "..", "0..5", "0.5.0 ", "0.5.0%2e", "-0.5.0",
                                  ".5", "0.5.0\n", "0.5\\0", "0.5.0?x", "0.5.0\xC3\xA4"}) {
        INFO(tag);
        CHECK(NewestTag(Json::array({MakeRelease(tag)})) == "");
    }
    CHECK(NewestTag(Json::array({MakeRelease(std::string(65, '9'))})) == "");
}

TEST_CASE("A file that is not safe is offered as a page only", "[update]") {
    const auto find = [](const char* key, const Json& value) {
        Json list = Json::array({MakeRelease("0.4.0")});
        if (value.is_discarded()) {
            list[0]["assets"][0].erase(key);
        } else {
            list[0]["assets"][0][key] = value;
        }
        const auto newest = FindNewest(list.dump(), "0.3.0", false, System::Windows);
        REQUIRE(newest);
        CHECK(newest->version == "0.4.0");
        CHECK(newest->url.empty() == newest->file.empty());
        return !newest->url.empty();
    };
    const Json none = Json::parse("", nullptr, false);
    const std::string good = "https://github.com/LinkFarore/Fusion3DS/releases/download/0.4.0/"
                             "Fusion3DS-0.4.0-windows-x64.zip";
    CHECK(find("label", nullptr));

    for (const Json& size : {none, Json(nullptr), Json(0), Json(-5), Json(1.5), Json("1000"),
                             Json((1ULL << 30) + 1), Json(~0ULL)}) {
        INFO(size.dump());
        CHECK_FALSE(find("size", size));
    }
    CHECK(find("size", 1ULL << 30));
    for (const Json& digest :
         {none, Json(nullptr), Json(""), Json("sha256:"), Json("sha256:" + std::string(63, 'a')),
          Json("sha256:" + std::string(65, 'a')), Json("sha512:" + std::string(64, 'a')),
          Json(std::string(64, 'a')), Json("sha256:" + std::string(63, 'a') + 'g')}) {
        INFO(digest.dump());
        CHECK_FALSE(find("digest", digest));
    }
    for (const Json& url :
         {none, Json(nullptr), Json(""), Json("http" + good.substr(5)), Json(good + "?x"),
          Json("https://github.com/LinkFarore/Fusion3DS/releases/download/0.3.0/"
               "Fusion3DS-0.4.0-windows-x64.zip"),
          Json("https://github.com.example.com" + good.substr(18)),
          Json("https://github.com/Other" + good.substr(29))}) {
        INFO(url.dump());
        CHECK_FALSE(find("browser_download_url", url));
    }
    // Perhaps another kind of file one day
    CHECK_FALSE(find("name", "Fusion3DS-0.4.0-windows-x64.7z"));
    CHECK_FALSE(find("name", "Fusion3DS-0.4.1-windows-x64.zip"));
}

namespace {

/// GitHub's servers
class FakeNetwork final : public Network {
public:
    struct Page {
        int status = 200;
        std::string body;
        std::string location;
        bool has_length = true;
        std::size_t breaks_at = std::string::npos;
    };

    bool Get(const std::string& host, const std::string& path, const Receive& receive) override {
        const std::string url = host + path;
        asked.push_back(url);
        const auto found = pages.find(url);
        if (found == pages.end()) {
            return false; // Nobody there
        }
        const Page& page = found->second;
        Reply reply{page.status, page.location, {}};
        if (page.has_length) {
            reply.length = page.body.size();
        }
        if (!receive(reply, {})) {
            return false;
        }
        const std::string_view body = page.body;
        for (std::size_t at = 0; at < body.size(); at += 1000) {
            if (at >= page.breaks_at) {
                return !page.has_length; // Without a length it looks like the end
            }
            if (!receive(reply, body.substr(at, 1000))) {
                return false;
            }
        }
        return true;
    }

    std::map<std::string, Page> pages;
    std::vector<std::string> asked;
};

const std::string ListAddress = "api.github.com/repos/LinkFarore/Fusion3DS/releases";

} // Anonymous namespace

TEST_CASE("Asking GitHub", "[update]") {
    FakeNetwork network;
    const auto check = [&network](const std::string& version) {
        return Check(network, version, false, System::Linux);
    };
    CHECK(check("0.1.0").problem == Problem::NoAnswer);
    network.pages[ListAddress] = {.body = RealList};
    CHECK(check("0.1.0").problem == Problem::None);
    CHECK(check("0.1.0").release->version == "0.2.0");
    CHECK(check("0.2.0").problem == Problem::None);
    CHECK_FALSE(check("0.2.0").release);
    network.pages[ListAddress] = {.body = "[]"};
    CHECK(check("0.2.0").problem == Problem::None);

    network.pages[ListAddress] = {.body = RealList, .breaks_at = 3000};
    CHECK(check("0.1.0").problem == Problem::NoAnswer);
    network.pages[ListAddress] = {.body = RealList, .has_length = false, .breaks_at = 3000};
    CHECK(check("0.1.0").problem == Problem::BadAnswer);
    for (const char* const body : {"", "{}", "<html>", "{\"message\":\"Moved\"}", "[1]", "null"}) {
        INFO(body);
        network.pages[ListAddress] = {.body = body};
        CHECK(check("0.1.0").problem == Problem::BadAnswer);
    }
    network.pages[ListAddress] = {.body = std::string((16 << 20) + 1, ' ')};
    CHECK(check("0.1.0").problem == Problem::BadAnswer);
    for (const int status : {500, 503}) {
        network.pages[ListAddress] = {.status = status, .body = RealList};
        CHECK(check("0.1.0").problem == Problem::NoAnswer);
    }
    for (const int status : {403, 429}) {
        network.pages[ListAddress] = {.status = status, .body = RealList};
        CHECK(check("0.1.0").problem == Problem::TooOften);
    }
    network.pages[ListAddress] = {.status = 404, .body = RealList};
    CHECK(check("0.1.0").problem == Problem::BadAnswer);

    // After the project got another name
    network.pages[ListAddress] = {.status = 301,
                                  .location = "https://api.github.com/repositories/1/releases"};
    network.pages["api.github.com/repositories/1/releases"] = {.body = RealList};
    CHECK(check("0.1.0").release->version == "0.2.0");
}

TEST_CASE("Redirects only lead to GitHub", "[update]") {
    const std::string url = "https://github.com/a/b.zip";
    const auto fetch = [&url](const std::string& location) {
        FakeNetwork network;
        network.pages["github.com/a/b.zip"] = {
            .status = 302, .body = "Found", .location = location};
        network.pages["release-assets.githubusercontent.com/x?sig=a%2Fb&se=2"] = {.body = "right"};
        network.pages["github.com/other"] = {.status = 308, .location = url};
        std::string body;
        const Problem problem =
            Fetch(network, url, [&body](const Network::Reply&, std::string_view piece) {
                body += piece;
                return true;
            });
        CHECK((problem == Problem::None) == (body == "right"));
        return std::pair{problem, network.asked.size()};
    };
    CHECK(fetch("https://release-assets.githubusercontent.com/x?sig=a%2Fb&se=2") ==
          std::pair{Problem::None, std::size_t{2}});
    // In a circle
    CHECK(fetch("https://github.com/other") == std::pair{Problem::BadAnswer, std::size_t{6}});
    // Nobody is even asked
    for (const char* const location : {"",
                                       "/x",
                                       "//github.com/x",
                                       "http://release-assets.githubusercontent.com/x",
                                       "https://example.com/x",
                                       "https://githubusercontent.com/x",
                                       "https://evilgithubusercontent.com/x",
                                       "https://github.com.example.com/x",
                                       "https://a.githubusercontent.com.example.com/x",
                                       "https://github.com@example.com/x",
                                       "https://github.com:444/x",
                                       "https://GitHub.com/x",
                                       "https://example.com#.github.com/x",
                                       "https://example.com\\.githubusercontent.com/x",
                                       "https://github.com",
                                       "https:///x",
                                       "https://api.github.com/x",
                                       "https://github.com/a b",
                                       "https://github.com/a\r\nHost: x",
                                       "file:///etc/passwd"}) {
        INFO(location);
        CHECK(fetch(location) == std::pair{Problem::BadAnswer, std::size_t{1}});
    }
    FakeNetwork network;
    CHECK(Fetch(network, "http://github.com/x", {}) == Problem::BadAnswer);
    CHECK(network.asked.empty());
}

TEST_CASE("Unpacking a package", "[update]") {
    const std::vector<ZipFile> good{
        {"top/", "", false, 0, 0, 040755},
        {"top/fusion3ds.exe", Noise(200000)},
        {"top/zeros.bin", std::string(300000, '\0')},
        {"top/a folder/deep/er/file.txt", "text", false},
        {"top/a folder/empty", ""},
        {"top/a folder/empty too", "", false},
        {"top/COM", "no device"},
        {"top/com10.txt", "no device"},
        {"top/.hidden", "x"},
        {"top/clang++.exe", std::string(70000, 'a') + Noise(70000), true, 0x800},
        {"top/better packed", "x", true, 2},
        {"top/no type", "x", true, 0, 8, 0},
    };
    CHECK(CanUnpack(good));

    const auto with = [](const std::string& name) {
        return CanUnpack({{"top/a.txt", "a"}, {"top/Folder/b", "b"}, {name, "c"}});
    };
    CHECK(with("top/folder.txt"));
    CHECK(with("top/Folder/c"));
    for (const char* const name :
         {"../x", "top/../x", "top/Folder/../../x", "top/..", "top/.", "top/./x", "/x", "/top/x",
          "//x/y", "top//x", "C:/x", "C:x", "top/C:/x", "top\\x", "top/..\\x", "\\\\x\\y",
          "top/a.txt:x", "top/a\tb", "top/a\x7F", "top/\xC3\xA4", "top/a?", "top/a*", "top/a|b",
          "top/<a>", "top/\"", "top/a.", "top/a ", "top/Folder./x", "top/nul", "top/NUL.txt",
          "top/con", "top/aux.c", "top/prn/x", "top/Com1", "top/lpt9.dll", "top/com0", "top/nul .x",
          "top/conin$", "top/CONOUT$",
          // Twice, or for a person the same
          "top/a.txt", "top/A.TXT", "top/folder/c", "top/a.txt/x", "top/Folder", "top/FOLDER",
          // Not in the one folder
          "x", "Top/x", "other/x", "", "top/x/"}) {
        INFO(name);
        CHECK_FALSE(with(name));
    }
    CHECK_FALSE(with("top/" + std::string(600, 'a')));
    CHECK_FALSE(CanUnpack({{"a", "b"}}));

    CHECK_FALSE(CanUnpack({{"top/link", "/etc/passwd", false, 0, 0, 0120777}}));
    CHECK_FALSE(CanUnpack({{"top/pipe", "", false, 0, 0, 0010644}}));
    CHECK_FALSE(CanUnpack({{"top/secret", "x", true, 1}}));
    CHECK_FALSE(CanUnpack({{"top/x", "x", true, 0, 9}}));
    CHECK_FALSE(CanUnpack({{"top/x", "x", true, 0, 8, 0100644, "top/y"}}));
    CHECK_FALSE(CanUnpack({{"top/x", "x", true, 0, 8, 0100644, "../../"}}));
    CHECK_FALSE(CanUnpack("", {}));
    CHECK_FALSE(CanUnpack(MakeZip({}), {}));
    CHECK_FALSE(CanUnpack(MakeZip(good) + "x", {}));
    CHECK_FALSE(CanUnpack("x" + MakeZip(good), {}));
}

TEST_CASE("A package with a damaged byte", "[update]") {
    const std::vector<ZipFile> files{{"t/a.txt", "some text, some text, some text"},
                                     {"t/b/c", "stored", false}};
    const std::string good = MakeZip(files);
    const Files expected{{"a.txt", files[0].data}, {"b/c", files[1].data}};
    REQUIRE(CanUnpack(good, expected));
    int accepted = 0;
    for (std::size_t at = 0; at < good.size(); ++at) {
        for (const int bit : {0, 3, 7}) {
            INFO(at << " bit " << bit);
            std::string bad = good;
            bad[at] = static_cast<char>(bad[at] ^ (1 << bit));
            // Only what means nothing here, such as the time, may be different. Names can become
            // other good names, but only if both places say the same.
            accepted += CanUnpack(bad, expected);
        }
        CHECK_FALSE(CanUnpack(good.substr(0, at), {}));
    }
    CHECK(accepted > 0);
    CHECK(accepted < static_cast<int>(good.size()));
}

TEST_CASE("The files of the program are exchanged", "[update]") {
    World world;
    REQUIRE(world.Picture() == OldProgram());
    CHECK(Install(world.release, world.place, Rename) == Problem::None);
    CHECK(world.Picture() == UpdatedProgram());

    // The old version is there until the new one starts, as Windows wants it. Not what was the
    // same.
    CHECK(Read(world.work() / "old" / "fusion3ds.exe") == OldProgram().at("fusion3ds.exe"));
    CHECK_FALSE(fs::exists(world.work() / "old" / "qt.conf"));
    CHECK_FALSE(fs::exists(world.work() / "new"));
    CHECK_FALSE(fs::exists(world.work() / "package"));
    CleanUp(world.place, Rename);
    CHECK_FALSE(fs::exists(world.work()));
    CHECK(world.Picture() == UpdatedProgram());
    CleanUp(world.place, Rename);
    CHECK(world.Picture() == UpdatedProgram());
}

TEST_CASE("A program with a very long path is updated", "[update]") {
    std::string name;
    for (int i = 0; i < 4; ++i) {
        name += (i ? "/" : "") + std::string(100, static_cast<char>('a' + i));
    }
    const Temporary folder;
    Place place{Kind::Folder, Inside(folder.path, name), {}};
    for (const auto& [file, data] : OldProgram()) {
        Write(Inside(place.root, file), data);
    }
    Write(WorkFolder(place) / "package", MakeZip(Pack(NewProgram())));
    CHECK(Install(ReleaseOf(WorkFolder(place) / "package"), place) == Problem::None);
    CleanUp(place);
    CHECK(TakePicture(place.root) == UpdatedProgram());
    CHECK_FALSE(fs::exists(WorkFolder(place)));
}

TEST_CASE("Packages that are not for this program change nothing", "[update]") {
    const auto install = [](Files files) {
        World world(MakeZip(Pack(files)));
        const Problem problem = Install(world.release, world.place, Rename);
        CHECK(world.Picture() == OldProgram());
        CHECK_FALSE(fs::exists(world.work()));
        return problem;
    };
    for (const char* const name :
         {"fusion3ds.exe", "recompiler/3dsrecomp.exe", "plugins/platforms/qwindows.dll"}) {
        INFO(name);
        Files files = NewProgram();
        files.erase(name);
        CHECK(install(files) == Problem::BadPackage);
    }
    for (const char* const name :
         {"user/config/qt-config.ini", "USER/x", "user", "update.tmp/steps", "Update.tmp"}) {
        INFO(name);
        Files files = NewProgram();
        files[name] = "x";
        CHECK(install(files) == Problem::BadPackage);
    }
    for (const std::string& program : {std::string{}, std::string{"MZ"}, std::string{"#!/bin/sh"},
                                       WindowsFile("arm", "\x64\xAA"), LinuxFile("x")}) {
        Files files = NewProgram();
        files["fusion3ds.exe"] = program;
        CHECK(install(files) == Problem::BadPackage);
    }

    // Changed after Download had looked at it
    World world;
    Write(world.work() / "package", Read(world.work() / "package") + "x");
    CHECK(Install(world.release, world.place, Rename) == Problem::WrongFile);
    CHECK(Install(world.release, world.place, Rename) == Problem::WrongFile);
    CHECK(world.Picture() == OldProgram());
}

TEST_CASE("A file that cannot be moved: everything is as before", "[update]") {
    int steps = 0;
    for (bool is_over = false; !is_over; ++steps) {
        INFO(steps);
        World world;
        int count = 0;
        const auto fail_once = [&](const fs::path& from, const fs::path& to) {
            return count++ != steps && Rename(from, to);
        };
        const Problem problem = Install(world.release, world.place, fail_once);
        is_over = problem == Problem::None;
        CHECK(problem == (count > steps ? Problem::CannotReplace : Problem::None));
        CHECK(world.Picture() == (is_over ? UpdatedProgram() : OldProgram()));
        CHECK(fs::exists(world.work()) == is_over);
    }
    CHECK(steps == 21); // 7 files exchanged, 3 new, 3 gone, and once without a fault

    // Then it cannot go back either. The next start does.
    for (int step = 0; step < steps - 1; ++step) {
        INFO(step);
        World world;
        int count = 0;
        const auto fail_from = [&](const fs::path& from, const fs::path& to) {
            return count++ < step && Rename(from, to);
        };
        CHECK(Install(world.release, world.place, fail_from) ==
              (step > 0 ? Problem::NotBack : Problem::CannotReplace));
        CHECK(fs::exists(world.work()) == (step > 0));
        // Not lost by another try to update
        FakeNetwork nobody;
        CHECK(Download(nobody, world.release, world.place, {}) == Problem::NoAnswer);
        CHECK(world.Picture() == OldProgram());
        CHECK_FALSE(fs::exists(world.work()));
    }
}

TEST_CASE("A program that ends while it is exchanged: the next start goes back", "[update]") {
    constexpr int Steps = 20;
    for (int step = 0; step < Steps; ++step) {
        INFO(step);
        World world;
        CHECK_THROWS_AS(Install(world.release, world.place, EndAt(step)), Ended);
        // fusion3ds.exe is only missing between its own two moves
        CHECK(fs::exists(world.place.program) == (step != Steps - 1));
        CHECK(IsOurs(world.place.root)); // Or the next start would not clean up
        CleanUp(world.place, Rename);
        CHECK(world.Picture() == OldProgram());
        CHECK_FALSE(fs::exists(world.work()));

        // And if that is cut off too, again and again
        world.Bring(MakeZip(Pack(NewProgram())));
        CHECK_THROWS_AS(Install(world.release, world.place, EndAt(step)), Ended);
        for (int back = 0; fs::exists(world.work()); back = (back + 1) % 3) {
            try {
                CleanUp(world.place, EndAt(back));
            } catch (const Ended&) {
            }
        }
        CHECK(world.Picture() == OldProgram());
    }

    // After the last move the update is done, even if the list of the steps is still there.
    World world;
    int count = 0;
    std::string list;
    CHECK(Install(world.release, world.place, [&](const fs::path& from, const fs::path& to) {
              list = Read(world.work() / "steps");
              ++count;
              return Rename(from, to);
          }) == Problem::None);
    CHECK(count == Steps);
    CHECK(list.ends_with("\n=fusion3ds.exe\nend\n"));
    Write(world.work() / "steps", list);
    CleanUp(world.place, Rename);
    CHECK(world.Picture() == UpdatedProgram());
    CHECK_FALSE(fs::exists(world.work()));
}

TEST_CASE("What the program needs to start is exchanged last", "[update]") {
    World world;
    std::vector<std::string> placed;
    CHECK(Install(world.release, world.place, [&](const fs::path& from, const fs::path& to) {
              const std::string name = to.generic_string();
              if (name.find("update.tmp") == name.npos) {
                  placed.push_back(name.substr(world.place.root.native().size() + 1));
              }
              return Rename(from, to);
          }) == Problem::None);
    CHECK(placed == std::vector<std::string>{
                        "licences/new/LICENSE", "licences/third-party.md",
                        "recompiler/3dsrecomp.exe", "recompiler/compiler/bin/clang.exe",
                        "Qt6Core.dll", "Qt6New.dll", "README.txt", "plugins/platforms/qwindows.dll",
                        "plugins/tls/new.dll", "fusion3ds.exe"});
}

TEST_CASE("Another version that was unpacked by hand after a power cut stays", "[update]") {
    World world;
    CHECK_THROWS_AS(Install(world.release, world.place, EndAt(8)), Ended);
    Files newer = UpdatedProgram();
    newer["fusion3ds.exe"] = WindowsFile("newer");
    newer["Qt6Core.dll"] = "newer core";
    for (const auto& [name, data] : newer) {
        Write(Inside(world.place.root, name), data);
    }
    const Files before = world.Picture();
    CleanUp(world.place, Rename);
    CHECK(world.Picture() == before);
    CHECK_FALSE(fs::exists(world.work()));

    // The same version that was there before is fine
    World again;
    CHECK_THROWS_AS(Install(again.release, again.place, EndAt(8)), Ended);
    for (const auto& [name, data] : OldProgram()) {
        Write(Inside(again.place.root, name), data);
    }
    CleanUp(again.place, Rename);
    CHECK(again.Picture() == OldProgram());
}

TEST_CASE("A second copy of the program leaves an update alone", "[update]") {
    World world;
    Files seen;
    CHECK(Install(world.release, world.place, [&](const fs::path& from, const fs::path& to) {
              seen = world.Picture();
              CleanUp(world.place, Rename);
              CHECK(world.Picture() == seen);
              CHECK(Install(world.release, world.place, Rename) == Problem::CannotReplace);
              return Rename(from, to);
          }) == Problem::None);
    CHECK(world.Picture() == UpdatedProgram());
}

TEST_CASE("The only copy of an app is never removed", "[update]") {
    // As it is on a Mac if the computer ends between two moves, on a drive that cannot exchange
    const Temporary folder;
    const fs::path root = folder.path / "Fusion3DS.app";
    const Place place{Kind::Bundle, root, root / "Contents" / "MacOS" / "fusion3ds"};
    const fs::path old =
        folder.path / ".Fusion3DS-update" / "old" / "Contents" / "MacOS" / "fusion3ds";
    Write(old, "old");
    CleanUp(place);
    CHECK(Read(old) == "old");
    FakeNetwork network;
    CHECK(Download(network, {"9.0.0", "file", "https://github.com/x", 1, ""}, place, {}) ==
          Problem::NotBack);
    CHECK(Install({"9.0.0", "file", "https://github.com/x", 1, ""}, place) != Problem::None);
    CHECK(Read(old) == "old");

    Write(place.program, "back");
    CleanUp(place);
    CHECK_FALSE(fs::exists(WorkFolder(place)));
    CHECK(Read(place.program) == "back");
}

TEST_CASE("The work folder of another app stays", "[update]") {
    const Temporary folder;
    const fs::path old = folder.path / ".Fusion3DS-update" / "old" / "Contents" / "MacOS" / "x";
    Write(old, "old");
    const fs::path root = folder.path / "Fusion3DS Test.app";
    const Place place{Kind::Bundle, root, root / "Contents" / "MacOS" / "fusion3ds"};
    Write(place.program, "another");
    Write(WorkFolder(place) / "new" / "x", "x");
    CleanUp(place);
    CHECK_FALSE(fs::exists(WorkFolder(place)));
    CHECK(Read(old) == "old");
}

TEST_CASE("What players keep beside the recompiler stays", "[update]") {
    World world;
    Write(world.place.root / "recompiler" / "My game.cci", "dump");
    Write(world.place.root / "recompiler" / "out" / "code.bin", "code");
    CHECK(Install(world.release, world.place, Rename) == Problem::None);
    CleanUp(world.place, Rename);
    Files files = UpdatedProgram();
    files["recompiler/My game.cci"] = "dump";
    files["recompiler/out/code.bin"] = "code";
    CHECK(world.Picture() == files);
}

TEST_CASE("The old version comes back if the new one may not start", "[update]") {
    for (const bool is_removed : {false, true}) {
        // Without an end, and with one at each move
        for (int step = -1; step < 20; ++step) {
            INFO(is_removed << ", " << step);
            World world;
            CHECK(Install(world.release, world.place, Rename) == Problem::None);
            if (is_removed) {
                fs::remove(world.place.program); // By a virus scanner
            }
            try {
                const bool is_back = Undo(world.place, EndAt(step));
                CHECK(is_back);
            } catch (const Ended&) {
                CleanUp(world.place, Rename);
            }
            // Nothing was moved yet, and the new one is whole
            const bool is_new = !is_removed && step == 0;
            CHECK(world.Picture() == (is_new ? UpdatedProgram() : OldProgram()));
            CleanUp(world.place, Rename);
            CHECK(world.Picture() == (is_new ? UpdatedProgram() : OldProgram()));
            CHECK_FALSE(fs::exists(world.work()));
            CHECK_FALSE(Undo(world.place, Rename));
            CHECK_FALSE(fs::exists(world.work()));
        }
    }
}

TEST_CASE("The new version stays whole if its program cannot be taken away", "[update]") {
    World world;
    CHECK(Install(world.release, world.place, Rename) == Problem::None);
    CHECK_FALSE(Undo(world.place, [&world](const fs::path& from, const fs::path& to) {
        return from != world.place.program && to != world.place.program && Rename(from, to);
    }));
    CHECK(world.Picture() == UpdatedProgram());
    CleanUp(world.place, Rename);
    CHECK(world.Picture() == UpdatedProgram());
    CHECK_FALSE(fs::exists(world.work()));
}

TEST_CASE("Moving a file waits for a moment", "[update]") {
    const Temporary folder;
    Write(folder.path / "from", "x");
    std::thread other([&folder] {
        std::this_thread::sleep_for(500ms);
        fs::create_directory(folder.path / "to");
    });
    CHECK(Move(folder.path / "from", folder.path / "to" / "file"));
    other.join();
    CHECK(Read(folder.path / "to" / "file") == "x");
}

#ifdef _WIN32
TEST_CASE("Files that are in use on Windows", "[update]") {
    World world;
    // Nobody else may do anything with it, as if a virus scanner never came to an end
    std::FILE* const file = _wfsopen((world.place.root / "Qt6Core.dll").c_str(), L"rb", _SH_DENYRW);
    REQUIRE(file);
    CHECK(Install(world.release, world.place) == Problem::CannotReplace);
    std::fclose(file);
    CHECK(world.Picture() == OldProgram());
    CHECK_FALSE(fs::exists(world.work()));

    // A program that runs can be moved, but not removed. This one ends after some seconds.
    const fs::path program = Fusion::Import::FromText(Fusion::Import::ToText(world.place.program));
    fs::copy_file(Fusion::Import::FromText(FromEnvironment("SystemRoot")) / "System32" / "cmd.exe",
                  program, fs::copy_options::overwrite_existing);
    const std::intptr_t process = _wspawnl(_P_NOWAIT, program.c_str(), L"fusion3ds", L"/c",
                                           L"ping -n 5 127.0.0.1 >nul", nullptr);
    REQUIRE(process != -1);
    std::this_thread::sleep_for(500ms);
    world.Bring(MakeZip(Pack(NewProgram())));
    CHECK(Install(world.release, world.place) == Problem::None);
    CHECK(world.Picture() == UpdatedProgram());
    CHECK(fs::exists(world.work() / "old" / "fusion3ds.exe"));
    CleanUp(world.place); // Waits until it has ended
    CHECK_FALSE(fs::exists(world.work()));
    _cwait(nullptr, process, 0);
}
#endif

TEST_CASE("Downloading", "[update]") {
    World world;
    const std::string data = Noise(500000);
    Write(world.folder.path / "original", data);
    Release release = ReleaseOf(world.folder.path / "original");
    release.url = "https://github.com/x/file.zip";
    FakeNetwork network;
    network.pages["github.com/x/file.zip"] = {
        .status = 302, .body = "Found", .location = "https://a.githubusercontent.com/f"};
    FakeNetwork::Page& page = network.pages["a.githubusercontent.com/f"];
    page.body = data;
    u64 last = 0;
    const auto progress = [&](u64 done, u64 total) {
        CHECK(total == data.size());
        CHECK(done >= last);
        last = done;
        return true;
    };
    const auto download = [&] {
        last = 0;
        const Problem problem = Download(network, release, world.place, progress);
        CHECK(world.Picture() == OldProgram());
        // What is not good is not kept
        CHECK(fs::exists(world.work()) == (problem == Problem::None));
        return problem;
    };

    CHECK(download() == Problem::None);
    CHECK(last == data.size());
    CHECK(Read(world.work() / "package") == data);
    page.has_length = false;
    CHECK(download() == Problem::None);
    page.breaks_at = 300000;
    CHECK(download() == Problem::NoAnswer);
    page.has_length = true;
    CHECK(download() == Problem::NoAnswer);
    page.breaks_at = std::string::npos;

    page.body[123456] ^= 1;
    CHECK(download() == Problem::WrongFile);
    page.body = data + "x";
    CHECK(download() == Problem::WrongFile);
    page.has_length = false;
    CHECK(download() == Problem::WrongFile);
    page.body = data.substr(1);
    page.has_length = true;
    CHECK(download() == Problem::WrongFile);
    CHECK(last == 0); // Known before the first byte
    page.body = data;
    page.status = 404;
    CHECK(download() == Problem::BadAnswer);
    page.status = 200;

    for (const u64 stop : {u64{0}, u64{1}}) {
        CHECK(Download(network, release, world.place,
                       [stop](u64 done, u64) { return done < stop; }) == Problem::Stopped);
        CHECK_FALSE(fs::exists(world.work()));
    }
    release.url.clear();
    CHECK(download() == Problem::BadAnswer);
}

#ifndef _WIN32
TEST_CASE("An AppImage is exchanged in one step", "[update]") {
    const Temporary folder;
    const fs::path image = folder.path / "Fusion3DS-0.2.0 (Steam).AppImage";
    const Place place{Kind::File, image, image};
    const fs::path package = folder.path / "Fusion3DS-0.2.0 (Steam).AppImage.update" / "package";
    const auto install = [&](const std::string& data, const MoveFunction& move = Rename) {
        Write(image, LinuxFile("old"));
        fs::permissions(image, fs::perms{0640});
        Write(package, data);
        return Install(ReleaseOf(package), place, move);
    };
    const auto rename = [](const fs::path& from, const fs::path& to) {
        std::error_code error;
        fs::rename(from, to, error);
        return !error;
    };
    CHECK(install(LinuxFile("new"), rename) == Problem::None);
    CHECK(Read(image) == LinuxFile("new"));
    CHECK(fs::status(image).permissions() == fs::perms{0740}); // As before, and it can be started
    // The old one is there until the new one starts
    CHECK(Read(package.parent_path() / "old") == LinuxFile("old"));
    CleanUp(place);
    CHECK_FALSE(fs::exists(package.parent_path()));

    std::string arm = LinuxFile("new");
    arm[18] = static_cast<char>(183);
    std::string no_image = LinuxFile("new");
    no_image[8] = 0;
    for (const std::string& data : {arm, no_image, std::string{}, WindowsFile("new")}) {
        CHECK(install(data, rename) == Problem::BadPackage);
        CHECK(Read(image) == LinuxFile("old"));
        CHECK_FALSE(fs::exists(package.parent_path()));
    }
    CHECK(install(LinuxFile("new"), [](const fs::path&, const fs::path&) { return false; }) ==
          Problem::CannotReplace);
    CHECK(Read(image) == LinuxFile("old"));
    CHECK_THROWS_AS(install(LinuxFile("new"), EndAt(0)), Ended);
    CHECK(Read(image) == LinuxFile("old"));
    CleanUp(place);
    CHECK_FALSE(fs::exists(package.parent_path()));
}

TEST_CASE("A killed program leaves nothing locked", "[update]") {
    for (int step = 0; step < 20; step += 6) {
        World world;
        const pid_t child = fork();
        REQUIRE(child >= 0);
        if (child == 0) {
            int count = 0;
            Install(world.release, world.place, [&](const fs::path& from, const fs::path& to) {
                if (count++ == step) {
                    raise(SIGKILL);
                }
                return Rename(from, to);
            });
            _exit(0);
        }
        int status = 0;
        REQUIRE(waitpid(child, &status, 0) == child);
        REQUIRE(WIFSIGNALED(status));
        CleanUp(world.place);
        CHECK(world.Picture() == OldProgram());
        CHECK_FALSE(fs::exists(world.work()));
    }
}

TEST_CASE("A folder that cannot be changed", "[update]") {
    if (geteuid() == 0) {
        SKIP("The administrator can change every folder");
    }
    World world;
    fs::remove_all(world.work());
    fs::permissions(world.place.root, fs::perms{0555});
    FakeNetwork network;
    CHECK(Download(network, world.release, world.place, {}) == Problem::NotWritable);
    CHECK(network.asked.empty());
    // Files that are there can be moved, but these cannot
    fs::permissions(world.place.root, fs::perms{0755});
    world.Bring(MakeZip(Pack(NewProgram())));
    fs::permissions(world.place.root / "plugins" / "platforms", fs::perms{0555});
    CHECK(Install(world.release, world.place) == Problem::CannotReplace);
    CHECK(world.Picture() == OldProgram());
    fs::permissions(world.place.root / "plugins" / "platforms", fs::perms{0755});
}

TEST_CASE("The new program starts with what the player had", "[update]") {
    const Temporary folder;
    const fs::path program = folder.path / "Fusion 3DS's.AppImage";
    const fs::path output = folder.path / "output";
    Write(program, "#!/bin/sh\n(env; pwd; echo; ls -l /dev/fd/) > \"" + output.string() +
                       ".part\"\nmv \"" + output.string() + ".part\" \"" + output.string() +
                       "\"\n");
    fs::permissions(program, fs::perms{0755});
    const int file = open((folder.path / "a file of ours").c_str(), O_CREAT | O_RDWR, 0644);
    REQUIRE(file >= 0);
    // As from an AppImage. On Linux, what the program was started with counts, and not these.
    setenv("FUSION3DS_TEST_OWN", "1", 1);
    CHECK(Start({Kind::File, program, program}));
    for (int i = 0; i < 100 && !fs::exists(output); ++i) {
        std::this_thread::sleep_for(50ms);
    }
    const std::string text = Read(output);
    INFO(text);
    CHECK(text.find("PATH=") != text.npos);
    CHECK(text.find(fs::current_path().string() + "\n\n") != text.npos);
    CHECK(text.find("a file of ours") == text.npos);
    for (const char* const name : {"APPDIR=", "APPIMAGE=", "ARGV0=", "OWD="}) {
        CHECK(text.find(name) == text.npos);
    }
#ifdef __linux__
    CHECK(text.find("FUSION3DS_TEST_OWN") == text.npos);
#endif
    unsetenv("FUSION3DS_TEST_OWN");
    close(file);
    CHECK_FALSE(Start({Kind::File, folder.path / "nothing", folder.path / "nothing"}));
}
#endif

TEST_CASE("This program does not come from a download", "[update]") {
    const auto place = FindPlace();
    REQUIRE(std::holds_alternative<Problem>(place));
    CHECK(std::get<Problem>(place) == Problem::NotOurs);
}

// With the real GitHub and real downloads, which takes some hundred MB. Only when asked for.

namespace {

/// Sees what GitHub's servers answer
class Watcher final : public Network {
public:
    bool Get(const std::string& host, const std::string& path, const Receive& receive) override {
        return network->Get(host, path, [&](const Reply& reply, std::string_view piece) {
            status = reply.status;
            return receive(reply, piece);
        });
    }
    /// It answers only 60 times in an hour, and GitHub's own computers share their addresses.
    bool IsLimited() const {
        return status == 403 || status == 429;
    }

private:
    std::unique_ptr<Network> network = MakeNetwork();
    int status = 0;
};

/// A package that is not published yet can be tried with FUSION3DS_UPDATE_FILE=<its path>.
/// Returns false if GitHub does not want to answer now.
bool Bring(const Place& place, System system, Release& release) {
    if (const std::string file = FromEnvironment("FUSION3DS_UPDATE_FILE"); !file.empty()) {
        fs::create_directory(WorkFolder(place));
        fs::copy_file(Fusion::Import::FromText(file), WorkFolder(place) / "package");
        release = ReleaseOf(WorkFolder(place) / "package");
        return true;
    }
    Watcher network;
    const Answer answer = Check(network, "0.1.0", false, system);
    if (network.IsLimited()) {
        WARN("GitHub has been asked too often from here, so nothing was tried");
        return false;
    }
    REQUIRE(answer.problem == Problem::None);
    REQUIRE(answer.release);
    release = *answer.release;
    WARN(release.url << ", " << release.size << " bytes");
    int calls = 0;
    const Problem problem = Download(network, release, place, [&](u64 done, u64 total) {
        ++calls;
        return done <= total;
    });
    REQUIRE(problem == Problem::None);
    CHECK(calls > 0);
    return true;
}

} // Anonymous namespace

TEST_CASE("A real download replaces a made-up program", "[.update]") {
    const Temporary folder;
    const std::string file = FromEnvironment("FUSION3DS_UPDATE_FILE");
    const auto is_wanted = [&file](std::string_view system) {
        return file.empty() || file.find(system) != file.npos;
    };
    Release release;

#ifndef __APPLE__ // Nothing of this is another way there, and it is a lot to download
    if (is_wanted("-windows-")) {
        INFO("Windows");
        const Place place{Kind::Folder, folder.path / "Windows", {}};
        const Files old = OldProgram();
        for (const auto& [name, data] : old) {
            Write(Inside(place.root, name), data);
        }
        if (!Bring(place, System::Windows, release)) {
            return;
        }
        const auto zip = Zip::Open(WorkFolder(place) / "package");
        REQUIRE(zip);
        const std::vector<std::string> names = zip->Names();
        const fs::path copy = folder.path / "copy";
        fs::copy_file(WorkFolder(place) / "package", copy);
        REQUIRE(Install(release, place) == Problem::None);
        const Files files = TakePicture(place.root);
        CHECK(files.size() == names.size() + 4); // Two in user/, the note and the tool
        for (const std::string& name : names) {
            CHECK(files.contains(name));
        }
        for (const char* const name :
             {"user/config/qt-config.ini", "user/sdmc/save.bin", "my own.txt", "old_tool.dll"}) {
            CHECK(files.at(name) == old.at(name));
        }
        CHECK_FALSE(files.contains("plugins/styles/old.dll"));
        if (file.empty()) {
            CHECK(files.at("fusion3ds.exe").find(release.version) != std::string::npos);
        }
        CleanUp(place);
        CHECK(TakePicture(place.root) == files);
        CHECK_FALSE(fs::exists(WorkFolder(place)));

        // And once more over itself: only fusion3ds.exe is exchanged when nothing changed
        fs::create_directory(WorkFolder(place));
        fs::rename(copy, WorkFolder(place) / "package");
        int moves = 0;
        CHECK(Install(release, place, [&moves](const fs::path& from, const fs::path& to) {
                  ++moves;
                  return Rename(from, to);
              }) == Problem::None);
        CHECK(moves == 2);
        CHECK(TakePicture(place.root) == files);
    }
#endif
#ifdef __linux__
    if (is_wanted("-linux-")) {
        INFO("Linux");
        const fs::path image = folder.path / "Fusion3DS.AppImage";
        const Place place{Kind::File, image, image};
        Write(image, LinuxFile("old"));
        if (!Bring(place, System::Linux, release)) {
            return;
        }
        REQUIRE(Install(release, place) == Problem::None);
        CHECK(Sha256(image) == release.sha256);
        CHECK((fs::status(image).permissions() & fs::perms::owner_exec) != fs::perms::none);
        CleanUp(place);
        CHECK_FALSE(fs::exists(WorkFolder(place)));
    }
#endif
#ifdef __APPLE__
    if (is_wanted("-mac-")) {
        INFO("Mac");
        // The old program: a copy of a real one, or a made-up one
        const fs::path root = folder.path / "My Fusion3DS.app";
        const Place place{Kind::Bundle, root, root / "Contents/MacOS/fusion3ds"};
        if (const std::string app = FromEnvironment("FUSION3DS_UPDATE_APP"); !app.empty()) {
            REQUIRE(Run({"/bin/cp", "-R", app, root}));
        } else {
            Write(place.program, "old");
        }
        Write(root / "Contents/old", "old");
        if (!Bring(place, ThisSystem(), release)) {
            return;
        }
        REQUIRE(Install(release, place) == Problem::None);
        CHECK_FALSE(fs::exists(root / "Contents/old"));
        CHECK(Run({"/usr/bin/codesign", "--verify", "--deep", "--strict", root}));
        CHECK(Run({root / "Contents/Resources/recompiler/compiler/bin/clang", "--version"}));
        if (file.empty()) {
            CHECK(Read(root / "Contents/Info.plist").find("<string>" + release.version) !=
                  std::string::npos);
        }
        CHECK(fs::exists(WorkFolder(place) / "new/Fusion3DS.app/Contents/old"));
        CleanUp(place);
        CHECK_FALSE(fs::exists(WorkFolder(place)));
        CHECK(fs::exists(place.program));
    }
#endif
}

// For a try on a real computer: put this program into an unpacked download in the place of
// fusion3ds.exe (or fusion3ds), start it there with "[.update-self]", and it does everything that
// the button "Update now" does.
TEST_CASE("This program updates itself", "[.update-self]") {
    const auto found = FindPlace();
    if (std::holds_alternative<Problem>(found)) {
        FAIL("No place: problem " << static_cast<int>(std::get<Problem>(found)));
    }
    const Place place = std::get<Place>(found);
    WARN("The program is " << Fusion::Import::ToText(place.program) << " in "
                           << Fusion::Import::ToText(place.root));
    CleanUp(place);
    CHECK_FALSE(fs::exists(WorkFolder(place)));
    Release release;
    if (Bring(place, ThisSystem(), release)) {
        REQUIRE(Install(release, place) == Problem::None);
        CHECK(Start(place));
    }
}

#ifdef __linux__
// Needs an empty folder on a drive with less than 100 MB, in FUSION3DS_SMALL_DRIVE
TEST_CASE("A drive that is full", "[.update-full]") {
    const fs::path folder = FromEnvironment("FUSION3DS_SMALL_DRIVE");
    REQUIRE(fs::is_directory(folder));
    REQUIRE(fs::space(folder).available < 100 << 20);
    const Place place{Kind::Folder, folder / "Fusion3DS", {}};
    for (const auto& [name, data] : OldProgram()) {
        Write(Inside(place.root, name), data);
    }
    FakeNetwork network;
    Release release = {"9.0.0", "file", "https://github.com/x", 80 << 20, std::string(64, 'a')};
    network.pages["github.com/x"] = {.has_length = false};
    CHECK(Download(network, release, place, {}) == Problem::NoSpace);
    CHECK(network.asked.empty());

    // It gets full in between
    const std::string data = Noise(5 << 20);
    network.pages["github.com/x"] = {.body = data};
    release.size = data.size();
    const fs::path filler = folder / "filler";
    CHECK(Download(network, release, place, [&](u64, u64) {
              if (!fs::exists(filler)) {
                  std::ofstream(filler, std::ios::binary) << std::string(100 << 20, 'x');
              }
              return true;
          }) == Problem::NoSpace);
    CHECK_FALSE(fs::exists(WorkFolder(place)));
    fs::remove(filler);

    Files large = NewProgram();
    large["large"] = std::string(90 << 20, 'x');
    Write(WorkFolder(place) / "package", MakeZip(Pack(large)));
    CHECK(Install(ReleaseOf(WorkFolder(place) / "package"), place) == Problem::NoSpace);
    CHECK(TakePicture(place.root) == OldProgram());
    CHECK_FALSE(fs::exists(WorkFolder(place)));
}
#endif
