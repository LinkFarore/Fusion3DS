// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// "Fewer freezes": random programs draw random meshes, on the graphics card, on the processor and
// mixed. All three pictures have to be the same. Needs a graphics card or lavapipe:
//     tests "[.vulkan][processor_first]"
// The environment variable FUSION3DS_ROUNDS says how many pictures there are, FUSION3DS_FIRST_ROUND
// with which it begins, and FUSION3DS_ROUND draws only that one and writes it to the folder in
// FUSION3DS_PICTURES.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#ifdef ENABLE_VULKAN

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/memory.h"
#include "core/perf_stats.h"
#include "fusion/gfx/exact_position.h"
#include "fusion/gfx/rounder.h"
#include "fusion/presets/presets.h"
#include "tests/fusion/picture_bench.h"
#include "tests/fusion/picture_compare.h"
#include "tests/fusion/random_program.h"
#include "video_core/gpu.h"
#include "video_core/pica/pica_core.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_base.h"
#include "video_core/renderer_vulkan/vk_common.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_processor_first.h"

namespace {

using namespace Fusion::Bench;
using namespace Fusion::PicaRegisters;
using Fusion::PicaProgram;
using Op = PicaProgram::Op;
using Format = Pica::PipelineRegs::VertexAttributeFormat;
using Topology = Pica::PipelineRegs::TriangleTopology;
using CompareFunc = Pica::FramebufferRegs::CompareFunc;
using Pica::f24;

constexpr u32 Width = 240; ///< The screens of the 3DS are turned
constexpr u32 Height = 400;
constexpr PAddr ColorAt = Memory::VRAM_PADDR;
constexpr PAddr DepthAt = Memory::VRAM_PADDR + 0x80000;
constexpr PAddr VerticesAt = Memory::FCRAM_PADDR + 0x4000000;
constexpr PAddr TextureAt = Memory::FCRAM_PADDR + 0x5000000;
constexpr u32 TextureSize = 64;
constexpr u32 IndicesAt = 0x100000; ///< From VerticesAt

// The uniforms after those that a random program reads
constexpr u32 Projection = 40;
constexpr u32 Model = 44;
constexpr u32 Constants = 47;
constexpr u32 Color = 48;
constexpr u32 Bones = 52;
constexpr u32 BoneCount = 8;

struct Attribute {
    Format format;
    u32 size;
    bool is_fixed;
    u32 loader;
};

struct Mesh {
    PicaProgram program;
    PicaProgram other_program; ///< Has the same position, but another color
    std::unique_ptr<Pica::Uniforms> uniforms = std::make_unique<Pica::Uniforms>();
    std::array<Attribute, 4> attributes; ///< For the input registers 0 to 3
    std::array<u32, 4> registers;        ///< Of the attributes
    std::array<Common::Vec4<f24>, 4> fixed;
    std::array<std::vector<u8>, 2> vertices;
    std::array<u32, 2> strides;
    std::vector<u16> indices;
    u32 index_size; ///< 0 for none
    u32 count;
    u32 vertex_offset;
    Topology topology;
};

struct Draw {
    std::size_t mesh;
    bool is_second;
    CompareFunc depth;
    bool writes_depth;
    Pica::RasterizerRegs::CullMode cull;
};

struct Scene {
    std::vector<Mesh> meshes;
    std::vector<Draw> draws;
    bool is_flipped;
    bool has_w_buffer;
    bool has_clip_plane;
    bool has_texture;
    bool is_lit; ///< The processor leaves these to a card that needs a geometry shader for them
    u32 resolution;
    int allowed = 0; ///< Steps of 255 that a color may be off
};

class SceneMaker {
public:
    explicit SceneMaker(u32 seed) : random{seed}, programs{random} {}

    Scene Make() {
        Scene scene;
        scene.is_flipped = Chance(4);
        scene.has_w_buffer = Chance(4);
        scene.has_clip_plane = Chance(4);
        scene.has_texture = Chance(3);
        scene.is_lit = Chance(6);
        scene.resolution = Chance(3) ? 3 : 1;
        const u32 meshes = 4 + Number(9);
        for (u32 i = 0; i < meshes; ++i) {
            const bool has_root = Chance(3);
            scene.allowed |= has_root ? 1 : 0;
            scene.meshes.push_back(MakeMesh(has_root, scene.is_lit));
            const auto cull = static_cast<Pica::RasterizerRegs::CullMode>(Number(4));
            static constexpr std::array First = {CompareFunc::Always, CompareFunc::LessThanOrEqual,
                                                 CompareFunc::LessThan};
            static constexpr std::array Second = {CompareFunc::Equal, CompareFunc::Equal,
                                                  CompareFunc::LessThanOrEqual,
                                                  CompareFunc::GreaterThanOrEqual};
            scene.draws.push_back({i, false, First[Number(3)], true, cull});
            scene.draws.push_back({i, true, Second[Number(4)], Chance(3), cull});
        }
        // Some second layers come later, with others in between.
        for (std::size_t i = 1; i + 1 < scene.draws.size(); i += 2) {
            if (Chance(2)) {
                const std::size_t later = i + Number(static_cast<u32>(scene.draws.size() - i));
                std::rotate(scene.draws.begin() + i, scene.draws.begin() + i + 1,
                            scene.draws.begin() + later + 1);
            }
        }
        return scene;
    }

private:
    u32 Number(u32 count) {
        return std::uniform_int_distribution<u32>{0, count - 1}(random);
    }
    bool Chance(u32 one_in) {
        return Number(one_in) == 0;
    }
    float Between(float from, float to) {
        return std::uniform_real_distribution<float>{from, to}(random);
    }
    static Common::Vec4<f24> Vector(float x, float y, float z, float w) {
        return {f24::FromFloat32(x), f24::FromFloat32(y), f24::FromFloat32(z), f24::FromFloat32(w)};
    }

    static void Transform(PicaProgram& p, u32 matrix, u32 to, u32 from, u32 rows,
                          PicaProgram::Address address = PicaProgram::None) {
        static constexpr std::array Masks = {"x", "y", "z", "w"};
        for (u32 row = 0; row < rows; ++row) {
            p.Add(Op::DP4, ToTemp(to, Masks[row]), Uniform(matrix + row), Temp(from), address);
        }
    }

