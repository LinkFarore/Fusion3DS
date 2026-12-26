// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <initializer_list>
#include <QColor>
#include <QPalette>
#include "fusion/launcher/theme.h"

namespace Fusion::Launcher {

/// The colors for windows, menus and controls that go with a theme. All texts are easy to read on
/// what they stand on, whatever the theme brings along.
struct Look {
    bool dark = false; ///< Light texts on a dark card

    QColor card;   ///< Opaque: what a panel, a menu or a page of settings is made of
    QColor raised; ///< Opaque: a group of settings on a card
    QColor field;  ///< Opaque: where one types or chooses
    QColor line;   ///< Thin borders
    QColor edge;   ///< The border of a field, and a switch that is off
    QColor text;
    QColor muted; ///< Less important texts
    QColor disabled;

    QColor accent;    ///< What is switched on, chosen or filled
    QColor on_accent; ///< Texts and symbols on it
    QColor focus;     ///< The ring around the control that has the keyboard
    QColor marked;    ///< Opaque: behind a setting that has a value of its own

    Gradient button; ///< The main button of a panel
    QColor button_text, button_border;
    Gradient back; ///< All other buttons
    QColor back_text, back_border;

    QColor danger;      ///< Symbols of errors
    QColor danger_text; ///< The same for texts
    QColor warning;
};

Look LookOf(const Theme& theme);

QPalette PaletteOf(const Look& look);

/// To make colors from colors.
namespace Tone {

/// `part` of the way from one color to the other.
QColor Mix(const QColor& from, const QColor& to, double part);

/// With this much of its opacity.
QColor Faded(QColor color, double part);

/// With this much of its opacity, or with more if it takes that to read it on the background.
QColor FadedReadable(const QColor& color, const QColor& background, double part, double contrast);

/// 1 (the same) to 21 (black and white), as web pages count it.
double Contrast(const QColor& a, const QColor& b);

/// The color itself, or on the way to white or black until it can be seen on all of these.
QColor Readable(const QColor& color, std::initializer_list<QColor> backgrounds, double contrast);

} // namespace Tone

} // namespace Fusion::Launcher
