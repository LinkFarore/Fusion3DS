// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cmath>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QGroupBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStyleOption>
#include <QTabBar>
#include <QTableView>
#include <QTextEdit>
#include <QToolButton>
#include "fusion/launcher/draw.h"
#include "fusion/launcher/style.h"
#include "fusion/launcher/style_icons.h"
#include "fusion/launcher/style_motion.h"
#include "fusion/launcher/style_parts.h"

namespace Fusion::Launcher {

using namespace Parts;
using Tone::Faded;
using Tone::Mix;

namespace {

constexpr double DISABLED = 0.5; ///< How much is left of the colors of a control

/// A thin border exactly on the pixels at the edge of an area.
void Card(QPainter& painter, const QRectF& area, double radius, const QColor& fill,
          const QColor& border = {}, double width = 1) {
    if (border.isValid()) {
        const double half = width / 2;
        Draw::Panel(painter, area.adjusted(half, half, -half, -half), radius - half, fill, border,
                    width);
    } else {
        Draw::Panel(painter, area, radius, fill);
    }
}

/// The body of a control inside the area of its widget.
QRectF BodyOf(const QRect& area, double unit) {
    // Small ones, such as a button in the cell of a table, do without the room around it
    const int room = std::clamp((area.height() - Pixels(20 * unit)) / 2, 0, Pixels(RING * unit));
    const int beside = std::min(room, std::max(0, area.width() / 8));
    return QRectF(area).adjusted(beside, room, -beside, -room);
}

double RoundOf(const QRectF& body, double unit) {
    return std::min(body.height() * 0.32, 14 * unit);
}

/// Around the control that has the keyboard.
void Ring(QPainter& painter, const QRectF& body, double radius, const Look& look, double unit) {
    const double width = 2 * unit, away = 0.5 * unit + width / 2;
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(look.focus, width));
    painter.drawRoundedRect(body.adjusted(-away, -away, away, away), radius + away, radius + away);
}

/// Whether to show it: after keys, not after the mouse.
bool HasRing(const QStyleOption& option) {
    return option.state & QStyle::State_HasFocus &&
           option.state & QStyle::State_KeyboardFocusChange;
}

bool Is(const QStyleOption& option, QStyle::StateFlag flag) {
    return option.state & flag;
}

/// One or more lines with letters that belong to shortcuts.
void Write(QPainter& painter, const QStyle& style, const QStyleOption* option,
           const QWidget* widget, const QRectF& area, Qt::Alignment alignment, const QString& text,
           const QFont& font, const QColor& color) {
    const bool lines = style.styleHint(QStyle::SH_UnderlineShortcut, option, widget);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(area,
                     static_cast<int>(alignment | Qt::AlignAbsolute) | Qt::TextDontClip |
                         (lines ? Qt::TextShowMnemonic : Qt::TextHideMnemonic),
                     text);
}

/// What fits of one line, with dots at its end.
QString Shortened(const QString& text, const QFont& font, double width) {
    const QFontMetricsF metrics(font);
    if (text.contains(QLatin1Char('\n')) ||
        metrics.size(Qt::TextShowMnemonic, text).width() <= width + 1) {
        return text;
    }
    return metrics.elidedText(text, Qt::ElideRight, std::max(0.0, width), Qt::TextShowMnemonic);
}

/// What a popup stands on: the shadow around it, if there is room, and its card.
void PopupCard(QPainter& painter, const QRect& area, int shadow, double radius, const QColor& fill,
               const Look& look) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF card = QRectF(area).adjusted(shadow, shadow, -shadow, -shadow);
    painter.setPen(Qt::NoPen);
    for (int i = shadow - 2; i > 0; --i) {
        painter.setBrush(QColor(0, 0, 0, look.dark ? 15 : 8));
        painter.drawRoundedRect(card.adjusted(-i, -i + 2, i, i + 2), radius + i, radius + i);
    }
    Card(painter, card, radius, fill, look.dark ? Mix(look.line, look.edge, 0.3) : look.line);
    painter.restore();
}

QPainterPath RoundedOn(const QRectF& cell, double radius, bool left, bool right) {
    // Two parts lie on each other here. On half a pixel, the edge would be darker there
    const QRectF area = cell.toRect();
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    path.addRoundedRect(area, radius, radius);
    if (!left) {
        path.addRect(area.adjusted(0, 0, -area.width() / 2, 0));
    }
    if (!right) {
        path.addRect(area.adjusted(area.width() / 2, 0, 0, 0));
    }
    return path; // simplified() leaves holes in it here and there
}

} // Anonymous namespace

QColor Style::Own(const QStyleOption* option, QPalette::ColorRole role,
                  const QColor& normal) const {
    const QColor& color = option->palette.color(role);
    return color == palette.color(option->palette.currentColorGroup(), role) ? normal : color;
}

double Style::Hover(const QStyleOption* option, const QWidget* widget) const {
    const bool over = Is(*option, State_MouseOver) && Is(*option, State_Enabled);
    return motion->Value(widget, Motion::Part::Hover, over ? 1 : 0);
}

double Style::Press(const QStyleOption* option, const QWidget* widget, bool pressed) const {
    return motion->Value(widget, Motion::Part::Press,
                         pressed && Is(*option, State_Enabled) ? 1 : 0);
}

// Buttons

void Style::PaintButton(QPainter& painter, const QStyleOptionButton& option,
                        const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    const double hover = Hover(&option, widget);
    const double press = Press(&option, widget, Is(option, State_Sunken));
    const bool on = Is(option, State_On);

    if (IsInStatusBar(widget) || option.features & QStyleOptionButton::Flat) {
        const QRectF body = IsInStatusBar(widget) ? QRectF(option.rect) : BodyOf(option.rect, unit);
        const double radius = RoundOf(body, unit);
        if (on && !IsInStatusBar(widget)) {
            Card(painter, body, radius, Faded(look.accent, 0.22));
        }
        if (hover > 0 || press > 0) {
            Card(painter, body, radius, Faded(look.text, 0.08 * hover + 0.08 * press));
        }
        if (HasRing(option)) {
            Ring(painter, body, radius, look, unit);
        }
        return;
    }

    const QRectF body = BodyOf(option.rect, unit).adjusted(0.5, 0.5, -0.5, -0.5);
    const double radius = RoundOf(body, unit);
    Gradient gradient = look.back;
    QColor border = look.back_border;
    if (const QColor own = Own(&option, QPalette::Button, {}); own.isValid()) {
        gradient = {Mix(own, Qt::white, 0.08), Mix(own, Qt::black, 0.08)};
        border = Mix(own, look.text, 0.15);
    } else if (on) {
        gradient = {Mix(look.accent, Qt::white, 0.1), look.accent};
        border = Mix(look.accent, look.text, 0.15);
    } else if (IsMainButton(widget, option.features & QStyleOptionButton::DefaultButton)) {
        gradient = look.button;
        border = look.button_border;
    }
    border = Mix(border, look.accent, 0.45 * hover);
    painter.save();
    if (!enabled) {
        painter.setOpacity(painter.opacity() * DISABLED);
    }
    Draw::Button(painter, body, radius, gradient, border, 1.1 * unit, hover, press);
    painter.restore();
    // The on-screen keyboard has no focus for its keys. It fills the ground of the chosen one
    if (HasRing(option) || (widget && widget->autoFillBackground())) {
        Ring(painter, body, radius, look, unit);
    }
}

