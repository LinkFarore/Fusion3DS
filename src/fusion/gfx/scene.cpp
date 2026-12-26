// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <nihstro/shader_bytecode.h>
#include "common/color.h"
#include "common/hash.h"
#include "fusion/gfx/scene.h"
#include "video_core/gpu.h"
#include "video_core/gpu_impl.h"

namespace Fusion::Scene {

namespace {

using Pica::f24;

template <typename T>
u64 HashOf(u64 seed, const T& value) {
    return Common::HashCombine(seed, Common::ComputeHash64(&value, sizeof(value)));
}

/// Leaves out what may differ between two frames of one object, like the values it is drawn with.
void MakeKeys(Draw& draw) {
    const auto& regs = draw.regs;
    const auto& pipeline = regs.pipeline;
    u64 key = Common::HashCombine(draw.vs->hash, static_cast<u64>(draw.kind));
    key = HashOf(key, regs.vs.main_offset);
    key = HashOf(key, pipeline.triangle_topology.Value());
    key = HashOf(key, regs.framebuffer.output_merger.alphablend_enable.Value());
    key = HashOf(key, regs.framebuffer.output_merger.depth_test_enable.Value());
    const auto textures = regs.texturing.GetTextures();
    for (const auto& texture : textures) {
        if (texture.enabled) {
            key = HashOf(key, texture.config.width.Value());
            key = HashOf(key, texture.config.height.Value());
            key = HashOf(key, static_cast<u32>(texture.format));
        }
    }
    draw.loose_key = HashOf(HashOf(key, pipeline.num_vertices), draw.pass);
    // What mixes its colors in another way is something else, like another filter over the picture.
    for (const auto& stage : regs.texturing.GetTevStages()) {
        draw.loose_key = HashOf(draw.loose_key, std::array{stage.sources_raw, stage.modifiers_raw,
                                                           stage.ops_raw, stage.scales_raw});
    }
    for (const auto& texture : textures) {
        if (texture.enabled) {
            key = HashOf(key, texture.config.GetPhysicalAddress());
        }
    }
    const u64 content = HashOf(HashOf(key, pipeline.num_vertices), draw.vertices.hash);
    draw.content_key =
        HashOf(HashOf(HashOf(key, pipeline.num_vertices), draw.pass), draw.vertices.hash);
    if (draw.kind != Draw::Kind::Immediate) {
        const u32 base = pipeline.vertex_attributes.GetPhysicalBaseAddress();
        key = HashOf(key, base + pipeline.vertex_offset);
        if (draw.kind == Draw::Kind::Elements) {
            key = HashOf(key, base + pipeline.index_array.offset.Value());
        }
        for (const auto& loader : pipeline.vertex_attributes.attribute_loaders) {
            if (loader.component_count != 0) {
                key = HashOf(key, base + loader.data_offset.Value());
            }
        }
    }
    // A game draws the same objects several times, like once for each eye.
    draw.object_key = HashOf(key, pipeline.num_vertices);
    draw.list_key = HashOf(key, draw.pass);
    draw.key = HashOf(draw.object_key, draw.pass);
    draw.same_key = HashOf(draw.key, draw.content_key);
    draw.any_pass_key = HashOf(draw.object_key, content);
}

/// How far apart two lists of values are, or those of them that `counts` tells to compare.
float Distance(std::span<const float> a, std::span<const float> b, const bool* counts = nullptr) {
    float sum = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (counts && !counts[i]) {
            continue;
        }
        const float difference = std::abs(a[i] - b[i]);
        if (difference > 0) {
            sum += difference / (1.0f + std::max(std::abs(a[i]), std::abs(b[i])));
        }
    }
    return std::isfinite(sum) ? sum : std::numeric_limits<float>::max();
}

constexpr u32 Registers = 96;
using Values = std::array<float, Registers * 4>;

Values ValuesOf(const Pica::Uniforms& uniforms) {
    Values values;
    for (u32 i = 0; i < values.size(); ++i) {
        values[i] = uniforms.f[i / 4][i % 4].ToFloat32();
    }
    return values;
}

/// The part of the uniforms that a draw's code reads with an index. It holds one item after
/// another, like particles or bones. The fields of an item that the code reads span the first
/// `span` registers.
struct Items {
    u32 begin = 0;
    u32 end = 0;
    u32 span = 0;
    /// Which components of the first item the code reads. The others can hold anything.
    std::array<bool, Registers * 4> read{};
    /// Which components of all uniforms the code can read.
    std::array<bool, Registers * 4> all_read{};
};

Items FindItems(const Draw& draw) {
    using nihstro::OpCode;
    std::array<bool, Registers> indexed{};
    std::array<bool, Registers> direct{};
    std::array<bool, Registers * 4> read{};
    bool any_index = false;
    Items items;
    const auto note = [&](nihstro::SourceRegister source, u32 address_register,
                          std::array<nihstro::SwizzlePattern::Selector, 4> selectors, u32 used) {
        const u32 index = static_cast<u32>(source.GetIndex());
        if (source.GetRegisterType() != nihstro::RegisterType::FloatUniform || index >= Registers) {
            return;
        }
        (address_register == 1 ? indexed : direct)[index] = true;
        auto& components = address_register == 0 ? items.all_read : read;
        for (u32 i = 0; i < 4; ++i) {
            if ((used >> i) & 1) {
                components[index * 4 + static_cast<u32>(selectors[i])] = true;
            }
        }
        any_index |= address_register != 0;
    };
    // A game often has one program for everything, so only what this draw can reach counts.
    const auto& code = draw.vs->code;
    std::vector<bool> reached(code.size());
    std::vector<u32> open{draw.regs.vs.main_offset};
    while (!open.empty()) {
        const u32 at = open.back();
        open.pop_back();
        if (at >= code.size() || reached[at]) {
            continue;
        }
        reached[at] = true;
        const nihstro::Instruction instruction{code[at]};
        const auto opcode = instruction.opcode.Value();
        const auto info = opcode.GetInfo();
        const u32 target = instruction.flow_control.dest_offset;
        const u32 length = instruction.flow_control.num_instructions;
        const auto flag = [&] {
            return draw.vs_uniforms.b[instruction.flow_control.bool_uniform_id];
        };
        bool goes_on = true;
        switch (opcode.EffectiveOpCode()) {
        case OpCode::Id::END:
            goes_on = false;
            break;
        case OpCode::Id::JMPC:
        case OpCode::Id::CALL:
        case OpCode::Id::CALLC:
        case OpCode::Id::IFC:
            open.push_back(target);
            break;
        case OpCode::Id::JMPU:
            goes_on = flag() == ((length & 1) != 0);
            if (!goes_on) {
                open.push_back(target);
            }
            break;
        case OpCode::Id::CALLU:
            if (flag()) {
                open.push_back(target);
            }
            break;
        case OpCode::Id::IFU:
            goes_on = flag();
            if (!goes_on) {
                open.push_back(target);
            }
            break;
        default:
            break;
        }
        if (goes_on) {
            open.push_back(at + 1);
        }
        const bool is_mad = info.type == OpCode::Type::MultiplyAdd;
        if (!is_mad && info.type != OpCode::Type::Arithmetic) {
            continue;
        }
        const nihstro::SwizzlePattern swizzle{
            draw.vs->swizzle[is_mad ? instruction.mad.operand_desc_id.Value()
                                    : instruction.common.operand_desc_id.Value()]};
        const std::array src1{swizzle.src1_selector_0.Value(), swizzle.src1_selector_1.Value(),
                              swizzle.src1_selector_2.Value(), swizzle.src1_selector_3.Value()};
        const std::array src2{swizzle.src2_selector_0.Value(), swizzle.src2_selector_1.Value(),
                              swizzle.src2_selector_2.Value(), swizzle.src2_selector_3.Value()};
        const std::array src3{swizzle.src3_selector_0.Value(), swizzle.src3_selector_1.Value(),
                              swizzle.src3_selector_2.Value(), swizzle.src3_selector_3.Value()};
        u32 used = 0;
        for (u32 i = 0; i < 4; ++i) {
            used |= swizzle.DestComponentEnabled(i) ? 1u << i : 0;
        }
        if (is_mad) {
            const bool inverted = opcode.EffectiveOpCode() == OpCode::Id::MADI;
            const u32 address = instruction.mad.address_register_index;
            note(instruction.mad.GetSrc1(inverted), 0, src1, used);
            note(instruction.mad.GetSrc2(inverted), inverted ? 0 : address, src2, used);
            note(instruction.mad.GetSrc3(inverted), inverted ? address : 0, src3, used);
            continue;
        }
        switch (opcode.EffectiveOpCode()) {
        case OpCode::Id::DP3:
            used = 0b0111;
            break;
        case OpCode::Id::DP4:
        case OpCode::Id::DPH:
        case OpCode::Id::DPHI:
            used = 0b1111;
            break;
        case OpCode::Id::RCP:
        case OpCode::Id::RSQ:
        case OpCode::Id::EX2:
        case OpCode::Id::LG2:
            used = 0b0001;
            break;
        case OpCode::Id::CMP:
            used = 0b0011;
            break;
        default:
            break;
        }
        const bool inverted = (info.subtype & OpCode::Info::SrcInversed) != 0;
        const u32 address = instruction.common.address_register_index;
        note(instruction.common.GetSrc1(inverted), inverted ? 0 : address, src1, used);
        if ((info.subtype & OpCode::Info::Src2) != 0) {
            note(instruction.common.GetSrc2(inverted), inverted ? address : 0, src2, used);
        }
    }
    const auto first = std::ranges::find(indexed, true);
    if (any_index) {
        items.all_read.fill(true);
    }
    if (first == indexed.end()) {
        return items;
    }
    items.begin = static_cast<u32>(first - indexed.begin());
    u32 last = items.begin;
    for (u32 i = last; i < Registers; ++i) {
        last = indexed[i] ? i : last;
    }
    items.span = last - items.begin + 1;
    std::copy_n(read.begin() + items.begin * 4, items.span * 4, items.read.begin());
    // What the code reads without an index does not belong to an item.
    items.end = static_cast<u32>(std::find(direct.begin() + items.begin, direct.end(), true) -
                                 direct.begin());
    if (items.end - items.begin < items.span) {
        items.span = 0;
    }
    return items;
}

/// One item of one draw. `draw` counts the draws of a group.
struct Item {
    u32 draw;
    u32 index;
};

struct ItemPair {
    u32 older;
    u32 newer;
};

/// The values the last draw with another program had, which the game may not have written over.
std::optional<Values> LeftBehind(const Frame& frame, u32 draw) {
    const u64 hash = frame.draws[draw].vs->hash;
    while (draw > 0) {
        if (frame.draws[--draw].vs->hash != hash) {
            return ValuesOf(frame.draws[draw].vs_uniforms);
        }
    }
    return std::nullopt;
}

/// The items of a group of draws, one after another, taking them to be `size` registers long.
/// Leaves out what an earlier draw left behind, which is the same in the next draw or in `before`.
std::vector<Item> ListItems(const std::vector<Values>& draws, const std::optional<Values>& before,
                            const Items& items, u32 size) {
    const u32 count = (items.end - items.begin) / size;
    std::vector<Item> list;
    for (u32 draw = 0; draw < draws.size(); ++draw) {
        for (u32 index = 0; index < count; ++index) {
            const auto values =
                std::span{draws[draw]}.subspan((items.begin + index * size) * 4, items.span * 4);
            const auto same_as = [&](const Values& other) {
                return Distance(values,
                                std::span{other}.subspan((items.begin + index * size) * 4,
                                                         items.span * 4),
                                items.read.data()) == 0;
            };
            if ((draw > 0 && same_as(draws[draw - 1])) ||
                (draw + 1 < draws.size() && same_as(draws[draw + 1])) ||
                (before && same_as(*before))) {
                continue;
            }
            list.push_back({draw, index});
        }
    }
    return list;
}

/// How much a difference in each component says about whether two items are the same: the more the
/// items differ in it, the less. Unrelated items end up about 1 apart.
std::vector<float> Weigh(const Items& items, std::size_t count, auto&& item) {
    std::vector<float> weights(items.span * 4);
    u32 used = 0;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        if (!items.read[i]) {
            continue;
        }
        double mean = 0;
        for (std::size_t j = 0; j < count; ++j) {
            mean += item(j)[i];
        }
        mean /= static_cast<double>(count);
        double spread = 0;
        for (std::size_t j = 0; j < count; ++j) {
            spread += std::abs(item(j)[i] - mean);
        }
        spread /= static_cast<double>(count);
        if (std::isfinite(spread) && spread > 1e-6 * (1 + std::abs(mean))) {
            weights[i] = static_cast<float>(1 / spread);
            ++used;
        }
    }
    for (float& weight : weights) {
        weight /= static_cast<float>(std::max(used, 1u));
    }
    return weights;
}

