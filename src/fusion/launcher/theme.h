// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <atomic>
#include <memory>
#include <vector>
#include <QColor>
#include <QImage>
#include <QRectF>
#include <QString>
#include "fusion/launcher/sound.h"
#include "fusion/launcher/synth.h"
#include "fusion/launcher/theme_file.h"

namespace Fusion::Launcher {

struct Gradient {
    QColor top;
    QColor bottom;
};

/// Everything a theme decides about the look of the home screen.
struct Theme {
    /// How a background answers when the player moves through the games.
    enum class Motion {
        Still,
        Pan,    ///< A wide picture moves along
        Flip,   ///< Three pictures, 0 1 2 0 1 2
        Bounce, ///< Three pictures, 0 1 2 1 0 1
    };

    QString id;
    QString name;

    QImage home;    ///< Behind the grid
    QImage details; ///< Behind the page of a game
    Motion home_motion = Motion::Still;
    Motion details_motion = Motion::Still;

    QImage tile;             ///< Square, transparent around its rounded corners
    double tile_icon = 0.65; ///< Width of a game's icon, as a part of the tile

    /// Folders lie on a tile, and these pictures have its size. The open one is for a folder that
    /// waits for the game in the player's hand. A preview has none.
    QImage folder, folder_open;

    QColor panel, panel_border, slot;
    QColor folder_panel, folder_border; ///< The panel with the games of a folder
    QColor bar, bar_text;
    QColor title_bar, title_text; ///< The strip below the grid with the name of the chosen game
    QColor text, text_shadow;
    QColor cursor, cursor_glow;
    Gradient button;
    QColor button_text, button_border;
    Gradient back;
    QColor back_text;
    QColor card, card_text, card_muted;
    QColor accent;
};

/// The front of a folder, where its games are shown, as parts of the tile.
QRectF FolderFront(bool open);

enum class ThemeGroup { Colors, Styles, Yours };

/// A theme that can be chosen. The pictures and sounds are only read when they are needed.
struct ThemeEntry {
    QString id; ///< "red" for a built-in one, "user/<folder>" for one of the player's own
    QString name;
    QString author;
    ThemeGroup group = ThemeGroup::Yours;
    QString folder; ///< Where its files are

    bool operator==(const ThemeEntry&) const = default;
};

/// The folder that holds the player's own themes, one folder for each.
QString UserThemeFolder();

/// The built-in themes and those in UserThemeFolder().
std::vector<ThemeEntry> ListThemes();

enum class Quality {
    Full,
    Preview, ///< Small and without the picture of the details page
};

/// Reads the pictures and colours. Null if the files are damaged. Can be called on any thread.
std::shared_ptr<const Theme> LoadTheme(const ThemeEntry& entry, Quality quality = Quality::Full);

/// The same for a theme of the console.
std::shared_ptr<Theme> MakeTheme(const ConsoleTheme& console, Quality quality);

/// Reads or makes the sounds. Takes up to a second or two. Can be called on any thread.
SoundBank LoadSounds(const ThemeEntry& entry);

struct ImportResult {
    std::vector<QString> added; ///< Ids
    int already_there = 0;
    int encrypted = 0;
    int damaged = 0;
    int not_written = 0;
};

/// Copies the themes in these files and folders into UserThemeFolder(). Can be called on any
/// thread, and ends early when `stop` gets true.
ImportResult ImportThemes(const QStringList& paths, const std::atomic_bool* stop = nullptr);

/// Whether ImportThemes() would find a theme that it can read in this file or folder. A folder in
/// which it meets a game first is a folder of games.
bool HoldsTheme(const QString& path, const std::atomic_bool* stop = nullptr);

/// Whether a folder holds a file that looks like a game and is not a theme.
bool HoldsGame(const QString& folder, const std::atomic_bool* stop = nullptr);

/// Whether a file looks like one that ImportThemes() can read, going by its name.
bool MayHoldTheme(const QString& path);

/// Moves the folder of one of the player's themes to the recycle bin, or deletes it for good.
/// Built-in ones stay.
bool DeleteTheme(const ThemeEntry& entry, bool for_good = false);

/// Enlarges a small picture with soft steps and without blocks.
QImage Enlarge(const QImage& picture, QSize size, bool smooth_steps);

} // namespace Fusion::Launcher