void Style::PaintButtonLabel(QPainter& painter, const QStyleOptionButton& option,
                             const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    const bool flat = option.features & QStyleOptionButton::Flat || IsInStatusBar(widget);
    const bool main =
        !flat && IsMainButton(widget, option.features & QStyleOptionButton::DefaultButton);
    const bool own_ground = Own(&option, QPalette::Button, {}).isValid();
    QColor color = flat                                  ? look.text
                   : Is(option, State_On) && !own_ground ? look.on_accent
                   : main && !own_ground                 ? look.button_text
                                                         : look.back_text;
    color = Own(&option, QPalette::ButtonText, color);
    if (flat) {
        color = Tone::Readable(color, {look.card, look.raised}, 4.0);
    }
    if (!enabled) {
        color = Faded(color, main ? 0.75 : 0.55);
    }

    QRectF area = BodyOf(option.rect, unit);
    if (!flat) {
        area.translate(0, Press(&option, widget, Is(option, State_Sunken)) * unit);
    }
    if (option.features & QStyleOptionButton::HasMenu) {
        const double room = 22 * unit;
        const bool mirrored = option.direction == Qt::RightToLeft;
        const double x = mirrored ? area.left() + room * 0.6 : area.right() - room * 0.6;
        PaintChevron(painter, Qt::DownArrow, QPointF(x, area.center().y()), 8 * unit, color,
                     1.8 * unit);
        area.adjust(mirrored ? room * 0.7 : 0, 0, mirrored ? 0 : -room * 0.7, 0);
    }
    const QFont font = IsInStatusBar(widget) ? painter.font() : Bold(painter.font());
    const double side = 6 * unit;
    double icon = 0, space = 0;
    if (!option.icon.isNull()) {
        icon = option.iconSize.width();
        space = option.text.isEmpty() ? 0 : 7 * unit;
    }
    const double room = area.width() - 2 * side - icon - space;
    const QString text = Shortened(option.text, font, room);
    const double wide =
        text.isEmpty() ? 0 : QFontMetricsF(font).size(Qt::TextShowMnemonic, text).width();
    double x = area.center().x() - (icon + space + wide) / 2;
    if (icon > 0) {
        const QRectF place(option.direction == Qt::RightToLeft ? x + wide + space : x,
                           area.center().y() - option.iconSize.height() / 2.0, icon,
                           option.iconSize.height());
        const IconInk ink(color);
        option.icon.paint(&painter, place.toRect(), Qt::AlignCenter,
                          enabled ? QIcon::Normal : QIcon::Disabled,
                          Is(option, State_On) ? QIcon::On : QIcon::Off);
        if (option.direction != Qt::RightToLeft) {
            x += icon + space;
        }
    }
    if (!text.isEmpty()) {
        Write(painter, *proxy(), &option, widget, QRectF(x, area.top(), wide, area.height()),
              Qt::AlignCenter, text, font, color);
    }
}

void Style::PaintToolButton(QPainter& painter, const QStyleOptionToolButton& option,
                            const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    const bool in_tabs = widget && qobject_cast<const QTabBar*>(widget->parentWidget());
    const bool flat = Is(option, State_AutoRaise) || in_tabs;
    const bool on = Is(option, State_On);
    const bool down =
        Is(option, State_Sunken) && option.activeSubControls & (SC_ToolButton | SC_ToolButtonMenu);
    const double hover = Hover(&option, widget);
    const double press = Press(&option, widget, down);
    const bool split = option.features & QStyleOptionToolButton::MenuButtonPopup;
    const bool mirrored = option.direction == Qt::RightToLeft;

    QRectF body = flat ? QRectF(option.rect).adjusted(1, 1, -1, -1)
                       : BodyOf(option.rect, unit).adjusted(0.5, 0.5, -0.5, -0.5);
    QColor color = look.back_text;
    if (flat) {
        const double radius = std::min(body.height() * 0.32, 9 * unit);
        color = on ? Tone::Readable(look.accent, {look.card, look.raised}, 4.5) : look.text;
        if (in_tabs) {
            Card(painter, body, body.height() / 2, look.card);
        }
        const double shade = 0.09 * hover + 0.08 * press;
        if (on) {
            Card(painter, body, radius, Faded(look.accent, 0.2));
        }
        if (shade > 0) {
            Card(painter, body, in_tabs ? body.height() / 2 : radius, Faded(look.text, shade));
        }
        if (HasRing(option)) {
            Ring(painter, body.adjusted(2, 2, -2, -2), radius, look, unit);
        }
    } else {
        const double radius = RoundOf(body, unit);
        painter.save();
        if (!enabled) {
            painter.setOpacity(painter.opacity() * DISABLED);
        }
        Gradient gradient = look.back;
        if (on) {
            gradient = {Mix(look.accent, Qt::white, 0.1), look.accent};
            color = look.on_accent;
        }
        Draw::Button(painter, body, radius, gradient,
                     Mix(look.back_border, look.accent, 0.45 * hover), 1.1 * unit, hover, press);
        painter.restore();
        if (HasRing(option)) {
            Ring(painter, body, radius, look, unit);
        }
    }
    if (!IsInCalendar(widget)) { // There Qt gives them a color for its own ground
        color = Own(&option, QPalette::ButtonText, color);
    }
    QRectF label(proxy()->subControlRect(CC_ToolButton, &option, SC_ToolButton, widget));
    if (!flat) {
        const double inset = (RING + 2) * unit;
        label.adjust(split && mirrored ? 0 : inset, inset, split && !mirrored ? 0 : -inset, -inset);
        label.translate(0, press * unit);
    }
    const bool menu_arrow = HasMenuArrow(&option);
    if (menu_arrow) {
        const double room = 14 * unit;
        const double x = mirrored ? label.left() + room / 2 : label.right() - room / 2;
        PaintChevron(painter, Qt::DownArrow, QPointF(x, label.center().y() + unit), 7 * unit, color,
                     1.7 * unit);
        label.adjust(mirrored ? room : 0, 0, mirrored ? 0 : -room, 0);
    }
    PaintToolLabel(painter, option, widget, label, enabled ? color : Faded(color, 0.5));
    if (split) {
        const QRectF menu(
            proxy()->subControlRect(CC_ToolButton, &option, SC_ToolButtonMenu, widget));
        painter.fillRect(QRectF(menu.left(), body.top() + 5 * unit, 1, body.height() - 10 * unit),
                         look.line);
        PaintChevron(painter, Qt::DownArrow,
                     menu.center() - QPointF((mirrored ? -1.5 : 1.5) * unit, 0), 8 * unit, color,
                     1.8 * unit);
    } else if (option.features & QStyleOptionToolButton::HasMenu && !menu_arrow) {
        PaintChevron(painter, Qt::DownArrow,
                     QPointF(body.right() - 7 * unit, body.bottom() - 7 * unit), 5 * unit, color,
                     1.5 * unit);
    }
}

void Style::PaintToolLabel(QPainter& painter, const QStyleOptionToolButton& option,
                           const QWidget* widget, const QRectF& area, const QColor& color) const {
    const double unit = Unit(&option, widget);
    const bool has_icon = !option.icon.isNull() || option.arrowType != Qt::NoArrow;
    const bool has_text =
        !option.text.isEmpty() && (option.toolButtonStyle != Qt::ToolButtonIconOnly || !has_icon);
    const bool with_icon =
        has_icon && (option.toolButtonStyle != Qt::ToolButtonTextOnly || option.text.isEmpty());
    const bool below =
        with_icon && has_text && option.toolButtonStyle == Qt::ToolButtonTextUnderIcon;
    const bool mirrored = option.direction == Qt::RightToLeft;
    const QFont font = Bold(option.font);

    QSizeF icon;
    if (with_icon) {
        icon = QSizeF(option.iconSize).boundedTo(area.size());
    }
    const double space = with_icon && has_text ? (below ? 2 : 6) * unit : 0;
    const QString text =
        has_text ? Shortened(option.text, font,
                             area.width() - 2 * unit - (below ? 0 : icon.width() + space))
                 : QString{};
    const QSizeF size = QFontMetricsF(font).size(Qt::TextShowMnemonic, text);

    // Both together are in the middle
    QRectF picture(area.center() - QPointF(icon.width(), icon.height()) / 2, icon);
    QRectF words = area;
    if (below) {
        const double top = area.center().y() - (icon.height() + space + size.height()) / 2;
        picture.moveTop(top);
        words.setTop(top + icon.height() + space);
        words.setHeight(size.height());
    } else if (with_icon && has_text) {
        const double wide = icon.width() + space + size.width();
        const double left = area.center().x() - wide / 2;
        picture.moveLeft(mirrored ? left + wide - icon.width() : left);
        words.setLeft(mirrored ? left : left + icon.width() + space);
        words.setWidth(size.width());
    }
    if (with_icon) {
        if (option.arrowType != Qt::NoArrow) {
            PaintChevron(painter, option.arrowType, picture.center(), 9 * unit, color, 1.9 * unit);
        } else {
            const IconInk ink(color);
            option.icon.paint(&painter, picture.toRect(), Qt::AlignCenter,
                              Is(option, State_Enabled) ? QIcon::Normal : QIcon::Disabled,
                              Is(option, State_On) ? QIcon::On : QIcon::Off);
        }
    }
    if (has_text) {
        Write(painter, *proxy(), &option, widget, words, Qt::AlignCenter, text, font, color);
    }
}

// Boxes to switch things on

