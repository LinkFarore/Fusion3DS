// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QVBoxLayout>
#include "fusion/launcher/choice_picture.h"
#include "fusion/launcher/controller_setup.h"
#include "fusion/launcher/draw.h"
#include "fusion/launcher/guide.h"
#include "fusion/launcher/style.h"
#include "fusion/launcher/style_parts.h"

namespace Fusion::Guide {

namespace Draw = Launcher::Draw;
using Launcher::CurrentStyle;
using Presets::Choice;

namespace {

/// SDL's names for the buttons. The right one of the four round ones is A on controllers of
/// Nintendo and B on all others.
constexpr int BUTTON_A = 0, BUTTON_B = 1, BUTTON_START = 6;

constexpr int LOOK_MS = 50;          ///< For a button
constexpr int LOOK_CONTROLLERS = 10; ///< Every so many times also for controllers
constexpr int REST_MS = 400;

/// Of the theme, or of the system while there is no home screen
struct Colors {
    QColor ground, hover, line, text, muted, accent, on_accent, focus;
};

Colors ColorsOf(const QWidget& widget) {
    using Launcher::Tone::Mix;
    if (const auto* const style = CurrentStyle()) {
        const Launcher::Look& look = style->GetLook();
        return {look.raised,    Mix(look.raised, look.text, 0.05),
                look.line,      look.text,
                look.muted,     look.accent,
                look.on_accent, look.focus};
    }
    // That of a button may be another one, from the style sheets of the icon themes
    const QPalette palette = widget.window()->palette();
    const QColor window = palette.color(QPalette::Window);
    const QColor text = palette.color(QPalette::WindowText);
    const QColor accent = palette.color(QPalette::Highlight);
    return {Mix(window, text, 0.04),
            Mix(window, text, 0.09),
            Mix(window, text, 0.22),
            text,
            Mix(window, text, 0.75),
            accent,
            palette.color(QPalette::HighlightedText),
            accent};
}

int Em(const QWidget& widget) {
    return widget.fontMetrics().height();
}

/// `font` is that of the page.
QFont HeadingFont(const QFont& font, double size) {
    const double pixels = QFontInfo(font).pixelSize() * size;
    if (CurrentStyle()) {
        return Draw::Font(pixels, Draw::Weight::Heavy);
    }
    QFont heading = font;
    heading.setPixelSize(static_cast<int>(std::lround(pixels)));
    heading.setBold(true);
    return heading;
}

/// A path can only be broken into lines where there is a space.
QString Breakable(QString path) {
    const QString here(QChar(0x200b));
    path.replace(QLatin1Char('/'), QLatin1Char('/') + here);
    path.replace(QLatin1Char('\\'), QLatin1Char('\\') + here);
    return path;
}

} // Anonymous namespace

/// Paints itself. Has a class name of its own, so that no style sheet paints a background for it.
class Painted : public QWidget {
    Q_OBJECT

public:
    explicit Painted(QWidget* parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    /// The page tells it how large its text is, and whether there is little room.
    void Fit(int em, bool low) {
        has_room = Resize(em, low);
        setVisible(wanted && has_room);
    }
    void Want(bool want) {
        wanted = want;
        setVisible(wanted && has_room);
    }

protected:
    /// Returns whether it can be there.
    virtual bool Resize(int em, bool low) = 0;

private:
    bool wanted = true;
    bool has_room = true;
};

namespace {

/// The sign above a page
class Sign final : public Painted {
public:
    Sign(QWidget* parent, Draw::Glyph glyph_) : Painted(parent), glyph{glyph_} {}

protected:
    bool Resize(int em, bool low) override {
        setFixedSize(em * 4, em * 4);
        return !low;
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Colors colors = ColorsOf(*this);
        const QRectF area = QRectF(rect()).adjusted(1, 1, -1, -1);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colors.accent);
        painter.drawEllipse(area);
        const double inset = area.width() * 0.25;
        Draw::Symbol(painter, glyph, area.adjusted(inset, inset, -inset, -inset), colors.on_accent);
    }

private:
    const Draw::Glyph glyph;
};

/// The four round buttons of a controller. Without letters, because they are not the same on all.
class RoundButtons final : public Painted {
public:
    using Painted::Painted;

protected:
    bool Resize(int em, bool low) override {
        setFixedSize(em * (low ? 5 : 8), em * (low ? 5 : 8));
        return true;
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Colors colors = ColorsOf(*this);
        const double side = width();
        const double radius = side * 0.135, away = side * 0.27;
        const QPointF middle(side / 2, side / 2);
        painter.setPen(QPen(colors.line, 1));
        painter.setBrush(colors.ground);
        painter.drawEllipse(middle, side * 0.49, side * 0.49);
        for (const QPointF& way : {QPointF(0, -1), QPointF(-1, 0), QPointF(0, 1)}) {
            painter.setPen(QPen(colors.muted, std::max(1.5, side * 0.014)));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(middle + way * away, radius, radius);
        }
        const QPointF right = middle + QPointF(away, 0);
        QColor glow = colors.accent;
        glow.setAlphaF(0.28f);
        painter.setPen(Qt::NoPen);
        painter.setBrush(glow);
        painter.drawEllipse(right, radius * 1.38, radius * 1.38);
        painter.setBrush(colors.accent);
        painter.drawEllipse(right, radius, radius);
    }
};

/// One key of the keyboard
class Key final : public Painted {
public:
    Key(QWidget* parent, const QString& name_) : Painted(parent), name{name_} {
        setAccessibleName(name);
    }

protected:
    bool Resize(int em, bool) override {
        const QFontMetricsF metrics(HeadingFont(font(), 1));
        const int text = static_cast<int>(std::ceil(metrics.horizontalAdvance(name)));
        setFixedSize(std::max(em * 5 / 2, text + em), em * 17 / 10);
        return true;
    }

    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Colors colors = ColorsOf(*this);
        const double radius = height() * 0.25;
        const QRectF area = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setPen(QPen(colors.line, 1));
        painter.setBrush(colors.line);
        painter.drawRoundedRect(area, radius, radius);
        painter.setBrush(colors.ground);
        painter.drawRoundedRect(area.adjusted(0, 0, 0, -height() * 0.1), radius, radius);
        painter.setPen(colors.text);
        painter.setFont(HeadingFont(font(), 1));
        painter.drawText(area.adjusted(0, 0, 0, -height() * 0.1), Qt::AlignCenter, name);
    }

private:
    const QString name;
};

/// The picture on a card. A child of it, so that a screen reader can tell what is on it.
class Picture final : public Painted {
public:
    Picture(QWidget* parent, Launcher::ChoicePicture which_) : Painted(parent), which{which_} {}

protected:
    bool Resize(int, bool) override {
        return true; // Up to the card
    }

