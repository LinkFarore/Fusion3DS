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
#include <unordered_map>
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
#include "fusion/launcher/arrangement.h"
#include "fusion/launcher/audio.h"
#include "fusion/launcher/draw.h"
#include "fusion/launcher/gamepad.h"
#include "fusion/launcher/theme.h"

class QLineEdit;
class QMenu;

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
    /// An older recompiler made its code, so recompiling again brings something.
    bool recompiled_before = false;
    /// The last start could not use its code, so the game runs without it.
    bool recompiled_refused = false;
    bool refused_for_mod = false; ///< Because of a mod, so recompiling again does not help
    bool can_export = false;      ///< As a folder that starts only this game
    bool has_update = false;
    bool has_dlc = false;
    bool has_save_data = false;
};

/// Folder is the place on the disk. Own is the order that the player has made.
enum class SortOrder { Title, PlayTime, Size, Folder, Own };

struct HomeOptions {
    QString theme;
    int rows = 3;
    int music_volume = 60;   ///< Percent
    int effects_volume = 70; ///< Percent
    SortOrder sort = SortOrder::Title;
    bool favorites_first = true;
};

/// The home screen: a grid with the games and the player's folders, the page of a game with its
/// button to start it, and the page with the themes.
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

    /// Adds what moves a game in the grid and between folders to its menu. All of it happens once
    /// the menu is closed.
    void AddArrangeActions(QMenu& menu, const QString& path);

    const HomeOptions& Options() const {
        return options;
    }

    /// Never null.
    const std::shared_ptr<const Theme>& CurrentTheme() const {
        return theme;
    }

    /// For pictures of the home screen: ends all animations at once and waits for the theme.
    void Settle();
    void OpenGame(const QString& path);
    void OpenThemes();
    void SetTheme(const QString& id);
    QRectF TileOf(const QString& title); ///< Of a game or folder in the grid. Empty: not there

