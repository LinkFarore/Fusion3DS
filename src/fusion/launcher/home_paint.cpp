// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// How the home screen is laid out and painted. What it does is in home_screen.cpp.

#include <algorithm>
#include <cmath>
#include <numbers>
#include <QFontMetricsF>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include "fusion/launcher/draw.h"
#include "fusion/launcher/home_screen.h"

namespace Fusion::Launcher {

namespace {

constexpr double SEARCH_WIDTH = 330;
constexpr double ROUND_BUTTON = 42;

QColor Faded(QColor color, double alpha) {
    color.setAlphaF(static_cast<float>(color.alphaF() * std::clamp(alpha, 0.0, 1.0)));
    return color;
}

QRectF Between(const QRectF& a, const QRectF& b, double t) {
    return QRectF(a.x() + (b.x() - a.x()) * t, a.y() + (b.y() - a.y()) * t,
                  a.width() + (b.width() - a.width()) * t,
                  a.height() + (b.height() - a.height()) * t);
}

/// Breaks a text into lines, the last one shortened with dots.
QStringList Lines(const QString& text, const QFont& font, double width, int max_lines) {
    const QFontMetricsF metrics(font);
    QTextLayout layout(text, font);
    layout.beginLayout();
    QStringList lines;
    while (lines.size() < max_lines) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) {
            break;
        }
        line.setLineWidth(width);
        const bool last = lines.size() + 1 == max_lines;
        const QString rest = text.mid(line.textStart());
        lines << (last ? metrics.elidedText(rest, Qt::ElideRight, width)
                       : text.mid(line.textStart(), line.textLength()).trimmed());
    }
    layout.endLayout();
    return lines;
}

} // Anonymous namespace

// Layout

int HomeScreen::Columns() const {
    // One more place adds games
    const int places =
        static_cast<int>(shown.size()) + (search && search->text().isEmpty() ? 1 : 0);
    return (places + options.rows - 1) / options.rows;
}

int HomeScreen::VisibleColumns() const {
    return std::max(1, static_cast<int>((width() - panel.left() - pad) / (cell + gap)));
}

QRectF HomeScreen::TileArea(int place) const {
    const int column = place / options.rows, row = place % options.rows;
    return QRectF(panel.left() + pad + column * (cell + gap) - scroll.at,
                  grid_top + row * (cell + gap), cell, cell);
}

double HomeScreen::MaxScroll() const {
    const double content = panel.left() + 2 * pad + Columns() * (cell + gap) - gap;
    // To the next whole column, so that the grid stands the same everywhere
    const double over = content - width();
    return over <= 1 ? 0 : std::ceil((over - 1) / (cell + gap)) * (cell + gap);
}

double HomeScreen::MaxThemeScroll() const {
    return std::max(0.0, theme_height - height());
}

int HomeScreen::WholeColumns() const {
    return std::max(1, static_cast<int>((width() - panel.left() - 2 * pad + gap) / (cell + gap)));
}

bool HomeScreen::IsShown(Page which) const {
    switch (which) {
    case Page::Games:
        return page == which || (to_details.at < 1 && to_themes.at < 1);
    case Page::Details:
        return page == which || to_details.at > 0;
    case Page::Themes:
        return page == which || to_themes.at > 0;
    }
    return false;
}

const HomeScreen::Spot* HomeScreen::SpotAt(const QPointF& position) const {
    // Later ones lie on top
    for (auto spot = spots->rbegin(); spot != spots->rend(); ++spot) {
        if (spot->area.contains(position)) {
            return &*spot;
        }
    }
    return nullptr;
}

const HomeScreen::Spot* HomeScreen::FindSpot(int id) const {
    const auto it = std::ranges::find(*spots, id, &Spot::id);
    return it == spots->end() ? nullptr : &*it;
}

void HomeScreen::Changed() {
    arranged = false;
    update();
}

void HomeScreen::Arrange() {
    if (arranged) {
        return;
    }
    arranged = true;
    const double raw = std::min(width() / 1280.0, height() / 720.0);
    unit = raw < 1 ? std::max(0.55, raw) : 1 + (raw - 1) * 0.8;

    const double bar = 58 * unit, foot = 54 * unit;
    const double top = bar + 13 * unit;
    panel = QRectF(24 * unit, top, width() + 60 * unit, height() - top - foot - 14 * unit);
    pad = 14 * unit;
    gap = 3 * unit;
    const double room = panel.height() - 2 * pad - (options.rows - 1) * gap;
    // In a narrow window a tile has to fit in the width, too
    cell = std::max(8.0, std::min(room / options.rows, width() - panel.left() - 2 * pad));
    grid_top = panel.top() + pad + std::max(0.0, room - cell * options.rows) / 2;

    // A page that fades out keeps its things
    for (const Page which : {Page::Games, Page::Details, Page::Themes}) {
        if (!IsShown(which)) {
            layouts[static_cast<std::size_t>(which)].clear();
            continue;
        }
        if (which == Page::Details && !opened) {
            continue;
        }
        spots = &layouts[static_cast<std::size_t>(which)];
        spots->clear();
        which == Page::Games     ? ArrangeGames()
        : which == Page::Details ? ArrangeDetails()
                                 : ArrangeThemes();
    }
    spots = &layouts[static_cast<std::size_t>(page)];
}

