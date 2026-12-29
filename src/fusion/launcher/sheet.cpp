// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractNativeEventFilter>
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLayout>
#include <QListWidget>
#include <QMainWindow>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabBar>
#include <QTabWidget>
#include "fusion/launcher/draw.h"
#include "fusion/launcher/sheet.h"
#include "fusion/launcher/style.h"

#ifdef _WIN32
// Last, its macros get in the way of the headers above
#include <windows.h>
#endif

namespace Fusion::Launcher {

namespace {

/// The name of the list of pages in the settings
constexpr QLatin1String SECTIONS("selectorList");

constexpr int OPEN_MS = 170;
constexpr int CLOSE_MS = 130;
constexpr double DARK = 0.36;      ///< How much darker what lies behind gets
constexpr double DARK_AGAIN = 0.2; ///< The same for a sheet that is there already

void PaintShadow(QPainter& painter, const QRectF& card, double radius) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 10));
    const double depth = radius * 1.1;
    for (double i = depth; i > 0; i -= depth / 9) {
        painter.drawRoundedRect(card.adjusted(-i, -i * 0.6, i, i * 1.3), radius + i, radius + i);
    }
}

const Look& CurrentLook() {
    static const Look none;
    const Style* const style = CurrentStyle();
    return style ? style->GetLook() : none;
}

/// Small steps in both directions, so that nothing is left to see of texts and lines.
QPixmap Blurred(const QPixmap& picture, double dark) {
    if (picture.isNull()) {
        return picture;
    }
    QImage image = picture.toImage();
    image.setDevicePixelRatio(1);
    const QSize full = image.size();
    // Halved again and again, which counts every pixel, and then enlarged in steps again
    constexpr std::array PARTS{2, 4, 8, 16, 32, 16, 8, 4, 2};
    for (const int part : PARTS) {
        image = image.scaled((full / part).expandedTo({1, 1}), Qt::IgnoreAspectRatio,
                             Qt::SmoothTransformation);
    }
    image = image.convertToFormat(QImage::Format_RGB32);
    QPainter painter(&image);
    painter.fillRect(image.rect(), QColor(0, 0, 0, static_cast<int>(dark * 255)));
    painter.end();
    return QPixmap::fromImage(image);
}

/// Plays how a sheet comes and goes, from pictures. The real one lies below it, or is gone.
class Transition final : public QWidget {
public:
    Transition(QWidget* parent, QPixmap before_, QPixmap behind_, QPixmap card_, QRectF place_,
               double radius_, bool opening_, double from_)
        : QWidget(parent), before{std::move(before_)}, behind{std::move(behind_)},
          card{std::move(card_)}, place{place_}, radius{radius_}, opening{opening_}, from{from_} {
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAttribute(Qt::WA_NativeWindow,
                     parent->testAttribute(Qt::WA_NativeWindow) || HasNativeChild(parent));
        setGeometry(parent->rect());
        clock.start();
        timer.setInterval(8);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (clock.elapsed() >= (opening ? OPEN_MS : CLOSE_MS)) {
                timer.stop();
                hide();
                deleteLater();
            } else {
                update();
            }
        });
        timer.start();
        show();
        raise();
    }

    static bool HasNativeChild(const QWidget* parent) {
        return std::ranges::any_of(parent->children(), [](const QObject* child) {
            const auto* const widget = qobject_cast<const QWidget*>(child);
            return widget && !widget->isWindow() && widget->testAttribute(Qt::WA_NativeWindow);
        });
    }

    /// 0: nothing of the sheet, 1: all of it.
    double Shown() const {
        const double t = std::clamp(
            static_cast<double>(clock.elapsed()) / (opening ? OPEN_MS : CLOSE_MS), 0.0, 1.0);
        const double eased = 1 - std::pow(1 - t, 3);
        return opening ? from + (1 - from) * eased : from * (1 - eased);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const double shown = Shown();
        painter.drawPixmap(rect(), before);
        painter.setOpacity(shown);
        painter.drawPixmap(rect(), behind);
        const double size = 0.94 + 0.06 * shown;
        const QPointF middle = place.center();
        painter.translate(middle.x(), middle.y() + place.height() * 0.02 * (1 - shown));
        painter.scale(size, size);
        painter.translate(-middle);
        PaintShadow(painter, place, radius);
        painter.drawPixmap(place, card, QRectF(card.rect()));
    }

private:
    QPixmap before, behind, card;
    QRectF place;
    double radius;
    bool opening;
    double from;
    QElapsedTimer clock;
    QTimer timer;
};

QPointer<Transition> transition;

