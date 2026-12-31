// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <tuple>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/scope_exit.h"
#include "fusion/presets/presets.h"

using namespace Fusion::Presets;
using Settings::AmbientOcclusion;
using Settings::AntiAliasingMethod;
using Settings::RimLight;
using Settings::SunShadows;

namespace {

/// All that the two choices may change
auto All() {
    auto& values = Settings::values;
    return std::tie(values.resolution_factor, values.smooth_motion, values.smooth_models,
                    values.ambient_occlusion, values.rim_light, values.sun_shadows,
                    values.lighter_effects, values.antialiasing);
}

/// Puts all of them back as they are at the first start, now and at the end
class FreshSettings {
public:
    FreshSettings() {
        Reset();
    }
    ~FreshSettings() {
        Reset();
    }

private:
    static void Reset() {
        const auto reset = [](auto& setting) {
            setting.SetGlobal(false);
            setting.SetValue(setting.GetDefault());
            setting.SetGlobal(true);
            setting.SetValue(setting.GetDefault());
        };
        std::apply([&](auto&... settings) { (reset(settings), ...); }, All());
    }
};

constexpr Values Lit{4, true, true, AmbientOcclusion::Normal, RimLight::Normal, SunShadows::Normal};

} // Anonymous namespace

TEST_CASE("The graphics card behind OpenGL", "[fusion][presets]") {
    using enum Card;
    const std::vector<Device> laptop{{"Intel(R) UHD Graphics 630 (CFL GT2)", Integrated},
                                     {"NVIDIA GeForce RTX 4070", Dedicated},
                                     {"llvmpipe (LLVM 15.0.7, 256 bits)", Software}};
    CHECK(CardOf("Mesa Intel(R) UHD Graphics 630 (CFL GT2)", laptop) == Integrated);
    CHECK(CardOf("NVIDIA GeForce RTX 4070/PCIe/SSE2", laptop) == Dedicated);
    CHECK(CardOf("llvmpipe (LLVM 17.0.6, 128 bits)", laptop) == Software);
    CHECK(CardOf("D3D12 (NVIDIA GeForce RTX 4070)", laptop) == Dedicated);

    const std::vector<Device> amd{{"AMD Radeon RX 6800 XT (RADV NAVI21)", Dedicated},
                                  {"AMD Radeon(TM) Graphics", Integrated}};
    CHECK(CardOf("AMD Radeon RX 6800 XT (radeonsi, navi21, LLVM 15.0.7, DRM 3.54)", amd) ==
          Dedicated);
    CHECK(CardOf("AMD Radeon(TM) Graphics", amd) == Integrated);

    // The longer name is the right one, in either order
    const Device plain{"NVIDIA GeForce RTX 4070", Unknown};
    const Device better{"NVIDIA GeForce RTX 4070 Ti", Dedicated};
    CHECK(CardOf("NVIDIA GeForce RTX 4070 Ti/PCIe/SSE2", std::vector{plain, better}) == Dedicated);
    CHECK(CardOf("NVIDIA GeForce RTX 4070 Ti/PCIe/SSE2", std::vector{better, plain}) == Dedicated);

    // Nothing that Vulkan knows
    const std::vector<Device> nameless{{"", Dedicated}};
    for (const auto& devices : {std::vector<Device>{}, nameless}) {
        CHECK(CardOf("Intel(R) HD Graphics 4600", devices) == Integrated);
        CHECK(CardOf("NVIDIA GeForce GTX 660/PCIe/SSE2", devices) == Unknown);
        CHECK(CardOf("Apple M2", devices) == Apple);
        CHECK(CardOf("GDI Generic", devices) == Software);
        CHECK(CardOf("Microsoft Basic Render Driver", devices) == Software);
        CHECK(CardOf("", devices) == Unknown);
    }
}

TEST_CASE("The resolution of Enhanced", "[fusion][presets]") {
    using enum Card;
    CHECK(ScaleFor(1920, 1080, Dedicated) == 4);
    CHECK(ScaleFor(2560, 1440, Dedicated) == 6);
    CHECK(ScaleFor(3840, 2160, Dedicated) == 6);
    CHECK(ScaleFor(1366, 768, Dedicated) == 3);
    CHECK(ScaleFor(1366, 768, Unknown) == 3);
    CHECK(ScaleFor(3840, 2160, Unknown) == 3);
    CHECK(ScaleFor(3024, 1964, Apple) == 4);
    CHECK(ScaleFor(1920, 1080, Integrated) == 2);
    CHECK(ScaleFor(3840, 2160, Software) == 2);
    CHECK(ScaleFor(1080, 1920, Dedicated) == 4); // Turned
    CHECK(ScaleFor(3440, 1440, Dedicated) == 6); // The height counts
    CHECK(ScaleFor(800, 480, Dedicated) == 2);
    CHECK(ScaleFor(640, 480, Dedicated) == 2); // Never less, as 1x is not Enhanced
    CHECK(ScaleFor(0, 0, Unknown) == 2);
}

