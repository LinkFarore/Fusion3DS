// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Starts Fusion3DS with a user folder of its own and goes through the pages with the look of the
// screen by itself: saves pictures of them, and checks what is shown and written. Then it does the
// same with the buttons "Original" and "Enhanced", with the window for the sun, and with the settings
// while a program ends or starts another one, and takes all settings back.
//   fusion_look_preview <new folder> [--themes id,id] [--size 1280x720] [--api 2]
//                       [--programs one.cxi,two.cxi,none.3dsx] [--only sun]
// With the theme "none", it is the program without the home screen.
// The pages in the settings need no program, but the window beside a game does. make_programs.py
// writes three that will do. The first two need an ID each, the third must have none.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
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
#include <QLayout>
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
#include "citra_qt/sun_window.h"
#include "citra_qt/uisettings.h"
#include "common/detached_tasks.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/loader/loader.h"
#include "driver.h"
#include "fusion/gfx/screen_look.h"
#include "fusion/launcher/home_screen.h"
#include "fusion/presets/presets.h"

using namespace std::chrono_literals;
using namespace Driver;
using Fusion::Look::ReadyLooks;
using Fusion::Look::ScreenLook;
using Fusion::Look::SetDriverFailed;
using Fusion::Look::ToText;

namespace {

struct Options {
    QStringList themes{QStringLiteral("white")};
    QStringList programs;
    QSize size{1280, 720};
    int api = 2;
    bool only_sun = false;
} options;

QComboBox* PageList() {
    return Visible<QComboBox>(QStringLiteral("screen_look_combobox"));
}

ScreenLooks::Window* LookWindow() {
    return Visible<ScreenLooks::Window>();
}

/// A button in the window with the sliders
void Press(const QString& text) {
    Driver::Press([] { return LookWindow(); }, text);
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

constexpr const char* DriverProblem = "The graphics driver could not draw a look";

QComboBox* WindowList() {
    return LookWindow()->findChild<QComboBox*>();
}

// The files with the settings

/// The one with the settings of a program
QString FileOf(int program) {
    u64 id = 0;
    QFile file(options.programs[program]);
    file.open(QIODevice::ReadOnly);
    file.seek(0x118);
    file.read(reinterpret_cast<char*>(&id), sizeof(id));
    return ConfigFile(fmt::format("custom/{:016X}.ini", id).c_str());
}

/// The names of the settings that differ, without those that have this in their name
std::string OtherChanges(Lines before, Lines now, std::string_view expected = "screen_look") {
    std::string names;
    before.merge(Lines(now)); // Adds what is new
    for (const auto& [name, value] : before) {
        const auto there = now.find(name);
        const bool same = there != now.end() && there->second == value;
        if (!same && name.find(expected) == std::string::npos) {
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

SunWindow::Window* SunSliders() {
    return Visible<SunWindow::Window>();
}

/// The sun in a file, such as "1 90 -20 130", or "for all games"
std::string SunIn(const QString& path) {
    // Some systems write such numbers in a way that only Qt can read.
    const QSettings file(path, QSettings::IniFormat);
    std::string text;
    int global = 0;
    for (const char* const name : {"sun_shadows", "sun_direction", "sun_height", "sun_darkness"}) {
        const QString key = QStringLiteral("Renderer/") + QString::fromUtf8(name);
        global += file.value(key + QStringLiteral("/use_global"), false).toBool() ? 1 : 0;
        text += (text.empty() ? "" : " ") + file.value(key).toString().toStdString();
    }
    return global == 4 ? "for all games" : global == 0 ? text : "mixed";
}

/// Goes through the window with the sliders for the sun.
void GoBesideTheSun() {
    using Settings::SunShadows;
    const QString all = ConfigFile("qt-config.ini");
    const QString first = FileOf(0);
    auto& values = Settings::values;
    const auto open = [] {
        Trigger("action_Sun_Shadows");
        return Until([] { return SunSliders() != nullptr; }, "the window for the sun");
    };
    const auto closed = [] {
        Until([] { return SunSliders() == nullptr; }, "the window for the sun to close");
    };
    const auto press = [](const char* text) {
        Driver::Press([] { return SunSliders(); }, QString::fromUtf8(text));
    };
    const auto save = [](const QString& name) {
        Rest();
        Save(QStringLiteral("sun-") + name, [] { return SunSliders()->grab(); });
        if (QGuiApplication::platformName() == QStringLiteral("xcb")) {
            Save(QStringLiteral("sun-%1-screen").arg(name),
                 [] { return Main()->screen()->grabWindow(0); });
        }
    };
    const auto choose = [](const char* shadows, const std::array<int, 3>& numbers) {
        Do([&] {
            Choose(SunSliders()->findChild<QComboBox*>(), shadows);
            const auto sliders = SunSliders()->findChildren<QSlider*>();
            for (std::size_t i = 0; i < numbers.size(); ++i) {
                sliders[static_cast<int>(i)]->setValue(numbers[i]);
            }
        });
    };
    const auto says = [](const char* words) {
        return Until([words] { return Says(SunSliders(), words); }, words);
    };
    constexpr Settings::Sun Usual{};
    constexpr Settings::Sun Moved{SunShadows::Strong, 120, -20, 130};

    Do([] {
        Check(!Main()->findChild<QAction*>(QStringLiteral("action_Sun_Shadows"))->isEnabled(),
              "without a game there is no window for the sun");
    });
    if (!Run(0) || !open()) {
        return;
    }
    Lines all_before = ReadFile(all);
    Lines first_before = ReadFile(first);
    Do([&] {
        Check(!Settings::IsTryingSun() && Settings::GetSun() == Usual,
              "opening the window changes nothing");
        for (const QSlider* const slider : SunSliders()->findChildren<QSlider*>()) {
            Check(!slider->isEnabled(), "without shadows the sliders are gray");
        }
    });
    save(QStringLiteral("off"));
    choose("Normal", {0, 0, 100});
    save(QStringLiteral("normal"));
    choose("Strong", {120, -20, 130});
    save(QStringLiteral("moved"));
    Do([&] {
        Check(Settings::GetSun() == Moved, "the sun moves at once");
        Check(values.sun_shadows.GetValue() == SunShadows::Off &&
                  values.sun_direction.GetValue() == 0 && values.sun_height.GetValue() == 0 &&
                  values.sun_darkness.GetValue() == 100,
              "and no setting changes");
    });
    press("Reset");
    Rest();
    Do([&] {
        Check(Settings::GetSun() == Settings::Sun{.shadows = SunShadows::Strong},
              "Reset puts the sliders back and keeps the shadows");
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(SunSliders(), &escape);
    });
    closed();
    Do([&] {
        Check(!Settings::IsTryingSun() && Settings::GetSun() == Usual, "Escape brings back Off");
    });
    Check(ReadFile(all) == all_before && ReadFile(first) == first_before, "nothing was written");

    // What the note says
    open();
    choose("Normal", {0, 0, 100});
    says("The game does not tell where its sun is");
    Trigger("action_Pause");
    says("The game is paused");
    save(QStringLiteral("paused"));
    Trigger("action_Pause");
    says("The game does not tell where its sun is");
    Do([&] { values.antialiasing = Settings::AntiAliasingMethod::MSAAx4; });
    says("anti-aliasing has to be off");
    save(QStringLiteral("anti-aliasing"));
    Do([&] { values.antialiasing = values.antialiasing.GetDefault(); });

    // For one game
    choose("Strong", {120, -20, 130});
    press("Only this game");
    closed();
    Do([&] {
        Check(!Settings::IsTryingSun() && Settings::GetSun() == Moved &&
                  !values.sun_direction.UsingGlobal(),
              "\"Only this game\" keeps the sun");
        Check(values.sun_shadows.GetValue(true) == SunShadows::Off &&
                  values.sun_direction.GetValue(true) == 0,
              "the sun for all games stays");
    });
    Check(SunIn(first) == "2 120 -20 130", "the file of the game has the sun: " + SunIn(first));
    Check(OtherChanges(first_before, ReadFile(first), "sun_").empty(),
          "and nothing else has changed in it");
    Check(ReadFile(all) == all_before, "the file for all games is as before");

    Run(1);
    Do([&] {
        Check(Settings::GetSun() == Usual && values.sun_direction.UsingGlobal(),
              "the next game does not get the sun");
    });
    Run(0);
    Do([&] { Check(Settings::GetSun() == Moved, "the game still has it when it starts again"); });

    // A program without an ID, for all games
    Run(2);
    Do([&] {
        Check(Settings::GetSun() == Usual && values.sun_direction.UsingGlobal(),
              "a program without an ID does not get the sun");
    });
    open();
    Do([] {
        const auto* const button = Button(SunSliders(), QStringLiteral("Only this game"));
        Check(button && !button->isEnabled(), "and cannot have a sun of its own");
    });
    choose("Normal", {300, 10, 80});
    all_before = ReadFile(all);
    press("All games");
    closed();
    Check(SunIn(all) == "1 300 10 80", "\"All games\" writes the sun: " + SunIn(all));
    Check(OtherChanges(all_before, ReadFile(all), "sun_").empty(), "and nothing else");

    // Settings that change meanwhile, and the end of the game
    Run(0);
    Do([&] { Check(Settings::GetSun() == Moved, "a game with a sun of its own keeps that"); });
    open();
    choose("Normal", {10, 0, 100});
    OpenPage();
    ClosePage(true);
    Do([&] {
        Check(SunSliders() && Settings::GetSun().direction == 10,
              "the settings leave the sliders alone if the sun is as before");
    });
    OpenPage(options.programs[0]);
    Do([] { Visible<QComboBox>(QStringLiteral("sun_shadows_combobox"))->setCurrentIndex(0); });
    ClosePage(true);
    closed();
    Do([&] {
        Check(Settings::GetSun() == Settings::Sun{SunShadows::Normal, 300, 10, 80},
              "with \"Use global\" for the shadows, the whole sun is that for all "
              "games");
    });
    Check(SunIn(first) == "for all games", "also in the file of the game");
    open();
    choose("Strong", {200, 0, 100});
    Stop();
    closed();
    Do([&] {
        Check(!Settings::IsTryingSun() && Settings::GetSun().direction == 300,
              "the end of the game closes the window, and the sun is as before");
    });

    // The colors of other themes
    for (const QString& theme : options.themes) {
        Do([&] {
            if (auto* const home = Visible<Fusion::Launcher::HomeScreen>()) {
                home->SetTheme(theme);
                home->Settle();
            }
        });
        Run(1);
        open();
        save(QStringLiteral("theme-") + QString(theme).replace(QLatin1Char('/'), QLatin1Char('_')));
        choose("Off", {0, 0, 100});
        save(QStringLiteral("theme-off-") +
             QString(theme).replace(QLatin1Char('/'), QLatin1Char('_')));
        press("Cancel");
        closed();
        Stop();
    }

    // As before, for what comes after this
    Do([&] {
        values.sun_shadows = SunShadows::Off;
        values.sun_direction = 0;
        values.sun_height = 0;
        values.sun_darkness = 100;
    });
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

/// The buttons "Original" and "Enhanced" in the settings
void GoThroughPresets() {
    using namespace Fusion::Presets;
    using Settings::AntiAliasingMethod;
    auto& values = Settings::values;
    const QString all = ConfigFile("qt-config.ini");
    const auto press = [](const char* name) {
        Do([name] { Visible<QPushButton>(QLatin1String(name))->click(); });
    };
    const auto note = [] {
        const auto* const label = Visible<QLabel>(QStringLiteral("preset_note"));
        return label ? label->text() : QString{};
    };
    const auto save = [](const char* name) {
        Do([] {
            QWidget* const row = Visible<QWidget>(QStringLiteral("widget_presets"));
            for (QWidget* up = row; up; up = up->parentWidget()) {
                if (auto* const area = qobject_cast<QScrollArea*>(up)) {
                    area->ensureWidgetVisible(row);
                }
            }
        });
        SaveFront(QLatin1String(name));
    };
    /// Presses one of them in the settings, and returns the names of the settings that have changed
    const auto choose = [&](const char* name, bool accept) {
        Lines before = ReadFile(all);
        OpenPage();
        press(name);
        ClosePage(accept);
        const Lines now = ReadFile(all);
        std::set<std::string> names;
        before.merge(Lines(now));
        for (const auto& [line, value] : before) {
            const auto there = now.find(line);
            if (there == now.end() || there->second != value) {
                names.insert(line.substr(0, line.find('\\')));
            }
        }
        return names;
    };
    const auto is_set = [](Choice choice, const std::string& what) {
        Do([&] { Check(Current(Global()) == choice, what); });
    };
    const std::set<std::string> six{"Renderer/resolution_factor", "Renderer/smooth_motion",
                                    "Renderer/smooth_models",     "Renderer/ambient_occlusion",
                                    "Renderer/rim_light",         "Renderer/sun_shadows"};
    std::set<std::string> with_watch = six;
    with_watch.insert("UI/watch_speed");

    Stop();
    Do([&] {
        Apply(Original());
        UISettings::values.watch_speed = false;
    });
    OpenPage();
    ClosePage(true); // Writes them
    const Lines fresh = ReadFile(all);

    Check(choose("preset_enhanced", false).empty(), "Enhanced and Cancel change nothing");
    is_set(Choice::Original, "nor in the program");
    Check(choose("preset_enhanced", true) == with_watch, "Enhanced and OK change the six settings");
    is_set(Choice::Enhanced, "all is as Enhanced means it");
    Do([&] {
        Check(values.resolution_factor.GetValue() >= 2,
              fmt::format("with {}x", values.resolution_factor.GetValue()));
        Check(UISettings::values.watch_speed.GetValue(), "and the speed is watched");
    });
    Check(choose("preset_original", true) == with_watch, "Original and OK change them, too");
    is_set(Choice::Original, "all is as Original means it");
    Check(ReadFile(all) == fresh, "and the file is as before");

    // What stays
    for (const u32 resolution : {0U, 10U}) {
        Do([&] { values.resolution_factor = resolution; });
        choose("preset_enhanced", true);
        Do([&] {
            Check(values.resolution_factor.GetValue() == resolution,
                  resolution == 0 ? "\"Auto\" stays" : "a higher resolution stays");
        });
    }
    choose("preset_original", true);

    // Hardware anti-aliasing, which can have come from Azahar
    Do([&] { values.antialiasing = AntiAliasingMethod::MSAAx4; });
    OpenPage();
    press("preset_original");
    Do([&] {
        Check(note().isEmpty(), "Original has nothing to say about anti-aliasing");
        auto* const row = Visible<QWidget>(QStringLiteral("widget_presets"));
        QWidget* const box = row->parentWidget();
        const int width = box->minimumSizeHint().width();
        row->hide();
        box->layout()->activate();
        Check(box->minimumSizeHint().width() == width, "the buttons do not make the page wider");
        row->show();
    });
    save("presets");
    press("preset_enhanced");
    Do([&] {
        Check(note().contains(QStringLiteral("Hardware anti-aliasing was switched off")),
              "Enhanced says that it switches off hardware anti-aliasing");
        auto* const button = Visible<QPushButton>(QStringLiteral("preset_enhanced"));
        Check(button->toolTip().contains(QStringLiteral("x. ")), button->toolTip().toStdString());
    });
    save("presets-antialiasing");
    ClosePage(true);
    Do([&] {
        Check(values.antialiasing.GetValue() == AntiAliasingMethod::None, "and it does so");
        Check(UISettings::values.watch_speed.GetValue(), "the button pressed last counts");
    });
    choose("preset_original", true);

    // While a program with a resolution of its own runs
    if (options.programs.size() == 3 && OpenPage(options.programs[0])) {
        Do([] {
            Check(!Visible<QWidget>(QStringLiteral("widget_presets")),
                  "the properties of one program do not have the buttons");
            Choose(Visible<QComboBox>(QStringLiteral("resolution_factor_combobox")),
                   "3x Native (1200x720)");
        });
        ClosePage(true);
        const Lines own = ReadFile(FileOf(0));
        Run(0);
        OpenPage();
        press("preset_enhanced");
        Do([&] {
            Check(note().contains(QStringLiteral("Settings that the running game has for itself")),
                  "it says that settings of the running game stay");
        });
        save("presets-game");
        ClosePage(true);
        Do([&] {
            Check(values.resolution_factor.GetValue(true) == 1 &&
                      values.resolution_factor.GetValue() == 3,
                  "the resolution of the running program stays, and that of all others");
            Check(values.smooth_motion.GetValue() && values.smooth_models.GetValue() &&
                      Settings::HasSceneEffects(),
                  "the effects are on, also in the running program");
        });
        Stop();
        Check(OtherChanges(own, ReadFile(FileOf(0))).empty(), "its file has not changed");
        choose("preset_original", true);
        is_set(Choice::Original, "Original brings back everything");
    }

    Do([&] { values.graphics_api = Settings::GraphicsAPI::Software; });
    OpenPage();
    Do([] {
        Check(!Visible<QPushButton>(QStringLiteral("preset_enhanced"))->isEnabled() &&
                  Visible<QPushButton>(QStringLiteral("preset_original"))->isEnabled(),
              "the software renderer has no Enhanced");
    });
    ClosePage(false);
    Do([] { Settings::values.graphics_api = static_cast<Settings::GraphicsAPI>(options.api); });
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
    if (!options.only_sun) {
        for (const QString& theme : options.themes) {
            GoThroughPages(theme);
        }
    }
    if (options.programs.size() == 3) {
        GoBesideTheSun();
    }
    if (options.programs.size() == 3 && !options.only_sun) {
        StopAnyTime();
        GoBesideGames();
        GoThroughSettings();
    }
    GoThroughPresets();
    ResetSettings();
}

} // Anonymous namespace

int main(int argc, char** argv) {
    Common::DetachedTasks detached_tasks;
    QString folder;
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
        } else if (text == QStringLiteral("--only")) {
            options.only_sun = value == QStringLiteral("sun");
        } else {
            folder = QDir(text).absolutePath();
            continue;
        }
        ++i;
    }
    if (folder.isEmpty() || QFileInfo::exists(folder + QStringLiteral("/user"))) {
        std::puts("Give the name of a new folder.");
        return 1;
    }
    SetFolder(folder);
    WriteQuietSettings();
    WriteSettings({
        {"Renderer/graphics_api", options.api},
        {"UI/GameList/home_screen", options.themes.front() != QStringLiteral("none")},
    });
    const int result = Launch(argv[0], GoThroughAll);
    detached_tasks.WaitForAllTasks();
    Check(!QFileInfo::exists(ConfigFile("qt-config.ini")) &&
              QDir(ConfigFile("custom")).entryList(QDir::Files).isEmpty(),
          "after \"Reset All Settings\" no settings are left");
    std::printf("%d failed\n", Failures());
    return result != 0 || Failures() != 0;
}
