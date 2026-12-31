// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>
#include <utility>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFontInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include "citra_qt/export_dialog.h"
#include "common/logging/log.h"
#include "fusion/launcher/draw.h"
#include "fusion/launcher/style.h"

using Fusion::Import::Reason;
using Fusion::Standalone::Hindrance;
using Fusion::Standalone::Result;

namespace {

constexpr int BAR_STEPS = 1000;
constexpr int PROGRESS_EVERY_MS = 100;
/// The player can close the exported game meanwhile, or make room
constexpr int CHECK_EVERY_MS = 1000;

std::filesystem::path ToPath(const QString& path) {
    return Fusion::Import::FromText(path.toStdString());
}

QString SizeText(u64 bytes) {
    return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeSIFormat);
}

/// The last choice, until the program ends
QString& LastParentFolder() {
    static QString folder = QDir::home().filePath(QStringLiteral("Fusion3DS Games"));
    return folder;
}

} // Anonymous namespace

ExportDialog::ExportDialog(QWidget* parent, Fusion::Standalone::Request request_,
                           std::function<void()> prepare_)
    : QDialog(parent), request{std::move(request_)}, prepare{std::move(prepare_)},
      name{QString::fromStdString(request.name).simplified()}, parent_folder{LastParentFolder()} {
    setWindowTitle(tr("Export a Game"));

    const auto add_label = [this] {
        auto* const label = new QLabel(this);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        return label;
    };
    heading = add_label();
    text = add_label();
    folder_row = new QWidget(this);
    folder_label = new QLabel(folder_row);
    folder_label->setTextFormat(Qt::PlainText);
    folder_label->setWordWrap(true);
    folder_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    folder_label->setAccessibleName(tr("Folder"));
    folder_button = new QPushButton(tr("Change…"), folder_row);
    folder_button->setAutoDefault(false);
    auto* const row = new QHBoxLayout(folder_row);
    row->setContentsMargins({});
    row->addWidget(folder_label, 1);
    row->addWidget(folder_button);
    bar = new QProgressBar(this);
    bar->setTextVisible(false);
    bar->setAccessibleName(tr("Progress"));
    note = add_label();

    close_button = new QPushButton(this);
    close_button->setAutoDefault(false);
    main_button = new QPushButton(this);
    main_button->setDefault(true);
    auto* const buttons = new QHBoxLayout;
    buttons->addWidget(close_button);
    buttons->addStretch();
    buttons->addWidget(main_button);

    auto* const layout = new QVBoxLayout(this);
    const int em = fontMetrics().height();
    layout->setSpacing(em * 3 / 4);
    layout->addWidget(heading);
    layout->addWidget(text);
    layout->addWidget(folder_row);
    layout->addWidget(bar);
    layout->addWidget(note);
    layout->addStretch();
    layout->addLayout(buttons);
    setMinimumWidth(em * 30);
    resize(em * 34, em * 18);

    const double pixels = QFontInfo(font()).pixelSize() * 1.35;
    QFont large = Fusion::Launcher::Draw::Font(pixels, Fusion::Launcher::Draw::Weight::Heavy);
    if (!Fusion::Launcher::CurrentStyle()) {
        large = font();
        large.setPixelSize(static_cast<int>(std::lround(pixels)));
        large.setBold(true);
    }
    heading->setFont(large);

    connect(folder_button, &QPushButton::clicked, this, &ExportDialog::ChooseFolder);
    connect(close_button, &QPushButton::clicked, this, &ExportDialog::reject);
    connect(main_button, &QPushButton::clicked, this, [this] {
        if (page == Page::Finished) {
            OpenFolder();
            accept();
        } else if (page == Page::Failed) {
            UpdateFolder();
        } else {
            Start();
        }
    });
    connect(&work, &QFutureWatcher<Result>::finished, this, &ExportDialog::OnFinished);
    connect(&timer, &QTimer::timeout, this, [this] {
        if (page == Page::Working) {
            ShowProgress();
        } else {
            UpdateNote();
        }
    });
    UpdateFolder();
}

