// Copyright 2018 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QString>
#include <QVBoxLayout>
#include "citra_qt/applets/mii_selector.h"
#include "citra_qt/popups.h"
#include "common/logging/log.h"
#include "fusion/launcher/mii_grid.h"
#include "fusion/mii/choices.h"

QtMiiSelectorDialog::QtMiiSelectorDialog(QWidget* parent, QtMiiSelector* mii_selector_)
    : QDialog(parent), mii_selector(mii_selector_) {
    using Fusion::Launcher::MiiGrid;
    const auto config = mii_selector->config;
    setWindowTitle(config.title.empty() || config.title.at(0) == '\x0000'
                       ? tr("Who do you want to use?")
                       : QString::fromStdString(config.title));

    const auto choices = Fusion::Miis::ChoicesFor(config);
    std::vector<MiiGrid::Entry> entries;
    for (const auto& choice : choices.list) {
        miis.push_back(choice.mii);
        entries.push_back(
            {choice.mii,
             choice.is_standard ? tr("Standard Mii") : QString::fromStdString(choice.name),
             choice.is_allowed});
    }
    grid = new MiiGrid(std::move(entries), static_cast<int>(choices.first));
    connect(grid, &MiiGrid::Chosen, this, &QDialog::accept);

    auto* const layout = new QVBoxLayout(this);
    layout->addWidget(grid);
    if (config.enable_cancel_button) {
        auto* const buttons = new QDialogButtonBox;
        buttons->addButton(tr(Frontend::MII_BUTTON_CANCEL), QDialogButtonBox::RejectRole);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }
    grid->setFocus();
}

void QtMiiSelectorDialog::reject() {
    // Without a way to cancel, the game gets the marked Mii. That happens if the player closes the
    // main window.
    return_code = mii_selector->config.enable_cancel_button ? 1 : 0;
    QDialog::reject();
}

void QtMiiSelectorDialog::keyPressEvent(QKeyEvent* event) {
    // Some games want an answer
    if (mii_selector->config.enable_cancel_button || !event->matches(QKeySequence::Cancel)) {
        QDialog::keyPressEvent(event);
    }
}

void QtMiiSelectorDialog::HandleButton(Fusion::Launcher::Gamepad::Button button) {
    if (Popups::HandleButton(button)) {
        return;
    }
    // In a window of its own: without the home screen, or with a window for the game
    using enum Fusion::Launcher::Gamepad::Button;
    const auto press = [this](Qt::Key key) {
        QWidget* const focus = focusWidget() ? focusWidget() : grid;
        for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, key, Qt::NoModifier);
            QCoreApplication::sendEvent(focus, &event);
        }
    };
    switch (button) {
    case Up:
        press(Qt::Key_Up);
        break;
    case Down:
        press(Qt::Key_Down);
        break;
    case Left:
        press(Qt::Key_Left);
        break;
    case Right:
        press(Qt::Key_Right);
        break;
    case Confirm:
        press(Qt::Key_Return);
        break;
    case Back:
        close();
        break;
    default:
        break;
    }
}

QtMiiSelector::QtMiiSelector(QWidget& parent_) : parent(parent_) {}

void QtMiiSelector::Setup(const Frontend::MiiSelectorConfig& config) {
    MiiSelector::Setup(config);
    QMetaObject::invokeMethod(this, "OpenDialog", Qt::BlockingQueuedConnection);
    Fusion::Launcher::Gamepad::WaitForRelease();
}

void QtMiiSelector::OpenDialog() {
    QtMiiSelectorDialog dialog(&parent, this);
    dialog.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
                          Qt::WindowSystemMenuHint);
    dialog.setWindowFlag(Qt::WindowCloseButtonHint, config.enable_cancel_button);
    // Also for the window of the game: closing it now would stop the game, which waits for this
    dialog.setWindowModality(Qt::ApplicationModal);
    // While a game runs, the home screen does not listen to the controller.
    using Fusion::Launcher::Gamepad;
    Gamepad gamepad;
    connect(
        &gamepad, &Gamepad::Pressed, &dialog,
        [this, &dialog](Gamepad::Button button) {
            if (button != Gamepad::Button::Back || config.enable_cancel_button) {
                dialog.HandleButton(button);
            }
        },
        Qt::QueuedConnection);
    gamepad.SetActive(true);
    Popups::Exec(dialog);

    const auto index = dialog.grid->Current();
    LOG_INFO(Frontend, "Mii Selector dialog finished (return_code={}, index={})",
             dialog.return_code, index);

    const auto mii_data = dialog.miis.at(index);
    Finalize(dialog.return_code, dialog.return_code == 0 ? std::move(mii_data) : Mii::MiiData{});
}
