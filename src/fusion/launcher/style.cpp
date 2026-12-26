// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <vector>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QBitmap>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDialogButtonBox>
#include <QEvent>
#include <QGroupBox>
#include <QHeaderView>
#include <QLibrary>
#include <QLineEdit>
#include <QListView>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSplitterHandle>
#include <QStatusBar>
#include <QStyleFactory>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTextCharFormat>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeView>
#include <QWidget>
#include <QWindow>
#include <qguiapplication_platform.h>
#include "fusion/launcher/draw.h"
#include "fusion/launcher/style.h"
#include "fusion/launcher/style_icons.h"
#include "fusion/launcher/style_motion.h"
#include "fusion/launcher/style_parts.h"

namespace Fusion::Launcher {

using namespace Parts;

namespace {

// What the style changes on a widget, to put it back when it leaves
constexpr const char* FLAGS = "fusion_flags";
constexpr const char* OPAQUE = "fusion_opaque";
constexpr const char* WHEEL_FOCUS = "fusion_wheel_focus";
constexpr const char* SLIDER_WIDTH = "fusion_slider_width";

constexpr int SHADOW_ROOM = 9;
constexpr double MARK = 2; ///< Room at the left of a switch

QPointer<Style> current; // The application owns it
QString style_before;
QFont font_before;
bool slides_before = false; ///< Whether the list of a combo box slides down

/// Some systems have other fonts for these.
constexpr std::array FONT_CLASSES{
    "QMenu",       "QMenuBar",      "QMenuItem",   "QMessageBox",       "QTipLabel",
    "QStatusBar",  "QTitleBar",     "QPushButton", "QCheckBox",         "QRadioButton",
    "QToolButton", "QComboBox",     "QHeaderView", "QAbstractItemView", "QLabel",
    "QLineEdit",   "QComboBoxItem", "QGroupBox",   "QDockWidgetTitle"};
std::vector<std::pair<QByteArray, QFont>> class_fonts_before;

/// Whether windows can be translucent. Only X11 has systems without that.
bool CanBlend() {
#if QT_CONFIG(xcb)
    if (const auto* x11 = qApp->nativeInterface<QNativeInterface::QX11Application>()) {
        using InternAtom = unsigned long (*)(void*, const char*, int);
        using GetSelectionOwner = unsigned long (*)(void*, unsigned long);
        static const auto intern_atom = reinterpret_cast<InternAtom>(
            QLibrary::resolve(QStringLiteral("X11"), 6, "XInternAtom"));
        static const auto get_owner = reinterpret_cast<GetSelectionOwner>(
            QLibrary::resolve(QStringLiteral("X11"), 6, "XGetSelectionOwner"));
        void* const display = x11->display();
        return intern_atom && get_owner && display &&
               get_owner(display, intern_atom(display, "_NET_WM_CM_S0", 0)) != 0;
    }
#endif
    return true;
}

/// Opens what every widget has.
struct Opened : QWidget {
    using QWidget::destroy;
};

/// Changes the flags of a window that nobody sees right now.
void ChangeFlags(QWidget* widget, Qt::WindowFlags flags, bool translucent) {
    if (widget->windowHandle()) {
        // Neither the window of the system nor the picture for it can change their kind any more.
        // The menu would be black at the edges or empty. It gets new ones when it is shown
        if (!widget->testAttribute(Qt::WA_WState_Created)) {
            widget->winId(); // A submenu gives half of its window back when it closes
        }
        (widget->*(&Opened::destroy))(true, true);
    }
    widget->setAttribute(Qt::WA_TranslucentBackground, translucent);
    widget->setAttribute(Qt::WA_NoSystemBackground, translucent);
    widget->overrideWindowFlags(flags);
}

/// Gives a menu or a tip round corners and a soft shadow. Only before it is shown.
void PreparePopup(QWidget* widget, QObject* filter) {
    if (!widget->isWindow() || widget->isVisible() || widget->property(SHADOW).isValid()) {
        return;
    }
    const bool blend = CanBlend();
    const Qt::WindowFlags flags = widget->windowFlags();
    widget->setProperty(FLAGS, flags.toInt());
    widget->setProperty(SHADOW, blend ? SHADOW_ROOM : 0);
    ChangeFlags(widget, flags | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint, blend);
    widget->installEventFilter(filter);
}

void ReleasePopup(QWidget* widget, QObject* filter) {
    if (!widget->property(SHADOW).isValid()) {
        return;
    }
    const auto flags = Qt::WindowFlags::fromInt(widget->property(FLAGS).toInt());
    widget->removeEventFilter(filter);
    widget->setProperty(SHADOW, {});
    widget->setProperty(FLAGS, {});
    widget->clearMask();
    ChangeFlags(widget, flags, false);
}

/// The open menu that a submenu belongs to.
const QMenu* ParentOf(const QMenu* menu) {
    for (const QWidget* const window : QApplication::topLevelWidgets()) {
        const auto* const parent = qobject_cast<const QMenu*>(window);
        if (parent && parent != menu && parent->isVisible() && parent->activeAction() &&
            parent->activeAction()->menu() == menu) {
            return parent;
        }
    }
    return nullptr;
}

/// Lets a widget show what is behind it.
void SetSeeThrough(QWidget* widget, bool on) {
    if (on && widget->autoFillBackground()) {
        widget->setAutoFillBackground(false);
        widget->setProperty(OPAQUE, true);
    } else if (!on && widget->property(OPAQUE).toBool()) {
        widget->setAutoFillBackground(true);
        widget->setProperty(OPAQUE, {});
    }
}

/// Whether the widget is what a scroll area scrolls, or its window on it.
bool IsInScrollArea(const QWidget* widget) {
    const QWidget* const parent = widget->parentWidget();
    const auto* const area = qobject_cast<const QScrollArea*>(parent);
    if (area) {
        return area->viewport() == widget;
    }
    const auto* const above =
        parent ? qobject_cast<const QScrollArea*>(parent->parentWidget()) : nullptr;
    return above && above->widget() == widget;
}

/// What the wheel turns while the mouse is over it.
bool TakesWheel(const QWidget* widget) {
    return qobject_cast<const QComboBox*>(widget) ||
           qobject_cast<const QAbstractSpinBox*>(widget) ||
           (qobject_cast<const QAbstractSlider*>(widget) &&
            !qobject_cast<const QScrollBar*>(widget));
}

/// Whether the wheel shall scroll the page below instead. Otherwise one changes settings on the
/// way.
bool LeavesWheel(const QWidget* widget) {
    if (widget->hasFocus() && !qobject_cast<const QComboBox*>(widget)) {
        return false;
    }
    for (const QWidget* parent = widget->parentWidget(); parent && !parent->isWindow();
         parent = parent->parentWidget()) {
        if (qobject_cast<const QScrollArea*>(parent)) {
            return true;
        }
    }
    return false;
}

/// Qt shows the ring of the focus from the first Tab on. The mouse takes it away again.
class MouseWatch final : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::MouseButtonPress && object->isWidgetType()) {
            QWidget* const window = static_cast<QWidget*>(object)->window();
            if (window->testAttribute(Qt::WA_KeyboardFocusChange)) {
                window->setAttribute(Qt::WA_KeyboardFocusChange, false);
                if (QWidget* const focus = window->focusWidget()) {
                    focus->update();
                }
            }
        }
        return false;
    }
};

