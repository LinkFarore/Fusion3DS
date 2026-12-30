// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include "citra_qt/bootmanager.h"
#include "citra_qt/citra_qt.h"
#include "citra_qt/game_list.h"
#include "citra_qt/popups.h"
#include "citra_qt/recompile_dialog.h"
#include "citra_qt/uisettings.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/loader/loader.h"
#include "core/movie.h"
#include "fusion/cpu/recomp_store.h"

// How the main window recompiles a game while it is played for the first time. The game starts at
// once on the JIT, and Core::System changes it over when its code is there.

RecompileDialog& GMainWindow::GetRecompileDialog() {
    if (!recompile_dialog) {
        recompile_dialog = new RecompileDialog(this);
        recompile_dialog->SetGameRunning(emulation_running);
        connect(recompile_dialog, &RecompileDialog::Recompiled, game_list,
                &GameList::RefreshHomeScreen);
        connect(recompile_dialog, &RecompileDialog::StatusChanged, this, [this] {
            const QString text = recompile_dialog->ShortStatus();
            recompile_button->setText(text);
            recompile_button->setVisible(!text.isEmpty());
        });
    }
    return *recompile_dialog;
}

void GMainWindow::AskAboutRecompiling(u64 title_id) {
    // Whoever starts a game from somewhere else does not expect a question
    if (UISettings::values.recompile_new_games.GetValue() != UISettings::RecompileNewGames::Ask ||
        starts_with_game || !RecompileDialog::IsAvailable() || !Settings::values.use_cpu_jit ||
        !Fusion::Recomp::CanBeMadeByItself(title_id)) {
        return;
    }
    const auto answer = Popups::Question(
        this, tr("Play Now, Faster in a Moment"),
        tr("Fusion3DS can recompile a new game while you play it. The game starts right away, and "
           "changes over to its own code for this computer as soon as that is ready. That usually "
           "takes 3 to 25 minutes, only the first time, and the game can be a little slower until "
           "then.\n\nShould Fusion3DS do that for every new game? You can change this later under "
           "Emulation > Configure... > General."),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    UISettings::values.recompile_new_games = answer == QMessageBox::Yes
                                                 ? UISettings::RecompileNewGames::Yes
                                                 : UISettings::RecompileNewGames::No;
}

void GMainWindow::RecompileNewGame() {
    if (UISettings::values.recompile_new_games.GetValue() != UISettings::RecompileNewGames::Yes ||
        !Settings::values.use_cpu_jit || show_artic_label) {
        return;
    }
    // The start of a game has enough to do by itself
    QTimer::singleShot(10'000, this, [this, game = QPointer(emu_thread.get())] {
        if (!game || !emulation_running || movie.GetPlayMode() != Core::Movie::PlayMode::None) {
            return;
        }
        auto& loader = system.GetAppLoader();
        u64 title_id{};
        if (loader.ReadProgramId(title_id) != Loader::ResultStatus::Success ||
            !Fusion::Recomp::CanBeMadeByItself(title_id)) {
            return;
        }
        const QString path = QString::fromStdString(loader.GetFilePath());
        std::string title;
        loader.ReadTitle(title, false);
        QString name = QString::fromStdString(title).simplified();
        if (name.isEmpty()) {
            name = QFileInfo{path}.completeBaseName();
        }
        GetRecompileDialog().StartByItself(path, name, title_id);
    });
}
