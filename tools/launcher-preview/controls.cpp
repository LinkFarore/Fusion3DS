// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <functional>
#include <memory>
#include <tuple>
#include <vector>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include "controls.h"
#include "fusion/launcher/style.h"
#include "fusion/launcher/style_parts.h"

using namespace Fusion::Launcher;

namespace {

enum State { Normal, Hover, Pressed, Focus, Disabled, StateCount };

QString Text(const char* text) {
    return QString::fromUtf8(text);
}

QString Name(const QWidget* widget) {
    return QString::fromUtf8(widget->metaObject()->className());
}

/// Pictures of things that are windows of their own, or that have the focus,
/// which only one widget can have at a time.
struct Extra {
    QWidget* place;
    std::function<QPixmap()> paint;
};

class Gallery final : public QWidget {
public:
    Gallery() {
        auto* const columns = new QHBoxLayout(this);
        columns->setSpacing(14);
        columns->addWidget(States());
        auto* const middle = new QVBoxLayout;
        middle->addWidget(Page());
        middle->addWidget(Lists(), 1);
        columns->addLayout(middle, 1);
        auto* const right = new QVBoxLayout;
        right->addWidget(Popups(), 1);
        right->addWidget(Bars());
        columns->addLayout(right);
        auto* const last = new QVBoxLayout;
        last->addWidget(Marked());
        last->addWidget(Rest());
        last->addWidget(Calendar());
        last->addStretch();
        columns->addLayout(last);
    }

    QImage Paint() {
        show();
        QApplication::setActiveWindow(this);
        QApplication::processEvents();
        QPixmap picture = grab();
        setAttribute(Qt::WA_KeyboardFocusChange);
        QPainter painter(&picture);
        for (QWidget* const widget : with_focus) {
            widget->setFocus(Qt::TabFocusReason);
            setAttribute(Qt::WA_KeyboardFocusChange);
            QApplication::processEvents();
            const QRect area(widget->mapTo(this, QPoint(0, 0)), widget->size());
            painter.drawPixmap(area.topLeft(), grab(area));
        }
        for (const Extra& extra : extras) {
            const QPixmap popup = extra.paint();
            painter.drawPixmap(extra.place->mapTo(this, QPoint(0, 0)), popup);
        }
        painter.end();
        return picture.toImage();
    }

private:
    /// A row with one control in each state.
    void Row(QGridLayout* grid, const char* name, const std::function<QWidget*()>& make) {
        const int row = grid->rowCount();
        grid->addWidget(new QLabel(Text(name)), row, 0);
        for (int state = 0; state < StateCount; ++state) {
            QWidget* const widget = make();
            if (state == Hover) {
                widget->setAttribute(Qt::WA_UnderMouse);
            } else if (state == Pressed) {
                if (auto* const button = qobject_cast<QAbstractButton*>(widget)) {
                    button->setDown(true);
                } else if (auto* const slider = qobject_cast<QAbstractSlider*>(widget)) {
                    slider->setSliderDown(true);
                }
            } else if (state == Focus) {
                with_focus.push_back(widget);
            } else if (state == Disabled) {
                widget->setEnabled(false);
            }
            grid->addWidget(widget, row, state + 1);
        }
    }

