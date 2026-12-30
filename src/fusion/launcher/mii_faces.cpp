// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <cmath>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include "core/frontend/applets/mii_selector.h"
#include "fusion/launcher/mii_faces.h"
#include "fusion/launcher/popups.h"
#include "fusion/mii/choices.h"
#include "fusion/mii/parts.h"
#include "fusion/mii/picture.h"

namespace Fusion::Launcher {

namespace {

constexpr std::size_t SHOWN = 4;

/// Made-up Miis, for players who have none or few.
std::vector<Mii::MiiData> Samples() {
    struct Sample {
        u8 color, face, skin, hair, hair_color, eyes, brows, nose, mouth, glasses, mustache;
    };
    constexpr std::array<Sample, SHOWN> Known{{
        {0, 0, 0, 33, 1, 2, 6, 1, 23, 0, 0},
        {5, 3, 4, 13, 0, 4, 0, 4, 9, 0, 0},
        {3, 1, 1, 104, 2, 28, 5, 8, 14, 5, 0},
        {8, 8, 5, 41, 0, 8, 2, 11, 21, 0, 2},
    }};
    std::vector<Mii::MiiData> miis;
    for (const Sample& sample : Known) {
        Mii::MiiData mii{};
        mii.mii_details.favorite_color.Assign(sample.color);
        mii.width = mii.height = 64;
        mii.face_style.type.Assign(sample.face);
        mii.face_style.skin_color.Assign(sample.skin);
        mii.hair_style = sample.hair;
        mii.hair_details.color.Assign(sample.hair_color);
        mii.eye_details.type.Assign(sample.eyes);
        mii.eye_details.scale.Assign(4);
        mii.eye_details.aspect.Assign(3);
        mii.eye_details.rotate.Assign(4);
        mii.eye_details.x.Assign(2);
        mii.eye_details.y.Assign(12);
        mii.eyebrow_details.style.Assign(sample.brows);
        mii.eyebrow_details.color.Assign(sample.hair_color);
        mii.eyebrow_details.scale.Assign(4);
        mii.eyebrow_details.aspect.Assign(3);
        mii.eyebrow_details.rotate.Assign(6);
        mii.eyebrow_details.x.Assign(2);
        mii.eyebrow_details.y.Assign(10);
        mii.nose_details.type.Assign(sample.nose);
        mii.nose_details.scale.Assign(4);
        mii.nose_details.y.Assign(9);
        mii.mouth_details.type.Assign(sample.mouth);
        mii.mouth_details.scale.Assign(4);
        mii.mouth_details.aspect.Assign(3);
        mii.mustache_details.mouth_y.Assign(13);
        mii.mustache_details.mustache_type.Assign(sample.mustache);
        mii.beard_details.color.Assign(sample.hair_color);
        mii.beard_details.scale.Assign(4);
        mii.beard_details.y.Assign(10);
        mii.glasses_details.type.Assign(sample.glasses);
        mii.glasses_details.scale.Assign(4);
        mii.glasses_details.y.Assign(10);
        miis.push_back(mii);
    }
    return miis;
}

QLabel* MakeText() {
    auto* const label = new QLabel;
    label->setWordWrap(true);
    return label;
}

} // namespace

MiiFaces::MiiFaces(QWidget* parent) : QDialog(parent), state{MakeText()}, help{MakeText()} {
    setWindowTitle(tr("Mii Faces"));

    // The player's own Miis first
    QStringList names;
    for (const auto& choice : Miis::ChoicesFor({}).list) {
        if (!choice.is_standard && miis.size() < SHOWN) {
            miis.push_back(choice.mii);
            names.push_back(QString::fromStdString(choice.name));
        }
    }
    for (const auto& sample : Samples()) {
        if (miis.size() < SHOWN) {
            miis.push_back(sample);
            names.push_back(tr("Sample Mii"));
        }
    }

    auto* const layout = new QVBoxLayout(this);
    auto* const row = new QHBoxLayout;
    for (const QString& name : names) {
        pictures.push_back(new QLabel);
        pictures.back()->setAccessibleName(name);
        row->addWidget(pictures.back());
    }
    row->setAlignment(Qt::AlignCenter);
    layout->addLayout(row);
    layout->addSpacing(fontMetrics().height() / 2);
    QFont bold = state->font();
    bold.setBold(true);
    state->setFont(bold);
    state->setAlignment(Qt::AlignCenter);
    layout->addWidget(state);
    layout->addWidget(help);

    auto* const buttons = new QDialogButtonBox;
    choose = buttons->addButton(tr("Choose a File..."), QDialogButtonBox::ActionRole);
    ours = buttons->addButton(tr("Use Those of Fusion3DS"), QDialogButtonBox::ActionRole);
    auto* const close = buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    close->setDefault(true);
    connect(choose, &QPushButton::clicked, this, &MiiFaces::ChooseFile);
    connect(ours, &QPushButton::clicked, this, &MiiFaces::UseOurs);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    Refresh();
}

MiiFaces::~MiiFaces() = default;

int MiiFaces::PictureSize() const {
    return static_cast<int>(std::lround(fontMetrics().height() * 7 * devicePixelRatioF()));
}

void MiiFaces::Fit() {
    for (QLabel* const text : {state, help}) {
        text->setMinimumWidth(fontMetrics().averageCharWidth() * 64);
    }
    drawn_size = PictureSize();
    const auto size = static_cast<u32>(drawn_size);
    for (std::size_t i = 0; parts && i < pictures.size(); i++) {
        const auto drawn = Miis::DrawMii(*parts, miis[i], {.width = size, .height = size});
        QPixmap picture =
            QPixmap::fromImage(QImage(drawn.pixels.data(), static_cast<int>(drawn.width),
                                      static_cast<int>(drawn.height), QImage::Format_RGBA8888));
        picture.setDevicePixelRatio(devicePixelRatioF());
        pictures[i]->setPixmap(picture);
    }
}

void MiiFaces::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    Fit();
}

