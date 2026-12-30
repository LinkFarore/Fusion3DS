// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "steps.h"

#ifdef ENABLE_QT_UPDATE_CHECKER

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <vector>
#include <QApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QUrl>
#include "citra_qt/uisettings.h"
#include "citra_qt/update_work.h"
#include "core/core.h"
#include "driver.h"
#include "fusion/launcher/home_screen.h"

using namespace std::chrono_literals;
using namespace Driver;
using Fusion::Launcher::Gamepad;
using Fusion::Update::Place;
using Fusion::Update::Problem;
using Fusion::Update::Release;

namespace {

/// What takes its time stops here until the case lets it go on.
enum class Hold { Nothing, Check, Download, Install };

struct {
    std::mutex mutex; ///< For the first four
    UpdateFound found;
    Problem download = Problem::None, install = Problem::None;
    std::string done;

    std::atomic<Hold> hold = Hold::Nothing;
    std::atomic<bool> hangs = false; ///< The download does not ask any more whether to stop
    std::atomic<int> cleaned = 0;
} made_up;

constexpr const char* A_SETTING = "/a folder that was chosen";

void Write(const char* what) {
    const std::scoped_lock lock{made_up.mutex};
    made_up.done += std::string{what} + ' ';
}

void Wait(Hold here) {
    while (made_up.hold == here) {
        std::this_thread::sleep_for(5ms);
    }
}

UpdateWork MadeUpWork() {
    UpdateWork work;
    work.check = [](bool) {
        Write("check");
        Wait(Hold::Check);
        const std::scoped_lock lock{made_up.mutex};
        return made_up.found;
    };
    work.download = [](const Release& release, const Place&,
                       const Fusion::Update::Progress& progress) {
        Write("download");
        u64 done = 0;
        while (true) {
            if (made_up.hold != Hold::Download || done < release.size / 3) {
                done = std::min(release.size, done + release.size / 40);
            }
            if (!made_up.hangs && !progress(done, release.size)) {
                Write("stopped");
                return Problem::Stopped;
            }
            if (done == release.size) {
                break;
            }
            std::this_thread::sleep_for(10ms);
        }
        const std::scoped_lock lock{made_up.mutex};
        if (made_up.found.release && made_up.found.release->sha256 != release.sha256) {
            return Problem::WrongFile; // It was replaced since the list was read
        }
        return made_up.download;
    };
    work.install = [](const Release&, const Place&) {
        Write("install");
        Wait(Hold::Install);
        const std::scoped_lock lock{made_up.mutex};
        return made_up.install;
    };
    work.clean_up = [] { ++made_up.cleaned; };
    work.start = [](const Place& place) {
        Write("start");
        Check(place.program == "/made/up/fusion3ds", "it starts the program that was found");
        Check(!Main(), "the window is gone when the new version starts");
        Check(!Core::System::GetInstance().IsPoweredOn(), "no game runs then");
        const Lines settings = ReadFile(ConfigFile("qt-config.ini"));
        Check(std::ranges::any_of(settings,
                                  [](const auto& line) { return line.second == A_SETTING; }),
              "the settings are saved by then");
        return true;
    };
    return work;
}

/// Gets the addresses that would open in the browser.
class Browser final : public QObject {
    Q_OBJECT

public:
    Q_INVOKABLE void Open(const QUrl& address) {
        last = address.toString();
    }
    QString last;
};
Browser browser;

void SetFound(const UpdateFound& found) {
    const std::scoped_lock lock{made_up.mutex};
    made_up.found = found;
}

UpdateFound NewVersion() {
    UpdateFound found;
    found.release = Release{"9.9", "Fusion3DS-9.9-linux-x64.AppImage",
                            "https://github.com/LinkFarore/Fusion3DS/releases/download/9.9/"
                            "Fusion3DS-9.9-linux-x64.AppImage",
                            96ULL << 20, std::string(64, 'a')};
    found.place = Place{Fusion::Update::Kind::File, "/made/up", "/made/up/fusion3ds"};
    return found;
}

QDialog* Page(const char* name = "UpdateDialog") {
    for (QWidget* const widget : QApplication::allWidgets()) {
        if (widget->inherits(name) && widget->isVisible()) {
            return static_cast<QDialog*>(widget);
        }
    }
    return nullptr;
}

QString Text(const char* text) {
    return QString::fromUtf8(text);
}

void Await(const char* words) {
    Until([words] { return Page() && Says(Page(), words); }, words);
}

void AwaitGone() {
    Until([] { return Page() == nullptr; }, "the page to close");
    Rest();
}

/// Clicks on a button of the page.
void Click(const char* button) {
    Press([] { return Page(); }, Text(button));
}

void Open() {
    Trigger("action_Check_For_Updates");
}

void CheckFocus(const char* button) {
    Do([button] {
        const auto* const focus = qobject_cast<QPushButton*>(QApplication::focusWidget());
        Check(focus && focus->text() == Text(button), std::string{"the focus is on "} + button);
    });
}

void CheckSays(const char* words) {
    Do([words] { Check(Says(Page(), words), std::string{"it says: "} + words); });
}

/// The offer that opens by itself. Changes something that is only written when the program closes.
void AwaitOffer() {
    Updates::Announce();
    AwaitMain();
    Await("Fusion3DS 9.9 is here");
    Rest();
    Do([] { UISettings::values.roms_path = Text(A_SETTING); });
}

std::atomic<bool> closed = false; ///< The last window

/// The X of the main window. The rest of the case must not use the thread of the windows, which can
/// be gone at any moment.
void CloseAndWatch() {
    Do([] { QObject::connect(qApp, &QGuiApplication::lastWindowClosed, [] { closed = true; }); });
    CloseProgram();
    std::this_thread::sleep_for(1500ms);
}

} // Anonymous namespace