void Style::PaintSwitch(QPainter& painter, const QStyleOption& option,
                        const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool partly = Is(option, State_NoChange);
    const double on = motion->Value(widget, Motion::Part::On,
                                    partly                 ? 0.5
                                    : Is(option, State_On) ? 1.0
                                                           : 0.0);
    const double hover = Hover(&option, widget);
    const double press = Press(&option, widget, Is(option, State_Sunken));
    const bool mirrored = option.direction == Qt::RightToLeft;
    const QRectF area = QRectF(option.rect).adjusted(0.5, 0.5, -0.5, -0.5);
    const double round = area.height() / 2;

    painter.save();
    if (!Is(option, State_Enabled)) {
        painter.setOpacity(painter.opacity() * 0.45);
    }
    painter.setRenderHint(QPainter::Antialiasing);
    const SwitchColors colors = SwitchOn(GroundOf(widget, look), look, on, partly);
    const QColor track = Mix(colors.track, look.text, 0.06 * hover);
    Card(painter, area, round, track, Mix(track, look.text, look.dark ? 0.16 : 0.12), unit);
    // It grows a little under the finger
    const double inset = (2.6 - 0.3 * hover) * unit;
    const double high = area.height() - 2 * inset;
    const double wide = high * (1 + 0.18 * press);
    const double way = area.width() - 2 * inset - wide;
    const double x = area.left() + inset + way * (mirrored ? 1 - on : on);
    const QRectF knob(x, area.top() + inset, wide, high);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 26));
    painter.drawRoundedRect(knob.adjusted(-0.6 * unit, 0, 0.6 * unit, 1.4 * unit), high / 2,
                            high / 2);
    painter.setBrush(colors.knob);
    painter.drawRoundedRect(knob, high / 2, high / 2);
    painter.restore();
    if (HasRing(option)) {
        Ring(painter, area, round, look, unit);
    }
}

void Style::PaintSmallBox(QPainter& painter, const QStyleOption& option, const QWidget* widget,
                          bool selected) const {
    const double unit = Unit(&option, widget);
    const double side = std::min({static_cast<double>(option.rect.width()),
                                  static_cast<double>(option.rect.height()), 17 * unit});
    const bool partly = Is(option, State_NoChange);
    const bool on = Is(option, State_On) || partly;
    const QPointF middle = QRectF(option.rect).center();
    const QRectF area(middle.x() - side / 2, middle.y() - side / 2, side, side);
    painter.save();
    if (!Is(option, State_Enabled)) {
        painter.setOpacity(painter.opacity() * 0.45);
    }
    const QColor fill = on ? selected ? look.on_accent : look.accent : look.field;
    Card(painter, area, 4.5 * unit, fill, on ? fill : look.edge, 1.3 * unit);
    const QColor sign = selected ? look.accent : look.on_accent;
    if (partly) {
        Card(painter, area.adjusted(side * 0.26, side * 0.42, -side * 0.26, -side * 0.42),
             side * 0.08, sign);
    } else if (on) {
        PaintSign(painter, Sign::Check, area.adjusted(unit, unit, -unit, -unit), sign, look);
    }
    painter.restore();
}

void Style::PaintRadio(QPainter& painter, const QStyleOption& option, const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const double on = motion->Value(widget, Motion::Part::On, Is(option, State_On) ? 1 : 0);
    const double hover = Hover(&option, widget);
    const double side = std::min(option.rect.width(), option.rect.height()) - 1;
    const QPointF middle = QRectF(option.rect).center();
    const QRectF area(middle.x() - side / 2, middle.y() - side / 2, side, side);
    painter.save();
    if (!Is(option, State_Enabled)) {
        painter.setOpacity(painter.opacity() * 0.45);
    }
    const QColor edge = Mix(look.edge, look.text, 0.3 * hover);
    Card(painter, area, side / 2, Mix(look.field, look.accent, on), Mix(edge, look.accent, on),
         1.4 * unit);
    if (on > 0) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(look.on_accent);
        painter.drawEllipse(middle, side * 0.21 * on, side * 0.21 * on);
    }
    painter.restore();
    if (HasRing(option)) {
        Ring(painter, area, side / 2, look, unit);
    }
}

void Style::PaintGroupBox(QPainter& painter, const QStyleOptionGroupBox& option,
                          const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool nested = IsInGroup(widget);
    if (option.subControls & SC_GroupBoxFrame && !(option.features & QStyleOptionFrame::Flat)) {
        const QRectF frame(proxy()->subControlRect(CC_GroupBox, &option, SC_GroupBoxFrame, widget));
        if (nested) {
            Card(painter, frame, 9 * unit, Faded(look.text, 0.025), Faded(look.line, 0.75));
        } else {
            Card(painter, frame, CARD * unit, look.raised, look.line);
        }
    }
    if (option.subControls & SC_GroupBoxFrame && widget) {
        for (const QRectF& mark : MarksIn(widget)) {
            Draw::Panel(painter, mark, 8 * unit, look.marked);
        }
    }
    const bool enabled = Is(option, State_Enabled);
    if (option.subControls & SC_GroupBoxLabel && !option.text.isEmpty()) {
        const QFont font = Bold(FontOf(widget));
        QColor color = nested ? Mix(look.text, look.muted, 0.6) : look.text;
        if (option.textColor.isValid() && option.textColor != palette.color(QPalette::WindowText)) {
            color = Tone::Readable(option.textColor, {look.raised}, 4.5);
        }
        Write(painter, *proxy(), &option, widget,
              QRectF(proxy()->subControlRect(CC_GroupBox, &option, SC_GroupBoxLabel, widget)),
              visualAlignment(option.direction, Qt::AlignLeft) | Qt::AlignVCenter, option.text,
              font, enabled ? color : look.disabled);
    }
    if (option.subControls & SC_GroupBoxCheckBox) {
        QStyleOptionButton box;
        box.QStyleOption::operator=(option);
        box.rect = proxy()->subControlRect(CC_GroupBox, &option, SC_GroupBoxCheckBox, widget);
        box.state.setFlag(State_MouseOver, option.activeSubControls & SC_GroupBoxCheckBox &&
                                               Is(option, State_MouseOver));
        proxy()->drawPrimitive(PE_IndicatorCheckBox, &box, &painter, widget);
    }
}

// Fields

void Style::PaintField(QPainter& painter, const QStyleOption& option, const QWidget* widget,
                       bool editable) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    const QRectF body = BodyOf(option.rect, unit);
    const double radius = RoundOf(body, unit);
    const double hover = Hover(&option, widget);
    const bool focus = enabled && (editable ? Is(option, State_HasFocus) : HasRing(option));
    QColor fill =
        Own(&option, QPalette::Base, enabled ? look.field : Mix(look.field, look.raised, 0.7));
    QColor edge = Mix(look.edge, look.line, 0.35);
    edge = Mix(edge, look.text, 0.22 * hover);
    if (!enabled) {
        edge = look.line;
    } else if (Is(option, State_ReadOnly)) {
        // Flat, because nothing can be written into it. Translucent, for a group and for the
        // window.
        fill = Faded(look.text, look.dark ? 0.09 : 0.06);
        edge = QColor{}; // Not {}, which is a white one
    }
    Card(painter, body, radius, fill, focus ? look.focus : edge);
    if (focus) {
        Ring(painter, body.adjusted(unit, unit, -unit, -unit), radius - unit, look, unit);
    }
}

void Style::PaintComboBox(QPainter& painter, const QStyleOptionComboBox& option,
                          const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    QStyleOptionComboBox field = option;
    field.state.setFlag(State_ReadOnly, false);
    if (Is(option, State_On)) {
        // Its list is open
        field.state |= State_HasFocus | State_KeyboardFocusChange;
    }
    if (option.frame) {
        PaintField(painter, field, widget, option.editable);
    }
    const QRectF arrow(proxy()->subControlRect(CC_ComboBox, &option, SC_ComboBoxArrow, widget));
    const QColor color = Mix(look.muted, look.text, 0.5 + 0.5 * Hover(&option, widget));
    PaintChevron(painter, Qt::DownArrow, arrow.center() + QPointF(-unit, 0.5 * unit), 9 * unit,
                 enabled ? color : look.disabled, 1.9 * unit);
}

void Style::PaintSpinBox(QPainter& painter, const QStyleOptionSpinBox& option,
                         const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    if (option.frame) {
        PaintField(painter, option, widget, true);
    }
    if (option.buttonSymbols == QAbstractSpinBox::NoButtons) {
        return;
    }
    for (const SubControl part : {SC_SpinBoxUp, SC_SpinBoxDown}) {
        const bool up = part == SC_SpinBoxUp;
        const QRectF area(proxy()->subControlRect(CC_SpinBox, &option, part, widget));
        const bool can = enabled && option.stepEnabled & (up ? QAbstractSpinBox::StepUpEnabled
                                                             : QAbstractSpinBox::StepDownEnabled);
        const bool here = can && option.activeSubControls & part;
        if (here) {
            const bool down = Is(option, State_Sunken);
            Card(painter,
                 area.adjusted(2 * unit, (up ? 2 : 0.5) * unit, -3 * unit, (up ? -0.5 : -2) * unit),
                 4 * unit, Faded(look.text, down ? 0.18 : 0.09));
        }
        const QColor color = can ? Mix(look.muted, look.text, here ? 1 : 0.4) : look.disabled;
        PaintChevron(painter, up ? Qt::UpArrow : Qt::DownArrow,
                     area.center() + QPointF(-0.5 * unit, (up ? 1 : -1) * unit), 7 * unit, color,
                     1.7 * unit);
    }
}