    void paintEvent(QPaintEvent*) override {
        const double ratio = devicePixelRatioF();
        if (picture.isNull() || picture.size() != (QSizeF(size()) * ratio).toSize()) {
            picture = Launcher::PictureOf(which, size(), fontMetrics().height() * 0.5, ratio);
        }
        QPainter painter(this);
        painter.setOpacity(isEnabled() ? 1.0 : 0.4);
        painter.drawPixmap(0, 0, picture);
    }

private:
    const Launcher::ChoicePicture which;
    QPixmap picture;
};

/// A button on a page. Some of the icon themes leave no room beside the text.
class PageButton final : public QPushButton {
public:
    using QPushButton::QPushButton;

    QSize sizeHint() const override {
        return QPushButton::sizeHint() + QSize(Em(*this), 0);
    }
};

/// A picture, a name and a text, all of it one button
class Card final : public QPushButton {
public:
    Card(QWidget* parent, Choice choice_, const QString& name, const QString& text_,
         Picture* picture_ = nullptr)
        : QPushButton(name, parent), choice{choice_}, text{text_}, picture{picture_} {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAccessibleDescription(text);
        if (picture) {
            picture->setParent(this);
        }
    }

    /// How high it has to be with a picture of this size, beside the texts or above them.
    int HeightFor(int width, const QSize& size, bool beside_) const {
        const int em = Em(*this);
        const int inset = Inset();
        if (size.isEmpty()) {
            return TextHeight(width - 2 * em) + em * 3 / 2;
        }
        if (beside_) {
            return std::max(size.height() + 2 * inset,
                            TextHeight(width - size.width() - 3 * inset - em / 2) + em);
        }
        return inset + size.height() + em / 2 + TextHeight(width - 2 * inset - em) + em * 3 / 4;
    }

