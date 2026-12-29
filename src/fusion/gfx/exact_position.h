// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>

#include "common/common_types.h"
#include "video_core/pica/shader_setup.h"

namespace Pica {
struct RegsInternal;
} // namespace Pica

namespace Fusion {

/**
 * Tells which numbers of a game's vertex shader are the same on the graphics card and on the
 * processor. With exact shaders (ExtraVSConfig::exact) the card adds and multiplies as the
 * processor does. The last bits of a reciprocal, a square root, a power and a logarithm are still
 * up to the card, and so is everything that is made from them.
 *
 * Returns one bit for each part of the 16 output registers, x of the first one in bit 0. A bit that
 * is set stands for a number that is the same. Returns nothing when the program cannot be
 * followed, or when its way depends on such a number.
 */
std::optional<u64> ExactOutputs(const Pica::ProgramCode& program, const Pica::SwizzleData& swizzles,
                                u32 entry);

/// True when all four parts of the position come from registers that ExactOutputs knows as the
/// same.
bool IsPositionExact(const Pica::RegsInternal& regs, u64 exact_outputs);

} // namespace Fusion
