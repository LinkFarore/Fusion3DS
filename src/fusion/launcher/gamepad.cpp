// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <thread>
#include <tuple>
#include <vector>
#include "common/param_package.h"
#include "common/settings.h"
#include "core/frontend/input.h"
#include "fusion/launcher/gamepad.h"

#ifdef HAVE_SDL2
#include <SDL.h>
#endif

namespace Fusion::Launcher {

namespace {

constexpr int POLL_MS = 12;
constexpr qint64 FIRST_REPEAT_MS = 380;
constexpr qint64 REPEAT_MS = 95;
constexpr qint64 HOLD_FOR_MENU_MS = 600;
constexpr qint64 LOOK_FOR_CONTROLLERS_MS = 1500;
constexpr std::chrono::milliseconds LONGEST_RELEASE{500};
constexpr float STICK_ON = 0.55f;

struct Binding {
    Gamepad::Button button;
    int native;
};

constexpr std::array BINDINGS{
    Binding{Gamepad::Button::Up, Settings::NativeButton::Up},
    Binding{Gamepad::Button::Down, Settings::NativeButton::Down},
    Binding{Gamepad::Button::Left, Settings::NativeButton::Left},
    Binding{Gamepad::Button::Right, Settings::NativeButton::Right},
    Binding{Gamepad::Button::Confirm, Settings::NativeButton::A},
    Binding{Gamepad::Button::Back, Settings::NativeButton::B},
    Binding{Gamepad::Button::Favorite, Settings::NativeButton::Y},
    Binding{Gamepad::Button::Options, Settings::NativeButton::X},
    Binding{Gamepad::Button::PageLeft, Settings::NativeButton::L},
    Binding{Gamepad::Button::PageRight, Settings::NativeButton::R},
    Binding{Gamepad::Button::Launch, Settings::NativeButton::Start},
    Binding{Gamepad::Button::Menu, Settings::NativeButton::Home},
};

bool IsOnKeyboard(const std::string& params) {
    const std::string engine = Common::ParamPackage(params).Get("engine", "null");
    return engine == "null" || engine == "keyboard" || engine == "analog_from_button";
}

} // Anonymous namespace

struct Gamepad::Devices {
    std::vector<std::pair<Button, std::unique_ptr<Input::ButtonDevice>>> buttons;
    std::unique_ptr<Input::ButtonDevice> select;
    std::unique_ptr<Input::AnalogDevice> stick;

#ifdef HAVE_SDL2
    std::vector<SDL_GameController*> controllers;
    int joysticks_seen = -1;
    qint64 next_look = 0;

    void CloseControllers() {
        for (SDL_GameController* controller : controllers) {
            SDL_GameControllerClose(controller);
        }
        controllers.clear();
        joysticks_seen = -1;
    }

    /// input_common has started SDL and keeps the state of its controllers up to date.
    void LookForControllers(qint64 now) {
        if (now < next_look || !SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {
            return;
        }
        next_look = now + LOOK_FOR_CONTROLLERS_MS;
        const int joysticks = SDL_NumJoysticks();
        const bool all_attached = std::ranges::all_of(
            controllers, [](SDL_GameController* c) { return SDL_GameControllerGetAttached(c); });
        if (joysticks == joysticks_seen && all_attached) {
            return;
        }
        CloseControllers();
        joysticks_seen = joysticks;
        for (int i = 0; i < joysticks; ++i) {
            if (SDL_IsGameController(i)) {
                if (SDL_GameController* controller = SDL_GameControllerOpen(i)) {
                    controllers.push_back(controller);
                }
            }
        }
    }
#endif

    ~Devices() {
#ifdef HAVE_SDL2
        if (SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {
            CloseControllers();
        }
#endif
    }
};

Gamepad::Gamepad(QObject* parent) : QObject{parent}, devices{std::make_unique<Devices>()} {
    clock.start();
    timer.setInterval(POLL_MS);
    connect(&timer, &QTimer::timeout, this, &Gamepad::Poll);
}

Gamepad::~Gamepad() = default;

void Gamepad::Reload() {
    devices->buttons.clear();
    devices->select.reset();
    devices->stick.reset();
    const auto& profile = Settings::values.current_input_profile;
    for (const Binding& binding : BINDINGS) {
        const std::string& params = profile.buttons[static_cast<std::size_t>(binding.native)];
        if (!IsOnKeyboard(params)) {
            devices->buttons.emplace_back(binding.button,
                                          Input::CreateDevice<Input::ButtonDevice>(params));
        }
    }
    const std::string& select = profile.buttons[Settings::NativeButton::Select];
    if (!IsOnKeyboard(select)) {
        devices->select = Input::CreateDevice<Input::ButtonDevice>(select);
    }
    const std::string& stick = profile.analogs[Settings::NativeAnalog::CirclePad];
    if (!IsOnKeyboard(stick)) {
        devices->stick = Input::CreateDevice<Input::AnalogDevice>(stick);
    }
}

void Gamepad::SetActive(bool active) {
    if (active && timer.isActive()) {
        return;
    }
    if (active) {
        Reload();
        last.fill(true);
        next_repeat.fill(std::numeric_limits<qint64>::max());
        timer.start();
    } else {
        timer.stop();
        devices = std::make_unique<Devices>();
    }
}

QString Gamepad::Connected(const std::string& guid) {
    QString name;
#ifdef HAVE_SDL2
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {
        return name;
    }
    SDL_LockJoysticks(); // An index could mean another device from one call to the next
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i)) {
            name = name.isEmpty() ? QStringLiteral("?") : name;
            continue;
        }
        std::array<char, 33> its_guid{};
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i), its_guid.data(),
                                  static_cast<int>(its_guid.size()));
        const bool is_wanted = !guid.empty() && guid == its_guid.data();
        if (is_wanted || name.isEmpty() || name == QStringLiteral("?")) {
            const char* const text = SDL_GameControllerNameForIndex(i);
            name = text && *text ? QString::fromUtf8(text) : QStringLiteral("Controller");
        }
        if (is_wanted) {
            break;
        }
    }
    SDL_UnlockJoysticks();