    void Place(const QRect& area, const QSize& size, bool beside_) {
        beside = beside_;
        if (picture) {
            picture->setVisible(!size.isEmpty());
            const int inset = Inset();
            picture->setGeometry(
                QRect(QPoint(inset, beside ? (area.height() - size.height()) / 2 : inset), size));
        }
        setGeometry(area);
        update();
    }

    /// Between the picture and the border
    int Inset() const {
        return Em(*this) / 2;
    }

    const Choice choice;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Colors colors = ColorsOf(*this);
        const int em = Em(*this);
        const double line = isChecked() ? std::max(2.0, em * 0.12) : 1;
        const QRectF area = QRectF(rect()).adjusted(line / 2, line / 2, -line / 2, -line / 2);
        const double radius = em * 0.85;
        painter.setPen(QPen(isChecked() ? colors.accent : colors.line, line));
        painter.setBrush(isEnabled() && (underMouse() || isDown()) ? colors.hover : colors.ground);
        painter.drawRoundedRect(area, radius, radius);
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            // Inside of the border, which tells what is chosen
            const double ring = std::max(2.0, em * 0.14), in = line + ring / 2;
            painter.setPen(QPen(colors.focus, ring));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(rect()).adjusted(in, in, -in, -in), radius - in,
                                    radius - in);
        }

        QRect place;
        const bool has_picture = picture && picture->isVisibleTo(this);
        if (!has_picture) {
            place = rect().adjusted(em, em * 3 / 4, -em, 0);
        } else if (beside) {
            place = QRect(picture->geometry().right() + em / 2 + em / 4, 0, 0, 0);
            place.setRight(width() - Inset() - em / 4);
            place.setTop((height() - TextHeight(place.width())) / 2);
        } else {
            place = QRect(Inset() + em / 2, picture->geometry().bottom() + em / 2,
                          width() - 2 * Inset() - em, 0);
        }
        painter.setOpacity(isEnabled() ? 1.0 : 0.6);
        const QFont heading = HeadingFont(font(), NAME_SIZE);
        const int high = QFontMetrics(heading).height();
        place.setHeight(high);
        if (isChecked()) {
            const QRectF round(place.right() - high * 0.9, place.top() + high * 0.05, high * 0.9,
                               high * 0.9);
            painter.setPen(Qt::NoPen);
            painter.setBrush(colors.accent);
            painter.drawEllipse(round);
            const double in = round.width() * 0.2;
            Draw::Symbol(painter, Draw::Glyph::Check, round.adjusted(in, in, -in, -in),
                         colors.on_accent);
        }
        painter.setPen(colors.text);
        painter.setFont(heading);
        painter.drawText(place, Qt::AlignLeft | Qt::AlignVCenter, QPushButton::text());
        painter.setPen(colors.muted);
        painter.setFont(font());
        place.setTop(place.bottom() + 1);
        place.setHeight(height());
        painter.drawText(place, FLAGS, text);
    }

private:
    static constexpr double NAME_SIZE = 1.2;
    static constexpr int FLAGS = Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap;

    int TextHeight(int width) const {
        const int name = QFontMetrics(HeadingFont(font(), NAME_SIZE)).height();
        return name + fontMetrics()
                          .boundingRect(QRect(0, 0, std::max(1, width), 10000), FLAGS, text)
                          .height();
    }

    const QString text;
    Picture* const picture;
    bool beside = false;
};

} // Anonymous namespace

/// The cards: two with pictures, and perhaps a third one. Side by side if there is room, otherwise
/// one below the other.
class Cards final : public QWidget {
public:
    explicit Cards(QWidget* parent) : QWidget(parent) {
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }

    Card* Add(Card* card) {
        cards.push_back(card);
        return card;
    }

    const std::vector<Card*>& All() const {
        return cards;
    }

    /// The height that is left for them on the page. Larger pictures would make it scroll.
    void SetRoom(int height) {
        if (room != height) {
            room = height;
            updateGeometry();
            Arrange(width(), true);
        }
    }

