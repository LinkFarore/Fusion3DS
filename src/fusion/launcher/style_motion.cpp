// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <vector>
#include <QTimerEvent>
#include <QWidget>
#include "fusion/launcher/style_motion.h"

namespace Fusion::Launcher {

namespace {

constexpr int DURATION = 120;
constexpr int FRAME = 15;

} // Anonymous namespace

double Motion::Move::At(qint64 now) const {
    const double part = std::clamp(static_cast<double>(now - start) / DURATION, 0.0, 1.0);
    return from + (to - from) * (1 - std::pow(1 - part, 3));
}

Motion::Motion(QObject* parent) : QObject(parent) {
    clock.start();
}

Motion::Control& Motion::Find(const QWidget* widget) {
    const auto at = controls.find(widget);
    if (at != controls.end()) {
        return *at;
    }
    connect(widget, &QObject::destroyed, this, &Motion::Forget);
    return controls[widget];
}

void Motion::Forget(const QObject* widget) {
    controls.remove(widget);
}

void Motion::Start() {
    if (!timer.isActive()) {
        timer.start(FRAME, Qt::PreciseTimer, this);
    }
}

double Motion::Value(const QWidget* widget, Part part, double target) {
    if (!widget) {
        return target;
    }
    std::optional<Move>& move = Find(widget).moves[static_cast<std::size_t>(part)];
    if (!move) {
        move = Move{.from = target, .to = target};
        return target;
    }
    const qint64 now = clock.elapsed();
    if (move->to != target) {
        const double from = move->running ? move->At(now) : move->to;
        move = Move{.from = from, .to = target, .start = now, .running = true};
        Start();
    }
    return move->running ? move->At(now) : target;
}

double Motion::Loop(const QWidget* widget, int milliseconds) {
    if (!widget) {
        return 0;
    }
    const qint64 now = clock.elapsed();
    Find(widget).looped = now;
    Start();
    return static_cast<double>(now % milliseconds) / milliseconds;
}

void Motion::timerEvent(QTimerEvent* event) {
    if (event->timerId() != timer.timerId()) {
        return;
    }
    const qint64 now = clock.elapsed();
    bool any = false;
    for (auto control = controls.begin(); control != controls.end(); ++control) {
        bool moves = false;
        for (std::optional<Move>& move : control->moves) {
            if (move && move->running) {
                move->running = now - move->start < DURATION;
                moves = true;
            }
        }
        if (control->looped >= 0) {
            // It is painted again and again until it is hidden
            if (now - control->looped < 1000) {
                moves = true;
            } else {
                control->looped = -1;
            }
        }
        if (moves) {
            any = true;
            // Only things that the style has painted are in the list, and these are widgets
            const_cast<QWidget*>(static_cast<const QWidget*>(control.key()))->update();
        }
    }
    if (!any) {
        timer.stop();
    }
}

} // namespace Fusion::Launcher
