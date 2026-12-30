// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <string_view>
#include <fmt/format.h>

#include "video_core/pica/regs_rasterizer.h"
#include "video_core/shader/generator/glsl_shader_decompiler.h"
#include "video_core/shader/generator/glsl_shader_gen.h"
#include "video_core/shader/generator/shader_gen.h"

using VSOutputAttributes = Pica::RasterizerRegs::VSOutputAttributes;

namespace Pica::Shader::Generator::GLSL {

constexpr std::string_view VSPicaUniformBlockDef = R"(
#ifdef VULKAN
layout (set = 0, binding = 0, std140) uniform vs_pica_data {
#else
layout (binding = 0, std140) uniform vs_pica_data {
#endif
    uint b;
    uvec4 i[4];
    vec4 f[96];
} uniforms;
)";

// clang-format off
constexpr std::string_view VSUniformBlockDef = R"(
#ifdef VULKAN
layout (set = 0, binding = 1, std140) uniform vs_data {
#else
layout (binding = 1, std140) uniform vs_data {
#endif
    bool enable_clip1;
    bool flip_viewport;
    vec4 clip_coef;
)"
#ifdef ENABLE_FREECAM
R"(    mat4 freecam_matrix;
    bool freecam_skip_2d;
)"
#endif
R"(    float widescreen_scale;
    float widescreen_edge;
    bool shadow_map;
    vec4 shadow_rows[3];
};

const vec2 EPSILON_Z = vec2(0.000001f, -1.00001f);

vec4 SanitizeVertex(vec4 vtx_pos) {
    float ndc_z = vtx_pos.z / vtx_pos.w;
    if (ndc_z > 0.f && ndc_z < EPSILON_Z[0]) {
        vtx_pos.z = 0.f;
    }
    if (ndc_z < -1.f && ndc_z > EPSILON_Z[1]) {
        vtx_pos.z = -vtx_pos.w;
    }
    return vtx_pos;
}
)"
#ifdef ENABLE_FREECAM
R"(
vec4 ApplyFreeCam(vec4 clip_pos) {
    if (freecam_skip_2d && abs(clip_pos.w - 1.0) < 0.0001) {
        return clip_pos;
    }
    return freecam_matrix * clip_pos;
}
)"
#endif
;
// clang-format on

#ifdef ENABLE_FREECAM
constexpr std::string_view PositionOutput =
    "    gl_Position = ApplyFreeCam(vec4(vtx_pos.x, vtx_pos.y, -vtx_pos.z, vtx_pos.w));\n"
    "    gl_Position.y *= widescreen_scale;\n";
#else
constexpr std::string_view PositionOutput =
    "    gl_Position = vec4(vtx_pos.x, vtx_pos.y, -vtx_pos.z, vtx_pos.w);\n"
    "    gl_Position.y *= widescreen_scale;\n";
#endif

// Fusion3DS: puts it where the sun sees it instead, see fusion/gfx/sun.h
constexpr std::string_view ShadowOutput =
    "    if (shadow_map) {\n"
    "        vec4 from = vec4(vtx_pos.x, vtx_pos.y, vtx_pos.w, 1.0);\n"
    "        gl_Position = vec4(dot(shadow_rows[0], from), dot(shadow_rows[1], from),\n"
    "                           dot(shadow_rows[2], from), 1.0);\n"
    "    }\n";
constexpr std::string_view ShadowClipOutput = "    if (shadow_map) {\n"
                                              "        gl_ClipDistance[0] = 1.0;\n"
                                              "        gl_ClipDistance[2] = 1.0;\n"
                                              "        gl_ClipDistance[3] = 1.0;\n"
                                              "    }\n";

// Fusion3DS: cuts off what was outside the 3DS's picture, see fusion/gfx/widescreen.h
constexpr std::string_view WidescreenClipOutput =
    "    if (widescreen_edge != 0.0) {\n"
    "        gl_ClipDistance[2] = widescreen_edge * vtx_pos.w - vtx_pos.y;\n"
    "        gl_ClipDistance[3] = widescreen_edge * vtx_pos.w + vtx_pos.y;\n"
    "    } else {\n"
    "        gl_ClipDistance[2] = 0.0;\n"
    "        gl_ClipDistance[3] = 0.0;\n"
    "    }\n";

