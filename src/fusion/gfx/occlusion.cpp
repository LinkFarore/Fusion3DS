// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>
#include "common/hash.h"
#include "common/settings.h"
#include "core/3ds.h"
#include "fusion/gfx/occlusion.h"
#include "video_core/pica/pica_core.h"
#include "video_core/rasterizer_interface.h"

namespace Fusion {

using Pica::f24;

namespace {

using Point = std::array<float, 4>;

/// Runs the vertex shader for some vertices of the next draw, with the vertices moved a little.
template <typename Handler>
void Place(Pica::PicaCore& pica, bool is_indexed, std::span<const u32> corners,
           const std::array<float, 3>& move, Handler&& handler) {
    pica.ShadeVertices(
        is_indexed, corners,
        [&](const Pica::OutputVertex& vertex) {
            handler(Point{vertex.pos.x.ToFloat32(), vertex.pos.y.ToFloat32(),
                          vertex.pos.z.ToFloat32(), vertex.pos.w.ToFloat32()});
            return true;
        },
        std::span{&move, 1});
}

constexpr std::array<u32, 1> FirstVertex{0};

/// Whether something is drawn over what is there already, however far away that is.
bool IgnoresDepth(const Pica::FramebufferRegs& regs) {
    const auto& merger = regs.output_merger;
    return merger.depth_test_enable == 0 ||
           merger.depth_test_func == Pica::FramebufferRegs::CompareFunc::Always;
}

/// Where in a buffer the next draw goes to
u32 CornerOf(const Pica::RasterizerRegs& rasterizer) {
    const auto rect = rasterizer.GetViewportRect();
    return (static_cast<u32>(rect.left) << 16) | static_cast<u16>(rect.bottom);
}

/// Tells flat things apart. `place` counts the places in the order of drawing that have some.
u64 NameOfFlat(const Pica::RegsInternal& regs, u32 place) {
    const std::array<u32, 4> name{place, regs.texturing.texture0.GetPhysicalAddress(),
                                  regs.vs.main_offset, regs.pipeline.num_vertices};
    return Common::ComputeHash64(name.data(), sizeof(name));
}

template <typename Setting>
float Strength(Setting setting, float normal, float strong) {
    return setting == Setting::Off ? 0.0f : setting == Setting::Strong ? strong : normal;
}

/// The numbers that give the distance for a value in the depth buffer, see OcclusionView
std::array<float, 2> DepthOf(const Pica::RasterizerRegs& rasterizer,
                             const std::array<float, 2>& line) {
    const float scale = f24::FromRaw(rasterizer.viewport_depth_range).ToFloat32();
    const float offset = f24::FromRaw(rasterizer.viewport_depth_near_plane).ToFloat32();
    return {scale * line[0] + offset, scale * line[1]};
}

/// How something throws a shadow
enum class Body {
    None,
    Solid,
    Holes, ///< Its texture may be transparent in parts.
};

/// Light, smoke and shade throw no shadows. That is also what is not seen at all.
Body BodyOf(const Pica::RegsInternal& regs) {
    using Regs = Pica::FramebufferRegs;
    using Factor = Regs::BlendFactor;
    const auto& merger = regs.framebuffer.output_merger;
    constexpr u32 AnyColor = 7;
    if (regs.framebuffer.framebuffer.allow_color_write == 0 ||
        ((merger.depth_color_mask >> 8) & AnyColor) == 0) {
        return Body::None;
    }
    bool may_have_holes =
        merger.alpha_test.enable != 0 && merger.alpha_test.func != Regs::CompareFunc::Always;
    if (merger.alphablend_enable == 0) {
        if (merger.logic_op != Regs::LogicOp::Copy) {
            return Body::None;
        }
    } else {
        const auto& blending = merger.alpha_blending;
        const auto source = blending.factor_source_rgb.Value();
        const auto dest = blending.factor_dest_rgb.Value();
        const bool mixes = dest == Factor::OneMinusSourceAlpha &&
                           (source == Factor::SourceAlpha || source == Factor::One);
        const bool replaces = dest == Factor::Zero && source == Factor::One;
        if (blending.blend_equation_rgb != Regs::BlendEquation::Add || (!mixes && !replaces)) {
            return Body::None;
        }
        may_have_holes = may_have_holes || mixes;
    }
    return may_have_holes ? Body::Holes : Body::Solid;
}

} // namespace

void Occlusion::OnDraw(Pica::PicaCore& pica, bool is_indexed, bool is_scene, bool is_flat) {
    caster.reset();
    const auto& regs = pica.regs.internal;
    const PAddr target = regs.framebuffer.framebuffer.GetColorBufferPhysicalAddress();
    for (Scene& scene : scenes) {
        if (scene.color == 0) {
            continue;
        }
        if (scene.color == target) {
            if (scene.used) {
                Finish(pica, scene);
            }
            continue;
        }
        for (const auto& unit : regs.texturing.GetTextures()) {
            const PAddr address = unit.config.GetPhysicalAddress();
            if (unit.enabled &&
                (address == scene.color || scene.color_range.Overlaps(address, address + 1))) {
                scene.is_helper = scene.is_helper || IsHelperFor(target, scene);
                ShadeAtEnd(pica, scene);
                scene.used = true;
                break;
            }
        }
    }

    // What ignores the depth lies over the scene, unless it is a background, which comes first.
    // Things that another camera sees are no part of it either, like a model in a menu.
    const bool is_over_scene =
        (is_scene || is_flat) &&
        (IgnoresDepth(regs.framebuffer) || (is_scene && !AddToScene(pica, is_indexed)));
    if (!is_over_scene || target == 0) {
        return;
    }
    const auto scene = std::ranges::find_if(scenes, [&](const Scene& other) {
        return other.color == target && other.corner == CornerOf(regs.rasterizer);
    });
    if (scene != scenes.end()) {
        // At a cut, or when much goes out of sight at once, there is less than in the picture
        // before. But the menus still begin with the same thing. If some were drawn before that,
        // it is too late, as they would be shaded too.
        bool menus_begin = false;
        if (scene->before_flat != scene->drawn.all) {
            const bool had_menus = HasMenus(*scene);
            scene->before_flat = scene->drawn.all;
            scene->last_flat = NameOfFlat(regs, ++scene->flat_places);
            menus_begin = !had_menus && scene->last_flat == scene->expected_menus;
        }
        if (!scene->shaded && (IsMostOf(scene->drawn.all, scene->expected.all) || menus_begin)) {
            Shade(pica, *scene);
        }
    }
}

void Occlusion::OnUse(Pica::PicaCore& pica, PAddr begin, PAddr end, bool is_new) {
    for (Scene& scene : scenes) {
        if (scene.color == 0 ||
            (!scene.color_range.Overlaps(begin, end) && !scene.depth_range.Overlaps(begin, end))) {
            continue;
        }
        ShadeAtEnd(pica, scene);
        if (is_new) {
            Finish(pica, scene);
        }
    }
}

bool Occlusion::IsHelperFor(PAddr target, const Scene& scene) const {
    return std::ranges::any_of(scenes, [&](const Scene& other) {
        return other.color == target && other.depth_range.begin == scene.depth_range.begin &&
               other.drawn.solid * 2 >= scene.drawn.solid;
    });
}

void Occlusion::Finish(Pica::PicaCore& pica, Scene& scene) {
    DropSun(pica, scene);
    auto size = std::ranges::find_if(sizes, [&](const Size& other) {
        return other.color == scene.color && other.corner == scene.corner;
    });
    if (size == sizes.end()) {
        size = sizes.begin() + next_size;
        next_size = (next_size + 1) % sizes.size();
    }
    // What had more of the scene behind it was no menu.
    const u64 menus = scene.before_flat == scene.drawn.all ? scene.last_flat : 0;
    *size = {scene.color, scene.corner, scene.drawn, menus, scene.is_helper};
    scene = {};
}

void Occlusion::ShadeAtEnd(Pica::PicaCore& pica, Scene& scene) {
    // When menus were drawn over the scene already, it is better to leave it as it is this once.
    if (!scene.shaded && !HasMenus(scene)) {
        Shade(pica, scene);
    }
    DropSun(pica, scene);
}

std::optional<Occlusion::Camera> Occlusion::FindCamera(Pica::PicaCore& pica, bool is_indexed,
                                                       Lens& lens) {
    lens = {};
    // How a point moves in the picture when its vertex moves along each axis tells it all.
    std::array<Point, 4> points{};
    Place(pica, is_indexed, FirstVertex, {}, [&](const Point& point) { points[0] = point; });
    const float step = std::max(std::abs(points[0][3]) * 0.01f, 0.01f);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        std::array<float, 3> move{};
        move[axis] = step;
        Place(pica, is_indexed, FirstVertex, move,
              [&](const Point& point) { points[axis + 1] = point; });
    }
    const auto product = [&](std::size_t a, std::size_t b) {
        float sum = 0.0f;
        for (std::size_t i = 1; i < points.size(); ++i) {
            sum += (points[i][a] - points[0][a]) * (points[i][b] - points[0][b]);
        }
        return sum;
    };
    const float away = product(3, 3);
    Camera camera{.slope = product(2, 3) / away};
    // Far away the depth hardly changes, so a small error of the slope would make the sky seem to
    // be many times as far away. The slope is exact when the vertex moves about as far as it is
    // away.
    const auto farther = [&](std::size_t axis) { return points[axis + 1][3] - points[0][3]; };
    const std::size_t axis = std::ranges::max(std::array<std::size_t, 3>{0, 1, 2}, {},
                                              [&](std::size_t i) { return std::abs(farther(i)); });
    if (farther(axis) != 0.0f) {
        std::array<float, 3> move{};
        move[axis] = step * std::max(std::abs(points[0][3]), 0.01f) / farther(axis);
        Place(pica, is_indexed, FirstVertex, move, [&](const Point& point) {
            camera.slope = (point[2] - points[0][2]) / (point[3] - points[0][3]);
        });
    }
    camera.base = points[0][2] - camera.slope * points[0][3];
    const auto is_good = [](const Camera& found) {
        return std::isfinite(found.slope) && std::isfinite(found.base) && found.base != 0.0f;
    };
    if (is_good(camera)) {
        // For the picture of one eye everything is moved to the side by a part of its distance.
        const float up_away = product(0, 3) / away;
        const float side_away = product(1, 3) / away;
        const float up = product(0, 0) - up_away * up_away * away;
        const float side = product(1, 1) - side_away * side_away * away;
        const float both = product(0, 1) - up_away * side_away * away;
        const std::array<float, 2> size{std::sqrt(away / up), std::sqrt(away / side)};
        // The directions are no longer at right angles when the model is stretched.
        const bool is_stretched = both * both > 0.0009f * up * side;
        if (!is_stretched && std::ranges::all_of(size, [](float value) {
                return value > 0.05f && value < 3.0f; // 6 to 143 degrees
            })) {
            lens.size = size;
            lens.shift = {up_away, side_away};
            const bool is_off = up_away * up_away * away > 0.0025f * product(0, 0);
            lens.vertices = is_off ? 0 : pica.regs.internal.pipeline.num_vertices;
        }
        return camera;
    }

