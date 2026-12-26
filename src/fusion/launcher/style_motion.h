// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <optional>
#include <QBasicTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>

class QWidget;

namespace Fusion::Launcher {

/// The short movements of controls: a style is only asked to paint, so this remembers what each
/// control looked like and paints it again until it has arrived. Nothing runs when nothing moves.
class Motion final : public QObject {
    Q_OBJECT

public:
    enum class Part { Hover, Press, On };

    explicit Motion(QObject* parent);

    /// The value to paint now, on the way to `target`. The first one of a control is there at once.
    double Value(const QWidget* widget, Part part, double target);

    /// 0 to 1 again and again, for a bar that does not know how far it is. Runs while it is seen.
    double Loop(const QWidget* widget, int milliseconds);

    void Forget(const QObject* widget);

protected:
    void timerEvent(QTimerEvent* event) override;

private:
    struct Move {
        double from = 0, to = 0;
        qint64 start = 0;
        bool running = false;

        double At(qint64 now) const;
    };
    struct Control {
        std::array<std::optional<Move>, 3> moves;
        qint64 looped = -1; ///< When Loop() was called last
    };

    Control& Find(const QWidget* widget);
    void Start();

    QHash<const QObject*, Control> controls;
    QElapsedTimer clock;
    QBasicTimer timer;
};

} // namespace Fusion::Launcher
