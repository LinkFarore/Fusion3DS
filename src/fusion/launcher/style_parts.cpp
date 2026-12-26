// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <QAbstractItemView>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontInfo>
#include <QFontMetrics>
#include <QGroupBox>
#include <QItemSelectionModel>
#include <QLabel>
#include <QListView>
#include <QPointer>
#include <QPushButton>
#include <QStatusBar>
#include <QStyleOption>
#include <QVariant>
#include <QWidget>
#include "fusion/launcher/draw.h"
#include "fusion/launcher/look.h"
#include "fusion/launcher/style.h"
#include "fusion/launcher/style_parts.h"

namespace Fusion::Launcher {

using Tone::Mix;

namespace Parts {

namespace {

/// The list that a control is a cell of.
const QAbstractItemView* ViewAround(const QWidget* widget) {
    const QWidget* const parent = widget->parentWidget();
    const auto* const view =
        parent ? qobject_cast<const QAbstractItemView*>(parent->parentWidget()) : nullptr;
    return view && view->viewport() == parent ? view : nullptr;
}

/// Whether two areas are in the same row.
bool SameRow(const QRectF& a, const QRectF& b) {
    const double shared = std::min(a.bottom(), b.bottom()) - std::max(a.top(), b.top());
    return shared > 0.5 * std::min(a.height(), b.height());
}

/// The nearest things at both sides of an area.
struct Neighbors {
    const QWidget* left = nullptr;
    const QWidget* right = nullptr;
};

} // Anonymous namespace

double Unit(const QStyleOption* option, const QWidget* widget) {
    const int height = widget   ? widget->fontMetrics().height()
                       : option ? option->fontMetrics.height()
                                : QFontMetrics(QApplication::font()).height();
    return std::clamp(height, 9, 90) / 18.0;
}

QFont FontOf(const QWidget* widget) {
    return widget ? widget->font() : QApplication::font();
}

QFont Bold(const QFont& font) {
    static const QString ours = Draw::Font(13).family();
    if (font.family() == ours) {
        // Windows has another family for each weight of it
        const int pixels = font.pixelSize() > 0 ? font.pixelSize() : QFontInfo(font).pixelSize();
        return Draw::Font(pixels, Draw::Weight::Bold);
    }
    QFont bold = font;
    bold.setBold(true);
    return bold;
}

int ShadowOf(const QWidget* widget) {
    return widget ? widget->property(SHADOW).toInt() : 0;
}

double CornerOf(const QWidget* popup) {
    const bool tip = popup && popup->inherits("QTipLabel");
    return (tip ? 8 : IsComboList(popup) ? 10 : CARD) * Unit(nullptr, popup);
}

bool IsComboList(const QWidget* widget) {
    return widget && widget->inherits("QComboBoxPrivateContainer");
}

bool IsPlainPopup(const QWidget* widget) {
    return widget && widget->windowType() == Qt::Popup &&
           (widget->metaObject() == &QWidget::staticMetaObject ||
            widget->inherits("QCalendarPopup"));
}

bool IsSidebar(const QWidget* widget) {
    static const QString name = QStringLiteral("selectorList");
    return widget && widget->objectName() == name && qobject_cast<const QListView*>(widget);
}

bool IsInStatusBar(const QWidget* widget) {
    return widget && qobject_cast<const QStatusBar*>(widget->parentWidget());
}

bool IsInList(const QWidget* widget) {
    return widget && (qobject_cast<const QAbstractItemView*>(widget) || ViewAround(widget));
}

bool IsOnSelection(const QWidget* widget) {
    const QAbstractItemView* const view = widget ? ViewAround(widget) : nullptr;
    if (!view || !view->selectionModel()) {
        return false;
    }
    const QPoint middle = widget->mapTo(widget->window(), widget->rect().center()) -
                          view->viewport()->mapTo(widget->window(), QPoint());
    const QModelIndex index = view->indexAt(middle);
    return index.isValid() && view->selectionModel()->isSelected(index);
}

bool IsCalendar(const QWidget* widget) {
    return widget && widget->inherits("QCalendarView");
}

bool HasMenuArrow(const QStyleOptionToolButton* option) {
    return option && option->features & QStyleOptionToolButton::HasMenu &&
           !(option->features & QStyleOptionToolButton::MenuButtonPopup) &&
           !option->text.isEmpty() &&
           (option->icon.isNull() || option->toolButtonStyle != Qt::ToolButtonIconOnly);
}

bool IsInCalendar(const QWidget* widget) {
    static const QString name = QStringLiteral("qt_calendar_navigationbar");
    return widget && widget->parentWidget() && widget->parentWidget()->objectName() == name;
}

QWidget* GroupOf(const QWidget* widget) {
    for (QWidget* above = widget && !widget->isWindow() ? widget->parentWidget() : nullptr; above;
         above = above->isWindow() ? nullptr : above->parentWidget()) {
        if (qobject_cast<QGroupBox*>(above)) {
            return above;
        }
    }
    return nullptr;
}

bool IsInGroup(const QWidget* widget) {
    return GroupOf(widget) != nullptr;
}

bool IsMarked(const QWidget* widget) {
    return widget->property(MARKED).toBool();
}

bool IsMainButton(const QWidget* widget, bool is_default) {
    if (!qobject_cast<const QPushButton*>(widget)) {
        return is_default;
    }
    const QWidget* panel = widget;
    while (!panel->isWindow() && !qobject_cast<const QDialog*>(panel) && panel->parentWidget()) {
        panel = panel->parentWidget();
    }
    const auto known = panel->property(MAIN_BUTTON).value<QPointer<QWidget>>();
    if (known && !known->isHidden() && panel->isAncestorOf(known)) {
        return known == widget;
    }
    const QPushButton* main = nullptr;
    for (const QDialogButtonBox* box : panel->findChildren<QDialogButtonBox*>()) {
        for (QAbstractButton* const button : box->buttons()) {
            const auto* const push = qobject_cast<const QPushButton*>(button);
            const auto role = box->buttonRole(button);
            if (push && !push->isHidden() &&
                (push->isDefault() || (!main && (role == QDialogButtonBox::AcceptRole ||
                                                 role == QDialogButtonBox::YesRole)))) {
                main = push;
            }
        }
    }
    if (!main && is_default) {
        main = qobject_cast<const QPushButton*>(widget);
    }
    if (main) {
        const_cast<QWidget*>(panel)->setProperty(
            MAIN_BUTTON, QVariant::fromValue(QPointer<QWidget>(const_cast<QPushButton*>(main))));
    }
    return main == widget;
}

std::vector<QRectF> MarksIn(const QWidget* group) {
    std::vector<QRectF> marks;
    QWidgetList all;
    const auto place = [group](const QWidget* widget) {
        return QRectF(QRect(widget->mapTo(group, QPoint()), widget->size()));
    };
    for (QWidget* const child : group->findChildren<QWidget*>()) {
        if (child->isVisible() && GroupOf(child) == group) {
            all << child;
        }
    }
    const double unit = Unit(nullptr, group);
    const int edge = Pixels((IsInGroup(group) ? 3 : 5) * unit); // To the border of the group
    for (const QWidget* const marked : all) {
        if (!IsMarked(marked)) {
            continue;
        }
        QRectF area = place(marked);
        const auto look_around = [&] {
            Neighbors found;
            for (const QWidget* const other : all) {
                const QRectF there = place(other);
                if (other == marked || marked->isAncestorOf(other) || other->isAncestorOf(marked) ||
                    !SameRow(there, area)) {
                    continue;
                }
                if (there.left() >= area.right() - 1 &&
                    (!found.right || there.left() < place(found.right).left())) {
                    found.right = other;
                } else if (there.right() <= area.left() + 1 &&
                           (!found.left || there.right() > place(found.left).right())) {
                    found.left = other;
                }
            }
            return found;
        };
        Neighbors beside = look_around();
        if (qobject_cast<const QLabel*>(marked)) {
            // It is the name of what comes next
            const bool mirrored = group->layoutDirection() == Qt::RightToLeft;
            if (const QWidget* const field = mirrored ? beside.left : beside.right) {
                area |= place(field);
                beside = look_around();
            }
        }
        // Something else keeps its half of the gap
        const double left =
            beside.left ? (place(beside.left).right() + area.left()) / 2 + unit : edge;
        const double right = beside.right ? (place(beside.right).left() + area.right()) / 2 - unit
                                          : group->width() - edge;
        area.setLeft(std::min(left, area.left()));
        area.setRight(std::max(right, area.right()));
        marks.push_back(area);
    }
    return marks;
}

QColor GroundOf(const QWidget* widget, const Look& look) {
    const QWidget* const group = widget ? GroupOf(widget) : nullptr;
    if (group) {
        const QPointF middle(widget->mapTo(group, widget->rect().center()));
        for (const QRectF& mark : MarksIn(group)) {
            if (mark.contains(middle)) {
                return look.marked;
            }
        }
    }
    return look.raised;
}

QColor TrackOn(const QColor& ground, const Look& look) {
    return Mix(ground, look.text, 0.2);
}

QColor GrooveOn(const QColor& ground, const Look& look) {
    return Mix(ground, look.text, 0.26);
}

QColor TickOn(const QColor& ground, const Look& look) {
    return Mix(ground, look.text, 0.35);
}

SwitchColors SwitchOn(const QColor& ground, const Look& look, double on, bool partly) {
    const QColor track =
        Mix(TrackOn(ground, look), look.accent, partly ? 0.35 : std::clamp(on, 0.0, 1.0));
    const QColor rest = look.dark ? Mix(look.text, look.card, 0.12) : QColor(Qt::white);
    // White as on the sliders of the home screen, unless it would not be seen
    const QColor moved =
        Tone::Contrast(Qt::white, look.accent) > 1.8 ? QColor(Qt::white) : look.on_accent;
    // The way from light to dark goes over a grey that the track has as well, so that the knob
    // waits with it until it has passed the middle
    return {track, Mix(rest, moved, std::clamp(on * 2 - 1, 0.0, 1.0))};
}

} // namespace Parts

void SetMarked(QWidget* widget, bool marked) {
    if (Parts::IsMarked(widget) == marked) {
        return;
    }
    widget->setProperty(Parts::MARKED, marked);
    if (QWidget* const group = Parts::GroupOf(widget)) {
        // Also what is on it, because it takes its colors from there
        group->update();
        for (QWidget* const child : group->findChildren<QWidget*>()) {
            child->update();
        }
    }
}

} // namespace Fusion::Launcher
