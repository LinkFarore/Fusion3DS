// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <vector>
#ifdef __unix__
#include <QDBusObjectPath>
#endif
#include <QFuture>
#ifdef ENABLE_QT_UPDATE_CHECKER
#include <QFutureWatcher>
#endif
#include <QMainWindow>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QTimer>
#include <QTranslator>
#include "citra_qt/compatibility_list.h"
#include "citra_qt/hotkeys.h"
#include "citra_qt/notification_led.h"
#ifdef ENABLE_QT_UPDATE_CHECKER
#include "citra_qt/update_work.h"
#endif
#include "core/core.h"
#include "core/savestate.h"
#include "fusion/launcher/gamepad.h"
#include "fusion/launcher/guide.h"
#include "fusion/news/entries.h"
#include "fusion/presets/presets.h"
#include "fusion/presets/slow_game.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/small_screen.h"
#include "fusion/standalone/standalone.h"
#include "video_core/rasterizer_interface.h"

// Needs to be included at the end due to https://bugreports.qt.io/browse/QTBUG-73263
#include <filesystem>

class AboutDialog;
class QtConfig;
class ClickableLabel;
class EmuThread;
class GameList;
enum class GameListOpenTarget;
class GameListPlaceholder;
enum class GameListShortcutTarget;
class GImageInfo;
class GPUCommandListWidget;
class GPUCommandStreamWidget;
class GraphicsBreakPointsWidget;
class GraphicsTracingWidget;
class GraphicsVertexShaderWidget;
class GRenderWindow;
class IPCRecorderWidget;
class LLEServiceModulesWidget;
class LoadingScreen;
#if MICROPROFILE_ENABLED
class MicroProfileDialog;
#endif
class MultiplayerState;
class ProfilerWidget;
class QFileOpenEvent;
template <typename>
class QFutureWatcher;
class QImage;
class QLabel;
class QProgressBar;
class QPushButton;
class QSlider;
class RegistersWidget;
enum class SettingsPage;
class WaitTreeWidget;

namespace Camera {
class QtMultimediaCameraHandlerFactory;
}

#ifdef ENABLE_DISCORD_RPC
namespace DiscordRPC {
class DiscordInterface;
}
#endif

namespace PlayTime {
class PlayTimeManager;
}

namespace Core {
class Movie;
}

namespace Ui {
class MainWindow;
}

namespace Service::AM {
enum class InstallStatus : u32;
}

namespace Service::FS {
enum class MediaType : u32;
}

int LaunchQtFrontend(int argc, char* argv[]);

class GApplicationEventFilter : public QObject {
    Q_OBJECT

public:
    /** Holds a pointer to the hotkey registry so we can catch held hotkeys */
    HotkeyRegistry* hotkey_registry = nullptr;

    /// Whether what is typed is for the game. Keys to hold only start something then.
    std::function<bool()> game_has_keyboard;

    /// Ends what is held, as when the keys are let go. That is not told while another program is in
    /// front.
    void ReleaseHeldHotkeys();

signals:
    void FileOpen(const QFileOpenEvent* event);
    void SequencePressCaught(QKeySequence seq);
    void SequenceReleaseCaught(QKeySequence seq);

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    std::set<Hotkey*> hotkeys_currently_held{};
};

class RecompileDialog;

namespace ScreenLooks {
class Window;
}
namespace SunWindow {
class Window;
}

class GMainWindow : public QMainWindow {
    Q_OBJECT

    /// Max number of recently loaded items to keep track of
    static const int max_recent_files_item = 10;

public:
    void filterBarSetChecked(bool state);
#ifdef _WIN32
    void SetCustomWindowsScrollbar();
#endif
    void UpdateUITheme();

    /// With `only_game`, it is the only one: the window starts it and closes with it.
    explicit GMainWindow(Core::System& system,
                         std::optional<Fusion::Standalone::Game> only_game = {});
    ~GMainWindow();

#ifdef ENABLE_QT_UPDATE_CHECKER
    /// What has to be started once this window is gone, after an update
    const std::optional<Fusion::Update::Place>& UpdatedPlace() const {
        return updated_place;
    }
#endif

    /// Opens what is due at the start, as soon as the event loop runs. Before that, nothing in
    /// those pages could end the program.
    void Begin();

