// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#ifndef _WIN32
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cryptopp/aes.h>
#include <cryptopp/modes.h>
#include <cryptopp/sha.h>
#include <fmt/format.h>
#include <fmt/ranges.h>
#include "common/settings.h"
#include "core/core.h"
#include "core/file_sys/certificate.h"
#include "core/file_sys/ncch_container.h"
#include "core/file_sys/otp.h"
#include "core/frontend/applets/default_applets.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/cfg/cfg.h"
#include "core/hle/service/fs/fs_user.h"
#include "core/hle/service/service.h"
#include "core/hw/aes/key.h"
#include "core/hw/ecc.h"
#include "core/hw/unique_data.h"
#include "core/loader/artic.h"
#include "core/system_titles.h"
#include "fusion/setup/console_setup.h"
#include "network/artic_base/artic_base_client.h"
#include "network/artic_base/artic_base_common.h"
#include "tests/core/test_console.h"

// A Mac does not have it. There the connection itself says it, see below.
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

using namespace Fusion::Setup;
using Catch::Matchers::ContainsSubstring;

namespace {

namespace fs = std::filesystem;
using Core::System;
using Status = System::ResultStatus;

// None of the keys here are real. They are made up for each run or count up.

std::string Hex(std::span<const u8> bytes) {
    return fmt::format("{:02X}", fmt::join(bytes, ""));
}

std::string KeysText(const HW::ECC::PublicKey& root, bool new_3ds, bool signatures) {
    std::string text = ":AES\n";
    u8 number = 0;
    const auto add = [&](const std::string& name, std::size_t bytes) {
        std::vector<u8> value(bytes);
        std::ranges::generate(value, [&number] { return ++number; });
        text += name + '=' + Hex(value) + '\n';
    };
    for (const char* name :
         {"generatorConstant", "otpKey", "otpIV", "slot0x0DKeyX", "slot0xDKeyY", "slot0x3DKeyX",
          "common0", "common1", "slot0x2CKeyX", "slot0x25KeyX"}) {
        add(name, 16);
    }
    if (new_3ds) {
        add("slot0x18KeyX", 16);
        add("slot0x1BKeyX", 16);
    }
    text += "# Nothing\n\n:RSA\n";
    if (signatures) {
        for (const char* name : {"esRoot", "accessDesc", "ncchCfa"}) {
            add(name + std::string{"Exp"}, 3);
            add(name + std::string{"Mod"}, 256);
        }
    }
    text += ":ECC\nrootPublicXY=" + Hex(root.xy) + '\n';
    return text;
}

KeyCheck Check(const std::string& text, bool takes_signatures, bool new_3ds) {
    std::istringstream stream{text};
    return CheckKeys(stream, takes_signatures, new_3ds);
}

using List = std::vector<std::string>;

} // Anonymous namespace

TEST_CASE("Set Up System Files: what is missing in the keys file", "[fusion][setup]") {
    const HW::ECC::PublicKey root{};
    const auto complete = Check(KeysText(root, true, true), true, true);
    CHECK(complete.IsComplete());
    CHECK(DescribeMissing(complete, "keys.txt").empty());
    CHECK(Check(KeysText(root, false, true), false, false).IsComplete());

    const auto old_only = Check(KeysText(root, false, true), true, true);
    CHECK(old_only.missing == List{"slot0x18KeyX", "slot0x1BKeyX"});
    CHECK_THAT(DescribeMissing(old_only, "here/keys.txt"),
               ContainsSubstring("here/keys.txt") &&
                   ContainsSubstring("slot0x18KeyX, slot0x1BKeyX") &&
                   ContainsSubstring("Nothing was changed."));

    // What this build cannot take is no fault of the file.
    const auto unsigned_keys = Check(KeysText(root, true, false), false, true);
    CHECK(unsigned_keys.missing.empty());
    CHECK(unsigned_keys.cannot_check_signatures);
    CHECK_FALSE(unsigned_keys.IsComplete());
    CHECK_THAT(DescribeMissing(unsigned_keys, "keys.txt"),
               ContainsSubstring("This version of Fusion3DS cannot") &&
                   !ContainsSubstring("These entries"));
    CHECK(Check(KeysText(root, true, false), true, true).missing.size() == 6);

    // Values that the core does not take, and entries in the wrong section
    CHECK(Check("", false, false).missing.size() == 10);
    CHECK(Check("otpKey=00112233445566778899AABBCCDDEEFF\n", false, false).missing.size() == 10);
    CHECK(Check(":AES\notpKey=00112233445566778899AABBCCDDEEFF\n", false, false).missing.size() ==
          9);
    CHECK(Check(":AES\notpKey=001122\notpIV=no key at all, but long enough\notpX\n", false, false)
              .missing.size() == 10);
    CHECK(Check(":AES\nslot0x0DKeyN=00112233445566778899AABBCCDDEEFF\n", false, false)
              .missing.size() == 8);

    const auto no_file = DescribeMissing({.missing = {"otpKey"}}, "here/keys.txt");
    CHECK_THAT(no_file, ContainsSubstring("the keys of your own console") &&
                            ContainsSubstring("here/keys.txt") && !ContainsSubstring("otpKey"));
}

