// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <utility>
#include <fmt/format.h>
#include <fmt/ranges.h>

#include "common/alignment.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "fusion/gfx/pica_program.h"
#include "video_core/pica/regs_internal.h"
#include "video_core/pica/shader_setup.h"
#include "video_core/pica/shader_unit.h"
#include "video_core/renderer_vulkan/vk_exact_check.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/shader/generator/glsl_shader_gen.h"
#include "video_core/shader/generator/shader_gen.h"
#include "video_core/shader/generator/shader_uniforms.h"
#include "video_core/shader/shader.h"

#include <vk_mem_alloc.h>

namespace Vulkan {

namespace {

using namespace Fusion::PicaRegisters;
using Fusion::PicaProgram;
using Op = PicaProgram::Op;
using Format = Pica::PipelineRegs::VertexAttributeFormat;
using Pica::f24;
using Pica::Shader::Generator::VSPicaUniformData;
using Pica::Shader::Generator::VSUniformData;
using Position = std::array<float, 4>;

/// Width and height of the pictures. Each pixel of the first one has a position in it.
constexpr u32 Size = 128;
constexpr u32 PositionsPerGroup = 256;
constexpr u32 VerticesPerMesh = 3 * 400;

/// A vertex with the kinds of numbers that games have, for the input registers 0 to 5
struct Vertex {
    std::array<Position, 3> numbers;
    std::array<s16, 4> position;
    std::array<s8, 4> normal;
    std::array<u8, 4> bones;
};
static_assert(sizeof(Vertex) == 64);

struct Attribute {
    Format type;
    u32 size;
    u32 offset;
};
constexpr std::array<Attribute, 6> Attributes = {{
    {Format::FLOAT, 4, 0},
    {Format::FLOAT, 4, 16},
    {Format::FLOAT, 4, 32},
    {Format::SHORT, 3, offsetof(Vertex, position)},
    {Format::BYTE, 3, offsetof(Vertex, normal)},
    {Format::UBYTE, 4, offsetof(Vertex, bones)},
}};

/// The uniforms that the meshes use. They stand for the matrices of a game.
constexpr u32 Projection = 0;
constexpr u32 Model = 4;
constexpr u32 Constants = 7;
constexpr u32 Bones = 16;
constexpr u32 BoneCount = 24;

enum class Numbers {
    Usual,     ///< Of all sizes that a game may have
    Borders,   ///< Close to where the shader rounds the depth
    Undefined, ///< Also infinite ones, and ones that are none
    Divisors,  ///< Not zero, and much larger and smaller ones too
    Tiny,      ///< Closer to zero than a normal float
};

struct GroupInfo {
    std::string_view name;
    void (*write)(PicaProgram& p);
    Numbers numbers = Numbers::Usual;
    bool is_needed = true;
};

/// The four parts of a register, each with another first operand
void WriteSums(PicaProgram& p, Op op) {
    p.Add(op, ToTemp(0, "x"), In(0), In(1));
    p.Add(op, ToTemp(0, "y"), In(1, "wzyx"), In(2));
    p.Add(op, ToTemp(0, "z"), Uniform(40), In(2));
    p.Add(op, ToTemp(0, "w"), Uniform(41), In(0));
    p.Add(Op::MOV, Out(0), Temp(0));
    p.Flow(Op::END);
}

void WriteTransform(PicaProgram& p, u32 matrix, u32 to, u32 from, u32 rows, u32 address = 0) {
    static constexpr std::array Masks = {"x", "y", "z", "w"};
    for (u32 row = 0; row < rows; ++row) {
        p.Add(Op::DP4, ToTemp(to, Masks[row]), Uniform(matrix + row), Temp(from),
              static_cast<PicaProgram::Address>(address));
    }
}

/// A model with a scale, its place in the world and the camera, as in most games
void WriteMatrices(PicaProgram& p) {
    p.Add(Op::MUL, ToTemp(0, "xyz"), Uniform(Constants, "x"), In(3));
    p.Add(Op::MOV, ToTemp(0, "w"), Uniform(Constants, "y"));
    WriteTransform(p, Model, 1, 0, 3);
    p.Add(Op::MOV, ToTemp(1, "w"), Uniform(Constants, "y"));
    WriteTransform(p, Projection, 2, 1, 4);
    p.Add(Op::MOV, Out(0), Temp(2));
    p.Flow(Op::END);
}

/// Each corner follows two bones, and each has a weight
void WriteSkinning(PicaProgram& p) {
    p.Mad(ToTemp(0), In(3), Uniform(Constants, "xxxx"), Temp(7));
    p.Add(Op::MOV, ToTemp(0, "w"), Uniform(Constants, "y"));
    p.Add(Op::MUL, ToTemp(4), Uniform(Constants, "z"), In(5));
    p.Add(Op::MOVA, {0, "xy"}, In(5));
    WriteTransform(p, Bones, 1, 0, 3, PicaProgram::A0x);
    WriteTransform(p, Bones, 2, 0, 3, PicaProgram::A0y);
    p.Add(Op::MUL, ToTemp(3), Temp(1), Temp(4, "z"));
    p.Mad(ToTemp(3), Temp(2), Temp(4, "wwww"), Temp(3));
    p.Add(Op::MOV, ToTemp(3, "w"), Uniform(Constants, "y"));
    WriteTransform(p, Projection, 5, 3, 4);
    p.Add(Op::MOV, Out(0), Temp(5));
    p.Flow(Op::END);
}

constexpr auto Groups = std::to_array<GroupInfo>({
    {"Multiply",
     [](PicaProgram& p) {
         p.Add(Op::MUL, Out(0), In(0), In(1));
         p.Flow(Op::END);
     }},
    {"Add",
     [](PicaProgram& p) {
         p.Add(Op::ADD, Out(0), In(0), -In(1));
         p.Flow(Op::END);
     }},
    {"Multiply, then add",
     [](PicaProgram& p) {
         p.Mad(Out(0), In(0), In(1), In(2));
         p.Flow(Op::END);
     }},
    {"Multiply, then add in the next step",
     [](PicaProgram& p) {
         p.Add(Op::MUL, ToTemp(0), In(0), In(1));
         p.Add(Op::ADD, Out(0), Temp(0), In(2));
         p.Flow(Op::END);
     }},
    {"Sum of 3 products", [](PicaProgram& p) { WriteSums(p, Op::DP3); }},
    {"Sum of 4 products", [](PicaProgram& p) { WriteSums(p, Op::DP4); }},
    {"Sum of 3 products and a number", [](PicaProgram& p) { WriteSums(p, Op::DPH); }},
    {"Compare and round",
     [](PicaProgram& p) {
         p.Add(Op::MIN, ToTemp(0), In(0), In(1));
         p.Add(Op::MAX, ToTemp(1), Temp(0), In(2));
         p.Add(Op::SGE, ToTemp(2), In(1), Temp(1));
         p.Add(Op::SLT, ToTemp(3), In(2), In(0));
         p.Add(Op::FLR, ToTemp(4), Temp(1));
         p.Mad(ToTemp(5), Temp(2), Temp(4), Temp(1));
         p.Mad(Out(0), Temp(3), Temp(0), Temp(5));
         p.Flow(Op::END);
     }},
    {"Kinds of attributes",
     [](PicaProgram& p) {
         p.Mad(ToTemp(0), In(3), In(0), In(4));
         p.Mad(Out(0), In(5), In(1), Temp(0));
         p.Flow(Op::END);
     }},
    {"Matrices", WriteMatrices},
    {"Bones", WriteSkinning},
    {"Loop over uniforms",
     [](PicaProgram& p) {
         p.Add(Op::MOV, ToTemp(0), In(0));
         p.Flow(Op::LOOP, 3, 0, 0);
         p.Add(Op::MUL, ToTemp(1), Uniform(Bones), Temp(0, "yzwx"), PicaProgram::Loop);
         p.Mad(ToTemp(0), Temp(1), In(1), Temp(0));
         p.Add(Op::MOV, Out(0), Temp(0));
         p.Flow(Op::END);
     }},
    {"Rounded depth",
     [](PicaProgram& p) {
         p.Add(Op::MOV, Out(0), In(0));
         p.Flow(Op::END);
     },
     Numbers::Borders},
    {"Infinite and undefined",
     [](PicaProgram& p) {
         p.Add(Op::MUL, ToTemp(0), In(0), In(1));
         p.Add(Op::MAX, ToTemp(1), In(2), In(1));
         p.Add(Op::MIN, ToTemp(1), Temp(1), In(0));
         p.Mad(ToTemp(0), Temp(0), In(2), Temp(1));
         p.Add(Op::MOV, Out(0), Temp(0));
         p.Flow(Op::END);
     },
     Numbers::Undefined},
    {"Reciprocal and root",
     [](PicaProgram& p) {
         p.Add(Op::MAX, ToTemp(1), In(1), -In(1));
         p.Add(Op::RCP, ToTemp(0, "x"), In(0));
         p.Add(Op::RCP, ToTemp(0, "y"), In(2, "w"));
         p.Add(Op::RSQ, ToTemp(0, "z"), Temp(1));
         p.Add(Op::RSQ, ToTemp(0, "w"), Temp(1, "y"));
         p.Add(Op::MOV, Out(0), Temp(0));
         p.Flow(Op::END);
     },
     Numbers::Divisors},
    {"Turned to the camera",
     [](PicaProgram& p) {
         p.Add(Op::DP3, ToTemp(0), In(0), In(0));
         p.Add(Op::RSQ, ToTemp(1, "x"), Temp(0));
         p.Add(Op::RCP, ToTemp(1, "yzw"), In(1, "w"));
         p.Add(Op::MUL, ToTemp(2), Temp(1, "x"), In(0));
         p.Mad(Out(0), Temp(2), Temp(1, "yyyy"), In(2));
         p.Flow(Op::END);
     }},
    {"Reciprocal of nothing",
     [](PicaProgram& p) {
         // The driver knows that the register was never written.
         p.Add(Op::RSQ, ToTemp(0, "x"), Temp(5));
         p.Add(Op::RCP, ToTemp(0, "y"), Temp(5));
         p.Add(Op::RCP, ToTemp(0, "zw"), -Temp(5));
         p.Add(Op::ADD, ToTemp(1), Temp(0), In(0));
         p.Add(Op::MIN, ToTemp(1), Temp(1), In(1));
         p.Add(Op::MAX, Out(0), Temp(1), In(2));
         p.Flow(Op::END);
     }},
    {"Jump",
     [](PicaProgram& p) {
         // The smallest program that Intel's driver for Windows gets wrong with an endless loop
         using Compare = nihstro::Instruction::Common::CompareOpType;
         constexpr u32 IfNotY = 3;
         constexpr u32 IfX = 10;
         p.Add(Op::MOV, ToTemp(0, "zw"), In(0, "zzxy"));
         p.Flow(Op::IFC, 3, 0, IfX);
         p.Add(Op::DPH, ToTemp(0), -Temp(0, "xxyy"), Temp(1));
         p.Compare(Compare::GreaterThan, Compare::NotEqual, Uniform(12, "yzwx"), In(1, "wzyx"));
         p.Flow(Op::JMPC, 6, 0, IfNotY);
         p.Add(Op::ADD, ToTemp(2), In(1), In(2));
         p.Add(Op::ADD, Out(0), Temp(0), Temp(2));
         p.Flow(Op::END);
     }},
    {"Jumps and a call",
     [](PicaProgram& p) {
         // About half of the vertices go each way
         using Compare = nihstro::Instruction::Common::CompareOpType;
         constexpr u32 IfNotY = 3;
         constexpr u32 IfX = 10;
         p.Add(Op::MOV, ToTemp(0), In(0));
         p.Compare(Compare::LessThan, Compare::GreaterEqual, In(0), In(2));
         p.Flow(Op::JMPC, 4, 0, IfX);
         p.Add(Op::ADD, ToTemp(0), Temp(0, "yzwx"), In(1));
         p.Compare(Compare::LessEqual, Compare::GreaterThan, In(1), In(2));
         p.Flow(Op::JMPC, 7, 0, IfNotY);
         p.Add(Op::MUL, ToTemp(0), Temp(0), In(1, "wzyx"));
         p.Flow(Op::CALLC, 10, 1, IfX);
         p.Add(Op::ADD, Out(0), Temp(0), In(2));
         p.Flow(Op::END);
         p.Add(Op::ADD, ToTemp(0), Temp(0, "wxyz"), -In(0));
     }},
    {"Reciprocal of zero",
     [](PicaProgram& p) {
         p.Add(Op::RCP, ToTemp(0, "x"), In(0));
         p.Add(Op::RCP, ToTemp(0, "y"), In(1));
         p.Add(Op::RSQ, ToTemp(0, "z"), In(2));
         p.Add(Op::RSQ, ToTemp(0, "w"), In(0, "y"));
         p.Add(Op::MOV, Out(0), Temp(0));
         p.Flow(Op::END);
     },
     Numbers::Undefined, false},
    {"Compare undefined",
     [](PicaProgram& p) {
         using Compare = nihstro::Instruction::Common::CompareOpType;
         constexpr u32 IfNotX = 2;
         constexpr u32 IfNotY = 3;
         p.Add(Op::SLT, ToTemp(0), In(0), In(1));
         p.Add(Op::SGE, ToTemp(1), In(1), In(2));
         p.Compare(Compare::LessThan, Compare::GreaterEqual, In(0), In(2));
         p.Flow(Op::IFC, 5, 0, IfNotX);
         p.Add(Op::ADD, ToTemp(0), Uniform(Constants, "yyyy"), Temp(0));
         p.Flow(Op::IFC, 7, 0, IfNotY);
         p.Add(Op::ADD, ToTemp(1), Uniform(Constants, "yyyy"), Temp(1));
         p.Mad(Out(0), Temp(0), Temp(1), Temp(0));
         p.Flow(Op::END);
     },
     Numbers::Undefined, false},
    {"Tiny",
     [](PicaProgram& p) {
         p.Mad(Out(0), In(0), In(1), In(2));
         p.Flow(Op::END);
     },
     Numbers::Tiny, false},
});
constexpr u32 PositionCount = static_cast<u32>(Groups.size()) * PositionsPerGroup;
// The upper half of the picture is for the card, and the lower one for the processor.
static_assert(PositionCount <= Size * Size / 2);

struct MeshInfo {
    std::string_view name;
    void (*write)(PicaProgram& p);
};
constexpr auto Meshes = std::to_array<MeshInfo>({
    {"Mesh with matrices", WriteMatrices},
    {"Mesh with bones", WriteSkinning},
});

float RandomNumber(std::mt19937& random, Numbers kind) {
    const auto pick = [&random](u32 count) { return static_cast<u32>(random() % count); };
    const bool is_negative = pick(2) != 0;
    // All bits of the fraction, and an exponent
    const auto number = [&](int from, int to) {
        const float value =
            std::ldexp(1.0f + static_cast<float>(random() & 0x7FFFFF) / 0x800000,
                       from + static_cast<int>(pick(static_cast<u32>(to - from + 1))));
        return is_negative ? -value : value;
    };
    if (kind == Numbers::Divisors) {
        return number(-60, 60);
    }
    if (pick(16) == 0) {
        static constexpr std::array Round = {0.0f, 1.0f, 0.5f, 2.0f};
        return is_negative ? -Round[pick(4)] : Round[pick(4)];
    }
    if (kind == Numbers::Undefined && pick(3) == 0) {
        static constexpr std::array Undefined = {std::numeric_limits<float>::infinity(),
                                                 std::numeric_limits<float>::quiet_NaN(),
                                                 std::numeric_limits<float>::max(), 0.0f};
        const float value = Undefined[pick(4)];
        return is_negative ? -value : value;
    }
    if (kind == Numbers::Tiny) {
        return pick(2) == 0 ? number(-140, -100) : number(-30, 20);
    }
    return number(-8, 10);
}

Vertex RandomVertex(std::mt19937& random, Numbers kind) {
    Vertex vertex{};
    for (Position& numbers : vertex.numbers) {
        std::ranges::generate(numbers, [&] { return RandomNumber(random, kind); });
    }
    if (kind == Numbers::Borders) {
        // Some steps around the two places where SanitizeVertex begins and ends
        auto& [x, y, z, w] = vertex.numbers[0];
        static constexpr std::array Ends = {0.000001f, -1.00001f, -1.0f, 0.0f};
        z = std::bit_cast<float>(std::bit_cast<u32>(Ends[random() % Ends.size()] * w) +
                                 static_cast<u32>(random() % 9) - 4);
    }
    std::ranges::generate(vertex.position, [&] { return static_cast<s16>(random()); });
    std::ranges::generate(vertex.normal, [&] { return static_cast<s8>(random()); });
    const u8 weight = static_cast<u8>(random());
    vertex.bones = {static_cast<u8>(random() % BoneCount * 3),
                    static_cast<u8>(random() % BoneCount * 3), weight,
                    static_cast<u8>(255 - weight)};
    return vertex;
}

Common::Vec4<f24> ToF24(const Position& numbers) {
    return {f24::FromFloat32(numbers[0]), f24::FromFloat32(numbers[1]),
            f24::FromFloat32(numbers[2]), f24::FromFloat32(numbers[3])};
}

/// Fills the uniforms with random numbers, and with matrices that put the meshes into the picture.
void FillUniforms(Pica::Uniforms& uniforms, std::mt19937& random) {
    const auto between = [&random](float from, float to) {
        return std::uniform_real_distribution<float>{from, to}(random);
    };
    for (auto& uniform : uniforms.f) {
        Position numbers;
        std::ranges::generate(numbers, [&] { return RandomNumber(random, Numbers::Usual); });
        uniform = ToF24(numbers);
    }
    uniforms.b.fill(false);
    uniforms.i.fill({5, 3, 7, 0});

    const auto turned = [&](u32 first, float distance) {
        const float a = between(0.0f, 6.28f);
        const float b = between(0.0f, 6.28f);
        uniforms.f[first] = ToF24({std::cos(a), std::sin(a), 0.0f, between(-0.5f, 0.5f)});
        uniforms.f[first + 1] = ToF24({-std::sin(a) * std::cos(b), std::cos(a) * std::cos(b),
                                       std::sin(b), between(-0.5f, 0.5f)});
        uniforms.f[first + 2] = ToF24({std::sin(a) * std::sin(b), -std::cos(a) * std::sin(b),
                                       std::cos(b), distance + between(-0.5f, 0.5f)});
    };
    turned(Model, 5.0f);
    for (u32 bone = 0; bone < BoneCount; ++bone) {
        turned(Bones + bone * 3, 5.0f);
    }
    // The depth goes from 0 to -w, as the 3DS has it.
    uniforms.f[Projection] = ToF24({1.31f, 0.0f, 0.03f, 0.0f});
    uniforms.f[Projection + 1] = ToF24({0.0f, 1.27f, -0.02f, 0.0f});
    uniforms.f[Projection + 2] = ToF24({0.0f, 0.0f, -1.013f, 0.27f});
    uniforms.f[Projection + 3] = ToF24({0.0f, 0.0f, 1.0f, 0.0f});
    uniforms.f[Constants] = ToF24({3.0f / 32768.0f, 1.0f, 1.0f / 255.0f, 0.0f});
}

/// What the card does after the shader of the game, with the things that change it.
VSUniformData MakeOtherUniforms(u32 group, std::mt19937& random) {
    VSUniformData data{};
    data.flip_viewport = group % 2;
    data.enable_clip1 = group % 3 == 0;
    data.clip_coef = {0.3f, -0.2f, 1.1f, 0.9f};
    if (group % 4 == 1) {
        data.widescreen_scale = 0.7531f;
        data.widescreen_edge = 1.337f;
    }
    const auto row = [&random] {
        const auto number = [&random] { return RandomNumber(random, Numbers::Usual); };
        return Common::Vec4f{number(), number(), number(), number()};
    };
#ifdef ENABLE_FREECAM
    if (group % 4 == 2) {
        std::ranges::generate(data.freecam_matrix, row);
    }
#endif
    if (group % 4 == 3) {
        data.shadow_map = 1;
        std::ranges::generate(data.shadow_rows, row);
    }
    return data;
}

struct Buffer {
    explicit Buffer(VmaAllocator allocator_, u32 size, vk::BufferUsageFlags usage)
        : allocator{allocator_} {
        const VkBufferCreateInfo info = vk::BufferCreateInfo{.size = size, .usage = usage};
        const VmaAllocationCreateInfo allocation_info = {
            .flags =
                VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT,
            .usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
        };
        VkBuffer handle{};
        VmaAllocationInfo result{};
        if (vmaCreateBuffer(allocator, &info, &allocation_info, &handle, &allocation, &result) !=
            VK_SUCCESS) {
            throw std::runtime_error("no memory for a buffer");
        }
        buffer = handle;
        data = static_cast<u8*>(result.pMappedData);
    }
    ~Buffer() {
        vmaDestroyBuffer(allocator, buffer, allocation);
    }
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    /// After the processor wrote, or before it reads
    void Flush() const {
        vmaFlushAllocation(allocator, allocation, 0, VK_WHOLE_SIZE);
    }
    void Invalidate() const {
        vmaInvalidateAllocation(allocator, allocation, 0, VK_WHOLE_SIZE);
    }

