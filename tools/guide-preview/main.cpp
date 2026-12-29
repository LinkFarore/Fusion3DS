// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Draws the first steps with a made-up computer behind them, in all states, and goes through them
// with a controller that it plugs in itself:
//   fusion_guide_preview <new folder> [--themes white,black,none] [--sizes 1280x720,480x320]
//                        [--ratio 1]
// With the theme "none", they are a window of their own, as without the home screen.
//
// With --case, it starts the real Fusion3DS with a user folder of its own instead:
//   steps    through all pages, looks at what is written, and opens one page alone
//   close    closes the whole program on the third page
//   off      a game runs, and the question about the effects is answered with "Turn Off"
//   keep     the same with "Keep Them"
//   quit     the same, and the program is closed instead of an answer
//   real     nothing is made up: waits until the game is found to be slow, up to four minutes
// The last four need --program with something that runs. make_programs.py beside look-preview
// writes one.cxi, which has an ID and so settings of its own, and none.3dsx, which has none.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMainWindow>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include "../look-preview/driver.h"
#include "citra_qt/loading_screen.h"
#include "common/detached_tasks.h"
#include "common/file_util.h"
#include "common/settings.h"
#include "core/core.h"
#include "fusion/launcher/choice_picture.h"
#include "fusion/launcher/controller_setup.h"
#include "fusion/launcher/guide.h"
#include "fusion/launcher/home_screen.h"
#include "fusion/launcher/popups.h"
#include "fusion/launcher/style.h"
#include "input_common/main.h"
#include "tests/fusion/virtual_controller.h"

using namespace std::chrono_literals;
using namespace Driver;
using namespace Fusion::Launcher;
using Fusion::Guide::Host;
using Fusion::Guide::Page;
using Fusion::Presets::Choice;

namespace {

QString Text(const char* text) {
    return QString::fromUtf8(text);
}

// Pictures, without the program

class Pictures {
public:
    Pictures(const QString& folder_, const QString& theme_, QSize size_)
        : folder{folder_}, theme{theme_}, size{size_}, plain{theme_ == Text("none")} {
        if (plain) {
            LeaveStyle();
        } else {
            HomeOptions options;
            options.music_volume = options.effects_volume = 0;
            auto* const home = new HomeScreen(options, [](const Game&) { return GameDetails{}; });
            home->SetGames({}, true);
            home->SetTheme(theme);
            home->Settle();
            UseStyle(*home->CurrentTheme());
            main.setCentralWidget(home);
            screen = home;
        }
        main.resize(size);
        Popups::SetMainWindow(&main);
        main.show();
        main.activateWindow();
        Wait(50);
    }
    ~Pictures() {
        guide.reset();
        Popups::SetMainWindow(nullptr);
    }

    void DrawAll() {
        const std::vector all{Page::Games, Page::Look, Page::Controller, Page::Ready};
        Open(MakeHost(), all);
        Save("1-games");
        Next();
        Save("2-look");
        Next();
        Save("3-controller-waiting");
        Next();
        Save("4-ready");

        Host host = MakeHost();
        host.folders << Text("/home/player/Games")
                     << Text("D:\\A rather long name of a folder\\"
                             "Nintendo 3DS\\Games that I dumped "
                             "myself\\With their updates");
        host.look = Choice::Own;
        host.card = Fusion::Presets::Card::Integrated;
        host.has_hardware_aa = true;
        host.has_hardware_shaders = false;
        host.scale = 0;
        connected.clear();
        Open(std::move(host), all);
        Save("1-games-there");
        Next();
        Save("2-look-own");
        Next();
        Save("3-controller-missing");
        connected = Text("?");
        Wait(700);
        Save("3-controller-unknown");
        connected = Text("Xbox Wireless Controller");

        host = MakeHost();
        host.can_enhance = false;
        host.card = Fusion::Presets::Card::Software;
        Open(std::move(host), {Page::Look});
        Save("2-look-software-renderer");
        host = MakeHost();
        host.look = Choice::Enhanced;
        host.card = Fusion::Presets::Card::Software;
        Open(std::move(host), {Page::Look});
        Save("2-look-only");
        host = MakeHost();
        host.is_set_up = true;
        Open(std::move(host), {Page::Controller});
        Save("3-controller-before");
        guide.reset();
    }