void HomeScreen::ArrangeGames() {
    const double bar = 58 * unit;
    if (panel.height() > 0) {
        const int first =
            std::max(0, static_cast<int>(scroll.at / (cell + gap)) - 1) * options.rows;
        const int count = (VisibleColumns() + 3) * options.rows;
        const QRectF grid = panel.adjusted(pad, 0, 0, 0); // Where the first column stands
        for (int place = first; place < std::min(first + count, static_cast<int>(shown.size()));
             ++place) {
            const QRectF seen = TileArea(place).intersected(grid);
            if (!seen.isEmpty()) {
                spots->push_back({FIRST_TILE + place, seen, {}});
            }
        }
        if (search->text().isEmpty() && !shown.empty()) {
            spots->push_back({ADD_GAMES, TileArea(static_cast<int>(shown.size())),
                              tr("Add a folder with games")});
        }
    }
    if (shown.empty() && complete && games.empty()) {
        const double w = 260 * unit, h = 54 * unit;
        spots->push_back(
            {ADD_GAMES, QRectF((width() - w) / 2, panel.center().y() + 36 * unit, w, h), {}});
    }

    const double arrow = 38 * unit;
    if (scroll.target > 1) {
        spots->push_back({PAGE_LEFT, QRectF(0, panel.center().y() - arrow, arrow, arrow * 2), {}});
    }
    if (scroll.target < MaxScroll() - 1) {
        spots->push_back({PAGE_RIGHT,
                          QRectF(width() - arrow, panel.center().y() - arrow, arrow, arrow * 2),
                          {}});
    }

    const double left_tab = 128 * unit, right_tab = 224 * unit;
    spots->push_back({MENU, QRectF(0, 0, 66 * unit, bar), tr("Menu")});
    spots->push_back({SETTINGS, QRectF(66 * unit, 0, 62 * unit, bar), tr("Settings")});

    const double round = ROUND_BUTTON * unit, space = 9 * unit;
    const double room = width() - left_tab - right_tab - 24 * unit - 3 * (round + space);
    const double field = std::clamp(room, 90 * unit, SEARCH_WIDTH * unit);
    double x = left_tab + (width() - left_tab - right_tab - field - 3 * (round + space)) / 2;
    const double y = (bar - round) / 2 + 2 * unit;
    spots->push_back({SEARCH, QRectF(x, y, field, round), {}});
    x += field + space;
    for (const auto& [id, tip] :
         {std::pair{FAVORITES, only_favorites ? tr("Show all games") : tr("Show favorites only")},
          std::pair{SORT, tr("Sort")}, std::pair{THEMES, tr("Themes")}}) {
        spots->push_back({id, QRectF(x, y, round, round), tip});
        x += round + space;
    }

    const double right = width() - right_tab;
    spots->push_back({BIG_TILES, QRectF(right, 0, 50 * unit, bar), tr("Bigger tiles")});
    spots->push_back({SIZE_SLIDER, QRectF(right + 50 * unit, 0, 124 * unit, bar), tr("Tile size")});
    spots->push_back(
        {SMALL_TILES, QRectF(right + 174 * unit, 0, 50 * unit, bar), tr("Smaller tiles")});

    const QRectF field_area = FindSpot(SEARCH)->area;
    const QRect inner =
        field_area.adjusted(field_area.height() * 0.95, 2, -field_area.height() * 0.4, -2).toRect();
    if (search->geometry() != inner) {
        search->setGeometry(inner);
    }
    search->setFont(Draw::Font(16.5 * unit));
}

void HomeScreen::ArrangeDetails() {
    const double w = width(), h = height();
    const double foot = 60 * unit;
    const double bottom = h - foot - 20 * unit;
    const double left = std::max(24 * unit, w * 0.06);
    const bool tall = h > w * 1.1; // The tile above the card instead of beside it
    double card_left = tall ? left : w * 0.405;
    if (tall) {
        const double side = std::min(w * 0.5, h * 0.3);
        details_tile = QRectF((w - side) / 2, 34 * unit, side, side);
        const double card_top = details_tile.bottom() + 74 * unit;
        details_card =
            QRectF(left, card_top, w - 2 * left,
                   std::min(bottom - card_top - 22 * unit, std::max(440 * unit, w * 0.75)));
    } else {
        // On a very wide screen the page does not spread out over all of it
        const double most = 1180 * unit;
        const double shift = std::max(0.0, (w - 2 * left - most) / 2);
        const double from = left + shift, to = w - left - shift;
        card_left = from + (to - from) * 0.392;
        const double card_top = std::min(h * 0.12, 90 * unit);
        details_card = QRectF(card_left, card_top, to - card_left, bottom - card_top - 22 * unit);
        const double side = std::min(card_left - from - 28 * unit, details_card.height() * 0.78);
        details_tile =
            QRectF(from + (card_left - from - 28 * unit - side) / 2,
                   card_top + (details_card.height() - side - 54 * unit) / 2, side, side);
    }

    if (opened && opened->program_id != 0) {
        spots->push_back({FAVORITE,
                          QRectF(details_tile.center().x() - 95 * unit,
                                 details_tile.bottom() + 12 * unit, 190 * unit, 42 * unit),
                          {}});
    }
    const double inner = 28 * unit;
    const double small = 42 * unit;
    const double row = details_card.bottom() - inner - small + 6 * unit;
    double x = details_card.left() + inner;
    const double room = details_card.width() - 2 * inner - small - 20 * unit;
    const double wide = std::min(196 * unit, room / 2);
    spots->push_back({GAME_SETTINGS, QRectF(x, row, wide, small), {}});
    x += wide + 10 * unit;
    spots->push_back({SAVE_FOLDER, QRectF(x, row, wide, small),
                      details.has_save_data ? QString{} : tr("This game has no save data yet")});
    x += wide + 10 * unit;
    spots->push_back({MORE, QRectF(x, row, small * 1.15, small), tr("More")});
    if (details.can_recompile) {
        const double button = std::min(170 * unit, details_card.width() * 0.32);
        spots->push_back(
            {RECOMPILE,
             QRectF(details_card.right() - inner - button, row - small - 22 * unit, button, small),
             tr("Recompiling makes a version of the game's code for this computer")});
    }

    const double back = tall ? details_card.width() * 0.32 : 0;
    const double back_left = tall ? left : 2 * details_tile.center().x() - card_left + 28 * unit;
    const double launch_left = tall ? left + back + 16 * unit : card_left;
    spots->push_back(
        {BACK,
         QRectF(back_left, bottom, tall ? back : card_left - back_left - 28 * unit, foot),
         {}});
    spots->push_back(
        {LAUNCH, QRectF(launch_left, bottom, details_card.right() - launch_left, foot), {}});
}

void HomeScreen::ArrangeThemes() {
    const double bar = 58 * unit;
    const double side = std::min(286 * unit, width() * 0.34);
    const double left = 24 * unit;
    const QRectF card(left, bar + 13 * unit, side, height() - bar - 13 * unit - 24 * unit);
    theme_view = QRectF(card.right() + 22 * unit, 0, width() - card.right() - 22 * unit, height());

    // The pictures of the themes, in sections
    const double space = 18 * unit;
    const double room = theme_view.width() - 26 * unit;
    const int columns = std::max(1, static_cast<int>((room + space) / (206 * unit + space)));
    const double wide = (room - (columns - 1) * space) / columns;
    const double tall = wide * 9 / 16;
    double y = 18 * unit - theme_scroll.at;
    int column = 0;
    std::optional<ThemeGroup> group;
    for (int i = 0; i < static_cast<int>(themes.size()); ++i) {
        if (themes[i].group != group) {
            if (column != 0) {
                y += tall + 40 * unit;
            }
            y += 44 * unit;
            column = 0;
            group = themes[i].group;
        }
        const QRectF area(theme_view.left() + column * (wide + space), y, wide, tall);
        spots->push_back({FIRST_THEME + i, area, {}});
        if (themes[i].group == ThemeGroup::Yours) {
            const double small = 30 * unit;
            spots->push_back(
                {FIRST_DELETE + i,
                 QRectF(area.right() - small - 6 * unit, area.top() + 6 * unit, small, small),
                 tr("Delete this theme")});
        }
        if (++column == columns) {
            column = 0;
            y += tall + 40 * unit;
        }
    }
    if (column != 0) {
        y += tall + 40 * unit;
    }
    theme_height = y + theme_scroll.at;
    if (const double limit = MaxThemeScroll();
        std::max(theme_scroll.at, theme_scroll.target) > limit + 0.5) {
        // The list or the window is not what it was
        theme_scroll.at = std::min(theme_scroll.at, limit);
        theme_scroll.target = std::min(theme_scroll.target, limit);
        spots->clear();
        ArrangeThemes();
        return;
    }

    spots->push_back({BACK, QRectF(0, 0, 190 * unit, bar), {}});
    const double inner = 20 * unit;
    spots->push_back({MUSIC_SLIDER,
                      QRectF(card.left() + inner + 34 * unit, card.top() + 56 * unit,
                             card.width() - 2 * inner - 34 * unit, 36 * unit),
                      tr("Music")});
    spots->push_back({EFFECTS_SLIDER,
                      QRectF(card.left() + inner + 34 * unit, card.top() + 98 * unit,
                             card.width() - 2 * inner - 34 * unit, 36 * unit),
                      tr("Sound effects")});
    const double button = 44 * unit;
    spots->push_back({THEME_FOLDER,
                      QRectF(card.left() + inner, card.bottom() - inner - button,
                             card.width() - 2 * inner, button),
                      {}});
    spots->push_back({ADD_THEMES,
                      QRectF(card.left() + inner, card.bottom() - inner - 2 * button - 10 * unit,
                             card.width() - 2 * inner, button),
                      {}});
}