    VmaAllocator allocator;
    VmaAllocation allocation{};
    vk::Buffer buffer;
    u8* data{};
};

struct Image {
    explicit Image(const Instance& instance, vk::Format format, vk::ImageUsageFlags usage,
                   vk::ImageAspectFlags aspect)
        : allocator{instance.GetAllocator()} {
        const VkImageCreateInfo info = vk::ImageCreateInfo{
            .imageType = vk::ImageType::e2D,
            .format = format,
            .extent = {Size, Size, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = vk::SampleCountFlagBits::e1,
            .usage = usage,
        };
        const VmaAllocationCreateInfo allocation_info = {
            .usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
        };
        VkImage handle{};
        if (vmaCreateImage(allocator, &info, &allocation_info, &handle, &allocation, nullptr) !=
            VK_SUCCESS) {
            throw std::runtime_error("no memory for an image");
        }
        image = handle;
        view = instance.GetDevice().createImageViewUnique({
            .image = image,
            .viewType = vk::ImageViewType::e2D,
            .format = format,
            .subresourceRange = {aspect, 0, 1, 0, 1},
        });
    }
    ~Image() {
        view.reset();
        vmaDestroyImage(allocator, image, allocation);
    }
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;

    VmaAllocator allocator;
    VmaAllocation allocation{};
    vk::Image image;
    vk::UniqueImageView view;
};

void ReplaceOnce(std::string& text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) {
        throw std::runtime_error("the shader has changed");
    }
    text.replace(at, from.size(), to);
}

/// Has a vertex shader give the bits of its position to a pixel of the picture. All that comes
/// before that stays as it is.
std::string WithBits(std::string shader, u32 first_pixel, bool has_clip_planes) {
    ReplaceOnce(shader, "vec4 gl_Position;\n", "vec4 gl_Position;\n    float gl_PointSize;\n");
    ReplaceOnce(shader, "void main() {", "void position_main() {");
    shader += fmt::format(R"(
layout(location = 15) flat out uvec4 position_bits;

void main() {{
    position_main();
    position_bits = floatBitsToUint(gl_Position);
    uint pixel = uint(gl_VertexIndex) + {}u;
    gl_Position = vec4((float(pixel % {}u) + 0.5) / {} - 1.0,
                       (float(pixel / {}u) + 0.5) / {} - 1.0, 0.5, 1.0);
    gl_PointSize = 1.0;
)",
                          first_pixel, Size, Size / 2, Size, Size / 2);
    if (has_clip_planes) {
        shader += "    gl_ClipDistance = float[4](1.0, 1.0, 1.0, 1.0);\n";
    }
    shader += "}\n";
    return shader;
}

constexpr std::string_view BitsShader = R"(#version 450 core
layout(location = 15) flat in uvec4 position_bits;
layout(location = 0) out uvec4 color;
void main() {
    color = position_bits;
}
)";

constexpr std::string_view MarkShader = R"(#version 450 core
layout(constant_id = 0) const uint mark = 1;
layout(location = 0) out uvec4 color;
void main() {
    color = uvec4(mark);
}
)";

/// Zero has two signs and there are many undefined numbers. Where a triangle is does not depend on
/// which one it is.
bool IsSame(u32 a, u32 b) {
    const auto simple = [](u32 bits) -> u32 {
        const float value = std::bit_cast<float>(bits);
        if (std::isnan(value)) {
            return 0x7FC00000;
        }
        return std::fpclassify(value) == FP_SUBNORMAL || value == 0.0f ? 0 : bits;
    };
    return simple(a) == simple(b);
}

class Check {
public:
    Check(const Instance& instance_, std::mutex& submit_mutex_, bool exact_)
        : instance{instance_}, device{instance.GetDevice()}, submit_mutex{submit_mutex_},
          exact{exact_}, has_clip_planes{instance.IsShaderClipDistanceSupported()},
          engine{Pica::CreateEngine(true)}, regs{std::make_unique<Pica::RegsInternal>()} {}

