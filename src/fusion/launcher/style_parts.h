// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <cmath>
#include <vector>
#include <QColor>
#include <QFont>
#include <QRectF>

class QPainterPath;
class QStyleOption;
class QStyleOptionToolButton;
class QWidget;

namespace Fusion::Launcher {
struct Look;
}

/// What the sizes and the pictures of the controls have in common.
namespace Fusion::Launcher::Parts {

// All of these are for the normal font of the application, see Unit()
constexpr double RING = 3;    ///< Room around a control for its shadow and the focus ring
constexpr double HEIGHT = 29; ///< Of a button or a field without that room
constexpr double ROUND = 9;   ///< The corners of these
constexpr double CARD = 12;   ///< The corners of groups, menus and lists

// Properties of widgets
constexpr const char* SHADOW = "fusion_shadow";
constexpr const char* MAIN_BUTTON = "fusion_main_button";
constexpr const char* MARKED = "fusion_marked";

/// 1 for a control with the normal font, more for one with a larger font.
double Unit(const QStyleOption* option, const QWidget* widget);

inline int Pixels(double size) {
    return static_cast<int>(std::lround(size));
}

/// Letters of buttons and headings.
QFont Bold(const QFont& font);

QFont FontOf(const QWidget* widget);

/// The room for shadows around a menu, a list of a combo box or a tip, 0 if there is none.
int ShadowOf(const QWidget* widget);

/// The corners of a popup.
double CornerOf(const QWidget* popup);

/// A list that hangs below a combo box.
bool IsComboList(const QWidget* widget);

/// A little window for some controls, like that for the volume, or for a calendar.
bool IsPlainPopup(const QWidget* widget);

/// The list of pages at the left side of the settings.
bool IsSidebar(const QWidget* widget);

/// Things in the status bar have less room.
bool IsInStatusBar(const QWidget* widget);

/// A list or a table, or a control in one of its cells.
bool IsInList(const QWidget* widget);

/// Whether the control lies on a row that is selected.
bool IsOnSelection(const QWidget* widget);

/// The table with the days of a calendar.
bool IsCalendar(const QWidget* widget);

/// The arrows, the month and the year above it.
bool IsInCalendar(const QWidget* widget);

/// Whether a tool button has a text and an arrow beside it, because a click opens a menu.
bool HasMenuArrow(const QStyleOptionToolButton* option);

/// The button of a window that Enter presses in the first place. Unlike the default button of Qt it
/// stays the same when another button gets the focus.
bool IsMainButton(const QWidget* widget, bool is_default);

/// Whether a group lies in another one.
bool IsInGroup(const QWidget* widget);

/// The next group around a widget.
QWidget* GroupOf(const QWidget* widget);

/// See SetMarked().
bool IsMarked(const QWidget* widget);

/// The colored fields behind the marked settings of a group. Each is as wide as the group, unless
/// something else is in the same row.
std::vector<QRectF> MarksIn(const QWidget* group);

/// What is behind a control in a group: the card, or the field of a marked setting.
QColor GroundOf(const QWidget* widget, const Look& look);

/// The quiet parts of controls. They only have to be seen, because the knob and the accent show
/// what is set.
QColor TrackOn(const QColor& ground, const Look& look); ///< A switch that is off
QColor GrooveOn(const QColor& ground, const Look& look);
QColor TickOn(const QColor& ground, const Look& look);

/// A switch, from off (0) to on (1). In between it stands for "as everywhere".
struct SwitchColors {
    QColor track, knob;
};
SwitchColors SwitchOn(const QColor& ground, const Look& look, double on, bool partly);

} // namespace Fusion::Launcher::Parts
