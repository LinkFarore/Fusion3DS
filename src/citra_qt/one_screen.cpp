// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <memory>
#include <QImage>
#include <QMenu>
#include <QMessageBox>
#include "citra_qt/bootmanager.h"
#include "citra_qt/citra_qt.h"
#include "citra_qt/configuration/config.h"
#include "citra_qt/popups.h"
#include "citra_qt/screen_workshop.h"
#include "citra_qt/util/util.h"
#include "common/settings.h"
#include "core/3ds.h"
#include "core/core.h"
#include "core/frontend/framebuffer_layout.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/ready_pieces.h"
#include "ui_main.h"
#include "video_core/gpu.h"
#include "video_core/renderer_base.h"

// How the main window puts pieces of the screens on the big picture: from the workshop, or the ones
// that come with Fusion3DS. They belong to one game.

void GMainWindow::OnNextScreenPage() {
    if (emulation_running && Layout::ShowNextPage()) {
        render_window->OnFramebufferSizeChanged();
    }
}

void GMainWindow::OnPiecesMenu(const QPoint& position) {
    // In full screen there is no other way to these
    QMenu menu(this);
    const auto pages = Fusion::Pieces::Parse(Settings::values.screen_pieces.GetValue());
    if (pages && pages->size() > 1) {
        menu.addAction(ui->action_Next_Screen_Page);
    }
    menu.addAction(ui->action_Show_Lower_Screen);
    menu.addSeparator();
    menu.addAction(ui->action_Screen_Workshop);
    if (!Fusion::Pieces::ReadyFor(game_title_id).empty()) {
        ui->action_Screen_Layout_Ready->setVisible(true); // Its own menu may never have opened
        menu.addAction(ui->action_Screen_Layout_Ready);
    }
    Popups::ShowMenu(render_window, menu, position);
}

void GMainWindow::OnScreenWorkshop() {
    if (!emulation_running || workshop_is_opening) {
        return;
    }
    if (Settings::GetWorkingGraphicsAPI() == Settings::GraphicsAPI::Software) {
        Popups::Information(this, tr("Screen Workshop"),
                            tr("This does not work with the Software renderer. Choose Vulkan or "
                               "OpenGL in the graphics settings."));
        return;
    }
    const auto powered_on = system.KeepPoweredOn();
    if (!powered_on || system.GPU().Renderer().IsScreenshotPending()) {
        return;
    }
    // Both screens below each other, three times as large as the console's
    constexpr u32 Scale = 3;
    const u32 upper_width = Settings::GetTopScreenWidth() * Scale;
    const u32 upper_height = Core::kScreenTopHeight * Scale;
    Layout::FramebufferLayout layout{};
    layout.width = upper_width;
    layout.height = upper_height + Core::kScreenBottomHeight * Scale;
    layout.top_screen_enabled = layout.bottom_screen_enabled = true;
    layout.top_screen = {0, 0, upper_width, upper_height};
    layout.bottom_screen = {0, upper_height, Core::kScreenBottomWidth * Scale, layout.height};
    layout.is_plain = true;
    switch (layout.render_3d_mode) {
    case Settings::StereoRenderOption::Anaglyph:
    case Settings::StereoRenderOption::Interlaced:
    case Settings::StereoRenderOption::ReverseInterlaced:
        break; // The renderer draws everything with their shader
    default:
        layout.render_3d_mode = Settings::StereoRenderOption::Off;
        break;
    }
    const auto image = std::make_shared<QImage>(
        QSize(static_cast<int>(layout.width), static_cast<int>(layout.height)),
        QImage::Format_RGB32);
    workshop_is_opening = true;
    workshop_has_paused = !system.frame_limiter.IsFrameAdvancing();
    if (workshop_has_paused) {
        OnPauseGame();
    }
    system.GPU().Renderer().RequestScreenshot(
        image->bits(),
        [this, image](bool invert_y) {
            // This is the emulation thread
            QMetaObject::invokeMethod(this, [this, image, invert_y] {
                OpenScreenWorkshop(GetMirroredImage(*image, false, invert_y));
            });
        },
        layout);
}

