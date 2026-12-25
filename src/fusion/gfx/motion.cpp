// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include "common/alignment.h"
#include "common/settings.h"
#include "fusion/gfx/motion.h"
#include "fusion/gfx/scene.h"
#include "video_core/pica/output_vertex.h"
#include "video_core/pica/shader_unit.h"
#include "video_core/shader/shader.h"

namespace Fusion::Scene {

namespace {

using Pica::f24;
using Format = Pica::PipelineRegs::VertexAttributeFormat;

/// Where a vertex attribute is in the copy of a draw's vertices.
struct Source {
    u32 attribute;
    u32 loader;
    u32 offset; ///< From the start of the loader's vertex
    u32 elements;
    Format format;
};

std::vector<Source> SourcesOf(const Draw& draw) {
    const auto& config = draw.regs.pipeline.vertex_attributes;
    std::vector<Source> sources;
    for (u32 i = 0; i < 12; ++i) {
        const auto& loader = config.attribute_loaders[i];
        u32 offset = 0;
        for (u32 component = 0; component < std::min<u32>(loader.component_count, 12);
             ++component) {
            const u32 attribute = loader.GetComponent(component);
            if (attribute < 12) {
                offset = Common::AlignUp(offset, config.GetElementSizeInBytes(attribute));
                if (offset + config.GetStride(attribute) <= loader.byte_count) {
                    sources.push_back({attribute, i, offset, config.GetNumElements(attribute),
                                       config.GetFormat(attribute)});
                }
                offset += config.GetStride(attribute);
            } else {
                offset = Common::AlignUp(offset, 4) + (attribute - 11) * 4;
            }
        }
    }
    return sources;
}

std::span<const u8> VerticesOf(const Frame& frame, const Draw& draw) {
    return std::span{frame.data}.subspan(draw.vertices.begin, draw.vertices.size);
}

std::span<const u8> IndicesOf(const Frame& frame, const Draw& draw) {
    return std::span{frame.data}.subspan(draw.vertices.indices, draw.vertices.index_size);
}

/// Whether each vertex of one is the same corner of the same shape as in the other.
bool SameShape(const Frame& older_frame, const Draw& older, const Frame& newer_frame,
               const Draw& newer) {
    const auto& a = older.regs.pipeline;
    const auto& b = newer.regs.pipeline;
    if (older.vertices.size == 0 || older.vertices.size != newer.vertices.size ||
        older.vertices.count != newer.vertices.count || a.num_vertices != b.num_vertices ||
        !std::ranges::equal(IndicesOf(older_frame, older), IndicesOf(newer_frame, newer))) {
        return false;
    }
    const auto before = SourcesOf(older);
    const auto after = SourcesOf(newer);
    return older.vertices.loaders == newer.vertices.loaders &&
           std::ranges::equal(before, after, [](const Source& x, const Source& y) {
               return x.attribute == y.attribute && x.loader == y.loader && x.offset == y.offset &&
                      x.elements == y.elements && x.format == y.format;
           });
}

template <typename T>
T Read(const u8* from) {
    T value;
    std::memcpy(&value, from, sizeof(value));
    return value;
}

template <typename T>
void BlendValues(u8* to, const u8* older, u32 count, float position) {
    for (u32 i = 0; i < count; ++i) {
        const u32 at = i * sizeof(T);
        const T from = Read<T>(older + at);
        const T newest = Read<T>(to + at);
        if (from == newest) {
            continue;
        }
        const float a = static_cast<float>(from);
        const float b = static_cast<float>(newest);
        const float value = a + (b - a) * position;
        if (!std::isfinite(value)) {
            continue;
        }
        const T result =
            std::is_integral_v<T> ? static_cast<T>(std::lround(value)) : static_cast<T>(value);
        std::memcpy(to + at, &result, sizeof(result));
    }
}

/// A vertex as the game's shader gets it. `vertex` counts from the first one the draw uses.
Pica::AttributeBuffer Load(const Frame& frame, const Draw& draw, std::span<const Source> sources,
                           u32 vertex) {
    Pica::AttributeBuffer input = draw.default_attributes;
    const auto& config = draw.regs.pipeline.vertex_attributes;
    const auto vertices = VerticesOf(frame, draw);
    for (const Source& source : sources) {
        if (config.IsDefaultAttribute(source.attribute)) {
            continue;
        }
        const u8* from = vertices.data() + draw.vertices.loaders[source.loader] +
                         config.attribute_loaders[source.loader].byte_count * vertex +
                         source.offset;
        auto& to = input[source.attribute];
        for (u32 i = 0; i < 4; ++i) {
            const float value = [&] {
                if (i >= source.elements) {
                    return i == 3 ? 1.0f : 0.0f;
                }
                switch (source.format) {
                case Format::BYTE:
                    return static_cast<float>(Read<s8>(from + i));
                case Format::UBYTE:
                    return static_cast<float>(Read<u8>(from + i));
                case Format::SHORT:
                    return static_cast<float>(Read<s16>(from + i * 2));
                default:
                    return Read<float>(from + i * 4);
                }
            }();
            to[i] = f24::FromFloat32(value);
        }
    }
    return input;
}

/// Corners of some of a draw's triangles, spread over all of it. Of a small draw that can hold
/// `separate` things, it is all of them.
std::vector<std::array<u32, 3>> SomeTriangles(const Frame& frame, const Draw& draw, bool separate) {
    // Text and menus are few triangles, each of which can be something of its own.
    constexpr u32 AllOf = 32;
    constexpr u32 SomeOf = 5;
    using Topology = Pica::PipelineRegs::TriangleTopology;
    const u32 corners = draw.regs.pipeline.num_vertices;
    const auto topology = draw.regs.pipeline.triangle_topology.Value();
    const bool strip = topology == Topology::Strip;
    const bool fan = topology == Topology::Fan;
    if (corners < 3) {
        return {};
    }
    const u32 total = strip || fan ? corners - 2 : corners / 3;
    const u32 taken = std::min(total, separate && total <= AllOf ? AllOf : SomeOf);
    const auto indices = IndicesOf(frame, draw);
    const bool wide = draw.regs.pipeline.index_array.format != 0;
    const auto vertex_at = [&](u32 corner) -> u32 {
        if (draw.kind != Draw::Kind::Elements) {
            return corner;
        }
        const u32 index = wide ? Read<u16>(indices.data() + corner * 2) : indices[corner];
        return index - draw.vertices.first;
    };
    std::vector<std::array<u32, 3>> triangles;
    for (u32 i = 0; i < taken; ++i) {
        const u32 triangle = static_cast<u32>(static_cast<u64>(i) * total / taken);
        const u32 first = strip || fan ? triangle : triangle * 3;
        triangles.push_back(
            {vertex_at(fan ? 0 : first), vertex_at(first + 1), vertex_at(first + 2)});
    }
    return triangles;
}

/// What matters here of a vertex on the screen.
struct Corner {
    float x; ///< In pixels
    float y;
    float w;
    std::array<float, 2> texture;
};

struct Shape {
    float x = 0;
    float y = 0;
    float u = 0;
    float v = 0;
    float u_size = 0;
    float v_size = 0;
    std::array<float, 4> edges{}; ///< Two sides, which tell its size and how it is turned
    bool in_front = true;
    bool behind = true; ///< All of it is behind the viewer
    bool visible = false;
    bool flat = true;
};

Shape ShapeOf(std::array<Corner, 3> corners, float width, float height) {
    Shape shape;
    shape.edges = {corners[1].x - corners[0].x, corners[1].y - corners[0].y,
                   corners[2].x - corners[0].x, corners[2].y - corners[0].y};
    // The ground can reach from the picture to far past the viewer. That end of it races when the
    // view hardly moves, and nobody sees it.
    for (Corner& corner : corners) {
        if (std::isfinite(corner.x) && std::isfinite(corner.y)) {
            corner.x = std::clamp(corner.x, -2 * width, 2 * width);
            corner.y = std::clamp(corner.y, -2 * height, 2 * height);
        }
    }
    float left = corners[0].x, right = left, bottom = corners[0].y, top = bottom;
    float u0 = corners[0].texture[0], u1 = u0, v0 = corners[0].texture[1], v1 = v0;
    for (const Corner& corner : corners) {
        shape.behind &= corner.w <= 0;
        shape.in_front &= corner.w > 0 && std::isfinite(corner.x) && std::isfinite(corner.y);
        shape.flat &= std::abs(corner.w - corners[0].w) < 1e-4f * std::abs(corners[0].w);
        shape.x += corner.x / 3;
        shape.y += corner.y / 3;
        shape.u += corner.texture[0] / 3;
        shape.v += corner.texture[1] / 3;
        left = std::min(left, corner.x);
        right = std::max(right, corner.x);
        bottom = std::min(bottom, corner.y);
        top = std::max(top, corner.y);
        u0 = std::min(u0, corner.texture[0]);
        u1 = std::max(u1, corner.texture[0]);
        v0 = std::min(v0, corner.texture[1]);
        v1 = std::max(v1, corner.texture[1]);
    }
    shape.u_size = u1 - u0;
    shape.v_size = v1 - v0;
    shape.visible = right > left && top > bottom && right > -width && left < width &&
                    top > -height && bottom < height;
    return shape;
}

/// Whether two triangles have about the same size and turn, wherever they are.
bool LookAlike(const Shape& a, const Shape& b) {
    float difference = 0;
    float size = 0;
    for (std::size_t i = 0; i < a.edges.size(); ++i) {
        difference += std::abs(a.edges[i] - b.edges[i]);
        size += std::max(std::abs(a.edges[i]), std::abs(b.edges[i]));
    }
    return difference < 0.35f * size;
}

struct Shift {
    float x; ///< Where it was
    float y;
    float to_x; ///< How far it moved
    float to_y;
    float length;
};

/// Whether some parts of a flat object went another way than the rest. When it grows or shrinks
/// around a point, like a ring that opens, its parts do move apart, but evenly.
bool ComesApart(std::span<const Shift> shifts) {
    constexpr float FarFromOthers = 40;
    constexpr float MostGrowth = 0.5f;
    const auto differs = [&](float Shift::* at, float Shift::* moved) {
        float middle = 0, mean = 0;
        for (const Shift& shift : shifts) {
            middle += shift.*at / static_cast<float>(shifts.size());
            mean += shift.*moved / static_cast<float>(shifts.size());
        }
        float together = 0, spread = 0;
        for (const Shift& shift : shifts) {
            together += (shift.*at - middle) * (shift.*moved - mean);
            spread += (shift.*at - middle) * (shift.*at - middle);
        }
        const float growth =
            spread > 0 ? std::clamp(together / spread, -MostGrowth, MostGrowth) : 0.0f;
        return std::ranges::any_of(shifts, [&](const Shift& shift) {
            return std::abs(shift.*moved - mean - growth * (shift.*at - middle)) > FarFromOthers;
        });
    };
    return differs(&Shift::x, &Shift::to_x) || differs(&Shift::y, &Shift::to_y);
}

/// Which draws are for the picture a frame shows, and not for the other screen.
std::vector<bool> DrawsOfPicture(const Frame& frame) {
    std::vector<bool> shown(frame.draws.size(), true);
    // A game can show a part of what it draws.
    const auto draws_to = [&](const Draw& draw, PAddr address) {
        const auto& target = draw.regs.framebuffer.framebuffer;
        const PAddr begin = target.GetColorBufferPhysicalAddress();
        return address >= begin &&
               address - begin < target.GetWidth() * target.GetHeight() *
                                     Pica::FramebufferRegs::BytesPerColorPixel(target.color_format);
    };
    // Something a later draw uses as a texture is a part of the picture.
    const auto used_after = [&](std::size_t step, const Pica::DisplayTransferConfig& transfer) {
        return std::any_of(frame.steps.begin() + step, frame.steps.end(), [&](const Step& later) {
            return later.kind == Step::Kind::Draw &&
                   std::ranges::any_of(frame.draws[later.draw].regs.texturing.GetTextures(),
                                       [&](const auto& texture) {
                                           return texture.enabled &&
                                                  Holds(transfer,
                                                        texture.config.GetPhysicalAddress());
                                       });
        });
    };
    std::size_t start = 0;
    for (std::size_t i = 0; i + 1 < frame.steps.size(); ++i) {
        const Step& step = frame.steps[i];
        if (step.kind != Step::Kind::Transfer) {
            continue;
        }
        const PAddr source = step.transfer.GetPhysicalInputAddress();
        if (!step.transfer.is_texture_copy && !used_after(i, step.transfer)) {
            for (std::size_t j = start; j < i; ++j) {
                if (frame.steps[j].kind == Step::Kind::Draw &&
                    draws_to(frame.draws[frame.steps[j].draw], source)) {
                    shown[frame.steps[j].draw] = false;
                }
            }
        }
        start = i + 1;
    }
    return shown;
}

} // namespace

Common::Vec4<f24> Between(const Common::Vec4<f24>& older, const Common::Vec4<f24>& newer,
                          float position) {
    Common::Vec4<f24> result = newer;
    for (std::size_t c = 0; c < 4; ++c) {
        const float from = older[c].ToFloat32();
        const float to = newer[c].ToFloat32();
        if (from != to && std::isfinite(from) && std::isfinite(to)) {
            result[c] = f24::FromFloat32(from + (to - from) * position);
        }
    }
    return result;
}

Pica::Uniforms Between(const Pica::Uniforms& older, const Pica::Uniforms& newer, float position) {
    Pica::Uniforms result = newer;
    for (std::size_t i = 0; i < newer.f.size(); ++i) {
        result.f[i] = Between(older.f[i], newer.f[i], position);
    }
    return result;
}

std::vector<u8> BlendVertices(const Frame& older_frame, const Draw& older, const Frame& newer_frame,
                              const Draw& newer, float position) {
    const auto from = VerticesOf(older_frame, older);
    const auto to = VerticesOf(newer_frame, newer);
    if (from.size() != to.size() || to.empty() ||
        std::memcmp(from.data(), to.data(), to.size()) == 0 ||
        !SameShape(older_frame, older, newer_frame, newer)) {
        return {};
    }
    std::vector<u8> result(to.begin(), to.end());
    const auto& loaders = newer.regs.pipeline.vertex_attributes.attribute_loaders;
    for (const Source& source : SourcesOf(newer)) {
        const u32 stride = loaders[source.loader].byte_count;
        for (u32 vertex = 0; vertex < newer.vertices.count; ++vertex) {
            const u32 at = newer.vertices.loaders[source.loader] + stride * vertex + source.offset;
            u8* const out = result.data() + at;
            const u8* const old = from.data() + at;
            switch (source.format) {
            case Format::BYTE:
                BlendValues<s8>(out, old, source.elements, position);
                break;
            case Format::UBYTE:
                BlendValues<u8>(out, old, source.elements, position);
                break;
            case Format::SHORT:
                BlendValues<s16>(out, old, source.elements, position);
                break;
            default:
                BlendValues<float>(out, old, source.elements, position);
                break;
            }
        }
    }
    return result;
}

MotionCheck::MotionCheck()
    : engine{Pica::CreateEngine(Settings::values.use_shader_jit.GetValue())} {}

MotionCheck::~MotionCheck() = default;

Pica::ShaderSetup& MotionCheck::SetupFor(const Draw& draw) {
    // Each holds 32 KB. Games have few, but some may keep making new ones.
    constexpr std::size_t MostKept = 256;
    if (setups.size() >= MostKept && !setups.contains(draw.vs->hash)) {
        setups.clear();
    }
    auto& setup = setups[draw.vs->hash];
    if (!setup) {
        setup = std::make_unique<Pica::ShaderSetup>();
        setup->UpdateProgramCode(draw.vs->code, draw.vs->code_size);
        setup->UpdateSwizzleData(draw.vs->swizzle, draw.vs->swizzle_size);
    }
    return *setup;
}

MotionCheck::Motion MotionCheck::Judge(const Frame& older_frame, const Draw& older,
                                       const Pica::Uniforms& older_uniforms,
                                       const Frame& newer_frame, const Draw& newer, Way way,
                                       float& deep_length) {
    // In pixels of the picture. A turn that crosses the whole screen in a quarter of a second moves
    // about 50 at 30 pictures a second.
    constexpr float FarForFlat = 120;
    constexpr float FarForDeep = 200;
    constexpr float FarForOtherView = 64;
    constexpr float FarForVertices = 16;

    const bool with_vertices = way == Way::Everything;
    const auto& regs = newer.regs;
    const auto triangles = SomeTriangles(
        newer_frame, newer, with_vertices || regs.framebuffer.output_merger.depth_test_enable == 0);
    const float width = std::abs(f24::FromRaw(regs.rasterizer.viewport_size_x).ToFloat32());
    const float height = std::abs(f24::FromRaw(regs.rasterizer.viewport_size_y).ToFloat32());
    auto& setup = SetupFor(newer);
    engine->SetupBatch(setup, regs.vs.main_offset);

    // Where the triangles are with some uniforms, and with the vertices that `load` gives.
    const auto shapes_of = [&](const Pica::Uniforms& uniforms, auto&& load) {
        setup.uniforms = uniforms;
        setup.uniforms_dirty = true;
        std::unordered_map<u32, Corner> known;
        const auto corner = [&](u32 vertex) {
            const auto [found, is_new] = known.try_emplace(vertex);
            if (is_new) {
                Pica::ShaderUnit unit;
                Pica::AttributeBuffer output{};
                unit.LoadInput(regs.vs, load(vertex));
                engine->Run(setup, unit);
                unit.WriteOutput(regs.vs, output);
                const Pica::OutputVertex result{regs.rasterizer, output};
                const float w = result.pos.w.ToFloat32();
                found->second = {result.pos.x.ToFloat32() / w * width,
                                 result.pos.y.ToFloat32() / w * height,
                                 w,
                                 {result.tc0.x.ToFloat32(), result.tc0.y.ToFloat32()}};
            }
            return found->second;
        };
        std::vector<Shape> shapes;
        for (const auto& triangle : triangles) {
            shapes.push_back(ShapeOf(
                {corner(triangle[0]), corner(triangle[1]), corner(triangle[2])}, width, height));
        }
        return shapes;
    };
    const auto older_sources = SourcesOf(older);
    const auto newer_sources = SourcesOf(newer);
    const auto load_older = [&](u32 vertex) {
        return Load(older_frame, older, older_sources, vertex);
    };
    const auto load_newer = [&](u32 vertex) {
        return Load(newer_frame, newer, newer_sources, vertex);
    };
    // The newer vertices with what else the older draw had.
    const auto load_mixed = [&](u32 vertex) {
        Pica::AttributeBuffer input = load_newer(vertex);
        for (u32 i = 0; i < 12; ++i) {
            if (regs.pipeline.vertex_attributes.IsDefaultAttribute(i)) {
                input[i] = older.default_attributes[i];
            }
        }
        return input;
    };
    const auto before = with_vertices ? shapes_of(older_uniforms, load_older)
                                      : shapes_of(older_uniforms, load_mixed);
    const auto after = shapes_of(newer.vs_uniforms, load_newer);
    if (way == Way::ValuesOnly) {
        // When the vertices moved too, the object never was where the newer ones would put it.
        float x = 0;
        float y = 0;
        u32 count = 0;
        const auto really = shapes_of(older_uniforms, load_older);
        for (std::size_t i = 0; i < triangles.size(); ++i) {
            if (before[i].in_front && really[i].in_front) {
                x += before[i].x - really[i].x;
                y += before[i].y - really[i].y;
                ++count;
            }
        }
        if (std::hypot(x, y) > FarForVertices * static_cast<float>(count)) {
            return Motion::Jumps;
        }
    }

    std::vector<Shift> shifts;
    std::vector<Shape> middles;
    if (with_vertices) {
        middles = shapes_of(Between(older_uniforms, newer.vs_uniforms, 0.5f), [&](u32 vertex) {
            const Pica::AttributeBuffer from = load_older(vertex);
            Pica::AttributeBuffer input = load_newer(vertex);
            for (std::size_t i = 0; i < input.size(); ++i) {
                input[i] = Between(from[i], input[i], 0.5f);
            }
            return input;
        });
    }
    bool flat = true;
    bool strays = false;
    std::size_t other_pictures = 0;
    std::size_t other_shapes = 0;
    std::size_t turned_up = 0;
    float out_of_sight = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < triangles.size(); ++i) {
        const Shape& a = before[i];
        const Shape& b = after[i];
        turned_up += (a.behind && b.in_front && b.visible) || (b.behind && a.in_front && a.visible);
        if (!a.in_front || !b.in_front) {
            continue;
        }
        const float x = b.x - a.x;
        const float y = b.y - a.y;
        const float length = std::hypot(x, y);
        if (!a.visible && !b.visible) {
            out_of_sight = std::min(out_of_sight, length);
            continue;
        }
        shifts.push_back({a.x, a.y, x, y, length});
        flat &= a.flat && b.flat;
        other_shapes += !LookAlike(a, b);
        if (with_vertices) {
            // A game can give the vertices another origin and move that back with the uniforms.
            // Then half of both is somewhere else.
            const float off =
                std::hypot(middles[i].x - (a.x + b.x) / 2, middles[i].y - (a.y + b.y) / 2);
            strays |= !(off <= 4 + length / 4);
        }
        // Letters are parts of one texture. A texture that slides over an object moves less, unless
        // the object moves too, which matters more in a scene than on a menu.
        const auto slides = [](float distance, float size) {
            return distance > 0.01f && distance > 0.5f * size;
        };
        other_pictures += (length < 2 || (a.flat && b.flat)) &&
                          regs.texturing.main_config.texture0_enable &&
                          (slides(std::abs(b.u - a.u), std::min(a.u_size, b.u_size)) ||
                           slides(std::abs(b.v - a.v), std::min(a.v_size, b.v_size)));
    }
    // What was behind the viewer and is in front now did not move there.
    if (turned_up > shifts.size()) {
        return Motion::Jumps;
    }
    if (shifts.empty()) {
        deep_length = out_of_sight;
        return Motion::Hidden;
    }
    if (strays) {
        return Motion::Jumps;
    }
    const auto middle = shifts.begin() + shifts.size() / 2;
    std::ranges::nth_element(shifts, middle, {}, &Shift::length);
    const float length = middle->length;
    if (!flat) {
        deep_length = length;
        // What moves fast still looks the same. From another side it does not.
        if (length > (other_shapes * 2 > shifts.size() ? FarForOtherView : FarForDeep)) {
            return Motion::Jumps;
        }
        return other_pictures * 2 > shifts.size() ? Motion::OtherPicture : Motion::Smooth;
    }
    return length > FarForFlat || other_pictures != 0 || ComesApart(shifts) ? Motion::Jumps
                                                                            : Motion::Smooth;
}

