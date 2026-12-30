// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <atomic>
#include <functional>
#include <QDialog>
#include <QFutureWatcher>
#include <QString>
#include <QTimer>
#include "common/common_types.h"
#include "fusion/standalone/export.h"

class QLabel;
class QProgressBar;
class QPushButton;

/// Makes a folder with one recompiled game that starts by itself. The work is done in
/// src/fusion/standalone.
class ExportDialog : public QDialog {
    Q_OBJECT

public:
    /// `request` has everything but the folder. `prepare` writes what is only in memory, such as
    /// changed settings.
    ExportDialog(QWidget* parent, Fusion::Standalone::Request request,
                 std::function<void()> prepare);
    ~ExportDialog() override;

    /// Stops the work first. The page closes once the player has seen how it ended.
    void reject() override;

private:
    enum class Page { Choosing, Working, Finished, Failed };

    void ChooseFolder();
    void UpdateFolder();
    /// Says what is in the way, or what the player should know
    void UpdateNote();
    void Start();
    void ShowProgress();
    void OnFinished();
    void ShowPage(Page next, const QString& title, const QString& message);
    void OpenFolder() const;
    QString FailureText(const Fusion::Standalone::Result& result) const;

    Fusion::Standalone::Request request;
    const std::function<void()> prepare;
    const QString name;
    QString parent_folder; ///< The new folder is made in this one
    Page page = Page::Choosing;

    // Written by the thread that copies
    std::atomic<bool> stop = false;
    std::atomic<u64> done = 0;
    std::atomic<u64> total = 0;
    QFutureWatcher<Fusion::Standalone::Result> work;
    QTimer timer;

    QLabel* heading;
    QLabel* text;
    QWidget* folder_row;
    QLabel* folder_label;
    QPushButton* folder_button;
    QProgressBar* bar;
    QLabel* note;
    QPushButton* close_button;
    QPushButton* main_button;
};
