// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include <optional>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <fmt/format.h>
#include "core/frontend/input.h"
#include "fusion/launcher/controller_setup.h"
#include "input_common/main.h"
#include "tests/fusion/virtual_controller.h"

using namespace std::chrono_literals;
using namespace Fusion::Launcher;
using Settings::NativeAnalog::CirclePad;

namespace {

/// The input of the program, and the settings about it as they were
class InputOfProgram {
public:
    InputOfProgram() {
        InputCommon::Init();
        auto& values = Settings::values;
        values.input_profiles.assign(1, {});
        values.current_input_profile_index = 0;
        values.current_input_profile = {};
        values.current_input_profile.buttons.fill("engine:keyboard,code:65");
        values.current_input_profile.analogs.fill("engine:analog_from_button");
        Settings::SaveProfile(0);
    }
    ~InputOfProgram() {
        Settings::values.input_profiles = profiles;
        Settings::values.current_input_profile = profile;
        Settings::values.current_input_profile_index = index;
        InputCommon::Shutdown();
    }

private:
    const std::vector<Settings::InputProfile> profiles = Settings::values.input_profiles;
    const Settings::InputProfile profile = Settings::values.current_input_profile;
    const int index = Settings::values.current_input_profile_index;
};

bool Until(const auto& is_so) {
    for (int i = 0; i < 2000; ++i) {
        if (is_so()) {
            return true;
        }
        std::this_thread::sleep_for(5ms);
    }
    return false;
}

/// Long enough for SDL to look at its controllers
void Rest() {
    std::this_thread::sleep_for(80ms);
}

std::unique_ptr<Input::ButtonDevice> ButtonOf(int id) {
    return Input::CreateDevice<Input::ButtonDevice>(
        Settings::values.current_input_profile.buttons[static_cast<std::size_t>(id)]);
}

Common::ParamPackage PressOnce(ButtonWait& wait, VirtualController& controller,
                               SDL_GameControllerButton button) {
    const auto bound = Input::CreateDevice<Input::ButtonDevice>(
        fmt::format("engine:sdl,api:controller,maptype:all,button:{}", static_cast<int>(button)));
    controller.Hold(button, true);
    Until([&] { return bound->GetStatus(); }); // A busy computer may take longer than a rest
    controller.Hold(button, false);
    std::optional<Common::ParamPackage> pressed;
    Until([&] { return (pressed = wait.Next()).has_value(); });
    return pressed.value_or(Common::ParamPackage{});
}

} // Anonymous namespace

TEST_CASE("A controller that comes while something waits for a button works",
          "[fusion][controller]") {
    const InputOfProgram input;
    ButtonWait wait;
    VirtualController controller;
    if (!controller.IsThere()) {
        SKIP("SDL has no virtual controllers here");
    }
    const auto bound =
        Input::CreateDevice<Input::ButtonDevice>("engine:sdl,api:controller,maptype:all,button:1");
    controller.Hold(SDL_CONTROLLER_BUTTON_B, true);
    CHECK(Until([&] { return bound->GetStatus(); }));
    CHECK_FALSE(wait.Next().has_value()); // It is still held
    controller.Hold(SDL_CONTROLLER_BUTTON_B, false);
    std::optional<Common::ParamPackage> pressed;
    REQUIRE(Until([&] { return (pressed = wait.Next()).has_value(); }));
    CHECK(pressed->Get("api", "") == "controller");
    CHECK(pressed->Get("button", -1) == SDL_CONTROLLER_BUTTON_B);
}

TEST_CASE("A button that was held before the wait does not count", "[fusion][controller]") {
    const InputOfProgram input;
    VirtualController controller;
    if (!controller.IsThere()) {
        SKIP("SDL has no virtual controllers here");
    }
    const auto bound =
        Input::CreateDevice<Input::ButtonDevice>("engine:sdl,api:controller,maptype:all,button:0");
    controller.Hold(SDL_CONTROLLER_BUTTON_A, true);
    REQUIRE(Until([&] { return bound->GetStatus(); }));
    ButtonWait wait;
    controller.Hold(SDL_CONTROLLER_BUTTON_A, false);
    REQUIRE(Until([&] { return !bound->GetStatus(); }));
    Rest();
    CHECK_FALSE(wait.Next().has_value());
    // Sticks and triggers are no buttons
    controller.Move(SDL_CONTROLLER_AXIS_LEFTX, 1.0f);
    Rest();
    controller.Move(SDL_CONTROLLER_AXIS_LEFTX, 0.0f);
    Rest();
    CHECK_FALSE(wait.Next().has_value());
    // The next press does
    CHECK(PressOnce(wait, controller, SDL_CONTROLLER_BUTTON_A).Get("button", -1) ==
          SDL_CONTROLLER_BUTTON_A);
}

