// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QString>
#include "fusion/launcher/theme.h"

namespace Fusion::Launcher::Draw {

enum class Glyph {
    Menu,
    Settings,
    Search,
    Star,
    StarOutline,
    Sort,
    Themes,
    BigTiles,
    SmallTiles,
    Left,
    Right,
    Plus,
    Folder,
    NewFolder,
    Pencil,
    Out,
    Download,
    Play,
    Lightning,
    More,
    Trash,
    Check,
    Note,
    Speaker,
    Close,
    Console,
    Picture,
    Controller,
};

/// Fills a square area with a symbol.
void Symbol(QPainter& painter, Glyph glyph, const QRectF& area, const QColor& color);

enum class Weight { Normal, Bold, Heavy };

/// The rounded font of the home screen.
QFont Font(double pixels, Weight weight = Weight::Normal);

/// One line, shortened with dots where it does not fit. Returns the width that it takes.
double Text(QPainter& painter, const QString& text, const QRectF& area, const QFont& font,
            const QColor& color, Qt::Alignment alignment = Qt::AlignLeft | Qt::AlignVCenter,
            const QColor& shadow = {});

/// White or black, whichever is easier to see on this color.
QColor ReadableOn(const QColor& color);

/// A panel or bar.
void Panel(QPainter& painter, const QRectF& area, double radius, const QColor& fill,
           const QColor& border = {}, double border_width = 0);

/// The four corners around the chosen tile. `glow` is 0 to 1.
void Cursor(QPainter& painter, const QRectF& area, const Theme& theme, double thickness,
            double glow);

/// A glossy button. `press` and `hover` are 0 to 1.
void Button(QPainter& painter, const QRectF& area, double radius, const Gradient& gradient,
            const QColor& border, double border_width, double hover, double press);

/// Cuts a background so that it fills an area without being stretched. `frame` chooses one of three
/// pictures side by side, `pan` (0 to 1) the place in a wide one.
QRectF Cover(const QSize& picture, Theme::Motion motion, const QSizeF& area, int frame, double pan);

/// A small picture of the home screen with this theme.
QImage Preview(const Theme& theme, const QSize& size);

} // namespace Fusion::Launcher::Draw