void Style::PaintFrame(QPainter& painter, const QStyleOption& option, const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    if (IsComboList(widget)) {
        PopupCard(painter, option.rect, ShadowOf(widget), CornerOf(widget),
                  look.dark ? look.raised : look.field, look);
        return;
    }
    if (qobject_cast<const QScrollArea*>(widget)) {
        return;
    }
    if (IsSidebar(widget)) {
        const double inset = 0.5;
        Card(painter, QRectF(option.rect).adjusted(inset, inset, -inset, -inset), CARD * unit,
             look.raised, HasRing(option) ? look.focus : look.line, HasRing(option) ? 2 * unit : 1);
        return;
    }
    if (qobject_cast<const QAbstractScrollArea*>(widget)) {
        const bool text = qobject_cast<const QTextEdit*>(widget) != nullptr ||
                          qobject_cast<const QPlainTextEdit*>(widget) != nullptr;
        const bool focus =
            Is(option, State_Enabled) && (text ? Is(option, State_HasFocus) : HasRing(option));
        const QRectF body =
            QRectF(option.rect).adjusted(RING * unit, RING * unit, -RING * unit, -RING * unit);
        const double radius = ROUND * unit;
        // The same color as Qt gives the part that scrolls
        const QColor fill = option.palette.color(QPalette::Base);
        Card(painter, body, radius, fill, focus ? look.focus : Mix(look.edge, look.line, 0.6));
        if (focus) {
            Ring(painter, body.adjusted(unit, unit, -unit, -unit), radius - unit, look, unit);
        }
        return;
    }
    const auto* const frame = qstyleoption_cast<const QStyleOptionFrame*>(&option);
    if (frame && frame->lineWidth <= 0 && frame->midLineWidth <= 0) {
        return;
    }
    const bool plain = widget && widget->metaObject() == &QFrame::staticMetaObject;
    Card(painter, QRectF(option.rect), CARD * unit, plain ? look.raised : QColor(Qt::transparent),
         look.line);
}

// Lists

void Style::PaintRow(QPainter& painter, const QStyleOption& option, const QWidget* widget) const {
    const auto* const item = qstyleoption_cast<const QStyleOptionViewItem*>(&option);
    const double unit = Unit(&option, widget);
    const bool selected = Is(option, State_Selected);
    const bool over = Is(option, State_MouseOver) && Is(option, State_Enabled);
    const bool colored =
        item && item->backgroundBrush.style() != Qt::NoBrush && !IsCalendar(widget);
    if (!selected && !over && !colored) {
        return;
    }
    bool left = true, right = true;
    if (item && qobject_cast<const QTableView*>(widget) && item->index.isValid()) {
        const auto* const table = static_cast<const QTableView*>(widget);
        const QHeaderView* const header = table->horizontalHeader();
        const bool rows = table->selectionBehavior() == QAbstractItemView::SelectRows;
        const int place = header->visualIndex(item->index.column());
        left = !rows || place == 0;
        right = !rows || place == header->count() - 1;
    } else if (item) {
        const auto position = item->viewItemPosition;
        left = position != QStyleOptionViewItem::Middle && position != QStyleOptionViewItem::End;
        right =
            position != QStyleOptionViewItem::Middle && position != QStyleOptionViewItem::Beginning;
        if (option.direction == Qt::RightToLeft) {
            std::swap(left, right);
        }
    }
    const bool sidebar = IsSidebar(widget);
    const double gap = sidebar ? 2 * unit : 0.5;
    const QRectF area = QRectF(option.rect).adjusted(0, gap, 0, -gap);
    const double radius = std::min((sidebar ? ROUND : 6) * unit, area.height() / 2);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const QPainterPath path = RoundedOn(area, radius, left, right);
    if (colored) {
        painter.fillPath(path, item->backgroundBrush);
    }
    if (selected) {
        painter.fillPath(path, option.palette.color(QPalette::Highlight));
    } else if (over) {
        painter.fillPath(path, Faded(look.text, 0.07));
    }
    painter.restore();
}

// Menus

void Style::PaintMenuItem(QPainter& painter, const QStyleOptionMenuItem& option,
                          const QWidget* widget) const {
    const double unit = QFontMetrics(option.font).height() / 18.0;
    const QRectF row(option.rect);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const bool mirrored = option.direction == Qt::RightToLeft;
    const auto mirror = [&](const QRectF& area) {
        return mirrored ? QRectF(row.left() + row.right() - area.right(), area.top(), area.width(),
                                 area.height())
                        : area;
    };
    const auto side = [&](Qt::AlignmentFlag flag) {
        return visualAlignment(option.direction, flag) | Qt::AlignVCenter;
    };

    if (option.menuItemType == QStyleOptionMenuItem::Separator) {
        if (option.text.isEmpty()) {
            painter.fillRect(QRectF(row.left() + 8 * unit, std::floor(row.center().y()),
                                    row.width() - 16 * unit, 1),
                             look.line);
        } else {
            Write(painter, *proxy(), &option, widget,
                  mirror(row.adjusted(10 * unit, 4 * unit, -10 * unit, 0)), side(Qt::AlignLeft),
                  option.text, Bold(option.font), look.muted);
        }
        painter.restore();
        return;
    }

    const bool enabled = Is(option, State_Enabled);
    const bool chosen = enabled && Is(option, State_Selected);
    const bool checked = option.checkType != QStyleOptionMenuItem::NotCheckable && option.checked;
    if (chosen) {
        Draw::Panel(painter, row.adjusted(0, 0.5 * unit, 0, -0.5 * unit), 7 * unit, look.accent);
    }
    const QColor color = !enabled ? look.disabled : chosen ? look.on_accent : look.text;
    const bool column = option.menuHasCheckableItems || option.maxIconWidth > 0;
    const double text_at = (column ? 32 : 12) * unit;

    const QRectF mark =
        mirror(QRectF(row.left() + 8 * unit, row.center().y() - 8 * unit, 16 * unit, 16 * unit));
    if (!option.icon.isNull()) {
        if (checked) {
            Card(painter, mark.adjusted(-3 * unit, -3 * unit, 3 * unit, 3 * unit), 5 * unit,
                 Faded(chosen ? look.on_accent : look.accent, 0.25));
        }
        option.icon.paint(&painter, mark.toRect(), Qt::AlignCenter,
                          !enabled ? QIcon::Disabled
                          : chosen ? QIcon::Selected
                                   : QIcon::Normal,
                          checked ? QIcon::On : QIcon::Off);
    } else if (checked) {
        const QColor sign = !enabled ? look.disabled : chosen ? look.on_accent : look.accent;
        if (option.checkType == QStyleOptionMenuItem::Exclusive) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(sign);
            painter.drawEllipse(mark.center(), 4 * unit, 4 * unit);
        } else {
            const double inset = 0.8 * unit;
            PaintSign(painter, Sign::Check, mark.adjusted(inset, inset, -inset, -inset), sign,
                      look);
        }
    }

    const auto tab = option.text.indexOf(QLatin1Char('\t'));
    const QString name = tab < 0 ? option.text : option.text.left(tab);
    QFont font = option.font;
    if (option.menuItemType == QStyleOptionMenuItem::DefaultItem) {
        font = Bold(font);
    }
    const double shortcut = tab < 0 ? 0 : option.reservedShortcutWidth;
    Write(painter, *proxy(), &option, widget,
          mirror(row.adjusted(text_at, 0, -12 * unit - shortcut, 0)), side(Qt::AlignLeft), name,
          font, color);
    if (tab >= 0) {
        Write(painter, *proxy(), &option, widget,
              mirror(QRectF(row.right() - 12 * unit - shortcut, row.top(), shortcut, row.height())),
              side(Qt::AlignLeft), option.text.mid(tab + 1), option.font,
              chosen    ? Faded(look.on_accent, 0.85)
              : enabled ? look.muted
                        : look.disabled);
    }
    if (option.menuItemType == QStyleOptionMenuItem::SubMenu) {
        const QRectF arrow =
            mirror(QRectF(row.right() - 20 * unit, row.top(), 14 * unit, row.height()));
        PaintChevron(painter, mirrored ? Qt::LeftArrow : Qt::RightArrow, arrow.center(), 8 * unit,
                     color, 1.8 * unit);
    }
    painter.restore();
}