    /// What a player does with a controller, and that nothing is out of reach.
    void GoThrough() {
        const std::vector all{Page::Games, Page::Look, Page::Controller, Page::Ready};
        Host host = MakeHost();
        host.look = Choice::Own;
        Open(std::move(host), all);
        if (!plain) {
            for (std::size_t i = 0; i < all.size(); ++i) {
                guide->ShowPage(i);
                Wait(20);
                if (all[i] != Page::Controller) { // There it waits for one button
                    Check(IsAllInReach(),
                          Name("a controller reaches all of page ") + std::to_string(i + 1));
                }
            }
            guide->ShowPage(1);
            Popups::HandleButton(Gamepad::Button::Back);
            Check(PageNow() == 1, Name("B goes back a page"));
            Popups::HandleButton(Gamepad::Button::Back);
            Check(!guide->isVisible(), Name("B closes the first page"));
        }

        Open(MakeHost(), all);
        guide->ShowPage(2);
        Type(Qt::Key_Escape);
        Check(PageNow() == 2 && guide->isVisible(), Name("Escape goes back a page"));
        Type(Qt::Key_Escape);
        Type(Qt::Key_Escape);
        Check(!guide->isVisible(), Name("Escape closes the first page"));

        Open(MakeHost(), all);
        guide->ShowPage(3);
        guide->close();
        Check(!guide->isVisible(), Name("closing the window closes all of it"));

        Open(MakeHost(), all);
        guide->ShowPage(1);
        Card("Enhanced")->click();
        Check(chosen == Choice::Enhanced && PageNow() == 3, Name("a card is the choice"));
        Type(Qt::Key_Escape);
        Check(Card("Enhanced")->isChecked() && !Card("Original")->isChecked(),
              Name("it is marked afterwards"));
        Card("Original")->setFocus();
        Type(Qt::Key_Return);
        Wait(200);
        Check(chosen == Choice::Original && PageNow() == 3, Name("Return on a card chooses it"));

        Open(MakeHost(), {Page::Look});
        Card("Enhanced")->click();
        Check(chosen == Choice::Enhanced && guide->isVisible() &&
                  Button(guide.get(), Text("Close")),
              Name("a single page stays until it is closed"));
        GoThroughWithController();
        guide.reset();
    }

private:
    Host MakeHost() {
        Host host;
        host.has_home_screen = !plain;
        host.add_folder = [] { return Text("/home/player/Games"); };
        host.scale = 4;
        host.card = Fusion::Presets::Card::Dedicated;
        host.choose_look = [this](Choice choice) { chosen = choice; };
        host.connected = [this](const std::string&) { return connected; };
        host.set_up = [this](const Common::ParamPackage& pressed) {
            const bool is_known = SetUpController(pressed);
            if (screen) {
                screen->ReloadSettings();
            }
            return is_known;
        };
        host.use_keyboard = [this] { used_keyboard = true; };
        host.key_full_screen = Text("F11");
        host.key_fast_forward = Text("Tab");
        host.key_pause = Text("F4");
        return host;
    }

    void Open(Host host, std::vector<Page> pages) {
        guide.reset();
        guide = std::make_unique<Fusion::Guide::Window>(&main, std::move(host), std::move(pages));
        if (plain && size.width() < 1000) {
            guide->resize(size);
        }
        Popups::Show(guide.get(), Popups::Shape::Page);
        guide->activateWindow();
        Wait(20);
    }

    void Next() {
        Button(guide.get(), Text("Next"))->click();
        Wait(20);
    }

    void Save(const char* name) {
        Wait(230); // Until it has come up
        const QString file = QStringLiteral("%1/%2-%3x%4-%5.png")
                                 .arg(folder, theme)
                                 .arg(size.width())
                                 .arg(size.height())
                                 .arg(Text(name));
        Check((plain ? static_cast<QWidget*>(guide.get()) : &main)->grab().save(file),
              file.toStdString());
    }

    int PageNow() const {
        const QString title = guide->windowTitle(); // "First steps (2 of 4)"
        return title.mid(title.indexOf(QLatin1Char('(')) + 1, 1).toInt();
    }

    QAbstractButton* Card(const char* name) const {
        return Button(guide.get(), Text(name));
    }