    int heightForWidth(int width) const override {
        return Arrange(width, false);
    }
    QSize sizeHint() const override {
        const int width = Em(*this) * 40;
        return {width, heightForWidth(width)};
    }
    QSize minimumSizeHint() const override {
        return {Em(*this) * 12, 0};
    }

protected:
    void resizeEvent(QResizeEvent*) override {
        Arrange(width(), true);
    }

private:
    /// Returns the height that they need.
    int Arrange(int width, bool place) const {
        const int em = Em(*this), gap = em * 3 / 4;
        const bool wide = width >= em * 32;
        std::vector<QRect> areas;
        QSize picture;
        const auto height_of = [&](const Card* card, int card_width) {
            const bool has_picture = card->choice != Choice::Own;
            return card->HeightFor(card_width, has_picture ? picture : QSize{}, !wide);
        };
        int bottom = 0;
        if (wide) {
            const int each = (width - gap) / 2;
            const int picture_width = each - 2 * cards[0]->Inset();
            const auto pair_height = [&] {
                return std::max(height_of(cards[0], each), height_of(cards[1], each));
            };
            picture = {picture_width,
                       static_cast<int>(std::lround(picture_width / Launcher::CHOICE_RATIO))};
            int rest = 0;
            for (std::size_t i = 2; i < cards.size(); ++i) {
                rest += gap + height_of(cards[i], width);
            }
            // A little less of the picture is better than a page that has to be scrolled
            const int over = pair_height() + rest - room;
            picture.setHeight(
                std::clamp(picture.height() - over, picture_width * 45 / 100, picture.height()));
            const int height = pair_height();
            areas.emplace_back(0, 0, each, height);
            areas.emplace_back(width - each, 0, each, height);
            bottom = height;
        } else {
            // Smaller pictures, if both can be seen at once with them
            const int most = std::clamp(width * 2 / 5, em * 5, em * 14);
            for (int across = most; across >= std::min(most, em * 6); across -= em / 2) {
                picture = {across, static_cast<int>(std::lround(across / Launcher::CHOICE_RATIO))};
                if (height_of(cards[0], width) + gap + height_of(cards[1], width) <= room) {
                    break;
                }
            }
        }
        for (std::size_t i = areas.size(); i < cards.size(); ++i) {
            const int top = bottom == 0 ? 0 : bottom + gap;
            const int height = height_of(cards[i], width);
            areas.emplace_back(0, top, width, height);
            bottom = top + height;
        }
        if (place) {
            for (std::size_t i = 0; i < cards.size(); ++i) {
                cards[i]->Place(areas[i], cards[i]->choice == Choice::Own ? QSize{} : picture,
                                !wide);
            }
        }
        return bottom;
    }

    std::vector<Card*> cards;
    int room = 0;
};

/// One page: a column in the middle, which can be scrolled in a small window.
class Window::Area final : public QScrollArea {
public:
    /// `widest_` counts in lines of text.
    Area(QWidget* parent, int widest_) : QScrollArea(parent), widest{widest_} {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setFocusPolicy(Qt::NoFocus);
        auto* const inside = new QWidget(this);
        column = new QWidget(inside);
        auto* const middle = new QHBoxLayout(inside);
        middle->setContentsMargins({});
        middle->addWidget(column);
        layout = new QVBoxLayout(column);
        layout->setContentsMargins({});
        layout->addStretch(1);
        setWidget(inside);
        viewport()->setAutoFillBackground(false);
        inside->setAutoFillBackground(false);
    }

    QWidget* Column() {
        return column;
    }

    template <typename T>
    T* Add(T* widget, Qt::Alignment alignment = Qt::AlignHCenter) {
        layout->addWidget(widget, 0, alignment);
        if constexpr (std::is_base_of_v<Painted, T>) {
            painted.push_back(widget);
        }
        return widget;
    }

    void AddRows(QLayout* rows) {
        layout->addLayout(rows);
    }

    QLabel* AddHeading(const QString& text = {}) {
        QLabel* const label = AddText(text);
        headings.push_back(label);
        return label;
    }