#ifdef _WIN32
/// Qt switches the main window off while a game is covered. Its title bar and its border have to go
/// on working. Everything else in it is under the sheet, and Qt keeps keys away from it.
class TitleBar final : public QAbstractNativeEventFilter {
public:
    explicit TitleBar(QMainWindow& main_)
        : main{main_}, window{reinterpret_cast<HWND>(main_.winId())} {
        EnableWindow(window, TRUE);
        qApp->installNativeEventFilter(this);
    }
    ~TitleBar() override {
        qApp->removeNativeEventFilter(this);
    }

    Q_DISABLE_COPY_MOVE(TitleBar)

    bool nativeEventFilter(const QByteArray&, void* message, qintptr* result) override {
        const MSG& msg = *static_cast<const MSG*>(message);
        if (msg.hwnd != window) {
            return false;
        }
        if (msg.message == WM_MOUSEACTIVATE && LOWORD(msg.lParam) != HTCLIENT && IsInFront()) {
            // Otherwise the window becomes the active one, Qt gives that back to the sheet at
            // once, and the click on a button is lost
            if (result) {
                *result = MA_NOACTIVATE;
            }
            return true;
        }
        if (msg.message == WM_CLOSE) {
            // Qt would drop it. The main window closes what is open first
            QTimer::singleShot(0, &main, [window_ = &main] { window_->close(); });
            if (result) { // Other programs post it, and then there is none
                *result = 0;
            }
            return true;
        }
        return false;
    }

private:
    static bool IsInFront() {
        DWORD process = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &process);
        return process == GetCurrentProcessId();
    }

    QMainWindow& main;
    const HWND window;
};
#endif

/// The cross of a card, or the arrow of a page.
class CloseButton final : public QAbstractButton {
public:
    CloseButton(QWidget* parent, Draw::Glyph glyph_) : QAbstractButton(parent), glyph{glyph_} {
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setToolTip(glyph == Draw::Glyph::Close ? Sheet::tr("Close") : Sheet::tr("Back"));
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look& look = CurrentLook();
        QColor round = look.text;
        round.setAlpha(isDown() ? 60 : underMouse() ? 36 : 16);
        painter.setPen(Qt::NoPen);
        painter.setBrush(round);
        const QRectF circle = QRectF(rect()).adjusted(1, 1, -1, -1);
        painter.drawEllipse(circle);
        const double inset = circle.width() * 0.27;
        Draw::Symbol(painter, glyph, circle.adjusted(inset, inset, -inset, -inset), look.text);
    }

private:
    Draw::Glyph glyph;
};

QPushButton* DefaultButton(const QWidget* dialog) {
    for (QPushButton* button : dialog->findChildren<QPushButton*>()) {
        if (button->isDefault() && button->isVisibleTo(dialog) && button->isEnabled()) {
            return button;
        }
    }
    return nullptr;
}

} // Anonymous namespace

/// What is painted around the dialog.
class Sheet::Card final : public QWidget {
public:
    explicit Card(Sheet* parent) : QWidget(parent), sheet{*parent} {
        close = new CloseButton(this, sheet.shape == Popups::Shape::Page ? Draw::Glyph::Left
                                                                         : Draw::Glyph::Close);
        connect(close, &QAbstractButton::clicked, parent, &Sheet::GoBack);
    }

    double HeaderHeight() const {
        if (sheet.dialog && sheet.dialog->windowTitle().isEmpty() && close->isHidden()) {
            return Pad();
        }
        return fontMetrics().height() * (sheet.shape == Popups::Shape::Page ? 2.9 : 2.7);
    }
    int Pad() const {
        return static_cast<int>(std::lround(fontMetrics().height() * 1.05));
    }

    CloseButton* close;

protected:
    void resizeEvent(QResizeEvent*) override {
        const int size = static_cast<int>(std::lround(fontMetrics().height() * 1.75));
        const int top = static_cast<int>(std::lround((HeaderHeight() - size) / 2)) + 2;
        close->setGeometry(sheet.shape == Popups::Shape::Page ? Pad() : width() - Pad() - size + 4,
                           top, size, size);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look& look = CurrentLook();
        const double radius = Radius();
        Draw::Panel(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, look.card,
                    look.line, 1);
        const double text = fontMetrics().height();
        const bool page = sheet.shape == Popups::Shape::Page;
        const QFont font = TitleFont();
        QRectF place(Pad(), 2, width() - 2 * Pad(), HeaderHeight());
        if (page) {
            place.setLeft(close->geometry().right() + text * 0.7);
        } else if (close->isVisible()) {
            place.setRight(close->x() - text * 0.5);
        }
        Draw::Text(painter, sheet.dialog ? sheet.dialog->windowTitle() : QString{}, place, font,
                   look.text);
    }

public:
    double Radius() const {
        return fontMetrics().height() * 1.0;
    }
    QFont TitleFont() const {
        const double size = sheet.shape == Popups::Shape::Page ? 1.5 : 1.22;
        return Draw::Font(QFontInfo(font()).pixelSize() * size, Draw::Weight::Heavy);
    }
    /// The width of the dialog that the title above it needs.
    int TitleWidth() const {
        if (!sheet.dialog) {
            return 0;
        }
        const double text =
            QFontMetricsF(TitleFont()).horizontalAdvance(sheet.dialog->windowTitle());
        const int button = close->isHidden() ? 0 : fontMetrics().height() * 9 / 4;
        return static_cast<int>(std::ceil(text)) + 4 + button;
    }

private:
    const Sheet& sheet;
};