    /// The position is that of a model, moved a little by what the random program has made.
    static void Finish(PicaProgram& p, bool has_bones, bool has_root, bool is_lit, bool is_other) {
        p.Add(Op::MOV, ToTemp(7), Uniform(Constants, "z"));
        p.Add(Op::MOV, ToTemp(8), Uniform(Constants, "w"));
        if (is_other) {
            // Another order gives a graphics card's compiler other ideas.
            p.Add(Op::MOV, ToTemp(15), Uniform(Color + 1));
        }
        // The larger one is the second one if the first is no number
        p.Add(Op::MAX, ToTemp(6), Temp(0), Temp(7));
        p.Add(Op::MIN, ToTemp(6), Temp(6), Temp(8));
        p.Add(Op::MUL, ToTemp(9), Uniform(Constants, "x"), In(0));
        p.Add(Op::ADD, ToTemp(9), Temp(9), Temp(6));
        p.Add(Op::MOV, ToTemp(9, "w"), Uniform(Constants, "y"));
        if (has_bones) {
            p.Add(Op::MOVA, {0, "xy"}, In(2));
            p.Add(Op::MUL, ToTemp(11), Uniform(Color + 2), In(2));
            Transform(p, Bones, 10, 9, 3, PicaProgram::A0x);
            Transform(p, Bones, 12, 9, 3, PicaProgram::A0y);
            p.Add(Op::MUL, ToTemp(9), Temp(10), Temp(11, "z"));
            p.Mad(ToTemp(9), Temp(12), Temp(11, "wwww"), Temp(9));
            p.Add(Op::MOV, ToTemp(9, "w"), Uniform(Constants, "y"));
        }
        Transform(p, Model, 10, 9, 3);
        p.Add(Op::MOV, ToTemp(10, "w"), Uniform(Constants, "y"));
        Transform(p, Projection, 11, 10, 4);
        p.Add(Op::MOV, Out(0), Temp(11));
        p.Add(Op::MUL, Out(2), Uniform(Color + 3), Temp(9));
        p.Add(Op::MOV, ToTemp(13), Temp(6));
        if (has_root) {
            p.Add(Op::DP3, ToTemp(14), Temp(9), Temp(9));
            p.Add(Op::ADD, ToTemp(14), Uniform(Constants, "y"), Temp(14));
            p.Add(Op::RSQ, ToTemp(14), Temp(14));
            p.Add(Op::MUL, ToTemp(13), Uniform(Constants, "w"), Temp(14));
        }
        if (is_other) {
            p.Add(Op::ADD, ToTemp(13), Temp(15), Temp(13));
        } else {
            p.Add(Op::ADD, ToTemp(13), Uniform(Color), Temp(13));
        }
        if (is_lit) {
            // It is a quaternion then. Those of a triangle can point to opposite sides.
            p.Add(Op::SLT, ToTemp(14), In(0, "x"), Temp(13, "x"));
            p.Add(Op::ADD, ToTemp(14), Temp(14), Temp(14));
            p.Add(Op::ADD, ToTemp(14), -Uniform(Constants, "y"), Temp(14));
            p.Add(Op::MUL, ToTemp(13), Temp(13), Temp(14));
        }
        p.Add(Op::MOV, Out(1), Temp(13));
    }