// Tabs

void Style::PaintTab(QPainter& painter, const QStyleOptionTab& option,
                     const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    const bool chosen = Is(option, State_Selected);
    const bool over = enabled && Is(option, State_MouseOver);
    const double room = RING * unit;
    const QRectF body = QRectF(option.rect).adjusted(room, room, -room, -room);
    const double radius = std::min(body.width(), body.height()) / 2;
    if (chosen) {
        Card(painter, body, radius, enabled ? look.accent : Mix(look.card, look.accent, 0.4));
    } else {
        Card(painter, body, radius, Faded(look.text, over ? 0.13 : 0.06));
    }
    if (HasRing(option) && chosen) {
        Ring(painter, body, radius, look, unit);
    }
}

void Style::PaintTabLabel(QPainter& painter, const QStyleOptionTab& option,
                          const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    const bool chosen = Is(option, State_Selected);
    const bool mirrored = option.direction == Qt::RightToLeft;
    const QFont font = Bold(painter.font());
    const QColor color = chosen ? look.on_accent : look.text;

    painter.save();
    QRectF area(option.rect);
    double first = std::max(0, option.leftButtonSize.width());
    double second = std::max(0, option.rightButtonSize.width());
    const bool west =
        option.shape == QTabBar::RoundedWest || option.shape == QTabBar::TriangularWest;
    const bool east =
        option.shape == QTabBar::RoundedEast || option.shape == QTabBar::TriangularEast;
    if (west || east) {
        // Along the tab: upwards at the left side, downwards at the right one
        painter.translate(area.center());
        painter.rotate(west ? -90 : 90);
        area = QRectF(-area.height() / 2, -area.width() / 2, area.height(), area.width());
    } else if (mirrored) {
        std::swap(first, second);
    }
    // A little away from the buttons
    const double gap = 8 * unit;
    area.adjust(first > 0 ? first + gap : 0, 0, second > 0 ? -second - gap : 0, 0);
    const double icon = option.icon.isNull() ? 0 : option.iconSize.width();
    const double space = icon > 0 && !option.text.isEmpty() ? 6 * unit : 0;
    const double text = QFontMetricsF(font).size(Qt::TextShowMnemonic, option.text).width();
    const double wide = icon + space + text;
    const double left = area.center().x() - wide / 2;
    if (icon > 0) {
        const IconInk ink(color);
        option.icon.paint(&painter,
                          QRectF(mirrored ? left + wide - icon : left,
                                 area.center().y() - option.iconSize.height() / 2.0, icon,
                                 option.iconSize.height())
                              .toRect(),
                          Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled,
                          chosen ? QIcon::On : QIcon::Off);
    }
    Write(painter, *proxy(), &option, widget,
          QRectF(mirrored ? left : left + icon + space, area.top(), text, area.height()),
          Qt::AlignCenter, option.text, font, enabled ? color : Faded(color, 0.55));
    painter.restore();
}

// Sliders

void Style::PaintSlider(QPainter& painter, const QStyleOptionSlider& option,
                        const QWidget* widget) const {
    const double unit = Unit(&option, widget);
    const bool enabled = Is(option, State_Enabled);
    const bool across = option.orientation == Qt::Horizontal;
    const QRectF groove(proxy()->subControlRect(CC_Slider, &option, SC_SliderGroove, widget));
    const QRectF handle(proxy()->subControlRect(CC_Slider, &option, SC_SliderHandle, widget));
    const bool grabbed = Is(option, State_Sunken) && option.activeSubControls & SC_SliderHandle;
    const double lift = std::max(Hover(&option, widget), Press(&option, widget, grabbed));
    const double thick = across ? groove.height() : groove.width();

    const QColor ground = GroundOf(widget, look);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (option.subControls & SC_SliderTickmarks && option.tickPosition != QSlider::NoTicks) {
        const int length = Pixels((across ? groove.width() : groove.height()) - thick);
        int step = option.tickInterval > 0 ? option.tickInterval : option.pageStep;
        // Not closer than they can be told apart
        const double range = std::max(1, option.maximum - option.minimum);
        while (step > 0 && step < range && step * (length / range) < 6 * unit) {
            step *= 2;
        }
        painter.setPen(
            QPen(TickOn(ground, look), std::max(1.0, unit), Qt::SolidLine, Qt::RoundCap));
        for (int value = option.minimum; length > 0 && step > 0 && value <= option.maximum;
             value += step) {
            const double at = thick / 2 + sliderPositionFromValue(option.minimum, option.maximum,
                                                                  value, length, option.upsideDown);
            for (const bool after : {false, true}) {
                if (!(option.tickPosition & (after ? QSlider::TicksBelow : QSlider::TicksAbove))) {
                    continue;
                }
                const double from = after ? (across ? groove.bottom() : groove.right()) - 2 * unit
                                          : (across ? groove.top() : groove.left()) - 2 * unit;
                const double to = from + 4 * unit;
                across ? painter.drawLine(QPointF(groove.left() + at, from),
                                          QPointF(groove.left() + at, to))
                       : painter.drawLine(QPointF(from, groove.top() + at),
                                          QPointF(to, groove.top() + at));
            }
            if (value > option.maximum - step) {
                break; // Also keeps the number from running over
            }
        }
    }

    // Mixed and not translucent, or the groove would shine through the knob
    const auto tone = [&](const QColor& color) {
        return enabled ? color : Mix(ground, color, 0.45);
    };
    const double half = 3 * unit;
    const QPointF middle = groove.center(), knob = handle.center();
    const QRectF line = across ? QRectF(groove.left() + thick / 2 - half, middle.y() - half,
                                        groove.width() - thick + 2 * half, 2 * half)
                               : QRectF(middle.x() - half, groove.top() + thick / 2 - half,
                                        2 * half, groove.height() - thick + 2 * half);
    Card(painter, line, half, tone(GrooveOn(ground, look)));
    const bool from_end = option.upsideDown;
    QRectF filled = line;
    if (across) {
        from_end ? filled.setLeft(knob.x()) : filled.setRight(knob.x());
    } else {
        from_end ? filled.setTop(knob.y()) : filled.setBottom(knob.y());
    }
    Card(painter, filled, half, tone(look.accent));
    const double radius = (8 + 0.9 * lift) * unit;
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, enabled ? 30 : 14));
    painter.drawEllipse(knob + QPointF(0, 1.2 * unit), radius + 1.4 * unit, radius + 1.4 * unit);
    painter.setPen(QPen(tone(Mix(ground, Qt::white, look.dark ? 0.92 : 1)), 2.2 * unit));
    painter.setBrush(tone(look.accent));
    painter.drawEllipse(knob, radius, radius);
    painter.restore();
    if (HasRing(option)) {
        Ring(painter, QRectF(knob.x() - radius, knob.y() - radius, 2 * radius, 2 * radius), radius,
             look, unit);
    }
}

void Style::PaintScrollBar(QPainter& painter, const QStyleOptionSlider& option,
                           const QWidget* widget) const {
    if (option.maximum <= option.minimum) {
        return;
    }
    const double unit = Unit(&option, widget);
    const bool across = option.orientation == Qt::Horizontal;
    const bool grabbed = Is(option, State_Sunken) && option.activeSubControls & SC_ScrollBarSlider;
    const double hover = Hover(&option, widget);
    const double press = Press(&option, widget, grabbed);
    const double grown = std::max(hover, press);
    const double thick = (5 + 3 * grown) * unit;
    const auto thin = [&](const QRectF& area) {
        return across ? QRectF(area.left(), area.center().y() - thick / 2, area.width(), thick)
                      : QRectF(area.center().x() - thick / 2, area.top(), thick, area.height());
    };
    if (grown > 0) {
        Card(painter,
             thin(QRectF(
                 proxy()->subControlRect(CC_ScrollBar, &option, SC_ScrollBarGroove, widget))),
             thick / 2, Faded(look.text, 0.07 * grown));
    }
    Card(painter,
         thin(QRectF(proxy()->subControlRect(CC_ScrollBar, &option, SC_ScrollBarSlider, widget))),
         thick / 2, Faded(look.text, 0.3 + 0.16 * hover + 0.14 * press));
}

bool Style::IsOurs(const QColor& color) const {
    for (const auto group : {QPalette::Active, QPalette::Disabled}) {
        for (const auto role : {QPalette::WindowText, QPalette::ButtonText, QPalette::Text,
                                QPalette::HighlightedText, QPalette::Highlight, QPalette::Window}) {
            if (palette.color(group, role) == color) {
                return true;
            }
        }
    }
    return false;
}

