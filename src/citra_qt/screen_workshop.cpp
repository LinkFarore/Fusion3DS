// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>
#include <utility>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include "citra_qt/popups.h"
#include "citra_qt/screen_workshop.h"
#include "common/settings.h"
#include "core/3ds.h"
#include "core/frontend/framebuffer_layout.h"
#include "fusion/screens/small_screen.h"

namespace ScreenWorkshop {

using Fusion::Pieces::Rect;

namespace {

constexpr int ScreenHeight = 240;
constexpr int UpperWidth = 400;
constexpr int LowerWidth = 320;
constexpr float SnapDistance = 7.0f; ///< In pixels of the page, as is everything below
constexpr qreal GripSize = 9.0;
constexpr qreal HandleSize = 9.0;

/// The game's window with this page
struct Window {
    Fusion::Pieces::Space space;
    std::optional<Rect> small_screen;
    float small_opacity = 1.0f;
};

Window WindowOf(const Scene& scene, const Fusion::Pieces::Page& page) {
    const auto layout = Layout::OverlayLayout(scene.width, scene.height, page.is_lower_big, false,
                                              Settings::values.large_screen_proportion.GetValue(),
                                              Settings::values.small_screen_position.GetValue(),
                                              page.hides_small_screen, Layout::SmallScreenPlace());
    Window window{
        .space = {.window = {0, 0, scene.width, scene.height},
                  .picture = page.is_lower_big ? layout.bottom_screen : layout.top_screen,
                  .picture_height = Core::kScreenTopHeight,
                  .upper_width = Settings::GetTopScreenWidth()},
        .small_screen = {},
    };
    if (!page.hides_small_screen) {
        window.small_screen = page.is_lower_big ? layout.top_screen : layout.bottom_screen;
        window.small_opacity = page.is_lower_big ? layout.top_opacity : layout.bottom_opacity;
    }
    return window;
}

QRectF ToQt(const Rect& rect) {
    return QRectF(QPointF(rect.left, rect.top), QPointF(rect.right, rect.bottom));
}

/// The largest rectangle of this shape in the middle of another
QRectF Fit(const QRectF& room, qreal width, qreal height) {
    const qreal scale = std::min(room.width() / width, room.height() / height);
    QRectF rect(0, 0, width * scale, height * scale);
    rect.moveCenter(room.center());
    return rect;
}

/// The part of a picture of a screen that belongs to a part of the screen
QRectF PartOf(const QImage& picture, const QRectF& from, int screen_width) {
    const qreal along = static_cast<qreal>(picture.width()) / screen_width;
    const qreal down = static_cast<qreal>(picture.height()) / ScreenHeight;
    return {from.x() * along, from.y() * down, from.width() * along, from.height() * down};
}

/// A frame that can be seen on every picture
void PaintFrame(QPainter& painter, const QRectF& rect, const QColor& color, qreal width = 2.0) {
    painter.setBrush(Qt::NoBrush);
    painter.setPen(
        QPen(QColor(0, 0, 0, 160), width + 2.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    painter.drawRect(rect);
    painter.setPen(QPen(color, width, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    painter.drawRect(rect);
}

void PaintHandle(QPainter& painter, const QPointF& at, const QColor& color) {
    QRectF rect(0, 0, HandleSize, HandleSize);
    rect.moveCenter(at);
    painter.fillRect(rect.adjusted(-1, -1, 1, 1), QColor(0, 0, 0, 160));
    painter.fillRect(rect, Qt::white);
    painter.fillRect(rect.adjusted(2, 2, -2, -2), color);
}

constexpr QColor Marked(0x15, 0x58, 0xC9);

std::pair<int, int> Arrow(const QKeyEvent& event) {
    switch (event.key()) {
    case Qt::Key_Left:
        return {-1, 0};
    case Qt::Key_Right:
        return {1, 0};
    case Qt::Key_Up:
        return {0, -1};
    case Qt::Key_Down:
        return {0, 1};
    default:
        return {0, 0};
    }
}

/// Names can come from others, so nothing in them may change how the text around them looks.
QString Shown(const std::string& name) {
    QString text = QString::fromStdString(name);
    text.removeIf([](QChar c) { return !c.isPrint() || c == QChar::ReplacementCharacter; });
    return text.simplified();
}

} // Anonymous namespace

// Cutting

CutView::CutView(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(240, 180);
    QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setSizePolicy(policy);
}

QSize CutView::sizeHint() const {
    return {480, 360};
}

void CutView::Show(const QImage& picture_, bool is_upper) {
    picture = picture_;
    width = is_upper ? UpperWidth : LowerWidth;
    update();
}

void CutView::SetBox(const std::optional<Rect>& box_) {
    box = box_;
    update();
}

QRectF CutView::Area() const {
    return Fit(QRectF(rect()).adjusted(2, 2, -2, -2), width, ScreenHeight);
}

QPointF CutView::ToScreen(const QPointF& point) const {
    const QRectF area = Area();
    return {(point.x() - area.x()) * width / area.width(),
            (point.y() - area.y()) * ScreenHeight / area.height()};
}

QRectF CutView::ToWidget(const Rect& of) const {
    const QRectF area = Area();
    const qreal scale = area.height() / ScreenHeight;
    return {area.x() + of.left * scale, area.y() + of.top * scale, of.GetWidth() * scale,
            of.GetHeight() * scale};
}

CutView::Grip CutView::GripAt(const QPointF& point) const {
    if (!box) {
        return {};
    }
    const QRectF rect = ToWidget(*box);
    if (!rect.adjusted(-GripSize, -GripSize, GripSize, GripSize).contains(point)) {
        return {};
    }
    // A small box keeps some room in its middle, where it is moved.
    const qreal inside_x = std::min(GripSize, rect.width() / 4);
    const qreal inside_y = std::min(GripSize, rect.height() / 4);
    Grip at{
        .left = point.x() < rect.left() + inside_x,
        .top = point.y() < rect.top() + inside_y,
        .right = point.x() > rect.right() - inside_x,
        .bottom = point.y() > rect.bottom() - inside_y,
    };
    if (!at.Is()) {
        at = {true, true, true, true};
    }
    return at;
}

void CutView::UpdateCursor(const QPointF& point) {
    const Grip at = GripAt(point);
    if (!at.Is()) {
        setCursor(Qt::CrossCursor);
    } else if (at.left && at.right) {
        setCursor(Qt::SizeAllCursor);
    } else if ((at.left && at.top) || (at.right && at.bottom)) {
        setCursor(Qt::SizeFDiagCursor);
    } else if ((at.left && at.bottom) || (at.right && at.top)) {
        setCursor(Qt::SizeBDiagCursor);
    } else {
        setCursor(at.left || at.right ? Qt::SizeHorCursor : Qt::SizeVerCursor);
    }
}

void CutView::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const QRectF area = Area();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(area, picture, QRectF(picture.rect()));
    if (box) {
        // Everything but the piece is darker.
        const QRectF rect = ToWidget(*box);
        painter.save();
        painter.setClipRegion(QRegion(area.toAlignedRect()).subtracted(rect.toRect()));
        painter.fillRect(area, QColor(0, 0, 0, 110));
        painter.restore();
        PaintFrame(painter, rect, Marked);
        for (const QPointF& corner :
             {rect.topLeft(), rect.topRight(), rect.bottomLeft(), rect.bottomRight()}) {
            PaintHandle(painter, corner, Marked);
        }
    }
    if (!is_held || !mouse) {
        return;
    }
    // The pixels around the mouse, large, on the side where it is not
    constexpr int Cells = 15;
    constexpr qreal Cell = 8;
    const QPointF at = ToScreen(*mouse);
    QRectF lens(0, 0, Cells * Cell, Cells * Cell);
    lens.moveTop(area.top() + 6);
    if (at.x() < width / 2.0) {
        lens.moveRight(area.right() - 6);
    } else {
        lens.moveLeft(area.left() + 6);
    }
    const int left = std::clamp(static_cast<int>(at.x()) - Cells / 2, 0, width - Cells);
    const int top = std::clamp(static_cast<int>(at.y()) - Cells / 2, 0, ScreenHeight - Cells);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter.drawImage(lens, picture, PartOf(picture, QRectF(left, top, Cells, Cells), width));
    painter.setClipRect(lens);
    if (box) {
        const QRectF rect(lens.x() + (static_cast<int>(box->left) - left) * Cell,
                          lens.y() + (static_cast<int>(box->top) - top) * Cell,
                          box->GetWidth() * Cell, box->GetHeight() * Cell);
        PaintFrame(painter, rect, Marked, 1.0);
    }
    painter.setClipping(false);
    PaintFrame(painter, lens, Qt::white, 1.0);
}

void CutView::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    mouse = event->position();
    pressed = ToScreen(*mouse);
    grip = GripAt(*mouse);
    is_new = !grip.Is();
    is_held = true;
    if (is_new) {
        const u32 x = static_cast<u32>(std::clamp(static_cast<int>(pressed.x()), 0, width - 1));
        const u32 y =
            static_cast<u32>(std::clamp(static_cast<int>(pressed.y()), 0, ScreenHeight - 1));
        box = Rect{x, y, x + 1, y + 1};
        grip.right = grip.bottom = true;
    }
    box_before = *box;
    update();
}

void CutView::mouseMoveEvent(QMouseEvent* event) {
    mouse = event->position();
    if (!is_held) {
        UpdateCursor(*mouse);
        return;
    }
    const QPointF at = ToScreen(*mouse);
    const int x = static_cast<int>(std::lround(at.x() - pressed.x()));
    const int y = static_cast<int>(std::lround(at.y() - pressed.y()));
    const auto along = [](u32 from, u32 to, int away, bool moves_from, bool moves_to, int most) {
        int start = static_cast<int>(from);
        int end = static_cast<int>(to);
        if (moves_from && moves_to) {
            away = std::clamp(away, -start, most - end);
            return std::pair{static_cast<u32>(start + away), static_cast<u32>(end + away)};
        }
        // A side can go past the other one.
        (moves_from ? start : end) += moves_from || moves_to ? away : 0;
        if (start > end) {
            std::swap(start, end);
        }
        start = std::clamp(start, 0, most - 1);
        end = std::clamp(end, start + 1, most);
        return std::pair{static_cast<u32>(start), static_cast<u32>(end)};
    };
    const auto [left, right] =
        along(box_before.left, box_before.right, x, grip.left, grip.right, width);
    const auto [top, bottom] =
        along(box_before.top, box_before.bottom, y, grip.top, grip.bottom, ScreenHeight);
    box = Rect{left, top, right, bottom};
    if (!is_new) {
        emit Changed(*box, false);
    }
    update();
}

void CutView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !is_held) {
        return;
    }
    is_held = false;
    if (!is_new) {
        emit Changed(*box, true);
    } else if (box->GetWidth() >= 4 && box->GetHeight() >= 4) {
        emit Cut(*box);
    } else {
        // Only a click beside the box
        box.reset();
        emit Cut({});
    }
    UpdateCursor(event->position());
    update();
}

void CutView::leaveEvent(QEvent*) {
    mouse.reset();
}

void CutView::keyPressEvent(QKeyEvent* event) {
    const auto [x, y] = Arrow(*event);
    if (!box || (x == 0 && y == 0)) {
        QWidget::keyPressEvent(event);
        return;
    }
    const bool is_size = event->modifiers() & Qt::ShiftModifier;
    int left = static_cast<int>(box->left);
    int top = static_cast<int>(box->top);
    int right = static_cast<int>(box->right) + x;
    int bottom = static_cast<int>(box->bottom) + y;
    if (!is_size) {
        left += x;
        top += y;
    }
    if (left < 0 || top < 0 || right > width || bottom > ScreenHeight || right <= left ||
        bottom <= top) {
        return;
    }
    box = Rect{static_cast<u32>(left), static_cast<u32>(top), static_cast<u32>(right),
               static_cast<u32>(bottom)};
    emit Changed(*box, true);
    update();
}

// Placing

PlaceView::PlaceView(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(280, 170);
    QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setSizePolicy(policy);
}

QSize PlaceView::sizeHint() const {
    return {640, 360};
}

void PlaceView::Show(const Scene& scene_, int selected_) {
    scene = &scene_;
    selected = selected_;
    update();
}

QRectF PlaceView::Area() const {
    return Fit(QRectF(rect()).adjusted(2, 2, -2, -2), scene->width, scene->height);
}

QPointF PlaceView::ToWindow(const QPointF& point) const {
    const QRectF area = Area();
    return (point - area.topLeft()) * scene->width / area.width();
}

QRectF PlaceView::ToWidget(const QRectF& of) const {
    const QRectF area = Area();
    const qreal scale = area.width() / scene->width;
    return {area.topLeft() + of.topLeft() * scale, of.size() * scale};
}

Rect PlaceView::RectOf(int piece) const {
    const auto& page = scene->pages[scene->page];
    return Fusion::Pieces::Arrange(WindowOf(*scene, page).space,
                                   page.pieces[static_cast<std::size_t>(piece)])
        .rect;
}

int PlaceView::PieceAt(const QPointF& point) const {
    const QPointF at = ToWindow(point);
    for (int i = static_cast<int>(scene->pages[scene->page].pieces.size()) - 1; i >= 0; --i) {
        if (ToQt(RectOf(i)).contains(at)) {
            return i;
        }
    }
    return -1;
}

PlaceView::Grip PlaceView::GripAt(const QPointF& point) const {
    if (selected < 0) {
        return Grip::None;
    }
    const QRectF rect = ToWidget(ToQt(RectOf(selected)));
    const auto is_near = [&point](const QPointF& corner) {
        return std::max(std::abs(corner.x() - point.x()), std::abs(corner.y() - point.y())) <=
               GripSize;
    };
    if (is_near(rect.bottomRight())) {
        return Grip::BottomRight;
    }
    if (is_near(rect.topLeft())) {
        return Grip::TopLeft;
    }
    if (is_near(rect.topRight())) {
        return Grip::TopRight;
    }
    if (is_near(rect.bottomLeft())) {
        return Grip::BottomLeft;
    }
    return rect.contains(point) ? Grip::Move : Grip::None;
}

void PlaceView::paintEvent(QPaintEvent*) {
    if (!scene) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const auto& page = scene->pages[scene->page];
    const Window window = WindowOf(*scene, page);
    painter.fillRect(Area(), QColor::fromRgbF(Settings::values.bg_red.GetValue(),
                                              Settings::values.bg_green.GetValue(),
                                              Settings::values.bg_blue.GetValue()));
    const QImage& big = page.is_lower_big ? scene->lower : scene->upper;
    const QImage& other = page.is_lower_big ? scene->upper : scene->lower;
    painter.drawImage(ToWidget(ToQt(window.space.picture)), big, QRectF(big.rect()));
    if (window.small_screen) {
        painter.setOpacity(window.small_opacity);
        painter.drawImage(ToWidget(ToQt(*window.small_screen)), other, QRectF(other.rect()));
        painter.setOpacity(1.0);
    }
    for (int i = 0; i < static_cast<int>(page.pieces.size()); ++i) {
        const auto& piece = page.pieces[static_cast<std::size_t>(i)];
        const QImage& picture = piece.is_upper ? scene->upper : scene->lower;
        const QRectF rect = ToWidget(ToQt(Fusion::Pieces::Arrange(window.space, piece).rect));
        painter.setOpacity(piece.opacity / 100.0);
        painter.drawImage(
            rect, picture,
            PartOf(picture, ToQt(piece.from), piece.is_upper ? UpperWidth : LowerWidth));
        painter.setOpacity(1.0);
        if (i == selected) {
            PaintFrame(painter, rect, Marked);
            for (const QPointF& corner :
                 {rect.topLeft(), rect.topRight(), rect.bottomLeft(), rect.bottomRight()}) {
                PaintHandle(painter, corner, Marked);
            }
        } else if (piece.opacity < 20) {
            // One that is hardly seen
            painter.setPen(QPen(Qt::white, 1, Qt::DashLine));
            painter.drawRect(rect);
        }
    }
}

void PlaceView::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !scene) {
        return;
    }
    grip = GripAt(event->position());
    if (grip == Grip::None || grip == Grip::Move) {
        // One on top of the selected one comes first.
        const int there = PieceAt(event->position());
        if (there != selected) {
            emit Selected(there);
        }
        grip = selected < 0 ? Grip::None : Grip::Move;
    }
    if (grip != Grip::None) {
        rect_before = RectOf(selected);
        pressed = ToWindow(event->position());
        has_moved = false;
    }
}