Pica::Uniforms MotionCheck::KeepPicture(const Pica::Uniforms& older, const Frame& frame,
                                        const Draw& draw) {
    const auto& regs = draw.regs;
    const auto sources = SourcesOf(draw);
    const auto triangles = SomeTriangles(frame, draw, false);
    auto& setup = SetupFor(draw);
    engine->SetupBatch(setup, regs.vs.main_offset);
    const auto run = [&](const Pica::Uniforms& uniforms) {
        setup.uniforms = uniforms;
        setup.uniforms_dirty = true;
        std::vector<Pica::OutputVertex> result;
        for (const auto& triangle : triangles) {
            Pica::ShaderUnit unit;
            Pica::AttributeBuffer output{};
            unit.LoadInput(regs.vs, Load(frame, draw, sources, triangle[0]));
            engine->Run(setup, unit);
            unit.WriteOutput(regs.vs, output);
            result.emplace_back(regs.rasterizer, output);
        }
        return result;
    };
    Pica::Uniforms result = older;
    const auto before = run(older);
    for (std::size_t i = 0; i < older.f.size(); ++i) {
        if (std::memcmp(&older.f[i], &draw.vs_uniforms.f[i], sizeof(older.f[i])) == 0) {
            continue;
        }
        Pica::Uniforms one = older;
        one.f[i] = draw.vs_uniforms.f[i];
        const auto after = run(one);
        bool moves = false;
        bool slides = false;
        for (std::size_t j = 0; j < before.size(); ++j) {
            moves |= std::memcmp(&before[j].pos, &after[j].pos, sizeof(after[j].pos)) != 0;
            slides |= std::memcmp(&before[j].tc0, &after[j].tc0, sizeof(after[j].tc0)) != 0;
        }
        if (slides && !moves) {
            result.f[i] = draw.vs_uniforms.f[i];
        }
    }
    return result;
}