TEST_CASE("A new MAC address stays if the one in the file cannot be used", "[core]") {
    const Tests::OwnFolders folders;
    const std::string path = FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) + "/mac.txt";
    const std::string bad = GENERATE(std::string{"01:02:03:04:05:06\n"}, std::string(200, '0'));
    FileUtil::WriteStringToFile(false, path, bad);

    const auto address = [] {
        return Service::CFG::Module{Core::System::GetInstance()}.GetMacAddress();
    };
    const std::string made = address();
    CHECK(made.size() == 17);
    CHECK(made != bad);
    CHECK(address() == made);
}

TEST_CASE("The first MAC address of a new user folder stays", "[core]") {
    const Tests::OwnFolders folders;
    const std::string folder = FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir);
    FileUtil::DeleteDirRecursively(folder);
    REQUIRE(!FileUtil::Exists(folder));

    const auto address = [] {
        return Service::CFG::Module{Core::System::GetInstance()}.GetMacAddress();
    };
    const std::string made = address();
    CHECK(made.size() == 17);
    CHECK(address() == made);
}

#ifndef _WIN32

namespace {

namespace Artic = Network::ArticBaseCommon;

using Buffers = std::vector<std::vector<u8>>;

/// Speaks like the setup tool on a console. The data that it has is made up.
class FakeConsole {
public:
    FakeConsole() {
        main = Listen(main_port);
        worker = Listen(worker_port);
        thread = std::thread([this] { Run(); });
    }
    ~FakeConsole() {
        {
            std::scoped_lock lock{mutex};
            stopped = true;
            for (const int socket : open) {
                shutdown(socket, SHUT_RDWR);
            }
        }
        thread.join();
        for (const int socket : open) {
            close(socket);
        }
        close(main);
        close(worker);
    }

    /// By their names. Parts of the console are "System_GetSystemFile 0" and so on.
    std::map<std::string, Buffers> answers;
    /// This one fails
    std::string broken;
    enum class How { Refuses, SendsLess, HangsUp, HangsUpHalfway } how{};
    std::atomic<bool> was_called = false;
    std::vector<std::string> requests;
    u16 main_port = 0;

private:
    static int Listen(u16& port) {
        const int result = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof(address);
        REQUIRE(bind(result, reinterpret_cast<sockaddr*>(&address), size) == 0);
        REQUIRE(listen(result, 4) == 0);
        REQUIRE(getsockname(result, reinterpret_cast<sockaddr*>(&address), &size) == 0);
        port = ntohs(address.sin_port);
        return result;
    }

    /// Returns -1 when nobody calls until the end. A Mac does not end a waiting accept, so this
    /// looks again and again.
    int Accept(int listener) {
        pollfd call{.fd = listener, .events = POLLIN, .revents = 0};
        while (poll(&call, 1, 20) == 0) {
            if (stopped) {
                return -1;
            }
        }
        const int result = accept(listener, nullptr, nullptr);
        std::scoped_lock lock{mutex};
        if (result >= 0) {
#ifdef SO_NOSIGPIPE
            // The way of a Mac for MSG_NOSIGNAL
            const int no_signal = 1;
            setsockopt(result, SOL_SOCKET, SO_NOSIGPIPE, &no_signal, sizeof(no_signal));
#endif
            open.push_back(result);
            if (stopped) {
                shutdown(result, SHUT_RDWR);
            }
        }
        return result;
    }

    static bool Read(int socket, void* data, std::size_t size) {
        return size == 0 || recv(socket, data, size, MSG_WAITALL) == static_cast<ssize_t>(size);
    }
    static void Write(int socket, const void* data, std::size_t size) {
        static_cast<void>(send(socket, data, size, MSG_NOSIGNAL));
    }