/// Pairs two lists of items without changing their order, leaving out new and ended ones.
/// Returns how far apart the pairs are, with a price for each item left out.
float Align(std::size_t older_count, std::size_t newer_count, auto&& distance,
            std::vector<ItemPair>& pairs) {
    constexpr float LeftOut = 0.3f;
    constexpr std::size_t Reach = 16;
    const std::size_t width = newer_count + 1;
    enum : u8 { Pair, OlderEnds, NewerStarts };
    std::vector<float> cost((older_count + 1) * width, std::numeric_limits<float>::infinity());
    std::vector<u8> step(cost.size());
    for (std::size_t i = 0; i <= older_count; ++i) {
        const std::size_t first = i > Reach ? i - Reach : 0;
        for (std::size_t j = first; j <= std::min(newer_count, i + Reach); ++j) {
            const std::size_t at = i * width + j;
            if (i == 0 && j == 0) {
                cost[at] = 0;
                continue;
            }
            const auto offer = [&](float price, u8 how) {
                if (price < cost[at]) {
                    cost[at] = price;
                    step[at] = how;
                }
            };
            if (i > 0 && j > 0) {
                offer(cost[at - width - 1] + distance(i - 1, j - 1), Pair);
            }
            if (i > 0) {
                offer(cost[at - width] + LeftOut, OlderEnds);
            }
            if (j > 0) {
                offer(cost[at - 1] + LeftOut, NewerStarts);
            }
        }
    }
    pairs.clear();
    if (!std::isfinite(cost.back())) {
        return cost.back();
    }
    for (std::size_t i = older_count, j = newer_count; i > 0 || j > 0;) {
        switch (step[i * width + j]) {
        case Pair:
            pairs.push_back({static_cast<u32>(--i), static_cast<u32>(--j)});
            break;
        case OlderEnds:
            --i;
            break;
        default:
            --j;
            break;
        }
    }
    return cost.back();
}