void Style::drawItemText(QPainter* painter, const QRect& area, int flags, const QPalette& given,
                         bool enabled, const QString& text, QPalette::ColorRole role) const {
    // Some texts bring a color along that was made for one background only
    if (role == QPalette::WindowText || role == QPalette::ButtonText) {
        if (const QColor color = given.color(role); !IsOurs(color) && color.alpha() == 255) {
            QPalette readable = given;
            readable.setColor(role, Tone::Readable(color, {look.card, look.raised}, 3.6));
            QProxyStyle::drawItemText(painter, area, flags, readable, enabled, text, role);
            return;
        }
    }
    QProxyStyle::drawItemText(painter, area, flags, given, enabled, text, role);
}

void Style::drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                          const QWidget* widget) const {
    const double unit = Unit(option, widget);
    const auto arrow = [&](Qt::ArrowType direction) {
        const QColor color = Is(*option, State_Enabled)
                                 ? option->palette.color(QPalette::ButtonText)
                                 : look.disabled;
        const double size =
            std::min({9 * unit, option->rect.width() * 0.8, option->rect.height() * 0.8});
        PaintChevron(*painter, direction, QRectF(option->rect).center(), size, color, 1.9 * unit);
    };
    switch (element) {
    case PE_PanelButtonCommand:
        if (const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option)) {
            PaintButton(*painter, *button, widget);
            return;
        }
        break;
    case PE_PanelButtonBevel:
    case PE_PanelButtonTool: {
        const QRectF body = QRectF(option->rect).adjusted(1, 1, -1, -1);
        const bool down = Is(*option, State_Sunken) || Is(*option, State_On);
        if (Is(*option, State_MouseOver) || down) {
            Card(*painter, body, std::min(body.height() * 0.32, 9 * unit),
                 Faded(look.text, down ? 0.16 : 0.08));
        }
        return;
    }
    case PE_FrameDefaultButton:
    case PE_FrameButtonBevel:
    case PE_FrameButtonTool:
    case PE_FrameStatusBarItem:
    case PE_FrameTabBarBase:
    case PE_FrameTabWidget:
    case PE_FrameMenu:
    case PE_FrameDockWidget:
    case PE_FrameWindow:
    case PE_PanelScrollAreaCorner:
    case PE_PanelItemViewRow:
    case PE_IndicatorDockWidgetResizeHandle:
        return;

    case PE_IndicatorCheckBox:
        if (IsInList(widget)) {
            // Switches would be too much there
            PaintSmallBox(*painter, *option, widget, IsOnSelection(widget));
            if (HasRing(*option)) {
                Ring(*painter, QRectF(option->rect), 4.5 * unit, look, unit);
            }
            return;
        }
        PaintSwitch(*painter, *option, widget);
        return;
    case PE_IndicatorRadioButton:
        PaintRadio(*painter, *option, widget);
        return;
    case PE_IndicatorItemViewItemCheck:
        PaintSmallBox(*painter, *option, widget, Is(*option, State_Selected));
        return;

    case PE_PanelLineEdit: {
        const auto* const frame = qstyleoption_cast<const QStyleOptionFrame*>(option);
        if (frame && frame->lineWidth > 0) {
            PaintField(*painter, *option, widget, !Is(*option, State_ReadOnly));
        }
        return;
    }
    case PE_FrameLineEdit:
        return; // With the panel
    case PE_Frame:
        PaintFrame(*painter, *option, widget);
        return;
    case PE_FrameGroupBox:
        Card(*painter, QRectF(option->rect), CARD * unit, look.raised, look.line);
        return;

    case PE_FrameFocusRect: {
        if (qobject_cast<const QAbstractItemView*>(widget)) {
            // The row for the keyboard, if it is another one than the chosen one
            if (HasRing(*option) && !Is(*option, State_Selected)) {
                const QRectF area = QRectF(option->rect).adjusted(unit, unit, -unit, -unit);
                Card(*painter, area, 6 * unit, Qt::transparent, look.focus, 1.6 * unit);
            }
        } else if (HasRing(*option)) {
            const double inset = 1.5 * unit;
            Card(*painter, QRectF(option->rect).adjusted(inset, inset, -inset, -inset), 6 * unit,
                 Qt::transparent, look.focus, 2 * unit);
        }
        return;
    }
    case PE_PanelItemViewItem:
        PaintRow(*painter, *option, widget);
        return;
    case PE_IndicatorBranch:
        if (Is(*option, State_Children)) {
            const bool open = Is(*option, State_Open);
            const bool mirrored = option->direction == Qt::RightToLeft;
            PaintChevron(*painter,
                         open       ? Qt::DownArrow
                         : mirrored ? Qt::LeftArrow
                                    : Qt::RightArrow,
                         QRectF(option->rect).center(), 8 * unit,
                         Is(*option, State_MouseOver) ? look.text : look.muted, 1.8 * unit);
        }
        return;
    case PE_IndicatorItemViewItemDrop:
        if (option->rect.height() <= 1) {
            painter->fillRect(QRectF(option->rect).adjusted(0, -unit, 0, unit), look.accent);
        } else {
            Card(*painter, QRectF(option->rect), 6 * unit, Qt::transparent, look.accent, 2 * unit);
        }
        return;
    case PE_IndicatorHeaderArrow:
        if (const auto* header = qstyleoption_cast<const QStyleOptionHeader*>(option)) {
            if (header->sortIndicator != QStyleOptionHeader::None) {
                PaintChevron(*painter,
                             header->sortIndicator == QStyleOptionHeader::SortUp ? Qt::UpArrow
                                                                                 : Qt::DownArrow,
                             QRectF(option->rect).center(), 7.5 * unit, look.muted, 1.7 * unit);
            }
        }
        return;

    case PE_IndicatorArrowUp:
        arrow(Qt::UpArrow);
        return;
    case PE_IndicatorArrowDown:
    case PE_IndicatorButtonDropDown:
        arrow(Qt::DownArrow);
        return;
    case PE_IndicatorArrowLeft:
        arrow(Qt::LeftArrow);
        return;
    case PE_IndicatorArrowRight:
        arrow(Qt::RightArrow);
        return;
    case PE_IndicatorMenuCheckMark:
        PaintSign(*painter, Sign::Check, QRectF(option->rect),
                  option->palette.color(QPalette::Text), look);
        return;
    case PE_IndicatorTabClose: {
        const double side =
            std::min({13 * unit, double(option->rect.width()), double(option->rect.height())});
        const QPointF middle = QRectF(option->rect).center();
        PaintSign(*painter, Sign::Close,
                  QRectF(middle.x() - side / 2, middle.y() - side / 2, side, side),
                  Is(*option, State_Selected) ? look.on_accent : look.muted, look);
        return;
    }
    case PE_IndicatorTabTearLeft:
    case PE_IndicatorTabTearRight: {
        // Tabs that go on under the buttons fade out
        const bool at_left = element == PE_IndicatorTabTearLeft;
        const QRectF area(option->rect);
        QLinearGradient fade(area.topLeft(), area.topRight());
        fade.setColorAt(at_left ? 0 : 1, look.card);
        fade.setColorAt(at_left ? 1 : 0, Faded(look.card, 0));
        painter->fillRect(area, fade);
        return;
    }
    case PE_IndicatorToolBarSeparator: {
        const QRectF area(option->rect);
        const bool upright = area.height() > area.width();
        painter->fillRect(upright ? QRectF(std::floor(area.center().x()), area.top() + 4 * unit, 1,
                                           area.height() - 8 * unit)
                                  : QRectF(area.left() + 4 * unit, std::floor(area.center().y()),
                                           area.width() - 8 * unit, 1),
                          look.line);
        return;
    }

    case PE_PanelMenu:
        PopupCard(*painter, option->rect, ShadowOf(widget), CornerOf(widget),
                  look.dark                                      ? look.raised
                  : widget && widget->inherits("QCalendarPopup") ? look.field
                                                                 : look.card,
                  look);
        return;
    case PE_PanelTipLabel:
        PopupCard(*painter, option->rect, ShadowOf(widget), CornerOf(widget),
                  look.dark ? look.raised : look.card, look);
        return;
    case PE_PanelMenuBar:
        return; // With each entry
    case PE_PanelStatusBar:
        painter->fillRect(option->rect, look.card);
        painter->fillRect(QRect(option->rect.left(), option->rect.top(), option->rect.width(), 1),
                          look.line);
        return;
    case PE_PanelToolBar:
        painter->fillRect(option->rect, look.card);
        return;
    default:
        break;
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}

