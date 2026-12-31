// Copyright 2024-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <clocale>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPalette>
#include <QSysInfo>
#include <QtConcurrent/QtConcurrentMap>
#include <QtConcurrent/QtConcurrentRun>
#include <QtGui>
#include <QtWidgets>
#include <boost/algorithm/string/replace.hpp>
#include <fmt/format.h>
#include <fmt/ostream.h>
#ifdef __APPLE__
#include <unistd.h> // for chdir
#endif
#ifdef _WIN32
#include <shlobj.h>
#include <windows.h>
#else
#include <getopt.h>
#endif
#ifdef __unix__
#include <QVariant>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QtDBus>
#include "common/linux/gamemode.h"
#endif
#include "citra_meta/common_strings.h"
#include "citra_qt/aboutdialog.h"
#include "citra_qt/applets/mii_selector.h"
#include "citra_qt/applets/swkbd.h"
#include "citra_qt/azahar_import.h"
#include "citra_qt/bootmanager.h"
#include "citra_qt/camera/qt_multimedia_camera.h"
#include "citra_qt/camera/still_image_camera.h"
#include "citra_qt/citra_qt.h"
#include "citra_qt/compatibility_list.h"
#include "citra_qt/configuration/config.h"
#include "citra_qt/configuration/configure_dialog.h"
#include "citra_qt/configuration/configure_per_game.h"
#include "citra_qt/debugger/console.h"
#include "citra_qt/debugger/graphics/graphics.h"
#include "citra_qt/debugger/graphics/graphics_breakpoints.h"
#include "citra_qt/debugger/graphics/graphics_cmdlists.h"
#include "citra_qt/debugger/graphics/graphics_surface.h"
#include "citra_qt/debugger/graphics/graphics_tracing.h"
#include "citra_qt/debugger/graphics/graphics_vertex_shader.h"
#include "citra_qt/debugger/ipc/recorder.h"
#include "citra_qt/debugger/lle_service_modules.h"
#include "citra_qt/popups.h"
#if MICROPROFILE_ENABLED
#include "citra_qt/debugger/profiler.h"
#endif
#include "citra_qt/debugger/registers.h"
#include "citra_qt/debugger/wait_tree.h"
#ifdef ENABLE_DISCORD_RPC
#include "citra_qt/discord.h"
#endif
#ifdef ENABLE_FFMPEG
#include "citra_qt/dumping/dumping_dialog.h"
#endif
#ifdef ENABLE_FUSION_EXPORT
#include "citra_qt/export_dialog.h"
#endif
#include "citra_qt/game_list.h"
#include "citra_qt/game_list_p.h"
#include "citra_qt/hotkeys.h"
#include "citra_qt/links.h"
#include "citra_qt/loading_screen.h"
#include "citra_qt/movie/movie_play_dialog.h"
#include "citra_qt/movie/movie_record_dialog.h"
#include "citra_qt/multiplayer/state.h"
#include "citra_qt/qt_image_interface.h"
#include "citra_qt/qt_swizzle.h"
#include "citra_qt/recompile_dialog.h"
#include "citra_qt/screen_look.h"
#include "citra_qt/sun_window.h"
#include "citra_qt/uisettings.h"
#include "common/play_time_manager.h"
#ifdef ENABLE_QT_UPDATE_CHECKER
#include "citra_qt/update_dialog.h"
#endif
#include "citra_qt/util/clickable_label.h"
#include "citra_qt/util/graphics_device_info.h"
#include "citra_qt/util/util.h"
#include "citra_qt/whats_new.h"
#include "common/arch.h"
#include "common/common_paths.h"
#include "common/dynamic_library.h"
#include "common/fast_cores.h"
#include "common/file_util.h"
#include "common/literals.h"
#include "common/logging/backend.h"
#include "common/logging/log.h"
#include "common/memory_detect.h"
#include "common/scm_rev.h"
#include "common/scope_exit.h"
#if CITRA_ARCH(x86_64)
#include "common/x64/cpu_detect.h"
#endif
#include "common/settings.h"
#include "common/string_util.h"
#include "common/tar_file.h"
#include "common/zstd_compression.h"
#include "core/arm/exception_handler.h"
#include "core/core.h"
#include "core/dumping/backend.h"
#include "core/file_sys/archive_extsavedata.h"
#include "core/file_sys/archive_source_sd_savedata.h"
#include "core/frontend/applets/default_applets.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "core/hle/service/nfc/nfc.h"
#include "core/hw/unique_data.h"
#include "core/loader/loader.h"
#include "core/movie.h"
#include "core/savestate.h"
#include "core/system_titles.h"
#include "fusion/cpu/arm_recomp.h"
#include "fusion/cpu/recomp_store.h"
#include "fusion/gfx/pack_files.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/import/import_folder.h"
#include "fusion/launcher/mii_faces.h"
#include "fusion/launcher/style.h"
#include "fusion/profile/game_profile.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/ready_pieces.h"
#include "fusion/setup/console_setup.h"
#include "fusion/standalone/standalone.h"
#include "input_common/main.h"
#include "ui_main.h"
#include "video_core/gpu.h"
#include "video_core/renderer_base.h"

#ifdef __APPLE__
#include "common/apple_authorization.h"
#include "common/apple_utils.h"
Q_IMPORT_PLUGIN(QDarwinCameraPermissionPlugin);
#endif

#ifdef ENABLE_DISCORD_RPC
#include "citra_qt/discord_impl.h"
#endif

#ifdef QT_STATICPLUGIN
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin);
#endif

#ifdef HAVE_SDL2
#include <SDL.h>
#endif

constexpr int default_mouse_timeout = 2500;

/**
 * "Callouts" are one-time instructional messages shown to the user. In the config settings, there
 * is a bitfield "callout_flags" options, used to track if a message has already been shown to the
 * user. This is 32-bits - if we have more than 32 callouts, we should retire and recycle old ones.
 */

const int GMainWindow::max_recent_files_item;

// There is a bug in the QT implementation on MSYS2 builds
// that cause corners to appear when the app is switched to
// fullscreen. The following code aims to fix that issue
// until it is addressed upstream. It works by manually
// disabling corners through the DWM API.
// TODO(PabloMK7): Remove once the upstream bug is solved.
#if defined(_WIN32) && !defined(_MSC_VER)
#define NEEDS_ROUND_CORNERS_FIX
#endif

#ifdef NEEDS_ROUND_CORNERS_FIX
#include <dwmapi.h>
class WindowCornerManager {
public:
    static WindowCornerManager& instance() {
        static WindowCornerManager inst;
        return inst;
    }

    void blockRoundedCorners(QWidget* widget, bool block) {
        HWND hwnd = reinterpret_cast<HWND>(widget->winId());
        DWORD pref;

        if (block) {
            pref = DWMWCP_DEFAULT;
            if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref,
                                                sizeof(pref)))) {
                original_prefs[hwnd] = pref;
            } else {
                original_prefs[hwnd] = DWMWCP_DEFAULT;
            }

            pref = DWMWCP_DONOTROUND;
            DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));
        } else {
            auto it = original_prefs.find(hwnd);
            if (it == original_prefs.end())
                return;

            pref = it->second;

            DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));

            original_prefs.erase(it);
        }
    }

private:
    WindowCornerManager() = default;
    ~WindowCornerManager() = default;

    std::unordered_map<HWND, DWORD> original_prefs;
};
#endif

static QString PrettyProductName() {
#ifdef _WIN32
    // After Windows 10 Version 2004, Microsoft decided to switch to a different notation: 20H2
    // With that notation change they changed the registry key used to denote the current version
    QSettings windows_registry(
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"),
        QSettings::NativeFormat);
    const QString release_id = windows_registry.value(QStringLiteral("ReleaseId")).toString();
    if (release_id == QStringLiteral("2009")) {
        const u32 current_build = windows_registry.value(QStringLiteral("CurrentBuild")).toUInt();
        const QString display_version =
            windows_registry.value(QStringLiteral("DisplayVersion")).toString();
        const u32 ubr = windows_registry.value(QStringLiteral("UBR")).toUInt();
        const u32 version = current_build >= 22000 ? 11 : 10;
        return QStringLiteral("Windows %1 Version %2 (Build %3.%4)")
            .arg(QString::number(version), display_version, QString::number(current_build),
                 QString::number(ubr));
    }
#endif
    return QSysInfo::prettyProductName();
}

void GMainWindow::ShowCommandOutput(std::string title, std::string message) {
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);

    BOOL isSTDOutputHandled = h != nullptr && h != INVALID_HANDLE_VALUE;

    if (isSTDOutputHandled) {
        std::cout << message << std::endl;
    } else {
        boost::replace_all(message, " ", "\u00a0"); // Non-breaking space
        boost::replace_all(message, "-", "\u2011"); // Non-breaking hyphen
        Popups::Information(this, QString::fromStdString(title), QString::fromStdString(message));
    }

#else
    std::cout << message << std::endl;
#endif
}

bool IsPrereleaseBuild() {
    return ((strstr(Common::g_build_fullname, "alpha") != NULL) ||
            (strstr(Common::g_build_fullname, "beta") != NULL) ||
            (strstr(Common::g_build_fullname, "rc") != NULL) ||
            (strstr(Common::g_build_fullname, "test") != NULL));
}

#ifdef ENABLE_QT_UPDATE_CHECKER
static bool ShouldCheckForPrereleaseUpdates() {
    const bool update_channel = UISettings::values.update_check_channel.GetValue();
    const bool using_prerelease_channel =
        (update_channel == UISettings::UpdateCheckChannels::PRERELEASE);
    return (IsPrereleaseBuild() || using_prerelease_channel);
}
#endif

/// Where our saves and settings are
static Fusion::Import::Folders OurFolders() {
    using FileUtil::UserPath;
    const auto path = [](UserPath which) { return PathFromUTF8(FileUtil::GetUserPath(which)); };
    return {path(UserPath::UserDir), path(UserPath::ConfigDir), path(UserPath::SDMCDir),
            path(UserPath::NANDDir)};
}

GMainWindow::GMainWindow(Core::System& system_, std::optional<Fusion::Standalone::Game> only_game_)
    : ui{std::make_unique<Ui::MainWindow>()}, system{system_}, movie{system.Movie()},
      is_new_user{Fusion::Import::IsNewUser(OurFolders())}, config{std::make_unique<QtConfig>()},
      emu_thread{nullptr}, only_game{std::move(only_game_)} {
    Common::Log::Initialize();
    Common::Log::Start();

    // If it was interrupted, it has to end before anybody looks for a save
    Fusion::Import::Recover(OurFolders().user);
    if (is_new_user && !only_game &&
        !Fusion::Import::FindSources(Fusion::Import::SystemPlaces()).empty()) {
        // Stays until the player has decided
        UISettings::values.azahar_import_pending = true;
        config->Save();
    }
    holds_games = UISettings::values.azahar_import_pending || !config->MissingSdmc().empty() ||
                  !config->MissingNand().empty();

    Debugger::ToggleConsole();

    QStringList args = QApplication::arguments();
    QString game_path;
    std::optional<bool> fullscreen_override;
    for (int i = 1; i < args.size(); ++i) {
        // Preserves drag/drop functionality
        if (args.size() == 2 && !args[1].startsWith(QChar::fromLatin1('-'))) {
            game_path = args[1];
            break;
        }

        // Dump video
        if (args[i] == QStringLiteral("--dump-video") || args[i] == QStringLiteral("-d")) {
            if (i >= args.size() - 1 || args[i + 1].startsWith(QChar::fromLatin1('-'))) {
                continue;
            }
            video_dumping_path = args[++i];
            video_dumping_on_start = true;
            continue;
        }

        // Launch game in fullscreen mode
        if (args[i] == QStringLiteral("--fullscreen") || args[i] == QStringLiteral("-f")) {
            fullscreen_override = true;
            continue;
        }

        // Enable GDB stub
        if (args[i] == QStringLiteral("--gdbport") || args[i] == QStringLiteral("-g")) {
            if (i >= args.size() - 1 || args[i + 1].startsWith(QChar::fromLatin1('-'))) {
                continue;
            }
            gdbport_from_arg = strtoul(args[++i].toLatin1(), NULL, 0);
            continue;
        }

        if (args[i] == QStringLiteral("--help") || args[i] == QStringLiteral("-h")) {
            ShowCommandOutput("Help", fmt::format(Common::help_string, args[0].toStdString()));
            exit(0);
        }

        if (args[i] == QStringLiteral("--install") || args[i] == QStringLiteral("-i")) {
            if (i >= args.size() - 1 || args[i + 1].startsWith(QChar::fromLatin1('-'))) {
                continue;
            }
            Service::AM::InstallStatus result = Service::AM::InstallCIA(args[++i].toStdString());
            if (result != Service::AM::InstallStatus::Success) {
                std::string failure_reason;

                if (result == Service::AM::InstallStatus::ErrorFailedToOpenFile)
                    failure_reason = "Unable to open file.";

                if (result == Service::AM::InstallStatus::ErrorFileNotFound)
                    failure_reason = "File not found.";

                if (result == Service::AM::InstallStatus::ErrorAborted)
                    failure_reason = "Install was aborted.";

                if (result == Service::AM::InstallStatus::ErrorInvalid)
                    failure_reason = "CIA is invalid.";

                if (result == Service::AM::InstallStatus::ErrorEncrypted)
                    failure_reason = "CIA is encrypted.";

                std::string failure_string = "Failed to install CIA: " + failure_reason;
                ShowCommandOutput("Failure", failure_string);
                exit((int)result +
                     2); // 2 is added here to avoid stepping on the toes of
                         // exit codes 1 and 2 which have pre-established conventional meanings
            }
            ShowCommandOutput("Success", "Installed CIA successfully.");
            exit(0);
        }

        if (args[i] == QStringLiteral("--movie-play") || args[i] == QStringLiteral("-p")) {
            if (i >= args.size() - 1 || args[i + 1].startsWith(QChar::fromLatin1('-'))) {
                continue;
            }
            movie_playback_path = args[++i];
            movie_playback_on_start = true;
            continue;
        }

        if (args[i] == QStringLiteral("--movie-record") || args[i] == QStringLiteral("-r")) {
            if (i >= args.size() - 1 || args[i + 1].startsWith(QChar::fromLatin1('-'))) {
                continue;
            }
            movie_record_path = args[++i];
            movie_record_on_start = true;
            continue;
        }

        if (args[i] == QStringLiteral("--movie-record-author") || args[i] == QStringLiteral("-a")) {
            if (i >= args.size() - 1 || args[i + 1].startsWith(QChar::fromLatin1('-'))) {
                continue;
            }
            movie_record_author = args[++i];
            continue;
        }

        if (args[i] == QStringLiteral("--multiplayer") || args[i] == QStringLiteral("-m")) {
            std::cout << "Warning: The --multiplayer option is not yet implemented for the Qt "
                         "frontend; Ignoring."
                      << std::endl;
            if (i < args.size() - 1 && !args[i + 1].startsWith(QChar::fromLatin1('-'))) {
                i++;
            }
            continue;
        }

        if (args[i] == QStringLiteral("--version") || args[i] == QStringLiteral("-v")) {
            const std::string version_string = std::string("Fusion3DS ") + Common::g_build_fullname;
            ShowCommandOutput("Version", version_string);
            exit(0);
        }

        // Launch game in windowed mode
        if (args[i] == QStringLiteral("--windowed") || args[i] == QStringLiteral("-w")) {
            fullscreen_override = false;
            continue;
        }

        // Launch game at path
        if (i == args.size() - 1 && !args[i].startsWith(QChar::fromLatin1('-'))) {
            game_path = args[i];
            continue;
        }
    }

#ifdef __unix__
    SetGamemodeEnabled(Settings::values.enable_gamemode.GetValue());
#endif

    // register types to use in slots and signals
    qRegisterMetaType<std::size_t>("std::size_t");
    qRegisterMetaType<Service::AM::InstallStatus>("Service::AM::InstallStatus");

    // Register CameraFactory
    qt_cameras = std::make_shared<Camera::QtMultimediaCameraHandlerFactory>();
    Camera::RegisterFactory("image", std::make_unique<Camera::StillImageCameraFactory>());
    Camera::RegisterFactory("qt", std::make_unique<Camera::QtMultimediaCameraFactory>(qt_cameras));

    system.RegisterInfoLEDColorChanged([this]() { emit InfoLEDColorChanged(); });

    LoadTranslation();

    if (Settings::values.pica_debugging) {
        Pica::g_debug_context = Pica::DebugContext::Construct();
    } else {
        Pica::g_debug_context.reset();
    }
    setAcceptDrops(!only_game);
    ui->setupUi(this);
    statusBar()->hide();

    // Ours at first, because some systems have a theme with the name "default" as well
    default_theme_paths = QStringList{QStringLiteral(":/icons")} + QIcon::themeSearchPaths();
    UpdateUITheme();

#ifdef ENABLE_DISCORD_RPC
    SetDiscordEnabled(UISettings::values.enable_discord_presence.GetValue());
    discord_rpc->Update(false);
#endif

    play_time_manager = std::make_unique<PlayTime::PlayTimeManager>();

    Network::Init();

    movie.SetPlaybackCompletionCallback([this] {
        QMetaObject::invokeMethod(this, "OnMoviePlaybackCompleted", Qt::BlockingQueuedConnection);
    });

    InitializeWidgets();
    Popups::SetMainWindow(this);
    InitializeDebugWidgets();
    InitializeRecentFileMenuActions();
    InitializeSaveStateMenuActions();
    InitializeHotkeys();

    SetDefaultUIGeometry();
    RestoreUIState();

    ui->action_Dump_Video->setChecked(video_dumping_on_start);
    if (fullscreen_override) {
        ui->action_Fullscreen->setChecked(*fullscreen_override);
    }
    ui->action_Close_Movie->setEnabled(movie_playback_on_start || movie_record_on_start);

    ConnectAppEvents();
    ConnectMenuEvents();
    ConnectWidgetEvents();

    LOG_INFO(Frontend, "Fusion3DS Version: {} | {}-{}", Common::g_build_fullname,
             Common::g_scm_branch, Common::g_scm_desc);
    std::string build_variant = Common::g_build_variant;
    if (build_variant == "") {
        build_variant = "N/A";
    }
    LOG_INFO(Frontend, "Build Variant: {}", build_variant);
#if CITRA_ARCH(x86_64)
    const auto& caps = Common::GetCPUCaps();
    std::string cpu_string = caps.cpu_string;
    if (caps.avx || caps.avx2 || caps.avx512) {
        cpu_string += " | AVX";
        if (caps.avx512) {
            cpu_string += "512";
        } else if (caps.avx2) {
            cpu_string += '2';
        }
        if (caps.fma) {
            cpu_string += " | FMA";
        }
    }
    LOG_INFO(Frontend, "Host CPU: {}", cpu_string);
#endif
    LOG_INFO(Frontend, "Host OS: {}", PrettyProductName().toStdString());
    const auto& mem_info = Common::GetMemInfo();
    using namespace Common::Literals;
    LOG_INFO(Frontend, "Host RAM: {:.2f} GiB", mem_info.total_physical_memory / f64{1_GiB});
    LOG_INFO(Frontend, "Host Swap: {:.2f} GiB", mem_info.total_swap_memory / f64{1_GiB});
    UpdateWindowTitle();

    QIcon azahar_icon = QIcon(QString::fromStdString(":/icons/default/256x256/azahar.png"));
    render_window->setWindowIcon(azahar_icon);
    secondary_window->setWindowIcon(azahar_icon);

    show();

    // If the theme is updated before show() it doesn't apply properly, so do it again here.
    // We still need the earlier call to make sure that the icons are set up correctly in the
    // game list.
    UpdateUITheme();
    emit UpdateThemedIcons();

#ifdef __APPLE__
    if (AppleUtils::IsRunningFromTerminal()) {
        Popups::Warning(
            this, tr("Warning"),
            tr("The `fusion3ds` executable is being run directly rather than via the Fusion3DS.app "
               "bundle.\n\n"
               "When run this way, the app may be missing certain functionality such as camera "
               "emulation.\n\n"
               "It is recommended to instead run Fusion3DS using the `open` command, e.g.:\n"
               "`open ./Fusion3DS.app`"));
    }
#endif

#ifdef ENABLE_QT_UPDATE_CHECKER
    if (UISettings::values.check_for_update_on_start && !only_game) {
        CheckForUpdateAtStart();
    }
#endif

    mouse_hide_timer.setInterval(default_mouse_timeout);
    connect(&mouse_hide_timer, &QTimer::timeout, this, &GMainWindow::HideMouseCursor);
    connect(ui->menubar, &QMenuBar::hovered, this, &GMainWindow::OnMouseActivity);

#ifdef ENABLE_OPENGL
    gl_renderer = GetOpenGLRenderer();
#endif

#ifdef ENABLE_VULKAN
    physical_devices = QtConcurrent::run(GetVulkanPhysicalDevices);
#endif

    starts_with_game = !game_path.isEmpty();
    if (only_game) {
        ui->action_Load_File->setEnabled(false); // Its keys would start another game
        holds_games = true;                      // Until Begin()
    } else if (holds_games || game_path.isEmpty()) {
        // Until Begin(). A game waits for it, because its save can come over. On a Mac, the game to
        // start with is named only later (OnFileOpen).
        holds_games = true;
        held_game = game_path;
    } else {
        BootGame(game_path);
    }
}

void GMainWindow::Begin() {
    if (only_game) {
        QTimer::singleShot(0, this, &GMainWindow::StartOnlyGame);
        return;
    }
    if (holds_games) {
        QTimer::singleShot(0, this, [this] { HoldGames([this] { ShowStartPages(); }); });
    }
}

GMainWindow::~GMainWindow() {
    Popups::SetMainWindow(nullptr);
    // Will get automatically deleted otherwise
    if (!render_window->parent()) {
        delete render_window;
    }
    filter->hotkey_registry = nullptr;

    Pica::g_debug_context.reset();
    Network::Shutdown();

    // What still reads the game list or installs a file uses this window and its members
    game_list->StopReading();
    QThreadPool::globalInstance()->waitForDone();
}

void GMainWindow::InitializeWidgets() {
    render_window = new GRenderWindow(this, emu_thread.get(), system, false);
    secondary_window = new GRenderWindow(this, emu_thread.get(), system, true);
    render_window->hide();
    secondary_window->hide();
    secondary_window->setParent(nullptr);

#ifndef ENABLE_FFMPEG
    ui->action_Dump_Video->setVisible(false);
#endif
    game_list = new GameList(*play_time_manager, this);
    ui->horizontalLayout->addWidget(game_list);
    game_list->setVisible(!only_game);

    game_list_placeholder = new GameListPlaceholder(this);
    ui->horizontalLayout->addWidget(game_list_placeholder);
    game_list_placeholder->setVisible(false);

    loading_screen = new LoadingScreen(this);
    loading_screen->hide();
    ui->horizontalLayout->addWidget(loading_screen);
    connect(loading_screen, &LoadingScreen::Hidden, this, [&] {
        loading_screen->Clear();
        if (emulation_running) {
            render_window->show();
            render_window->setFocus();
            render_window->activateWindow();
        }
    });

    InputCommon::Init();
    multiplayer_state = new MultiplayerState(system, this, game_list->GetModel(),
                                             ui->action_Leave_Room, ui->action_Show_Room);
    multiplayer_state->setVisible(false);

    UpdateBootHomeMenuState();

    // Create status bar
    message_label = new QLabel();
    // Configured separately for left alignment
    message_label->setFrameStyle(QFrame::NoFrame);
    message_label->setContentsMargins(4, 0, 4, 0);
    message_label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    statusBar()->addPermanentWidget(message_label, 1);

    progress_bar = new QProgressBar();
    progress_bar->hide();
    statusBar()->addPermanentWidget(progress_bar);

    loading_shaders_label = new QLabel();

    artic_traffic_label = new QLabel();
    artic_traffic_label->setToolTip(
        tr("Current Artic traffic speed. Higher values indicate bigger transfer loads."));

    cpu_label = new QLabel();
    cpu_label->setToolTip(tr("What runs the game's processor code. A game that was recompiled "
                             "from the application list runs on its own code."));
    emu_speed_label = new QLabel();
    emu_speed_label->setToolTip(tr("Current emulation speed. Values higher or lower than 100% "
                                   "indicate emulation is running faster or slower than a 3DS."));
    game_fps_label = new QLabel();
    game_fps_label->setToolTip(tr("How many frames per second the app is currently displaying. "
                                  "This will vary from app to app and scene to scene."));
    emu_frametime_label = new QLabel();
    emu_frametime_label->setToolTip(
        tr("Time taken to emulate a 3DS frame, not counting framelimiting or v-sync. For "
           "full-speed emulation this should be at most 16.67 ms."));

    for (auto& label : {loading_shaders_label, artic_traffic_label, cpu_label, emu_speed_label,
                        game_fps_label, emu_frametime_label}) {
        label->setVisible(false);
        label->setFrameStyle(QFrame::NoFrame);
        label->setContentsMargins(4, 0, 4, 0);
        statusBar()->addPermanentWidget(label);
    }

    // Setup Graphics API button
    graphics_api_button = new QPushButton();
    graphics_api_button->setObjectName(QStringLiteral("GraphicsAPIStatusBarButton"));
    graphics_api_button->setFocusPolicy(Qt::NoFocus);
    UpdateAPIIndicator();

    connect(graphics_api_button, &QPushButton::clicked, this, [this] { UpdateAPIIndicator(true); });

    statusBar()->insertPermanentWidget(0, graphics_api_button);

    recompile_button = new QPushButton();
    recompile_button->setObjectName(QStringLiteral("GraphicsAPIStatusBarButton"));
    recompile_button->setFocusPolicy(Qt::NoFocus);
    recompile_button->setToolTip(tr("A game is being recompiled. Click to see more, or to stop."));
    recompile_button->setVisible(false);
    connect(recompile_button, &QPushButton::clicked, this,
            [this] { Popups::Show(recompile_dialog); });
    statusBar()->insertPermanentWidget(1, recompile_button);

    volume_popup = new QWidget(this);
    volume_popup->setWindowFlags(Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint | Qt::Popup);
    volume_popup->setLayout(new QVBoxLayout());
    volume_popup->setMinimumWidth(200);

    volume_slider = new QSlider(Qt::Horizontal);
    volume_slider->setObjectName(QStringLiteral("volume_slider"));
    volume_slider->setMaximum(100);
    volume_slider->setPageStep(5);
    connect(volume_slider, &QSlider::valueChanged, this, [this](int percentage) {
        Settings::values.audio_muted = false;
        const auto value = static_cast<float>(percentage) / volume_slider->maximum();
        Settings::values.volume.SetValue(value);
        UpdateVolumeUI();
    });
    volume_popup->layout()->addWidget(volume_slider);

    volume_button = new QPushButton();
    volume_button->setObjectName(QStringLiteral("TogglableStatusBarButton"));
    volume_button->setFocusPolicy(Qt::NoFocus);
    volume_button->setCheckable(true);
    UpdateVolumeUI();
    connect(volume_button, &QPushButton::clicked, this, [&] {
        UpdateVolumeUI();
        volume_popup->setVisible(!volume_popup->isVisible());
        QRect rect = volume_button->geometry();
        QPoint bottomLeft = statusBar()->mapToGlobal(rect.topLeft());
        bottomLeft.setY(bottomLeft.y() - volume_popup->geometry().height());
        volume_popup->setGeometry(QRect(bottomLeft, QSize(rect.width(), rect.height())));
    });
    statusBar()->insertPermanentWidget(1, volume_button);

    statusBar()->addPermanentWidget(multiplayer_state->GetStatusText());
    statusBar()->addPermanentWidget(multiplayer_state->GetStatusIcon());

    QFrame* sep = new QFrame(this);
    sep->setFrameShape(QFrame::VLine);
    sep->setFrameShadow(QFrame::Sunken);
    sep->setFixedHeight(16);
    statusBar()->addPermanentWidget(sep);

    notification_led = new LedWidget();
    notification_led->setToolTip(tr("Emulated notification LED"));
    statusBar()->addPermanentWidget(notification_led);
    connect(this, &GMainWindow::InfoLEDColorChanged, this, [this] {
        auto led_color = system.GetInfoLEDColor();
        notification_led->setColor(QColor(led_color.r(), led_color.g(), led_color.b()));
    });

    statusBar()->setVisible(true);

    // Removes an ugly inner border from the status bar widgets under Linux
    setStyleSheet(QStringLiteral("QStatusBar::item{border: none;}"));

    QActionGroup* actionGroup_ScreenLayouts = new QActionGroup(this);
    actionGroup_ScreenLayouts->addAction(ui->action_Screen_Layout_Default);
    actionGroup_ScreenLayouts->addAction(ui->action_Screen_Layout_Single_Screen);
    actionGroup_ScreenLayouts->addAction(ui->action_Screen_Layout_Large_Screen);
    actionGroup_ScreenLayouts->addAction(ui->action_Screen_Layout_Side_by_Side);
    actionGroup_ScreenLayouts->addAction(ui->action_Screen_Layout_Separate_Windows);
    actionGroup_ScreenLayouts->addAction(ui->action_Screen_Layout_Hybrid_Screen);
    actionGroup_ScreenLayouts->addAction(ui->action_Screen_Layout_Custom_Layout);
    actionGroup_ScreenLayouts->addAction(ui->action_Screen_Layout_Overlay);

    QActionGroup* actionGroup_SmallPositions = new QActionGroup(this);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_TopRight);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_MiddleRight);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_BottomRight);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_TopLeft);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_MiddleLeft);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_BottomLeft);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_Above);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_Below);
    actionGroup_SmallPositions->addAction(ui->action_Small_Screen_Dragged);
}

