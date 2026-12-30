// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The part of GameList that shows its games on the home screen.

#include <algorithm>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QSet>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>
#include "citra_qt/bootmanager.h"
#include "citra_qt/citra_qt.h"
#include "citra_qt/game_list.h"
#include "citra_qt/game_list_p.h"
#include "citra_qt/popups.h"
#include "citra_qt/uisettings.h"
#include "common/file_util.h"
#include "common/play_time_manager.h"
#include "core/file_sys/archive_source_sd_savedata.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "fusion/cpu/recomp_store.h"
#include "fusion/launcher/home_screen.h"
#include "fusion/profile/game_profile.h"

using Fusion::Launcher::Game;
using Fusion::Launcher::GameDetails;
using Fusion::Launcher::HomeOptions;
using Fusion::Launcher::HomeScreen;
using Fusion::Launcher::SortOrder;

namespace {

bool IsApplication(u64 program_id) {
    const u32 high = static_cast<u32>(program_id >> 32);
    return high == 0x00040000 || high == 0x00040002 || high == 0x00040010;
}

} // Anonymous namespace

void GameList::SetHomeScreen(bool enabled) {
    if (enabled == HasHomeScreen()) {
        return;
    }
    if (!enabled) {
        home_screen->deleteLater();
        home_screen = nullptr;
        tree_view->show();
        return;
    }

    auto& values = UISettings::values;
    const HomeOptions options{
        .theme = QString::fromStdString(values.launcher_theme.GetValue()),
        .rows = values.launcher_rows.GetValue(),
        .music_volume = values.launcher_music_volume.GetValue(),
        .effects_volume = values.launcher_effects_volume.GetValue(),
        .sort = static_cast<SortOrder>(values.launcher_sort.GetValue()),
        .favorites_first = values.launcher_favorites_first.GetValue(),
    };
    home_screen =
        new HomeScreen(options, [this](const Game& game) { return LookUpDetails(game); }, this);
    layout->addWidget(home_screen);
    tree_view->hide();
    search_field->hide();

    if (!home_timer) {
        home_timer = new QTimer(this);
        home_timer->setInterval(80);
        home_timer->setSingleShot(true);
        connect(home_timer, &QTimer::timeout, this, &GameList::UpdateHomeGames);
        // The first time, the games appear while they are found
        connect(item_model, &QStandardItemModel::rowsInserted, this, [this] {
            if (home_screen && populating && !home_filled && !home_timer->isActive()) {
                home_timer->start();
            }
        });
    }

    connect(home_screen, &HomeScreen::OptionsChanged, this, &GameList::SaveHomeOptions);
    connect(home_screen, &HomeScreen::LaunchRequested, this, &GameList::LaunchFromHome);
    connect(home_screen, &HomeScreen::FavoriteToggled, this, &GameList::ToggleFavorite);
    connect(home_screen, &HomeScreen::RecompileRequested, this, &GameList::RecompileRequested);
    connect(home_screen, &HomeScreen::ExportRequested, this, &GameList::ExportRequested);
    connect(home_screen, &HomeScreen::GameSettingsRequested, this,
            &GameList::OpenPerGameGeneralRequested);
    connect(home_screen, &HomeScreen::SaveFolderRequested, this, [this](quint64 program_id) {
        emit OpenFolderRequested(program_id, GameListOpenTarget::SAVE_DATA);
    });
    connect(home_screen, &HomeScreen::AddFoldersRequested, this, [this](const QStringList& paths) {
        if (paths.isEmpty()) {
            emit AddDirectory();
        } else {
            AddFolders(paths);
        }
    });
    connect(home_screen, &HomeScreen::MenuRequested, this, &GameList::HomeMenuRequested);
    connect(home_screen, &HomeScreen::ThemeChanged, this, &GameList::HomeThemeChanged);
    connect(home_screen, &HomeScreen::SettingsRequested, this, &GameList::ConfigureRequested);
    connect(home_screen, &HomeScreen::FilesDropped, this, &GameList::FilesDropped);
    connect(home_screen, &HomeScreen::GameMenuRequested, this,
            [this](const QString& path, const QPoint& position) {
                const QModelIndex game = FindGameByPath(path);
                if (!game.isValid()) {
                    ShowOnHomeScreen(
                        populating ? tr("Your games are being read again. Try again in a moment.")
                                   : tr("The file of this game is not there anymore."));
                    return;
                }
                QMenu menu;
                home_screen->AddArrangeActions(menu, path);
                menu.addSeparator();
                AddGamePopup(menu, path, game.data(GameListItemPath::TitleRole).toString(),
                             game.data(GameListItemPath::ProgramIdRole).toULongLong(),
                             game.data(GameListItemPath::ExtdataIdRole).toULongLong(),
                             static_cast<Service::FS::MediaType>(
                                 game.data(GameListItemPath::MediaTypeRole).toUInt()),
                             game.data(GameListItemPath::CanInsertRole).toUInt() != 0);
                Popups::ShowMenu(this, menu, position);
                RefreshHomeScreen();
            });

    home_filled = false;
    home_timer->start();
}

