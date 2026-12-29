// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <QEvent>
#include <QKeyEvent>
#include <QLayout>
#include <QResizeEvent>
#include <QScreen>
#include <QTimer>
#include "citra_qt/beside_window.h"

BesideWindow::BesideWindow(QWidget* parent) : QDialog(parent) {}

void BesideWindow::FitHeight() {
    if (!isWindow() || !isVisible() || size_by_player) {
        return;
    }
    layout()->activate();
    const QRect room = screen()->availableGeometry();
    const int frame = frameGeometry().height() - height();
    resize(width(), std::min(layout()->totalSizeHint().height(), room.height() - frame));
    is_fitted = true;
    if (const int below = frameGeometry().bottom() - room.bottom(); below > 0) {
        move(x(), y() - below);
    }
}

void BesideWindow::PlaceBeside(const QWidget& other) {
    adjustSize();
    const QScreen* const on = other.screen();
    if (!on) {
        return;
    }
    const QRect room = on->availableGeometry();
    const QRect there = other.frameGeometry();
    constexpr int GAP = 8;
    // Not known before it has been shown
    const QSize size = this->size() + (other.frameSize() - other.size());
    int x = there.right() + GAP;
    if (x + size.width() > room.right()) {
        x = there.left() - GAP - size.width();
        if (x < room.left()) {
            x = room.right() - size.width() - GAP; // Over the right edge of the picture
        }
    }
    const int y = std::clamp(there.top() + (there.height() - size.height()) / 2, room.top(),
                             std::max(room.top(), room.bottom() - size.height()));
    move(x, y);
}

bool BesideWindow::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        // Escape, the digits and so on are for this window. The other keys (F9 ...) and those with
        // Ctrl still do what they do in the game, to try something with another layout.
        auto* const key = static_cast<QKeyEvent*>(event);
        const bool is_function_key = key->key() >= Qt::Key_F1 && key->key() <= Qt::Key_F35;
        if (!is_function_key &&
            !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            event->accept();
            return true;
        }
    }
    if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) {
        QTimer::singleShot(0, this, &BesideWindow::FitHeight);
    } else if (event->type() == QEvent::Resize && event->spontaneous() && is_fitted) {
        size_by_player = true; // The ones from here are not spontaneous
    }
    return QDialog::event(event);
}

WrappedText::WrappedText(QWidget* parent) : QLabel(parent) {
    setWordWrap(true);
    setTextFormat(Qt::PlainText);
    setAlignment(Qt::AlignLeft | Qt::AlignTop);
}

bool WrappedText::hasHeightForWidth() const {
    return false;
}

QSize WrappedText::sizeHint() const {
    return {0, heightForWidth(width())};
}

QSize WrappedText::minimumSizeHint() const {
    return sizeHint();
}

void WrappedText::resizeEvent(QResizeEvent* event) {
    QLabel::resizeEvent(event);
    if (event->size().width() != event->oldSize().width()) {
        updateGeometry();
    }
}
