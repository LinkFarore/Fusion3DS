// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <optional>
#include <unordered_map>
#include <vector>
#include "common/common_types.h"

namespace Fusion {

using Vector = std::array<double, 3>;

/// A way from one space to another: where the axes and the origin of the first are in the second.
struct Affine {
    std::array<Vector, 3> axes{};
    Vector origin{};

    Vector operator*(const Vector& point) const;
    Affine operator*(const Affine& other) const;
    /// Nothing if it is flat, so that there is no way back.
    std::optional<Affine> Inverse() const;
};

/// From a point to its place in the shadow map: two rows for the place, from -1 to 1, and one for
/// how far it is from the sun, from 0 to 1.
using ShadowRows = std::array<std::array<float, 4>, 3>;

/// Of how many scenes at once shadow casters are kept
constexpr u32 ShadowScenes = 2;

/// Tells that the next draw throws a shadow in one of these scenes. It is kept until its scene is
/// complete, as nobody knows before where the camera is.
struct ShadowCaster {
    u32 scene = 0;
    bool has_holes = false; ///< Its texture may be transparent in parts
    /// Round things have a shadow map of their own. They are made of flat pieces, and full shadows
    /// on themselves would show those.
    bool is_round = false;
};

/// Where the player wants the sun, in degrees. With zeros it stands where it is put when a place is
/// first seen: behind the camera, to its left.
struct SunAngles {
    /// 0, or a direction from 1 to 360 that goes clockwise. It begins at an axis of the place
    /// itself and not at the camera, so that it is the same when the player comes back.
    double direction = 0.0;
    double height = 0.0; ///< How much higher or lower
};

/// What the shader needs to find the shadows in a scene. Its layout is that of the uniforms in
/// host_shaders/sun_shadows.frag.
struct ShadowView {
    /// As in OcclusionView, but w is how dark shadows are.
    std::array<float, 4> depth{};
    /// How far the picture reaches to its sides at a distance of 1, and where its middle is.
    std::array<float, 4> lens{};
    std::array<float, 4> fog{};
    /// These take a point as the camera sees it, and 1.
    ShadowRows rows{};
    /// x is how far shadows reach, and y is the same for round things. z is the sine of the sun's
    /// height if it is lower than usual, or 0. w is not used.
    std::array<float, 4> reach{};
};

/**
 * Finds out where the sun stands. Games give no camera, but what stands still in the world moves
 * in the picture all in the same way. So the way that most things agree on is the camera's, and
 * the sun can stay in its place while the camera turns.
 */
class Sun {
public:
    /// How wide and high a shadow map is, without and with the setting "Lighter Effects". There are
    /// two side by side, the right one is for what is round.
    static constexpr std::array<u32, 2> MapSizes{2048, 1024};

    /// What is known about a thing from the first time it was drawn
    struct Shape {
        std::array<Vector, 16> points{}; ///< Some of its vertices, in its own space
        std::size_t attribute = 0;       ///< Which of the vertex attributes is the position
        float step = 0.0f; ///< How far to move a vertex to see its way, or 0 if that is no use
        bool is_round = false;
        u64 seen = 0;
    };

    /// Something that was drawn. Its own space begins at its first vertex.
    struct Object {
        u64 key = 0; ///< The same in each picture
        u32 vertices = 0;
        Affine to_picture{};           ///< To x, y and w as the vertex shader gives them
        std::array<double, 2> depth{}; ///< Its z is the first times w plus the second.
    };

    /// Where the sun's picture of a scene is taken
    struct View {
        std::array<float, 4> lens{}; ///< Half the picture's height and width at a distance of 1,
                                     ///< and where its middle is
        ShadowRows from_view{};      ///< Take a point as the camera sees it, and 1
        ShadowRows from_picture{};   ///< Take x, y and w as the vertex shader gives them, and 1
        float reach = 0.0f;          ///< How far shadows reach
        float round_reach = 0.0f;    ///< The same for round things
        float low = 0.0f; ///< The sine of the sun's height if it is lower than usual, or 0
        std::array<double, 2> depth{}; ///< As in Object, but more exact
    };

