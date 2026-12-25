// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include "common/settings.h"
#include "core/3ds.h"
#include "fusion/gfx/widescreen.h"
#include "video_core/pica/pica_core.h"

namespace Fusion {

bool Widescreen::HasScene(PAddr target) const {
    return std::ranges::find(scenes, target) != scenes.end();
}

void Widescreen::OnTransfer(PAddr address) {
    std::ranges::replace(scenes, address, PAddr{});
}

void Widescreen::AddScene(PAddr target) {
    if (!HasScene(target)) {
        scenes[next_scene] = target;
        next_scene = (next_scene + 1) % scenes.size();
    }
}

Widescreen::Texture* Widescreen::FindTexture(PAddr address) {
    const auto it = std::ranges::find(textures, address, &Texture::address);
    return address != 0 && it != textures.end() ? &*it : nullptr;
}

Widescreen::Fit Widescreen::FitFor(Pica::PicaCore& pica, bool is_indexed) {
    const float scale = static_cast<float>(Core::kScreenTopWidth) /
                        static_cast<float>(Settings::GetTopScreenWidth());
    kind = Kind::Other;
    if (scale == 1.0f && !Settings::HasSceneEffects() && !Settings::values.smooth_models) {
        return {};
    }
    const Fit fit = LookAt(pica, is_indexed, scale);
    return scale == 1.0f ? Fit{} : fit;
}

Widescreen::Fit Widescreen::LookAt(Pica::PicaCore& pica, bool is_indexed, float scale) {
    using Pica::f24;
    // A game that shows only flat things for a while has no scene.
    constexpr u64 SceneLasts = 10;
    const auto& regs = pica.regs.internal;
    const u32 count = regs.pipeline.num_vertices;
    if (count == 0) {
        return {};
    }
    // The top screen's picture stands on its side. Games that smooth edges draw it twice as large.
    const float half_width = f24::FromRaw(regs.rasterizer.viewport_size_x).ToFloat32();
    const float half_length = f24::FromRaw(regs.rasterizer.viewport_size_y).ToFloat32();
    const bool is_picture = half_length == 200.0f || half_length == 400.0f;
    if (!is_picture && (half_length == 160.0f || half_length <= half_width)) {
        return {};
    }
    const PAddr target = regs.framebuffer.framebuffer.GetColorBufferPhysicalAddress();
    Texture* const texture = is_picture ? nullptr : FindTexture(target);
    const bool fills_picture = texture != nullptr && texture->filled_picture != 0 &&
                               refresh - texture->filled_picture <= SceneLasts;
    // What a geometry shader makes of the vertices is not known here. It is mostly a part of the
    // scene, like smoke.
    if (regs.pipeline.use_gs == Pica::PipelineRegs::UseGS::Yes) {
        return {HasScene(target) && (is_picture || fills_picture) ? scale : 1.0f};
    }

    // Of a texture that may never fill the picture it is enough to know if it has a scene.
    constexpr u32 MostLookedAt = 96;
    const u32 looked_at = is_picture || fills_picture ? std::min(count, MostLookedAt) : 1;
    std::array<u32, MostLookedAt> corners;
    for (u32 i = 0; i < looked_at; ++i) {
        corners[i] = static_cast<u32>(static_cast<u64>(i) * count / looked_at);
    }
    // Some games put a camera far away from their flat things too, and clear the picture with one.
    constexpr u32 MostInPlate = 6;
    bool is_plate = looked_at == count && count <= MostInPlate;
    bool deep = false;
    float distance = 0.0f;
    float lowest = 1.0f;
    float highest = -1.0f;
    pica.ShadeVertices(is_indexed, std::span{corners}.first(looked_at),
                       [&](const Pica::OutputVertex& vertex) {
                           const float w = vertex.pos.w.ToFloat32();
                           const float y = vertex.pos.y.ToFloat32();
                           deep |= std::abs(w - 1.0f) > 0.0001f;
                           distance = distance == 0.0f ? w : distance;
                           is_plate &= w > 0.0f && std::abs(w - distance) <= 0.0001f * distance;
                           lowest = std::min(lowest, is_plate ? y / w : y);
                           highest = std::max(highest, is_plate ? y / w : y);
                           return !deep || is_plate;
                       });
    if (!is_picture && !fills_picture) {
        if (deep && texture == nullptr) {
            textures[next_texture] = {.address = target};
            next_texture = (next_texture + 1) % textures.size();
        }
        return {};
    }
    kind = deep ? Kind::Scene : Kind::Flat;
    constexpr float WholeWidth = 0.97f;
    const bool whole_width = lowest <= -WholeWidth && highest >= WholeWidth;
    if (deep) {
        any_deep = true;
        last_deep = refresh;
        AddScene(target);
        // The ground can be a plate as well, but it goes on outside the picture.
        constexpr float NoWider = 1.03f;
        const bool just_fits = whole_width && lowest >= -NoWider && highest <= NoWider;
        return {is_plate && just_fits ? 1.0f : scale};
    }

    if (is_picture && whole_width) {
        for (const auto& unit : regs.texturing.GetTextures()) {
            if (!unit.enabled) {
                continue;
            }
            if (Texture* const shown = FindTexture(unit.config.GetPhysicalAddress())) {
                shown->filled_picture = refresh;
            }
        }
    }
    if (!any_deep || refresh - last_deep > SceneLasts) {
        return {};
    }
    if (whole_width) {
        AddScene(target);
        return {};
    }
    // Menus that wait outside the picture to slide in stay out of it.
    return HasScene(target) ? Fit{scale, 1.0f} : Fit{};
}

} // namespace Fusion