    void Run() {
        const int calls = Accept(main);
        if (calls < 0) {
            return;
        }
        was_called = true;
        int results = -1;
        Artic::RequestPacket request;
        while (Read(calls, &request, sizeof(request))) {
            std::vector<Artic::RequestParameter> parameters(request.parameterCount);
            Read(calls, parameters.data(), parameters.size() * sizeof(parameters[0]));
            std::string name(request.method.data(),
                             strnlen(request.method.data(), request.method.size()));
            Artic::DataPacket answer;
            answer.requestID = request.requestID;
            if (name.starts_with('$')) {
                const std::map<std::string, std::string> simple{
                    {"$VERSION", "2"},
                    {"$MAXSIZE", "4096"},
                    {"$MAXPARAM", "8"},
                    {"$READY", "1"},
                    {"$PING", ""},
                    {"$STOP", ""},
                    {"$PORTS", std::to_string(worker_port)},
                };
                const std::string& text = simple.at(name);
                std::memcpy(answer.dataRaw, text.data(), text.size());
                Write(calls, &answer, sizeof(answer));
                continue;
            }
            if (results < 0) {
                results = Accept(worker);
            }
            if (name == "System_GetSystemFile") {
                name += fmt::format(" {}", static_cast<int>(parameters[0].data[0]));
            }
            requests.push_back(name);
            Buffers buffers = FindAnswer(name, parameters);
            if (name == broken && how == How::HangsUp) {
                shutdown(calls, SHUT_RDWR);
                shutdown(results, SHUT_RDWR);
                return;
            }
            if (name == broken && how == How::SendsLess) {
                buffers[0].pop_back();
            }
            if (buffers.empty() || (name == broken && how == How::Refuses)) {
                answer.resp.articResult = Artic::ResponseMethod::ArticResult::METHOD_ERROR;
                Write(results, &answer, sizeof(answer));
                continue;
            }
            std::vector<u8> data;
            for (u32 i = 0; i < buffers.size(); ++i) {
                const std::array<u32, 2> header{i, static_cast<u32>(buffers[i].size())};
                const auto* const bytes = reinterpret_cast<const u8*>(header.data());
                data.insert(data.end(), bytes, bytes + sizeof(header));
                data.insert(data.end(), buffers[i].begin(), buffers[i].end());
            }
            answer.resp.articResult = Artic::ResponseMethod::ArticResult::SUCCESS;
            answer.resp.methodResult = 0;
            answer.resp.bufferSize = static_cast<int>(data.size());
            Write(results, &answer, sizeof(answer));
            if (name == broken && how == How::HangsUpHalfway) {
                Write(results, data.data(), data.size() / 2);
                shutdown(calls, SHUT_RDWR);
                shutdown(results, SHUT_RDWR);
                return;
            }
            Write(results, data.data(), data.size());
        }
    }

    Buffers FindAnswer(const std::string& name,
                       const std::vector<Artic::RequestParameter>& parameters) const {
        const auto answer = answers.find(name);
        if (answer == answers.end()) {
            return {};
        }
        if (name != "Process_ReadCode") {
            return answer->second;
        }
        s32 from;
        s32 size;
        std::memcpy(&from, parameters[0].data, sizeof(from));
        std::memcpy(&size, parameters[1].data, sizeof(size));
        const auto begin = answer->second[0].begin() + from;
        return {std::vector<u8>(begin, begin + size)};
    }

