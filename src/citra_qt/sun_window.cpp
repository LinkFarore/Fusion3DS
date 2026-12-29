// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <utility>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include "citra_qt/configuration/config.h"
#include "citra_qt/configuration/configuration_shared.h"
#include "citra_qt/sun_window.h"

namespace SunWindow {

namespace {

using Settings::Sun;

struct Slider {
    s32 Sun::*value;
    int min;
    int max;
    int step;
};

/// The limits are those of the settings.
constexpr std::array Sliders{
    Slider{&Sun::direction, 0, 360, 5},
    Slider{&Sun::height, -40, 30, 1},
    Slider{&Sun::darkness, 50, 150, 5},
};

QString ValueText(const Slider& slider, int value) {
    if (slider.value == &Sun::direction && value == 0) {
        return Window::tr("Automatic");
    }
    if (slider.value == &Sun::darkness) {
        return QStringLiteral("%1%").arg(value);
    }
    const QString sign =
        slider.value == &Sun::height && value > 0 ? QStringLiteral("+") : QString{};
    return sign + QStringLiteral("%1\u00B0").arg(value);
}

/// Why no shadows can be seen, whatever is chosen here, or nothing
QString Problem() {
    if (Settings::GetWorkingGraphicsAPI() == Settings::GraphicsAPI::Software) {
        return Window::tr("Sun Shadows can only be seen with OpenGL and Vulkan, not with the "
                          "software renderer.");
    }
    if (!Settings::values.use_hw_shader.GetValue() ||
        Settings::GetAntiAliasingSampleCount(Settings::values.antialiasing.GetValue()) > 1) {
        return Window::tr("Sun Shadows need hardware shaders, and hardware anti-aliasing has to be "
                          "off.");
    }
    return {};
}

} // Anonymous namespace

bool Keep(const Sun& sun, bool only_this_game, const std::string& game, QtConfig& for_all) {
    auto& values = Settings::values;
    bool had_own = false;
    const auto set = [&](auto& setting, auto value) {
        had_own = had_own || !setting.UsingGlobal();
        setting.SetGlobal(!only_this_game);
        setting.SetValue(value);
    };
    set(values.sun_shadows, sun.shadows);
    set(values.sun_direction, sun.direction);
    set(values.sun_height, sun.height);
    set(values.sun_darkness, sun.darkness);
    Settings::TrySun({});
    const bool writes_game = !game.empty() && (only_this_game || had_own);
    const bool is_written = !writes_game || QtConfig::SaveSunOfGame(game);
    return (only_this_game || for_all.SaveSun()) && is_written;
}

Window::Window(Game game_, QWidget* parent)
    : BesideWindow(parent), game{std::move(game_)}, before{Settings::GetSun()}, sun{before} {
    setWindowTitle(tr("Sun shadows"));

    auto* const grid = new QGridLayout;
    grid->setColumnStretch(1, 1);
    list = new QComboBox(this);
    list->addItems({tr("Off"), tr("Normal"), tr("Strong")});
    auto* const list_name = new QLabel(tr("Shadows"), this);
    list_name->setBuddy(list);
    grid->addWidget(list_name, 0, 0);
    grid->addWidget(list, 0, 1, 1, 2);
    const std::array names{tr("Direction"), tr("Height"), tr("Darkness")};
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const Slider& slider = Sliders[i];
        const int line = static_cast<int>(i) + 1;
        Row& row = rows[i];
        row.name = new QLabel(names[i], this);
        row.slider = new QSlider(Qt::Horizontal, this);
        row.slider->setRange(slider.min, slider.max);
        row.slider->setSingleStep(slider.step);
        row.slider->setPageStep(slider.step * 10);
        row.slider->setAccessibleName(names[i]);
        row.name->setBuddy(row.slider);
        row.value = new QLabel(this);
        row.value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        ConfigurationShared::KeepRoomFor(row.value,
                                         {ValueText(Sliders[0], 0), ValueText(slider, 360)});
        grid->addWidget(row.name, line, 0);
        grid->addWidget(row.slider, line, 1);
        grid->addWidget(row.value, line, 2);
        connect(row.slider, &QSlider::valueChanged, this, [this, part = slider.value](int value) {
            if (!is_updating) {
                sun.*part = value;
                OnChanged();
            }
        });
    }
    note = new WrappedText(this);