void GMainWindow::InitializeDebugWidgets() {
    if (Pica::g_debug_context) {
        connect(ui->action_Create_Pica_Surface_Viewer, &QAction::triggered, this,
                &GMainWindow::OnCreateGraphicsSurfaceViewer);
    } else {
        ui->action_Create_Pica_Surface_Viewer->setEnabled(false);
    }

    QMenu* debug_menu = ui->menu_View_Debugging;

#if MICROPROFILE_ENABLED
    microProfileDialog = new MicroProfileDialog(this);
    microProfileDialog->hide();
    debug_menu->addAction(microProfileDialog->toggleViewAction());
#endif

    registersWidget = new RegistersWidget(system, this);
    addDockWidget(Qt::RightDockWidgetArea, registersWidget);
    registersWidget->hide();
    debug_menu->addAction(registersWidget->toggleViewAction());
    connect(this, &GMainWindow::EmulationStarting, registersWidget,
            &RegistersWidget::OnEmulationStarting);
    connect(this, &GMainWindow::EmulationStopping, registersWidget,
            &RegistersWidget::OnEmulationStopping);

    if (Pica::g_debug_context) {
        graphicsWidget = new GPUCommandStreamWidget(system, this);
        addDockWidget(Qt::RightDockWidgetArea, graphicsWidget);
        graphicsWidget->hide();
        debug_menu->addAction(graphicsWidget->toggleViewAction());

        graphicsCommandsWidget = new GPUCommandListWidget(system, this);
        addDockWidget(Qt::RightDockWidgetArea, graphicsCommandsWidget);
        graphicsCommandsWidget->hide();
        debug_menu->addAction(graphicsCommandsWidget->toggleViewAction());

        graphicsBreakpointsWidget = new GraphicsBreakPointsWidget(Pica::g_debug_context, this);
        addDockWidget(Qt::RightDockWidgetArea, graphicsBreakpointsWidget);
        graphicsBreakpointsWidget->hide();
        debug_menu->addAction(graphicsBreakpointsWidget->toggleViewAction());

        graphicsVertexShaderWidget =
            new GraphicsVertexShaderWidget(system, Pica::g_debug_context, this);
        addDockWidget(Qt::RightDockWidgetArea, graphicsVertexShaderWidget);
        graphicsVertexShaderWidget->hide();
        debug_menu->addAction(graphicsVertexShaderWidget->toggleViewAction());

        graphicsTracingWidget = new GraphicsTracingWidget(system, Pica::g_debug_context, this);
        addDockWidget(Qt::RightDockWidgetArea, graphicsTracingWidget);
        graphicsTracingWidget->hide();
        debug_menu->addAction(graphicsTracingWidget->toggleViewAction());
        connect(this, &GMainWindow::EmulationStarting, graphicsTracingWidget,
                &GraphicsTracingWidget::OnEmulationStarting);
        connect(this, &GMainWindow::EmulationStopping, graphicsTracingWidget,
                &GraphicsTracingWidget::OnEmulationStopping);
    }

    waitTreeWidget = new WaitTreeWidget(system, this);
    addDockWidget(Qt::LeftDockWidgetArea, waitTreeWidget);
    waitTreeWidget->hide();
    debug_menu->addAction(waitTreeWidget->toggleViewAction());
    connect(this, &GMainWindow::EmulationStarting, waitTreeWidget,
            &WaitTreeWidget::OnEmulationStarting);
    connect(this, &GMainWindow::EmulationStopping, waitTreeWidget,
            &WaitTreeWidget::OnEmulationStopping);

    lleServiceModulesWidget = new LLEServiceModulesWidget(this);
    addDockWidget(Qt::RightDockWidgetArea, lleServiceModulesWidget);
    lleServiceModulesWidget->hide();
    debug_menu->addAction(lleServiceModulesWidget->toggleViewAction());
    connect(this, &GMainWindow::EmulationStarting,
            [this] { lleServiceModulesWidget->setDisabled(true); });
    connect(this, &GMainWindow::EmulationStopping, waitTreeWidget,
            [this] { lleServiceModulesWidget->setDisabled(false); });

    ipcRecorderWidget = new IPCRecorderWidget(system, this);
    addDockWidget(Qt::RightDockWidgetArea, ipcRecorderWidget);
    ipcRecorderWidget->hide();
    debug_menu->addAction(ipcRecorderWidget->toggleViewAction());
    connect(this, &GMainWindow::EmulationStarting, ipcRecorderWidget,
            &IPCRecorderWidget::OnEmulationStarting);
}

void GMainWindow::InitializeRecentFileMenuActions() {
    for (int i = 0; i < max_recent_files_item; ++i) {
        actions_recent_files[i] = new QAction(this);
        actions_recent_files[i]->setVisible(false);
        connect(actions_recent_files[i], &QAction::triggered, this, &GMainWindow::OnMenuRecentFile);

        ui->menu_recent_files->addAction(actions_recent_files[i]);
    }
    ui->menu_recent_files->addSeparator();
    QAction* action_clear_recent_files = new QAction(this);
    action_clear_recent_files->setText(tr("Clear Recent Files"));
    connect(action_clear_recent_files, &QAction::triggered, this, [this] {
        UISettings::values.recent_files.clear();
        UpdateRecentFiles();
    });
    ui->menu_recent_files->addAction(action_clear_recent_files);

    UpdateRecentFiles();
}

void GMainWindow::InitializeSaveStateMenuActions() {
    for (u32 i = 0; i < Core::SaveStateSlotCount; ++i) {
        actions_load_state[i] = new QAction(this);
        actions_load_state[i]->setData(i);
        connect(actions_load_state[i], &QAction::triggered, this, &GMainWindow::OnLoadState);
        if (i > 0)
            ui->menu_Load_State->addAction(actions_load_state[i]);
        actions_save_state[i] = new QAction(this);
        actions_save_state[i]->setData(i);
        connect(actions_save_state[i], &QAction::triggered, this, &GMainWindow::OnSaveState);
        if (i > 0)
            ui->menu_Save_State->addAction(actions_save_state[i]);
    }

    connect(ui->action_Load_from_Newest_Slot, &QAction::triggered, this,
            [this] { QueueSaveStateRequest({Core::System::Signal::Load, std::nullopt}); });
    connect(ui->action_Save_to_Oldest_Slot, &QAction::triggered, this,
            [this] { QueueSaveStateRequest({Core::System::Signal::Save, std::nullopt}); });

    // Quick save / load uses slot
    connect(ui->action_Quick_Save, &QAction::triggered, this,
            [this] { QueueSaveStateRequest({Core::System::Signal::Save, 0}); });
    connect(ui->action_Quick_Load, &QAction::triggered, this,
            [this] { QueueSaveStateRequest({Core::System::Signal::Load, 0}); });

    save_state_request_timer.setSingleShot(true);
    connect(&save_state_request_timer, &QTimer::timeout, this, &GMainWindow::RunSaveStateRequests);

    connect(ui->menu_Load_State->menuAction(), &QAction::hovered, this,
            &GMainWindow::UpdateSaveStates);
    connect(ui->menu_Save_State->menuAction(), &QAction::hovered, this,
            &GMainWindow::UpdateSaveStates);

    UpdateSaveStates();
}

void GMainWindow::InitializeHotkeys() {
    hotkey_registry.LoadHotkeys();
    hotkey_registry.buttonMonitor.start(16);
    LOG_DEBUG(Frontend, "Initializing hotkeys");
    const QString main_window = QStringLiteral("Main Window");
    const QString fullscreen = QStringLiteral("Fullscreen");

    // QAction Hotkeys
    const auto link_action_shortcut = [&](QAction* action, const QString& action_name,
                                          const bool primary_only = false,
                                          const bool auto_repeat = false) {
        static const QString main_window = QStringLiteral("Main Window");
        auto context = hotkey_registry.GetShortcutContext(main_window, action_name);
        auto shortcut = hotkey_registry.GetKeySequence(main_window, action_name);
        action->setShortcut(shortcut);
        action->setShortcutContext(context);
        action->setAutoRepeat(auto_repeat);
        this->addAction(action);
        // handle the shortcuts that are different per-screen
        if (context == Qt::WidgetShortcut) {
            render_window->addAction(action);
            if (!primary_only) {
                secondary_window->addAction(action);
            }
        }
        hotkey_registry.SetAction(main_window, action_name, action);
    };

    link_action_shortcut(ui->action_Load_File, QStringLiteral("Load File"));
    link_action_shortcut(ui->action_Load_Amiibo, QStringLiteral("Load Amiibo"));
    link_action_shortcut(ui->action_Remove_Amiibo, QStringLiteral("Remove Amiibo"));
    link_action_shortcut(ui->action_Exit, QStringLiteral("Exit Fusion3DS"));
    link_action_shortcut(ui->action_Restart, QStringLiteral("Restart Emulation"));
    link_action_shortcut(ui->action_Pause, QStringLiteral("Continue/Pause Emulation"));
    link_action_shortcut(ui->action_Stop, QStringLiteral("Stop Emulation"));
    link_action_shortcut(ui->action_Fast_Forward, QStringLiteral("Toggle Turbo Mode"));
    link_action_shortcut(ui->action_Configure, QStringLiteral("Configure"));
    link_action_shortcut(ui->action_Next_Screen_Page, QStringLiteral("Next Screen Page"));
    link_action_shortcut(ui->action_Show_Lower_Screen, QStringLiteral("Show Lower Screen Large"));
    link_action_shortcut(ui->action_Configure_Current_Game,
                         QStringLiteral("Configure Current Application"));
    link_action_shortcut(ui->action_Show_Filter_Bar, QStringLiteral("Toggle Filter Bar"));
    link_action_shortcut(ui->action_Show_Status_Bar, QStringLiteral("Toggle Status Bar"));
    link_action_shortcut(ui->action_Fullscreen, fullscreen);
    link_action_shortcut(ui->action_Capture_Screenshot, QStringLiteral("Capture Screenshot"));
    link_action_shortcut(ui->action_Debug_Pause, QStringLiteral("Debug Pause"));
    link_action_shortcut(ui->action_Debug_Resume, QStringLiteral("Debug Resume"));
    link_action_shortcut(ui->action_Debug_Step, QStringLiteral("Debug Step"), false, true);
    link_action_shortcut(ui->action_Debug_Unschedule_All, QStringLiteral("Debug Unschedule All"));
    link_action_shortcut(ui->action_Debug_Schedule_All, QStringLiteral("Debug Schedule All"));
    link_action_shortcut(ui->action_Screen_Layout_Swap_Screens, QStringLiteral("Swap Screens"));
    link_action_shortcut(ui->action_Screen_Layout_Upright_Screens,
                         QStringLiteral("Rotate Screens Upright"));
    link_action_shortcut(ui->action_Advance_Frame, QStringLiteral("Advance Frame"));
    link_action_shortcut(ui->action_Load_from_Newest_Slot,
                         QStringLiteral("Load from Newest Non-Quicksave Slot"));
    link_action_shortcut(ui->action_Save_to_Oldest_Slot,
                         QStringLiteral("Save to Oldest Non-Quicksave Slot"));
    link_action_shortcut(ui->action_Quick_Save, QStringLiteral("Quick Save"));
    link_action_shortcut(ui->action_Quick_Load, QStringLiteral("Quick Load"));
    link_action_shortcut(ui->action_View_Lobby, QStringLiteral("Multiplayer Browse Public Rooms"));
    link_action_shortcut(ui->action_Start_Room, QStringLiteral("Multiplayer Create Room"));
    link_action_shortcut(ui->action_Connect_To_Room,
                         QStringLiteral("Multiplayer Direct Connect to Room"));
    link_action_shortcut(ui->action_Show_Room, QStringLiteral("Multiplayer Show Current Room"));
    link_action_shortcut(ui->action_Leave_Room, QStringLiteral("Multiplayer Leave Room"));

    // QShortcut Hotkeys
    const auto connect_shortcut = [&](const QString& action_name, const auto& function) {
        const auto* hotkey = hotkey_registry.GetHotkey(main_window, action_name, this);
        connect(hotkey, &QShortcut::activated, this, function);
    };

    connect_shortcut(QStringLiteral("Toggle Screen Layout"), &GMainWindow::ToggleScreenLayout);
    connect_shortcut(QStringLiteral("Next Screen Look"), &GMainWindow::OnNextScreenLook);
    connect_shortcut(QStringLiteral("Toggle Overlay Screen"), [&] {
        if (Settings::values.layout_option.GetValue() == Settings::LayoutOption::Overlay) {
            Settings::values.hide_overlay = !Settings::values.hide_overlay.GetValue();
            // Only the picture changes, so that nothing has to be made anew
            render_window->OnFramebufferSizeChanged();
        }
    });
    connect_shortcut(QStringLiteral("Exit Fullscreen"), [&] {
        if (only_game) {
            ShowPauseMenu(); // There is no menu bar
            return;
        }
        if (emulation_running) {
            if (secondary_window->isActiveWindow()) {
                if (secondary_window->isFullScreen()) {
                    ToggleSecondaryFullscreen();
                }
            } else {
                ui->action_Fullscreen->setChecked(false);
                ToggleFullscreen();
            }
        }
    });

    connect_shortcut(QStringLiteral("Toggle Per-Application Speed"), [&] {
        if (!hotkey_registry
                 .GetKeySequence(QStringLiteral("Main Window"), QStringLiteral("Toggle Turbo Mode"))
                 .isEmpty()) {
            return;
        }
        Settings::values.frame_limit.SetGlobal(!Settings::values.frame_limit.UsingGlobal());
        UpdateStatusBar();
    });
    connect_shortcut(QStringLiteral("Toggle Texture Dumping"),
                     [&] { Settings::values.dump_textures = !Settings::values.dump_textures; });
    connect_shortcut(QStringLiteral("Toggle Custom Textures"),
                     [&] { Settings::values.custom_textures = !Settings::values.custom_textures; });

    connect_shortcut(QStringLiteral("Enable Turbo"), [&] { GMainWindow::SetTurboEnabled(true); });

    connect_shortcut(QStringLiteral("Disable Turbo"), [&] { GMainWindow::SetTurboEnabled(false); });

    connect_shortcut(QStringLiteral("Increase Speed Limit"), [&] { AdjustSpeedLimit(true); });
    connect_shortcut(QStringLiteral("Decrease Speed Limit"), [&] { AdjustSpeedLimit(false); });

    connect_shortcut(QStringLiteral("Audio Mute/Unmute"), &GMainWindow::OnMute);
    connect_shortcut(QStringLiteral("Audio Volume Down"), &GMainWindow::OnDecreaseVolume);
    connect_shortcut(QStringLiteral("Audio Volume Up"), &GMainWindow::OnIncreaseVolume);

    // We use "static" here in order to avoid capturing by lambda due to a MSVC bug, which makes the
    // variable hold a garbage value after this function exits
    static constexpr u16 FACTOR_3D_STEP = 5;
    connect_shortcut(QStringLiteral("Decrease 3D Factor"), [this] {
        const auto factor_3d = Settings::values.factor_3d.GetValue();
        if (factor_3d > 0) {
            if (factor_3d % FACTOR_3D_STEP != 0) {
                Settings::values.factor_3d = factor_3d - (factor_3d % FACTOR_3D_STEP);
            } else {
                Settings::values.factor_3d = factor_3d - FACTOR_3D_STEP;
            }
            UpdateStatusBar();
        }
    });
    connect_shortcut(QStringLiteral("Increase 3D Factor"), [this] {
        const auto factor_3d = Settings::values.factor_3d.GetValue();
        if (factor_3d < 255) {
            if (factor_3d % FACTOR_3D_STEP != 0) {
                Settings::values.factor_3d =
                    factor_3d + FACTOR_3D_STEP - (factor_3d % FACTOR_3D_STEP);
            } else {
                Settings::values.factor_3d = factor_3d + FACTOR_3D_STEP;
            }
            UpdateStatusBar();
        }
    });

    // handle the Turbo Hold hotkey (use the same pattern for others!)
    const QString turbo_hold = QStringLiteral("Turbo Mode (Hold)");
    const QKeySequence turbo_seq = hotkey_registry.GetKeySequence(main_window, turbo_hold);
    auto turbo_callback = [this](bool held) { SetTurboHeld(held); };
    hotkey_registry.SetHoldCallback(main_window, turbo_hold, turbo_callback);
    hotkey_registry.SetHoldCallback(
        main_window, QStringLiteral("Show Lower Screen Large (Hold)"),
        [this](bool held) { ShowLowerScreen(held, lower_screen_open); });
}

void GMainWindow::SetDefaultUIGeometry() {
    // geometry: 55% of the window contents are in the upper screen half, 45% in the lower half
    const QRect screenRect = screen()->geometry();

    const int w = screenRect.width() * 2 / 3;
    const int h = screenRect.height() * 2 / 3; // Room for the tiles of the home screen
    const int x = (screenRect.x() + screenRect.width()) / 2 - w / 2;
    const int y = (screenRect.y() + screenRect.height()) / 2 - h * 55 / 100;

    setGeometry(x, y, w, h);
}

void GMainWindow::RestoreUIState() {
    restoreGeometry(UISettings::values.geometry);
    restoreState(UISettings::values.state);
    render_window->restoreGeometry(UISettings::values.renderwindow_geometry);
    secondary_window->restoreGeometry(UISettings::values.secondarywindow_geometry);
#if MICROPROFILE_ENABLED
    microProfileDialog->restoreGeometry(UISettings::values.microprofile_geometry);
    microProfileDialog->setVisible(UISettings::values.microprofile_visible.GetValue());
#endif

    game_list->LoadInterfaceLayout();

    ui->action_Single_Window_Mode->setChecked(UISettings::values.single_window_mode.GetValue());
    ToggleWindowMode();

    ui->action_Fullscreen->setChecked(UISettings::values.fullscreen.GetValue());
    SyncMenuUISettings();

    ui->action_Display_Dock_Widget_Headers->setChecked(
        UISettings::values.display_titlebar.GetValue());
    OnDisplayTitleBars(ui->action_Display_Dock_Widget_Headers->isChecked());

    ui->action_Show_Filter_Bar->setChecked(UISettings::values.show_filter_bar.GetValue());
    game_list->SetFilterVisible(ui->action_Show_Filter_Bar->isChecked());

    ui->action_Show_Status_Bar->setChecked(UISettings::values.show_status_bar.GetValue());
    statusBar()->setVisible(ui->action_Show_Status_Bar->isChecked());

    ui->action_Home_Screen->setChecked(game_list->HasHomeScreen());
    UpdateHomeChrome();
}

void GMainWindow::OnAppFocusStateChanged(Qt::ApplicationState state) {
    if (state != Qt::ApplicationHidden && state != Qt::ApplicationInactive &&
        state != Qt::ApplicationActive) {
        LOG_DEBUG(Frontend, "ApplicationState unusual flag: {} ", state);
    }
    if (state != Qt::ApplicationActive) {
        filter->ReleaseHeldHotkeys();
    }
    if (!emulation_running || !emu_thread) { // Its thread ends before the last messages of a game
        return;
    }
    if (UISettings::values.pause_when_in_background) {
        // A game that is paused still has a running thread, which waits for the next frame
        const bool paused = !emu_thread->IsRunning() || system.frame_limiter.IsFrameAdvancing();
        if (!paused && (state & (Qt::ApplicationHidden | Qt::ApplicationInactive))) {
            auto_paused = true;
            OnPauseGame();
        } else if (auto_paused && state == Qt::ApplicationActive) {
            auto_paused = false;
            if (paused) {
                OnResumeGame(false);
            }
        }
    }
    if (UISettings::values.mute_when_in_background) {
        if (!Settings::values.audio_muted &&
            (state & (Qt::ApplicationHidden | Qt::ApplicationInactive))) {
            Settings::values.audio_muted = true;
            auto_muted = true;
        } else if (auto_muted && state == Qt::ApplicationActive) {
            Settings::values.audio_muted = false;
            auto_muted = false;
        }
        UpdateVolumeUI();
    }
}

// helper method to check if a keyevent matches a key sequence.
bool matchesKeyEvent(const QKeyEvent* event, const QKeySequence& seq) {
    if (seq.isEmpty())
        return false;

    int seqKey = seq[0];
    int eventKey = (event->key() | event->modifiers());
    return eventKey == seqKey;
}

// Returns true if releasing the key in `event` should count as releasing `seq`,
// i.e. the event is the sequence's main key or one of the sequence's modifiers.
static bool releaseBreaksSequence(const QKeyEvent* event, const QKeySequence& seq) {
    if (seq.isEmpty())
        return false;

    const int main_key = seq[0].key();
    const Qt::KeyboardModifiers mods = seq[0].keyboardModifiers();

    switch (event->key()) {
    case Qt::Key_Control:
        return mods.testFlag(Qt::ControlModifier);
    case Qt::Key_Shift:
        return mods.testFlag(Qt::ShiftModifier);
    case Qt::Key_Alt:
        return mods.testFlag(Qt::AltModifier);
    case Qt::Key_Meta:
        return mods.testFlag(Qt::MetaModifier);
    case Qt::Key_Backtab: // Tab, when Shift went down in the meantime
        return main_key == Qt::Key_Tab || main_key == Qt::Key_Backtab;
    default:
        return event->key() == main_key;
    }
}

bool GApplicationEventFilter::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::FileOpen) {
        emit FileOpen(static_cast<QFileOpenEvent*>(event));
        return true;
    }

    if (hotkey_registry != nullptr &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {

        QKeyEvent* key = static_cast<QKeyEvent*>(event);
        for (auto const hk : hotkey_registry->hold_hotkeys) {
            auto& seq = hk->keyseq;
            if (seq.isEmpty() || !hk->hold_callback)
                continue;
            if (matchesKeyEvent(key, seq)) {
                if (hotkeys_currently_held.contains(hk)) {
                    return true; // It repeats, also when a dialog has opened since
                }
                if (!game_has_keyboard || !game_has_keyboard()) {
                    continue; // Tab goes from one control to the next, for example
                }
                hotkeys_currently_held.insert(hk);
                hk->hold_callback(true);
                return true;
            }
        }
    } else if (event->type() == QEvent::KeyRelease) {
        QKeyEvent* key = static_cast<QKeyEvent*>(event);
        if (key->isAutoRepeat()) {
            return false;
        }
        const auto pressed = hotkeys_currently_held;
        bool handled = false;
        for (auto hk : pressed) {
            auto& seq = hk->keyseq;
            if (releaseBreaksSequence(key, seq)) {
                hotkeys_currently_held.erase(hk);
                if (hk->hold_callback)
                    hk->hold_callback(false);
                handled = true;
            }
        }
        return handled;
    }
    return false;
}

void GApplicationEventFilter::ReleaseHeldHotkeys() {
    for (Hotkey* const hk : std::exchange(hotkeys_currently_held, {})) {
        if (hk->hold_callback) {
            hk->hold_callback(false);
        }
    }
}

bool GMainWindow::GameHasKeyboard() const {
    if (!emulation_running || Popups::IsOpen() || QApplication::activeModalWidget() ||
        QApplication::activePopupWidget()) {
        return false;
    }
    const QWidget* const window = QApplication::activeWindow();
    if (window != this) {
        return window && (window == render_window || window == secondary_window);
    }
    // The list of games stays in this window when the game has one of its own, and the debugger's
    // parts can be docked here
    const QWidget* widget = QApplication::focusWidget();
    while (widget && widget != this) {
        if (widget == game_list || widget == game_list_placeholder ||
            qobject_cast<const QDockWidget*>(widget)) {
            return false;
        }
        widget = widget->parentWidget();
    }
    return true;
}

void GMainWindow::ConnectAppEvents() {
    filter->hotkey_registry = &hotkey_registry;
    filter->game_has_keyboard = [this] { return GameHasKeyboard(); };
    QGuiApplication::instance()->installEventFilter(filter);

    connect(filter, &GApplicationEventFilter::FileOpen, this, &GMainWindow::OnFileOpen);
    held_game_timer.setSingleShot(true);
    connect(&held_game_timer, &QTimer::timeout, this, &GMainWindow::StartHeldGame);
#ifdef ENABLE_QT_UPDATE_CHECKER
    offer_timer.setSingleShot(true);
    connect(&offer_timer, &QTimer::timeout, this, &GMainWindow::OfferUpdate);
#endif
}

void GMainWindow::ConnectWidgetEvents() {
    connect(game_list, &GameList::GameChosen, this, &GMainWindow::OnGameListLoadFile);
    connect(game_list, &GameList::OpenDirectory, this, &GMainWindow::OnGameListOpenDirectory);
    connect(game_list, &GameList::OpenFolderRequested, this, &GMainWindow::OnGameListOpenFolder);
    connect(game_list, &GameList::RemovePlayTimeRequested, this,
            &GMainWindow::OnGameListRemovePlayTimeData);
    connect(game_list, &GameList::CreateShortcut, this, &GMainWindow::OnGameListCreateShortcut);
    connect(game_list, &GameList::DumpRomFSRequested, this, &GMainWindow::OnGameListDumpRomFS);
    connect(game_list, &GameList::RecompileRequested, this, &GMainWindow::OnGameListRecompile);
#ifdef ENABLE_FUSION_EXPORT
    connect(game_list, &GameList::ExportRequested, this, &GMainWindow::OnGameListExport);
#endif
    connect(game_list, &GameList::DeleteRecompiledRequested, this,
            &GMainWindow::OnGameListDeleteRecompiled);
    connect(game_list, &GameList::AddDirectory, this, &GMainWindow::OnGameListAddDirectory);
    connect(game_list_placeholder, &GameListPlaceholder::AddDirectory, this,
            &GMainWindow::OnGameListAddDirectory);
    connect(game_list, &GameList::ShowList, this, &GMainWindow::OnGameListShowList);
    connect(game_list, &GameList::HomeMenuRequested, this, &GMainWindow::OnHomeMenu);
    connect(game_list, &GameList::HomeThemeChanged, this, [this] {
        UpdateUITheme();
        emit UpdateThemedIcons();
    });
    connect(game_list, &GameList::ConfigureRequested, this, &GMainWindow::OnConfigure);
    connect(game_list, &GameList::FilesDropped, this, &GMainWindow::OnHomeFilesDropped);
    connect(game_list, &GameList::PopulatingCompleted, this,
            [this] { multiplayer_state->UpdateGameList(game_list->GetModel()); });
#ifdef ENABLE_DEVELOPER_OPTIONS
    connect(game_list, &GameList::StartingLaunchStressTest, this,
            &GMainWindow::StartLaunchStressTest);
#endif

    connect(game_list, &GameList::OpenPerGameGeneralRequested, this,
            &GMainWindow::OnGameListOpenPerGameProperties);
    connect(game_list, &GameList::GameProfileRequested, this,
            [this](const QString& file) { OnGameProfile(file); });

    connect(this, &GMainWindow::EmulationStarting, render_window,
            &GRenderWindow::OnEmulationStarting);
    connect(this, &GMainWindow::EmulationStopping, render_window,
            &GRenderWindow::OnEmulationStopping);
    connect(render_window, &GRenderWindow::SmallScreenMoved, this,
            &GMainWindow::OnSmallScreenMoved);
    connect(render_window, &GRenderWindow::SmallScreenMenuRequested, this,
            &GMainWindow::OnSmallScreenMenu);
    connect(this, &GMainWindow::EmulationStarting, secondary_window,
            &GRenderWindow::OnEmulationStarting);
    connect(this, &GMainWindow::EmulationStopping, secondary_window,
            &GRenderWindow::OnEmulationStopping);

    connect(&status_bar_update_timer, &QTimer::timeout, this, &GMainWindow::UpdateStatusBar);
    connect(&status_bar_update_timer, &QTimer::timeout, this, &GMainWindow::TellOfDamagedPack);

    connect(this, &GMainWindow::UpdateProgress, this, &GMainWindow::OnUpdateProgress);
    connect(this, &GMainWindow::CIAInstallReport, this, &GMainWindow::OnCIAInstallReport);
    connect(this, &GMainWindow::CIAInstallFinished, this, &GMainWindow::OnCIAInstallFinished);
    connect(this, &GMainWindow::CompressFinished, this, &GMainWindow::OnCompressFinished);
    connect(this, &GMainWindow::BundleFinished, this, &GMainWindow::OnBundleFinished);
    connect(this, &GMainWindow::UpdateThemedIcons, multiplayer_state,
            &MultiplayerState::UpdateThemedIcons);
}