    QWidget* States() {
        auto* const group = new QGroupBox(Text("States"));
        auto* const grid = new QGridLayout(group);
        const QStringList titles{Text("Normal"), Text("Hover"), Text("Pressed"), Text("Focus"),
                                 Text("Disabled")};
        for (int i = 0; i < titles.size(); ++i) {
            grid->addWidget(new QLabel(titles[i]), 0, i + 1, Qt::AlignCenter);
        }
        Row(grid, "Main button", [] {
            auto* const button = new QPushButton(Text("Launch"));
            button->setDefault(true);
            // Each stands for the main button of a window of its own
            auto* const panel = new QDialog;
            panel->setWindowFlags(Qt::Widget);
            auto* const layout = new QVBoxLayout(panel);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->addWidget(button);
            panel->setFocusProxy(button);
            return panel;
        });
        Row(grid, "Button", [] { return new QPushButton(Text("Cancel")); });
        Row(grid, "Switched on", [] {
            auto* const button = new QPushButton(Text("Turbo"));
            button->setCheckable(true);
            button->setChecked(true);
            return button;
        });
        Row(grid, "Flat", [] {
            auto* const button = new QPushButton(Text("More"));
            button->setFlat(true);
            return button;
        });
        Row(grid, "With a menu", [] {
            auto* const button = new QPushButton(Text("Add"));
            button->setMenu(new QMenu(button));
            return button;
        });
        Row(grid, "With an icon", [] {
            return new QPushButton(qApp->style()->standardIcon(QStyle::SP_DirIcon), Text("Folder"));
        });
        Row(grid, "Tool button", [] {
            auto* const button = new QToolButton;
            button->setText(Text("..."));
            return button;
        });
        Row(grid, "Tool, flat", [] {
            auto* const button = new QToolButton;
            button->setIcon(qApp->style()->standardIcon(QStyle::SP_BrowserReload));
            button->setAutoRaise(true);
            return button;
        });
        for (const auto& [name, checked] :
             {std::pair{"Switch, off", Qt::Unchecked}, std::pair{"Switch, on", Qt::Checked},
              std::pair{"Switch, global", Qt::PartiallyChecked}}) {
            Row(grid, name, [state = checked] {
                auto* const box = new QCheckBox(Text("Enable"));
                box->setTristate(state == Qt::PartiallyChecked);
                box->setCheckState(state);
                return box;
            });
        }
        for (const bool on : {false, true}) {
            Row(grid, on ? "Radio, on" : "Radio, off", [on] {
                auto* const button = new QRadioButton(Text("Choice"));
                button->setAutoExclusive(false);
                button->setChecked(on);
                return button;
            });
        }
        Row(grid, "Combo box", [] {
            auto* const box = new QComboBox;
            box->addItems({Text("Native"), Text("2x")});
            return box;
        });
        Row(grid, "Text", [] { return new QLineEdit(Text("FUSION")); });
        Row(grid, "Hint", [] {
            auto* const edit = new QLineEdit;
            edit->setPlaceholderText(Text("Room name"));
            return edit;
        });
        Row(grid, "Read only", [] {
            auto* const edit = new QLineEdit(Text("0004000000F0"));
            edit->setReadOnly(true);
            return edit;
        });
        Row(grid, "Number", [] {
            auto* const box = new QSpinBox;
            box->setSuffix(Text(" %"));
            box->setMaximum(400);
            box->setValue(100);
            return box;
        });
        Row(grid, "Time", [] { return new QTimeEdit(QTime(12, 30)); });
        Row(grid, "Slider", [] {
            auto* const slider = new QSlider(Qt::Horizontal);
            slider->setValue(60);
            return slider;
        });
        Row(grid, "With marks", [] {
            auto* const slider = new QSlider(Qt::Horizontal);
            slider->setTickPosition(QSlider::TicksBelow);
            slider->setValue(30);
            return slider;
        });
        grid->setRowStretch(grid->rowCount(), 1);
        return group;
    }

    QWidget* Page() {
        auto* const tabs = new QTabWidget;
        auto* const page = new QWidget;
        auto* const layout = new QHBoxLayout(page);
        auto* const group = new QGroupBox(Text("Renderer"));
        auto* const form = new QFormLayout(group);
        auto* const resolution = new QComboBox;
        resolution->addItem(Text("Native (400x240)"));
        form->addRow(Text("Internal Resolution"), resolution);
        auto* const speed = new QSlider(Qt::Horizontal);
        speed->setValue(40);
        form->addRow(Text("Emulation Speed"), speed);
        auto* const filter = new QCheckBox(Text("Enable Linear Filtering"));
        filter->setChecked(true);
        SetMarked(filter, true);
        form->addRow(filter);
        auto* const nested = new QGroupBox(Text("Diagonals"));
        auto* const keys = new QGridLayout(nested);
        for (int i = 0; i < 4; ++i) {
            keys->addWidget(new QPushButton(i ? Text("[not set]") : Text("F")), i / 2, i % 2);
        }
        form->addRow(nested);
        layout->addWidget(group);

        auto* const second = new QVBoxLayout;
        auto* const optional = new QGroupBox(Text("Custom Layout"));
        optional->setCheckable(true);
        auto* const inside = new QFormLayout(optional);
        inside->addRow(Text("Width"), new QSpinBox);
        inside->addRow(Text("Scale"), new QDoubleSpinBox);
        second->addWidget(optional);
        auto* const off = new QGroupBox(Text("Switched off"));
        off->setCheckable(true);
        off->setChecked(false);
        auto* const inside_off = new QFormLayout(off);
        inside_off->addRow(Text("Port"), new QLineEdit(Text("24872")));
        second->addWidget(off);
        auto* const progress = new QProgressBar;
        progress->setValue(48);
        second->addWidget(progress);
        auto* const thin = new QProgressBar;
        thin->setValue(30);
        thin->setTextVisible(false);
        second->addWidget(thin);
        second->addStretch();
        layout->addLayout(second);

        tabs->addTab(page, Text("Enhancements"));
        tabs->addTab(new QWidget, Text("Layout"));
        tabs->addTab(new QWidget, Text("Advanced"));
        auto* const outer = new QWidget;
        auto* const all = new QVBoxLayout(outer);
        all->setContentsMargins(0, 0, 0, 0);
        all->addWidget(tabs);
        auto* const narrow = new QTabBar;
        for (const char* const name : {"General", "System", "Graphics", "Audio", "Controls",
                                       "Network", "Debug", "Storage"}) {
            narrow->addTab(Text(name));
        }
        narrow->setCurrentIndex(2);
        narrow->setMaximumWidth(440);
        all->addWidget(narrow);
        return outer;
    }

