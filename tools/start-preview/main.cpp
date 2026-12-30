// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Starts Fusion3DS again and again, each time as another kind of player:
// somebody new, somebody who had a beta, somebody who starts a game. Checks
// what opens by itself, what is remembered of it, that every button of the page
// "What's new" leads to its place, and what the page for a new version does.
//   fusion_start_preview <new folder> [--programs one.cxi,two.cxi,none.3dsx]
//   [--cases new,beta]
//                        [--api 2] [--pictures]
// The programs are those of look-preview/make_programs.py. Without them, the
// cases with a game are left out. With --pictures, it only saves pictures of
// the page "What's new" in all themes and three sizes. The case update-pictures
// does so with the page for a new version.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabWidget>
#include "citra_qt/loading_screen.h"
#include "citra_qt/uisettings.h"
#include "common/detached_tasks.h"
#include "core/core.h"
#include "driver.h"
#include "fusion/launcher/home_screen.h"
#include "fusion/launcher/popups.h"
#include "fusion/launcher/theme.h"
#include "fusion/news/entries.h"
#include "fusion/news/news.h"
#include "steps.h"

using namespace std::chrono_literals;
using namespace Driver;
using Fusion::News::Target;

namespace {

struct Options {
    QStringList programs;
    QStringList cases;
    int api = 2;
    bool pictures = false;
} options;

// What is open

/// The page "What's new"
QDialog* News() {
    for (QWidget* const widget : QApplication::allWidgets()) {
        if (widget->inherits("WhatsNewDialog") && widget->isVisible()) {
            return static_cast<QDialog*>(widget);
        }
    }
    return nullptr;
}

constexpr const char* FirstStepsName = "Fusion::Guide::Window";

/// The visible dialog of this class
QWidget* Window(const char* name) {
    for (QWidget* const widget : QApplication::allWidgets()) {
        if (widget->inherits(name) && widget->isVisible()) {
            return widget;
        }
    }
    return nullptr;
}

bool IsAnythingOpen() {
    return Fusion::Launcher::Popups::IsOpen() || QApplication::activeModalWidget();
}

bool IsOver(const char* words) {
    return IsAnythingOpen() && Says(Front(), words);
}

bool IsRunning() {
    return Core::System::GetInstance().IsPoweredOn() &&
           !Main()->findChild<LoadingScreen*>()->isVisible();
}

QAction* Action(const char* name) {
    return Main()->findChild<QAction*>(QLatin1String(name));
}

} // Anonymous namespace

// Steps that several cases share

void AwaitMain() {
    Until([] { return Main() && Main()->isVisible(); }, "the main window");
    std::this_thread::sleep_for(1500ms);
    Do([] {
        Main()->activateWindow(); // Nothing else does it without a window manager
        Main()->resize(1280, 720);
    });
}

/// As with the X of the window. A key and the mouse buttons still reach the picture of the game.
void CloseProgram() {
    Start([] {
        if (!Main()->close()) {
            return;
        }
        for (QWidget* const picture : Main()->findChildren<QWidget*>()) {
            if (!picture->inherits("GRenderWindow")) {
                continue;
            }
            for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
                QKeyEvent event(type, Qt::Key_A, Qt::NoModifier);
                QCoreApplication::sendEvent(picture, &event);
            }
            for (const Qt::MouseButton button : {Qt::RightButton, Qt::MiddleButton}) {
                for (const QEvent::Type type :
                     {QEvent::MouseButtonPress, QEvent::MouseMove, QEvent::MouseButtonRelease}) {
                    QMouseEvent event(type, {1, 1}, {1, 1}, button, button, Qt::NoModifier);
                    QCoreApplication::sendEvent(picture, &event);
                }
            }
        }
    });
}

void AwaitGame() {
    Until([] { return Main() && Main()->isVisible() && IsRunning(); }, "the program to run");
}

void SendFile() {
    Start([] { QCoreApplication::postEvent(qApp, new QFileOpenEvent(options.programs.back())); });
}