    GameList* game_list = nullptr;
    std::unique_ptr<PlayTime::PlayTimeManager> play_time_manager;
    RecompileDialog* recompile_dialog = nullptr;
    QPushButton* recompile_button = nullptr;          ///< In the status bar while one works
    bool starts_with_game = false;                    ///< The program was started with a game
    QPointer<ScreenLooks::Window> screen_look_window; ///< Only while a game runs
    QPointer<SunWindow::Window> sun_window;           ///< The same
#ifdef ENABLE_DISCORD_RPC
    std::unique_ptr<DiscordRPC::DiscordInterface> discord_rpc;
#endif

    bool DropAction(QDropEvent* event);
    void AcceptDropEvent(QDropEvent* event);

    void OnFileOpen(const QFileOpenEvent* event);
    void OnSequencePressed(QKeySequence seq);
    void OnSequenceReleased(QKeySequence seq);
    void UninstallTitles(
        const std::vector<std::tuple<Service::FS::MediaType, u64, QString>>& titles);

public slots:
    void OnAppFocusStateChanged(Qt::ApplicationState state);
    bool GameHasKeyboard() const;
    void OnLoadComplete();

signals:

    /**
     * Signal that is emitted when a new EmuThread has been created and an emulation session is
     * about to start. At this time, the core system emulation has been initialized, and all
     * emulation handles and memory should be valid.
     *
     * @param emu_thread Pointer to the newly created EmuThread (to be used by widgets that need
     * to access/change emulation state).
     */
    void EmulationStarting(EmuThread* emu_thread);

    /**
     * Signal that is emitted when emulation is about to stop. At this time, the EmuThread and core
     * system emulation handles and memory are still valid, but are about become invalid.
     */
    void EmulationStopping();

    void UpdateProgress(std::size_t written, std::size_t total);
    void CIAInstallReport(Service::AM::InstallStatus status, QString filepath);
    void CompressFinished(bool is_compress, bool success);
    void BundleFinished(bool is_bundle, bool success);
    void CIAInstallFinished();
    void InfoLEDColorChanged();
    // Signal that tells widgets to update icons to use the current theme
    void UpdateThemedIcons();
    void InstalledTitlesChanged();

private:
    void InitializeWidgets();
    void InitializeDebugWidgets();
    void InitializeRecentFileMenuActions();
    void InitializeSaveStateMenuActions();

    void SetDefaultUIGeometry();
    void SyncMenuUISettings();
    void RestoreUIState();

    void ConnectAppEvents();
    void ConnectWidgetEvents();
    void ConnectMenuEvents();
    void UpdateMenuState();

    void PreventOSSleep();
    void AllowOSSleep();

    bool LoadROM(const QString& filename);
    void BootGame(const QString& filename);
    void ShutdownGame();
    /// Until its thread has ended, after it was asked to
    void WaitForEmulation();

#ifdef ENABLE_DISCORD_RPC
    void SetDiscordEnabled(bool state);
#endif
    void LoadAmiibo(const QString& filename);

    /**
     * Stores the filename in the recently loaded files list.
     * The new filename is stored at the beginning of the recently loaded files list.
     * After inserting the new entry, duplicates are removed meaning that if
     * this was inserted from \a OnMenuRecentFile(), the entry will be put on top
     * and remove from its previous position.
     *
     * Finally, this function calls \a UpdateRecentFiles() to update the UI.
     *
     * @param filename the filename to store
     */
    void StoreRecentFile(const QString& filename);

    /**
     * Updates the recent files menu.
     * Menu entries are rebuilt from the configuration file.
     * If there is no entry in the menu, the menu is greyed out.
     */
    void UpdateRecentFiles();

    void UpdateSaveStates();

    /**
     * If the emulation is running,
     * asks the user if he really want to close the emulator
     *
     * @return true if the user confirmed
     */
    bool ConfirmClose();
    bool ConfirmExit(); ///< All that has to be asked before the program ends
    bool IsConverting() const;
    bool ConfirmChangeGame();
    void closeEvent(QCloseEvent* event) override;

    enum {
        CREATE_SHORTCUT_MSGBOX_FULLSCREEN_PROMPT,
        CREATE_SHORTCUT_MSGBOX_SUCCESS,
        CREATE_SHORTCUT_MSGBOX_ERROR,
        CREATE_SHORTCUT_MSGBOX_APPIMAGE_VOLATILE_WARNING,
    };

