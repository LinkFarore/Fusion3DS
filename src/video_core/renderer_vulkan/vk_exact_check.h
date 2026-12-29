// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "common/common_types.h"
#include "common/vector_math.h"
#include "video_core/pica/regs_pipeline.h"
#include "video_core/pica_types.h"

namespace Vulkan {

class Instance;

/// What CheckExactPositions found.
struct ExactCheck {
    struct Group {
        std::string name;      ///< What the program does, like "Add"
        u32 compared = 0;      ///< How many positions there were
        u32 different = 0;     ///< How many of them the graphics card has elsewhere
        bool is_needed = true; ///< Whether a difference counts
        std::string example;   ///< The first difference
    };
    std::vector<Group> groups; ///< Positions that were read back
    std::vector<Group> meshes; ///< Pixels of meshes that both draw, which finds what others miss
    std::string problem;       ///< Why there is no answer, if there is none

    /// Of the groups that count
    u32 Compared() const;
    u32 Different() const;
    bool Passed() const {
        return problem.empty() && Compared() != 0 && Different() == 0;
    }
    /// One line for each group
    std::string Describe() const;
};

/**
 * Tells whether the graphics card puts the corners exactly where the processor puts them.
 *
 * It runs small vertex shaders on both, with all that positions are made of, and compares all bits.
 * Then it draws meshes, first with the shader of a game and then with what the processor has made,
 * and the other way around. The second one only draws where it has exactly the depth of the first
 * one, so a corner that is elsewhere leaves a hole.
 *
 * With `exact` false, it checks the shaders that games have otherwise. They fail on most cards.
 * Takes less than a second, and waits for the card. `submit_mutex` is the one of the scheduler.
 */
ExactCheck CheckExactPositions(const Instance& instance, std::mutex& submit_mutex,
                               bool exact = true);

/// The same for the renderer, which starts again whenever a state is loaded: it is only checked
/// once for each graphics card. Tells the log about it.
bool HasExactPositions(const Instance& instance, std::mutex& submit_mutex);

/// Reads an attribute of a vertex as the graphics card gives it to a vertex shader.
Common::Vec4<Pica::f24> LoadAttribute(const Instance& instance,
                                      Pica::PipelineRegs::VertexAttributeFormat type, u32 size,
                                      const u8* data);

} // namespace Vulkan