void GMainWindow::ConnectMenuEvents() {
    const auto connect_menu = [&](QAction* action, const auto& event_fn,
                                  QAction::MenuRole role = QAction::NoRole) {
        action->setMenuRole(role);
        connect(action, &QAction::triggered, this, event_fn);
        // Add actions to this window so that hiding menus in fullscreen won't disable them
        addAction(action);
        // Add actions to the render window so that they work outside of single window mode
        render_window->addAction(action);
    };

    // File
    connect_menu(ui->action_Load_File, &GMainWindow::OnMenuLoadFile);
    connect_menu(ui->action_Install_CIA, &GMainWindow::OnMenuInstallCIA);
    connect_menu(ui->action_Connect_Artic, &GMainWindow::OnMenuConnectArticBase);
    connect_menu(ui->action_Setup_System_Files, &GMainWindow::OnMenuSetUpSystemFiles);
    connect(ui->action_Mii_Faces, &QAction::triggered, this, &GMainWindow::ShowMiiFaces);
    connect_menu(ui->action_Bring_Over, &GMainWindow::OnMenuBringOver);
    for (u32 region = 0; region < Core::NUM_SYSTEM_TITLE_REGIONS; region++) {
        connect_menu(ui->menu_Boot_Home_Menu->actions().at(region),
                     [this, region] { OnMenuBootHomeMenu(region); });
    }
    connect_menu(ui->action_Exit, &QMainWindow::close, QAction::QuitRole);
    connect_menu(ui->action_Load_Amiibo, &GMainWindow::OnLoadAmiibo);
    connect_menu(ui->action_Remove_Amiibo, &GMainWindow::OnRemoveAmiibo);
    connect_menu(ui->action_Open_Citra_Folder, &GMainWindow::OnOpenCitraFolder);
    connect_menu(ui->action_Open_NAND_Folder, &GMainWindow::OnOpenNANDFolder);
    connect_menu(ui->action_Open_SDMC_Folder, &GMainWindow::OnOpenSDMCFolder);

    // Emulation
    connect_menu(ui->action_Pause, &GMainWindow::OnPauseContinueGame);
    connect_menu(ui->action_Stop, &GMainWindow::OnStopGame);
    connect_menu(ui->action_Restart, [this] { BootGame(QString(game_path)); });
    connect_menu(ui->action_Fast_Forward, [this] { SetTurboEnabled(!IsTurboEnabled()); });
    connect_menu(ui->action_Report_Compatibility,
                 []() { QDesktopServices::openUrl(QUrl(QStringLiteral(FUSION3DS_LINK_REPORT))); });
    connect_menu(ui->action_Configure, &GMainWindow::OnConfigure, QAction::PreferencesRole);
    connect_menu(ui->action_Configure_Current_Game, &GMainWindow::OnConfigurePerGame);
    connect(ui->action_Game_Profile, &QAction::triggered, this, [this] { OnGameProfile(); });

    // View
    connect_menu(ui->action_Single_Window_Mode, &GMainWindow::ToggleWindowMode);
    connect_menu(ui->action_Display_Dock_Widget_Headers, &GMainWindow::OnDisplayTitleBars);
    connect_menu(ui->action_Show_Filter_Bar, &GMainWindow::OnToggleFilterBar);
    connect(ui->action_Show_Status_Bar, &QAction::triggered, statusBar(), &QStatusBar::setVisible);
    connect(ui->action_Show_Status_Bar, &QAction::triggered, this, &GMainWindow::UpdateHomeChrome);
    connect_menu(ui->action_Home_Screen, &GMainWindow::OnToggleHomeScreen);
    connect_menu(ui->action_Screen_Look, &GMainWindow::OnScreenLook);
    connect_menu(ui->action_Screen_Workshop, &GMainWindow::OnScreenWorkshop);
    connect_menu(ui->action_Next_Screen_Page, &GMainWindow::OnNextScreenPage);
    connect_menu(ui->action_Screen_Layout_Ready, &GMainWindow::OnReadyPieces);
    connect(ui->menu_View, &QMenu::aboutToShow, this, [this] {
        // Only with more than one page is there a next one
        const auto pages = Fusion::Pieces::Parse(Settings::values.screen_pieces.GetValue());
        ui->action_Next_Screen_Page->setEnabled(emulation_running && Layout::ShownPage() &&
                                                pages->size() > 1);
    });
    // The menu of an exported game shows it without the one around it
    connect(ui->menu_Screen_Layout, &QMenu::aboutToShow, this, [this] {
        ui->action_Screen_Layout_Ready->setVisible(
            emulation_running && !Fusion::Pieces::ReadyFor(game_title_id).empty());
    });
    connect(ui->menu_View, &QMenu::aboutToHide, this, [this] {
        // Its key would not work either while it is grey
        ui->action_Next_Screen_Page->setEnabled(emulation_running);
    });
    connect_menu(ui->action_Show_Lower_Screen, [this] {
        // Closes it also if a key holds it open
        const bool opens = !lower_screen_open && !lower_screen_held;
        ShowLowerScreen(false, opens);
    });
    connect_menu(ui->action_Sun_Shadows, &GMainWindow::OnSunShadows);

    // Multiplayer
    connect(ui->action_View_Lobby, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnViewLobby);
    connect(ui->action_Start_Room, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnCreateRoom);
    connect(ui->action_Leave_Room, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnCloseRoom);
    connect(ui->action_Connect_To_Room, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnDirectConnectToRoom);
    connect(ui->action_Show_Room, &QAction::triggered, multiplayer_state,
            &MultiplayerState::OnOpenNetworkRoom);

    connect_menu(ui->action_Fullscreen, &GMainWindow::ToggleFullscreen);
    connect_menu(ui->action_Screen_Layout_Default, &GMainWindow::ChangeScreenLayout);
    connect_menu(ui->action_Screen_Layout_Single_Screen, &GMainWindow::ChangeScreenLayout);
    connect_menu(ui->action_Screen_Layout_Large_Screen, &GMainWindow::ChangeScreenLayout);
    connect_menu(ui->action_Screen_Layout_Hybrid_Screen, &GMainWindow::ChangeScreenLayout);
    connect_menu(ui->action_Screen_Layout_Overlay, &GMainWindow::ChangeScreenLayout);
    connect_menu(ui->action_Screen_Layout_Side_by_Side, &GMainWindow::ChangeScreenLayout);
    connect_menu(ui->action_Screen_Layout_Separate_Windows, &GMainWindow::ChangeScreenLayout);
    connect_menu(ui->action_Screen_Layout_Custom_Layout, &GMainWindow::ChangeScreenLayout);
    connect_menu(ui->action_Screen_Layout_Swap_Screens, &GMainWindow::OnSwapScreens);
    connect_menu(ui->action_Screen_Layout_Upright_Screens, &GMainWindow::OnRotateScreens);
    connect_menu(ui->action_Small_Screen_TopRight, &GMainWindow::ChangeSmallScreenPosition);
    connect_menu(ui->action_Small_Screen_MiddleRight, &GMainWindow::ChangeSmallScreenPosition);
    connect_menu(ui->action_Small_Screen_BottomRight, &GMainWindow::ChangeSmallScreenPosition);
    connect_menu(ui->action_Small_Screen_TopLeft, &GMainWindow::ChangeSmallScreenPosition);
    connect_menu(ui->action_Small_Screen_MiddleLeft, &GMainWindow::ChangeSmallScreenPosition);
    connect_menu(ui->action_Small_Screen_BottomLeft, &GMainWindow::ChangeSmallScreenPosition);
    connect_menu(ui->action_Small_Screen_Above, &GMainWindow::ChangeSmallScreenPosition);
    connect_menu(ui->action_Small_Screen_Below, &GMainWindow::ChangeSmallScreenPosition);

    // Movie
    connect_menu(ui->action_Record_Movie, &GMainWindow::OnRecordMovie);
    connect_menu(ui->action_Play_Movie, &GMainWindow::OnPlayMovie);
    connect_menu(ui->action_Close_Movie, &GMainWindow::OnCloseMovie);
    connect_menu(ui->action_Save_Movie, &GMainWindow::OnSaveMovie);
    connect_menu(ui->action_Movie_Read_Only_Mode,
                 [this](bool checked) { movie.SetReadOnly(checked); });
    connect_menu(ui->action_Advance_Frame, [this] {
        if (emulation_running && system.frame_limiter.IsFrameAdvancing()) {
            system.frame_limiter.AdvanceFrame();
        }
    });
    connect_menu(ui->action_Capture_Screenshot, &GMainWindow::OnCaptureScreenshot);
#ifdef ENABLE_FFMPEG
    connect_menu(ui->action_Dump_Video, &GMainWindow::OnDumpVideo);
#endif

    // Tools debug
    connect_menu(ui->action_Debug_Pause, [this] {
        if (emu_thread) {
            emu_thread->SetRunning(false);
        }
    });
    connect_menu(ui->action_Debug_Resume, [this] {
        if (emu_thread) {
            emu_thread->SetRunning(true);
        }
    });
    connect_menu(ui->action_Debug_Step, [this] {
        if (emu_thread) {
            emu_thread->ExecStep();
        }
    });
    connect_menu(ui->action_Debug_Unschedule_All,
                 [this] { system.DebugUnscheduleAllThreadsFromFrontend(true); });
    connect_menu(ui->action_Debug_Schedule_All,
                 [this] { system.DebugUnscheduleAllThreadsFromFrontend(false); });

    // Tools
    connect_menu(ui->action_Compress_ROM_File, &GMainWindow::OnCompressFile);
    connect_menu(ui->action_Decompress_ROM_File, &GMainWindow::OnDecompressFile);
    connect_menu(ui->action_Create_ROM_Bundle, &GMainWindow::OnCreateBundle);
    connect_menu(ui->action_Extract_ROM_Bundle, &GMainWindow::OnExtractBundle);

    // Help
    connect_menu(ui->action_First_Steps, [this] { HoldGames([this] { OpenFirstSteps(); }); });
    connect_menu(ui->action_Whats_New,
                 [this] { HoldGames([this] { ShowNews(Fusion::News::All()); }); });
#ifdef ENABLE_QT_UPDATE_CHECKER
    connect_menu(ui->action_Check_For_Updates, [this] { HoldGames([this] { ShowUpdate(); }); });
#else
    ui->action_Check_For_Updates->setVisible(false);
#endif
    connect_menu(ui->action_Open_Log_Folder, []() {
        QString path = QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::LogDir));
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    connect_menu(ui->action_FAQ,
                 []() { QDesktopServices::openUrl(QUrl(QStringLiteral(FUSION3DS_LINK_HELP))); });
    connect_menu(ui->action_About, &GMainWindow::OnMenuAboutCitra, QAction::AboutRole);
}

void GMainWindow::UpdateMenuState() {
    const bool is_paused =
        !emu_thread || !emu_thread->IsRunning() || system.frame_limiter.IsFrameAdvancing();

    const std::array running_actions{
        ui->action_Stop,
        ui->action_Restart,
        ui->action_Configure_Current_Game,
        ui->action_Game_Profile,
        ui->action_Report_Compatibility,
        ui->action_Load_Amiibo,
        ui->action_Remove_Amiibo,
        ui->action_Pause,
        ui->action_Fast_Forward,
        ui->action_Advance_Frame,
        ui->action_Screen_Look,
        ui->action_Sun_Shadows,
        ui->action_Show_Lower_Screen,
        ui->action_Screen_Workshop,
        ui->action_Next_Screen_Page,
    };

    for (QAction* action : running_actions) {
        action->setEnabled(emulation_running);
    }

    ui->action_Bring_Over->setEnabled(!emulation_running);
    ui->action_First_Steps->setEnabled(!emulation_running);
    ui->action_Whats_New->setEnabled(!emulation_running);
    ui->action_Capture_Screenshot->setEnabled(emulation_running);
    ui->action_Advance_Frame->setEnabled(emulation_running && is_paused);

    if (emulation_running && is_paused) {
        ui->action_Pause->setText(tr("Continue"));
    } else {
        ui->action_Pause->setText(tr("Pause"));
    }
}

void GMainWindow::OnDisplayTitleBars(bool show) {
    QList<QDockWidget*> widgets = findChildren<QDockWidget*>();

    if (show) {
        for (QDockWidget* widget : widgets) {
            QWidget* old = widget->titleBarWidget();
            widget->setTitleBarWidget(nullptr);
            if (old) {
                delete old;
            }
        }
    } else {
        for (QDockWidget* widget : widgets) {
            QWidget* old = widget->titleBarWidget();
            widget->setTitleBarWidget(new QWidget());
            if (old) {
                delete old;
            }
        }
    }
}

#if defined(HAVE_SDL2) && defined(__unix__) && !defined(__APPLE__)
static std::optional<QDBusObjectPath> HoldWakeLockLinux(u32 window_id = 0) {
    if (!QDBusConnection::sessionBus().isConnected()) {
        return {};
    }
    // reference: https://flatpak.github.io/xdg-desktop-portal/#gdbus-org.freedesktop.portal.Inhibit
    QDBusInterface xdp(QStringLiteral("org.freedesktop.portal.Desktop"),
                       QStringLiteral("/org/freedesktop/portal/desktop"),
                       QStringLiteral("org.freedesktop.portal.Inhibit"));
    if (!xdp.isValid()) {
        LOG_WARNING(Frontend, "Couldn't connect to XDP D-Bus endpoint");
        return {};
    }
    QVariantMap options = {};
    //: TRANSLATORS: This string is shown to the user to explain why Citra needs to prevent the
    //: computer from sleeping
    options.insert(
        QString::fromLatin1("reason"),
        QCoreApplication::translate("GMainWindow", "Fusion3DS is running an application"));
    // 0x4: Suspend lock; 0x8: Idle lock
    QDBusReply<QDBusObjectPath> reply =
        xdp.call(QString::fromLatin1("Inhibit"),
                 QString::fromLatin1("x11:") + QString::number(window_id, 16), 12U, options);

    if (reply.isValid()) {
        return reply.value();
    }
    LOG_WARNING(Frontend, "Couldn't read Inhibit reply from XDP: {}",
                reply.error().message().toStdString());
    return {};
}

static void ReleaseWakeLockLinux(const QDBusObjectPath& lock) {
    if (!QDBusConnection::sessionBus().isConnected()) {
        return;
    }
    QDBusInterface unlocker(QString::fromLatin1("org.freedesktop.portal.Desktop"), lock.path(),
                            QString::fromLatin1("org.freedesktop.portal.Request"));
    unlocker.call(QString::fromLatin1("Close"));
}
#endif // __unix__

void GMainWindow::PreventOSSleep() {
    Common::UseFastCores(true);
#ifdef _WIN32
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
#elif defined(HAVE_SDL2)
    SDL_DisableScreenSaver();
#if defined(__unix__) && !defined(__APPLE__)
    auto reply = HoldWakeLockLinux(winId());
    if (reply) {
        wake_lock = std::move(reply.value());
    }
#endif // defined(__unix__) && !defined(__APPLE__)
#endif // _WIN32
}

void GMainWindow::AllowOSSleep() {
    Common::UseFastCores(false);
#ifdef _WIN32
    SetThreadExecutionState(ES_CONTINUOUS);
#elif defined(HAVE_SDL2)
    SDL_EnableScreenSaver();
#if defined(__unix__) && !defined(__APPLE__)
    if (!wake_lock.path().isEmpty()) {
        ReleaseWakeLockLinux(wake_lock);
    }
#endif // defined(__unix__) && !defined(__APPLE__)
#endif // _WIN32
}

bool GMainWindow::LoadROM(const QString& filename) {
    // Shutdown previous session if the emu thread is still active...
    if (emu_thread) {
        ShutdownGame();
    }

    if (!render_window->InitRenderTarget() || !secondary_window->InitRenderTarget()) {
        LOG_CRITICAL(Frontend, "Failed to initialize render targets!");
        return false;
    }

    const auto scope = render_window->Acquire();

    if (!UISettings::values.inserted_cartridge.GetValue().empty()) {
        system.InsertCartridge(UISettings::values.inserted_cartridge.GetValue());
    }

    game_list->SetHomeLoading(true);
    const Core::System::ResultStatus result{
        system.Load(*render_window, filename.toStdString(), secondary_window)};

    if (result != Core::System::ResultStatus::Success) {
        game_list->SetHomeLoading(false);
        QString invalid_format = tr("Invalid application format");
        QString invalid_format_description =
            tr("Fusion3DS cannot read this file. If it is one of these kinds, it is most likely "
               "damaged. Then please dump it again from your own 3DS.<ul><li>Cartridge images: "
               "<b>.cci/.zcci/.bcci/.3ds</b></li><li>Installable archives: "
               "<b>.cia/.zcia/.bcia</b></li><li>Homebrew titles: <b>.3dsx/.z3dsx</b></li><li>NCCH "
               "containers: <b>.cxi/.zcxi/.bcxi/.app</b></li><li>ELF files: "
               "<b>.elf/.axf</b></li></ul>");

        switch (result) {
        case Core::System::ResultStatus::ErrorGetLoader:
            LOG_CRITICAL(Frontend, "Failed to obtain loader for {}", filename.toStdString());
            Popups::Critical(this, invalid_format, invalid_format_description);
            break;

        case Core::System::ResultStatus::ErrorSystemMode:
            LOG_CRITICAL(Frontend, "Failed to load application!");
            Popups::Critical(this, invalid_format, invalid_format_description);
            break;

        case Core::System::ResultStatus::ErrorLoader_ErrorEncrypted: {
            Popups::Critical(
                this, tr("Encrypted application"),
                tr("This file is still locked: it is encrypted, so Fusion3DS cannot play it.<br/>"
                   "<br/>Please dump it again from your own 3DS, without encryption. Our "
                   "<a href='%1'>help page</a> tells you more.")
                    .arg(QStringLiteral(FUSION3DS_LINK_HELP)));
            break;
        }
        case Core::System::ResultStatus::ErrorLoader_ErrorInvalidFormat:
            Popups::Critical(this, invalid_format, invalid_format_description);
            break;

        case Core::System::ResultStatus::ErrorLoader_ErrorGbaTitle:
            Popups::Critical(this, tr("Unsupported application"),
                             tr("GBA Virtual Console is not supported by Fusion3DS."));
            break;

        case Core::System::ResultStatus::ErrorArticDisconnected:
            Popups::Critical(
                this, tr("Artic Server"),
                tr(fmt::format(
                       "An error has occurred whilst communicating with the Artic Server.\n{}",
                       system.GetStatusDetails())
                       .c_str()));
            break;
        case Core::System::ResultStatus::ErrorN3DSApplication:
            Popups::Critical(this, tr("Invalid system mode"),
                             tr("New 3DS exclusive applications cannot be loaded without "
                                "enabling the New 3DS mode."));
            break;
        case Core::System::ResultStatus::ErrorLoader:
            Popups::Critical(this, tr("Generic load error"),
                             tr("A generic load error occurred while loading the "
                                "application.<br/>Please check the log for more details."));
            break;
        case Core::System::ResultStatus::ErrorLoader_ErrorPatches:
            Popups::Critical(this, tr("Error applying patches"),
                             tr("A generic error occurred while applying a patch to the "
                                "application.<br/>Please check the log for more details."));
            break;
        case Core::System::ResultStatus::ErrorLoader_ErrorPatchesInvalidTitle:
            Popups::Critical(this, tr("Error applying patches"),
                             tr("Failed to apply a patch because it is designed for a different "
                                "application.<br/>Please make sure you are using the patches for "
                                "the right application, region and version."));
            break;
        default:
            Popups::Critical(
                this, tr("Error while loading application"),
                tr("An unknown error occurred.<br/>Please see the log for more details."));
            break;
        }
        return false;
    }

    std::string title;
    system.GetAppLoader().ReadTitle(title, true);
    game_title = QString::fromStdString(title);
    UpdateWindowTitle();

    u64 title_id;
    system.GetAppLoader().ReadProgramId(title_id);

    game_path = filename;
    game_title_id = title_id;

    return true;
}

std::vector<QString> GMainWindow::GetPhysicalDevices() const {
    std::vector<QString> names;
    if (physical_devices.isValid()) {
        for (const Fusion::Presets::Device& device : physical_devices.result()) {
            names.push_back(QString::fromStdString(device.name));
        }
    }
    return names;
}

Fusion::Presets::Device GMainWindow::GraphicsDevice() const {
    using Fusion::Presets::Device;
    const auto devices =
        physical_devices.isValid() ? physical_devices.result() : std::vector<Device>{};
    switch (Settings::GetWorkingGraphicsAPI()) {
    case Settings::GraphicsAPI::Software:
        return {"the processor", Fusion::Presets::Card::Software};
    case Settings::GraphicsAPI::Vulkan: {
        const u32 number = Settings::values.physical_device.GetValue();
        return number < devices.size() ? devices[number] : Device{};
    }
    default:
        const std::string renderer = gl_renderer.toStdString();
        return {renderer, Fusion::Presets::CardOf(renderer, devices)};
    }
}

Fusion::Presets::Card GMainWindow::GraphicsCard() {
    return GraphicsDevice().card;
}

u32 GMainWindow::EnhancedScale() {
    // The size is in points and has been rounded
    const double ratio = screen()->devicePixelRatio();
    const auto width = static_cast<u32>(std::lround(screen()->size().width() * ratio));
    const auto height = static_cast<u32>(std::lround(screen()->size().height() * ratio));
    const Fusion::Presets::Device device = GraphicsDevice();
    const u32 scale = Fusion::Presets::ScaleFor(width, height, device.card);
    LOG_INFO(Frontend, "Enhanced: {}x for {}x{} on \"{}\"", scale, width, height, device.name);
    return scale;
}

void GMainWindow::BootGame(const QString& filename) {
    // With the settings of another game, OK would write those of the first one for all games. And
    // behind a page in the main window, the game would get no keys. On a Mac, the menu is still
    // there beside that.
    if (settings_are_open || holds_games) {
        LOG_INFO(Frontend, "The game starts once what is open is closed");
        held_game = filename;
        held_game_timer.start(200);
        return;
    }

    // It sets the Vulkan functions that the game uses, too
    physical_devices.waitForFinished();

    if (emu_thread) {
        if (!game_shutdown_delayed) {
            ShutdownGame();
        }
        if (game_shutdown_delayed) {
            next_game_path = filename; // Once the video is written
            return;
        }
    }

    const bool is_artic = filename.startsWith(QString::fromStdString("articbase:/")) ||
                          filename.startsWith(QString::fromStdString("articinio:/")) ||
                          filename.startsWith(QString::fromStdString("articinin:/"));

    if (!is_artic && filename.endsWith(QStringLiteral(".cia"))) {
        const auto answer = Popups::Question(
            this, tr("CIA must be installed before usage"),
            tr("Before using this CIA, you must install it. Do you want to install it now?"),
            QMessageBox::Yes | QMessageBox::No);

        if (answer == QMessageBox::Yes)
            InstallCIA(QStringList(filename));

        return;
    }

    show_artic_label = is_artic;

    LOG_INFO(Frontend, "Fusion3DS starting...");
    if (!is_artic) {
        if (!only_game) {
            StoreRecentFile(filename); // Put the filename on top of the list
        }
    }

    Settings::SetRepeatable(movie_record_on_start || movie_playback_on_start);
    if (movie_record_on_start) {
        movie.PrepareForRecording();
    }
    if (movie_playback_on_start) {
        movie.PrepareForPlayback(movie_playback_path.toStdString());
    }

    const std::string path = filename.toStdString();
    auto loader = Loader::GetLoader(path);

    // Fusion3DS: a program without an ID has no settings of its own, so that the look and the sun
    // of the game before would stay
    game_config_name.clear();
    Settings::values.screen_look.SetGlobal(true);
    Settings::values.small_screen_place.SetGlobal(true);
    Settings::values.screen_pieces.SetGlobal(true);
    Fusion::Pieces::ShowPage(0);
    Settings::values.sun_shadows.SetGlobal(true);
    Settings::values.sun_direction.SetGlobal(true);
    Settings::values.sun_height.SetGlobal(true);
    Settings::values.sun_darkness.SetGlobal(true);

    u64 title_id{0};
    Loader::ResultStatus res =
        loader ? loader->ReadProgramId(title_id) : Loader::ResultStatus::Error;

    if (Loader::ResultStatus::Success == res) {
        // Load per game settings
        const std::string name{is_artic ? "" : FileUtil::GetFilename(filename.toStdString())};
        const std::string config_file_name =
            title_id == 0 ? name : fmt::format("{:016X}", title_id);
        LOG_INFO(Frontend, "Loading per application config file for title {}", config_file_name);
        QtConfig per_game_config(config_file_name, QtConfig::ConfigType::PerGameConfig);
        game_config_name = config_file_name;
        if (!is_artic) {
            AskAboutRecompiling(title_id);
            OfferReadyPieces(title_id);
        }
    }

    // Artic Server cannot accept a client multiple times, so multiple loaders are not
    // possible. Instead register the app loader early and do not create it again on system load.
    if (loader && !loader->SupportsMultipleInstancesForSameFile()) {
        system.RegisterAppLoaderEarly(loader);
    }

    // Override GDB settings if emulator was launched with
    // GDB port option.
    if (gdbport_from_arg != -1) {
        system.SetGDBPortOverride(gdbport_from_arg);
        system.SetDebugNextProcessFlag();
    }

    system.ApplySettings();

    Settings::LogSettings();

    // Save configurations
    UpdateUISettings();
    game_list->SaveInterfaceLayout();
    config->Save();

    if (!LoadROM(filename)) {
        render_window->ReleaseRenderTarget();
        secondary_window->ReleaseRenderTarget();
        RestoreGlobalSettings();
        return;
    }
    SyncMenuUISettings(); // The game can have a layout of its own

    // Set everything up
    if (movie_record_on_start) {
        movie.StartRecording(movie_record_path.toStdString(), movie_record_author.toStdString());
        movie_record_on_start = false;
        movie_record_path.clear();
        movie_record_author.clear();
    }
    if (movie_playback_on_start) {
        movie.StartPlayback(movie_playback_path.toStdString());
        movie_playback_on_start = false;
        movie_playback_path.clear();
        if (movie.GetPlayMode() == Core::Movie::PlayMode::None) {
            Settings::SetRepeatable(false); // The file could not be read
        }
    }

    ui->action_Advance_Frame->setEnabled(false);

#ifdef ENABLE_FFMPEG
    if (video_dumping_on_start) {
        StartVideoDumping(video_dumping_path);
        video_dumping_on_start = false;
        video_dumping_path.clear();
    }
#endif()

    // Register debug widgets
    if (graphicsWidget && graphicsWidget->isVisible()) {
        graphicsWidget->Register();
    }

    // Create and start the emulation thread
    emu_thread = std::make_unique<EmuThread>(system, *render_window);
    emit EmulationStarting(emu_thread.get());
    emu_thread->start();

    connect(render_window, &GRenderWindow::Closed, this, &GMainWindow::OnStopGame);
    connect(render_window, &GRenderWindow::MouseActivity, this, &GMainWindow::OnMouseActivity);
    connect(secondary_window, &GRenderWindow::Closed, this, &GMainWindow::OnStopGame);
    connect(secondary_window, &GRenderWindow::MouseActivity, this, &GMainWindow::OnMouseActivity);

    // BlockingQueuedConnection is important here, it makes sure we've finished refreshing our views
    // before the CPU continues
    connect(emu_thread.get(), &EmuThread::DebugModeEntered, registersWidget,
            &RegistersWidget::OnDebugModeEntered, Qt::BlockingQueuedConnection);
    connect(emu_thread.get(), &EmuThread::DebugModeEntered, waitTreeWidget,
            &WaitTreeWidget::OnDebugModeEntered, Qt::BlockingQueuedConnection);
    connect(emu_thread.get(), &EmuThread::DebugModeLeft, registersWidget,
            &RegistersWidget::OnDebugModeLeft, Qt::BlockingQueuedConnection);
    connect(emu_thread.get(), &EmuThread::DebugModeLeft, waitTreeWidget,
            &WaitTreeWidget::OnDebugModeLeft, Qt::BlockingQueuedConnection);

    qRegisterMetaType<Core::System::ResultStatus>("Core::System::ResultStatus");
    qRegisterMetaType<std::string>("std::string");
    // It can arrive when this game has been stopped, and must not end the next one
    connect(emu_thread.get(), &EmuThread::ErrorThrown, this,
            [this, game = QPointer(emu_thread.get())](Core::System::ResultStatus result,
                                                      const std::string& details) {
                if (game) {
                    OnCoreError(result, details);
                }
            });

    connect(emu_thread.get(), &EmuThread::LoadProgress, loading_screen,
            &LoadingScreen::OnLoadProgress, Qt::QueuedConnection);
    connect(emu_thread.get(), &EmuThread::SwitchDiskResources, this,
            &GMainWindow::OnSwitchDiskResources, Qt::QueuedConnection);
    connect(emu_thread.get(), &EmuThread::HideLoadingScreen, loading_screen,
            &LoadingScreen::OnLoadComplete);

    // Update the GUI
    registersWidget->OnDebugModeEntered();
    if (ui->action_Single_Window_Mode->isChecked()) {
        game_list->hide();
        game_list_placeholder->hide();
    }
    status_bar_update_timer.start(1000);

    if (UISettings::values.hide_mouse) {
        mouse_hide_timer.start();
        setMouseTracking(true);
    }

    loading_screen->Prepare(system.GetAppLoader());
    loading_screen->show();

    slow_game = Fusion::Presets::SlowGame{};
    emulation_running = true;
    if (recompile_dialog) {
        recompile_dialog->SetGameRunning(true);
    }
    RecompileNewGame();
    Popups::SetGameRunning(true);
    game_list->SetHomeRunning(true);
    UpdateHomeChrome();
    if (ui->action_Fullscreen->isChecked()) {
        ShowFullscreen();
    }

    OnResumeGame(true);
}

void GMainWindow::ShutdownGame() {
    if (!emulation_running) {
        return;
    }

    if (ui->action_Fullscreen->isChecked()) {
        HideFullscreen();
    }

#ifdef ENABLE_FFMPEG
    if (is_writing_video) { // It still needs the game
        game_shutdown_delayed = true;
        next_game_path.clear();
        return;
    }
    auto video_dumper = system.GetVideoDumper();
    if (video_dumper && video_dumper->IsDumping()) {
        game_shutdown_delayed = true;
        OnStopVideoDumping();
        return;
    }
#endif
    // The end of a video has nothing more to do with this game or the next one
    game_shutdown_delayed = false;
    game_paused_for_dumping = false;
    next_game_path.clear();

    AllowOSSleep();

#ifdef ENABLE_DISCORD_RPC
    discord_rpc->Pause();
#endif

    emu_thread->RequestStop();

    // Release emu threads from any breakpoints
    // This belongs after RequestStop() and before wait() because if emulation stops on a GPU
    // breakpoint after (or before) RequestStop() is called, the emulation would never be able
    // to continue out to the main loop and terminate. Thus wait() would hang forever.
    // TODO(bunnei): This function is not thread safe, but it's being used as if it were
    if (Pica::g_debug_context) {
        Pica::g_debug_context->ClearBreakpoints();
    }

    // Unregister debug widgets
    if (graphicsWidget && graphicsWidget->isVisible()) {
        graphicsWidget->Unregister();
    }

    // Frame advancing must be cancelled in order to release the emu thread from waiting
    system.frame_limiter.SetFrameAdvancing(false);

    emit EmulationStopping();
    // Fusion3DS: a look and a sun that were only tried out end with the game
    Fusion::Look::EndTrial();
    Settings::TrySun({});

    // Wait for emulation thread to complete and delete it
    WaitForEmulation();
    emu_thread = nullptr;
    game_list->SetHomeRunning(false);
    // Not every end of a game goes through OnStopGame, which reads the list again
    play_time_manager->Stop();
    game_list->RefreshHomeScreen();

    system.EjectCartridge();

    // One that begins with the next game stays
    CloseRunningMovie();
    ui->action_Close_Movie->setEnabled(movie_record_on_start);
    ui->action_Save_Movie->setEnabled(false);

#ifdef ENABLE_DISCORD_RPC
    discord_rpc->Update(false);
#endif
#ifdef __unix__
    Common::Linux::StopGamemode();
#endif

    // The emulation is stopped, so closing the window or not does not matter anymore
    disconnect(render_window, &GRenderWindow::Closed, this, &GMainWindow::OnStopGame);
    disconnect(secondary_window, &GRenderWindow::Closed, this, &GMainWindow::OnStopGame);

    render_window->hide();
    secondary_window->hide();
    loading_screen->hide();
    loading_screen->Clear();

    if (only_game) {
        EndWithOnlyGame();
    } else if (!game_list->HasHomeScreen() && game_list->IsEmpty()) {
        game_list_placeholder->show();
    } else {
        game_list->show();
    }
    game_list->SetFilterFocus();

    setMouseTracking(false);

    // Disable status bar updates
    status_bar_update_timer.stop();
    Fusion::PackFiles::TakeDamaged();
    damaged_pack_told.clear();
    message_label_used_for_movie = false;
    show_artic_label = false;
    loading_shaders_label->setVisible(false);
    artic_traffic_label->setVisible(false);
    cpu_label->setVisible(false);
    emu_speed_label->setVisible(false);
    game_fps_label->setVisible(false);
    emu_frametime_label->setVisible(false);
    notification_led->setColor(QColor(0, 0, 0));

    emulation_running = false;
    workshop_is_opening = false; // Its picture does not come any more
    ShowLowerScreen(false, false);
    if (recompile_dialog) {
        recompile_dialog->SetGameRunning(false);
    }
    // Not every end of a game goes through OnStopGame, and the next one starts at normal speed
    filter->ReleaseHeldHotkeys();
    SetTurboEnabled(false);
    Popups::SetGameRunning(false);
    auto_paused = false;
    if (auto_muted) {
        // The game ended in the background, and nothing else would switch the sound on again
        Settings::values.audio_muted = false;
        auto_muted = false;
        UpdateVolumeUI();
    }
    UpdateHomeChrome();
    save_state_requests.clear();
    UpdateSaveStates();

    game_title.clear();
    UpdateWindowTitle();

    game_path.clear();
    game_title_id = 0;

    // Update the GUI
    UpdateMenuState();

    // When closing the game, destroy the GLWindow to clear the context after the game is closed
    render_window->ReleaseRenderTarget();
    secondary_window->ReleaseRenderTarget();

    // The game's own settings are not for the next game, however this one ended
    graphics_api_button->setEnabled(true);
    RestoreGlobalSettings();
}

void GMainWindow::WaitForEmulation() {
    // It can be waiting for this thread in turn: when it goes on or stops, until the debug windows
    // have shown it, or because the game asks the player for something. Without an answer, both
    // would wait forever. Nobody needs what the game asks for now, so that is dropped.
    std::vector<QObject*> asked{registersWidget, waitTreeWidget,
                                Camera::QtCameraInterface::PictureTaker()};
    if (auto* const keyboard = dynamic_cast<QtKeyboard*>(system.GetSoftwareKeyboard().get())) {
        asked.push_back(keyboard);
    }
    if (auto* const mii_selector = dynamic_cast<QtMiiSelector*>(system.GetMiiSelector().get())) {
        asked.push_back(mii_selector);
    }
    while (!emu_thread->wait(10)) {
        for (QObject* const object : asked) {
            QCoreApplication::removePostedEvents(object, QEvent::MetaCall);
        }
        // A camera is needed even now, and opens without asking the player for anything
        QCoreApplication::sendPostedEvents(qt_cameras.get(), QEvent::MetaCall);
    }
}

void GMainWindow::RestoreGlobalSettings() {
    if (settings_are_open) {
        return; // OnSettingsClosed does it
    }
    UISettings::RestoreGlobalState(emulation_running);
    SyncMenuUISettings();
    UpdateStatusButtons();
}

void GMainWindow::OnSettingsClosed() {
    settings_are_open = false;
    // The game can have ended in the meantime
    RestoreGlobalSettings();
    if (screen_look_window && !Fusion::Look::Tried()) {
        // A look was chosen in the settings, and this window would bring back the one before
        screen_look_window->reject();
        Fusion::Look::EndTrial();
    }
    if (sun_window) {
        sun_window->OnSettingsClosed();
    }
}

#ifdef ENABLE_DEVELOPER_OPTIONS
void GMainWindow::StartLaunchStressTest(const QString& game_path) {
    QThreadPool::globalInstance()->start([this, game_path] {
        do {
            ui->action_Stop->trigger();
            emit game_list->GameChosen(game_path);
            QThread::sleep(2);
        } while (emulation_running);
    });
}
#endif