    int main = -1;
    int worker = -1;
    u16 worker_port = 0;
    std::mutex mutex;
    std::vector<int> open;
    std::atomic<bool> stopped = false;
    std::thread thread;
};

template <typename T>
std::vector<u8> BytesOf(const T& value) {
    const auto* const bytes = reinterpret_cast<const u8*>(&value);
    return {bytes, bytes + sizeof(T)};
}

std::vector<u8> ReadAll(const std::string& path) {
    FileUtil::IOFile file{path, "rb"};
    std::vector<u8> data(file.IsOpen() ? file.GetSize() : 0);
    file.ReadBytes(data.data(), data.size());
    return data;
}

void WriteAll(const std::string& path, std::span<const u8> data) {
    FileUtil::CreateFullPath(path);
    FileUtil::IOFile{path, "wb"}.WriteBytes(data.data(), data.size());
}

/// The one-time data of a console that never existed, signed by a root that is made up, too
std::vector<u8> MakeOTP(const HW::ECC::PrivateKey& root, u32 device_id) {
    FileSys::OTP::OTPBin otp{};
    otp.body.magic = FileSys::OTP::otp_magic;
    otp.body.device_id = device_id;
    otp.body.otp_version = 5;
    otp.body.ctcert.expiry_date = 1234;
    const auto key = HW::ECC::GenerateKeyPair().first;
    static_assert(sizeof(key.x) <= sizeof(otp.body.ctcert.priv_key));
    std::ranges::copy(key.x, otp.body.ctcert.priv_key.end() - key.x.size());

    FileSys::Certificate certificate;
    std::array<u8, 0x40> issuer{};
    std::array<u8, 0x40> name{};
    std::memcpy(issuer.data(), "Nintendo CA - G3_NintendoCTR2prod", 33);
    const std::string text = fmt::format("CT{:08X}-00", device_id);
    std::memcpy(name.data(), text.data(), text.size());
    certificate.BuildECC(issuer, name, otp.body.ctcert.expiry_date,
                         HW::ECC::CreateECCPrivateKey(otp.body.ctcert.priv_key, true), {});
    const auto signature = HW::ECC::Sign(certificate.GetSignedData(), root);
    std::ranges::copy(signature.rs, otp.body.ctcert.signature.begin());
    CryptoPP::SHA256().CalculateDigest(otp.hash.data(), reinterpret_cast<const u8*>(&otp.body),
                                       sizeof(otp.body));
    return BytesOf(otp);
}

/// What is on our side: a console that was set up before, with a few system titles
class Ours : public Tests::OwnFolders {
public:
    Ours() {
        auto& values = Settings::values;
        values.graphics_api = Settings::GraphicsAPI::Software;
        values.use_cpu_jit = false;
        values.output_type = AudioCore::SinkType::Null;
        values.input_type = AudioCore::InputType::Null;
        values.region_value = 1;
        for (const auto& service_module : Service::service_module_map) {
            values.lle_modules.emplace(service_module.name, false);
        }
        Frontend::RegisterDefaultApplets(system);
        system.RegisterImageInterface(std::make_shared<Frontend::ImageInterface>());

        std::tie(root_private, root_public) = HW::ECC::GenerateKeyPair();
        WriteKeys(KeysText(root_public, true, false));
        HW::AES::InitKeys(true);
        HW::UniqueData::InvalidateSecureData();

        HW::UniqueData::SecureInfoA info{};
        info.body.region = 1; // The Americas
        info.body.serial_number = {'C', 'W', '1'};
        HW::UniqueData::LocalFriendCodeSeedB seed{};
        seed.body.friend_code_seed = 0x123456789;
        HW::UniqueData::MovableSedFull movable{};
        movable.body.sed.magic = HW::UniqueData::MovableSed::seed_magic;
        movable.body.sed.is_full = 1;
        theirs = {BytesOf(info), BytesOf(seed), BytesOf(movable), MakeOTP(root_private, 0x1234)};
        info.body.serial_number = {'C', 'W', '2'};
        seed.body.friend_code_seed = 0x987654321;
        ours = {BytesOf(info), BytesOf(seed), BytesOf(movable), MakeOTP(root_private, 0x1234)};

        Service::CFG::Module config{system}; // Writes its files
        config.SetCountryCode(49);
        config.UpdateConfigNANDSavegame();
    }
    ~Ours() {
        IgnoreSignatureKeys(false);
        auto& values = Settings::values;
        values.graphics_api = values.graphics_api.GetDefault();
        values.use_cpu_jit = values.use_cpu_jit.GetDefault();
        values.region_value = values.region_value.GetDefault();
        HW::UniqueData::InvalidateSecureData();
    }

    void WriteKeys(const std::string& text) const {
        const auto* const bytes = reinterpret_cast<const u8*>(text.data());
        WriteAll(FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) + "keys.txt",
                 {bytes, text.size()});
    }

    static std::array<std::string, 4> Paths() {
        return {HW::UniqueData::GetSecureInfoAPath(), HW::UniqueData::GetLocalFriendCodeSeedBPath(),
                HW::UniqueData::GetMovablePath(), HW::UniqueData::GetOTPPath()};
    }
    static std::string TitlePath(u64 id) {
        return Service::AM::GetTitlePath(Service::FS::MediaType::NAND, id) + "content/00000000.tmd";
    }
    std::vector<u64> OldTitles() const {
        const auto ids = Core::GetSystemTitleIds(Core::SystemTitleSet::Old3ds, 1);
        return {ids[0], ids[ids.size() / 2], ids.back()};
    }

    void PlaceFiles() const {
        const auto paths = Paths();
        for (std::size_t i = 0; i < paths.size(); ++i) {
            WriteAll(paths[i], ours[i]);
        }
        for (const u64 id : OldTitles()) {
            WriteAll(TitlePath(id), ours[0]);
        }
        HW::UniqueData::InvalidateSecureData();
    }

