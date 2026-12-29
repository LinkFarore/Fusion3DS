// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <span>
#include <vector>
#include <QDialog>
#include "fusion/news/entries.h"

class QGroupBox;
class QLabel;
class QPushButton;
class QScrollArea;

/// The page that opens once after a big update and tells what was added or moved. A button beside
/// each thing leads to it. The texts are in src/fusion/news/entries.cpp.
class WhatsNewDialog : public QDialog {
    Q_OBJECT

public:
    /// `open` is called for the button of an entry. What it opens lies over this page.
    WhatsNewDialog(QWidget* parent, std::span<const Fusion::News::Release> releases,
                   std::function<void(Fusion::News::Target)> open);
    ~WhatsNewDialog() override;

protected:
    void changeEvent(QEvent* event) override;

private:
    struct Heading {
        std::string_view number;
        QLabel* label;
    };
    struct Card {
        const Fusion::News::Entry& entry;
        QGroupBox* box;
        QLabel* text;
        QPushButton* button; ///< nullptr if there is nothing to open
    };

    void Translate();
    void FitWidth();
    void ShowWhole(const QWidget* focus);

    std::vector<Heading> headings;
    std::vector<Card> cards;
    QScrollArea* area;
    QWidget* column;
    QPushButton* changes_button;
    QPushButton* ok_button;
};
