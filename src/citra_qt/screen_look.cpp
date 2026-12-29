// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <string_view>
#include <utility>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include "citra_qt/configuration/config.h"
#include "citra_qt/configuration/configuration_shared.h"
#include "citra_qt/screen_look.h"
#include "common/settings.h"

namespace ScreenLooks {

using namespace Fusion::Look;

namespace {

/// The texts of fusion/gfx/screen_look.h, for the program that collects texts to translate. That
/// file is also used without Qt.
constexpr std::array TEXTS{
    QT_TRANSLATE_NOOP("ScreenLook", "Off"),
    QT_TRANSLATE_NOOP("ScreenLook", "The picture without any change."),
    QT_TRANSLATE_NOOP("ScreenLook", "LCD grid"),
    QT_TRANSLATE_NOOP("ScreenLook",
                      "A soft grid between the console's own pixels, like on a handheld."),
    QT_TRANSLATE_NOOP("ScreenLook", "3DS panel"),
    QT_TRANSLATE_NOOP(
        "ScreenLook",
        "Red, green and blue lines in each pixel and colors close to a real 3DS screen."),
    QT_TRANSLATE_NOOP("ScreenLook", "3DS colors"),
    QT_TRANSLATE_NOOP("ScreenLook",
                      "Colors close to those of a real 3DS screen, without a pattern."),
    QT_TRANSLATE_NOOP("ScreenLook", "CRT"),
    QT_TRANSLATE_NOOP("ScreenLook",
                      "Like an old TV: scan lines, a soft glow and slightly curved glass."),
    QT_TRANSLATE_NOOP("ScreenLook", "Sharp pixels"),
    QT_TRANSLATE_NOOP("ScreenLook", "The console's own pixels with clean edges at any size."),
    QT_TRANSLATE_NOOP("ScreenLook", "Vivid"),
    QT_TRANSLATE_NOOP("ScreenLook", "Stronger colors and a little more contrast."),
    QT_TRANSLATE_NOOP("ScreenLook", "Black and white"),
    QT_TRANSLATE_NOOP("ScreenLook", "Only shades of gray, with a little more contrast."),
    QT_TRANSLATE_NOOP("ScreenLook", "Your own"),
    QT_TRANSLATE_NOOP("ScreenLook", "None"),
    QT_TRANSLATE_NOOP("ScreenLook", "Original"),
    QT_TRANSLATE_NOOP("ScreenLook", "3DS"),
    QT_TRANSLATE_NOOP("ScreenLook", "3DS, as measured"),
    QT_TRANSLATE_NOOP("ScreenLook", "New 3DS XL, as measured"),
    QT_TRANSLATE_NOOP("ScreenLook", "Strength"),
    QT_TRANSLATE_NOOP("ScreenLook", "Gap between pixels"),
    QT_TRANSLATE_NOOP("ScreenLook", "Keep the brightness"),
    QT_TRANSLATE_NOOP("ScreenLook", "Keep the extra resolution"),
    QT_TRANSLATE_NOOP("ScreenLook", "Scanline depth"),
    QT_TRANSLATE_NOOP("ScreenLook", "Phosphor stripes"),
    QT_TRANSLATE_NOOP("ScreenLook", "Curved glass"),
    QT_TRANSLATE_NOOP("ScreenLook", "Glow"),
    QT_TRANSLATE_NOOP("ScreenLook", "Console colors"),
    QT_TRANSLATE_NOOP("ScreenLook", "Saturation"),
    QT_TRANSLATE_NOOP("ScreenLook", "Brightness"),
    QT_TRANSLATE_NOOP("ScreenLook", "Contrast"),
    QT_TRANSLATE_NOOP("ScreenLook", "Warmth"),
};

constexpr bool HasText(std::string_view text) {
    return std::ranges::any_of(TEXTS, [text](const char* known) { return text == known; });
}

constexpr bool HasAllTexts() {
    return std::ranges::all_of(ReadyLooks,
                               [](const ReadyLook& ready) {
                                   return HasText(ready.name) && HasText(ready.description);
                               }) &&
           std::ranges::all_of(Patterns, [](const Choice& it) { return HasText(it.label); }) &&
           std::ranges::all_of(ColorKinds, [](const Choice& it) { return HasText(it.label); }) &&
           std::ranges::all_of(Sliders, [](const SliderInfo& it) { return HasText(it.label); }) &&
           HasText(OwnLookName);
}
static_assert(HasAllTexts(), "TEXTS has to have every text of fusion/gfx/screen_look.h");

/// In a list of looks: the look as text, and its place in ReadyLooks. "Your own" comes after them.
constexpr int TextRole = Qt::UserRole;
constexpr int PlaceRole = Qt::UserRole + 1;
constexpr int OwnPlace = static_cast<int>(ReadyLooks.size());

QString NameAt(int place) {
    return Translated(place == OwnPlace ? OwnLookName
                                        : ReadyLooks[static_cast<std::size_t>(place)].name);
}

QString TextOf(const ScreenLook& look) {
    return QString::fromStdString(ToText(look));
}

/// The ready look with this pattern, to which its sliders go back. The one with the same colors if
/// there are more.
const ScreenLook& ReadyFor(const ScreenLook& look) {
    const ReadyLook* best = &ReadyLooks.front();
    for (const ReadyLook& ready : ReadyLooks) {
        if (ready.look.pattern != look.pattern) {
            continue;
        }
        if (best->look.pattern != look.pattern ||
            (best->look.colors != look.colors && ready.look.colors == look.colors)) {
            best = &ready;
        }
    }
    return best->look;
}

QString DriverProblem() {
    return Window::tr("The graphics driver could not draw a look, so looks stay off until the game "
                      "starts again. Another graphics API in the settings may help.");
}

/// A text of a few lines. A layout with an ordinary one gives all of it the height that it wants,
/// and in a small window the buttons would be out of sight instead of some sliders.
class Text final : public QLabel {
public:
    explicit Text(QWidget* parent) : QLabel(parent) {
        setWordWrap(true);
        setTextFormat(Qt::PlainText);
        setAlignment(Qt::AlignLeft | Qt::AlignTop);
    }

