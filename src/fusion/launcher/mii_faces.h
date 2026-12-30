// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include <vector>
#include <QDialog>
#include "common/archives.h"
#include "core/hle/mii.h"

class QLabel;
class QPushButton;

namespace Fusion::Miis {
class Parts;
}

namespace Fusion::Launcher {

/// Shows with which faces games draw Miis, and lets the player use those of an own console.
class MiiFaces final : public QDialog {
    Q_OBJECT

public:
    explicit MiiFaces(QWidget* parent = nullptr);
    ~MiiFaces() override;

protected:
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void ChooseFile();
    void UseOurs();
    /// Shows whose faces are in use.
    void Refresh();
    /// Makes everything as large as the text needs it.
    void Fit();
    int PictureSize() const;

    std::shared_ptr<const Miis::Parts> parts;
    std::vector<Mii::MiiData> miis;
    std::vector<QLabel*> pictures;
    int drawn_size = 0; ///< In pixels of the screen
    QLabel* state;
    QLabel* help;
    QPushButton* choose;
    QPushButton* ours;
};

} // namespace Fusion::Launcher