void PlaceView::mouseMoveEvent(QMouseEvent* event) {
    if (!scene) {
        return;
    }
    if (grip == Grip::None) {
        switch (GripAt(event->position())) {
        case Grip::TopLeft:
        case Grip::BottomRight:
            setCursor(Qt::SizeFDiagCursor);
            break;
        case Grip::TopRight:
        case Grip::BottomLeft:
            setCursor(Qt::SizeBDiagCursor);
            break;
        default:
            setCursor(PieceAt(event->position()) >= 0 ? Qt::SizeAllCursor : Qt::ArrowCursor);
            break;
        }
        return;
    }
    const auto& page = scene->pages[scene->page];
    const auto& piece = page.pieces[static_cast<std::size_t>(selected)];
    const auto space = WindowOf(*scene, page).space;
    const QPointF away = ToWindow(event->position()) - pressed;
    const qreal scale = scene->width / Area().width();
    if (!has_moved && std::hypot(away.x(), away.y()) < 3 * scale) {
        return; // Only a click so far
    }
    has_moved = true;

    const int window_width = static_cast<int>(scene->width);
    const int window_height = static_cast<int>(scene->height);
    const int width = static_cast<int>(rect_before.GetWidth());
    const int height = static_cast<int>(rect_before.GetHeight());
    Rect wanted;
    if (grip == Grip::Move) {
        const int left =
            std::clamp(static_cast<int>(rect_before.left) + static_cast<int>(std::lround(away.x())),
                       0, window_width - width);
        const int top =
            std::clamp(static_cast<int>(rect_before.top) + static_cast<int>(std::lround(away.y())),
                       0, window_height - height);
        wanted = {static_cast<u32>(left), static_cast<u32>(top), static_cast<u32>(left + width),
                  static_cast<u32>(top + height)};
        if (!(event->modifiers() & Qt::AltModifier)) {
            std::vector<Rect> others;
            for (int i = 0; i < static_cast<int>(page.pieces.size()); ++i) {
                if (i != selected) {
                    others.push_back(RectOf(i));
                }
            }
            wanted = Fusion::Pieces::Snapped(space, wanted, others,
                                             SnapDistance * static_cast<float>(scale));
        }
    } else {
        // The corner on the other side stays, and so does the shape.
        const bool is_left = grip == Grip::TopLeft || grip == Grip::BottomLeft;
        const bool is_top = grip == Grip::TopLeft || grip == Grip::TopRight;
        const qreal wider = 1.0 + (is_left ? -away.x() : away.x()) / width;
        const qreal higher = 1.0 + (is_top ? -away.y() : away.y()) / height;
        const int right = static_cast<int>(rect_before.right);
        const int bottom = static_cast<int>(rect_before.bottom);
        const qreal room_x = is_left ? right : window_width - static_cast<int>(rect_before.left);
        const qreal room_y = is_top ? bottom : window_height - static_cast<int>(rect_before.top);
        // At least so large that it can be taken again
        const qreal least = 12 * scale / std::min(width, height);
        const qreal most = std::min(room_x / width, room_y / height);
        const qreal size = std::min(std::max({wider, higher, least}), most);
        const u32 new_width = static_cast<u32>(std::max(std::lround(width * size), 1l));
        const u32 new_height = static_cast<u32>(std::max(std::lround(height * size), 1l));
        const u32 left = is_left ? static_cast<u32>(right) - new_width : rect_before.left;
        const u32 top = is_top ? static_cast<u32>(bottom) - new_height : rect_before.top;
        wanted = {left, top, left + new_width, top + new_height};
    }
    emit Changed(Fusion::Pieces::Placed(space, piece, wanted), false);
}