    /// `quiet` for what is less important
    QLabel* AddText(const QString& text = {}, bool quiet = false) {
        auto* const label = new QLabel(text, column);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
        if (quiet && CurrentStyle()) {
            label->setForegroundRole(QPalette::PlaceholderText); // Hard to read in other styles
        }
        layout->addWidget(label);
        return label;
    }

    void AddKey(Key* key) {
        painted.push_back(key);
    }

    void SetCards(Cards* cards_) {
        cards = cards_;
        layout->addWidget(cards);
    }

    /// After the last thing
    void Finish() {
        layout->addStretch(2);
    }

    void Fit() {
        const int em = Em(*this);
        const bool low = viewport()->height() < em * 20;
        layout->setSpacing(low ? em / 2 : em * 4 / 5);
        column->setMaximumWidth(em * widest);
        for (QLabel* const heading : headings) {
            heading->setFont(HeadingFont(font(), low ? 1.25 : 1.5));
        }
        for (Painted* const each : painted) {
            each->Fit(em, low);
        }
        if (cards) {
            // Everything else has the height that it needs
            const int width = std::min(viewport()->width(), column->maximumWidth());
            layout->invalidate();
            const int others = layout->totalHeightForWidth(width) - cards->heightForWidth(width);
            cards->SetRoom(viewport()->height() - others);
        }
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QScrollArea::resizeEvent(event);
        Fit();
    }
    void changeEvent(QEvent* event) override {
        QScrollArea::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
            Fit();
        }
    }

private:
    const int widest;
    QWidget* column;
    QVBoxLayout* layout;
    std::vector<QLabel*> headings;
    std::vector<Painted*> painted;
    Cards* cards = nullptr;
};

Window::Window(QWidget* parent, Host host_, std::vector<Page> pages_)
    : QDialog(parent), host{std::move(host_)}, pages{std::move(pages_)} {
    stack = new QStackedWidget(this);
    for (const Page page : pages) {
        auto* const area = new Area(stack, page == Page::Look ? 68 : 36);
        switch (page) {
        case Page::Games:
            AddGames(*area);
            break;
        case Page::Look:
            AddLook(*area);
            break;
        case Page::Controller:
            AddController(*area);
            break;
        case Page::Ready:
            AddReady(*area);
            break;
        }
        area->Finish();
        stack->addWidget(area);
        areas.push_back(area);
    }

    skip = new QPushButton(tr("Skip All"), this);
    back = new QPushButton(tr("Back"), this);
    next = new QPushButton(this);
    next->setDefault(true);
    auto* const buttons = new QHBoxLayout;
    buttons->addWidget(skip);
    buttons->addStretch();
    buttons->addWidget(back);
    buttons->addWidget(next);
    auto* const rows = new QVBoxLayout(this);
    rows->addWidget(stack, 1);
    rows->addLayout(buttons);
    connect(skip, &QPushButton::clicked, this, &QDialog::reject);
    connect(back, &QPushButton::clicked, this, &Window::StepBack);
    connect(next, &QPushButton::clicked, this, &Window::NextPage);
    // The program may end before this object does, and the controllers go first
    connect(this, &QDialog::finished, this, [this] { Enter(State::Away); });

    timer.setInterval(LOOK_MS);
    connect(&timer, &QTimer::timeout, this, &Window::Tick);
    rest.setSingleShot(true);
    rest.setInterval(REST_MS);

    // For a window of its own. In the main window it is as large as that.
    const int em = Em(*this);
    resize(QSize(em * 52, em * 40).boundedTo(screen()->availableSize() * 17 / 20));
    ShowPage(0);
}

Window::~Window() = default;