// Fusion3DS: the same steps in the same order as in the JIT for vertex shaders, which gives the
// same numbers. A graphics card may otherwise make one step of a multiplication and an addition, or
// add in another order. "precise" is only inside of functions: with a global variable that has a
// first value, glslang 15.1.0 makes code that does not work.
// The larger and the smaller number are asked for undefined ones again, because a driver may take
// its own instruction for the rest, which leaves these out.
constexpr std::string_view ExactMath = R"(
vec4 exact_mul(vec4 a, vec4 b) {
    precise vec4 p = a * b;
    return mix(p, mix(mix(vec4(0.0), p, isnan(b)), p, isnan(a)), isnan(p));
}
vec4 exact_add(vec4 a, vec4 b) {
    precise vec4 s = a + b;
    return s;
}
float exact_sum3(vec4 p) {
    precise float a = p.x + p.y;
    precise float s = a + p.z;
    return s;
}
float exact_sum4(vec4 p) {
    precise float a = p.x + p.y;
    precise float b = p.z + p.w;
    precise float s = a + b;
    return s;
}
float exact_dot(vec4 a, vec4 b) {
    return exact_sum4(exact_mul(a, b));
}
vec4 exact_max(vec4 a, vec4 b) {
    return mix(mix(mix(b, a, greaterThan(a, b)), b, isnan(a)), b, isnan(b));
}
vec4 exact_min(vec4 a, vec4 b) {
    return mix(mix(mix(b, a, lessThan(a, b)), b, isnan(a)), b, isnan(b));
}
)";

// Fusion3DS: the reciprocal and the square root that a processor gives, which are the closest
// numbers there are. A graphics card may be some steps off. Whole numbers tell by how much: what is
// left over is always small, so its lowest 32 bits are enough. This works up to 8 steps off, and a
// card that follows the rules of Vulkan is never more than 5.
// Intel's driver for Windows gets sums with an infinite number wrong if that is written in the
// shader. So a 0 that the driver cannot know is added: only the lowest 16 bits of the bools are
// used.
constexpr std::string_view ExactReciprocal = R"(
float exact_rcp(float x) {
    uint bits = floatBitsToUint(x);
    uint exponent = (bits >> 23) & 0xFFu;
    uint sign = bits & 0x80000000u;
    if (exponent == 0u) {
        return uintBitsToFloat((sign | 0x7F800000u) + (uniforms.b >> 16));
    }
    if (exponent == 0xFFu) {
        return (bits & 0x7FFFFFu) != 0u ? x : uintBitsToFloat(sign);
    }
    // Finds the q from 2^23 to 2^24 that is the closest to 2^47 / m.
    uint m = (bits & 0x7FFFFFu) | 0x800000u;
    uint q = uint(16777216.0 / uintBitsToFloat((bits & 0x7FFFFFu) | 0x3F800000u));
    int left = int(0u - q * m);
    q += uint(2 * left + 33 * int(m)) / (2u * m) - 16u;
    uint result = floatBitsToUint(float(q));
    if ((result >> 23) + 103u <= exponent) {
        return uintBitsToFloat(sign);
    }
    return uintBitsToFloat(sign | (result + ((103u - exponent) << 23)));
}
float exact_sqrt(float x) {
    uint bits = floatBitsToUint(x);
    uint exponent = (bits >> 23) & 0xFFu;
    if (exponent == 0u) {
        return uintBitsToFloat(bits & 0x80000000u);
    }
    if (bits >= 0x7F800000u) {
        return bits == 0x7F800000u ? x : uintBitsToFloat(0x7FC00000u + (uniforms.b >> 16));
    }
    // Finds the s from 2^23 to 2^24 that is the closest to the root of n.
    uint odd = (exponent & 1u) ^ 1u;
    uint n = ((bits & 0x7FFFFFu) | 0x800000u) << (23u + odd);
    float number = uintBitsToFloat((bits & 0x7FFFFFu) | (0x3F800000u + (odd << 23)));
    uint s = uint(sqrt(number) * 8388608.0);
    int left = int(n - s * s);
    s += uint(left + 33 * int(s)) / (2u * s) - 16u;
    left = int(n - s * s);
    if (left > int(s)) {
        s += 1u;
    } else if (left <= -int(s)) {
        s -= 1u;
    }
    int twos = (int(exponent) - 127 - int(odd)) / 2 - 23;
    return uintBitsToFloat(floatBitsToUint(float(s)) + (uint(twos) << 23));
}
)";