QString GameList::FindGameOf(const Fusion::Profile::Profile& profile) const {
    using Fusion::Profile::Fit;
    QString other_region;
    for (int i = 0; i < item_model->rowCount(); ++i) {
        const QStandardItem* folder = item_model->item(i, 0);
        for (int j = 0; j < folder->rowCount(); ++j) {
            const QStandardItem* game = folder->child(j, 0);
            const QString path = game->data(GameListItemPath::FullPathRole).toString();
            switch (Fusion::Profile::FitOf(
                profile, game->data(GameListItemPath::ProgramIdRole).toULongLong(),
                game->data(GameListItemPath::TitleRole).toString().toStdString())) {
            case Fit::Same:
                return path;
            case Fit::OtherRegion:
                other_region = path;
                break;
            case Fit::OtherGame:
                break;
            }
        }
    }
    return other_region;
}

QModelIndex GameList::FindGameByPath(const QString& path) const {
    for (int i = 0; i < item_model->rowCount(); ++i) {
        const QStandardItem* folder = item_model->item(i, 0);
        for (int j = 0; j < folder->rowCount(); ++j) {
            if (folder->child(j, 0)->data(GameListItemPath::FullPathRole).toString() == path) {
                return folder->child(j, 0)->index();
            }
        }
    }
    return {};
}

void GameList::UpdateHomeGames() {
    if (!home_screen) {
        return;
    }
    if (populating && home_filled) {
        // While the list is read again, the games of before stay. Only what is known anyway
        // changes.
        std::vector<Game> games = home_screen->Games();
        for (Game& game : games) {
            game.play_seconds = play_time_manager.GetPlayTime(game.program_id);
            game.favorite = UISettings::values.favorited_ids.contains(game.program_id);
        }
        home_screen->SetGames(std::move(games), true);
        return;
    }
    std::vector<Game> games;
    QSet<QString> seen;
    for (int i = 0; i < item_model->rowCount(); ++i) {
        const QStandardItem* folder = item_model->item(i, 0);
        const auto type = folder->data(GameListItem::TypeRole).value<GameListItemType>();
        if (type == GameListItemType::Favorites || type == GameListItemType::AddDir) {
            continue; // The favorites are in their folders, too
        }
        for (int j = 0; j < folder->rowCount(); ++j) {
            const QStandardItem* item = folder->child(j, COLUMN_NAME);
            Game game;
            game.path = item->data(GameListItemPath::FullPathRole).toString();
            // A folder can be in the list together with one that is inside it
            const QString place = QDir::cleanPath(game.path);
            if (seen.contains(place)) {
                continue;
            }
            seen.insert(place);
            game.title = item->data(GameListItemPath::TitleRole).toString().simplified();
            if (game.title.isEmpty()) {
                game.title = QFileInfo(game.path).completeBaseName();
            }
            game.long_title = item->data(GameListItemPath::LongTitleRole).toString().simplified();
            game.publisher = item->data(GameListItemPath::PublisherRole).toString().simplified();
            game.icon = item->data(GameListItemPath::BigIconRole).value<QImage>();
            game.program_id = item->data(GameListItemPath::ProgramIdRole).toULongLong();
            game.region = folder->child(j, COLUMN_REGION)->text();
            game.file_type = folder->child(j, COLUMN_FILE_TYPE)->text();
            game.size =
                folder->child(j, COLUMN_SIZE)->data(GameListItemSize::SizeRole).toULongLong();
            const QStandardItem* compatibility = folder->child(j, COLUMN_COMPATIBILITY);
            const QString number =
                compatibility->data(GameListItemCompat::CompatNumberRole).toString();
            if (number != QStringLiteral("99")) {
                game.compatibility = compatibility->text();
                // The dot of the list has the color
                game.compatibility_color = compatibility->data(Qt::DecorationRole)
                                               .value<QPixmap>()
                                               .toImage()
                                               .pixelColor(8, 8);
            }
            game.play_seconds = play_time_manager.GetPlayTime(game.program_id);
            game.favorite = UISettings::values.favorited_ids.contains(game.program_id);
            games.push_back(std::move(game));
        }
    }
    home_filled = !populating;
    home_screen->SetGames(std::move(games), !populating);
}

void GameList::RefreshHomeScreen() {
    UpdateHomeGames();
}

void GameList::SetHomeLoading(bool loading) {
    if (home_screen) {
        home_screen->SetLoading(loading);
    }
}

void GameList::SetHomeRunning(bool running) {
    if (home_screen) {
        home_screen->SetRunning(running);
    }
}

const Fusion::Launcher::Theme* GameList::HomeTheme() const {
    return home_screen ? home_screen->CurrentTheme().get() : nullptr;
}

void GameList::UpdateHomeAudio() {
    if (home_screen) {
        home_screen->UpdateAudio();
    }
}