/**
 * A game can draw many particles at once from a list in the uniforms, and add new ones at its
 * front. Then every other particle moves one place on, and the last one into the next draw. Follows
 * each of them.
 */
void FollowItems(const Frame& older, const Frame& newer, Matches& matches) {
    struct Group {
        std::vector<u32> older;
        std::vector<u32> newer;
    };
    std::unordered_map<u64, Group> groups;
    for (u32 i = 0; i < older.draws.size(); ++i) {
        groups[older.draws[i].list_key].older.push_back(i);
    }
    for (u32 i = 0; i < newer.draws.size(); ++i) {
        groups[newer.draws[i].list_key].newer.push_back(i);
    }
    for (const auto& [key, group] : groups) {
        if (group.older.empty() || group.newer.empty()) {
            continue;
        }
        const Items items = FindItems(newer.draws[group.newer.front()]);
        if (items.span == 0) {
            continue;
        }
        const auto load = [](const Frame& frame, const std::vector<u32>& draws) {
            std::vector<Values> values;
            for (const u32 draw : draws) {
                values.push_back(ValuesOf(frame.draws[draw].vs_uniforms));
            }
            return values;
        };
        const auto from = load(older, group.older);
        const auto to = load(newer, group.newer);
        const auto older_before = LeftBehind(older, group.older.front());
        const auto newer_before = LeftBehind(newer, group.newer.front());

        // The code does not say how long an item is. The right length brings them closest.
        const u32 registers = items.end - items.begin;
        float best = 0.5f;
        u32 size = 0;
        std::vector<Item> from_list, to_list;
        std::vector<ItemPair> pairs;
        for (u32 length = items.span; length <= std::min(registers, items.span * 2); ++length) {
            const auto olds = ListItems(from, older_before, items, length);
            const auto news = ListItems(to, newer_before, items, length);
            if (olds.empty() || news.empty()) {
                continue;
            }
            const auto values = [&](const std::vector<Values>& draws, const Item& item) {
                return std::span{draws[item.draw]}.subspan((items.begin + item.index * length) * 4,
                                                           items.span * 4);
            };
            const auto weights = Weigh(items, olds.size() + news.size(), [&](std::size_t i) {
                return i < olds.size() ? values(from, olds[i]) : values(to, news[i - olds.size()]);
            });
            const auto distance = [&](std::size_t a, std::size_t b) {
                const auto x = values(from, olds[a]);
                const auto y = values(to, news[b]);
                float sum = 0;
                for (std::size_t i = 0; i < x.size(); ++i) {
                    if (weights[i] > 0) {
                        sum += std::abs(x[i] - y[i]) * weights[i];
                    }
                }
                return sum;
            };
            float in_place = 0;
            const std::size_t common = std::min(olds.size(), news.size());
            for (std::size_t i = 0; i < common; ++i) {
                in_place += distance(i, i);
            }
            if (in_place < 0.1f * static_cast<float>(common)) {
                continue;
            }
            std::vector<ItemPair> found;
            const float gain = 1 - Align(olds.size(), news.size(), distance, found) / in_place;
            // Bones keep their places however much they move, so most items must have moved on, and
            // most must be there again.
            u32 moved = 0;
            u32 changed = 0;
            for (const ItemPair& pair : found) {
                if (pair.newer < olds.size() && distance(pair.newer, pair.newer) > 0.2f) {
                    ++changed;
                    moved += pair.older != pair.newer;
                }
            }
            if (gain > best && moved > 0 && moved * 2 >= changed && found.size() * 2 >= common) {
                best = gain;
                size = length;
                from_list = olds;
                to_list = news;
                pairs = std::move(found);
            }
        }
        if (size == 0) {
            continue;
        }
        const auto place = [&](const Item& item) { return items.begin + item.index * size; };
        for (u32 i = 0; i < group.newer.size(); ++i) {
            const u32 draw = group.newer[i];
            const u32 other = matches.older[draw].value_or(
                group.older[std::min<std::size_t>(i, group.older.size() - 1)]);
            matches.reordered[draw] = older.draws[other].vs_uniforms;
        }
        // New items start where they are.
        for (const Item& item : to_list) {
            const u32 draw = group.newer[item.draw];
            std::copy_n(newer.draws[draw].vs_uniforms.f.begin() + place(item), size,
                        matches.reordered[draw].f.begin() + place(item));
        }
        for (const ItemPair& pair : pairs) {
            const Item& source = from_list[pair.older];
            const Item& target = to_list[pair.newer];
            std::copy_n(older.draws[group.older[source.draw]].vs_uniforms.f.begin() + place(source),
                        size,
                        matches.reordered[group.newer[target.draw]].f.begin() + place(target));
        }
    }
}