    bool hasHeightForWidth() const override {
        return false;
    }
    QSize sizeHint() const override {
        return {0, heightForWidth(width())};
    }
    QSize minimumSizeHint() const override {
        return sizeHint();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QLabel::resizeEvent(event);
        if (event->size().width() != event->oldSize().width()) {
            updateGeometry();
        }
    }
};

} // Anonymous namespace

QString Translated(const char* text) {
    return QCoreApplication::translate("ScreenLook", text);
}

QString Describe(const ScreenLook& look) {
    const ReadyLook* const ready = FindReady(look);
    return ready ? Translated(ready->description)
                 : Window::tr("Your own mix of a pattern, colors and sliders.");
}

QString DescribeWithNeeds(const ScreenLook& look) {
    QString text = Describe(look);
    if (!IsOff(look) && DriverFailed()) {
        text += QLatin1Char(' ') + DriverProblem();
    } else if (PixelsNeeded(look.pattern) > 0.0f) {
        text += QLatin1Char(' ') +
                Window::tr("The pattern needs a large picture and fades out in a small one.");
    }
    return text;
}

void Fill(QComboBox& list) {
    list.clear();
    for (std::size_t i = 0; i < ReadyLooks.size(); ++i) {
        const int place = static_cast<int>(i);
        list.addItem(NameAt(place), TextOf(ReadyLooks[i].look));
        list.setItemData(list.count() - 1, place, PlaceRole);
    }
}

void Select(QComboBox& list, const ScreenLook& look) {
    const ReadyLook* const ready = FindReady(look);
    const int place = ready ? static_cast<int>(ready - ReadyLooks.data()) : OwnPlace;
    int index = list.findData(place, PlaceRole);
    if (index < 0) {
        list.addItem(NameAt(place));
        index = list.count() - 1;
        list.setItemData(index, place, PlaceRole);
    }
    if (!ready) {
        list.setItemData(index, TextOf(look), TextRole);
    }
    list.setCurrentIndex(index);
}

std::optional<ScreenLook> Selected(const QComboBox& list) {
    if (!list.currentData(PlaceRole).isValid()) {
        return std::nullopt;
    }
    return Parse(list.currentData(TextRole).toString().toStdString());
}

void Retranslate(QComboBox& list) {
    for (int i = 0; i < list.count(); ++i) {
        if (const QVariant place = list.itemData(i, PlaceRole); place.isValid()) {
            list.setItemText(i, NameAt(place.toInt()));
        }
    }
}

bool Keep(const ScreenLook& look, bool only_this_game, const std::string& game, QtConfig& for_all) {
    auto& setting = Settings::values.screen_look;
    const bool had_own = !setting.UsingGlobal();
    setting.SetGlobal(!only_this_game);
    setting.SetValue(ToText(look));
    ShowSetting();
    const bool writes_game = !game.empty() && (only_this_game || had_own);
    const bool is_written = !writes_game || QtConfig::SaveScreenLookOfGame(game);
    return (only_this_game || for_all.SaveScreenLook()) && is_written;
}

Window::Window(const ScreenLook& look_, QWidget* parent) : Window(look_, std::nullopt, parent) {}

Window::Window(const ScreenLook& look_, Game game_, QWidget* parent)
    : Window(look_, std::optional{std::move(game_)}, parent) {}

Window::Window(const ScreenLook& look_, std::optional<Game> game_, QWidget* parent)
    : QDialog(parent), game{std::move(game_)}, look{look_} {
    const ReadyLook* const ready = FindReady(look);
    chosen = ready ? ready->look : ReadyFor(look);

    setWindowTitle(tr("Screen look"));

    list = new QComboBox(this);
    Fill(*list);
    list->setAccessibleName(windowTitle());
    description = new Text(this);
    warning = new Text(this);
    warning->hide();

    auto* const page = new QWidget;
    auto* const grid = new QGridLayout(page);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setColumnStretch(1, 1);
    int line = 0;
    const auto add_list = [&](const QString& name, const auto& choices) {
        auto* const box = new QComboBox(page);
        for (const Choice& choice : choices) {
            box->addItem(Translated(choice.label));
        }
        auto* const label = new QLabel(name, page);
        label->setBuddy(box);
        grid->addWidget(label, line, 0);
        grid->addWidget(box, line++, 1, 1, 2);
        return box;
    };
    const auto add_slider = [&](const SliderInfo& info) {
        Row& row = rows[static_cast<std::size_t>(info.slider)];
        row.name = new QLabel(Translated(info.label), page);
        row.slider = new QSlider(Qt::Horizontal, page);
        row.slider->setRange(info.min, info.max);
        row.slider->setSingleStep(info.step);
        row.slider->setPageStep(info.step * 10);
        row.slider->setAccessibleName(row.name->text());
        row.name->setBuddy(row.slider);
        row.value = new QLabel(page);
        row.value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        ConfigurationShared::KeepRoomFor(row.value,
                                         {QStringLiteral("200%"), QStringLiteral("-100")});
        grid->addWidget(row.name, line, 0);
        grid->addWidget(row.slider, line, 1);
        grid->addWidget(row.value, line++, 2);
        connect(row.slider, &QSlider::valueChanged, this, [this, slider = info.slider](int value) {
            if (!is_updating) {
                look[slider] = static_cast<s16>(value);
                OnChanged();
            }
        });
    };
    patterns = add_list(tr("Pattern"), Patterns);
    for (const SliderInfo& info : Sliders) {
        if (info.patterns != 0) {
            add_slider(info);
        }
    }
    colors = add_list(tr("Colors"), ColorKinds);
    for (const SliderInfo& info : Sliders) {
        if (info.patterns == 0) {
            add_slider(info);
        }
    }
    grid->setRowStretch(line, 1);
    // The columns stay where they are when other sliders come
    auto* const first = qobject_cast<QLabel*>(grid->itemAtPosition(0, 0)->widget());
    QStringList names{first->text()};
    for (const Row& row : rows) {
        names << row.name->text();
    }
    ConfigurationShared::KeepRoomFor(first, names);
    area = ConfigurationShared::Scrollable(page);

    const auto make_button = [this](const QString& text, const QString& tip = {}) {
        auto* const button = new QPushButton(text, this);
        button->setToolTip(tip);
        return button;
    };
    auto* const copy = make_button(tr("Copy as text"), tr("Copies a short text of this look, to "
                                                          "keep it or to send it to others."));
    auto* const paste = make_button(tr("Paste text"), tr("Takes the look from a text that was "
                                                         "copied."));
    auto* const reset =
        make_button(tr("Reset"), tr("Puts the sliders back. The pattern and the colors stay."));
    connect(copy, &QPushButton::clicked, this, &Window::CopyText);
    connect(paste, &QPushButton::clicked, this, &Window::PasteText);
    connect(reset, &QPushButton::clicked, this, &Window::ResetSliders);
    note = new Text(this);

    auto* const tools = new QHBoxLayout;
    tools->addWidget(copy, 1);
    tools->addWidget(paste, 1);
    tools->addWidget(reset, 1);
    auto* const buttons = new QHBoxLayout;
    auto* const cancel = make_button(tr("Cancel"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    buttons->addWidget(cancel, 1);
    if (game) {
        auto* const all = make_button(tr("All games"), tr("Keeps this look for all games."));
        main_button = make_button(tr("Only this game"), tr("Keeps this look for this game. The "
                                                           "others stay as they are."));
        const auto keep = [this](bool only_this_game) {
            if (game->keep) {
                game->keep(look, only_this_game);
            }
            accept();
        };
        connect(all, &QPushButton::clicked, this, [keep] { keep(false); });
        connect(main_button, &QPushButton::clicked, this, [keep] { keep(true); });
        buttons->addWidget(all, 1);
        buttons->addWidget(main_button, 1);
        if (!game->can_have_own) {
            main_button->setEnabled(false);
            main_button->setToolTip(tr("This program cannot have settings of its own."));
            main_button = all;
        }
    } else {
        main_button = make_button(tr("OK"));
        connect(main_button, &QPushButton::clicked, this, &QDialog::accept);
        buttons->addWidget(main_button, 1);
        hint = tr("To see every change at once, open this window while a game runs: "
                  "View > Screen look...");
        note->setText(hint);
    }
    main_button->setDefault(true);

    setMinimumWidth(fontMetrics().height() * 22);
    auto* const layout = new QVBoxLayout(this);
    layout->addWidget(list);
    layout->addWidget(description);
    layout->addWidget(warning);
    layout->addWidget(area, 1);
    layout->addLayout(tools);
    layout->addWidget(note);
    layout->addLayout(buttons);

    connect(list, &QComboBox::currentIndexChanged, this, [this] {
        if (const auto selected = Selected(*list); selected && !is_updating) {
            look = *selected;
            OnChanged();
        }
    });
    connect(patterns, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (!is_updating) {
            look.pattern = static_cast<Pattern>(index);
            OnChanged();
        }
    });
    connect(colors, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (!is_updating) {
            look.colors = static_cast<Colors>(index);
            OnChanged();
        }
    });

    room_timer = new QTimer(this);
    room_timer->setInterval(400);
    connect(room_timer, &QTimer::timeout, this, &Window::UpdateRoom);
    if (game) {
        tried_before = Tried();
        is_trying = true;
        Try(look);
        room_timer->start();
    }
    Update();
    list->setFocus();
}

Window::~Window() {
    if (is_trying) {
        EndTrial();
    }
}

void Window::SetLook(const ScreenLook& look_) {
    look = look_;
    OnChanged();
}

void Window::OnChanged() {
    if (const ReadyLook* const ready = FindReady(look)) {
        chosen = ready->look;
    }
    if (is_trying) {
        Try(look);
    }
    note->setText(hint);
    Update();
}

void Window::Update() {
    is_updating = true;
    Select(*list, look);
    patterns->setCurrentIndex(static_cast<int>(look.pattern));
    colors->setCurrentIndex(static_cast<int>(look.colors));
    for (const SliderInfo& info : Sliders) {
        const Row& row = rows[static_cast<std::size_t>(info.slider)];
        const int value = look[info.slider];
        row.slider->setValue(value);
        row.value->setText(info.is_percent ? QStringLiteral("%1%").arg(value)
                                           : QString::number(value));
        const bool applies = Applies(look, info.slider);
        row.name->setVisible(applies);
        row.slider->setVisible(applies);
        row.value->setVisible(applies);
    }
    is_updating = false;
    area->updateGeometry(); // It does not notice by itself that the page has another size
    description->setText(game ? Describe(look) : DescribeWithNeeds(look));
    note->setVisible(!note->text().isEmpty());
    UpdateRoom();
}

void Window::UpdateRoom() {
    if (!game) {
        return;
    }
    QString text;
    const auto mode = Settings::values.render_3d.GetValue();
    if (IsOff(look)) {
        // Nothing to see anyway
    } else if (Settings::GetWorkingGraphicsAPI() == Settings::GraphicsAPI::Software) {
        text = tr("Looks can only be seen with OpenGL and Vulkan, not with the software renderer.");
    } else if (DriverFailed()) {
        text = DriverProblem();
    } else if (mode == Settings::StereoRenderOption::Anaglyph ||
               mode == Settings::StereoRenderOption::Interlaced ||
               mode == Settings::StereoRenderOption::ReverseInterlaced) {
        text = tr("Looks cannot be seen with the 3D modes Anaglyph and Interlaced.");
    } else if (game->pixels_per_cell && !HasRoom(look, game->pixels_per_cell())) {
        text = tr("The picture is too small for this look. Make the window larger or show one "
                  "screen.");
    }
    if (text != warning->text()) {
        warning->setText(text);
        warning->setVisible(!text.isEmpty());
    }
}

void Window::FitHeight() {
    if (!isWindow() || !isVisible() || size_by_player) {
        return;
    }
    layout()->activate();
    const QRect room = screen()->availableGeometry();
    const int frame = frameGeometry().height() - height();
    resize(width(), std::min(layout()->totalSizeHint().height(), room.height() - frame));
    is_fitted = true;
    if (const int below = frameGeometry().bottom() - room.bottom(); below > 0) {
        move(x(), y() - below);
    }
}

void Window::ResetSliders() {
    const ScreenLook& start = chosen.pattern == look.pattern ? chosen : ReadyFor(look);
    look.values = start.values;
    OnChanged();
}

void Window::CopyText() {
    const QString text = TextOf(look);
    QGuiApplication::clipboard()->setText(text);
    note->setText(tr("Copied: %1").arg(text));
    Update();
}

void Window::PasteText() {
    const std::string text = QGuiApplication::clipboard()->text().left(4096).toStdString();
    if (HasLook(text)) {
        SetLook(Parse(text));
        return;
    }
    note->setText(tr("There is no look in the text that was copied."));
    Update();
}

void Window::PlaceBeside(const QWidget& other) {
    adjustSize();
    const QScreen* const on = other.screen();
    if (!on) {
        return;
    }
    const QRect room = on->availableGeometry();
    const QRect there = other.frameGeometry();
    constexpr int GAP = 8;
    // Not known before it has been shown
    const QSize size = this->size() + (other.frameSize() - other.size());
    int x = there.right() + GAP;
    if (x + size.width() > room.right()) {
        x = there.left() - GAP - size.width();
        if (x < room.left()) {
            x = room.right() - size.width() - GAP; // Over the right edge of the picture
        }
    }
    const int y = std::clamp(there.top() + (there.height() - size.height()) / 2, room.top(),
                             std::max(room.top(), room.bottom() - size.height()));
    move(x, y);
}

void Window::done(int result) {
    room_timer->stop();
    if (is_trying) {
        is_trying = false;
        if (result == QDialog::Accepted || !tried_before) {
            EndTrial();
        } else {
            Try(*tried_before);
        }
    }
    QDialog::done(result);
}

bool Window::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        // Escape, the digits and so on are for this window. The other keys (F9 ...) and those with
        // Ctrl still do what they do in the game, to try a look with another layout.
        auto* const key = static_cast<QKeyEvent*>(event);
        const bool is_function_key = key->key() >= Qt::Key_F1 && key->key() <= Qt::Key_F35;
        if (!is_function_key &&
            !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            event->accept();
            return true;
        }
    }
    if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) {
        QTimer::singleShot(0, this, &Window::FitHeight);
    } else if (event->type() == QEvent::Resize && event->spontaneous() && is_fitted) {
        size_by_player = true; // The ones from here are not spontaneous
    }
    return QDialog::event(event);
}

} // namespace ScreenLooks
