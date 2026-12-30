// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>
#include <vector>
#include "common/archives.h"
#include "core/hle/mii.h"

namespace Frontend {
struct MiiSelectorConfig;
struct StoredMii;
} // namespace Frontend

namespace Fusion::Miis {

struct Choice {
    Mii::MiiData mii{};
    std::string name;
    bool is_standard = false; ///< Not one of the player's. Its name is for the page to say
    bool is_allowed = true;   ///< A game can leave out some, such as those that it already has
};

/// What to show when a game asks for a Mii.
struct Choices {
    std::vector<Choice> list; ///< Never empty. The standard Mii is the last one
    std::size_t first = 0;    ///< The one to mark. It is allowed
};

Choices ChoicesFor(const Frontend::MiiSelectorConfig& config,
                   const std::vector<Frontend::StoredMii>& stored);

/// With those that are on the console now.
Choices ChoicesFor(const Frontend::MiiSelectorConfig& config);

} // namespace Fusion::Miis