ExportDialog::~ExportDialog() {
    stop = true;
    work.waitForFinished();
}

void ExportDialog::reject() {
    if (page == Page::Working) {
        stop = true;
        ShowProgress();
        return;
    }
    QDialog::reject();
}

void ExportDialog::ChooseFolder() {
    QString start = parent_folder;
    while (!QDir(start).exists() && start != QFileInfo(start).path()) {
        start = QFileInfo(start).path();
    }
    const QString chosen =
        QFileDialog::getExistingDirectory(this, tr("Where should the game's folder be?"), start);
    if (!chosen.isEmpty()) {
        parent_folder = chosen;
        LastParentFolder() = chosen;
        UpdateFolder();
    }
}

void ExportDialog::UpdateFolder() {
    request.folder = ToPath(parent_folder) /
                     Fusion::Import::FromText(Fusion::Standalone::FileName(request.name));
    // The player may have chosen the folder of the game itself
    Fusion::Standalone::Request itself = request;
    itself.folder = ToPath(parent_folder);
    if (Fusion::Standalone::IsThereAlready(itself)) {
        request.folder = itself.folder;
    }

    const QString what =
        Fusion::Standalone::IsThereAlready(request)
            ? tr("The game was exported there before. It gets the newest program, recompiled code "
                 "and updates. Its save and settings stay.")
            : tr("This makes a folder with the game that you start on its own, without the rest of "
                 "Fusion3DS. Your save and settings are copied into it. From then on, the "
                 "exported game has its own save.");
    ShowPage(Page::Choosing, tr("Export %1").arg(name), what);
    folder_label->setText(
        QDir::toNativeSeparators(QString::fromStdString(Fusion::Import::ToText(request.folder))));
    UpdateNote();
    timer.start(CHECK_EVERY_MS);
}

void ExportDialog::UpdateNote() {
    const Hindrance hindrance = Fusion::Standalone::FindHindrance(request);
    std::error_code error;
    const auto size = std::filesystem::file_size(request.game, error);
    const QString warning =
        tr("The whole game is in the folder (%1). Keep it to yourself: it is for your own "
           "computers only.")
            .arg(SizeText(error ? 0 : size));
    switch (hindrance) {
    case Hindrance::None:
        note->setText(warning);
        break;
    case Hindrance::NotEmpty:
        note->setText(tr("There is something else in this folder already. Choose another place."));
        break;
    case Hindrance::InsideOurs:
        note->setText(tr("This is in the folder of Fusion3DS itself. Choose another place."));
        break;
    case Hindrance::TooLong:
        note->setText(tr("The path of this folder is too long for Windows. Choose a place with a "
                         "shorter one."));
        break;
    case Hindrance::NoGame:
        note->setText(tr("The file of the game is not there anymore."));
        break;
    case Hindrance::NoCode:
        note->setText(tr("The game has to be recompiled first."));
        break;
    case Hindrance::IsRunning:
        note->setText(tr("The exported game is running. Close it first."));
        break;
    }
    main_button->setEnabled(hindrance == Hindrance::None);
}

void ExportDialog::Start() {
    UpdateFolder(); // Time has passed since the last look
    if (!main_button->isEnabled()) {
        return;
    }
    if (prepare) {
        prepare();
    }
    LOG_INFO(Frontend, "Exporting {:016X}", request.title_id);
    stop = false;
    done = 0;
    total = 0;
    ShowPage(Page::Working, tr("Exporting %1").arg(name), {});
    ShowProgress();
    work.setFuture(QtConcurrent::run([this, wanted = request] {
        return Fusion::Standalone::Export(wanted, {.progress = [this](u64 so_far, u64 all) {
                                              done = so_far;
                                              total = all;
                                              return !stop;
                                          }});
    }));
    timer.start(PROGRESS_EVERY_MS);
}