    ExactCheck Run() {
        MakeTargets();
        MakeVertices();
        MakePipelines();
        Draw();
        return Read();
    }

private:
    struct Program {
        std::unique_ptr<Pica::ShaderSetup> setup;
        std::string shader;
    };

    Program MakeProgram(void (*write)(PicaProgram&)) {
        PicaProgram program;
        write(program);
        Program result{.setup = std::make_unique<Pica::ShaderSetup>()};
        result.setup->UpdateProgramCode(program.Code());
        result.setup->UpdateSwizzleData(program.Swizzles());

        namespace Generator = Pica::Shader::Generator;
        Generator::PicaVSConfig config{*regs, *result.setup};
        config.state.used_input_vertex_attributes = static_cast<u8>(Attributes.size());
        Generator::ExtraVSConfig extra{};
        extra.use_clip_planes = has_clip_planes;
        extra.separable_shader = true;
        extra.exact = exact;
        extra.load_flags.fill(Generator::AttribLoadFlags::Float);
        for (std::size_t i = 0; i < Attributes.size(); ++i) {
            const FormatTraits& traits = instance.GetTraits(Attributes[i].type, Attributes[i].size);
            auto& flags = extra.load_flags[i];
            if (traits.needs_conversion && Attributes[i].type != Format::FLOAT) {
                flags = Attributes[i].type == Format::UBYTE ? Generator::AttribLoadFlags::Uint
                                                            : Generator::AttribLoadFlags::Sint;
            }
            if (traits.needs_emulation) {
                flags |= Generator::AttribLoadFlags::ZeroW;
            }
        }
        result.shader =
            Pica::Shader::Generator::GLSL::GenerateVertexShader(*result.setup, config, extra);
        return result;
    }

