// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <memory>
#include <string>
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>

namespace Fusion::Launcher {

/// Lets the player use the home screen with a controller: with the buttons that are set up for the
/// games, or, if those are on the keyboard, with any controller that is plugged in.
class Gamepad final : public QObject {
    Q_OBJECT

public:
    enum class Button {
        Up,
        Down,
        Left,
        Right,
        Confirm,
        Back,
        Favorite,
        Options,
        PageLeft,
        PageRight,
        Launch,
        Menu, ///< HOME, or START and SELECT held together for a moment
        Count,
    };

    explicit Gamepad(QObject* parent = nullptr);
    ~Gamepad() override;

    /// Reads the settings again.
    void Reload();

    /// Buttons that are held at this moment do not count until they are pressed again.
    void SetActive(bool active);

    /// What is plugged in right now: the name of a controller that is known, "?" if there are only
    /// others, and nothing if there are none. `guid` names the kind of controller to look for
    /// first.
    static QString Connected(const std::string& guid = {});

    /// After a page that a game asked for: waits until the player lets go of the buttons A and B of
    /// the games, or the game would take the press for its own. At most half a second. For the
    /// thread of the game, not for the windows.
    static void WaitForRelease();

signals:
    /// Directions repeat while they are held.
    void Pressed(Fusion::Launcher::Gamepad::Button button, bool repeated);

private:
    static constexpr std::size_t NUM_BUTTONS = static_cast<std::size_t>(Button::Count);
    using State = std::array<bool, NUM_BUTTONS>;

    struct Devices;

    State Read();
    void Poll();

    std::unique_ptr<Devices> devices;
    QTimer timer;
    State last{};
    std::array<qint64, NUM_BUTTONS> next_repeat{};
    QElapsedTimer clock;
    qint64 both_since = 0; ///< Since when START and SELECT are held together
};

} // namespace Fusion::Launcher
