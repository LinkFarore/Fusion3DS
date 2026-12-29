// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <chrono>
#include <unordered_map>
#include <vector>
#include "common/common_types.h"
#include "video_core/pica/output_vertex.h"

namespace Pica {
class PicaCore;
}

namespace VideoCore {
class RasterizerInterface;
}

namespace Fusion {

/**
 * Makes models rounder. The triangles of a model are split after the game's vertex shader has put
 * them in front of the camera, and the new corners are moved out to where a curved surface through
 * the old ones would be. Only edges where that can be seen are split. Hard edges, and edges where
 * a model ends, stay as they are: other triangles may join there that know nothing of this, and
 * there would be cracks.
 */
class Rounder {
public:
    /// Does the next draw if it is worth it: a model that is near enough to show its corners. Goes
    /// only by the shape, so that a model that is drawn more than once is treated the same each
    /// time. When it returns false, the draw is to be done as always.
    bool Draw(Pica::PicaCore& pica, bool is_indexed, VideoCore::RasterizerInterface& rasterizer);

    /// Called at each refresh of the 3DS's screens, to keep the time in bounds
    void OnRefresh();

    /// The time for each refresh of the screen, in ms. When it takes longer, only longer edges are
    /// split. Tests set it higher while no game runs, so that a slow machine draws the same as a
    /// fast one. Nothing else changes it.
    static inline float most_time = 4.0f;

private:
    using Point3 = std::array<float, 3>;
    /// Three corners in `vertices`
    using Triangle = std::array<u32, 3>;

    /// How the triangles of a draw hang together. A node is a place where corners meet.
    struct Shape {
        struct Edge {
            std::array<u32, 2> nodes{};
            u32 count = 0;                                ///< Of the triangles there
            std::array<u32, 2> triangles{};               ///< The first two
            std::array<std::array<u32, 2>, 2> vertices{}; ///< Of each of them at the nodes
        };
        struct Face {
            Triangle vertices{};
            std::array<u32, 3> edges{}; ///< From each corner to the next
        };
        std::vector<u32> corners;    ///< The first corner of the draw that has each vertex
        std::vector<u32> nodes;      ///< Of each vertex
        std::vector<u32> first_ones; ///< The first vertex of each node
        std::vector<Edge> edges;
        std::vector<Face> faces;

        // In refreshes
        u64 last_use = 0;
        u64 last_worth = 0; ///< It was near enough.
        u64 last_split = 0; ///< It became rounder, or was new.
        u64 next_try = 0;
    };

    struct Node {
        std::array<float, 4> position{}; ///< As the vertex shader gave it
        Point3 place{};                  ///< In front of the camera
        Point3 normal{};
        float strength = 1.0f; ///< 0 where the surface has an edge, so that its normal says nothing
    };
    struct Edge {
        std::array<u32, 2> nodes{};
        float strength = 1.0f;           ///< 0 for a hard edge
        std::array<Point3, 2> normals{}; ///< Of the triangles there
        u32 middle = 0;                  ///< The new node, if the edge is split
        std::array<u32, 2> halves{};
        std::array<u32, 3> vertices{}; ///< The last ones that were split here, and the new one
    };

    bool Make(Pica::PicaCore& pica, bool is_indexed);
    bool IsWorthIt(Pica::PicaCore& pica, bool is_indexed, const Shape& shape);
    /// Finds the lens of the draw. Returns whether there is one.
    bool FindLens(Pica::PicaCore& pica, bool is_indexed, const Shape& shape);
    /// The shape of the next draw, if it is to be tried
    Shape* FindShape(Pica::PicaCore& pica, bool is_indexed);
    /// Loads the vertices. Returns whether all are in front of the camera.
    bool Load(Pica::PicaCore& pica, bool is_indexed, Shape& shape);
    void FindVertices(Pica::PicaCore& pica, bool is_indexed, Shape& shape);
    void Join(Pica::PicaCore& pica, Shape& shape) const;
    /// Returns whether the model may become rounder at all.
    bool Begin(const Shape& shape);
    void Split(bool is_last);
    void SplitEdge(Edge& edge, std::vector<Edge>& next);
    u32 SplitVertices(Edge& edge, u32 from, u32 to);
    void AddMiddle(u32 from, u32 to, u32 node);
    /// Splits what is in the same place as in the last draw in the same way
    bool DoAgain(const Shape* shape);
    Point3 ToView(const std::array<float, 4>& position) const;

    /// What a camera sees, as measured with a model
    struct View {
        float slope = 0.0f; ///< How the depth goes with the distance
        std::array<float, 2> lens{};
        std::array<float, 2> shift{};
        const Shape* shape = nullptr; ///< The first one that it was measured with
        bool is_sure = false;         ///< Another one gave the same.
        u64 last_use = 0;
    };
    std::array<View, 16> views{};
    View last_view{}; ///< The last sure one
    float slope = 0.0f;
    std::array<float, 2> lens{};
    std::array<float, 2> shift{};
    std::array<float, 2> pixels{}; ///< Of the 3DS, in half the picture's height and width
    float amount = 0.0f;           ///< 0 to 1, for models that come nearer
    float spent = 0.0f;            ///< In ms since the last refresh
    float average = 0.0f;
    float coarseness = 1.0f;
    std::chrono::steady_clock::time_point last_refresh{};
    float interval = 0.0f; ///< Average between refreshes, as a part of what it should be
    u64 hold = 0;          ///< Until then, it may not take more time again.
    u64 hold_for = 0;
    /// How much the surface may move to where its triangles face, and to the other side
    std::array<float, 2> ways{};

    std::unordered_map<u64, Shape> shapes;
    u64 refresh = 1;
    std::size_t kept_corners = 0;

    std::vector<Pica::OutputVertex> vertices;
    std::vector<u32> vertex_nodes;
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<Edge> next_edges;
    std::vector<Shape::Face> faces;
    std::vector<Shape::Face> next_faces;
    std::vector<Triangle> done;
    std::vector<std::array<u32, 2>> origins; ///< What each new vertex is between

    u64 last_state = 0;
    bool last_result = false;
    const Shape* last_shape = nullptr;
    std::vector<std::array<float, 4>> last_vertices; ///< Where they were before the split
};

} // namespace Fusion