void PlaceView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || grip == Grip::None) {
        return;
    }
    grip = Grip::None;
    if (has_moved) {
        const auto& page = scene->pages[scene->page];
        emit Changed(page.pieces[static_cast<std::size_t>(selected)], true);
    }
}

void PlaceView::keyPressEvent(QKeyEvent* event) {
    if (!scene || selected < 0) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        emit RemoveWanted();
        return;
    }
    const auto [x, y] = Arrow(*event);
    if (x == 0 && y == 0) {
        QWidget::keyPressEvent(event);
        return;
    }
    const auto& page = scene->pages[scene->page];
    const auto space = WindowOf(*scene, page).space;
    Rect rect = RectOf(selected);
    // One of the console's pixels
    const int pixel = std::max(1, static_cast<int>(space.picture.GetHeight()) / ScreenHeight);
    const int left = std::clamp(static_cast<int>(rect.left) + x * pixel, 0,
                                static_cast<int>(scene->width - rect.GetWidth()));
    const int top = std::clamp(static_cast<int>(rect.top) + y * pixel, 0,
                               static_cast<int>(scene->height - rect.GetHeight()));
    rect = {static_cast<u32>(left), static_cast<u32>(top), static_cast<u32>(left) + rect.GetWidth(),
            static_cast<u32>(top) + rect.GetHeight()};
    emit Changed(
        Fusion::Pieces::Placed(space, page.pieces[static_cast<std::size_t>(selected)], rect), true);
}