    // The first attribute is not the position. The depth is a straight line over the distance
    // before it is divided by it, so two points that are far from each other still give that.
    const u32 count = pica.regs.internal.pipeline.num_vertices;
    const std::array<u32, 5> corners{0, count / 4, count / 2, count * 3 / 4, count - 1};
    Point nearest{0.0f, 0.0f, 0.0f, INFINITY};
    Point farthest{0.0f, 0.0f, 0.0f, -INFINITY};
    Place(pica, is_indexed, corners, {}, [&](const Point& point) {
        nearest = point[3] < nearest[3] ? point : nearest;
        farthest = point[3] > farthest[3] ? point : farthest;
    });
    const float range = farthest[3] - nearest[3];
    if (!(range > std::abs(farthest[3]) * 0.001f)) {
        return std::nullopt;
    }
    camera.slope = (farthest[2] - nearest[2]) / range;
    camera.base = nearest[2] - camera.slope * nearest[3];
    return is_good(camera) ? std::optional{camera} : std::nullopt;
}

bool Occlusion::IsSeenBy(Pica::PicaCore& pica, bool is_indexed, const Camera& camera) {
    float distance = 0.0f;
    float depth = 0.0f;
    Place(pica, is_indexed, FirstVertex, {}, [&](const Point& point) {
        distance = point[3];
        depth = point[2];
    });
    // Outlines and things that lie on others are moved a little to the front or back.
    const float line = camera.slope * distance;
    return std::abs(line + camera.base - depth) <=
           0.1f * std::abs(camera.base) + 0.0001f * std::abs(line);
}

