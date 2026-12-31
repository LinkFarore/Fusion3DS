// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <set>
#include <string_view>
#include <fmt/format.h>
#include <fmt/ranges.h>
#include "common/common_paths.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "core/file_sys/otp.h"
#include "core/hle/service/cfg/cfg.h"
#include "core/hw/aes/key.h"
#include "core/hw/unique_data.h"
#include "fusion/setup/console_setup.h"
#include "network/artic_base/artic_base_client.h"

namespace Fusion::Setup {

namespace {

constexpr std::size_t AesKeyLetters = 32;
constexpr std::size_t PointLetters = 120;

/// The public keys for tickets and lists of contents, programs and archives
constexpr std::array<const char*, 6> SignatureKeys{
    "esRootExp", "esRootMod", "accessDescExp", "accessDescMod", "ncchCfaExp", "ncchCfaMod",
};

constexpr std::array<u32, 3> IdBlocks{
    Service::CFG::ConsoleUniqueID1BlockID,
    Service::CFG::ConsoleUniqueID2BlockID,
    Service::CFG::ConsoleUniqueID3BlockID,
};
constexpr std::array<u32, 3> IdSizes{sizeof(u64), sizeof(u64), sizeof(u32)};

bool ignore_signature_keys = false;

std::string KeysPath() {
    return FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) + KEYS_FILE;
}

/// Where the player finds it
std::string KeysPlace() {
#ifdef ANDROID
    return "sysdata/" KEYS_FILE " in your user folder";
#else
    std::string path = KeysPath();
#ifdef _WIN32
    std::ranges::replace(path, '/', '\\');
#endif
    return path;
#endif
}

/// "slot0x2CKeyX", however its number is written
std::string SlotName(unsigned slot, char type) {
    return fmt::format("slot0x{:02X}Key{}", slot, type);
}

/// The names of all entries that can be read, in the way that the core reads them
std::set<std::string> ReadNames(std::istream& text) {
    std::set<std::string> names;
    std::string section;
    std::string line;
    while (std::getline(text, line)) {
        if (line.starts_with(':')) {
            section = line.substr(1);
            continue;
        }
        const std::size_t equals = line.find('=');
        if (line.starts_with('#') || equals == std::string::npos) {
            continue;
        }
        std::string name = line.substr(0, equals);
        const std::string_view value = std::string_view{line}.substr(equals + 1);
        const std::size_t letters =
            section == "AES" ? AesKeyLetters : (section == "ECC" ? PointLetters : 2);
        const bool is_known = section == "AES" || section == "RSA" || section == "ECC";
        if (!is_known || value.size() < letters ||
            !std::all_of(value.begin(), value.begin() + letters,
                         [](unsigned char letter) { return std::isxdigit(letter); })) {
            continue;
        }
        unsigned slot;
        char type;
        if (std::sscanf(name.c_str(), "slot0x%XKey%c", &slot, &type) == 2) {
            name = SlotName(slot, type);
        }
        names.insert(std::move(name));
    }
    return names;
}

std::optional<std::vector<u8>> ReadWhole(const std::string& path) {
    FileUtil::IOFile file(path, "rb");
    if (!file.IsOpen()) {
        return std::nullopt;
    }
    std::vector<u8> data(file.GetSize());
    if (file.ReadBytes(data.data(), data.size()) != data.size()) {
        return std::nullopt;
    }
    return data;
}

std::array<std::string, 4> FilePaths() {
    return {HW::UniqueData::GetSecureInfoAPath(), HW::UniqueData::GetLocalFriendCodeSeedBPath(),
            HW::UniqueData::GetMovablePath(), HW::UniqueData::GetOTPPath()};
}

} // Anonymous namespace