/// The entries of a combo box, in the look of a menu.
class EntryDelegate final : public QStyledItemDelegate {
public:
    /// Keeps the one of Qt, to give it back later.
    explicit EntryDelegate(QComboBox* box_)
        : QStyledItemDelegate(box_), box{box_}, before{box_->itemDelegate()} {}

    void GiveBack() {
        if (before && box->itemDelegate() == this) {
            box->view()->setItemDelegate(before);
        }
        deleteLater();
    }

    static bool IsLine(const QModelIndex& index) {
        return index.data(Qt::AccessibleDescriptionRole).toString() == QLatin1String("separator");
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const double unit = Unit(&option, box);
        if (IsLine(index)) {
            return {Pixels(20 * unit), Pixels(9 * unit)};
        }
        const QString text = index.data(Qt::DisplayRole).toString();
        const bool icon = !index.data(Qt::DecorationRole).isNull();
        return {QFontMetrics(FontAt(index)).horizontalAdvance(text) +
                    Pixels((icon ? 68 : 42) * unit),
                Pixels(29 * unit)};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& given,
               const QModelIndex& index) const override {
        if (!current) {
            QStyledItemDelegate::paint(painter, given, index);
            return;
        }
        const Look& look = current->GetLook();
        const double unit = Unit(&given, box);
        const QRectF row(given.rect);
        painter->save();
        painter->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        if (IsLine(index)) {
            painter->fillRect(QRectF(row.left() + 8 * unit, std::floor(row.center().y()),
                                     row.width() - 16 * unit, 1),
                              look.line);
            painter->restore();
            return;
        }
        const bool enabled = index.flags() & Qt::ItemIsEnabled;
        const bool chosen = enabled && given.state & QStyle::State_Selected;
        const bool over = enabled && given.state & QStyle::State_MouseOver;
        if (chosen || over) {
            Draw::Panel(*painter, row.adjusted(0, unit * 0.5, 0, -unit * 0.5), 7 * unit,
                        chosen ? look.accent : Tone::Faded(look.text, 0.08));
        }
        QColor color = look.text;
        if (const QVariant own = index.data(Qt::ForegroundRole); own.canConvert<QBrush>()) {
            color = Tone::Readable(own.value<QBrush>().color(), {look.field}, 4.5);
        }
        color = !enabled ? look.disabled : chosen ? look.on_accent : color;
        const bool mirrored = given.direction == Qt::RightToLeft;
        const auto mirror = [&](const QRectF& area) {
            return mirrored ? QRectF(row.left() + row.right() - area.right(), area.top(),
                                     area.width(), area.height())
                            : area;
        };
        if (index.row() == box->currentIndex()) {
            const double size = 14 * unit;
            PaintSign(
                *painter, Sign::Check,
                mirror(QRectF(row.left() + 7 * unit, row.center().y() - size / 2, size, size)),
                chosen ? look.on_accent : look.accent, look);
        }
        QRectF rest = row.adjusted(28 * unit, 0, -10 * unit, 0);
        if (const QVariant picture = index.data(Qt::DecorationRole); !picture.isNull()) {
            const double size = 18 * unit;
            const QRectF area(rest.left(), rest.center().y() - size / 2, size, size);
            if (picture.canConvert<QIcon>()) {
                picture.value<QIcon>().paint(painter, mirror(area).toRect(), Qt::AlignCenter,
                                             !enabled ? QIcon::Disabled
                                             : chosen ? QIcon::Selected
                                                      : QIcon::Normal);
            } else if (picture.canConvert<QColor>()) {
                Draw::Panel(*painter, mirror(area), 4 * unit, picture.value<QColor>());
            } else if (picture.canConvert<QPixmap>()) {
                painter->drawPixmap(mirror(area).toRect(), picture.value<QPixmap>());
            }
            rest.setLeft(area.right() + 8 * unit);
        }
        const QFont font = FontAt(index);
        painter->setFont(font);
        painter->setPen(color);
        const QString text = index.data(Qt::DisplayRole).toString();
        painter->drawText(mirror(rest),
                          static_cast<int>((mirrored ? Qt::AlignRight : Qt::AlignLeft) |
                                           Qt::AlignAbsolute | Qt::AlignVCenter) |
                              Qt::TextSingleLine,
                          QFontMetricsF(font).elidedText(text, Qt::ElideRight, rest.width()));
        painter->restore();
    }

private:
    QFont FontAt(const QModelIndex& index) const {
        const QVariant own = index.data(Qt::FontRole);
        return own.canConvert<QFont>() ? own.value<QFont>().resolve(box->font()) : box->font();
    }

    QComboBox* const box;
    const QPointer<QAbstractItemDelegate> before;
};

/// Takes care of the list of a combo box right before it opens. Until then most boxes have none.
void PrepareList(QComboBox* box) {
    const QAbstractItemDelegate* const now = box->itemDelegate();
    // Someone may have set one of their own
    if (now && (now->inherits("QComboBoxDelegate") || now->inherits("QComboMenuDelegate"))) {
        // QComboBox itself would delete the old one
        box->view()->setItemDelegate(new EntryDelegate(box));
    }
}

/// The days of the weekend in a red that goes with the theme.
void ColorWeekend(QCalendarWidget* calendar, const QColor& color) {
    for (const Qt::DayOfWeek day : {Qt::Saturday, Qt::Sunday}) {
        QTextCharFormat format = calendar->weekdayTextFormat(day);
        format.setForeground(color);
        calendar->setWeekdayTextFormat(day, format);
    }
}

/// The width of the list, so that all entries can be read.
int ListWidth(const QComboBox* box, int least) {
    const auto* const delegate = dynamic_cast<const EntryDelegate*>(box->itemDelegate());
    if (!delegate) {
        return least;
    }
    QStyleOptionViewItem option;
    option.initFrom(box);
    for (int i = 0; i < std::min(box->count(), 400); ++i) {
        const QModelIndex index = box->model()->index(i, box->modelColumn(), box->rootModelIndex());
        least = std::max(least, delegate->sizeHint(option, index).width());
    }
    return least;
}