u32 BlendBytes(u32 older, u32 newer, float position) {
    u32 result = 0;
    for (u32 shift = 0; shift < 32; shift += 8) {
        const float from = static_cast<float>((older >> shift) & 0xFF);
        const float to = static_cast<float>((newer >> shift) & 0xFF);
        result |= static_cast<u32>(std::lround(from + (to - from) * position)) << shift;
    }
    return result;
}

/// Moves the colors an object is drawn with, which games change to fade things.
void BlendColors(const Pica::RegsInternal& older, Pica::RegsInternal& regs, float position) {
    const auto blend = [&](u32 from, u32& to) { to = BlendBytes(from, to, position); };
    auto& to = regs.texturing;
    const auto& from = older.texturing;
    blend(from.tev_stage0.const_color, to.tev_stage0.const_color);
    blend(from.tev_stage1.const_color, to.tev_stage1.const_color);
    blend(from.tev_stage2.const_color, to.tev_stage2.const_color);
    blend(from.tev_stage3.const_color, to.tev_stage3.const_color);
    blend(from.tev_stage4.const_color, to.tev_stage4.const_color);
    blend(from.tev_stage5.const_color, to.tev_stage5.const_color);
    blend(from.tev_combiner_buffer_color.raw, to.tev_combiner_buffer_color.raw);
    blend(from.fog_color.raw, to.fog_color.raw);
    blend(older.framebuffer.output_merger.blend_const.raw,
          regs.framebuffer.output_merger.blend_const.raw);
    const auto light = [&](const Pica::LightingRegs::LightColor& a,
                           Pica::LightingRegs::LightColor& b) {
        const auto mix = [&](u32 x, u32 y) {
            const float value = static_cast<float>(x);
            return static_cast<u32>(
                std::lround(value + (static_cast<float>(y) - value) * position));
        };
        b.r.Assign(mix(a.r, b.r));
        b.g.Assign(mix(a.g, b.g));
        b.b.Assign(mix(a.b, b.b));
    };
    light(older.lighting.global_ambient, regs.lighting.global_ambient);
    for (std::size_t i = 0; i < std::size(regs.lighting.light); ++i) {
        const auto& a = older.lighting.light[i];
        auto& b = regs.lighting.light[i];
        light(a.specular_0, b.specular_0);
        light(a.specular_1, b.specular_1);
        light(a.diffuse, b.diffuse);
        light(a.ambient, b.ambient);
    }
}

/// Things of the same shape, like the pieces of a floor. They differ in some values, like their
/// place in the world. The other values, like the camera, are the same for all of one picture.
struct Twins {
    std::vector<u32> older;
    std::vector<u32> newer;
    /// Those of the newer that were in the older picture and have not moved in the world.
    std::vector<u32> still;
    std::array<bool, Registers * 4> apart{}; ///< Which values they differ in
};

std::vector<Twins> FindTwins(const Frame& older, const std::vector<Values>& older_values,
                             const Frame& newer, const std::vector<Values>& newer_values) {
    std::unordered_map<u64, Twins> groups;
    for (u32 i = 0; i < older.draws.size(); ++i) {
        groups[older.draws[i].any_pass_key].older.push_back(i);
    }
    for (u32 i = 0; i < newer.draws.size(); ++i) {
        groups[newer.draws[i].any_pass_key].newer.push_back(i);
    }
    std::vector<Twins> result;
    for (auto& [key, twins] : groups) {
        if (twins.older.empty() || twins.newer.empty() ||
            newer.draws[twins.newer.front()].vertices.size == 0) {
            continue;
        }
        const auto compare = [&](const std::vector<u32>& draws, const std::vector<Values>& values) {
            const Values& first = values[draws.front()];
            for (const u32 draw : draws) {
                for (std::size_t i = 0; i < first.size(); ++i) {
                    twins.apart[i] |= values[draw][i] != first[i];
                }
            }
        };
        compare(twins.older, older_values);
        compare(twins.newer, newer_values);
        if (std::ranges::find(twins.apart, true) != twins.apart.end()) {
            result.push_back(std::move(twins));
        }
    }
    return result;
}

/// Pairs those that are the same in all that tells them apart. They stand still, and only the
/// camera moved.
void PairStill(std::vector<Twins>& all, const std::vector<Values>& older_values,
               const std::vector<Values>& newer_values, std::vector<bool>& taken,
               Matches& matches) {
    for (Twins& twins : all) {
        const auto place_of = [&](Values values) {
            for (std::size_t i = 0; i < values.size(); ++i) {
                values[i] = twins.apart[i] ? values[i] : 0.0f;
            }
            return Common::ComputeHash64(values.data(), sizeof(values));
        };
        // Some are drawn more than once, like for each eye. That is in the same order each time.
        std::unordered_map<u64, std::vector<u32>> places;
        for (auto it = twins.older.rbegin(); it != twins.older.rend(); ++it) {
            places[place_of(older_values[*it])].push_back(*it);
        }
        for (const u32 draw : twins.newer) {
            auto& same = places[place_of(newer_values[draw])];
            if (!same.empty()) {
                matches.older[draw] = same.back();
                taken[same.back()] = true;
                same.pop_back();
                twins.still.push_back(draw);
                ++matches.exact;
            }
        }
    }
}