KeyCheck CheckKeys(std::istream& text, bool takes_signature_keys, bool new_3ds) {
    const auto names = ReadNames(text);
    KeyCheck check{.has_file = true};
    const auto need = [&](const std::string& name) {
        if (!names.contains(name)) {
            check.missing.push_back(name);
        }
    };
    // For the data of the console
    need("generatorConstant");
    need("otpKey");
    need("otpIV");
    need("rootPublicXY");
    // For Nintendo's servers. The finished key does as well as its two halves.
    if (!names.contains(SlotName(HW::AES::SSLKey, 'N'))) {
        need(SlotName(HW::AES::SSLKey, 'X'));
        need(SlotName(HW::AES::SSLKey, 'Y'));
    }
    // For the system files
    need(SlotName(HW::AES::TicketCommonKey, 'X'));
    need("common1");
    need(SlotName(HW::AES::NCCHSecure1, 'X'));
    need(SlotName(HW::AES::NCCHSecure2, 'X'));
    if (new_3ds) {
        need(SlotName(HW::AES::NCCHSecure3, 'X'));
        need(SlotName(HW::AES::NCCHSecure4, 'X'));
    }
    if (takes_signature_keys) {
        for (const char* name : SignatureKeys) {
            need(name);
        }
    } else {
        check.cannot_check_signatures = !std::ranges::all_of(
            SignatureKeys, [&names](const char* name) { return names.contains(name); });
    }
    return check;
}

KeyCheck CheckKeys(bool new_3ds) {
    auto text = HW::AES::GetKeysStream();
    auto check = CheckKeys(text, HW::AES::KeysFileCanHaveSignatureKeys(), new_3ds);
    // The boot9.bin of the console has these two as well
    if (HW::AES::GetBootromOTPKeyIV()) {
        std::erase_if(check.missing,
                      [](const std::string& name) { return name == "otpKey" || name == "otpIV"; });
    }
    // A build can have the keys in itself
    check.has_file = check.missing.empty() || FileUtil::Exists(KeysPath());
    check.cannot_check_signatures &= !ignore_signature_keys;
    return check;
}

std::string DescribeMissing(const KeyCheck& check, const std::string& keys_file) {
    if (check.IsComplete()) {
        return {};
    }
    std::string text = check.cannot_check_signatures
                           ? "This version of Fusion3DS cannot set up system files from a console. "
                             "Nothing was changed.\n\nThis is missing:"
                           : "The system files cannot be set up yet. Nothing was changed.\n\n"
                             "This is missing:";
    if (!check.has_file) {
        text += fmt::format("\n- A file with the keys of your own console. Fusion3DS comes with no "
                            "keys. It looks for the file here: {}",
                            keys_file);
    } else if (!check.missing.empty()) {
        text += fmt::format("\n- These entries in your keys file ({}): {}", keys_file,
                            fmt::join(check.missing, ", "));
    }
    if (check.cannot_check_signatures) {
        text +=
            "\n- The keys that tell whether a system file is really from Nintendo. This version "
            "does not take them from a keys file, so having one is not enough.";
    }
    return text;
}

std::string WhyNotPossible(bool new_3ds) {
    const auto check = CheckKeys(new_3ds);
    std::string text = DescribeMissing(check, KeysPlace());
    if (!text.empty()) {
        LOG_WARNING(HW,
                    "The system files cannot be set up. Keys file: {}, missing: {}, "
                    "signatures can be checked: {}",
                    check.has_file, fmt::join(check.missing, ", "), !check.cannot_check_signatures);
    }
    return text;
}

void IgnoreSignatureKeys(bool ignore) {
    ignore_signature_keys = ignore;
}

u8 ConsoleData::Region() const {
    HW::UniqueData::SecureInfoA info;
    std::memcpy(&info, files[0].data(), sizeof(info));
    return info.body.region;
}

std::optional<ConsoleData> Fetch(Network::ArticBase::Client& client) {
    using HW::UniqueData::MovableSed;
    using HW::UniqueData::MovableSedFull;
    constexpr std::array<std::size_t, 6> sizes{
        sizeof(HW::UniqueData::SecureInfoA),
        sizeof(HW::UniqueData::LocalFriendCodeSeedB),
        sizeof(MovableSedFull),
        sizeof(FileSys::OTP::OTPBin),
        sizeof(u64) + sizeof(u32),
        6,
    };
    ConsoleData data;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        auto request = client.NewRequest("System_GetSystemFile");
        request.AddParameterU8(static_cast<u8>(i));
        const auto response = client.Send(request);
        if (!response.has_value() || !response->Succeeded() || response->GetMethodResult() != 0) {
            LOG_ERROR(Loader, "The console did not send part {}", i);
            return std::nullopt;
        }
        const auto buffer = response->GetResponseBuffer(0);
        // The movable.sed of a console that was never used with an SD card is shorter
        const bool is_short = i == 2 && buffer && buffer->second == sizeof(MovableSed);
        if (!buffer || (buffer->second != sizes[i] && !is_short)) {
            LOG_ERROR(Loader, "Part {} of the console has the wrong size", i);
            return std::nullopt;
        }
        const auto* const bytes = static_cast<const u8*>(buffer->first);
        if (i < data.files.size()) {
            data.files[i].assign(bytes, bytes + buffer->second);
        } else if (i == 4) {
            std::memcpy(&data.console_id, bytes, sizeof(u64));
            std::memcpy(&data.random_id, bytes + sizeof(u64), sizeof(u32));
        } else {
            std::memcpy(data.mac.data(), bytes, data.mac.size());
        }
    }
    return data;
}