// The page

Dialog::Dialog(Scene scene_, QWidget* parent) : QDialog(parent), scene(std::move(scene_)) {
    setWindowTitle(tr("Screen Workshop"));
    if (scene.pages.empty()) {
        // Whoever cuts pieces wants them instead of the small screen.
        scene.pages.push_back({.name = {}, .hides_small_screen = true, .pieces = {}});
        scene.pages.back().is_lower_big = Settings::values.swap_screen.GetValue();
    }
    scene.page = std::min(scene.page, static_cast<u32>(scene.pages.size() - 1));

    auto* const layout = new QVBoxLayout(this);
    auto* const views = new QGridLayout;
    views->setColumnStretch(0, 4);
    views->setColumnStretch(1, 6);
    views->setRowStretch(1, 1);
    layout->addLayout(views, 1);

    auto* const cut_line = new QHBoxLayout;
    cut_line->addWidget(new QLabel(tr("1. Draw a box around what you want"), this));
    cut_line->addStretch();
    source = new QComboBox(this);
    source->addItems({tr("Lower Screen"), tr("Upper Screen")});
    source->setAccessibleName(tr("Screen to cut from"));
    cut_line->addWidget(source);
    views->addLayout(cut_line, 0, 0);
    auto* const place_line = new QHBoxLayout;
    place_line->addWidget(new QLabel(tr("2. Drag it into place"), this));
    place_line->addStretch();
    page_list = new QComboBox(this);
    page_list->setAccessibleName(tr("Page"));
    page_list->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    page_list->setMinimumContentsLength(9);
    new_page = new QPushButton(tr("New Page"), this);
    copy_page = new QPushButton(tr("Copy"), this);
    rename_page = new QPushButton(tr("Rename"), this);
    remove_page = new QPushButton(tr("Delete"), this);
    for (QWidget* const widget :
         {static_cast<QWidget*>(page_list), static_cast<QWidget*>(new_page),
          static_cast<QWidget*>(copy_page), static_cast<QWidget*>(rename_page),
          static_cast<QWidget*>(remove_page)}) {
        place_line->addWidget(widget);
    }
    views->addLayout(place_line, 0, 1);
    cut_view = new CutView(this);
    place_view = new PlaceView(this);
    views->addWidget(cut_view, 1, 0);
    views->addWidget(place_view, 1, 1);

    auto* const piece_line = new QHBoxLayout;
    opacity_name = new QLabel(tr("Opacity: %1 %").arg(100), this);
    opacity_name->setMinimumWidth(opacity_name->sizeHint().width()); // Nothing moves with 5 %
    opacity = new QSlider(Qt::Horizontal, this);
    opacity->setRange(0, 100);
    opacity->setPageStep(10);
    opacity->setMaximumWidth(160);
    opacity->setAccessibleName(tr("Opacity"));
    taps = new QCheckBox(tr("Can be tapped"), this);
    remove_piece = new QPushButton(tr("Remove Piece"), this);
    piece_line->addWidget(opacity_name);
    piece_line->addWidget(opacity);
    piece_line->addWidget(taps);
    piece_line->addWidget(remove_piece);
    piece_line->addStretch();
    views->addLayout(piece_line, 2, 0);
    auto* const page_line = new QHBoxLayout;
    page_line->addWidget(new QLabel(tr("Big picture:"), this));
    big_screen = new QComboBox(this);
    big_screen->addItems({tr("Upper Screen"), tr("Lower Screen")});
    small_screen = new QCheckBox(tr("Show the whole small screen too"), this);
    page_line->addWidget(big_screen);
    page_line->addWidget(small_screen);
    page_line->addStretch();
    views->addLayout(page_line, 2, 1);
    auto* const tap_line = new QHBoxLayout;
    next_page_name = new QLabel(tr("After a tap:"), this);
    next_page = new QComboBox(this);
    next_page->setAccessibleName(tr("After a tap"));
    next_page->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    next_page->setMinimumContentsLength(18);
    tap_line->addWidget(next_page_name);
    tap_line->addWidget(next_page);
    tap_line->addStretch();
    views->addLayout(tap_line, 3, 0);

    auto* const buttons = new QHBoxLayout;
    undo = new QPushButton(tr("Undo"), this);
    redo = new QPushButton(tr("Redo"), this);
    ready = new QPushButton(tr("Ready-Made Pieces"), this);
    ready->setToolTip(tr("Start with the pieces that we made for this game"));
    ready->setVisible(!scene.ready.empty());
    use = new QPushButton(tr("Use in This Game"), this);
    auto* const cancel = new QPushButton(tr("Cancel"), this);
    buttons->addWidget(undo);
    buttons->addWidget(redo);
    buttons->addWidget(ready);
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(use);
    layout->addLayout(buttons);
    for (QPushButton* const button : findChildren<QPushButton*>()) {
        button->setAutoDefault(false);
    }

    connect(source, &QComboBox::activated, this, [this] { Select(-1); });
    connect(cut_view, &CutView::Cut, this, &Dialog::AddPiece);
    connect(cut_view, &CutView::Changed, this, [this](const Rect& box, bool is_done) {
        if (auto* const now = Piece()) {
            now->from = box;
            is_done ? Keep() : Update();
        }
    });
    connect(place_view, &PlaceView::Selected, this, &Dialog::Select);
    connect(place_view, &PlaceView::Changed, this,
            [this](const Fusion::Pieces::Piece& changed, bool is_done) {
                if (auto* const now = Piece()) {
                    *now = changed;
                    is_done ? Keep() : Update();
                }
            });
    connect(place_view, &PlaceView::RemoveWanted, this, &Dialog::RemovePiece);
    connect(page_list, &QComboBox::activated, this, &Dialog::ShowPage);
    connect(new_page, &QPushButton::clicked, this, [this] { AddPage(false); });
    connect(copy_page, &QPushButton::clicked, this, [this] { AddPage(true); });
    connect(rename_page, &QPushButton::clicked, this, &Dialog::RenamePage);
    connect(remove_page, &QPushButton::clicked, this, &Dialog::RemovePage);
    connect(opacity, &QSlider::valueChanged, this, [this](int value) {
        if (auto* const now = Piece(); now && !is_updating) {
            now->opacity = value;
            opacity->isSliderDown() ? Update() : Keep();
        }
    });
    connect(opacity, &QSlider::sliderReleased, this, &Dialog::Keep);
    connect(taps, &QCheckBox::clicked, this, [this](bool is_on) {
        if (auto* const now = Piece()) {
            now->takes_taps = is_on;
            Keep();
        }
    });
    connect(next_page, &QComboBox::activated, this, [this](int index) {
        if (auto* const now = Piece()) {
            now->next_page = static_cast<u32>(next_page->itemData(index).toInt());
            Keep();
        }
    });
    connect(ready, &QPushButton::clicked, this, [this] {
        scene.pages = scene.ready;
        scene.page = 0;
        piece = -1;
        Keep(); // So "Undo" brings the player's own back.
    });
    connect(remove_piece, &QPushButton::clicked, this, &Dialog::RemovePiece);
    connect(big_screen, &QComboBox::activated, this, [this](int index) {
        Page().is_lower_big = index == 1;
        Keep();
    });
    connect(small_screen, &QCheckBox::clicked, this, [this](bool is_on) {
        Page().hides_small_screen = !is_on;
        Keep();
    });
    const auto step_back = [this] {
        if (step > 0) {
            GoTo(step - 1);
        }
    };
    const auto step_on = [this] {
        if (step + 1 < steps.size()) {
            GoTo(step + 1);
        }
    };
    connect(undo, &QPushButton::clicked, this, step_back);
    connect(redo, &QPushButton::clicked, this, step_on);
    connect(new QShortcut(QKeySequence::Undo, this), &QShortcut::activated, this, step_back);
    connect(new QShortcut(QKeySequence::Redo, this), &QShortcut::activated, this, step_on);
    connect(cancel, &QPushButton::clicked, this, &Dialog::reject);
    connect(use, &QPushButton::clicked, this, &Dialog::accept);

    steps.push_back({scene.pages, scene.page, piece});
    Update();
    cut_view->setFocus();
}