    QWidget* Lists() {
        auto* const all = new QWidget;
        auto* const layout = new QHBoxLayout(all);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* const pages = new QListWidget;
        pages->setObjectName(Text("selectorList"));
        pages->addItems(
            {Text("General"), Text("System"), Text("Graphics"), Text("Audio"), Text("Controls")});
        pages->setCurrentRow(2);
        pages->setFixedWidth(150);
        layout->addWidget(pages);

        auto* const column = new QVBoxLayout;
        auto* const tree = new QTreeWidget;
        tree->setHeaderLabels({Text("Action"), Text("Hotkey")});
        auto* const main = new QTreeWidgetItem(tree, {Text("Main Window")});
        for (int i = 0; i < 9; ++i) {
            new QTreeWidgetItem(main, {Text("Action %1").arg(i + 1), Text("Ctrl+%1").arg(i + 1)});
        }
        new QTreeWidgetItem(new QTreeWidgetItem(tree, {Text("Movie")}), {Text("Play"), Text("F8")});
        main->setExpanded(true);
        main->child(1)->setSelected(true);
        main->child(2)->setCheckState(0, Qt::Checked);
        main->child(3)->setCheckState(0, Qt::Unchecked);
        main->child(4)->setDisabled(true);
        tree->setSortingEnabled(true);
        tree->sortByColumn(0, Qt::AscendingOrder);
        tree->header()->resizeSection(0, 190);
        column->addWidget(tree, 3);
        auto* const table = new QTableWidget(2, 3);
        table->setHorizontalHeaderLabels({Text("Room"), Text("Host"), Text("Players")});
        table->verticalHeader()->hide();
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        for (int i = 0; i < 6; ++i) {
            table->setItem(i / 3, i % 3, new QTableWidgetItem(Text("Cell %1").arg(i + 1)));
        }
        table->selectRow(1);
        table->horizontalHeader()->setStretchLastSection(true);
        column->addWidget(table, 2);
        layout->addLayout(column, 2);

        auto* const text = new QVBoxLayout;
        auto* const edit = new QPlainTextEdit(
            Text("[ 12.0] Service.FS <Info>\n[ 12.1] HW.GPU <Warning>\n[ 12.2] "
                 "Kernel <Info>\n") +
            Text("A longer line that does not fit into the field at all\n").repeated(8));
        edit->setLineWrapMode(QPlainTextEdit::NoWrap);
        text->addWidget(edit);
        with_focus.push_back(edit);
        layout->addLayout(text, 1);
        return all;
    }

