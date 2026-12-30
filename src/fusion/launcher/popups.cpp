// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>
#include <QApplication>
#include <QCloseEvent>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPainter>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>
#include "fusion/launcher/draw.h"
#include "fusion/launcher/popups.h"
#include "fusion/launcher/sheet.h"
#include "fusion/launcher/style.h"

namespace Fusion::Launcher::Popups {

namespace {

/// Keeps the sheets, and the keyboard with the one in front.
class Desk final : public QObject {
public:
    static Desk& Get() {
        static Desk desk;
        return desk;
    }

    /// The sheet in front.
    Sheet* Top() const {
        for (auto it = sheets.rbegin(); it != sheets.rend(); ++it) {
            if (*it && (*it)->IsOpen()) {
                return *it;
            }
        }
        return nullptr;
    }

    Sheet* Find(const QDialog* dialog) const {
        const auto it = std::ranges::find_if(
            sheets, [dialog](const auto& sheet) { return sheet && sheet->Dialog() == dialog; });
        return it == sheets.end() ? nullptr : it->data();
    }

    /// Whether a question of this window goes into the main window.
    bool Takes(const QDialog& dialog) const {
        if (!main || !main->isVisible() || !CurrentStyle()) {
            return false;
        }
        if (!dialog.parentWidget() || Find(&dialog)) {
            return true;
        }
        for (const QWidget* up = dialog.parentWidget(); up; up = up->parentWidget()) {
            if (up == main || qobject_cast<const Sheet*>(up)) {
                return true;
            }
            if (up->isWindow() && up->isVisible()) {
                break; // Something with a window of its own, where its questions belong
            }
        }
        return false;
    }

    Sheet* Put(QDialog* dialog, Shape shape) {
        if (Sheet* const there = Find(dialog)) {
            if (there->IsOpen() || there->IsOverGame() == running) {
                return there;
            }
            Drop(there);
        }
        dialog->hide();
        auto* const sheet = new Sheet(main, dialog, shape, running);
        std::erase_if(sheets, [](const auto& old) { return !old; });
        sheets.emplace_back(sheet);
        connect(sheet, &Sheet::Opened, this, [this, sheet] { OnOpened(sheet); });
        connect(sheet, &Sheet::Closed, this, &Desk::OnClosed);
        connect(dialog, &QObject::destroyed, sheet, [sheet] { sheet->deleteLater(); });
        return sheet;
    }

    void Drop(Sheet* sheet) {
        if (!sheet) {
            return;
        }
        sheet->Release();
        std::erase_if(sheets, [sheet](const auto& other) { return !other || other == sheet; });
        sheet->hide();
        sheet->deleteLater();
    }

    void SetMain(QMainWindow* window) {
        while (!sheets.empty()) {
            const QPointer<Sheet> sheet = sheets.back();
            sheets.pop_back();
            if (sheet) {
                if (sheet->Dialog()) {
                    sheet->Dialog()->hide();
                }
                sheet->Release();
                delete sheet;
            }
        }
        main = window;
    }

    bool HoldsClose() {
        if (close_later) {
            return true;
        }
        const bool waits = std::ranges::any_of(sheets, [this](const auto& sheet) {
            return sheet && sheet->IsOpen() && IsWaiting(sheet->Dialog());
        });
        if (!waits) {
            return false;
        }
        close_later = true;
        CloseNext();
        return true;
    }

    bool IsClosing() const {
        return close_later;
    }

