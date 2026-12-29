// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <QDialog>
#include <QString>
#include <QStringList>
#include <QTimer>
#include "common/common_types.h"
#include "common/param_package.h"
#include "fusion/presets/presets.h"

class QLabel;
class QPushButton;
class QStackedWidget;

namespace Fusion::Launcher {
class ButtonWait;
}

// The first steps: a few pages for somebody new. Where are the games, how should they look, and
// which controller is there.
namespace Fusion::Guide {

enum class Page {
    Games,
    Look,
    Controller,
    Ready,
};

/// What the pages show and do. The window knows nothing else about the program.
struct Host {
    bool has_home_screen = true; ///< Some things are elsewhere in the plain list

    // Games
    QStringList folders;                 ///< Those that are there already
    std::function<QString()> add_folder; ///< Asks for one. Returns its path, empty if there is none

    // Look
    Presets::Choice look = Presets::Choice::Original; ///< What is set
    u32 scale = 2;                                    ///< The resolution of Enhanced, see Presets
    Presets::Card card = Presets::Card::Unknown;
    bool can_enhance = true; ///< The renderer has the effects
    bool has_hardware_shaders = true;
    bool has_hardware_aa = false;
    /// Uses it at once. Own means the settings as they were when the window opened.
    std::function<void(Presets::Choice)> choose_look;

    // Controller
    bool is_set_up = false;
    /// See Launcher::Gamepad::Connected()
    std::function<QString(const std::string& guid)> connected;
    /// Sets up the controller whose button this is, which gets to be A
    std::function<bool(const Common::ParamPackage& pressed)> set_up;
    std::function<void()> use_keyboard; ///< As it was when the window opened

    // Ready: the keys as they are written on them, empty if there are none
    QString key_full_screen, key_fast_forward, key_pause;
};

class Cards;
class Painted;

class Window final : public QDialog {
    Q_OBJECT
    /// The arrow of the page and B on a controller call StepBack() first, see Sheet::GoBack()
    Q_PROPERTY(bool steps_back READ StepsBack CONSTANT)
    /// The buttons of a controller are for the page, see Popups::HandleButton()
    Q_PROPERTY(bool reads_controller READ ReadsController)

public:
    /// With one page there are no steps, only a button to close it.
    Window(QWidget* parent, Host host, std::vector<Page> pages);
    ~Window() override;

    /// Goes to the page before this one. False if this is the first one.
    Q_INVOKABLE bool StepBack();

    void ShowPage(std::size_t number);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    class Area;

    enum class State {
        Away,     ///< Another page
        Waiting,  ///< For a button of the controller that is there
        Missing,  ///< There is no controller
        Unknown,  ///< There is something that SDL does not know
        SetUp,    ///< By this window
        Before,   ///< Before this window
        Keyboard, ///< Chosen instead
    };

    bool StepsBack() const {
        return true;
    }
    bool ReadsController() const {
        return wait || rest.isActive();
    }

    void AddGames(Area& area);
    void AddLook(Area& area);
    void AddController(Area& area);
    void AddReady(Area& area);

    void NextPage();
    /// Gives this button the color of the one that Enter presses.
    void SetMain(QPushButton* button);
    void UpdateFolders();
    void Choose(Presets::Choice choice);
    void Enter(State next);
    void Tick();
    void OnButton(const Common::ParamPackage& pressed);

    const Host host;
    const std::vector<Page> pages;
    std::vector<Area*> areas;

    QStackedWidget* stack;
    QPushButton* skip;
    QPushButton* back;
    QPushButton* next;

    QStringList added;
    QLabel* folders = nullptr;
    QPushButton* folder_button = nullptr;

    Cards* cards = nullptr;
    bool chose_look = false;

    State state = State::Away;
    QLabel* controller_title = nullptr;
    QLabel* controller_text = nullptr;
    QLabel* controller_note = nullptr;
    Painted* round_buttons = nullptr;
    Painted* controller_sign = nullptr;
    QPushButton* controller_button = nullptr;
    std::unique_ptr<Launcher::ButtonWait> wait;
    QString controller_name;
    bool chose_keyboard = false;
    bool set_up_here = false;
    int ticks = 0;
    QTimer timer; ///< While the controller page is there
    QTimer rest;  ///< After the button that set it up, which must not press something else
};

} // namespace Fusion::Guide
