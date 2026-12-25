// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>
#include <QCache>
#include <QElapsedTimer>
#include <QImage>
#include <QPixmap>
#include <QRegion>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>
#include "common/common_types.h"
#include "fusion/launcher/audio.h"
#include "fusion/launcher/draw.h"
#include "fusion/launcher/gamepad.h"
#include "fusion/launcher/theme.h"

class QLineEdit;

namespace Fusion::Launcher {

struct Game {
    QString path;
    QString title;
    QString long_title;
    QString publisher;
    QImage icon; ///< 48x48, may be null
    quint64 program_id = 0;
    QString region;
    QString file_type;
    qulonglong size = 0;
    qulonglong play_seconds = 0;
    QString compatibility; ///< Empty if nobody has tested the game
    QColor compatibility_color;
    bool favorite = false;
};

/// What is only looked up when the page of a game opens.
struct GameDetails {
    QString play_time; ///< Empty if it was never played
    bool can_recompile = false;
    bool recompiled = false;
    bool has_update = false;
    bool has_dlc = false;
    bool has_save_data = false;
};

enum class SortOrder { Title, PlayTime, Size, Folder };

struct HomeOptions {
    QString theme;
    int rows = 3;
    int music_volume = 60;   ///< Percent
    int effects_volume = 70; ///< Percent
    SortOrder sort = SortOrder::Title;
    bool favorites_first = true;
};

/// The home screen: a grid with the games, the page of a game with its button to start it, and the
/// page with the themes.
class HomeScreen final : public QWidget {
    Q_OBJECT

public:
    static constexpr int MIN_ROWS = 1;
    static constexpr int MAX_ROWS = 8;

    using LookUp = std::function<GameDetails(const Game&)>;

    HomeScreen(HomeOptions options, LookUp look_up, QWidget* parent = nullptr);
    ~HomeScreen() override;

    /// In the order of the folders. The chosen game stays chosen.
    const std::vector<Game>& Games() const {
        return games;
    }
    void SetGames(std::vector<Game> games, bool complete);

    /// While a game runs there is no music, and the controller belongs to the game.
    void SetRunning(bool running);

    /// While a game loads, which may fail. The audio device is free when this returns, so that the
    /// game can open it.
    void SetLoading(bool loading);

    void FocusSearch();
    void ClearSearch();

    /// Uses the audio device and the buttons of the controller as they are set up now.
    void ReloadSettings();
    void UpdateAudio(); ///< The sound was switched on or off

    /// Shows a line at the bottom for a few seconds.
    void ShowMessage(const QString& text);

    const HomeOptions& Options() const {
        return options;
    }

    /// For pictures of the home screen: ends all animations at once and waits for the theme.
    void Settle();
    void OpenGame(const QString& path);
    void OpenThemes();
    void SetTheme(const QString& id);

signals:
    void OptionsChanged();
    void LaunchRequested(const QString& path);
    void GameMenuRequested(const QString& path, const QPoint& position);
    void FavoriteToggled(quint64 program_id);
    void RecompileRequested(const QString& path, const QString& name, quint64 program_id);
    void GameSettingsRequested(const QString& path);
    void SaveFolderRequested(quint64 program_id);
    void AddFoldersRequested(const QStringList& paths); ///< Empty: the player has yet to choose
    void MenuRequested(const QPoint& position);
    void SettingsRequested();
    void FilesDropped(const QStringList& paths); ///< No themes and no folders

protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    enum class Page { Games, Details, Themes };
    static constexpr std::size_t NUM_PAGES = 3;

    /// Things that can be pressed. Tiles and themes count on from their first number.
    enum Id : int {
        NONE = -1,
        MENU,
        SETTINGS,
        SEARCH,
        FAVORITES,
        SORT,
        THEMES,
        BIG_TILES,
        SIZE_SLIDER,
        SMALL_TILES,
        PAGE_LEFT,
        PAGE_RIGHT,
        ADD_GAMES,
        BACK,
        LAUNCH,
        FAVORITE,
        RECOMPILE,
        GAME_SETTINGS,
        SAVE_FOLDER,
        MORE,
        MUSIC_SLIDER,
        EFFECTS_SLIDER,
        ADD_THEMES,
        THEME_FOLDER,
        FIRST_THEME = 10'000,
        FIRST_DELETE = 20'000,
        FIRST_TILE = 100'000,
    };

