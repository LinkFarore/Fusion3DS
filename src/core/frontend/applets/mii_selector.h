// Copyright 2018 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>
#include "core/hle/applets/mii_selector.h"

namespace Frontend {

/// Default English button text mappings. Frontends may need to copy this to internationalize it.
constexpr char MII_BUTTON_OKAY[] = "Ok";
constexpr char MII_BUTTON_CANCEL[] = "Cancel";

/// Configuration that's relevant to frontend implementation of applet. Anything missing that we
/// later learn is needed can be added here and filled in by the backend HLE applet
struct MiiSelectorConfig {
    bool enable_cancel_button;
    std::string title;
    u32 initially_selected_mii_index;
    /// Fusion3DS: by their place in the list of the console. All false if the game does not care
    std::array<bool, 100> allowed_miis{};
};

struct MiiSelectorData {
    u32 return_code;
    Mii::MiiData mii;
};

class MiiSelector {
public:
    virtual ~MiiSelector() = default;
    virtual void Setup(const MiiSelectorConfig& config_) {
        config = MiiSelectorConfig(config_);
    }

    const MiiSelectorData& ReceiveData() const {
        return data;
    }

    /**
     * Stores the data so that the HLE applet in core can
     * send this to the calling application
     */
    void Finalize(u32 return_code, Mii::MiiData mii);

protected:
    MiiSelectorConfig config;
    MiiSelectorData data;
};

/// Fusion3DS: a Mii with its place in the list of the console, from 0 to 99
struct StoredMii {
    u32 slot;
    Mii::MiiData mii;
};
std::vector<StoredMii> LoadStoredMiis();

class DefaultMiiSelector final : public MiiSelector {
public:
    void Setup(const MiiSelectorConfig& config) override;
};

} // namespace Frontend