/// The folder of the program, which holds the game if it runs by itself
static std::filesystem::path OurFolder() {
    return PathFromUTF8(QCoreApplication::applicationDirPath().toStdString());
}

static bool IsGame(const QString& path, u64 title_id) {
    const auto loader = Loader::GetLoader(path.toStdString());
    u64 found{};
    return loader && loader->ReadProgramId(found) == Loader::ResultStatus::Success &&
           found == title_id;
}

void GMainWindow::StartOnlyGame() {
    holds_games = false;
    if (!FileUtil::Exists(UISettings::values.screenshot_path.GetValue())) {
        UISettings::values.screenshot_path = ""; // The whole folder was moved
    }
    if (Fusion::Standalone::IsTooLong(OurFolder())) {
        Popups::Warning(this, QString::fromStdString(only_game->name),
                        tr("The path of this folder is too long for Windows, and the game could "
                           "not save. Move the folder to a place with a shorter path, then start "
                           "the game again."));
        close();
        return;
    }
    const auto place = Fusion::Standalone::FileOf(OurFolder(), *only_game);
    QString file = QString::fromStdU16String(place.u16string());
    if (file.isEmpty() || !IsGame(file, only_game->title_id)) {
        file = FindOnlyGame();
        if (file.isEmpty()) {
            close();
            return;
        }
    }
    std::vector<u8> icon;
    if (Loader::GetLoader(file.toStdString())->ReadIcon(icon, true) ==
        Loader::ResultStatus::Success) {
        const QIcon picture(GetQPixmapFromSMDH(icon));
        setWindowIcon(picture);
        render_window->setWindowIcon(picture);
        secondary_window->setWindowIcon(picture);
    }
    ReadPauseButton();
    BootGame(file);
    if (!emulation_running) {
        EndWithOnlyGame();
    }
}

QString GMainWindow::FindOnlyGame() {
    const QString name = QString::fromStdString(only_game->name);
    QString text = tr("Where is your own copy of this game? Choose its file once, and it is "
                      "remembered. If you move the file, you are asked again.");
    while (Popups::Ask(this, Popups::Kind::Question, name, text, {tr("Choose File"), tr("Quit")}, 0,
                       1) == 0) {
        const QString file = QFileDialog::getOpenFileName(
            this, name, {},
            tr("3DS Executable") +
                QStringLiteral(" (*.3ds *.cci *.cxi *.app *.zcci *.zcxi *.bcci *.bcxi);;") +
                tr("All Files (*.*)"));
        if (file.isEmpty()) {
            continue;
        }
        if (IsGame(file, only_game->title_id)) {
            const std::filesystem::path folder = OurFolder();
            only_game->file =
                Fusion::Standalone::PlaceOf(folder, std::filesystem::path(file.toStdU16String()));
            Fusion::Standalone::Write(folder, *only_game);
            return file;
        }
        text =
            tr("That file does not fit. It has to be the same game from the same region, and not "
               "encrypted.");
    }
    return {};
}

void GMainWindow::EndWithOnlyGame() {
    // Later, because the same game may be starting again, or something is still being said about it
    QTimer::singleShot(0, this, [this] {
        if (emu_thread || !next_game_path.isEmpty() || !held_game.isEmpty() || !isVisible()) {
            return;
        }
        if (IsAsking()) {
            QTimer::singleShot(200, this, &GMainWindow::EndWithOnlyGame);
            return;
        }
        close();
    });
}

void GMainWindow::ReadPauseButton() {
    using Fusion::Launcher::Gamepad;
    pause_pad = std::make_unique<Gamepad>();
    const auto update = [this] {
        pause_pad->SetActive(QGuiApplication::applicationState() == Qt::ApplicationActive);
    };
    connect(qApp, &QGuiApplication::applicationStateChanged, pause_pad.get(), update);
    // Queued, because a timer stands still while what it calls has a menu open
    connect(
        pause_pad.get(), &Gamepad::Pressed, this,
        [this](Gamepad::Button button) {
            // While playing, the buttons are for the game, also when it asks something
            if (is_pause_menu_open || exit_state == ExitState::Asking || !emulation_running) {
                Popups::HandleButton(button) || Popups::HandleMenu(button);
            } else if (button == Gamepad::Button::Menu) {
                ShowPauseMenu();
            }
        },
        Qt::QueuedConnection);
    update();
}

void GMainWindow::ShowPauseMenu() {
    if (!emulation_running || IsAsking() || QApplication::activePopupWidget()) {
        return;
    }
    const bool was_running = emu_thread->IsRunning() && !system.frame_limiter.IsFrameAdvancing();
    if (was_running) {
        OnPauseGame();
    }
    is_pause_menu_open = true;
    SCOPE_EXIT({ is_pause_menu_open = false; });
    QMenu menu(this);
    QAction* const go_on = menu.addAction(tr("Continue"));
    menu.setActiveAction(go_on);
    menu.addSeparator();
    QAction* const fullscreen = menu.addAction(tr("Fullscreen"));
    fullscreen->setCheckable(true);
    fullscreen->setChecked(ui->action_Fullscreen->isChecked());
    menu.addMenu(ui->menu_Screen_Layout);
    QAction* const settings = menu.addAction(tr("Settings"));
    QAction* const restart = menu.addAction(tr("Restart"));
    menu.addSeparator();
    QAction* const quit = menu.addAction(tr("Quit"));
    const QSize size = menu.sizeHint();
    QAction* const chosen = Popups::ShowMenu(
        this, menu, mapToGlobal(rect().center()) - QPoint(size.width() / 2, size.height() / 2));

    if (chosen == restart) {
        OnRestartGame();
        return;
    }
    if (chosen == fullscreen) {
        ui->action_Fullscreen->setChecked(fullscreen->isChecked());
        ToggleFullscreen();
    } else if (chosen == settings) {
        OnConfigure();
        pause_pad->Reload();
    }
    if (was_running && emulation_running) {
        Fusion::Launcher::Gamepad::WaitForRelease();
        OnResumeGame(false);
    }
    if (chosen == quit) {
        close(); // Asks first
    }
}

void GMainWindow::StoreRecentFile(const QString& filename) {
    UISettings::values.recent_files.prepend(filename);
    UISettings::values.recent_files.removeDuplicates();
    while (UISettings::values.recent_files.size() > max_recent_files_item) {
        UISettings::values.recent_files.removeLast();
    }

    UpdateRecentFiles();
}

void GMainWindow::UpdateRecentFiles() {
    const int num_recent_files =
        std::min(static_cast<int>(UISettings::values.recent_files.size()), max_recent_files_item);

    for (int i = 0; i < num_recent_files; i++) {
        const QString text = QStringLiteral("&%1. %2").arg(i + 1).arg(
            QFileInfo(UISettings::values.recent_files[i]).fileName());
        actions_recent_files[i]->setText(text);
        actions_recent_files[i]->setData(UISettings::values.recent_files[i]);
        actions_recent_files[i]->setToolTip(UISettings::values.recent_files[i]);
        actions_recent_files[i]->setVisible(true);
    }

    for (int j = num_recent_files; j < max_recent_files_item; ++j) {
        actions_recent_files[j]->setVisible(false);
    }

    // Enable the recent files menu if the list isn't empty
    ui->menu_recent_files->setEnabled(num_recent_files != 0);
}

void GMainWindow::UpdateSaveStates() {
    if (!system.IsPoweredOn()) {
        if (emulation_running) {
            return; // A state is being loaded, so leave the slots as they are
        }
        pending_save_times.fill(0);
        last_saved_slot.reset();
        ui->menu_Load_State->setEnabled(false);
        ui->menu_Save_State->setEnabled(false);
        return;
    }

    ui->menu_Load_State->setEnabled(true);
    ui->menu_Save_State->setEnabled(true);
    ui->action_Load_from_Newest_Slot->setEnabled(false);

    oldest_slot = newest_slot = 1;
    oldest_slot_time = std::numeric_limits<u64>::max();
    newest_slot_time = 0;

    u64 title_id;
    if (system.GetAppLoader().ReadProgramId(title_id) != Loader::ResultStatus::Success) {
        return;
    }
    auto savestates = Core::ListSaveStates(title_id, movie.GetCurrentMovieID());
    for (u32 i = 0; i < Core::SaveStateSlotCount; ++i) {
        actions_load_state[i]->setEnabled(false);
        if (i == 0) {
            actions_load_state[i]->setText(tr("Quick Load"));
            actions_save_state[i]->setText(tr("Quick Save"));
        } else {
            actions_load_state[i]->setText(tr("Slot %1").arg(i));
            actions_save_state[i]->setText(tr("Slot %1").arg(i));
        }
    }
    std::array<u64, Core::SaveStateSlotCount> times{};
    for (const auto& savestate : savestates) {
        if (savestate.slot >= Core::SaveStateSlotCount) {
            continue;
        }
        times[savestate.slot] = savestate.time;
        actions_load_state[savestate.slot]->setEnabled(true);
        if (savestate.slot == 0) {
            const auto text = QStringLiteral("%2")
                                  .arg(QDateTime::fromSecsSinceEpoch(savestate.time)
                                           .toString(QStringLiteral("yyyy-MM-dd hh:mm:ss")))
                                  .trimmed();
            ui->action_Quick_Save->setText(tr("Quick Save - %1").arg(text).trimmed());
            ui->action_Quick_Load->setText(tr("Quick Load - %1").arg(text).trimmed());
            continue;
        }
        const auto text = tr("Slot %1 - %2")
                              .arg(savestate.slot)
                              .arg(QDateTime::fromSecsSinceEpoch(savestate.time)
                                       .toString(QStringLiteral("yyyy-MM-dd hh:mm:ss")))
                              .trimmed();

        actions_load_state[savestate.slot]->setText(text);
        actions_save_state[savestate.slot]->setText(text);
    }
    for (u32 i = 0; i < Core::SaveStateSlotCount; ++i) {
        // A slot that is being saved can be used already: a load waits until the save is done
        if (times[i] >= pending_save_times[i]) {
            pending_save_times[i] = 0;
        } else {
            times[i] = pending_save_times[i];
            actions_load_state[i]->setEnabled(true);
        }
        if (i == 0 || !actions_load_state[i]->isEnabled()) {
            continue;
        }
        ui->action_Load_from_Newest_Slot->setEnabled(true);
        if (times[i] > newest_slot_time || (times[i] == newest_slot_time && last_saved_slot == i)) {
            newest_slot = i;
            newest_slot_time = times[i];
        }
        if (times[i] < oldest_slot_time) {
            oldest_slot = i;
            oldest_slot_time = times[i];
        }
    }
    if (last_saved_slot && pending_save_times[*last_saved_slot] != 0) {
        // Still being saved, so it is newer than one whose save has just ended
        newest_slot = *last_saved_slot;
        newest_slot_time = times[newest_slot];
    }
    // Value as 1 because quicksave slot is not used for this calculation
    for (u32 i = 1; i < Core::SaveStateSlotCount; ++i) {
        if (!actions_load_state[i]->isEnabled()) {
            // Prefer empty slot
            oldest_slot = i;
            oldest_slot_time = 0;
            break;
        }
    }
}

void GMainWindow::OnGameListLoadFile(QString game_path) {
    if (ConfirmChangeGame()) {
        BootGame(game_path);
    }
}

void GMainWindow::OnGameListOpenFolder(u64 data_id, GameListOpenTarget target) {
    std::string path;
    std::string open_target;

    switch (target) {
    case GameListOpenTarget::SAVE_DATA: {
        open_target = "Save Data";
        std::string sdmc_dir = FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir);
        path = FileSys::ArchiveSource_SDSaveData::GetSaveDataPathFor(sdmc_dir, data_id);
        break;
    }
    case GameListOpenTarget::EXT_DATA: {
        open_target = "Extra Data";
        std::string sdmc_dir = FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir);
        path = FileSys::GetExtDataPathFromId(sdmc_dir, data_id);
        break;
    }
    case GameListOpenTarget::APPLICATION: {
        open_target = "Application";
        auto media_type = Service::AM::GetTitleMediaType(data_id);
        path = Service::AM::GetTitlePath(media_type, data_id) + "content/";
        break;
    }
    case GameListOpenTarget::UPDATE_DATA: {
        open_target = "Update Data";
        path = Service::AM::GetTitlePath(Service::FS::MediaType::SDMC, data_id + 0xe00000000) +
               "content/";
        break;
    }
    case GameListOpenTarget::TEXTURE_DUMP: {
        open_target = "Dumped Textures";
        path = fmt::format("{}textures/{:016X}/",
                           FileUtil::GetUserPath(FileUtil::UserPath::DumpDir), data_id);
        break;
    }
    case GameListOpenTarget::TEXTURE_LOAD: {
        open_target = "Custom Textures";
        path = fmt::format("{}textures/{:016X}/",
                           FileUtil::GetUserPath(FileUtil::UserPath::LoadDir), data_id);
        break;
    }
    case GameListOpenTarget::MODS: {
        open_target = "Mods";
        path = fmt::format("{}mods/{:016X}/", FileUtil::GetUserPath(FileUtil::UserPath::LoadDir),
                           data_id);
        break;
    }
    case GameListOpenTarget::DLC_DATA: {
        open_target = "DLC Data";
        path = fmt::format("{}Nintendo 3DS/00000000000000000000000000000000/"
                           "00000000000000000000000000000000/title/0004008c/{:08x}/content/",
                           FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir), data_id);
        break;
    }
    case GameListOpenTarget::SHADER_CACHE: {
        open_target = "Shader Cache";
        path = FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir);
        break;
    }
    default:
        LOG_ERROR(Frontend, "Unexpected target {}", static_cast<int>(target));
        return;
    }

    QString qpath = QString::fromStdString(path);

    QDir dir(qpath);
    if (!dir.exists()) {
        Popups::Critical(this,
                         tr("Error Opening %1 Folder").arg(QString::fromStdString(open_target)),
                         tr("Folder does not exist!"));
        return;
    }

    LOG_INFO(Frontend, "Opening {} path for data_id={:016x}", open_target, data_id);

    QDesktopServices::openUrl(QUrl::fromLocalFile(qpath));
}

void GMainWindow::OnGameListRemovePlayTimeData(u64 program_id) {
    if (Popups::Question(this, tr("Remove Play Time Data"), tr("Reset play time?"),
                         QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    play_time_manager->ResetProgramPlayTime(program_id);
    game_list->PopulateAsync(UISettings::values.game_dirs);
}

bool GMainWindow::CreateShortcutLink(const std::filesystem::path& shortcut_path,
                                     const std::string& comment,
                                     const std::filesystem::path& icon_path,
                                     const std::string& command, const std::string& arguments,
                                     const std::string& categories, const std::string& keywords,
                                     const std::string& name, const bool& skip_tryexec) try {
#if defined(__linux__) || defined(__FreeBSD__) // Linux and FreeBSD
    std::filesystem::path shortcut_path_full = shortcut_path / PathFromUTF8(name + ".desktop");
    std::ofstream shortcut_stream(shortcut_path_full, std::ios::binary | std::ios::trunc);
    if (!shortcut_stream.is_open()) {
        LOG_ERROR(Frontend, "Failed to create shortcut");
        return false;
    }
    // TODO: Migrate fmt::print to std::print in futures STD C++ 23.
    fmt::print(shortcut_stream, "[Desktop Entry]\n");
    fmt::print(shortcut_stream, "Type=Application\n");
    fmt::print(shortcut_stream, "Version=1.0\n");
    fmt::print(shortcut_stream, "Name={}\n", name);
    if (!comment.empty()) {
        fmt::print(shortcut_stream, "Comment={}\n", comment);
    }
    if (std::filesystem::is_regular_file(icon_path)) {
        fmt::print(shortcut_stream, "Icon={}\n", PathToUTF8(icon_path));
    }
    if (!skip_tryexec) {
        fmt::print(shortcut_stream, "TryExec={}\n", command);
    }
    fmt::print(shortcut_stream, "Exec={} {}\n", command, arguments);
    if (!categories.empty()) {
        fmt::print(shortcut_stream, "Categories={}\n", categories);
    }
    if (!keywords.empty()) {
        fmt::print(shortcut_stream, "Keywords={}\n", keywords);
    }
    return true;
#elif defined(_WIN32) // Windows
    HRESULT hr = CoInitialize(nullptr);
    if (FAILED(hr)) {
        LOG_ERROR(Frontend, "CoInitialize failed");
        return false;
    }
    SCOPE_EXIT({ CoUninitialize(); });
    IShellLinkW* ps1 = nullptr;
    IPersistFile* persist_file = nullptr;
    SCOPE_EXIT({
        if (persist_file != nullptr) {
            persist_file->Release();
        }
        if (ps1 != nullptr) {
            ps1->Release();
        }
    });
    HRESULT hres = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                    reinterpret_cast<void**>(&ps1));
    if (FAILED(hres)) {
        LOG_ERROR(Frontend, "Failed to create IShellLinkW instance");
        return false;
    }
    hres = ps1->SetPath(Common::UTF8ToUTF16W(command).data());
    if (FAILED(hres)) {
        LOG_ERROR(Frontend, "Failed to set path");
        return false;
    }
    if (!arguments.empty()) {
        hres = ps1->SetArguments(Common::UTF8ToUTF16W(arguments).data());
        if (FAILED(hres)) {
            LOG_ERROR(Frontend, "Failed to set arguments");
            return false;
        }
    }
    if (!comment.empty()) {
        hres = ps1->SetDescription(Common::UTF8ToUTF16W(comment).data());
        if (FAILED(hres)) {
            LOG_ERROR(Frontend, "Failed to set description");
            return false;
        }
    }
    if (std::filesystem::is_regular_file(icon_path)) {
        hres = ps1->SetIconLocation(icon_path.c_str(), 0);
        if (FAILED(hres)) {
            LOG_ERROR(Frontend, "Failed to set icon location");
            return false;
        }
    }
    hres = ps1->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist_file));
    if (FAILED(hres)) {
        LOG_ERROR(Frontend, "Failed to get IPersistFile interface");
        return false;
    }
    hres = persist_file->Save(
        std::filesystem::path{shortcut_path / (Common::UTF8ToUTF16W(name) + L".lnk")}.c_str(),
        TRUE);
    if (FAILED(hres)) {
        LOG_ERROR(Frontend, "Failed to save shortcut");
        return false;
    }
    return true;
#else                 // Unsupported platform
    return false;
#endif
} catch (const std::exception& e) {
    LOG_ERROR(Frontend, "Failed to create shortcut: {}", e.what());
    return false;
}

// Messages in pre-defined message boxes for less code spaghetti
bool GMainWindow::CreateShortcutMessagesGUI(QWidget* parent, int message,
                                            const QString& game_title) {
    int result = 0;
    QMessageBox::StandardButtons buttons;
    switch (message) {
    case GMainWindow::CREATE_SHORTCUT_MSGBOX_FULLSCREEN_PROMPT:
        buttons = QMessageBox::Yes | QMessageBox::No;
        result = Popups::Information(parent, tr("Create Shortcut"),
                                     tr("Do you want to launch the application in fullscreen?"),
                                     buttons);
        return result == QMessageBox::Yes;
    case GMainWindow::CREATE_SHORTCUT_MSGBOX_SUCCESS:
        Popups::Information(parent, tr("Create Shortcut"),
                            tr("Successfully created a shortcut to %1").arg(game_title));
        return false;
    case GMainWindow::CREATE_SHORTCUT_MSGBOX_APPIMAGE_VOLATILE_WARNING:
        buttons = QMessageBox::StandardButton::Ok | QMessageBox::StandardButton::Cancel;
        result = Popups::Warning(this, tr("Create Shortcut"),
                                 tr("This will create a shortcut to the current AppImage. This may "
                                    "not work well if you update. Continue?"),
                                 buttons);
        return result == QMessageBox::Ok;
    default:
        buttons = QMessageBox::Ok;
        Popups::Critical(parent, tr("Create Shortcut"),
                         tr("Failed to create a shortcut to %1").arg(game_title), buttons);
        return false;
    }
}

bool GMainWindow::MakeShortcutIcoPath(const u64 program_id, const std::string_view game_file_name,
                                      std::filesystem::path& out_icon_path) {
    // Get path to Citra icons directory & icon extension
    std::string ico_extension = "png";
#if defined(_WIN32)
    out_icon_path = PathFromUTF8(FileUtil::GetUserPath(FileUtil::UserPath::IconsDir));
    ico_extension = "ico";
#elif defined(__linux__) || defined(__FreeBSD__)
    out_icon_path =
        PathFromUTF8(FileUtil::GetUserDirectory("XDG_DATA_HOME") + "/icons/hicolor/256x256/");
#endif
    // Create icons directory if it doesn't exist
    if (!FileUtil::CreateFullPath(PathToUTF8(out_icon_path))) {
        Popups::Critical(
            this, tr("Create Icon"),
            tr("Cannot create icon file. Path \"%1\" does not exist and cannot be created.")
                .arg(QString::fromStdString(PathToUTF8(out_icon_path))),
            QMessageBox::StandardButton::Ok);
        out_icon_path.clear();
        return false;
    }

    // Create icon file path
    out_icon_path /=
        PathFromUTF8(program_id == 0 ? fmt::format("citra-{}.{}", game_file_name, ico_extension)
                                     : fmt::format("citra-{:016X}.{}", program_id, ico_extension));
    return true;
}

void GMainWindow::OnGameListCreateShortcut(u64 program_id, const std::string& game_path,
                                           GameListShortcutTarget target) {
    std::string citra_command{};
    bool skip_tryexec = false;
    const char* env_flatpak_id = getenv("FLATPAK_ID");
    if (env_flatpak_id) {
        citra_command = fmt::format("flatpak run {}", env_flatpak_id);
        skip_tryexec = true;
    } else {
        // Get path to Citra executable
        const QStringList args = QApplication::arguments();
        citra_command = args[0].toStdString();
        // If relative path, make it an absolute path
        if (citra_command.c_str()[0] == '.') {
            citra_command = FileUtil::GetCurrentDir().value_or("") + DIR_SEP + citra_command;
        }
    }

    // Shortcut path
    std::filesystem::path shortcut_path{};
    if (target == GameListShortcutTarget::Desktop) {
        shortcut_path = PathFromUTF8(
            QStandardPaths::writableLocation(QStandardPaths::DesktopLocation).toStdString());
    } else if (target == GameListShortcutTarget::Applications) {
        shortcut_path = PathFromUTF8(GetApplicationsDirectory());
    }

    // Icon path and title
    if (!std::filesystem::exists(shortcut_path)) {
        CreateShortcutMessagesGUI(this, CREATE_SHORTCUT_MSGBOX_ERROR, {});
        LOG_ERROR(Frontend, "Invalid shortcut target");
        return;
    }

    // Get title from game file
    const auto loader = Loader::GetLoader(game_path);
    std::string game_title = fmt::format("{:016X}", program_id);
    if (loader->ReadTitle(game_title, false) != Loader::ResultStatus::Success) {
        game_title = fmt::format("{:016x}", program_id);
    }

    // Delete illegal characters from title
    const std::string illegal_chars = "<>:\"/\\|?*.";
    for (auto it = game_title.rbegin(); it != game_title.rend(); ++it) {
        if (illegal_chars.find(*it) != std::string::npos) {
            game_title.erase(it.base() - 1);
        }
    }

    // Get icon from game file
    std::vector<u8> icon_image_file;
    if (loader->ReadIcon(icon_image_file, false) != Loader::ResultStatus::Success) {
        LOG_WARNING(Frontend, "Could not read icon from {:s}", game_path);
    }

    const QPixmap pixmap = GetQPixmapFromSMDH(icon_image_file);
    const QImage icon_data = pixmap.toImage();
    std::filesystem::path out_icon_path;
    if (MakeShortcutIcoPath(program_id, game_title, out_icon_path)) {
        if (!SaveIconToFile(out_icon_path, icon_data)) {
            LOG_ERROR(Frontend, "Could not write icon to file");
        }
    }

    const auto qt_game_title = QString::fromStdString(game_title);
#if defined(__linux__)
    // Special case for AppImages
    // Warn once if we are making a shortcut to a volatile AppImage
    const std::string appimage_ending =
        std::string(Common::g_scm_rev).substr(0, 9).append(".AppImage");
    if (citra_command.ends_with(appimage_ending) && !UISettings::values.shortcut_already_warned) {
        if (CreateShortcutMessagesGUI(this, CREATE_SHORTCUT_MSGBOX_APPIMAGE_VOLATILE_WARNING,
                                      qt_game_title)) {
            return;
        }
        UISettings::values.shortcut_already_warned = true;
    }
#endif // __linux__
    // Create shortcut
    std::string arguments = fmt::format("\"{:s}\"", game_path);
    if (CreateShortcutMessagesGUI(this, CREATE_SHORTCUT_MSGBOX_FULLSCREEN_PROMPT, qt_game_title)) {
        arguments = "-f " + arguments;
    }
    const std::string comment = fmt::format("Start {:s} with the Fusion3DS Emulator", game_title);
    const std::string categories = "Game;Emulator;Qt;";
    const std::string keywords = "3ds;Nintendo;";

    if (CreateShortcutLink(shortcut_path, comment, out_icon_path, citra_command, arguments,
                           categories, keywords, game_title, skip_tryexec)) {
        CreateShortcutMessagesGUI(this, CREATE_SHORTCUT_MSGBOX_SUCCESS, qt_game_title);
        return;
    }
    CreateShortcutMessagesGUI(this, CREATE_SHORTCUT_MSGBOX_ERROR, qt_game_title);
}

void GMainWindow::OnGameListDumpRomFS(QString game_path, u64 program_id) {
    auto* dialog = new QProgressDialog(tr("Dumping..."), tr("Cancel"), 0, 0, this);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setWindowFlags(dialog->windowFlags() &
                           ~(Qt::WindowCloseButtonHint | Qt::WindowContextHelpButtonHint));
    dialog->setCancelButton(nullptr);
    Popups::Adopt(dialog);
    dialog->setMinimumDuration(0);
    dialog->setValue(0);

    const auto base_path = fmt::format(
        "{}romfs/{:016X}", FileUtil::GetUserPath(FileUtil::UserPath::DumpDir), program_id);
    const auto update_path =
        fmt::format("{}romfs/{:016X}", FileUtil::GetUserPath(FileUtil::UserPath::DumpDir),
                    program_id | 0x0004000e00000000);
    using FutureWatcher = QFutureWatcher<std::pair<Loader::ResultStatus, Loader::ResultStatus>>;
    auto* future_watcher = new FutureWatcher(this);
    connect(
        future_watcher, &FutureWatcher::finished, this,
        [this, dialog, base_path, update_path, future_watcher] {
            --dumps;
            const auto [base, update] = future_watcher->result();
            // Not hide(): a dump may end before the dialog has come up, and then it still would
            dialog->reset();
            dialog->deleteLater();
            future_watcher->deleteLater();
            if (base != Loader::ResultStatus::Success) {
                Popups::Critical(this, QStringLiteral("Fusion3DS"),
                                 tr("Could not dump base RomFS.\nRefer to the log for details."));
                return;
            }
            QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(base_path)));
            if (update == Loader::ResultStatus::Success) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(update_path)));
            }
        });

    auto future = QtConcurrent::run([game_path, base_path, update_path] {
        std::unique_ptr<Loader::AppLoader> loader = Loader::GetLoader(game_path.toStdString());
        return std::make_pair(loader->DumpRomFS(base_path), loader->DumpUpdateRomFS(update_path));
    });
    ++dumps;
    future_watcher->setFuture(future);
}

void GMainWindow::OnGameListRecompile(const QString& game_path, const QString& name,
                                      u64 program_id) {
    GetRecompileDialog().Start(game_path, name, program_id);
}

#ifdef ENABLE_FUSION_EXPORT
void GMainWindow::OnGameListExport(const QString& game_path, const QString& name, u64 program_id) {
    const auto refuse = [this](const QString& text) {
        Popups::Warning(this, tr("Export a Game"), text);
    };
    if (emulation_running) {
        refuse(tr("Stop the game that is running first, so that its save is complete."));
        return;
    }
    const auto loader = Loader::GetLoader(game_path.toStdString());
    if (!loader) {
        refuse(tr("The file of the game cannot be read."));
        return;
    }
    // The same question as at a start of the game
    if (!Fusion::Recomp::ShouldRun(program_id, *loader)) {
        refuse(!Fusion::Recomp::HasLibrary(program_id) ? tr("The game has to be recompiled first.")
               : Fusion::Recomp::WhyRefused(program_id) == Fusion::Recomp::Refusal::Mod
                   ? tr("A mod changes this game so much that its recompiled code cannot be used. "
                        "Remove the mod first.")
                   : tr("The recompiled code does not fit the game anymore. Recompile it again "
                        "first."));
        game_list->RefreshHomeScreen();
        return;
    }

    Fusion::Standalone::Request request;
    request.title_id = program_id;
    request.name = name.simplified().toStdString();
    request.game = PathFromUTF8(game_path.toStdString());
    request.ours = OurFolders();
    request.program = PathFromUTF8(QCoreApplication::applicationFilePath().toStdString());
    request.library = PathFromUTF8(Fusion::Recomp::LibraryPath(program_id));
    if (u64 extra_data{}; loader->ReadExtdataId(extra_data) == Loader::ResultStatus::Success) {
        request.extra_data.push_back(static_cast<u32>(extra_data));
    }
    if (std::vector<u8> icon; loader->ReadIcon(icon, true) == Loader::ResultStatus::Success &&
                              Loader::IsValidSMDH(icon)) {
        const QImage picture =
            GetQPixmapFromSMDH(icon).toImage().convertToFormat(QImage::Format_RGBA8888);
        request.icon.assign(picture.constBits(), picture.constBits() + picture.sizeInBytes());
        // The short name can be the same for all games of a series
        Loader::SMDH smdh;
        std::memcpy(&smdh, icon.data(), sizeof(smdh));
        const QString title =
            GetQStringLongTitleFromSMDH(smdh, Loader::SMDH::TitleLanguage::English).simplified();
        if (!title.isEmpty()) {
            request.name = title.toStdString();
        }
    }
    ExportDialog dialog(this, std::move(request), [this] { config->Save(); });
    Popups::Exec(dialog);
}
#endif