void Occlusion::AddLens(Scene& scene, const Lens& lens) {
    if (lens.vertices == 0) {
        return;
    }
    const auto is_near = [](float a, float b) { return std::abs(a - b) <= 0.02f * b; };
    Lens* place = &scene.lenses[0];
    for (Lens& other : scene.lenses) {
        if (other.vertices != 0 && is_near(other.size[0], lens.size[0]) &&
            is_near(other.size[1], lens.size[1])) {
            other.vertices += lens.vertices;
            return;
        }
        if (other.vertices < place->vertices) {
            place = &other;
        }
    }
    *place = lens;
}

void Occlusion::AddFog(Pica::PicaCore& pica, Scene& scene) {
    const auto& regs = pica.regs.internal;
    const u32 count = regs.pipeline.num_vertices;
    if (regs.texturing.fog_mode != Pica::TexturingRegs::FogMode::Fog ||
        count <= scene.fog_vertices) {
        return;
    }
    scene.fog_vertices = count;
    scene.fog_flip = regs.texturing.fog_flip != 0;
    const auto& lut = pica.fog.lut;
    std::ranges::transform(lut, scene.fog.begin(),
                           [](const auto& entry) { return entry.ToFloat(); });
    scene.fog.back() = lut.back().ToFloat() + lut.back().DiffToFloat();
}