// Fusion3DS: does the same as SanitizeVertex, PositionOutput and what comes after them, for all
// kinds of shaders. No division, because its last bits are up to the graphics card.
constexpr std::string_view ExactPosition = R"(
void EmitPosition(vec4 vtx_pos) {
    float least = exact_mul(vec4(EPSILON_Z[0]), vec4(abs(vtx_pos.w))).x;
    float most = exact_mul(vec4(-EPSILON_Z[1]), vec4(abs(vtx_pos.w))).x;
    bool same_sign = (vtx_pos.z < 0.0) == (vtx_pos.w < 0.0);
    if (same_sign && abs(vtx_pos.z) < least) {
        vtx_pos.z = 0.0;
    }
    if (!same_sign && abs(vtx_pos.z) > abs(vtx_pos.w) && abs(vtx_pos.z) < most) {
        vtx_pos.z = -vtx_pos.w;
    }
    if (flip_viewport) {
        vtx_pos.y = -vtx_pos.y;
    }
    vec4 clip_pos = vec4(vtx_pos.x, vtx_pos.y, -vtx_pos.z, vtx_pos.w);
)"
#ifdef ENABLE_FREECAM
                                           R"(
    if (!(freecam_skip_2d && abs(clip_pos.w - 1.0) < 0.0001)) {
        mat4 rows = transpose(freecam_matrix);
        clip_pos = vec4(exact_dot(rows[0], clip_pos), exact_dot(rows[1], clip_pos),
                        exact_dot(rows[2], clip_pos), exact_dot(rows[3], clip_pos));
    }
)"
#endif
                                           R"(
    clip_pos.y = exact_mul(vec4(clip_pos.y), vec4(widescreen_scale)).x;
    if (shadow_map) {
        vec4 from = vec4(vtx_pos.x, vtx_pos.y, vtx_pos.w, 1.0);
        clip_pos = vec4(exact_dot(shadow_rows[0], from), exact_dot(shadow_rows[1], from),
                        exact_dot(shadow_rows[2], from), 1.0);
    }
    gl_Position = clip_pos;
#ifdef EXACT_CLIP_PLANES
    gl_ClipDistance[0] = shadow_map ? 1.0 : -vtx_pos.z; // fixed PICA clipping plane z <= 0
    gl_ClipDistance[1] = enable_clip1 ? exact_dot(clip_coef, vtx_pos) : 0.0;
    vec2 edges = vec2(0.0);
    if (shadow_map) {
        edges = vec2(1.0);
    } else if (widescreen_edge != 0.0) {
        float edge = exact_mul(vec4(widescreen_edge), vec4(vtx_pos.w)).x;
        edges = exact_add(vec4(edge), vec4(-vtx_pos.y, vtx_pos.y, 0.0, 0.0)).xy;
    }
    gl_ClipDistance[2] = edges.x;
    gl_ClipDistance[3] = edges.y;
#endif
}
)";

static std::string GetVertexInterfaceDeclaration(bool is_output, bool use_clip_planes,
                                                 bool separable_shader, bool exact = false) {
    std::string out;

    const auto append_variable = [&](std::string_view var, int location) {
        if (separable_shader) {
            out += fmt::format("layout (location={}) ", location);
        }
        out += fmt::format("{}{};\n", is_output ? "out " : "in ", var);
    };

    append_variable("vec4 primary_color", ATTRIBUTE_COLOR);
    append_variable("vec2 texcoord0", ATTRIBUTE_TEXCOORD0);
    append_variable("vec2 texcoord1", ATTRIBUTE_TEXCOORD1);
    append_variable("vec2 texcoord2", ATTRIBUTE_TEXCOORD2);
    append_variable("float texcoord0_w", ATTRIBUTE_TEXCOORD0_W);
    append_variable("vec4 normquat", ATTRIBUTE_NORMQUAT);
    append_variable("vec3 view", ATTRIBUTE_VIEW);

    if (is_output && separable_shader) {
        // gl_PerVertex redeclaration is required for separate shader object
        out += "out gl_PerVertex {\n";
        // Apple Silicon GPU drivers optimize more aggressively, which can create
        // too much variance and cause visual artifacting in games like Pokemon.
#ifdef __APPLE__
        out += "    invariant vec4 gl_Position;\n";
#else
        out += exact ? "    invariant vec4 gl_Position;\n" : "    vec4 gl_Position;\n";
#endif
        if (use_clip_planes) {
            out += "    float gl_ClipDistance[4];\n";
        }
        out += "};\n";
    }

    return out;
}