void MotionCheck::Run(const Frame& older, const Frame& newer, Matches& matches) {
    u32 seen = 0;
    u32 jumps_seen = 0;
    struct Pass {
        std::vector<u32> hidden;
        u32 seen = 0;
        u32 jumps = 0;
    };
    std::unordered_map<u32, Pass> passes;
    std::unordered_map<u64, u32> times_drawn;
    for (const Draw& draw : newer.draws) {
        ++times_drawn[draw.any_pass_key];
    }
    std::vector<float> lengths;
    std::vector<std::pair<u32, float>> repeated;
    const auto in_picture = DrawsOfPicture(newer);
    matches.blend.assign(newer.draws.size(), Matches::Blend::Everything);
    for (u32 i = 0; i < newer.draws.size(); ++i) {
        if (!matches.older[i]) {
            matches.blend[i] =
                matches.reordered.contains(i) ? Matches::Blend::Values : Matches::Blend::Nothing;
            continue;
        }
        const Draw& to = newer.draws[i];
        const Draw& from = older.draws[*matches.older[i]];
        // What a geometry shader makes of the vertices is not known here.
        if (to.vertices.size == 0 || to.regs.pipeline.use_gs == Pica::PipelineRegs::UseGS::Yes) {
            continue;
        }
        const auto reordered = matches.reordered.find(i);
        const Pica::Uniforms& uniforms =
            reordered != matches.reordered.end() ? reordered->second : from.vs_uniforms;
        const auto old_vertices = VerticesOf(older, from);
        const auto new_vertices = VerticesOf(newer, to);
        const bool other_vertices = !std::ranges::equal(old_vertices, new_vertices);
        const bool with_vertices = other_vertices && SameShape(older, from, newer, to);
        const bool same_values =
            std::memcmp(&uniforms.f, &to.vs_uniforms.f, sizeof(uniforms.f)) == 0 &&
            std::memcmp(&from.default_attributes, &to.default_attributes,
                        sizeof(to.default_attributes)) == 0;
        if (same_values && !with_vertices) {
            lengths.push_back(0);
            continue;
        }
        float length = -1;
        Motion motion = Judge(older, from, uniforms, newer, to,
                              with_vertices ? Way::Everything : Way::SameVertices, length);
        if ((motion == Motion::Jumps || motion == Motion::OtherPicture) && with_vertices) {
            matches.blend[i] = Matches::Blend::Values;
            motion = same_values ? Motion::Smooth
                                 : Judge(older, from, uniforms, newer, to, Way::ValuesOnly, length);
        }
        Pass& pass = passes[to.pass];
        if (motion == Motion::Hidden) {
            // Another object of the same shape on the other side of the picture. Halfway between
            // the two it would be in sight.
            constexpr float FarOutOfSight = 200;
            if (length > FarOutOfSight && times_drawn[to.any_pass_key] > 1) {
                matches.blend[i] = Matches::Blend::Nothing;
                continue;
            }
            pass.hidden.push_back(i);
            continue;
        }
        ++pass.seen;
        pass.jumps += motion == Motion::Jumps;
        seen += in_picture[i];
        if (motion == Motion::Jumps) {
            matches.blend[i] = Matches::Blend::Nothing;
            ++matches.jumps;
            jumps_seen += in_picture[i];
        } else if (motion == Motion::OtherPicture) {
            // Another face on the same head. The game may draw the head more than once, so it has
            // to move like the rest.
            matches.reordered.insert_or_assign(i, KeepPicture(uniforms, newer, to));
        }
        if (motion != Motion::Jumps && length >= 0) {
            lengths.push_back(length);
            if (times_drawn[to.any_pass_key] > 1) {
                repeated.emplace_back(i, length);
            }
        }
    }
    // When one of several objects of the same shape leaves the picture and another one comes in,
    // they are matched, as nothing else is left for them. That is a much longer way than the rest
    // goes.
    if (!repeated.empty()) {
        constexpr float FarFromRest = 32;
        const auto middle = lengths.begin() + lengths.size() / 2;
        std::ranges::nth_element(lengths, middle);
        for (const auto& [draw, length] : repeated) {
            if (length > *middle + FarFromRest) {
                matches.blend[draw] = Matches::Blend::Nothing;
                ++matches.jumps;
                ++passes[newer.draws[draw].pass].jumps;
                jumps_seen += in_picture[draw];
            }
        }
    }
    // Only some triangles were looked at. An object can be in sight although those are not, and
    // then it does what most of the same scene does.
    for (const auto& [number, pass] : passes) {
        if (pass.jumps * 2 > pass.seen) {
            for (const u32 draw : pass.hidden) {
                matches.blend[draw] = Matches::Blend::Nothing;
            }
        }
    }
    // Little in common, or a jump of most things, means that the game shows another place.
    matches.cut = (matches.exact + matches.loose) * 2 < newer.draws.size() ||
                  (jumps_seen >= 3 && jumps_seen * 2 > seen);
}

} // namespace Fusion::Scene