void GMainWindow::OnGameListDeleteRecompiled(const QString& name, u64 program_id) {
    const auto answer = Popups::Question(
        this, QStringLiteral("Fusion3DS"),
        tr("Delete the recompiled code of '%1'? The game itself and its saves stay. It then runs "
           "on the JIT until you recompile it again.")
            .arg(name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }
    if (!Fusion::Recomp::DeleteLibrary(program_id)) {
        Popups::Warning(this, QStringLiteral("Fusion3DS"),
                        tr("The recompiled code could not be deleted. If the game is running, "
                           "stop it first."));
    }
}

void GMainWindow::OnGameListOpenDirectory(const QString& directory) {
    QString path;
    if (directory == QStringLiteral("INSTALLED")) {
        path = QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir) +
                                      "Nintendo "
                                      "3DS/00000000000000000000000000000000/"
                                      "00000000000000000000000000000000/title/00040000");
    } else if (directory == QStringLiteral("SYSTEM")) {
        path = QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir) +
                                      "00000000000000000000000000000000/title/00040010");
    } else {
        path = directory;
    }
    if (!QFileInfo::exists(path)) {
        Popups::Critical(this, tr("Error Opening %1").arg(path), tr("Folder does not exist!"));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void GMainWindow::OnGameListAddDirectory() {
    const QString dir_path = QFileDialog::getExistingDirectory(this, tr("Select Directory"));
    if (dir_path.isEmpty())
        return;
    AddGamesFolder(dir_path);
}

void GMainWindow::AddGamesFolder(const QString& dir_path) {
    if (game_list->HasHomeScreen()) {
        game_list->AddFolders({dir_path});
        return;
    }
    UISettings::GameDir game_dir{dir_path, false, true};
    if (!UISettings::values.game_dirs.contains(game_dir)) {
        UISettings::values.game_dirs.append(game_dir);
        game_list->PopulateAsync(UISettings::values.game_dirs);
    } else {
        LOG_WARNING(Frontend, "Selected directory is already in the application list");
    }
}

void GMainWindow::OnGameListShowList(bool show) {
    if (emulation_running && ui->action_Single_Window_Mode->isChecked())
        return;
    game_list->setVisible(show && !only_game);
    game_list_placeholder->setVisible(!show && !only_game);
};

void GMainWindow::OnToggleHomeScreen(bool enabled) {
    UISettings::values.home_screen = enabled;
    game_list->SetHomeScreen(enabled);
    game_list->SetFilterVisible(ui->action_Show_Filter_Bar->isChecked());
    if (emulation_running) {
        game_list->SetHomeRunning(true);
    }
    // To find out whether the list is empty changes it, which it must not while it is being read
    OnGameListShowList(enabled || game_list->IsPopulating() || !game_list->IsEmpty());
    UpdateHomeChrome();
    UpdateUITheme();
    emit UpdateThemedIcons();
}

void GMainWindow::UpdateHomeChrome() {
    if (emulation_running && isFullScreen() && ui->action_Fullscreen->isChecked()) {
        return; // ShowFullscreen has hidden the bars, and HideFullscreen brings them back
    }
    const bool bare = only_game || (game_list->HasHomeScreen() && !emulation_running);
    ui->menubar->setVisible(!bare || ui->menubar->isNativeMenuBar());
    // The progress of an installation is in the status bar
    statusBar()->setVisible(!progress_bar->isHidden() ||
                            (!bare && ui->action_Show_Status_Bar->isChecked()));
}

void GMainWindow::OnHomeMenu(const QPoint& position) {
    QMenu menu(this);
    game_list->AddFolderMenu(*menu.addMenu(tr("Game Folders")));
    menu.addSeparator();
    menu.addActions(ui->menubar->actions());
    Popups::ShowMenu(this, menu, position);
}

/// A file with the settings of a game, see src/fusion/profile
static bool IsGameProfile(const QString& path) {
    return QFileInfo(path).suffix().toStdString() == Fusion::Profile::Extension;
}

void GMainWindow::OnHomeFilesDropped(const QStringList& paths) {
    static const QStringList archives{QStringLiteral("cia"), QStringLiteral("zcia"),
                                      QStringLiteral("bcia")};
    QStringList to_install, games;
    for (const QString& path : paths) {
        const QString suffix = QFileInfo(path).suffix();
        if (archives.contains(suffix, Qt::CaseInsensitive)) {
            to_install << path;
        } else if (GameList::supported_file_extensions.contains(suffix, Qt::CaseInsensitive)) {
            games << path;
        }
    }
    if (emulation_running && paths.size() == 1 &&
        QFileInfo(paths.front()).suffix().compare(QStringLiteral("bin"), Qt::CaseInsensitive) ==
            0) {
        LoadAmiibo(paths.front());
    } else if (paths.size() == 1 && IsGameProfile(paths.front())) {
        OnGameProfileFile(paths.front());
    } else if (!to_install.isEmpty()) {
        if (to_install.size() < paths.size()) {
            game_list->ShowOnHomeScreen(
                tr("Only the CIA files are installed. The other files were left out."));
        }
        InstallCIA(to_install);
    } else if (games.size() == 1 && paths.size() == 1) {
        if (ConfirmChangeGame()) {
            BootGame(games.front());
        }
    } else if (!games.isEmpty()) {
        game_list->ShowOnHomeScreen(tr(
            "To play a game, drop only its file. To add games, drop the folder that holds them."));
    } else {
        game_list->ShowOnHomeScreen(tr("This file is neither a game nor a theme."));
    }
}

static std::string ConfigNameOf(u64 title_id, const std::string& file) {
    return title_id == 0 ? std::string(FileUtil::GetFilename(file))
                         : fmt::format("{:016X}", title_id);
}

std::string GMainWindow::RunningConfigName() const {
    if (!system.IsPoweredOn()) {
        return game_config_name; // It is just starting
    }
    auto& loader = system.GetAppLoader();
    u64 title_id{};
    if (loader.ReadProgramId(title_id) != Loader::ResultStatus::Success) {
        return {};
    }
    return ConfigNameOf(title_id, loader.GetFilePath());
}

void GMainWindow::OnGameListOpenPerGameProperties(const QString& file) {
    const auto loader = Loader::GetLoader(file.toStdString());

    u64 title_id{};
    if (!loader || loader->ReadProgramId(title_id) != Loader::ResultStatus::Success) {
        Popups::Information(this, tr("Properties"),
                            tr("The application properties could not be loaded."));
        return;
    }
    if (emulation_running && ConfigNameOf(title_id, file.toStdString()) != RunningConfigName()) {
        // Opening them reads all of its settings, and the running game would go on with those
        Popups::Information(this, tr("Properties"),
                            tr("While a game is running, you can only open its own properties. "
                               "Stop the game first."));
        return;
    }

    OpenPerGameConfiguration(title_id, file);
}

void GMainWindow::OnMenuLoadFile() {
    const QString extensions = QStringLiteral("*.").append(
        GameList::supported_file_extensions.join(QStringLiteral(" *.")));
    const QString file_filter = tr("3DS Executable") + QStringLiteral(" (%1)").arg(extensions) +
                                QStringLiteral(";;") + tr("All Files") + QStringLiteral(" (*.*)");
    const QString filename = QFileDialog::getOpenFileName(
        this, tr("Load File"), UISettings::values.roms_path, file_filter);

    if (filename.isEmpty()) {
        return;
    }

    UISettings::values.roms_path = QFileInfo(filename).path();
    BootGame(filename);
}

void GMainWindow::OnMenuBringOver() {
    HoldGames([this] { ShowAzaharImport(true); });
}

void GMainWindow::HoldGames(const std::function<void()>& show) {
    ++open_pages;
    holds_games = true;
    show();
    holds_games = --open_pages > 0;
    StartHeldGame();
}

void GMainWindow::StartHeldGame() {
    if (held_game.isEmpty()) {
        return;
    }
    // Not behind something that is open
    if (IsAsking()) {
        held_game_timer.start(200);
        return;
    }
    const QString game = std::exchange(held_game, {});
    if (ConfirmChangeGame()) {
        BootGame(game);
    }
}

bool GMainWindow::IsAsking() const {
    return holds_games || settings_are_open || !isVisible() || Popups::IsOpen() ||
           Popups::IsClosing() || QApplication::activeModalWidget();
}

void GMainWindow::ShowStartPages() {
    // If the whole program is closed meanwhile, the player has not seen what would come next
    const auto is_closing = [this] { return Popups::IsClosing() || !isVisible(); };
    TellMissingStorage();
    if (UISettings::values.azahar_import_pending && !is_closing()) {
        ShowAzaharImport(false);
    }
    if (is_closing() || !held_game.isEmpty() || emulation_running || emu_thread) {
        return;
    }
    const Fusion::News::Seen& seen = UISettings::values.seen;
    switch (Fusion::News::AtStart(seen)) {
    case Fusion::News::Page::None:
        LOG_INFO(Frontend, "Start: nothing to show");
        break;
    case Fusion::News::Page::FirstSteps:
        LOG_INFO(Frontend, "Start: first steps");
        OpenFirstSteps();
        break;
    case Fusion::News::Page::News:
        LOG_INFO(Frontend, "Start: news");
        ShowNews(Fusion::News::Unseen(seen.news));
        break;
    }
}

void GMainWindow::OpenFirstSteps() {
    if (ShowFirstSteps() && !Popups::IsClosing()) {
        UISettings::values.seen.setup = true;
        config->Save();
    }
}

void GMainWindow::ShowNews(std::span<const Fusion::News::Release> releases) {
    if (emulation_running) {
        return;
    }
    WhatsNewDialog dialog(this, releases,
                          [this](Fusion::News::Target target) { OpenNewsTarget(target); });
    Popups::Exec(dialog, Popups::Shape::Page);
    // Closed together with the whole program, it comes again. Somebody new who opens it from the
    // menu still gets the first steps, because there was no news for them.
    Fusion::News::Seen& seen = UISettings::values.seen;
    if (Popups::IsClosing() || !isVisible() ||
        Fusion::News::AtStart(seen) != Fusion::News::Page::News) {
        return;
    }
    seen = Fusion::News::Shown(seen);
    config->Save();
}

void GMainWindow::OpenNewsTarget(Fusion::News::Target target) {
    using Fusion::News::Target;
    switch (target) {
    case Target::None:
        break;
    case Target::Looks:
        OpenSettings(SettingsPage::Enhancements, "screen_look_combobox");
        break;
    case Target::Hotkeys:
        OpenSettings(SettingsPage::Hotkeys, "Turbo Mode (Hold)"); // Called Fast Forward (Hold)
        break;
    case Target::LowerScreenKey:
        OpenSettings(SettingsPage::Hotkeys, "Show Lower Screen Large (Hold)");
        break;
    case Target::Azahar:
        ShowAzaharImport(true); // Without HoldGames, which is still waiting for this page
        break;
    case Target::Enhanced:
        ShowFirstSteps(Fusion::Guide::Page::Look);
        break;
    case Target::FirstSteps:
        OpenFirstSteps();
        break;
    case Target::MiiFaces:
        ShowMiiFaces();
        break;
    }
}

void GMainWindow::ShowMiiFaces() {
    Fusion::Launcher::MiiFaces dialog(this);
    Popups::Exec(dialog);
}

void GMainWindow::TellMissingStorage() {
    const bool only_console = config->MissingSdmc().empty();
    const std::string& folder = only_console ? config->MissingNand() : config->MissingSdmc();
    if (folder.empty()) {
        return;
    }
    const QString first = only_console ? tr("The folder for the data of the console is not there:")
                                       : tr("The folder for your saves is not there:");
    Popups::Warning(
        this, QStringLiteral("Fusion3DS"),
        first + QStringLiteral("\n") + QDir::toNativeSeparators(QString::fromStdString(folder)) +
            QStringLiteral("\n\n") +
            tr("If it is on another drive, connect that drive and start Fusion3DS again. Until "
               "then, the usual folder is used, and what you have saved is not in it. You can "
               "choose another folder in the settings under Storage."));
}

void GMainWindow::ShowAzaharImport(bool asked) {
    if (emulation_running) {
        return;
    }
    if (!asked && Fusion::Import::FindSources(Fusion::Import::SystemPlaces()).empty()) {
        UISettings::values.azahar_import_pending = false; // It is gone by now
        return;
    }
    game_list->SetDirectoryWatcherEnabled(false);
    AzaharImportDialog dialog(
        this,
        {.name_of =
             [this](u64 title_id) {
                 return game_list->FindGameByProgramID(title_id, GameListItemPath::TitleRole);
             },
         .prepare = [this] { play_time_manager->Save(); },
         .change_settings =
             [this](const std::function<void()>& change) { ChangeSettingsFile(change); }},
        OurFolders(), asked);
    Popups::Exec(dialog, Popups::Shape::Page);
    game_list->SetDirectoryWatcherEnabled(true);

    if (dialog.IsDone()) {
        UISettings::values.azahar_import_pending = false;
        config->Save();
        if (!multiplayer_state->IsHostingPublicRoom()) {
            multiplayer_state->UpdateCredentials(); // The console can have another name
        }
    }
    if (dialog.HasBroughtFiles()) {
        HW::UniqueData::InvalidateSecureData();
        play_time_manager->Reload();
        UpdateBootHomeMenuState();
        game_list->PopulateAsync(UISettings::values.game_dirs);
    }
}

void GMainWindow::ChangeSettingsFile(const std::function<void()>& change) {
    const QString old_language = UISettings::values.language;
#ifdef ENABLE_DISCORD_RPC
    const bool old_discord_presence = UISettings::values.enable_discord_presence.GetValue();
#endif
    config->ChangeFile(change);

    if (const QString language = UISettings::values.language; language != old_language) {
        UISettings::values.language = old_language;
        OnLanguageChanged(language);
    }
    hotkey_registry.ForgetKeys();
    InitializeHotkeys();
#ifdef ENABLE_DISCORD_RPC
    if (UISettings::values.enable_discord_presence.GetValue() != old_discord_presence) {
        SetDiscordEnabled(UISettings::values.enable_discord_presence.GetValue());
        discord_rpc->Update(system.IsPoweredOn());
    }
#endif
    system.ApplySettings();
    Settings::LogSettings();
    ui->action_Single_Window_Mode->setChecked(UISettings::values.single_window_mode.GetValue());
    ToggleWindowMode();
    emit UpdateThemedIcons(); // The home screen looks at the controllers again
    SyncMenuUISettings();
    ReloadTurbo();
    UpdateSecondaryWindowVisibility();
    UpdateBootHomeMenuState();
    UpdateStatusButtons();
    UpdateRecentFiles();
    game_list->PopulateAsync(UISettings::values.game_dirs);
}

void GMainWindow::OnMenuSetUpSystemFiles() {
    // Before the player goes to the console for nothing
    const auto is_possible = [this](bool new_3ds) {
        const std::string reason = Fusion::Setup::WhyNotPossible(new_3ds);
        if (!reason.empty()) {
            Popups::Warning(this, tr("Set Up System Files"), QString::fromStdString(reason));
        }
        return reason.empty();
    };
    if (!is_possible(false)) {
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Set Up System Files"));

    QVBoxLayout layout(&dialog);

    QLabel label_description(
        tr("<p>Fusion3DS needs console unique data and firmware files from a real console to be "
           "able to use some of its features.<br>Such files and data can be set up with the <a "
           "href=https://github.com/azahar-emu/ArticSetupTool>Azahar "
           "Artic Setup Tool</a><br>Notes:<ul><li><b>This operation will install console unique "
           "data to Fusion3DS, do not share your user or nand folders<br>after performing the "
           "setup "
           "process!</b></li><li>While doing the setup process, Fusion3DS will link to the console "
           "running the setup tool. You can unlink the<br>console later from the System tab in the "
           "emulator configuration menu.</li><li>Do not go online with both Fusion3DS and your 3DS "
           "console at the same time after setting up system files,<br>as it could cause "
           "issues.</li><li>Old 3DS setup is needed for the New 3DS setup to work (doing both "
           "setup modes is recommended).</li><li>Both setup modes will work regardless of the "
           "model of the console running the setup tool.</li></ul><hr></p>"),
        &dialog);
    label_description.setOpenExternalLinks(true);
    layout.addWidget(&label_description);

    QHBoxLayout layout_h(&dialog);
    layout.addLayout(&layout_h);

    QLabel label_enter(tr("Enter Azahar Artic Setup Tool address:"), &dialog);

    layout_h.addWidget(&label_enter);

    QLineEdit textInput(UISettings::values.last_artic_base_addr, &dialog);
    layout_h.addWidget(&textInput);

    QLabel label_select(QStringLiteral("<br>") + tr("Choose setup mode:"), &dialog);
    layout.addWidget(&label_select);

    std::pair<bool, bool> install_state = Core::AreSystemTitlesInstalled();

    QRadioButton radio1(&dialog);
    QRadioButton radio2(&dialog);
    QString new3dsSetupString = tr("New 3DS setup");
    QString old3dsSetupString = tr("Old 3DS setup");
    QString availableIcon = QStringLiteral("(\u2139\uFE0F) ");
    QString unavailableIcon = QStringLiteral("(\u26A0) ");
    QString installedIcon = QStringLiteral("(\u2705) ");
    if (!install_state.first) {
        radio1.setChecked(true);

        radio1.setText(availableIcon + old3dsSetupString);
        radio1.setToolTip(tr("Setup is possible."));

        radio2.setText(unavailableIcon + new3dsSetupString);
        radio2.setToolTip(tr("Old 3DS setup is required first."));
        radio2.setEnabled(false);
    } else {
        radio1.setText(installedIcon + old3dsSetupString);
        radio1.setToolTip(tr("Setup completed."));

        if (!install_state.second) {
            radio2.setChecked(true);

            radio2.setText(availableIcon + new3dsSetupString);
            radio2.setToolTip(tr("Setup is possible."));
        } else {
            radio1.setChecked(true);

            radio2.setText(installedIcon + new3dsSetupString);
            radio2.setToolTip(tr("Setup completed."));
        }
    }
    layout.addWidget(&radio1);
    layout.addWidget(&radio2);

    QDialogButtonBox buttonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(&buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout.addWidget(&buttonBox);

    int res = Popups::Exec(dialog);
    if (res == QDialog::Accepted) {
        bool is_o3ds = radio1.isChecked();
        if (!is_o3ds && !is_possible(true)) {
            return;
        }
        if ((is_o3ds && install_state.first) || (!is_o3ds && install_state.second)) {
            QMessageBox::StandardButton answer =
                Popups::Question(this, tr("Set Up System Files"),
                                 tr("The system files for the selected mode are already set "
                                    "up.\nReinstall the files anyway?"),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes) {
                return;
            }
        }
        QString addr = textInput.text();
        UISettings::values.last_artic_base_addr = addr;
        BootGame(QString::fromStdString(is_o3ds ? "articinio://" : "articinin://").append(addr));
    }
}

void GMainWindow::OnMenuInstallCIA() {
    QStringList filepaths = QFileDialog::getOpenFileNames(
        this, tr("Load Files"), UISettings::values.roms_path,
        tr("3DS Installation File") + QStringLiteral(" (*.cia *.bcia *.zcia);;") + tr("All Files") +
            QStringLiteral(" (*.*)"));

    if (filepaths.isEmpty()) {
        return;
    }

    UISettings::values.roms_path = QFileInfo(filepaths[0]).path();
    InstallCIA(filepaths);
}

void GMainWindow::OnMenuConnectArticBase() {
    const auto res =
        Popups::AskText(this, tr("Connect to Artic Base"), tr("Enter Artic Base server address:"),
                        UISettings::values.last_artic_base_addr, 1024);
    if (res) {
        UISettings::values.last_artic_base_addr = *res;
        BootGame(QString::fromStdString("articbase://").append(*res));
    }
}

void GMainWindow::OnMenuBootHomeMenu(u32 region) {
    BootGame(QString::fromStdString(Core::GetHomeMenuNcchPath(region)));
}

void GMainWindow::InstallCIA(QStringList filepaths) {
    if (!ui->action_Install_CIA->isEnabled()) {
        const QString text =
            tr("Another installation is still running. Try again when it is done.");
        if (game_list->HasHomeScreen() && game_list->isVisible()) {
            game_list->ShowOnHomeScreen(text);
        } else {
            Popups::Information(this, QStringLiteral("Fusion3DS"), text);
        }
        return;
    }
    ui->action_Install_CIA->setEnabled(false);
    game_list->SetDirectoryWatcherEnabled(false);

    emit UpdateProgress(0, 0);

    (void)QtConcurrent::run([this, filepaths] {
        Service::AM::InstallStatus status;
        const auto cia_progress = [&](std::size_t written, std::size_t total) {
            emit UpdateProgress(written, total);
        };
        for (const auto& current_path : filepaths) {
            status = Service::AM::InstallCIA(current_path.toStdString(), cia_progress);
            emit CIAInstallReport(status, current_path);
        }
        emit CIAInstallFinished();
    });
}

void GMainWindow::OnUpdateProgress(std::size_t written, std::size_t total) {
    if (written == 0 and total == 0) {
        progress_bar->show();
        UpdateHomeChrome();
        progress_bar->setValue(0);
        progress_bar->setMaximum(INT_MAX);
    }
    progress_bar->setValue(
        static_cast<int>(INT_MAX * (static_cast<double>(written) / static_cast<double>(total))));
}

void GMainWindow::OnCIAInstallReport(Service::AM::InstallStatus status, QString filepath) {
    QString filename = QFileInfo(filepath).fileName();
    switch (status) {
    case Service::AM::InstallStatus::Success:
        this->statusBar()->showMessage(tr("%1 has been installed successfully.").arg(filename));
        game_list->ShowOnHomeScreen(tr("%1 has been installed successfully.").arg(filename));
        break;
    case Service::AM::InstallStatus::ErrorFailedToOpenFile:
        Popups::Critical(this, tr("Unable to open File"), tr("Could not open %1").arg(filename));
        break;
    case Service::AM::InstallStatus::ErrorAborted:
        Popups::Critical(
            this, tr("Installation aborted"),
            tr("The installation of %1 was aborted. Please see the log for more details")
                .arg(filename));
        break;
    case Service::AM::InstallStatus::ErrorInvalid:
        Popups::Critical(this, tr("Invalid File"), tr("%1 is not a valid CIA").arg(filename));
        break;
    case Service::AM::InstallStatus::ErrorEncrypted:
        Popups::Critical(
            this, tr("CIA Encrypted"),
            tr("%1 is still locked: it is encrypted, so Fusion3DS cannot install it.<br/><br/>"
               "Please dump it again from your own 3DS, without encryption. Our "
               "<a href='%2'>help page</a> tells you more.")
                .arg(filename.toHtmlEscaped(), QStringLiteral(FUSION3DS_LINK_HELP)));
        break;
    case Service::AM::InstallStatus::ErrorFileNotFound:
        Popups::Critical(this, tr("Unable to find File"), tr("Could not find %1").arg(filename));
        break;
    case Service::AM::InstallStatus::ErrorCannotCheckBundle:
        break;
    }
}

void GMainWindow::OnCompressFinished(bool is_compress, bool success) {
    progress_bar->hide();
    UpdateHomeChrome();
    progress_bar->setValue(0);

    if (!success) {
        if (is_compress) {
            Popups::Critical(this, tr("Z3DS Compression"),
                             tr("Failed to compress some files, check log for details."));
        } else {
            Popups::Critical(this, tr("Z3DS Compression"),
                             tr("Failed to decompress some files, check log for details."));
        }
    } else {
        if (is_compress) {
            Popups::Information(this, tr("Z3DS Compression"),
                                tr("All files have been compressed successfully."));
        } else {
            Popups::Information(this, tr("Z3DS Compression"),
                                tr("All files have been decompressed successfully."));
        }
    }
}

void GMainWindow::OnBundleFinished(bool is_bundle, bool success) {
    progress_bar->hide();
    UpdateHomeChrome();
    progress_bar->setValue(0);

    if (!success) {
        if (is_bundle) {
            Popups::Critical(this, tr("Bundle File"),
                             tr("Failed to create the bundle, check log for details."));
        } else {
            Popups::Critical(this, tr("Bundle File"),
                             tr("Failed to extract the bundle, check log for details."));
        }
    } else {
        if (is_bundle) {
            Popups::Information(this, tr("Bundle File"),
                                tr("Bundle has been created successfully."));
        } else {
            Popups::Information(this, tr("Bundle File"),
                                tr("Bundle has been extracted successfully."));
        }
    }
}

void GMainWindow::OnCIAInstallFinished() {
    progress_bar->hide();
    UpdateHomeChrome();
    progress_bar->setValue(0);
    game_list->SetDirectoryWatcherEnabled(true);
    ui->action_Install_CIA->setEnabled(true);
    game_list->PopulateAsync(UISettings::values.game_dirs);
}

void GMainWindow::UninstallTitles(
    const std::vector<std::tuple<Service::FS::MediaType, u64, QString>>& titles) {
    if (titles.empty()) {
        return;
    }

    // Select the first title in the list as representative.
    const auto first_name = std::get<QString>(titles[0]);

    QProgressDialog progress(tr("Uninstalling '%1'...").arg(first_name), tr("Cancel"), 0,
                             static_cast<int>(titles.size()), this);
    progress.setWindowModality(Qt::WindowModal);

    QFutureWatcher<void> future_watcher;
    QObject::connect(&future_watcher, &QFutureWatcher<void>::finished, &progress,
                     &QProgressDialog::reset);
    QObject::connect(&progress, &QProgressDialog::canceled, &future_watcher,
                     &QFutureWatcher<void>::cancel);
    QObject::connect(&future_watcher, &QFutureWatcher<void>::progressValueChanged, &progress,
                     &QProgressDialog::setValue);

    auto failed = false;
    QString failed_name;

    const auto uninstall_title = [&future_watcher, &failed, &failed_name](const auto& title) {
        const auto name = std::get<QString>(title);
        const auto media_type = std::get<Service::FS::MediaType>(title);
        const auto program_id = std::get<u64>(title);

        const auto result = Service::AM::UninstallProgram(media_type, program_id);
        if (result.IsError()) {
            LOG_ERROR(Frontend, "Failed to uninstall '{}': 0x{:08X}", name.toStdString(),
                      result.raw);
            failed = true;
            failed_name = name;
            future_watcher.cancel();
        }
    };

    future_watcher.setFuture(QtConcurrent::map(titles, uninstall_title));
    Popups::Exec(progress);
    future_watcher.waitForFinished();

    if (failed) {
        Popups::Critical(this, QStringLiteral("Fusion3DS"),
                         tr("Failed to uninstall '%1'.").arg(failed_name));
    } else if (!future_watcher.isCanceled()) {
        Popups::Information(this, QStringLiteral("Fusion3DS"),
                            tr("Successfully uninstalled '%1'.").arg(first_name));
        emit InstalledTitlesChanged();
    }
}

void GMainWindow::OnMenuRecentFile() {
    QAction* action = qobject_cast<QAction*>(sender());
    ASSERT(action);

    const QString filename = action->data().toString();
    if (QFileInfo::exists(filename)) {
        BootGame(filename);
    } else {
        // Display an error message and remove the file from the list.
        Popups::Information(this, tr("File not found"), tr("File \"%1\" not found").arg(filename));

        UISettings::values.recent_files.removeOne(filename);
        UpdateRecentFiles();
    }
}

void GMainWindow::OnResumeGame(bool first_start) {
    qt_cameras->ResumeCameras();

    PreventOSSleep();

    emu_thread->SetRunning(true);
    system.frame_limiter.SetFrameAdvancing(false);
    graphics_api_button->setEnabled(false);

    UpdateMenuState();

    play_time_manager->SetProgramId(game_title_id);
    play_time_manager->Start();

    if (first_start) {
#ifdef ENABLE_DISCORD_RPC
        discord_rpc->Update(true);
#endif
    }

#ifdef __unix__
    Common::Linux::StartGamemode();
#endif

    UpdateSaveStates();
    UpdateStatusButtons();
}

void GMainWindow::OnRestartGame() {
    if (!system.IsPoweredOn()) {
        return;
    }
    // Make a copy since BootGame edits game_path
    BootGame(QString(game_path));
}

void GMainWindow::OnPauseGame() {
    system.frame_limiter.SetFrameAdvancing(true);
    qt_cameras->PauseCameras();

    play_time_manager->Stop();

    UpdateMenuState();
    AllowOSSleep();

#ifdef __unix__
    Common::Linux::StopGamemode();
#endif
}

void GMainWindow::OnPauseContinueGame() {
    if (emulation_running) {
        if (emu_thread->IsRunning() && !system.frame_limiter.IsFrameAdvancing()) {
            OnPauseGame();
        } else {
            OnResumeGame(false);
        }
    }
}

void GMainWindow::OnStopGame() {
    SetTurboEnabled(false);

    play_time_manager->Stop();
    // Update game list to show new play time
    game_list->PopulateAsync(UISettings::values.game_dirs);

    ShutdownGame();
}

void GMainWindow::OnLoadComplete() {
    loading_screen->OnLoadComplete();
    UpdateSecondaryWindowVisibility();
}

void GMainWindow::ToggleFullscreen() {
    if (!emulation_running) {
        return;
    }
    if (secondary_window->isVisible() && secondary_window->isActiveWindow()) {
        // undo the action and fullscreen secondary manually
        ui->action_Fullscreen->toggle();
        ToggleSecondaryFullscreen();
    } else {
        if (ui->action_Fullscreen->isChecked()) {
            ShowFullscreen();
        } else {
            HideFullscreen();
        }
    }
}

#ifdef _WIN32
/// While it lives, Qt does not hear of a new size of the window.
class SizeChangeHidden : public QAbstractNativeEventFilter {
public:
    explicit SizeChangeHidden(HWND window_) : window{window_} {
        qApp->installNativeEventFilter(this);
    }
    ~SizeChangeHidden() override {
        qApp->removeNativeEventFilter(this);
    }
    bool nativeEventFilter(const QByteArray&, void* message, qintptr* result) override {
        const MSG* msg = static_cast<const MSG*>(message);
        if (msg->hwnd != window || msg->message != WM_SIZE) {
            return false;
        }
        *result = 0;
        return true;
    }

private:
    HWND window;
};

static void ChangeHeight(HWND window, int by) {
    RECT place;
    if (GetWindowRect(window, &place)) {
        SetWindowPos(window, nullptr, 0, 0, place.right - place.left, place.bottom - place.top + by,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}
#endif

/// Shows a window in full screen. If one with OpenGL has exactly the size of the screen, Windows
/// shows only that window, and a menu on top of it cannot be seen. So it becomes one pixel higher.
static void StartFullscreen(QWidget* window, [[maybe_unused]] bool also_vulkan = false) {
    window->showFullScreen();
#ifdef _WIN32
    if (also_vulkan || Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::OpenGL) {
        // Qt would take a window that is higher than the screen for a normal one
        const HWND handle = reinterpret_cast<HWND>(window->winId());
        const SizeChangeHidden hidden{handle};
        ChangeHeight(handle, 1);
        window->setProperty("is_higher", true);
    }
#endif
}

/// To be called before the window leaves full screen. Qt hears of the size of the screen here, in
/// case it has seen the other one after all. Without that, the window would come back without a
/// title bar.
static void EndFullscreen([[maybe_unused]] QWidget* window) {
#ifdef _WIN32
    if (window->property("is_higher").toBool()) {
        window->setProperty("is_higher", false);
        ChangeHeight(reinterpret_cast<HWND>(window->winId()), -1);
    }
#endif
}

void GMainWindow::ToggleSecondaryFullscreen() {
    if (!emulation_running) {
        return;
    }
    if (secondary_window->isFullScreen()) {
#ifdef NEEDS_ROUND_CORNERS_FIX
        WindowCornerManager::instance().blockRoundedCorners(secondary_window, false);
#endif
        EndFullscreen(secondary_window);
        secondary_window->restoreGeometry(UISettings::values.secondarywindow_geometry);
        secondary_window->showNormal();
    } else {
#ifdef NEEDS_ROUND_CORNERS_FIX
        WindowCornerManager::instance().blockRoundedCorners(secondary_window, true);
#endif
        UISettings::values.secondarywindow_geometry = secondary_window->saveGeometry();
        LOG_INFO(Frontend, "Attempting to fullscreen secondary window");
        StartFullscreen(secondary_window);
    }
}

void GMainWindow::ShowFullscreen() {
    if (ui->action_Single_Window_Mode->isChecked()) {
        UISettings::values.geometry = saveGeometry();
        ui->menubar->hide();
        statusBar()->hide();
#ifdef NEEDS_ROUND_CORNERS_FIX
        WindowCornerManager::instance().blockRoundedCorners(this, true);
#endif
        StartFullscreen(this, only_game.has_value());
    } else {
        UISettings::values.renderwindow_geometry = render_window->saveGeometry();
#ifdef NEEDS_ROUND_CORNERS_FIX
        WindowCornerManager::instance().blockRoundedCorners(render_window, true);
#endif
        StartFullscreen(render_window);
    }
}

void GMainWindow::HideFullscreen() {
    if (ui->action_Single_Window_Mode->isChecked()) {
        statusBar()->setVisible(ui->action_Show_Status_Bar->isChecked() && !only_game);
        ui->menubar->setVisible(!only_game);
#ifdef NEEDS_ROUND_CORNERS_FIX
        WindowCornerManager::instance().blockRoundedCorners(this, false);
#endif
        EndFullscreen(this);
        showNormal();
        restoreGeometry(UISettings::values.geometry);
    } else {
#ifdef NEEDS_ROUND_CORNERS_FIX
        WindowCornerManager::instance().blockRoundedCorners(render_window, false);
#endif
        EndFullscreen(render_window);
        render_window->showNormal();
        render_window->restoreGeometry(UISettings::values.renderwindow_geometry);
    }
}

void GMainWindow::ToggleWindowMode() {
    if (ui->action_Single_Window_Mode->isChecked()) {
        // Render in the main window...
        UISettings::values.renderwindow_geometry = render_window->saveGeometry();
        ui->horizontalLayout->addWidget(render_window);
        render_window->setFocusPolicy(Qt::StrongFocus);
        if (emulation_running) {
            render_window->setVisible(true);
            render_window->setFocus();
            game_list->hide();
        }

    } else {
        // Render in a separate window...
        ui->horizontalLayout->removeWidget(render_window);
        render_window->setParent(nullptr);
        if (emulation_running) {
            render_window->setVisible(true);
            render_window->restoreGeometry(UISettings::values.renderwindow_geometry);
            game_list->setVisible(!only_game);
        }
    }
}

void GMainWindow::UpdateSecondaryWindowVisibility() {
    if (!emulation_running) {
        return;
    }
    if (Settings::values.layout_option.GetValue() == Settings::LayoutOption::SeparateWindows) {
        secondary_window->restoreGeometry(UISettings::values.secondarywindow_geometry);
        secondary_window->show();
    } else {
        UISettings::values.secondarywindow_geometry = secondary_window->saveGeometry();
        secondary_window->hide();
    }
    // make sure focus is on primary window whenever this changes
    if (UISettings::values.single_window_mode.GetValue()) {
        QApplication::setActiveWindow(this);
    } else {
        QApplication::setActiveWindow(render_window);
    }
}

void GMainWindow::ChangeScreenLayout() {
    Settings::LayoutOption new_layout = Settings::LayoutOption::Default;
    if (ui->action_Screen_Layout_Default->isChecked()) {
        new_layout = Settings::LayoutOption::Default;
    } else if (ui->action_Screen_Layout_Single_Screen->isChecked()) {
        new_layout = Settings::LayoutOption::SingleScreen;
    } else if (ui->action_Screen_Layout_Large_Screen->isChecked()) {
        new_layout = Settings::LayoutOption::LargeScreen;
        ui->menu_Small_Screen_Position->setEnabled(true);
    } else if (ui->action_Screen_Layout_Hybrid_Screen->isChecked()) {
        new_layout = Settings::LayoutOption::HybridScreen;
    } else if (ui->action_Screen_Layout_Side_by_Side->isChecked()) {
        new_layout = Settings::LayoutOption::SideScreen;
    } else if (ui->action_Screen_Layout_Separate_Windows->isChecked()) {
        new_layout = Settings::LayoutOption::SeparateWindows;
    } else if (ui->action_Screen_Layout_Custom_Layout->isChecked()) {
        new_layout = Settings::LayoutOption::CustomLayout;
    } else if (ui->action_Screen_Layout_Overlay->isChecked()) {
        new_layout = Settings::LayoutOption::Overlay;
    }

    Settings::values.layout_option = new_layout;
    SyncMenuUISettings();
    system.ApplySettings();
    UpdateSecondaryWindowVisibility();
}

void GMainWindow::ChangeSmallScreenPosition() {
    Settings::SmallScreenPosition new_position = Settings::SmallScreenPosition::BottomRight;

    if (ui->action_Small_Screen_TopRight->isChecked()) {
        new_position = Settings::SmallScreenPosition::TopRight;
    } else if (ui->action_Small_Screen_MiddleRight->isChecked()) {
        new_position = Settings::SmallScreenPosition::MiddleRight;
    } else if (ui->action_Small_Screen_BottomRight->isChecked()) {
        new_position = Settings::SmallScreenPosition::BottomRight;
    } else if (ui->action_Small_Screen_TopLeft->isChecked()) {
        new_position = Settings::SmallScreenPosition::TopLeft;
    } else if (ui->action_Small_Screen_MiddleLeft->isChecked()) {
        new_position = Settings::SmallScreenPosition::MiddleLeft;
    } else if (ui->action_Small_Screen_BottomLeft->isChecked()) {
        new_position = Settings::SmallScreenPosition::BottomLeft;
    } else if (ui->action_Small_Screen_Above->isChecked()) {
        new_position = Settings::SmallScreenPosition::AboveLarge;
    } else if (ui->action_Small_Screen_Below->isChecked()) {
        new_position = Settings::SmallScreenPosition::BelowLarge;
    }

    Settings::values.small_screen_position = new_position;
    if (Settings::values.layout_option.GetValue() == Settings::LayoutOption::Overlay) {
        auto place = Layout::SmallScreenPlace();
        if (place.kind != Fusion::SmallScreen::Place::Kind::Usual) {
            place.kind = Fusion::SmallScreen::Place::Kind::Usual;
            KeepSmallScreenPlace(place, !Settings::values.small_screen_place.UsingGlobal());
        }
    }
    SyncMenuUISettings();
    system.ApplySettings();
    UpdateSecondaryWindowVisibility();
}

bool GMainWindow::IsTurboEnabled() {
    return turbo_mode_active || turbo_mode_held;
}

void GMainWindow::SetTurboEnabled(bool state) {
    turbo_mode_active = state && emulation_running;
    if (!state) {
        turbo_mode_held = false;
    }
    GMainWindow::ReloadTurbo();
}

void GMainWindow::SetTurboHeld(bool held) {
    // When the key is let go, it goes on if it was switched on before or in the meantime
    turbo_mode_held = held && emulation_running;
    GMainWindow::ReloadTurbo();
}

void GMainWindow::ShowLowerScreen(bool is_held, bool is_open) {
    lower_screen_held = is_held && emulation_running;
    lower_screen_open = is_open && emulation_running;
    const bool shows = lower_screen_held || lower_screen_open;
    render_window->ShowLowerScreenLarge(shows);
    ui->action_Show_Lower_Screen->setChecked(shows);
}

void GMainWindow::ReloadTurbo() {
    if (IsTurboEnabled()) {
        Settings::temporary_frame_limit = Settings::values.turbo_limit.GetValue();
        Settings::is_temporary_frame_limit = true;
    } else {
        Settings::is_temporary_frame_limit = false;
    }
    Settings::is_fast_forward = IsTurboEnabled();

    ui->action_Fast_Forward->setChecked(IsTurboEnabled());
    UpdateStatusBar();
}

// TODO: This should probably take in something more descriptive than a bool. -OS
void GMainWindow::AdjustSpeedLimit(bool increase) {
    const int SPEED_LIMIT_STEP = 5;
    auto active_limit =
        IsTurboEnabled() ? &Settings::values.turbo_limit : &Settings::values.frame_limit;
    const auto active_limit_value = active_limit->GetValue();

    if (increase) {
        if (active_limit_value < 995) {
            active_limit->SetValue(active_limit_value + SPEED_LIMIT_STEP);
        }
    } else {
        if (active_limit_value > SPEED_LIMIT_STEP) {
            active_limit->SetValue(active_limit_value - SPEED_LIMIT_STEP);
        }
    }

    if (IsTurboEnabled()) {
        ReloadTurbo();
    }

    UpdateStatusBar();
}

void GMainWindow::ToggleScreenLayout() {
    const Settings::LayoutOption new_layout = []() {
        const Settings::LayoutOption current_layout = Settings::values.layout_option.GetValue();
        std::vector<Settings::LayoutOption> layouts_to_cycle =
            Settings::values.layouts_to_cycle.GetValue();
        const auto current_pos =
            distance(layouts_to_cycle.begin(),
                     std::find(layouts_to_cycle.begin(), layouts_to_cycle.end(), current_layout));
        // if the layouts_to_cycle setting has somehow been
        // cleared out, add just default back in
        if (layouts_to_cycle.size() == 0) {
            layouts_to_cycle.push_back(Settings::LayoutOption::Default);
        }
        if (current_pos >= layouts_to_cycle.size() - 1) {
            // either this layout wasn't found or it was last so move to the beginning
            return layouts_to_cycle[0];
        } else {
            return layouts_to_cycle[current_pos + 1];
        }
    }();

    Settings::values.layout_option = new_layout;
    SyncMenuUISettings();
    system.ApplySettings();
    UpdateSecondaryWindowVisibility();
}

void GMainWindow::OnSwapScreens() {
    Settings::values.swap_screen = ui->action_Screen_Layout_Swap_Screens->isChecked();
    system.ApplySettings();
}

void GMainWindow::OnRotateScreens() {
    Settings::values.upright_screen = ui->action_Screen_Layout_Upright_Screens->isChecked();
    system.ApplySettings();
}

void GMainWindow::TriggerSwapScreens() {
    ui->action_Screen_Layout_Swap_Screens->trigger();
}

void GMainWindow::TriggerRotateScreens() {
    ui->action_Screen_Layout_Upright_Screens->trigger();
}

void GMainWindow::OnSaveState() {
    QAction* action = qobject_cast<QAction*>(sender());
    ASSERT(action);

    QueueSaveStateRequest({Core::System::Signal::Save, action->data().toUInt()});
}

void GMainWindow::OnLoadState() {
    QAction* action = qobject_cast<QAction*>(sender());
    ASSERT(action);

    QueueSaveStateRequest({Core::System::Signal::Load, action->data().toUInt()});
}

void GMainWindow::QueueSaveStateRequest(const SaveStateRequest& request) {
    if (!emulation_running) {
        return;
    }

    if (request.signal == Core::System::Signal::Load && UISettings::values.save_state_warning) {
        Popups::Warning(this, tr("Savestates"),
                        tr("Warning: Savestates are NOT a replacement for in-application saves, "
                           "and are not meant to be reliable.\n\nUse at your own risk!"));
        UISettings::values.save_state_warning = false;
        config->Save();
    }

    // Pressing the same key again and again while waiting asks for it only once more
    if (save_state_requests.empty() || save_state_requests.back() != request) {
        save_state_requests.push_back(request);
    }
    RunSaveStateRequests();
}

void GMainWindow::RunSaveStateRequests() {
    while (emulation_running && !save_state_requests.empty()) {
        // The system is powered off while it loads a state, and takes one request at a time.
        // What is asked for in the meantime waits here, so that nothing is lost or overtaken.
        if (!system.IsPoweredOn() || system.IsSignalPending()) {
            save_state_request_timer.start(50);
            return;
        }
        const SaveStateRequest request = save_state_requests.front();
        save_state_requests.pop_front();
        const bool saving = request.signal == Core::System::Signal::Save;

        UpdateSaveStates();
        const u32 slot = request.slot.value_or(saving ? oldest_slot : newest_slot);
        if (!saving && !actions_load_state[slot]->isEnabled()) {
            continue; // Nothing was saved there
        }
        if (!system.SendSignal(request.signal, slot)) {
            save_state_requests.push_front(request);
            save_state_request_timer.start(50);
            return;
        }
        system.frame_limiter.AdvanceFrame();
        if (!saving) {
            slow_game.Restart();
            continue;
        }

        const u64 asked = static_cast<u64>(QDateTime::currentSecsSinceEpoch());
        pending_save_times[slot] = asked;
        if (slot != 0) {
            last_saved_slot = slot;
        }
        UpdateSaveStates();
        QTimer::singleShot(2000, this, &GMainWindow::UpdateSaveStates);
        QTimer::singleShot(8000, this, [this, slot, asked] {
            if (pending_save_times[slot] == asked) {
                pending_save_times[slot] = 0; // The save failed, or is on disk by now
            }
            UpdateSaveStates();
        });
    }
}

void GMainWindow::OnConfigure() {
    OpenSettings();
}

void GMainWindow::OpenSettings(std::optional<SettingsPage> page, const char* name) {
    game_list->SetDirectoryWatcherEnabled(false);
    Settings::SetConfiguringGlobal(true);
    const std::vector<QString> devices = GetPhysicalDevices();
    ConfigureDialog configureDialog(this, hotkey_registry, system, gl_renderer, devices,
                                    EnhancedScale(), !multiplayer_state->IsHostingPublicRoom());
    if (page) {
        configureDialog.ShowPage(*page, name);
    }
    if (only_game) {
        // It gets a new program with the next export, and there are no other games
        for (const char* const hidden : {"updates_group", "toggle_recompile_new_games"}) {
            if (auto* const part = configureDialog.findChild<QWidget*>(QLatin1String(hidden))) {
                part->hide();
            }
        }
    }
    connect(&configureDialog, &ConfigureDialog::LanguageChanged, this,
            &GMainWindow::OnLanguageChanged);
    auto old_theme = UISettings::values.theme;
    const int old_input_profile_index = Settings::values.current_input_profile_index;
    const auto old_input_profiles = Settings::values.input_profiles;
    const auto old_touch_from_button_maps = Settings::values.touch_from_button_maps;
#ifdef ENABLE_DISCORD_RPC
    const bool old_discord_presence = UISettings::values.enable_discord_presence.GetValue();
#endif
#ifdef __unix__
    const bool old_gamemode = Settings::values.enable_gamemode.GetValue();
#endif
    settings_are_open = true;
    auto result = Popups::Exec(configureDialog, Popups::Shape::Page);
    game_list->SetDirectoryWatcherEnabled(true);
    if (result == QDialog::Accepted) {
        configureDialog.ApplyConfiguration();
        OnSettingsClosed();
        InitializeHotkeys();
        if (UISettings::values.theme != old_theme) {
            UpdateUITheme();
        }
#ifdef ENABLE_DISCORD_RPC
        if (UISettings::values.enable_discord_presence.GetValue() != old_discord_presence) {
            SetDiscordEnabled(UISettings::values.enable_discord_presence.GetValue());
            discord_rpc->Update(system.IsPoweredOn());
        }
#endif
#ifdef __unix__
        if (Settings::values.enable_gamemode.GetValue() != old_gamemode) {
            SetGamemodeEnabled(Settings::values.enable_gamemode.GetValue());
        }
#endif
        if (!multiplayer_state->IsHostingPublicRoom())
            multiplayer_state->UpdateCredentials();
        emit UpdateThemedIcons();
        SyncMenuUISettings();
        game_list->RefreshGameDirectory();
        config->Save();
        if (UISettings::values.hide_mouse && emulation_running) {
            setMouseTracking(true);
            mouse_hide_timer.start();
        } else {
            setMouseTracking(false);
        }
        ReloadTurbo();
        UpdateSecondaryWindowVisibility();
        UpdateBootHomeMenuState();
        UpdateStatusButtons();
    } else {
        Settings::values.input_profiles = old_input_profiles;
        Settings::values.touch_from_button_maps = old_touch_from_button_maps;
        Settings::LoadProfile(old_input_profile_index);
        OnSettingsClosed();
    }
}

void GMainWindow::OnLoadAmiibo() {
    if (!emu_thread || !emu_thread->IsRunning()) [[unlikely]] {
        return;
    }

    Service::SM::ServiceManager& sm = system.ServiceManager();
    auto nfc = sm.GetService<Service::NFC::Module::Interface>("nfc:u");
    if (nfc == nullptr) {
        return;
    }

    std::scoped_lock lock{system.Kernel().GetHLELock()};
    if (nfc->IsTagActive()) {
        Popups::Warning(this, tr("Error opening amiibo data file"), tr("A tag is already in use."));
        return;
    }

    if (!nfc->IsSearchingForAmiibos()) {
        Popups::Warning(this, tr("Error opening amiibo data file"),
                        tr("Application is not looking for amiibos."));
        return;
    }

    const QString extensions{QStringLiteral("*.bin")};
    const QString file_filter = tr("Amiibo File") + QStringLiteral(" (%1);;").arg(extensions) +
                                tr("All Files") + QStringLiteral(" (*.*)");
    const QString filename = QFileDialog::getOpenFileName(this, tr("Load Amiibo"), {}, file_filter);

    if (filename.isEmpty()) {
        return;
    }

    LoadAmiibo(filename);
}

void GMainWindow::LoadAmiibo(const QString& filename) {
    Service::SM::ServiceManager& sm = system.ServiceManager();
    auto nfc = sm.GetService<Service::NFC::Module::Interface>("nfc:u");
    if (!nfc) [[unlikely]] {
        return;
    }

    std::scoped_lock lock{system.Kernel().GetHLELock()};
    if (!nfc->LoadAmiibo(filename.toStdString())) {
        Popups::Warning(this, tr("Error opening amiibo data file"),
                        tr("Unable to open amiibo file \"%1\" for reading.").arg(filename));
        return;
    }

    ui->action_Remove_Amiibo->setEnabled(true);
}

void GMainWindow::OnRemoveAmiibo() {
    Service::SM::ServiceManager& sm = system.ServiceManager();
    auto nfc = sm.GetService<Service::NFC::Module::Interface>("nfc:u");
    if (!nfc) [[unlikely]] {
        return;
    }

    std::scoped_lock lock{system.Kernel().GetHLELock()};
    nfc->RemoveAmiibo();
    ui->action_Remove_Amiibo->setEnabled(false);
}

void GMainWindow::OnOpenCitraFolder() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(
        QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::UserDir))));
}

void GMainWindow::OnOpenNANDFolder() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(
        QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir))));
}