bool IsUsable(const ConsoleData& data) {
    HW::UniqueData::SecureInfoA info;
    HW::UniqueData::LocalFriendCodeSeedB seed;
    HW::UniqueData::MovableSed movable;
    std::memcpy(&info, data.files[0].data(), sizeof(info));
    std::memcpy(&seed, data.files[1].data(), sizeof(seed));
    std::memcpy(&movable, data.files[2].data(), sizeof(movable));
    const bool otp = HW::UniqueData::IsValidOTP(data.files[3]);
    if (!info.IsValid() || !seed.IsValid() || !movable.IsValid() || !otp) {
        LOG_ERROR(Loader,
                  "Usable: SecureInfo_A {}, LocalFriendCodeSeed_B {}, movable.sed {}, OTP {}",
                  info.IsValid(), seed.IsValid(), movable.IsValid(), otp);
        return false;
    }
    return true;
}

Exchange::Exchange(Service::CFG::Module& config_) : config{config_}, mac{config.GetMacAddress()} {
    for (std::size_t i = 0; i < IdBlocks.size(); ++i) {
        Block block{.id = IdBlocks[i], .value = std::vector<u8>(IdSizes[i])};
        if (config
                .GetConfigBlock(block.id, IdSizes[i], Service::CFG::AccessFlag::Global,
                                block.value.data())
                .IsSuccess()) {
            blocks.push_back(std::move(block));
        }
    }
}

bool Exchange::Write(const ConsoleData& data) {
    const auto paths = FilePaths();
    // The OTP comes last. A console does not count as linked without it.
    for (std::size_t i = 0; i < paths.size(); ++i) {
        const std::string& path = paths[i];
        std::optional<std::vector<u8>> old;
        if (FileUtil::Exists(path)) {
            old = ReadWhole(path);
            if (!old) {
                LOG_ERROR(Loader, "Could not read {}", path);
                return false;
            }
        }
        FileUtil::CreateFullPath(path);
        files.emplace_back(path, std::move(old));
        if (!FileUtil::ReplaceWhole(path, {data.files[i]})) {
            return false;
        }
    }
    changed_config = true;
    config.GetMacAddress() = Service::CFG::MacToString(data.mac);
    return config.SetConsoleUniqueId(data.random_id, data.console_id).IsSuccess() &&
           config.UpdateConfigNANDSavegame().IsSuccess() && config.SaveMacAddress();
}

Exchange::~Exchange() {
    if (!keep) {
        for (const auto& [path, old] : files) {
            bool is_back;
            if (old) {
                // It has the same size, so this can work on a full drive, where the first cannot
                is_back = FileUtil::ReplaceWhole(path, {*old}) ||
                          FileUtil::WriteStringToFile(
                              false, path,
                              std::string_view{reinterpret_cast<const char*>(old->data()),
                                               old->size()}) == old->size();
            } else {
                is_back = !FileUtil::Exists(path) || FileUtil::Delete(path);
            }
            if (!is_back) {
                LOG_CRITICAL(Loader, "Could not put {} back", path);
            }
        }
        if (changed_config) {
            for (const auto& [id, value] : blocks) {
                config.SetConfigBlock(id, static_cast<u32>(value.size()),
                                      Service::CFG::AccessFlag::Global, value.data());
            }
            config.UpdateConfigNANDSavegame();
            config.GetMacAddress() = mac;
            config.SaveMacAddress();
        }
    }
    // What was read before is read again
    if (!files.empty()) {
        HW::UniqueData::InvalidateSecureData();
    }
}

} // namespace Fusion::Setup
