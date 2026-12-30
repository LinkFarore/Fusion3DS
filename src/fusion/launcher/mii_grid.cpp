// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <memory>
#include <numeric>
#include <utility>
#include <QAbstractButton>
#include <QEvent>
#include <QFutureWatcher>
#include <QImage>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QtConcurrent/QtConcurrentMap>
#include "fusion/launcher/look.h"
#include "fusion/launcher/mii_grid.h"
#include "fusion/mii/parts.h"
#include "fusion/mii/picture.h"

namespace Fusion::Launcher {

namespace {

constexpr int MOST_COLUMNS = 5;
constexpr double MOST_ROWS = 2.4; ///< What is cut off shows that there is more

} // namespace

class MiiGrid::Tile final : public QAbstractButton {
public:
    Tile(MiiGrid& grid_, int index_, const Entry& entry)
        : QAbstractButton(grid_.widget()), grid{grid_}, index{index_}, mii{entry.mii} {
        // A & would mark the key of a button
        setText(QString(entry.name).replace(QLatin1Char('&'), QLatin1String("&&")));
        setAccessibleName(entry.name);
        name = entry.name;
        setEnabled(entry.is_allowed);
        setFocusPolicy(entry.is_allowed ? Qt::StrongFocus : Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

    const Mii::MiiData& GetMii() const {
        return mii;
    }

    void SetPicture(QImage picture_) {
        picture = std::move(picture_);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        grid.CheckPictures(); // The window may have moved to a screen with other pixels
        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QPalette& colors = grid.palette();
        const bool is_marked = isEnabled() && grid.current == index;
        const double unit = fontMetrics().height() / 16.0;
        const double line = is_marked ? 3 * unit : 1.5 * unit;
        const double radius = 10 * unit;
        // Room for the ring around the marked one
        const double around = 4 * unit;
        const QRectF area = QRectF(rect()).adjusted(around, around, -around, -around);
        if (!isEnabled()) {
            painter.setOpacity(0.35);
        }

        const QColor base = colors.color(QPalette::Active, QPalette::Base);
        const QColor accent = colors.color(QPalette::Active, QPalette::Highlight);
        QPainterPath shape;
        shape.addRoundedRect(area, radius, radius);
        if (is_marked) {
            QColor glow = accent;
            glow.setAlphaF(0.3f);
            painter.setPen(QPen(glow, 2 * around - line));
            painter.drawPath(shape);
        }
        painter.fillPath(shape, base);

        const QRectF face(area.left(), area.top(), area.width(), area.width());
        painter.save();
        painter.setClipPath(shape);
        QLinearGradient behind(face.topLeft(), face.bottomLeft());
        behind.setColorAt(0, Tone::Mix(base, accent, 0.04));
        behind.setColorAt(1, Tone::Mix(base, accent, underMouse() || is_marked ? 0.3 : 0.17));
        painter.fillRect(face, behind);
        if (!picture.isNull()) {
            painter.drawImage(face, picture);
        }
        painter.restore();

        painter.setPen(
            QPen(is_marked || underMouse() ? accent : colors.color(QPalette::Active, QPalette::Mid),
                 line));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(shape);

        QFont font = this->font();
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(colors.color(QPalette::Active, QPalette::Text));
        const QRectF label(area.left() + 6 * unit, face.bottom(), area.width() - 12 * unit,
                           area.bottom() - face.bottom());
        painter.drawText(label, Qt::AlignCenter,
                         QFontMetricsF(font).elidedText(name, Qt::ElideRight, label.width()));
    }

    void focusInEvent(QFocusEvent* event) override {
        QAbstractButton::focusInEvent(event);
        grid.Mark(index);
    }

    void keyPressEvent(QKeyEvent* event) override {
        switch (event->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            click();
            break;
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
            if (!grid.Move(index, event->key())) {
                event->ignore();
            }
            break;
        default:
            QAbstractButton::keyPressEvent(event);
        }
    }

private:
    MiiGrid& grid;
    const int index;
    const Mii::MiiData mii;
    QString name;
    QImage picture;
};

/// Draws the faces beside the window's own work.
struct MiiGrid::Painter {
    ~Painter() {
        Stop();
    }

    void Stop() {
        watcher.cancel();
        watcher.waitForFinished();
    }

    QFutureWatcher<QImage> watcher;
    std::vector<int> order; ///< The numbers of the tiles
    std::shared_ptr<const Miis::Parts> parts;
};

MiiGrid::MiiGrid(std::vector<Entry> entries, int first, QWidget* parent)
    : QScrollArea(parent), painter{std::make_unique<Painter>()}, current{first} {
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::NoFocus);
    setWidget(new QWidget);
    // What is behind shall be seen between the tiles
    viewport()->setAutoFillBackground(false);
    widget()->setAutoFillBackground(false);

    tiles.reserve(entries.size());
    for (const Entry& entry : entries) {
        const int index = Count();
        auto* const tile = new Tile(*this, index, entry);
        connect(tile, &QAbstractButton::clicked, this, [this, index] {
            Mark(index);
            emit Chosen(index);
        });
        tiles.push_back(tile);
    }
    if (current >= 0 && current < Count()) {
        setFocusProxy(tiles[current]);
    }

    painter->parts = Miis::PartsInUse();
    connect(&painter->watcher, &QFutureWatcherBase::resultReadyAt, this, [this](int at) {
        tiles[painter->order[at]]->SetPicture(painter->watcher.resultAt(at));
    });
    redraw.setSingleShot(true);
    redraw.setInterval(150);
    connect(&redraw, &QTimer::timeout, this, &MiiGrid::Draw);
}

MiiGrid::~MiiGrid() = default;

int MiiGrid::Count() const {
    return static_cast<int>(tiles.size());
}

int MiiGrid::Gap() const {
    return fontMetrics().height() / 2;
}

QSize MiiGrid::TileSize() const {
    const int text = fontMetrics().height();
    return {text * 17 / 2, text * 21 / 2};
}

QSize MiiGrid::sizeHint() const {
    const QSize tile = TileSize();
    const int wide = std::min(Count(), MOST_COLUMNS);
    // In a narrow window there are fewer beside each other
    const int beside = columns > 0 ? columns : MOST_COLUMNS;
    const int rows = (Count() + beside - 1) / beside;
    // The width must not follow from the columns, which follow from the width
    const bool scrolls = Count() > MOST_COLUMNS || rows > 2;
    const int bar = scrolls ? verticalScrollBar()->sizeHint().width() : 0;
    const double high = std::min<double>(rows, rows > 2 ? MOST_ROWS : 2);
    return {wide * (tile.width() + Gap()) - Gap() + bar,
            static_cast<int>(std::lround(high * (tile.height() + Gap()))) - Gap()};
}

QSize MiiGrid::minimumSizeHint() const {
    return TileSize();
}

void MiiGrid::Arrange() {
    const QSize tile = TileSize();
    const int step = tile.width() + Gap();
    const int width = viewport()->width();
    const int before = std::exchange(columns, std::clamp((width + Gap()) / step, 1, Count()));
    if (columns != before) {
        updateGeometry();
    }
    const int rows = (Count() + columns - 1) / columns;
    const int height = rows * (tile.height() + Gap()) - Gap();
    widget()->resize(width, height);
    const int left = std::max(0, (width - columns * step + Gap()) / 2);
    for (int i = 0; i < Count(); ++i) {
        tiles[i]->setGeometry(left + i % columns * step, i / columns * (tile.height() + Gap()),
                              tile.width(), tile.height());
    }
    verticalScrollBar()->setSingleStep(tile.height() / 4);
    redraw.stop();
    CheckPictures();
}

void MiiGrid::CheckPictures() {
    const int size = static_cast<int>(std::lround(TileSize().width() * devicePixelRatioF()));
    if (isVisible() && size != drawn_size && !redraw.isActive()) {
        // Not at every step while the player drags the edge of the window
        drawn_size == 0 ? Draw() : redraw.start();
    }
}

void MiiGrid::Draw() {
    if (!painter->parts || tiles.empty()) {
        return;
    }
    painter->Stop();
    drawn_size = static_cast<int>(std::lround(TileSize().width() * devicePixelRatioF()));

    // First the marked one and its neighbors, which can be seen
    std::vector<int>& order = painter->order;
    order.resize(tiles.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::stable_sort(order, {}, [this](int i) { return std::abs(i - current); });
    std::vector<Mii::MiiData> miis;
    for (const int i : order) {
        miis.push_back(tiles[i]->GetMii());
    }
    painter->watcher.setFuture(QtConcurrent::mapped(
        std::move(miis),
        [parts = painter->parts, size = static_cast<u32>(drawn_size)](const Mii::MiiData& mii) {
            const auto drawn = Miis::DrawMii(*parts, mii, {.width = size, .height = size});
            const QImage image(drawn.pixels.data(), static_cast<int>(drawn.width),
                               static_cast<int>(drawn.height), QImage::Format_RGBA8888);
            return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }));
}

void MiiGrid::Mark(int index) {
    if (index == current) {
        return;
    }
    const int before = std::exchange(current, index);
    if (before >= 0 && before < Count()) {
        tiles[before]->update();
    }
    tiles[index]->update();
    setFocusProxy(tiles[index]);
}

bool MiiGrid::Move(int from, int key) {
    const int step = key == Qt::Key_Left    ? -1
                     : key == Qt::Key_Right ? 1
                     : key == Qt::Key_Up    ? -columns
                                            : columns;
    const int last = Count() - 1;
    for (int to = from + step;; to += step) {
        if (step == columns && to > last && (to - step) / columns < last / columns) {
            to = last; // The last line is shorter
        }
        if (to < 0 || to > last) {
            return false;
        }
        if (tiles[to]->isEnabled()) {
            tiles[to]->setFocus(Qt::TabFocusReason);
            ensureWidgetVisible(tiles[to], 0, Gap());
            return true;
        }
    }
}

void MiiGrid::resizeEvent(QResizeEvent* event) {
    QScrollArea::resizeEvent(event);
    Arrange();
}

void MiiGrid::showEvent(QShowEvent* event) {
    QScrollArea::showEvent(event);
    Arrange();
    if (current >= 0 && current < Count()) {
        ensureWidgetVisible(tiles[current], 0, Gap());
    }
}

void MiiGrid::changeEvent(QEvent* event) {
    QScrollArea::changeEvent(event);
    if (event->type() == QEvent::FontChange && painter) {
        updateGeometry();
        Arrange();
    }
}

} // namespace Fusion::Launcher