// Painting

double HomeScreen::Hover(int id) const {
    const auto it = hover_levels.find(id);
    return it == hover_levels.end() ? 0.0 : it->second;
}

double HomeScreen::Press(int id) const {
    return pressed == id && !dragging ? 1.0 : 0.0;
}

bool HomeScreen::Dirty(const QRectF& area) const {
    return dirty.intersects(area.toAlignedRect());
}

void HomeScreen::ForgetPictures() {
    icon_cache.clear();
    tile_frames.clear();
    home_backdrops = {};
    details_backdrop = {};
}

const QPixmap& HomeScreen::TileFrame(int pixels) {
    if (hurried && !tile_frames.empty()) {
        // While the window changes its size, the picture of the size before is stretched
        const auto nearest = std::ranges::min_element(
            tile_frames, {}, [pixels](const auto& pair) { return std::abs(pair.first - pixels); });
        return nearest->second;
    }
    const auto it = tile_frames.find(pixels);
    if (it != tile_frames.end()) {
        return it->second;
    }
    if (tile_frames.size() > 6) {
        tile_frames.clear();
    }
    return tile_frames
        .emplace(pixels,
                 QPixmap::fromImage(theme->tile.scaled(QSize(pixels, pixels), Qt::IgnoreAspectRatio,
                                                       Qt::SmoothTransformation)))
        .first->second;
}

const QPixmap& HomeScreen::Icon(int game, int pixels) {
    const quint64 key = static_cast<quint64>(game + 1) << 16 | static_cast<quint64>(pixels);
    if (const QPixmap* icon = icon_cache.object(key)) {
        return *icon;
    }
    if (hurried) {
        // A small one is made fast
        pixels = std::min(pixels, 96);
        const quint64 small = static_cast<quint64>(game + 1) << 16 | static_cast<quint64>(pixels);
        if (const QPixmap* icon = icon_cache.object(small)) {
            return *icon;
        }
    }
    const Game& shown_game = game < 0 ? *opened : games[static_cast<std::size_t>(game)];
    const QImage& source = shown_game.icon;
    auto icon = std::make_unique<QPixmap>(pixels, pixels);
    icon->fill(Qt::transparent);
    QPainter painter(icon.get());
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const QRectF area(0, 0, pixels, pixels);
    if (source.isNull()) {
        // No icon: the first letter of the name
        QLinearGradient gradient(area.topLeft(), area.bottomLeft());
        gradient.setColorAt(0, QColor(126, 134, 146));
        gradient.setColorAt(1, QColor(76, 82, 94));
        painter.setBrush(gradient);
        painter.drawRoundedRect(area, pixels * 0.07, pixels * 0.07);
        Draw::Text(painter, shown_game.title.left(1).toUpper(), area,
                   Draw::Font(pixels * 0.5, Draw::Weight::Heavy), QColor(255, 255, 255, 220),
                   Qt::AlignCenter);
    } else {
        painter.setBrush(QBrush(Enlarge(source, QSize(pixels, pixels), true)));
        painter.drawRoundedRect(area, pixels * 0.07, pixels * 0.07);
    }
    painter.end();
    const QPixmap* const added = icon.get();
    const quint64 made = static_cast<quint64>(game + 1) << 16 | static_cast<quint64>(pixels);
    icon_cache.insert(made, icon.release(), std::max(1, pixels * pixels / 256));
    return *added;
}

void HomeScreen::PaintTile(QPainter& painter, const QRectF& area, int game, double lift) {
    const double ratio = devicePixelRatioF();
    const QPointF center = area.center();
    const double side = area.width() * (1 + 0.035 * lift);
    const int frame_pixels = std::max(1, static_cast<int>(std::lround(area.width() * ratio)));
    const int icon_pixels =
        std::max(1, static_cast<int>(std::lround(area.width() * theme->tile_icon * ratio)));
    const auto draw = [&](const QPixmap& picture, int pixels, double size) {
        QRectF target(center.x() - size / 2, center.y() - size / 2, size, size);
        if (lift == 0 && picture.width() == pixels) {
            // On whole pixels, so that it stays sharp
            target = QRectF(std::round(target.x() * ratio) / ratio,
                            std::round(target.y() * ratio) / ratio, picture.width() / ratio,
                            picture.height() / ratio);
        }
        painter.drawPixmap(target, picture, QRectF(picture.rect()));
    };
    draw(TileFrame(frame_pixels), frame_pixels, side);
    draw(Icon(game, icon_pixels), icon_pixels, side * theme->tile_icon);
}