Sheet::Sheet(QMainWindow* main_, QDialog* dialog_, Popups::Shape shape_, bool over_game_)
    : QWidget(main_), main{main_}, dialog{dialog_}, shape{shape_}, over_game{over_game_},
      parent_before{dialog_->parentWidget()}, flags_before{dialog_->windowFlags()} {
    if (over_game) {
        setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
    } else {
        setWindowFlags(Qt::SubWindow); // Keeps the keyboard focus inside
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAttribute(Qt::WA_NativeWindow, Transition::HasNativeChild(main));
    }
    hide();
    setFocusPolicy(Qt::NoFocus);
    focus_before = QApplication::focusWidget(); // Some dialogs take it as soon as they move here
    if (dialog->testAttribute(Qt::WA_Resized)) {
        size_before = dialog->size();
    }

    card = new Card(this);
    // Dialogs that must be answered have no button to close them
    card->close->setVisible(flags_before & Qt::WindowCloseButtonHint);
    area = new QScrollArea(card);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setFocusPolicy(Qt::NoFocus);
    area->viewport()->setAutoFillBackground(false);
    // Once a game has run, new widgets of the main window get a window of the system. For a dialog
    // in Exec() that would be a modal one, which keeps the mouse and the keys away from the main
    // window.
    dialog->setAttribute(Qt::WA_NativeWindow, false);
    const bool was_filled = dialog->autoFillBackground();
    first_focus = dialog->focusWidget(); // Gets lost on the way
    area->setWidget(dialog);             // Shows it, too
    dialog->hide();
    dialog->setAutoFillBackground(was_filled); // The area has switched it on
    dialog->setAttribute(Qt::WA_Moved);        // Otherwise it goes to the middle of the screen
    if (QLayout* const layout = dialog->layout()) {
        margins_before = layout->contentsMargins();
        layout->setContentsMargins({});
    }
    dialog->installEventFilter(this);
    main->installEventFilter(this);

    place_timer.setSingleShot(true);
    connect(&place_timer, &QTimer::timeout, this, &Sheet::Place);
    connect(qApp, &QApplication::focusChanged, this,
            [this](const QWidget*, const QWidget* now) { KeepDefault(now); });
}

Sheet::~Sheet() {
    if (dialog) {
        Release();
    }
}

void Sheet::Release() {
    main->removeEventFilter(this);
    if (!dialog) {
        return;
    }
    dialog->removeEventFilter(this);
    area->takeWidget();
    if (QLayout* const layout = dialog->layout()) {
        layout->setContentsMargins(margins_before);
    }
    dialog->setParent(parent_before, flags_before);
    dialog->setAttribute(Qt::WA_Moved, false);
    dialog->setAttribute(Qt::WA_Resized, false);
    if (!size_before.isEmpty()) {
        dialog->resize(size_before);
    }
    dialog = nullptr;
}

bool Sheet::eventFilter(QObject* watched, QEvent* event) {
    if (watched == main) {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Move ||
            event->type() == QEvent::WindowStateChange) {
            // After the main window has laid itself out
            QTimer::singleShot(0, this, &Sheet::FollowMain);
        }
        return false;
    }
    switch (event->type()) {
    case QEvent::ShowToParent:
        Open();
        break;
    case QEvent::HideToParent:
        Close();
        break;
    case QEvent::WindowTitleChange:
        card->update();
        [[fallthrough]];
    case QEvent::LayoutRequest:
        if (open) {
            place_timer.start(0);
        }
        break;
    default:
        break;
    }
    return false;
}

double Sheet::ScaleOf(const QWidget& window) {
    return std::clamp(std::min(window.width() / 1280.0, window.height() / 720.0), 0.9, 1.6);
}

double Sheet::Scale() const {
    const double fits = std::min(main->width() / 1280.0, main->height() / 720.0);
    return shape == Popups::Shape::Page ? ScaleOf(*main) : std::clamp(fits * 1.15, 1.0, 1.8);
}