void Window::ShowPage(std::size_t number) {
    stack->setCurrentIndex(static_cast<int>(number));
    const Page page = pages[number];
    const bool is_last = number + 1 == pages.size();
    if (pages.size() == 1) {
        setWindowTitle(tr("First steps"));
        next->setText(tr("Close"));
    } else {
        setWindowTitle(tr("First steps (%1 of %2)").arg(number + 1).arg(pages.size()));
        next->setText(is_last ? tr("Done") : tr("Next"));
    }
    skip->setVisible(!is_last);
    back->setVisible(number != 0);

    QWidget* first = next;
    SetMain(next);
    if (page == Page::Games && host.folders.isEmpty() && added.isEmpty()) {
        first = folder_button;
        SetMain(folder_button);
    } else if (page == Page::Look) {
        for (Card* const card : cards->All()) {
            // The question is whether somebody who plays as on a 3DS wants more
            const bool fits = host.card != Presets::Card::Integrated &&
                              host.card != Presets::Card::Software && host.can_enhance;
            const bool is_new = host.look == Choice::Original && fits;
            if (card->isChecked()) {
                first = card;
            } else if (is_new && card->choice == Choice::Enhanced && !chose_look) {
                first = card;
                break;
            }
        }
    }
    areas[number]->verticalScrollBar()->setValue(0);
    first->setFocus(Qt::OtherFocusReason);
    if (first != next) {
        areas[number]->ensureWidgetVisible(first, 0, 0);
    }
    Enter(page != Page::Controller ? State::Away
          : set_up_here            ? State::SetUp
          : chose_keyboard         ? State::Keyboard
          : host.is_set_up         ? State::Before
                                   : State::Waiting);
}

void Window::SetMain(QPushButton* button) {
    using Launcher::Parts::MAIN_BUTTON;
    if (property(MAIN_BUTTON).value<QPointer<QWidget>>() != button) {
        setProperty(MAIN_BUTTON, QVariant::fromValue(QPointer<QWidget>(button)));
        update();
    }
}

void Window::NextPage() {
    const auto number = static_cast<std::size_t>(stack->currentIndex()) + 1;
    if (number < pages.size()) {
        ShowPage(number);
    } else {
        accept();
    }
}

bool Window::StepBack() {
    const int number = stack->currentIndex();
    if (number == 0) {
        return false;
    }
    ShowPage(static_cast<std::size_t>(number) - 1);
    return true;
}

void Window::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier && StepBack()) {
        return;
    }
    QDialog::keyPressEvent(event);
}

// Games

void Window::AddGames(Area& area) {
    area.Add(new Sign(area.Column(), Draw::Glyph::Folder));
    area.AddHeading(tr("Where are your games?"));
    QString text = tr("Choose the folder that holds your games.");
    if (host.has_home_screen) {
        text += QLatin1Char(' ') + tr("The folders inside it are searched too.");
    }
    area.AddText(text + QLatin1Char(' ') + tr("Nothing in it is changed."));
    folder_button = area.Add(new PageButton(area.Column()));
    folders = area.AddText();
    area.AddText(tr("You can also do this later."), true);
    connect(folder_button, &QPushButton::clicked, this, [this] {
        const QString path = host.add_folder();
        if (path.isEmpty()) {
            return;
        }
        if (!added.contains(path) && !host.folders.contains(path)) {
            added << path;
        }
        UpdateFolders();
        SetMain(next);
        next->setFocus(Qt::OtherFocusReason);
    });
    UpdateFolders();
}

void Window::UpdateFolders() {
    QStringList lines;
    for (const QString& folder : host.folders) {
        lines << tr("Already there: %1").arg(Breakable(folder));
    }
    for (const QString& folder : added) {
        lines << tr("Added: %1").arg(Breakable(folder));
    }
    folders->setText(lines.join(QLatin1Char('\n')));
    folders->setVisible(!lines.isEmpty());
    folder_button->setText(lines.isEmpty() ? tr("Choose Folder...")
                                           : tr("Choose Another Folder..."));
}

// Look