    /// Everything that must not change if something fails
    std::map<std::string, std::vector<u8>> Look() const {
        std::map<std::string, std::vector<u8>> files;
        for (const auto dir : {FileUtil::UserPath::NANDDir, FileUtil::UserPath::SysDataDir}) {
            const std::string root = FileUtil::GetUserPath(dir);
            for (const auto& entry : fs::recursive_directory_iterator{root}) {
                const std::string name = entry.path().generic_string();
                // A console makes saves of its own when it starts. Only that with its settings
                // counts.
                const bool is_other_save = name.find("/data/") != std::string::npos &&
                                           name.find("/00010017/") == std::string::npos;
                if (entry.is_regular_file() && !is_other_save && !name.ends_with(".metadata") &&
                    name.find("/dbs/") == std::string::npos) {
                    files[name.substr(root.size())] = ReadAll(name);
                }
            }
        }
        return files;
    }

    /// Says which files differ. Catch would print all of their bytes.
    bool HasSame(const std::map<std::string, std::vector<u8>>& before) const {
        const auto now = Look();
        bool same = true;
        for (const auto& [name, data] : now) {
            const auto old = before.find(name);
            if (old == before.end() || old->second != data) {
                same = false;
                UNSCOPED_INFO("Is new or has changed: " << name);
            }
        }
        for (const auto& [name, data] : before) {
            if (!now.contains(name)) {
                same = false;
                UNSCOPED_INFO("Is gone: " << name);
            }
        }
        return same;
    }

    ConsoleData Data() const {
        return {.files = theirs,
                .console_id = 0x1122334455667788,
                .random_id = 0x4242,
                .mac = {1, 2, 3, 4, 5, 6}};
    }

    void Fill(FakeConsole& console) const {
        const auto data = Data();
        auto ids = BytesOf(data.console_id);
        const auto random = BytesOf(data.random_id);
        ids.insert(ids.end(), random.begin(), random.end());
        ExHeader_Header header{};
        header.codeset_info.text = {.address = 0x100000, .num_max_pages = 2};
        header.codeset_info.ro.address = 0x102000;
        header.codeset_info.data.address = 0x102000;
        header.codeset_info.stack_size = 0x1000;
        header.arm11_system_local_caps.priority = 0x30;
        header.arm11_system_local_caps.resource_limit_category = 0;
        for (auto& descriptor : header.arm11_kernel_caps.descriptors) {
            descriptor = 0xFFFFFFFF;
        }
        auto short_header = BytesOf(header);
        short_header.resize(offsetof(ExHeader_Header, access_desc));
        auto nim = header;
        nim.arm11_system_local_caps.resource_limit_category = 3;
        // Each branches to itself
        std::vector<u8> code;
        for (int i = 0; i < 2 * 0x1000 / 4; ++i) {
            code.insert(code.end(), {0xFE, 0xFF, 0xFF, 0xEA});
        }
        console.answers = {
            {"System_ArticSetupVersion", {BytesOf(u32{2})}},
            {"Process_GetTitleID", {BytesOf(u64{0x000400000F70CD00})}},
            {"Process_GetExheader", {short_header}},
            {"Process_GetProductInfo", {BytesOf(Service::FS::FS_USER::ProductInfo{})}},
            {"Process_ReadCode", {code}},
            {"System_ReportDeviceID", {BytesOf(u32{0})}},
            {"System_GetSystemFile 0", {theirs[0]}},
            {"System_GetSystemFile 1", {theirs[1]}},
            {"System_GetSystemFile 2", {theirs[2]}},
            {"System_GetSystemFile 3", {theirs[3]}},
            {"System_GetSystemFile 4", {ids}},
            {"System_GetSystemFile 5", {BytesOf(data.mac)}},
            {"System_GetNIM", {BytesOf(nim), code}},
        };
    }

    Status Load(const FakeConsole& console, bool new_3ds = false) {
        return system.Load(window, fmt::format("articini{}://127.0.0.1:{}", new_3ds ? 'n' : 'o',
                                               console.main_port));
    }

    System& system = System::GetInstance();
    Tests::NoWindow window;
    HW::ECC::PrivateKey root_private;
    HW::ECC::PublicKey root_public;
    std::array<std::vector<u8>, 4> theirs;
    std::array<std::vector<u8>, 4> ours;
};

} // Anonymous namespace

