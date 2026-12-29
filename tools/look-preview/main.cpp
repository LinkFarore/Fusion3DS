// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Starts Fusion3DS with a user folder of its own and goes through the pages with the look of the
// screen by itself: saves pictures of them, and checks what is shown and written. Then it does the
// same with the settings while a program ends or starts another one, and takes all settings back.
//   fusion_look_preview <new folder> [--themes id,id] [--size 1280x720] [--api 2]
//                       [--programs one.cxi,two.cxi,none.3dsx]
// With the theme "none", it is the program without the home screen.
// The pages in the settings need no program, but the window beside a game does. make_programs.py
// writes three that will do. The first two need an ID each, the third must have none.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QTabWidget>
#include <fmt/format.h>
#include "citra_qt/loading_screen.h"
#include "citra_qt/screen_look.h"
#include "common/detached_tasks.h"
#include "common/file_util.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/loader/loader.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/launcher/home_screen.h"
#include "fusion/launcher/popups.h"

int LaunchQtFrontend(int argc, char* argv[]);

using namespace std::chrono_literals;
using Fusion::Look::ReadyLooks;
using Fusion::Look::ScreenLook;
using Fusion::Look::SetDriverFailed;
using Fusion::Look::ToText;

namespace {

struct Options {
    QString folder;
    QStringList themes{QStringLiteral("white")};
    QStringList programs;
    QSize size{1280, 720};
    int api = 2;
} options;

int failures = 0;

void Check(bool is_so, const std::string& what) {
    std::printf("%s %s\n", is_so ? "ok    " : "FAILED", what.c_str());
    std::fflush(stdout);
    failures += !is_so;
}

// All of this runs in a thread of its own, because an open dialog waits in a loop of its own.

void Do(const std::function<void()>& what) {
    QMetaObject::invokeMethod(qApp, what, Qt::BlockingQueuedConnection);
}

/// For what may open a dialog, and returns only once that is closed.
void Start(std::function<void()> what) {
    QMetaObject::invokeMethod(qApp, std::move(what), Qt::QueuedConnection);
}

bool Until(const std::function<bool()>& is_so, const std::string& what) {
    for (int i = 0; i < 300; ++i) {
        bool now = false;
        Do([&] { now = is_so(); });
        if (now) {
            return true;
        }
        std::this_thread::sleep_for(50ms);
    }
    Check(false, "waited for: " + what);
    return false;
}

QMainWindow* Main() {
    for (QWidget* const widget : QApplication::topLevelWidgets()) {
        if (auto* const window = qobject_cast<QMainWindow*>(widget);
            window && window->inherits("GMainWindow")) {
            return window;
        }
    }
    return nullptr;
}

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

QComboBox* PageList() {
    return Visible<QComboBox>(QStringLiteral("screen_look_combobox"));
}

ScreenLooks::Window* LookWindow() {
    return Visible<ScreenLooks::Window>();
}

QAbstractButton* Button(QWidget* in, const QString& text) {
    for (auto* const button : in->findChildren<QAbstractButton*>()) {
        if (button->isVisible() && button->text().remove(QLatin1Char('&')) == text) {
            return button;
        }
    }
    return nullptr;
}

/// What waits for an answer: a window of its own, or inside the main window
QWidget* Front() {
    QWidget* const modal = QApplication::activeModalWidget();
    return modal ? modal : Main();
}

void Press(const QString& text) {
    Start([text] {
        if (auto* const button = Button(LookWindow(), text)) {
            button->click();
        } else {
            Check(false, "there is no button " + text.toStdString());
        }
    });
}

void Trigger(const char* action) {
    Start([action] {
        if (auto* const found = Main()->findChild<QAction*>(QLatin1String(action))) {
            found->trigger();
        }
    });
}

void Rest() {
    std::this_thread::sleep_for(450ms); // Until nothing moves any more
}

void Save(const QString& name, const std::function<QPixmap()>& take) {
    Rest();
    Do([&] {
        const QString file = options.folder + QLatin1Char('/') + name + QStringLiteral(".png");
        Check(take().save(file), file.toStdString());
    });
}

/// The window that has the page or the look in it: the main window, unless there are no themes
void SaveFront(const QString& name) {
    Save(name, [] {
        QWidget* const page = PageList();
        return (LookWindow() ? LookWindow() : page)->window()->grab();
    });
}

std::string Shown() {
    return ToText(Fusion::Look::Shown());
}

const ScreenLook& Ready(std::string_view name) {
    return std::ranges::find(ReadyLooks, name, &Fusion::Look::ReadyLook::name)->look;
}

/// Selects the entry with this text, as a player does.
void Choose(QComboBox* list, const char* text) {
    list->setCurrentIndex(list->findText(QString::fromUtf8(text)));
    emit list->activated(list->currentIndex());
}

constexpr const char* DriverProblem = "The graphics driver could not draw a look";

/// Whether a text with these words is to be seen.
bool Says(const QWidget* in, const char* words) {
    const auto labels = in->findChildren<QLabel*>();
    return std::ranges::any_of(labels, [words](const QLabel* label) {
        return label->isVisible() && label->text().contains(QLatin1String(words));
    });
}

QComboBox* WindowList() {
    return LookWindow()->findChild<QComboBox*>();
}

// The files with the settings

using Lines = std::map<std::string, std::string>;

QString ConfigFile(const char* name) {
    return options.folder + QStringLiteral("/user/config/") + QLatin1String(name);
}

/// The one with the settings of a program
QString FileOf(int program) {
    u64 id = 0;
    QFile file(options.programs[program]);
    file.open(QIODevice::ReadOnly);
    file.seek(0x118);
    file.read(reinterpret_cast<char*>(&id), sizeof(id));
    return ConfigFile(fmt::format("custom/{:016X}.ini", id).c_str());
}

/// Without QSettings, which may still have in mind what is not in the file yet
Lines ReadFile(const QString& path) {
    Lines lines;
    std::ifstream file(path.toStdString());
    std::string line, section;
    while (std::getline(file, line)) {
        if (line.starts_with('[')) {
            section = line.substr(1, line.find(']') - 1) + '/';
        } else if (const auto middle = line.find('='); middle != std::string::npos) {
            std::string value = line.substr(middle + 1);
            std::erase(value, '"');
            lines[section + line.substr(0, middle)] = value;
        }
    }
    return lines;
}

/// The names of the settings that differ, without those about the look
std::string OtherChanges(Lines before, Lines now) {
    std::string names;
    before.merge(Lines(now)); // Adds what is new
    for (const auto& [name, value] : before) {
        const auto there = now.find(name);
        const bool same = there != now.end() && there->second == value;
        if (!same && name.find("screen_look") == std::string::npos) {
            names += name + ' ';
        }
    }
    return names;
}

std::string LookIn(const Lines& lines) {
    const auto value = lines.find("Renderer/screen_look");
    const auto global = lines.find("Renderer/screen_look\\use_global");
    if (global != lines.end() && global->second == "true") {
        return "for all games";
    }
    return value == lines.end() ? "none" : value->second;
}

// What is gone through

/// Opens the page "Enhancements" in the settings (or in the properties of a program).
bool OpenPage(const QString& program = {}) {
    if (program.isEmpty()) {
        Trigger("action_Configure");
    } else {
        Start([program] {
            QMetaObject::invokeMethod(Main(), "OnGameListOpenPerGameProperties",
                                      Q_ARG(QString, program));
        });
    }
    if (!Until([] { return Visible<QTabWidget>(QStringLiteral("tabWidget")) != nullptr; },
               "the settings")) {
        return false;
    }
    Rest();
    Do([] {
        if (auto* const list = Visible<QListWidget>(QStringLiteral("selectorList"))) {
            list->setCurrentRow(2);
        }
        auto* const tabs = Visible<QTabWidget>(QStringLiteral("tabWidget"));
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->tabText(i) == QStringLiteral("Enhancements")) {
                tabs->setCurrentIndex(i);
            }
        }
    });
    return Until([] { return PageList() != nullptr; }, "the page");
}