    bool CreateShortcutMessagesGUI(QWidget* parent, int message, const QString& game_title);
    bool MakeShortcutIcoPath(const u64 program_id, const std::string_view game_file_name,
                             std::filesystem::path& out_icon_path);
    bool CreateShortcutLink(const std::filesystem::path& shortcut_path, const std::string& comment,
                            const std::filesystem::path& icon_path, const std::string& command,
                            const std::string& arguments, const std::string& categories,
                            const std::string& keywords, const std::string& name,
                            const bool& skip_tryexec);

    void ShowCommandOutput(std::string title, std::string message);

private slots:
    void OnResumeGame(bool first_start);
    void OnRestartGame();
    void OnPauseGame();
    void OnPauseContinueGame();
    void OnStopGame();
    void OnSaveState();
    void OnLoadState();
    /// Called whenever a user selects a game in the game list widget.
    void OnGameListLoadFile(QString game_path);
    void OnGameListOpenFolder(u64 program_id, GameListOpenTarget target);
    void OnGameListRemovePlayTimeData(u64 program_id);
    void OnGameListCreateShortcut(u64 program_id, const std::string& game_path,
                                  GameListShortcutTarget target);
    void OnGameListDumpRomFS(QString game_path, u64 program_id);
    void OnGameListRecompile(const QString& game_path, const QString& name, u64 program_id);
#ifdef ENABLE_FUSION_EXPORT
    void OnGameListExport(const QString& game_path, const QString& name, u64 program_id);
#endif
    void OnGameListDeleteRecompiled(const QString& name, u64 program_id);
    void OnGameListOpenDirectory(const QString& directory);
    void OnGameListAddDirectory();
    void OnGameListShowList(bool show);
    void OnToggleHomeScreen(bool enabled);
    void OnHomeMenu(const QPoint& position);
    void OnHomeFilesDropped(const QStringList& paths);
    /// The home screen takes the whole window until a game runs.
    void UpdateHomeChrome();
    void OnGameListOpenPerGameProperties(const QString& file);
    void OnConfigurePerGame();
    /// Opens the page for the profile of a game (game_profile.h): the one that runs, or that in
    /// `file`. `profile` is a file with a profile that it shows at once.
    void OnGameProfile(const QString& file = {}, const QString& profile = {});
    /// The same for a file whose game has to be found first
    void OnGameProfileFile(const QString& profile);
    void OnScreenLook();
    void OnNextScreenLook();
    void OnNextScreenPage();
    void OnScreenWorkshop();
    void OpenScreenWorkshop(const QImage& screens);
    /// For the game with this name of its settings only
    void KeepPieces(const std::string& game, const Fusion::Pieces::Pages& pages, u32 page);
    void OnReadyPieces();
    /// Asks once for each game that has ready-made pieces
    void OfferReadyPieces(u64 title_id);
    void OnSunShadows();
    void OnSmallScreenMoved(const Fusion::SmallScreen::Place& place);
    void OnSmallScreenMenu(const QPoint& position);
    void OnMenuLoadFile();
    void OnMenuSetUpSystemFiles();
    void OnMenuBringOver();
    void OnMenuInstallCIA();
    void OnMenuConnectArticBase();
    void OnMenuBootHomeMenu(u32 region);
    void OnUpdateProgress(std::size_t written, std::size_t total);
    void OnCIAInstallReport(Service::AM::InstallStatus status, QString filepath);
    void OnCompressFinished(bool is_compress, bool success);
    void OnBundleFinished(bool is_bundle, bool success);
    void OnCIAInstallFinished();
    void OnMenuRecentFile();
    void OnConfigure();
    void OnLoadAmiibo();
    void OnRemoveAmiibo();
    void OnOpenCitraFolder();
    void OnOpenNANDFolder();
    void OnOpenSDMCFolder();
    void OnToggleFilterBar();
    void OnDisplayTitleBars(bool);
    void InitializeHotkeys();
    void ToggleFullscreen();
    void ToggleSecondaryFullscreen();
    void ChangeScreenLayout();
    void ChangeSmallScreenPosition();
    bool IsTurboEnabled();
    void SetTurboEnabled(bool);
    void SetTurboHeld(bool);
    void ReloadTurbo();
    /// The whole lower screen large over the picture, while a key is held or until it is closed
    void ShowLowerScreen(bool is_held, bool is_open);
    void AdjustSpeedLimit(bool increase);
    void UpdateSecondaryWindowVisibility();
    void ToggleScreenLayout();
    void OnSwapScreens();
    void OnRotateScreens();
    void TriggerSwapScreens();
    void TriggerRotateScreens();
    void ShowFullscreen();
    void HideFullscreen();
    void ToggleWindowMode();
    void OnCreateGraphicsSurfaceViewer();
    void OnRecordMovie();
    void OnPlayMovie();
    void OnCloseMovie();
    void CloseRunningMovie();
    void OnSaveMovie();
    void OnCaptureScreenshot();
    void OnCompressFile();
    void OnDecompressFile();
    void OnCreateBundle();
    void OnExtractBundle();
#ifdef ENABLE_FFMPEG
    void OnDumpVideo();
    void OnStartVideoDumping();
    void StartVideoDumping(const QString& path);
    void OnStopVideoDumping();
#endif
    void OnCoreError(Core::System::ResultStatus, std::string);
    bool ShowExceptionDialog(Core::System::ResultStatus result, const std::string& details);
    /// Called whenever a user selects Help->About Azahar
    void OnMenuAboutCitra();