/// One that was not in the picture before most likely stood there too. The camera's values from
/// one that was tell where it would have been. When one that stood still must not be moved, like at
/// a cut, the new ones must not either.
void PlaceNew(const std::vector<Twins>& all, const Frame& older, const Frame& newer,
              Matches& matches) {
    for (const Twins& twins : all) {
        const auto moves = [&](u32 draw) { return matches.blend[draw] != Matches::Blend::Nothing; };
        if (twins.still.empty() || !std::ranges::all_of(twins.still, moves)) {
            continue;
        }
        // Values that only choose the part of a texture were put right already.
        const auto corrected = std::ranges::find_if(
            twins.still, [&](u32 draw) { return matches.reordered.contains(draw); });
        const Pica::Uniforms& camera =
            corrected != twins.still.end()
                ? matches.reordered.at(*corrected)
                : older.draws[*matches.older[twins.still.front()]].vs_uniforms;
        for (const u32 draw : twins.newer) {
            if (moves(draw)) {
                continue;
            }
            Pica::Uniforms uniforms = camera;
            for (u32 i = 0; i < twins.apart.size(); ++i) {
                if (twins.apart[i]) {
                    uniforms.f[i / 4][i % 4] = newer.draws[draw].vs_uniforms.f[i / 4][i % 4];
                }
            }
            matches.older[draw].reset();
            matches.reordered.insert_or_assign(draw, uniforms);
            matches.blend[draw] = Matches::Blend::Values;
        }
    }
}

} // namespace

Matches Match(const Frame& older, const Frame& newer, MotionCheck& motion) {
    Matches matches;
    matches.older.resize(newer.draws.size());
    std::vector<bool> taken(older.draws.size());
    const auto values_of = [](const Frame& frame) {
        std::vector<Values> values;
        for (const Draw& draw : frame.draws) {
            values.push_back(ValuesOf(draw.vs_uniforms));
        }
        return values;
    };
    const auto older_values = values_of(older);
    const auto newer_values = values_of(newer);
    auto twins = FindTwins(older, older_values, newer, newer_values);
    PairStill(twins, older_values, newer_values, taken, matches);

    std::unordered_map<u64, Items> known_items;
    const auto items_of = [&](const Draw& draw) -> const Items& {
        const u64 id = HashOf(HashOf(draw.vs->hash, draw.regs.vs.main_offset), draw.vs_uniforms.b);
        const auto [found, is_new] = known_items.try_emplace(id);
        if (is_new) {
            found->second = FindItems(draw);
        }
        return found->second;
    };

    // A list found at the same place in both pictures is the same one, even if it grew, like text
    // that is being typed. It must not be taken for another list that is as long.
    std::unordered_set<u64> older_lists;
    std::unordered_set<u64> newer_lists;
    for (const Draw& draw : older.draws) {
        older_lists.insert(draw.list_key);
    }
    for (const Draw& draw : newer.draws) {
        newer_lists.insert(draw.list_key);
    }

    // Objects drawn alike are told apart by how little their values changed.
    const auto pass = [&](std::initializer_list<u64 Draw::*> keys) {
        struct Pair {
            float distance;
            u32 older;
            u32 newer;
        };
        std::vector<Pair> pairs;
        float penalty = 0;
        for (const auto key : keys) {
            const bool loose = key == &Draw::loose_key;
            const bool other_passes = key == &Draw::any_pass_key;
            std::unordered_map<u64, std::vector<u32>> candidates;
            for (u32 i = 0; i < older.draws.size(); ++i) {
                if (!taken[i] && !(loose && newer_lists.contains(older.draws[i].list_key))) {
                    candidates[older.draws[i].*key].push_back(i);
                }
            }
            // Alike objects are mostly drawn in the same order as before.
            constexpr float OrderWeight = 0.05f;
            std::unordered_map<u64, u32> seen;
            for (u32 i = 0; i < newer.draws.size(); ++i) {
                const auto found = candidates.find(newer.draws[i].*key);
                if (matches.older[i] || found == candidates.end() ||
                    (loose && older_lists.contains(newer.draws[i].list_key))) {
                    continue;
                }
                const u32 order = seen[newer.draws[i].*key]++;
                const Values& values = newer_values[i];
                // Uniforms the code does not read can hold what another draw left behind.
                const Items& items = items_of(newer.draws[i]);
                for (u32 other = 0; other < found->second.size(); ++other) {
                    const u32 candidate = found->second[other];
                    if (other_passes && older.draws[candidate].pass == newer.draws[i].pass) {
                        continue; // Compared already
                    }
                    const float moved =
                        std::abs(static_cast<float>(other) - static_cast<float>(order));
                    pairs.push_back(
                        {Distance(older_values[candidate], values, items.all_read.data()) +
                             moved * OrderWeight + penalty,
                         candidate, i});
                }
            }
            // An earlier key says more.
            constexpr float KeyWeight = 0.5f;
            penalty += KeyWeight;
        }
        std::ranges::stable_sort(pairs, {}, &Pair::distance);
        u32 found = 0;
        for (const Pair& pair : pairs) {
            if (!taken[pair.older] && !matches.older[pair.newer]) {
                taken[pair.older] = true;
                matches.older[pair.newer] = pair.older;
                ++found;
            }
        }
        return found;
    };
    // Text and the like can be the same in another place of memory, with something else in its old
    // one. But two objects can also have the same shape, and then the place tells them apart.
    // Some games change the target for each object. Then one object less moves all passes after it,
    // and what is in the same pass can be another object of the same shape.
    matches.exact += pass({&Draw::same_key, &Draw::any_pass_key});
    matches.exact += pass({&Draw::content_key, &Draw::key});
    // The passes after one that only one of the pictures has count differently.
    matches.exact += pass({&Draw::object_key});
    matches.loose = pass({&Draw::loose_key});
    FollowItems(older, newer, matches);
    motion.Run(older, newer, matches);
    PlaceNew(twins, older, newer, matches);
    return matches;
}

