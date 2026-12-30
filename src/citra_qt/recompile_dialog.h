// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QDialog>
#include <QElapsedTimer>
#include <QProcess>
#include <QString>
#include "common/common_types.h"

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

/**
 * Recompiles one game at a time ahead of playing it. The recompiler is a program of its own, so
 * nothing it does can take the emulator down, and a game can be played while it works.
 */
class RecompileDialog : public QDialog {
    Q_OBJECT

public:
    explicit RecompileDialog(QWidget* parent = nullptr);
    ~RecompileDialog() override;

    /// Asks first, then recompiles the game at `game_path`, with its installed update if it has
    /// one.
    void Start(const QString& game_path, const QString& name, u64 program_id);

    /// Recompiles the game that was just started, without a question or a window, if there is
    /// nothing against it.
    void StartByItself(const QString& game_path, const QString& name, u64 program_id);

    /// Whether this download has a recompiler.
    static bool IsAvailable();

    /// While a game is played on a small processor, only one compiler runs.
    void SetGameRunning(bool running);

    /// What the status bar says meanwhile
    QString ShortStatus() const;

    /// Called before the application closes. Returns false when the player wants to keep it open.
    bool ConfirmStop();
    bool IsWorking() const;

    /// Hides the window. The work goes on.
    void reject() override;

signals:
    void Recompiled();
    void StatusChanged();

private:
    void Run(const QString& game_path, const QString& name, u64 program_id);
    QString MakeWorkFolder(u64 program_id);
    void HoldBack();
    void Stop();
    void OnOutput();
    void OnLine(const QString& line);
    void OnFinished(int exit_code, QProcess::ExitStatus status);
    void OnFailedToStart(QProcess::ProcessError error);
    void ShowEnd(const QString& text);
    void RemoveWorkFolder();

    QLabel* status = nullptr;
    QProgressBar* progress = nullptr;
    QPlainTextEdit* details = nullptr;
    QPushButton* stop_button = nullptr;
    QPushButton* close_button = nullptr;

    QProcess process;
    QElapsedTimer elapsed;
    QString game_name;
    u64 title_id = 0;
    QString work_folder;
    QString last_line;
    bool stopping = false;
    bool by_itself = false; ///< No window opens at the end either
    bool game_running = false;
};