/// The list of a combo box stays inside the window, like everything else.
void KeepInside(QWidget* list) {
    const auto* const box = qobject_cast<const QComboBox*>(list->parentWidget());
    const QWidget* const window = box ? box->window() : nullptr;
    if (!window || !(qobject_cast<const QMainWindow*>(window) ||
                     window->inherits("Fusion::Launcher::Sheet"))) {
        return;
    }
    const auto on_screen = [](const QWidget* widget) {
        return QRect(widget->mapToGlobal(QPoint(0, 0)), widget->size());
    };
    const int shadow = ShadowOf(list), margin = Pixels(4 * Unit(nullptr, list));
    const QRect field = on_screen(box);
    const QRect room = on_screen(window)
                           .intersected(box->screen()->availableGeometry())
                           .adjusted(margin, margin, -margin, -margin);
    QRect card = list->geometry().adjusted(shadow, shadow, -shadow, -shadow);
    bool below = card.center().y() > field.center().y();
    if (below ? card.bottom() > room.bottom() : card.top() < room.top()) {
        const int gap = below ? card.top() - field.bottom() : field.top() - card.bottom();
        const int under = room.bottom() - field.bottom() - gap;
        const int over = field.top() - gap - room.top();
        if (card.height() > (below ? under : over)) {
            below = card.height() <= under || (card.height() > over && under > over);
        }
        const int height = std::min(card.height(), below ? under : over);
        if (height < std::min(card.height(), Pixels(80 * Unit(nullptr, list)))) {
            return; // A very low window
        }
        if (height < card.height() && box->count() <= box->maxVisibleItems()) {
            // Now it needs a bar to scroll
            card.setWidth(card.width() + list->style()->pixelMetric(QStyle::PM_ScrollBarExtent));
        }
        card.setHeight(height);
        below ? card.moveTop(field.bottom() + gap) : card.moveBottom(field.top() - gap);
    }
    if (card.right() > room.right()) {
        card.moveRight(std::max(room.right(), room.left() + card.width() - 1));
    }
    list->setGeometry(card.adjusted(-shadow, -shadow, shadow, shadow));
}

} // Anonymous namespace

Style::Style(const Look& look_)
    : QProxyStyle(QStringLiteral("fusion")), look{look_}, palette{PaletteOf(look_)},
      motion{new Motion(this)} {
    qApp->installEventFilter(new MouseWatch(this));
}

Style::~Style() = default;

void Style::SetLook(const Look& look_) {
    look = look_;
    palette = PaletteOf(look);
}

void Style::polish(QPalette& palette_) {
    palette_ = palette;
}

QPalette Style::standardPalette() const {
    return palette;
}

void Style::polish(QWidget* widget) {
    QProxyStyle::polish(widget);
    if (qobject_cast<QAbstractButton*>(widget) || qobject_cast<QComboBox*>(widget) ||
        qobject_cast<QAbstractSpinBox*>(widget) || qobject_cast<QLineEdit*>(widget) ||
        qobject_cast<QAbstractSlider*>(widget) || qobject_cast<QTabBar*>(widget) ||
        qobject_cast<QHeaderView*>(widget) || qobject_cast<QSplitterHandle*>(widget) ||
        qobject_cast<QGroupBox*>(widget) || qobject_cast<QTextEdit*>(widget) ||
        qobject_cast<QPlainTextEdit*>(widget)) {
        widget->setAttribute(Qt::WA_Hover);
    }
    if (TakesWheel(widget)) {
        widget->installEventFilter(this);
        if (widget->focusPolicy() == Qt::WheelFocus) {
            widget->setFocusPolicy(Qt::StrongFocus);
            widget->setProperty(WHEEL_FOCUS, true);
        }
    }
    if (qobject_cast<QScrollBar*>(widget)) {
        widget->setAttribute(Qt::WA_OpaquePaintEvent, false);
    } else if (qobject_cast<QMenu*>(widget)) {
        PreparePopup(widget, this);
    } else if (widget->inherits("QTipLabel")) {
        PreparePopup(widget, this);
        widget->setPalette(palette);
    } else if (IsComboList(widget)) {
        PreparePopup(widget, this);
        const auto* const view = widget->findChild<QAbstractItemView*>();
        if (view) {
            SetSeeThrough(view->viewport(), true);
        }
    } else if (IsPlainPopup(widget)) {
        PreparePopup(widget, this);
        const int room =
            ShadowOf(widget) +
            (widget->inherits("QCalendarPopup") ? Pixels(6 * Unit(nullptr, widget)) : 0);
        widget->setContentsMargins(room, room, room, room);
    } else if (auto* const calendar = qobject_cast<QCalendarWidget*>(widget)) {
        ColorWeekend(calendar, look.danger_text);
        SetSeeThrough(calendar, true);
        for (QWidget* const part : calendar->findChildren<QWidget*>()) {
            // They lie on the card of the popup
            if (part->objectName() == QLatin1String("qt_calendar_navigationbar") ||
                IsCalendar(part->parentWidget())) {
                SetSeeThrough(part, true);
            }
        }
    } else if (auto* const box = qobject_cast<QMessageBox*>(widget)) {
        // Qt takes the first button from the left as the default, and "Yes" is not there any more
        if (auto* const yes = qobject_cast<QPushButton*>(box->button(QMessageBox::Yes));
            yes && !box->defaultButton()) {
            box->setDefaultButton(yes);
        }
    } else if (auto* const slider = qobject_cast<QSlider*>(widget)) {
        if (slider->orientation() == Qt::Horizontal && slider->minimumWidth() == 0) {
            // Otherwise long texts beside it leave room for the knob only
            slider->setMinimumWidth(5 * pixelMetric(PM_SliderLength, nullptr, slider));
            slider->setProperty(SLIDER_WIDTH, true);
        }
    } else if (qobject_cast<QPushButton*>(widget)) {
        // If a program fills its ground, the corners shall not show in the color of the button
        widget->setBackgroundRole(QPalette::Window);
    } else if (IsSidebar(widget)) {
        SetSeeThrough(static_cast<QListView*>(widget)->viewport(), true);
    } else if (IsInScrollArea(widget)) {
        SetSeeThrough(widget, true);
    }
}

void Style::unpolish(QWidget* widget) {
    motion->Forget(widget);
    if (TakesWheel(widget)) {
        widget->removeEventFilter(this);
        if (widget->property(WHEEL_FOCUS).toBool()) {
            widget->setFocusPolicy(Qt::WheelFocus);
            widget->setProperty(WHEEL_FOCUS, {});
        }
    }
    if (IsPlainPopup(widget)) {
        widget->setContentsMargins(0, 0, 0, 0);
    }
    if (qobject_cast<QPushButton*>(widget)) {
        widget->setBackgroundRole(QPalette::Button);
    }
    if (auto* const calendar = qobject_cast<QCalendarWidget*>(widget)) {
        ColorWeekend(calendar, Qt::red);
    }
    ReleasePopup(widget, this);
    SetSeeThrough(widget, false);
    if (auto* const view = qobject_cast<QAbstractItemView*>(widget)) {
        SetSeeThrough(view->viewport(), false);
    }
    if (auto* const box = qobject_cast<QComboBox*>(widget)) {
        // Only if there is one: asking for it would make the list
        for (QObject* const child : box->children()) {
            if (auto* const delegate = dynamic_cast<EntryDelegate*>(child)) {
                delegate->GiveBack();
            }
        }
    }
    if (qobject_cast<QScrollBar*>(widget)) {
        widget->setAttribute(Qt::WA_OpaquePaintEvent, true);
    }
    if (widget->property(SLIDER_WIDTH).isValid()) {
        widget->setMinimumWidth(0);
        widget->setProperty(SLIDER_WIDTH, {});
    }
    if (widget->property(MAIN_BUTTON).isValid()) {
        widget->setProperty(MAIN_BUTTON, {});
    }
    QProxyStyle::unpolish(widget);
}