    void OnLanguageChanged(const QString& locale);
    void OnMouseActivity();

    void OnDecreaseVolume();
    void OnIncreaseVolume();
    void OnMute();
#ifdef ENABLE_QT_UPDATE_CHECKER
    /// Looks for a new version beside everything else, and offers it if there is one.
    void CheckForUpdateAtStart();
    /// Offers the version that has been found, as soon as nothing else is going on.
    void OfferUpdate();
#endif
    void OnSwitchDiskResources(VideoCore::LoadCallbackStage stage, std::size_t value,
                               std::size_t total, const std::string& object);
#ifdef ENABLE_DEVELOPER_OPTIONS
    void StartLaunchStressTest(const QString& game_path);
#endif

private:
    Q_INVOKABLE void OnMoviePlaybackCompleted();
    void UpdateStatusBar();
    void TellOfDamagedPack();
    void UpdateBootHomeMenuState();
    void LoadTranslation();
    void UpdateWindowTitle();
    void UpdateUISettings();
    void RetranslateStatusBar();
    void RemovePlayTimeData(u64 program_id);
    void InstallCIA(QStringList filepaths);
    void HideMouseCursor();
    void ShowMouseCursor();
    void OpenPerGameConfiguration(u64 title_id, const QString& file_name);
    void UpdateVolumeUI();
    void UpdateAPIIndicator(bool update = false);
    void UpdateStatusButtons();
    /// Without a game, takes back the settings that the last one had for itself. While the settings
    /// or a game's properties are open, it waits: they still show the values of that game, and OK
    /// would write them for all games.
    void RestoreGlobalSettings();
    /// Call it when they have been closed, after what was chosen is applied.
    void OnSettingsClosed();
    /// Like game_config_name, but for the program that runs now. The one that the player has
    /// started can have started another one.
    std::string RunningConfigName() const;
    /// Puts the small screen of the Overlay layout there, in this game or in all of them, and
    /// writes it into the settings.
    void KeepSmallScreenPlace(const Fusion::SmallScreen::Place& place, bool only_this_game);
    /// Shows something that has to be over before a game starts, and then starts the game that was
    /// chosen meanwhile.
    void HoldGames(const std::function<void()>& show);
    /// Starts it as soon as nothing is open.
    void StartHeldGame();
    void StartOnlyGame();
    /// Asks the player for the file of the game. Empty if they don't have it.
    QString FindOnlyGame();
    void EndWithOnlyGame();
    void ShowPauseMenu();
    /// Opens that menu with a controller, and lets the player use it with one.
    void ReadPauseButton();
    /// Whether something waits for the player, or is going to. Then nothing else may open.
    bool IsAsking() const;
    RecompileDialog& GetRecompileDialog();
    /// Once, before the first game that could be recompiled while it is played
    void AskAboutRecompiling(u64 title_id);
    /// Recompiles the game that has just started, if the player wants that and it is a new one.
    void RecompileNewGame();
    /// What opens by itself when the program starts without a game
    void ShowStartPages();
    /// Tells that a folder for saves is not there, if it is so.
    void TellMissingStorage();
    /// What the player wants to have from Azahar. `asked` is false if it opens by itself.
    void ShowAzaharImport(bool asked);
    /// The pages for somebody new, or `only` one of them. Returns whether the player has been
    /// through them or closed them. If the whole program was closed instead, they come again.
    Q_INVOKABLE bool ShowFirstSteps(std::optional<Fusion::Guide::Page> only = {});
    /// All of the first steps. They do not open by themselves any more afterwards.
    void OpenFirstSteps();
    /// The page about what is new in these releases
    void ShowNews(std::span<const Fusion::News::Release> releases);
    void OpenNewsTarget(Fusion::News::Target target);
    void ShowMiiFaces();
#ifdef ENABLE_QT_UPDATE_CHECKER
    /// The page that looks for a new version, or offers the one that has been found, and puts it
    /// in place. Then the program closes.
    void ShowUpdate(std::optional<UpdateFound> found = {});
    /// Why the program cannot be replaced right now. Empty if it can.
    QString UpdateHindrance() const;
#endif
    /// The settings, at one of their pages and at the control or the hotkey with this name in it
    void OpenSettings(std::optional<SettingsPage> page = {}, const char* name = nullptr);
    /// The graphics card that draws the games with the settings as they are
    Fusion::Presets::Card GraphicsCard();
    Fusion::Presets::Device GraphicsDevice() const;
    /// The resolution of Enhanced on this computer
    u32 EnhancedScale();
    /// Once a second while a game runs: asks when it stays slow with the effects of Enhanced.
    void WatchSpeed();
    /// Whether to turn them off for this game. 1.0 is full speed.
    Q_INVOKABLE void AskAboutEffects(double speed);
    void AddGamesFolder(const QString& path);
    /// Uses the settings that are in the file after `change`.
    void ChangeSettingsFile(const std::function<void()>& change);
#ifdef __unix__
    void SetGamemodeEnabled(bool state);
#endif

