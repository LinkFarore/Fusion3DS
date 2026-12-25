// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>
#include "common/hash.h"
#include "common/settings.h"
#include "core/core_timing.h"
#include "fusion/gfx/occlusion.h"
#include "fusion/gfx/rounder.h"
#include "video_core/pica/pica_core.h"
#include "video_core/rasterizer_interface.h"

namespace Fusion {

namespace {

using Point3 = std::array<float, 3>;
/// An OutputVertex as numbers
using Values = std::array<float, 24>;
static_assert(sizeof(Values) == sizeof(Pica::OutputVertex));

/// Larger draws are mostly fine enough, or landscapes.
constexpr u32 MostCorners = 18000;
constexpr u32 FewestCorners = 36;
/// How long edges have to be on the 3DS's screen for the model to be made rounder at all, and in
/// full
constexpr float LongEdge = 7.0f;
constexpr float VeryLongEdge = 10.0f;
/// How far the middle of an edge has to move on the 3DS's screen to do so at all, and in full
constexpr float Visible = 0.2f;
constexpr float WellVisible = 0.5f;
constexpr float LeastMove = 0.05f;
/// The part of a move that has to be seen: it goes to the camera where a surface faces it.
constexpr float Hidden = 0.3f;
constexpr float Outline = 0.7f;
/// How much farther away it may go meanwhile
constexpr float MostBack = 3.0f;
/// How much a surface faces one way, from 0 for a closed body to 1 for a plane
constexpr float Landscape = 0.8f;
constexpr float Body = 0.65f;
/// Two triangles lie in one plane when they meet at less than 2 degrees. That is rare in a body,
/// but buildings and furniture are made of such pairs. These are parts of all pairs.
constexpr float Even = 0.9994f;
constexpr float Built = 0.22f;
constexpr float Grown = 0.14f;
/// How many times farther away its farthest point is than its nearest one
constexpr float FarReaching = 5.0f;
constexpr float Compact = 3.0f;
/// Each time, the triangles are split into up to four.
constexpr int Turns = 3;
constexpr std::size_t MostTriangles = 60000;
/// The cosines of the angles between two triangles at which their edge is hard and smooth: 80 and
/// 65 degrees, as arms and legs often have only five or six sides
constexpr float HardAngle = 0.17f;
constexpr float SmoothAngle = 0.42f;
/// The same for the normals that the game lights an edge with, which is hard when they differ
constexpr float HardLight = 0.92f;
constexpr float SmoothLight = 0.98f;
/// How much of a move goes inwards, where a surface is hollow. What sits there, such as an eye or
/// the glass in a frame, does not move along, and there would be a gap around it.
constexpr float Inwards = 0.0f;
/// The time for each refresh of the screen, in ms. When it takes longer, edges have to be longer
/// and move farther, up to so many times.
constexpr float MostTime = 4.0f;
constexpr float Coarsest = 32.0f;
/// The same goes when the game is slower than it should be. Then it stays so for some refreshes,
/// and for twice as many when it was in vain to try again, up to so many.
constexpr float Slow = 1.03f;
constexpr u64 Hold = 1800;
constexpr u64 LongestHold = Hold * 8;
/// After so many refreshes, or up to twice as many, a landscape or building is looked at again.
constexpr u64 Pause = 60;
/// A model that did not become rounder is tried again once in so many refreshes, for as many as a
/// game may need for all of a picture
constexpr u64 Rest = 24;
constexpr u64 Picture = 4;
/// What is kept of the shapes. Those that were not drawn for a second go first.
constexpr std::size_t MostKeptCorners = 1000000;
constexpr std::size_t MostShapes = 10000;

constexpr u32 None = ~0u;
constexpr std::size_t QuatAt = 4;

Point3 Add(const Point3& a, const Point3& b, float factor = 1.0f) {
    return {a[0] + b[0] * factor, a[1] + b[1] * factor, a[2] + b[2] * factor};
}

float Dot(const Point3& a, const Point3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Point3 Cross(const Point3& a, const Point3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

Point3 Normalize(const Point3& a) {
    const float length = std::sqrt(Dot(a, a));
    return length > 0.0f ? Point3{a[0] / length, a[1] / length, a[2] / length} : Point3{};
}

float SmoothStep(float from, float to, float value) {
    const float part = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return part * part * (3.0f - 2.0f * part);
}

Values ToValues(const Pica::OutputVertex& vertex) {
    return std::bit_cast<Values>(vertex);
}

std::array<float, 4> Position(const Pica::OutputVertex& vertex) {
    return {vertex.pos.x.ToFloat32(), vertex.pos.y.ToFloat32(), vertex.pos.z.ToFloat32(),
            vertex.pos.w.ToFloat32()};
}

/// The normal that the game lights a vertex with. Its length is 0 if there is none.
Point3 LitNormal(const Pica::OutputVertex& vertex) {
    const float x = vertex.quat.x.ToFloat32();
    const float y = vertex.quat.y.ToFloat32();
    const float z = vertex.quat.z.ToFloat32();
    const float w = vertex.quat.w.ToFloat32();
    return Normalize(
        {2.0f * (x * z + y * w), 2.0f * (y * z - x * w), w * w + z * z - x * x - y * y});
}

/// Whether a line may be in the picture, which can be wider than that of the 3DS
bool IsSeen(const std::array<float, 4>& a, const std::array<float, 4>& b) {
    constexpr std::array<float, 2> Border{1.1f, 1.5f};
    for (std::size_t axis = 0; axis < 2; ++axis) {
        const float ends[2]{a[axis] / a[3], b[axis] / b[3]};
        if (std::min(ends[0], ends[1]) > Border[axis] ||
            std::max(ends[0], ends[1]) < -Border[axis]) {
            return false;
        }
    }
    return true;
}

struct BitHash {
    std::size_t operator()(const std::array<u32, 4>& position) const {
        return Common::ComputeHash64(position.data(), sizeof(position));
    }
    std::size_t operator()(u64 key) const {
        return key * 0x9E3779B97F4A7C15ull >> 20;
    }
};

} // namespace

bool Rounder::FindLens(Pica::PicaCore& pica, bool is_indexed, const Shape& shape) {
    Occlusion::Lens own;
    const auto camera = Occlusion::FindCamera(pica, is_indexed, own);
    if (!camera) {
        return false;
    }
    const auto is_near = [](float a, float b, float room) { return std::abs(a - b) <= room; };
    const auto use = [&](const View& view) {
        slope = view.slope;
        lens = view.lens;
        shift = view.shift;
        return true;
    };
    const bool may_use_last =
        last_view.is_sure && last_view.last_use + Picture >= refresh &&
        is_near(camera->slope, last_view.slope, 0.001f * std::abs(last_view.slope));
    if (own.size[0] == 0.0f) {
        // Another model that the same camera sees has to help out.
        return may_use_last && use(last_view);
    }
    // Games squash and stretch their characters, so one model alone may be wrong.
    const auto found = std::ranges::find_if(views, [&](const View& view) {
        return view.last_use + Picture >= refresh &&
               is_near(view.slope, camera->slope, 0.001f * std::abs(view.slope)) &&
               is_near(view.lens[0], own.size[0], 0.005f * view.lens[0]) &&
               is_near(view.lens[1], own.size[1], 0.005f * view.lens[1]) &&
               is_near(view.shift[0], own.shift[0], 0.01f) &&
               is_near(view.shift[1], own.shift[1], 0.01f);
    });
    if (found == views.end()) {
        View& view = *std::ranges::min_element(views, {}, &View::last_use);
        view = {camera->slope, own.size, own.shift, &shape, false, refresh};
        return use(may_use_last ? last_view : view);
    }
    found->last_use = refresh;
    found->is_sure |= found->shape != &shape;
    if (found->is_sure) {
        last_view = *found;
    }
    return use(found->is_sure || !may_use_last ? *found : last_view);
}

bool Rounder::IsWorthIt(Pica::PicaCore& pica, bool is_indexed, const Shape& shape) {
    const u32 count = pica.regs.internal.pipeline.num_vertices;

    // Some triangles tell how long the edges are.
    constexpr u32 Samples = 8;
    std::array<u32, Samples * 3> corners;
    for (u32 i = 0; i < Samples; ++i) {
        const u32 first = count / 3 * i / Samples * 3;
        for (u32 corner = 0; corner < 3; ++corner) {
            corners[i * 3 + corner] = first + corner;
        }
    }
    std::array<std::array<float, 2>, Samples * 3> points;
    std::size_t found = 0;
    float nearest = std::numeric_limits<float>::max();
    float farthest = 0.0f;
    pica.ShadeVertices(is_indexed, corners, [&](const Pica::OutputVertex& vertex) {
        const auto position = Position(vertex);
        if (!(position[3] > 0.0f)) {
            return false;
        }
        nearest = std::min(nearest, position[3]);
        farthest = std::max(farthest, position[3]);
        points[found++] = {position[0] / position[3], position[1] / position[3]};
        return true;
    });
    // What reaches behind the camera is a landscape or a room.
    if (found != points.size() || farthest > nearest * FarReaching) {
        return false;
    }
    std::array<float, 2> least = points[0];
    std::array<float, 2> most = points[0];
    for (const auto& point : points) {
        for (std::size_t axis = 0; axis < 2; ++axis) {
            least[axis] = std::min(least[axis], point[axis]);
            most[axis] = std::max(most[axis], point[axis]);
        }
    }
    if (std::max(least[0], least[1]) > 1.4f || std::min(most[0], most[1]) < -1.4f) {
        return false;
    }
    const auto measure = [&] {
        std::array<float, Samples * 3> lengths;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& a = points[i];
            const auto& b = points[i % 3 == 2 ? i - 2 : i + 1];
            lengths[i] = std::hypot((a[0] - b[0]) * pixels[0], (a[1] - b[1]) * pixels[1]);
        }
        // One in four edges is longer. Hands and faces often have many small triangles.
        constexpr std::size_t Long = Samples * 3 * 3 / 4;
        std::ranges::nth_element(lengths, lengths.begin() + Long);
        amount = SmoothStep(LongEdge, VeryLongEdge, lengths[Long] / coarseness);
        return amount > 0.0f;
    };
    pixels = {120.0f, 200.0f};
    if (!measure()) {
        return false;
    }

    if (!FindLens(pica, is_indexed, shape)) {
        return false;
    }
    // Some games draw the picture in two halves, twice as high as it is shown.
    pixels[0] = std::min(pixels[0], pixels[1] * lens[0] / lens[1]);
    return measure();
}

Point3 Rounder::ToView(const std::array<float, 4>& position) const {
    return {(position[0] - shift[0] * position[3]) * lens[0],
            (position[1] - shift[1] * position[3]) * lens[1], position[3]};
}

void Rounder::FindVertices(Pica::PicaCore& pica, bool is_indexed, Shape& shape) {
    const auto& pipeline = pica.regs.internal.pipeline;
    const u32 count = pipeline.num_vertices;
    std::vector<u32> own(count); // The vertex at each corner
    if (is_indexed) {
        const auto indices = pica.Indices();
        const bool is_wide = pipeline.index_array.format != 0;
        std::vector<u32> places(is_wide ? 0x10000 : 0x100, None);
        for (u32 i = 0; i < count; ++i) {
            const u32 index = is_wide ? indices[i * 2] | indices[i * 2 + 1] << 8 : indices[i];
            if (places[index] == None) {
                places[index] = static_cast<u32>(shape.corners.size());
                shape.corners.push_back(i);
            }
            own[i] = places[index];
        }
    } else {
        for (u32 i = 0; i < count; ++i) {
            own[i] = i;
        }
        shape.corners = own;
    }

    // As in PrimitiveAssembler
    using Topology = Pica::PipelineRegs::TriangleTopology;
    const Topology topology = pipeline.triangle_topology;
    const bool is_list = topology == Topology::List || topology == Topology::Shader;
    for (u32 i = 2; i < count; i += is_list ? 3 : 1) {
        const u32 before = topology == Topology::Fan ? 0 : i - 2;
        const bool is_turned = topology == Topology::Strip && i % 2 != 0;
        const Triangle triangle{own[is_turned ? i - 1 : before], own[is_turned ? i - 2 : i - 1],
                                own[i]};
        if (triangle[0] != triangle[1] && triangle[1] != triangle[2] &&
            triangle[2] != triangle[0]) {
            shape.faces.push_back({.vertices = triangle});
        }
    }
}

void Rounder::Join(Pica::PicaCore& pica, Shape& shape) const {
    std::unordered_map<std::array<u32, 4>, u32, BitHash> places;
    places.reserve(vertices.size());
    for (u32 i = 0; i < vertices.size(); ++i) {
        const auto [place, is_new] =
            places.try_emplace(std::bit_cast<std::array<u32, 4>>(Position(vertices[i])),
                               static_cast<u32>(shape.first_ones.size()));
        if (is_new) {
            shape.first_ones.push_back(i);
        }
        shape.nodes.push_back(place->second);
    }

    std::unordered_map<u64, u32, BitHash> known;
    known.reserve(shape.faces.size() * 2);
    for (u32 i = 0; i < shape.faces.size(); ++i) {
        Shape::Face& face = shape.faces[i];
        for (std::size_t corner = 0; corner < 3; ++corner) {
            std::array<u32, 2> ends{face.vertices[corner], face.vertices[(corner + 1) % 3]};
            // The same numbers have to come out for both triangles at the edge.
            if (shape.nodes[ends[0]] > shape.nodes[ends[1]]) {
                std::swap(ends[0], ends[1]);
            }
            const std::array<u32, 2> own{shape.nodes[ends[0]], shape.nodes[ends[1]]};
            const auto [place, is_new] = known.try_emplace(static_cast<u64>(own[0]) << 32 | own[1],
                                                           static_cast<u32>(shape.edges.size()));
            if (is_new) {
                shape.edges.push_back({.nodes = own});
            }
            Shape::Edge& edge = shape.edges[place->second];
            if (edge.count < 2) {
                edge.triangles[edge.count] = i;
                edge.vertices[edge.count] = ends;
            }
            ++edge.count;
            face.edges[corner] = place->second;
        }
    }
}

Rounder::Shape* Rounder::FindShape(Pica::PicaCore& pica, bool is_indexed) {
    const auto& pipeline = pica.regs.internal.pipeline;
    const u32 count = pipeline.num_vertices;
    const auto topology = pipeline.triangle_topology.Value();
    if ((topology == Pica::PipelineRegs::TriangleTopology::List ||
         topology == Pica::PipelineRegs::TriangleTopology::Shader) &&
        count % 3 != 0) {
        return nullptr;
    }
    const auto indices = is_indexed ? pica.Indices() : std::span<const u8>{};
    if (is_indexed && indices.empty()) {
        return nullptr;
    }
    const std::array<u32, 6> name{count,
                                  static_cast<u32>(topology),
                                  pipeline.vertex_attributes.GetPhysicalBaseAddress(),
                                  pipeline.vertex_attributes.attribute_loaders[0].data_offset,
                                  is_indexed ? None : pipeline.vertex_offset,
                                  pipeline.index_array.format};
    const u64 key = Common::HashCombine(Common::ComputeStructHash64(name),
                                        Common::ComputeHash64(indices.data(), indices.size()));

    Shape& shape = shapes[key];
    shape.last_use = refresh;
    if (refresh < shape.next_try) {
        return nullptr;
    }
    // Many models are near, but fine enough.
    if (refresh <= shape.last_worth + Picture && refresh > shape.last_split + Picture &&
        (refresh + key) % Rest >= Picture) {
        shape.last_worth = refresh;
        return nullptr;
    }
    return &shape;
}

bool Rounder::Load(Pica::PicaCore& pica, bool is_indexed, Shape& shape) {
    if (shape.corners.empty()) {
        FindVertices(pica, is_indexed, shape);
        kept_corners += pica.regs.internal.pipeline.num_vertices;
    }
    vertices.clear();
    bool is_in_front = true;
    pica.ShadeVertices(is_indexed, shape.corners, [&](const Pica::OutputVertex& vertex) {
        vertices.push_back(vertex);
        is_in_front = vertex.pos.w.ToFloat32() > 0.0f;
        return is_in_front;
    });
    if (!is_in_front) {
        return false;
    }

    // Corners that were together once may no longer be, such as after a change of the model.
    const auto is_together = [&] {
        for (u32 i = 0; i < vertices.size(); ++i) {
            const auto& other = vertices[shape.first_ones[shape.nodes[i]]];
            if (std::memcmp(&vertices[i].pos, &other.pos, sizeof(other.pos)) != 0) {
                return false;
            }
        }
        return true;
    };
    if (shape.nodes.empty() || !is_together()) {
        shape.nodes.clear();
        shape.first_ones.clear();
        shape.edges.clear();
        Join(pica, shape);
        last_shape = nullptr;
    }
    return true;
}

bool Rounder::DoAgain(const Shape* shape) {
    if (shape != std::exchange(last_shape, shape) || last_vertices.size() != vertices.size() ||
        !std::ranges::equal(vertices, last_vertices, {}, Position)) {
        last_vertices.resize(vertices.size());
        std::ranges::transform(vertices, last_vertices.begin(), Position);
        return false;
    }
    for (const auto& [from, to] : origins) {
        AddMiddle(from, to, vertex_nodes[vertices.size()]);
    }
    return true;
}

bool Rounder::Begin(const Shape& shape) {
    nodes.resize(shape.first_ones.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        nodes[i] = {.position = Position(vertices[shape.first_ones[i]])};
        nodes[i].place = ToView(nodes[i].position);
    }
    vertex_nodes = shape.nodes;
    faces = shape.faces;

    std::vector<Point3> flat(faces.size());
    Point3 middle{};
    for (const Node& node : nodes) {
        middle = Add(middle, node.place, 1.0f / static_cast<float>(nodes.size()));
    }
    float volume = 0.0f;
    float shell = 0.0f;
    float area = 0.0f;
    Point3 facing{};
    for (std::size_t i = 0; i < faces.size(); ++i) {
        const auto& own = faces[i].vertices;
        const Point3& start = nodes[vertex_nodes[own[0]]].place;
        // As long as the triangle is large, so that small ones count less at a node
        const Point3 normal = Cross(Add(nodes[vertex_nodes[own[1]]].place, start, -1.0f),
                                    Add(nodes[vertex_nodes[own[2]]].place, start, -1.0f));
        for (const u32 vertex : own) {
            Node& node = nodes[vertex_nodes[vertex]];
            node.normal = Add(node.normal, normal);
        }
        flat[i] = Normalize(normal);
        const Point3 arm = Add(start, middle, -1.0f);
        const float size = std::sqrt(Dot(normal, normal));
        volume += Dot(arm, normal);
        shell += std::sqrt(Dot(arm, arm)) * size;
        area += size;
        facing = Add(facing, normal);
    }
    // Paths and shadows lie on a landscape, and trees stand in it. They would sink into it.
    float part =
        SmoothStep(Landscape, Body, std::sqrt(Dot(facing, facing)) / std::max(area, 1e-20f));
    if (part == 0.0f) {
        return false;
    }
    const auto [nearest, farthest] =
        std::ranges::minmax(nodes, {}, [](const Node& node) { return node.position[3]; });
    amount *= SmoothStep(FarReaching, Compact, farthest.position[3] / nearest.position[3]);
    for (Node& node : nodes) {
        node.normal = Normalize(node.normal);
    }
    // The triangles of a closed model all face away from its middle, or all to it. Those of a
    // cloth do neither.
    const float side = shell > 0.0f ? std::clamp(volume / shell * 4.0f, -1.0f, 1.0f) : 0.0f;
    ways = {std::lerp(Inwards, 1.0f, std::min(1.0f + side, 1.0f)),
            std::lerp(Inwards, 1.0f, std::min(1.0f - side, 1.0f))};

    std::vector<Point3> lit(vertices.size());
    std::ranges::transform(vertices, lit.begin(), LitNormal);
    edges.resize(shape.edges.size());
    std::size_t inner = 0;
    std::size_t even = 0;
    for (std::size_t i = 0; i < edges.size(); ++i) {
        const Shape::Edge& own = shape.edges[i];
        Edge& edge = edges[i];
        edge = {.nodes = own.nodes, .strength = 0.0f, .vertices = {None, None, None}};
        if (own.count == 2) {
            const Point3& a = flat[own.triangles[0]];
            const Point3& b = flat[own.triangles[1]];
            edge.normals = {a, b};
            const float angle = Dot(a, b);
            ++inner;
            even += angle > Even;
            edge.strength = SmoothStep(HardAngle, SmoothAngle, angle);
            for (std::size_t end = 0; end < 2 && edge.strength > 0.0f; ++end) {
                const u32 one = own.vertices[0][end];
                const u32 other = own.vertices[1][end];
                // Without light, games leave the quaternions out.
                if (one != other && Dot(lit[one], lit[one]) > 0.0f) {
                    edge.strength *= SmoothStep(HardLight, SmoothLight, Dot(lit[one], lit[other]));
                }
            }
        }
        for (const u32 node : own.nodes) {
            nodes[node].strength = std::min(nodes[node].strength, edge.strength);
        }
    }
    // Walls and roofs have to stay flat.
    part *=
        SmoothStep(Built, Grown,
                   static_cast<float>(even) / static_cast<float>(std::max<std::size_t>(inner, 1)));
    amount *= part;
    return part > 0.0f;
}

void Rounder::SplitEdge(Edge& edge, std::vector<Edge>& next) {
    edge.middle = None;
    const Node& from = nodes[edge.nodes[0]];
    const Node& to = nodes[edge.nodes[1]];
    if (edge.strength > 0.0f && (from.strength > 0.0f || to.strength > 0.0f) &&
        IsSeen(from.position, to.position)) {
        // The middle of a curved PN triangle's edge: each end's tangent plane pulls it out.
        const Point3 way = Add(to.place, from.place, -1.0f);
        const float square = Dot(way, way);
        const Point3 flat = Normalize(Add(edge.normals[0], edge.normals[1]));
        const auto pull = [&](const Node& node, float direction) {
            const Point3 normal =
                Normalize(Add(Add({}, flat, 1.0f - node.strength), node.normal, node.strength));
            const float slant = Dot(way, normal) / square;
            return Add(normal, way, -slant * (1.0f - ways[slant * direction < 0.0f]));
        };
        const Point3 first = pull(from, -1.0f);
        const Point3 second = pull(to, 1.0f);
        const Point3 move =
            Add(Add({}, first, -Dot(way, first) / 8.0f), second, Dot(way, second) / 8.0f);
        // Bad normals must not make spikes.
        const float length = std::sqrt(Dot(move, move));
        const float most = 0.15f * std::sqrt(square);
        float factor = edge.strength * amount * (length > most ? most / length : 1.0f);

        Node middle{.strength = edge.strength};
        for (std::size_t i = 0; i < 4; ++i) {
            middle.position[i] = (from.position[i] + to.position[i]) * 0.5f;
        }
        const auto moved = [&] {
            const float away = move[2] * factor;
            return std::array<float, 4>{
                middle.position[0] + move[0] * factor / lens[0] + shift[0] * away,
                middle.position[1] + move[1] * factor / lens[1] + shift[1] * away,
                middle.position[2] + away * slope, middle.position[3] + away};
        };
        const auto there = moved();
        const float before = 1.0f / middle.position[3];
        const float after = 1.0f / there[3];
        const float up = (there[0] * after - middle.position[0] * before) * pixels[0];
        const float side = (there[1] * after - middle.position[1] * before) * pixels[1];
        const float seen = std::sqrt(up * up + side * side);
        // What moves to the camera or away from it does not change the outline.
        const float all = length * factor * before * pixels[1] / lens[1];
        const float part = SmoothStep(Visible, WellVisible, seen / coarseness) *
                           SmoothStep(Hidden * all, Outline * all, seen);
        if (part * seen > LeastMove && there[3] > 0.0f) {
            factor *= part;
            middle.position = moved();
            middle.place = ToView(middle.position);
            // Eyes and patterns are often a flat layer on a model. So that it does not swell over
            // them, it stays behind the planes of its triangles. That does not show.
            float farther = 1.0f;
            for (const Point3& normal : edge.normals) {
                const float own = Dot(normal, from.place);
                const float needed = Dot(normal, middle.place);
                if (own * needed > 0.0f) {
                    farther = std::max(farther, own / needed);
                }
            }
            const float distance = middle.position[3];
            const float back = std::min((farther - 1.0f) * distance, MostBack * length * factor);
            for (const std::size_t i : {0, 1, 3}) {
                middle.position[i] *= 1.0f + back / distance;
            }
            middle.position[2] += back * slope;
            middle.place = ToView(middle.position);
            // The curve is as steep there as it is on the way, only the other way round.
            const Point3 sum = Add(first, second);
            middle.normal = Normalize(Add(sum, way, -(1.0f + factor) * Dot(way, sum) / square));
            edge.middle = static_cast<u32>(nodes.size());
            nodes.push_back(middle);
        }
    }
    edge.halves[0] = static_cast<u32>(next.size());
    if (edge.middle == None) {
        next.push_back({.nodes = edge.nodes, .strength = 0.0f, .vertices = {None, None, None}});
        return;
    }
    edge.halves[1] = edge.halves[0] + 1;
    for (std::size_t half = 0; half < 2; ++half) {
        next.push_back({.nodes = {half == 0 ? edge.nodes[0] : edge.middle,
                                  half == 0 ? edge.middle : edge.nodes[1]},
                        .strength = edge.strength,
                        .vertices = {None, None, None}});
    }
}

u32 Rounder::SplitVertices(Edge& edge, u32 from, u32 to) {
    if (edge.vertices[0] == to && edge.vertices[1] == from) {
        return edge.vertices[2];
    }
    const u32 added = static_cast<u32>(vertices.size());
    AddMiddle(from, to, edge.middle);
    vertex_nodes.push_back(edge.middle);
    origins.push_back({from, to});
    edge.vertices = {from, to, added};
    return added;
}

void Rounder::AddMiddle(u32 from, u32 to, u32 node) {
    Values values = ToValues(vertices[from]);
    const Values other = ToValues(vertices[to]);
    // Two opposite quaternions are the same turn.
    float same = 0.0f;
    for (std::size_t i = QuatAt; i < QuatAt + 4; ++i) {
        same += values[i] * other[i];
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
        const bool is_opposite = same < 0.0f && i >= QuatAt && i < QuatAt + 4;
        values[i] = (values[i] + (is_opposite ? -other[i] : other[i])) * 0.5f;
    }
    std::ranges::copy(nodes[node].position, values.begin());
    vertices.push_back(std::bit_cast<Pica::OutputVertex>(values));
}

void Rounder::Split(bool is_last) {
    next_edges.clear();
    next_faces.clear();
    for (Edge& edge : edges) {
        SplitEdge(edge, next_edges);
    }
    const auto add = [&](const Triangle& corners, const std::array<u32, 3>& own) {
        if (is_last) {
            done.push_back(corners);
            return;
        }
        const Point3& start = nodes[vertex_nodes[corners[0]]].place;
        const Point3 normal =
            Normalize(Cross(Add(nodes[vertex_nodes[corners[1]]].place, start, -1.0f),
                            Add(nodes[vertex_nodes[corners[2]]].place, start, -1.0f)));
        for (const u32 edge : own) {
            auto& normals = next_edges[edge].normals;
            normals[Dot(normals[0], normals[0]) > 0.0f] = normal;
        }
        next_faces.push_back({.vertices = corners, .edges = own});
    };
    const auto add_edge = [&](u32 from, u32 to) {
        next_edges.push_back(
            {.nodes = {vertex_nodes[from], vertex_nodes[to]}, .vertices = {None, None, None}});
        return static_cast<u32>(next_edges.size() - 1);
    };
    for (const Shape::Face& face : faces) {
        const auto is_split = [&](std::size_t i) {
            return edges[face.edges[i % 3]].middle != None;
        };
        const int count = is_split(0) + is_split(1) + is_split(2);
        if (count == 0) {
            done.push_back(face.vertices);
            continue;
        }
        // Turned so that the edges that are split come first
        std::size_t first = 0;
        while (count < 3 && !(is_split(first) && !is_split(first + 2))) {
            ++first;
        }
        Triangle own;
        Triangle middles{};
        /// The edges' halves from each corner on
        std::array<std::array<u32, 2>, 3> halves;
        for (std::size_t i = 0; i < 3; ++i) {
            own[i] = face.vertices[(first + i) % 3];
        }
        for (std::size_t i = 0; i < 3; ++i) {
            Edge& edge = edges[face.edges[(first + i) % 3]];
            halves[i] = edge.halves;
            if (edge.middle == None) {
                continue;
            }
            if (edge.nodes[0] != vertex_nodes[own[i]]) {
                std::swap(halves[i][0], halves[i][1]);
            }
            middles[i] = SplitVertices(edge, own[i], own[(i + 1) % 3]);
        }
        if (count == 3) {
            const u32 a = add_edge(middles[0], middles[1]);
            const u32 b = add_edge(middles[1], middles[2]);
            const u32 c = add_edge(middles[2], middles[0]);
            add({own[0], middles[0], middles[2]}, {halves[0][0], c, halves[2][1]});
            add({middles[0], own[1], middles[1]}, {halves[0][1], halves[1][0], a});
            add({middles[2], middles[1], own[2]}, {b, halves[1][1], halves[2][0]});
            add({middles[0], middles[1], middles[2]}, {a, b, c});
        } else if (count == 2) {
            const auto length = [&](u32 from, u32 to) {
                const Point3 way =
                    Add(nodes[vertex_nodes[to]].place, nodes[vertex_nodes[from]].place, -1.0f);
                return Dot(way, way);
            };
            const u32 a = add_edge(middles[0], middles[1]);
            add({middles[0], own[1], middles[1]}, {halves[0][1], halves[1][0], a});
            if (length(own[0], middles[1]) < length(middles[0], own[2])) {
                const u32 b = add_edge(own[0], middles[1]);
                add({own[0], middles[0], middles[1]}, {halves[0][0], a, b});
                add({own[0], middles[1], own[2]}, {b, halves[1][1], halves[2][0]});
            } else {
                const u32 b = add_edge(middles[0], own[2]);
                add({own[0], middles[0], own[2]}, {halves[0][0], b, halves[2][0]});
                add({middles[0], middles[1], own[2]}, {a, halves[1][1], b});
            }
        } else {
            const u32 a = add_edge(middles[0], own[2]);
            add({own[0], middles[0], own[2]}, {halves[0][0], a, halves[2][0]});
            add({middles[0], own[1], own[2]}, {halves[0][1], halves[1][0], a});
        }
    }
    std::swap(edges, next_edges);
    std::swap(faces, next_faces);
}

void Rounder::OnRefresh() {
    // The memory may have changed.
    last_state = 0;

    ++refresh;
    if (kept_corners > MostKeptCorners || shapes.size() > MostShapes) {
        std::erase_if(shapes,
                      [&](const auto& shape) { return shape.second.last_use + 60 < refresh; });
        last_shape = nullptr;
        kept_corners = 0;
        for (const auto& [key, shape] : shapes) {
            kept_corners += shape.faces.size() * 3;
        }
    }

    const auto now = std::chrono::steady_clock::now();
    const std::chrono::duration<double> passed = now - std::exchange(last_refresh, now);
    if (!Settings::values.smooth_models) {
        interval = 1.0f;
        coarseness = 1.0f;
        hold = 0;
        hold_for = 0;
        return;
    }
    // A single long one, such as when a game loads something, says nothing.
    const double part = passed.count() * SCREEN_REFRESH_RATE * Settings::GetFrameLimit() / 100.0;
    interval = std::lerp(interval, static_cast<float>(std::min(part, 1.5)), 1.0f / 64.0f);

    // Slowly, so that nobody sees it
    average = std::lerp(average, std::exchange(spent, 0.0f), 1.0f / 16.0f);
    if (interval > Slow && coarseness < Coarsest) {
        coarseness = std::min(coarseness * 1.05f, Coarsest);
        if (refresh > hold) {
            hold_for = refresh > hold + Hold ? Hold : std::clamp(hold_for * 2, Hold, LongestHold);
        }
        hold = refresh + hold_for;
    } else if (average > MostTime) {
        coarseness = std::min(coarseness * (average > MostTime * 2.0f ? 1.05f : 1.01f), Coarsest);
    } else if (average < MostTime * 0.7f && refresh > hold) {
        coarseness = std::max(coarseness * 0.98f, 1.0f);
    }
}

bool Rounder::Draw(Pica::PicaCore& pica, bool is_indexed,
                   VideoCore::RasterizerInterface& rasterizer) {
    if (coarseness == Coarsest) {
        return false;
    }
    const auto start = std::chrono::steady_clock::now();
    // Many games draw a model twice in a row, for more light than there is room for at once.
    const u64 state = pica.HashVertexState(is_indexed);
    if (state != std::exchange(last_state, state)) {
        last_result = Make(pica, is_indexed);
    }
    if (last_result) {
        rasterizer.DrawMesh(vertices, done);
    }
    spent +=
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    return last_result;
}

bool Rounder::Make(Pica::PicaCore& pica, bool is_indexed) {
    const auto& regs = pica.regs.internal;
    const u32 count = regs.pipeline.num_vertices;
    if (count < FewestCorners || count > MostCorners) {
        return false;
    }
    // The outside of the room that a shadow fills, which only marks where it is
    const auto& merger = regs.framebuffer.output_merger;
    constexpr u32 AnyColor = 0xF;
    if (!merger.depth_write_enable && ((merger.depth_color_mask >> 8) & AnyColor) == 0) {
        return false;
    }
    Shape* const shape = FindShape(pica, is_indexed);
    if (!shape || !IsWorthIt(pica, is_indexed, *shape)) {
        return false;
    }
    if (refresh > shape->last_worth + Picture) {
        shape->last_split = refresh;
    }
    shape->last_worth = refresh;
    if (!Load(pica, is_indexed, *shape)) {
        return false;
    }
    if (!DoAgain(shape)) {
        if (!Begin(*shape)) {
            shape->next_try = refresh + Pause + shape->corners.size() % Pause;
            last_shape = nullptr;
            return false;
        }
        done.clear();
        origins.clear();
        for (int turn = 1; turn <= Turns && !faces.empty(); ++turn) {
            if (done.size() + faces.size() * 4 > MostTriangles) {
                std::ranges::transform(faces, std::back_inserter(done), &Shape::Face::vertices);
                break;
            }
            Split(turn == Turns);
        }
    }
    if (origins.empty()) {
        return false;
    }
    shape->last_split = refresh;
    return true;
}

} // namespace Fusion