    QWidget* Popups() {
        auto* const all = new QWidget;
        all->setFixedWidth(400);
        auto* const layout = new QVBoxLayout(all);
        layout->setContentsMargins(0, 0, 0, 0);
        const auto place = [&](int height, std::function<QPixmap()> paint) {
            auto* const widget = new QWidget;
            widget->setFixedHeight(height);
            layout->addWidget(widget);
            extras.push_back({widget, std::move(paint)});
        };
        place(300, [] {
            QMenu menu;
            menu.addAction(Text("Load File..."))->setShortcut(QKeySequence(Text("Ctrl+O")));
            QMenu* const recent = menu.addMenu(Text("Recent Files"));
            recent->addAction(Text("One"));
            menu.addSection(Text("View"));
            const auto check = [&menu](const char* name, bool on) {
                QAction* const action = menu.addAction(Text(name));
                action->setCheckable(true);
                action->setChecked(on);
                return action;
            };
            check("Show Status Bar", true)->setShortcut(QKeySequence(Text("Ctrl+S")));
            menu.setActiveAction(check("Show Filter Bar", true));
            check("Fullscreen", false);
            menu.addSeparator();
            auto* const group = new QActionGroup(&menu);
            group->addAction(check("Default", true));
            group->addAction(check("Single Screen", false));
            menu.addAction(Text("Stop"))->setEnabled(false);
            menu.ensurePolished();
            menu.resize(menu.sizeHint());
            return menu.grab();
        });
        place(178, [this] {
            auto* const box = new QComboBox(this);
            for (int i = 1; i <= 14; ++i) {
                box->addItem(i == 1 ? Text("Native (400x240)")
                                    : Text("%1x Native (%2x%3)").arg(i).arg(400 * i).arg(240 * i));
            }
            box->setCurrentIndex(1);
            box->setMaxVisibleItems(5);
            box->resize(270, box->sizeHint().height());
            box->show();
            box->showPopup();
            box->view()->setCurrentIndex(box->model()->index(2, 0));
            QApplication::processEvents();
            const QPixmap picture = box->view()->window()->grab();
            box->hidePopup();
            box->deleteLater();
            return picture;
        });
        place(56, [this] {
            QToolTip::showText(mapToGlobal(QPoint(10, 10)),
                               Text("Current emulation speed.\nHigher is faster."), this);
            QPixmap picture;
            for (QWidget* const widget : QApplication::topLevelWidgets()) {
                if (widget->inherits("QTipLabel")) {
                    picture = widget->grab();
                }
            }
            QToolTip::hideText();
            return picture;
        });
        for (const auto& [icon, text] :
             {std::pair{QMessageBox::Question, "The application is still running. "
                                               "Would you like to stop emulation?"},
              std::pair{QMessageBox::Critical, "The file could not be read."}}) {
            place(134, [kind = icon, words = text] {
                QMessageBox box(kind, Text("Fusion3DS"), Text(words),
                                kind == QMessageBox::Question ? QMessageBox::Yes | QMessageBox::No
                                                              : QMessageBox::Ok);
                box.ensurePolished();
                box.show();
                QApplication::processEvents();
                return box.grab();
            });
        }
        layout->addStretch();
        return all;
    }

    /// Settings of a game that differ from the others.
    QWidget* Marked() {
        auto* const group = new QGroupBox(Text("Marked Settings"));
        auto* const grid = new QGridLayout(group);
        const auto add = [grid](QWidget* widget, int row, int column, int columns = 1) {
            SetMarked(widget, true);
            grid->addWidget(widget, row, column, 1, columns);
        };
        int row = 0;
        for (const auto& [name, state] : {std::pair{"Enable New 3DS mode", Qt::Unchecked},
                                          std::pair{"Use LLE applets", Qt::Checked},
                                          std::pair{"As global", Qt::PartiallyChecked}}) {
            auto* const box = new QCheckBox(Text(name));
            box->setTristate(state == Qt::PartiallyChecked);
            box->setCheckState(state);
            add(box, row++, 0);
        }
        add(new QLabel(Text("Region")), row, 0);
        auto* const region = new QComboBox;
        region->addItem(Text("Auto-select"));
        grid->addWidget(region, row++, 1);
        auto* const speed = new QWidget;
        auto* const line = new QHBoxLayout(speed);
        line->setContentsMargins(0, 0, 0, 0);
        line->addWidget(new QLabel(Text("Speed")));
        auto* const slider = new QSlider(Qt::Horizontal);
        slider->setTickPosition(QSlider::TicksBelow);
        slider->setValue(30);
        line->addWidget(slider);
        add(speed, row++, 0, 2);
        add(new QCheckBox(Text("Swap screens")), row, 0);
        grid->addWidget(new QPushButton(Text("Customize...")), row++, 1);
        grid->addWidget(new QCheckBox(Text("Not marked")), row++, 0);
        return group;
    }