void MiiFaces::changeEvent(QEvent* event) {
    QDialog::changeEvent(event);
    // It gets a larger font when it is put into the main window.
    if (event->type() == QEvent::FontChange && parts) {
        Fit();
    }
}

void MiiFaces::paintEvent(QPaintEvent* event) {
    QDialog::paintEvent(event);
    if (drawn_size != PictureSize()) { // On a screen with other pixels
        QTimer::singleShot(0, this, &MiiFaces::Fit);
    }
}

void MiiFaces::Refresh() {
    parts = Miis::PartsInUse();
    Fit();
    const Miis::Source source = Miis::SourceInUse();
    choose->setVisible(source != Miis::Source::Console);
    ours->setVisible(source == Miis::Source::PlayersFile);
    const QString restart = QStringLiteral("\n\n") +
                            tr("A game that is running has to be started again to show a change. "
                               "The Miis themselves stay as they are.");
    switch (source) {
    case Miis::Source::Own:
        state->setText(tr("Games show Miis with the faces of Fusion3DS."));
        help->setText(tr("We drew these faces ourselves. If you have a 3DS, you can use the "
                         "original ones instead: copy the file CFL_Res.dat from its system title "
                         "0004009B00010202, for example with GodMode9, and choose it here.") +
                      restart);
        break;
    case Miis::Source::PlayersFile:
        state->setText(tr("Games show Miis with the faces from your file CFL_Res.dat."));
        help->setText(tr("Fusion3DS keeps a copy of the file in its folder \"sysdata\". You can go "
                         "back to the faces we drew at any time.") +
                      restart);
        break;
    case Miis::Source::Console:
        state->setText(tr("Games show Miis with the faces from your installed system files."));
        help->setText(tr("They came with the system files of your console and are used as long as "
                         "those are installed."));
        break;
    }
}

void MiiFaces::ChooseFile() {
    const QString file =
        QFileDialog::getOpenFileName(this, tr("Choose the File With the Faces"), {},
                                     tr("Mii faces (CFL_Res.dat *.dat *.app *.cxi)") +
                                         QStringLiteral(";;") + tr("All Files (*.*)"));
    if (file.isEmpty()) {
        return;
    }
    switch (Miis::ImportParts(file.toStdString())) {
    case Miis::Import::Done:
        break;
    case Miis::Import::WrongFile:
        Popups::Warning(this, windowTitle(),
                        tr("This file does not hold all faces, or it is encrypted. Nothing has "
                           "changed."));
        break;
    case Miis::Import::NotSaved:
        Popups::Warning(this, windowTitle(),
                        tr("The file could not be saved in the folder \"sysdata\" of Fusion3DS. Is "
                           "there enough free space?"));
        break;
    }
    Refresh();
}

void MiiFaces::UseOurs() {
    if (!Miis::SetPlayersPartsAside()) {
        Popups::Warning(this, windowTitle(),
                        tr("The file CFL_Res.dat in the folder \"sysdata\" could not be renamed."));
    }
    Refresh();
}

} // namespace Fusion::Launcher