    void Type(int key) {
        QWidget* const focus = QApplication::focusWidget();
        for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, key, Qt::NoModifier);
            QApplication::sendEvent(focus ? focus : guide.get(), &event);
        }
        Wait(20);
    }

    /// From what has the focus first, with the four directions
    bool IsAllInReach() const {
        using enum Gamepad::Button;
        std::set<QWidget*> reached;
        std::vector<QWidget*> next{QApplication::focusWidget()};
        while (!next.empty()) {
            QWidget* const from = next.back();
            next.pop_back();
            if (!from || !guide->isAncestorOf(from) || !reached.insert(from).second) {
                continue;
            }
            for (const auto button : {Up, Down, Left, Right}) {
                from->setFocus();
                Popups::HandleButton(button);
                next.push_back(QApplication::focusWidget());
            }
        }
        const auto all = guide->findChildren<QPushButton*>();
        return std::ranges::all_of(all, [&reached](QPushButton* button) {
            return !button->isVisible() || !button->isEnabled() || reached.contains(button);
        });
    }

    void GoThroughWithController() {
        const Settings::InputProfile before = Settings::values.current_input_profile;
        VirtualController controller;
        if (!controller.IsThere()) {
            std::puts("SDL has no virtual controllers here");
            return;
        }
        const auto press = [&](SDL_GameControllerButton button) {
            controller.Hold(button, true);
            Wait(100);
            controller.Hold(button, false);
            Wait(100);
        };
        connected = Gamepad::Connected();
        Check(!connected.isEmpty() && connected != Text("?"),
              Name("found: ") + connected.toStdString());
        Open(MakeHost(), {Page::Games, Page::Look, Page::Controller, Page::Ready});
        guide->ShowPage(2);
        Wait(100);
        press(SDL_CONTROLLER_BUTTON_X);
        Check(Says(guide.get(), "That was another button"), Name("X is not the right one"));
        press(SDL_CONTROLLER_BUTTON_B);
        Check(PageNow() == 3 && Says(guide.get(), "is set up"),
              Name("B sets the controller up, and nothing else happens"));
        Check(IsControllerSetUp(), Name("the settings know it"));
        Save("3-controller-set-up");
        Wait(300);                      // Until it can be let go and pressed again
        press(SDL_CONTROLLER_BUTTON_B); // It is A now
        Wait(200);
        if (screen) {
            Check(PageNow() == 4, Name("the same button is A, and goes on"));
            press(SDL_CONTROLLER_BUTTON_A); // The one below is B
            Check(PageNow() == 3, Name("the one below is B, and goes back"));
        } else {
            Check(PageNow() == 3, Name("no controller answers a window of the system"));
        }
        used_keyboard = false;
        Button(guide.get(), Text("Use the Keyboard Instead"))->click();
        Check(used_keyboard && Says(guide.get(), "Games listen to the keyboard"),
              Name("back to the keyboard"));
        Save("3-controller-keyboard");
        Button(guide.get(), Text("Set Up a Controller"))->click();
        Settings::values.current_input_profile = before;
        press(SDL_CONTROLLER_BUTTON_START);
        Check(PageNow() == 4, Name("Start leaves the page"));
        connected = Text("Xbox Wireless Controller");
        Settings::values.current_input_profile = before;
        Settings::SaveProfile(Settings::values.current_input_profile_index);
        if (screen) {
            screen->ReloadSettings();
        }
    }

    std::string Name(const char* what) const {
        return theme.toStdString() + ": " + what;
    }

    static void Wait(int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    }

    const QString folder, theme;
    const QSize size;
    const bool plain;
    QMainWindow main;
    HomeScreen* screen = nullptr;
    QString connected = Text("Xbox Wireless Controller");
    std::optional<Choice> chosen;
    bool used_keyboard = false;
    std::unique_ptr<Fusion::Guide::Window> guide;
};

void CheckPictures() {
    for (const double ratio : {1.0, 2.0}) {
        const QSize size(300, 150);
        const QPixmap coarse = PictureOf(ChoicePicture::Original, size, 8, ratio);
        const QPixmap sharp = PictureOf(ChoicePicture::Enhanced, size, 8, ratio);
        Check(coarse.size() == size * ratio && sharp.size() == size * ratio,
              "the pictures have the size that was asked for");
        Check(coarse.toImage() != sharp.toImage(), "they are not the same");
        Check(qAlpha(sharp.toImage().pixel(0, 0)) == 0, "their corners are round");
        Check(qAlpha(sharp.toImage().pixel(size.width() / 2, 0)) == 255, "their edges are not cut");
    }
}