    Mesh MakeMesh(bool has_root, bool is_lit) {
        Mesh mesh;
        const bool has_bones = Chance(2);
        const RandomProgram::Kind kind{
            .arithmetic = static_cast<int>(Number(24)),
            .has_inexact = Chance(8),
            .has_flow = !Chance(3),
        };
        // The same random part for both
        const auto before = random;
        mesh.program = programs.Write(
            kind, [&](PicaProgram& p) { Finish(p, has_bones, has_root, is_lit, false); });
        random = before;
        mesh.other_program = programs.Write(
            kind, [&](PicaProgram& p) { Finish(p, has_bones, has_root, is_lit, true); });

        auto& uniforms = *mesh.uniforms;
        for (auto& uniform : uniforms.f) {
            uniform = Vector(Between(-2, 2), Between(-2, 2), Between(-2, 2), Between(-2, 2));
        }
        for (bool& uniform : uniforms.b) {
            uniform = Chance(2);
        }
        for (auto& uniform : uniforms.i) {
            uniform = {static_cast<u8>(Number(4)), static_cast<u8>(Number(8)),
                       static_cast<u8>(Number(4)), 0};
        }

        // Positions are numbers from -1 to 1 when they are multiplied by the scale.
        static constexpr std::array Formats = {Format::FLOAT, Format::SHORT, Format::BYTE};
        const Format position = Formats[Number(3)];
        const float scale = position == Format::FLOAT   ? 1.0f
                            : position == Format::SHORT ? 1.0f / 32768
                                                        : 1.0f / 128;
        mesh.attributes = {{
            {position, 3 + Number(2), false, 0},
            {static_cast<Format>(Number(4)), 1 + Number(4), Chance(3), Number(2)},
            {Format::UBYTE, 4, false, Number(2)},
            {static_cast<Format>(Number(4)), 1 + Number(4), Chance(3), Number(2)},
        }};
        mesh.registers = {0, 1, 2, 3};
        std::ranges::shuffle(mesh.registers, random);
        for (auto& fixed : mesh.fixed) {
            fixed = Vector(Between(-2, 2), Between(-2, 2), Between(-2, 2), Between(-2, 2));
        }

        const auto turned = [this, &uniforms](u32 first, float x, float y, float z) {
            const float a = Between(0.0f, 6.28f);
            const float b = Between(0.0f, 6.28f);
            uniforms.f[first] = Vector(std::cos(a), std::sin(a), 0.0f, x);
            uniforms.f[first + 1] =
                Vector(-std::sin(a) * std::cos(b), std::cos(a) * std::cos(b), std::sin(b), y);
            uniforms.f[first + 2] =
                Vector(std::sin(a) * std::sin(b), -std::cos(a) * std::sin(b), std::cos(b), z);
        };
        turned(Model, Between(-1, 1), Between(-2, 2), Between(3, 6));
        for (u32 bone = 0; bone < BoneCount; ++bone) {
            turned(Bones + bone * 3, Between(-0.3f, 0.3f), Between(-0.3f, 0.3f), 0.0f);
        }
        const float farthest = Between(8, 20);
        const float nearest = 0.5f;
        uniforms.f[Projection] = Vector(Between(1.5f, 2.5f), 0.0f, 0.01f, 0.0f);
        uniforms.f[Projection + 1] = Vector(0.0f, Between(0.9f, 1.5f), 0.02f, 0.0f);
        uniforms.f[Projection + 2] = Vector(0.0f, 0.0f, -farthest / (farthest - nearest),
                                            nearest * farthest / (farthest - nearest));
        uniforms.f[Projection + 3] = Vector(0.0f, 0.0f, 1.0f, 0.0f);
        const float moved = Chance(3) ? 0.0f : 0.2f;
        uniforms.f[Constants] = Vector(scale, 1.0f, -moved, moved);
        uniforms.f[Color] = Vector(Between(0.2f, 0.3f), Between(0.2f, 0.7f), 0.25f, 1.0f);
        uniforms.f[Color + 1] = Vector(Between(0.7f, 0.8f), Between(0.2f, 0.7f), 0.75f, 1.0f);
        uniforms.f[Color + 3] = Vector(Between(0.3f, 3.0f), Between(0.3f, 3.0f), 1.0f, 1.0f);
        uniforms.f[Color + 2] = Vector(1.0f, 1.0f, 1.0f / 255, 1.0f / 255);

        // Corners
        mesh.topology = static_cast<Topology>(Number(3));
        mesh.count = 3 * (1 + Number(Chance(2) ? 200 : 20));
        mesh.index_size = Number(3);
        mesh.vertex_offset = mesh.index_size == 0 ? Number(20) : 0;
        const u32 first = mesh.index_size == 0 ? mesh.vertex_offset : Number(20);
        const u32 vertex_count = mesh.index_size == 0 ? mesh.count : 3 + Number(200);
        for (u32 i = 0; i < mesh.count && mesh.index_size != 0; ++i) {
            mesh.indices.push_back(static_cast<u16>(first + Number(vertex_count)));
        }
        // Long triangles are most of a mesh otherwise.
        const bool is_smooth = Chance(2);
        std::array<float, 3> place{};
        for (u32 loader = 0; loader < 2; ++loader) {
            mesh.strides[loader] = Layout(mesh, loader, [](u32, u32, const Attribute&) {});
            mesh.vertices[loader].resize((first + vertex_count) * mesh.strides[loader]);
        }
        for (u32 vertex = 0; vertex < first + vertex_count; ++vertex) {
            for (float& part : place) {
                part = is_smooth ? std::clamp(part + Between(-0.25f, 0.25f), -1.0f, 1.0f)
                                 : Between(-1, 1);
            }
            for (u32 loader = 0; loader < 2; ++loader) {
                u8* const to = mesh.vertices[loader].data() + vertex * mesh.strides[loader];
                Layout(mesh, loader, [&](u32 offset, u32 reg, const Attribute& attribute) {
                    for (u32 part = 0; part < attribute.size; ++part) {
                        float value = Between(-1, 1);
                        if (reg == 0 && part < 3) {
                            value = place[part];
                        }
                        Write(to + offset, part, attribute.format, value);
                    }
                    if (reg == 2) {
                        const u8 weight = static_cast<u8>(Number(256));
                        const std::array<u8, 4> bones = {static_cast<u8>(Number(BoneCount) * 3),
                                                         static_cast<u8>(Number(BoneCount) * 3),
                                                         weight, static_cast<u8>(255 - weight)};
                        std::memcpy(to + offset, bones.data(), bones.size());
                    }
                });
            }
        }
        return mesh;
    }

    static void Write(u8* to, u32 part, Format format, float value) {
        const auto write = [&](auto number) {
            std::memcpy(to + part * sizeof(number), &number, sizeof(number));
        };
        switch (format) {
        case Format::BYTE:
            write(static_cast<s8>(value * 127));
            break;
        case Format::UBYTE:
            write(static_cast<u8>((value + 1) * 127));
            break;
        case Format::SHORT:
            write(static_cast<s16>(value * 32767));
            break;
        case Format::FLOAT:
            write(value);
            break;
        }
    }

public:
    static u32 SizeOf(Format format) {
        return Pica::PipelineRegs::GetFormatBytes(format);
    }