signals:
    void OptionsChanged();
    void ThemeChanged(); ///< CurrentTheme() is another one
    void LaunchRequested(const QString& path);
    void GameMenuRequested(const QString& path, const QPoint& position);
    void FavoriteToggled(quint64 program_id);
    void RecompileRequested(const QString& path, const QString& name, quint64 program_id);
    void ExportRequested(const QString& path, const QString& name, quint64 program_id);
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
    static constexpr qint64 CARRY_MS = 800; ///< A held tile over a folder opens it after that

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
        NEW_FOLDER,
        THEMES,
        BIG_TILES,
        SIZE_SLIDER,
        SMALL_TILES,
        FOLDER_BACK,
        FOLDER_NAME,
        FOLDER_MENU,
        PAGE_LEFT,
        PAGE_RIGHT,
        ADD_GAMES,
        BACK,
        LAUNCH,
        FAVORITE,
        RECOMPILE,
        EXPORT,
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

    using Entry = Arrangement::Entry; ///< A folder or a game of `games`

    /// A thing in the grid, also after the list was read anew.
    struct Name {
        int folder = 0;
        QString path;

        bool Empty() const {
            return folder == 0 && path.isEmpty();
        }
    };

    /// A tile on its way to its place, in the coordinates of a grid that is not scrolled.
    struct Slide {
        QPointF from;
        double part = 0;
        int place = 0;
    };

    /// What happens if the player lets go of a tile.
    enum class Aim {
        Place,  ///< It lands between the others
        Folder, ///< It goes into a folder
        Join,   ///< It makes a new folder with another game
        Out,    ///< It leaves the open folder
    };

    struct Target {
        Aim aim = Aim::Place;
        int place = 0;

        bool operator==(const Target&) const = default;
    };

    /// The tile in the player's hand. It has its gap in the grid all the time.
    struct Held {
        Entry what;
        int home = 0;           ///< The folder that it comes from
        int home_place = 0;     ///< Its place there
        int place = 0;          ///< Of the gap
        bool by_pointer = true; ///< It follows the mouse, otherwise it stands in its gap
        bool button = false;    ///< A button of the mouse holds it
        QPointF pointer;
        QPointF offset; ///< From the pointer to the middle of the tile. Shrinks to nothing.
        Fade lift{.target = 1, .seconds = 0.13};
        Fade shrink{.seconds = 0.12}; ///< Over something that takes it in
        double small = 1;             ///< The size that it shrinks to then
        Target target;
        QElapsedTimer target_age; ///< Since the pointer is there and not on its way any more
        double nearest = 0;       ///< It has come that close to the middle of the tile below it
        QPointF rest;             ///< Where it is seen as resting
        QElapsedTimer edge_age;   ///< Only valid at an edge that scrolls the grid
        QRect painted{};          ///< Has to be painted anew when it moves on
    };

    /// A tile that the player has let go of. What it does is done already.
    struct Landing {
        Entry what;
        QPointF from; ///< Its middle
        double scale = 1;
        double lift = 1;
        int into = 0; ///< A folder that takes it in, otherwise it lands on its own place
        Fade part{.target = 1, .seconds = 0.17};
        QRect painted{}; ///< Has to be painted anew when it moves on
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
    QRectF SeenArea(int place) const; ///< Where it is while it slides to its place
    double MaxScroll() const;
    double MaxThemeScroll() const;
    int WholeColumns() const; ///< That fit in without being cut off
    const Spot* SpotAt(const QPointF& position) const;
    const Spot* FindSpot(int id) const;
    bool IsShown(Page page) const; ///< Also while it fades out
    void ArrangeHeader();

    // Painting
    void PaintBackdrop(QPainter& painter, const QImage& picture, Theme::Motion motion,
                       Backdrop& cache, int frame, double pan, bool scrolls);
    void PaintGames(QPainter& painter);
    void PaintGrid(QPainter& painter);
    void PaintHint(QPainter& painter); ///< In place of games
    void PaintTopBar(QPainter& painter);
    void PaintBottomBar(QPainter& painter);
    void PaintHeader(QPainter& painter);
    void PaintDetails(QPainter& painter, double shown);
    void PaintThemes(QPainter& painter, double shown);
    void PaintEntry(QPainter& painter, const QRectF& area, const Entry& entry, double scale);
    void PaintTile(QPainter& painter, const QRectF& area, int game, double scale);
    /// `joined` is a game that has become a folder by this much, otherwise the folder is whole.
    void PaintFolder(QPainter& painter, const QRectF& area, int folder, double scale, double open,
                     int joined = -1, double part = 1);
    void PaintGap(QPainter& painter, const QRectF& area);
    void PaintHeld(QPainter& painter); ///< The tile in the player's hand, or one that lands
    void PaintInHand(QPainter& painter, const QPointF& center, const Entry& entry, double scale,
                     double lift);
    void PaintSlider(QPainter& painter, int id, double value, const QColor& color);
    void PaintButton(QPainter& painter, int id, const QString& text, std::optional<Draw::Glyph>,
                     const Gradient& gradient, const QColor& text_color, double text_size,
                     Draw::Weight weight);
    void PaintFocus(QPainter& painter, double opacity);
    void PaintMessage(QPainter& painter);
    enum class TilePart { Frame, Folder, OpenFolder };
    const QPixmap& TilePicture(TilePart part, int pixels);
    const QPixmap& Icon(int game, int pixels);
    const QPixmap& HeldShadow();
    void ForgetPictures(); ///< All that were made for the size of the window
    bool Dirty(const QRectF& area) const;
    double Hover(int id) const;
    double Press(int id) const;

    // Actions
    void Activate(int id);
    void Choose(int place, bool scroll);
    void ScrollTo(int place);
    const Game* ChosenGame() const; ///< Null if it is a folder, or if nothing is there
    const Game& GameAt(int index) const {
        return games[static_cast<std::size_t>(index)];
    }
    Entry EntryAt(int place) const; ///< Neither a folder nor a game if nothing is there
    Name NameOf(const Entry& entry) const;
    int PlaceOf(const Name& name) const; ///< -1: not in the grid
    int PlaceOf(const QString& path) const {
        return PlaceOf(Name{.folder = 0, .path = path});
    }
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
    void Reorder(const Name& keep);
    void ShowSortMenu();
    void AddSortActions(QMenu& menu);
    void SetSort(SortOrder order, bool favorites_first);
    void ShowPage(Page page);
    void HandleGamepad(Gamepad::Button button);
    void HandleButton(Gamepad::Button button);
    void TouchedByMouse(const QPointF& position);
    bool MouseTakesOver();       ///< Returns whether keys were used before
    bool KeysAreForGame() const; ///< While one starts, keys still come here, but are meant for it
    void NextFrame();
    void OpenDetailsMenu();

    // Folders and the own order, in home_arrange.cpp
    bool Filtering() const;   ///< Only some games are shown, and no folders
    int ShownFolder() const;  ///< 0: the grid with everything
    void UpdateArrangement(); ///< After the list of games has changed
    void SaveArrangement();
    void ReadArrangement(int tries);
    void SortGames(std::vector<int>& list) const;
    std::vector<Entry> SeenGrid()
        const;                 ///< All that is outside of folders, in the order that is set
    bool SeesOwnOrder() const; ///< The order that is set is the own one, or just like it
    void TakeSeenOrder();      ///< Makes it the own order
    /// Puts a thing at a place in the order that is seen, which is the own order from then on.
    void PlaceInOrder(const Entry& what, int folder, int place);
    /// The same if the player wants to give up another own order for that.
    void AskPlaceInOrder(const Name& name, int folder, int place);
    /// Changes something, after which the tiles slide to where they are then. `change` returns what
    /// is chosen afterwards. Tiles that are new come from `origin`.
    void SlideTo(const std::function<Name()>& change, const std::optional<QPointF>& origin = {});
    std::unordered_map<int, QPointF> TilePlaces() const;
    void StartSlides(const std::unordered_map<int, QPointF>& before,
                     const std::optional<QPointF>& origin = {});
    QString FolderTitle(int folder) const;
    QString FreeFolderName() const;
    int IndexOf(const QString& path) const; ///< In `games`, or -1
    void OpenFolder(int folder);
    void CloseFolder();
    /// Shows a folder, or 0 the grid. A tile in the hand gets its gap at `held_place`.
    void SwitchGrid(int folder, int held_place = 0);
    QPixmap GridPicture();
    void NewFolder(const QString& path, int place); ///< With a game in it if there is a path
    void AskFolderName(int folder, const QString& title);
    void RenameFolder(int folder);
    void DeleteFolder(int folder);
    void MoveToFolder(const QString& path, int folder);
    void MoveOut(const QString& path);
    void PlaceBehind(const Entry& what, int folder); ///< In the grid
    void ShowFolderMenu(int folder, const QPoint& position);
    void ShowGridMenu(const QPoint& position);
    void ShowTileMenu(int place, const QPoint& position);
    bool CanMove(); ///< Otherwise says why

    // A tile in the player's hand, in home_arrange.cpp
    void HoldReached(); ///< The button was held long enough
    /// `pointer` is where the mouse or a finger is, nothing for keys and controllers.
    void PickUp(int place, const std::optional<QPointF>& pointer);
    std::optional<QPointF> PointerForMove() const;
    void MoveHeld(int dx, int dy);
    void MoveGap(int place);
    void PointHeld(const QPointF& position);
    void HoldInGap(); ///< Out of the hand that holds the mouse, as with keys
    Target TargetAt(const QPointF& position) const;
    void UpdateTarget();
    double OffMiddle(int place, const QPointF& at) const; ///< Of a tile, 0.5 is at its edge
    bool FitsIn() const;                                  ///< Into folders and other games
    bool Joins() const; ///< The pointer has rested long enough on another game
    void PutDown();
    void PutBack(bool animate = true);
    void Land(const Landing& landing);
    void EndLanding();
    void CarryInto(int folder); ///< Opens a folder, or 0 the grid, with the tile in hand
    bool StepHeld(double dt);
    bool StepSlides(double dt);
    void ScrollAtEdge(double dt);
    void LeaveEdge();
    QPointF HeldCenter() const;
    double HeldScale() const;
    QPointF LandingCenter() const;
    QRect HeldRect(const QPointF& center, double scale) const;
    static int KeyOf(const Entry& entry) {
        return entry.folder != 0 ? -entry.folder : entry.game;
    }

    // Themes
    void ApplyTheme(std::shared_ptr<const Theme> theme);
    void LoadThemeSounds(const ThemeEntry& entry, bool welcome);
    void ReloadThemes(); ///< The player may have changed the folder
    void LoadPreviews();
    void AddThemes();
    void Import(const QStringList& paths);
    void AskDeleteTheme(int index);
    /// For questions, which may take a text for HTML. A name must not become more than a name.
    static QString InMessage(const QString& name);
    int ThemeIndex(const QString& id) const;

    // Sound and time
    void UpdateActivity();
    void PlaySound(Effect effect);
    void Animate();
    void Tick();

    HomeOptions options;
    LookUp look_up;

    std::vector<Game> games;
    std::vector<Entry> shown; ///< The places in the grid
    bool complete = false;
    bool only_favorites = false;
    int chosen = 0;      ///< Place in the grid
    Name lost_choice;    ///< The game that was chosen before the list was read anew
    bool picked = false; ///< The player has chosen it, not only the order of the list

    Arrangement arrangement;
    std::string arrangement_file;
    bool arrangement_saved = false;              ///< There is a file
    bool arrangement_unread = false;             ///< It could not be read yet
    std::atomic_bool arrangement_keep = false;   ///< See ArrangementFile
    std::atomic_bool arrangement_failed = false; ///< The last change is not in it
    int open_folder = 0;
    double outer_scroll = 0;                  ///< Columns of the grid behind the open folder
    double outer_pan = 0;                     ///< Where the background stands meanwhile
    std::map<int, std::vector<int>> contents; ///< The games of each folder in the order that is set

    std::optional<Held> held;
    std::optional<Landing> landing;
    std::function<void()> when_landed;
    std::unordered_map<int, Slide> slides; ///< By KeyOf()
    std::map<int, double>
        aim_levels; ///< Folders that open and games that turn into one, by KeyOf()
    QTimer hold_timer;
    QPointF hold_position; ///< The pointer has to stay near it
    Name pressed_thing;
    QElapsedTimer held_age; ///< Since the last tile was in the player's hand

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
    QColor count_color;    ///< Of the number of games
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
    QRectF header; ///< The tab of an open folder, with its name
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
    Fade to_grid{.at = 1, .target = 1, .seconds = 0.26}; ///< Into a folder or out of it
    QPixmap grid_before;
    QRectF panel_before;
    QRectF folder_tile; ///< Where the folder comes from or goes to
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
    std::map<std::pair<TilePart, int>, QPixmap> tile_pictures; ///< By their size in pixels
    QPixmap held_shadow;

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
    QThreadPool file_workers;
    /// Goes up with every theme, so that sounds that nobody waits for any more are not made
    std::shared_ptr<std::atomic_int> sound_run = std::make_shared<std::atomic_int>(0);
};

} // namespace Fusion::Launcher