// Fusion3DS: goes behind the declarations, in place of the many constants above.
static void AddExactPosition(std::string& out, bool use_clip_planes) {
    if (use_clip_planes) {
        out += "#define EXACT_CLIP_PLANES\n";
    }
    out += ExactPosition;
}

std::string GenerateTrivialVertexShader(bool use_clip_planes, bool separable_shader, bool exact) {
    std::string out;
    if (separable_shader) {
        out += "#extension GL_ARB_separate_shader_objects : enable\n";
    }

    out +=
        fmt::format("layout(location = {}) in vec4 vert_position;\n"
                    "layout(location = {}) in vec4 vert_color;\n"
                    "layout(location = {}) in vec2 vert_texcoord0;\n"
                    "layout(location = {}) in vec2 vert_texcoord1;\n"
                    "layout(location = {}) in vec2 vert_texcoord2;\n"
                    "layout(location = {}) in float vert_texcoord0_w;\n"
                    "layout(location = {}) in vec4 vert_normquat;\n"
                    "layout(location = {}) in vec3 vert_view;\n",
                    ATTRIBUTE_POSITION, ATTRIBUTE_COLOR, ATTRIBUTE_TEXCOORD0, ATTRIBUTE_TEXCOORD1,
                    ATTRIBUTE_TEXCOORD2, ATTRIBUTE_TEXCOORD0_W, ATTRIBUTE_NORMQUAT, ATTRIBUTE_VIEW);

    out += GetVertexInterfaceDeclaration(true, use_clip_planes, separable_shader, exact);
    out += VSUniformBlockDef;
    if (exact) {
        out += ExactMath;
        AddExactPosition(out, use_clip_planes);
    }

    out += R"(
void main() {
    primary_color = vert_color;
    texcoord0 = vert_texcoord0;
    texcoord1 = vert_texcoord1;
    texcoord2 = vert_texcoord2;
    texcoord0_w = vert_texcoord0_w;
    normquat = vert_normquat;
    view = vert_view;
)";
    if (exact) {
        out += "    EmitPosition(vert_position);\n}\n";
        return out;
    }
    out += R"(    vec4 vtx_pos = SanitizeVertex(vert_position);
    if (flip_viewport) {
        vtx_pos.y = -vtx_pos.y;
    }
)";
    out += PositionOutput;
    out += ShadowOutput;
    if (use_clip_planes) {
        out += R"(
        gl_ClipDistance[0] = -vtx_pos.z; // fixed PICA clipping plane z <= 0
        if (enable_clip1) {
            gl_ClipDistance[1] = dot(clip_coef, vtx_pos);
        } else {
            gl_ClipDistance[1] = 0.0;
        }
        )";
        out += WidescreenClipOutput;
        out += ShadowClipOutput;
    }

    out += "}\n";

    return out;
}

std::string_view MakeLoadPrefix(AttribLoadFlags flag) {
    if (True(flag & AttribLoadFlags::Float)) {
        return "";
    } else if (True(flag & AttribLoadFlags::Sint)) {
        return "i";
    } else if (True(flag & AttribLoadFlags::Uint)) {
        return "u";
    }
    return "";
}