void HomeScreen::PaintBackdrop(QPainter& painter, const QImage& picture, Theme::Motion motion,
                               Backdrop& cache, int frame, double pan, bool scrolls) {
    if (motion != Theme::Motion::Pan) {
        pan = 0; // The others do not move along
    }
    const double ratio = devicePixelRatioF();
    const QSize pixels = (QSizeF(size()) * ratio).toSize();
    // A wide picture that scrolls is kept in its whole width, otherwise only what is seen of it
    const bool wide = motion == Theme::Motion::Pan && scrolls;
    const bool same = cache.theme == theme.get() && (wide || cache.pan == pan);
    if (hurried && same && cache.for_size != pixels) {
        // The window is being resized
        painter.drawImage(QRectF(rect()), picture,
                          Draw::Cover(picture.size(), motion, size(), frame, pan));
        return;
    }
    if (!same || cache.for_size != pixels) {
        cache.theme = theme.get();
        cache.for_size = pixels;
        cache.pan = pan;
        QRectF part = Draw::Cover(picture.size(), motion, pixels, frame, wide ? 0 : pan);
        QSize target = pixels;
        if (wide) {
            target.setWidth(std::max(
                pixels.width(), static_cast<int>(picture.width() * pixels.width() / part.width())));
            part.setLeft(0);
            part.setRight(picture.width());
        }
        cache.scaled = QPixmap::fromImage(
            picture.copy(part.toAlignedRect())
                .scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    }
    const int left =
        wide ? static_cast<int>(std::lround((cache.scaled.width() - pixels.width()) * pan)) : 0;
    // Pixel for pixel, also where the size of the window is no whole number of pixels
    painter.drawPixmap(QRectF(0, 0, pixels.width() / ratio, pixels.height() / ratio), cache.scaled,
                       QRectF(left, 0, pixels.width(), pixels.height()));
}

void HomeScreen::PaintButton(QPainter& painter, int id, const QString& text,
                             std::optional<Draw::Glyph> glyph, const Gradient& gradient,
                             const QColor& text_color, double text_size, Draw::Weight weight) {
    const Spot* spot = FindSpot(id);
    if (!spot) {
        return;
    }
    const QRectF area = spot->area.translated(0, Press(id) * 1.5 * unit);
    Draw::Button(painter, area, std::min(area.height() * 0.32, 18 * unit), gradient,
                 theme->button_border, 1.6 * unit, Hover(id), Press(id));
    const QFont font = Draw::Font(text_size * unit, weight);
    const double symbol = glyph ? text_size * 1.05 * unit : 0;
    const double space = glyph && !text.isEmpty() ? 9 * unit : 0;
    const double room = area.width() - 24 * unit - symbol - space;
    const double wide = std::min(room, QFontMetricsF(font).horizontalAdvance(text));
    double x = area.center().x() - (symbol + space + wide) / 2;
    if (glyph) {
        Draw::Symbol(painter, *glyph, QRectF(x, area.center().y() - symbol / 2, symbol, symbol),
                     text_color);
        x += symbol + space;
    }
    if (!text.isEmpty()) {
        Draw::Text(painter, text, QRectF(x, area.top(), room, area.height()), font, text_color);
    }
}

void HomeScreen::PaintSlider(QPainter& painter, int id, double value, const QColor& color) {
    const Spot* spot = FindSpot(id);
    if (!spot) {
        return;
    }
    const double knob = 9.5 * unit * (1 + 0.12 * std::max(Hover(id), Press(id)));
    const QRectF line(spot->area.left() + 11 * unit, spot->area.center().y() - 3 * unit,
                      spot->area.width() - 22 * unit, 6 * unit);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Faded(color, 0.28));
    painter.drawRoundedRect(line, 3 * unit, 3 * unit);
    const double x = line.left() + line.width() * std::clamp(value, 0.0, 1.0);
    painter.setBrush(theme->accent);
    painter.drawRoundedRect(QRectF(line.left(), line.top(), x - line.left(), line.height()),
                            3 * unit, 3 * unit);
    painter.setPen(QPen(QColor(255, 255, 255, 230), 2.4 * unit));
    painter.drawEllipse(QPointF(x, line.center().y()), knob, knob);
}

void HomeScreen::PaintTopBar(QPainter& painter) {
    const double bar = 58 * unit, round = 18 * unit;
    const auto tab = [&](double left, double right) {
        // Corners outside the window stay out of sight
        const bool at_left = left <= 0;
        const QRectF area(at_left ? -round * 2 : left, -round * 2,
                          at_left ? right + round * 2 : width() - left + round * 2,
                          bar + round * 2);
        Draw::Panel(painter, area, round, theme->bar, Faded(theme->bar_text, 0.10), 1.2 * unit);
    };
    tab(0, 128 * unit);
    tab(width() - 224 * unit, width());

    const auto symbol = [&](int id, Draw::Glyph glyph, double size, const QColor& color) {
        if (const Spot* spot = FindSpot(id)) {
            size *= unit * (1 + 0.10 * Hover(id) - 0.08 * Press(id));
            const QPointF center = spot->area.center();
            Draw::Symbol(painter, glyph,
                         QRectF(center.x() - size / 2, center.y() - size / 2, size, size),
                         Faded(color, 0.86 + 0.14 * Hover(id)));
        }
    };
    symbol(MENU, Draw::Glyph::Menu, 27, theme->bar_text);
    symbol(SETTINGS, Draw::Glyph::Settings, 32, theme->bar_text);
    symbol(BIG_TILES, Draw::Glyph::BigTiles, 25, theme->bar_text);
    symbol(SMALL_TILES, Draw::Glyph::SmallTiles, 26, theme->bar_text);
    PaintSlider(painter, SIZE_SLIDER,
                static_cast<double>(options.rows - MIN_ROWS) / (MAX_ROWS - MIN_ROWS),
                theme->bar_text);

    const Spot* field = FindSpot(SEARCH);
    if (!field) {
        return;
    }
    Draw::Panel(painter, field->area, field->area.height() / 2, theme->bar,
                Faded(theme->bar_text, 0.12 + 0.2 * (search->hasFocus() ? 1.0 : 0.0)), 1.4 * unit);
    const double glass = 19 * unit;
    Draw::Symbol(painter, Draw::Glyph::Search,
                 QRectF(field->area.left() + field->area.height() * 0.36,
                        field->area.center().y() - glass / 2, glass, glass),
                 Faded(theme->bar_text, 0.75));
    for (const int id : {FAVORITES, SORT, THEMES}) {
        const Spot* spot = FindSpot(id);
        if (!spot) {
            continue;
        }
        const bool on = id == FAVORITES && only_favorites;
        Draw::Panel(painter, spot->area, spot->area.height() / 2, on ? theme->accent : theme->bar,
                    Faded(theme->bar_text, 0.12 + 0.2 * Hover(id)), 1.4 * unit);
    }
    symbol(FAVORITES, only_favorites ? Draw::Glyph::Star : Draw::Glyph::StarOutline, 25,
           only_favorites ? Draw::ReadableOn(theme->accent) : theme->bar_text);
    symbol(SORT, Draw::Glyph::Sort, 23, theme->bar_text);
    symbol(THEMES, Draw::Glyph::Themes, 25, theme->bar_text);
}