void GMainWindow::OnOpenSDMCFolder() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(
        QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir))));
}

void GMainWindow::OnToggleFilterBar() {
    if (game_list->HasHomeScreen()) {
        // Its search field is always there
        ui->action_Show_Filter_Bar->setChecked(!ui->action_Show_Filter_Bar->isChecked());
        game_list->FocusHomeSearch();
        return;
    }
    game_list->SetFilterVisible(ui->action_Show_Filter_Bar->isChecked());
    if (ui->action_Show_Filter_Bar->isChecked()) {
        game_list->SetFilterFocus();
    } else {
        game_list->ClearFilter();
    }
}

void GMainWindow::OnCreateGraphicsSurfaceViewer() {
    auto graphicsSurfaceViewerWidget =
        new GraphicsSurfaceWidget(system, Pica::g_debug_context, this);
    addDockWidget(Qt::RightDockWidgetArea, graphicsSurfaceViewerWidget);
    // TODO: Maybe graphicsSurfaceViewerWidget->setFloating(true);
    graphicsSurfaceViewerWidget->show();
}

void GMainWindow::OnRecordMovie() {
    MovieRecordDialog dialog(this, system);
    if (Popups::Exec(dialog) != QDialog::Accepted) {
        return;
    }

    movie_record_on_start = true;
    movie_record_path = dialog.GetPath();
    movie_record_author = dialog.GetAuthor();

    if (emulation_running) { // Restart game
        BootGame(QString(game_path));
    }
    ui->action_Close_Movie->setEnabled(true);
    ui->action_Save_Movie->setEnabled(true);
}

void GMainWindow::OnPlayMovie() {
    MoviePlayDialog dialog(this, game_list, system);
    if (Popups::Exec(dialog) != QDialog::Accepted) {
        return;
    }

    movie_playback_on_start = true;
    movie_playback_path = dialog.GetMoviePath();
    BootGame(dialog.GetGamePath());

    ui->action_Close_Movie->setEnabled(true);
    ui->action_Save_Movie->setEnabled(false);
}

void GMainWindow::OnCloseMovie() {
    if (movie_record_on_start) {
        Popups::Information(this, tr("Record Movie"), tr("Movie recording cancelled."));
        movie_record_on_start = false;
        movie_record_path.clear();
        movie_record_author.clear();
    } else {
        const bool was_running = emu_thread && emu_thread->IsRunning();
        if (was_running) {
            OnPauseGame();
        }

        CloseRunningMovie();

        if (was_running) {
            OnResumeGame(false);
        }
    }

    ui->action_Close_Movie->setEnabled(false);
    ui->action_Save_Movie->setEnabled(false);
}

void GMainWindow::CloseRunningMovie() {
    const bool was_recording = movie.GetPlayMode() == Core::Movie::PlayMode::Recording;
    movie.Shutdown();
    Settings::SetRepeatable(false);
    if (was_recording) {
        Popups::Information(this, tr("Movie Saved"), tr("The movie is successfully saved."));
    }
}

void GMainWindow::OnSaveMovie() {
    const bool was_running = emu_thread && emu_thread->IsRunning();
    if (was_running) {
        OnPauseGame();
    }

    if (movie.GetPlayMode() == Core::Movie::PlayMode::Recording) {
        movie.SaveMovie();
        Popups::Information(this, tr("Movie Saved"), tr("The movie is successfully saved."));
    } else {
        LOG_ERROR(Frontend, "Tried to save movie while movie is not being recorded");
    }

    if (was_running) {
        OnResumeGame(false);
    }
}

void GMainWindow::OnCaptureScreenshot() {
    if (!emu_thread) [[unlikely]] {
        return;
    }

    if (Settings::GetWorkingGraphicsAPI() == Settings::GraphicsAPI::Software) {
        Popups::Information(
            this, tr("No screenshot"),
            tr("Screenshots are not yet supported when using the Software renderer. "
               "Choose Vulkan or OpenGL in the graphics settings to take them."));
        return;
    }

    const bool was_running = emu_thread->IsRunning();

    if (was_running || (Popups::Question(this, tr("Application will unpause"),
                                         tr("The application will be unpaused, and the next "
                                            "frame will be captured. Is this okay?"),
                                         QMessageBox::Yes | QMessageBox::No,
                                         QMessageBox::No) == QMessageBox::Yes)) {
        if (was_running) {
            OnPauseGame();
        }
        std::string path = UISettings::values.screenshot_path.GetValue();
        if (path.empty()) {
            // The settings fill it in, but they may never have been opened.
            path = FileUtil::GetUserPath(FileUtil::UserPath::UserDir) + "screenshots/";
        }
        if (!path.ends_with('/')) {
            path.push_back('/'); // Otherwise only the folder above it would be made again.
        }
        if (!FileUtil::IsDirectory(path)) {
            if (!FileUtil::CreateFullPath(path)) {
                Popups::Information(this, tr("Invalid Screenshot Directory"),
                                    tr("Cannot create specified screenshot directory. Screenshot "
                                       "path is set back to its default value."));
                path = FileUtil::GetUserPath(FileUtil::UserPath::UserDir);
                path.append("screenshots/");
                FileUtil::CreateFullPath(path);
                UISettings::values.screenshot_path = path;
            };
        }

        static QRegularExpression expr(QStringLiteral("[\\x00-\\x1F\\\\/:*?\"<>|]"));
        const std::string filename = QString{game_title}.remove(expr).toStdString();
        const std::string timestamp = QDateTime::currentDateTime()
                                          .toString(QStringLiteral("dd.MM.yy_hh.mm.ss.z"))
                                          .toStdString();
        path.append(fmt::format("{}_{}.png", filename, timestamp));
        auto* const screenshot_window =
            secondary_window->HasFocus() ? secondary_window : render_window;
        if (!screenshot_window->CaptureScreenshot(
                UISettings::values.screenshot_resolution_factor.GetValue(),
                QString::fromStdString(path))) {
            // A save state is being loaded. The picture shows what comes after it.
            QTimer::singleShot(50, this, &GMainWindow::OnCaptureScreenshot);
        }
        OnResumeGame(false);
    }
}

#ifdef ENABLE_FFMPEG
void GMainWindow::OnDumpVideo() {
    if (ui->action_Dump_Video->isChecked()) {
        OnStartVideoDumping();
    } else {
        OnStopVideoDumping();
    }
}
#endif

void GMainWindow::OnCompressFile() {
    // NOTE: Encrypted files SHOULD NEVER be compressed, otherwise the resulting
    // compressed file will have very poor compression ratios, due to the high
    // entropy caused by encryption. This may cause confusion to the user as they
    // will see the files do not compress well and blame the emulator.
    //
    // This is enforced using the loaders as they already return an error on encryption.

    QStringList filepaths = QFileDialog::getOpenFileNames(
        this, tr("Load 3DS ROM Files"), UISettings::values.roms_path,
        tr("3DS ROM Files") + QStringLiteral(" (*.cci *.cia *.cxi *.3dsx *.3ds);;") +
            tr("All Files") + QStringLiteral(" (*.*)"));

    QString out_path;

    if (filepaths.isEmpty()) {
        return;
    }

    bool single_file = filepaths.size() == 1;
    if (single_file) {
        // If it's a single file, ask the user for the output file.
        auto compress_info = Loader::GetLoaderFileInfo(filepaths[0].toStdString());
        if (!compress_info.is_valid || !compress_info.is_compress_supported) {
            LOG_ERROR(Frontend,
                      "Error compressing file {}, the selected file is not a compatible 3DS ROM "
                      "format or is encrypted or bundled.",
                      filepaths[0].toStdString());
            emit CompressFinished(true, false);
            return;
        }
        if (compress_info.is_compressed) {
            LOG_ERROR(Frontend,
                      "Error compressing file {}, the selected file is already compressed.",
                      filepaths[0].toStdString());
            emit CompressFinished(true, false);
            return;
        }

        QFileInfo fileinfo(filepaths[0]);
        QString final_path = fileinfo.path() + QStringLiteral(DIR_SEP) +
                             fileinfo.completeBaseName() + QStringLiteral(".") +
                             QString::fromStdString(compress_info.recommended_compressed_extension);

        QString out_filter =
            tr("3DS Compressed ROM File") + QStringLiteral(" (*.%1)").arg(QString::fromStdString(
                                                compress_info.recommended_compressed_extension));
        out_path = QFileDialog::getSaveFileName(this, tr("Save 3DS Compressed ROM File"),
                                                final_path, out_filter);
        if (out_path.isEmpty()) {
            return;
        }
    } else {
        // Otherwise, ask the user the directory to output the files.
        out_path = QFileDialog::getExistingDirectory(
            this, tr("Select Output 3DS Compressed ROM Folder"), UISettings::values.roms_path,
            QFileDialog::ShowDirsOnly);
        if (out_path.isEmpty()) {
            return;
        }
    }

    (void)QtConcurrent::run([this, filepaths, out_path] {
        bool single_file = filepaths.size() == 1;
        QString out_filepath;
        bool total_success = true;

        for (const QString& filepath : filepaths) {

            std::string in_path = filepath.toStdString();

            // Identify file type
            auto compress_info = Loader::GetLoaderFileInfo(filepath.toStdString());
            if (!compress_info.is_valid || !compress_info.is_compress_supported) {
                LOG_ERROR(
                    Frontend,
                    "Error decompressing file {}, the selected file is not a compatible 3DS ROM "
                    "format or is encrypted or bundled.",
                    in_path);
                total_success = false;
                continue;
            }
            if (compress_info.is_compressed) {
                LOG_ERROR(Frontend,
                          "Error compressing file {}, the selected file is already compressed.",
                          in_path);
                total_success = false;
                continue;
            }

            if (single_file) {
                out_filepath = out_path;
            } else {
                QFileInfo fileinfo(filepath);
                out_filepath =
                    out_path + QStringLiteral(DIR_SEP) + fileinfo.completeBaseName() +
                    QStringLiteral(".") +
                    QString::fromStdString(compress_info.recommended_compressed_extension);
            }

            std::string out_path = out_filepath.toStdString();

            emit UpdateProgress(0, 0);

            const auto progress = [&](std::size_t written, std::size_t total) {
                emit UpdateProgress(written, total);
            };
            bool success =
                FileUtil::CompressZ3DSFile(in_path, out_path, compress_info.underlying_magic,
                                           compress_info.default_compress_frame_size, progress,
                                           compress_info.default_metadata);
            if (!success) {
                total_success = false;
                FileUtil::Delete(out_path);
            }
        }

        emit CompressFinished(true, total_success);
    });
}

void GMainWindow::OnDecompressFile() {

    QStringList filepaths = QFileDialog::getOpenFileNames(
        this, tr("Load 3DS Compressed ROM Files"), UISettings::values.roms_path,
        tr("3DS Compressed ROM Files") + QStringLiteral(" (*.z3dsx *.zcci *.zcia *.zcxi)") +
            QStringLiteral(";;") + tr("All Files") + QStringLiteral(" (*.*)"));

    QString out_path;

    if (filepaths.isEmpty()) {
        return;
    }

    bool single_file = filepaths.size() == 1;
    if (single_file) {
        // If it's a single file, ask the user for the output file.
        auto compress_info = Loader::GetLoaderFileInfo(filepaths[0].toStdString());
        if (!compress_info.is_valid || !compress_info.is_compress_supported) {
            LOG_ERROR(Frontend,
                      "Error decompressing file {}, the selected file is not a compatible 3DS ROM "
                      "format.",
                      filepaths[0].toStdString());
            emit CompressFinished(false, false);
            return;
        }
        if (!compress_info.is_compressed) {
            LOG_ERROR(Frontend,
                      "Error decompressing file {}, the selected file is already decompressed",
                      filepaths[0].toStdString());
            emit CompressFinished(false, false);
            return;
        }

        QFileInfo fileinfo(filepaths[0]);
        QString final_path = fileinfo.path() + QStringLiteral(DIR_SEP) +
                             fileinfo.completeBaseName() + QStringLiteral(".") +
                             QString::fromStdString(compress_info.recommended_plain_extension);

        QString out_filter = tr("3DS ROM File") +
                             QStringLiteral(" (*.%1)").arg(
                                 QString::fromStdString(compress_info.recommended_plain_extension));
        out_path =
            QFileDialog::getSaveFileName(this, tr("Save 3DS ROM File"), final_path, out_filter);
        if (out_path.isEmpty()) {
            return;
        }
    } else {
        // Otherwise, ask the user the directory to output the files.
        out_path = QFileDialog::getExistingDirectory(this, tr("Select Output 3DS ROM Folder"),
                                                     UISettings::values.roms_path,
                                                     QFileDialog::ShowDirsOnly);
        if (out_path.isEmpty()) {
            return;
        }
    }

    (void)QtConcurrent::run([this, filepaths, out_path] {
        bool single_file = filepaths.size() == 1;
        QString out_filepath;
        bool total_success = true;

        for (const QString& filepath : filepaths) {

            std::string in_path = filepath.toStdString();

            // Identify file type
            auto compress_info = Loader::GetLoaderFileInfo(filepath.toStdString());
            if (!compress_info.is_valid || !compress_info.is_compress_supported) {
                LOG_ERROR(
                    Frontend,
                    "Error decompressing file {}, the selected file is not a compatible 3DS ROM "
                    "format.",
                    in_path);
                total_success = false;
                continue;
            }
            if (!compress_info.is_compressed) {
                LOG_ERROR(Frontend,
                          "Error decompressing file {}, the selected file is already decompressed.",
                          in_path);
                total_success = false;
                continue;
            }

            if (single_file) {
                out_filepath = out_path;
            } else {
                QFileInfo fileinfo(filepath);
                out_filepath = out_path + QStringLiteral(DIR_SEP) + fileinfo.completeBaseName() +
                               QStringLiteral(".") +
                               QString::fromStdString(compress_info.recommended_plain_extension);
            }

            std::string out_path = out_filepath.toStdString();

            emit UpdateProgress(0, 0);

            const auto progress = [&](std::size_t written, std::size_t total) {
                emit UpdateProgress(written, total);
            };

            // TODO(PabloMK7): What should we do with the metadata?
            bool success = FileUtil::DeCompressZ3DSFile(in_path, out_path, progress);
            if (!success) {
                total_success = false;
                FileUtil::Delete(out_path);
            }
        }

        emit CompressFinished(false, total_success);
    });
}