namespace Updates {

void MakeUp() {
    TheUpdateWork() = MadeUpWork();
    QDesktopServices::setUrlHandler(Text("https"), &browser, "Open");
}

void Announce() {
    SetFound(NewVersion());
}

std::string Done() {
    const std::scoped_lock lock{made_up.mutex};
    return made_up.done;
}

/// Help > Check for updates...
void Menu() {
    AwaitMain();
    Until([] { return made_up.cleaned == 1; }, "what an update has left behind to be removed");
    made_up.hold = Hold::Check;
    Open();
    Await("Looking for a new version...");
    CheckFocus("Cancel");
    Click("Cancel");
    AwaitGone();
    made_up.hold = Hold::Nothing;
    Open();
    Await("You have the newest version (");
    CheckFocus("OK");
    Click("OK");
    AwaitGone();

    Announce();
    Open();
    Await("Fusion3DS 9.9 is here");
    CheckSays("Your saves, settings and recompiled games stay. Save states do not load in a new "
              "version, so save inside your games first.");
    CheckFocus("Update now");
    Click("What's new");
    Rest();
    Do([] {
        Check(browser.last == Text("https://github.com/LinkFarore/Fusion3DS/releases/tag/9.9"),
              "What's new opens " + browser.last.toStdString());
        Check(Page(), "the page stays open");
    });
    made_up.hold = Hold::Download;
    Click("Update now");
    Await(" of 96 MB");
    CheckFocus("Cancel");
    Do([] {
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent again(type, Qt::Key_Return, Qt::NoModifier, {}, true);
            QCoreApplication::sendEvent(QApplication::focusWidget(), &again);
        }
        Check(Page(), "a Return key that is still held does not cancel it");
    });
    Rest();
    Click("Cancel");
    AwaitGone();
    Until([] { return Done().ends_with("stopped "); }, "the download to stop");

    // One that hangs does not keep the page
    made_up.hangs = true;
    Open();
    Await("Fusion3DS 9.9 is here");
    Click("Update now");
    std::this_thread::sleep_for(500ms);
    Click("Cancel");
    AwaitGone();
    // The next one waits for it, because only one at a time can have the work folder
    Open();
    Await("Fusion3DS 9.9 is here");
    Click("Update now");
    std::this_thread::sleep_for(500ms);
    Check(Done().ends_with("stopped check download check "), "it waits for the one that hangs");
    made_up.hangs = false;
    Until([] { return Done().ends_with("check stopped download "); }, "the second one");
    Await(" of 96 MB");
    Click("Cancel");
    AwaitGone();
    Until([] { return Done().ends_with("download stopped "); }, "the other one to stop");
    CloseProgram();
}