Dialog::~Dialog() = default;

Fusion::Pieces::Pages Dialog::Made() const {
    Fusion::Pieces::Pages made;
    const bool has_pieces = std::ranges::any_of(
        scene.pages, [](const Fusion::Pieces::Page& page) { return !page.pieces.empty(); });
    if (has_pieces) {
        made = scene.pages;
    }
    return made;
}

u32 Dialog::MadePage() const {
    return scene.page;
}

void Dialog::reject() {
    const bool has_changes = scene.pages != steps.front().pages;
    if (has_changes && isVisible() && !Popups::IsClosing() &&
        Popups::Question(this, tr("Screen Workshop"), tr("Close it without your changes?")) !=
            QMessageBox::Yes) {
        return;
    }
    QDialog::reject();
}

Fusion::Pieces::Page& Dialog::Page() {
    return scene.pages[scene.page];
}

Fusion::Pieces::Piece* Dialog::Piece() {
    auto& pieces = Page().pieces;
    return piece >= 0 && piece < static_cast<int>(pieces.size())
               ? &pieces[static_cast<std::size_t>(piece)]
               : nullptr;
}

void Dialog::AddPiece(const Rect& from) {
    auto& page = Page();
    if (from == Rect{} || page.pieces.size() >= Fusion::Pieces::MostPieces) {
        Select(-1);
        return;
    }
    using Fusion::Pieces::Corner;
    Fusion::Pieces::Piece added{.from = from, .is_upper = source->currentIndex() == 1};
    // Not too large, and in a corner where there is nothing yet
    added.size = static_cast<s32>(
        std::clamp(10000.0f * std::min(90.0f / static_cast<float>(from.GetHeight()),
                                       150.0f / static_cast<float>(from.GetWidth())),
                   3000.0f, 10000.0f));
    const auto space = WindowOf(scene, page).space;
    const auto is_free = [&](const Rect& rect) {
        return std::ranges::none_of(page.pieces, [&](const Fusion::Pieces::Piece& other) {
            return ToQt(Fusion::Pieces::Arrange(space, other).rect).intersects(ToQt(rect));
        });
    };
    constexpr s32 Gap = 400;
    for (const auto& [corner, x, y] : {std::tuple{Corner::BottomRight, -Gap, -Gap},
                                       {Corner::BottomLeft, Gap, -Gap},
                                       {Corner::TopRight, -Gap, Gap},
                                       {Corner::TopLeft, Gap, Gap},
                                       {Corner::Middle, 0, 0}}) {
        added.corner = corner;
        added.x = x;
        added.y = y;
        if (is_free(Fusion::Pieces::Arrange(space, added).rect)) {
            break;
        }
    }
    page.pieces.push_back(added);
    piece = static_cast<int>(page.pieces.size()) - 1;
    Keep();
}

