// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>

namespace Vulkan {

/**
 * With "Fewer freezes", the processor runs the vertex shader of a draw while the graphics driver
 * still makes the pipeline for it. What draws the result is a pipeline with a small vertex shader,
 * and many things share it.
 *
 * One rule makes this safe: such a draw has the same corners in the same order as on the graphics
 * card, and each one has the same position, bit for bit. So it covers the same pixels with the same
 * depth, and the other draws of a picture can be made either way. vk_exact_check.h asks the card
 * whether it keeps to this, and fusion/gfx/exact_position.h asks the shader of each draw.
 */
struct ProcessorFirstTest {
    /// If set, it decides for each draw that the processor could make whether it does.
    std::function<bool()> choice;
    /// Leaves out what makes the positions equal, so that a test can fail.
    bool is_careless = false;
    /// Goes the way that is only for NVIDIA's driver.
    bool is_like_nvidia = false;
};
extern ProcessorFirstTest processor_first_test; ///< Only tests change it

} // namespace Vulkan
