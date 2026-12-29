// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <optional>
#include <thread>
#include <vector>
#include <QAbstractButton>
#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QLabel>
#include <QMainWindow>
#include <QPixmap>
#include <QSettings>
#include "common/file_util.h"
#include "driver.h"
#include "fusion/launcher/popups.h"

int LaunchQtFrontend(int argc, char* argv[]);

using namespace std::chrono_literals;

namespace Driver {

namespace {

QString folder;
int failures = 0;

std::function<void()> steps;
std::optional<std::thread> thread;

/// Called by Qt as soon as there is an application, which LaunchQtFrontend() makes itself.
void StartThread() {
    if (steps) {
        thread.emplace(steps);
    }
}

} // Anonymous namespace

void SetFolder(const QString& new_folder) {
    folder = new_folder;
}

const QString& Folder() {
    return folder;
}

QString ConfigFile(const char* name) {
    return folder + QStringLiteral("/user/config/") + QLatin1String(name);
}

void WriteSettings(std::initializer_list<std::pair<const char*, QVariant>> settings) {
    QDir().mkpath(ConfigFile(""));
    QSettings file(ConfigFile("qt-config.ini"), QSettings::IniFormat);
    for (const auto& [name, value] : settings) {
        file.setValue(QLatin1String(name), value);
    }
}

void WriteQuietSettings() {
    WriteSettings({
        {"UI/confirmClose", false},
        {"UI/firstStart", false},
        {"UI/pauseWhenInBackground", false},
        {"UI/setup_seen", true},
        {"UI/news_seen", QStringLiteral("99.0")},
    });
}

int Launch(char* program, std::function<void()> new_steps, const QString& game) {
    steps = std::move(new_steps);
    FileUtil::SetUserPath(folder.toStdString() + "/user/");
    QByteArray game_name = game.toLocal8Bit();
    std::vector<char*> arguments{program};
    if (!game.isEmpty()) {
        arguments.push_back(game_name.data());
    }
    const int count = static_cast<int>(arguments.size());
    arguments.push_back(nullptr);
    const int result = LaunchQtFrontend(count, arguments.data());
    if (thread) {
        thread->join();
    }
    return result;
}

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

void Check(bool is_so, const std::string& what) {
    std::printf("%s %s\n", is_so ? "ok    " : "FAILED", what.c_str());
    std::fflush(stdout);
    failures += !is_so;
}

int Failures() {
    return failures;
}

void Do(const std::function<void()>& what) {
    QMetaObject::invokeMethod(qApp, what, Qt::BlockingQueuedConnection);
}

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

void Rest() {
    std::this_thread::sleep_for(450ms);
}

void Press(std::function<QWidget*()> in, const QString& text) {
    Start([in = std::move(in), text] {
        QWidget* const window = in();
        if (auto* const button = window ? Button(window, text) : nullptr) {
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
        } else {
            Check(false, std::string("there is no action ") + action);
        }
    });
}

void Pad(std::initializer_list<Fusion::Launcher::Gamepad::Button> buttons) {
    for (const auto button : buttons) {
        Start([button] { Fusion::Launcher::Popups::HandleButton(button); });
        std::this_thread::sleep_for(120ms);
    }
}

void Save(const QString& name, const std::function<QPixmap()>& take) {
    Rest();
    Do([&] {
        const QString file = folder + QLatin1Char('/') + name + QStringLiteral(".png");
        Check(take().save(file), file.toStdString());
    });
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

QWidget* Front() {
    QWidget* const modal = QApplication::activeModalWidget();
    return modal ? modal : Main();
}

QAbstractButton* Button(QWidget* in, const QString& text) {
    for (auto* const button : in->findChildren<QAbstractButton*>()) {
        if (button->isVisible() && button->text().remove(QLatin1Char('&')) == text) {
            return button;
        }
    }
    return nullptr;
}

void Choose(QComboBox* list, const char* text) {
    list->setCurrentIndex(list->findText(QString::fromUtf8(text)));
    emit list->activated(list->currentIndex());
}

bool Says(const QWidget* in, const char* words) {
    const auto labels = in->findChildren<QLabel*>();
    return std::ranges::any_of(labels, [words](const QLabel* label) {
        return label->isVisible() && label->text().contains(QLatin1String(words));
    });
}

} // namespace Driver

static void StartDriver() {
    Driver::StartThread();
}
Q_COREAPP_STARTUP_FUNCTION(StartDriver)