bool Style::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::Wheel) {
        if (const auto* const widget = qobject_cast<QWidget*>(object);
            widget && TakesWheel(widget) && LeavesWheel(widget)) {
            event->ignore();
            return true;
        }
        return false;
    }
    auto* const popup = qobject_cast<QWidget*>(object);
    if (!popup || !popup->property(SHADOW).isValid()) {
        return QProxyStyle::eventFilter(object, event);
    }
    if (event->type() == QEvent::Resize && !popup->testAttribute(Qt::WA_TranslucentBackground)) {
        // Without translucent windows the corners are cut off, along the pixels of the border
        QBitmap shape(popup->size());
        shape.clear();
        QPainter painter(&shape);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::color1);
        painter.drawRoundedRect(QRectF(popup->rect()), CornerOf(popup), CornerOf(popup));
        painter.end();
        popup->setMask(shape);
    } else if (event->type() == QEvent::Paint && IsPlainPopup(popup)) {
        QPainter painter(popup);
        QStyleOption option;
        option.initFrom(popup);
        drawPrimitive(PE_PanelMenu, &option, &painter, popup);
    } else if (event->type() == QEvent::Show && popup->inherits("QCalendarPopup")) {
        // Qt puts it below its field, or above if there is no room
        const int room = ShadowOf(popup);
        const QWidget* const field = popup->parentWidget();
        const bool above = field && popup->y() < field->mapToGlobal(field->rect().center()).y();
        popup->move(popup->pos() +
                    QPoint(popup->layoutDirection() == Qt::RightToLeft ? room : -room,
                           above ? room : -room));
    } else if (event->type() == QEvent::Show && IsComboList(popup)) {
        KeepInside(popup);
    } else if (event->type() == QEvent::Show && qobject_cast<QMenu*>(popup)) {
        // The card shall be where the menu was meant to be, not its shadow
        const int room = ShadowOf(popup);
        const QRect now = popup->geometry();
        QPoint place = now.topLeft();
        if (const QMenu* const parent = ParentOf(static_cast<QMenu*>(popup))) {
            // Its height is right already
            const QRect card = parent->geometry().adjusted(room, 0, -room, 0);
            const int over = Pixels(3 * Unit(nullptr, popup));
            place.setX(now.center().x() < card.center().x()
                           ? card.left() + over + room - now.width()
                           : card.right() + 1 - over - room);
        } else {
            place += QPoint(popup->layoutDirection() == Qt::RightToLeft ? room : -room,
                            QCursor::pos().y() >= now.bottom() - room ? room : -room);
        }
        popup->move(place);
    }
    return QProxyStyle::eventFilter(object, event);
}

int Style::styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                     QStyleHintReturn* data) const {
    switch (hint) {
    case SH_ComboBox_Popup:
    case SH_ComboBox_UseNativePopup:
    case SH_EtchDisabledText:
    case SH_DitherDisabledText:
    case SH_UnderlineShortcut:
    case SH_DrawMenuBarSeparator:
    case SH_DialogButtonBox_ButtonsHaveIcons:
    case SH_ItemView_ChangeHighlightOnFocus:
    case SH_ScrollView_FrameOnlyAroundContents:
    case SH_TitleBar_NoBorder:
    case SH_Menu_SpaceActivatesItem:
    case SH_ItemView_PaintAlternatingRowColorsForEmptyArea:
    case SH_Slider_PageSetButtons:
    case SH_MessageBox_CenterButtons:
        return 0;
    case SH_ComboBox_ListMouseTracking:
    case SH_Menu_MouseTracking:
    case SH_MenuBar_MouseTracking:
    case SH_Menu_SupportsSections:
    case SH_Menu_Scrollable:
    case SH_ItemView_ShowDecorationSelected:
    case SH_Widget_Animate:
        return 1;
    case SH_ComboBox_PopupFrameStyle:
        return static_cast<int>(QFrame::StyledPanel) | static_cast<int>(QFrame::Plain);
    case SH_Slider_AbsoluteSetButtons:
        return Qt::LeftButton; // As on the home screen
    case SH_DialogButtonLayout:
        return QDialogButtonBox::GnomeLayout; // The main button is at the right end
    case SH_TabBar_Alignment:
        return Qt::AlignLeft;
    case SH_TabBar_ElideMode:
        return Qt::ElideNone;
    case SH_ToolTipLabel_Opacity:
        return 255;
    case SH_Table_GridLineColor:
        return static_cast<int>(look.line.rgba());
    case SH_Menu_SubMenuPopupDelay:
        return 120;
    case SH_LineEdit_PasswordCharacter:
        return 0x2022;
    case SH_FormLayoutLabelAlignment:
        return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter); // As on the other pages
    default:
        return QProxyStyle::styleHint(hint, option, widget, data);
    }
}

