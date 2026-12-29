// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <functional>
#include <string>
#include "citra_qt/beside_window.h"
#include "common/settings.h"

class QComboBox;
class QLabel;
class QSlider;
class QTimer;
class QWidget;
class QtConfig;

/// Choosing where the sun of Sun Shadows stands, and how dark its shadows are (see
/// fusion/gfx/sun.h).
namespace SunWindow {

/// Keeps a sun and shows it: for one game in the file of that game, or for all games, which takes
/// away what the running game had for itself. No other setting is applied or written. `game` is the
/// name of the game's file as in QtConfig, or empty if it has none: then its own sun stays until it
/// ends. Returns false if a file cannot be written.
bool Keep(const Settings::Sun& sun, bool only_this_game, const std::string& game,
          QtConfig& for_all);

/// The window beside a game that runs. It shows every change at once, and brings the old sun back
/// if it is closed without keeping the new one.
class Window final : public BesideWindow {
    Q_OBJECT

public:
    /// What it has to know of the game that runs.
    struct Game {
        bool can_have_own = true; ///< Whether it can have settings of its own
        std::function<bool()> is_paused;
        /// Called with the sun when one of the buttons to keep it is pressed.
        std::function<void(const Settings::Sun&, bool only_this_game)> keep;
    };

    explicit Window(Game game, QWidget* parent = nullptr);
    ~Window() override;

    /// Closes it if the settings have another sun now, which it would hide.
    void OnSettingsClosed();

    void done(int result) override;

private:
    struct Row {
        QLabel* name;
        QSlider* slider;
        QLabel* value;
    };

    void OnChanged(); ///< The player has changed something
    void Update();    ///< Shows the sun in all controls
    void UpdateNote();

    const Game game;
    const Settings::Sun before;
    Settings::Sun sun;
    bool is_updating = false;

    QComboBox* list;
    std::array<Row, 3> rows;
    WrappedText* note;
    QTimer* note_timer;
};

} // namespace SunWindow
