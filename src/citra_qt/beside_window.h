// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QDialog>
#include <QLabel>

/// A small window that stays open beside a running game, such as the ones with sliders for the
/// picture. Keys that the game knows still reach it. The window is as high as what is in it, unless
/// the player has changed its size.
class BesideWindow : public QDialog {
    Q_OBJECT

public:
    explicit BesideWindow(QWidget* parent = nullptr);

    /// Moves it to where it covers as little as possible of the window with the game.
    void PlaceBeside(const QWidget& other);

protected:
    bool event(QEvent* event) override;

private:
    void FitHeight();

    bool is_fitted = false;
    bool size_by_player = false;
};

/// A text of a few lines. A layout with an ordinary one gives all of it the height that it wants,
/// and in a small window the buttons would be out of sight instead of some sliders.
class WrappedText final : public QLabel {
public:
    explicit WrappedText(QWidget* parent);

    bool hasHeightForWidth() const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void resizeEvent(QResizeEvent* event) override;
};