int Style::pixelMetric(PixelMetric metric, const QStyleOption* option,
                       const QWidget* widget) const {
    const double unit = Unit(option, widget);
    const auto size = [unit](double pixels) { return Pixels(pixels * unit); };
    switch (metric) {
    // Frames
    case PM_DefaultFrameWidth:
        if (qobject_cast<const QScrollArea*>(widget)) {
            return 0;
        }
        if (IsComboList(widget)) {
            return ShadowOf(widget) + size(5);
        }
        if (qobject_cast<const QAbstractScrollArea*>(widget)) {
            return size(IsSidebar(widget) ? 7 : RING + 4);
        }
        return size(qobject_cast<const QLineEdit*>(widget) ? RING : 1);
    case PM_SpinBoxFrameWidth:
    case PM_ComboBoxFrameWidth:
        return size(RING);
    case PM_ScrollView_ScrollBarSpacing:
        return size(2);
    case PM_ScrollView_ScrollBarOverlap:
        return 0;

    // Buttons
    case PM_ButtonMargin:
        return size(12);
    case PM_ButtonDefaultIndicator:
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical:
        return 0;
    case PM_MenuButtonIndicator:
        return size(16);
    case PM_ButtonIconSize:
    case PM_SmallIconSize:
    case PM_ListViewIconSize:
    case PM_TabBarIconSize:
    case PM_TitleBarButtonIconSize:
    case PM_LineEditIconSize:
        return size(16);
    case PM_LineEditIconMargin:
        return size(8);
    case PM_MessageBoxIconSize:
        return size(46);
    case PM_IndicatorWidth:
        return size(IsInList(widget) ? 17 : 36); // Small boxes instead of switches
    case PM_IndicatorHeight:
        return size(IsInList(widget) ? 17 : 20);
    case PM_ExclusiveIndicatorWidth:
    case PM_ExclusiveIndicatorHeight:
        return size(19);
    case PM_CheckBoxLabelSpacing:
    case PM_RadioButtonLabelSpacing:
        return size(9);

    // Sliders and scroll bars
    case PM_SliderThickness:
    case PM_SliderControlThickness:
    case PM_SliderLength:
        return size(24);
    case PM_SliderTickmarkOffset:
        return 0;
    case PM_ScrollBarExtent:
        return size(13);
    case PM_ScrollBarSliderMin:
        return size(32);

    // Tabs
    case PM_TabBarTabHSpace:
        return size(34);
    case PM_TabBarTabVSpace:
        return size(16);
    case PM_TabBarTabOverlap:
    case PM_TabBarBaseHeight:
    case PM_TabBarBaseOverlap:
    case PM_TabBarTabShiftHorizontal:
    case PM_TabBarTabShiftVertical:
    case PM_TabBar_ScrollButtonOverlap:
        return 0;
    case PM_TabBarScrollButtonWidth:
        return size(28);

    // Menus
    case PM_MenuPanelWidth:
        return ShadowOf(widget);
    case PM_MenuHMargin:
    case PM_MenuVMargin:
        return size(5);
    case PM_MenuDesktopFrameWidth:
        return 0;
    case PM_MenuScrollerHeight:
        return size(20);
    case PM_SubMenuOverlap:
        return 0; // See eventFilter
    case PM_MenuBarPanelWidth:
        return 0;
    case PM_MenuBarItemSpacing:
        return size(1);
    case PM_MenuBarHMargin:
        return size(6);
    case PM_MenuBarVMargin:
        return size(3);
    case PM_ToolTipLabelFrameWidth:
        return ShadowOf(widget) + size(6);

    // Lists
    case PM_FocusFrameHMargin:
        return size(6);
    case PM_FocusFrameVMargin:
        return size(2);
    case PM_TreeViewIndentation:
        return size(22);
    case PM_HeaderMargin:
        return size(8);
    case PM_HeaderMarkSize:
        return size(10);
    case PM_HeaderDefaultSectionSizeVertical:
        return size(32);

    // Pages
    case PM_LayoutLeftMargin:
    case PM_LayoutRightMargin:
        if (widget && qobject_cast<const QGroupBox*>(widget)) {
            return size(IsInGroup(widget) ? 8 : 12);
        }
        return size(!widget || widget->isWindow() ? 14 : 5);
    case PM_LayoutTopMargin:
        if (widget && qobject_cast<const QGroupBox*>(widget)) {
            return size(5);
        }
        return size(!widget || widget->isWindow() ? 14 : 5);
    case PM_LayoutBottomMargin:
        if (widget && qobject_cast<const QGroupBox*>(widget)) {
            return size(9);
        }
        return size(!widget || widget->isWindow() ? 12 : 5);
    case PM_LayoutHorizontalSpacing:
        return size(6);
    case PM_LayoutVerticalSpacing:
        return size(5);
    case PM_SplitterWidth:
        return size(10);
    case PM_DockWidgetSeparatorExtent:
        return size(6);
    case PM_DockWidgetTitleMargin:
        return size(7);
    case PM_DockWidgetTitleBarButtonMargin:
        return size(4);
    default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
}

QSize Style::sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& contents,
                              const QWidget* widget) const {
    const double unit = Unit(option, widget);
    const auto size = [unit](double pixels) { return Pixels(pixels * unit); };
    const int control = size(HEIGHT) + 2 * size(RING);
    switch (type) {
    case CT_PushButton: {
        const auto* const button = qstyleoption_cast<const QStyleOptionButton*>(option);
        if (!button) {
            break;
        }
        if (IsInStatusBar(widget)) {
            return {contents.width() + size(20), contents.height() + size(6)};
        }
        int width = 0;
        int height = 0;
        if (!button->text.isEmpty()) {
            // The letters are bolder than those that Qt has measured
            const QSize text =
                QFontMetrics(Bold(FontOf(widget))).size(Qt::TextShowMnemonic, button->text);
            width = text.width() + size(26);
            height = text.height();
        }
        if (!button->icon.isNull()) {
            width += button->iconSize.width() + size(width > 0 ? 7 : 16);
            height = std::max(height, button->iconSize.height());
        }
        if (button->features & QStyleOptionButton::HasMenu) {
            width += size(16);
        }
        const bool in_row = widget && qobject_cast<const QDialogButtonBox*>(widget->parentWidget());
        const int least = in_row ? size(84) : size(HEIGHT);
        return {std::max(width, least) + 2 * size(RING),
                std::max(control, height + size(10) + 2 * size(RING))};
    }
    case CT_CheckBox:
    case CT_RadioButton: {
        const bool round = type == CT_RadioButton;
        const int mark = proxy()->pixelMetric(
            round ? PM_ExclusiveIndicatorWidth : PM_IndicatorWidth, option, widget);
        const auto* const button = qstyleoption_cast<const QStyleOptionButton*>(option);
        const bool label = button && (!button->text.isEmpty() || !button->icon.isNull());
        if (!label && IsInList(widget)) {
            return {mark + 2 * size(8), size(28)};
        }
        return {contents.width() + mark + size(2 * MARK) + (label ? size(10) : 0),
                std::max(contents.height() + size(6), size(28))};
    }
    case CT_ToolButton: {
        const auto* const button = qstyleoption_cast<const QStyleOptionToolButton*>(option);
        const bool in_tabs = widget && qobject_cast<const QTabBar*>(widget->parentWidget());
        if (in_tabs) {
            return {size(26), size(26)};
        }
        const bool flat = option && option->state & State_AutoRaise;
        const int least = flat ? size(28) : control;
        const int more = size(flat ? 10 : 12) + (flat ? 0 : 2 * size(RING));
        QSize wanted = contents + QSize(more, more);
        if (HasMenuArrow(button)) {
            wanted.rwidth() += size(12);
        }
        const bool text =
            button && button->toolButtonStyle != Qt::ToolButtonIconOnly && !button->text.isEmpty();
        if (text) {
            wanted.rwidth() += size(8);
        }
        if (text && button->toolButtonStyle == Qt::ToolButtonTextUnderIcon) {
            return {std::max(wanted.width(), least), std::max(wanted.height(), least)};
        }
        return {std::max(wanted.width(), least),
                std::clamp(wanted.height(), least, std::max(least, contents.height() + size(12)))};
    }
    case CT_ComboBox:
        return {contents.width() + 2 * size(RING) + size(14 + 24), control};
    case CT_SpinBox:
        return {contents.width() + 2 * size(RING) + size(12 + 24), control};
    case CT_LineEdit: {
        const auto* const frame = qstyleoption_cast<const QStyleOptionFrame*>(option);
        if (!frame || frame->lineWidth <= 0) {
            return contents;
        }
        // Not less than a short name needs
        return {std::max(contents.width() + 2 * size(RING + 7), size(84)),
                std::max(control, contents.height() + 2 * size(RING))};
    }
    case CT_Slider:
        return contents;
    case CT_ProgressBar:
        return {std::max(contents.width(), size(140)), size(24)};
    case CT_GroupBox: {
        const auto* const group = qstyleoption_cast<const QStyleOptionGroupBox*>(option);
        if (!group) {
            break;
        }
        const int text =
            QFontMetrics(Bold(FontOf(widget))).size(Qt::TextShowMnemonic, group->text).width();
        const bool box = group->subControls & SC_GroupBoxCheckBox;
        return {text + size(28) + (box ? size(45) : 0),
                contents.height() + size(group->text.isEmpty() ? 4 : 14)};
    }
    case CT_TabWidget:
        return contents + QSize(0, size(4));
    case CT_TabBarTab: {
        const auto* const tab = qstyleoption_cast<const QStyleOptionTab*>(option);
        if (!tab) {
            break;
        }
        const int text =
            QFontMetrics(Bold(FontOf(widget))).size(Qt::TextShowMnemonic, tab->text).width();
        const int icon = tab->icon.isNull() ? 0 : tab->iconSize.width() + size(6);
        const int buttons =
            std::max(0, tab->leftButtonSize.width()) + std::max(0, tab->rightButtonSize.width());
        const int along = text + icon + buttons + size(buttons > 0 ? 42 : 34);
        const int across = size(28) + 2 * size(RING);
        const bool upright =
            tab->shape == QTabBar::RoundedWest || tab->shape == QTabBar::RoundedEast ||
            tab->shape == QTabBar::TriangularWest || tab->shape == QTabBar::TriangularEast;
        return upright ? QSize(across, along) : QSize(along, across);
    }
    case CT_MenuItem: {
        const auto* const item = qstyleoption_cast<const QStyleOptionMenuItem*>(option);
        if (!item) {
            break;
        }
        const double own = QFontMetrics(item->font).height() / 18.0;
        if (item->menuItemType == QStyleOptionMenuItem::Separator) {
            return {contents.width() + Pixels(40 * own),
                    Pixels((item->text.isEmpty() ? 9 : 27) * own)};
        }
        const bool column = item->menuHasCheckableItems || item->maxIconWidth > 0;
        // Room at the right for the arrow of a submenu, or before the shortcut
        const int width = contents.width() + Pixels((column ? 28 : 12) * own) + Pixels(28 * own);
        return {width, std::max(Pixels(29 * own), contents.height() + Pixels(6 * own))};
    }
    case CT_MenuBarItem:
        return {contents.width() + size(20), contents.height() + size(10)};
    case CT_ItemViewItem: {
        QSize item = QProxyStyle::sizeFromContents(type, option, contents, widget);
        const int least = IsSidebar(widget) ? size(40) : size(28);
        item.setHeight(std::max(item.height(), least));
        return item;
    }
    case CT_HeaderSection: {
        QSize section = QProxyStyle::sizeFromContents(type, option, contents, widget);
        section.setHeight(std::max(section.height(), size(30)));
        section.rwidth() += size(6);
        return section;
    }
    default:
        break;
    }
    return QProxyStyle::sizeFromContents(type, option, contents, widget);
}