void Style::drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                        const QWidget* widget) const {
    const double unit = Unit(option, widget);
    switch (element) {
    case CE_PushButton:
        if (const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option)) {
            proxy()->drawControl(CE_PushButtonBevel, button, painter, widget);
            proxy()->drawControl(CE_PushButtonLabel, button, painter, widget);
            return;
        }
        break;
    case CE_PushButtonBevel:
        if (const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option)) {
            PaintButton(*painter, *button, widget);
            return;
        }
        break;
    case CE_PushButtonLabel:
        if (const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option)) {
            PaintButtonLabel(*painter, *button, widget);
            return;
        }
        break;

    case CE_CheckBox:
    case CE_RadioButton:
        if (const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option)) {
            const bool box = element == CE_CheckBox;
            QStyleOptionButton part = *button;
            part.rect = proxy()->subElementRect(
                box ? SE_CheckBoxIndicator : SE_RadioButtonIndicator, button, widget);
            proxy()->drawPrimitive(box ? PE_IndicatorCheckBox : PE_IndicatorRadioButton, &part,
                                   painter, widget);
            part.rect = proxy()->subElementRect(box ? SE_CheckBoxContents : SE_RadioButtonContents,
                                                button, widget);
            proxy()->drawControl(box ? CE_CheckBoxLabel : CE_RadioButtonLabel, &part, painter,
                                 widget);
            return;
        }
        break;
    case CE_CheckBoxLabel:
    case CE_RadioButtonLabel:
        if (const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option)) {
            QRectF area(button->rect);
            const bool enabled = Is(*option, State_Enabled);
            if (!button->icon.isNull()) {
                const QRect place = alignedRect(option->direction, Qt::AlignLeft | Qt::AlignVCenter,
                                                button->iconSize, button->rect);
                button->icon.paint(painter, place, Qt::AlignCenter,
                                   enabled ? QIcon::Normal : QIcon::Disabled);
                const double room = button->iconSize.width() + 6 * unit;
                option->direction == Qt::RightToLeft ? area.setRight(area.right() - room)
                                                     : area.setLeft(area.left() + room);
            }
            Write(*painter, *proxy(), option, widget, area,
                  visualAlignment(option->direction, Qt::AlignLeft) | Qt::AlignVCenter,
                  button->text, painter->font(), option->palette.color(QPalette::WindowText));
            return;
        }
        break;

    case CE_ComboBoxLabel:
        if (const auto* box = qstyleoption_cast<const QStyleOptionComboBox*>(option)) {
            if (box->editable) {
                return;
            }
            QRectF area(proxy()->subControlRect(CC_ComboBox, box, SC_ComboBoxEditField, widget));
            const bool enabled = Is(*option, State_Enabled);
            const bool mirrored = option->direction == Qt::RightToLeft;
            if (!box->currentIcon.isNull()) {
                const QSizeF size(box->iconSize);
                const QRectF place(mirrored ? area.right() - size.width() : area.left(),
                                   area.center().y() - size.height() / 2, size.width(),
                                   size.height());
                box->currentIcon.paint(painter, place.toRect(), Qt::AlignCenter,
                                       enabled ? QIcon::Normal : QIcon::Disabled);
                const double room = size.width() + 7 * unit;
                mirrored ? area.setRight(area.right() - room) : area.setLeft(area.left() + room);
            }
            painter->setPen(option->palette.color(QPalette::Text));
            painter->drawText(area,
                              static_cast<int>((mirrored ? Qt::AlignRight : Qt::AlignLeft) |
                                               Qt::AlignAbsolute | Qt::AlignVCenter) |
                                  Qt::TextSingleLine | Qt::TextDontClip,
                              QFontMetricsF(painter->font())
                                  .elidedText(box->currentText, Qt::ElideRight, area.width() + 1));
            return;
        }
        break;

    case CE_TabBarTabShape:
        if (const auto* tab = qstyleoption_cast<const QStyleOptionTab*>(option)) {
            PaintTab(*painter, *tab, widget);
            return;
        }
        break;
    case CE_TabBarTabLabel:
        if (const auto* tab = qstyleoption_cast<const QStyleOptionTab*>(option)) {
            PaintTabLabel(*painter, *tab, widget);
            return;
        }
        break;

    case CE_ProgressBarGroove:
    case CE_ProgressBarContents:
        if (const auto* bar = qstyleoption_cast<const QStyleOptionProgressBar*>(option)) {
            const bool across = Is(*option, State_Horizontal);
            QRectF area = QRectF(option->rect).adjusted(unit, unit, -unit, -unit);
            if (!bar->textVisible) {
                const double thin = 8 * unit;
                area = across
                           ? QRectF(area.left(), area.center().y() - thin / 2, area.width(), thin)
                           : QRectF(area.center().x() - thin / 2, area.top(), thin, area.height());
            }
            const double radius = std::min(area.width(), area.height()) / 2;
            if (element == CE_ProgressBarGroove) {
                Card(*painter, area, radius, Mix(look.field, look.text, look.dark ? 0.1 : 0.1),
                     look.line);
                return;
            }
            const double length = across ? area.width() : area.height();
            double from = 0, to = 0;
            if (bar->minimum == 0 && bar->maximum == 0) {
                // It goes to and fro
                const double part = motion->Loop(widget, 1800);
                const double place = 0.5 - 0.5 * std::cos(part * 2 * 3.14159265358979);
                from = place * 0.7;
                to = from + 0.3;
            } else {
                to = std::clamp((static_cast<double>(bar->progress) - bar->minimum) /
                                    std::max(1.0, static_cast<double>(bar->maximum) - bar->minimum),
                                0.0, 1.0);
            }
            if (to <= from) {
                return;
            }
            const bool turned =
                across ? bar->invertedAppearance != (option->direction == Qt::RightToLeft)
                       : !bar->invertedAppearance;
            if (turned) {
                std::tie(from, to) = std::pair(1 - to, 1 - from);
            }
            const QRectF part = across ? QRectF(area.left() + from * length, area.top(),
                                                (to - from) * length, area.height())
                                       : QRectF(area.left(), area.top() + from * length,
                                                area.width(), (to - from) * length);
            QPainterPath whole, filled;
            whole.addRoundedRect(area, radius, radius);
            // The start of the bar stays round while it is still short
            filled.addRoundedRect(part, std::min(radius, part.width() / 2),
                                  std::min(radius, part.height() / 2));
            QLinearGradient gradient(area.topLeft(), across ? area.bottomLeft() : area.topRight());
            gradient.setColorAt(0, Mix(look.accent, Qt::white, 0.18));
            gradient.setColorAt(1, look.accent);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            if (!Is(*option, State_Enabled)) {
                painter->setOpacity(painter->opacity() * DISABLED);
            }
            painter->fillPath(whole.intersected(filled), gradient);
            painter->restore();
            return;
        }
        break;
    case CE_ProgressBarLabel:
        if (const auto* bar = qstyleoption_cast<const QStyleOptionProgressBar*>(option)) {
            if (!bar->textVisible || bar->text.isEmpty()) {
                return;
            }
            const double range = std::max(1.0, static_cast<double>(bar->maximum) - bar->minimum);
            const double part =
                bar->maximum == 0 && bar->minimum == 0
                    ? 0
                    : std::clamp((static_cast<double>(bar->progress) - bar->minimum) / range, 0.0,
                                 1.0);
            const QRectF area(option->rect);
            const bool from_right =
                bar->invertedAppearance != (option->direction == Qt::RightToLeft);
            QRectF filled = area;
            from_right ? filled.setLeft(area.right() - area.width() * part)
                       : filled.setRight(area.left() + area.width() * part);
            QRectF rest = area;
            from_right ? rest.setRight(filled.left()) : rest.setLeft(filled.right());
            // In two colors where the bar ends in the middle of a letter
            for (const auto& [clip, color] :
                 {std::pair{filled, look.on_accent}, std::pair{rest, look.text}}) {
                painter->save();
                painter->setClipRect(clip, Qt::IntersectClip);
                Write(*painter, *proxy(), option, widget, area, Qt::AlignCenter, bar->text,
                      Bold(painter->font()), color);
                painter->restore();
            }
            return;
        }
        break;

    case CE_MenuItem:
        if (const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
            PaintMenuItem(*painter, *item, widget);
            return;
        }
        break;
    case CE_MenuEmptyArea:
    case CE_MenuHMargin:
    case CE_MenuVMargin:
    case CE_MenuTearoff:
        return;
    case CE_MenuScroller:
        PaintChevron(*painter, Is(*option, State_DownArrow) ? Qt::DownArrow : Qt::UpArrow,
                     QRectF(option->rect).center(), 10 * unit, look.muted, 2 * unit);
        return;
    case CE_MenuBarItem:
        if (const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
            painter->fillRect(option->rect, look.card);
            const bool enabled = Is(*option, State_Enabled);
            const bool open = enabled && Is(*option, State_Selected);
            if (open) {
                const QRectF body = QRectF(option->rect).adjusted(0, unit, 0, -unit);
                Card(*painter, body, 7 * unit,
                     Is(*option, State_Sunken) ? look.accent : Faded(look.text, 0.09));
            }
            const QColor color = !enabled                            ? look.disabled
                                 : open && Is(*option, State_Sunken) ? look.on_accent
                                                                     : look.text;
            if (item->text.isEmpty() && !item->icon.isNull()) {
                const int size = proxy()->pixelMetric(PM_SmallIconSize, option, widget);
                item->icon.paint(painter, alignedRect(option->direction, Qt::AlignCenter,
                                                      QSize(size, size), option->rect));
            } else {
                Write(*painter, *proxy(), option, widget, QRectF(option->rect), Qt::AlignCenter,
                      item->text, painter->font(), color);
            }
            return;
        }
        break;
    case CE_MenuBarEmptyArea:
        painter->fillRect(option->rect, look.card);
        return;

    case CE_Header:
        if (const auto* header = qstyleoption_cast<const QStyleOptionHeader*>(option)) {
            // As Qt does it, but the arrow goes where subElementRect() of this style wants it
            QStyleOptionHeader part(*header);
            painter->save();
            painter->setClipRect(option->rect, Qt::IntersectClip);
            proxy()->drawControl(CE_HeaderSection, header, painter, widget);
            part.rect = proxy()->subElementRect(SE_HeaderLabel, header, widget);
            proxy()->drawControl(CE_HeaderLabel, &part, painter, widget);
            if (header->sortIndicator != QStyleOptionHeader::None) {
                part.rect = proxy()->subElementRect(SE_HeaderArrow, header, widget);
                proxy()->drawPrimitive(PE_IndicatorHeaderArrow, &part, painter, widget);
            }
            painter->restore();
            return;
        }
        break;
    case CE_HeaderSection: {
        const auto* const header = qstyleoption_cast<const QStyleOptionHeader*>(option);
        if (!header) {
            break;
        }
        painter->fillRect(option->rect, look.dark ? Mix(look.field, look.raised, 0.6)
                                                  : Mix(look.field, look.card, 0.45));
        const QRectF area(option->rect);
        if (Is(*option, State_MouseOver) && Is(*option, State_Enabled)) {
            painter->fillRect(area, Faded(look.text, Is(*option, State_Sunken) ? 0.1 : 0.05));
        }
        if (header->orientation == Qt::Horizontal) {
            painter->fillRect(QRectF(area.left(), area.bottom() - 1, area.width(), 1), look.line);
        }
        const bool last = header->position == QStyleOptionHeader::End ||
                          header->position == QStyleOptionHeader::OnlyOneSection;
        if (!last && header->orientation == Qt::Horizontal) {
            const double x = option->direction == Qt::RightToLeft ? area.left() : area.right() - 1;
            painter->fillRect(QRectF(x, area.top() + 8 * unit, 1, area.height() - 16 * unit),
                              look.line);
        }
        return;
    }
    case CE_HeaderEmptyArea:
        painter->fillRect(option->rect, look.dark ? Mix(look.field, look.raised, 0.6)
                                                  : Mix(look.field, look.card, 0.45));
        painter->fillRect(
            QRect(option->rect.left(), option->rect.bottom(), option->rect.width(), 1), look.line);
        return;
    case CE_HeaderLabel:
        if (const auto* header = qstyleoption_cast<const QStyleOptionHeader*>(option)) {
            QRectF area(option->rect);
            if (header->sortIndicator != QStyleOptionHeader::None) {
                option->direction == Qt::RightToLeft ? area.setLeft(area.left() + 14 * unit)
                                                     : area.setRight(area.right() - 14 * unit);
            }
            if (!header->icon.isNull()) {
                const int size = proxy()->pixelMetric(PM_SmallIconSize, option, widget);
                header->icon.paint(painter,
                                   alignedRect(option->direction, Qt::AlignLeft | Qt::AlignVCenter,
                                               QSize(size, size), area.toRect()));
                option->direction == Qt::RightToLeft ? area.setRight(area.right() - size - 6 * unit)
                                                     : area.setLeft(area.left() + size + 6 * unit);
            }
            const QFont font = Bold(painter->font());
            Write(*painter, *proxy(), option, widget, area,
                  visualAlignment(option->direction, header->textAlignment) | Qt::AlignVCenter,
                  QFontMetricsF(font).elidedText(header->text, Qt::ElideRight, area.width()), font,
                  Is(*option, State_Enabled) ? look.muted : look.disabled);
            return;
        }
        break;

    case CE_ShapedFrame:
        if (const auto* frame = qstyleoption_cast<const QStyleOptionFrame*>(option)) {
            const QRectF area(option->rect);
            switch (frame->frameShape) {
            case QFrame::HLine:
                painter->fillRect(
                    QRectF(area.left(), std::floor(area.center().y()), area.width(), 1), look.line);
                return;
            case QFrame::VLine:
                painter->fillRect(
                    QRectF(std::floor(area.center().x()), area.top(), 1, area.height()), look.line);
                return;
            case QFrame::NoFrame:
                return;
            default:
                proxy()->drawPrimitive(PE_Frame, frame, painter, widget);
                return;
            }
        }
        break;
    case CE_SizeGrip:
        return; // The edge of the window does the same
    case CE_Splitter: {
        const QRectF area(option->rect);
        const bool upright = area.height() > area.width();
        const double length = 26 * unit, thick = 4 * unit;
        const QPointF middle = area.center();
        const QRectF grip =
            upright ? QRectF(middle.x() - thick / 2, middle.y() - length / 2, thick, length)
                    : QRectF(middle.x() - length / 2, middle.y() - thick / 2, length, thick);
        Card(*painter, grip, thick / 2,
             Faded(look.text,
                   Is(*option, State_MouseOver) || Is(*option, State_Sunken) ? 0.4 : 0.2));
        return;
    }
    case CE_RubberBand:
        Card(*painter, QRectF(option->rect), 4 * unit, Faded(look.accent, 0.18), look.accent);
        return;
    case CE_DockWidgetTitle:
        if (const auto* dock = qstyleoption_cast<const QStyleOptionDockWidget*>(option)) {
            const QRectF area(option->rect);
            painter->fillRect(area, look.raised);
            painter->fillRect(QRectF(area.left(), area.bottom() - 1, area.width(), 1), look.line);
            const QRectF text(proxy()->subElementRect(SE_DockWidgetTitleBarText, option, widget));
            const QFont font = Bold(painter->font());
            Write(*painter, *proxy(), option, widget, text.adjusted(4 * unit, 0, 0, 0),
                  visualAlignment(option->direction, Qt::AlignLeft) | Qt::AlignVCenter,
                  QFontMetricsF(font).elidedText(dock->title, Qt::ElideRight, text.width()), font,
                  look.text);
            return;
        }
        break;
    case CE_FocusFrame:
        Ring(*painter, QRectF(option->rect).adjusted(3 * unit, 3 * unit, -3 * unit, -3 * unit),
             ROUND * unit, look, unit);
        return;
    default:
        break;
    }
    QProxyStyle::drawControl(element, option, painter, widget);
}