    void MakeTargets() {
        const vk::Format color_format = vk::Format::eR32G32B32A32Uint;
        const FormatTraits& depth_traits = instance.GetTraits(VideoCore::PixelFormat::D24S8);
        color = std::make_unique<Image>(instance, color_format,
                                        vk::ImageUsageFlagBits::eColorAttachment |
                                            vk::ImageUsageFlagBits::eTransferSrc,
                                        vk::ImageAspectFlagBits::eColor);
        depth = std::make_unique<Image>(instance, depth_traits.native,
                                        vk::ImageUsageFlagBits::eDepthStencilAttachment,
                                        depth_traits.aspect);
        const std::array attachments = {
            vk::AttachmentDescription{
                .format = color_format,
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .stencilLoadOp = vk::AttachmentLoadOp::eDontCare,
                .stencilStoreOp = vk::AttachmentStoreOp::eDontCare,
                .initialLayout = vk::ImageLayout::eUndefined,
                .finalLayout = vk::ImageLayout::eTransferSrcOptimal,
            },
            vk::AttachmentDescription{
                .format = depth_traits.native,
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eDontCare,
                .stencilLoadOp = vk::AttachmentLoadOp::eClear,
                .stencilStoreOp = vk::AttachmentStoreOp::eDontCare,
                .initialLayout = vk::ImageLayout::eUndefined,
                .finalLayout = vk::ImageLayout::eDepthStencilAttachmentOptimal,
            },
        };
        const vk::AttachmentReference color_reference{0, vk::ImageLayout::eColorAttachmentOptimal};
        const vk::AttachmentReference depth_reference{
            1, vk::ImageLayout::eDepthStencilAttachmentOptimal};
        const vk::SubpassDescription subpass{
            .pipelineBindPoint = vk::PipelineBindPoint::eGraphics,
            .colorAttachmentCount = 1,
            .pColorAttachments = &color_reference,
            .pDepthStencilAttachment = &depth_reference,
        };
        // The pictures are drawn and copied one after the other.
        const std::array dependencies = {
            vk::SubpassDependency{
                .srcSubpass = VK_SUBPASS_EXTERNAL,
                .dstSubpass = 0,
                .srcStageMask = vk::PipelineStageFlagBits::eAllCommands,
                .dstStageMask = vk::PipelineStageFlagBits::eAllGraphics,
                .srcAccessMask = vk::AccessFlagBits::eMemoryWrite,
                .dstAccessMask = vk::AccessFlagBits::eMemoryRead | vk::AccessFlagBits::eMemoryWrite,
            },
            vk::SubpassDependency{
                .srcSubpass = 0,
                .dstSubpass = VK_SUBPASS_EXTERNAL,
                .srcStageMask = vk::PipelineStageFlagBits::eAllGraphics,
                .dstStageMask = vk::PipelineStageFlagBits::eAllCommands,
                .srcAccessMask = vk::AccessFlagBits::eMemoryWrite,
                .dstAccessMask = vk::AccessFlagBits::eMemoryRead | vk::AccessFlagBits::eMemoryWrite,
            },
        };
        render_pass = device.createRenderPassUnique({
            .attachmentCount = static_cast<u32>(attachments.size()),
            .pAttachments = attachments.data(),
            .subpassCount = 1,
            .pSubpasses = &subpass,
            .dependencyCount = static_cast<u32>(dependencies.size()),
            .pDependencies = dependencies.data(),
        });
        const std::array views = {*color->view, *depth->view};
        framebuffer = device.createFramebufferUnique({
            .renderPass = *render_pass,
            .attachmentCount = static_cast<u32>(views.size()),
            .pAttachments = views.data(),
            .width = Size,
            .height = Size,
            .layers = 1,
        });
    }