    /// Things that are rare in the application.
    QWidget* Rest() {
        auto* const group = new QGroupBox(Text("More"));
        auto* const grid = new QGridLayout(group);
        const QIcon folder = qApp->style()->standardIcon(QStyle::SP_DirIcon);
        auto* const buttons = new QHBoxLayout;
        for (const auto style : {Qt::ToolButtonTextBesideIcon, Qt::ToolButtonTextUnderIcon}) {
            auto* const button = new QToolButton;
            button->setIcon(folder);
            button->setText(Text("Open"));
            button->setToolButtonStyle(style);
            buttons->addWidget(button);
        }
        for (const auto mode : {QToolButton::MenuButtonPopup, QToolButton::InstantPopup}) {
            auto* const button = new QToolButton;
            button->setText(Text("Sort"));
            button->setPopupMode(mode);
            button->setMenu(new QMenu(button));
            buttons->addWidget(button);
        }
        grid->addLayout(buttons, 0, 0, 1, 2);
        auto* const closable = new QTabBar;
        closable->setTabsClosable(true);
        closable->addTab(Text("Lobby"));
        closable->addTab(Text("Room"));
        grid->addWidget(closable, 1, 0, 1, 2);
        auto* const upright = new QHBoxLayout;
        for (const auto shape : {QTabBar::RoundedWest, QTabBar::RoundedEast}) {
            auto* const tabs = new QTabBar;
            tabs->setShape(shape);
            tabs->addTab(Text("One"));
            tabs->addTab(Text("Two"));
            upright->addWidget(tabs);
        }
        auto* const slider = new QSlider(Qt::Vertical);
        slider->setTickPosition(QSlider::TicksRight);
        slider->setValue(40);
        upright->addWidget(slider);
        grid->addLayout(upright, 2, 0);
        auto* const files = new QListWidget;
        for (const auto icon : {QStyle::SP_DirIcon, QStyle::SP_DirIcon, QStyle::SP_FileIcon}) {
            files->addItem(new QListWidgetItem(style()->standardIcon(icon), Text("Name")));
        }
        files->setCurrentRow(1);
        files->setFixedSize(150, 110);
        grid->addWidget(files, 2, 1);
        auto* const cheats = new QTableWidget(2, 2);
        cheats->setHorizontalHeaderLabels({QString{}, Text("Cheat")});
        cheats->verticalHeader()->hide();
        cheats->setSelectionBehavior(QAbstractItemView::SelectRows);
        cheats->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        cheats->horizontalHeader()->setStretchLastSection(true);
        for (int i = 0; i < 2; ++i) {
            auto* const box = new QCheckBox;
            box->setChecked(true);
            cheats->setItem(i, 0, new QTableWidgetItem);
            cheats->setCellWidget(i, 0, box);
            cheats->setItem(i, 1, new QTableWidgetItem(Text("Infinite health")));
        }
        cheats->selectRow(0);
        cheats->setFixedHeight(110);
        grid->addWidget(cheats, 3, 0, 1, 2);
        return group;
    }

    QWidget* Calendar() {
        auto* const place = new QWidget;
        place->setFixedSize(330, 300);
        extras.push_back({place, [this] {
                              auto* const edit = new QDateEdit(QDate(2026, 5, 4), this);
                              edit->setCalendarPopup(true);
                              edit->resize(edit->sizeHint());
                              edit->show();
                              const QPointF arrow(edit->width() - 14, edit->height() / 2.0);
                              QMouseEvent press(QEvent::MouseButtonPress, arrow,
                                                edit->mapToGlobal(arrow), Qt::LeftButton,
                                                Qt::LeftButton, Qt::NoModifier);
                              QApplication::sendEvent(edit, &press);
                              QApplication::processEvents();
                              QPixmap picture;
                              if (QWidget* const popup = QApplication::activePopupWidget()) {
                                  picture = popup->grab();
                                  popup->close();
                              }
                              edit->deleteLater();
                              return picture;
                          }});
        return place;
    }