void GMainWindow::OnCreateBundle() {
    QString filepath = QFileDialog::getOpenFileName(
        this, tr("Load Main 3DS ROM File"), UISettings::values.roms_path,
        tr("3DS ROM Files") + QStringLiteral(" (*.cci *.cia *.cxi *.zcci *.zcia *.zcxi *.3ds);;") +
            tr("All Files") + QStringLiteral(" (*.*)"));

    if (filepath.isEmpty()) {
        return;
    }

    std::string in_path = filepath.toStdString();

    auto file_info = Loader::GetLoaderFileInfo(filepath.toStdString());
    if (!file_info.is_valid || !file_info.is_bundle_supported) {
        LOG_ERROR(Frontend,
                  "Error bundling file {}, the selected file is not a compatible 3DS ROM "
                  "format.",
                  in_path);
        emit BundleFinished(true, false);
        return;
    }
    if (file_info.is_bundled) {
        LOG_ERROR(Frontend, "Error bundling file {}, the selected file is already bundled.",
                  in_path);
        emit BundleFinished(true, false);
        return;
    }

    QFileInfo fileinfo(filepath);
    QString final_path = fileinfo.path() + QStringLiteral(DIR_SEP) + fileinfo.completeBaseName() +
                         QStringLiteral(".") +
                         QString::fromStdString(file_info.recommended_bundle_extension);

    QString out_filter = tr("3DS Bundle ROM File") +
                         QStringLiteral(" (*.%1)").arg(
                             QString::fromStdString(file_info.recommended_bundle_extension));

    QString out_path = QFileDialog::getSaveFileName(this, tr("Select Output 3DS Bundled ROM File"),
                                                    final_path, out_filter);
    if (out_path.isEmpty()) {
        return;
    }

    QStringList depends =
        QFileDialog::getOpenFileNames(this, tr("Load CIA File Dependencies"), QString(),
                                      tr("3DS CIA Files") + QStringLiteral(" (*.cia *.zcia);;") +
                                          tr("All Files") + QStringLiteral(" (*.*)"));

    if (depends.isEmpty()) {
        return;
    }

    std::vector<std::string> depends_vector;

    for (const QString& dep : depends) {

        std::string dep_path = dep.toStdString();

        // Identify file type
        auto dep_file_info = Loader::GetLoaderFileInfo(dep_path);
        if (!dep_file_info.is_valid || !dep_file_info.is_bundle_supported ||
            dep_file_info.is_bundled ||
            dep_file_info.underlying_magic != std::array<u8, 4>({'C', 'I', 'A', '\0'})) {
            LOG_ERROR(Frontend,
                      "Error processing dependency file {}, the selected file is not a compatible "
                      "CIA file.",
                      dep_path);
            emit BundleFinished(true, false);
            return;
        }

        depends_vector.push_back(dep_path);
    }

    emit UpdateProgress(0, 0);

    (void)QtConcurrent::run([this, out_path, in_path, depends_vector] {
        const auto progress = [&](std::size_t written, std::size_t total) {
            emit UpdateProgress(written, total);
        };

        [[maybe_unused]] auto result =
            Loader::CreateBundleFile(out_path.toStdString(), in_path, depends_vector, progress);
        emit BundleFinished(true, result == Loader::ResultStatus::Success);
    });
}

void GMainWindow::OnExtractBundle() {
    QString filepath = QFileDialog::getOpenFileName(
        this, tr("Select 3DS Bundle File"), UISettings::values.roms_path,
        tr("3DS Bundle Files") + QStringLiteral(" (*.bcci *.bcia *.bcxi);;") + tr("All Files") +
            QStringLiteral(" (*.*)"));

    if (filepath.isEmpty()) {
        return;
    }

    auto file_info = Loader::GetLoaderFileInfo(filepath.toStdString());
    if (!file_info.is_valid || !file_info.is_bundle_supported) {
        LOG_ERROR(Frontend,
                  "Error extracting file {}, the selected file is not a compatible 3DS ROM "
                  "format.",
                  filepath.toStdString());
        emit BundleFinished(false, false);
        return;
    }
    if (!file_info.is_bundled) {
        LOG_ERROR(Frontend, "Error extracting file {}, the selected file is not bundled.",
                  filepath.toStdString());
        emit BundleFinished(false, false);
        return;
    }

    QString outputFolder = QFileDialog::getExistingDirectory(this, tr("Select output folder"));
    if (outputFolder.isEmpty()) {
        return;
    }

    emit UpdateProgress(0, 0);

    (void)QtConcurrent::run([this, outputFolder, filepath] {
        const auto progress = [&](std::size_t written, std::size_t total) {
            emit UpdateProgress(written, total);
        };

        emit BundleFinished(false,
                            FileUtil::TarArchive::ExtractTarFile(outputFolder.toStdString(),
                                                                 filepath.toStdString(), progress));
    });
}

#ifdef ENABLE_FFMPEG
void GMainWindow::OnStartVideoDumping() {
    if (Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::Vulkan) {
        Popups::Critical(
            this, QStringLiteral("Fusion3DS"),
            tr("Video dumping is not yet supported when using the Vulkan renderer.")
#ifdef __APPLE__
                + QStringLiteral("\n") +
                tr("Because of this, using video dumping on macOS is not currently possible.")
#endif
        );
        ui->action_Dump_Video->setChecked(false);
        return;
    }

    if (Settings::values.graphics_api.GetValue() == Settings::GraphicsAPI::Software) {
        Popups::Critical(
            this, QStringLiteral("Fusion3DS"),
            tr("Video dumping is not yet supported when using the Software renderer."));
        ui->action_Dump_Video->setChecked(false);
        return;
    }

    DumpingDialog dialog(this, system);
    if (Popups::Exec(dialog) != QDialog::DialogCode::Accepted) {
        ui->action_Dump_Video->setChecked(false);
        return;
    }
    const auto path = dialog.GetFilePath();
    if (emulation_running) {
        StartVideoDumping(path);
    } else {
        video_dumping_on_start = true;
        video_dumping_path = path;
    }
}

void GMainWindow::StartVideoDumping(const QString& path) {
    auto& renderer = system.GPU().Renderer();
    const auto layout{Layout::FrameLayoutFromResolutionScale(renderer.GetResolutionScaleFactor())};

    auto dumper = std::make_shared<VideoDumper::FFmpegBackend>(renderer);
    if (dumper->StartDumping(path.toStdString(), layout)) {
        system.RegisterVideoDumper(dumper);
    } else {
        Popups::Critical(
            this, QStringLiteral("Fusion3DS"),
            tr("Could not start video dumping.<br>Please ensure that the video encoder is "
               "configured correctly.<br>Refer to the log for details."));
        ui->action_Dump_Video->setChecked(false);
    }
}

void GMainWindow::OnStopVideoDumping() {
    ui->action_Dump_Video->setChecked(false);

    if (video_dumping_on_start) {
        video_dumping_on_start = false;
        video_dumping_path.clear();
    } else {
        auto dumper = system.GetVideoDumper();
        if (!dumper || !dumper->IsDumping()) {
            return;
        }

        game_paused_for_dumping = emu_thread->IsRunning();
        OnPauseGame();

        is_writing_video = true;
        auto future = QtConcurrent::run([dumper] { dumper->StopDumping(); });
        auto* future_watcher = new QFutureWatcher<void>(this);
        connect(future_watcher, &QFutureWatcher<void>::finished, this, [this] {
            is_writing_video = false;
            if (game_shutdown_delayed) {
                game_shutdown_delayed = false;
                const QString next = next_game_path; // ShutdownGame forgets it
                ShutdownGame();
                if (std::exchange(closes_after_video, false)) {
                    close();
                } else if (!next.isEmpty()) {
                    BootGame(next);
                }
            } else if (game_paused_for_dumping) {
                game_paused_for_dumping = false;
                OnResumeGame(false);
            }
        });
        future_watcher->setFuture(future);
    }
}
#endif

void GMainWindow::UpdateStatusBar() {
    if (!emu_thread) [[unlikely]] {
        status_bar_update_timer.stop();
        return;
    }

    // A game that starts anew by itself, or one that starts another, does so at normal speed
    if (IsTurboEnabled() && !Settings::is_fast_forward) {
        turbo_mode_active = turbo_mode_held = false;
        ui->action_Fast_Forward->setChecked(false);
    }

    WatchSpeed();

    // Update movie status
    const u64 current = movie.GetCurrentInputIndex();
    const u64 total = movie.GetTotalInputCount();
    const auto play_mode = movie.GetPlayMode();
    if (play_mode == Core::Movie::PlayMode::Recording) {
        message_label->setText(tr("Recording %1").arg(current));
        message_label_used_for_movie = true;
        ui->action_Save_Movie->setEnabled(true);
    } else if (play_mode == Core::Movie::PlayMode::Playing) {
        message_label->setText(tr("Playing %1 / %2").arg(current).arg(total));
        message_label_used_for_movie = true;
        ui->action_Save_Movie->setEnabled(false);
    } else if (play_mode == Core::Movie::PlayMode::MovieFinished) {
        message_label->setText(tr("Movie Finished"));
        message_label_used_for_movie = true;
        ui->action_Save_Movie->setEnabled(false);
    } else if (message_label_used_for_movie) { // Clear the label if movie was just closed
        message_label->setText(QString{});
        message_label_used_for_movie = false;
        ui->action_Save_Movie->setEnabled(false);
    }

    auto results = system.GetAndResetPerfStats();

    if (show_artic_label) {
        const bool do_mb = results.artic_transmitted >= (1000.0 * 1000.0);
        const double value = do_mb ? (results.artic_transmitted / (1000.0 * 1000.0))
                                   : (results.artic_transmitted / 1000.0);
        static const std::array<std::pair<Core::PerfStats::PerfArticEventBits, QString>, 5>
            perf_events = {
                std::make_pair(Core::PerfStats::PerfArticEventBits::ARTIC_SHARED_EXT_DATA,
                               tr("(Accessing SharedExtData)")),
                std::make_pair(Core::PerfStats::PerfArticEventBits::ARTIC_SYSTEM_SAVE_DATA,
                               tr("(Accessing SystemSaveData)")),
                std::make_pair(Core::PerfStats::PerfArticEventBits::ARTIC_BOSS_EXT_DATA,
                               tr("(Accessing BossExtData)")),
                std::make_pair(Core::PerfStats::PerfArticEventBits::ARTIC_EXT_DATA,
                               tr("(Accessing ExtData)")),
                std::make_pair(Core::PerfStats::PerfArticEventBits::ARTIC_SAVE_DATA,
                               tr("(Accessing SaveData)")),
            };

        const QString unit = do_mb ? QStringLiteral("MB/s") : QStringLiteral("KB/s");
        QString event{};
        for (auto p : perf_events) {
            if (results.artic_events.Get(p.first)) {
                event = QString::fromStdString(" ") + p.second;
                break;
            }
        }

        static const std::array label_color = {QStringLiteral(""), QStringLiteral("#eed202"),
                                               QStringLiteral("#ff3333")};

        int style_index;

        if (value > 200.0) {
            style_index = 2;
        } else if (value > 125.0) {
            style_index = 1;
        } else {
            style_index = 0;
        }

        QString style_sheet;
        if (!label_color[style_index].isEmpty()) {
            style_sheet = QStringLiteral("QLabel { color: %0; }").arg(label_color[style_index]);
        }

        artic_traffic_label->setText(
            tr("Artic Traffic: %1 %2%3").arg(value, 0, 'f', 0).arg(unit).arg(event));
        artic_traffic_label->setStyleSheet(style_sheet);
    }

    if (Settings::GetFrameLimit() == 0) {
        emu_speed_label->setText(tr("Speed: %1%").arg(results.emulation_speed * 100.0, 0, 'f', 0));
    } else {
        emu_speed_label->setText(tr("Speed: %1% / %2%")
                                     .arg(results.emulation_speed * 100.0, 0, 'f', 0)
                                     .arg(Settings::GetFrameLimit()));
    }
    game_fps_label->setText(tr("App: %1 FPS").arg(results.game_fps, 0, 'f', 0));
    if (UISettings::values.show_advanced_frametime_info) {
        emu_frametime_label->setText(
            tr("Frame: %1 ms (GPU: [CMD: %2 ms, SWP: %3 ms], IPC: %4 ms, SVC: %5 ms, Rem: %6 ms)")
                .arg(results.time_vblank_interval * 1000.0, 2, 'f', 2)
                .arg(results.time_gpu * 1000.0, 2, 'f', 2)
                .arg(results.time_swap * 1000.0, 2, 'f', 2)
                .arg(results.time_hle_ipc * 1000.0, 2, 'f', 2)
                .arg(results.time_hle_svc * 1000.0, 2, 'f', 2)
                .arg(results.time_remaining * 1000.0, 2, 'f', 2));
    } else {
        emu_frametime_label->setText(
            tr("Frame: %1 ms").arg(results.time_vblank_interval * 1000.0, 2, 'f', 2));
    }

    if (show_artic_label) {
        artic_traffic_label->setVisible(true);
    }
    // While a save state is loaded, there is no processor to ask
    if (const auto powered_on = system.KeepPoweredOn()) {
        cpu_label->setText(Fusion::Recomp::IsRunning(system) ? tr("CPU: Recompiled")
                           : Settings::values.use_cpu_jit    ? tr("CPU: JIT")
                                                             : tr("CPU: Interpreter"));
    }
    cpu_label->setVisible(true);
    emu_speed_label->setVisible(true);
    game_fps_label->setVisible(true);
    emu_frametime_label->setVisible(true);
}

void GMainWindow::TellOfDamagedPack() {
    const std::string path = Fusion::PackFiles::TakeDamaged();
    if (path.empty() || path == damaged_pack_told) {
        return;
    }
    damaged_pack_told = path;
    Popups::Warning(
        this, tr("Texture Pack"),
        tr("This file of the game's texture pack is damaged:<br/><br/>%1<br/><br/>The game goes "
           "on, but pictures of the pack may be missing or look wrong. Copy the pack into the "
           "folder again.")
            .arg(QDir::toNativeSeparators(QString::fromStdString(path)).toHtmlEscaped()));
}

void GMainWindow::UpdateBootHomeMenuState() {
    const auto current_region = Settings::values.region_value.GetValue();
    for (u32 region = 0; region < Core::NUM_SYSTEM_TITLE_REGIONS; region++) {
        const auto path = Core::GetHomeMenuNcchPath(region);
        ui->menu_Boot_Home_Menu->actions().at(region)->setEnabled(
            (current_region == Settings::REGION_VALUE_AUTO_SELECT ||
             current_region == static_cast<int>(region)) &&
            !path.empty() && FileUtil::Exists(path));
    }
}

void GMainWindow::HideMouseCursor() {
    if (!emu_thread || !UISettings::values.hide_mouse.GetValue()) {
        mouse_hide_timer.stop();
        ShowMouseCursor();
        return;
    }
    render_window->setCursor(QCursor(Qt::BlankCursor));
    secondary_window->setCursor(QCursor(Qt::BlankCursor));
    if (UISettings::values.single_window_mode.GetValue()) {
        setCursor(QCursor(Qt::BlankCursor));
    }
}

void GMainWindow::ShowMouseCursor() {
    unsetCursor();
    render_window->unsetCursor();
    secondary_window->unsetCursor();
    if (emu_thread && UISettings::values.hide_mouse) {
        mouse_hide_timer.start();
    }
}

void GMainWindow::OnMute() {
    Settings::values.audio_muted = !Settings::values.audio_muted;
    UpdateVolumeUI();
    if (!emulation_running) {
        // The status bar with the volume is hidden there
        game_list->ShowOnHomeScreen(Settings::values.audio_muted ? tr("Sound off")
                                                                 : tr("Sound on"));
    }
}

void GMainWindow::OnDecreaseVolume() {
    Settings::values.audio_muted = false;
    const auto current_volume =
        static_cast<s32>(Settings::values.volume.GetValue() * volume_slider->maximum());
    int step = 5;
    if (current_volume <= 30) {
        step = 2;
    }
    if (current_volume <= 6) {
        step = 1;
    }
    const auto value =
        static_cast<float>(std::max(current_volume - step, 0)) / volume_slider->maximum();
    Settings::values.volume.SetValue(value);
    UpdateVolumeUI();
}

void GMainWindow::OnIncreaseVolume() {
    Settings::values.audio_muted = false;
    const auto current_volume =
        static_cast<s32>(Settings::values.volume.GetValue() * volume_slider->maximum());
    int step = 5;
    if (current_volume < 30) {
        step = 2;
    }
    if (current_volume < 6) {
        step = 1;
    }
    const auto value = static_cast<float>(current_volume + step) / volume_slider->maximum();
    Settings::values.volume.SetValue(value);
    UpdateVolumeUI();
}

void GMainWindow::UpdateVolumeUI() {
    const auto volume_value =
        static_cast<int>(Settings::values.volume.GetValue() * volume_slider->maximum());
    {
        // A game can have its own volume. Only the player's hand on the slider takes back the mute.
        const QSignalBlocker blocker(volume_slider);
        volume_slider->setValue(volume_value);
    }
    if (Settings::values.audio_muted) {
        volume_button->setChecked(false);
        volume_button->setText(tr("VOLUME: MUTE"));
    } else {
        volume_button->setChecked(true);
        volume_button->setText(tr("VOLUME: %1%", "Volume percentage (e.g. 50%)").arg(volume_value));
    }
    game_list->UpdateHomeAudio();
}

void GMainWindow::UpdateAPIIndicator(bool update) {
    static std::array graphics_apis = {QStringLiteral("SOFTWARE"), QStringLiteral("OPENGL"),
                                       QStringLiteral("VULKAN")};

    static std::array graphics_api_colors = {QStringLiteral("#3ae400"), QStringLiteral("#00ccdd"),
                                             QStringLiteral("#91242a")};

    u32 api_index = static_cast<u32>(Settings::values.graphics_api.GetValue());
    if (update) {
        api_index = (api_index + 1) % graphics_apis.size();
        // Skip past any disabled renderers.
#ifndef ENABLE_SOFTWARE_RENDERER
        if (api_index == static_cast<u32>(Settings::GraphicsAPI::Software)) {
            api_index = (api_index + 1) % graphics_apis.size();
        }
#endif
#ifndef ENABLE_OPENGL
        if (api_index == static_cast<u32>(Settings::GraphicsAPI::OpenGL)) {
            api_index = (api_index + 1) % graphics_apis.size();
        }
#endif
#ifndef ENABLE_VULKAN
        if (api_index == static_cast<u32>(Settings::GraphicsAPI::Vulkan)) {
            api_index = (api_index + 1) % graphics_apis.size();
        }
#else
        if (GetPhysicalDevices().empty()) {
            if (api_index == static_cast<u32>(Settings::GraphicsAPI::Vulkan)) {
                api_index = (api_index + 1) % graphics_apis.size();
            }
        }
#endif
        Settings::values.graphics_api = static_cast<Settings::GraphicsAPI>(api_index);
    }

    const QString style_sheet = QStringLiteral("QPushButton { font-weight: bold; color: %0; }")
                                    .arg(graphics_api_colors[api_index]);

    graphics_api_button->setText(graphics_apis[api_index]);
    graphics_api_button->setStyleSheet(style_sheet);
}

void GMainWindow::UpdateStatusButtons() {
    UpdateAPIIndicator();
    UpdateVolumeUI();
}

void GMainWindow::OnMouseActivity() {
    ShowMouseCursor();
}

void GMainWindow::mouseMoveEvent([[maybe_unused]] QMouseEvent* event) {
    OnMouseActivity();
}

void GMainWindow::mousePressEvent([[maybe_unused]] QMouseEvent* event) {
    OnMouseActivity();
}

void GMainWindow::mouseReleaseEvent([[maybe_unused]] QMouseEvent* event) {
    OnMouseActivity();
}

void GMainWindow::showEvent([[maybe_unused]] QShowEvent* event) {
    game_list->LoadCompatibilityList();
    game_list->PopulateAsync(UISettings::values.game_dirs);
}

