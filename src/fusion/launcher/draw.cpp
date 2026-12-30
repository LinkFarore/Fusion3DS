// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainterPath>
#include "fusion/launcher/draw.h"

namespace Fusion::Launcher::Draw {

namespace {

constexpr double PI = std::numbers::pi;

QPainterPath Star(double outer, double inner) {
    QPainterPath path;
    for (int i = 0; i < 10; ++i) {
        const double angle = i * PI / 5 - PI / 2;
        const double radius = i % 2 ? inner : outer;
        const QPointF point(0.5 + radius * std::cos(angle), 0.53 + radius * std::sin(angle));
        i == 0 ? path.moveTo(point) : path.lineTo(point);
    }
    path.closeSubpath();
    return path;
}

QPainterPath Gear() {
    QPainterPath path;
    constexpr int TEETH = 8;
    for (int i = 0; i < TEETH; ++i) {
        const double middle = i * 2 * PI / TEETH;
        const auto at = [middle](double angle, double radius) {
            return QPointF(0.5 + radius * std::cos(middle + angle),
                           0.5 + radius * std::sin(middle + angle));
        };
        i == 0 ? path.moveTo(at(-0.25, 0.33)) : path.lineTo(at(-0.25, 0.33));
        path.lineTo(at(-0.17, 0.45));
        path.lineTo(at(0.17, 0.45));
        path.lineTo(at(0.25, 0.33));
    }
    path.closeSubpath();
    QPainterPath hole;
    hole.addEllipse(QPointF(0.5, 0.5), 0.145, 0.145);
    return path.subtracted(hole);
}

QPainterPath FolderShape() {
    QPainterPath path;
    path.moveTo(0.08, 0.26);
    path.quadTo(0.08, 0.19, 0.15, 0.19);
    path.lineTo(0.38, 0.19);
    path.lineTo(0.47, 0.29);
    path.lineTo(0.85, 0.29);
    path.quadTo(0.92, 0.29, 0.92, 0.36);
    path.lineTo(0.92, 0.74);
    path.quadTo(0.92, 0.81, 0.85, 0.81);
    path.lineTo(0.15, 0.81);
    path.quadTo(0.08, 0.81, 0.08, 0.74);
    path.closeSubpath();
    return path;
}

} // Anonymous namespace

void Symbol(QPainter& painter, Glyph glyph, const QRectF& area, const QColor& color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(area.topLeft());
    painter.scale(area.width(), area.height());

    const auto line = [&](double width) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    const auto fill = [&] {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
    };
    const auto rounded = [&](double x, double y, double w, double h, double r) {
        painter.drawRoundedRect(QRectF(x, y, w, h), r, r);
    };
    const auto polyline = [&](std::initializer_list<QPointF> points) {
        painter.drawPolyline(std::data(points), static_cast<int>(points.size()));
    };

    switch (glyph) {
    case Glyph::Menu:
        fill();
        for (const double y : {0.20, 0.44, 0.68}) {
            rounded(0.12, y, 0.76, 0.12, 0.06);
        }
        break;
    case Glyph::Settings:
        fill();
        painter.drawPath(Gear());
        break;
    case Glyph::Search:
        line(0.11);
        painter.drawEllipse(QPointF(0.43, 0.43), 0.27, 0.27);
        painter.drawLine(QPointF(0.64, 0.64), QPointF(0.86, 0.86));
        break;
    case Glyph::Star:
        painter.setPen(QPen(color, 0.07, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(color);
        painter.drawPath(Star(0.44, 0.20));
        break;
    case Glyph::StarOutline:
        line(0.085);
        painter.drawPath(Star(0.42, 0.19));
        break;
    case Glyph::Sort:
        fill();
        rounded(0.44, 0.20, 0.46, 0.11, 0.055);
        rounded(0.44, 0.445, 0.33, 0.11, 0.055);
        rounded(0.44, 0.69, 0.20, 0.11, 0.055);
        line(0.10);
        painter.drawLine(QPointF(0.22, 0.20), QPointF(0.22, 0.79));
        polyline({{0.09, 0.66}, {0.22, 0.80}, {0.35, 0.66}});
        break;
    case Glyph::Themes: {
        // A palette
        fill();
        QPainterPath path;
        path.addEllipse(QRectF(0.08, 0.12, 0.84, 0.76));
        QPainterPath holes;
        holes.addEllipse(QPointF(0.30, 0.44), 0.075, 0.075);
        holes.addEllipse(QPointF(0.47, 0.29), 0.075, 0.075);
        holes.addEllipse(QPointF(0.67, 0.36), 0.075, 0.075);
        holes.addEllipse(QPointF(0.70, 0.76), 0.17, 0.15);
        painter.drawPath(path.subtracted(holes));
        break;
    }
    case Glyph::BigTiles:
        fill();
        rounded(0.16, 0.16, 0.68, 0.68, 0.14);
        break;
    case Glyph::SmallTiles:
        fill();
        for (int i = 0; i < 9; ++i) {
            rounded(0.12 + i % 3 * 0.275, 0.12 + i / 3 * 0.275, 0.21, 0.21, 0.05);
        }
        break;
    case Glyph::Left:
        line(0.15);
        polyline({{0.62, 0.20}, {0.34, 0.50}, {0.62, 0.80}});
        break;
    case Glyph::Right:
        line(0.15);
        polyline({{0.38, 0.20}, {0.66, 0.50}, {0.38, 0.80}});
        break;
    case Glyph::Plus:
        fill();
        rounded(0.43, 0.14, 0.14, 0.72, 0.07);
        rounded(0.14, 0.43, 0.72, 0.14, 0.07);
        break;
    case Glyph::Folder:
        fill();
        painter.drawPath(FolderShape());
        break;
    case Glyph::NewFolder: {
        fill();
        QPainterPath plus;
        plus.setFillRule(Qt::WindingFill);
        plus.addRoundedRect(QRectF(0.455, 0.40, 0.09, 0.32), 0.045, 0.045);
        plus.addRoundedRect(QRectF(0.34, 0.515, 0.32, 0.09), 0.045, 0.045);
        painter.drawPath(FolderShape().subtracted(plus));
        break;
    }
    case Glyph::Pencil:
        painter.setPen(QPen(color, 0.05, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(color);
        for (const auto& points : {std::array{QPointF(0.60, 0.21), QPointF(0.79, 0.40),
                                              QPointF(0.37, 0.82), QPointF(0.18, 0.63)},
                                   std::array{QPointF(0.67, 0.14), QPointF(0.73, 0.10),
                                              QPointF(0.90, 0.27), QPointF(0.86, 0.33)},
                                   std::array{QPointF(0.13, 0.70), QPointF(0.30, 0.87),
                                              QPointF(0.11, 0.89), QPointF(0.11, 0.89)}}) {
            painter.drawPolygon(points.data(), static_cast<int>(points.size()));
        }
        break;
    case Glyph::Out:
        // An arrow that leaves a box
        line(0.10);
        polyline(
            {{0.36, 0.40}, {0.16, 0.40}, {0.16, 0.86}, {0.84, 0.86}, {0.84, 0.40}, {0.64, 0.40}});
        polyline({{0.50, 0.66}, {0.50, 0.14}});
        polyline({{0.32, 0.31}, {0.50, 0.13}, {0.68, 0.31}});
        break;
    case Glyph::Download:
        // An arrow into a tray
        line(0.10);
        polyline({{0.16, 0.62}, {0.16, 0.86}, {0.84, 0.86}, {0.84, 0.62}});
        polyline({{0.50, 0.12}, {0.50, 0.64}});
        polyline({{0.32, 0.47}, {0.50, 0.65}, {0.68, 0.47}});
        break;
    case Glyph::Play: {
        painter.setPen(QPen(color, 0.12, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(color);
        const std::array points{QPointF(0.30, 0.22), QPointF(0.78, 0.50), QPointF(0.30, 0.78)};
        painter.drawPolygon(points.data(), static_cast<int>(points.size()));
        break;
    }
    case Glyph::Lightning: {
        painter.setPen(QPen(color, 0.05, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(color);
        const std::array points{QPointF(0.58, 0.08), QPointF(0.22, 0.56), QPointF(0.47, 0.56),
                                QPointF(0.40, 0.92), QPointF(0.78, 0.42), QPointF(0.52, 0.42)};
        painter.drawPolygon(points.data(), static_cast<int>(points.size()));
        break;
    }
    case Glyph::More:
        fill();
        for (const double x : {0.20, 0.50, 0.80}) {
            painter.drawEllipse(QPointF(x, 0.5), 0.095, 0.095);
        }
        break;
    case Glyph::Trash:
        line(0.09);
        polyline({{0.14, 0.27}, {0.86, 0.27}});
        polyline({{0.37, 0.27}, {0.40, 0.14}, {0.60, 0.14}, {0.63, 0.27}});
        polyline({{0.23, 0.27}, {0.29, 0.86}, {0.71, 0.86}, {0.77, 0.27}});
        polyline({{0.42, 0.42}, {0.43, 0.70}});
        polyline({{0.58, 0.42}, {0.57, 0.70}});
        break;
    case Glyph::Check:
        line(0.15);
        polyline({{0.20, 0.52}, {0.42, 0.74}, {0.82, 0.28}});
        break;
    case Glyph::Note:
        line(0.09);
        polyline({{0.35, 0.74}, {0.35, 0.22}, {0.80, 0.14}, {0.80, 0.65}});
        fill();
        painter.drawEllipse(QPointF(0.245, 0.75), 0.14, 0.115);
        painter.drawEllipse(QPointF(0.695, 0.66), 0.14, 0.115);
        break;
    case Glyph::Speaker: {
        painter.setPen(QPen(color, 0.06, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(color);
        const std::array points{QPointF(0.10, 0.38), QPointF(0.26, 0.38), QPointF(0.48, 0.19),
                                QPointF(0.48, 0.81), QPointF(0.26, 0.62), QPointF(0.10, 0.62)};
        painter.drawPolygon(points.data(), static_cast<int>(points.size()));
        line(0.08);
        painter.drawArc(QRectF(0.42, 0.34, 0.26, 0.32), -55 * 16, 110 * 16);
        painter.drawArc(QRectF(0.42, 0.20, 0.44, 0.60), -55 * 16, 110 * 16);
        break;
    }
    case Glyph::Close:
        line(0.13);
        painter.drawLine(QPointF(0.24, 0.24), QPointF(0.76, 0.76));
        painter.drawLine(QPointF(0.76, 0.24), QPointF(0.24, 0.76));
        break;
    case Glyph::Console: {
        // Two halves with a screen in each
        fill();
        QPainterPath path;
        path.addRoundedRect(QRectF(0.14, 0.08, 0.72, 0.40), 0.08, 0.08);
        path.addRoundedRect(QRectF(0.14, 0.52, 0.72, 0.40), 0.08, 0.08);
        QPainterPath screens;
        screens.addRoundedRect(QRectF(0.25, 0.15, 0.50, 0.26), 0.03, 0.03);
        screens.addRoundedRect(QRectF(0.34, 0.59, 0.32, 0.24), 0.03, 0.03);
        painter.drawPath(path.subtracted(screens));
        break;
    }
    case Glyph::Picture: {
        // Hills and a sun in a frame
        line(0.09);
        painter.drawRoundedRect(QRectF(0.11, 0.17, 0.78, 0.66), 0.10, 0.10);
        fill();
        painter.drawEllipse(QPointF(0.33, 0.37), 0.075, 0.075);
        painter.setPen(QPen(color, 0.05, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const std::array points{QPointF(0.20, 0.73), QPointF(0.37, 0.54), QPointF(0.47, 0.63),
                                QPointF(0.64, 0.41), QPointF(0.80, 0.62), QPointF(0.80, 0.73)};
        painter.drawPolygon(points.data(), static_cast<int>(points.size()));
        break;
    }
    case Glyph::Controller: {
        fill();
        QPainterPath path;
        path.moveTo(0.28, 0.25);
        path.lineTo(0.72, 0.25);
        path.cubicTo(0.88, 0.25, 0.92, 0.42, 0.955, 0.62);
        path.cubicTo(0.99, 0.82, 0.86, 0.86, 0.77, 0.75);
        path.lineTo(0.68, 0.64);
        path.lineTo(0.32, 0.64);
        path.lineTo(0.23, 0.75);
        path.cubicTo(0.14, 0.86, 0.01, 0.82, 0.045, 0.62);
        path.cubicTo(0.08, 0.42, 0.12, 0.25, 0.28, 0.25);
        QPainterPath holes;
        holes.setFillRule(Qt::WindingFill);
        holes.addRoundedRect(QRectF(0.265, 0.34, 0.07, 0.21), 0.02, 0.02);
        holes.addRoundedRect(QRectF(0.195, 0.41, 0.21, 0.07), 0.02, 0.02);
        holes.addEllipse(QPointF(0.63, 0.49), 0.05, 0.05);
        holes.addEllipse(QPointF(0.75, 0.40), 0.05, 0.05);
        painter.drawPath(path.subtracted(holes));
        break;
    }
    }
    painter.restore();
}

QFont Font(double pixels, Weight weight) {
    // Windows gives each weight a family name of its own, other systems do not
    static const std::array<QString, 3> families = [] {
        std::array<QString, 3> names;
        static constexpr std::array styles{"SemiBold", "Bold", "ExtraBold"};
        for (std::size_t i = 0; i < styles.size(); ++i) {
            const QString style = QLatin1String(styles[i]);
            const int id = QFontDatabase::addApplicationFont(
                QStringLiteral(":/launcher_themes/fonts/Nunito-%1.ttf").arg(style));
            for (const QString& name : QFontDatabase::applicationFontFamilies(id)) {
                if (names[i].isEmpty() || name.endsWith(style)) {
                    names[i] = name;
                }
            }
        }
        return names;
    }();
    QFont font(families[static_cast<std::size_t>(weight)]);
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(pixels))));
    font.setWeight(weight == Weight::Normal ? QFont::DemiBold
                   : weight == Weight::Bold ? QFont::Bold
                                            : QFont::ExtraBold);
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

double Text(QPainter& painter, const QString& text, const QRectF& area, const QFont& font,
            const QColor& color, Qt::Alignment alignment, const QColor& shadow) {
    const QFontMetricsF metrics(font);
    const QString line =
        metrics.elidedText(text.simplified(), Qt::ElideRight, std::max(0.0, area.width()));
    painter.setFont(font);
    // Letters such as g reach out of a narrow area, so nothing is cut
    const int flags = static_cast<int>(alignment) | Qt::TextSingleLine | Qt::TextDontClip;
    if (shadow.isValid() && shadow.alpha() > 0) {
        const double offset = std::max(1.0, font.pixelSize() / 16.0);
        painter.setPen(shadow);
        painter.drawText(area.translated(0, offset), flags, line);
    }
    painter.setPen(color);
    painter.drawText(area, flags, line);
    return metrics.horizontalAdvance(line);
}

QColor ReadableOn(const QColor& color) {
    // Halfway in contrast between the two
    const auto light = [](double part) { return std::pow(part, 2.2); };
    const double luminance = 0.2126 * light(color.redF()) + 0.7152 * light(color.greenF()) +
                             0.0722 * light(color.blueF());
    return luminance > 0.18 ? QColor(24, 24, 28) : QColor(255, 255, 255);
}

void Panel(QPainter& painter, const QRectF& area, double radius, const QColor& fill,
           const QColor& border, double border_width) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    if (border.isValid() && border.alpha() > 0 && border_width > 0) {
        painter.setPen(QPen(border, border_width));
    } else {
        painter.setPen(Qt::NoPen);
    }
    painter.drawRoundedRect(area, radius, radius);
}

void Cursor(QPainter& painter, const QRectF& area, const Theme& theme, double thickness,
            double glow) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    const double radius = area.width() * 0.19;
    const double straight = area.width() * 0.085;
    QPainterPath path;
    for (int corner = 0; corner < 4; ++corner) {
        const double x = corner == 0 || corner == 3 ? area.left() : area.right();
        const double y = corner < 2 ? area.top() : area.bottom();
        const double dx = corner == 0 || corner == 3 ? 1 : -1;
        const double dy = corner < 2 ? 1 : -1;
        path.moveTo(x, y + dy * (radius + straight));
        path.lineTo(x, y + dy * radius);
        path.quadTo(x, y, x + dx * radius, y);
        path.lineTo(x + dx * (radius + straight), y);
    }
    const auto stroke = [&](QColor color, double width, double alpha) {
        color.setAlphaF(static_cast<float>(color.alphaF() * alpha));
        painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(path);
    };
    stroke(theme.cursor_glow, thickness * 3.6, 0.10 + 0.12 * glow);
    stroke(theme.cursor_glow, thickness * 2.7, 0.16 + 0.16 * glow);
    stroke(theme.cursor_glow, thickness * 1.8, 0.90);
    stroke(theme.cursor, thickness, 1.0);
    painter.restore();
}

void Button(QPainter& painter, const QRectF& area, double radius, const Gradient& gradient,
            const QColor& border, double border_width, double hover, double press) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const auto lit = [&](const QColor& color) {
        QColor result = color.lighter(100 + static_cast<int>(8 * hover));
        return result.darker(100 + static_cast<int>(18 * press));
    };
    // A soft shadow lifts it off the picture behind
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 14));
    for (int i = 3; i > 0; --i) {
        const double grow = i * border_width * 0.9;
        painter.drawRoundedRect(area.adjusted(-grow, -grow * 0.4, grow, grow * 1.4), radius + grow,
                                radius + grow);
    }
    QLinearGradient body(area.topLeft(), area.bottomLeft());
    body.setColorAt(0, lit(gradient.top));
    body.setColorAt(1, lit(gradient.bottom));
    painter.setBrush(body);
    painter.setPen(QPen(border, border_width));
    painter.drawRoundedRect(area, radius, radius);
    // Light on the upper half
    QLinearGradient gloss(area.topLeft(), area.center());
    gloss.setColorAt(0, QColor(255, 255, 255, static_cast<int>(54 * (1 - press))));
    gloss.setColorAt(1, QColor(255, 255, 255, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(gloss);
    const double inset = border_width * 0.5;
    painter.drawRoundedRect(area.adjusted(inset, inset, -inset, -area.height() * 0.45),
                            radius - inset, radius - inset);
    painter.restore();
}

QRectF Cover(const QSize& picture, Theme::Motion motion, const QSizeF& area, int frame,
             double pan) {
    QRectF part(0, 0, picture.width(), picture.height());
    if (motion == Theme::Motion::Flip || motion == Theme::Motion::Bounce) {
        part.setWidth(picture.width() / 3.0);
        part.moveLeft(part.width() * std::clamp(frame, 0, 2));
    }
    const double wanted = area.width() / std::max(1.0, area.height());
    if (part.width() / part.height() > wanted) {
        const double width = part.height() * wanted;
        const double place = motion == Theme::Motion::Pan ? std::clamp(pan, 0.0, 1.0) : 0.5;
        part = QRectF(part.left() + (part.width() - width) * place, 0, width, part.height());
    } else {
        const double height = part.width() / wanted;
        part = QRectF(part.left(), (part.height() - height) / 2, part.width(), height);
    }
    return part;
}

QImage Preview(const Theme& theme, const QSize& size) {
    // Painted in double size, so that the thin lines come out smooth
    const QSize big = size * 2;
    QImage picture(big, QImage::Format_RGB32);
    QPainter painter(&picture);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const QRectF part = Cover(theme.home.size(), theme.home_motion, QSizeF(big), 0, 0);
    painter.drawImage(QPoint(0, 0),
                      theme.home.copy(part.toRect())
                          .scaled(big, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));

    const double w = big.width(), h = big.height();
    Panel(painter, QRectF(w * 0.035, h * 0.115, w * 1.1, h * 0.76), h * 0.05, theme.panel,
          theme.panel_border, h * 0.007);
    Panel(painter, QRectF(-h * 0.1, -h * 0.1, w * 0.13 + h * 0.1, h * 0.18), h * 0.035, theme.bar);
    Panel(painter, QRectF(w * 0.79, -h * 0.1, w * 0.3, h * 0.18), h * 0.035, theme.bar);
    painter.fillRect(QRectF(0, h * 0.915, w, h * 0.085), theme.title_bar);
    painter.fillRect(
        QRectF(w * 0.36, h * 0.948, w * 0.28, h * 0.018),
        QColor(theme.title_text.red(), theme.title_text.green(), theme.title_text.blue(), 170));

    const double side = h * 0.335;
    const QImage tile = theme.tile.scaled(QSize(static_cast<int>(side), static_cast<int>(side)),
                                          Qt::KeepAspectRatio, Qt::SmoothTransformation);
    static constexpr std::array hues{8, 205, 45, 130, 285, 330, 175, 25, 230, 90};
    int index = 0;
    for (double x = w * 0.055; x < w; x += side * 1.045) {
        for (int row = 0; row < 2; ++row) {
            const QRectF place(x, h * 0.145 + row * side * 1.045, side, side);
            painter.drawImage(place.topLeft(), tile);
            const double icon = side * theme.tile_icon;
            const QRectF inner(place.center().x() - icon / 2, place.center().y() - icon / 2, icon,
                               icon);
            const int hue = hues[static_cast<std::size_t>(index) % hues.size()];
            QLinearGradient gradient(inner.topLeft(), inner.bottomRight());
            gradient.setColorAt(0, QColor::fromHsv(hue, 120, 240));
            gradient.setColorAt(1, QColor::fromHsv((hue + 25) % 360, 190, 150));
            painter.setPen(Qt::NoPen);
            painter.setBrush(gradient);
            painter.drawRoundedRect(inner, icon * 0.07, icon * 0.07);
            if (index == 2) {
                const double inset = side * 0.02;
                Cursor(painter, place.adjusted(inset, inset, -inset, -inset), theme, side * 0.05,
                       1.0);
            }
            ++index;
        }
    }
    painter.end();
    return picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

} // namespace Fusion::Launcher::Draw