    std::unique_ptr<Ui::MainWindow> ui;
    Core::System& system;
    Core::Movie& movie;
    GApplicationEventFilter* filter = new GApplicationEventFilter();
    GRenderWindow* render_window;
    GRenderWindow* secondary_window;

    GameListPlaceholder* game_list_placeholder;
    LoadingScreen* loading_screen;

    // Status bar elements
    QProgressBar* progress_bar = nullptr;
    QLabel* message_label = nullptr;
    bool show_artic_label = false;
    QLabel* loading_shaders_label = nullptr;
    QLabel* artic_traffic_label = nullptr;
    QLabel* cpu_label = nullptr;
    QLabel* emu_speed_label = nullptr;
    QLabel* game_fps_label = nullptr;
    QLabel* emu_frametime_label = nullptr;
    QPushButton* graphics_api_button = nullptr;
    QPushButton* volume_button = nullptr;
    QWidget* volume_popup = nullptr;
    QSlider* volume_slider = nullptr;
    QTimer status_bar_update_timer;
    bool message_label_used_for_movie = false;
    std::string damaged_pack_told; ///< Not told again when a save state reads the pack again

    MultiplayerState* multiplayer_state = nullptr;

    enum class ExitState { None, Asking, Confirmed };
    ExitState exit_state = ExitState::None;
    int dumps = 0; ///< That are being written right now

    LedWidget* notification_led = nullptr;

    // Before `config`, which makes the first files
    const bool is_new_user;
    std::unique_ptr<QtConfig> config;

    // Fast forward: on until it is switched off, and on while a key is held
    bool turbo_mode_active = false;
    bool turbo_mode_held = false;

    // The same for the lower screen, large over the picture
    bool lower_screen_open = false;
    bool lower_screen_held = false;

    // Whether emulation is currently running in Citra.
    bool emulation_running = false;
    std::unique_ptr<EmuThread> emu_thread;
    Fusion::Presets::SlowGame slow_game; ///< For the game in it
    // The title of the game currently running
    QString game_title;
    // The path to the game currently running
    QString game_path;
    /// Set if this program is one game that runs by itself. Then there is no home screen.
    std::optional<Fusion::Standalone::Game> only_game;
    std::unique_ptr<Fusion::Launcher::Gamepad> pause_pad; ///< Only with `only_game`
    bool is_pause_menu_open = false;
    /// While `HoldGames` shows something, or is going to at the start
    bool holds_games = false;
    /// How many HoldGames() are open. On a Mac, the menu bar can open one over another.
    int open_pages = 0;
    QString held_game;
    QTimer held_game_timer;
    // The title id of the game currently running
    u64 game_title_id;
    // Fusion3DS: the file with the settings of the game currently running, as in QtConfig. Empty if
    // it cannot have any
    std::string game_config_name;
    /// Whether the settings or the properties of a game are open
    bool settings_are_open = false;

