// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>
#include "common/common_types.h"
#include "fusion/gfx/motion.h"
#include "video_core/pica/pica_core.h"

namespace VideoCore {
class GPU;
}

namespace Fusion::Scene {

/// A vertex or geometry shader's code. Draws of one frame share it.
struct Program {
    Pica::ProgramCode code;
    Pica::SwizzleData swizzle;
    u32 code_size;
    u32 swizzle_size;
    u64 hash;
};

/// The lookup tables a draw uses. They change rarely, so draws share them.
struct Tables {
    Pica::PicaCore::Lighting lighting;
    Pica::PicaCore::ProcTex proctex;
    Pica::PicaCore::Fog fog;
};

/// Where a draw's vertices are in its frame's `data`. Games write over them in the next frame.
struct Vertices {
    u32 begin = 0;
    u32 size = 0;  ///< 0 when they are not known
    u32 first = 0; ///< The lowest index the draw uses
    u32 count = 0;
    u32 indices = 0;
    u32 index_size = 0;
    u64 hash = 0;                  ///< Of what the vertices and indices are
    std::array<u32, 12> loaders{}; ///< Where the vertices of each loader start, from `begin`
};

/// Everything the GPU works from when it draws, except textures.
struct Draw {
    Pica::RegsInternal regs;
    std::shared_ptr<const Program> vs;
    std::shared_ptr<const Program> gs;
    std::shared_ptr<const Tables> tables;
    Pica::Uniforms vs_uniforms;
    Pica::Uniforms gs_uniforms;
    Pica::AttributeBuffer default_attributes;
    Pica::PicaCore::ImmediateModeState immediate;
    Vertices vertices;
    enum class Kind { Arrays, Elements, Immediate } kind;
    u32 pass = 0;         ///< Counts the targets the frame drew to before this draw
    u64 key = 0;          ///< What is drawn and how: the same for one object in every frame
    u64 same_key = 0;     ///< The same with what the shape is
    u64 any_pass_key = 0; ///< `same_key` without the pass
    u64 content_key = 0;  ///< The same shape and textures, wherever the shape is
    u64 object_key = 0;   ///< The same without the pass
    u64 list_key = 0;     ///< The same without the length, as a list of particles grows and shrinks
    u64 loose_key = 0;    ///< The same without addresses, which some games change every frame, but
                          ///< with how it mixes its colors
};

/// One step of a frame. `draw` is an index into the frame's draws.
struct Step {
    enum class Kind { Draw, Fill, Transfer } kind;
    u32 draw = 0;
    Pica::MemoryFillConfig fill{};
    Pica::DisplayTransferConfig transfer{};
};

/// What the GPU did between two pictures for the top screen. The last step shows the picture.
struct Frame {
    std::vector<Step> steps;
    std::vector<Draw> draws;
    std::vector<u8> data; ///< Vertices and indices of all draws
};

struct Picture {
    u32 width = 0;
    u32 height = 0;
    std::vector<u8> pixels; ///< RGBA
};

/// For each draw of the newer frame, the draw of the older one that shows the same object.
struct Matches {
    std::vector<std::optional<u32>> older;
    /// What the older draw's uniforms would be with its items in the newer draw's order. Only for
    /// draws whose items changed places.
    std::unordered_map<u32, Pica::Uniforms> reordered;
    /// How much of each draw may be moved. What jumps from one place to another may not.
    enum class Blend : u8 { Nothing, Values, Everything };
    std::vector<Blend> blend;
    u32 exact = 0;
    u32 loose = 0;
    u32 jumps = 0;
    bool cut = false; ///< The two pictures show different places, so nothing belongs between them
};

Matches Match(const Frame& older, const Frame& newer, MotionCheck& motion);

/// Whether a transfer's result holds the picture at `address`. Some games make a larger one and
/// show a part of it.
bool Holds(const Pica::DisplayTransferConfig& transfer, PAddr address);

/// Which steps have to be done again to draw a frame again. Nothing when that would give another
/// picture, because the frame draws over something of an earlier one that it uses, like a motion
/// blur that keeps adding the last picture.
std::optional<std::vector<bool>> StepsToRepeat(const Frame& frame);

/**
 * Records what the GPU is told to draw. A recorded frame can be drawn again, and with the frame
 * before it, at any moment between the two.
 */
class Recorder {
public:
    explicit Recorder(VideoCore::GPU& gpu);
    ~Recorder();

    using FrameHandler = std::function<void(std::shared_ptr<const Frame>)>;

    /// Called right after the GPU has made a new picture for the top screen, before the game goes
    /// on.
    void SetFrameHandler(FrameHandler handler) {
        on_frame = std::move(handler);
    }

    void OnDraw(Pica::PicaCore& pica, Draw::Kind kind);
    void OnFill(const Pica::MemoryFillConfig& config);
    /// Called when the game shows a picture on the top screen, for the left eye.
    void OnShow(PAddr address);
    void OnTransfer(const Pica::DisplayTransferConfig& config);

    Matches Match(const Frame& older, const Frame& newer) {
        return Scene::Match(older, newer, motion);
    }

    /// Reads the picture a frame's last step made.
    Picture ReadPicture(const Frame& frame) const;

    /// Draws `newer` again with every matched object moved to `position`, where 0 is where it was
    /// in `older` and 1 where it is in `newer`. Memory holds the result afterwards.
    void DrawBetween(const Frame& older, const Frame& newer, const Matches& matches,
                     float position);

private:
    /// Forgets the steps so far when no picture comes of them, like while a video plays.
    void LimitSteps();
    std::shared_ptr<const Program> Share(Pica::ShaderSetup& setup,
                                         std::shared_ptr<const Program>& last);
    void KeepVertices(Draw& draw);
    /// `older` is the same object in the picture before, or `draw` itself to draw it as it was.
    void Replay(const Frame& older_frame, const Draw& older, const Pica::Uniforms& older_uniforms,
                const Frame& frame, const Draw& draw, Matches::Blend blend, float position);

    VideoCore::GPU& gpu;
    MotionCheck motion;
    FrameHandler on_frame;
    std::shared_ptr<Frame> current;
    std::shared_ptr<const Program> last_vs;
    std::shared_ptr<const Program> last_gs;
    std::shared_ptr<const Tables> last_tables;
    /// Where the game keeps the pictures it shows. It draws one while it shows another.
    std::array<PAddr, 4> shown{};
    std::size_t next_shown = 0;
    bool replaying = false;
    bool incomplete = false;               ///< Steps of the current frame were forgotten
    const Tables* loaded_tables = nullptr; ///< While replaying
};

} // namespace Fusion::Scene