QSize Sheet::WantedSize(int available_width) const {
    QSize size = dialog->sizeHint().expandedTo(dialog->minimumSizeHint());
    // The size that the dialog was designed for matters only if it has something to fill it with
    QSize designed = size_before * Scale();
    if (const auto parts = dialog->findChildren<QAbstractScrollArea*>();
        size_before.isEmpty() || std::ranges::none_of(parts, [this](const auto* part) {
            return part->isVisibleTo(dialog);
        })) {
        designed.setHeight(0);
    }
    size = size.expandedTo(designed);
    const int text = card->fontMetrics().height();
    size = size.expandedTo(QSize(text * 21, 0)).expandedTo(dialog->minimumSize());
    const int title = card->TitleWidth();
    size = size.boundedTo(dialog->maximumSize());
    size.setWidth(std::min(std::max(size.width(), title), available_width));
    if (const QLayout* const layout = dialog->layout(); layout && layout->hasHeightForWidth()) {
        size.setHeight(std::max(layout->totalHeightForWidth(size.width()), designed.height()));
    }
    return size;
}

void Sheet::SetTextSize() {
    const double pixels = QFontInfo(QApplication::font()).pixelSize() * Scale() * fit;
    const int size = static_cast<int>(std::lround(pixels));
    if (card->font().pixelSize() == size) {
        return;
    }
    QFont font = QApplication::font();
    font.setPixelSize(size);
    card->setFont(font);
    // Combo boxes remember the smallest size that they had with the old font
    for (QComboBox* const box : dialog->findChildren<QComboBox*>()) {
        QEvent change(QEvent::StyleChange);
        QCoreApplication::sendEvent(box, &change);
    }
    // Pages that cannot be seen would keep the sizes that they had with the old font
    const auto forget = [this] {
        for (QLayout* const layout : dialog->findChildren<QLayout*>()) {
            layout->invalidate();
        }
    };
    forget();
    // The width of some areas follows what is in them
    for (QScrollArea* const inner : dialog->findChildren<QScrollArea*>()) {
        if (inner->widget()) {
            QEvent request(QEvent::LayoutRequest);
            QCoreApplication::sendEvent(inner->widget(), &request);
        }
    }
    forget();
}

int Sheet::Margin() const {
    return static_cast<int>(std::lround(card->Pad() * 1.2));
}

QSize Sheet::Room() const {
    const int around = 2 * Margin(), pad = card->Pad();
    return size() - QSize(around + 2 * pad, around + static_cast<int>(card->HeaderHeight()) + pad);
}

void Sheet::Place() {
    if (!dialog) {
        return;
    }
    SetTextSize();
    // Smaller text is better than buttons that are out of sight
    constexpr double SMALLEST = 0.75;
    for (int i = 0; i < 3 && fit > SMALLEST; ++i) {
        QSize needed = dialog->minimumSizeHint();
        // The pages of some tabs may be narrower than all that is on them, and then scroll sideways
        for (const QTabWidget* const tabs : dialog->findChildren<QTabWidget*>()) {
            if (tabs->isVisibleTo(dialog) && tabs->minimumWidth() > 0) {
                needed.rwidth() +=
                    std::max(0, tabs->minimumSizeHint().width() - tabs->minimumWidth());
            }
        }
        QSize there = Room();
        if (const QLayout* const layout = dialog->layout(); layout && layout->hasHeightForWidth()) {
            // Texts of more than one line. The area gives the dialog this height
            const int width =
                shape == Popups::Shape::Page ? there.width() : WantedSize(there.width()).width();
            needed.setHeight(std::max(needed.height(), layout->totalHeightForWidth(width)));
        }
        if (needed.height() > there.height()) {
            there.rwidth() -= area->verticalScrollBar()->sizeHint().width();
        }
        const double part = std::min(there.width() / std::max(1.0, needed.width() * 1.0),
                                     there.height() / std::max(1.0, needed.height() * 1.0));
        if (part >= 1) {
            break;
        }
        fit = std::max(SMALLEST, fit * part);
        SetTextSize();
    }
    const int header = static_cast<int>(card->HeaderHeight()), pad = card->Pad();
    const QSize room = Room();
    QSize inner = room;
    if (shape != Popups::Shape::Page) {
        inner = WantedSize(room.width());
        // A bar that is not needed would make the dialog narrower, and with that higher
        area->setVerticalScrollBarPolicy(inner.height() > room.height() ? Qt::ScrollBarAsNeeded
                                                                        : Qt::ScrollBarAlwaysOff);
        if (inner.height() > room.height()) {
            inner.setHeight(room.height());
            inner.setWidth(std::min(room.width(),
                                    inner.width() + area->verticalScrollBar()->sizeHint().width()));
        }
    }
    const QSize outer = inner + QSize(2 * pad, header + pad);
    card->setGeometry(
        QRect(QPoint((width() - outer.width()) / 2, (height() - outer.height()) / 2), outer));
    area->setGeometry(pad, header, inner.width(), inner.height());
    update();
}

