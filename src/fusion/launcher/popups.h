// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <optional>
#include <QColor>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QPoint>
#include <QString>
#include <QStringList>
#include "fusion/launcher/draw.h"
#include "fusion/launcher/gamepad.h"

class QDialog;
class QMainWindow;
class QWidget;

/// Dialogs, questions and menus that open inside the main window, in the look of the theme. While
/// the application has its own style (without the home screen), all of them are ordinary windows.
namespace Fusion::Launcher::Popups {

enum class Shape {
    Card, ///< As large as the dialog needs to be
    Page, ///< Fills the window, with the title above it
};

/// Stands in for dialog.exec().
int Exec(QDialog& dialog, Shape shape = Shape::Card);

/// Stands in for dialog->show() and raise().
void Show(QDialog* dialog, Shape shape = Shape::Card);

/// Like Show(), but while a game runs the dialog gets a window of its own, to use both.
void ShowBeside(QDialog* dialog, Shape shape = Shape::Card);

/// Like Show(), but not while a game runs: then it waits until the game has ended.
void ShowLater(QDialog* dialog, Shape shape = Shape::Card);

/// For dialogs that show themselves, such as QProgressDialog. Call it before that happens.
void Adopt(QDialog* dialog, Shape shape = Shape::Card);

enum class Kind { Question, Information, Warning, Critical };

/// Returns the number of the button that was pressed. `chosen` is the main one, which has the
/// focus. `escape` is what closing the question means. `picture` stands in for the symbol.
int Ask(QWidget* parent, Kind kind, const QString& title, const QString& text,
        const QStringList& buttons, int chosen = 0, int escape = -1, const QPixmap& picture = {});

/// These stand in for the functions of QMessageBox.
QMessageBox::StandardButton Question(QWidget* parent, const QString& title, const QString& text,
                                     QMessageBox::StandardButtons buttons = {QMessageBox::Yes |
                                                                             QMessageBox::No},
                                     QMessageBox::StandardButton chosen = QMessageBox::NoButton);
QMessageBox::StandardButton Information(QWidget* parent, const QString& title, const QString& text,
                                        QMessageBox::StandardButtons buttons = QMessageBox::Ok,
                                        QMessageBox::StandardButton chosen = QMessageBox::NoButton);
QMessageBox::StandardButton Warning(QWidget* parent, const QString& title, const QString& text,
                                    QMessageBox::StandardButtons buttons = QMessageBox::Ok,
                                    QMessageBox::StandardButton chosen = QMessageBox::NoButton);
QMessageBox::StandardButton Critical(QWidget* parent, const QString& title, const QString& text,
                                     QMessageBox::StandardButtons buttons = QMessageBox::Ok,
                                     QMessageBox::StandardButton chosen = QMessageBox::NoButton);

/// One line of text. Nothing if the player goes back.
std::optional<QString> AskText(QWidget* parent, const QString& title, const QString& label,
                               const QString& text = {}, int max_length = 64);

QString AskPassword(QWidget* parent, const QString& title, const QString& label);

/// Not valid if the player goes back.
QColor AskColor(QWidget* parent, const QColor& color);

/// Shows a menu near this place on the screen. The chosen action has been triggered already.
QAction* ShowMenu(QWidget* parent, QMenu& menu, const QPoint& position);

/// A symbol in the colors of the theme, for a list or a button. None without the home screen.
QIcon Icon(Draw::Glyph glyph);

// For the main window

/// The window that all of this opens in.
void SetMainWindow(QMainWindow* window);
void SetGameRunning(bool running);

/// Call it first when the main window is asked to close. If something waits for an answer, that is
/// closed now and the window later, and this returns true.
bool HoldsClose();

/// Whether the main window is about to close, and only waits until everything in front of it has.
bool IsClosing();

// For the home screen

/// Whether something is open that covers the home screen.
bool IsOpen();

/// Lets the player use what is open with a controller. Returns false if nothing is.
bool HandleButton(Gamepad::Button button);

/// The same for a menu or a list that is open.
bool HandleMenu(Gamepad::Button button);

/// Called when something opens (true) and closes (false).
void SetSounds(std::function<void(bool)> play);

} // namespace Fusion::Launcher::Popups