void Window::AddLook(Area& area) {
    area.AddHeading(tr("How should games look?"));
    cards = new Cards(area.Column());
    const auto add = [this](Choice choice, const QString& name, const QString& text,
                            Picture* picture = nullptr) {
        Card* const card = cards->Add(new Card(cards, choice, name, text, picture));
        connect(card, &QPushButton::clicked, this, [this, choice] { Choose(choice); });
        return card;
    };
    auto* const coarse = new Picture(cards, Launcher::ChoicePicture::Original);
    coarse->setAccessibleName(tr("A house and a fox, with coarse pixels and angular shapes"));
    add(Choice::Original, tr("Original"), tr("Games look as on a 3DS."), coarse);
    auto* const sharp = new Picture(cards, Launcher::ChoicePicture::Enhanced);
    sharp->setAccessibleName(tr("The same picture, sharp and with shadows"));
    add(Choice::Enhanced, tr("Enhanced"),
        host.scale == 0 ? tr("A resolution that fits the window, smoother motion and models, "
                             "extra light and shadow.")
                        : tr("A higher resolution (%1x), smoother motion and models, extra light "
                             "and shadow.")
                              .arg(host.scale),
        sharp)
        ->setEnabled(host.can_enhance);
    if (host.look == Choice::Own) {
        add(Choice::Own, tr("Keep My Settings"), tr("Nothing changes."));
    }
    for (Card* const card : cards->All()) {
        card->setChecked(card->choice == host.look);
    }
    area.SetCards(cards);

    // What this computer or its settings have to do with it
    QStringList notes;
    if (!host.can_enhance) {
        notes << tr("Enhanced needs Vulkan or OpenGL. You can choose one in the settings, under "
                    "Graphics > Advanced.");
    } else {
        if (host.card == Presets::Card::Integrated) {
            notes << tr("Your graphics chip is built into the processor. Some games may run slowly "
                        "with Enhanced.");
        } else if (host.card == Presets::Card::Software) {
            notes << tr("Fusion3DS found no graphics card, only a slow stand-in. Enhanced would be "
                        "very slow.");
        }
        if (host.has_hardware_aa) {
            notes << tr("Enhanced turns off hardware anti-aliasing, because the light and shadow "
                        "effects do not work with it.");
        }
        if (!host.has_hardware_shaders) {
            notes << tr("The shadows of the sun need the hardware shader, which is off in the "
                        "settings, under Graphics > Advanced.");
        }
    }
    if (!notes.isEmpty()) {
        area.AddText(notes.join(QLatin1Char('\n')));
    }
    area.AddText(tr("The effects are new. You can turn them off at any time in the settings, under "
                    "Graphics > Enhancements."),
                 host.can_enhance && !notes.isEmpty());
    area.AddText(tr("Fusion3DS drew both pictures from a small scene of our own. You only see the "
                    "smoother motion while you play."),
                 true);
}

void Window::Choose(Choice choice) {
    for (Card* const card : cards->All()) {
        card->setChecked(card->choice == choice);
    }
    chose_look = true;
    host.choose_look(choice);
    if (pages.size() == 1) {
        next->setFocus(Qt::OtherFocusReason);
    } else {
        NextPage();
    }
}

// Controller

void Window::AddController(Area& area) {
    round_buttons = area.Add(new RoundButtons(area.Column()));
    controller_sign = area.Add(new Sign(area.Column(), Draw::Glyph::Controller));
    controller_title = area.AddHeading();
    controller_text = area.AddText();
    controller_button = area.Add(new PageButton(area.Column()));
    controller_note = area.AddText({}, true);
    connect(controller_button, &QPushButton::clicked, this, [this] {
        if (state == State::SetUp) {
            host.use_keyboard();
            set_up_here = false;
            chose_keyboard = true;
            Enter(State::Keyboard);
        } else {
            Enter(State::Waiting);
        }
        next->setFocus(Qt::OtherFocusReason);
    });
}

