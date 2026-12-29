// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <span>
#include <vector>
#include "common/vector_math.h"
#include "fusion/gfx/screen_look.h"

/**
 * The same as host_shaders/screen_shrink.frag and screen_look.frag in plain C++, line by line. Slow
 * and only for tests, which compare what the graphics card draws with this.
 */
namespace Fusion::Look::Reference {

/// Colors from 0 to 1. The first row is the one with the texture coordinate v = 0.
struct Picture {
    u32 width = 0;
    u32 height = 0;
    std::vector<Common::Vec3f> pixels;

    Picture() = default;
    Picture(u32 width_, u32 height_) : width{width_}, height{height_}, pixels(width_ * height_) {}

    Common::Vec3f& At(u32 x, u32 y) {
        return pixels[y * width + x];
    }
    /// Outside of the picture, the pixel at its edge.
    const Common::Vec3f& At(s32 x, s32 y) const;
    /// What a sampler that repeats the edge returns.
    Common::Vec3f Sample(f32 u, f32 v, bool is_linear = true) const;
};

/// What screen_shrink.frag draws. Rounded to 8 bits, as in a texture with RGBA8.
Picture Shrink(const Picture& from, const ShrinkBlock& block);

/// The small picture with all its levels. None if the look needs none.
std::vector<Picture> ShrinkAll(const Picture& screen, const ShownScreen& shown, u32 levels);

/// What screen_look.frag draws at the texture coordinates u and v, not rounded.
Common::Vec3f Shade(const LookBlock& block, const Picture& screen, std::span<const Picture> shrunk,
                    f32 u, f32 v, bool is_linear = true);

/// The whole screen as it is shown, upright. `screen` is turned as in the console's memory: its
/// first column is the top of the screen when `texcoords` is {0, 0, 1, 1} with bottom = 0.
Picture Draw(const ScreenLook& look, const Picture& screen, const ShownScreen& shown,
             bool is_linear = true);

} // namespace Fusion::Look::Reference