void GameList::ReloadHomeSettings() {
    if (home_screen) {
        home_screen->ReloadSettings();
    }
}

void GameList::ShowOnHomeScreen(const QString& message) {
    if (home_screen) {
        home_screen->ShowMessage(message);
    }
}

void GameList::FocusHomeSearch() {
    if (home_screen && home_screen->isVisible()) {
        home_screen->FocusSearch();
    }
}

GameDetails GameList::LookUpDetails(const Game& game) const {
    const u64 program_id = game.program_id;
    GameDetails details;
    if (const u64 seconds = play_time_manager.GetPlayTime(program_id); seconds != 0) {
        details.play_time = ReadableDuration(seconds);
    }
    if (!IsApplication(program_id)) {
        return details;
    }
    using Service::FS::MediaType;
    const auto installed = [](u64 title) {
        return FileUtil::Exists(Service::AM::GetTitlePath(MediaType::SDMC, title) + "content/");
    };
    details.can_recompile = true;
    details.recompiled = Fusion::Recomp::HasLibrary(program_id);
    details.recompiled_before = Fusion::Recomp::IsLibraryOld(program_id);
    const auto refusal = Fusion::Recomp::WhyRefused(program_id);
    details.recompiled_refused = refusal != Fusion::Recomp::Refusal::None;
    details.refused_for_mod = refusal == Fusion::Recomp::Refusal::Mod;
#ifdef ENABLE_FUSION_EXPORT
    details.can_export = details.recompiled && !details.recompiled_refused;
#endif
    details.has_update = installed(program_id | 0xE00000000);
    details.has_dlc = installed(program_id | 0x8C00000000);
    details.has_save_data = FileUtil::Exists(FileSys::ArchiveSource_SDSaveData::GetSaveDataPathFor(
        FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir), program_id));
    return details;
}

void GameList::LaunchFromHome(const QString& path) {
    const QFileInfo file(path);
    if (!file.exists() || file.isDir()) {
        home_screen->ShowMessage(tr("The file of this game is not there anymore."));
        return;
    }
    emit GameChosen(path);
}

void GameList::SaveHomeOptions() {
    const HomeOptions& options = home_screen->Options();
    auto& values = UISettings::values;
    values.launcher_theme = options.theme.toStdString();
    values.launcher_rows = options.rows;
    values.launcher_music_volume = options.music_volume;
    values.launcher_effects_volume = options.effects_volume;
    values.launcher_sort = static_cast<int>(options.sort);
    values.launcher_favorites_first = options.favorites_first;
}

void GameList::AddFolders(const QStringList& paths) {
    bool added = false;
    auto& game_dirs = UISettings::values.game_dirs;
    for (const QString& path : paths) {
        // With the folders in it, because the home screen shows no folders
        const auto it = std::find_if(game_dirs.begin(), game_dirs.end(),
                                     [&path](const auto& folder) { return folder.path == path; });
        if (it == game_dirs.end()) {
            game_dirs.append(UISettings::GameDir{path, true, true});
            added = true;
        } else if (!it->deep_scan) {
            it->deep_scan = true; // From the old list, which adds folders without those in them
            added = true;
        }
    }
    if (!added) {
        ShowOnHomeScreen(tr("The games in this folder are already here."));
        return;
    }
    home_filled = false;
    PopulateAsync(UISettings::values.game_dirs);
    UpdateHomeGames();
}

void GameList::AddFolderMenu(QMenu& menu) {
    menu.addAction(tr("Add Folder..."), this, [this] { emit AddDirectory(); });
    bool first = true;
    for (int i = 0; i < UISettings::values.game_dirs.size(); ++i) {
        const UISettings::GameDir& folder = UISettings::values.game_dirs[i];
        const QString path = folder.path;
        if (path == QStringLiteral("INSTALLED") || path == QStringLiteral("SYSTEM")) {
            continue;
        }
        if (first) {
            menu.addSeparator();
            first = false;
        }
        const auto find = [path] {
            auto& folders = UISettings::values.game_dirs;
            return std::find_if(folders.begin(), folders.end(),
                                [&path](const auto& other) { return other.path == path; });
        };
        QMenu* actions = menu.addMenu(path);
        actions->addAction(tr("Open Directory Location"), this,
                           [this, path] { emit OpenDirectory(path); });
        QAction* deep = actions->addAction(tr("Scan Subfolders"));
        deep->setCheckable(true);
        deep->setChecked(folder.deep_scan);
        connect(deep, &QAction::triggered, this, [this, find](bool checked) {
            if (const auto it = find(); it != UISettings::values.game_dirs.end()) {
                it->deep_scan = checked;
                PopulateAsync(UISettings::values.game_dirs);
            }
        });
        actions->addSeparator();
        actions->addAction(tr("Remove Application Directory"), this, [this, find] {
            if (const auto it = find(); it != UISettings::values.game_dirs.end()) {
                UISettings::values.game_dirs.erase(it);
                PopulateAsync(UISettings::values.game_dirs);
            }
        });
    }
}