void Style::drawComplexControl(ComplexControl control, const QStyleOptionComplex* option,
                               QPainter* painter, const QWidget* widget) const {
    switch (control) {
    case CC_ComboBox:
        if (const auto* box = qstyleoption_cast<const QStyleOptionComboBox*>(option)) {
            PaintComboBox(*painter, *box, widget);
            return;
        }
        break;
    case CC_SpinBox:
        if (const auto* box = qstyleoption_cast<const QStyleOptionSpinBox*>(option)) {
            PaintSpinBox(*painter, *box, widget);
            return;
        }
        break;
    case CC_Slider:
        if (const auto* slider = qstyleoption_cast<const QStyleOptionSlider*>(option)) {
            PaintSlider(*painter, *slider, widget);
            return;
        }
        break;
    case CC_ScrollBar:
        if (const auto* bar = qstyleoption_cast<const QStyleOptionSlider*>(option)) {
            PaintScrollBar(*painter, *bar, widget);
            return;
        }
        break;
    case CC_ToolButton:
        if (const auto* button = qstyleoption_cast<const QStyleOptionToolButton*>(option)) {
            PaintToolButton(*painter, *button, widget);
            return;
        }
        break;
    case CC_GroupBox:
        if (const auto* group = qstyleoption_cast<const QStyleOptionGroupBox*>(option)) {
            PaintGroupBox(*painter, *group, widget);
            return;
        }
        break;
    default:
        break;
    }
    QProxyStyle::drawComplexControl(control, option, painter, widget);
}

} // namespace Fusion::Launcher