/// Scrolls the page to the row with the look.
void ShowRow() {
    Rest();
    Do([] {
        QWidget* widget = PageList();
        QWidget* const row = widget->parentWidget();
        while (widget && !qobject_cast<QScrollArea*>(widget)) {
            widget = widget->parentWidget();
        }
        if (auto* const area = qobject_cast<QScrollArea*>(widget)) {
            area->ensureWidgetVisible(row, 0, area->height() / 3);
        }
    });
}

void ClosePage(bool accept) {
    Start([accept] {
        for (auto* const dialog : Main()->findChildren<QDialog*>()) {
            if (dialog->isVisible() &&
                (dialog->inherits("ConfigureDialog") || dialog->inherits("ConfigurePerGame"))) {
                accept ? dialog->accept() : dialog->reject();
                return;
            }
        }
    });
    Until([] { return PageList() == nullptr; }, "the settings to close");
    Rest();
}

/// The buttons of a controller, as the home screen hands them on
void Pad(std::initializer_list<Fusion::Launcher::Gamepad::Button> buttons) {
    for (const auto button : buttons) {
        Start([button] { Fusion::Launcher::Popups::HandleButton(button); });
        std::this_thread::sleep_for(120ms);
    }
}

/// Whether a controller gets to everything in the window.
void CheckReach() {
    using enum Fusion::Launcher::Gamepad::Button;
    std::set<QWidget*> reached;
    bool is_button = false;
    const auto look = [&] {
        Do([&] {
            QWidget* const focus = QApplication::focusWidget();
            reached.insert(focus);
            is_button = qobject_cast<QAbstractButton*>(focus);
        });
    };
    look();
    for (int i = 0; i < 16; ++i) {
        Pad({Down});
        look();
        if (is_button) {
            for (const auto side : {Right, Right, Left, Left}) {
                Pad({side});
                look();
            }
        }
    }
    Do([&] {
        std::string missing;
        for (QWidget* const widget : LookWindow()->findChildren<QWidget*>()) {
            if (widget->isVisible() && widget->isEnabled() && !reached.contains(widget) &&
                (qobject_cast<QComboBox*>(widget) || qobject_cast<QSlider*>(widget) ||
                 qobject_cast<QPushButton*>(widget))) {
                const auto* const button = qobject_cast<QPushButton*>(widget);
                missing += ' ' + (button ? button->text() : widget->accessibleName()).toStdString();
            }
        }
        Check(missing.empty(), "a controller gets to everything" + missing);
    });
}

