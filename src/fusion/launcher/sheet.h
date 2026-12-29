// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include <vector>
#include <QAbstractNativeEventFilter>
#include <QDialog>
#include <QMargins>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QWidget>
#include "fusion/launcher/gamepad.h"
#include "fusion/launcher/popups.h"

class QMainWindow;
class QScrollArea;

namespace Fusion::Launcher {

/// Holds a dialog inside the main window: a card in front of what was there, which gets dark and
/// blurred. It comes and goes together with the dialog, which knows nothing about it.
///
/// While a game runs, its picture is a window of the system that nothing of ours can be painted on.
/// Then the sheet is a window without a frame that lies exactly on the main window.
class Sheet final : public QWidget {
    Q_OBJECT

public:
    Sheet(QMainWindow* main, QDialog* dialog, Popups::Shape shape, bool over_game);
    ~Sheet() override;

    /// How much larger the pages and menus in a window of this size are.
    static double ScaleOf(const QWidget& window);

    QDialog* Dialog() const {
        return dialog;
    }
    bool IsOverGame() const {
        return over_game;
    }
    bool IsOpen() const {
        return open;
    }

    /// Gives the dialog its own window again. It has to be hidden.
    void Release();

    void TakeFocus(Qt::FocusReason reason);
    void MakeBackdrop();
    void FollowMain();
    void Place();
    void HandleButton(Gamepad::Button button);
    /// Closes the dialog. One with several pages has the property "steps_back" and gets the call
    /// StepBack() first, which returns whether there was a page before this one.
    void GoBack();
    /// Alt and a letter. Returns whether something has it.
    bool PressMnemonic(int key);

signals:
    void Opened();
    void Closed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    class Card;

    void Open();
    void Close();
    bool IsFirst() const; ///< Whether there is no other sheet behind it
    double Scale() const;
    void SetTextSize();
    int Margin() const; ///< Around the card
    QSize Room() const; ///< The most that the dialog can get
    QSize WantedSize(int available_width) const;
    QPixmap Below() const;                                    ///< What the sheet covers
    QPixmap Picture() const;                                  ///< The card with the dialog
    std::vector<QWidget*> Targets(const QWidget* from) const; ///< What can get the focus next
    QWidget* Next(QWidget* from, Gamepad::Button direction) const;
    QWidget* NextField(QWidget* from, Gamepad::Button direction) const;
    void Focus(QWidget* widget); ///< And scrolls to it
    void KeepDefault(const QWidget* focus);

    QMainWindow* const main;
    QPointer<QDialog> dialog;
    const Popups::Shape shape;
    const bool over_game;

    QPointer<QWidget> parent_before;
    Qt::WindowFlags flags_before;
    QSize size_before; ///< Only if somebody has set it
    QMargins margins_before;
    QPointer<QWidget> focus_before;
    QPointer<QWidget> first_focus;     ///< What the dialog has chosen itself
    QPointer<QPushButton> main_button; ///< For the Return key

    Card* card = nullptr;
    QScrollArea* area = nullptr;
    QPixmap before;                                        ///< What was there
    QPixmap behind;                                        ///< The same, dark and blurred
    std::unique_ptr<QAbstractNativeEventFilter> title_bar; ///< Only over a game on Windows
    QTimer place_timer;
    double fit = 1; ///< Less if the dialog would be wider than the window
    bool open = false;
};

} // namespace Fusion::Launcher