    /// Makes the vertices and the uniforms, and has the processor calculate the positions.
    void MakeVertices() {
        regs->lighting.disable.Assign(1);
        regs->vs.output_mask.Assign(1);
        regs->rasterizer.vs_output_total.Assign(1);
        using Semantic = Pica::RasterizerRegs::VSOutputAttributes::Semantic;
        auto& map = regs->rasterizer.vs_output_attributes[0];
        map.map_x.Assign(Semantic::POSITION_X);
        map.map_y.Assign(Semantic::POSITION_Y);
        map.map_z.Assign(Semantic::POSITION_Z);
        map.map_w.Assign(Semantic::POSITION_W);

        const u32 alignment = std::max<u32>(static_cast<u32>(instance.UniformMinAlignment()), 16);
        pica_stride = Common::AlignUp<u32>(sizeof(VSPicaUniformData), alignment);
        other_stride = Common::AlignUp<u32>(sizeof(VSUniformData), alignment);
        constexpr u32 ProgramCount = static_cast<u32>(Groups.size() + Meshes.size());
        constexpr u32 VertexCount =
            PositionCount + static_cast<u32>(Meshes.size()) * VerticesPerMesh;
        uniform_buffer = std::make_unique<Buffer>(instance.GetAllocator(),
                                                  ProgramCount * (pica_stride + other_stride),
                                                  vk::BufferUsageFlagBits::eUniformBuffer);
        vertex_buffer = std::make_unique<Buffer>(instance.GetAllocator(),
                                                 static_cast<u32>(VertexCount * sizeof(Vertex)),
                                                 vk::BufferUsageFlagBits::eVertexBuffer);
        position_buffer = std::make_unique<Buffer>(instance.GetAllocator(),
                                                   static_cast<u32>(VertexCount * sizeof(Position)),
                                                   vk::BufferUsageFlagBits::eVertexBuffer);

        std::mt19937 random{1};
        u32 first_vertex = 0;
        const auto add = [&](void (*write)(PicaProgram&), u32 count, Numbers numbers,
                             bool is_mesh) {
            const u32 index = static_cast<u32>(programs.size());
            Program& program = programs.emplace_back(MakeProgram(write));
            Pica::ShaderSetup& setup = *program.setup;
            FillUniforms(setup.uniforms, random);
            const VSUniformData other = is_mesh ? VSUniformData{.flip_viewport = index % 2}
                                                : MakeOtherUniforms(index, random);
            VSPicaUniformData pica;
            pica.SetFromRegs(setup);
            std::memcpy(uniform_buffer->data + index * pica_stride, &pica, sizeof(pica));
            std::memcpy(uniform_buffer->data + ProgramCount * pica_stride + index * other_stride,
                        &other, sizeof(other));

            engine->SetupBatch(setup, 0);
            for (u32 i = 0; i < count; ++i) {
                const Vertex vertex = RandomVertex(random, numbers);
                std::memcpy(vertex_buffer->data + (first_vertex + i) * sizeof(Vertex), &vertex,
                            sizeof(vertex));
                Pica::ShaderUnit unit;
                for (std::size_t j = 0; j < Attributes.size(); ++j) {
                    unit.input[j] =
                        LoadAttribute(instance, Attributes[j].type, Attributes[j].size,
                                      reinterpret_cast<const u8*>(&vertex) + Attributes[j].offset);
                }
                const auto start = ToF24({0.0f, 0.0f, 0.0f, 1.0f});
                unit.temporary.fill(start);
                unit.output[0].fill(start);
                engine->Run(setup, unit);
                const auto& output = unit.output[0][0];
                const Position position = {output.x.ToFloat32(), output.y.ToFloat32(),
                                           output.z.ToFloat32(), output.w.ToFloat32()};
                std::memcpy(position_buffer->data + (first_vertex + i) * sizeof(Position),
                            &position, sizeof(position));
            }
            first_vertex += count;
        };
        for (const GroupInfo& group : Groups) {
            add(group.write, PositionsPerGroup, group.numbers, false);
        }
        for (const MeshInfo& mesh : Meshes) {
            add(mesh.write, VerticesPerMesh, Numbers::Usual, true);
        }
        uniform_buffer->Flush();
        vertex_buffer->Flush();
        position_buffer->Flush();
    }