QRect Style::subElementRect(SubElement element, const QStyleOption* option,
                            const QWidget* widget) const {
    if (!option) {
        return QProxyStyle::subElementRect(element, option, widget);
    }
    const double unit = Unit(option, widget);
    const auto size = [unit](double pixels) { return Pixels(pixels * unit); };
    const QRect& all = option->rect;
    const auto visual = [&](const QRect& area) { return visualRect(option->direction, all, area); };
    const auto centered = [&](int left, int width, int height) {
        return QRect(all.left() + left, all.top() + (all.height() - height) / 2, width, height);
    };
    switch (element) {
    case SE_CheckBoxIndicator:
    case SE_CheckBoxFocusRect:
    case SE_RadioButtonIndicator:
    case SE_RadioButtonFocusRect: {
        const bool box = element == SE_CheckBoxIndicator || element == SE_CheckBoxFocusRect;
        const int width = proxy()->pixelMetric(box ? PM_IndicatorWidth : PM_ExclusiveIndicatorWidth,
                                               option, widget);
        const int height = proxy()->pixelMetric(
            box ? PM_IndicatorHeight : PM_ExclusiveIndicatorHeight, option, widget);
        const auto* const button = qstyleoption_cast<const QStyleOptionButton*>(option);
        const bool alone = button && button->text.isEmpty() && IsInList(widget);
        return visual(centered(alone ? (all.width() - width) / 2 : size(MARK), width, height));
    }
    case SE_CheckBoxContents:
    case SE_RadioButtonContents: {
        const int width = proxy()->pixelMetric(
            element == SE_CheckBoxContents ? PM_IndicatorWidth : PM_ExclusiveIndicatorWidth, option,
            widget);
        return visual(all.adjusted(size(MARK) + width + size(9), 0, 0, 0));
    }
    case SE_CheckBoxClickRect:
    case SE_RadioButtonClickRect:
        return all;
    case SE_PushButtonContents:
    case SE_PushButtonFocusRect:
    case SE_PushButtonBevel:
        return all;
    case SE_LineEditContents: {
        const auto* const frame = qstyleoption_cast<const QStyleOptionFrame*>(option);
        if (!frame || frame->lineWidth <= 0) {
            break;
        }
        // Qt itself adds two pixels, so that the text starts where that of a combo box does
        return all.adjusted(size(RING + 7), size(RING), -size(RING + 7), -size(RING));
    }
    case SE_ProgressBarGroove:
    case SE_ProgressBarContents:
    case SE_ProgressBarLabel:
        return all;
    case SE_TabWidgetTabPane:
    case SE_TabWidgetTabContents: {
        const auto* const frame = qstyleoption_cast<const QStyleOptionTabWidgetFrame*>(option);
        if (!frame) {
            break;
        }
        const int room = size(4);
        const QSize tabs = frame->tabBarSize;
        const int high = tabs.isEmpty() ? 0 : tabs.height() + room;
        const int wide = tabs.isEmpty() ? 0 : tabs.width() + room;
        switch (frame->shape) {
        case QTabBar::RoundedSouth:
        case QTabBar::TriangularSouth:
            return all.adjusted(0, 0, 0, -high);
        case QTabBar::RoundedWest:
        case QTabBar::TriangularWest:
            return all.adjusted(wide, 0, 0, 0);
        case QTabBar::RoundedEast:
        case QTabBar::TriangularEast:
            return all.adjusted(0, 0, -wide, 0);
        default:
            return all.adjusted(0, high, 0, 0);
        }
    }
    case SE_TabBarTabText:
        return all.adjusted(size(10), 0, -size(10), 0);
    case SE_ShapedFrameContents: {
        const auto* const frame = qstyleoption_cast<const QStyleOptionFrame*>(option);
        if (frame && frame->frameShape == QFrame::StyledPanel) {
            const int width = proxy()->pixelMetric(PM_DefaultFrameWidth, option, widget);
            return all.adjusted(width, width, -width, -width);
        }
        break;
    }
    case SE_HeaderLabel: {
        const int margin = size(10);
        return all.adjusted(margin, 0, -margin, 0);
    }
    case SE_HeaderArrow: {
        const int mark = size(10);
        return visual(
            QRect(all.right() - size(8) - mark, all.top() + (all.height() - mark) / 2, mark, mark));
    }
    case SE_TabBarTearIndicatorLeft:
        return QRect(all.left(), all.top(), size(22), all.height());
    case SE_TabBarTearIndicatorRight:
        return QRect(all.right() + 1 - size(22), all.top(), size(22), all.height());
    case SE_ItemViewItemCheckIndicator:
    case SE_ItemViewItemDecoration:
    case SE_ItemViewItemText:
    default:
        break;
    }
    return QProxyStyle::subElementRect(element, option, widget);
}