    /// Dialogs in Exec(), the last one last.
    std::vector<const QDialog*> waiting;
    QPointer<QMainWindow> main;
    bool running = false;
    std::vector<std::pair<QPointer<QDialog>, Shape>> after_game;
    std::function<void(bool)> play;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        Sheet* const top = Top();
        if (!top || top->IsOverGame()) {
            return false; // Then the system keeps everything away from the main window
        }
        if (event->type() == QEvent::ShortcutOverride) {
            const auto* const widget = qobject_cast<const QWidget*>(watched);
            if (!widget || widget->window() != main) {
                return false;
            }
            auto* const key = static_cast<QKeyEvent*>(event);
            if (key->modifiers() == Qt::AltModifier && key->key() < 0x1000000) {
                top->PressMnemonic(key->key());
            }
            // The shortcuts of the main window rest
            event->accept();
            return true;
        }
        if (event->type() == QEvent::FocusIn) {
            const auto* const widget = qobject_cast<const QWidget*>(watched);
            if (widget && widget->window() == main && !top->isAncestorOf(widget)) {
                QTimer::singleShot(0, top, [top] { top->TakeFocus(Qt::OtherFocusReason); });
            }
        }
        return false;
    }

private:
    bool IsWaiting(const QDialog* dialog) const {
        return std::ranges::find(waiting, dialog) != waiting.end();
    }

    void OnOpened(Sheet* sheet) {
        // In front from now on
        std::erase(sheets, sheet);
        sheets.emplace_back(sheet);
        qApp->removeEventFilter(this);
        qApp->installEventFilter(this);
        if (play) {
            play(true);
        }
    }

    void OnClosed() {
        if (Sheet* const top = Top()) {
            top->raise();
            QTimer::singleShot(0, top, [top] { top->TakeFocus(Qt::OtherFocusReason); });
        } else {
            qApp->removeEventFilter(this);
        }
        if (play) {
            play(false);
        }
        if (close_later) {
            QTimer::singleShot(0, this, &Desk::CloseNext);
        }
    }

    /// Closes what is in front, until the main window can be closed.
    void CloseNext() {
        if (!close_later) {
            return;
        }
        if (Sheet* const top = Top(); top && top->Dialog()) {
            top->Dialog()->close();
            if (top->IsOpen()) {
                close_later = false; // It has to be answered first
            }
            return; // OnClosed() goes on
        }
        if (waiting.empty()) {
            close_later = false;
            if (main) {
                main->close();
            }
        } else {
            QTimer::singleShot(10, this, &Desk::CloseNext);
        }
    }