void HomeScreen::PaintGames(QPainter& painter) {
    Draw::Panel(painter, panel, 26 * unit, theme->panel, theme->panel_border, 2 * unit);

    painter.save();
    QPainterPath inside;
    inside.addRoundedRect(panel.adjusted(unit, unit, -unit, -unit), 25 * unit, 25 * unit);
    painter.setClipPath(inside, Qt::IntersectClip);

    const int first_column = std::max(0, static_cast<int>(scroll.at / (cell + gap)) - 1);
    const int columns = VisibleColumns() + 3;
    const int count = static_cast<int>(shown.size());
    const bool can_add = search->text().isEmpty() && count > 0;
    const QRectF window(rect());
    const int flying = opened ? PlaceOf(opened->path) : -1;
    for (int place = first_column * options.rows; place < (first_column + columns) * options.rows;
         ++place) {
        const QRectF area = TileArea(place);
        const double lifted = area.width() * 0.02;
        if (!area.intersects(window) || !Dirty(area.adjusted(-lifted, -lifted, lifted, lifted))) {
            continue;
        }
        if (place < count) {
            // The tile of the opened game flies between the grid and its page
            if (to_details.at == 0 || place != flying) {
                PaintTile(painter, area, shown[static_cast<std::size_t>(place)],
                          Hover(FIRST_TILE + place));
            }
            continue;
        }
        const double inset = area.width() * 0.06;
        const QRectF slot = area.adjusted(inset, inset, -inset, -inset);
        const bool add = place == count && can_add;
        painter.setPen(Qt::NoPen);
        painter.setBrush(Faded(theme->slot, add ? 1 + Hover(ADD_GAMES) * 0.6 : 1));
        painter.drawRoundedRect(slot, slot.width() * 0.17, slot.width() * 0.17);
        if (add) {
            const double disc = slot.width() * (0.19 + 0.015 * Hover(ADD_GAMES));
            painter.setPen(QPen(Faded(theme->bar_text, 0.15), 1.4 * unit));
            painter.setBrush(theme->bar);
            painter.drawEllipse(slot.center(), disc, disc);
            const double size = disc * 1.15;
            Draw::Symbol(
                painter, Draw::Glyph::Plus,
                QRectF(slot.center().x() - size / 2, slot.center().y() - size / 2, size, size),
                Faded(theme->bar_text, 0.7 + 0.3 * Hover(ADD_GAMES)));
        }
    }

    const bool grid_has_focus = focused == NONE || !by_keys;
    if (count > 0 && chosen < count && to_details.at == 0) {
        const QRectF area = TileArea(chosen);
        const double inset = area.width() * 0.012;
        const double pulse = 0.5 + 0.5 * std::sin(static_cast<double>(pulse_clock.elapsed()) /
                                                  1000.0 * 2 * std::numbers::pi / 1.6);
        painter.setOpacity(painter.opacity() * (grid_has_focus ? 1.0 : 0.45));
        Draw::Cursor(painter, area.adjusted(inset, inset, -inset, -inset), *theme,
                     std::max(2.0, std::min(area.width() * 0.038, 9 * unit)), pulse);
    }
    painter.restore();

    if (count == 0) {
        QString title, text;
        if (!complete) {
            title = tr("Looking for your games…");
        } else if (games.empty()) {
            title = tr("Welcome to Fusion3DS");
            text = tr("Choose the folder that holds your games, or drop it on this window.");
        } else {
            title = only_favorites && search->text().isEmpty() ? tr("No favorites yet")
                                                               : tr("No game found");
            text = only_favorites && search->text().isEmpty()
                       ? tr("Open a game and press the star to add it here.")
                       : tr("No game matches your search.");
        }
        const double w = std::min(width() - 60 * unit, 640 * unit);
        const double h = games.empty() && complete ? 210 * unit : 120 * unit;
        const QRectF plate((width() - w) / 2, panel.center().y() - 96 * unit, w, h);
        Draw::Panel(painter, plate, 22 * unit, theme->card, theme->panel_border, 1.5 * unit);
        Draw::Text(painter, title, QRectF(plate.left(), plate.top() + 22 * unit, w, 40 * unit),
                   Draw::Font(27 * unit, Draw::Weight::Heavy), theme->card_text, Qt::AlignCenter);
        Draw::Text(
            painter, text,
            QRectF(plate.left() + 16 * unit, plate.top() + 66 * unit, w - 32 * unit, 30 * unit),
            Draw::Font(16.5 * unit), theme->card_muted, Qt::AlignCenter);
        if (games.empty()) {
            PaintButton(painter, ADD_GAMES, tr("Add games"), Draw::Glyph::Folder, theme->button,
                        theme->button_text, 20, Draw::Weight::Heavy);
        }
    }

    // Half circles at the edges turn the page
    for (const int id : {PAGE_LEFT, PAGE_RIGHT}) {
        const Spot* spot = FindSpot(id);
        if (!spot) {
            continue;
        }
        const double radius = spot->area.height() / 2 * (1 + 0.06 * Hover(id) - 0.05 * Press(id));
        const QPointF center(id == PAGE_LEFT ? 0.0 : width(), spot->area.center().y());
        painter.setPen(QPen(Faded(theme->bar_text, 0.18), 1.4 * unit));
        painter.setBrush(theme->bar);
        painter.drawEllipse(center, radius, radius);
        const double size = radius * 0.72;
        const double x = id == PAGE_LEFT ? radius * 0.44 : width() - radius * 0.44;
        Draw::Symbol(painter, id == PAGE_LEFT ? Draw::Glyph::Left : Draw::Glyph::Right,
                     QRectF(x - size / 2, center.y() - size / 2, size, size), theme->bar_text);
    }

    if (Dirty(QRectF(0, 0, width(), 62 * unit))) {
        PaintTopBar(painter);
    }

    const double foot = 54 * unit;
    const QRectF strip(0, height() - foot, width(), foot);
    if (!Dirty(strip)) {
        return;
    }
    painter.fillRect(strip, theme->title_bar);
    painter.fillRect(QRectF(0, strip.top(), width(), 1.4 * unit), Faded(theme->title_text, 0.12));
    if (count > 0 && chosen < count) {
        const Game& game = games[static_cast<std::size_t>(shown[static_cast<std::size_t>(chosen)])];
        Draw::Text(painter, game.title, strip.adjusted(150 * unit, 0, -150 * unit, 0),
                   Draw::Font(24 * unit, Draw::Weight::Heavy), theme->title_text, Qt::AlignCenter);
        if (width() > 760 * unit) {
            Draw::Text(
                painter,
                tr("%n game(s)", nullptr, count)
                    .replace(QStringLiteral("(s)"), count == 1 ? QString{} : QStringLiteral("s")),
                strip.adjusted(0, 0, -26 * unit, 0), Draw::Font(15 * unit),
                Faded(theme->title_text, 0.72), Qt::AlignRight | Qt::AlignVCenter);
        }
    }
}