namespace {

/// Loads lookup tables, noting only those that change. Sending a table to the graphics card is
/// slow.
void LoadTables(Pica::PicaCore& pica, const Tables& tables) {
    for (u32 i = 0; i < pica.lighting.luts.size(); ++i) {
        const auto& from = tables.lighting.luts[i];
        auto& to = pica.lighting.luts[i];
        if (std::memcmp(&to, &from, sizeof(to)) != 0) {
            to = from;
            pica.lighting.lut_dirty |= 1u << i;
        }
    }
    if (std::memcmp(&pica.fog.lut, &tables.fog.lut, sizeof(pica.fog.lut)) != 0) {
        pica.fog.lut = tables.fog.lut;
        pica.fog.lut_dirty = true;
    }
    if (std::memcmp(&pica.proctex, &tables.proctex,
                    offsetof(Pica::PicaCore::ProcTex, table_dirty)) != 0) {
        pica.proctex = tables.proctex;
        pica.proctex.table_dirty = Pica::PicaCore::ProcTex::TableAllDirty;
    }
}

} // namespace

namespace {

struct Area {
    PAddr begin;
    PAddr end;

    bool Holds(PAddr address) const {
        return address >= begin && address < end;
    }
    bool Meets(const Area& other) const {
        return begin < other.end && other.begin < end;
    }
};

Area OutputOf(const Pica::DisplayTransferConfig& transfer) {
    const PAddr begin = transfer.GetPhysicalOutputAddress();
    if (transfer.is_texture_copy) {
        return {begin, begin + transfer.texture_copy.size};
    }
    u32 size = transfer.output_width * transfer.output_height *
               Pica::BytesPerPixel(transfer.output_format);
    if (transfer.scaling != Pica::DisplayTransferConfig::NoScale) {
        size /= transfer.scaling == Pica::DisplayTransferConfig::ScaleXY ? 4 : 2;
    }
    return {begin, begin + size};
}

/// The memory a step writes to, without depth.
Area OutputOf(const Frame& frame, const Step& step) {
    switch (step.kind) {
    case Step::Kind::Fill:
        return {step.fill.GetStartAddress(), step.fill.GetEndAddress()};
    case Step::Kind::Transfer:
        return OutputOf(step.transfer);
    default: {
        const auto& target = frame.draws[step.draw].regs.framebuffer.framebuffer;
        const PAddr begin = target.GetColorBufferPhysicalAddress();
        return {begin, begin + target.GetWidth() * target.GetHeight() *
                                   Pica::FramebufferRegs::BytesPerColorPixel(target.color_format)};
    }
    }
}

} // namespace

bool Holds(const Pica::DisplayTransferConfig& transfer, PAddr address) {
    return OutputOf(transfer).Holds(address);
}

std::optional<std::vector<bool>> StepsToRepeat(const Frame& frame) {
    std::vector<Area> outputs;
    for (const Step& step : frame.steps) {
        const Area output = OutputOf(frame, step);
        // Most draws go where the one before went.
        if (outputs.empty() || outputs.back().begin != output.begin ||
            outputs.back().end != output.end) {
            outputs.push_back(output);
        }
    }
    std::vector<bool> repeat(frame.steps.size(), true);
    std::vector<Area> drawn;
    std::unordered_set<PAddr> used;
    const auto was_drawn = [&](PAddr address) {
        return std::ranges::any_of(drawn, [&](const Area& area) { return area.Holds(address); });
    };
    const auto use = [&](PAddr address) {
        if (!used.contains(address) && !was_drawn(address)) {
            used.insert(address);
        }
    };
    for (std::size_t i = 0; i < frame.steps.size(); ++i) {
        const Step& step = frame.steps[i];
        const Area output = OutputOf(frame, step);
        if (step.kind == Step::Kind::Transfer) {
            const PAddr source = step.transfer.GetPhysicalInputAddress();
            const auto writers = std::ranges::count_if(
                outputs, [&](const Area& area) { return area.Meets(output); });
            // The copy of something an earlier frame drew is still there, while the source may not
            // be.
            if (writers == 1 && !was_drawn(source)) {
                repeat[i] = false;
            } else {
                use(source);
            }
        } else if (step.kind == Step::Kind::Draw) {
            for (const auto& texture : frame.draws[step.draw].regs.texturing.GetTextures()) {
                if (texture.enabled) {
                    use(texture.config.GetPhysicalAddress());
                }
            }
        }
        if (std::ranges::any_of(used, [&](PAddr address) { return output.Holds(address); })) {
            return std::nullopt;
        }
        if (drawn.empty() || drawn.back().begin != output.begin || drawn.back().end != output.end) {
            drawn.push_back(output);
        }
    }
    return repeat;
}

Recorder::Recorder(VideoCore::GPU& gpu_) : gpu{gpu_}, current{std::make_shared<Frame>()} {
    gpu.SetSceneRecorder(this);
}

Recorder::~Recorder() {
    gpu.SetSceneRecorder(nullptr);
}

std::shared_ptr<const Program> Recorder::Share(Pica::ShaderSetup& setup,
                                               std::shared_ptr<const Program>& last) {
    const u64 hash = Common::HashCombine(setup.GetProgramCodeHash(), setup.GetSwizzleDataHash());
    if (!last || last->hash != hash) {
        last = std::make_shared<const Program>(
            Program{setup.GetProgramCode(), setup.GetSwizzleData(), setup.GetBiggestProgramSize(),
                    setup.GetBiggestSwizzleSize(), hash});
    }
    return last;
}

void Recorder::LimitSteps() {
    constexpr std::size_t MaxSteps = 8192;
    if (current->steps.size() >= MaxSteps) {
        *current = {};
        incomplete = true;
    }
}

