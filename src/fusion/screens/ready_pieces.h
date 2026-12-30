// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include "common/common_types.h"
#include "fusion/screens/pieces.h"

namespace Fusion::Pieces {

/// The pieces that come with Fusion3DS for a game, so that players find something to start with.
/// Empty if there are none. They are only positions, nothing of the game itself.
Pages ReadyFor(u64 title_id);

} // namespace Fusion::Pieces