void GoThroughPages(const QString& theme) {
    const QString prefix = QStringLiteral("%1-%2-")
                               .arg(QString(theme).replace(QLatin1Char('/'), QLatin1Char('_')))
                               .arg(options.size.width());
    Do([&] {
        if (auto* const home = Visible<Fusion::Launcher::HomeScreen>()) {
            home->SetTheme(theme);
            home->Settle();
        }
    });
    const Lines before = ReadFile(ConfigFile("qt-config.ini"));
    if (!OpenPage()) {
        return;
    }
    Do([] { Choose(PageList(), "CRT"); });
    ShowRow();
    SaveFront(prefix + QStringLiteral("page"));

    using enum Fusion::Launcher::Gamepad::Button;
    const bool has_pad = theme != QStringLiteral("none"); // It is read by the home screen
    if (has_pad) {
        Do([] {
            Main()->activateWindow();
            PageList()->setFocus();
        });
        Pad({Down, Confirm}); // To "Adjust..."
    } else {
        Start([] { Button(PageList()->window(), QStringLiteral("Adjust..."))->click(); });
    }
    if (!Until([] { return LookWindow() != nullptr; }, "the window for the sliders")) {
        ClosePage(false);
        return;
    }
    SaveFront(prefix + QStringLiteral("crt"));
    Do([] { Choose(WindowList(), "3DS panel"); });
    SaveFront(prefix + QStringLiteral("panel"));
    if (has_pad) {
        CheckReach();
    }
    Do([] {
        LookWindow()->findChildren<QSlider*>().front()->setValue(40);
        Check(WindowList()->currentText() == QStringLiteral("Your own"),
              "a moved slider makes it the player's own look");
    });
    Press(QStringLiteral("Copy as text"));
    SaveFront(prefix + QStringLiteral("own"));
    Do([] {
        const std::string own = ToText(LookWindow()->GetLook());
        QClipboard* const clipboard = QGuiApplication::clipboard();
        Check(clipboard->text().toStdString() == own, "the text of the look was copied");
        Choose(WindowList(), "Vivid");
        Button(LookWindow(), QStringLiteral("Paste text"))->click();
        Check(ToText(LookWindow()->GetLook()) == own, "and brings it back when it is pasted");
        clipboard->setText(QStringLiteral("Hello"));
        Button(LookWindow(), QStringLiteral("Paste text"))->click();
        Check(ToText(LookWindow()->GetLook()) == own, "a text without a look changes nothing");
    });
    SaveFront(prefix + QStringLiteral("no-text"));
    if (has_pad) {
        Pad({Back});
    } else {
        Press(QStringLiteral("Cancel"));
    }
    Until([] { return LookWindow() == nullptr; }, "the window to close");
    Do([] {
        Check(PageList()->currentText() == QStringLiteral("CRT"), "Cancel keeps the look before");
        Check(Shown() == "off", "a look in the settings is not shown before OK");
    });
    ClosePage(false);
    Do([] { Check(Shown() == "off", "nor after Cancel in the settings"); });
    Check(OtherChanges(before, ReadFile(ConfigFile("qt-config.ini"))).empty(),
          "no setting has changed");
}