    /// Calls `use` with the place of each attribute of a loader. Returns the size of a vertex.
    template <typename Use>
    static u32 Layout(const Mesh& mesh, u32 loader, const Use& use) {
        u32 offset = 0;
        u32 largest = 1;
        for (u32 i = 0; i < 4; ++i) {
            const u32 reg = mesh.registers[i];
            const Attribute& attribute = mesh.attributes[reg];
            if (attribute.is_fixed || attribute.loader != loader) {
                continue;
            }
            const u32 size = SizeOf(attribute.format);
            largest = std::max(largest, size);
            offset = (offset + size - 1) / size * size;
            use(offset, reg, attribute);
            offset += attribute.size * size;
        }
        return (offset + largest - 1) / largest * largest;
    }

private:
    std::mt19937 random;
    RandomProgram programs;
};

/// As the console's own kind of numbers, with 7 bits for the exponent and 16 behind the point
u32 ToRaw(float value) {
    if (value == 0.0f) {
        return 0;
    }
    const u32 raw = std::bit_cast<u32>(value);
    return (raw >> 31) << 23 | (((raw >> 23) & 0xFF) - 127 + 63) << 16 | (raw & 0x7FFFFF) >> 7;
}

void Fill(VideoCore::GPU& gpu, PAddr address, u32 value) {
    Pica::MemoryFillConfig fill;
    std::memset(static_cast<void*>(&fill), 0, sizeof(fill));
    fill.address_start = address / 8;
    fill.address_end = (address + Width * Height * 4) / 8;
    fill.value_32bit = value;
    fill.fill_32bit.Assign(1);
    gpu.ReplayFill(fill);
}

void SetFormat(Pica::PipelineRegs& pipeline, u32 index, const Attribute& attribute) {
    auto& attributes = pipeline.vertex_attributes;
    const auto set = [&](auto& format, auto& size) {
        format.Assign(attribute.format);
        size.Assign(attribute.size - 1);
    };
    switch (index) {
    case 0:
        return set(attributes.format0, attributes.size0);
    case 1:
        return set(attributes.format1, attributes.size1);
    case 2:
        return set(attributes.format2, attributes.size2);
    default:
        return set(attributes.format3, attributes.size3);
    }
}

void SetMesh(Core::System& system, const Mesh& mesh, bool is_second) {
    auto& pica = system.GPU().PicaCore();
    auto& regs = pica.regs.internal;
    const PicaProgram& program = is_second ? mesh.other_program : mesh.program;
    pica.vs_setup.UpdateProgramCode(program.Code());
    pica.vs_setup.UpdateSwizzleData(program.Swizzles());
    pica.vs_setup.uniforms = *mesh.uniforms;
    pica.vs_setup.uniforms_dirty = true;

    auto& pipeline = regs.pipeline;
    std::memset(static_cast<void*>(&pipeline.vertex_attributes), 0,
                sizeof(pipeline.vertex_attributes));
    pipeline.vertex_attributes.base_address.Assign(VerticesAt / 16);
    pipeline.vertex_attributes.max_attribute_index.Assign(3);
    regs.vs.max_input_attribute_index.Assign(3);
    u32 map = 0;
    u32 fixed = 0;
    for (u32 i = 0; i < 4; ++i) {
        const u32 reg = mesh.registers[i];
        map |= reg << (i * 4);
        if (mesh.attributes[reg].is_fixed) {
            fixed |= 1U << i;
            pica.input_default_attributes[i] = mesh.fixed[i];
        } else {
            SetFormat(pipeline, i, mesh.attributes[reg]);
        }
    }
    regs.vs.input_attribute_to_register_map_low = map;
    pipeline.vertex_attributes.attribute_mask.Assign(fixed);

    u32 offset = 0;
    u8* const memory = system.Memory().GetPhysicalPointer(VerticesAt);
    for (u32 loader = 0; loader < 2; ++loader) {
        auto& to = pipeline.vertex_attributes.attribute_loaders[loader];
        u32 components = 0;
        for (u32 i = 0; i < 4; ++i) {
            const Attribute& attribute = mesh.attributes[mesh.registers[i]];
            if (attribute.is_fixed || attribute.loader != loader) {
                continue;
            }
            switch (components++) {
            case 0:
                to.comp0.Assign(i);
                break;
            case 1:
                to.comp1.Assign(i);
                break;
            case 2:
                to.comp2.Assign(i);
                break;
            default:
                to.comp3.Assign(i);
                break;
            }
        }
        if (components == 0) {
            continue;
        }
        to.data_offset.Assign(offset);
        to.component_count.Assign(components);
        to.byte_count.Assign(mesh.strides[loader]);
        std::memcpy(memory + offset, mesh.vertices[loader].data(), mesh.vertices[loader].size());
        offset += (static_cast<u32>(mesh.vertices[loader].size()) + 15) / 16 * 16;
    }
    REQUIRE(offset <= IndicesAt);

    pipeline.num_vertices = mesh.count;
    pipeline.vertex_offset = mesh.vertex_offset;
    pipeline.triangle_topology.Assign(mesh.topology);
    pipeline.index_array.offset.Assign(IndicesAt);
    pipeline.index_array.format.Assign(mesh.index_size == 2 ? pipeline.index_array.SHORT
                                                            : pipeline.index_array.BYTE);
    for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
        if (mesh.index_size == 2) {
            std::memcpy(memory + IndicesAt + i * 2, &mesh.indices[i], 2);
        } else {
            memory[IndicesAt + i] = static_cast<u8>(mesh.indices[i]);
        }
    }
}