void Recorder::OnDraw(Pica::PicaCore& pica, Draw::Kind kind) {
    if (replaying) {
        return;
    }
    LimitSteps();
    // The tables hold flags that say what changed since they were last used, which do not matter
    // here.
    if (!last_tables ||
        std::memcmp(&last_tables->lighting.luts, &pica.lighting.luts, sizeof(pica.lighting.luts)) ||
        std::memcmp(&last_tables->fog.lut, &pica.fog.lut, sizeof(pica.fog.lut)) ||
        std::memcmp(&last_tables->proctex, &pica.proctex,
                    offsetof(Pica::PicaCore::ProcTex, table_dirty))) {
        last_tables = std::make_shared<const Tables>(Tables{pica.lighting, pica.proctex, pica.fog});
    }
    Draw& draw = current->draws.emplace_back();
    draw.regs = pica.regs.internal;
    draw.vs = Share(pica.vs_setup, last_vs);
    draw.gs = Share(pica.gs_setup, last_gs);
    draw.tables = last_tables;
    draw.vs_uniforms = pica.vs_setup.uniforms;
    draw.gs_uniforms = pica.gs_setup.uniforms;
    draw.default_attributes = pica.input_default_attributes;
    draw.immediate = pica.immediate;
    draw.kind = kind;
    if (current->draws.size() > 1) {
        const Draw& last = current->draws[current->draws.size() - 2];
        const bool same_target =
            current->steps.back().kind == Step::Kind::Draw &&
            last.regs.framebuffer.framebuffer.GetColorBufferPhysicalAddress() ==
                draw.regs.framebuffer.framebuffer.GetColorBufferPhysicalAddress() &&
            last.regs.framebuffer.framebuffer.GetDepthBufferPhysicalAddress() ==
                draw.regs.framebuffer.framebuffer.GetDepthBufferPhysicalAddress();
        draw.pass = last.pass + (same_target ? 0 : 1);
    }
    KeepVertices(draw);
    MakeKeys(draw);
    current->steps.push_back(
        {.kind = Step::Kind::Draw, .draw = static_cast<u32>(current->draws.size() - 1)});
}

void Recorder::KeepVertices(Draw& draw) {
    // More than a game can draw in one picture. It would mean that something is wrong.
    constexpr u32 MostBytes = 32 * 1024 * 1024;
    const auto& pipeline = draw.regs.pipeline;
    if (draw.kind == Draw::Kind::Immediate || pipeline.num_vertices == 0) {
        return;
    }
    auto& memory = gpu.impl->memory;
    auto& data = current->data;
    const PAddr base = pipeline.vertex_attributes.GetPhysicalBaseAddress();
    const auto keep = [&](PAddr address, u32 size) {
        const auto source = memory.GetPhysicalRef(address);
        if (!source || source.GetSize() < size || data.size() + size > MostBytes) {
            return false;
        }
        data.insert(data.end(), source.GetPtr(), source.GetPtr() + size);
        return true;
    };
    Vertices vertices;
    vertices.first = pipeline.vertex_offset;
    vertices.count = pipeline.num_vertices;
    vertices.indices = static_cast<u32>(data.size());
    if (draw.kind == Draw::Kind::Elements) {
        const bool wide = pipeline.index_array.format != 0;
        vertices.index_size = pipeline.num_vertices * (wide ? 2 : 1);
        if (pipeline.num_vertices > MostBytes ||
            !keep(base + pipeline.index_array.offset, vertices.index_size)) {
            return;
        }
        u32 lowest = 0xFFFF;
        u32 highest = 0;
        const u8* const indices = data.data() + vertices.indices;
        for (u32 i = 0; i < pipeline.num_vertices; ++i) {
            u16 index = indices[i];
            if (wide) {
                std::memcpy(&index, indices + i * 2, sizeof(index));
            }
            lowest = std::min<u32>(lowest, index);
            highest = std::max<u32>(highest, index);
        }
        vertices.first = lowest;
        vertices.count = highest - lowest + 1;
    }
    vertices.begin = static_cast<u32>(data.size());
    for (std::size_t i = 0; i < vertices.loaders.size(); ++i) {
        const auto& loader = pipeline.vertex_attributes.attribute_loaders[i];
        vertices.loaders[i] = static_cast<u32>(data.size()) - vertices.begin;
        if (loader.component_count != 0 && loader.byte_count != 0 &&
            (vertices.count > MostBytes / loader.byte_count ||
             !keep(base + loader.data_offset + loader.byte_count * vertices.first,
                   loader.byte_count * vertices.count))) {
            return;
        }
    }
    vertices.size = static_cast<u32>(data.size()) - vertices.begin;
    vertices.hash = Common::HashCombine(
        Common::ComputeHash64(data.data() + vertices.begin, vertices.size),
        Common::ComputeHash64(data.data() + vertices.indices, vertices.index_size));
    draw.vertices = vertices;
}

void Recorder::OnFill(const Pica::MemoryFillConfig& config) {
    if (!replaying) {
        LimitSteps();
        current->steps.push_back({.kind = Step::Kind::Fill, .fill = config});
    }
}

void Recorder::OnShow(PAddr address) {
    if (std::ranges::find(shown, address) == shown.end()) {
        shown[next_shown] = address;
        next_shown = (next_shown + 1) % shown.size();
    }
}

void Recorder::OnTransfer(const Pica::DisplayTransferConfig& config) {
    if (replaying) {
        return;
    }
    LimitSteps();
    current->steps.push_back({.kind = Step::Kind::Transfer, .transfer = config});
    if (config.is_texture_copy ||
        std::ranges::none_of(shown, [&](PAddr address) { return Holds(config, address); })) {
        return;
    }
    const auto frame = std::exchange(current, std::make_shared<Frame>());
    if (!std::exchange(incomplete, false) && on_frame) {
        on_frame(frame);
    }
}