void GMainWindow::OpenScreenWorkshop(const QImage& screens) {
    workshop_is_opening = false;
    if (!emulation_running) {
        return;
    }
    const std::string game = RunningConfigName();
    const auto now = render_window->GetFramebufferLayout();
    const bool is_upright = Settings::values.upright_screen.GetValue();
    const bool is_doubled = now.render_3d_mode == Settings::StereoRenderOption::SideBySideFull;
    const u32 width = is_doubled ? now.width / 2 : now.width;
    const int upper_height = screens.height() / 2;
    ScreenWorkshop::Dialog dialog(
        {
            .upper = screens.copy(0, 0, screens.width(), upper_height),
            .lower = screens.copy(0, upper_height, upper_height * 4 / 3, upper_height),
            .width = is_upright ? now.height : width,
            .height = is_upright ? width : now.height,
            .pages = Fusion::Pieces::Parse(Settings::values.screen_pieces.GetValue())
                         .value_or(Fusion::Pieces::Pages{}),
            .page = Fusion::Pieces::CurrentPage(),
            .ready = Fusion::Pieces::ReadyFor(game_title_id),
        },
        this);
    const bool is_kept = Popups::Exec(dialog, Popups::Shape::Page) == QDialog::Accepted;
    // The game can have ended meanwhile, or another one can run
    if (!emulation_running || RunningConfigName() != game) {
        return;
    }
    if (is_kept) {
        KeepPieces(game, dialog.Made(), dialog.MadePage());
    }
    if (workshop_has_paused) {
        OnResumeGame(false);
    }
}

void GMainWindow::KeepPieces(const std::string& game, const Fusion::Pieces::Pages& pages,
                             u32 page) {
    auto& values = Settings::values;
    values.screen_pieces.SetGlobal(false);
    values.screen_pieces.SetValue(Fusion::Pieces::ToText(pages));
    if (page < pages.size()) {
        values.layout_option.SetGlobal(false);
        values.layout_option = Settings::LayoutOption::Overlay;
        values.swap_screen.SetGlobal(false);
        values.swap_screen = pages[page].is_lower_big;
        values.hide_overlay = false;
        Fusion::Pieces::ShowPage(page);
    }
    if (emulation_running) {
        SyncMenuUISettings();
        system.ApplySettings();
        UpdateSecondaryWindowVisibility();
        render_window->OnFramebufferSizeChanged();
    }
    if (!game.empty() && !QtConfig::SaveScreensOfGame(game)) {
        Popups::Warning(this, tr("Screen Workshop"),
                        tr("The pieces could not be written to the settings of this game. They "
                           "stay until the game ends. Look for a full disk or a folder that "
                           "cannot be written to."));
    }
}

void GMainWindow::OnReadyPieces() {
    const auto ready = Fusion::Pieces::ReadyFor(game_title_id);
    if (!emulation_running || ready.empty()) {
        return;
    }
    const std::string game = RunningConfigName();
    const auto now = Fusion::Pieces::Parse(Settings::values.screen_pieces.GetValue());
    if (now && !now->empty() && *now != ready &&
        Popups::Question(this, tr("Made for This Game"),
                         tr("This replaces your own pieces for this game. Go on?")) !=
            QMessageBox::Yes) {
        return;
    }
    if (emulation_running && RunningConfigName() == game) {
        KeepPieces(game, ready, 0);
    }
}

void GMainWindow::OfferReadyPieces(u64 title_id) {
    // Once a game has pieces of its own, or "none" as the answer to this question, nobody is asked
    // again. Whoever starts a game from somewhere else does not expect a question, and with a
    // window for each screen there is nothing to offer. An exported game has it in its menu.
    const auto ready = Fusion::Pieces::ReadyFor(title_id);
    if (ready.empty() || starts_with_game || only_game ||
        !Settings::values.screen_pieces.UsingGlobal() ||
        Settings::values.layout_option.GetValue() == Settings::LayoutOption::SeparateWindows ||
        Settings::GetWorkingGraphicsAPI() == Settings::GraphicsAPI::Software) {
        return;
    }
    const auto answer = Popups::Question(
        this, tr("Play on One Screen"),
        tr("We made a screen layout for this game: a large picture, with the most useful parts of "
           "the lower screen on it.\n\nWould you like to use it? You can find it later in View > "
           "Screen Layout > Made for This Game."),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    KeepPieces(game_config_name, answer == QMessageBox::Yes ? ready : Fusion::Pieces::Pages{}, 0);
}