/// Draws the scene and shows it on the upper screen.
void DrawScene(Bench& bench, const Scene& scene) {
    auto& system = bench.System();
    auto& gpu = system.GPU();
    auto& pica = gpu.PicaCore();
    auto& regs = pica.regs.internal;
    const auto keep = std::make_unique<Pica::PicaCore::Regs>(pica.regs);

    Fill(gpu, ColorAt, 0x202020FF);
    Fill(gpu, DepthAt, 0x00FFFFFF);

    std::memset(static_cast<void*>(&regs.framebuffer), 0, sizeof(regs.framebuffer));
    std::memset(static_cast<void*>(&regs.rasterizer), 0, sizeof(regs.rasterizer));
    std::memset(static_cast<void*>(&regs.texturing), 0, sizeof(regs.texturing));
    std::memset(static_cast<void*>(&regs.lighting), 0, sizeof(regs.lighting));
    auto& target = regs.framebuffer.framebuffer;
    target.color_buffer_address.Assign(ColorAt / 8);
    target.depth_buffer_address.Assign(DepthAt / 8);
    target.allow_color_write.Assign(0xF);
    target.allow_depth_stencil_write.Assign(3);
    target.depth_format.Assign(Pica::FramebufferRegs::DepthFormat::D24S8);
    target.width.Assign(Width);
    target.height.Assign(Height - 1);
    target.flip.Assign(scene.is_flipped ? 0 : 1);
    auto& merger = regs.framebuffer.output_merger;
    merger.alphablend_enable.Assign(1);
    merger.alpha_blending.factor_source_rgb.Assign(Pica::FramebufferRegs::BlendFactor::One);
    merger.alpha_blending.factor_source_a.Assign(Pica::FramebufferRegs::BlendFactor::One);
    merger.red_enable.Assign(1);
    merger.green_enable.Assign(1);
    merger.blue_enable.Assign(1);
    merger.alpha_enable.Assign(1);
    merger.depth_test_enable.Assign(1);

    auto& rasterizer = regs.rasterizer;
    rasterizer.viewport_size_x.Assign(ToRaw(Width / 2.0f));
    rasterizer.viewport_size_y.Assign(ToRaw(Height / 2.0f));
    rasterizer.viewport_depth_range.Assign(ToRaw(-1.0f));
    rasterizer.depthmap_enable.Assign(scene.has_w_buffer
                                          ? Pica::RasterizerRegs::DepthBuffering::WBuffering
                                          : Pica::RasterizerRegs::DepthBuffering::ZBuffering);
    if (scene.has_clip_plane) {
        rasterizer.clip_enable.Assign(1);
        for (u32 i = 0; i < 4; ++i) {
            rasterizer.clip_coef[i].Assign(ToRaw(std::array{0.4f, -0.3f, 0.1f, 0.6f}[i]));
        }
    }
    using Semantic = Pica::RasterizerRegs::VSOutputAttributes::Semantic;
    regs.vs.main_offset.Assign(0);
    regs.vs.output_mask.Assign(7);
    rasterizer.vs_output_total.Assign(3);
    const auto map = [&](u32 index, Semantic x, Semantic y, Semantic z, Semantic w) {
        auto& attribute = rasterizer.vs_output_attributes[index];
        attribute.map_x.Assign(x);
        attribute.map_y.Assign(y);
        attribute.map_z.Assign(z);
        attribute.map_w.Assign(w);
    };
    map(0, Semantic::POSITION_X, Semantic::POSITION_Y, Semantic::POSITION_Z, Semantic::POSITION_W);
    map(1, Semantic::COLOR_R, Semantic::COLOR_G, Semantic::COLOR_B, Semantic::COLOR_A);
    map(2, Semantic::TEXCOORD0_U, Semantic::TEXCOORD0_V, Semantic::INVALID, Semantic::INVALID);

    using Stage = Pica::TexturingRegs::TevStageConfig;
    Stage& stage = regs.texturing.tev_stage0;
    for (Stage* const next :
         {&regs.texturing.tev_stage1, &regs.texturing.tev_stage2, &regs.texturing.tev_stage3,
          &regs.texturing.tev_stage4, &regs.texturing.tev_stage5}) {
        next->color_source1.Assign(Stage::Source::Previous);
        next->alpha_source1.Assign(Stage::Source::Previous);
    }
    regs.lighting.disable.Assign(1);
    if (scene.is_lit) {
        map(1, Semantic::QUATERNION_X, Semantic::QUATERNION_Y, Semantic::QUATERNION_Z,
            Semantic::QUATERNION_W);
        auto& lighting = regs.lighting;
        lighting.disable.Assign(0);
        lighting.config1.raw = 0xFFFFFFFF;
        lighting.global_ambient.r.Assign(40);
        lighting.global_ambient.g.Assign(60);
        lighting.global_ambient.b.Assign(80);
        auto& light = lighting.light[0];
        light.config.directional.Assign(1);
        light.config.two_sided_diffuse.Assign(1);
        light.diffuse.r.Assign(200);
        light.diffuse.g.Assign(180);
        light.diffuse.b.Assign(160);
        // 0.5, 0.25 and 0.75 with 5 bits for the exponent
        light.x.Assign(0x3800);
        light.y.Assign(0x3400);
        light.z.Assign(0x3A00);
        stage.color_source1.Assign(Stage::Source::PrimaryFragmentColor);
    }
    if (scene.has_texture) {
        auto& texturing = regs.texturing;
        texturing.main_config.texture0_enable.Assign(1);
        texturing.texture0.width.Assign(TextureSize);
        texturing.texture0.height.Assign(TextureSize);
        texturing.texture0.wrap_s.Assign(Pica::TexturingRegs::TextureConfig::Repeat);
        texturing.texture0.wrap_t.Assign(Pica::TexturingRegs::TextureConfig::MirroredRepeat);
        texturing.texture0_format.Assign(Pica::TexturingRegs::TextureFormat::RGBA8);
        texturing.texture0.address.Assign(TextureAt / 8);
        u8* const texture = system.Memory().GetPhysicalPointer(TextureAt);
        for (u32 i = 0; i < TextureSize * TextureSize * 4; ++i) {
            texture[i] = static_cast<u8>(128 + i * 2654435761U % 128);
        }
        stage.color_op.Assign(Stage::Operation::Modulate);
        stage.color_source2.Assign(Stage::Source::Texture0);
    }
    regs.pipeline.use_gs.Assign(Pica::PipelineRegs::UseGS::No);

    for (const Draw& draw : scene.draws) {
        merger.depth_test_func.Assign(draw.depth);
        merger.depth_write_enable.Assign(draw.writes_depth);
        rasterizer.cull_mode.Assign(draw.cull);
        const Mesh& mesh = scene.meshes[draw.mesh];
        SetMesh(system, mesh, draw.is_second);
        pica.dirty_regs.SetAllDirty();
        pica.DrawRecorded(false, mesh.index_size != 0);
    }

    Pica::DisplayTransferConfig transfer;
    std::memset(static_cast<void*>(&transfer), 0, sizeof(transfer));
    transfer.input_address = ColorAt / 8;
    transfer.output_address = keep->framebuffer_config[0].address_left1 / 8;
    transfer.input_width.Assign(Width);
    transfer.input_height.Assign(Height);
    transfer.output_width.Assign(Width);
    transfer.output_height.Assign(Height);
    transfer.input_format.Assign(Pica::PixelFormat::RGBA8);
    transfer.output_format.Assign(Pica::PixelFormat::RGB8);
    gpu.ReplayTransfer(transfer);

    pica.regs = *keep;
    pica.dirty_regs.SetAllDirty();
}

Picture DrawAndShow(Bench& bench, const Scene& scene) {
    if (Settings::values.resolution_factor.GetValue() != scene.resolution) {
        bench.ShowDrawing(scene.resolution);
    }
    DrawScene(bench, scene);
    return bench.Capture(WholeScreen(false, 400 * scene.resolution, 240 * scene.resolution));
}

/// Turns "Fewer freezes" on as long as it is there.
class Switch {
public:
    explicit Switch(bool is_on = true, bool is_careless = false) {
        Settings::values.processor_first = is_on;
        Vulkan::processor_first_test = {.is_careless = is_careless};
    }
    ~Switch() {
        Settings::values.processor_first = false;
        Settings::values.disable_spirv_optimizer = true;
        Vulkan::Instance::without_geometry_shaders = false;
        Vulkan::processor_first_test = {};
    }
};

u32 DrawsOnProcessor() {
    return Core::PerfStats::processor_draws;
}

int RoundsFrom(const char* name, int usual) {
    const char* const text = std::getenv(name);
    return text ? std::atoi(text) : usual;
}

struct Outcome {
    int different = 0;
    int wrong_cards = 0; ///< Pictures that only the card with optimized shaders has like that
    u32 draws = 0;
    u32 on_processor = 0;
    std::string first;
};

/// Mesa's software driver draws a few shaders wrong when they were optimized before, also while
/// "Fewer freezes" is off, as in rounds 4466, 5870 and 6381. It even crashes in round 5213. Without
/// the optimizer, the card has the picture of the processor.
bool IsCardWrong(std::unique_ptr<Bench>& bench, const Scene& scene, const Picture& card,
                 const Picture& processor) {
    if (Settings::values.disable_spirv_optimizer) {
        return false;
    }
    bench.reset();
    Settings::values.disable_spirv_optimizer = true;
    bench = MakeBench(Api::Vulkan);
    Vulkan::processor_first_test.choice = [] { return false; };
    const Picture plain = DrawAndShow(*bench, scene);
    Vulkan::processor_first_test.choice = {};
    bench.reset();
    Settings::values.disable_spirv_optimizer = false;
    return !(plain == card) && plain == processor;
}

