// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include "citra_qt/bootmanager.h"
#include "citra_qt/citra_qt.h"
#include "citra_qt/configuration/config.h"
#include "citra_qt/game_list.h"
#include "citra_qt/loading_screen.h"
#include "citra_qt/popups.h"
#include "citra_qt/recompile_dialog.h"
#include "citra_qt/sun_window.h"
#include "citra_qt/uisettings.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/dumping/backend.h"
#include "core/movie.h"
#include "core/perf_stats.h"
#include "fusion/launcher/controller_setup.h"
#include "fusion/launcher/gamepad.h"
#include "fusion/launcher/style.h"
#include "network/network.h"

// What the main window does with the first steps (src/fusion/launcher/guide.h) and with Original
// and Enhanced (src/fusion/presets) while games run.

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

void GMainWindow::WatchSpeed() {
    const auto has_other_reason = [this] {
        // Paused, or not at normal speed on purpose
        if (!emu_thread->IsRunning() || system.frame_limiter.IsFrameAdvancing() ||
            Settings::is_temporary_frame_limit) {
            return true;
        }
        // Something is open, or the player is somewhere else
        if (loading_screen->isVisible() || settings_are_open || Popups::IsOpen() ||
            QApplication::activeModalWidget() || QApplication::activePopupWidget() ||
            QGuiApplication::applicationState() != Qt::ApplicationActive || isMinimized()) {
            return true;
        }
        // Other work for the processor
        const auto video = system.GetVideoDumper();
        if (IsConverting() || (recompile_dialog && recompile_dialog->IsWorking()) ||
            is_writing_video || (video && video->IsDumping())) {
            return true;
        }
        // The speed depends on a console or on other players, or must not change
        const auto room = Network::GetRoomMember().lock();
        if (show_artic_label || (room && room->IsConnected()) ||
            movie.GetPlayMode() != Core::Movie::PlayMode::None) {
            return true;
        }
        // A game waits for the screen, which here has fewer pictures than the console
        const QScreen* const screen = render_window->screen();
        return screen && screen->refreshRate() < 59.0;
    };
    if (!UISettings::values.watch_speed || !system.IsPoweredOn() || !system.perf_stats ||
        !Presets::HasEffects() || has_other_reason()) {
        slow_game.Skip();
        return;
    }
    const auto last = system.perf_stats->GetLastTenSeconds();
    if (last.end == Core::PerfStats::Clock::time_point{}) {
        slow_game.Restart(); // The game has started another one
        return;
    }
    if (const auto speed = slow_game.Add(last, Settings::GetFrameLimit())) {
        // Not inside of the timer of the status bar, which would stand still until the answer
        QTimer::singleShot(0, this, [this, speed = *speed, game = QPointer(emu_thread.get())] {
            if (game) {
                AskAboutEffects(speed);
            }
        });
    }
}

void GMainWindow::AskAboutEffects(double speed) {
    if (!emulation_running || !Presets::HasEffects() || Popups::IsOpen() ||
        QApplication::activeModalWidget()) {
        return;
    }
    LOG_INFO(Frontend, "The game runs at {:.0f} % with the effects, asking the player",
             speed * 100.0);
    const QPointer game(emu_thread.get());
    const bool was_running = game->IsRunning() && !system.frame_limiter.IsFrameAdvancing();
    if (was_running) {
        OnPauseGame();
    }

    const std::string name = RunningConfigName();
    QStringList choices{tr("Turn Off for This Game"), tr("Keep Them")};
    const bool can_be_lighter = Presets::CanBeLighter();
    if (can_be_lighter) {
        choices.prepend(tr("Make Them Lighter"));
    }
    int answer;
    {
        // The home screen has one of its own, which rests while a game runs. Without the home
        // screen, the question is a window of the system, which a controller does not get at.
        Gamepad gamepad;
        const auto update = [&gamepad] {
            gamepad.SetActive(Fusion::Launcher::CurrentStyle() &&
                              QGuiApplication::applicationState() == Qt::ApplicationActive);
        };
        connect(
            &gamepad, &Gamepad::Pressed, this,
            [](Gamepad::Button button) { Popups::HandleButton(button); }, Qt::QueuedConnection);
        // The player is in the middle of the game, and what was meant for that is no answer
        QTimer::singleShot(1500, &gamepad, [&gamepad, update] {
            connect(qApp, &QGuiApplication::applicationStateChanged, &gamepad, update);
            update();
        });
        answer = Popups::Ask(
            this, Popups::Kind::Question, tr("This game runs slowly"),
            tr("It has been at about %1% of its normal speed for a while. The effects of Enhanced "
               "may be the reason.")
                    .arg(std::lround(speed * 100.0)) +
                QStringLiteral("\n\n") +
                (can_be_lighter
                     ? tr("Ambient Occlusion, Rim Light and Sun Shadows can take less work and "
                          "look "
                          "a little coarser. Or turn off these, Smooth Motion and Smooth Models "
                          "for this game. The resolution stays.")
                     : tr("Turn off Smooth Motion, Smooth Models, Ambient Occlusion, Rim Light and "
                          "Sun Shadows for this game? The resolution stays.")) +
                QLatin1Char(' ') +
                (name.empty() ? tr("The next time you start it, they are as before.")
                              : tr("You can change that again in the settings of the game.")),
            choices, 0, static_cast<int>(choices.size()) - 1);
    }

    // The question also ends when the program does. That is no answer.
    if (game && !Popups::IsClosing()) {
        if (answer != choices.size() - 1) {
            if (can_be_lighter && answer == 0) {
                Presets::MakeEffectsLighterForThisGame();
            } else {
                Presets::TurnOffEffectsForThisGame();
                if (sun_window) {
                    sun_window->reject(); // Its next move would turn the shadows on again
                }
            }
            system.ApplySettings();
            if (!name.empty() && !QtConfig::SaveEffectsOfGame(name)) {
                Popups::Warning(this, tr("This game runs slowly"),
                                tr("The effects are changed, but that could not be written to the "
                                   "settings of the game. Look for a full disk or a folder that "
                                   "cannot be written to."));
            }
        } else {
            UISettings::values.watch_speed = false;
            config->Save();
        }
    }
    if (was_running) {
        // The button that was pressed must not do something in the game, too
        QTimer::singleShot(300, this, [this, game] {
            if (game && emulation_running && system.frame_limiter.IsFrameAdvancing()) {
                OnResumeGame(false);
            }
        });
    }
}
