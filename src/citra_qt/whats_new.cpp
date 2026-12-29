// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <utility>
#include <QApplication>
#include <QDesktopServices>
#include <QEvent>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QStyleOptionFocusRect>
#include <QUrl>
#include <QVBoxLayout>
#include "citra_qt/links.h"
#include "citra_qt/whats_new.h"

using namespace Fusion::News;

namespace {

/// How wide the cards get at most, in heights of a line. Longer lines are hard to read.
constexpr int MostWidth = 46;

/// One thing that is new. Without a button it takes the focus itself, so that the keyboard and a
/// controller get to its text, too.
class EntryBox final : public QGroupBox {
public:
    using QGroupBox::QGroupBox;

protected:
    void paintEvent(QPaintEvent* event) override {
        QGroupBox::paintEvent(event);
        if (hasFocus()) {
            QStyleOptionFocusRect option;
            option.initFrom(this);
            QPainter painter(this);
            style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &painter, this);
        }
    }
};

/// The texts of the entries are in English in the program.
QString Translated(const char* text) {
    return QCoreApplication::translate("WhatsNew", text);
}

} // Anonymous namespace

WhatsNewDialog::WhatsNewDialog(QWidget* parent, std::span<const Release> releases,
                               std::function<void(Target)> open)
    : QDialog(parent) {
    area = new QScrollArea(this);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setFocusPolicy(Qt::NoFocus);
    auto* const inside = new QWidget(area);
    column = new QWidget(inside);
    auto* const middle = new QHBoxLayout(inside);
    middle->setContentsMargins({});
    middle->addStretch(1);
    middle->addWidget(column, 1000);
    middle->addStretch(1);

    auto* const rows = new QVBoxLayout(column);
    rows->setContentsMargins({});
    for (const Release& release : releases) {
        if (!headings.empty()) {
            rows->addSpacing(8);
        }
        auto* const heading = new QLabel(column);
        QFont font = heading->font();
        font.setBold(true);
        heading->setFont(font);
        rows->addWidget(heading);
        headings.push_back({release.number, heading});
        for (const Entry& entry : release.entries) {
            auto* const box = new EntryBox(column);
            auto* const text = new QLabel(box);
            text->setTextFormat(Qt::PlainText);
            text->setWordWrap(true);
            auto* const line = new QHBoxLayout(box);
            line->addWidget(text, 1);
            QPushButton* button = nullptr;
            if (entry.target != Target::None) {
                button = new QPushButton(box);
                button->setAutoDefault(false);
                line->addWidget(button);
                connect(button, &QPushButton::clicked, this,
                        [open, target = entry.target] { open(target); });
            } else {
                box->setFocusPolicy(Qt::TabFocus);
            }
            rows->addWidget(box);
            cards.push_back({entry, box, text, button});
        }
    }
    rows->addStretch();
    area->setWidget(inside);
    area->viewport()->setAutoFillBackground(false);
    inside->setAutoFillBackground(false);

    changes_button = new QPushButton(this);
    changes_button->setAutoDefault(false);
    ok_button = new QPushButton(this);
    ok_button->setDefault(true);
    auto* const buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(changes_button); // Beside the other, or a controller does not get to it
    buttons->addWidget(ok_button);

    auto* const layout = new QVBoxLayout(this);
    layout->addWidget(area, 1);
    layout->addLayout(buttons);
    resize(QSize(640, 560).boundedTo(screen()->availableSize() * 17 / 20));

    connect(changes_button, &QPushButton::clicked, this,
            [] { QDesktopServices::openUrl(QUrl(QStringLiteral(FUSION3DS_LINK_RELEASES))); });
    connect(ok_button, &QPushButton::clicked, this, &QDialog::accept);
    connect(qApp, &QApplication::focusChanged, this,
            [this](const QWidget*, const QWidget* now) { ShowWhole(now); });

    Translate();
    FitWidth();
    ok_button->setFocus();
}

WhatsNewDialog::~WhatsNewDialog() = default;

void WhatsNewDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        Translate();
    } else if (event->type() == QEvent::FontChange) {
        FitWidth();
    }
    QDialog::changeEvent(event);
}

void WhatsNewDialog::Translate() {
    setWindowTitle(tr("What's new"));
    for (const auto& [number, label] : headings) {
        label->setText(tr("New in %1").arg(QString::fromUtf8(number.data(), number.size())));
    }
    for (const auto& [entry, box, text, button] : cards) {
        box->setTitle(Translated(entry.title));
        text->setText(Translated(entry.text));
        if (button) {
            button->setText(entry.button ? Translated(entry.button) : tr("Show me"));
            button->setAccessibleDescription(box->title());
        } else {
            box->setAccessibleDescription(text->text());
        }
    }
    changes_button->setText(tr("All changes"));
    changes_button->setToolTip(tr("Opens the page with all versions in your browser."));
    ok_button->setText(tr("OK"));
}

void WhatsNewDialog::FitWidth() {
    column->setMaximumWidth(MostWidth * fontMetrics().height());
}

void WhatsNewDialog::ShowWhole(const QWidget* focus) {
    const auto card = std::ranges::find_if(cards, [focus](const Card& other) {
        return focus && (other.box == focus || other.button == focus);
    });
    if (card != cards.end()) {
        area->ensureWidgetVisible(card->box, 0, 2 * fontMetrics().height());
    }
}