void HomeScreen::PaintDetails(QPainter& painter, double shown_part) {
    if (!opened) {
        return;
    }
    const Game& game = *opened;
    painter.setOpacity(shown_part);
    Draw::Panel(painter, details_card, 24 * unit, theme->card, theme->panel_border, 1.5 * unit);

    const double inner = 28 * unit;
    const QRectF text = details_card.adjusted(inner, 24 * unit, -inner, -inner);
    double y = text.top();
    const bool roomy = details_card.height() > 400 * unit;
    const QFont title_font = Draw::Font((roomy ? 32 : 27) * unit, Draw::Weight::Heavy);
    const QString title = game.long_title.isEmpty() ? game.title : game.long_title.simplified();
    for (const QString& line : Lines(title, title_font, text.width(), 2)) {
        const double height = (roomy ? 41 : 35) * unit;
        Draw::Text(painter, line, QRectF(text.left(), y, text.width(), height), title_font,
                   theme->card_text);
        y += height;
    }
    if (!game.publisher.isEmpty()) {
        Draw::Text(painter, game.publisher, QRectF(text.left(), y, text.width(), 28 * unit),
                   Draw::Font(17.5 * unit), theme->card_muted);
        y += 28 * unit;
    }
    y += 14 * unit;

    // Facts in two columns
    struct Fact {
        QString name, value;
        QColor dot;
    };
    std::vector<Fact> facts;
    facts.push_back({tr("Play time"),
                     details.play_time.isEmpty() ? tr("Not played yet") : details.play_time,
                     {}});
    if (!game.region.isEmpty()) {
        facts.push_back({tr("Region"),
                         QString(game.region).replace(QLatin1Char('\n'), QStringLiteral(", ")),
                         {}});
    }
    facts.push_back({tr("Size"), QLocale().formattedDataSize(static_cast<qint64>(game.size)), {}});
    if (!game.file_type.isEmpty()) {
        facts.push_back({tr("File type"), game.file_type, {}});
    }
    if (!game.compatibility.isEmpty()) {
        facts.push_back({tr("Compatibility"), game.compatibility, game.compatibility_color});
    }
    if (details.has_update || details.has_dlc) {
        facts.push_back({tr("Installed"),
                         details.has_update && details.has_dlc ? tr("Update, DLC")
                         : details.has_update                  ? tr("Update")
                                                               : tr("DLC"),
                         {}});
    }
    if (game.program_id != 0) {
        facts.push_back(
            {tr("Title ID"),
             QStringLiteral("%1").arg(game.program_id, 16, 16, QLatin1Char('0')).toUpper(),
             {}});
    }
    const Spot* recompile = FindSpot(RECOMPILE);
    const Spot* settings = FindSpot(GAME_SETTINGS);
    const double limit = (recompile  ? recompile->area.top()
                          : settings ? settings->area.top()
                                     : text.bottom()) -
                         12 * unit;
    const double fact_height = 47 * unit;
    const double column = text.width() / 2;
    for (std::size_t i = 0; i < facts.size(); ++i) {
        const double x = text.left() + static_cast<double>(i % 2) * column;
        const double top = y + static_cast<double>(i / 2) * fact_height;
        if (top + fact_height * 0.9 > limit) {
            break;
        }
        const double w = column - 14 * unit;
        Draw::Text(painter, facts[i].name, QRectF(x, top, w, 18 * unit), Draw::Font(14 * unit),
                   theme->card_muted);
        double value_x = x;
        if (facts[i].dot.isValid()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(facts[i].dot);
            painter.drawEllipse(QPointF(x + 6 * unit, top + 30 * unit), 5.5 * unit, 5.5 * unit);
            value_x += 18 * unit;
        }
        Draw::Text(painter, facts[i].value,
                   QRectF(value_x, top + 17 * unit, w - (value_x - x), 25 * unit),
                   Draw::Font(18 * unit, Draw::Weight::Bold), theme->card_text);
    }

    if (recompile) {
        const QRectF row(text.left(), recompile->area.top(),
                         recompile->area.left() - text.left() - 12 * unit,
                         recompile->area.height());
        painter.fillRect(QRectF(text.left(), row.top() - 13 * unit, text.width(), 1.2 * unit),
                         Faded(theme->card_muted, 0.3));
        const double size = 27 * unit;
        Draw::Symbol(painter, Draw::Glyph::Lightning,
                     QRectF(row.left() - 3 * unit, row.center().y() - size / 2, size, size),
                     details.recompiled ? theme->accent : Faded(theme->card_muted, 0.8));
        const QRectF words = row.adjusted(33 * unit, 0, 0, 0);
        Draw::Text(painter,
                   details.recompiled ? tr("Recompiled for this PC") : tr("Not recompiled yet"),
                   QRectF(words.left(), words.top(), words.width(), row.height() * 0.55),
                   Draw::Font(17 * unit, Draw::Weight::Bold), theme->card_text);
        Draw::Text(painter,
                   details.recompiled ? tr("Runs as native code")
                                      : tr("Optional: the game also runs without it"),
                   QRectF(words.left(), words.top() + row.height() * 0.5, words.width(),
                          row.height() * 0.5),
                   Draw::Font(14 * unit), theme->card_muted);
        PaintButton(painter, RECOMPILE, tr("Recompile…"), std::nullopt, theme->back,
                    theme->back_text, 17, Draw::Weight::Bold);
    }
    PaintButton(painter, GAME_SETTINGS, tr("Game settings"), Draw::Glyph::Settings, theme->back,
                theme->back_text, 17, Draw::Weight::Bold);
    painter.setOpacity(shown_part * (details.has_save_data ? 1.0 : 0.5));
    PaintButton(painter, SAVE_FOLDER, tr("Save data"), Draw::Glyph::Folder, theme->back,
                theme->back_text, 17, Draw::Weight::Bold);
    painter.setOpacity(shown_part);
    PaintButton(painter, MORE, {}, Draw::Glyph::More, theme->back, theme->back_text, 19,
                Draw::Weight::Bold);

    if (const Spot* star = FindSpot(FAVORITE)) {
        Draw::Panel(painter, star->area, star->area.height() / 2, theme->bar,
                    Faded(theme->bar_text, 0.12 + 0.2 * Hover(FAVORITE)), 1.4 * unit);
        const double size = 24 * unit * (1 + 0.1 * Hover(FAVORITE));
        const QFont font = Draw::Font(17 * unit, Draw::Weight::Bold);
        const QString label = game.favorite ? tr("Favorite") : tr("Add favorite");
        const double wide =
            std::min(star->area.width() - 60 * unit, QFontMetricsF(font).horizontalAdvance(label));
        const double x = star->area.center().x() - (wide + 32 * unit) / 2;
        Draw::Symbol(
            painter, game.favorite ? Draw::Glyph::Star : Draw::Glyph::StarOutline,
            QRectF(x + 12 * unit - size / 2, star->area.center().y() - size / 2, size, size),
            game.favorite ? QColor(255, 190, 20) : theme->bar_text);
        Draw::Text(painter, label,
                   QRectF(x + 32 * unit, star->area.top(), wide + unit, star->area.height()), font,
                   theme->bar_text);
    }

    PaintButton(painter, BACK, tr("Back"), Draw::Glyph::Left, theme->back, theme->back_text, 23,
                Draw::Weight::Heavy);
    PaintButton(painter, LAUNCH, tr("Launch"), Draw::Glyph::Play, theme->button, theme->button_text,
                26, Draw::Weight::Heavy);
    painter.setOpacity(1);
}

