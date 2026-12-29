// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include <QApplication>
#include <QString>
#include <QVariant>
#include <QWidget>
#include "fusion/launcher/gamepad.h"

class QAbstractButton;
class QComboBox;
class QMainWindow;
class QPixmap;

// What the preview programs share that start the real Fusion3DS with a user folder of its own and
// go through it by themselves. The steps run in a thread of their own, because an open dialog waits
// in a loop of its own. So they get at windows only inside of Do(), Start() and Until().
namespace Driver {

// The program

/// The folder for the pictures. The user folder is `user` in it. Call it before all others.
void SetFolder(const QString& folder);
const QString& Folder();

/// The path of a file with settings, such as qt-config.ini
QString ConfigFile(const char* name);

/// Writes to qt-config.ini, for example {"UI/setup_seen", true}. What is there already stays.
void WriteSettings(std::initializer_list<std::pair<const char*, QVariant>> settings);

/// The settings with which nothing opens at the start and nothing asks at the end
void WriteQuietSettings();

/// Starts Fusion3DS, with a game if one is named, and `steps` in a thread beside it. They have to
/// close the program. Returns what it returned, once both have ended. Works once in a process.
int Launch(char* program, std::function<void()> steps, const QString& game = {});

/// The lines of a file with settings: "Section/name", and the value without quotation marks
using Lines = std::map<std::string, std::string>;
/// Without QSettings, which may still have in mind what is not in the file yet
Lines ReadFile(const QString& path);

// Checks

void Check(bool is_so, const std::string& what);
/// How many were wrong
int Failures();

// Steps

/// Does something in the thread of the windows and waits for it.
void Do(const std::function<void()>& what);

/// For what may open a dialog, and returns only once that is closed.
void Start(std::function<void()> what);

/// Waits up to 15 seconds, and longer if the program is busy. A failure if it does not come.
bool Until(const std::function<bool()>& is_so, const std::string& what);

/// Waits until nothing moves any more.
void Rest();

/// Clicks on the button with this text in a window, which is looked for at that moment.
void Press(std::function<QWidget*()> in, const QString& text);

/// Chooses an entry of the menu bar by the name of its action.
void Trigger(const char* action);

/// The buttons of a controller, as the home screen hands them on
void Pad(std::initializer_list<Fusion::Launcher::Gamepad::Button> buttons);

/// Writes a picture into the folder.
void Save(const QString& name, const std::function<QPixmap()>& take);

// Windows, only for the thread of the windows

QMainWindow* Main();

/// What waits for an answer: a window of its own, or inside the main window
QWidget* Front();

template <typename T>
T* Visible(const QString& name = {}) {
    for (QWidget* const widget : QApplication::allWidgets()) {
        if (auto* const found = qobject_cast<T*>(widget);
            found && found->isVisible() && (name.isEmpty() || found->objectName() == name)) {
            return found;
        }
    }
    return nullptr;
}

/// The visible button with this text. nullptr if there is none.
QAbstractButton* Button(QWidget* in, const QString& text);

/// Selects the entry with this text, as a player does.
void Choose(QComboBox* list, const char* text);

/// Whether a text with these words is to be seen.
bool Says(const QWidget* in, const char* words);

} // namespace Driver