    const auto make_button = [this](const QString& text, const QString& tip = {}) {
        auto* const button = new QPushButton(text, this);
        button->setToolTip(tip);
        return button;
    };
    auto* const reset =
        make_button(tr("Reset"), tr("Puts the sun back where it was at first. The choice of the "
                                    "shadows stays."));
    connect(reset, &QPushButton::clicked, this, [this] {
        sun = {.shadows = sun.shadows};
        OnChanged();
    });
    auto* const cancel = make_button(tr("Cancel"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto* const all = make_button(tr("All games"), tr("Keeps this sun for all games."));
    auto* const one = make_button(tr("Only this game"),
                                  tr("Keeps this sun for this game. The others stay as they are."));
    const auto keep = [this](bool only_this_game) {
        if (game.keep) {
            game.keep(sun, only_this_game);
        }
        accept();
    };
    connect(all, &QPushButton::clicked, this, [keep] { keep(false); });
    connect(one, &QPushButton::clicked, this, [keep] { keep(true); });
    if (!game.can_have_own) {
        one->setEnabled(false);
        one->setToolTip(tr("This program cannot have settings of its own."));
    }
    (game.can_have_own ? one : all)->setDefault(true);

    auto* const tools = new QHBoxLayout;
    tools->addWidget(reset);
    tools->addStretch(1);
    auto* const buttons = new QHBoxLayout;
    for (QPushButton* const button : {cancel, all, one}) {
        buttons->addWidget(button, 1);
    }

    setMinimumWidth(fontMetrics().height() * 22);
    auto* const layout = new QVBoxLayout(this);
    layout->addLayout(grid);
    layout->addStretch(1);
    layout->addLayout(tools);
    layout->addWidget(note);
    layout->addLayout(buttons);

    connect(list, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (!is_updating) {
            sun.shadows = static_cast<Settings::SunShadows>(index);
            OnChanged();
        }
    });

    // The game can be paused and go on, and settings can change, while this is open.
    note_timer = new QTimer(this);
    note_timer->setInterval(400);
    connect(note_timer, &QTimer::timeout, this, &Window::UpdateNote);
    note_timer->start();
    Update();
    list->setFocus();
}

Window::~Window() {
    Settings::TrySun({});
}

void Window::OnChanged() {
    Settings::TrySun(sun);
    Update();
}

void Window::Update() {
    is_updating = true;
    list->setCurrentIndex(static_cast<int>(sun.shadows));
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const int value = sun.*Sliders[i].value;
        rows[i].slider->setValue(value);
        rows[i].value->setText(ValueText(Sliders[i], value));
        for (QWidget* const widget :
             std::initializer_list<QWidget*>{rows[i].name, rows[i].slider, rows[i].value}) {
            widget->setEnabled(sun.shadows != Settings::SunShadows::Off);
        }
    }
    is_updating = false;
    UpdateNote();
}

void Window::UpdateNote() {
    QString text = Problem();
    if (!text.isEmpty()) {
        // Nothing here can be seen
    } else if (game.is_paused && game.is_paused()) {
        text = tr("The game is paused. The shadows change with its next picture.");
    } else {
        text =
            tr("The game does not tell where its sun is, so shadows can fall another way than the "
               "light in its pictures. Automatic puts the sun behind the camera when a place "
               "appears. The other directions belong to the place itself.");
    }
    if (text != note->text()) {
        note->setText(text);
    }
}

void Window::OnSettingsClosed() {
    const auto& values = Settings::values;
    const Sun now{values.sun_shadows.GetValue(), values.sun_direction.GetValue(),
                  values.sun_height.GetValue(), values.sun_darkness.GetValue()};
    if (now != before) {
        reject();
    }
}

void Window::done(int result) {
    note_timer->stop();
    Settings::TrySun({});
    QDialog::done(result);
}

} // namespace SunWindow