int DrawPictures(int& argc, char** argv, const QString& folder, const QStringList& themes,
                 const QStringList& sizes) {
    FileUtil::SetUserPath(folder.toStdString() + "/user/");
    const QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    InputCommon::Init();
    Settings::values.input_profiles.assign(1, {});
    Settings::values.current_input_profile.buttons.fill("engine:keyboard,code:65");
    Settings::values.current_input_profile.analogs.fill("engine:analog_from_button");
    Settings::SaveProfile(0);
    CheckPictures();
    for (const QString& theme : themes) {
        for (const QString& text : sizes) {
            const QStringList parts = text.split(QLatin1Char('x'));
            Pictures pictures(folder, theme, {parts.value(0).toInt(), parts.value(1).toInt()});
            pictures.DrawAll();
            if (text == sizes.front()) {
                pictures.GoThrough();
            }
        }
    }
    InputCommon::Shutdown();
    std::printf("%d failed\n", Failures());
    return Failures() != 0;
}

// The real program

constexpr std::array Effects{"smooth_motion", "smooth_models", "ambient_occlusion", "rim_light",
                             "sun_shadows"};

Fusion::Guide::Window* Guide() {
    return Visible<Fusion::Guide::Window>();
}

/// Of a file with settings
std::string Value(const Lines& lines, const std::string& name) {
    const auto it = lines.find(name);
    if (it == lines.end()) {
        return "nothing";
    }
    // Small numbers without a sign end in "\0\x2)", or "\0\0)" for 0
    const std::string& value = it->second;
    return value.starts_with("@Variant(") ? value.substr(value.size() - 2, 1) : value;
}

std::string InMainFile(const char* name) {
    return Value(ReadFile(ConfigFile("qt-config.ini")), name);
}

void CheckLook(bool enhanced) {
    const Lines lines = ReadFile(ConfigFile("qt-config.ini"));
    std::string found;
    for (const char* const name : Effects) {
        found += ' ' + Value(lines, std::string("Renderer/") + name);
    }
    // It depends on the screen and on the graphics card
    const std::string resolution = Value(lines, "Renderer/resolution_factor");
    Check(found == (enhanced ? " true true 1 1 1" : " false false 0 0 0") &&
              (resolution == "1") == !enhanced,
          "the file says " + resolution + found);
    const std::string watch = Value(lines, "UI/watch_speed");
    Check(watch == (enhanced ? "true" : "false"), "watch_speed is " + watch);
}

/// Set when the pages are closed
std::optional<bool> been_through;

void OpenGuide(std::optional<Page> only = {}) {
    been_through.reset();
    Start([only] {
        bool result = false;
        const bool worked = QMetaObject::invokeMethod(
            Main(), "ShowFirstSteps", Qt::DirectConnection, Q_RETURN_ARG(bool, result),
            Q_ARG(std::optional<Fusion::Guide::Page>, only));
        Check(worked, "there is ShowFirstSteps");
        been_through = result;
    });
    Until([] { return Guide() != nullptr; }, "the first steps");
    Rest();
}

void SaveMain(const char* name) {
    Save(Text(name), [] { return Front()->window()->grab(); });
}

/// The controller has to be made where SDL is looked after, but it is played from here.
class ProgramController {
public:
    ProgramController() {
        Do([this] { controller = std::make_unique<VirtualController>(); });
        std::this_thread::sleep_for(1500ms); // The program looks for controllers every second
    }
    ~ProgramController() {
        Do([this] { controller.reset(); });
    }
    void Press(SDL_GameControllerButton button) {
        controller->Hold(button, true);
        std::this_thread::sleep_for(120ms);
        controller->Hold(button, false);
        Rest();
    }

private:
    std::unique_ptr<VirtualController> controller;
};

/// As a player does. Behind a window of the system, the main window cannot be closed by itself, but
/// the end of the session or Quit on a Mac close all of them, one after the other.
void Close() {
    Start([] {
        if (CurrentStyle()) {
            Main()->close();
        } else {
            QApplication::closeAllWindows();
        }
    });
}