/// Draws each scene in all three ways and compares them.
Outcome Compare(int first, int last) {
    Outcome result;
    std::unique_ptr<Bench> bench;
    const char* const folder = std::getenv("FUSION3DS_PICTURES");
    for (int round = first; round < last; ++round) {
        // All pipelines of a renderer stay in memory.
        if (!bench || (round - first) % 30 == 0) {
            bench.reset();
            bench = MakeBench(Api::Vulkan);
        }
        const Scene scene = SceneMaker{static_cast<u32>(round)}.Make();
        auto& choice = Vulkan::processor_first_test.choice;
        choice = [] { return false; };
        const Picture card = DrawAndShow(*bench, scene);
        const u32 before = DrawsOnProcessor();
        choice = [] { return true; };
        const Picture processor = DrawAndShow(*bench, scene);
        const u32 possible = DrawsOnProcessor() - before;
        std::mt19937 random{static_cast<u32>(round)};
        choice = [&random] { return random() % 2 == 0; };
        const Picture mixed = DrawAndShow(*bench, scene);
        choice = {};

        result.draws += static_cast<u32>(scene.draws.size());
        result.on_processor += possible;
        const auto is_equal = [&](const Picture& picture) {
            return scene.allowed == 0 ? picture == card
                                      : Compare(picture, card).largest <= scene.allowed;
        };
        if (!is_equal(processor) || !is_equal(mixed)) {
            if (IsCardWrong(bench, scene, card, processor)) {
                ++result.wrong_cards;
            } else if (result.different++ == 0) {
                result.first =
                    fmt::format("Round {} at {}x with {} draws, {} of them on the processor. "
                                "Processor: {}. Mixed: {}",
                                round, scene.resolution, scene.draws.size(), possible,
                                Compare(processor, card).Text(), Compare(mixed, card).Text());
            }
        }
        if (folder && std::getenv("FUSION3DS_ROUND")) {
            card.Save(fmt::format("{}/{}-card.png", folder, round));
            processor.Save(fmt::format("{}/{}-processor.png", folder, round));
            mixed.Save(fmt::format("{}/{}-mixed.png", folder, round));
        }
    }
    return result;
}

} // Anonymous namespace

TEST_CASE("The card and the processor draw the same picture", "[.vulkan][processor_first]") {
    const int part = GENERATE(0, 1, 2);
    const Switch on;
    // The processor also makes lit draws then.
    Vulkan::Instance::without_geometry_shaders = part == 1;
    Settings::values.disable_spirv_optimizer = part != 2;
    INFO((part == 0   ? "As usual"
          : part == 1 ? "Without geometry shaders, as on Android"
                      : "With the optimizer for SPIR-V"));
    int rounds = RoundsFrom("FUSION3DS_ROUNDS", 60) / 3;
    int first = RoundsFrom("FUSION3DS_FIRST_ROUND", 0) + rounds * part;
    int last = first + rounds;
    if (std::getenv("FUSION3DS_ROUND")) {
        rounds = 1;
        first = RoundsFrom("FUSION3DS_ROUND", 0);
        last = first + 1;
    }
    const auto start = std::chrono::steady_clock::now();
    const Outcome result = Compare(first, last);
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start);
    WARN(fmt::format("Rounds {} to {}: {} of {} draws can be made by the processor, {} s{}", first,
                     last - 1, result.on_processor, result.draws, seconds.count(),
                     result.wrong_cards == 0
                         ? ""
                         : fmt::format(". The driver drew {} wrong with optimized shaders",
                                       result.wrong_cards)));
    INFO(result.first);
    CHECK(result.different == 0);
    // Some have a position that is not exact, and some are lit.
    if (rounds >= 20) {
        CHECK(result.on_processor > result.draws / 2);
    }
}

/// A driver that needs a long time for each pipeline, except for those that draw what the processor
/// has made.
class SlowDriver {
public:
    /// `time_for_shadows` is for the pipelines that only draw into the shadow map. With
    /// `knows_shaders`, one is there at once if only its other states are new.
    explicit SlowDriver(std::chrono::milliseconds time_,
                        std::chrono::milliseconds time_for_shadows_, bool knows_shaders_) {
        auto& functions = VULKAN_HPP_DEFAULT_DISPATCHER;
        create = std::exchange(functions.vkCreateGraphicsPipelines, &OnCreate);
        time = time_;
        time_for_shadows = time_for_shadows_;
        knows_shaders = knows_shaders_;
        known.clear();
        waits = 0;
    }
    explicit SlowDriver(std::chrono::milliseconds time_) : SlowDriver{time_, time_, false} {}
    ~SlowDriver() {
        VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateGraphicsPipelines = create;
    }

    static inline std::atomic<u32> waits;

private:
    static VKAPI_ATTR VkResult VKAPI_CALL OnCreate(VkDevice device, VkPipelineCache cache,
                                                   u32 count,
                                                   const VkGraphicsPipelineCreateInfo* info,
                                                   const VkAllocationCallbacks* allocator,
                                                   VkPipeline* pipelines) {
        // The vertices that the processor makes have 22 numbers.
        const auto& vertices = *info->pVertexInputState;
        const bool is_small = vertices.vertexBindingDescriptionCount == 1 &&
                              vertices.pVertexBindingDescriptions[0].stride == 22 * sizeof(float);
        if (!is_small) {
            if (info->flags & VK_PIPELINE_CREATE_FAIL_ON_PIPELINE_COMPILE_REQUIRED_BIT) {
                pipelines[0] = {};
                return VK_PIPELINE_COMPILE_REQUIRED;
            }
            ++waits;
            if (!knows_shaders || IsNew(*info)) {
                std::this_thread::sleep_for(info->stageCount == 1 ? time_for_shadows : time);
            }
        }
        return create(device, cache, count, info, allocator, pipelines);
    }

