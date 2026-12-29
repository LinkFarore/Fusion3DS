// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <QDialog>
#include <QString>
#include "fusion/gfx/screen_look.h"

class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QTimer;
class QWidget;
class QtConfig;

/// Choosing how the finished picture looks (see fusion/gfx/screen_look.h): the list for the
/// settings, the window with the sliders, and where a look is kept.
namespace ScreenLooks {

using Fusion::Look::ScreenLook;

/// A name or a description from fusion/gfx/screen_look.h in the language of the program.
QString Translated(const char* text);

/// What a look does, for a line below the list.
QString Describe(const ScreenLook& look);

/// The same where nobody can see whether the picture is large enough for the pattern.
QString DescribeWithNeeds(const ScreenLook& look);

/// Fills a list with the ready looks.
void Fill(QComboBox& list);

/// Selects a look. One that is none of the ready ones becomes "Your own" at the end of the list.
void Select(QComboBox& list, const ScreenLook& look);

/// The selected look, or nothing if an entry that is none has been put into the list and selected.
std::optional<ScreenLook> Selected(const QComboBox& list);

/// Puts the names into the language of the program again.
void Retranslate(QComboBox& list);

/// Keeps a look and shows it: for one game in the file of that game, or for all games, which takes
/// away a look that the running game had for itself. No other setting is applied or written.
/// `game` is the name of the game's file as in QtConfig, or empty if it has none: then its own look
/// stays until it ends. Returns false if a file cannot be written.
bool Keep(const ScreenLook& look, bool only_this_game, const std::string& game, QtConfig& for_all);

/// The small window with the looks, their sliders, and the text to copy. In the settings it only
/// chooses. Beside a game it shows every change at once, and brings the old look back if it is
/// closed without keeping the new one.
class Window final : public QDialog {
    Q_OBJECT

public:
    /// What it has to know of the game that runs.
    struct Game {
        bool can_have_own = true;               ///< Whether it can have settings of its own
        std::function<float()> pixels_per_cell; ///< See Fusion::Look::PixelsPerCell
        /// Called with the look when one of the buttons to keep it is pressed.
        std::function<void(const ScreenLook&, bool only_this_game)> keep;
    };

    /// For the settings.
    explicit Window(const ScreenLook& look, QWidget* parent = nullptr);
    /// For a game that runs.
    Window(const ScreenLook& look, Game game, QWidget* parent = nullptr);
    ~Window() override;

    const ScreenLook& GetLook() const {
        return look;
    }
    /// As if the player had chosen it.
    void SetLook(const ScreenLook& look);

    /// Moves it to where it covers as little as possible of the window with the game.
    void PlaceBeside(const QWidget& other);

    void done(int result) override;

protected:
    bool event(QEvent* event) override;

private:
    struct Row {
        QLabel* name;
        QSlider* slider;
        QLabel* value;
    };

    Window(const ScreenLook& look, std::optional<Game> game, QWidget* parent);

    void OnChanged(); ///< The player has changed something
    void Update();    ///< Shows the look in all controls
    void UpdateRoom();
    void FitHeight(); ///< Of a window of its own, unless the player has changed its size
    void ResetSliders();
    void CopyText();
    void PasteText();

    const std::optional<Game> game;
    ScreenLook look;
    ScreenLook chosen; ///< The last ready look, to which the sliders go back
    std::optional<ScreenLook> tried_before;
    bool is_trying = false;
    bool is_updating = false;
    bool is_fitted = false;
    bool size_by_player = false;
    QString hint; ///< What the note says while there is nothing else to say

    QComboBox* list;
    QLabel* description;
    QLabel* warning;
    QComboBox* patterns;
    QComboBox* colors;
    std::array<Row, Fusion::Look::Sliders.size()> rows;
    QWidget* area; ///< Scrolls if there is not enough room for the sliders
    QLabel* note;
    QPushButton* main_button;
    QTimer* room_timer;
};

} // namespace ScreenLooks