    vk::UniqueShaderModule MakeShader(const std::string& code, vk::ShaderStageFlagBits stage) {
        const std::vector<u32> spirv = CompileGLSL(code, stage);
        if (spirv.empty()) {
            throw std::runtime_error("a shader was not accepted");
        }
        return vk::UniqueShaderModule{CompileSPV(spirv, device), device};
    }

    /// `is_card` is for the shader of a game, and not for the positions of the processor. A mark
    /// draws a mesh with that number, and 0 draws points. The second mark needs the same depth.
    vk::UniquePipeline MakePipeline(vk::ShaderModule vertex_shader, bool is_card, u32 mark) {
        const vk::SpecializationMapEntry entry{0, 0, sizeof(u32)};
        const vk::SpecializationInfo specialization{1, &entry, sizeof(u32), &mark};
        const std::array stages = {
            vk::PipelineShaderStageCreateInfo{
                .stage = vk::ShaderStageFlagBits::eVertex,
                .module = vertex_shader,
                .pName = "main",
            },
            vk::PipelineShaderStageCreateInfo{
                .stage = vk::ShaderStageFlagBits::eFragment,
                .module = mark == 0 ? *bits_shader : *mark_shader,
                .pName = "main",
                .pSpecializationInfo = mark == 0 ? nullptr : &specialization,
            },
        };

        const vk::VertexInputBindingDescription binding{
            0, static_cast<u32>(is_card ? sizeof(Vertex) : sizeof(Position)),
            vk::VertexInputRate::eVertex};
        std::vector<vk::VertexInputAttributeDescription> attributes;
        if (is_card) {
            for (u32 i = 0; i < Attributes.size(); ++i) {
                const Attribute& attribute = Attributes[i];
                const FormatTraits* traits = &instance.GetTraits(attribute.type, attribute.size);
                if (traits->needs_emulation) {
                    traits = &instance.GetTraits(attribute.type, 4);
                }
                attributes.push_back({i, 0, traits->native, attribute.offset});
            }
        } else {
            // Only the position matters. The rest reads the same numbers.
            static constexpr std::array<u32, 8> Sizes = {4, 4, 2, 2, 2, 1, 4, 3};
            for (u32 i = 0; i < Sizes.size(); ++i) {
                attributes.push_back({i, 0, instance.GetTraits(Format::FLOAT, Sizes[i]).native, 0});
            }
        }
        const vk::PipelineVertexInputStateCreateInfo vertex_input{
            .vertexBindingDescriptionCount = 1,
            .pVertexBindingDescriptions = &binding,
            .vertexAttributeDescriptionCount = static_cast<u32>(attributes.size()),
            .pVertexAttributeDescriptions = attributes.data(),
        };
        const vk::PipelineInputAssemblyStateCreateInfo input_assembly{
            .topology = mark == 0 ? vk::PrimitiveTopology::ePointList
                                  : vk::PrimitiveTopology::eTriangleList,
        };
        const vk::Viewport viewport{0, 0, Size, Size, 0.0f, 1.0f};
        const vk::Rect2D scissor{{0, 0}, {Size, Size}};
        const vk::PipelineViewportStateCreateInfo viewport_state{
            .viewportCount = 1,
            .pViewports = &viewport,
            .scissorCount = 1,
            .pScissors = &scissor,
        };
        const vk::PipelineRasterizationStateCreateInfo rasterization{
            .polygonMode = vk::PolygonMode::eFill,
            .cullMode = vk::CullModeFlagBits::eNone,
            .lineWidth = 1.0f,
        };
        const vk::PipelineMultisampleStateCreateInfo multisample{
            .rasterizationSamples = vk::SampleCountFlagBits::e1,
        };
        const vk::PipelineDepthStencilStateCreateInfo depth_stencil{
            .depthTestEnable = mark != 0,
            .depthWriteEnable = mark == 1,
            .depthCompareOp = mark == 2 ? vk::CompareOp::eEqual : vk::CompareOp::eAlways,
        };
        const vk::PipelineColorBlendAttachmentState blend_attachment{
            .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                              vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
        };
        const vk::PipelineColorBlendStateCreateInfo blend{
            .attachmentCount = 1,
            .pAttachments = &blend_attachment,
        };
        const vk::GraphicsPipelineCreateInfo info{
            .stageCount = static_cast<u32>(stages.size()),
            .pStages = stages.data(),
            .pVertexInputState = &vertex_input,
            .pInputAssemblyState = &input_assembly,
            .pViewportState = &viewport_state,
            .pRasterizationState = &rasterization,
            .pMultisampleState = &multisample,
            .pDepthStencilState = &depth_stencil,
            .pColorBlendState = &blend,
            .layout = *pipeline_layout,
            .renderPass = *render_pass,
        };
        auto result = device.createGraphicsPipelineUnique({}, info);
        if (result.result != vk::Result::eSuccess) {
            throw std::runtime_error("a pipeline was not made");
        }
        return std::move(result.value);
    }

