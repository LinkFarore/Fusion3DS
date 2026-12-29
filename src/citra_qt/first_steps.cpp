// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <QDir>
#include <QFileDialog>
#include "citra_qt/citra_qt.h"
#include "citra_qt/configuration/config.h"
#include "citra_qt/game_list.h"
#include "citra_qt/popups.h"
#include "citra_qt/uisettings.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/core.h"
#include "fusion/launcher/controller_setup.h"
#include "fusion/launcher/gamepad.h"

// What the main window does with the first steps (src/fusion/launcher/guide.h)

namespace Presets = Fusion::Presets;
using Fusion::Guide::Page;
using Fusion::Launcher::Gamepad;

namespace {

/// Two of the folders for games stand for what is installed.
bool IsFolderOfPlayer(const UISettings::GameDir& folder) {
    return folder.path != QStringLiteral("INSTALLED") && folder.path != QStringLiteral("SYSTEM");
}

} // Anonymous namespace

bool GMainWindow::ShowFirstSteps(std::optional<Page> only) {
    if (emulation_running) {
        return false;
    }

    Fusion::Guide::Host host;
    host.has_home_screen = game_list->HasHomeScreen();

    for (const UISettings::GameDir& folder : UISettings::values.game_dirs) {
        if (IsFolderOfPlayer(folder)) {
            host.folders << QDir::toNativeSeparators(folder.path);
        }
    }
    host.add_folder = [this] {
        const QString path = QFileDialog::getExistingDirectory(this, tr("Select Directory"));
        if (!path.isEmpty()) {
            AddGamesFolder(path);
        }
        return QDir::toNativeSeparators(path);
    };

    // What there was when the pages opened, to go back to it
    const Presets::Values look = Presets::Global();
    const auto anti_aliasing = Settings::values.antialiasing.GetValue(true);
    const bool watched = UISettings::values.watch_speed.GetValue();
    const Presets::Values enhanced = Presets::Enhanced(EnhancedScale(), look.resolution);
    host.look = Presets::Current(look);
    host.scale = enhanced.resolution;
    host.card = GraphicsCard();
    host.can_enhance =
        Settings::values.graphics_api.GetValue(true) != Settings::GraphicsAPI::Software;
    host.has_hardware_shaders = Settings::values.use_hw_shader.GetValue(true);
    host.has_hardware_aa = Settings::GetAntiAliasingSampleCount(anti_aliasing) > 1;
    host.choose_look = [=, this](Presets::Choice choice) {
        Settings::values.antialiasing.SetValue(anti_aliasing);
        switch (choice) {
        case Presets::Choice::Original:
            Presets::Apply(Presets::Original());
            UISettings::values.watch_speed = false;
            break;
        case Presets::Choice::Enhanced:
            Presets::Apply(enhanced);
            Presets::TurnOffHardwareAntiAliasing();
            UISettings::values.watch_speed = true;
            break;
        case Presets::Choice::Own:
            Presets::Apply(look);
            UISettings::values.watch_speed = watched;
            break;
        }
        SyncMenuUISettings();
        system.ApplySettings();
        config->Save();
    };

    const auto use_controls = [this] {
        config->Save();
        emit UpdateThemedIcons(); // The home screen looks at the controllers again
    };
    const Settings::InputProfile controls = Settings::values.current_input_profile;
    host.is_set_up = Fusion::Launcher::IsControllerSetUp();
    host.connected = &Gamepad::Connected;
    host.set_up = [use_controls](const Common::ParamPackage& pressed) {
        const bool is_known = Fusion::Launcher::SetUpController(pressed);
        if (is_known) {
            use_controls();
        }
        return is_known;
    };
    host.use_keyboard = [use_controls, controls] {
        Settings::values.current_input_profile = controls;
        Settings::SaveProfile(Settings::values.current_input_profile_index);
        use_controls();
    };

    const auto key_of = [this](const QString& name) {
        return hotkey_registry.GetKeySequence(QStringLiteral("Main Window"), name)
            .toString(QKeySequence::NativeText);
    };
    host.key_full_screen = key_of(QStringLiteral("Fullscreen"));
    host.key_fast_forward = key_of(QStringLiteral("Turbo Mode (Hold)"));
    host.key_pause = key_of(QStringLiteral("Continue/Pause Emulation"));

    std::vector<Page> pages{Page::Games, Page::Look, Page::Controller, Page::Ready};
    if (only) {
        pages = {*only};
    } else if (!UISettings::values.seen.setup && !host.folders.isEmpty()) {
        std::erase(pages, Page::Games); // They came over from Azahar
    }

    LOG_INFO(Frontend, "First steps: {} pages", pages.size());
    {
        Fusion::Guide::Window window(this, std::move(host), std::move(pages));
        Popups::Exec(window, Popups::Shape::Page);
    }
    config->Save();
    return isVisible() && !Popups::IsClosing();
}