    std::vector<QPointer<Sheet>> sheets;
    bool close_later = false;
};

/// The text of a question, a symbol, and large buttons.
class QuestionDialog final : public QDialog {
public:
    QuestionDialog(QWidget* parent, Kind kind_, const QString& title, const QString& text,
                   const QPixmap& picture)
        : QDialog(parent), kind{kind_} {
        setWindowTitle(title);
        icon = new QLabel(this);
        icon->setPixmap(picture);
        icon->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
        custom_picture = !picture.isNull();
        label = new QLabel(this);
        label->setText(text);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        label->setOpenExternalLinks(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
        row = new QHBoxLayout;
        row->addWidget(icon);
        row->addWidget(label, 1);
        buttons = new QHBoxLayout;
        rows = new QVBoxLayout(this);
        rows->addLayout(row, 1);
        rows->addLayout(buttons);
    }

    QPushButton* Add(const QString& text) {
        auto* const button = new QPushButton(text, this);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        const int number = static_cast<int>(all.size());
        connect(button, &QPushButton::clicked, this, [this, number] {
            answer = number;
            accept();
        });
        all.push_back(button);
        return button;
    }

    /// The first button is on the right, as on the page of a game.
    void Finish(int chosen, int escape_) {
        escape = escape_;
        for (auto it = all.rbegin(); it != all.rend(); ++it) {
            buttons->addWidget(*it, 1);
        }
        if (chosen >= 0 && chosen < static_cast<int>(all.size())) {
            QPushButton* const main = all[static_cast<std::size_t>(chosen)];
            main->setDefault(true);
            main->setFocus();
        }
    }

    int answer = -1;

    void reject() override {
        if (escape < 0 && all.size() > 1) {
            return; // It has to be answered
        }
        answer = escape;
        QDialog::reject();
    }

protected:
    void showEvent(QShowEvent* event) override {
        Fit();
        QDialog::showEvent(event);
    }
    void changeEvent(QEvent* event) override {
        if (event->type() == QEvent::FontChange) {
            Fit();
        }
        QDialog::changeEvent(event);
    }

private:
    void Fit() {
        const int text = fontMetrics().height();
        if (isWindow()) {
            rows->setContentsMargins(text, text, text, text);
        } else {
            rows->setContentsMargins(0, text / 4, 0, 0); // The card has its own
        }
        rows->setSpacing(text * 3 / 2);
        row->setSpacing(text);
        buttons->setSpacing(text * 2 / 3);
        // As wide as its longest line, within limits
        QLabel measure;
        measure.setFont(font());
        measure.setText(label->text());
        const int wanted = std::clamp(measure.sizeHint().width() + 2, text * 14, text * 30);
        label->setMinimumWidth(wanted);
        for (QPushButton* button : all) {
            button->setMinimumHeight(text * 5 / 2);
        }
        if (custom_picture || !CurrentStyle()) {
            return;
        }
        const int side = text * 11 / 5;
        const double ratio = devicePixelRatioF();
        QPixmap picture(QSize(side, side) * ratio);
        picture.setDevicePixelRatio(ratio);
        picture.fill(Qt::transparent);
        QPainter painter(&picture);
        PaintSymbol(painter, QRectF(0, 0, side, side));
        painter.end();
        icon->setPixmap(picture);
    }

    void PaintSymbol(QPainter& painter, const QRectF& area) const {
        painter.setRenderHint(QPainter::Antialiasing);
        const Look& look = CurrentStyle()->GetLook();
        const QColor color = kind == Kind::Critical  ? look.danger
                             : kind == Kind::Warning ? look.warning
                                                     : look.accent;
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(area.adjusted(1, 1, -1, -1));
        const QColor on = Draw::ReadableOn(color);
        if (kind == Kind::Critical) {
            const double inset = area.width() * 0.27;
            Draw::Symbol(painter, Draw::Glyph::Close, area.adjusted(inset, inset, -inset, -inset),
                         on);
            return;
        }
        painter.setPen(on);
        painter.setFont(Draw::Font(area.height() * 0.68, Draw::Weight::Heavy));
        painter.drawText(area, Qt::AlignCenter,
                         kind == Kind::Question      ? QStringLiteral("?")
                         : kind == Kind::Information ? QStringLiteral("i")
                                                     : QStringLiteral("!"));
    }

    const Kind kind;
    bool custom_picture = false;
    int escape = -1;
    QLabel* icon;
    QLabel* label;
    QHBoxLayout* row;
    QHBoxLayout* buttons;
    QVBoxLayout* rows;
    std::vector<QPushButton*> all;
};

QMessageBox::Icon ToIcon(Kind kind) {
    switch (kind) {
    case Kind::Question:
        return QMessageBox::Question;
    case Kind::Information:
        return QMessageBox::Information;
    case Kind::Warning:
        return QMessageBox::Warning;
    case Kind::Critical:
        break;
    }
    return QMessageBox::Critical;
}

QMessageBox::StandardButton AskStandard(QWidget* parent, Kind kind, const QString& title,
                                        const QString& text, QMessageBox::StandardButtons wanted,
                                        QMessageBox::StandardButton chosen) {
    if (!CurrentStyle()) {
        QMessageBox box(ToIcon(kind), title, text, wanted, parent);
        if (chosen != QMessageBox::NoButton) {
            box.setDefaultButton(chosen);
        }
        return static_cast<QMessageBox::StandardButton>(box.exec());
    }
    // The button box knows the names of the buttons in all languages, and their order
    const QDialogButtonBox names(
        QDialogButtonBox::StandardButtons::fromInt(static_cast<int>(wanted.toInt())));
    QStringList texts;
    std::vector<QMessageBox::StandardButton> kinds;
    int main = -1, escape = -1;
    for (int bit = QMessageBox::FirstButton; bit <= QMessageBox::LastButton; bit <<= 1) {
        const auto button = static_cast<QMessageBox::StandardButton>(bit);
        if (!wanted.testFlag(button)) {
            continue;
        }
        const int number = static_cast<int>(kinds.size());
        if (button == chosen) {
            main = number;
        }
        if (button == QMessageBox::Cancel || button == QMessageBox::No ||
            button == QMessageBox::Close || button == QMessageBox::Abort ||
            button == QMessageBox::Ignore) {
            if (escape < 0 || button == QMessageBox::Cancel) {
                escape = number;
            }
        }
        kinds.push_back(button);
        texts << names.button(static_cast<QDialogButtonBox::StandardButton>(bit))->text();
    }
    if (kinds.size() == 1) {
        escape = 0;
    }
    main = std::max(main, 0);
    const int answer = Ask(parent, kind, title, text, texts, main, escape);
    return answer < 0 ? QMessageBox::Cancel : kinds[static_cast<std::size_t>(answer)];
}

} // Anonymous namespace

int Exec(QDialog& dialog, Shape shape) {
    Desk& desk = Desk::Get();
    if (!desk.Takes(dialog)) {
        return dialog.exec();
    }
    const QPointer<QDialog> guard(&dialog);
    const QPointer<Sheet> sheet = desk.Put(&dialog, shape);
    if (auto* const progress = qobject_cast<QProgressDialog*>(&dialog)) {
        // Its Escape key is a shortcut, and those rest
        QObject::connect(progress, &QDialog::rejected, progress, &QProgressDialog::canceled);
    }
    desk.waiting.push_back(&dialog);
    const int result = dialog.exec();
    std::erase(desk.waiting, &dialog);
    if (sheet) {
        if (guard) {
            desk.Drop(sheet);
        } else {
            sheet->deleteLater();
        }
    }
    return result;
}

void Adopt(QDialog* dialog, Shape shape) {
    Desk& desk = Desk::Get();
    if (desk.Takes(*dialog)) {
        desk.Put(dialog, shape);
    }
}

void Show(QDialog* dialog, Shape shape) {
    Desk& desk = Desk::Get();
    if (desk.Takes(*dialog)) {
        Sheet* const sheet = desk.Put(dialog, shape);
        if (sheet->IsOpen() && sheet != desk.Top()) {
            dialog->hide(); // To come up again in front
        }
        dialog->show();
        return;
    }
    if (Sheet* const sheet = desk.Find(dialog)) {
        // From the time when the home screen was on
        dialog->hide();
        desk.Drop(sheet);
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void ShowBeside(QDialog* dialog, Shape shape) {
    Desk& desk = Desk::Get();
    if (!desk.running) {
        Show(dialog, shape);
        return;
    }
    if (Sheet* const sheet = desk.Find(dialog)) {
        dialog->hide();
        desk.Drop(sheet);
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void ShowLater(QDialog* dialog, Shape shape) {
    Desk& desk = Desk::Get();
    if (desk.running && CurrentStyle() && !dialog->isVisible()) {
        std::erase_if(desk.after_game, [dialog](const auto& entry) {
            return !entry.first || entry.first == dialog;
        });
        desk.after_game.emplace_back(dialog, shape);
        return;
    }
    Show(dialog, shape);
}

int Ask(QWidget* parent, Kind kind, const QString& title, const QString& text,
        const QStringList& buttons, int chosen, int escape, const QPixmap& picture) {
    if (!CurrentStyle()) {
        QMessageBox box(parent);
        box.setWindowTitle(title);
        box.setText(text);
        box.setIcon(ToIcon(kind));
        if (!picture.isNull()) {
            box.setIconPixmap(picture);
        }
        QList<QAbstractButton*> made;
        for (int i = 0; i < buttons.size(); ++i) {
            auto* const button = box.addButton(buttons[i], i == escape ? QMessageBox::RejectRole
                                                                       : QMessageBox::AcceptRole);
            made << button;
            if (i == chosen) {
                box.setDefaultButton(button);
            }
            if (i == escape) {
                box.setEscapeButton(button);
            }
        }
        box.exec();
        const auto at = made.indexOf(box.clickedButton());
        return at < 0 ? escape : static_cast<int>(at);
    }
    QuestionDialog dialog(parent, kind, title, text, picture);
    for (const QString& button : buttons) {
        dialog.Add(button);
    }
    dialog.Finish(chosen, escape);
    Exec(dialog);
    return dialog.answer;
}

QMessageBox::StandardButton Question(QWidget* parent, const QString& title, const QString& text,
                                     QMessageBox::StandardButtons buttons,
                                     QMessageBox::StandardButton chosen) {
    return AskStandard(parent, Kind::Question, title, text, buttons, chosen);
}

QMessageBox::StandardButton Information(QWidget* parent, const QString& title, const QString& text,
                                        QMessageBox::StandardButtons buttons,
                                        QMessageBox::StandardButton chosen) {
    return AskStandard(parent, Kind::Information, title, text, buttons, chosen);
}

QMessageBox::StandardButton Warning(QWidget* parent, const QString& title, const QString& text,
                                    QMessageBox::StandardButtons buttons,
                                    QMessageBox::StandardButton chosen) {
    return AskStandard(parent, Kind::Warning, title, text, buttons, chosen);
}

QMessageBox::StandardButton Critical(QWidget* parent, const QString& title, const QString& text,
                                     QMessageBox::StandardButtons buttons,
                                     QMessageBox::StandardButton chosen) {
    return AskStandard(parent, Kind::Critical, title, text, buttons, chosen);
}

namespace {

std::optional<QString> AskLine(QWidget* parent, const QString& title, const QString& label,
                               const QString& text, int max_length, QLineEdit::EchoMode mode) {
    QInputDialog dialog(parent);
    dialog.setTextEchoMode(mode);
    dialog.setWindowTitle(title);
    dialog.setLabelText(label);
    dialog.setTextValue(text);
    if (auto* const line = dialog.findChild<QLineEdit*>()) {
        line->setMaxLength(max_length);
        line->selectAll();
        line->setFocus();
    }
    return Exec(dialog) == QDialog::Accepted ? std::optional(dialog.textValue()) : std::nullopt;
}

} // Anonymous namespace

std::optional<QString> AskText(QWidget* parent, const QString& title, const QString& label,
                               const QString& text, int max_length) {
    return AskLine(parent, title, label, text, max_length, QLineEdit::Normal);
}

QString AskPassword(QWidget* parent, const QString& title, const QString& label) {
    return AskLine(parent, title, label, {}, 1024, QLineEdit::Password).value_or(QString{});
}

QColor AskColor(QWidget* parent, const QColor& color) {
    QColorDialog dialog(color, parent);
    dialog.setOption(QColorDialog::DontUseNativeDialog);
    return Exec(dialog) == QDialog::Accepted ? dialog.selectedColor() : QColor{};
}

namespace {

/// Makes a menu and all that open from it as large as the pages of the home screen, until the end.
class MenuSize {
public:
    MenuSize(QMenu& menu, const QWidget& window) {
        const double scale = Sheet::ScaleOf(window);
        QFont font = QApplication::font();
        font.setPixelSize(static_cast<int>(std::lround(QFontInfo(font).pixelSize() * scale)));
        Set(menu, font);
    }
    ~MenuSize() {
        for (const auto& menu : menus) {
            if (menu) {
                menu->setFont({});
            }
        }
    }

    Q_DISABLE_COPY_MOVE(MenuSize)

private:
    void Set(QMenu& menu, const QFont& font) {
        menu.setFont(font);
        menus.emplace_back(&menu);
        for (const QAction* const action : menu.actions()) {
            if (QMenu* const next = action->menu()) {
                Set(*next, font);
            }
        }
    }

    std::vector<QPointer<QMenu>> menus;
};

} // Anonymous namespace

QAction* ShowMenu(QWidget* parent, QMenu& menu, const QPoint& position) {
    QPoint place = position;
    std::optional<MenuSize> menu_size;
    if (const QWidget* const window = parent ? parent->window() : nullptr;
        window && CurrentStyle()) {
        if (!Desk::Get().running) {
            menu_size.emplace(menu, *window);
        }
        // Inside the window, if it fits
        const QRect room(window->mapToGlobal(QPoint(0, 0)), window->size());
        const QSize size = menu.sizeHint();
        place.setX(std::max(room.left(), std::min(place.x(), room.right() - size.width() - 4)));
        place.setY(std::max(room.top(), std::min(place.y(), room.bottom() - size.height() - 4)));
    }
    if (QScreen* const screen = QGuiApplication::screenAt(place)) {
        menu.setScreen(screen);
    }
    return menu.exec(place);
}

namespace {

/// Asks for the colors when it is painted, so that it goes with a theme that is chosen later.
class SymbolEngine final : public QIconEngine {
public:
    explicit SymbolEngine(Draw::Glyph glyph_) : glyph{glyph_} {}

    void paint(QPainter* painter, const QRect& area, QIcon::Mode mode, QIcon::State) override {
        const QPalette palette = QApplication::palette();
        const auto group = mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active;
        const auto role = mode == QIcon::Selected ? QPalette::HighlightedText : QPalette::Text;
        const double size = std::min(area.width(), area.height());
        const QRectF square(area.center().x() + 0.5 - size / 2, area.center().y() + 0.5 - size / 2,
                            size, size);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        Draw::Symbol(*painter, glyph, square, palette.color(group, role));
        painter->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap picture(size);
        picture.fill(Qt::transparent);
        QPainter painter(&picture);
        paint(&painter, QRect(QPoint(0, 0), size), mode, state);
        return picture;
    }

    QIconEngine* clone() const override {
        return new SymbolEngine(glyph);
    }

private:
    const Draw::Glyph glyph;
};

} // Anonymous namespace

QIcon Icon(Draw::Glyph glyph) {
    return CurrentStyle() ? QIcon(new SymbolEngine(glyph)) : QIcon{};
}

void SetMainWindow(QMainWindow* window) {
    Desk::Get().SetMain(window);
}

void SetGameRunning(bool running) {
    Desk& desk = Desk::Get();
    desk.running = running;
    if (running) {
        return;
    }
    // When the main window is back at the home screen
    QTimer::singleShot(0, &desk, [&desk] {
        for (const auto& [dialog, shape] : std::exchange(desk.after_game, {})) {
            // Not when the game has ended because the program does
            if (dialog && desk.main && desk.main->isVisible()) {
                ShowLater(dialog, shape);
            }
        }
    });
}

bool HoldsClose() {
    return Desk::Get().HoldsClose();
}

bool IsClosing() {
    return Desk::Get().IsClosing();
}

bool IsOpen() {
    return Desk::Get().Top() != nullptr;
}

bool HandleButton(Gamepad::Button button) {
    // While a control waits for a button of the controller, that must not do something else
    static QElapsedTimer grabbed;
    if (QWidget::keyboardGrabber() && !QApplication::activePopupWidget()) {
        grabbed.start();
        return true;
    }
    if (grabbed.isValid() && grabbed.elapsed() < 400) {
        return true;
    }
    Sheet* const top = Desk::Get().Top();
    if (!top || QApplication::activePopupWidget()) {
        return false; // A list or a menu that is open comes first
    }
    if (!top->Dialog() || !top->Dialog()->property("reads_controller").toBool()) {
        top->HandleButton(button);
    }
    return true;
}

bool HandleMenu(Gamepad::Button button) {
    QWidget* const menu = QApplication::activePopupWidget();
    if (!menu) {
        return false;
    }
    // Menus understand keys. With the list of a combo box, it is the part inside that does.
    QWidget* const target = menu->focusWidget() ? menu->focusWidget() : menu;
    const auto key = [button] {
        switch (button) {
        case Gamepad::Button::Up:
            return Qt::Key_Up;
        case Gamepad::Button::Down:
            return Qt::Key_Down;
        case Gamepad::Button::Left:
            return Qt::Key_Left;
        case Gamepad::Button::Right:
            return Qt::Key_Right;
        case Gamepad::Button::Confirm:
            return Qt::Key_Return;
        case Gamepad::Button::Back:
        case Gamepad::Button::Menu:
            return Qt::Key_Escape;
        default:
            return Qt::Key_unknown;
        }
    }();
    if (key != Qt::Key_unknown) {
        for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QCoreApplication::postEvent(target, new QKeyEvent(type, key, Qt::NoModifier));
        }
    }
    return true;
}

void SetSounds(std::function<void(bool)> play) {
    Desk::Get().play = std::move(play);
}

} // namespace Fusion::Launcher::Popups
