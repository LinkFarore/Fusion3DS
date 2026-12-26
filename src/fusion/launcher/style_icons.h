// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QColor>
#include <QIcon>
#include <QStyle>

class QPainter;

namespace Fusion::Launcher {

struct Look;

/// Symbols of windows and controls. The home screen has its own in Draw::Glyph.
enum class Sign {
    None,
    Information,
    Question,
    Warning,
    Critical,
    Up,
    Down,
    Left,
    Right,
    Check,
    Close,
    Plus,
    Minimize,
    Maximize,
    Restore,
    Folder,
    FolderOpen,
    NewFolder,
    File,
    Home,
    Computer,
    Drive,
    Trash,
    Save,
    Reload,
    Details,
    List,
};

/// Fills a square area with a symbol. The first four bring their own colors, folders and files too
/// if `color` is that of normal texts.
void PaintSign(QPainter& painter, Sign sign, const QRectF& area, const QColor& color,
               const Look& look);

/// An arrow head in the middle of an area.
void PaintChevron(QPainter& painter, Qt::ArrowType direction, const QPointF& center, double size,
                  const QColor& color, double width);

/// An icon in the colors that the application has when it is painted. Null if there is no symbol
/// of ours for it.
QIcon SignIcon(QStyle::StandardPixmap standard);

/// While it lives, these icons are painted in one color only, that of the text beside them.
class IconInk {
public:
    explicit IconInk(const QColor& color);
    ~IconInk();
    IconInk(const IconInk&) = delete;
    IconInk& operator=(const IconInk&) = delete;

private:
    const QColor before;
};

} // namespace Fusion::Launcher
