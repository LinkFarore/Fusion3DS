// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>
#include <utility>
#include <vector>
#include <QDialog>
#include <QString>
#include "common/common_types.h"
#include "fusion/profile/game_profile.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

/// The page of one game where its settings are saved as a profile (src/fusion/profile) and where
/// one from somebody else is looked at and used. While it is open, the settings of the game have to
/// be loaded. It only reads them: with Accepted, the caller sets what Chosen() gives.
class GameProfileDialog final : public QDialog {
    Q_OBJECT
    /// The arrow of the page and B on a controller call StepBack() first, see Sheet::GoBack()
    Q_PROPERTY(bool steps_back READ StepsBack CONSTANT)

public:
    /// What exec() gives if the player wants the settings back from before the last profile
    static constexpr int BringBack = 2;

    struct Game {
        u64 id;
        std::string title;
        bool has_old_settings; ///< Whether they can be brought back
        bool is_running;
    };

    GameProfileDialog(Game game, QWidget* parent);
    ~GameProfileDialog() override;

    /// Reads a file with a profile and shows what it would change, or why it cannot be used.
    void LoadFile(const QString& path);

    const std::vector<Fusion::Profile::Value>& Chosen() const {
        return chosen;
    }

    bool StepsBack() const {
        return true;
    }
    Q_INVOKABLE bool StepBack();

    /// The text of a file, or an empty one if it cannot be a profile
    static std::string ReadFile(const QString& path);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    QWidget* MakeFirstPage();
    QWidget* MakeLoadPage();
    Fusion::Profile::Profile Made() const; ///< With the settings of now
    void SaveFile();
    void Load(const std::string& text);
    void ShowChanges(const Fusion::Profile::Found& found);
    void UpdateUseButton();
    void Use();
    void Say(const QString& text);

    const Game game;
    std::vector<Fusion::Profile::Value> chosen;
    std::vector<std::pair<QCheckBox*, Fusion::Profile::Value>> changes;

    QStackedWidget* pages;
    QLineEdit* name;
    QLineEdit* note;
    QLabel* answer;      ///< What came of the last button
    QLabel* about;       ///< Who made the profile and what for
    QLabel* summary;     ///< Above the list
    QWidget* list;       ///< Made anew for each profile
    QVBoxLayout* around; ///< Of the list
    QPushButton* use;
};