    void MakePipelines() {
        const std::array bindings = {
            vk::DescriptorSetLayoutBinding{0, vk::DescriptorType::eUniformBufferDynamic, 1,
                                           vk::ShaderStageFlagBits::eVertex},
            vk::DescriptorSetLayoutBinding{1, vk::DescriptorType::eUniformBufferDynamic, 1,
                                           vk::ShaderStageFlagBits::eVertex},
        };
        set_layout = device.createDescriptorSetLayoutUnique({
            .bindingCount = static_cast<u32>(bindings.size()),
            .pBindings = bindings.data(),
        });
        pipeline_layout = device.createPipelineLayoutUnique({
            .setLayoutCount = 1,
            .pSetLayouts = &*set_layout,
        });

        bits_shader = MakeShader(std::string{BitsShader}, vk::ShaderStageFlagBits::eFragment);
        mark_shader = MakeShader(std::string{MarkShader}, vk::ShaderStageFlagBits::eFragment);
        const std::string trivial = Pica::Shader::Generator::GLSL::GenerateTrivialVertexShader(
            has_clip_planes, true, exact);
        const auto trivial_bits = MakeShader(WithBits(trivial, Size * Size / 2, has_clip_planes),
                                             vk::ShaderStageFlagBits::eVertex);
        const auto trivial_shader = MakeShader(trivial, vk::ShaderStageFlagBits::eVertex);
        processor_pipelines[0] = MakePipeline(*trivial_bits, false, 0);
        processor_pipelines[1] = MakePipeline(*trivial_shader, false, 1);
        processor_pipelines[2] = MakePipeline(*trivial_shader, false, 2);

        for (std::size_t i = 0; i < programs.size(); ++i) {
            const bool is_mesh = i >= Groups.size();
            const std::string& code = programs[i].shader;
            const auto shader = MakeShader(is_mesh ? code : WithBits(code, 0, has_clip_planes),
                                           vk::ShaderStageFlagBits::eVertex);
            if (is_mesh) {
                card_pipelines.push_back(MakePipeline(*shader, true, 1));
                card_pipelines.push_back(MakePipeline(*shader, true, 2));
            } else {
                card_pipelines.push_back(MakePipeline(*shader, true, 0));
            }
        }
    }

    void Draw() {
        const vk::DescriptorPoolSize pool_size{vk::DescriptorType::eUniformBufferDynamic, 2};
        const auto descriptor_pool = device.createDescriptorPoolUnique({
            .maxSets = 1,
            .poolSizeCount = 1,
            .pPoolSizes = &pool_size,
        });
        const vk::DescriptorSet set = device
                                          .allocateDescriptorSets({
                                              .descriptorPool = *descriptor_pool,
                                              .descriptorSetCount = 1,
                                              .pSetLayouts = &*set_layout,
                                          })
                                          .front();
        const std::array buffer_infos = {
            vk::DescriptorBufferInfo{uniform_buffer->buffer, 0, sizeof(VSPicaUniformData)},
            vk::DescriptorBufferInfo{uniform_buffer->buffer, 0, sizeof(VSUniformData)},
        };
        device.updateDescriptorSets(
            vk::WriteDescriptorSet{
                .dstSet = set,
                .dstBinding = 0,
                .descriptorCount = static_cast<u32>(buffer_infos.size()),
                .descriptorType = vk::DescriptorType::eUniformBufferDynamic,
                .pBufferInfo = buffer_infos.data(),
            },
            {});

        // One picture for the positions, and two for each mesh
        const u32 picture_count = 1 + 2 * static_cast<u32>(Meshes.size());
        result_buffer =
            std::make_unique<Buffer>(instance.GetAllocator(), picture_count * PictureSize,
                                     vk::BufferUsageFlagBits::eTransferDst);

        const auto command_pool = device.createCommandPoolUnique({
            .flags = vk::CommandPoolCreateFlagBits::eTransient,
            .queueFamilyIndex = instance.GetGraphicsQueueFamilyIndex(),
        });
        const vk::CommandBuffer cmdbuf = device
                                             .allocateCommandBuffers({
                                                 .commandPool = *command_pool,
                                                 .level = vk::CommandBufferLevel::ePrimary,
                                                 .commandBufferCount = 1,
                                             })
                                             .front();
        cmdbuf.begin({.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});

        const auto draw = [&](u32 program, u32 first, u32 count, bool is_card,
                              vk::Pipeline pipeline) {
            const std::array offsets = {program * pica_stride,
                                        static_cast<u32>(programs.size()) * pica_stride +
                                            program * other_stride};
            cmdbuf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *pipeline_layout, 0, set,
                                      offsets);
            cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline);
            cmdbuf.bindVertexBuffers(0, is_card ? vertex_buffer->buffer : position_buffer->buffer,
                                     vk::DeviceSize{0});
            cmdbuf.draw(count, 1, first, 0);
        };
        u32 picture = 0;
        const auto draw_picture = [&](auto&& draws) {
            const std::array<vk::ClearValue, 2> clear{};
            cmdbuf.beginRenderPass(
                {
                    .renderPass = *render_pass,
                    .framebuffer = *framebuffer,
                    .renderArea = {{0, 0}, {Size, Size}},
                    .clearValueCount = static_cast<u32>(clear.size()),
                    .pClearValues = clear.data(),
                },
                vk::SubpassContents::eInline);
            draws();
            cmdbuf.endRenderPass();
            cmdbuf.copyImageToBuffer(
                color->image, vk::ImageLayout::eTransferSrcOptimal, result_buffer->buffer,
                vk::BufferImageCopy{
                    .bufferOffset = picture++ * PictureSize,
                    .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                    .imageExtent = {Size, Size, 1},
                });
        };

        draw_picture([&] {
            for (u32 i = 0; i < Groups.size(); ++i) {
                const u32 first = i * PositionsPerGroup;
                draw(i, first, PositionsPerGroup, true, *card_pipelines[i]);
                draw(i, first, PositionsPerGroup, false, *processor_pipelines[0]);
            }
        });
        for (u32 i = 0; i < Meshes.size(); ++i) {
            const u32 program = static_cast<u32>(Groups.size()) + i;
            const u32 first = PositionCount + i * VerticesPerMesh;
            const auto card = std::span{card_pipelines}.subspan(Groups.size() + 2 * i, 2);
            draw_picture([&] {
                draw(program, first, VerticesPerMesh, true, *card[0]);
                draw(program, first, VerticesPerMesh, false, *processor_pipelines[2]);
            });
            draw_picture([&] {
                draw(program, first, VerticesPerMesh, false, *processor_pipelines[1]);
                draw(program, first, VerticesPerMesh, true, *card[1]);
            });
        }
        cmdbuf.pipelineBarrier(
            vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eHost, {},
            vk::MemoryBarrier{.srcAccessMask = vk::AccessFlagBits::eTransferWrite,
                              .dstAccessMask = vk::AccessFlagBits::eHostRead},
            {}, {});
        cmdbuf.end();