void Occlusion::FindFog(const Scene& scene, OcclusionView& view) {
    view.fog = {1.0e30f, 2.0e30f, 1.0f, 0.0f};
    if (scene.fog_vertices == 0) {
        return;
    }
    const auto seen_at = [&](float distance) {
        float depth = view.depth[2] != 0.0f ? view.depth[0] * distance + view.depth[1]
                                            : view.depth[0] + view.depth[1] / distance;
        depth = std::clamp(scene.fog_flip ? 1.0f - depth : depth, 0.0f, 1.0f) * 128.0f;
        const std::size_t entry = std::min(static_cast<std::size_t>(depth), std::size_t{127});
        return std::lerp(scene.fog[entry], scene.fog[entry + 1], depth - static_cast<float>(entry));
    };
    // From where the camera's picture begins to where even large worlds end
    constexpr std::size_t Steps = 80;
    constexpr float StepFactor = 1.15f;
    const float nearest = std::abs(scene.camera.base);
    const float least = seen_at(nearest * std::pow(StepFactor, static_cast<float>(Steps)));
    const float most = seen_at(nearest);
    float distance = nearest;
    float begin = nearest;
    for (std::size_t i = 0; i < Steps; ++i, distance *= StepFactor) {
        const float seen = seen_at(distance);
        if (seen > std::lerp(least, most, 0.95f)) {
            begin = distance;
        }
        if (seen <= std::lerp(least, most, 0.05f)) {
            break;
        }
    }
    view.fog = {begin, std::max(distance, begin * StepFactor), std::clamp(least, 0.0f, 1.0f), 0.0f};
}