TEST_CASE("One press sets up a whole controller", "[fusion][controller]") {
    using namespace Settings::NativeButton;
    const InputOfProgram input;
    auto controller = std::make_unique<VirtualController>();
    if (!controller->IsThere()) {
        SKIP("SDL has no virtual controllers here");
    }
    CHECK_FALSE(IsControllerSetUp());

    // The right one of the four is B for SDL on most controllers, and A on those of Nintendo
    const auto [right, below] =
        GENERATE(std::pair{SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_A},
                 std::pair{SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B});
    {
        ButtonWait wait;
        REQUIRE(SetUpController(PressOnce(wait, *controller, right)));
    }
    CHECK(IsControllerSetUp());
    const auto& profile = Settings::values.current_input_profile;
    CHECK(profile.maptype == Settings::InputMappingType::AllControllers);
    CHECK(profile.buttons == Settings::values.input_profiles[0].buttons);
    CHECK(profile.analogs == Settings::values.input_profiles[0].analogs);
    CHECK(Common::ParamPackage(profile.buttons[A]).Get("button", -1) == right);
    CHECK(Common::ParamPackage(profile.buttons[B]).Get("button", -1) == below);
    CHECK(Common::ParamPackage(profile.buttons[Start]).Get("button", -1) ==
          SDL_CONTROLLER_BUTTON_START);
    // What it does not have stays
    CHECK(profile.buttons[Debug] == "engine:keyboard,code:65");

    // A stick that does not rest exactly in the middle must not move anything
    for (const std::string& stick : profile.analogs) {
        CHECK(Common::ParamPackage(stick).Get("deadzone", 0.0f) == 0.1f);
        CHECK(Common::ParamPackage(stick).Get("maptype", "") == "all");
    }
    const auto stick = Input::CreateDevice<Input::AnalogDevice>(profile.analogs[CirclePad]);
    controller->Move(SDL_CONTROLLER_AXIS_LEFTX, 0.07f);
    Rest();
    CHECK(std::get<0>(stick->GetStatus()) == 0.0f);
    controller->Move(SDL_CONTROLLER_AXIS_LEFTX, 1.0f);
    CHECK(Until([&] { return std::get<0>(stick->GetStatus()) > 0.95f; }));

    // It goes on after it was unplugged, and so does any other
    const auto a = ButtonOf(A);
    for (int i = 0; i < 3; ++i) {
        controller.reset();
        controller = std::make_unique<VirtualController>();
        controller->Hold(right, true);
        CHECK(Until([&] { return a->GetStatus(); }));
        controller->Hold(right, false);
        CHECK(Until([&] { return !a->GetStatus(); }));
    }
}

TEST_CASE("A controller that SDL does not know changes nothing", "[fusion][controller]") {
    const InputOfProgram input;
    VirtualController controller{SDL_JOYSTICK_TYPE_UNKNOWN};
    if (!controller.IsThere()) {
        SKIP("SDL has no virtual controllers here");
    }
    const auto before = Settings::values.current_input_profile;
    ButtonWait wait;
    const auto pressed = PressOnce(wait, controller, SDL_CONTROLLER_BUTTON_A);
    CHECK(pressed.Get("api", "") == "joystick");
    CHECK_FALSE(SetUpController(pressed));
    CHECK_FALSE(SetUpController({}));
    CHECK(Settings::values.current_input_profile.buttons == before.buttons);
    CHECK(Settings::values.current_input_profile.analogs == before.analogs);
    CHECK_FALSE(IsControllerSetUp());
}