void HomeScreen::PaintThemes(QPainter& painter, double shown_part) {
    painter.save();
    painter.setOpacity(shown_part);
    painter.translate((1 - shown_part) * 40 * unit, 0);
    const double bar = 58 * unit, round = 18 * unit;

    painter.setClipRect(theme_view.adjusted(-12 * unit, 0, 0, 0), Qt::IntersectClip);
    std::optional<ThemeGroup> group;
    for (int i = 0; i < static_cast<int>(themes.size()); ++i) {
        const Spot* spot = FindSpot(FIRST_THEME + i);
        if (!spot) {
            continue;
        }
        const ThemeEntry& entry = themes[static_cast<std::size_t>(i)];
        const QRectF& area = spot->area;
        if (entry.group != group) {
            group = entry.group;
            const QString name = entry.group == ThemeGroup::Colors   ? tr("Colors")
                                 : entry.group == ThemeGroup::Styles ? tr("Styles")
                                                                     : tr("Your themes");
            Draw::Text(painter, name,
                       QRectF(area.left(), area.top() - 42 * unit, 500 * unit, 34 * unit),
                       Draw::Font(23 * unit, Draw::Weight::Heavy), Qt::white,
                       Qt::AlignLeft | Qt::AlignVCenter, QColor(0, 0, 0, 120));
        }
        if (area.bottom() < -40 * unit || area.top() > height()) {
            continue;
        }
        const double radius = 13 * unit;
        const double grow = Hover(spot->id) * 3 * unit - Press(spot->id) * 2 * unit;
        const QRectF card = area.adjusted(-grow, -grow, grow, grow);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 60));
        painter.drawRoundedRect(card.translated(0, 3 * unit), radius, radius);
        const auto preview = previews.find(entry.id);
        if (preview != previews.end() && !preview->second.isNull()) {
            QBrush brush(preview->second);
            brush.setTransform(QTransform::fromTranslate(card.x(), card.y())
                                   .scale(card.width() / preview->second.width(),
                                          card.height() / preview->second.height()));
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.setBrush(brush);
        } else {
            painter.setBrush(QColor(128, 128, 134, 120));
        }
        painter.setPen(QPen(QColor(255, 255, 255, 150), 1.5 * unit));
        painter.drawRoundedRect(card, radius, radius);
        const bool active = entry.id == wanted_theme;
        if (active) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(theme->cursor_glow, 7 * unit));
            painter.drawRoundedRect(card, radius, radius);
            painter.setPen(QPen(theme->cursor, 3.6 * unit));
            painter.drawRoundedRect(card, radius, radius);
            const double badge = 28 * unit;
            const QRectF circle(card.left() + 8 * unit, card.top() + 8 * unit, badge, badge);
            painter.setPen(QPen(Qt::white, 2 * unit));
            painter.setBrush(theme->cursor);
            painter.drawEllipse(circle);
            Draw::Symbol(painter, Draw::Glyph::Check,
                         circle.adjusted(badge * 0.2, badge * 0.2, -badge * 0.2, -badge * 0.2),
                         Qt::white);
        }
        Draw::Text(painter, entry.name,
                   QRectF(area.left(), area.bottom() + 6 * unit, area.width(), 24 * unit),
                   Draw::Font(16.5 * unit, Draw::Weight::Bold), Qt::white,
                   Qt::AlignHCenter | Qt::AlignVCenter, QColor(0, 0, 0, 130));
        const int remove = FIRST_DELETE + i;
        const double visible =
            std::max({Hover(spot->id), Hover(remove), by_keys && focused == remove ? 1.0 : 0.0});
        if (entry.group == ThemeGroup::Yours && visible > 0) {
            const QRectF& button = FindSpot(remove)->area;
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, static_cast<int>(165 * visible)));
            painter.drawEllipse(button);
            const double inset = button.width() * 0.24;
            Draw::Symbol(painter, Draw::Glyph::Trash, button.adjusted(inset, inset, -inset, -inset),
                         QColor(255, 255, 255, static_cast<int>(255 * visible)));
        }
    }
    painter.setClipping(false);

    // The side
    const Spot* music = FindSpot(MUSIC_SLIDER);
    const Spot* folder = FindSpot(THEME_FOLDER);
    const Spot* back = FindSpot(BACK);
    if (!music || !folder || !back) {
        painter.restore();
        return;
    }
    const double inner = 20 * unit;
    const QRectF card(folder->area.left() - inner, bar + 13 * unit,
                      folder->area.width() + 2 * inner,
                      folder->area.bottom() + inner - bar - 13 * unit);
    Draw::Panel(painter, card, 22 * unit, theme->card, theme->panel_border, 1.5 * unit);
    const auto heading = [&](const QString& name, double y) {
        Draw::Text(painter, name,
                   QRectF(card.left() + inner, y, card.width() - 2 * inner, 30 * unit),
                   Draw::Font(20 * unit, Draw::Weight::Heavy), theme->card_text);
    };
    heading(tr("Sound"), card.top() + 18 * unit);
    for (const auto& [id, glyph, value] :
         {std::tuple{MUSIC_SLIDER, Draw::Glyph::Note, options.music_volume},
          std::tuple{EFFECTS_SLIDER, Draw::Glyph::Speaker, options.effects_volume}}) {
        const QRectF& area = FindSpot(id)->area;
        const double size = 24 * unit;
        Draw::Symbol(painter, glyph,
                     QRectF(card.left() + inner, area.center().y() - size / 2, size, size),
                     Faded(theme->card_text, value == 0 ? 0.35 : 0.85));
        PaintSlider(painter, id, value / 100.0, theme->card_text);
    }

    const double own = card.top() + 156 * unit;
    heading(tr("Your own themes"), own);
    const QFont font = Draw::Font(15 * unit);
    double y = own + 34 * unit;
    const Spot* add = FindSpot(ADD_THEMES);
    const QString hint =
        tr("Add themes that you dumped from your 3DS, or homebrew themes. Background, tiles, "
           "sounds and music come along. You can also drop them on this window.");
    const int max_lines =
        std::max(0, static_cast<int>((add->area.top() - 10 * unit - y) / (20 * unit)));
    for (const QString& line : Lines(hint, font, card.width() - 2 * inner, max_lines)) {
        Draw::Text(painter, line,
                   QRectF(card.left() + inner, y, card.width() - 2 * inner, 20 * unit), font,
                   theme->card_muted);
        y += 20 * unit;
    }
    PaintButton(painter, ADD_THEMES, import_running ? tr("Adding…") : tr("Add themes…"),
                Draw::Glyph::Plus, theme->button, theme->button_text, 18, Draw::Weight::Heavy);
    PaintButton(painter, THEME_FOLDER, tr("Open theme folder"), Draw::Glyph::Folder, theme->back,
                theme->back_text, 16.5, Draw::Weight::Bold);

    Draw::Panel(painter,
                QRectF(-round * 2, -round * 2, back->area.width() + round * 2, bar + round * 2),
                round, theme->bar, Faded(theme->bar_text, 0.10), 1.2 * unit);
    const double size = 24 * unit * (1 + 0.1 * Hover(BACK));
    Draw::Symbol(painter, Draw::Glyph::Left, QRectF(20 * unit, bar / 2 - size / 2, size, size),
                 theme->bar_text);
    Draw::Text(painter, tr("Themes"), QRectF(54 * unit, 0, back->area.width() - 60 * unit, bar),
               Draw::Font(23 * unit, Draw::Weight::Heavy), theme->bar_text);
    painter.restore();
}