TEST_CASE("Set Up System Files: the data of a console takes our place or nothing changes",
          "[fusion][setup]") {
    Ours world;
    const bool had_files = GENERATE(true, false);
    if (had_files) {
        world.PlaceFiles();
    }
    const auto before = world.Look();
    const auto data = world.Data();
    REQUIRE(IsUsable(data));

    const auto read_config = [&world] {
        Service::CFG::Module config{world.system};
        return std::make_pair(config.GetConsoleUniqueId(), config.GetMacAddress());
    };
    const auto ids_before = read_config();

    SECTION("It is kept") {
        {
            Service::CFG::Module config{world.system};
            Exchange exchange{config};
            REQUIRE(exchange.Write(data));
            exchange.Keep();
        }
        for (std::size_t i = 0; i < data.files.size(); ++i) {
            CHECK(ReadAll(world.Paths()[i]) == data.files[i]);
        }
        CHECK(read_config() ==
              std::make_pair(u64{0x1122334455667788}, std::string{"01:02:03:04:05:06"}));
        CHECK(HW::UniqueData::GetSecureInfoA().body.serial_number[2] == '1');
        CHECK(HW::UniqueData::IsFullConsoleLinked());
        CHECK(HW::UniqueData::GetCTCert().IsValid());
    }
    SECTION("A later step fails") {
        {
            Service::CFG::Module config{world.system};
            Exchange exchange{config};
            REQUIRE(exchange.Write(data));
            CHECK(world.Look() != before);
        }
        CHECK(world.HasSame(before));
        CHECK(read_config() == ids_before);
        CHECK(HW::UniqueData::GetSecureInfoA().IsValid() == had_files);
    }
    SECTION("One of the files cannot be written") {
        const auto broken = GENERATE(0, 1, 2, 3);
        INFO(broken);
        const std::string blocked = world.Paths()[broken] + ".new";
        fs::create_directories(blocked);
        {
            Service::CFG::Module config{world.system};
            Exchange exchange{config};
            CHECK_FALSE(exchange.Write(data));
        }
        CHECK(world.HasSame(before));
        CHECK(read_config() == ids_before);
    }
    SECTION("The MAC address cannot be written") {
        const std::string blocked =
            FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) + "/mac.txt.new";
        fs::create_directories(blocked);
        {
            Service::CFG::Module config{world.system};
            Exchange exchange{config};
            CHECK_FALSE(exchange.Write(data));
        }
        fs::remove(blocked);
        CHECK(world.HasSame(before));
        CHECK(read_config() == ids_before);
    }
}

TEST_CASE("Half of an answer from a console is none", "[fusion][setup]") {
    FakeConsole console;
    const std::vector<u8> data(3000, 7);
    console.answers = {{"First", {data}}, {"Second", {data}}};
    console.broken = "Second";
    console.how = FakeConsole::How::HangsUpHalfway;
    Network::ArticBase::Client client{"127.0.0.1", console.main_port};
    REQUIRE(client.Connect());

    auto first = client.NewRequest("First");
    const auto whole = client.Send(first);
    REQUIRE(whole.has_value());
    REQUIRE(whole->Succeeded());
    const auto buffer = whole->GetResponseBuffer(0);
    REQUIRE(buffer.has_value());
    REQUIRE(buffer->second == data.size());
    CHECK(std::memcmp(buffer->first, data.data(), data.size()) == 0);

    auto second = client.NewRequest("Second");
    const auto half = client.Send(second);
    CHECK_FALSE((half.has_value() && half->Succeeded()));
}

TEST_CASE("Set Up System Files: only data that the keys open is used", "[fusion][setup]") {
    Ours world;
    CHECK(IsUsable(world.Data()));
    for (std::size_t i = 0; i < 4; ++i) {
        INFO(i);
        auto data = world.Data();
        std::ranges::fill(data.files[i], u8{0});
        CHECK_FALSE(IsUsable(data));
    }
    auto data = world.Data();
    data.files[3][8] ^= 1; // Its hash does not fit any more
    CHECK_FALSE(IsUsable(data));
    // The certificate of somebody else
    data.files[3] = MakeOTP(HW::ECC::GenerateKeyPair().first, 0x1234);
    CHECK_FALSE(IsUsable(data));
}

