// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>

#include "common/hash.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/memory.h"
#include "core/perf_stats.h"
#include "fusion/gfx/exact_position.h"
#include "video_core/pica/output_vertex.h"
#include "video_core/pica/pica_core.h"
#include "video_core/pica/shader_unit.h"
#include "video_core/renderer_vulkan/vk_exact_check.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_processor_first.h"
#include "video_core/renderer_vulkan/vk_rasterizer.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/shader/shader.h"

namespace Vulkan {

ProcessorFirstTest processor_first_test;

using Pica::f24;
using VideoCore::RasterizerAccelerated;

bool RasterizerVulkan::HasProcessorFirst(const Instance& instance, Scheduler& scheduler) {
    if (!Settings::values.processor_first) {
        return false;
    }
    // The interpreter adds in another order than the JIT.
    if (!Settings::values.use_hw_shader || !Settings::values.use_shader_jit) {
        LOG_WARNING(Render_Vulkan, "Fewer freezes needs the hardware shader and the shader JIT");
        return false;
    }
    const bool is_exact =
        processor_first_test.is_careless || HasExactPositions(instance, scheduler.submit_mutex);
    LOG_INFO(Render_Vulkan, "Fewer freezes: the graphics card is {}",
             is_exact ? "exact enough" : "not exact enough, so nothing changes");
    return is_exact;
}

void RasterizerVulkan::ChoosePipeline(bool is_indexed) {
    const auto& choice = processor_first_test.choice;
    chosen_pipeline = pipeline_cache.Find(pipeline_info);
    is_quickly_built = false;
    // Both are always asked for, so that the driver begins with both.
    const bool is_built =
        chosen_pipeline->IsDone() || chosen_pipeline->TryBuild(Common::BuildPriority::Soon);
    const bool has_shadow = IsShadowBuilt();
    if (is_built && has_shadow && !choice) {
        return;
    }
    // NVIDIA's driver has the next pipeline at once if only its other states are new. That does not
    // help when it is the one of the shadow that is missing.
    const bool is_nvidia = instance.GetDriverID() == vk::DriverId::eNvidiaProprietary ||
                           processor_first_test.is_like_nvidia;
    if (!choice && is_nvidia && has_shadow &&
        pipeline_cache.HasBuiltWithSameShaders(*chosen_pipeline)) {
        is_quickly_built = true;
        return;
    }
    if (!CanShade() || (choice && !choice())) {
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    if (!ShadeDraw(is_indexed)) {
        return;
    }
    Core::PerfStats::AddProcessorDraw(std::chrono::steady_clock::now() - start);

    is_from_processor = true;
    card_layout = pipeline_info.state.vertex_layout;
    pipeline_info.state.vertex_layout = software_layout;
    pipeline_cache.UseTrivialVertexShader();
    pipeline_cache.UseTrivialGeometryShader();
    chosen_pipeline = pipeline_cache.Find(pipeline_info, false);
}

bool RasterizerVulkan::IsShadowBuilt() {
    if (!shadow_caster || !KeepsShadows(*shadow_caster)) {
        return true;
    }
    // Otherwise the shadow would be there while the processor makes the draw, and go when the card
    // takes over.
    const u64 key = Common::HashCombine(reinterpret_cast<std::uintptr_t>(chosen_pipeline),
                                        static_cast<u64>(shadow_caster->has_holes));
    if (built_shadows.contains(key)) {
        return true;
    }
    const auto bindings = pipeline_cache.GetBindings();
    PipelineInfo info{};
    pipeline_cache.SetBindings(PrepareShadow(*shadow_caster, info));
    GraphicsPipeline* const pipeline = pipeline_cache.Find(info);
    pipeline_cache.SetBindings(bindings);
    if (!pipeline->IsDone() && !pipeline->TryBuild(Common::BuildPriority::Soon)) {
        return false;
    }
    built_shadows.insert(key);
    return true;
}

bool RasterizerVulkan::CanShade() {
    // Without the barycentric extension, lit draws need a geometry shader. It looks at the three
    // quaternions of a triangle together, and the small pipeline has none.
    const bool has_geometry_shader = !regs.lighting.disable && instance.UseGeometryShaders() &&
                                     !instance.IsFragmentShaderBarycentricSupported();
    constexpr u32 MostVertices = 65536;
    if (has_geometry_shader || regs.framebuffer.IsShadowRendering() ||
        vertex_info.vs_input_index_max - vertex_info.vs_input_index_min >= MostVertices) {
        return false;
    }
    auto& setup = pica.vs_setup;
    const u32 entry = regs.vs.main_offset;
    u16 switches = 0;
    for (std::size_t i = 0; i < setup.uniforms.b.size(); ++i) {
        switches |= static_cast<u16>(setup.uniforms.b[i] ? 1 << i : 0);
    }
    const u64 key = Common::HashCombine(setup.GetProgramCodeHash(), setup.GetSwizzleDataHash(),
                                        u64{entry} | u64{switches} << 32);
    const auto [exact, is_new] = exact_outputs.try_emplace(key);
    if (is_new) {
        exact->second =
            Fusion::ExactOutputs(setup.GetProgramCode(), setup.GetSwizzleData(), entry, switches);
    }
    return exact->second && Fusion::IsPositionExact(regs, *exact->second);
}

bool RasterizerVulkan::ShadeDraw(bool is_indexed) {
    // Reads what the graphics card would read, in the same layout.
    const VertexLayout& layout = pipeline_info.state.vertex_layout;
    const auto& vertex_attributes = regs.pipeline.vertex_attributes;
    const u32 first = vertex_info.vs_input_index_min;
    const u32 vertex_count = vertex_info.vs_input_index_max - first + 1;
    const PAddr base_address = vertex_attributes.GetPhysicalBaseAddress();
    std::array<const u8*, 16> sources{};
    std::array<u32, 16> strides{};
    std::size_t binding_count = 0;
    for (const auto& loader : vertex_attributes.attribute_loaders) {
        if (loader.component_count == 0 || loader.byte_count == 0) {
            continue;
        }
        const MemoryRef ref =
            memory.GetPhysicalRef(base_address + loader.data_offset + first * loader.byte_count);
        if (ref.GetSize() < loader.byte_count * vertex_count) {
            return false;
        }
        sources[binding_count] = ref.GetPtr();
        strides[binding_count++] = loader.byte_count;
    }

    for (u32 i = 0; i < layout.attribute_count; ++i) {
        const VertexAttribute& attribute = layout.attributes[i];
        if (attribute.binding == binding_count) {
            continue;
        }
        // The card takes the rest of the last vertex from what comes next in the stream buffer.
        const u32 bytes = attribute.size * Pica::PipelineRegs::GetFormatBytes(attribute.type);
        if (attribute.offset + bytes > strides[attribute.binding]) {
            return false;
        }
    }

    // What all vertices have in common, as SetupFixedAttribs puts it into the last binding
    Pica::ShaderUnit start;
    const Common::Vec4<f24> nothing{f24::Zero(), f24::Zero(), f24::Zero(), f24::One()};
    start.input.fill(nothing);
    start.temporary.fill(nothing);
    start.output[0].fill(nothing);
    u32 fixed_offset = sizeof(Common::Vec4f);
    for (u32 i = 0; i < 16; ++i) {
        if (!vertex_attributes.IsDefaultAttribute(i)) {
            continue;
        }
        const u32 reg = regs.vs.GetRegisterForAttribute(i);
        const VertexAttribute& attribute = layout.attributes[reg];
        if (attribute.binding == binding_count && attribute.offset == fixed_offset) {
            start.input[reg] = pica.input_default_attributes[i];
            fixed_offset += sizeof(Common::Vec4f);
        }
    }

    std::vector<bool> is_used(vertex_count, !is_indexed);
    if (is_indexed) {
        const auto indices = pica.Indices();
        const bool is_u16 = regs.pipeline.index_array.format != 0;
        for (u32 i = 0; i < regs.pipeline.num_vertices; ++i) {
            u16 index = 0;
            if (is_u16) {
                std::memcpy(&index, indices.data() + i * sizeof(u16), sizeof(u16));
            } else {
                index = indices[i];
            }
            is_used[index - first] = true;
        }
    }

    const u32 size = vertex_count * sizeof(HardwareVertex);
    const auto [buffer, offset, _] = stream_buffer.Map(size, sizeof(HardwareVertex));
    Pica::ShaderEngine& engine = pica.GetShaderEngine();
    engine.SetupBatch(pica.vs_setup, regs.vs.main_offset);
    for (u32 vertex = 0; vertex < vertex_count; ++vertex) {
        HardwareVertex result{};
        if (is_used[vertex]) {
            Pica::ShaderUnit unit = start;
            for (u32 i = 0; i < layout.attribute_count; ++i) {
                const VertexAttribute& attribute = layout.attributes[i];
                if (attribute.binding == binding_count) {
                    continue;
                }
                unit.input[attribute.location] =
                    LoadAttribute(instance, attribute.type, attribute.size,
                                  sources[attribute.binding] + vertex * strides[attribute.binding] +
                                      attribute.offset);
            }
            engine.Run(pica.vs_setup, unit);
            Pica::AttributeBuffer output{};
            unit.WriteOutput(regs.vs, output);
            result = HardwareVertex{Pica::OutputVertex{regs.rasterizer, output}, false};
        }
        std::memcpy(buffer + vertex * sizeof(HardwareVertex), &result, sizeof(result));
    }
    stream_buffer.Commit(size);
    binding_offsets[0] = static_cast<u32>(offset);
    return true;
}

} // namespace Vulkan