    Shape* FindShape(u64 key);
    Shape& AddShape(u64 key);

    /// Finds the camera of a scene that is complete. `target` is where it is drawn to, and `corner`
    /// tells where in the picture it is, as some games draw it in parts. `wider` is how much more
    /// is seen at the sides with widescreen.
    std::optional<View> Find(const std::vector<Object>& objects, u32 target, u32 corner,
                             float wider, const SunAngles& angles = {});

private:
    struct Thing {
        u64 key = 0;
        Affine to_view{};
        double vertices = 0.0; ///< The square root of how many it has
        double size = 0.0;
        double weight = 0.0; ///< How much it counts
        const Shape* shape = nullptr;
    };

    /// Where a thing stood. Those of the same shape cannot be told apart.
    struct Place {
        Affine from_world{};
        double weight = 0.0; ///< How much its own axes tell about those of the world
        u32 trust = 0;       ///< In how many pictures it stood there
        u64 seen = 0;
    };

    struct Direction {
        Vector axis{};
        double votes = 0.0;
    };

    /// How far the shadow map reaches
    struct Range {
        u32 corner = 0;
        double farthest = 0.0;
        double radius = 0.0;
        u32 off = 0;              ///< In how many pictures another one was better
        double round_reach = 0.0; ///< How far shadows of round things reach
    };

    struct World {
        std::unordered_map<u64, std::vector<Place>> known;
        std::vector<Direction> directions; ///< Those that may be the one upwards
        std::vector<Range> ranges;
        std::optional<Vector> up;
        Vector to_sun{};
        std::optional<Vector> north; ///< Where the player's directions begin, if one is set
        u64 number = 0;              ///< No other world ever had it.
        u64 pictures = 0;
        u64 seen = 0;
    };

    /// What was found for a scene when it was drawn before. Two scenes may take turns in one
    /// buffer, so there is one for each world.
    struct Last {
        u32 target = 0;
        u32 corner = 0;
        u64 world = 0;
        u64 seen = 0;
        Affine camera{};
    };

    struct Guess {
        Affine camera{};
        double weight = 0.0;
    };

    /// Half the picture's height and width at a distance of 1, where its middle is, and the depth
    /// as in Object
    using Lens = std::array<double, 6>;

    static std::optional<Lens> FindLens(const std::vector<Object>& objects);
    std::vector<Thing> FindThings(const std::vector<Object>& objects, const Lens& lens);
    /// Whether the picture shows a point in front of the camera.
    static bool IsInPicture(const Vector& place, const Lens& lens, double wider);
    /// Finds the camera that most things agree on, if they stood still in this world. `last` is
    /// the one before, if it is known.
    std::optional<Guess> FindCamera(const World& world, const std::vector<Thing>& things,
                                    const Affine* last) const;
    void Remember(World& world, const std::vector<Thing>& things, const Affine& camera);
    void FindUp(World& world, const std::vector<Thing>& things, const Affine& camera);
    double WeightForNorth(const Thing& thing) const;
    /// Finds a level direction that belongs to the place, however the camera looks at it.
    static void FindNorth(World& world);
    /// Turns and lifts the sun of a world as the player wants it.
    static Vector MoveSun(World& world, const SunAngles& angles);
    /// How far away the things are that the shadow map has to hold
    double FindRange(World& world, const std::vector<Thing>& things, const Lens& lens, u32 corner,
                     double wider) const;
    /// How far the shadows of round things should reach. With a low sun they are `longer`.
    static double FindRoundReach(const std::vector<Thing>& things, const Lens& lens, double wider,
                                 double farthest, double longer);

    std::unordered_map<u64, Shape> shapes;
    std::vector<World> worlds;
    std::vector<Last> lasts;
    double middle = 0.0; ///< How far away most of the scene is
    u64 picture = 0;
};

} // namespace Fusion