void HomeScreen::PaintFocus(QPainter& painter, double opacity) {
    if (!by_keys || focused == NONE) {
        return;
    }
    const Spot* spot = FindSpot(focused);
    if (!spot) {
        return;
    }
    const double grow = 3 * unit;
    const bool round = focused == FAVORITES || focused == SORT || focused == THEMES ||
                       focused == SEARCH || focused == FAVORITE || focused >= FIRST_DELETE;
    QRectF area = spot->area.adjusted(-grow, -grow, grow, grow);
    if (area.top() < 3 * unit) {
        area = spot->area.adjusted(4 * unit, 6 * unit, -4 * unit, -6 * unit);
    }
    const double radius = round ? area.height() / 2 : std::min(16 * unit, area.height() / 3);
    painter.setOpacity(opacity);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(theme->cursor_glow, 6 * unit));
    painter.drawRoundedRect(area, radius, radius);
    painter.setPen(QPen(theme->cursor, 3 * unit));
    painter.drawRoundedRect(area, radius, radius);
    painter.setOpacity(1);
}

void HomeScreen::PaintMessage(QPainter& painter) {
    const double part = message_shown.Eased();
    if (part <= 0) {
        return;
    }
    const QFont font = Draw::Font(17 * unit, Draw::Weight::Bold);
    const double wide = std::min(width() - 80 * unit, 760 * unit);
    const QStringList lines = Lines(message, font, wide, 3);
    double text_width = 0;
    for (const QString& line : lines) {
        text_width = std::max(text_width, QFontMetricsF(font).horizontalAdvance(line));
    }
    const double line_height = 24 * unit;
    const QSizeF size(text_width + 48 * unit,
                      static_cast<double>(lines.size()) * line_height + 26 * unit);
    const QRectF plate((width() - size.width()) / 2, height() - (72 * unit + size.height()) * part,
                       size.width(), size.height());
    painter.setOpacity(part);
    Draw::Panel(painter, plate, 20 * unit, QColor(28, 31, 38, 238), QColor(255, 255, 255, 60),
                1.4 * unit);
    double y = plate.top() + 13 * unit;
    for (const QString& line : lines) {
        Draw::Text(painter, line, QRectF(plate.left(), y, plate.width(), line_height), font,
                   Qt::white, Qt::AlignCenter);
        y += line_height;
    }
    painter.setOpacity(1);
}

void HomeScreen::paintEvent(QPaintEvent* event) {
    if (!theme) {
        return;
    }
    Arrange();
    dirty = event->region();
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform |
                           QPainter::TextAntialiasing);
    // Each page finds its own things, also while it fades out
    const auto paint_page = [this](Page which, const auto& paint) {
        spots = &layouts[static_cast<std::size_t>(which)];
        paint();
        spots = &layouts[static_cast<std::size_t>(page)];
    };

    const double game_page = to_details.Eased();
    const double theme_page = to_themes.Eased();
    const double most = MaxScroll();
    const double pan = most > 0 ? std::clamp(scroll.at / most, 0.0, 1.0) : 0.0;

    if (game_page < 1) {
        PaintBackdrop(painter, theme->home, theme->home_motion,
                      home_backdrops[static_cast<std::size_t>(background_frame)], background_frame,
                      pan, true);
    }
    if (game_page > 0) {
        painter.setOpacity(game_page);
        // A wide picture shows another part of itself for each game
        const double place =
            shown.size() > 1 ? static_cast<double>(chosen) / static_cast<double>(shown.size() - 1)
                             : 0.0;
        PaintBackdrop(painter, theme->details, theme->details_motion, details_backdrop, 0, place,
                      false);
        painter.setOpacity(1);
    }

    // The page that leaves is gone before the other one is all there
    const double grid = 1 - std::max(game_page, theme_page);
    if (grid > 0.01) {
        painter.setOpacity(std::pow(grid, 1.6));
        paint_page(Page::Games, [&] { PaintGames(painter); });
        painter.setOpacity(1);
    }
    if (theme_page > 0) {
        painter.fillRect(rect(), QColor(0, 0, 0, static_cast<int>(home_shade * theme_page)));
        paint_page(Page::Themes, [&] { PaintThemes(painter, theme_page); });
    }
    if (game_page > 0 && opened) {
        paint_page(Page::Details, [&] { PaintDetails(painter, std::pow(game_page, 1.4)); });
        // The tile flies from the grid to its place
        const auto at = std::ranges::find(games, opened->path, &Game::path);
        const int game = at == games.end() ? -1 : static_cast<int>(at - games.begin());
        const double zoom = launching.Eased();
        QRectF area = Between(opened_from, details_tile, game_page);
        const double grow = area.width() * 0.09 * zoom;
        area.adjust(-grow, -grow, grow, grow);
        if (PlaceOf(opened->path) < 0) {
            painter.setOpacity(game_page);
        }
        if (game_page < 1 || zoom > 0) {
            // Moving: stretched from the size that it will have
            const double ratio = devicePixelRatioF();
            const QPixmap& frame =
                TileFrame(static_cast<int>(std::lround(details_tile.width() * ratio)));
            const QPixmap& icon = Icon(game, static_cast<int>(std::lround(
                                                 details_tile.width() * theme->tile_icon * ratio)));
            painter.drawPixmap(area, frame, QRectF(frame.rect()));
            const double side = area.width() * theme->tile_icon;
            painter.drawPixmap(
                QRectF(area.center().x() - side / 2, area.center().y() - side / 2, side, side),
                icon, QRectF(icon.rect()));
        } else {
            PaintTile(painter, area, game, 0);
        }
        painter.setOpacity(1);
    }
    PaintFocus(painter, page == Page::Games     ? std::pow(std::max(grid, 0.0), 1.6)
                        : page == Page::Details ? std::pow(game_page, 1.4)
                                                : theme_page);
    PaintMessage(painter);

    if (theme_change.at < 1 && !before_theme.isNull()) {
        painter.setOpacity(1 - theme_change.Eased());
        painter.drawPixmap(rect(), before_theme);
        painter.setOpacity(1);
    }
    if (launching.at > 0) {
        const double dark = std::clamp(launching.at * 1.5 - 0.5, 0.0, 1.0);
        painter.fillRect(rect(), QColor(0, 0, 0, static_cast<int>(255 * dark)));
    }
}

} // namespace Fusion::Launcher
