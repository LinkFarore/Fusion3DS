// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include "fusion/launcher/controller_setup.h"

namespace Fusion::Launcher {

namespace {

/// Around the middle of a stick, where it does not rest exactly. The settings begin with it, too.
constexpr float DeadZone = 0.1f;

bool IsSameButton(const Common::ParamPackage& a, const Common::ParamPackage& b) {
    return a.Get("engine", "") == b.Get("engine", "") && a.Get("guid", "") == b.Get("guid", "") &&
           a.Get("port", 0) == b.Get("port", 0) && a.Get("api", "") == b.Get("api", "") &&
           a.Get("button", -1) == b.Get("button", -1);
}

} // Anonymous namespace

ButtonWait::ButtonWait()
    : pollers{InputCommon::Polling::GetPollers(InputCommon::Polling::DeviceType::Button)} {
    for (const auto& poller : pollers) {
        poller->Start();
    }
}

ButtonWait::~ButtonWait() {
    for (const auto& poller : pollers) {
        poller->Stop();
    }
}

std::optional<Common::ParamPackage> ButtonWait::Next() {
    for (const auto& poller : pollers) {
        while (true) {
            const Common::ParamPackage input = poller->GetNextInput();
            if (!input.Has("engine")) {
                break;
            }
            if (!input.Has("button")) {
                continue;
            }
            const auto before = std::ranges::find_if(
                held, [&input](const auto& other) { return IsSameButton(input, other); });
            if (input.Has("down")) {
                if (before == held.end()) {
                    held.push_back(input);
                }
            } else if (before != held.end()) {
                held.erase(before);
                return input;
            }
        }
    }
    return std::nullopt;
}

bool MapFromButton(const Common::ParamPackage& pressed, ButtonParams& buttons,
                   AnalogParams& analogs) {
    bool mapped = false;
    for (int id = 0; id < Settings::NativeButton::NumButtons; ++id) {
        const auto params = InputCommon::GetControllerButtonBinds(pressed, id);
        if (params.Has("engine")) {
            buttons[static_cast<std::size_t>(id)] = params;
            mapped = true;
        }
    }
    for (int id = 0; id < Settings::NativeAnalog::NumAnalogs; ++id) {
        auto params = InputCommon::GetControllerAnalogBinds(pressed, id);
        if (params.Has("engine")) {
            if (!params.Has("deadzone")) {
                params.Set("deadzone", DeadZone); // Without it, a stick that is let go still moves
            }
            analogs[static_cast<std::size_t>(id)] = params;
            mapped = true;
        }
    }
    return mapped;
}

bool SetUpController(const Common::ParamPackage& pressed) {
    if (pressed.Get("engine", "") != "sdl" || pressed.Get("api", "") != "controller") {
        return false; // The bindings would be those of a controller that SDL knows
    }
    auto& profile = Settings::values.current_input_profile;
    ButtonParams buttons;
    AnalogParams analogs;
    if (!MapFromButton(pressed, buttons, analogs)) {
        return false;
    }
    const auto keep = [](auto& params, auto& texts) {
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (params[i].Has("engine")) {
                params[i].Set("maptype", "all");
                texts[i] = params[i].Serialize();
            }
        }
    };
    keep(buttons, profile.buttons);
    keep(analogs, profile.analogs);
    profile.maptype = Settings::InputMappingType::AllControllers;
    Settings::SaveProfile(Settings::values.current_input_profile_index);
    return true;
}

bool IsControllerSetUp() {
    const auto& buttons = Settings::values.current_input_profile.buttons;
    const std::string engine =
        Common::ParamPackage(buttons[Settings::NativeButton::A]).Get("engine", "null");
    return engine != "null" && engine != "keyboard" && engine != "analog_from_button";
}

} // namespace Fusion::Launcher