    struct Spot {
        int id;
        QRectF area;
        QString tip;
    };

    /// Goes to its target in a fixed time, slower at both ends.
    struct Fade {
        double at = 0;
        double target = 0;
        double seconds = 0.2;

        double Eased() const {
            return at * at * (3 - 2 * at);
        }
        bool Step(double dt);
    };

    /// Follows its target, fast at first.
    struct Glide {
        double at = 0;
        double target = 0;
        double rate = 14;

        bool Step(double dt);
    };

    struct Backdrop {
        QPixmap scaled;
        QSize for_size;
        double pan = 0;
        const Theme* theme = nullptr;
    };

    // Layout
    void Arrange();
    void ArrangeGames();
    void ArrangeDetails();
    void ArrangeThemes();
    void Changed(); ///< Lays out and paints again
    int Columns() const;
    int VisibleColumns() const;
    QRectF TileArea(int place) const;
    double MaxScroll() const;
    double MaxThemeScroll() const;
    int WholeColumns() const; ///< That fit in without being cut off
    const Spot* SpotAt(const QPointF& position) const;
    const Spot* FindSpot(int id) const;
    bool IsShown(Page page) const; ///< Also while it fades out

    // Painting
    void PaintBackdrop(QPainter& painter, const QImage& picture, Theme::Motion motion,
                       Backdrop& cache, int frame, double pan, bool scrolls);
    void PaintGames(QPainter& painter);
    void PaintTopBar(QPainter& painter);
    void PaintDetails(QPainter& painter, double shown);
    void PaintThemes(QPainter& painter, double shown);
    void PaintTile(QPainter& painter, const QRectF& area, int game, double lift);
    void PaintSlider(QPainter& painter, int id, double value, const QColor& color);
    void PaintButton(QPainter& painter, int id, const QString& text, std::optional<Draw::Glyph>,
                     const Gradient& gradient, const QColor& text_color, double text_size,
                     Draw::Weight weight);
    void PaintFocus(QPainter& painter, double opacity);
    void PaintMessage(QPainter& painter);
    const QPixmap& TileFrame(int pixels);
    const QPixmap& Icon(int game, int pixels);
    void ForgetPictures(); ///< All that were made for the size of the window
    bool Dirty(const QRectF& area) const;
    double Hover(int id) const;
    double Press(int id) const;

    // Actions
    void Activate(int id);
    void Choose(int place, bool scroll);
    void ScrollTo(int place);
    const Game* ChosenGame() const;
    int PlaceOf(const QString& path) const; ///< -1: not in the grid
    void UpdateTile(int place);
    void Open(int place);
    void Close();
    void Launch();
    void Move(int dx, int dy);
    void MoveFocus(int dx, int dy);
    void ScrollBy(int columns);
    void SetScrollTarget(double target, bool sound);
    void SetRows(int rows, bool keep_place);
    void SetSlider(int id, double value);
    void SetOptions();
    void Reorder(const QString& keep);
    void ShowSortMenu();
    void ShowPage(Page page);
    void HandleGamepad(Gamepad::Button button);
    void HandleButton(Gamepad::Button button);
    void TouchedByMouse(const QPointF& position);
    bool MouseTakesOver();       ///< Returns whether keys were used before
    bool KeysAreForGame() const; ///< While one starts, keys still come here, but are meant for it
    void NextFrame();
    void OpenDetailsMenu();

    // Themes
    void ApplyTheme(std::shared_ptr<const Theme> theme);
    void LoadThemeSounds(const ThemeEntry& entry, bool welcome);
    void ReloadThemes(); ///< The player may have changed the folder
    void LoadPreviews();
    void AddThemes();
    void Import(const QStringList& paths);
    void AskDeleteTheme(int index);
    int ThemeIndex(const QString& id) const;