TEST_CASE("The OTP of a console opens with what the player has", "[fusion][setup]") {
    using HW::UniqueData::LoadOTP;
    using LoadStatus = HW::UniqueData::SecureDataLoadStatus;
    Ours world;
    const std::string otp_path = HW::UniqueData::GetOTPPath();
    const std::string rom_path = HW::AES::GetBootromPath();

    // A boot ROM with nothing in it but a made-up key at the right place
    HW::AES::AESKey key;
    HW::AES::AESIV iv;
    std::ranges::generate(key, [n = u8{0x40}]() mutable { return n++; });
    std::ranges::generate(iv, [n = u8{0x80}]() mutable { return n++; });
    std::vector<u8> rom(0x10000);
    std::ranges::copy(key, rom.begin() + 0xD6E0);
    std::ranges::copy(iv, rom.begin() + 0xD6F0);
    const std::vector<u8> hidden_half(rom.begin() + 0x8000, rom.end());

    const std::vector<u8> open = MakeOTP(world.root_private, 0x1234);
    std::vector<u8> encrypted = open;
    CryptoPP::CBC_Mode<CryptoPP::AES>::Encryption{key.data(), key.size(), iv.data()}.ProcessData(
        encrypted.data(), encrypted.data(), encrypted.size());

    const auto look = [] {
        HW::UniqueData::InvalidateSecureData();
        const auto status = LoadOTP();
        CHECK(LoadOTP() == status); // Also the second time
        const bool is_there =
            status == LoadStatus::Loaded || status == LoadStatus::CannotValidateSignature;
        CHECK(HW::UniqueData::GetOTP().Valid() == is_there);
        CHECK(HW::UniqueData::GetCTCert().IsValid() == is_there);
        if (is_there) {
            CHECK(HW::UniqueData::GetOTP().GetDeviceID() == 0x1234);
        }
        return status;
    };
    const auto set_keys = [&](const std::string& text) {
        world.WriteKeys(text);
        HW::AES::InitKeys(true);
    };
    const auto root_text = [](const HW::ECC::PublicKey& root) {
        return ":ECC\nrootPublicXY=" + Hex(root.xy) + '\n';
    };
    const std::string no_otp_key = fmt::format(":AES\notpKey={0:032}\notpIV={0:032}\n", 0);

    // As in a fresh Fusion3DS: no keys at all
    set_keys(no_otp_key + root_text({}));
    fs::remove(otp_path);
    CHECK(look() == LoadStatus::NotFound);

    // GodMode9's otp_dec.mem needs nothing
    WriteAll(otp_path, open);
    CHECK(look() == LoadStatus::CannotValidateSignature);
    auto damaged = open;
    damaged[8] ^= 1;
    WriteAll(otp_path, damaged);
    CHECK(look() == LoadStatus::Invalid);

    // The encrypted one needs the player's boot9.bin, all of it or its hidden half
    WriteAll(otp_path, encrypted);
    CHECK(look() == LoadStatus::NoCryptoKeys);
    CHECK_FALSE(HW::UniqueData::OpensOTP(rom_path));
    for (const auto& dump : {rom, hidden_half}) {
        WriteAll(rom_path, dump);
        CHECK(HW::UniqueData::OpensOTP(rom_path));
        CHECK(look() == LoadStatus::CannotValidateSignature);
    }
    const std::vector<u8> open_half(rom.begin(), rom.begin() + 0x8000);
    WriteAll(rom_path, open_half);
    CHECK_FALSE(HW::UniqueData::OpensOTP(rom_path));
    CHECK(look() == LoadStatus::Invalid);
    WriteAll(rom_path, std::vector<u8>(100));
    CHECK_FALSE(HW::UniqueData::OpensOTP(rom_path));
    CHECK(look() == LoadStatus::NoCryptoKeys);

    // With the key for signatures, the certificate is checked as before
    WriteAll(rom_path, rom);
    set_keys(no_otp_key + root_text(world.root_public));
    CHECK(look() == LoadStatus::Loaded);
    set_keys(no_otp_key + root_text(HW::ECC::GenerateKeyPair().second));
    CHECK(look() == LoadStatus::IOError);

    // A keys file still works, without boot9.bin
    fs::remove(rom_path);
    set_keys(fmt::format(":AES\notpKey={}\notpIV={}\n", Hex(key), Hex(iv)) +
             root_text(world.root_public));
    CHECK(look() == LoadStatus::Loaded);

    // And the setup from a console asks only for what boot9.bin does not have
    set_keys("");
    const auto lacks = [](const char* name) {
        const auto missing = CheckKeys(false).missing;
        return std::ranges::find(missing, name) != missing.end();
    };
    CHECK((lacks("otpKey") && lacks("otpIV") && lacks("rootPublicXY")));
    WriteAll(rom_path, rom);
    CHECK((!lacks("otpKey") && !lacks("otpIV") && lacks("rootPublicXY")));
}

TEST_CASE("Set Up System Files: without the keys, nothing begins", "[fusion][setup]") {
    Ours world;
    world.PlaceFiles();
    FakeConsole console;
    world.Fill(console);
    const std::string keys = FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) + "keys.txt";

    const auto refuses = [&](bool new_3ds, const std::string& reason) {
        const auto before = world.Look();
        CHECK(world.Load(console, new_3ds) == Status::ErrorArticDisconnected);
        CHECK_THAT(world.system.GetStatusDetails(), ContainsSubstring(reason));
        CHECK_THAT(world.system.GetStatusDetails(), ContainsSubstring("Nothing was changed."));
        CHECK_FALSE(console.was_called);
        CHECK(world.HasSame(before));
    };

    SECTION("There is no file") {
        fs::remove(keys);
        refuses(false, keys);
    }
    SECTION("An entry is missing") {
        IgnoreSignatureKeys(true);
        world.WriteKeys(KeysText(world.root_public, false, true));
        refuses(true, "slot0x18KeyX, slot0x1BKeyX");
        CHECK(WhyNotPossible(false).empty());
    }
    SECTION("An editor on Windows wrote it") {
        IgnoreSignatureKeys(true);
        std::string text = KeysText(world.root_public, true, true);
        for (std::size_t i = 0; (i = text.find('\n', i)) != std::string::npos; i += 2) {
            text.insert(i, "\r");
        }
        world.WriteKeys(text);
        CHECK(WhyNotPossible(true).empty());
    }