void Dialog::RemovePiece() {
    if (Piece()) {
        Page().pieces.erase(Page().pieces.begin() + piece);
        piece = -1;
        Keep();
    }
}

void Dialog::Select(int piece_) {
    piece = piece_;
    if (const auto* const now = Piece()) {
        source->setCurrentIndex(now->is_upper ? 1 : 0);
    }
    Update();
}

void Dialog::AddPage(bool is_copy) {
    if (scene.pages.size() >= Fusion::Pieces::MostPages) {
        return;
    }
    Fusion::Pieces::Page added = Page();
    added.name.clear();
    if (!is_copy) {
        added.pieces.clear();
    }
    scene.pages.insert(scene.pages.begin() + scene.page + 1, std::move(added));
    ++scene.page;
    LeadElsewhere(
        [new_one = scene.page + 1](u32 page) { return page >= new_one ? page + 1 : page; });
    piece = -1;
    Keep();
}

void Dialog::LeadElsewhere(const std::function<u32(u32)>& change) {
    for (auto& page : scene.pages) {
        for (auto& each : page.pieces) {
            each.next_page = change(each.next_page);
        }
    }
}

void Dialog::RenamePage() {
    const auto name =
        Popups::AskText(this, tr("Rename Page"), tr("Name of the page:"), Shown(Page().name), 24);
    if (name) {
        Page().name = Shown(name->toStdString()).toStdString();
        Keep();
    }
}

