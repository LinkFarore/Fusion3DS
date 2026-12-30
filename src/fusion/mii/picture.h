// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <vector>
#include "common/archives.h"
#include "common/common_types.h"
#include "core/hle/mii.h"
#include "fusion/mii/parts.h"

namespace Fusion::Miis {

struct PictureOptions {
    u32 width = 128;
    u32 height = 128;
    float turn = 0.0f; ///< In radians. Positive: the Mii looks to the right of the picture
    float zoom = 1.0f;
};

/// Red, green, blue and alpha of each pixel, from the upper left one on. Not multiplied by alpha.
struct DrawnPicture {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> pixels;
};

/// Draws head and shoulders of a Mii in front of nothing, much as the games do. No graphics card
/// is needed, and any values in `mii` are safe.
DrawnPicture DrawMii(const Parts& parts, const Mii::MiiData& mii, const PictureOptions& options);

} // namespace Fusion::Miis