void ExportDialog::ShowProgress() {
    if (stop) {
        note->setText(tr("Stopping…"));
        close_button->setEnabled(false);
        return;
    }
    const u64 all = total, so_far = std::min<u64>(done, all);
    if (all == 0) {
        bar->setRange(0, 0);
        note->setText(tr("Looking at what belongs to the game…"));
        return;
    }
    bar->setRange(0, BAR_STEPS);
    bar->setValue(
        static_cast<int>(static_cast<double>(so_far) / static_cast<double>(all) * BAR_STEPS));
    note->setText(so_far == all ? tr("Finishing…")
                                : tr("%1 of %2").arg(SizeText(so_far), SizeText(all)));
}

void ExportDialog::OnFinished() {
    timer.stop();
    const Result result = work.result();
    for (const Fusion::Import::Problem& problem : result.problems) {
        LOG_WARNING(Frontend, "Export: {} (reason {}, code {})", problem.path,
                    static_cast<int>(problem.reason), problem.code);
    }
    if (!result.done) {
        ShowPage(Page::Failed,
                 result.stopped ? tr("The export was stopped") : tr("The export did not work"),
                 FailureText(result));
        return;
    }
    const QString file = QString::fromStdString(Fusion::Import::ToText(result.program.filename()));
    ShowPage(Page::Finished, tr("%1 is ready").arg(name),
             tr("Start it with \"%1\" in its folder. Esc opens the menu, or hold Start and "
                "Select on a controller. You can move the folder, "
                "or copy it to another computer of yours.")
                 .arg(file));
    if (!result.problems.empty()) {
        note->setText(tr("%n file(s) of texture packs or mods could not be copied.", "",
                         static_cast<int>(result.problems.size())));
        note->setVisible(true);
    }
}

QString ExportDialog::FailureText(const Result& result) const {
    QString reason;
    if (result.shortage) {
        reason = tr("The drive does not have enough space. The game needs %1, and %2 is free.")
                     .arg(SizeText(result.shortage->needed), SizeText(result.shortage->available));
    } else if (!result.stopped && !result.problems.empty()) {
        const Fusion::Import::Problem& problem = result.problems.back();
        const QString path = QDir::toNativeSeparators(QString::fromStdString(problem.path));
        switch (problem.reason) {
        case Reason::NoRoom:
            reason = tr("The drive is full.");
            break;
        case Reason::CannotWrite:
            reason = tr("This could not be written. Another program may be using it, or the drive "
                        "does not take files this large:") +
                     QLatin1Char('\n') + path;
            break;
        case Reason::Changed:
            reason = tr("Another program has changed this meanwhile:") + QLatin1Char('\n') + path;
            break;
        default:
            reason = tr("This could not be read:") + QLatin1Char('\n') + path;
            break;
        }
    } else if (!result.stopped) {
        reason = tr("Something has changed in the folder meanwhile. Try again.");
    }
    const QString left =
        result.is_incomplete
            ? tr("The game in the folder does not start until you export it again. Its save and "
                 "settings are still there.")
            : tr("Nothing was left behind.");
    // With too little space, nothing had begun
    return result.shortage && !result.is_incomplete ? reason
           : reason.isEmpty()                       ? left
                                                    : reason + QStringLiteral("\n\n") + left;
}

void ExportDialog::ShowPage(Page next, const QString& title, const QString& message) {
    page = next;
    timer.stop();
    heading->setText(title);
    text->setText(message);
    text->setVisible(!message.isEmpty());
    folder_row->setVisible(page == Page::Choosing);
    bar->setVisible(page == Page::Working);
    note->setVisible(page == Page::Choosing || page == Page::Working);
    close_button->setText(page == Page::Choosing  ? tr("Cancel")
                          : page == Page::Working ? tr("Stop")
                                                  : tr("Close"));
    close_button->setEnabled(true);
    main_button->setText(page == Page::Finished ? tr("Open Folder")
                         : page == Page::Failed ? tr("Back")
                                                : tr("Export"));
    main_button->setVisible(page != Page::Working);
    main_button->setEnabled(true);
    (page == Page::Working ? close_button : main_button)->setFocus(Qt::OtherFocusReason);
}

void ExportDialog::OpenFolder() const {
    QDesktopServices::openUrl(
        QUrl::fromLocalFile(QString::fromStdString(Fusion::Import::ToText(request.folder))));
}