/// Everything that can go wrong, one after the other, and in the end it works.
void Problems() {
    AwaitMain();
    std::set<QString> texts;
    const auto look = [&](const char* title, const char* what) {
        Await(title);
        Rest();
        CheckFocus("Try again");
        Do([&] {
            const auto labels = Page()->findChildren<QLabel*>();
            const auto text = std::ranges::find_if(labels, [&](const QLabel* label) {
                return label->isVisible() && !label->text().contains(Text(title));
            });
            Check(text != labels.end() && texts.insert((*text)->text()).second,
                  std::string{what} + ": " +
                      (*text)->text().replace(QLatin1Char('\n'), QLatin1Char(' ')).toStdString());
            Check(Button(Page(), Text("Open downloads")), "there is a button for the downloads");
        });
    };
    UpdateFound none;
    none.problem = Problem::NoAnswer;
    SetFound(none);
    Open();
    look("Fusion3DS could not look for a new version", "no answer");
    none.problem = Problem::BadAnswer;
    SetFound(none);
    Click("Try again");
    Until([] { return Page() && Says(Page(), "something else than expected"); }, "the next text");
    look("Fusion3DS could not look for a new version", "bad answer");
    Announce();
    Click("Try again");
    Await("Fusion3DS 9.9 is here");

    const char* button = "Update now";
    const auto fail = [&](Problem download, Problem install, const char* what) {
        {
            const std::scoped_lock lock{made_up.mutex};
            made_up.download = download;
            made_up.install = install;
        }
        Click(button);
        Await("Downloading version 9.9");
        look("The update did not work", what);
        if (install == Problem::NotBack) {
            Do([] { Check(!Says(Page(), "it works as before"), "it does not say that it works"); });
        } else {
            CheckSays("and it works as before.");
        }
        button = "Try again";
        if (download == Problem::WrongFile || download == Problem::BadAnswer) {
            Click(button); // It asks again, because GitHub may have another file by now
            Await("Fusion3DS 9.9 is here");
            button = "Update now";
        }
    };
    constexpr auto Good = Problem::None;
    fail(Problem::NoAnswer, Good, "broken off");
    fail(Problem::WrongFile, Good, "wrong file");
    fail(Problem::NoSpace, Good, "no space");
    fail(Good, Problem::NotWritable, "not writable");
    fail(Good, Problem::BadPackage, "bad package");
    fail(Good, Problem::CannotReplace, "cannot replace");
    fail(Good, Problem::NotBack, "cannot go back either");
    {
        const std::scoped_lock lock{made_up.mutex};
        made_up.download = made_up.install = Good;
    }
    {
        UpdateFound other = NewVersion(); // The file was replaced while the page was open
        other.release->sha256 = std::string(64, 'b');
        SetFound(other);
    }
    Click(button);
    Await("The update did not work");
    Click("Try again");
    Await("Fusion3DS 9.9 is here");
    button = "Update now";
    Do([] { UISettings::values.roms_path = Text(A_SETTING); });
    Click(button);
}

/// Copies of the program that cannot replace themselves
void ByHand() {
    AwaitMain();
    const auto look = [](const UpdateFound& found, const char* words) {
        SetFound(found);
        Do([] { browser.last.clear(); });
        Open();
        Await(words);
        CheckSays("Save states do not load");
        CheckFocus("Open downloads");
        Do([] { Check(!Button(Page(), Text("Update now")), "it does not offer to do it"); });
        Click("Open downloads");
        AwaitGone();
        Do([] {
            Check(browser.last == Text("https://github.com/LinkFarore/Fusion3DS/releases/tag/9.9"),
                  "the button opens " + browser.last.toStdString());
        });
    };
    UpdateFound found = NewVersion();
    found.place = Problem::NotOurs;
    look(found, "does not come from our downloads");
    found.place = Problem::NotWritable;
    look(found, "may not change the folder");
    found.place = Problem::Moved;
    look(found, "Applications folder");
    found = NewVersion();
    found.release->url.clear();
    look(found, "can only be downloaded from its page");
    CloseProgram();
}

void Installed() {
    AwaitOffer();
    CheckFocus("Later"); // Whoever presses a button for something else has not said yes
    Click("Update now");
}