QRect Style::subControlRect(ComplexControl control, const QStyleOptionComplex* option,
                            SubControl part, const QWidget* widget) const {
    if (!option) {
        return QProxyStyle::subControlRect(control, option, part, widget);
    }
    const double unit = Unit(option, widget);
    const auto size = [unit](double pixels) { return Pixels(pixels * unit); };
    const QRect& all = option->rect;
    const auto visual = [&](const QRect& area) { return visualRect(option->direction, all, area); };
    const int ring = size(RING);
    switch (control) {
    case CC_ComboBox: {
        const auto* const box = qstyleoption_cast<const QStyleOptionComboBox*>(option);
        const int inner = box && !box->frame ? 0 : ring;
        const int arrow = size(26);
        switch (part) {
        case SC_ComboBoxFrame:
            return all;
        case SC_ComboBoxArrow:
            return visual(QRect(all.right() + 1 - inner - arrow, all.top(), arrow, all.height()));
        case SC_ComboBoxEditField:
            return visual(all.adjusted(inner + size(9), ring, -inner - arrow, -ring));
        case SC_ComboBoxListBoxPopup: {
            // Only asked for when the list is about to open
            auto* const combo = const_cast<QComboBox*>(qobject_cast<const QComboBox*>(widget));
            if (!combo) {
                return all;
            }
            PrepareList(combo);
            QWidget* const list = combo->view()->window();
            list->ensurePolished();
            const int shadow = ShadowOf(list);
            const int frame = proxy()->pixelMetric(PM_DefaultFrameWidth, nullptr, list);
            const int bar = combo->count() > combo->maxVisibleItems()
                                ? proxy()->pixelMetric(PM_ScrollBarExtent, nullptr, combo)
                                : 0;
            const int width = std::max(all.width() - 2 * ring + 2 * shadow,
                                       ListWidth(combo, 0) + 2 * frame + bar + size(4));
            const QRect card(all.left() + ring - shadow, all.top() + ring + shadow - size(3), width,
                             all.height() - 2 * ring - 2 * shadow + size(6));
            return visual(card);
        }
        default:
            break;
        }
        break;
    }
    case CC_SpinBox: {
        const auto* const box = qstyleoption_cast<const QStyleOptionSpinBox*>(option);
        const int inner = box && !box->frame ? 0 : ring;
        const bool buttons = !box || box->buttonSymbols != QAbstractSpinBox::NoButtons;
        const int width = buttons ? size(25) : size(6);
        const int half = all.height() / 2;
        const int left = all.right() + 1 - inner - width;
        switch (part) {
        case SC_SpinBoxFrame:
            return all;
        case SC_SpinBoxUp:
            return buttons ? visual(QRect(left, all.top() + ring, width, half - ring)) : QRect();
        case SC_SpinBoxDown:
            return buttons
                       ? visual(QRect(left, all.top() + half, width, all.height() - half - ring))
                       : QRect();
        case SC_SpinBoxEditField:
            return visual(all.adjusted(inner + size(7), ring, -inner - width, -ring));
        default:
            break;
        }
        break;
    }
    case CC_Slider: {
        const auto* const slider = qstyleoption_cast<const QStyleOptionSlider*>(option);
        if (!slider) {
            break;
        }
        const bool across = slider->orientation == Qt::Horizontal;
        const int thick = std::min(size(24), across ? all.height() : all.width());
        // Beside the marks, if there are some
        const bool before = slider->tickPosition == QSlider::TicksAbove;
        const bool after = slider->tickPosition == QSlider::TicksBelow;
        const int room = (across ? all.height() : all.width()) - thick;
        const int start = before ? room : after ? 0 : room / 2;
        const QRect groove = across ? QRect(all.left(), all.top() + start, all.width(), thick)
                                    : QRect(all.left() + start, all.top(), thick, all.height());
        if (part == SC_SliderGroove) {
            return groove;
        }
        if (part == SC_SliderHandle) {
            const int length = (across ? all.width() : all.height()) - thick;
            const int place =
                sliderPositionFromValue(slider->minimum, slider->maximum, slider->sliderPosition,
                                        length, slider->upsideDown);
            return across ? QRect(groove.left() + place, groove.top(), thick, thick)
                          : QRect(groove.left(), groove.top() + place, thick, thick);
        }
        return all;
    }
    case CC_ScrollBar: {
        const auto* const bar = qstyleoption_cast<const QStyleOptionSlider*>(option);
        if (!bar) {
            break;
        }
        const bool across = bar->orientation == Qt::Horizontal;
        const int end = size(2);
        const int length = (across ? all.width() : all.height()) - 2 * end;
        const qint64 range = static_cast<qint64>(bar->maximum) - bar->minimum;
        int slider = length;
        if (range > 0) {
            slider = static_cast<int>(static_cast<qint64>(bar->pageStep) * length /
                                      std::max<qint64>(1, range + bar->pageStep));
            slider = std::min(length, std::max(slider, size(32)));
        }
        const int start =
            end + sliderPositionFromValue(bar->minimum, bar->maximum, bar->sliderPosition,
                                          length - slider, bar->upsideDown);
        const auto along = [&](int from, int to) {
            return across ? visual(QRect(all.left() + from, all.top(), to - from, all.height()))
                          : QRect(all.left(), all.top() + from, all.width(), to - from);
        };
        switch (part) {
        case SC_ScrollBarSlider:
            return along(start, start + slider);
        case SC_ScrollBarSubPage:
            return along(end, start);
        case SC_ScrollBarAddPage:
            return along(start + slider, end + length);
        case SC_ScrollBarGroove:
            return along(end, end + length);
        default:
            return {}; // No arrows
        }
    }
    case CC_GroupBox: {
        const auto* const group = qstyleoption_cast<const QStyleOptionGroupBox*>(option);
        if (!group) {
            break;
        }
        const bool box = group->subControls & SC_GroupBoxCheckBox;
        const bool title = box || !group->text.isEmpty();
        const bool nested = IsInGroup(widget);
        const int left = size(nested ? 9 : 12), top = size(nested ? 7 : 10);
        const int line = size(20);
        const int mark = box ? proxy()->pixelMetric(PM_IndicatorWidth, option, widget) : 0;
        switch (part) {
        case SC_GroupBoxFrame:
            return all;
        case SC_GroupBoxContents:
            return all.adjusted(0, title ? top + line : size(4), 0, 0);
        case SC_GroupBoxCheckBox:
            return visual(QRect(all.left() + left, all.top() + top, mark, line));
        case SC_GroupBoxLabel: {
            const QFontMetrics metrics(Bold(FontOf(widget)));
            const int start = left + (box ? mark + size(9) : 0);
            const int width = metrics.size(Qt::TextShowMnemonic, group->text).width() + size(2);
            return visual(QRect(all.left() + start, all.top() + top,
                                std::min(width, all.width() - start - left), line));
        }
        default:
            break;
        }
        break;
    }
    case CC_ToolButton: {
        const auto* const button = qstyleoption_cast<const QStyleOptionToolButton*>(option);
        if (!button) {
            break;
        }
        const bool split = button->features & QStyleOptionToolButton::MenuButtonPopup;
        const int arrow = split ? size(20) : 0;
        if (part == SC_ToolButton) {
            return visual(all.adjusted(0, 0, -arrow, 0));
        }
        if (part == SC_ToolButtonMenu) {
            return split ? visual(QRect(all.right() + 1 - arrow, all.top(), arrow, all.height()))
                         : QRect();
        }
        break;
    }
    default:
        break;
    }
    return QProxyStyle::subControlRect(control, option, part, widget);
}