    static bool IsNew(const VkGraphicsPipelineCreateInfo& info) {
        std::vector<VkShaderModule> shaders;
        for (u32 i = 0; i < info.stageCount; ++i) {
            shaders.push_back(info.pStages[i].module);
        }
        std::scoped_lock lock{mutex};
        return known.insert(std::move(shaders)).second;
    }

    static inline PFN_vkCreateGraphicsPipelines create{};
    static inline std::chrono::milliseconds time;
    static inline std::chrono::milliseconds time_for_shadows;
    static inline bool knows_shaders;
    static inline std::mutex mutex;
    static inline std::set<std::vector<VkShaderModule>> known;
};

TEST_CASE("The processor draws while a slow driver builds", "[.vulkan][processor_first]") {
    using std::chrono::steady_clock;
    // One that the processor can draw all of
    const auto make_scene = [] {
        for (u32 seed = 0;; ++seed) {
            Scene scene = SceneMaker{seed}.Make();
            const bool is_exact = std::ranges::all_of(scene.meshes, [](const Mesh& mesh) {
                u16 switches = 0;
                for (std::size_t i = 0; i < mesh.uniforms->b.size(); ++i) {
                    switches |= static_cast<u16>(mesh.uniforms->b[i] ? 1 << i : 0);
                }
                const auto exact =
                    Fusion::ExactOutputs(mesh.program.Code(), mesh.program.Swizzles(), 0, switches);
                return exact && (*exact & 0xF) == 0xF;
            });
            if (is_exact && !scene.is_lit && scene.allowed == 0) {
                scene.resolution = 1;
                return scene;
            }
        }
    };
    const Scene scene = make_scene();
    constexpr std::chrono::milliseconds Time{400};
    const auto measure = [&scene](Bench& bench, Picture& picture) {
        const auto start = steady_clock::now();
        picture = DrawAndShow(bench, scene);
        const std::chrono::duration<double, std::milli> time = steady_clock::now() - start;
        return time.count();
    };
    std::array<Picture, 2> without;
    std::array<Picture, 4> with;
    double time_without = 0.0;
    double time_with = 0.0;
    u32 waits_without = 0;
    {
        const Switch off{false};
        const auto bench = MakeBench(Api::Vulkan);
        const SlowDriver driver{Time};
        const u32 before = DrawsOnProcessor();
        time_without = measure(*bench, without[0]);
        waits_without = SlowDriver::waits;
        measure(*bench, without[1]);
        CHECK(DrawsOnProcessor() == before);
    }
    const Switch on;
    const auto bench = MakeBench(Api::Vulkan);
    const SlowDriver driver{Time};
    const u32 before = DrawsOnProcessor();
    time_with = measure(*bench, with[0]);
    const u32 first = DrawsOnProcessor();
    CHECK(first != before);
    measure(*bench, with[1]);
    std::this_thread::sleep_for(Time * (waits_without + 2));
    measure(*bench, with[2]);
    const u32 last = DrawsOnProcessor();
    measure(*bench, with[3]);
    // The card has taken over.
    CHECK(DrawsOnProcessor() == last);
    WARN(fmt::format("The driver takes {} ms for each pipeline, and the scene needs {}. Without: "
                     "{:.0f} ms. With: {:.0f} ms, {} of {} draws on the processor",
                     Time.count(), waits_without, time_without, time_with, first - before,
                     scene.draws.size()));
    CHECK(time_with < time_without / 4);
    for (const Picture& picture : with) {
        CHECK(picture == with[3]);
    }
    CHECK(without[1] == without[0]);
}

// A thing that is new must not make others new that the driver has long built.
TEST_CASE("What the processor draws leaves the other pipelines alone",
          "[.vulkan][processor_first]") {
    const Switch on;
    auto& choice = Vulkan::processor_first_test.choice;
    for (const u32 round : {0, 4, 10}) {
        Scene scene = SceneMaker{round}.Make();
        scene.resolution = 1;
        const auto bench = MakeBench(Api::Vulkan);
        const SlowDriver driver{std::chrono::milliseconds{0}};
        choice = [] { return false; };
        DrawAndShow(*bench, scene);
        DrawAndShow(*bench, scene);
        const u32 built = SlowDriver::waits;
        CHECK(built != 0);
        const u32 before = DrawsOnProcessor();
        choice = [] { return true; };
        DrawAndShow(*bench, scene);
        CHECK(DrawsOnProcessor() != before);
        // More would be built in the background.
        std::this_thread::sleep_for(std::chrono::milliseconds{300});
        INFO("Round " << round << ": the card has " << built);
        CHECK(SlowDriver::waits == built);
    }
}

// The card takes what is missing of the last vertex from what comes next in its own buffer, which
// is not what comes next in the memory of the console.
TEST_CASE("The card draws vertices that reach into the next one", "[.vulkan][processor_first]") {
    const Switch on;
    auto& choice = Vulkan::processor_first_test.choice;
    const auto bench = MakeBench(Api::Vulkan);
    for (u32 round = 0; round < 20; ++round) {
        Scene scene = SceneMaker{round}.Make();
        scene.resolution = 1;
        for (Mesh& mesh : scene.meshes) {
            u32& stride = mesh.strides[mesh.attributes[0].loader];
            stride -= std::min(stride - 1, 4U);
        }
        choice = [] { return false; };
        const Picture card = DrawAndShow(*bench, scene);
        const u32 before = DrawsOnProcessor();
        choice = [] { return true; };
        const Picture processor = DrawAndShow(*bench, scene);
        INFO("Round " << round << ": " << Compare(processor, card).Text());
        CHECK(DrawsOnProcessor() == before);
        CHECK(processor == card);
    }
}

TEST_CASE("Shaders that are not exact are found out", "[.vulkan][processor_first]") {
    const Switch careless{true, true};
    const Outcome result = Compare(0, 20);
    WARN(result.different << " of 20 pictures differ. " << result.first);
    CHECK(result.different != 0);
}