/// The program was started with a game. The offer comes after it.
void AfterGame() {
    Announce();
    AwaitGame();
    std::this_thread::sleep_for(1500ms);
    Do([] { Check(!Page(), "the offer does not open over a game"); });
    Trigger("action_Stop");
    AwaitOffer();
    Click("Update now");
}

/// The Finder opens a game while the page is there.
void FileMeanwhile() {
    AwaitOffer();
    // On a Mac, the menu bar works beside the page
    const auto news = [] { return Page("WhatsNewDialog"); };
    Trigger("action_Whats_New");
    Until(news, "the page What's new over it");
    Do([&] { news()->reject(); });
    Until([&] { return !news(); }, "that page to close");
    Open();
    Rest();
    Do([] {
        const auto widgets = QApplication::allWidgets();
        Check(std::ranges::count_if(
                  widgets,
                  [](const QWidget* widget) { return widget->inherits("UpdateDialog"); }) == 1,
              "the page is there once");
    });
    SendFile();
    std::this_thread::sleep_for(800ms);
    const auto waits = [] {
        Check(Page() && !Core::System::GetInstance().IsPoweredOn(), "the game waits");
    };
    Do(waits);
    made_up.hold = Hold::Download;
    Click("Update now");
    Await(" of 96 MB");
    Do(waits);
    Click("Cancel");
    AwaitGame();
    Trigger("action_Stop");
    Until([] { return !Core::System::GetInstance().IsPoweredOn(); }, "the game to stop");
    Rest();
    Open();
    Await("Fusion3DS 9.9 is here");
    Click("Update now");
    Await(" of 96 MB");
    SendFile(); // Does not start any more, neither in this version nor in the new one
    std::this_thread::sleep_for(300ms);
    made_up.hold = Hold::Nothing;
}

/// The menu while a game runs
void DuringGame() {
    Announce();
    AwaitGame();
    Open();
    Await("Close the game first.");
    Rest();
    CheckFocus("Later");
    const auto can_update = [] { return Button(Page(), Text("Update now"))->isEnabled(); };
    Do([&] { Check(!can_update(), "\"Update now\" is off"); });
    Save(Text("over-game"), [] { return Page()->window()->grab(); });
    Trigger("action_Stop");
    Until(can_update, "the button to come on when the game has ended");
    Do([] { Check(!Says(Page(), "Close the game first."), "the reason is gone"); });
    Click("Later");
    AwaitGone();
    std::this_thread::sleep_for(2s);
    Do([] { Check(!Page(), "there is no second offer"); });
    CloseProgram();
}

void ClosedDuringCheck() {
    made_up.hold = Hold::Check;
    AwaitMain();
    CloseAndWatch();
    Check(closed, "the window is gone at once");
    made_up.hold = Hold::Nothing;
}

/// In the worst case: nothing arrives any more.
void ClosedDuringDownload() {
    AwaitOffer();
    made_up.hold = Hold::Download;
    Click("Update now");
    Await(" of 96 MB");
    made_up.hangs = true;
    CloseAndWatch();
    Check(closed, "the window is gone at once");
    made_up.hangs = false;
}

void ClosedDuringInstall() {
    AwaitOffer();
    made_up.hold = Hold::Install;
    Click("Update now");
    Await("Putting version 9.9 in place");
    Do([] {
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(Page(), &escape);
    });
    Pad({Gamepad::Button::Back, Gamepad::Button::Confirm});
    CloseAndWatch();
    Do([] { Check(Page() && Main()->isVisible(), "the window waits until all is in place"); });
    made_up.hold = Hold::Nothing;
    std::this_thread::sleep_for(1500ms);
    Check(closed, "then it closes by itself");
}

