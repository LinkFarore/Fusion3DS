// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <optional>
#include <vector>
#include "common/common_types.h"
#include "common/settings.h"
#include "fusion/gfx/sun.h"
#include "video_core/pica/regs_framebuffer.h"
#include "video_core/pica/regs_rasterizer.h"

namespace Pica {
class PicaCore;
}

namespace Fusion {

/// What the shader needs to find the place of each pixel in the scene. Its layout is that of the
/// uniforms in host_shaders/ambient_occlusion.frag.
struct OcclusionView {
    /// How the depth buffer's values come from the distance: value = x + y / distance, or
    /// value = x * distance + y if z is not 0. w is how dark the shade is.
    std::array<float, 4> depth{};
    /// How far the picture reaches to its sides at a distance of 1, and how large the area around a
    /// pixel is that is looked at, as a part of the picture.
    std::array<float, 4> lens{};
    /// Fog hides the shade as well: all of it is seen up to the distance x, and a part of z from
    /// the distance y on. w is how bright the rim light is.
    std::array<float, 4> fog{};
    /// x is how far apart two values in the depth buffer are. The rest is not used.
    std::array<float, 4> exact{};
};

/**
 * Darkens corners and the places where things touch, where less light gets to (ambient occlusion),
 * and brightens the edges of things that stand in front of others (rim light).
 * A scene is shaded when it is complete, right before the menus are drawn over it or its picture
 * is used. Games also draw flat things in the middle of a scene. How much the picture before had
 * tells whether the scene is complete.
 */
class Occlusion {
public:
    /// A point's depth is slope + base / distance. All that a camera sees has this in common, also
    /// models that are stretched, whose angle of view cannot be measured.
    struct Camera {
        float slope = 0.0f;
        float base = 0.0f;
    };

    /// Half the picture's height and width at a distance of 1, or 0 if they cannot be measured
    struct Lens {
        std::array<float, 2> size{};
        std::array<float, 2> shift{}; ///< Of the picture's middle, in parts of the size
        u64 vertices = 0;             ///< Of the draws that have it. 0 if it is up or down.
    };

    /// Finds out how the camera of the next draw sees, from where the vertex shader puts vertices.
    static std::optional<Camera> FindCamera(Pica::PicaCore& pica, bool is_indexed, Lens& lens);

    /// Called before each draw. `is_scene` and `is_flat` say what is known about it.
    void OnDraw(Pica::PicaCore& pica, bool is_indexed, bool is_scene, bool is_flat);

    /// How the draw that OnDraw was last called for goes into a shadow map, if it throws a shadow
    const std::optional<ShadowCaster>& Caster() const {
        return caster;
    }

    /// Called before a part of memory is copied or cleared. When `is_new` is set, what is drawn
    /// there afterwards is another scene.
    void OnUse(Pica::PicaCore& pica, PAddr begin, PAddr end, bool is_new);

private:
    struct Range {
        PAddr begin = 0;
        PAddr end = 0;

        bool Overlaps(PAddr other_begin, PAddr other_end) const {
            return begin < other_end && other_begin < end;
        }
    };

    /// How much was drawn
    struct Amount {
        u64 all = 0;
        u64 solid = 0; ///< Of what writes the depth. The rest is mostly smoke, light and water.
    };

    /// How a draw puts its depth into the buffer. Decals are often moved a little nearer.
    struct DepthPlace {
        u32 range = 0;
        u32 offset = 0;
        bool by_distance = false;

        bool operator==(const DepthPlace&) const = default;
    };

