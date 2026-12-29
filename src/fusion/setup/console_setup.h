// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <istream>
#include <optional>
#include <string>
#include <vector>
#include "common/common_types.h"

namespace Network::ArticBase {
class Client;
}
namespace Service::CFG {
class Module;
}

/// File > Set Up System Files: what a console sends, and what has to be there first. Nothing is
/// written before everything has come over, and nothing of ours is lost if something fails.
namespace Fusion::Setup {

/// What is missing in the keys file
struct KeyCheck {
    bool has_file = false;
    /// By their names in the file
    std::vector<std::string> missing;
    /// The keys for Nintendo's signatures are not there, and this build takes none from the file.
    /// Without them, no system file can be installed.
    bool cannot_check_signatures = false;

    bool IsComplete() const {
        return has_file && missing.empty() && !cannot_check_signatures;
    }
};

/// `text` is what Fusion3DS uses of the keys file. `takes_signature_keys` is whether that can have
/// the keys for signatures.
KeyCheck CheckKeys(std::istream& text, bool takes_signature_keys, bool new_3ds);
KeyCheck CheckKeys(bool new_3ds);

/// For the player. Empty if nothing is missing.
std::string DescribeMissing(const KeyCheck& check, const std::string& keys_file);

/// Why the setup cannot begin, for the player. Empty if it can. Changes nothing.
std::string WhyNotPossible(bool new_3ds);

/// Only for tests: they have a stand-in for the console, but no keys for signatures.
void IgnoreSignatureKeys(bool ignore);

/// What is unique to a console, as it comes over the network
struct ConsoleData {
    /// SecureInfo_A, LocalFriendCodeSeed_B, movable.sed and otp.bin
    std::array<std::vector<u8>, 4> files;
    u64 console_id = 0;
    u32 random_id = 0;
    std::array<u8, 6> mac{};

    u8 Region() const;
};

/// Everything, or nothing if a part did not come.
std::optional<ConsoleData> Fetch(Network::ArticBase::Client& client);

/// Whether the keys of the player open it
bool IsUsable(const ConsoleData& data);

/// Puts the data of a console in place of ours. Without Keep, all of ours is put back at the end.
class Exchange {
public:
    explicit Exchange(Service::CFG::Module& config);
    ~Exchange();

    Exchange(const Exchange&) = delete;
    Exchange& operator=(const Exchange&) = delete;

    /// Returns false if something could not be written.
    [[nodiscard]] bool Write(const ConsoleData& data);
    void Keep() {
        keep = true;
    }

private:
    struct Block {
        u32 id;
        std::vector<u8> value;
    };

    Service::CFG::Module& config;
    bool keep = false;
    bool changed_config = false;
    std::vector<Block> blocks;
    std::string mac;
    /// Without a value, there was no file.
    std::vector<std::pair<std::string, std::optional<std::vector<u8>>>> files;
};

} // namespace Fusion::Setup
