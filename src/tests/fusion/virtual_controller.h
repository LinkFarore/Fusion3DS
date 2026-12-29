// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#define SDL_MAIN_HANDLED // Whoever includes this has a main() of its own
#include <SDL.h>

// A controller that a program plugs in and plays itself. InputCommon::Init() has to come first.
class VirtualController {
public:
    explicit VirtualController(SDL_JoystickType type = SDL_JOYSTICK_TYPE_GAMECONTROLLER) {
        SDL_LockJoysticks();
        const int index =
            SDL_JoystickAttachVirtual(type, SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
        joystick = index < 0 ? nullptr : SDL_JoystickOpen(index);
        SDL_UnlockJoysticks();
    }

    ~VirtualController() {
        if (!joystick) {
            return;
        }
        SDL_LockJoysticks();
        const SDL_JoystickID id = SDL_JoystickInstanceID(joystick);
        for (int i = 0; i < SDL_NumJoysticks(); ++i) {
            if (SDL_JoystickGetDeviceInstanceID(i) == id) {
                SDL_JoystickDetachVirtual(i);
                break;
            }
        }
        SDL_JoystickClose(joystick);
        SDL_UnlockJoysticks();
    }

    VirtualController(const VirtualController&) = delete;
    VirtualController& operator=(const VirtualController&) = delete;

    /// SDL can be built without them.
    bool IsThere() const {
        return joystick != nullptr;
    }

    /// Takes effect as soon as SDL looks at its controllers, which it does every few ms.
    void Hold(SDL_GameControllerButton button, bool down) {
        SDL_JoystickSetVirtualButton(joystick, button, down ? 1 : 0);
    }

    /// From -1 to 1
    void Move(SDL_GameControllerAxis axis, float value) {
        SDL_JoystickSetVirtualAxis(joystick, axis, static_cast<Sint16>(value * 32767.0f));
    }

private:
    SDL_Joystick* joystick = nullptr;
};