void CaseSteps() {
    Until([] { return Main() && Main()->isVisible(); }, "the main window");
    Do([] { Main()->activateWindow(); }); // Without a window manager, nobody else does
    Rest();
    const auto in = [] { return static_cast<QWidget*>(Guide()); };
    OpenGuide();
    SaveMain("steps-1");
    Press(in, Text("Next"));
    SaveMain("steps-2");
    Press(in, Text("Enhanced"));
    Rest();
    Do([] { Check(Guide()->windowTitle().contains(Text("3 of 4")), "Enhanced goes on"); });
    CheckLook(true);
    {
        ProgramController controller;
        controller.Press(SDL_CONTROLLER_BUTTON_B);
        SaveMain("steps-3");
        const std::string a = InMainFile("Controls/profiles\\1\\button_a");
        Check(a.find("api:controller") != std::string::npos &&
                  a.find("button:1") != std::string::npos,
              "A is " + a);
        const std::string stick = InMainFile("Controls/profiles\\1\\circle_pad");
        Check(stick.find("deadzone:0.1") != std::string::npos, "the stick is " + stick);
        std::this_thread::sleep_for(500ms);
        bool is_plain = false;
        Do([&] { is_plain = !CurrentStyle(); });
        const auto press_next = [&](const char* text) {
            if (is_plain) { // A controller does not get at windows of the system
                Press(in, Text(text));
                Rest();
            } else {
                controller.Press(SDL_CONTROLLER_BUTTON_B);
            }
        };
        press_next("Next");
        SaveMain("steps-4");
        Do([] { Check(Guide()->windowTitle().contains(Text("4 of 4")), "A goes on"); });
        press_next("Done");
        Until([] { return been_through.has_value(); }, "the end of the first steps");
        Do([] { Check(been_through == true, "the player has been through them"); });
    }
    OpenGuide(Page::Look);
    SaveMain("steps-only");
    Press(in, Text("Original"));
    Rest();
    CheckLook(false);
    Press(in, Text("Close"));
    Until([] { return been_through.has_value(); }, "the end of the page");
    Do([] { Check(been_through == true, "closing one page is seen, too"); });
    Close();
}

void CaseClose() {
    Until([] { return Main() && Main()->isVisible(); }, "the main window");
    Do([] { Main()->activateWindow(); }); // Without a window manager, nobody else does
    Rest();
    OpenGuide();
    const auto in = [] { return static_cast<QWidget*>(Guide()); };
    Press(in, Text("Next"));
    Press(in, Text("Next"));
    Rest();
    Do([] { Check(Guide()->windowTitle().contains(Text("3 of 4")), "the third page"); });
    Close();
}

bool IsRunning() {
    const auto& system = Core::System::GetInstance();
    return system.IsPoweredOn() && !Main()->findChild<LoadingScreen*>()->isVisible() &&
           !system.frame_limiter.IsFrameAdvancing();
}

/// All files with settings of single games
QStringList GameFiles() {
    return QDir(ConfigFile("custom")).entryList(QDir::Files);
}

QWidget* SlowQuestion() {
    QWidget* const front = Front();
    return front && Says(front, "of its normal speed") ? front : nullptr;
}

void CaseSlow(const QString& kind) {
    Until([] { return Main() && IsRunning(); }, "the game");
    std::optional<ProgramController> controller;
    if (kind != Text("real")) {
        controller.emplace();
        Start([] {
            QMetaObject::invokeMethod(Main(), "AskAboutEffects", Qt::DirectConnection,
                                      Q_ARG(double, 0.78));
        });
    } else {
        for (int i = 0; i < 48 && !Failures(); ++i) {
            bool there = false;
            Do([&] { there = SlowQuestion() != nullptr; });
            if (there) {
                break;
            }
            std::this_thread::sleep_for(5s);
        }
    }
    Until([] { return SlowQuestion() != nullptr; }, "the question");
    Do([] {
        Check(Core::System::GetInstance().frame_limiter.IsFrameAdvancing(), "the game is paused");
    });
    Save(Text("slow-") + kind, [] { return SlowQuestion()->grab(); });
    const Lines before = ReadFile(ConfigFile("qt-config.ini"));
    const QStringList files = GameFiles();
    const bool has_file = !files.isEmpty();
    if (kind == Text("quit")) {
        Close();
        return;
    }
    const bool turns_off = kind != Text("keep");
    bool is_plain = false;
    Do([&] { is_plain = !CurrentStyle(); });
    if (controller && !is_plain) { // It does not get at windows of the system
        const auto button = turns_off ? SDL_CONTROLLER_BUTTON_A : SDL_CONTROLLER_BUTTON_B;
        controller->Press(button);
        std::this_thread::sleep_for(500ms);
        Do([] { Check(SlowQuestion() != nullptr, "a button of the game is no answer"); });
        std::this_thread::sleep_for(2s);
        controller->Press(button);
    } else {
        Press([] { return SlowQuestion(); },
              turns_off ? Text("Turn Off for This Game") : Text("Keep Them"));
    }
    Until([] { return !SlowQuestion() && IsRunning(); }, "the game to go on");
    Do([&] {
        Check(Fusion::Presets::HasEffects() != turns_off,
              turns_off ? "its effects are off" : "its effects stay");
        Check(Fusion::Presets::Current(Fusion::Presets::Global()) == Choice::Enhanced,
              "all other games keep Enhanced");
    });
    const Lines now = ReadFile(ConfigFile("qt-config.ini"));
    for (const char* const name : Effects) {
        const std::string key = std::string("Renderer/") + name;
        Check(Value(before, key) == Value(now, key), key + " is the same for all games");
    }
    Check(Value(now, "UI/watch_speed") == (turns_off ? "true" : "false"),
          turns_off ? "other games are watched" : "nobody asks again");
    if (has_file) {
        const Lines game =
            ReadFile(ConfigFile((std::string("custom/") + files.front().toStdString()).c_str()));
        for (const char* const name : Effects) {
            const std::string key = std::string("Renderer/") + name;
            const std::string own = Value(game, key + "\\use_global");
            Check((own == "false") == turns_off,
                  key + (turns_off ? " is off in the file of the game" : " is not in its file") +
                      ": " + own + ", " + Value(game, key));
        }
        Check(Value(game, "Renderer/resolution_factor\\use_global") != "false",
              "its resolution is that of all games");
    } else {
        Check(GameFiles().isEmpty(), "a program without an ID gets no file");
    }
    if (kind == Text("real")) {
        std::this_thread::sleep_for(12s);
        Save(Text("slow-real-after"), [] { return Main()->grab(); });
    }
    controller.reset();
    Close();
}