bool GMainWindow::ShowExceptionDialog(Core::System::ResultStatus result,
                                      const std::string& details) {
    QDialog dialog(this);
    dialog.setWindowTitle(result == Core::System::ResultStatus::ErrorCoreExceptionRaised
                              ? tr("An exception occurred")
                              : tr("An invalid memory access occurred"));

    dialog.setMinimumSize(600, 500);

    auto* layout = new QVBoxLayout(&dialog);

    auto* label = new QLabel(
        result == Core::System::ResultStatus::ErrorCoreExceptionRaised
            ? tr("An exception occurred while executing the emulated application.")
            : tr("An invalid memory access occurred while executing the emulated application."));

    layout->addWidget(label);

    auto* textEdit = new QPlainTextEdit();
    textEdit->setPlainText(QString::fromStdString(details));
    textEdit->setReadOnly(true);
    QFont monoFont(QStringLiteral("Monospace"));
    monoFont.setStyleHint(QFont::TypeWriter);
    monoFont.setPointSize(10);
    textEdit->setFont(monoFont);
    textEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
    layout->addWidget(textEdit);

    auto* buttonLayout = new QHBoxLayout();

    auto* ignoreButton = new QPushButton(tr("Ignore for this Session"));

    QObject::connect(ignoreButton, &QPushButton::clicked,
                     []() { Core::SetIgnoreExceptionsForSession(true); });

    buttonLayout->addWidget(ignoreButton);
    buttonLayout->addStretch();

    auto* continueButton = new QPushButton(tr("Continue"));
    QObject::connect(continueButton, &QPushButton::clicked, &dialog, &QDialog::reject);
    buttonLayout->addWidget(continueButton);

    auto* stopButton = new QPushButton(tr("Stop Emulation"));
    QObject::connect(stopButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    buttonLayout->addWidget(stopButton);

    layout->addLayout(buttonLayout);

    return Popups::Exec(dialog) == QDialog::Accepted;
}

void GMainWindow::OnCoreError(Core::System::ResultStatus result, std::string details) {
    QString status_message;

    // Handle exception dialogs separately
    if (result == Core::System::ResultStatus::ErrorCoreExceptionRaised) {
        if (ShowExceptionDialog(result, details)) {
            if (emu_thread) {
                ShutdownGame();
                return;
            }
        }

        if (emu_thread) {
            emu_thread->SetRunning(true);
            message_label->setText(status_message);
            message_label_used_for_movie = false;
        }
        return;
    }

    QString title, message;
    QMessageBox::Icon error_severity_icon;
    bool can_continue = true;
    if (result == Core::System::ResultStatus::ErrorSystemFiles) {
        const QString common_message =
            tr("%1 is missing.<br/>If you continue, the game may stop or show faults, so save "
               "often."
               "<br/><br/><a href='%2'>More about system files</a>")
                .replace(QStringLiteral("%2"), QStringLiteral(FUSION3DS_LINK_SYSTEM_FILES));

        if (!details.empty()) {
            message = common_message.arg(QString::fromStdString(details));
        } else {
            message = common_message.arg(tr("A system archive"));
        }

        title = tr("System Archive Not Found");
        status_message = tr("System Archive Missing");
        error_severity_icon = QMessageBox::Icon::Critical;
    } else if (result == Core::System::ResultStatus::ErrorSavestate) {
        title = tr("Save/load Error");
        message = tr("The savestate could not be created or restored.<br/><br/>%1")
                      .arg(QString::fromStdString(details).toHtmlEscaped());
        error_severity_icon = QMessageBox::Icon::Warning;
    } else if (result == Core::System::ResultStatus::ErrorArticDisconnected) {
        title = tr("Artic Server");
        message =
            tr(fmt::format("A communication error has occurred. The game will quit.\n{}", details)
                   .c_str());
        error_severity_icon = QMessageBox::Icon::Critical;
        can_continue = false;
    } else if (result == Core::System::ResultStatus::ErrorShaderCacheCrash) {
        title = tr("Shader Cache Crash");
        message = tr(
            "Fusion3DS closed unexpectedly the last time it built the Vulkan shader cache of the "
            "current title. The graphics driver may have crashed on one of the cached shaders, "
            "and continuing may crash it again.<br/><br/>To reset the shader cache, "
            "right-click the application in the game list and select "
            "<b>Disk Shader Cache &gt; Delete Vulkan Shader Cache</b>.");
        status_message = tr("Shader cache crash");
        error_severity_icon = QMessageBox::Icon::Critical;
    } else if (result == Core::System::ResultStatus::ErrorSavestateBuildMismatch) {
        title = tr("Savestate version mismatch");
        message =
            tr("Could not load savestate because it was created on a different Fusion3DS "
               "version:<br/>"
               "<b>Fusion3DS %1</b>.<br/><br/>To recover your progress, "
               "downgrade to <b>Fusion3DS %1</b>, load this savestate and use the application's "
               "built-in save functionality.")
                .arg(QString::fromStdString(details));
        error_severity_icon = QMessageBox::Icon::Warning;
    } else {
        title = tr("Fatal Error");
        message = tr("A fatal error occurred. "
                     "Check the log for details."
                     "<br/>Continuing emulation may result in crashes and bugs.");
        status_message = tr("Fatal Error encountered");
        error_severity_icon = QMessageBox::Icon::Critical;
    }

    if (error_severity_icon == QMessageBox::Icon::Critical) {
        QStringList buttons{tr("Quit Application")};
        if (can_continue) {
            buttons << tr("Continue");
        }
        int answer = 0;
        if (result != Core::System::ResultStatus::ShutdownRequested)
            answer = Popups::Ask(this, Popups::Kind::Critical, title, message, buttons, 0,
                                 can_continue ? 1 : 0);

        if (!can_continue || result == Core::System::ResultStatus::ShutdownRequested ||
            answer == 0) {
            if (emu_thread) {
                ShutdownGame();
                return;
            }
        }
    } else {
        // This block should run when the error isn't too big of a deal
        // e.g. when a save state can't be saved or loaded
        Popups::Ask(this, Popups::Kind::Warning, title, message, {tr("OK")}, 0, 0);
    }

    // Only show the message if the game is still running.
    if (emu_thread) {
        emu_thread->SetRunning(true);
        message_label->setText(status_message);
        message_label_used_for_movie = false;
    }
}

void GMainWindow::OnMenuAboutCitra() {
    AboutDialog about{this};
    Popups::Exec(about);
}

bool GMainWindow::ConfirmClose() {
    if (!emu_thread || !UISettings::values.confirm_before_closing) {
        return true;
    }

    QMessageBox::StandardButton answer = Popups::Question(
        this, only_game ? QString::fromStdString(only_game->name) : QStringLiteral("Fusion3DS"),
        tr("Would you like to exit now?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    return answer != QMessageBox::No;
}

bool GMainWindow::IsConverting() const {
    return !ui->action_Install_CIA->isEnabled() || !progress_bar->isHidden() || dumps > 0;
}

bool GMainWindow::ConfirmExit() {
    if (!ConfirmClose() || (recompile_dialog && !recompile_dialog->ConfirmStop())) {
        return false;
    }
    // Installing, compressing, bundling and dumping cannot be stopped, and the end of the program
    // waits
    return !IsConverting() ||
           Popups::Question(this, QStringLiteral("Fusion3DS"),
                            tr("Files are still being installed or converted. If you exit now, "
                               "Fusion3DS goes on without a window until that is done. Exit now?"),
                            QMessageBox::Yes | QMessageBox::No,
                            QMessageBox::No) == QMessageBox::Yes;
}

void GMainWindow::closeEvent(QCloseEvent* event) {
    if (exit_state == ExitState::Asking || Popups::HoldsClose()) {
        event->ignore();
        return;
    }
    const bool asks = (emu_thread && UISettings::values.confirm_before_closing) ||
                      (recompile_dialog && recompile_dialog->IsWorking()) || IsConverting();
    if (asks && exit_state != ExitState::Confirmed) {
        // The questions come after this event. Inside of it, a second click on the X would close
        // the window without an answer, because Qt does not ask a window that is closing again.
        event->ignore();
        exit_state = ExitState::Asking;
        if (isMinimized()) { // Closed from the taskbar. The questions are inside of this window.
            setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
        }
        QTimer::singleShot(0, this, [this] {
            exit_state = ConfirmExit() ? ExitState::Confirmed : ExitState::None;
            if (exit_state == ExitState::Confirmed) {
                close();
                exit_state = ExitState::None;
            } else {
                QtConfig::SetResetOnExit(false);
#ifdef ENABLE_QT_UPDATE_CHECKER
                updated_place.reset();
#endif
            }
        });
        return;
    }

    UpdateUISettings();
    game_list->SaveInterfaceLayout();
    hotkey_registry.SaveHotkeys();

    // Shutdown session if the emu thread is active...
    if (emu_thread) {
        ShutdownGame();
        if (game_shutdown_delayed) {
            closes_after_video = true;
            event->ignore();
            return;
        }
    }

    // Save settings in case they were changed from outside the configuration menu.
    config->Save();

    render_window->close();
    secondary_window->close();
    multiplayer_state->Close();
    // The home screen uses controllers too, and lets go of them before they are closed
    game_list->SetHomeLoading(true);
    InputCommon::Shutdown();
    QWidget::closeEvent(event);
}

static bool IsSingleFileDropEvent(const QMimeData* mime) {
    return mime->hasUrls() && mime->urls().length() == 1;
}

static const std::array<std::string, 14> AcceptedExtensions = {
    "3ds", "3dsx", "app", "axf",  "bcci", "bcxi",  "bin",
    "cci", "cxi",  "elf", "zcci", "zcxi", "z3dsx", "fusionprofile"};

static bool IsCorrectFileExtension(const QMimeData* mime) {
    const QString& filename = mime->urls().at(0).toLocalFile();
    return std::find(AcceptedExtensions.begin(), AcceptedExtensions.end(),
                     QFileInfo(filename).suffix().toStdString()) != AcceptedExtensions.end();
}

static bool IsAcceptableDropEvent(QDropEvent* event) {
    return IsSingleFileDropEvent(event->mimeData()) && IsCorrectFileExtension(event->mimeData());
}

void GMainWindow::AcceptDropEvent(QDropEvent* event) {
    // A game must not start behind something that is open
    if (IsAcceptableDropEvent(event) && !Popups::IsOpen()) {
        event->setDropAction(Qt::DropAction::LinkAction);
        event->accept();
    }
}

bool GMainWindow::DropAction(QDropEvent* event) {
    if (!IsAcceptableDropEvent(event) || Popups::IsOpen()) {
        return false;
    }

    const QMimeData* mime_data = event->mimeData();
    const QString& filename = mime_data->urls().at(0).toLocalFile();

    if (emulation_running && QFileInfo(filename).suffix() == QStringLiteral("bin")) {
        // Amiibo
        LoadAmiibo(filename);
    } else if (IsGameProfile(filename)) {
        // Not inside of the event, because this waits for the player
        QTimer::singleShot(0, this, [this, filename] { OnGameProfileFile(filename); });
    } else {
        // Game
        if (ConfirmChangeGame()) {
            BootGame(filename);
        }
    }
    return true;
}

void GMainWindow::OnFileOpen(const QFileOpenEvent* event) {
    held_game = event->file();
    StartHeldGame();
}

void GMainWindow::dropEvent(QDropEvent* event) {
    DropAction(event);
}

void GMainWindow::dragEnterEvent(QDragEnterEvent* event) {
    AcceptDropEvent(event);
}

void GMainWindow::dragMoveEvent(QDragMoveEvent* event) {
    AcceptDropEvent(event);
}

bool GMainWindow::ConfirmChangeGame() {
    if (!emu_thread) [[unlikely]] {
        return true;
    }

    auto answer =
        Popups::Question(this, QStringLiteral("Fusion3DS"),
                         tr("The application is still running. Would you like to stop emulation?"),
                         QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    return answer != QMessageBox::No;
}

void GMainWindow::filterBarSetChecked(bool state) {
    ui->action_Show_Filter_Bar->setChecked(state);
    emit(OnToggleFilterBar());
}

inline bool isDarkMode() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    // Use colorScheme for Qt 6.5 and later
    const auto scheme = QGuiApplication::styleHints()->colorScheme();
    return scheme == Qt::ColorScheme::Dark;
#else
    // Fallback for Qt 6.4: Check the window palette
    QPalette palette = QGuiApplication::palette();
    return palette.color(QPalette::Window).lightness() < 128; // Rough check for dark mode
#endif
}

void GMainWindow::UpdateUITheme() {
    if (game_list && game_list->HasHomeScreen()) {
        // All windows and menus go with the theme of the home screen
        setStyleSheet({});
        Fusion::Launcher::UseStyle(*game_list->HomeTheme());
        const bool dark = Fusion::Launcher::CurrentStyle()->GetLook().dark;
        const QString icons =
            dark ? QStringLiteral("default_with_light_icons") : QStringLiteral("default");
        QIcon::setThemeName(icons);
        QIcon::setThemeSearchPaths(QStringList(default_theme_paths)
                                   << QStringLiteral(":/icons/") + icons);
        return;
    }
    Fusion::Launcher::LeaveStyle();

    const QString icons_base_path = QStringLiteral(":/icons/");
    const QString default_system_theme = QStringLiteral("default");
    const QString light_icon_system_theme = QStringLiteral("default_with_light_icons");
    const QString colorful_icon_system_theme = QStringLiteral("colorful");

    QString default_theme;
    if (!isDarkMode()) {
        default_theme = default_system_theme;
    } else {
        default_theme = light_icon_system_theme;
    }

    const QString default_theme_path = icons_base_path + default_theme;

    const QString& current_theme = UISettings::values.theme;
    const bool is_default_theme = (current_theme == default_system_theme);
    QStringList theme_paths(default_theme_paths);

    if (is_default_theme || current_theme.isEmpty()) {
        const QString theme_uri(QStringLiteral(":default/style.qss"));
        QFile f(theme_uri);
        if (f.open(QFile::ReadOnly | QFile::Text)) {
            QTextStream ts(&f);
            qApp->setStyleSheet(ts.readAll());
            setStyleSheet(ts.readAll());
        } else {
            LOG_ERROR(Frontend,
                      "Unable to open default stylesheet, falling back to empty stylesheet");
            qApp->setStyleSheet({});
            setStyleSheet({});
        }
        theme_paths.append(default_theme_path);
        QIcon::setThemeName(default_theme);
    } else {
        const QString theme_uri(QLatin1Char{':'} + current_theme + QStringLiteral("/style.qss"));
        QFile f(theme_uri);
        if (f.open(QFile::ReadOnly | QFile::Text)) {
            QTextStream ts(&f);
            qApp->setStyleSheet(ts.readAll());
            setStyleSheet(ts.readAll());
        } else {
            LOG_ERROR(Frontend, "Unable to set style, stylesheet file not found");
        }

        const QString current_theme_path = icons_base_path + current_theme;
        theme_paths.append({default_theme_path, current_theme_path});
        QIcon::setThemeName(current_theme);
    }

#ifdef _WIN32
    if (current_theme == default_system_theme || current_theme == light_icon_system_theme ||
        current_theme == colorful_icon_system_theme) {
        SetCustomWindowsScrollbar();
    }
#endif

    QIcon::setThemeSearchPaths(theme_paths);
}

void GMainWindow::LoadTranslation() {
    bool loaded = false;

    const QString lang_en = QStringLiteral("en");
    const QString languages_dir = QStringLiteral(":/languages/");

    // Workaround for incorrect Qt system language detection
    // TODO: Allow the "<System>" option to actually be selected rather than overriding the
    //       selected language option? Current behaviour is better than the issue it fixes,
    //       but not ideal.
    if (UISettings::values.language.isEmpty()) {
        QStringList languages;
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
        languages = QLocale::system().uiLanguages(QLocale::TagSeparator::Underscore);
#else
        languages = QLocale::system().uiLanguages();
        for (auto& lang : languages)
            lang.replace(u'-', u'_');
#endif
        for (const auto& lang : languages) {
            // If the first language found is English, no need to install any translation
            if (lang == lang_en) {
                UISettings::values.language = lang_en;
                return;
            }
            loaded = citraTranslator.load(lang, languages_dir);
            if (loaded) {
                UISettings::values.language = lang;
                break;
            }
        }
    }

    // If the selected language is English, no need to install any translation
    if (UISettings::values.language == lang_en) {
        return;
    }

    const QString qtbase_prefix = QStringLiteral("qtbase_");
    if (UISettings::values.language.isEmpty() && !loaded) {
        // Use the system's default locale
        qtTranslator.load(qtbase_prefix + QLocale::system().name(), {}, {},
                          QStringLiteral(":/languages/"));
        loaded = citraTranslator.load(QLocale::system(), {}, {}, QStringLiteral(":/languages/"));
    } else {
        // Otherwise load from the specified file
        qtTranslator.load(qtbase_prefix + UISettings::values.language,
                          QStringLiteral(":/languages/"));
        loaded = citraTranslator.load(UISettings::values.language, QStringLiteral(":/languages/"));
    }

    if (loaded) {
        qApp->installTranslator(&qtTranslator);
        qApp->installTranslator(&citraTranslator);
    } else {
        UISettings::values.language = lang_en;
    }
}

void GMainWindow::OnLanguageChanged(const QString& locale) {
    if (UISettings::values.language != QStringLiteral("en")) {
        qApp->removeTranslator(&qtTranslator);
        qApp->removeTranslator(&citraTranslator);
    }

    UISettings::values.language = locale;
    LoadTranslation();
    ui->retranslateUi(this);
    RetranslateStatusBar();
    UpdateWindowTitle();
}

void GMainWindow::OnConfigurePerGame() {
    u64 title_id{};
    system.GetAppLoader().ReadProgramId(title_id);
    OpenPerGameConfiguration(title_id, game_path);
}

void GMainWindow::OnScreenLook() {
    if (!emulation_running) {
        return;
    }
    if (!screen_look_window) {
        ScreenLooks::Window::Game game;
        game.can_have_own = !RunningConfigName().empty();
        game.pixels_per_cell = [this] {
            const float first = Fusion::Look::PixelsPerCell(render_window->GetFramebufferLayout());
            // With separate windows, each has one of the screens
            return secondary_window->isVisible()
                       ? std::max(first, Fusion::Look::PixelsPerCell(
                                             secondary_window->GetFramebufferLayout()))
                       : first;
        };
        game.keep = [this](const Fusion::Look::ScreenLook& look, bool only_this_game) {
            if (ScreenLooks::Keep(look, only_this_game, RunningConfigName(), *config)) {
                return;
            }
            // Once the window with the look is closed
            QTimer::singleShot(0, this, [this] {
                Popups::Warning(this, tr("Screen look"),
                                tr("The look could not be written to the settings. Look for a full "
                                   "disk or a folder that cannot be written to."));
            });
        };
        screen_look_window = new ScreenLooks::Window(Fusion::Look::Shown(), std::move(game),
                                                     render_window->window());
        connect(this, &GMainWindow::EmulationStopping, screen_look_window, &QDialog::reject);
        connect(screen_look_window, &QDialog::finished, screen_look_window, &QObject::deleteLater);
        screen_look_window->PlaceBeside(*render_window->window());
    }
    Popups::ShowBeside(screen_look_window);
}

void GMainWindow::OnSunShadows() {
    if (!emulation_running) {
        return;
    }
    if (!sun_window) {
        SunWindow::Window::Game game;
        game.can_have_own = !RunningConfigName().empty();
        game.is_paused = [this] {
            return !emu_thread || !emu_thread->IsRunning() ||
                   system.frame_limiter.IsFrameAdvancing();
        };
        game.keep = [this](const Settings::Sun& sun, bool only_this_game) {
            if (SunWindow::Keep(sun, only_this_game, RunningConfigName(), *config)) {
                return;
            }
            // Once the window with the sliders is closed
            QTimer::singleShot(0, this, [this] {
                Popups::Warning(this, tr("Sun shadows"),
                                tr("The sun could not be written to the settings. Look for a full "
                                   "disk or a folder that cannot be written to."));
            });
        };
        sun_window = new SunWindow::Window(std::move(game), render_window->window());
        connect(this, &GMainWindow::EmulationStopping, sun_window, &QDialog::reject);
        connect(sun_window, &QDialog::finished, sun_window, &QObject::deleteLater);
        sun_window->PlaceBeside(*render_window->window());
    }
    Popups::ShowBeside(sun_window);
}

void GMainWindow::KeepSmallScreenPlace(const Fusion::SmallScreen::Place& place,
                                       bool only_this_game) {
    auto& setting = Settings::values.small_screen_place;
    const std::string text = Fusion::SmallScreen::ToText(place);
    const std::string game = emulation_running ? RunningConfigName() : std::string{};
    const bool had_own = !setting.UsingGlobal();
    // A game without settings of its own keeps it until it ends
    setting.SetGlobal(!only_this_game || text == setting.GetValue(true));
    setting.SetValue(text);
    render_window->OnFramebufferSizeChanged();
    SyncMenuUISettings();

    const bool writes_game = !game.empty() && (only_this_game || had_own);
    const bool game_is_written = !writes_game || QtConfig::SaveSmallScreenPlaceOfGame(game);
    const bool is_written = only_this_game || config->SaveSmallScreenPlace();
    if (!game_is_written || !is_written) {
        QTimer::singleShot(0, this, [this] {
            Popups::Warning(this, tr("Small screen"),
                            tr("The place of the small screen could not be written to the "
                               "settings. Look for a full disk or a folder that cannot be written "
                               "to."));
        });
    }
}

void GMainWindow::OnSmallScreenMoved(const Fusion::SmallScreen::Place& place) {
    KeepSmallScreenPlace(place, true);
}

void GMainWindow::OnSmallScreenMenu(const QPoint& position) {
    using Fusion::SmallScreen::Place;
    const Place now = Layout::SmallScreenPlace();
    QMenu menu(this);

    const auto add_place = [&](const QString& name, Place::Kind kind) {
        QAction* const action = menu.addAction(name);
        action->setCheckable(true);
        action->setChecked(now.kind == kind);
        connect(action, &QAction::triggered, this, [this, kind] {
            KeepSmallScreenPlace(render_window->SmallScreenPlaceFor(kind), true);
        });
    };
    if (Settings::values.upright_screen.GetValue()) {
        add_place(tr("Above the Picture"), Place::Kind::Right);
        add_place(tr("Below the Picture"), Place::Kind::Left);
    } else {
        add_place(tr("Left of the Picture"), Place::Kind::Left);
        add_place(tr("Right of the Picture"), Place::Kind::Right);
    }
    add_place(tr("On Top of the Picture"), Place::Kind::Free);
    add_place(tr("Where the Settings Put It"), Place::Kind::Usual);
    menu.addSeparator();

    QMenu* const opacities = menu.addMenu(tr("See-Through"));
    opacities->setEnabled(!now.IsBeside());
    for (const int opacity : {100, 80, 60, 40}) {
        QAction* const action =
            opacities->addAction(opacity == 100 ? tr("Off") : tr("%1%").arg(100 - opacity));
        action->setCheckable(true);
        action->setChecked(now.opacity == opacity);
        connect(action, &QAction::triggered, this, [this, opacity] {
            Place place = Layout::SmallScreenPlace();
            place.opacity = opacity;
            KeepSmallScreenPlace(place, true);
        });
    }
    menu.addAction(ui->action_Screen_Layout_Swap_Screens);
    menu.addAction(ui->action_Screen_Workshop);
    menu.addSeparator();
    QAction* const for_all = menu.addAction(tr("Use This Place in All Games"));
    for_all->setEnabled(!Settings::values.small_screen_place.UsingGlobal());
    connect(for_all, &QAction::triggered, this,
            [this] { KeepSmallScreenPlace(Layout::SmallScreenPlace(), false); });
    Popups::ShowMenu(render_window, menu, position);
}

void GMainWindow::OnNextScreenLook() {
    if (!emulation_running) {
        return;
    }
    // Until the game ends. In the window with the looks, it can be kept
    const auto kept = Fusion::Look::Parse(Settings::values.screen_look.GetValue());
    const auto next = Fusion::Look::NextLook(Fusion::Look::Shown(), kept);
    if (screen_look_window && screen_look_window->isVisible()) {
        screen_look_window->SetLook(next);
    } else if (next == kept) {
        Fusion::Look::EndTrial();
    } else {
        Fusion::Look::Try(next);
    }
    const auto* const ready = Fusion::Look::FindReady(next);
    statusBar()->showMessage(
        tr("Screen look: %1")
            .arg(ScreenLooks::Translated(ready ? ready->name : Fusion::Look::OwnLookName)),
        3000);
}

void GMainWindow::OpenPerGameConfiguration(u64 title_id, const QString& file_name) {
    Settings::SetConfiguringGlobal(false);
    const std::vector<QString> devices = GetPhysicalDevices();
    ConfigurePerGame dialog(this, title_id, file_name, gl_renderer, devices, system);
    settings_are_open = true;
    const auto result = Popups::Exec(dialog, Popups::Shape::Page);

    if (result == QDialog::Accepted) {
        dialog.ApplyConfiguration();
    }

    // Do not cause the global config to write local settings into the config file
    OnSettingsClosed();

    if (result == QDialog::Accepted && !emulation_running) {
        config->Save();
    }
}

void GMainWindow::OnMoviePlaybackCompleted() {
    OnPauseGame();
    Popups::Information(this, tr("Playback Completed"), tr("Movie playback completed."));
}

#ifdef ENABLE_QT_UPDATE_CHECKER
void GMainWindow::CheckForUpdateAtStart() {
    connect(
        &update_watcher, &QFutureWatcherBase::finished, this,
        [this] {
            // Without an answer nobody is told, because nobody has asked
            if (UpdateFound found = update_watcher.result(); found.release) {
                found_update = std::move(found);
                OfferUpdate();
            }
        },
        Qt::SingleShotConnection);
    update_watcher.setFuture(
        QtConcurrent::run(TheUpdateWork().check, ShouldCheckForPrereleaseUpdates()));
}

void GMainWindow::OfferUpdate() {
    // Not over a game, nor over another page or a menu, nor before one that opens at the start
    if (IsAsking() || emulation_running || emu_thread || !held_game.isEmpty() ||
        !next_game_path.isEmpty() || QApplication::activePopupWidget()) {
        offer_timer.start(1000);
        return;
    }
    HoldGames([this] { ShowUpdate(std::exchange(found_update, {})); });
}

void GMainWindow::ShowUpdate(std::optional<UpdateFound> found) {
    // On a Mac, the menu bar works beside the page
    static bool is_open = false;
    if (is_open) {
        return;
    }
    is_open = true;
    SCOPE_EXIT({ is_open = false; });

    // Whoever has asked gets no second offer from the check at the start
    update_watcher.disconnect(this);
    offer_timer.stop();
    UpdateDialog dialog(
        this, TheUpdateWork(), ShouldCheckForPrereleaseUpdates(),
        [this] { return UpdateHindrance(); }, std::move(found));
    if (Popups::Exec(dialog, Popups::Shape::Page) != QDialog::Accepted) {
        return;
    }
    held_game.clear(); // It must not start in the old version any more
    if (dialog.StartsAgain()) {
        updated_place = dialog.GetPlace();
    }
    close();
}

QString GMainWindow::UpdateHindrance() const {
    if (emulation_running || emu_thread) {
        return tr("Close the game first.");
    }
    if (recompile_dialog && recompile_dialog->IsWorking()) {
        return tr("Wait until recompiling is done.");
    }
    return IsConverting() ? tr("Wait until your files are installed or converted.") : QString{};
}

/// After an update, once the window is gone and everything is saved
static void StartUpdatedProgram(const Fusion::Update::Place& place) {
    const UpdateWork& work = TheUpdateWork();
    if (work.start(place)) {
        return;
    }
    const bool is_back = work.undo && work.undo(place);
    Popups::Information(
        nullptr, QStringLiteral("Fusion3DS"),
        is_back ? GMainWindow::tr("Your system did not let the new version start, so you have the "
                                  "version before it again. A virus scanner can be the reason.")
                : GMainWindow::tr("The new version is in place. Please start Fusion3DS again."));
    if (is_back) {
        work.start(place);
    }
}
#endif

void GMainWindow::OnSwitchDiskResources(VideoCore::LoadCallbackStage stage, std::size_t value,
                                        std::size_t total, const std::string& object) {
    if (stage == VideoCore::LoadCallbackStage::Prepare) {
        loading_shaders_label->setText(QString());
        loading_shaders_label->setVisible(true);
    } else if (stage == VideoCore::LoadCallbackStage::Complete) {
        loading_shaders_label->setVisible(false);
    } else {
        loading_shaders_label->setText(
            loading_screen->GetStageTranslation(stage, value, total, object));
    }
}

void GMainWindow::UpdateWindowTitle() {
    const QString full_name = QString::fromUtf8(Common::g_build_fullname);

    if (only_game) {
        const QString name = QString::fromStdString(only_game->name);
        setWindowTitle(name);
        render_window->setWindowTitle(name);
        secondary_window->setWindowTitle(name);
    } else if (game_title.isEmpty()) {
        setWindowTitle(QStringLiteral("Fusion3DS %1").arg(full_name));
    } else {
        setWindowTitle(QStringLiteral("Fusion3DS %1 | %2").arg(full_name, game_title));
        render_window->setWindowTitle(QStringLiteral("Fusion3DS %1 | %2 | %3")
                                          .arg(full_name, game_title, tr("Primary Window")));
        secondary_window->setWindowTitle(QStringLiteral("Fusion3DS %1 | %2 | %3")
                                             .arg(full_name, game_title, tr("Secondary Window")));
    }
}

void GMainWindow::UpdateUISettings() {
    if (!ui->action_Fullscreen->isChecked()) {
        UISettings::values.geometry = saveGeometry();
        UISettings::values.renderwindow_geometry = render_window->saveGeometry();
    }
    if (!secondary_window->isFullScreen()) {
        UISettings::values.secondarywindow_geometry = secondary_window->saveGeometry();
    }
    UISettings::values.state = saveState();
#if MICROPROFILE_ENABLED
    UISettings::values.microprofile_geometry = microProfileDialog->saveGeometry();
    UISettings::values.microprofile_visible = microProfileDialog->isVisible();
#endif
    UISettings::values.single_window_mode = ui->action_Single_Window_Mode->isChecked();
    UISettings::values.fullscreen = ui->action_Fullscreen->isChecked();
    UISettings::values.display_titlebar = ui->action_Display_Dock_Widget_Headers->isChecked();
    UISettings::values.show_filter_bar = ui->action_Show_Filter_Bar->isChecked();
    UISettings::values.show_status_bar = ui->action_Show_Status_Bar->isChecked();
    UISettings::values.first_start = false;
}

void GMainWindow::SyncMenuUISettings() {
    ui->action_Screen_Layout_Default->setChecked(Settings::values.layout_option.GetValue() ==
                                                 Settings::LayoutOption::Default);
    ui->action_Screen_Layout_Single_Screen->setChecked(Settings::values.layout_option.GetValue() ==
                                                       Settings::LayoutOption::SingleScreen);
    ui->action_Screen_Layout_Large_Screen->setChecked(Settings::values.layout_option.GetValue() ==
                                                      Settings::LayoutOption::LargeScreen);
    ui->action_Screen_Layout_Hybrid_Screen->setChecked(Settings::values.layout_option.GetValue() ==
                                                       Settings::LayoutOption::HybridScreen);
    ui->action_Screen_Layout_Side_by_Side->setChecked(Settings::values.layout_option.GetValue() ==
                                                      Settings::LayoutOption::SideScreen);
    ui->action_Screen_Layout_Separate_Windows->setChecked(
        Settings::values.layout_option.GetValue() == Settings::LayoutOption::SeparateWindows);
    ui->action_Screen_Layout_Custom_Layout->setChecked(Settings::values.layout_option.GetValue() ==
                                                       Settings::LayoutOption::CustomLayout);
    ui->action_Screen_Layout_Overlay->setChecked(Settings::values.layout_option.GetValue() ==
                                                 Settings::LayoutOption::Overlay);
    ui->action_Screen_Layout_Swap_Screens->setChecked(Settings::values.swap_screen.GetValue());
    ui->action_Screen_Layout_Upright_Screens->setChecked(
        Settings::values.upright_screen.GetValue());

    ui->menu_Small_Screen_Position->setEnabled(
        Settings::values.layout_option.GetValue() == Settings::LayoutOption::LargeScreen ||
        Settings::values.layout_option.GetValue() == Settings::LayoutOption::Overlay);

    const bool is_dragged =
        Settings::values.layout_option.GetValue() == Settings::LayoutOption::Overlay &&
        Layout::SmallScreenPlace().kind != Fusion::SmallScreen::Place::Kind::Usual;
    ui->action_Small_Screen_Dragged->setEnabled(is_dragged);
    ui->action_Small_Screen_TopRight->setChecked(
        Settings::values.small_screen_position.GetValue() ==
        Settings::SmallScreenPosition::TopRight);
    ui->action_Small_Screen_MiddleRight->setChecked(
        Settings::values.small_screen_position.GetValue() ==
        Settings::SmallScreenPosition::MiddleRight);
    ui->action_Small_Screen_BottomRight->setChecked(
        Settings::values.small_screen_position.GetValue() ==
        Settings::SmallScreenPosition::BottomRight);
    ui->action_Small_Screen_TopLeft->setChecked(Settings::values.small_screen_position.GetValue() ==
                                                Settings::SmallScreenPosition::TopLeft);
    ui->action_Small_Screen_MiddleLeft->setChecked(
        Settings::values.small_screen_position.GetValue() ==
        Settings::SmallScreenPosition::MiddleLeft);
    ui->action_Small_Screen_BottomLeft->setChecked(
        Settings::values.small_screen_position.GetValue() ==
        Settings::SmallScreenPosition::BottomLeft);
    ui->action_Small_Screen_Above->setChecked(Settings::values.small_screen_position.GetValue() ==
                                              Settings::SmallScreenPosition::AboveLarge);
    ui->action_Small_Screen_Below->setChecked(Settings::values.small_screen_position.GetValue() ==
                                              Settings::SmallScreenPosition::BelowLarge);
    if (is_dragged) {
        ui->action_Small_Screen_Dragged->setChecked(true);
    }
}

void GMainWindow::RetranslateStatusBar() {
    if (emu_thread)
        UpdateStatusBar();

    emu_speed_label->setToolTip(tr("Current emulation speed. Values higher or lower than 100% "
                                   "indicate emulation is running faster or slower than a 3DS."));
    game_fps_label->setToolTip(tr("How many frames per second the app is currently displaying. "
                                  "This will vary from app to app and scene to scene."));
    emu_frametime_label->setToolTip(
        tr("Time taken to emulate a 3DS frame, not counting framelimiting or v-sync. For "
           "full-speed emulation this should be at most 16.67 ms."));

    multiplayer_state->retranslateUi();
}

#ifdef ENABLE_DISCORD_RPC
void GMainWindow::SetDiscordEnabled([[maybe_unused]] bool state) {
    if (state) {
        discord_rpc = std::make_unique<DiscordRPC::DiscordImpl>(system);
    } else {
        discord_rpc = std::make_unique<DiscordRPC::NullImpl>();
    }
}
#endif

#ifdef __unix__
void GMainWindow::SetGamemodeEnabled(bool state) {
    if (emulation_running) {
        Common::Linux::SetGamemodeState(state);
    }
}
#endif

#ifdef main
#undef main
#endif

static Qt::HighDpiScaleFactorRoundingPolicy GetHighDpiRoundingPolicy() {
#ifdef _WIN32
    // For Windows, we want to avoid scaling artifacts on fractional scaling ratios.
    // This is done by setting the optimal scaling policy for the primary screen.

    // Create a temporary QApplication.
    int temp_argc = 0;
    char** temp_argv = nullptr;
    QApplication temp{temp_argc, temp_argv};

    // Get the current screen geometry.
    const QScreen* primary_screen = QGuiApplication::primaryScreen();
    if (!primary_screen) {
        return Qt::HighDpiScaleFactorRoundingPolicy::PassThrough;
    }

    const QRect screen_rect = primary_screen->geometry();
    const qreal real_ratio = primary_screen->devicePixelRatio();
    const qreal real_width = std::trunc(screen_rect.width() * real_ratio);
    const qreal real_height = std::trunc(screen_rect.height() * real_ratio);

    // Recommended minimum width and height for proper window fit.
    // Any screen with a lower resolution than this will still have a scale of 1.
    constexpr qreal minimum_width = 1350.0;
    constexpr qreal minimum_height = 900.0;

    const qreal width_ratio = std::max(1.0, real_width / minimum_width);
    const qreal height_ratio = std::max(1.0, real_height / minimum_height);

    // Get the lower of the 2 ratios and truncate, this is the maximum integer scale.
    const qreal max_ratio = std::trunc(std::min(width_ratio, height_ratio));

    if (max_ratio > real_ratio) {
        return Qt::HighDpiScaleFactorRoundingPolicy::Round;
    } else {
        return Qt::HighDpiScaleFactorRoundingPolicy::Floor;
    }
#else
    // Other OSes should be better than Windows at fractional scaling.
    return Qt::HighDpiScaleFactorRoundingPolicy::PassThrough;
#endif
}

#ifdef _WIN32
void GMainWindow::SetCustomWindowsScrollbar() {
    constexpr auto customScrollbarStyleTemplate = (R"(
        QScrollBar:vertical {{
            background: palette(window);
            width: 16px;
            margin: 0px;
            border-left: 1px solid palette({0});
        }}
        QScrollBar::handle:vertical {{
            background: palette({1});
            border: none;
            border-radius: 4px;
            margin: 3px;
        }}
        QScrollBar::handle:vertical:hover {{
            background: palette({0});
        }}
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {{
            border: none;
            height: 0px;
        }}
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {{
            background: none;
        }}
    )");

    const auto darkCustomScrollbarStyle =
        QString::fromUtf8(std::format(customScrollbarStyleTemplate, "midlight", "light"));
    const auto lightCustomScrollbarStyle =
        QString::fromUtf8(std::format(customScrollbarStyleTemplate, "dark", "mid"));

    const bool isDarkMode = (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark);

    if (isDarkMode) {
        setStyleSheet(darkCustomScrollbarStyle);
    } else {
        setStyleSheet(lightCustomScrollbarStyle);
    }
}
#endif

int LaunchQtFrontend(int argc, char* argv[]) {
#ifdef __APPLE__
    // Ensure that the linker doesn't optimize qt_swizzle.mm out of existence.
    QtSwizzle::Dummy();
#endif

#if MICROPROFILE_ENABLED
    MicroProfileOnThreadCreate("Frontend");
    SCOPE_EXIT({ MicroProfileShutdown(); });
#endif

    // Init settings params
    QCoreApplication::setOrganizationName(QStringLiteral("Fusion3DS"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("fusion3ds.app"));
    QCoreApplication::setApplicationName(QStringLiteral("Fusion3DS"));
    QGuiApplication::setDesktopFileName(QStringLiteral("app.fusion3ds.Fusion3DS"));

    auto rounding_policy = GetHighDpiRoundingPolicy();
    QApplication::setHighDpiScaleFactorRoundingPolicy(rounding_policy);

#ifdef __APPLE__
    auto bundle_dir = FileUtil::GetBundleDirectory();
    if (bundle_dir) {
        FileUtil::SetCurrentDir(bundle_dir.value() + "..");
    }
#endif

#ifdef ENABLE_OPENGL
    QCoreApplication::setAttribute(Qt::AA_DontCheckOpenGLContextThreadAffinity);
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#endif

    QApplication app(argc, argv);

    // Required when using .qrc resources from within a static library.
    // See https://doc.qt.io/qt-5/resources.html#using-resources-in-a-library
    Q_INIT_RESOURCE(compatibility_list);
    Q_INIT_RESOURCE(theme_colorful);
    Q_INIT_RESOURCE(theme_colorful_dark);
    Q_INIT_RESOURCE(theme_colorful_midnight_blue);
    Q_INIT_RESOURCE(theme_default);
    Q_INIT_RESOURCE(theme_qdarkstyle);
    Q_INIT_RESOURCE(theme_qdarkstyle_midnight_blue);
#ifdef ENABLE_QT_TRANSLATION
    Q_INIT_RESOURCE(languages);
#endif

    // Qt changes the locale and causes issues in float conversion using std::to_string() when
    // generating shaders
    setlocale(LC_ALL, "C");

    auto& system{Core::System::GetInstance()};

#ifdef ENABLE_QT_UPDATE_CHECKER
    // Before the window, so that it happens after the end of it
    std::optional<Fusion::Update::Place> updated_place;
    SCOPE_EXIT({
        if (updated_place) {
            StartUpdatedProgram(*updated_place);
        }
    });
#endif

    // Register Qt image interface
    system.RegisterImageInterface(std::make_shared<QtImageInterface>());

    // Before anybody asks for the folders of the player
    std::optional<Fusion::Standalone::Game> only_game = Fusion::Standalone::Read(OurFolder());
    if (only_game) {
        FileUtil::SetUserPath(QCoreApplication::applicationDirPath().toStdString() +
                              "/" USERDATA_DIR "/");
    }

    GMainWindow main_window(system, only_game);

    // Register frontend applets
    Frontend::RegisterDefaultApplets(system);

    system.RegisterMiiSelector(std::make_shared<QtMiiSelector>(main_window));
    system.RegisterSoftwareKeyboard(std::make_shared<QtKeyboard>(main_window));

#ifdef __APPLE__
    // Register microphone permission check.
    system.RegisterMicPermissionCheck(&AppleAuthorization::CheckAuthorizationForMicrophone);
#endif

    main_window.show();

    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &main_window,
                     &GMainWindow::OnAppFocusStateChanged);

    // Process any pending events before executing the app (prevents freeze-on–boot on macOS)
    app.processEvents();
    if (!main_window.isVisible()) {
        return 0; // Closed already, and exec() would wait for that forever
    }
    main_window.Begin();

#ifdef ENABLE_QT_UPDATE_CHECKER
    // The end of the program waits for it, as for all others in this pool
    (void)QtConcurrent::run(TheUpdateWork().clean_up);
#endif

    int result = app.exec();
#ifdef ENABLE_QT_UPDATE_CHECKER
    updated_place = main_window.UpdatedPlace();
#endif
    return result;
}
