// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include "common/string_util.h"
#include "core/frontend/applets/mii_selector.h"
#include "fusion/mii/choices.h"

namespace Fusion::Miis {

Choices ChoicesFor(const Frontend::MiiSelectorConfig& config,
                   const std::vector<Frontend::StoredMii>& stored) {
    const auto& allowed = config.allowed_miis;
    // A game that allows none of the 100 places has not filled in the list.
    const bool has_list = std::ranges::find(allowed, true) != allowed.end();

    Choices choices;
    bool has_first = false;
    for (const auto& [slot, mii] : stored) {
        const bool is_allowed = !has_list || (slot < allowed.size() && allowed[slot]);
        const bool is_wanted = is_allowed && slot == config.initially_selected_mii_index;
        if (is_wanted || (is_allowed && !has_first)) {
            choices.first = choices.list.size();
            has_first = true;
        }
        choices.list.push_back({.mii = mii,
                                .name = Common::UTF16BufferToUTF8(mii.mii_name),
                                .is_standard = false,
                                .is_allowed = is_allowed});
    }
    if (!has_first) {
        choices.first = choices.list.size();
    }
    choices.list.push_back(
        {.mii = HLE::Applets::MiiSelector::GetStandardMiiResult().selected_mii_data,
         .name = {},
         .is_standard = true,
         .is_allowed = true});
    return choices;
}

Choices ChoicesFor(const Frontend::MiiSelectorConfig& config) {
    return ChoicesFor(config, Frontend::LoadStoredMiis());
}

} // namespace Fusion::Miis