    /// What was drawn to one place of one buffer. Some games put the pictures for both eyes into
    /// the same buffer.
    struct Scene {
        PAddr color = 0;
        u32 corner = 0;
        Range color_range;
        Range depth_range;
        bool shaded = false;
        bool used = false;       ///< It was drawn somewhere, so it is complete
        bool is_helper = false;  ///< The game reads it to find the outlines in another picture
        bool was_helper = false; ///< It was so in the picture before
        u32 vertices = 0;        ///< Of the largest draw
        Camera camera;
        std::array<Lens, 6> lenses{};
        Amount drawn;
        Amount expected;        ///< What the picture before had
        u64 expected_menus = 0; ///< What its menus began with, or 0
        u64 before_flat = 0;    ///< How much there was when the last flat thing was drawn
        u64 last_flat = 0;      ///< The first flat thing of those that were drawn then
        u32 flat_places = 0;    ///< How often flat things came after others
        Pica::FramebufferRegs framebuffer{};
        Pica::RasterizerRegs rasterizer{};
        u32 fog_vertices = 0; ///< Of the largest draw in fog
        bool fog_flip = false;
        std::array<float, 129> fog{}; ///< How much is seen at each depth

        std::vector<Sun::Object> objects; ///< What the sun needs to know
        std::vector<DepthPlace> depth_places;
        std::optional<u32> casters; ///< Which of the two places for shadow casters it has
        u64 casters_since = 0;
        bool has_no_sun = false; ///< Another scene needed the place
        Settings::Sun sun;       ///< It cannot change before the scene is complete.
    };

    static bool IsMostOf(u64 part, u64 whole) {
        return part * 20 >= whole * 17;
    }
    /// Whether what was drawn last lies over the scene.
    static bool HasMenus(const Scene& scene) {
        return scene.before_flat != 0 && IsMostOf(scene.before_flat, scene.drawn.all);
    }
    static bool IsNearlyAllOf(u64 part, u64 whole) {
        return whole != 0 && part * 50 >= whole * 49;
    }
    /// Whether the scene was drawn a second time, to the picture that it is read for now.
    bool IsHelperFor(PAddr target, const Scene& scene) const;
    void Finish(Pica::PicaCore& pica, Scene& scene);
    /// Whether the next draw is seen by this camera.
    static bool IsSeenBy(Pica::PicaCore& pica, bool is_indexed, const Camera& camera);
    static void AddLens(Scene& scene, const Lens& lens);
    /// Whether the draw is a part of the scene in the picture it is drawn to.
    bool AddToScene(Pica::PicaCore& pica, bool is_indexed);
    static DepthPlace DepthPlaceOf(const Pica::RasterizerRegs& rasterizer);
    /// Tells the sun about the next draw, and finds out whether it throws a shadow.
    void AddToSun(Pica::PicaCore& pica, Scene& scene, bool is_indexed);
    /// Finds out how the next draw brings its vertices into the picture.
    std::optional<Sun::Object> Measure(Pica::PicaCore& pica, bool is_indexed);
    /// Finds out whether a thing is round, from its own space, so that it does not matter where the
    /// camera is.
    static bool IsRound(Pica::PicaCore& pica, bool is_indexed, const Affine& from_picture);
    /// Forgets what the sun was told about a scene.
    static void DropSun(Pica::PicaCore& pica, Scene& scene);
    void DrawShadows(Pica::PicaCore& pica, Scene& scene, const OcclusionView& view, float wider);
    static void AddFog(Pica::PicaCore& pica, Scene& scene);
    /// Finds the fog in the view from its table, which goes by depth and not by distance.
    static void FindFog(const Scene& scene, OcclusionView& view);
    void ShadeAtEnd(Pica::PicaCore& pica, Scene& scene);
    void Shade(Pica::PicaCore& pica, Scene& scene);

    Sun sun;
    std::optional<ShadowCaster> caster;
    u64 casters_count = 0;

    std::array<Scene, 6> scenes{};
    std::size_t next_scene = 0;

    /// How much the last scene in each place had
    struct Size {
        PAddr color = 0;
        u32 corner = 0;
        Amount amount;
        u64 menus = 0; ///< What they began with, or 0
        bool is_helper = false;
    };
    std::array<Size, 12> sizes{};
    std::size_t next_size = 0;
};

} // namespace Fusion
