// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <QIcon>
#include <QRegularExpression>
#include "aboutdialog.h"
#include "common/scm_rev.h"
#include "ui_aboutdialog.h"

AboutDialog::AboutDialog(QWidget* parent)
    : QDialog(parent, Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::WindowSystemMenuHint),
      ui(std::make_unique<Ui::AboutDialog>()) {
    ui->setupUi(this);
    ui->labelBuildInfo->setText(ui->labelBuildInfo->text().arg(
        QString::fromUtf8(Common::g_build_fullname), QString::fromUtf8(Common::g_scm_branch),
        QString::fromUtf8(Common::g_scm_desc), QString::fromUtf8(Common::g_build_date).left(10),
        QString::fromUtf8(Common::g_build_variant)));
    // The font and the colors of the rest, and room for all lines
    ui->labelAbout->setText(
        ui->labelAbout->text().remove(QRegularExpression(QStringLiteral("font-family:[^;]*;"))));
    ui->labelLinks->setText(ui->labelLinks->text().replace(QStringLiteral("#039be5"),
                                                           palette().color(QPalette::Link).name()));
    adjustSize();
}

AboutDialog::~AboutDialog() = default;
