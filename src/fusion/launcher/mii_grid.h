// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include <vector>
#include <QScrollArea>
#include <QString>
#include <QTimer>
#include "common/archives.h"
#include "core/hle/mii.h"

namespace Fusion::Launcher {

/// The faces of Miis side by side, to choose one of them.
class MiiGrid final : public QScrollArea {
    Q_OBJECT

public:
    struct Entry {
        Mii::MiiData mii;
        QString name;
        bool is_allowed = true; ///< Otherwise it is faint and cannot be chosen
    };

    /// `first` is marked at the beginning.
    MiiGrid(std::vector<Entry> entries, int first, QWidget* parent = nullptr);
    ~MiiGrid() override;

    /// The marked one.
    int Current() const {
        return current;
    }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void Chosen(int index); ///< Clicked, or confirmed with a key or a button

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    class Tile;
    struct Painter;

    QSize TileSize() const;
    int Gap() const;
    int Count() const;
    void Arrange();
    /// Draws the faces again if they do not have the size in which they are shown.
    void CheckPictures();
    void Mark(int index);
    /// With the arrow keys. Returns false if there is nothing in that direction.
    bool Move(int from, int key);
    void Draw();

    std::vector<Tile*> tiles;
    std::unique_ptr<Painter> painter;
    QTimer redraw;
    int current = 0;
    int columns = 0;    ///< 0 before the first Arrange()
    int drawn_size = 0; ///< In pixels of the screen
};

} // namespace Fusion::Launcher