bool IsRunning() {
    return Core::System::GetInstance().IsPoweredOn() &&
           !Main()->findChild<LoadingScreen*>()->isVisible() &&
           Main()->findChild<QAction*>(QStringLiteral("action_Screen_Look"))->isEnabled();
}

bool Run(int program) {
    const auto started = std::make_shared<bool>(false);
    Start([started, path = options.programs[program]] {
        QMetaObject::invokeMethod(Main(), "OnGameListLoadFile", Q_ARG(QString, path));
        *started = true;
    });
    return Until(
        [started] {
            // Whether the one before may be stopped
            if (auto* const yes = Button(Main(), QStringLiteral("Yes"))) {
                Start([yes = QPointer{yes}] {
                    if (yes) {
                        yes->click();
                    }
                });
            }
            return *started && IsRunning();
        },
        "the program to run");
}

void Stop() {
    Trigger("action_Stop");
    Until([] { return !Core::System::GetInstance().IsPoweredOn(); }, "the program to stop");
}

/// Stops a program at many moments while it starts. Its thread and the window must never wait for
/// each other then, so nothing here waits for the window without an end.
void StopAnyTime() {
    for (int i = 0; i < 60; ++i) {
        const auto stopped = std::make_shared<std::atomic<bool>>(false);
        Start([] {
            QMetaObject::invokeMethod(Main(), "OnGameListLoadFile",
                                      Q_ARG(QString, options.programs[0]));
        });
        std::this_thread::sleep_for(i * 5ms);
        Start([stopped] {
            Main()->findChild<QAction*>(QStringLiteral("action_Stop"))->trigger();
            *stopped = true;
        });
        for (int waited = 0; waited < 300 && !*stopped; ++waited) {
            std::this_thread::sleep_for(50ms);
        }
        if (!*stopped) {
            Check(false, fmt::format("stopping a program {} ms after its start freezes", i * 5));
            std::_Exit(1);
        }
    }
    Check(true, "a program can be stopped at any moment while it starts");
    Stop();
}

bool OpenWindow() {
    Trigger("action_Screen_Look");
    return Until([] { return LookWindow() != nullptr; }, "the window beside the game");
}

void AwaitClosed() {
    Until([] { return LookWindow() == nullptr; }, "the window to close");
}

void SaveWindow(const char* name) {
    Save(QStringLiteral("game-") + QLatin1String(name), [] { return LookWindow()->grab(); });
    if (QGuiApplication::platformName() == QStringLiteral("xcb")) {
        Save(QStringLiteral("game-%1-screen").arg(QLatin1String(name)),
             [] { return Main()->screen()->grabWindow(0); });
    }
}