bool Occlusion::AddToScene(Pica::PicaCore& pica, bool is_indexed) {
    const auto& regs = pica.regs.internal;
    const auto& merger = regs.framebuffer.output_merger;
    const auto& framebuffer = regs.framebuffer.framebuffer;
    const PAddr color = framebuffer.GetColorBufferPhysicalAddress();
    const PAddr depth = framebuffer.GetDepthBufferPhysicalAddress();
    const u32 count = regs.pipeline.num_vertices;
    const bool writes_depth = merger.depth_write_enable != 0 && depth != 0;
    const u32 corner = CornerOf(regs.rasterizer);
    const auto is_here = [&](const auto& other) {
        return other.color == color && other.corner == corner;
    };
    auto scene = std::ranges::find_if(scenes, is_here);
    if (color == 0 || (scene == scenes.end() && !writes_depth)) {
        return true;
    }

    // Smoke, light and water come last and lie over the shade.
    if (scene != scenes.end() && !writes_depth && !scene->shaded &&
        IsNearlyAllOf(scene->drawn.solid, scene->expected.solid)) {
        Shade(pica, *scene);
    }

    // Small things are not needed to know the camera, only whether it sees them.
    constexpr u32 LargeEnough = 8;
    const bool is_seen = scene != scenes.end() && IsSeenBy(pica, is_indexed, scene->camera);
    Lens lens;
    std::optional<Camera> camera;
    if (!is_seen || (!scene->shaded && count >= scene->vertices / LargeEnough)) {
        camera = FindCamera(pica, is_indexed, lens);
        if (!camera && !is_seen) {
            return true;
        }
    }
    if (scene == scenes.end()) {
        scene = scenes.begin() + next_scene;
        next_scene = (next_scene + 1) % scenes.size();
        const auto size = std::ranges::find_if(sizes, is_here);
        DropSun(pica, *scene);
        *scene = {.color = color, .corner = corner, .sun = Settings::GetSun()};
        if (size != sizes.end()) {
            scene->expected = size->amount;
            scene->expected_menus = size->menus;
            scene->was_helper = size->is_helper;
        }
        // Buffers begin with the last line, and those of the picture may be larger than it.
        const auto rect = regs.rasterizer.GetViewportRect();
        const s32 width = static_cast<s32>(framebuffer.GetWidth());
        const s32 height = static_cast<s32>(framebuffer.GetHeight());
        const auto range = [&](PAddr address, u32 bytes) {
            const s32 first = std::clamp(height - rect.top, 0, height);
            const s32 last = std::clamp(height - rect.bottom, first, height);
            return Range{address + static_cast<u32>(first * width) * bytes,
                         address + static_cast<u32>(last * width) * bytes};
        };
        scene->color_range =
            range(color, Pica::FramebufferRegs::BytesPerColorPixel(framebuffer.color_format));
        scene->depth_range =
            range(depth, Pica::FramebufferRegs::BytesPerDepthPixel(framebuffer.depth_format));
        scene->camera = *camera;
    } else if (!is_seen) {
        // What was drawn so far may be the background, with a camera of its own.
        if (scene->shaded || !writes_depth || count <= scene->vertices) {
            return false;
        }
        scene->drawn = {};
        scene->before_flat = 0;
        scene->flat_places = 0;
        scene->lenses = {};
        scene->fog_vertices = 0;
        DropSun(pica, *scene);
        scene->sun = Settings::GetSun();
        scene->camera = *camera;
    }
    scene->drawn.all += count;
    if (writes_depth) {
        scene->drawn.solid += count;
        if (!scene->shaded) {
            AddLens(*scene, lens);
            AddFog(pica, *scene);
            AddToSun(pica, *scene, is_indexed);
        }
        if (!scene->shaded && count > scene->vertices) {
            scene->vertices = count;
            scene->framebuffer = regs.framebuffer;
            scene->rasterizer = regs.rasterizer;
        }
    }
    return true;
}