void ByController() {
    using enum Gamepad::Button;
    AwaitMain();
    Announce();
    const auto reaches_all = [](const std::string& what) {
        for (const QSize size : {QSize(1280, 720), QSize(900, 600), QSize(480, 320)}) {
            Do([&] { Main()->resize(size); });
            Rest();
            std::set<QWidget*> reached;
            for (const auto button : {Left, Left, Left, Right, Right, Right, Up, Down}) {
                Pad({button});
                Do([&] { reached.insert(QApplication::focusWidget()); });
            }
            Do([&] {
                const auto buttons = Page()->findChildren<QPushButton*>();
                Check(std::ranges::all_of(buttons,
                                          [&](QPushButton* button) {
                                              return !button->isVisible() ||
                                                     reached.contains(button);
                                          }),
                      what + std::to_string(size.width()) + ": it gets to all buttons");
            });
        }
    };
    Open();
    Await("Fusion3DS 9.9 is here");
    Rest();
    reaches_all("offer ");
    Pad({Back});
    AwaitGone();
    Open();
    Await("Fusion3DS 9.9 is here");
    Rest();
    made_up.hold = Hold::Download;
    Pad({Confirm});
    Await(" of 96 MB");
    Pad({Confirm}); // On "Cancel"
    AwaitGone();
    {
        const std::scoped_lock lock{made_up.mutex};
        made_up.download = Problem::WrongFile;
    }
    made_up.hold = Hold::Nothing;
    Open();
    Await("Fusion3DS 9.9 is here");
    Rest();
    Pad({Confirm});
    Await("The update did not work");
    Rest();
    reaches_all("problem ");
    Pad({Back});
    AwaitGone();
    CloseProgram();
}

/// Without the home screen
void AsWindow() {
    AwaitOffer();
    Do([] { Check(Page()->isWindow(), "without the home screen it is a window of its own"); });
    Driver::Save(Text("offer"), [] { return Page()->grab(); });
    made_up.hold = Hold::Download;
    Click("Update now");
    Await(" of 96 MB");
    Driver::Save(Text("download"), [] { return Page()->grab(); });
    made_up.hold = Hold::Nothing;
}

/// The page in all states. None of them may need more room than there is.
void Pictures() {
    AwaitMain();
    std::string name;
    const auto save = [&](const char* state, const char* words) {
        Await(words);
        Driver::Save(Text((name + state).c_str()), [] { return Main()->grab(); });
        Do([&] {
            std::string cut;
            for (const auto* const label : Page()->findChildren<QLabel*>()) {
                if (label->isVisible() && label->height() < label->heightForWidth(label->width())) {
                    cut += ' ' + label->text().left(20).toStdString();
                }
            }
            for (const auto* const button : Page()->findChildren<QPushButton*>()) {
                if (button->isVisible() && button->width() < button->sizeHint().width()) {
                    cut += ' ' + button->text().toStdString();
                }
            }
            if (Page()->findChild<QScrollArea*>()->verticalScrollBar()->maximum() > 0) {
                cut += " (it has to be scrolled)";
            }
            Check(cut.empty(), name + state + ": all of it can be seen" + cut);
        });
    };
    const auto close = [](const char* button) {
        Click(button);
        AwaitGone();
    };
    for (const char* const theme : {"white", "black", "vaporwave"}) {
        for (const QSize size : {QSize(1280, 720), QSize(900, 600), QSize(480, 320)}) {
            name = std::string{theme} + '-' + std::to_string(size.width()) + '-';
            Do([&] {
                Main()->resize(size);
                auto* const home = Visible<Fusion::Launcher::HomeScreen>();
                home->SetTheme(Text(theme));
                home->Settle();
            });
            Rest();
            made_up.hold = Hold::Check;
            Open();
            save("1-asking", "Looking for a new version...");
            SetFound({});
            made_up.hold = Hold::Nothing;
            save("2-newest", "You have the newest version");
            close("OK");

            UpdateFound found = NewVersion();
            found.place = Problem::Moved;
            SetFound(found);
            Open();
            save("3-by-hand", "Applications folder");
            close("Later");

            Announce();
            Open();
            save("4-offer", "Fusion3DS 9.9 is here");
            made_up.hold = Hold::Download;
            Click("Update now");
            save("5-download", " of 96 MB");
            {
                const std::scoped_lock lock{made_up.mutex};
                made_up.install = Problem::NotBack; // The longest text
            }
            made_up.hold = Hold::Install;
            save("6-install", "Putting version 9.9 in place");
            made_up.hold = Hold::Nothing;
            save("7-problem", "could not be put back either");
            close("Close");
        }
    }
    CloseProgram();
}

} // namespace Updates

#include "updates.moc"

#endif