namespace {

void AwaitNews() {
    if (Until([] { return News() != nullptr; }, "the page about what is new")) {
        Rest();
    }
}

void AwaitNoNews() {
    Until([] { return News() == nullptr; }, "the page about what is new to close");
    Rest();
}

void PressOk() {
    Press([] { return News(); }, QStringLiteral("OK"));
    AwaitNoNews();
}

/// Closes one page after the other as the player would, until the home screen
/// is there.
void CloseAll() {
    for (int i = 0; i < 20; ++i) {
        bool open = false;
        Do([&] { open = IsAnythingOpen(); });
        if (!open) {
            return;
        }
        Start([] {
            QWidget* front = QApplication::activeModalWidget();
            if (!front) {
                front = QApplication::focusWidget();
                while (front && !qobject_cast<QDialog*>(front)) {
                    front = front->parentWidget();
                }
            }
            if (front) {
                front->close();
            }
        });
        Rest();
    }
    Check(false, "all pages can be closed");
}

void CheckReleases(std::set<std::string> wanted) {
    Do([&] {
        std::set<std::string> there;
        for (const auto& release : Fusion::News::All()) {
            const std::string number{release.number};
            if (Says(News(), ("New in " + number).c_str())) {
                there.insert(number);
            }
        }
        std::string names;
        for (const std::string& number : there) {
            names += ' ' + number;
        }
        Check(there == wanted, "the page tells about" + names);
    });
}

void CheckNothingOpens() {
    AwaitMain();
    std::this_thread::sleep_for(1s);
    Do([] { Check(!IsAnythingOpen(), "nothing has opened"); });
    CloseProgram();
}

/// The news of these releases, closed with "OK"
std::function<void()> NewsOf(std::set<std::string> releases) {
    return [releases] {
        AwaitMain();
        AwaitNews();
        CheckReleases(releases);
        PressOk();
        Do([] { Check(!IsAnythingOpen(), "nothing comes after it"); });
        CloseProgram();
    };
}

// The cases

void FirstSteps() {
    AwaitMain();
    Until([] { return Window(FirstStepsName); }, "the first steps");
    Do([] { Check(!News(), "the page about what is new does not open"); });
    CloseAll();
    Do([] { Check(UISettings::values.seen.setup, "the first steps are seen once they were"); });
    CloseProgram();
}

void GameFirst() {
    AwaitGame();
    std::this_thread::sleep_for(1s);
    Do([] {
        Check(!IsAnythingOpen(), "nothing opens over a game");
        Check(!Action("action_Whats_New")->isEnabled() &&
                  !Action("action_First_Steps")->isEnabled(),
              "the menu does not open the pages over a game either");
    });
    CloseProgram();
}

/// Somebody new looks at the news by the menu, before the first steps have ever
/// opened.
void GameFirstThenMenu() {
    AwaitGame();
    Trigger("action_Stop");
    Until([] { return Action("action_Whats_New")->isEnabled(); }, "the program to stop");
    Rest();
    Trigger("action_Whats_New");
    AwaitNews();
    PressOk();
    CloseProgram();
}

void FromMenu() {
    AwaitMain();
    const Lines before = ReadFile(ConfigFile("qt-config.ini"));
    Trigger("action_Whats_New");
    AwaitNews();
    CheckReleases({"0.2", "0.3", "0.4"});
    PressOk();
    Check(ReadFile(ConfigFile("qt-config.ini")) == before, "looking at it again changes nothing");
    Trigger("action_First_Steps");
    Rest();
    CloseAll();
    CloseProgram();
}

void OnlyTheTwoKeys() {
    AwaitMain();
    AwaitNews();
    Lines before = ReadFile(ConfigFile("qt-config.ini"));
    PressOk();
    const Lines now = ReadFile(ConfigFile("qt-config.ini"));
    std::string names;
    before.merge(Lines(now)); // Adds what is new
    for (const auto& [name, value] : before) {
        const auto there = now.find(name);
        if (name == "UI/UILayout\\geometryRenderWindow") {
            continue; // Every time the settings are written
        }
        if (there == now.end() || there->second != value) {
            names += name + ' ';
        }
    }
    Check(names == "UI/news_seen UI/setup_seen ", "the page has changed " + names);
    CloseProgram();
}

/// Without the home screen
void AsWindow() {
    AwaitMain();
    AwaitNews();
    Save(QStringLiteral("window"), [] { return News()->grab(); });
    Do([] {
        Check(News()->isWindow(), "without the home screen it is a window of its own");
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(News(), &escape);
    });
    AwaitNoNews();
    CloseProgram();
}

/// Whether a control has the focus and can be seen as a whole.
void CheckFocus(const QString& name, const std::string& size) {
    std::this_thread::sleep_for(200ms);
    Do([&] {
        const QWidget* const focus = QApplication::focusWidget();
        const bool is_it = focus && focus->objectName() == name;
        bool is_seen = is_it;
        for (const QWidget* up = focus; is_seen && up; up = up->parentWidget()) {
            if (const auto* const area = qobject_cast<const QScrollArea*>(up)) {
                const QRect place(focus->mapTo(area->viewport(), QPoint(0, 0)), focus->size());
                is_seen = area->viewport()->rect().contains(place);
            }
        }
        Check(is_it, size + "the focus is on " + name.toStdString());
        Check(is_seen, size + "it can be seen");
    });
}

QString CurrentTab() {
    auto* const tabs = Visible<QTabWidget>(QStringLiteral("tabWidget"));
    return tabs ? tabs->tabText(tabs->currentIndex()) : QString{};
}

/// Every button of the page
void AllTargets() {
    AwaitMain();
    AwaitNews();
    std::vector<Target> targets;
    for (const auto& release : Fusion::News::All()) {
        for (const auto& entry : release.entries) {
            if (entry.target != Target::None) {
                targets.push_back(entry.target);
            }
        }
    }
    for (const QSize size : {QSize(1280, 720), QSize(900, 600), QSize(480, 320)}) {
        const std::string prefix =
            std::to_string(size.width()) + 'x' + std::to_string(size.height()) + ": ";
        Do([&] { Main()->resize(size); });
        Rest();
        std::vector<QPointer<QPushButton>> buttons;
        Do([&] {
            for (auto* const box : News()->findChildren<QGroupBox*>()) {
                for (auto* const button : box->findChildren<QPushButton*>()) {
                    buttons.emplace_back(button);
                }
            }
            Check(buttons.size() == targets.size(), prefix + "there are all the buttons");
        });
        for (std::size_t i = 0; i < std::min(targets.size(), buttons.size()); ++i) {
            std::string name;
            Do([&] {
                name = prefix +
                       buttons[i]->parentWidget()->property("title").toString().toStdString() +
                       ": ";
            });
            Start([button = buttons[i]] {
                button->setFocus(); // As a click with the mouse does
                button->click();
            });
            const auto settings = [] { return Window("ConfigureDialog"); };
            const char* opened = nullptr;
            switch (targets[i]) {
            case Target::Looks:
                if (Until(settings, name + "the settings")) {
                    CheckFocus(QStringLiteral("screen_look_combobox"), name);
                    Do([&] {
                        Check(CurrentTab() == QStringLiteral("Enhancements"), name + "tab");
                    });
                }
                opened = "looks";
                break;
            case Target::Hotkeys:
                if (Until(settings, name + "the settings")) {
                    Rest();
                    Do([&] {
                        Check(CurrentTab() == QStringLiteral("Keyboard Hotkeys"), name + "tab");
                        const auto* const list =
                            Visible<QAbstractItemView>(QStringLiteral("hotkey_list"));
                        const QModelIndex row = list->currentIndex();
                        Check(list->hasFocus() &&
                                  row.data().toString() == QStringLiteral("Fast Forward (Hold)") &&
                                  list->viewport()->visibleRegion().intersects(
                                      list->visualRect(row).adjusted(0, 2, 0, -2)),
                              name + "the hotkey is selected and can be seen");
                    });
                }
                opened = "hotkeys";
                break;
            case Target::Azahar:
                Until([] { return Window("AzaharImportDialog"); }, name + "the window");
                opened = "azahar";
                break;
            case Target::MiiFaces:
                Until([] { return Window("Fusion::Launcher::MiiFaces"); }, name + "the window");
                opened = "mii-faces";
                break;
            case Target::Enhanced:
            case Target::FirstSteps:
                Until([] { return Window(FirstStepsName); }, name + "the first steps");
                opened = "first-steps";
                break;
            case Target::None:
                break;
            }
            if (opened) {
                Save(QStringLiteral("from-news-%1-%2-%3")
                         .arg(size.width())
                         .arg(i)
                         .arg(QLatin1String(opened)),
                     [] { return Main()->grab(); });
            }
            // Whatever has opened is closed, and the page is there again
            Start([] {
                for (const char* const other :
                     {"ConfigureDialog", "AzaharImportDialog", "Fusion::Launcher::MiiFaces",
                      FirstStepsName}) {
                    if (QWidget* const window = Window(other)) {
                        window->close();
                    }
                }
            });
            Rest();
            Do([&] {
                Check(News() && buttons[i] && buttons[i]->isVisible() && buttons[i]->hasFocus(),
                      name + "afterwards, the page is there again with its button");
            });
        }
    }
    PressOk();
    CloseProgram();
}

/// With the buttons of a controller
void ByController() {
    using enum Fusion::Launcher::Gamepad::Button;
    AwaitMain();
    AwaitNews();
    for (const QSize size : {QSize(1280, 720), QSize(480, 320)}) {
        const std::string prefix =
            std::to_string(size.width()) + 'x' + std::to_string(size.height()) + ": ";
        std::set<const QWidget*> seen;
        std::size_t hidden = 0;
        const auto look = [&] {
            Do([&] {
                const QWidget* const focus = QApplication::focusWidget();
                const auto* area = News()->findChild<QScrollArea*>();
                const QWidget* box = focus;
                while (box && !qobject_cast<const QGroupBox*>(box)) {
                    box = box->parentWidget();
                }
                seen.insert(focus);
                if (box) {
                    seen.insert(box);
                    const QRect place(box->mapTo(area->viewport(), QPoint(0, 0)), box->size());
                    const QRect room = area->viewport()->rect();
                    // Some are higher than the window
                    hidden += !room.contains(place) && place.height() <= room.height();
                }
            });
        };
        Do([&] { Main()->resize(size); });
        Rest();
        for (int i = 0; i < 24; ++i) {
            Pad({Up});
            look();
        }
        for (int i = 0; i < 24; ++i) {
            Pad({Down});
            look();
        }
        for (const auto button : {Right, Left}) {
            Pad({button});
            look();
        }
        Do([&] {
            std::string missing;
            for (const QWidget* const widget : News()->findChildren<QWidget*>()) {
                if ((qobject_cast<const QPushButton*>(widget) ||
                     qobject_cast<const QGroupBox*>(widget)) &&
                    !seen.contains(widget)) {
                    missing += ' ' + widget->property("title").toString().toStdString() +
                               widget->property("text").toString().toStdString();
                }
            }
            Check(missing.empty(), prefix + "a controller gets to everything" + missing);
            Check(hidden == 0, prefix + "and what it gets to can be seen as a whole");
        });
    }
    Do([] { Main()->resize(1280, 720); });
    Rest();
    for (int i = 0; i < 24; ++i) {
        Pad({Down});
    }
    Do([] {
        for (auto* const box : News()->findChildren<QGroupBox*>()) {
            if (box->focusPolicy() != Qt::NoFocus) {
                box->setFocus(); // One without a button
            }
        }
    });
    Save(QStringLiteral("focus"), [] { return Main()->grab(); });
    Pad({Back});
    AwaitNoNews();
    Check(true, "B closes the page");
    CloseProgram();
}

#ifdef ENABLE_QT_UPDATE_CHECKER
/// The offer of a new version waits for a quiet moment.
void UpdateQuestion() {
    Updates::Announce();
    AwaitMain();
    AwaitNews();
    const auto offer = [] {
        Start([] { QMetaObject::invokeMethod(Main(), "CheckForUpdateAtStart"); });
    };
    const auto asks = [] { return IsOver("Fusion3DS 9.9 is here"); };
    const auto stays_away = [&](const std::string& what) {
        bool came = false;
        for (int i = 0; i < 12; ++i) {
            std::this_thread::sleep_for(250ms);
            Do([&] { came |= asks(); });
        }
        Check(!came, "the offer does not open over " + what);
    };
    const auto comes = [&](const std::string& what) {
        const auto start = std::chrono::steady_clock::now();
        if (Until(asks, "the offer of a new version")) {
            Check(std::chrono::steady_clock::now() - start < 3s, "it comes soon after " + what);
        }
        Rest();
        Do([] {
            const auto* const chosen = qobject_cast<QPushButton*>(QApplication::focusWidget());
            Check(chosen && chosen->text() == QStringLiteral("Later") &&
                      chosen->window()->testAttribute(Qt::WA_KeyboardFocusChange),
                  "\"Later\" is chosen, and a ring shows it");
        });
        Save(QStringLiteral("offer"), [] { return Main()->grab(); });
        Press([] { return Front(); }, QStringLiteral("Later"));
        Until([&] { return !asks(); }, "it to close");
        Rest();
    };
    stays_away("the page");
    PressOk();
    comes("the page");
    if (!options.programs.isEmpty()) {
        Start([] {
            QMetaObject::invokeMethod(Main(), "OnGameListLoadFile",
                                      Q_ARG(QString, options.programs.back()));
        });
        Until([] { return IsRunning(); }, "the program to run");
        offer();
        stays_away("a game");
        Trigger("action_Stop");
        comes("the game");
    }
    Trigger("action_Configure");
    Until([] { return Window("ConfigureDialog"); }, "the settings");
    offer();
    stays_away("the settings");
    Start([] { Window("ConfigureDialog")->close(); });
    comes("the settings");
    CloseProgram();
}
#endif

/// The X of the main window while the page is open
void ClosedMeanwhile() {
    AwaitMain();
    AwaitNews();
    CloseProgram();
}

/// The same while something else is open that comes before
void ClosedBefore(const char* words) {
    AwaitMain();
    Until([words] { return IsOver(words); }, words);
    Rest();
    CloseProgram();
}

/// And with the settings over the page
void ClosedInSettings() {
    AwaitMain();
    AwaitNews();
    Press([] { return News(); }, QStringLiteral("Show me"));
    Until([] { return Window("ConfigureDialog"); }, "the settings");
    Rest();
    CloseProgram();
}

/// "Later" in the window about Azahar, and then the first steps
void AfterAzahar() {
    AwaitMain();
    Until([] { return Window("AzaharImportDialog"); }, "the window about Azahar");
    Rest();
    Press([] { return Window("AzaharImportDialog"); }, QStringLiteral("Later"));
    FirstSteps();
}

void AfterWarning() {
    AwaitMain();
    Until([] { return IsOver("The folder for your saves is not there"); }, "the warning");
    Rest();
    Do([] { Check(!News(), "one after the other"); });
    Press([] { return Front(); }, QStringLiteral("OK"));
    AwaitNews();
    PressOk();
    CloseProgram();
}

void FileDuringPage() {
    AwaitMain();
    AwaitNews();
    SendFile();
    std::this_thread::sleep_for(1s);
    Do([] {
        Check(News() && !Core::System::GetInstance().IsPoweredOn(),
              "a game that is opened meanwhile waits");
    });
    PressOk();
    AwaitGame();
    CloseProgram();
}

void FileAtStart() {
    SendFile(); // Before there is a window
    AwaitGame();
    std::this_thread::sleep_for(1s);
    Do([] { Check(!IsAnythingOpen(), "nothing opens over a game"); });
    CloseProgram();
}

/// "Reset All Settings" in the settings over the page
void Reset() {
    AwaitMain();
    AwaitNews();
    Press([] { return News(); }, QStringLiteral("Show me"));
    Until([] { return Window("ConfigureDialog"); }, "the settings");
    Rest();
    Start([] {
        Window("ConfigureDialog")
            ->findChild<QAbstractButton*>(QStringLiteral("button_reset_defaults"))
            ->click();
    });
    Until([] { return Button(Front(), QStringLiteral("Yes")); }, "the question");
    Press([] { return Front(); }, QStringLiteral("Yes"));
}

/// Pictures of the page in every theme, and whether all of the texts are there
void Pictures() {
    AwaitMain();
    AwaitNews();
    PressOk();
    for (const auto& entry : Fusion::Launcher::ListThemes()) {
        const QString& theme = entry.id;
        for (const QSize size : {QSize(1280, 720), QSize(900, 600), QSize(480, 320)}) {
            Do([&] {
                Main()->resize(size);
                auto* const home = Visible<Fusion::Launcher::HomeScreen>();
                home->SetTheme(theme);
                home->Settle();
            });
            Rest();
            Trigger("action_Whats_New");
            AwaitNews();
            const std::string name = theme.toStdString() + ' ' + std::to_string(size.width());
            Do([&] {
                std::string cut;
                for (const auto* const label : News()->findChildren<QLabel*>()) {
                    if (label->height() < label->heightForWidth(label->width())) {
                        cut += ' ' + label->text().left(20).toStdString();
                    }
                }
                for (const auto* const button : News()->findChildren<QPushButton*>()) {
                    if (button->width() < button->sizeHint().width()) {
                        cut += ' ' + button->text().toStdString();
                    }
                }
                Check(cut.empty(), name + ": no text is cut off" + cut);
            });
            Save(QStringLiteral("news-%1-%2")
                     .arg(QString(theme).replace(QLatin1Char('/'), QLatin1Char('_')))
                     .arg(size.width()),
                 [] { return Main()->grab(); });
            PressOk();
        }
    }
    CloseProgram();
}

/// One start of the program, and what has to be true after it
struct Run {
    std::function<void()> steps;
    /// What is in the log about the pages: "first steps", "news", "nothing to
    /// show" or nothing
    const char* log = "";
    const char* setup = "true";
    const char* news = "0.4";
    bool with_game = false;
    /// What the made-up GitHub had to do. Not looked at if there is nothing here
    const char* update = nullptr;
};

struct Case {
    const char* name;
    std::function<void()> prepare;
    std::vector<Run> runs;
    bool needs_program = false;
};

/// The settings of somebody who has seen this
std::function<void()> Seen(bool setup, const char* news) {
    return [setup, news] {
        WriteQuietSettings();
        WriteSettings({{"UI/setup_seen", setup},
                       {"UI/news_seen", QLatin1String(news)},
                       {"UI/GameList/home_screen", true}});
    };
}

QString MissingFolder() {
    return Folder() + QStringLiteral("/not there");
}

#ifdef ENABLE_QT_UPDATE_CHECKER
Run Updated(std::function<void()> steps, const char* update = nullptr) {
    return {std::move(steps), "nothing to show", "true", "0.4", false, update};
}
#endif

const std::vector<Case>& Cases() {
    const Run nothing{CheckNothingOpens, "nothing to show"};
    static const std::vector<Case> cases{
        {"new", [] {}, {{FirstSteps, "first steps"}, nothing}},
        {"from-0.2", Seen(false, "0.2"), {{NewsOf({"0.3", "0.4"}), "news"}, nothing}},
        {"beta", Seen(true, "0.1"), {{NewsOf({"0.2", "0.3", "0.4"}), "news"}, nothing}},
        {"beta-file",
         [] { WriteSettings({{"UI/GameList/home_screen", true}}); },
         {{NewsOf({"0.2", "0.3", "0.4"}), "news"}, nothing}},
        {"damaged", Seen(true, "0.x"), {{NewsOf({"0.2", "0.3", "0.4"}), "news"}, nothing}},
        {"same", Seen(true, "0.4"), {nothing, nothing}},
        {"newer", Seen(true, "9.0"), {{CheckNothingOpens, "nothing to show", "true", "9.0"}}},
        {"menu", Seen(true, "0.4"), {{FromMenu, "nothing to show"}, nothing}},
        {"list",
         [] {
             Seen(true, "0.1")();
             WriteSettings({{"UI/GameList/home_screen", false}});
         },
         {{AsWindow, "news"}, nothing}},
        {"list-dark",
         [] {
             Seen(true, "0.1")();
             WriteSettings({{"UI/GameList/home_screen", false},
                            {"UI/theme/default", false},
                            {"UI/theme", QStringLiteral("qdarkstyle")}});
         },
         {{AsWindow, "news"}, nothing}},
        {"targets", Seen(true, "0.1"), {{AllTargets, "news"}, nothing}},
        {"pad", Seen(true, "0.1"), {{ByController, "news"}, nothing}},
        {"untouched",
         Seen(false, "0.2"),
         {{ClosedMeanwhile, "news", "false", "0.2"}, // Writes all settings
          {OnlyTheTwoKeys, "news"},
          nothing}},
#ifdef ENABLE_QT_UPDATE_CHECKER
        {"update", Seen(true, "0.2"), {{UpdateQuestion, "news"}, nothing}},
        {"update-menu",
         Seen(true, "0.4"),
         {Updated(Updates::Menu, "check check check check download stopped check download "
                                 "check stopped download stopped ")}},
        {"update-problems",
         Seen(true, "0.4"),
         {Updated(Updates::Problems,
                  "check check check check download download check download download "
                  "install download install download install download install download check "
                  "download install start ")}},
        {"update-by-hand",
         Seen(true, "0.4"),
         {Updated(Updates::ByHand, "check check check check check ")}},
        {"update-installed",
         Seen(true, "0.4"),
         {Updated(Updates::Installed, "check download install start "), nothing}},
        {"update-window",
         [] {
             Seen(true, "0.4")();
             WriteSettings({{"UI/GameList/home_screen", false}});
         },
         {Updated(Updates::AsWindow, "check download install start ")}},
        {"update-pad",
         Seen(true, "0.4"),
         {Updated(Updates::ByController, "check check check download stopped check download ")}},
        {"update-closed",
         Seen(true, "0.4"),
         {Updated(Updates::ClosedDuringCheck, "check "),
          Updated(Updates::ClosedDuringDownload, "check download stopped "),
          Updated(Updates::ClosedDuringInstall, "check download install ")}},
        {"update-game",
         Seen(true, "0.4"),
         {{Updates::AfterGame, "", "true", "0.4", true, "check download install start "},
          {Updates::DuringGame, "", "true", "0.4", true, "check check "},
          Updated(Updates::FileMeanwhile, "check download stopped check download install start ")},
         true},
        {"update-pictures", Seen(true, "0.4"), {Updated(Updates::Pictures)}},
#endif
        {"closed",
         Seen(false, "0.2"),
         {{ClosedMeanwhile, "news", "false", "0.2"}, {NewsOf({"0.3", "0.4"}), "news"}}},
        {"closed-settings",
         Seen(true, "0.1"),
         {{ClosedInSettings, "news", "true", "0.1"}, {NewsOf({"0.2", "0.3", "0.4"}), "news"}}},
        {"closed-azahar",
         [] {
             // Something of Azahar's in the home folder that the program gets below
             const QString there = Folder() + QStringLiteral("/home/config/azahar-emu");
             QDir().mkpath(there);
             QFile file(there + QStringLiteral("/qt-config.ini"));
             file.open(QIODevice::WriteOnly);
             file.write("[Audio]\nvolume=1\n");
         },
         {{[] { ClosedBefore("Azahar"); }, "", "false", "0.4"}, {AfterAzahar, "first steps"}}},
        {"closed-warning",
         [] {
             Seen(true, "0.1")();
             WriteSettings({{"Data Storage/use_custom_storage", true},
                            {"Data Storage/use_custom_storage/default", false},
                            {"Data Storage/sdmc_directory", MissingFolder()}});
         },
         {{[] { ClosedBefore("The folder for your saves is not there"); }, "", "true", "0.1"},
          {AfterWarning, "news"}}},
        {"reset", Seen(true, "0.1"), {{Reset, "news", "", ""}, {FirstSteps, "first steps"}}},
        {"game",
         Seen(true, "0.1"),
         {{GameFirst, "", "true", "0.1", true}, {NewsOf({"0.2", "0.3", "0.4"}), "news"}, nothing},
         true},
        {"game-new",
         [] { WriteSettings({{"UI/confirmClose", false}}); },
         {{GameFirstThenMenu, "", "false", "0.4", true}, {FirstSteps, "first steps"}},
         true},
        {"finder",
         Seen(true, "0.2"),
         {{FileAtStart, "", "true", "0.2"}, {FileDuringPage, "news"}, nothing},
         true},
        {"pictures", Seen(true, "0.1"), {{Pictures, "news"}}},
    };
    return cases;
}

/// The part of the log about the pages
std::string LoggedPage() {
    QFile file(Folder() + QStringLiteral("/user/log/fusion3ds_log.txt"));
    file.open(QIODevice::ReadOnly);
    std::string pages;
    QByteArray before;
    for (const QByteArray& line : file.readAll().split('\n')) {
        // The last line of a log is in there twice
        if (const auto at = line.indexOf(": Start: "); at >= 0 && line != before) {
            pages += line.mid(at + 9).trimmed().toStdString();
        }
        before = line;
    }
    return pages;
}

std::string Stored(const char* name) {
    const Lines lines = ReadFile(ConfigFile("qt-config.ini"));
    const auto line = lines.find(name);
    return line == lines.end() ? "" : line->second;
}

/// All starts of a case, each in a process of its own
void Go(const char* program, const Case& what) {
    std::printf("\n== %s\n", what.name);
    std::fflush(stdout);
    what.prepare();
    if (what.prepare && QFileInfo::exists(ConfigFile("qt-config.ini"))) {
        WriteSettings(
            {{"Renderer/graphics_api/default", false}, {"Renderer/graphics_api", options.api}});
    }
    const QString home = Folder() + QStringLiteral("/home");
    QDir().mkpath(home);
    for (std::size_t i = 0; i < what.runs.size(); ++i) {
        const Run& run = what.runs[i];
        QProcess process;
        process.setProcessChannelMode(QProcess::ForwardedChannels);
        auto environment = QProcessEnvironment::systemEnvironment();
        // Without what the user of this computer has
        environment.insert(QStringLiteral("HOME"), home);
        environment.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/data"));
        environment.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/config"));
        process.setProcessEnvironment(environment);
        process.start(QString::fromLocal8Bit(program),
                      {Folder(), QStringLiteral("--programs"),
                       options.programs.join(QLatin1Char(',')), QStringLiteral("--run"),
                       QString::fromLatin1(what.name), QString::number(i)});
        const bool ended = process.waitForFinished(600'000);
        Check(ended && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
              "start " + std::to_string(i + 1) + " went well");
        if (!ended) {
            process.kill();
            process.waitForFinished();
        }
        Check(LoggedPage() == run.log, "the log says \"" + LoggedPage() + "\"");
        const std::string setup = Stored("UI/setup_seen"), news = Stored("UI/news_seen");
        Check(setup == run.setup && news == run.news,
              "stored: setup_seen=" + setup + " news_seen=" + news);
    }
}

} // Anonymous namespace

int main(int argc, char** argv) {
    QString folder, name;
    int number = 0;
    for (int i = 1; i < argc; ++i) {
        const QString text = QString::fromLocal8Bit(argv[i]);
        const QString value = i + 1 < argc ? QString::fromLocal8Bit(argv[i + 1]) : QString{};
        if (text == QStringLiteral("--programs")) {
            for (const QString& program : value.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                options.programs << QFileInfo(program).absoluteFilePath();
            }
        } else if (text == QStringLiteral("--cases")) {
            options.cases = value.split(QLatin1Char(','));
        } else if (text == QStringLiteral("--api")) {
            options.api = value.toInt();
        } else if (text == QStringLiteral("--pictures")) {
            options.pictures = true;
            continue;
        } else if (text == QStringLiteral("--run")) { // Used by Go()
            name = value;
            number = QString::fromLocal8Bit(argv[i + 2]).toInt();
            ++i;
        } else {
            folder = QDir(text).absolutePath();
            continue;
        }
        ++i;
    }
    if (!name.isEmpty()) {
        const auto found = std::ranges::find_if(
            Cases(), [&](const Case& other) { return name == QLatin1String(other.name); });
        const Run& run = found->runs.at(static_cast<std::size_t>(number));
        Common::DetachedTasks detached_tasks;
        SetFolder(folder);
#ifdef ENABLE_QT_UPDATE_CHECKER
        Updates::MakeUp();
#endif
        const int result =
            Launch(argv[0], run.steps, run.with_game ? options.programs.back() : QString{});
#ifdef ENABLE_QT_UPDATE_CHECKER
        if (run.update) {
            Check(Updates::Done() == run.update, "done for it: " + Updates::Done());
        }
#endif
        detached_tasks.WaitForAllTasks();
        return result != 0 || Failures() != 0;
    }
    if (folder.isEmpty() || QFileInfo::exists(folder)) {
        std::puts("Give the name of a new folder.");
        return 1;
    }
    const QCoreApplication application(argc, argv);
    for (const Case& what : Cases()) {
        const QString its_name = QLatin1String(what.name);
        const bool wanted = options.pictures ? its_name == QStringLiteral("pictures")
                            : options.cases.isEmpty()
                                ? !its_name.endsWith(QStringLiteral("pictures"))
                                : options.cases.contains(its_name);
        if (!wanted) {
            continue;
        }
        if (what.needs_program && options.programs.isEmpty()) {
            std::printf("\n== %s: left out, it needs --programs\n", what.name);
            continue;
        }
        SetFolder(folder + QLatin1Char('/') + its_name);
        QDir().mkpath(Folder());
        Go(argv[0], what);
    }
    std::printf("\n%d failed\n", Failures());
    return Failures() != 0;
}