QIcon Style::standardIcon(StandardPixmap standard, const QStyleOption* option,
                          const QWidget* widget) const {
    const QIcon icon = SignIcon(standard);
    return icon.isNull() ? QProxyStyle::standardIcon(standard, option, widget) : icon;
}

QPixmap Style::standardPixmap(StandardPixmap standard, const QStyleOption* option,
                              const QWidget* widget) const {
    const QIcon icon = SignIcon(standard);
    if (icon.isNull()) {
        return QProxyStyle::standardPixmap(standard, option, widget);
    }
    const bool large = standard == SP_MessageBoxInformation || standard == SP_MessageBoxWarning ||
                       standard == SP_MessageBoxCritical || standard == SP_MessageBoxQuestion;
    const int size =
        proxy()->pixelMetric(large ? PM_MessageBoxIconSize : PM_SmallIconSize, option, widget);
    return icon.pixmap(QSize(size, size), widget ? widget->devicePixelRatio() : 1.0);
}

namespace {

/// Brings the font and the colors to where Qt does not: it passes neither of them through widgets
/// with a style sheet. Some keep the mark of one even when it is gone, those that got it from above
/// before they were shown. `above` says whether this has just changed the parent.
void Refresh(QWidget* widget, bool above) {
    const QString own = widget->styleSheet();
    if (!own.isEmpty()) {
        widget->setStyleSheet({});
    }
    bool changed = !own.isEmpty();
    if (widget->testAttribute(Qt::WA_StyleSheet) &&
        !widget->style()->inherits("QStyleSheetStyle")) {
        widget->setAttribute(Qt::WA_StyleSheet, false);
        changed = true;
    }
    // What somebody has set for this widget stays, the rest comes from above again
    if (!widget->testAttribute(Qt::WA_SetPalette)) {
        widget->setPalette({});
    } else if (changed || above) {
        widget->setPalette(widget->palette());
    }
    if (!widget->testAttribute(Qt::WA_SetFont)) {
        widget->setFont({});
    } else if (changed || above) {
        widget->setFont(widget->font());
    }
    const QObjectList children = widget->children();
    for (QObject* const child : children) {
        if (child->isWidgetType()) {
            Refresh(static_cast<QWidget*>(child), changed);
        }
    }
    if (!own.isEmpty()) {
        widget->setStyleSheet(own);
    }
}

/// Gives the font and the palette of the application to all widgets now. Qt would do it later, and
/// a style sheet that comes in between would keep the old ones on them.
void PassOn() {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::ApplicationFontChange);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::ApplicationPaletteChange);
    for (QWidget* const window : QApplication::topLevelWidgets()) {
        if (!window->parentWidget()) {
            Refresh(window, false);
        }
    }
}

} // Anonymous namespace

void UseStyle(const Theme& theme) {
    const Look look = LookOf(theme);
    if (current) {
        current->SetLook(look);
    } else {
        qApp->setStyleSheet({}); // Also takes the style away that Qt puts around ours for it
        style_before = QApplication::style()->name();
        font_before = QApplication::font();
        class_fonts_before.clear();
        for (const char* const name : FONT_CLASSES) {
            if (const QFont font = QApplication::font(name); font != font_before) {
                class_fonts_before.emplace_back(name, font);
            }
        }
        // It would slide with a black frame, because pictures of windows are not translucent
        slides_before = QApplication::isEffectEnabled(Qt::UI_AnimateCombo);
        QApplication::setEffectEnabled(Qt::UI_AnimateCombo, false);
        current = new Style(look);
        QApplication::setStyle(current);
        const double pixels = QFontInfo(font_before).pixelSize();
        QApplication::setFont(Draw::Font(pixels + 1));
    }
    QApplication::setPalette(PaletteOf(look));
    PassOn();
    for (QWidget* const widget : QApplication::allWidgets()) {
        if (auto* const calendar = qobject_cast<QCalendarWidget*>(widget)) {
            ColorWeekend(calendar, look.danger_text);
        }
        widget->update();
    }
}

void LeaveStyle() {
    if (!current) {
        return;
    }
    QStyle* before = QStyleFactory::create(style_before);
    if (!before) {
        before = QStyleFactory::create(QStringLiteral("fusion"));
    }
    QApplication::setStyle(before);
    QApplication::setEffectEnabled(Qt::UI_AnimateCombo, slides_before);
    QApplication::setPalette(QPalette{});
    QApplication::setFont(font_before);
    for (const auto& [name, font] : class_fonts_before) {
        QApplication::setFont(font, name.constData());
    }
    PassOn();
}

const Style* CurrentStyle() {
    return current;
}

} // namespace Fusion::Launcher