std::string GenerateVertexShader(const ShaderSetup& setup, const PicaVSConfig& config,
                                 const ExtraVSConfig& extra) {
    const bool separable_shader = extra.separable_shader;

    std::string out;
    if (separable_shader) {
        out += "#extension GL_ARB_separate_shader_objects : enable\n";
    }

    out += VSPicaUniformBlockDef;
    out += VSUniformBlockDef;
    if (extra.exact) {
        out += ExactMath;
    }

    std::array<bool, 16> used_regs{};
    const auto get_input_reg = [&used_regs](u32 reg) {
        ASSERT(reg < 16);
        used_regs[reg] = true;
        return fmt::format("vs_in_reg{}", reg);
    };

    const auto get_output_reg = [&](u32 reg) -> std::string {
        ASSERT(reg < 16);
        if (config.state.output_map[reg] < config.state.num_outputs) {
            return fmt::format("vs_out_attr{}", config.state.output_map[reg]);
        }
        return "";
    };

    auto program_source = DecompileProgram(
        setup.GetProgramCode(), setup.GetSwizzleData(), config.state.main_offset, get_input_reg,
        get_output_reg, extra.sanitize_mul, extra.exact, extra.exact || extra.bounded_jumps);

    if (program_source.empty()) {
        return "";
    }
    if (program_source.find("exact_rcp(") != std::string::npos) {
        out += ExactReciprocal;
    }

    // input attributes declaration
    for (std::size_t i = 0; i < used_regs.size(); ++i) {
        if (used_regs[i]) {
            const auto flags = extra.load_flags[i];
            const std::string_view prefix = MakeLoadPrefix(flags);
            out +=
                fmt::format("layout(location = {0}) in {1}vec4 vs_in_typed_reg{0};\n", i, prefix);
            out += fmt::format("vec4 vs_in_reg{0};\n", i);
        }
    }
    out += '\n';

    if (extra.use_geometry_shader) {
        // output attributes declaration
        for (u32 i = 0; i < config.state.num_outputs; ++i) {
            if (separable_shader) {
                out += fmt::format("layout(location = {}) ", i);
            }
            out += fmt::format("out vec4 vs_out_attr{};\n", i);
        }
        out += "void EmitVtx() {}\n";
    } else {
        out += GetVertexInterfaceDeclaration(true, extra.use_clip_planes, separable_shader,
                                             extra.exact);
        if (extra.exact) {
            AddExactPosition(out, extra.use_clip_planes);
        }

        // output attributes declaration
        for (u32 i = 0; i < config.state.num_outputs; ++i) {
            out += fmt::format("vec4 vs_out_attr{};\n", i);
        }

        const auto semantic_maps = config.state.gs_state.GetSemanticMaps();

        const auto semantic = [&state = config.state, &semantic_maps](
                                  VSOutputAttributes::Semantic slot_semantic) -> std::string {
            const u32 slot = static_cast<u32>(slot_semantic);
            const u32 attrib = semantic_maps[slot].attribute_index;
            const u32 comp = semantic_maps[slot].component_index;
            if (attrib < state.gs_state.gs_output_attributes_count) {
                return fmt::format("vs_out_attr{}.{}", attrib, "xyzw"[comp]);
            }
            return "1.0";
        };

        out += "vec4 GetVertexQuaternion() {\n";
        out += "    return vec4(" + semantic(VSOutputAttributes::QUATERNION_X) + ", " +
               semantic(VSOutputAttributes::QUATERNION_Y) + ", " +
               semantic(VSOutputAttributes::QUATERNION_Z) + ", " +
               semantic(VSOutputAttributes::QUATERNION_W) + ");\n";
        out += "}\n\n";

        out += "void EmitVtx() {\n";
        out += "    vec4 vtx_pos = vec4(" + semantic(VSOutputAttributes::POSITION_X) + ", " +
               semantic(VSOutputAttributes::POSITION_Y) + ", " +
               semantic(VSOutputAttributes::POSITION_Z) + ", " +
               semantic(VSOutputAttributes::POSITION_W) + ");\n";
        if (extra.exact) {
            out += "    EmitPosition(vtx_pos);\n";
        } else {
            out += "    vtx_pos = SanitizeVertex(vtx_pos);\n";
            out += "    if (flip_viewport) {\n";
            out += "        vtx_pos.y = -vtx_pos.y;\n";
            out += "    }\n";
            out += PositionOutput;
            out += ShadowOutput;
        }
        if (extra.use_clip_planes && !extra.exact) {
            out += "    gl_ClipDistance[0] = -vtx_pos.z;\n"; // fixed PICA clipping plane z <= 0
            out += "    if (enable_clip1) {\n";
            out += "        gl_ClipDistance[1] = dot(clip_coef, vtx_pos);\n";
            out += "    } else {\n";
            out += "        gl_ClipDistance[1] = 0.0;\n";
            out += "    }\n\n";
            out += WidescreenClipOutput;
            out += ShadowClipOutput;
        }

        out += "    normquat = GetVertexQuaternion();\n";
        out += "    vec4 vtx_color = vec4(" + semantic(VSOutputAttributes::COLOR_R) + ", " +
               semantic(VSOutputAttributes::COLOR_G) + ", " +
               semantic(VSOutputAttributes::COLOR_B) + ", " +
               semantic(VSOutputAttributes::COLOR_A) + ");\n";
        out += "    primary_color = min(abs(vtx_color), vec4(1.0));\n\n";

        out += "    texcoord0 = vec2(" + semantic(VSOutputAttributes::TEXCOORD0_U) + ", " +
               semantic(VSOutputAttributes::TEXCOORD0_V) + ");\n";
        out += "    texcoord1 = vec2(" + semantic(VSOutputAttributes::TEXCOORD1_U) + ", " +
               semantic(VSOutputAttributes::TEXCOORD1_V) + ");\n\n";

        out += "    texcoord0_w = " + semantic(VSOutputAttributes::TEXCOORD0_W) + ";\n";
        out += "    view = vec3(" + semantic(VSOutputAttributes::VIEW_X) + ", " +
               semantic(VSOutputAttributes::VIEW_Y) + ", " + semantic(VSOutputAttributes::VIEW_Z) +
               ");\n\n";

        out += "    texcoord2 = vec2(" + semantic(VSOutputAttributes::TEXCOORD2_U) + ", " +
               semantic(VSOutputAttributes::TEXCOORD2_V) + ");\n\n";
        out += "}\n";
    }

    out += "bool exec_shader();\n\n";

    out += "\nvoid main() {\n";
    for (std::size_t i = 0; i < used_regs.size(); ++i) {
        if (used_regs[i]) {
            out += fmt::format("vs_in_reg{0} = vec4(vs_in_typed_reg{0});\n", i);
            if (True(extra.load_flags[i] & AttribLoadFlags::ZeroW)) {
                out += fmt::format("vs_in_reg{0}.w = 0;\n", i);
            }
        }
    }
    for (u32 i = 0; i < config.state.num_outputs; ++i) {
        out += fmt::format("    vs_out_attr{} = vec4(0.0, 0.0, 0.0, 1.0);\n", i);
    }
    out += "\n    exec_shader();\n    EmitVtx();\n}\n\n";

    out += program_source;

    return out;
}