void GoBesideGames() {
    const QString all = ConfigFile("qt-config.ini");
    const QString first = FileOf(0), second = FileOf(1);
    const auto& setting = Settings::values.screen_look;
    const auto crt = ToText(Ready("CRT")), lcd = ToText(Ready("LCD grid"));

    // Trying a look, and Cancel
    if (!Run(0) || !OpenWindow()) {
        return;
    }
    Lines all_before = ReadFile(all);
    const Lines first_before = ReadFile(first);
    Do([] { Choose(WindowList(), "CRT"); });
    SaveWindow("crt");
    Do([&] {
        Check(Shown() == crt, "a look is shown as soon as it is chosen");
        Check(setting.GetValue() == "off", "the setting stays until the look is kept");
        Core::System::GetInstance().ApplySettings();
        Check(Shown() == crt, "it stays when settings are applied");
        for (QSlider* const slider : LookWindow()->findChildren<QSlider*>()) {
            if (slider->isVisible()) {
                slider->setValue(slider->maximum());
                break;
            }
        }
        Check(Shown() != crt && Shown() != "off", "a slider shows at once: " + Shown());
    });
    Press(QStringLiteral("Reset"));
    Rest();
    Do([&] { Check(Shown() == crt, "Reset puts the sliders back"); });
    Do([] {
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(LookWindow(), &escape);
    });
    AwaitClosed();
    Do([&] { Check(Shown() == "off" && setting.GetValue() == "off", "Escape brings back Off"); });
    Check(ReadFile(all) == all_before && ReadFile(first) == first_before, "nothing was written");

    // For one game
    OpenWindow();
    Do([] { Choose(WindowList(), "LCD grid"); });
    Press(QStringLiteral("Only this game"));
    AwaitClosed();
    Do([&] {
        Check(Shown() == lcd && setting.GetValue() == lcd && !setting.UsingGlobal(),
              "\"Only this game\" keeps the look");
        Check(setting.GetValue(true) == "off", "the look for all games stays Off");
    });
    Check(LookIn(ReadFile(first)) == lcd, "the file of the game has the look");
    Check(OtherChanges(first_before, ReadFile(first)).empty(),
          "and nothing else has changed in it");
    Check(ReadFile(all) == all_before, "the file for all games is as before");

    // The next programs, started while the one before still runs
    Run(1);
    Do([&] {
        Check(Shown() == "off" && setting.UsingGlobal(), "the next game does not get the look");
    });
    Check(LookIn(ReadFile(second)) == "none" || LookIn(ReadFile(second)) == "for all games",
          "nor does its file");
    Run(0);
    Do([&] { Check(Shown() == lcd, "the game still has it when it starts again"); });
    Run(2);
    Do([&] {
        Check(Shown() == "off" && setting.UsingGlobal(), "a program without an ID does not get it");
    });
    OpenWindow();
    Do([] {
        const auto* const button = Button(LookWindow(), QStringLiteral("Only this game"));
        Check(button && !button->isEnabled(), "and cannot have a look of its own");
        Choose(WindowList(), "Vivid");
    });
    SaveWindow("without-id");
    all_before = ReadFile(all);
    Press(QStringLiteral("All games"));
    AwaitClosed();
    Check(LookIn(ReadFile(all)) == ToText(Ready("Vivid")), "\"All games\" writes the look");
    Check(OtherChanges(all_before, ReadFile(all)).empty(), "and nothing else into that file");

    // For all games, while the game has a look of its own
    Run(0);
    Do([&] { Check(Shown() == lcd, "a game with a look of its own keeps that"); });
    OpenWindow();
    Do([] { Choose(WindowList(), "CRT"); });
    Press(QStringLiteral("All games"));
    AwaitClosed();
    Do([&] {
        Check(Shown() == crt && setting.UsingGlobal(), "\"All games\" is for this one, too");
    });
    Check(LookIn(ReadFile(first)) == "for all games", "its file has no look of its own any more");
    Check(LookIn(ReadFile(all)) == crt, "the file for all games has the look");

    // The hotkey
    const auto next = [] { Do([] { QMetaObject::invokeMethod(Main(), "OnNextScreenLook"); }); };
    next();
    Do([&] {
        Check(Shown() == ToText(Ready("Sharp pixels")) && setting.GetValue() == crt,
              "the hotkey shows the next look and keeps nothing");
    });
    OpenWindow();
    Do([] {
        Check(WindowList()->currentText() == QStringLiteral("Sharp pixels"),
              "the window starts with what is shown");
        Choose(WindowList(), "Vivid");
    });
    Press(QStringLiteral("Cancel"));
    AwaitClosed();
    Do([] {
        Check(Shown() == ToText(Ready("Sharp pixels")), "Cancel goes back to the hotkey's look");
    });
    Stop();
    Do([&] { Check(Shown() == crt, "after the game, the kept look is there again"); });

    // With too little room, and closed by the end of the game
    Do([] { Main()->resize(400, 420); });
    Run(1);
    OpenWindow();
    Do([] { Choose(WindowList(), "3DS panel"); });
    SaveWindow("small");
    const auto says_too_small = [] { return Says(LookWindow(), "The picture is too small"); };
    Do([&] {
        Check(says_too_small(), "it says that the picture is too small");
        SetDriverFailed(true);
    });
    if (Until([] { return Says(LookWindow(), DriverProblem); }, "the message about the driver")) {
        Check(true, "it says that the driver could not draw a look");
    }
    SaveWindow("driver");
    Do([&] {
        SetDriverFailed(false);
        Check(Shown() == ToText(Ready("3DS panel")), "and the look stays chosen");
        Choose(WindowList(), "LCD grid");
        Main()->resize(1600, 1000);
    });
    Trigger("action_Screen_Layout_Single_Screen");
    if (Until([&] { return !says_too_small(); }, "enough room for the grid")) {
        Check(true, "it does not say so with one screen in a large window");
    }
    Stop();
    AwaitClosed();
    Do([&] { Check(Shown() == crt, "the end of the game closes the window, too"); });
    Do([] { Main()->resize(options.size); });

    // The page of one program
    Lines before = ReadFile(all);
    if (!OpenPage(options.programs[1])) {
        return;
    }
    ShowRow();
    SaveFront(QStringLiteral("program-global"));
    Do([] { Choose(PageList(), "Black and white"); });
    SaveFront(QStringLiteral("program-own"));
    ClosePage(true);
    Check(LookIn(ReadFile(second)) == ToText(Ready("Black and white")),
          "the properties write a look for one program");
    Check(LookIn(ReadFile(all)) == LookIn(before), "and not for the others");
    Do([&] {
        Check(setting.GetValue() == crt && setting.UsingGlobal(), "nor is it chosen for them now");
    });
    if (OpenPage(options.programs[1])) {
        Do([] {
            Check(PageList()->currentText() == QStringLiteral("Black and white"),
                  "it is selected when they open again");
            PageList()->setCurrentIndex(0);
        });
        ClosePage(true);
        Check(LookIn(ReadFile(second)) == "for all games", "the first entry takes it away again");
    }

    // The page for all programs
    before = ReadFile(all);
    if (OpenPage()) {
        Do([] {
            Check(!Says(PageList()->window(), DriverProblem), "all is well with the driver");
            SetDriverFailed(true);
            Choose(PageList(), "3DS colors");
            Check(Says(PageList()->window(), DriverProblem),
                  "the settings say that the driver could not draw a look");
        });
        SaveFront(QStringLiteral("program-driver"));
        Do([] { SetDriverFailed(false); });
        ClosePage(true);
        Do([] { Check(Shown() == ToText(Ready("3DS colors")), "OK in the settings shows it"); });
        Check(LookIn(ReadFile(all)) == ToText(Ready("3DS colors")), "and writes it");
    }
}

