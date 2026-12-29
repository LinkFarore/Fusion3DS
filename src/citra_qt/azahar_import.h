// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <QDialog>
#include <QFutureWatcher>
#include <QString>
#include <QTimer>
#include "common/common_types.h"
#include "fusion/import/import_folder.h"

class QCheckBox;
class QComboBox;
class QGridLayout;
class QLabel;
class QProgressBar;
class QPushButton;

/// Shows what there is in the folder of Azahar, Citra or Lime3DS, and brings over what the player
/// has ticked. The copying is in src/fusion/import.
class AzaharImportDialog : public QDialog {
    Q_OBJECT

public:
    /// What only the main window can do
    struct Host {
        /// The name of a game, or nothing
        std::function<QString(u64)> name_of;
        /// Called before saves are copied, to write what is only in memory
        std::function<void()> prepare;
        /// Lets `change` write to the file with the settings, and uses what is in it afterwards
        std::function<void(const std::function<void()>& change)> change_settings;
    };

    /// `asked` is false if the window opens by itself at the first start.
    AzaharImportDialog(QWidget* parent, Host host, Fusion::Import::Folders ours, bool asked);
    ~AzaharImportDialog() override;

    /// Whether the player has decided. Otherwise the window opens by itself at the next start.
    bool IsDone() const {
        return is_done;
    }
    /// Whether anything is there now that was not there before
    bool HasBroughtFiles() const {
        return has_brought_files;
    }

    void reject() override;

protected:
    void changeEvent(QEvent* event) override;

private:
    enum class Page {
        Nothing, ///< No folder was found
        Looking,
        Choosing,
        Copying,
        Finished,
    };

    /// One thing to tick
    struct Row {
        QCheckBox* box;
        QLabel* detail;
        std::vector<std::size_t> items = {}; ///< In the plan, only for single saves
    };

    void FillSources();
    void ChooseFolder();
    void Look();
    void OnLooked();
    void Start();
    void ShowProgress();
    void OnCopied();
    void StopWork();
    void UpdateWarnings();

    void ShowPage(Page next);
    void ClearChoices();
    void ShowChoices();
    void AddHeading(const QString& text);
    Row AddRow(const QString& text, const QString& detail, const QString& hint, bool possible,
               bool ticked);
    void ShowResult(const Fusion::Import::Outcome& outcome,
                    const std::vector<Fusion::Import::Problem>& settings_problems,
                    const std::vector<std::string>& left_folders, u32 settings);
    void UpdateRoom();

    QString SourceName() const;
    QString NameOf(u64 title_id) const;
    Fusion::Import::Choice Chosen() const;
    u32 ChosenSettings() const;

    const Host host;
    const Fusion::Import::Folders ours;
    const bool asked;
    bool is_done = false;
    bool has_brought_files = false;
    bool is_new = false; ///< The player has no settings of their own yet

    std::vector<Fusion::Import::Source> sources;
    Fusion::Import::Plan plan;
    std::optional<Fusion::Import::Shortage> shortage;
    Page page = Page::Nothing;

    // Written by the thread that copies
    std::atomic<bool> stop = false;
    std::atomic<u64> copied = 0;
    std::atomic<u64> to_copy = 0;
    std::atomic<std::size_t> current = 0;
    QFutureWatcher<Fusion::Import::Plan> looking;
    QFutureWatcher<Fusion::Import::Outcome> copying;
    QTimer timer;

    std::array<Row, Fusion::Import::NumSections> sections{};
    std::map<u32, Row> settings;
    std::vector<Row> both; ///< Saves that are here and there
    int last_row = 0;

    QWidget* source_row;
    QLabel* source_label;
    QComboBox* source_box;
    QPushButton* folder_button;
    QLabel* headline;
    QLabel* warning;
    QPushButton* again_button;
    QWidget* choices;
    QGridLayout* grid;
    QLabel* text;
    QProgressBar* bar;
    QLabel* status;
    QPushButton* never_button;
    QPushButton* back_button;
    QPushButton* main_button;
};