std::optional<Sun::Object> Occlusion::Measure(Pica::PicaCore& pica, bool is_indexed) {
    const auto& regs = pica.regs.internal;
    const auto& pipeline = regs.pipeline;
    const std::array<u32, 6> name{pipeline.vertex_attributes.GetPhysicalBaseAddress(),
                                  pipeline.vertex_attributes.attribute_loaders[0].data_offset,
                                  pipeline.index_array.offset,
                                  pipeline.vertex_offset,
                                  regs.vs.main_offset,
                                  pipeline.num_vertices};
    Sun::Object object{
        .key = Common::ComputeHash64(name.data(), sizeof(name)),
        .vertices = pipeline.num_vertices,
    };
    const auto to_vector = [](const Pica::OutputVertex& vertex) {
        return Vector{vertex.pos.x.ToFloat32(), vertex.pos.y.ToFloat32(), vertex.pos.w.ToFloat32()};
    };

    // Moves the first vertex along each axis. The way that it takes in the picture then has to be
    // about as long as the vertex is far away, or the numbers are not exact enough.
    const auto measure = [&](std::size_t attribute, float& step) {
        for (u32 turn = 0; turn < 3; ++turn) {
            const std::array<std::array<float, 3>, 4> moves{
                {{}, {step, 0.0f, 0.0f}, {0.0f, step, 0.0f}, {0.0f, 0.0f, step}}};
            std::array<Vector, 4> points{};
            std::array<double, 4> depths{};
            std::size_t count = 0;
            pica.ShadeVertices(
                is_indexed, FirstVertex,
                [&](const Pica::OutputVertex& vertex) {
                    depths[count] = vertex.pos.z.ToFloat32();
                    points[count++] = to_vector(vertex);
                    return true;
                },
                moves, attribute);
            object.to_picture.origin = points[0];
            double wanted = 0.0;
            double most = 0.0;
            double along = 0.0;
            double away = 0.0;
            for (std::size_t axis = 1; axis < 4; ++axis) {
                const double farther = points[axis][2] - points[0][2];
                along += (depths[axis] - depths[0]) * farther;
                away += farther * farther;
            }
            object.depth = {along / away, depths[0] - along / away * points[0][2]};
            for (std::size_t i = 0; i < 3; ++i) {
                wanted = std::max(wanted, std::abs(points[0][i]));
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    const double way = points[axis + 1][i] - points[0][i];
                    object.to_picture.axes[axis][i] = way / static_cast<double>(step);
                    most = std::max(most, std::abs(way));
                }
            }
            if (!(most > 0.0) || !(wanted > 0.0) || !std::isfinite(most)) {
                return false;
            }
            if (most > 0.05 * wanted && most < 20.0 * wanted) {
                break;
            }
            step *= static_cast<float>(0.5 * wanted / most);
        }
        return object.to_picture.Inverse().has_value();
    };

    if (Sun::Shape* const shape = sun.FindShape(object.key)) {
        return shape->step != 0.0f && measure(shape->attribute, shape->step) ? std::optional{object}
                                                                             : std::nullopt;
    }
    // The position is mostly the first attribute, but not always.
    Sun::Shape& shape = sun.AddShape(object.key);
    const std::size_t attributes =
        std::min<std::size_t>(pipeline.vertex_attributes.GetNumTotalAttributes(), 6);
    for (std::size_t attribute = 0; attribute < attributes; ++attribute) {
        float step = 1.0f;
        if (!measure(attribute, step)) {
            continue;
        }
        shape.attribute = attribute;
        shape.step = step;
        const auto back = object.to_picture.Inverse();
        std::array<u32, 16> corners;
        for (std::size_t i = 0; i < corners.size(); ++i) {
            corners[i] =
                static_cast<u32>(u64{i} * (pipeline.num_vertices - 1) / (corners.size() - 1));
        }
        std::size_t count = 0;
        pica.ShadeVertices(is_indexed, corners, [&](const Pica::OutputVertex& vertex) {
            shape.points[count++] = *back * to_vector(vertex);
            return true;
        });
        shape.is_round = IsRound(pica, is_indexed, *back);
        return object;
    }
    return std::nullopt;
}

bool Occlusion::IsRound(Pica::PicaCore& pica, bool is_indexed, const Affine& from_picture) {
    // Triangles that follow each other mostly share an edge. On a wall there is no angle between
    // them, and on a box nearly always none or a right one.
    using Topology = Pica::PipelineRegs::TriangleTopology;
    const auto& pipeline = pica.regs.internal.pipeline;
    const u32 between = pipeline.triangle_topology == Topology::Strip ? 1 : 3;
    if (pipeline.triangle_topology == Topology::Fan || pipeline.num_vertices < between + 3) {
        return false;
    }
    constexpr u32 Samples = 32;
    const u32 pairs = (pipeline.num_vertices - 3) / between;
    std::array<u32, Samples * 6> corners;
    const u32 samples = std::min(pairs, Samples);
    for (u32 i = 0; i < samples; ++i) {
        const u32 first = static_cast<u32>(u64{pairs} * i / samples) * between;
        for (u32 corner = 0; corner < 3; ++corner) {
            corners[i * 6 + corner] = first + corner;
            corners[i * 6 + 3 + corner] = first + between + corner;
        }
    }
    std::array<Vector, Samples * 6> points{};
    std::size_t count = 0;
    pica.ShadeVertices(is_indexed, std::span{corners}.first(samples * 6),
                       [&](const Pica::OutputVertex& vertex) {
                           points[count++] = from_picture * Vector{vertex.pos.x.ToFloat32(),
                                                                   vertex.pos.y.ToFloat32(),
                                                                   vertex.pos.w.ToFloat32()};
                           return true;
                       });
    const auto normal = [](const Vector* corner) {
        const Vector a{corner[1][0] - corner[0][0], corner[1][1] - corner[0][1],
                       corner[1][2] - corner[0][2]};
        const Vector b{corner[2][0] - corner[0][0], corner[2][1] - corner[0][1],
                       corner[2][2] - corner[0][2]};
        return Vector{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
                      a[0] * b[1] - a[1] * b[0]};
    };
    u32 known = 0;
    u32 bent = 0;
    for (std::size_t i = 0; i + 6 <= count; i += 6) {
        const auto first = std::span{points}.subspan(i, 3);
        const auto second = std::span{points}.subspan(i + 3, 3);
        if (std::ranges::count_if(second, [&](const Vector& point) {
                return std::ranges::find(first, point) != first.end();
            }) != 2) {
            continue;
        }
        const Vector a = normal(first.data());
        const Vector b = normal(second.data());
        const double both = std::hypot(a[0], a[1], a[2]) * std::hypot(b[0], b[1], b[2]);
        if (!(both > 0.0)) {
            continue;
        }
        // Every other triangle of a strip is turned around.
        const double cosine = std::abs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / both;
        constexpr double Least = 0.9925; // 7 degrees
        constexpr double Most = 0.34;    // 70 degrees
        ++known;
        bent += cosine < Least && cosine > Most ? 1 : 0;
    }
    constexpr float RoundShare = 0.45f;
    return known >= 4 && static_cast<float>(bent) >= RoundShare * static_cast<float>(known);
}