void Dialog::RemovePage() {
    if (scene.pages.size() > 1) {
        scene.pages.erase(scene.pages.begin() + scene.page);
        LeadElsewhere([gone = scene.page + 1](u32 page) {
            return page == gone ? 0 : page > gone ? page - 1 : page;
        });
        scene.page = std::min(scene.page, static_cast<u32>(scene.pages.size() - 1));
        piece = -1;
        Keep();
    }
}

void Dialog::ShowPage(int page) {
    scene.page = static_cast<u32>(page);
    piece = -1;
    Update();
}

void Dialog::Keep() {
    if (scene.pages != steps[step].pages) {
        steps.resize(step + 1);
        steps.push_back({scene.pages, scene.page, piece});
        ++step;
    }
    Update();
}

void Dialog::GoTo(std::size_t step_) {
    step = step_;
    scene.pages = steps[step].pages;
    scene.page = steps[step].page;
    piece = steps[step].piece;
    Select(piece);
}

QString Dialog::NameOf(u32 page) const {
    const QString name = Shown(scene.pages[page].name);
    return name.isEmpty() ? tr("Page %1").arg(page + 1) : name;
}

void Dialog::Update() {
    is_updating = true;
    const auto* const now = Piece();
    const bool is_upper = source->currentIndex() == 1;
    cut_view->Show(is_upper ? scene.upper : scene.lower, is_upper);
    cut_view->SetBox(now ? std::optional{now->from} : std::nullopt);
    place_view->Show(scene, now ? piece : -1);

    page_list->clear();
    for (u32 i = 0; i < scene.pages.size(); ++i) {
        page_list->addItem(NameOf(i));
    }
    page_list->setCurrentIndex(static_cast<int>(scene.page));
    const bool has_room = scene.pages.size() < Fusion::Pieces::MostPages;
    new_page->setEnabled(has_room);
    copy_page->setEnabled(has_room);
    remove_page->setEnabled(scene.pages.size() > 1);
    big_screen->setCurrentIndex(Page().is_lower_big ? 1 : 0);
    small_screen->setChecked(!Page().hides_small_screen);

    const int percent = now ? now->opacity : 100;
    opacity->setValue(percent);
    opacity_name->setText(tr("Opacity: %1 %").arg(percent));
    opacity->setEnabled(now);
    opacity_name->setEnabled(now);
    taps->setChecked(now && now->takes_taps && !now->is_upper);
    taps->setEnabled(now && !now->is_upper); // The upper screen feels nothing
    remove_piece->setEnabled(now);
    next_page->clear();
    next_page->addItem(tr("Stay on this page"), 0);
    for (u32 i = 0; i < scene.pages.size(); ++i) {
        // With the other screen as the big one, a page cannot be reached this way.
        if (i != scene.page && scene.pages[i].is_lower_big == Page().is_lower_big) {
            next_page->addItem(tr("Go to %1").arg(NameOf(i)), i + 1);
        }
    }
    const int leads_to = now ? next_page->findData(now->next_page) : 0;
    next_page->setCurrentIndex(std::max(leads_to, 0));
    next_page->setEnabled(now && next_page->count() > 1);
    next_page_name->setEnabled(next_page->isEnabled());
    undo->setEnabled(step > 0);
    redo->setEnabled(step + 1 < steps.size());
    is_updating = false;
}

} // namespace ScreenWorkshop