#ifndef ENABLE_DEVELOPER_OPTIONS
    SECTION("This version takes no keys for signatures") {
        world.WriteKeys(KeysText(world.root_public, true, true));
        refuses(false, "This version of Fusion3DS cannot");
    }
#endif
}

TEST_CASE("Set Up System Files: it all comes over, or nothing changes", "[fusion][setup]") {
    Ours world;
    world.PlaceFiles();
    IgnoreSignatureKeys(true);
    // What a console writes at its first start is not the matter here
    static_cast<void>(world.system.GetStatusDetails());
    const auto before = world.Look();

    SECTION("It comes over") {
        FakeConsole console;
        world.Fill(console);
        REQUIRE(world.Load(console) == Status::Success);
        world.system.Shutdown();
        const auto paths = world.Paths();
        for (std::size_t i = 0; i < paths.size(); ++i) {
            CHECK(ReadAll(paths[i]) == world.theirs[i]);
        }
        Service::CFG::Module config{world.system};
        CHECK(config.GetConsoleUniqueId() == 0x1122334455667788);
        CHECK(config.GetMacAddress() == "01:02:03:04:05:06");
        for (const u64 id : world.OldTitles()) {
            CHECK_FALSE(FileUtil::Exists(world.TitlePath(id)));
        }
    }

    const auto fails = [&](const std::string& request, FakeConsole::How how,
                           const std::string& reason) {
        INFO(request << ' ' << static_cast<int>(how));
        FakeConsole console;
        world.Fill(console);
        console.broken = request;
        console.how = how;
        CHECK(world.Load(console) == Status::ErrorArticDisconnected);
        CHECK(std::ranges::find(console.requests, request) != console.requests.end());
        CHECK_THAT(world.system.GetStatusDetails(), ContainsSubstring(reason));
        CHECK(world.HasSame(before));
        CHECK(world.system.GetStatusDetails().empty() == reason.empty());
    };
    SECTION("The console refuses something") {
        fails("Process_GetExheader", FakeConsole::How::Refuses, "");
        fails("System_ReportDeviceID", FakeConsole::How::Refuses, "Nothing was changed.");
        for (int i = 0; i < 6; ++i) {
            fails(fmt::format("System_GetSystemFile {}", i), FakeConsole::How::Refuses,
                  "Nothing was changed.");
        }
        fails("System_GetNIM", FakeConsole::How::Refuses, "Nothing was changed.");
        fails("Process_ReadCode", FakeConsole::How::Refuses, "Nothing was changed.");
        fails("Process_GetProductInfo", FakeConsole::How::Refuses, "Nothing was changed.");
    }
    SECTION("Something is cut off") {
        fails("System_GetSystemFile 3", FakeConsole::How::SendsLess, "Nothing was changed.");
        fails("System_GetNIM", FakeConsole::How::SendsLess, "Nothing was changed.");
        fails("Process_ReadCode", FakeConsole::How::SendsLess, "Nothing was changed.");
    }
    SECTION("The connection breaks off") {
        fails("Process_ReadCode", FakeConsole::How::HangsUp, "Nothing was changed.");
    }
    SECTION("The country does not fit") {
        Service::CFG::Module{world.system}.SetCountryCode(49);
        FakeConsole console;
        world.Fill(console);
        auto info = world.theirs[0];
        info[0x100] = 0; // Japan
        console.answers["System_GetSystemFile 0"] = {info};
        CHECK(world.Load(console) == Status::ErrorArticDisconnected);
        CHECK_THAT(world.system.GetStatusDetails(), ContainsSubstring("country"));
        CHECK(world.HasSame(before));
    }
    SECTION("The drive takes nothing") {
        FakeConsole console;
        world.Fill(console);
        fs::create_directory(HW::UniqueData::GetMovablePath() + ".new");
        CHECK(world.Load(console) == Status::ErrorArticDisconnected);
        CHECK_THAT(world.system.GetStatusDetails(), ContainsSubstring("could not be written"));
        CHECK(world.HasSame(before));
    }
}

#endif // !_WIN32