        const auto fence = device.createFenceUnique({});
        {
            std::scoped_lock lock{submit_mutex};
            instance.GetGraphicsQueue().submit(
                vk::SubmitInfo{.commandBufferCount = 1, .pCommandBuffers = &cmdbuf}, *fence);
        }
        constexpr u64 MostNanoseconds = 10'000'000'000;
        if (device.waitForFences(*fence, true, MostNanoseconds) != vk::Result::eSuccess) {
            // Nothing can be freed while the card still uses it.
            std::scoped_lock lock{submit_mutex};
            instance.GetGraphicsQueue().waitIdle();
            throw std::runtime_error("the graphics card did not finish");
        }
        result_buffer->Invalidate();
    }

    using Pixel = std::array<u32, 4>;

    Pixel ReadPixel(u32 picture, u32 pixel) const {
        Pixel value;
        std::memcpy(&value, result_buffer->data + picture * PictureSize + pixel * sizeof(Pixel),
                    sizeof(value));
        return value;
    }

    ExactCheck Read() const {
        ExactCheck result;
        for (u32 i = 0; i < Groups.size(); ++i) {
            ExactCheck::Group group{
                .name = std::string{Groups[i].name},
                .is_needed = Groups[i].is_needed,
            };
            for (u32 j = i * PositionsPerGroup; j < (i + 1) * PositionsPerGroup; ++j) {
                const Pixel card = ReadPixel(0, j);
                const Pixel processor = ReadPixel(0, Size * Size / 2 + j);
                ++group.compared;
                if (!std::ranges::equal(card, processor, IsSame)) {
                    if (group.different++ == 0) {
                        group.example =
                            fmt::format("card {:08x}, processor {:08x}", fmt::join(card, " "),
                                        fmt::join(processor, " "));
                    }
                }
            }
            result.groups.push_back(std::move(group));
        }
        for (u32 i = 0; i < Meshes.size(); ++i) {
            for (u32 order = 0; order < 2; ++order) {
                ExactCheck::Group group{
                    .name = fmt::format("{}, {} first", Meshes[i].name,
                                        order == 0 ? "graphics card" : "processor")};
                for (u32 pixel = 0; pixel < Size * Size; ++pixel) {
                    const u32 mark = ReadPixel(1 + i * 2 + order, pixel)[0];
                    group.compared += mark != 0;
                    group.different += mark == 1;
                }
                if (group.compared < Size * Size / 8) {
                    result.problem = "a mesh is missing";
                }
                result.meshes.push_back(std::move(group));
            }
        }
        return result;
    }

    static constexpr u32 PictureSize = Size * Size * sizeof(Pixel);

    const Instance& instance;
    vk::Device device;
    std::mutex& submit_mutex;
    const bool exact;
    const bool has_clip_planes;
    std::unique_ptr<Pica::ShaderEngine> engine;
    std::unique_ptr<Pica::RegsInternal> regs;
    std::vector<Program> programs;

    u32 pica_stride{};
    u32 other_stride{};
    std::unique_ptr<Buffer> uniform_buffer;
    std::unique_ptr<Buffer> vertex_buffer;
    std::unique_ptr<Buffer> position_buffer;
    std::unique_ptr<Buffer> result_buffer;
    std::unique_ptr<Image> color;
    std::unique_ptr<Image> depth;
    vk::UniqueRenderPass render_pass;
    vk::UniqueFramebuffer framebuffer;
    vk::UniqueDescriptorSetLayout set_layout;
    vk::UniquePipelineLayout pipeline_layout;
    vk::UniqueShaderModule bits_shader;
    vk::UniqueShaderModule mark_shader;
    /// Points, a mesh that is drawn first, and one that has to meet it
    std::array<vk::UniquePipeline, 3> processor_pipelines;
    /// One for each group, then two for each mesh
    std::vector<vk::UniquePipeline> card_pipelines;
};

template <typename T>
void ReadNumbers(Position& numbers, u32 size, const u8* data) {
    for (u32 i = 0; i < size; ++i) {
        T value;
        std::memcpy(&value, data + i * sizeof(T), sizeof(T));
        numbers[i] = static_cast<float>(value);
    }
}

} // Anonymous namespace

Common::Vec4<f24> LoadAttribute(const Instance& instance, Format type, u32 size, const u8* data) {
    Position numbers = {0.0f, 0.0f, 0.0f, 1.0f};
    switch (type) {
    case Format::BYTE:
        ReadNumbers<s8>(numbers, size, data);
        break;
    case Format::UBYTE:
        ReadNumbers<u8>(numbers, size, data);
        break;
    case Format::SHORT:
        ReadNumbers<s16>(numbers, size, data);
        break;
    case Format::FLOAT:
        ReadNumbers<float>(numbers, size, data);
        break;
    }
    // As AttribLoadFlags::ZeroW does, for cards that have no format with three parts
    if (instance.GetTraits(type, size).needs_emulation) {
        numbers[3] = 0.0f;
    }
    return ToF24(numbers);
}

u32 ExactCheck::Compared() const {
    u32 count = 0;
    for (const Group& group : groups) {
        count += group.is_needed ? group.compared : 0;
    }
    for (const Group& group : meshes) {
        count += group.compared;
    }
    return count;
}

u32 ExactCheck::Different() const {
    u32 count = 0;
    for (const Group& group : groups) {
        count += group.is_needed ? group.different : 0;
    }
    for (const Group& group : meshes) {
        count += group.different;
    }
    return count;
}

std::string ExactCheck::Describe() const {
    std::string text;
    const auto add = [&text](const Group& group, std::string_view what) {
        text += fmt::format("{}: {} of {} {} differ{}", group.name, group.different, group.compared,
                            what, group.is_needed ? "" : ", which does not count");
        text += group.example.empty() ? "\n" : fmt::format(" ({})\n", group.example);
    };
    for (const Group& group : groups) {
        add(group, "positions");
    }
    for (const Group& group : meshes) {
        add(group, "pixels");
    }
    if (!problem.empty()) {
        text += fmt::format("Problem: {}\n", problem);
    }
    return text;
}

ExactCheck CheckExactPositions(const Instance& instance, std::mutex& submit_mutex, bool exact) {
    try {
        return Check{instance, submit_mutex, exact}.Run();
    } catch (const std::exception& error) {
        ExactCheck result;
        result.problem = error.what();
        return result;
    }
}

bool HasExactPositions(const Instance& instance, std::mutex& submit_mutex) {
    // The same driver gives the same answer to the same shaders
    static std::mutex mutex;
    static std::map<std::string, bool> known;
    const std::string card =
        fmt::format("{:08X}:{:08X}:{:08X}:{}:{}", instance.GetVendorID(), instance.GetDeviceID(),
                    instance.GetDriverVersion(), instance.GetModelName(),
                    Settings::values.disable_spirv_optimizer.GetValue());
    std::scoped_lock lock{mutex};
    const auto [entry, is_new] = known.try_emplace(card);
    if (is_new) {
        const auto start = std::chrono::steady_clock::now();
        const ExactCheck check = CheckExactPositions(instance, submit_mutex);
        entry->second = check.Passed();
        const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start);
        LOG_INFO(Render_Vulkan, "Positions of the graphics card and the processor, in {} ms:\n{}",
                 time.count(), check.Describe());
    }
    return entry->second;
}

} // namespace Vulkan