Occlusion::DepthPlace Occlusion::DepthPlaceOf(const Pica::RasterizerRegs& rasterizer) {
    return {
        .range = rasterizer.viewport_depth_range,
        .offset = rasterizer.viewport_depth_near_plane,
        .by_distance =
            rasterizer.depthmap_enable == Pica::RasterizerRegs::DepthBuffering::WBuffering,
    };
}

void Occlusion::AddToSun(Pica::PicaCore& pica, Scene& scene, bool is_indexed) {
    const auto& regs = pica.regs.internal;
    if (scene.sun.shadows == Settings::SunShadows::Off || scene.was_helper || scene.has_no_sun ||
        regs.framebuffer.framebuffer.IsFlipped()) {
        return;
    }
    constexpr std::size_t MostObjects = 4096;
    if (scene.objects.size() == MostObjects) {
        return;
    }
    bool is_round = false;
    if (const auto object = Measure(pica, is_indexed)) {
        scene.objects.push_back(*object);
        const Sun::Shape* const shape = sun.FindShape(object->key);
        is_round = shape != nullptr && shape->is_round;
        const DepthPlace depth_place = DepthPlaceOf(regs.rasterizer);
        if (std::ranges::find(scene.depth_places, depth_place) == scene.depth_places.end()) {
            scene.depth_places.push_back(depth_place);
        }
    }
    const Body body = BodyOf(regs);
    if (body == Body::None) {
        return;
    }
    if (!scene.casters) {
        // Some games draw the pictures for both eyes at the same time.
        const auto find = [&](u32 place) {
            return std::ranges::find(scenes, std::optional{place}, &Scene::casters);
        };
        u32 place = find(0) == scenes.end() ? 0 : 1;
        if (const auto other = find(place); other != scenes.end()) {
            // One of them was never completed.
            const auto last = find(0)->casters_since < other->casters_since ? find(0) : other;
            place = *last->casters;
            DropSun(pica, *last);
            last->has_no_sun = true;
        }
        scene.casters = place;
        scene.casters_since = ++casters_count;
        pica.GetRasterizer()->BeginShadows(place);
    }
    caster = ShadowCaster{
        .scene = *scene.casters, .has_holes = body == Body::Holes, .is_round = is_round};
}

void Occlusion::DropSun(Pica::PicaCore& pica, Scene& scene) {
    scene.objects.clear();
    scene.depth_places.clear();
    if (scene.casters) {
        pica.GetRasterizer()->DropShadows(*scene.casters);
        scene.casters.reset();
    }
}

