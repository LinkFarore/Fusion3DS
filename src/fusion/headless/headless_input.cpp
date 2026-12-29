// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <atomic>
#include <fstream>
#include <istream>
#include <sstream>
#include <tuple>
#include <vector>
#include <fmt/format.h>
#include "common/param_package.h"
#include "common/settings.h"
#include "core/3ds.h"
#include "core/frontend/input.h"
#include "fusion/headless/headless_input.h"

namespace Fusion::Headless {

namespace {

enum class Kind { Button, Stick, Touch };

struct Action {
    u64 first;
    u64 end;
    Kind kind;
    int button;
    float x;
    float y;
};

std::vector<Action> actions;
std::array<std::atomic_bool, Settings::NativeButton::NumButtons> buttons{};
std::atomic<float> stick_x{};
std::atomic<float> stick_y{};
std::atomic<float> touch_x{};
std::atomic<float> touch_y{};
std::atomic_bool touching{};

class ScriptButton final : public Input::ButtonDevice {
public:
    explicit ScriptButton(int index_) : index(index_) {}
    bool GetStatus() const override {
        return buttons[index];
    }

private:
    int index;
};

class ScriptStick final : public Input::AnalogDevice {
public:
    std::tuple<float, float> GetStatus() const override {
        return {stick_x, stick_y};
    }
};

class ScriptTouch final : public Input::TouchDevice {
public:
    std::tuple<float, float, bool> GetStatus() const override {
        return {touch_x, touch_y, touching};
    }
};

class ButtonFactory final : public Input::Factory<Input::ButtonDevice> {
public:
    std::unique_ptr<Input::ButtonDevice> Create(const Common::ParamPackage& params) override {
        const int index = params.Get("index", 0);
        return std::make_unique<ScriptButton>(
            std::clamp(index, 0, static_cast<int>(buttons.size()) - 1));
    }
};

class StickFactory final : public Input::Factory<Input::AnalogDevice> {
public:
    std::unique_ptr<Input::AnalogDevice> Create(const Common::ParamPackage&) override {
        return std::make_unique<ScriptStick>();
    }
};

class TouchFactory final : public Input::Factory<Input::TouchDevice> {
public:
    std::unique_ptr<Input::TouchDevice> Create(const Common::ParamPackage&) override {
        return std::make_unique<ScriptTouch>();
    }
};

int FindButton(std::string name) {
    const auto lower = [](std::string text) {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    };
    name = "button_" + lower(name);
    for (int i = 0; i < Settings::NativeButton::NumButtons; ++i) {
        if (name == lower(Settings::NativeButton::mapping[i])) {
            return i;
        }
    }
    return -1;
}

} // namespace

void ScriptedInput::Install() {
    static const bool registered = [] {
        Input::RegisterFactory<Input::ButtonDevice>("fusion", std::make_shared<ButtonFactory>());
        Input::RegisterFactory<Input::AnalogDevice>("fusion", std::make_shared<StickFactory>());
        Input::RegisterFactory<Input::TouchDevice>("fusion", std::make_shared<TouchFactory>());
        return true;
    }();
    static_cast<void>(registered);
    auto& profile = Settings::values.current_input_profile;
    for (int i = 0; i < Settings::NativeButton::NumButtons; ++i) {
        profile.buttons[i] = fmt::format("engine:fusion,index:{}", i);
    }
    profile.analogs[0] = "engine:fusion";
    profile.touch_device = "engine:fusion";
}

std::string ScriptedInput::Load(const std::string& path) {
    std::ifstream file{path};
    if (!file) {
        return "the script could not be opened";
    }
    return Read(file);
}

std::string ScriptedInput::Read(std::istream& script) {
    actions.clear();
    std::string line;
    for (int number = 1; std::getline(script, line); ++number) {
        std::istringstream words{line};
        std::string kind;
        u64 frame;
        if (line.empty() || line[0] == '#' || line[0] == '\r') {
            continue;
        }
        Action action{};
        u64 length = 4;
        if (!(words >> frame >> kind)) {
            return fmt::format("line {} has no frame and action", number);
        }
        if (kind == "press") {
            std::string name;
            words >> name;
            action.button = FindButton(name);
            if (action.button < 0) {
                return fmt::format("line {} names an unknown button, {}", number, name);
            }
        } else if (kind == "stick" || kind == "touch") {
            action.kind = kind == "stick" ? Kind::Stick : Kind::Touch;
            if (!(words >> action.x >> action.y)) {
                return fmt::format("line {} needs two numbers", number);
            }
        } else {
            return fmt::format("line {} has an unknown action, {}", number, kind);
        }
        words >> length;
        action.first = frame;
        action.end = frame + std::max<u64>(length, 1);
        actions.push_back(action);
    }
    return {};
}

void ScriptedInput::SetFrame(u64 frame) {
    std::array<bool, Settings::NativeButton::NumButtons> held{};
    float x = 0;
    float y = 0;
    bool touch = false;
    for (const Action& action : actions) {
        if (frame < action.first || frame >= action.end) {
            continue;
        }
        switch (action.kind) {
        case Kind::Button:
            held[action.button] = true;
            break;
        case Kind::Stick:
            x = action.x;
            y = action.y;
            break;
        case Kind::Touch:
            touch = true;
            touch_x = action.x / Core::kScreenBottomWidth;
            touch_y = action.y / Core::kScreenBottomHeight;
            break;
        }
    }
    for (std::size_t i = 0; i < held.size(); ++i) {
        buttons[i] = held[i];
    }
    stick_x = x;
    stick_y = y;
    touching = touch;
}

} // namespace Fusion::Headless