    bool auto_paused = false;
    bool workshop_is_opening = false; ///< The renderer still draws the picture for it
    bool workshop_has_paused = false;
    bool auto_muted = false;
    QTimer mouse_hide_timer;

    // Movie
    bool movie_record_on_start = false;
    QString movie_record_path;
    QString movie_record_author;

    bool movie_playback_on_start = false;
    QString movie_playback_path;

    // Video dumping
    bool video_dumping_on_start = false;
    QString video_dumping_path;
    // Whether game shutdown is delayed due to video dumping
    bool game_shutdown_delayed = false;
    QString next_game_path;          ///< Starts then
    bool closes_after_video = false; ///< The window does then
    bool is_writing_video = false;   ///< It has ended, but its file has not
    // Whether game was paused due to stopping video dumping
    bool game_paused_for_dumping = false;

    int gdbport_from_arg = -1;

    QString gl_renderer;
    /// Asked for in the background, because creating a Vulkan instance can take over a second
    QFuture<std::vector<Fusion::Presets::Device>> physical_devices;
    std::vector<QString> GetPhysicalDevices() const;

    // Debugger panes
    ProfilerWidget* profilerWidget{};
#if MICROPROFILE_ENABLED
    MicroProfileDialog* microProfileDialog{};
#endif
    RegistersWidget* registersWidget{};
    GPUCommandStreamWidget* graphicsWidget{};
    GPUCommandListWidget* graphicsCommandsWidget{};
    GraphicsBreakPointsWidget* graphicsBreakpointsWidget{};
    GraphicsVertexShaderWidget* graphicsVertexShaderWidget{};
    GraphicsTracingWidget* graphicsTracingWidget{};
    IPCRecorderWidget* ipcRecorderWidget{};
    LLEServiceModulesWidget* lleServiceModulesWidget{};
    WaitTreeWidget* waitTreeWidget{};

    QAction* actions_recent_files[max_recent_files_item];
    std::array<QAction*, Core::SaveStateSlotCount> actions_load_state;
    std::array<QAction*, Core::SaveStateSlotCount> actions_save_state;

    u32 oldest_slot;
    u64 oldest_slot_time;
    u32 newest_slot;
    u64 newest_slot_time;

    /// A save or load that was asked for. Without a slot it means the oldest or the newest one
    struct SaveStateRequest {
        Core::System::Signal signal;
        std::optional<u32> slot;
        bool operator==(const SaveStateRequest&) const = default;
    };
    void QueueSaveStateRequest(const SaveStateRequest& request);
    void RunSaveStateRequests();
    std::deque<SaveStateRequest> save_state_requests;
    QTimer save_state_request_timer;
    /// When a save to each slot was asked for that may not be on disk yet, or 0
    std::array<u64, Core::SaveStateSlotCount> pending_save_times{};
    /// The slot saved to last, other than the quick save
    std::optional<u32> last_saved_slot;

    // Secondary window actions
    QAction* action_secondary_fullscreen;
    QAction* action_secondary_toggle_screen;
    QAction* action_secondary_swap_screen;
    QAction* action_secondary_rotate_screen;

    QTranslator qtTranslator;
    QTranslator citraTranslator;

    // stores default icon theme search paths for the platform
    QStringList default_theme_paths;

    HotkeyRegistry hotkey_registry;

    std::shared_ptr<Camera::QtMultimediaCameraHandlerFactory> qt_cameras;

#ifdef ENABLE_QT_UPDATE_CHECKER
    /// The check at the start, and what it has found until `offer_timer` finds a good moment
    QFutureWatcher<UpdateFound> update_watcher;
    std::optional<UpdateFound> found_update;
    QTimer offer_timer;
    /// The new version, if the program closes only to start it
    std::optional<Fusion::Update::Place> updated_place;
#endif

#ifdef __unix__
    QDBusObjectPath wake_lock{};
#endif

protected:
    void dropEvent(QDropEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
};

Q_DECLARE_METATYPE(std::size_t);
Q_DECLARE_METATYPE(Service::AM::InstallStatus);