Picture Recorder::ReadPicture(const Frame& frame) const {
    const auto& config = frame.steps.back().transfer;
    // The screens stand on their side: a line of memory is a column of the picture.
    Picture picture;
    picture.width = config.output_height;
    picture.height = config.output_width;
    if (config.scaling != Pica::DisplayTransferConfig::NoScale) {
        picture.height /= 2;
    }
    if (config.scaling == Pica::DisplayTransferConfig::ScaleXY) {
        picture.width /= 2;
    }
    picture.pixels.resize(picture.width * picture.height * 4);
    const u32 size = Pica::BytesPerPixel(config.output_format);
    const u8* memory = gpu.impl->memory.GetPhysicalPointer(config.GetPhysicalOutputAddress());
    for (u32 x = 0; x < picture.width; ++x) {
        for (u32 y = 0; y < picture.height; ++y) {
            const u8* pixel = memory + (x * picture.height + (picture.height - 1 - y)) * size;
            const Common::Vec4<u8> color = [&] {
                switch (config.output_format) {
                case Pica::PixelFormat::RGBA8:
                    return Common::Color::DecodeRGBA8(pixel);
                case Pica::PixelFormat::RGB8:
                    return Common::Color::DecodeRGB8(pixel);
                case Pica::PixelFormat::RGB565:
                    return Common::Color::DecodeRGB565(pixel);
                case Pica::PixelFormat::RGB5A1:
                    return Common::Color::DecodeRGB5A1(pixel);
                default:
                    return Common::Color::DecodeRGBA4(pixel);
                }
            }();
            u8* out = picture.pixels.data() + (y * picture.width + x) * 4;
            std::memcpy(out, color.AsArray(), 3);
            out[3] = 255;
        }
    }
    return picture;
}

void Recorder::Replay(const Frame& older_frame, const Draw& older,
                      const Pica::Uniforms& older_uniforms, const Frame& frame, const Draw& draw,
                      Matches::Blend blend, float position) {
    auto& pica = gpu.PicaCore();
    const auto load = [](Pica::ShaderSetup& setup, const Program& program,
                         const Pica::Uniforms& values) {
        if (Common::HashCombine(setup.GetProgramCodeHash(), setup.GetSwizzleDataHash()) !=
            program.hash) {
            setup.UpdateProgramCode(program.code, program.code_size);
            setup.UpdateSwizzleData(program.swizzle, program.swizzle_size);
        }
        setup.uniforms = values;
        setup.uniforms_dirty = true;
    };
    const bool moves = blend != Matches::Blend::Nothing && position < 1.0f;
    pica.regs.internal = draw.regs;
    pica.input_default_attributes = draw.default_attributes;
    if (moves) {
        BlendColors(older.regs, pica.regs.internal, position);
        for (std::size_t i = 0; i < draw.default_attributes.size(); ++i) {
            pica.input_default_attributes[i] =
                Between(older.default_attributes[i], draw.default_attributes[i], position);
        }
    }
    load(pica.vs_setup, *draw.vs,
         moves ? Between(older_uniforms, draw.vs_uniforms, position) : draw.vs_uniforms);
    load(pica.gs_setup, *draw.gs, draw.gs_uniforms);
    if (loaded_tables != draw.tables.get()) {
        loaded_tables = draw.tables.get();
        LoadTables(pica, *loaded_tables);
    }
    pica.immediate = draw.immediate;
    pica.dirty_regs.SetAllDirty();

    // The vertices are read from the game's memory, which gets back what it held afterwards.
    std::vector<u8> blended;
    if (moves && blend == Matches::Blend::Everything && draw.vertices.size != 0) {
        blended = BlendVertices(older_frame, older, frame, draw, position);
    }
    struct Replaced {
        u8* at;
        std::vector<u8> held;
    };
    std::vector<Replaced> replaced;
    const auto place = [&](PAddr address, const u8* from, u32 size) {
        u8* const at = gpu.impl->memory.GetPhysicalPointer(address);
        if (size != 0 && std::memcmp(at, from, size) != 0) {
            replaced.push_back({at, {at, at + size}});
            std::memcpy(at, from, size);
        }
    };
    if (draw.vertices.size != 0) {
        const auto& pipeline = draw.regs.pipeline;
        const PAddr base = pipeline.vertex_attributes.GetPhysicalBaseAddress();
        const u8* const vertices =
            blended.empty() ? frame.data.data() + draw.vertices.begin : blended.data();
        place(base + pipeline.index_array.offset, frame.data.data() + draw.vertices.indices,
              draw.vertices.index_size);
        for (std::size_t i = 0; i < draw.vertices.loaders.size(); ++i) {
            const auto& loader = pipeline.vertex_attributes.attribute_loaders[i];
            if (loader.component_count != 0) {
                place(base + loader.data_offset + loader.byte_count * draw.vertices.first,
                      vertices + draw.vertices.loaders[i], loader.byte_count * draw.vertices.count);
            }
        }
    }
    pica.DrawRecorded(draw.kind == Draw::Kind::Immediate, draw.kind == Draw::Kind::Elements);
    for (auto it = replaced.rbegin(); it != replaced.rend(); ++it) {
        std::memcpy(it->at, it->held.data(), it->held.size());
    }
}

void Recorder::DrawBetween(const Frame& older, const Frame& newer, const Matches& matches,
                           float position) {
    auto& pica = gpu.PicaCore();
    // What the game set up stays as it left it.
    const auto regs = pica.regs;
    const auto vs_setup = pica.vs_setup;
    const auto gs_setup = pica.gs_setup;
    const Tables tables{pica.lighting, pica.proctex, pica.fog};
    const auto defaults = pica.input_default_attributes;
    const auto immediate = pica.immediate;
    const auto repeat = StepsToRepeat(newer);
    replaying = true;
    for (std::size_t i = 0; i < newer.steps.size(); ++i) {
        if (repeat && !(*repeat)[i]) {
            continue;
        }
        const Step& step = newer.steps[i];
        switch (step.kind) {
        case Step::Kind::Fill:
            gpu.ReplayFill(step.fill);
            break;
        case Step::Kind::Transfer:
            gpu.ReplayTransfer(step.transfer);
            break;
        case Step::Kind::Draw: {
            const Draw& draw = newer.draws[step.draw];
            const auto& match = matches.older[step.draw];
            const auto reordered = matches.reordered.find(step.draw);
            const Draw& before = match ? older.draws[*match] : draw;
            Replay(match ? older : newer, before,
                   reordered != matches.reordered.end() ? reordered->second : before.vs_uniforms,
                   newer, draw, matches.blend[step.draw], position);
            break;
        }
        }
    }
    replaying = false;
    pica.regs = regs;
    pica.vs_setup = vs_setup;
    pica.gs_setup = gs_setup;
    LoadTables(pica, tables);
    loaded_tables = nullptr;
    pica.input_default_attributes = defaults;
    pica.immediate = immediate;
    pica.dirty_regs.SetAllDirty();
}

} // namespace Fusion::Scene
