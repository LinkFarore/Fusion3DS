// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include "common/string_util.h"
#include "core/3ds.h"
#include "fusion/presets/presets.h"

namespace Fusion::Presets {

namespace {

/// The largest resolution for a card. Only a GeForce RTX 4070 Ti was measured, at 3x and 4x.
u32 Largest(Card card) {
    switch (card) {
    case Card::Dedicated:
        return 6;
    case Card::Apple:
        return 4;
    case Card::Unknown:
        return 3;
    case Card::Integrated:
    case Card::Software:
        break;
    }
    return 2;
}

/// Sets a value for all games. A game that runs with a value of its own keeps it.
void SetForAll(auto& setting, const auto& value) {
    if (setting.GetValue(true) == value) {
        return;
    }
    const bool was_global = setting.UsingGlobal();
    setting.SetGlobal(true);
    setting.SetValue(value);
    setting.SetGlobal(was_global);
}

void SetForThisGame(auto& setting, const auto& value) {
    if (setting.GetValue() == value) {
        return;
    }
    setting.SetGlobal(false);
    setting.SetValue(value);
}

} // Anonymous namespace

Card CardOf(std::string_view renderer, std::span<const Device> devices) {
    const std::string text = Common::ToLower(std::string{renderer});
    std::size_t longest = 0; // "RTX 4070" is also in the name of the "RTX 4070 Ti"
    Card card = Card::Unknown;
    for (const Device& device : devices) {
        // On Linux the driver follows in brackets, and OpenGL has another one
        const std::string name = Common::ToLower(device.name.substr(0, device.name.find(" (")));
        if (name.size() > longest && text.find(name) != std::string::npos) {
            longest = name.size();
            card = device.card;
        }
    }
    if (longest != 0) {
        return card;
    }
    // Without Vulkan, or with a name of its own
    struct Known {
        const char* part;
        Card card;
    };
    constexpr std::array known{
        Known{"llvmpipe", Card::Software},
        Known{"softpipe", Card::Software},
        Known{"swiftshader", Card::Software},
        Known{"gdi generic", Card::Software},
        Known{"microsoft basic render", Card::Software},
        Known{"apple", Card::Apple},
        // Old ones by Intel, "Intel(R) HD Graphics 4600"
        Known{"hd graphics", Card::Integrated},
        Known{"iris", Card::Integrated},
    };
    const auto found = std::ranges::find_if(
        known, [&](const Known& entry) { return text.find(entry.part) != std::string::npos; });
    return found == known.end() ? Card::Unknown : found->card;
}

u32 ScaleFor(u32 width, u32 height, Card card) {
    // The top screen, which is the wider one. A screen that stands upright counts as a wide one.
    const u32 fits = std::min<u32>(std::max(width, height) / Core::kScreenTopWidth,
                                   std::min(width, height) / Core::kScreenTopHeight);
    return std::clamp(fits, 2U, Largest(card));
}

Values Original() {
    const auto& values = Settings::values;
    return {
        .resolution = values.resolution_factor.GetDefault(),
        .smooth_motion = values.smooth_motion.GetDefault(),
        .smooth_models = values.smooth_models.GetDefault(),
        .ambient_occlusion = values.ambient_occlusion.GetDefault(),
        .rim_light = values.rim_light.GetDefault(),
        .sun_shadows = values.sun_shadows.GetDefault(),
    };
}

Values Enhanced(u32 scale, u32 now) {
    return {
        .resolution = now == 0 ? 0 : std::max(now, scale),
        .smooth_motion = true,
        .smooth_models = true,
        .ambient_occlusion = Settings::AmbientOcclusion::Normal,
        .rim_light = Settings::RimLight::Normal,
        .sun_shadows = Settings::SunShadows::Normal,
    };
}

Choice Current(const Values& values) {
    if (values == Original()) {
        return Choice::Original;
    }
    if (values.resolution != 1 && values == Enhanced(values.resolution, values.resolution)) {
        return Choice::Enhanced;
    }
    return Choice::Own;
}

Values Global() {
    const auto& values = Settings::values;
    return {
        .resolution = values.resolution_factor.GetValue(true),
        .smooth_motion = values.smooth_motion.GetValue(true),
        .smooth_models = values.smooth_models.GetValue(true),
        .ambient_occlusion = values.ambient_occlusion.GetValue(true),
        .rim_light = values.rim_light.GetValue(true),
        .sun_shadows = values.sun_shadows.GetValue(true),
    };
}

void Apply(const Values& values) {
    SetForAll(Settings::values.resolution_factor, values.resolution);
    SetForAll(Settings::values.smooth_motion, values.smooth_motion);
    SetForAll(Settings::values.smooth_models, values.smooth_models);
    SetForAll(Settings::values.ambient_occlusion, values.ambient_occlusion);
    SetForAll(Settings::values.rim_light, values.rim_light);
    SetForAll(Settings::values.sun_shadows, values.sun_shadows);
}

bool TurnOffHardwareAntiAliasing() {
    auto& setting = Settings::values.antialiasing;
    if (Settings::GetAntiAliasingSampleCount(setting.GetValue(true)) <= 1) {
        return false;
    }
    SetForAll(setting, Settings::AntiAliasingMethod::None);
    return true;
}

bool HasEffects() {
    const auto& values = Settings::values;
    return values.smooth_motion.GetValue() || values.smooth_models.GetValue() ||
           Settings::HasSceneEffects();
}

bool CanBeLighter() {
    return Settings::HasSceneEffects() && !Settings::values.lighter_effects.GetValue();
}

void MakeEffectsLighterForThisGame() {
    SetForThisGame(Settings::values.lighter_effects, true);
}

void TurnOffEffectsForThisGame() {
    SetForThisGame(Settings::values.smooth_motion, false);
    SetForThisGame(Settings::values.smooth_models, false);
    SetForThisGame(Settings::values.ambient_occlusion, Settings::AmbientOcclusion::Off);
    SetForThisGame(Settings::values.rim_light, Settings::RimLight::Off);
    SetForThisGame(Settings::values.sun_shadows, Settings::SunShadows::Off);
    Settings::TrySun({}); // One that is being tried would stay on.
}

} // namespace Fusion::Presets