TEST_CASE("Original and Enhanced", "[fusion][presets]") {
    const FreshSettings fresh;
    auto& values = Settings::values;

    // Original is what somebody has who never changed anything
    CHECK(Original() ==
          Values{1, false, false, AmbientOcclusion::Off, RimLight::Off, SunShadows::Off});
    CHECK(Global() == Original());
    CHECK(Current(Global()) == Choice::Original);
    CHECK_FALSE(HasEffects());

    CHECK(Enhanced(4, 1) == Lit);
    CHECK(Enhanced(4, 5).resolution == 5); // Never lower than what is set
    CHECK(Enhanced(4, 4).resolution == 4);
    CHECK(Enhanced(4, 0).resolution == 0); // "Auto" stays

    // There and back
    values.texture_filter = Settings::TextureFilter::xBRZ;
    SCOPE_EXIT({ values.texture_filter = Settings::TextureFilter::NoFilter; });
    Apply(Enhanced(4, 1));
    CHECK(Global() == Lit);
    CHECK(Current(Global()) == Choice::Enhanced);
    CHECK(HasEffects());
    Apply(Original());
    CHECK(Global() == Original());
    CHECK_FALSE(HasEffects());
    CHECK(values.texture_filter.GetValue() == Settings::TextureFilter::xBRZ);

    // What is neither of them
    for (const u32 resolution : {0U, 2U, 6U, 10U}) {
        Values enhanced = Lit;
        enhanced.resolution = resolution;
        CHECK(Current(enhanced) == Choice::Enhanced);
        Values only_larger = Original();
        only_larger.resolution = resolution;
        CHECK(Current(only_larger) == Choice::Own);
    }
    const auto differs = [](auto Values::*member, auto value) {
        Values own = Lit;
        own.*member = value;
        return Current(own) == Choice::Own;
    };
    CHECK(differs(&Values::resolution, 1U));
    CHECK(differs(&Values::smooth_motion, false));
    CHECK(differs(&Values::smooth_models, false));
    CHECK(differs(&Values::ambient_occlusion, AmbientOcclusion::Strong));
    CHECK(differs(&Values::rim_light, RimLight::Off));
    CHECK(differs(&Values::sun_shadows, SunShadows::Strong));
}

TEST_CASE("Original and Enhanced while a game with settings of its own runs", "[fusion][presets]") {
    const FreshSettings fresh;
    auto& values = Settings::values;
    values.resolution_factor.SetGlobal(false);
    values.resolution_factor.SetValue(3);
    values.rim_light.SetGlobal(false);
    values.rim_light.SetValue(RimLight::Strong);

    for (const Values& choice : {Enhanced(4, 1), Original()}) {
        Apply(choice);
        CHECK(Global() == choice);
        CHECK_FALSE(values.resolution_factor.UsingGlobal());
        CHECK(values.resolution_factor.GetValue() == 3);
        CHECK_FALSE(values.rim_light.UsingGlobal());
        CHECK(values.rim_light.GetValue() == RimLight::Strong);
        CHECK(values.smooth_motion.UsingGlobal());
        CHECK(values.smooth_motion.GetValue() == choice.smooth_motion);
        CHECK(HasEffects()); // Its rim light
    }
}

TEST_CASE("Enhanced and hardware anti-aliasing", "[fusion][presets]") {
    const FreshSettings fresh;
    auto& setting = Settings::values.antialiasing;

    CHECK_FALSE(TurnOffHardwareAntiAliasing());
    setting.SetValue(AntiAliasingMethod::MSAAx4);
    Apply(Original());
    CHECK(setting.GetValue() == AntiAliasingMethod::MSAAx4);
    CHECK(TurnOffHardwareAntiAliasing());
    CHECK(setting.GetValue() == AntiAliasingMethod::None);
    CHECK_FALSE(TurnOffHardwareAntiAliasing());

    // A game can have its own
    setting.SetValue(AntiAliasingMethod::MSAAx2);
    setting.SetGlobal(false);
    setting.SetValue(AntiAliasingMethod::MSAAx8);
    CHECK(TurnOffHardwareAntiAliasing());
    CHECK(setting.GetValue(true) == AntiAliasingMethod::None);
    CHECK_FALSE(setting.UsingGlobal());
    CHECK(setting.GetValue() == AntiAliasingMethod::MSAAx8);
}

TEST_CASE("The effects off for one game", "[fusion][presets]") {
    const FreshSettings fresh;
    auto& values = Settings::values;
    Values choice = Enhanced(4, 1);
    choice.smooth_motion = false;
    Apply(choice);
    values.sun_shadows.SetGlobal(false);
    values.sun_shadows.SetValue(SunShadows::Strong);
    Settings::TrySun(Settings::Sun{SunShadows::Normal});

    TurnOffEffectsForThisGame();
    CHECK_FALSE(HasEffects());
    CHECK_FALSE(Settings::IsTryingSun()); // Or it would stay on
    CHECK(Global() == choice);            // As before for all others
    CHECK(values.resolution_factor.UsingGlobal());
    CHECK(values.resolution_factor.GetValue() == 4);
    CHECK_FALSE(values.smooth_models.UsingGlobal());
    CHECK_FALSE(values.ambient_occlusion.UsingGlobal());
    CHECK_FALSE(values.rim_light.UsingGlobal());
    CHECK(values.sun_shadows.GetValue() == SunShadows::Off);
    CHECK(values.smooth_motion.UsingGlobal()); // Was off, so nothing had to be written
}

TEST_CASE("Lighter effects for one game", "[fusion][presets]") {
    const FreshSettings fresh;
    auto& values = Settings::values;
    CHECK_FALSE(CanBeLighter()); // Nothing is on
    values.smooth_models = true;
    CHECK_FALSE(CanBeLighter()); // That is work for the processor
    values.sun_shadows = SunShadows::Normal;
    CHECK(CanBeLighter());

    const Values before = Global();
    MakeEffectsLighterForThisGame();
    CHECK_FALSE(CanBeLighter());
    CHECK(Global() == before);
    CHECK(values.lighter_effects.GetValue());
    CHECK_FALSE(values.lighter_effects.UsingGlobal());
    CHECK_FALSE(values.lighter_effects.GetValue(true));
}