namespace {

/// Plays Lantern Isle and gives back the upper screen at each of these refreshes.
std::vector<Picture> PlayIsle(const std::function<bool()>& choice, bool is_enhanced, u64 first,
                              u64 last, bool is_slow = false) {
    const char* const own = std::getenv("FUSION3DS_SCENE");
    const PlayedProgram isle{own ? own : FUSION3DS_TEST_SCENE, ""};
    if (!FileUtil::Exists(isle.path)) {
        SKIP("the test scene is not there: " << isle.path);
    }
    const Switch on;
    // Everything there is lit.
    Vulkan::Instance::without_geometry_shaders = true;
    Vulkan::processor_first_test.choice = choice;
    const auto bench = MakeBench(Api::Vulkan, false, &isle);
    // Smooth Models gets as much time as it needs, so that each run draws the same.
    Fusion::Rounder::most_time = 1e9f;
    Fusion::Presets::Apply(is_enhanced ? Fusion::Presets::Enhanced(2, 1)
                                       : Fusion::Presets::Original());
    bench->ApplySettings();
    std::optional<SlowDriver> driver;
    if (is_slow) {
        driver.emplace(std::chrono::milliseconds{150});
    }
    std::vector<Picture> pictures;
    bench->PlayTo(first - 1);
    while (bench->Refreshes() < last) {
        pictures.push_back(bench->Capture(WholeScreen(false, 800, 480)));
    }
    if (is_slow) {
        WARN("The driver made " << SlowDriver::waits << " pipelines, 150 ms each");
    }
    return pictures;
}

void CheckSame(const std::vector<Picture>& pictures, const std::vector<Picture>& card) {
    REQUIRE(pictures.size() == card.size());
    for (std::size_t i = 0; i < card.size(); ++i) {
        // Both have the same positions, but an RTX 4070 Ti rounded the color of one pixel in a few
        // of these pictures to the next step.
        const Difference difference = Compare(pictures[i], card[i]);
        INFO("Picture " << i << ": " << difference.Text());
        CHECK(difference.largest <= 1);
    }
}

} // Anonymous namespace

TEST_CASE("Lantern Isle is the same with the processor", "[.driver][processor_first]") {
    const bool is_enhanced = GENERATE(false, true);
    INFO("Enhanced: " << is_enhanced);
    const auto card = PlayIsle([] { return false; }, is_enhanced, 60, 119);
    const u32 before = DrawsOnProcessor();
    const auto processor = PlayIsle([] { return true; }, is_enhanced, 60, 119);
    const u32 draws = DrawsOnProcessor() - before;
    std::mt19937 random{1};
    const auto mixed = PlayIsle([&random] { return random() % 2 == 0; }, is_enhanced, 60, 119);
    WARN(draws << " draws on the processor");
    CHECK(draws != 0);
    CheckSame(processor, card);
    CheckSame(mixed, card);
}

// Shadows too: a thing that the processor draws has the one that it has later.
TEST_CASE("Nobody sees in Lantern Isle when the card takes over", "[.driver][processor_first]") {
    const auto card = PlayIsle([] { return false; }, true, 1, 60);
    const u32 before = DrawsOnProcessor();
    const auto slow = PlayIsle({}, true, 1, 60, true);
    const u32 draws = DrawsOnProcessor() - before;
    WARN(draws << " draws on the processor");
    CHECK(draws != 0);
    CheckSame(slow, card);
}

// Not even when all but the shadow is ready, and not on the way for NVIDIA's driver either.
TEST_CASE("Nobody waits for the pipeline of a shadow", "[.driver][processor_first]") {
    const bool is_like_nvidia = GENERATE(false, true);
    INFO("Like NVIDIA's driver: " << is_like_nvidia);
    const char* const own = std::getenv("FUSION3DS_SCENE");
    const PlayedProgram isle{own ? own : FUSION3DS_TEST_SCENE, ""};
    if (!FileUtil::Exists(isle.path)) {
        SKIP("the test scene is not there: " << isle.path);
    }
    const Switch on;
    Vulkan::Instance::without_geometry_shaders = true;
    Vulkan::processor_first_test.is_like_nvidia = is_like_nvidia;
    const auto bench = MakeBench(Api::Vulkan, false, &isle);
    Fusion::Presets::Apply(Fusion::Presets::Enhanced(2, 1));
    // It makes vertices of its own, and there is nothing left to choose.
    Settings::values.smooth_models = false;
    const auto shadows = Settings::values.sun_shadows.GetValue();
    Settings::values.sun_shadows = Settings::SunShadows::Off;
    bench->ApplySettings();
    const SlowDriver driver{std::chrono::milliseconds{0}, std::chrono::milliseconds{4000}, true};
    // The scene begins after refresh 30.
    bench->PlayTo(45);
    std::this_thread::sleep_for(std::chrono::milliseconds{500});
    bench->PlayTo(47);
    const u64 before = Core::PerfStats::pipeline_wait_us;
    const u32 draws = DrawsOnProcessor();
    Settings::values.sun_shadows = shadows;
    bench->ApplySettings();
    bench->PlayTo(51);
    const u64 waited = (Core::PerfStats::pipeline_wait_us - before) / 1000;
    INFO("Waited " << waited << " ms");
    CHECK(DrawsOnProcessor() != draws);
    CHECK(waited < 1000);
}

// Otherwise the lists on the disk would bring back the shaders that are not exact.
TEST_CASE("The shaders on the disk are made anew after the switch", "[.vulkan][processor_first]") {
    const auto folder = std::filesystem::temp_directory_path() / "fusion3ds_switched_shaders";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const auto draw = [&folder](bool is_on, const std::function<bool()>& choice) {
        const Switch processor_first{is_on};
        Vulkan::processor_first_test.choice = choice;
        auto bench = MakeBench(Api::Vulkan);
        const std::string old_folder = FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir);
        FileUtil::UpdateUserPath(FileUtil::UserPath::ShaderDir, folder.string() + '/');
        Settings::values.use_disk_shader_cache = true;
        bench->System().GPU().Renderer().Rasterizer()->SwitchDiskResources(0x0004000000FF0100);
        std::vector<Picture> pictures;
        // The first of these are not the same with the shaders that are not exact.
        for (u32 round = 0; round < 6; ++round) {
            pictures.push_back(DrawAndShow(*bench, SceneMaker{round}.Make()));
        }
        // Something is still written while the renderer closes.
        bench.reset();
        FileUtil::UpdateUserPath(FileUtil::UserPath::ShaderDir, old_folder);
        return pictures;
    };
    const auto off = draw(false, {});
    CHECK(std::filesystem::exists(folder / "vulkan" / "transferable"));
    const auto card = draw(true, [] { return false; });
    const auto processor = draw(true, [] { return true; });
    CheckSame(processor, card);
    CheckSame(draw(false, {}), off);
    std::filesystem::remove_all(folder);
}

#endif