int RunCase(char* program, const QString& folder, const QString& kind, const QStringList& themes,
            const QString& game) {
    const QString theme = themes.front();
    SetFolder(folder);
    WriteQuietSettings();
    const bool slow = kind != Text("steps") && kind != Text("close");
    // Slow enough without a graphics card, whatever runs
    WriteSettings({{"UI/GameList/home_screen", theme != Text("none")},
                   {"UI/GameList/launcher_theme", theme},
                   {"UI/theme", themes.value(1, Text("default"))},
                   {"UI/watch_speed", slow}});
    if (slow) {
        WriteSettings({{"Renderer/resolution_factor", 3}});
        for (const char* const name : Effects) {
            const bool is_switch = std::string_view(name).starts_with("smooth");
            WriteSettings({{(std::string("Renderer/") + name).c_str(),
                            is_switch ? QVariant(true) : QVariant(1)}});
        }
    }
    const int result = Launch(
        program,
        [kind] {
            if (kind == Text("steps")) {
                CaseSteps();
            } else if (kind == Text("close")) {
                CaseClose();
            } else {
                CaseSlow(kind);
            }
        },
        slow ? game : QString{});
    if (kind == Text("close")) {
        Check(been_through == false, "a program that was closed has not shown the first steps");
    } else if (kind == Text("quit")) {
        Check(InMainFile("UI/watch_speed") == "true", "closing the program is no answer");
        Check(InMainFile("Renderer/smooth_motion") == "true", "and changes nothing");
    }
    std::printf("%d failed\n", Failures());
    return result != 0 || Failures() != 0;
}

} // Anonymous namespace

int main(int argc, char** argv) {
    Common::DetachedTasks detached_tasks;
    QString folder, kind, program;
    QStringList themes{Text("white"), Text("black"), Text("none")};
    QStringList sizes{Text("1280x720"), Text("900x600"), Text("480x320")};
    for (int i = 1; i < argc; ++i) {
        const QString text = QString::fromLocal8Bit(argv[i]);
        const QString value = i + 1 < argc ? QString::fromLocal8Bit(argv[i + 1]) : QString{};
        if (text == Text("--themes")) {
            themes = value.split(QLatin1Char(','), Qt::SkipEmptyParts);
        } else if (text == Text("--sizes")) {
            sizes = value.split(QLatin1Char(','), Qt::SkipEmptyParts);
        } else if (text == Text("--ratio")) {
            qputenv("QT_SCALE_FACTOR", value.toLocal8Bit());
        } else if (text == Text("--case")) {
            kind = value;
        } else if (text == Text("--program")) {
            program = QFileInfo(value).absoluteFilePath();
        } else {
            folder = QDir(text).absolutePath();
            continue;
        }
        ++i;
    }
    if (folder.isEmpty() || QFileInfo::exists(folder + Text("/user"))) {
        std::puts("Give the name of a new folder.");
        return 1;
    }
    QDir().mkpath(folder);
    const int result = kind.isEmpty() ? DrawPictures(argc, argv, folder, themes, sizes)
                                      : RunCase(argv[0], folder, kind, themes, program);
    detached_tasks.WaitForAllTasks();
    return result;
}
