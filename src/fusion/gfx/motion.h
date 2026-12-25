// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include <unordered_map>
#include <vector>
#include "common/common_types.h"
#include "video_core/pica/shader_setup.h"

namespace Pica {
class ShaderEngine;
}

namespace Fusion::Scene {

struct Draw;
struct Frame;
struct Matches;
struct Program;

/// Values part of the way from `older` to `newer`.
Common::Vec4<Pica::f24> Between(const Common::Vec4<Pica::f24>& older,
                                const Common::Vec4<Pica::f24>& newer, float position);
Pica::Uniforms Between(const Pica::Uniforms& older, const Pica::Uniforms& newer, float position);

/// The vertices of `newer` with every value moved to `position` between those of `older` and its
/// own. Nothing when they are the same, or when the two do not hold the same shape.
std::vector<u8> BlendVertices(const Frame& older_frame, const Draw& older, const Frame& newer_frame,
                              const Draw& newer, float position);

/**
 * Looks at where matched objects are on the screen in both pictures, by running the game's vertex
 * shader for some of their triangles. An object that jumps was not moving, so nothing should be
 * drawn on the way: a menu that opens, a letter that becomes another, the view from another place.
 */
class MotionCheck {
public:
    MotionCheck();
    ~MotionCheck();

    /// Marks what must not be blended.
    void Run(const Frame& older, const Frame& newer, Matches& matches);

private:
    /// What of an object would be moved. `ValuesOnly` is for one whose vertices changed too.
    enum class Way { SameVertices, ValuesOnly, Everything };
    enum class Motion { Hidden, Smooth, OtherPicture, Jumps };

    Pica::ShaderSetup& SetupFor(const Draw& draw);
    /// `deep_length` becomes how many pixels an object with depth moved.
    Motion Judge(const Frame& older_frame, const Draw& older, const Pica::Uniforms& older_uniforms,
                 const Frame& newer_frame, const Draw& newer, Way way, float& deep_length);
    /// The older uniforms, but with the newer ones where they only choose the part of a texture.
    Pica::Uniforms KeepPicture(const Pica::Uniforms& older, const Frame& frame, const Draw& draw);

    std::unique_ptr<Pica::ShaderEngine> engine;
    std::unordered_map<u64, std::unique_ptr<Pica::ShaderSetup>> setups;
};

} // namespace Fusion::Scene
