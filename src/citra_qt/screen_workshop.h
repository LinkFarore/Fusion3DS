// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <optional>
#include <vector>
#include <QDialog>
#include <QImage>
#include "common/common_types.h"
#include "fusion/screens/pieces.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;

namespace ScreenWorkshop {

/// Both screens of the game as they are now, and what is made of them
struct Scene {
    QImage upper;
    QImage lower;
    /// Of the game's window, in its pixels, with the console held normally
    u32 width;
    u32 height;
    Fusion::Pieces::Pages pages;
    u32 page;                    ///< The one that is shown
    Fusion::Pieces::Pages ready; ///< Those that come with Fusion3DS for this game
};

/// One screen, on which the player draws a box around what a piece shall be
class CutView final : public QWidget {
    Q_OBJECT

public:
    explicit CutView(QWidget* parent);

    void Show(const QImage& picture, bool is_upper);
    /// The box of the selected piece. It can be moved and pulled.
    void SetBox(const std::optional<Fusion::Pieces::Rect>& box);

    QSize sizeHint() const override;

signals:
    void Cut(const Fusion::Pieces::Rect& box);
    /// `is_done` once the mouse is let go
    void Changed(const Fusion::Pieces::Rect& box, bool is_done);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    /// Which sides of the box go with the mouse
    struct Grip {
        bool left = false;
        bool top = false;
        bool right = false;
        bool bottom = false;
        [[nodiscard]] bool Is() const {
            return left || top || right || bottom;
        }
    };
    [[nodiscard]] QRectF Area() const; ///< Where the screen is painted
    [[nodiscard]] QPointF ToScreen(const QPointF& point) const;
    [[nodiscard]] QRectF ToWidget(const Fusion::Pieces::Rect& box) const;
    [[nodiscard]] Grip GripAt(const QPointF& point) const;
    void UpdateCursor(const QPointF& point);

    QImage picture;
    int width = 320; ///< Of the screen, in the console's pixels
    std::optional<Fusion::Pieces::Rect> box;
    std::optional<QPointF> mouse;
    QPointF pressed; ///< Both in the console's pixels
    Fusion::Pieces::Rect box_before;
    Grip grip;
    bool is_new = false;
    bool is_held = false;
};

/// The game's window with the pieces, where the player puts them
class PlaceView final : public QWidget {
    Q_OBJECT

public:
    explicit PlaceView(QWidget* parent);

    void Show(const Scene& scene, int selected);
    QSize sizeHint() const override;

signals:
    void Selected(int piece);
    void Changed(const Fusion::Pieces::Piece& piece, bool is_done);
    void RemoveWanted();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    enum class Grip { None, Move, TopLeft, TopRight, BottomLeft, BottomRight };

    [[nodiscard]] QRectF Area() const;
    [[nodiscard]] QPointF ToWindow(const QPointF& point) const;
    [[nodiscard]] QRectF ToWidget(const QRectF& rect) const;
    [[nodiscard]] Grip GripAt(const QPointF& point) const; ///< Of the selected piece
    [[nodiscard]] int PieceAt(const QPointF& point) const;
    [[nodiscard]] Fusion::Pieces::Rect RectOf(int piece) const;

    const Scene* scene = nullptr;
    int selected = -1;
    Grip grip = Grip::None;
    QPointF pressed;
    Fusion::Pieces::Rect rect_before;
    bool has_moved = false;
};

/// Where players cut pieces out of the screens of a game and put them on the big picture. It keeps
/// nothing by itself: with Accepted, the caller takes Made().
class Dialog final : public QDialog {
    Q_OBJECT

public:
    Dialog(Scene scene, QWidget* parent);
    ~Dialog() override;

    /// The pages without those that have nothing in them, and which one was shown last
    [[nodiscard]] Fusion::Pieces::Pages Made() const;
    [[nodiscard]] u32 MadePage() const;

    void reject() override;

private:
    struct Step {
        Fusion::Pieces::Pages pages;
        u32 page;
        int piece;
    };

    [[nodiscard]] Fusion::Pieces::Page& Page();
    [[nodiscard]] Fusion::Pieces::Piece* Piece(); ///< The selected one
    void AddPiece(const Fusion::Pieces::Rect& from);
    void RemovePiece();
    void Select(int piece);
    void AddPage(bool is_copy);
    void RenamePage();
    /// The numbers of the pages have changed, so the taps that lead to one have to as well.
    void LeadElsewhere(const std::function<u32(u32)>& change);
    void RemovePage();
    void ShowPage(int page);
    void Keep(); ///< After each change: the next step to undo
    void GoTo(std::size_t step);
    void Update();
    [[nodiscard]] QString NameOf(u32 page) const;

    Scene scene;
    int piece = -1;
    std::vector<Step> steps;
    std::size_t step = 0;
    bool is_updating = false;

    QComboBox* source;
    CutView* cut_view;
    PlaceView* place_view;
    QComboBox* page_list;
    QPushButton* rename_page;
    QPushButton* remove_page;
    QPushButton* new_page;
    QPushButton* copy_page;
    QComboBox* big_screen;
    QCheckBox* small_screen;
    QSlider* opacity;
    QLabel* opacity_name;
    QCheckBox* taps;
    QLabel* next_page_name;
    QComboBox* next_page;
    QPushButton* ready;
    QPushButton* remove_piece;
    QPushButton* undo;
    QPushButton* redo;
    QPushButton* use;
};

} // namespace ScreenWorkshop