void Occlusion::DrawShadows(Pica::PicaCore& pica, Scene& scene, const OcclusionView& view,
                            float wider) {
    float dark = Strength(scene.sun.shadows, 0.4f, 0.6f);
    if (scene.sun.darkness != 100) {
        dark *= static_cast<float>(scene.sun.darkness) / 100.0f;
    }
    if (dark != 0.0f && !scene.objects.empty()) {
        const SunAngles angles{.direction = static_cast<double>(scene.sun.direction),
                               .height = static_cast<double>(scene.sun.height)};
        const auto place = sun.Find(scene.objects, scene.color, scene.corner, wider, angles);
        if (place && scene.casters) {
            // The scene's camera is that of the first thing, which often is the sky. As that is far
            // away, its numbers are not exact enough here.
            auto depth =
                DepthOf(pica.regs.internal.rasterizer,
                        {static_cast<float>(place->depth[0]), static_cast<float>(place->depth[1])});
            // The ground must not seem to be farther away than it is, or it would be in its own
            // shadow. So what is moved the least tells how to read the depth, however small it is.
            constexpr float Little = 0.001f;
            const DepthPlace main = DepthPlaceOf(pica.regs.internal.rasterizer);
            // In some games the depth grows towards the camera.
            const float nearer =
                (view.depth[2] != 0.0f ? depth[0] : -depth[1]) < 0.0f ? -1.0f : 1.0f;
            float more = 0.0f;
            for (const DepthPlace& other : scene.depth_places) {
                const float farther = nearer * (f24::FromRaw(other.offset).ToFloat32() -
                                                f24::FromRaw(main.offset).ToFloat32());
                if (other.range == main.range && other.by_distance == main.by_distance &&
                    farther < Little) {
                    more = std::max(more, farther);
                }
            }
            depth[0] += nearer * more;
            const ShadowView shadows{
                .depth = {depth[0], depth[1], view.depth[2], dark},
                .lens = place->lens,
                .fog = view.fog,
                .rows = place->from_view,
                .reach = {place->reach, place->round_reach, place->low, 0.0f},
            };
            pica.GetRasterizer()->DrawShadows(*scene.casters, shadows, place->from_picture);
        }
    }
    DropSun(pica, scene);
}

void Occlusion::Shade(Pica::PicaCore& pica, Scene& scene) {
    scene.shaded = true;
    if (scene.is_helper || scene.was_helper) {
        DropSun(pica, scene);
        return; // Shade in it would become outlines.
    }

    // How large the area around a pixel is, as a part of the picture's height
    constexpr float Radius = 0.07f;
    const float shade = Strength(Settings::values.ambient_occlusion.GetValue(), 2.5f, 4.5f);
    const float light = Strength(Settings::values.rim_light.GetValue(), 0.8f, 1.6f);
    const float aspect = static_cast<float>(Settings::GetTopScreenWidth()) /
                         static_cast<float>(Core::kScreenTopHeight);

    // With widescreen the picture shows more at its sides than the game made it for.
    const float wider = static_cast<float>(Settings::GetTopScreenWidth()) /
                        static_cast<float>(Core::kScreenTopWidth);

    // Stretched models give wrong ones, but most of the scene is not stretched.
    std::array<float, 2> lens{0.41f, 0.41f * 400.0f / 240.0f}; // 45 degrees
    const auto best = std::ranges::max_element(scene.lenses, {}, &Lens::vertices);
    if (best->vertices != 0) {
        lens = best->size;
    }

    const auto& rasterizer = scene.rasterizer;
    const auto depth = DepthOf(rasterizer, {scene.camera.slope, scene.camera.base});
    const bool by_distance =
        rasterizer.depthmap_enable == Pica::RasterizerRegs::DepthBuffering::WBuffering;
    const bool has_16_bits =
        scene.framebuffer.framebuffer.depth_format == Pica::FramebufferRegs::DepthFormat::D16;
    OcclusionView view{
        .depth = {depth[0], depth[1], by_distance ? 1.0f : 0.0f, shade},
        // The picture stands on its side, so its height is the x axis.
        .lens = {lens[0], lens[1] * wider, Radius, Radius / aspect},
        .exact = {has_16_bits ? 1.0f / 0xFFFF : 1.0f / 0xFFFFFF, 0.0f, 0.0f, 0.0f},
    };
    FindFog(scene, view);
    view.fog[3] = light;

    auto& regs = pica.regs.internal;
    std::swap(regs.framebuffer, scene.framebuffer);
    std::swap(regs.rasterizer, scene.rasterizer);
    DrawShadows(pica, scene, view, wider);
    if (shade != 0.0f || light != 0.0f) {
        pica.GetRasterizer()->DrawOcclusion(view);
    }
    std::swap(regs.framebuffer, scene.framebuffer);
    std::swap(regs.rasterizer, scene.rasterizer);
}

} // namespace Fusion
