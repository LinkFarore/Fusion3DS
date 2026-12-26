// Copyright 2020 yuzu Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <QCheckBox>
#include <QEvent>
#include <QFontMetrics>
#include <QLabel>
#include <QObject>
#include <QScrollArea>
#include <QScrollBar>
#include <QString>
#include <QTreeView>
#include "citra_qt/configuration/configuration_shared.h"
#include "citra_qt/configuration/configure_per_game.h"
#include "common/settings.h"
#include "fusion/launcher/style.h"

namespace {

/// As wide as its page, but as low as one likes
class PageScroller final : public QScrollArea {
public:
    explicit PageScroller(QWidget* page) {
        setFrameShape(QFrame::NoFrame);
        setFocusPolicy(Qt::NoFocus);
        setWidgetResizable(true);
        setWidget(page);
        // Shows what is behind it, like the page without it
        viewport()->setAutoFillBackground(false);
        page->setAutoFillBackground(false);
    }

    QSize sizeHint() const override {
        if (!widget()) {
            return QScrollArea::sizeHint();
        }
        return widget()->sizeHint().expandedTo(widget()->minimumSizeHint()) +
               QSize(verticalScrollBar()->sizeHint().width(), 0);
    }

    QSize minimumSizeHint() const override {
        if (!widget()) {
            return QScrollArea::minimumSizeHint();
        }
        const int least = widget()->minimumSizeHint().expandedTo(widget()->minimumSize()).width();
        return {least + verticalScrollBar()->sizeHint().width(), fontMetrics().height() * 12};
    }
};

/// What is in the area changes with the font and the settings
class WidthKeeper final : public QObject {
public:
    explicit WidthKeeper(QScrollArea* area_) : QObject(area_), area{area_} {
        area->widget()->installEventFilter(this);
        Keep();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::LayoutRequest) {
            Keep();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void Keep() {
        area->setMinimumWidth(area->widget()->minimumSizeHint().width() + 2 * area->frameWidth() +
                              area->verticalScrollBar()->sizeHint().width());
    }

    QScrollArea* const area;
};

/// The font of a page changes with the size of the window
class RoomKeeper final : public QObject {
public:
    RoomKeeper(QLabel* label_, const QStringList& texts_)
        : QObject(label_), label{label_}, texts{texts_} {
        label->installEventFilter(this);
        Keep();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::FontChange) {
            Keep();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void Keep() {
        const QFontMetrics metrics(label->font());
        int width = 0;
        for (const QString& text : texts) {
            width = std::max(width, metrics.horizontalAdvance(text));
        }
        label->setMinimumWidth(width + 2);
    }

    QLabel* const label;
    const QStringList texts;
};

} // Anonymous namespace

void ConfigurationShared::ApplyPerGameSetting(Settings::SwitchableSetting<bool>* setting,
                                              const QCheckBox* checkbox,
                                              const CheckState& tracker) {
    if (Settings::IsConfiguringGlobal() && setting->UsingGlobal()) {
        setting->SetValue(checkbox->checkState());
    } else if (!Settings::IsConfiguringGlobal()) {
        if (tracker == CheckState::Global) {
            setting->SetGlobal(true);
        } else {
            setting->SetGlobal(false);
            setting->SetValue(checkbox->checkState());
        }
    }
}

void ConfigurationShared::SetPerGameSetting(QCheckBox* checkbox,
                                            const Settings::SwitchableSetting<bool>* setting) {
    if (setting->UsingGlobal()) {
        checkbox->setCheckState(Qt::PartiallyChecked);
    } else {
        checkbox->setCheckState(setting->GetValue() ? Qt::Checked : Qt::Unchecked);
    }
}

void ConfigurationShared::SetHighlight(QWidget* widget, bool highlighted) {
    if (Fusion::Launcher::CurrentStyle()) {
        Fusion::Launcher::SetMarked(widget, highlighted);
    } else if (highlighted) {
        widget->setStyleSheet(QStringLiteral("QWidget#%1 { background-color:rgba(0,203,255,0.5) }")
                                  .arg(widget->objectName()));
    } else {
        widget->setStyleSheet(QStringLiteral("QWidget#%1 { background-color:rgba(0,0,0,0) }")
                                  .arg(widget->objectName()));
    }
    widget->show();
}

void ConfigurationShared::SetColoredTristate(QCheckBox* checkbox,
                                             const Settings::SwitchableSetting<bool>& setting,
                                             CheckState& tracker) {
    if (setting.UsingGlobal()) {
        tracker = CheckState::Global;
    } else {
        tracker = (setting.GetValue() == setting.GetValue(true)) ? CheckState::On : CheckState::Off;
    }
    SetHighlight(checkbox, tracker != CheckState::Global);
    QObject::connect(checkbox, &QCheckBox::clicked, checkbox, [checkbox, setting, &tracker] {
        tracker = static_cast<CheckState>((static_cast<int>(tracker) + 1) %
                                          static_cast<int>(CheckState::Count));
        if (tracker == CheckState::Global) {
            checkbox->setChecked(setting.GetValue(true));
        }
        SetHighlight(checkbox, tracker != CheckState::Global);
    });
}

void ConfigurationShared::SetColoredTristate(QCheckBox* checkbox, bool global, bool state,
                                             bool global_state, CheckState& tracker) {
    if (global) {
        tracker = CheckState::Global;
    } else {
        tracker = (state == global_state) ? CheckState::On : CheckState::Off;
    }
    SetHighlight(checkbox, tracker != CheckState::Global);
    QObject::connect(checkbox, &QCheckBox::clicked, checkbox, [checkbox, global_state, &tracker] {
        tracker = static_cast<CheckState>((static_cast<int>(tracker) + 1) %
                                          static_cast<int>(CheckState::Count));
        if (tracker == CheckState::Global) {
            checkbox->setChecked(global_state);
        }
        SetHighlight(checkbox, tracker != CheckState::Global);
    });
}

void ConfigurationShared::SetColoredComboBox(QComboBox* combobox, QWidget* target, int global) {
    InsertGlobalItem(combobox, global);
    QObject::connect(combobox, qOverload<int>(&QComboBox::activated), target,
                     [target](int index) { SetHighlight(target, index != 0); });
}

void ConfigurationShared::InsertGlobalItem(QComboBox* combobox, int global_index) {
    const QString use_global_text =
        ConfigurePerGame::tr("Use global configuration (%1)").arg(combobox->itemText(global_index));
    combobox->insertItem(ConfigurationShared::USE_GLOBAL_INDEX, use_global_text);
    combobox->insertSeparator(ConfigurationShared::USE_GLOBAL_SEPARATOR_INDEX);
}

void ConfigurationShared::KeepRoomFor(QLabel* label, const QStringList& texts) {
    new RoomKeeper(label, texts);
}

void ConfigurationShared::KeepWidthOf(QScrollArea* area) {
    new WidthKeeper(area);
}

QWidget* ConfigurationShared::Scrollable(QWidget* page) {
    if (page->findChild<QScrollArea*>() || page->findChild<QTreeView*>()) {
        return page;
    }
    QWidget* const viewport = page->parentWidget();
    auto* const known = viewport ? dynamic_cast<PageScroller*>(viewport->parentWidget()) : nullptr;
    return known ? known : new PageScroller(page);
}