QPixmap Sheet::Below() const {
    const double ratio = main->devicePixelRatioF();
    QPixmap picture(size() * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(CurrentLook().card);
    // The sheet below this one covers everything else
    const auto& children = main->children();
    const Sheet* below = nullptr;
    for (const QObject* child : children) {
        const auto* const sheet = qobject_cast<const Sheet*>(child);
        if (sheet == this) {
            break;
        }
        if (sheet && sheet->open && !sheet->over_game) {
            below = sheet;
        }
    }
    if (below) {
        const_cast<Sheet*>(below)->render(&picture);
        return picture;
    }
    QPainter painter(&picture);
    for (QObject* child : children) {
        auto* const widget = qobject_cast<QWidget*>(child);
        if (widget && !widget->isWindow() && widget->isVisible() && !qobject_cast<Sheet*>(widget) &&
            widget != transition) {
            widget->render(&painter, widget->pos());
        }
    }
    return picture;
}

bool Sheet::IsFirst() const {
    const auto sheets = main->findChildren<Sheet*>(QString{}, Qt::FindDirectChildrenOnly);
    // They are in the order in which they were made, which is the one in which they open
    const auto first = std::ranges::find_if(
        sheets, [this](const Sheet* sheet) { return sheet == this || sheet->open; });
    return first == sheets.end() || *first == this;
}

void Sheet::MakeBackdrop() {
    if (over_game) {
        return;
    }
    before = Below();
    behind = Blurred(before, IsFirst() ? DARK : DARK_AGAIN);
    update();
}

void Sheet::FollowMain() {
    if (!open) {
        return;
    }
    if (over_game) {
        const QRect place(main->mapToGlobal(QPoint(0, 0)), main->size());
        if (place.size() != size()) {
            fit = 1;
        }
        setGeometry(place);
    } else if (size() != main->size()) {
        // First those behind this one, which are in the picture that it takes
        const QObjectList children = main->children();
        for (QObject* const child : children) {
            if (child == this) {
                break;
            }
            if (auto* const sheet = qobject_cast<Sheet*>(child)) {
                sheet->FollowMain();
            }
        }
        fit = 1;
        setGeometry(main->rect());
        MakeBackdrop();
    }
}

QPixmap Sheet::Picture() const {
    const double ratio = devicePixelRatioF();
    QPixmap picture(card->size() * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    card->render(&picture, {}, {}, DrawChildren);
    if (dialog && !dialog->isVisible()) {
        // It is hidden already, but can still be painted
        QPainter painter(&picture);
        painter.setClipRect(area->geometry());
        dialog->render(&painter, area->pos() + dialog->pos(), {}, DrawChildren);
    }
    return picture;
}

void Sheet::Open() {
    if (open || !dialog) {
        return;
    }
    if (QWidget* const now = QApplication::focusWidget(); now && !isAncestorOf(now)) {
        focus_before = now;
    }
    fit = 1;
    const double from = transition ? transition->Shown() : 0;
    delete transition;
    open = true;
    if (over_game) {
        setGeometry(QRect(main->mapToGlobal(QPoint(0, 0)), main->size()));
        setWindowModality(Qt::ApplicationModal);
    } else {
        setGeometry(main->rect());
        raise();
        MakeBackdrop();
    }
    card->ensurePolished();
    // The font of the card decides how large the dialog is
    Place();
    Place();
    show();
    raise();
    if (over_game) {
        activateWindow();
#ifdef _WIN32
        title_bar = std::make_unique<TitleBar>(*main);
#endif
    }
    if (!main_button) {
        main_button = DefaultButton(dialog);
    }
    TakeFocus(Qt::OtherFocusReason);
    KeepDefault(QApplication::focusWidget());
    // Dialogs settle on their size once they are shown
    for (int i = 0; i < 3; ++i) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        Place();
    }
    if (!over_game && main->isVisible() && !main->isMinimized()) {
        transition = new Transition(main, before, behind, Picture(), card->geometry(),
                                    card->Radius(), true, from);
    }
    emit Opened();
}

void Sheet::KeepDefault(const QWidget* focus) {
    if (!open || !dialog || !main_button) {
        return;
    }
    // A push button takes the Return key as long as it has the focus. Only a dialog with a window
    // of its own gives it back to the main button.
    const auto* const button = qobject_cast<const QPushButton*>(focus);
    const bool taken =
        button && button != main_button && button->autoDefault() && dialog->isAncestorOf(button);
    if (main_button->isDefault() == taken) {
        main_button->setDefault(!taken);
    }
}

void Sheet::Close() {
    if (!open) {
        return;
    }
    open = false;
    title_bar.reset();
    const double from = transition ? transition->Shown() : 1;
    delete transition;
    if (!over_game && isVisible() && !main->isMinimized() && !QApplication::closingDown()) {
        const QPixmap picture = Picture();
        hide();
        transition = new Transition(main, before, behind, picture, card->geometry(), card->Radius(),
                                    false, from);
    } else {
        hide();
    }
    before = behind = {};
    emit Closed();
    if (focus_before && focus_before->isVisible()) {
        focus_before->setFocus(Qt::OtherFocusReason);
    }
}

void Sheet::TakeFocus(Qt::FocusReason reason) {
    if (!dialog) {
        return;
    }
    QWidget* const now = QApplication::focusWidget();
    if (now && isAncestorOf(now)) {
        return;
    }
    QWidget* target = dialog->focusWidget() ? dialog->focusWidget() : first_focus.data();
    if (!target || target == dialog || !target->isVisibleTo(this) || !target->isEnabled()) {
        target = nullptr;
        for (QWidget* next = dialog->nextInFocusChain(); next != dialog;
             next = next->nextInFocusChain()) {
            if (dialog->isAncestorOf(next) && (next->focusPolicy() & Qt::TabFocus) &&
                next->isEnabled() && next->isVisibleTo(this)) {
                target = next;
                break;
            }
        }
    }
    if (!target) {
        target = DefaultButton(dialog);
    }
    if (!target) {
        dialog->setFocusPolicy(Qt::StrongFocus);
        target = dialog;
    }
    target->setFocus(reason);
}

bool Sheet::PressMnemonic(int key) {
    if (!dialog) {
        return false;
    }
    const QKeySequence wanted(Qt::ALT | static_cast<Qt::Key>(key));
    for (QAbstractButton* button : dialog->findChildren<QAbstractButton*>()) {
        if (button->isVisible() && button->isEnabled() &&
            QKeySequence::mnemonic(button->text()) == wanted) {
            button->setFocus(Qt::ShortcutFocusReason);
            button->animateClick();
            return true;
        }
    }
    return false;
}

void Sheet::GoBack() {
    if (!dialog) {
        return;
    }
    bool stepped = false;
    if (dialog->property("steps_back").toBool()) {
        QMetaObject::invokeMethod(dialog, "StepBack", Q_RETURN_ARG(bool, stepped));
    }
    if (!stepped) {
        dialog->close();
    }
}

std::vector<QWidget*> Sheet::Targets(const QWidget* from) const {
    std::vector<QWidget*> widgets;
    for (QWidget* widget : dialog->findChildren<QWidget*>()) {
        if (widget != from && (widget->focusPolicy() & Qt::TabFocus) && widget->isEnabled() &&
            widget->isVisibleTo(this) && !widget->focusProxy() && !widget->isAncestorOf(from) &&
            !from->isAncestorOf(widget) && !widget->size().isEmpty() &&
            !qobject_cast<QScrollArea*>(widget)) {
            widgets.push_back(widget);
        }
    }
    return widgets;
}

QWidget* Sheet::Next(QWidget* from, Gamepad::Button direction) const {
    const auto area_of = [this](const QWidget* widget) -> const QScrollArea* {
        for (const QWidget* up = widget->parentWidget(); up && up != this;
             up = up->parentWidget()) {
            if (const auto* const scroll = qobject_cast<const QScrollArea*>(up)) {
                return scroll;
            }
        }
        return nullptr;
    };
    const auto place = [this](const QWidget* widget) {
        QRectF rect(QPointF(widget->mapTo(this, QPoint(0, 0))), QSizeF(widget->size()));
        if (qobject_cast<const QTabBar*>(widget) && widget->parentWidget()) {
            rect.setWidth(widget->parentWidget()->width()); // It is above all of the page
        }
        return rect;
    };
    const bool vertical = direction == Gamepad::Button::Up || direction == Gamepad::Button::Down;
    const bool forward = direction == Gamepad::Button::Down || direction == Gamepad::Button::Right;
    const auto along = [vertical](const QRectF& rect) {
        return vertical ? std::pair(rect.top(), rect.bottom())
                        : std::pair(rect.left(), rect.right());
    };
    const auto across = [vertical](const QRectF& rect) {
        return vertical ? std::pair(rect.left(), rect.right())
                        : std::pair(rect.top(), rect.bottom());
    };

    QWidget* best = nullptr;
    double best_cost = std::numeric_limits<double>::max();
    const auto consider = [&](QWidget* widget, const QRectF& start, const QRectF& rect) {
        const auto [here_first, here_last] = along(start);
        const auto [there_first, there_last] = along(rect);
        const double distance = forward ? there_first - here_last : here_first - there_last;
        const double middle = (there_first + there_last - here_first - here_last) / 2;
        if ((forward ? middle : -middle) <= 1 ||
            distance < -std::min(start.height(), rect.height()) / 2) {
            return;
        }
        const auto [side_first, side_last] = across(start);
        const auto [other_first, other_last] = across(rect);
        const double beside = std::max({0.0, other_first - side_last, side_first - other_last});
        const double cost = std::max(0.0, distance) + beside * (vertical ? 2.5 : 4.0) +
                            std::min(20.0, std::abs(other_first - side_first) * 0.05);
        if (cost < best_cost) {
            best_cost = cost;
            best = widget;
        }
    };

    const std::vector<QWidget*> widgets = Targets(from);
    // First on the page that scrolls, also to what cannot be seen yet, and then away from it to
    // what can be seen
    const QScrollArea* scroll = area_of(from);
    QRectF start = place(from);
    while (true) {
        for (QWidget* widget : widgets) {
            const QScrollArea* its = area_of(widget);
            if (its == scroll) {
                consider(widget, start, place(widget));
                continue;
            }
            QRectF rect = place(widget);
            while (its && its != scroll) {
                rect &= place(its->viewport());
                its = area_of(its);
            }
            if (its == scroll && rect.width() > 4 && rect.height() > 4) {
                consider(widget, start, rect);
            }
        }
        if (best || !scroll) {
            return best;
        }
        start &= place(scroll->viewport());
        if (start.isEmpty()) {
            start = place(scroll->viewport());
        }
        scroll = area_of(scroll);
    }
}

void Sheet::Focus(QWidget* widget) {
    widget->setFocus(Qt::TabFocusReason);
    for (QWidget* up = widget->parentWidget(); up && up != this; up = up->parentWidget()) {
        if (auto* const scroll = qobject_cast<QScrollArea*>(up)) {
            const int margin = fontMetrics().height() * 2;
            scroll->ensureWidgetVisible(widget, margin, margin);
        }
    }
}

QWidget* Sheet::NextField(QWidget* from, Gamepad::Button direction) const {
    // Left and right change what is in a field, so that up and down have to lead to the fields
    // beside it, too: line by line, as one reads
    const auto is_field = [](const QWidget* widget) {
        return qobject_cast<const QAbstractSpinBox*>(widget) ||
               qobject_cast<const QComboBox*>(widget) ||
               qobject_cast<const QAbstractSlider*>(widget);
    };
    const auto beside = [&](QWidget* widget, Gamepad::Button side) -> QWidget* {
        const QRect here(widget->mapTo(this, QPoint(0, 0)), widget->size());
        QWidget* nearest = nullptr;
        int least = std::numeric_limits<int>::max();
        for (QWidget* const other : Targets(widget)) {
            const QPoint middle = other->mapTo(this, other->rect().center());
            const int distance = side == Gamepad::Button::Right ? middle.x() - here.right()
                                                                : here.left() - middle.x();
            if (middle.y() > here.top() && middle.y() < here.bottom() && distance > 0 &&
                distance < least) {
                least = distance;
                nearest = other;
            }
        }
        return nearest && is_field(nearest) ? nearest : nullptr;
    };
    if (!is_field(from)) {
        return Next(from, direction);
    }
    using enum Gamepad::Button;
    const bool down = direction == Down;
    if (QWidget* const next = beside(from, down ? Right : Left)) {
        return next;
    }
    constexpr int MOST = 12; // In a line
    if (down) {
        QWidget* first = from;
        for (int i = 0; i < MOST; ++i) {
            QWidget* const next = beside(first, Left);
            if (!next) {
                break;
            }
            first = next;
        }
        if (QWidget* const next = Next(first, Down)) {
            return next;
        }
        return Next(from, Right); // Perhaps the button that ends the last line
    }
    QWidget* last = Next(from, Up);
    for (int i = 0; last && is_field(last) && i < MOST; ++i) {
        QWidget* const next = beside(last, Right);
        if (!next) {
            break;
        }
        last = next;
    }
    return last;
}

void Sheet::HandleButton(Gamepad::Button button) {
    if (!dialog) {
        return;
    }
    QWidget* const focus = QApplication::focusWidget();
    // As after the Tab key: from now on it can be seen where the focus is
    if (!window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
        window()->setAttribute(Qt::WA_KeyboardFocusChange);
        if (focus) {
            focus->update();
        }
    }
    if (!focus || !isAncestorOf(focus)) {
        TakeFocus(Qt::TabFocusReason);
        return;
    }
    const auto press = [focus](Qt::Key key) {
        for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, key, Qt::NoModifier);
            QCoreApplication::sendEvent(focus, &event);
        }
    };
    using enum Gamepad::Button;
    switch (button) {
    case Up:
    case Down: {
        if (auto* const list = qobject_cast<QAbstractItemView*>(focus)) {
            const QModelIndex row = list->currentIndex();
            press(button == Up ? Qt::Key_Up : Qt::Key_Down);
            if (list->currentIndex() != row) {
                break;
            }
        }
        if (QWidget* const next = NextField(focus, button)) {
            Focus(next);
        } else {
            for (QWidget* up = focus->parentWidget(); up && up != this; up = up->parentWidget()) {
                if (auto* const scroll = qobject_cast<QScrollArea*>(up)) {
                    QScrollBar* const bar = scroll->verticalScrollBar();
                    bar->setValue(bar->value() + (button == Up ? -1 : 1) * bar->singleStep() * 3);
                }
            }
        }
        break;
    }
    case Left:
    case Right: {
        const auto key = button == Left ? Qt::Key_Left : Qt::Key_Right;
        if (auto* const slider = qobject_cast<QAbstractSlider*>(focus)) {
            slider->triggerAction((button == Right) != slider->invertedAppearance()
                                      ? QAbstractSlider::SliderSingleStepAdd
                                      : QAbstractSlider::SliderSingleStepSub);
        } else if (auto* const spin = qobject_cast<QAbstractSpinBox*>(focus)) {
            button == Left ? spin->stepDown() : spin->stepUp();
        } else if (qobject_cast<QComboBox*>(focus)) {
            press(button == Left ? Qt::Key_Up : Qt::Key_Down);
        } else if (auto* const tabs = qobject_cast<QTabBar*>(focus);
                   tabs && (button == Right || tabs->currentIndex() > 0)) {
            press(key);
        } else if (QWidget* const next = Next(focus, button)) {
            Focus(next);
        }
        break;
    }
    case Confirm:
        if (auto* const combo = qobject_cast<QComboBox*>(focus)) {
            combo->showPopup();
        } else if (auto* const clicked = qobject_cast<QAbstractButton*>(focus)) {
            clicked->animateClick();
        } else if (auto* const list = qobject_cast<QAbstractItemView*>(focus)) {
            const QModelIndex index = list->currentIndex();
            if (list->objectName() == SECTIONS) {
                if (QWidget* const next = Next(focus, Right)) {
                    Focus(next);
                }
            } else if (index.flags() & Qt::ItemIsUserCheckable) {
                press(Qt::Key_Space);
            } else if (index.isValid()) {
                emit list->doubleClicked(index);
            }
        } else if (qobject_cast<QTabBar*>(focus)) {
            if (QWidget* const next = Next(focus, Down)) {
                Focus(next);
            }
        } else if (!qobject_cast<QAbstractSlider*>(focus) &&
                   !qobject_cast<QAbstractSpinBox*>(focus)) {
            press(Qt::Key_Return);
        }
        break;
    case Back:
        GoBack();
        break;
    case PageLeft:
    case PageRight: {
        const int step = button == PageLeft ? -1 : 1;
        for (QTabWidget* tabs : dialog->findChildren<QTabWidget*>()) {
            if (!tabs->isVisible()) {
                continue;
            }
            const int next = tabs->currentIndex() + step;
            if (next >= 0 && next < tabs->count()) {
                tabs->setCurrentIndex(next);
            } else if (auto* const sections = dialog->findChild<QListWidget*>(SECTIONS)) {
                const int count = sections->count();
                sections->setCurrentRow((sections->currentRow() + step + count) % count);
                tabs->setCurrentIndex(step > 0 ? 0 : tabs->count() - 1);
            }
            if (!focus->isVisible() || !QApplication::focusWidget()) {
                tabs->tabBar()->setFocus(Qt::TabFocusReason);
            }
            break;
        }
        break;
    }
    default:
        break;
    }
}

void Sheet::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    if (over_game) {
        const double dark = IsFirst() ? DARK : DARK_AGAIN;
        painter.fillRect(rect(), QColor(0, 0, 0, static_cast<int>(dark * 255)));
    } else if (behind.isNull()) {
        painter.fillRect(rect(), Qt::black);
    } else {
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(rect(), behind);
    }
    PaintShadow(painter, card->geometry(), card->Radius());
}

void Sheet::resizeEvent(QResizeEvent*) {
    if (open) {
        Place();
    }
}

void Sheet::keyPressEvent(QKeyEvent* event) {
    // Nothing goes on to the main window
    event->accept();
}

void Sheet::changeEvent(QEvent* event) {
    if (event->type() == QEvent::StyleChange && open) {
        place_timer.start(0);
    }
    QWidget::changeEvent(event);
}

void Sheet::closeEvent(QCloseEvent* event) {
    // Alt+F4 over a game: what counts is the dialog, which may want an answer first
    if (dialog) {
        dialog->close();
    }
    event->setAccepted(!open);
}

} // namespace Fusion::Launcher