    QWidget* Bars() {
        auto* const all = new QWidget;
        auto* const layout = new QVBoxLayout(all);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* const icons = new QHBoxLayout;
        for (const auto icon :
             {QStyle::SP_MessageBoxInformation, QStyle::SP_MessageBoxWarning, QStyle::SP_DirIcon,
              QStyle::SP_DirOpenIcon, QStyle::SP_FileIcon, QStyle::SP_FileDialogNewFolder,
              QStyle::SP_DirHomeIcon, QStyle::SP_ComputerIcon, QStyle::SP_DriveHDIcon,
              QStyle::SP_TrashIcon, QStyle::SP_DialogSaveButton, QStyle::SP_BrowserReload,
              QStyle::SP_FileDialogDetailedView}) {
            auto* const label = new QLabel;
            label->setPixmap(style()->standardIcon(icon).pixmap(QSize(22, 22), devicePixelRatio()));
            icons->addWidget(label);
        }
        layout->addLayout(icons);
        auto* const menus = new QMenuBar;
        for (const char* const name : {"&File", "&Emulation", "&View", "&Help"}) {
            menus->addMenu(Text(name));
        }
        menus->setNativeMenuBar(false);
        layout->addWidget(menus);
        auto* const bar = new QStatusBar;
        auto* const api = new QPushButton(Text("OPENGL"));
        api->setStyleSheet(Text("QPushButton { font-weight: bold; color: #00ccdd; }"));
        bar->addPermanentWidget(api);
        bar->addPermanentWidget(new QPushButton(Text("VOLUME: 100%")));
        bar->addPermanentWidget(new QLabel(Text("Speed: 100%")), 1);
        bar->setSizeGripEnabled(false);
        layout->addWidget(bar);
        return all;
    }

    std::vector<QWidget*> with_focus;
    std::vector<Extra> extras;
};

} // Anonymous namespace

QImage PaintControls() {
    Gallery gallery;
    return gallery.Paint();
}

QStringList CheckLook(const Look& look) {
    QStringList wrong;
    const auto check = [&wrong](const char* name, const QColor& color,
                                std::initializer_list<QColor> backgrounds, double least) {
        for (const QColor& background : backgrounds) {
            const double contrast = Tone::Contrast(color, background);
            if (contrast < least) {
                wrong << Text("%1 %2 on %3: %4 < %5")
                             .arg(Text(name), color.name(), background.name())
                             .arg(contrast, 0, 'f', 2)
                             .arg(least);
            }
        }
    };
    check("text", look.text, {look.card, look.raised, look.field}, 7);
    check("text on marked", look.text, {look.marked}, 4.5);
    check("muted", look.muted, {look.card, look.raised, look.field}, 4.5);
    check("accent", look.accent, {look.card, look.raised, look.field}, 3);
    check("focus", look.focus, {look.card, look.raised, look.field}, 3);
    check("on accent", look.on_accent, {look.accent}, 4.5);
    check("button", look.button_text, {look.button.top, look.button.bottom}, 4.5);
    check("back", look.back_text, {look.back.top, look.back.bottom}, 4.5);
    check("danger", look.danger, {look.card, look.raised}, 3);
    check("warning", look.warning, {look.card, look.raised}, 3);
    check("error", look.danger_text, {look.card, look.raised, look.field}, 4.5);
    // Borders and the parts of a control that are off are quiet on purpose. The
    // text in a field, the knob of a switch and the accent of a slider say what
    // is set, and these are strong
    check("edge", look.edge, {look.field, look.raised}, 1.4);
    for (const QColor& ground : {look.raised, look.marked}) {
        check("track", Parts::TrackOn(ground, look), {ground}, 1.3);
        check("groove", Parts::GrooveOn(ground, look), {ground}, 1.4);
        check("tick", Parts::TickOn(ground, look), {ground}, 1.6);
        check("accent on ground", look.accent, {ground}, ground == look.marked ? 2.2 : 3);
        for (const auto& [name, on, partly] :
             {std::tuple{"knob, off", 0.0, false}, std::tuple{"knob, as global", 0.5, true},
              std::tuple{"knob, on", 1.0, false}}) {
            const Parts::SwitchColors colors = Parts::SwitchOn(ground, look, on, partly);
            check(name, colors.knob, {colors.track}, on == 0 ? 1.3 : 1.8);
        }
    }
    return wrong;
}