/// The settings while a game with settings of its own runs, ends or starts another one
void GoThroughSettings() {
    using Settings::values;
    const QString all = ConfigFile("qt-config.ini");
    const QString first = FileOf(0), second = FileOf(1);
    auto& system = Core::System::GetInstance();
    const auto action = [](const char* name) {
        return Main()->findChild<QAction*>(QLatin1String(name));
    };
    const auto swaps = [&] { return action("action_Screen_Layout_Swap_Screens"); };
    const auto end = [&] {
        Do([&] { system.RequestShutdown(); });
        Until([&] { return !action("action_Stop")->isEnabled(); }, "the program to end by itself");
    };
    const auto resolution = [] { // For all games, and the one that is used
        return std::pair{values.resolution_factor.GetValue(true),
                         values.resolution_factor.GetValue()};
    };
    using Pair = std::pair<u32, u32>;

    Stop();
    if (!OpenPage(options.programs[0])) {
        return;
    }
    Do([] {
        Choose(Visible<QComboBox>(QStringLiteral("resolution_factor_combobox")),
               "4x Native (1600x960)");
        Choose(PageList(), "CRT");
        auto* const tabs = Visible<QTabWidget>(QStringLiteral("tabWidget"));
        tabs->findChild<QCheckBox*>(QStringLiteral("toggle_swap_screen"))->click();
    });
    ClosePage(true);
    Do([&] { Check(resolution() == Pair{1, 1}, "without a game, nothing is used from its page"); });

    // The game ends while the settings are open
    for (const bool accept : {true, false}) {
        const std::string how = accept ? "OK: " : "Cancel: ";
        Run(0);
        Do([&] {
            Check(resolution() == Pair{1, 4}, how + "the game has a resolution of its own");
            Check(values.swap_screen.GetValue() && swaps()->isChecked(),
                  how + "and a layout, which the menu shows");
        });
        const Lines before = ReadFile(all);
        OpenPage();
        end();
        Do([&] {
            Choose(Visible<QComboBox>(QStringLiteral("texture_filter_combobox")), "Bicubic");
        });
        ClosePage(accept);
        Do([&] {
            Check(resolution() == Pair{1, 1}, how + "its resolution does not get to all games");
            Check(values.screen_look.UsingGlobal(), how + "nor does its look");
            Check(!swaps()->isChecked(), how + "nor its layout into the menu");
            Check((values.texture_filter.GetValue() == Settings::TextureFilter::Bicubic) == accept,
                  how + "what was changed is used only after OK");
            values.texture_filter = Settings::TextureFilter::NoFilter;
        });
        const Lines now = ReadFile(all);
        Check(LookIn(now) == LookIn(before) &&
                  now.at("Renderer/resolution_factor") == before.at("Renderer/resolution_factor"),
              how + "and nothing of it is written");
    }

    // A game that is chosen meanwhile, as from the Finder
    for (const bool accept : {true, false}) {
        const std::string how = accept ? "OK: " : "Cancel: ";
        OpenPage();
        Do([] {
            QMetaObject::invokeMethod(Main(), "OnGameListLoadFile",
                                      Q_ARG(QString, options.programs[1]));
        });
        std::this_thread::sleep_for(1s);
        Do([&] { Check(!system.IsPoweredOn(), how + "no other game starts behind the settings"); });
        ClosePage(accept);
        Until([&] { return IsRunning(); }, "it to start after them");
        Stop();
    }

    // The same for the properties of the game
    Run(0);
    const Lines own = ReadFile(first);
    OpenPage(options.programs[0]);
    end();
    ClosePage(true);
    Do([&] { Check(resolution() == Pair{1, 1}, "nothing stays after its properties"); });
    Check(OtherChanges(own, ReadFile(first)).empty() && LookIn(own) == LookIn(ReadFile(first)),
          "and its file keeps everything");

    // The menu, and the properties of another game
    Run(0);
    Do([&] {
        const bool before = values.swap_screen.GetValue();
        swaps()->trigger();
        Check(values.swap_screen.GetValue() != before, "the first press swaps the screens");
    });
    Start([] {
        QMetaObject::invokeMethod(Main(), "OnGameListOpenPerGameProperties",
                                  Q_ARG(QString, options.programs[1]));
    });
    if (Until([] { return Button(Front(), QStringLiteral("OK")); }, "an answer")) {
        Do([&] {
            Check(!PageList() && resolution() == Pair{1, 4},
                  "the properties of another game leave the running one alone");
        });
        Start([] { Button(Front(), QStringLiteral("OK"))->click(); });
        Until([] { return !Button(Front(), QStringLiteral("OK")); }, "the message to close");
    }

    // A look that is chosen in the settings after the hotkey has shown another one
    Run(1);
    for (const char* const look : {"Vivid", "Vivid", "Off"}) {
        Do([] { QMetaObject::invokeMethod(Main(), "OnNextScreenLook"); });
        OpenPage();
        Do([look] { Choose(PageList(), look); });
        ClosePage(true);
        Do([look] { Check(Shown() == ToText(Ready(look)), std::string("OK shows ") + look); });
    }

    // A program that starts another one
    Run(0);
    const Lines first_before = ReadFile(first);
    Do([&] { system.RequestReset(options.programs[1].toStdString()); });
    Until(
        [&] {
            u64 now = 0;
            return system.IsPoweredOn() &&
                   system.GetAppLoader().ReadProgramId(now) == Loader::ResultStatus::Success &&
                   ConfigFile(fmt::format("custom/{:016X}.ini", now).c_str()) == second;
        },
        "the other program");
    OpenWindow();
    Do([] { Choose(WindowList(), "Black and white"); });
    Press(QStringLiteral("Only this game"));
    AwaitClosed();
    Check(LookIn(ReadFile(second)) == ToText(Ready("Black and white")),
          "\"Only this game\" is the one that runs now");
    Check(ReadFile(first) == first_before, "not the one that has started it");
    Stop();
}

