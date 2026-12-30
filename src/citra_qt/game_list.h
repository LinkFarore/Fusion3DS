// Copyright 2015-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QMenu>
#include <QPushButton>
#include <QString>
#include <QVector>
#include <QWidget>
#include "citra_qt/compatibility_list.h"
#include "common/common_types.h"
#include "common/play_time_manager.h"
#include "uisettings.h"

namespace Service::FS {
enum class MediaType : u32;
}

namespace Fusion::Profile {
struct Profile;
}

namespace Fusion::Launcher {
class HomeScreen;
struct Game;
struct GameDetails;
struct Theme;
} // namespace Fusion::Launcher

class GameListWorker;
class GameListDir;
class GameListSearchField;
class GameListTreeView;
class GMainWindow;
class QFileSystemWatcher;
class QHBoxLayout;
class QLabel;
class QLineEdit;
template <typename>
class QList;
class QModelIndex;
class QStandardItem;
class QStandardItemModel;
class QTreeView;
class QTimer;
class QToolButton;
class QVBoxLayout;

enum class GameListOpenTarget {
    SAVE_DATA = 0,
    EXT_DATA = 1,
    APPLICATION = 2,
    UPDATE_DATA = 3,
    TEXTURE_DUMP = 4,
    TEXTURE_LOAD = 5,
    MODS = 6,
    DLC_DATA = 7,
    SHADER_CACHE = 8
};

enum class GameListShortcutTarget {
    Desktop,
    Applications,
};

class GameList : public QWidget {
    Q_OBJECT

public:
    enum {
        COLUMN_NAME,
        COLUMN_COMPATIBILITY,
        COLUMN_REGION,
        COLUMN_FILE_TYPE,
        COLUMN_SIZE,
        COLUMN_PLAY_TIME,
        COLUMN_COUNT, // Number of columns
    };

    explicit GameList(PlayTime::PlayTimeManager& play_time_manager_, GMainWindow* parent = nullptr);
    ~GameList() override;

    QString GetLastFilterResultItem() const;
    void ClearFilter();
    void SetFilterFocus();
    void SetFilterVisible(bool visibility);
    void SetDirectoryWatcherEnabled(bool enabled);
    bool IsEmpty() const;

    void LoadCompatibilityList();
    void PopulateAsync(QVector<UISettings::GameDir>& game_dirs);

    void SaveInterfaceLayout();
    void LoadInterfaceLayout();

    QStandardItemModel* GetModel() const;

    QString FindGameByProgramID(u64 program_id, int role);
    /// Fusion3DS: the path of the game that a profile is for, or of the same one from another
    /// region. Empty if there is none.
    QString FindGameOf(const Fusion::Profile::Profile& profile) const;

    void RefreshGameDirectory();

    void ToggleFavorite(u64 program_id);
    void AddFavorite(u64 program_id);
    void RemoveFavorite(u64 program_id);

    static const QStringList supported_file_extensions;

    // Fusion3DS: the home screen, in place of the list (game_list_home.cpp)
    void SetHomeScreen(bool enabled);
    bool HasHomeScreen() const {
        return home_screen != nullptr;
    }
    const Fusion::Launcher::Theme* HomeTheme() const; ///< Null without the home screen
    void FocusHomeSearch();
    void RefreshHomeScreen();
    void ShowOnHomeScreen(const QString& message);
    /// While a game loads and runs. The home screen gives the audio device back first.
    void SetHomeLoading(bool loading);
    void SetHomeRunning(bool running);
    void StopReading();
    void UpdateHomeAudio();
    bool IsPopulating() const {
        return populating;
    }
    void AddFolders(const QStringList& paths);
    void AddFolderMenu(QMenu& menu);

signals:
    void GameChosen(const QString& game_path);
    void ShouldCancelWorker();
    void OpenFolderRequested(u64 program_id, GameListOpenTarget target);
    void CreateShortcut(u64 program_id, const std::string& game_path,
                        GameListShortcutTarget target);
    void RemovePlayTimeRequested(u64 program_id);
    void OpenPerGameGeneralRequested(const QString file);
    void GameProfileRequested(const QString& file);
    void DumpRomFSRequested(QString game_path, u64 program_id);
    void RecompileRequested(const QString& game_path, const QString& name, u64 program_id);
    void ExportRequested(const QString& game_path, const QString& name, u64 program_id);
    void DeleteRecompiledRequested(const QString& name, u64 program_id);
    void OpenDirectory(const QString& directory);
    void AddDirectory();
    void ShowList(bool show);
    void PopulatingCompleted();
    void HomeMenuRequested(const QPoint& position);
    void HomeThemeChanged();
    void ConfigureRequested();
    void FilesDropped(const QStringList& paths);
#ifdef ENABLE_DEVELOPER_OPTIONS
    void StartingLaunchStressTest(const QString& game_path);
#endif

private slots:
    void OnItemExpanded(const QModelIndex& item);
    void OnTextChanged(const QString& new_text);
    void OnFilterCloseClicked();
    void OnUpdateThemedIcons();

private:
    void AddDirEntry(GameListDir* entry_items);
    void AddEntry(const QList<QStandardItem*>& entry_items, GameListDir* parent);
    void ValidateEntry(const QModelIndex& item);
    void DonePopulating(const QStringList& watch_list);

    void PopupContextMenu(const QPoint& menu_location);
    void PopupHeaderContextMenu(const QPoint& menu_location);
    void AddGamePopup(QMenu& context_menu, const QString& path, const QString& name, u64 program_id,
                      u64 extdata_id, Service::FS::MediaType media_type, bool can_insert);
    void AddCustomDirPopup(QMenu& context_menu, QModelIndex selected);
    void AddPermDirPopup(QMenu& context_menu, QModelIndex selected);
    void AddFavoritesPopup(QMenu& context_menu);
    void UpdateColumnVisibility();

    QString FindGameByProgramID(QStandardItem* current_item, u64 program_id, int role);

    void changeEvent(QEvent*) override;
    void RetranslateUI();

    void UpdateHomeGames();
    void ReloadHomeSettings();
    void LaunchFromHome(const QString& path);
    void SaveHomeOptions();
    Fusion::Launcher::GameDetails LookUpDetails(const Fusion::Launcher::Game& game) const;
    QModelIndex FindGameByPath(const QString& path) const;

    Fusion::Launcher::HomeScreen* home_screen = nullptr;
    QTimer* home_timer = nullptr; ///< Collects changes of the list
    bool populating = false;
    u32 worker_run = 0;
    bool home_filled = false;

    GameListSearchField* search_field;
    GMainWindow* main_window = nullptr;
    QVBoxLayout* layout = nullptr;
    GameListTreeView* tree_view = nullptr;
    QStandardItemModel* item_model = nullptr;
    GameListWorker* current_worker = nullptr;
    QFileSystemWatcher* watcher = nullptr;
    CompatibilityList compatibility_list;

    friend class GameListSearchField;

    const PlayTime::PlayTimeManager& play_time_manager;

    std::chrono::time_point<std::chrono::steady_clock> time_last_refresh;
};

class GameListPlaceholder : public QWidget {
    Q_OBJECT
public:
    explicit GameListPlaceholder(GMainWindow* parent = nullptr);
    ~GameListPlaceholder();

signals:
    void AddDirectory();

private slots:
    void onUpdateThemedIcons();

protected:
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    QVBoxLayout* layout = nullptr;
    QLabel* image = nullptr;
    QLabel* text = nullptr;
};