void Window::Enter(State wanted) {
    if (wanted == State::Waiting || wanted == State::Missing || wanted == State::Unknown) {
        if (!wait) {
            wait = std::make_unique<Launcher::ButtonWait>();
        }
        if (wanted == State::Waiting) {
            controller_name = host.connected({});
            wanted = controller_name.isEmpty()                ? State::Missing
                     : controller_name == QStringLiteral("?") ? State::Unknown
                                                              : State::Waiting;
        }
        ticks = 0;
        timer.start();
    } else {
        wait.reset();
        timer.stop();
    }
    state = wanted;
    if (state == State::Away) {
        return;
    }

    QString title, text, note, button;
    switch (state) {
    case State::Away:
        break;
    case State::Waiting:
        title = tr("Press the right one of the four round buttons");
        text = tr("It becomes A, and all other buttons and sticks are set up with it.");
        note = tr("%1 is connected. Its Start button leaves this page.").arg(controller_name);
        break;
    case State::Missing:
        title = tr("No controller found");
        text = tr("Connect one now, or go on and play with the keyboard. Its keys are in the "
                  "settings, under Controls.");
        break;
    case State::Unknown:
        title = tr("Fusion3DS does not know this controller");
        text = tr("You can set it up button by button in the settings, under Controls.");
        break;
    case State::SetUp:
        title = tr("%1 is set up").arg(controller_name);
        text = tr("The button that you pressed is A. Games now listen to the controller and not to "
                  "the keyboard.");
        if (!host.is_set_up) {
            button = tr("Use the Keyboard Instead");
        }
        break;
    case State::Before:
        title = tr("A controller is set up already");
        text = tr("You can change single buttons in the settings, under Controls.");
        button = tr("Set Up Again");
        break;
    case State::Keyboard:
        title = tr("Games listen to the keyboard");
        text = tr("Its keys are in the settings, under Controls.");
        button = tr("Set Up a Controller");
        break;
    }
    round_buttons->Want(state == State::Waiting);
    controller_sign->Want(state != State::Waiting);
    controller_title->setText(title);
    controller_text->setText(text);
    controller_note->setText(note);
    controller_note->setVisible(!note.isEmpty());
    controller_button->setText(button);
    controller_button->setVisible(!button.isEmpty());
}

void Window::Tick() {
    if (QGuiApplication::applicationState() == Qt::ApplicationActive) {
        while (wait) {
            const auto pressed = wait->Next();
            if (!pressed) {
                break;
            }
            OnButton(*pressed);
        }
    }
    if (wait && ++ticks % LOOK_CONTROLLERS == 0) {
        const QString now = host.connected({});
        if (now != controller_name) {
            Enter(State::Waiting);
        }
    }
}

void Window::OnButton(const Common::ParamPackage& pressed) {
    if (pressed.Get("api", "") != "controller") {
        return; // The page says already that there is only an unknown one, or shows a known one
    }
    const int button = pressed.Get("button", -1);
    if (button == BUTTON_START) {
        rest.start();
        NextPage();
        return;
    }
    if (button != BUTTON_A && button != BUTTON_B) {
        controller_note->setText(
            tr("That was another button. Press the right one of the four round buttons."));
        controller_note->show();
        return;
    }
    if (!host.set_up(pressed)) {
        Enter(State::Unknown);
        return;
    }
    controller_name = host.connected(pressed.Get("guid", ""));
    set_up_here = true;
    rest.start();
    Enter(State::SetUp);
    next->setFocus(Qt::OtherFocusReason);
}

// Ready

void Window::AddReady(Area& area) {
    area.Add(new Sign(area.Column(), Draw::Glyph::Check));
    area.AddHeading(tr("Ready to play"));
    area.AddText(tr("Choose a game to start it."));
    auto* const grid = new QGridLayout;
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(3, 1);
    int row = 0;
    const auto add = [&](const QString& name, const QString& what) {
        if (name.isEmpty()) {
            return;
        }
        auto* const key = new Key(area.Column(), name);
        area.AddKey(key);
        grid->addWidget(key, row, 1, Qt::AlignRight | Qt::AlignVCenter);
        auto* const label = new QLabel(what, area.Column());
        label->setTextFormat(Qt::PlainText);
        grid->addWidget(label, row, 2, Qt::AlignLeft | Qt::AlignVCenter);
        ++row;
    };
    add(host.key_full_screen, tr("Full screen"));
    add(host.key_fast_forward, tr("Fast forward while you hold it"));
    add(host.key_pause, tr("Pause"));
    if (row != 0) {
        area.AddRows(grid);
    }
    area.AddText(
        tr("A game can be recompiled for this computer, which leaves more speed to spare. It is "
           "done once and usually takes 3 to 25 minutes.") +
        QLatin1Char(' ') +
        (host.has_home_screen
             ? tr("Open the page of the game and choose Recompile.")
             : tr("Right-click the game and choose Recompiled Code > Recompile This Game...")));
    area.AddText(tr("You find these pages again in the menu, under Help > First steps..."), true);
}

} // namespace Fusion::Guide

#include "guide.moc"