/// Ends the program by "Reset All Settings". main() looks whether the files are gone.
void ResetSettings() {
    if (!OpenPage()) {
        Start([] { Main()->close(); });
        return;
    }
    Start([] {
        QWidget* const page = Visible<QTabWidget>(QStringLiteral("tabWidget"))->window();
        page->findChild<QAbstractButton*>(QStringLiteral("button_reset_defaults"))->click();
    });
    Until([] { return Button(Front(), QStringLiteral("Yes")) != nullptr; }, "the question");
    Start([] { Button(Front(), QStringLiteral("Yes"))->click(); });
}

void GoThroughAll() {
    Until([] { return Main() && Main()->isVisible(); }, "the main window");
    std::this_thread::sleep_for(1500ms);
    Do([] { Main()->resize(options.size); });
    for (const QString& theme : options.themes) {
        GoThroughPages(theme);
    }
    if (options.programs.size() == 3) {
        StopAnyTime();
        GoBesideGames();
        GoThroughSettings();
    }
    ResetSettings();
}

std::optional<std::thread> driver;

void StartDriver() {
    driver.emplace(GoThroughAll);
}

} // Anonymous namespace

Q_COREAPP_STARTUP_FUNCTION(StartDriver)

int main(int argc, char** argv) {
    Common::DetachedTasks detached_tasks;
    for (int i = 1; i < argc; ++i) {
        const QString text = QString::fromLocal8Bit(argv[i]);
        const QString value = i + 1 < argc ? QString::fromLocal8Bit(argv[i + 1]) : QString{};
        if (text == QStringLiteral("--themes")) {
            options.themes = value.split(QLatin1Char(','), Qt::SkipEmptyParts);
        } else if (text == QStringLiteral("--programs")) {
            for (const QString& program : value.split(QLatin1Char(','))) {
                options.programs << QFileInfo(program).absoluteFilePath();
            }
        } else if (text == QStringLiteral("--size")) {
            const QStringList parts = value.split(QLatin1Char('x'));
            options.size = {parts.value(0).toInt(), parts.value(1).toInt()};
        } else if (text == QStringLiteral("--api")) {
            options.api = value.toInt();
        } else {
            options.folder = QDir(text).absolutePath();
            continue;
        }
        ++i;
    }
    if (options.folder.isEmpty() || QFileInfo::exists(options.folder + QStringLiteral("/user"))) {
        std::puts("Give the name of a new folder.");
        return 1;
    }
    FileUtil::SetUserPath(options.folder.toStdString() + "/user/");
    QDir().mkpath(ConfigFile(""));
    {
        QSettings file(ConfigFile("qt-config.ini"), QSettings::IniFormat);
        file.setValue(QStringLiteral("Renderer/graphics_api"), options.api);
        file.setValue(QStringLiteral("UI/GameList/home_screen"),
                      options.themes.front() != QStringLiteral("none"));
        file.setValue(QStringLiteral("UI/confirmClose"), false);
        file.setValue(QStringLiteral("UI/firstStart"), false);
        file.setValue(QStringLiteral("UI/pauseWhenInBackground"), false);
    }
    const int result = LaunchQtFrontend(1, argv);
    driver->join();
    detached_tasks.WaitForAllTasks();
    Check(!QFileInfo::exists(ConfigFile("qt-config.ini")) &&
              QDir(ConfigFile("custom")).entryList(QDir::Files).isEmpty(),
          "after \"Reset All Settings\" no settings are left");
    std::printf("%d failed\n", failures);
    return result != 0 || failures != 0;
}
