// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <memory>
#include <optional>
#include <vector>
#include "common/param_package.h"
#include "common/settings.h"
#include "input_common/main.h"

// Sets up a whole controller with one press. The first steps and the settings use it. Without Qt,
// so that src/tests can compile it by itself.
namespace Fusion::Launcher {

/// Waits for a button of any controller, as long as it lives. Only one may live at a time, and none
/// while the settings wait for a button.
class ButtonWait {
public:
    ButtonWait();
    ~ButtonWait();

    ButtonWait(const ButtonWait&) = delete;
    ButtonWait& operator=(const ButtonWait&) = delete;

    /// The next button that was pressed and let go. One that was held before does not count, and
    /// neither do sticks, triggers and what is not on a button. Ask again until there is none.
    std::optional<Common::ParamPackage> Next();

private:
    std::vector<std::unique_ptr<InputCommon::Polling::DevicePoller>> pollers;
    std::vector<Common::ParamPackage> held;
};

using ButtonParams = std::array<Common::ParamPackage, Settings::NativeButton::NumButtons>;
using AnalogParams = std::array<Common::ParamPackage, Settings::NativeAnalog::NumAnalogs>;

/// Fills in all buttons and both sticks of the controller whose button `pressed` is to be A. What
/// that controller does not have stays. Returns false if nothing is known about it.
bool MapFromButton(const Common::ParamPackage& pressed, ButtonParams& buttons,
                   AnalogParams& analogs);

/// The same for the profile that is in use, which then listens to every controller. The settings
/// still have to be written. False, and nothing changes, if it is not a known controller.
bool SetUpController(const Common::ParamPackage& pressed);

/// Whether A of the profile that is in use is on a controller
bool IsControllerSetUp();

} // namespace Fusion::Launcher