#endif
    return name;
}

void Gamepad::WaitForRelease() {
    const auto& buttons = Settings::values.current_input_profile.buttons;
    const std::array devices{
        Input::CreateDevice<Input::ButtonDevice>(buttons[Settings::NativeButton::A]),
        Input::CreateDevice<Input::ButtonDevice>(buttons[Settings::NativeButton::B]),
    };
    const auto end = std::chrono::steady_clock::now() + LONGEST_RELEASE;
    while (std::ranges::any_of(devices, [](const auto& device) { return device->GetStatus(); }) &&
           std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds{POLL_MS});
    }
}

Gamepad::State Gamepad::Read() {
    State state{};
    const auto set = [&state](Button button, bool on) {
        state[static_cast<std::size_t>(button)] |= on;
    };
    const auto set_stick = [&set](float x, float y) {
        // Only the stronger direction counts
        if (std::abs(x) >= std::abs(y)) {
            set(Button::Left, x < -STICK_ON);
            set(Button::Right, x > STICK_ON);
        } else {
            set(Button::Down, y < -STICK_ON);
            set(Button::Up, y > STICK_ON);
        }
    };
    for (const auto& [button, device] : devices->buttons) {
        set(button, device->GetStatus());
    }
    bool select = devices->select && devices->select->GetStatus();
    if (devices->stick) {
        const auto [x, y] = devices->stick->GetStatus();
        set_stick(x, y);
    }
#ifdef HAVE_SDL2
    if (devices->buttons.empty()) {
        devices->LookForControllers(clock.elapsed());
        for (SDL_GameController* controller : devices->controllers) {
            const auto down = [controller](SDL_GameControllerButton button) {
                return SDL_GameControllerGetButton(controller, button) != 0;
            };
            set(Button::Up, down(SDL_CONTROLLER_BUTTON_DPAD_UP));
            set(Button::Down, down(SDL_CONTROLLER_BUTTON_DPAD_DOWN));
            set(Button::Left, down(SDL_CONTROLLER_BUTTON_DPAD_LEFT));
            set(Button::Right, down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT));
            set(Button::Confirm, down(SDL_CONTROLLER_BUTTON_A));
            set(Button::Back, down(SDL_CONTROLLER_BUTTON_B));
            set(Button::Options, down(SDL_CONTROLLER_BUTTON_X));
            set(Button::Favorite, down(SDL_CONTROLLER_BUTTON_Y));
            set(Button::PageLeft, down(SDL_CONTROLLER_BUTTON_LEFTSHOULDER));
            set(Button::PageRight, down(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
            set(Button::Launch, down(SDL_CONTROLLER_BUTTON_START));
            set(Button::Menu, down(SDL_CONTROLLER_BUTTON_GUIDE));
            select |= down(SDL_CONTROLLER_BUTTON_BACK);
            const auto axis = [controller](SDL_GameControllerAxis which) {
                return static_cast<float>(SDL_GameControllerGetAxis(controller, which)) / 32767.0f;
            };
            set_stick(axis(SDL_CONTROLLER_AXIS_LEFTX), -axis(SDL_CONTROLLER_AXIS_LEFTY));
        }
    }
#endif
    // Games use each of the two, but hardly ever both together for so long
    const qint64 now = clock.elapsed();
    if (!select || !state[static_cast<std::size_t>(Button::Launch)]) {
        both_since = now;
    }
    set(Button::Menu, now - both_since >= HOLD_FOR_MENU_MS);
    return state;
}

void Gamepad::Poll() {
    const State state = Read();
    const State before = last;
    last = state;
    const qint64 now = clock.elapsed();
    for (std::size_t i = 0; i < NUM_BUTTONS; ++i) {
        if (!state[i]) {
            continue;
        }
        const auto button = static_cast<Button>(i);
        const bool repeats = i <= static_cast<std::size_t>(Button::Right);
        if (!before[i]) {
            next_repeat[i] = now + FIRST_REPEAT_MS;
            emit Pressed(button, false);
        } else if (repeats && now >= next_repeat[i]) {
            next_repeat[i] = now + REPEAT_MS;
            emit Pressed(button, true);
        }
    }
}

} // namespace Fusion::Launcher