QStringList CheckSwitching(const std::vector<Theme>& themes) {
    QStringList wrong;
    const QFont font = QApplication::font();
    const QFont menu_font = QApplication::font("QMenu");
    const QPalette palette = QApplication::palette();
    const QString style = QApplication::style()->name();
    const auto picture = [] {
        Gallery gallery;
        gallery.show();
        QApplication::processEvents();
        return gallery.grab().toImage();
    };
    const QImage before = picture();

    // Like the main window: with style sheets while the style is not used, and
    // with parts that are hidden at first
    const auto set_sheets = [](QWidget& window, bool on) {
        if (on) {
            qApp->setStyleSheet(Text("QPushButton#none { color: red; }"));
        }
        window.setStyleSheet(on ? Text("QStatusBar::item { border: none; }") : QString{});
    };
    QMainWindow window;
    set_sheets(window, true);
    window.setCentralWidget(new Gallery);
    window.menuBar()->addMenu(Text("File"));
    window.statusBar()->addWidget(new QLabel(Text("Ready")));
    auto* const dock = new QDockWidget(Text("Threads"), &window);
    dock->setWidget(new Gallery);
    window.addDockWidget(Qt::LeftDockWidgetArea, dock);
    dock->hide();
    window.show();
    QApplication::processEvents();
    std::vector<std::tuple<QWidget*, QFont, QPalette>> known;
    for (QWidget* const widget : window.findChildren<QWidget*>()) {
        known.emplace_back(widget, widget->font(), widget->palette());
    }

    QMenu menu(&window);
    menu.addAction(Text("One"))->setCheckable(true);
    QMenu* const more = menu.addMenu(Text("More"));
    more->addAction(Text("Two"));
    QComboBox box(&window);
    box.addItems({Text("First"), Text("Second"), Text("Third")});
    box.show();
    double first = 0, longest = 0, painted = 0;
    for (int round = 0; round < 3; ++round) {
        // What opens in the one look has to survive in the other one
        menu.popup(window.mapToGlobal(QPoint(40, 40)));
        menu.setActiveAction(more->menuAction());
        more->popup(window.mapToGlobal(QPoint(160, 40)));
        QApplication::processEvents();
        set_sheets(window, false);
        for (const Theme& theme : themes) {
            QElapsedTimer clock;
            clock.start();
            const bool is_first = !CurrentStyle();
            UseStyle(theme);
            const double used = static_cast<double>(clock.nsecsElapsed()) / 1e6;
            (is_first ? first : longest) = std::max(is_first ? first : longest, used);
            const QColor card = CurrentStyle()->GetLook().card;
            const QString family = QApplication::font().family();
            for (const auto& [widget, old_font, old_palette] : known) {
                if (old_font.resolveMask() == 0 && widget->font().family() != family) {
                    wrong << Text("A %1 has another font").arg(Name(widget));
                }
                if (old_palette.resolveMask() == 0 &&
                    widget->palette().color(QPalette::Window) != card) {
                    wrong << Text("A %1 has another palette").arg(Name(widget));
                }
            }
            QApplication::processEvents();
            painted = std::max(painted, static_cast<double>(clock.nsecsElapsed()) / 1e6);
            if (round == 1) {
                more->hide();
                menu.hide();
                box.showPopup();
                QApplication::processEvents();
            }
        }
        LeaveStyle();
        if (QApplication::font() != font || QApplication::font("QMenu") != menu_font) {
            wrong << Text("The font is another one");
        }
        if (QApplication::palette() != palette) {
            wrong << Text("The palette is another one");
        }
        if (QApplication::style()->name() != style) {
            wrong << Text("The style is another one");
        }
        set_sheets(window, true);
        for (const auto& [widget, old_font, old_palette] : known) {
            if (widget->font() != old_font) {
                wrong
                    << Text("A %1 has the font %2 now").arg(Name(widget), widget->font().family());
            }
            if (widget->palette() != old_palette) {
                wrong << Text("A %1 has another palette now").arg(Name(widget));
            }
        }
        QApplication::processEvents();
        more->hide();
        menu.hide();
        box.hidePopup();
        QApplication::processEvents();
        if (!box.itemDelegate()->inherits("QComboBoxDelegate") &&
            !box.itemDelegate()->inherits("QComboMenuDelegate")) {
            wrong << Text("The list of a combo box is not that of Qt any more");
        }
        for (const QWidget* const widget : QApplication::allWidgets()) {
            for (const QByteArray& name : widget->dynamicPropertyNames()) {
                // The mark is the gallery's own
                if (name.startsWith("fusion_") && name != Parts::MARKED &&
                    widget->property(name).isValid()) {
                    wrong << Text("A %1 still has %2").arg(Name(widget), QString::fromUtf8(name));
                }
            }
        }
    }
    qApp->setStyleSheet({});
    if (const QImage after = picture(); after != before) {
        wrong << Text("The controls of the system look different");
    }
    wrong.removeDuplicates();
    wrong << Text("At most %1 ms to put the style on, %2 ms to change its "
                  "colors, %3 ms until all is "
                  "painted")
                 .arg(first, 0, 'f', 1)
                 .arg(longest, 0, 'f', 1)
                 .arg(painted, 0, 'f', 1);
    return wrong;
}