static std::string GetGSCommonSource(const PicaGSConfigState& state,
                                     const ExtraFixedGSConfig& extra) {
    std::string out = GetVertexInterfaceDeclaration(true, extra.use_clip_planes,
                                                    extra.separable_shader, extra.exact);
    out += VSUniformBlockDef;
    if (extra.exact) {
        out += ExactMath;
        AddExactPosition(out, extra.use_clip_planes);
    }

    out += '\n';
    for (u32 i = 0; i < state.vs_output_attributes_count; ++i) {
        if (extra.separable_shader) {
            out += fmt::format("layout(location = {}) ", i);
        }
        out += fmt::format("in vec4 vs_out_attr{}[];\n", i);
    }

    out += R"(
struct Vertex {
)";
    out += fmt::format("    vec4 attributes[{}];\n", state.gs_output_attributes_count);
    out += "};\n\n";

    const auto semantic_maps = state.GetSemanticMaps();

    const auto semantic =
        [&state, &semantic_maps](VSOutputAttributes::Semantic slot_semantic) -> std::string {
        const u32 slot = static_cast<u32>(slot_semantic);
        const u32 attrib = semantic_maps[slot].attribute_index;
        const u32 comp = semantic_maps[slot].component_index;
        if (attrib < state.gs_output_attributes_count) {
            return fmt::format("vtx.attributes[{}].{}", attrib, "xyzw"[comp]);
        }
        return "1.0";
    };

    out += "vec4 GetVertexQuaternion(Vertex vtx) {\n";
    out += "    return vec4(" + semantic(VSOutputAttributes::QUATERNION_X) + ", " +
           semantic(VSOutputAttributes::QUATERNION_Y) + ", " +
           semantic(VSOutputAttributes::QUATERNION_Z) + ", " +
           semantic(VSOutputAttributes::QUATERNION_W) + ");\n";
    out += "}\n\n";

    out += "void EmitVtx(Vertex vtx, bool quats_opposite) {\n";
    out += "    vec4 vtx_pos = vec4(" + semantic(VSOutputAttributes::POSITION_X) + ", " +
           semantic(VSOutputAttributes::POSITION_Y) + ", " +
           semantic(VSOutputAttributes::POSITION_Z) + ", " +
           semantic(VSOutputAttributes::POSITION_W) + ");\n";
    if (extra.exact) {
        out += "    EmitPosition(vtx_pos);\n";
    } else {
        out += "    vtx_pos = SanitizeVertex(vtx_pos);\n";
        out += "    if (flip_viewport) {\n";
        out += "        vtx_pos.y = -vtx_pos.y;\n";
        out += "    }\n";
        out += PositionOutput;
        out += ShadowOutput;
    }
    if (extra.use_clip_planes && !extra.exact) {
        out += "    gl_ClipDistance[0] = -vtx_pos.z;\n"; // fixed PICA clipping plane z <= 0
        out += "    if (enable_clip1) {\n";
        out += "        gl_ClipDistance[1] = dot(clip_coef, vtx_pos);\n";
        out += "    } else {\n";
        out += "        gl_ClipDistance[1] = 0.0;\n";
        out += "    }\n\n";
        out += WidescreenClipOutput;
        out += ShadowClipOutput;
    }

    out += "    vec4 vtx_quat = GetVertexQuaternion(vtx);\n";
    out += "    normquat = mix(vtx_quat, -vtx_quat, bvec4(quats_opposite));\n\n";

    out += "    vec4 vtx_color = vec4(" + semantic(VSOutputAttributes::COLOR_R) + ", " +
           semantic(VSOutputAttributes::COLOR_G) + ", " + semantic(VSOutputAttributes::COLOR_B) +
           ", " + semantic(VSOutputAttributes::COLOR_A) + ");\n";
    out += "    primary_color = min(abs(vtx_color), vec4(1.0));\n\n";

    out += "    texcoord0 = vec2(" + semantic(VSOutputAttributes::TEXCOORD0_U) + ", " +
           semantic(VSOutputAttributes::TEXCOORD0_V) + ");\n";
    out += "    texcoord1 = vec2(" + semantic(VSOutputAttributes::TEXCOORD1_U) + ", " +
           semantic(VSOutputAttributes::TEXCOORD1_V) + ");\n\n";

    out += "    texcoord0_w = " + semantic(VSOutputAttributes::TEXCOORD0_W) + ";\n";
    out += "    view = vec3(" + semantic(VSOutputAttributes::VIEW_X) + ", " +
           semantic(VSOutputAttributes::VIEW_Y) + ", " + semantic(VSOutputAttributes::VIEW_Z) +
           ");\n\n";

    out += "    texcoord2 = vec2(" + semantic(VSOutputAttributes::TEXCOORD2_U) + ", " +
           semantic(VSOutputAttributes::TEXCOORD2_V) + ");\n\n";

    out += "    EmitVertex();\n";
    out += "}\n";

    out += R"(
bool AreQuaternionsOpposite(vec4 qa, vec4 qb) {
    return (dot(qa, qb) < 0.0);
}

void EmitPrim(Vertex vtx0, Vertex vtx1, Vertex vtx2) {
    EmitVtx(vtx0, false);
    EmitVtx(vtx1, AreQuaternionsOpposite(GetVertexQuaternion(vtx0), GetVertexQuaternion(vtx1)));
    EmitVtx(vtx2, AreQuaternionsOpposite(GetVertexQuaternion(vtx0), GetVertexQuaternion(vtx2)));
    EndPrimitive();
}
)";

    return out;
};

std::string GenerateFixedGeometryShader(const PicaFixedGSConfig& config,
                                        const ExtraFixedGSConfig& extra) {
    const bool separable_shader = extra.separable_shader;

    std::string out;
    if (separable_shader) {
        out += "#extension GL_ARB_separate_shader_objects : enable\n";
    }

    out += R"(
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;

)";

    out += GetGSCommonSource(config.state, extra);

    out += R"(
void main() {
    Vertex prim_buffer[3];
)";
    for (u32 vtx = 0; vtx < 3; ++vtx) {
        out += fmt::format("    prim_buffer[{}].attributes = vec4[{}](", vtx,
                           config.state.gs_output_attributes_count);
        for (u32 i = 0; i < config.state.vs_output_attributes_count; ++i) {
            out += fmt::format("{}vs_out_attr{}[{}]", i == 0 ? "" : ", ", i, vtx);
        }
        out += ");\n";
    }
    out += "    EmitPrim(prim_buffer[0], prim_buffer[1], prim_buffer[2]);\n";
    out += "}\n";

    return out;
}
} // namespace Pica::Shader::Generator::GLSL