    // Sound and time
    void UpdateActivity();
    void PlaySound(Effect effect);
    void Animate();
    void Tick();

    HomeOptions options;
    LookUp look_up;

    std::vector<Game> games;
    std::vector<int> shown; ///< Places in the grid: indices of games
    bool complete = false;
    bool only_favorites = false;
    int chosen = 0;      ///< Place in the grid
    QString lost_choice; ///< The game that was chosen before the list was read anew
    bool picked = false; ///< The player has chosen it, not only the order of the list

    Page page = Page::Games;
    std::optional<Game> opened;
    GameDetails details;
    QRectF opened_from;
    QElapsedTimer page_age;

    std::shared_ptr<const Theme> theme;
    std::vector<ThemeEntry> themes;
    std::map<QString, QPixmap> previews;
    std::set<QString> previews_asked;
    int preview_width = 0; ///< In pixels
    int home_shade = 84;   ///< How much darker the home picture gets behind the themes, up to 255
    QString wanted_theme;  ///< Its pictures may still be on their way
    int import_running = 0;

    // Layout, in logical pixels
    bool arranged = false;
    double unit = 1;
    QRectF panel;
    double cell = 100;
    double gap = 4;
    double pad = 16;
    double grid_top = 0;
    std::array<std::vector<Spot>, NUM_PAGES> layouts;
    std::vector<Spot>* spots = &layouts[0]; ///< Of the page that is laid out or painted
    QRectF details_tile;
    QRectF details_card;
    QRectF theme_view;
    double theme_height = 0;

    // Input
    int hovered = NONE;
    int pressed = NONE;
    int focused = NONE;
    bool by_keys = false; ///< The last input came from the keyboard or a controller
    bool dragging = false;
    bool press_taken = false;
    QPointF press_position;
    double press_scroll = 0;
    QPoint last_mouse;
    double wheel_rest = 0;

    // Animation
    QTimer frame_timer;
    QTimer pulse_timer;
    QTimer rest_timer; ///< Ends a time of many changes, after which everything is drawn sharply
    QTimer sound_timer;
    QElapsedTimer frame_clock;
    QElapsedTimer pulse_clock;
    QRegion dirty; ///< What the current paint event has to paint
    Glide scroll;
    Glide theme_scroll;
    Fade to_details{.seconds = 0.24};
    Fade to_themes{.seconds = 0.22};
    Fade launching{.seconds = 0.42};
    bool launch_sent = false;
    Fade message_shown{.seconds = 0.18};
    std::function<void()> when_still; ///< Shows the theme that has been read
    Fade theme_change{.at = 1, .target = 1, .seconds = 0.35};
    QPixmap before_theme;
    std::map<int, double> hover_levels;
    bool hurried = false;
    int background_frame = 0;
    int background_step = 0;
    QElapsedTimer frame_age;

    std::array<Backdrop, 3> home_backdrops; ///< One for each picture of a background that changes
    Backdrop details_backdrop;
    QCache<quint64, QPixmap> icon_cache;
    std::map<int, QPixmap> tile_frames;

    QString message;
    QTimer message_timer;

    bool running = false;
    bool loading = false;
    QLineEdit* search = nullptr;
    AudioPlayer audio;
    bool audio_started = false;
    bool welcome_waits = false; ///< Its sound comes when the audio starts
    QElapsedTimer cursor_sound_age;
    Gamepad gamepad;
    std::shared_ptr<std::atomic_bool> closing = std::make_shared<std::atomic_bool>(false);
    QThreadPool workers;
    // Of their own, so that a chosen theme does not wait for them
    QThreadPool preview_workers;
    QThreadPool sound_workers;
    QThreadPool import_workers;
    /// Goes up with every theme, so that sounds that nobody waits for any more are not made
    std::shared_ptr<std::atomic_int> sound_run = std::make_shared<std::atomic_int>(0);
};

} // namespace Fusion::Launcher
