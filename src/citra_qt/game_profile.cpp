// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string_view>
#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QPushButton>
#include <QSaveFile>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>
#include <fmt/format.h>
#include "citra_qt/beside_window.h"
#include "citra_qt/bootmanager.h"
#include "citra_qt/citra_qt.h"
#include "citra_qt/configuration/config.h"
#include "citra_qt/configuration/configuration_shared.h"
#include "citra_qt/game_list.h"
#include "citra_qt/game_profile.h"
#include "citra_qt/popups.h"
#include "citra_qt/screen_look.h"
#include "common/scm_rev.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/loader/loader.h"
#include "fusion/screens/pieces.h"
#include "fusion/screens/small_screen.h"

using namespace Fusion::Profile;

namespace {

struct Text {
    std::string_view word;
    const char* text;
};

constexpr std::array FieldNames{
    Text{"layout_option", QT_TRANSLATE_NOOP("GameProfileDialog", "Screen layout")},
    Text{"swap_screen", QT_TRANSLATE_NOOP("GameProfileDialog", "Swap screens")},
    Text{"upright_screen", QT_TRANSLATE_NOOP("GameProfileDialog", "Rotate screens upright")},
    Text{"small_screen_position", QT_TRANSLATE_NOOP("GameProfileDialog", "Small screen position")},
    Text{"small_screen_place", QT_TRANSLATE_NOOP("GameProfileDialog", "Place of the small screen")},
    Text{"screen_pieces", QT_TRANSLATE_NOOP("GameProfileDialog", "Pieces on the big picture")},
    Text{"large_screen_proportion",
         QT_TRANSLATE_NOOP("GameProfileDialog", "Large screen proportion")},
    Text{"screen_gap", QT_TRANSLATE_NOOP("GameProfileDialog", "Gap between the screens")},
    Text{"use_integer_scaling", QT_TRANSLATE_NOOP("GameProfileDialog", "Integer scaling")},
    Text{"screen_look", QT_TRANSLATE_NOOP("GameProfileDialog", "Screen look")},
    Text{"texture_filter", QT_TRANSLATE_NOOP("GameProfileDialog", "Texture filter")},
    Text{"texture_sampling", QT_TRANSLATE_NOOP("GameProfileDialog", "Texture sampling")},
    Text{"filter_mode", QT_TRANSLATE_NOOP("GameProfileDialog", "Linear filtering")},
    Text{"smooth_motion", QT_TRANSLATE_NOOP("GameProfileDialog", "Smooth motion")},
    Text{"smooth_models", QT_TRANSLATE_NOOP("GameProfileDialog", "Smooth models")},
    Text{"widescreen", QT_TRANSLATE_NOOP("GameProfileDialog", "Widescreen")},
    Text{"ambient_occlusion", QT_TRANSLATE_NOOP("GameProfileDialog", "Ambient occlusion")},
    Text{"rim_light", QT_TRANSLATE_NOOP("GameProfileDialog", "Rim light")},
    Text{"sun_shadows", QT_TRANSLATE_NOOP("GameProfileDialog", "Sun shadows")},
    Text{"sun_direction", QT_TRANSLATE_NOOP("GameProfileDialog", "Direction of the sun")},
    Text{"sun_height", QT_TRANSLATE_NOOP("GameProfileDialog", "Height of the sun")},
    Text{"sun_darkness", QT_TRANSLATE_NOOP("GameProfileDialog", "Darkness of the shadows")},
    Text{"antialiasing", QT_TRANSLATE_NOOP("GameProfileDialog", "Anti-aliasing")},
    Text{"is_new_3ds", QT_TRANSLATE_NOOP("GameProfileDialog", "New 3DS mode")},
    Text{"cpu_clock_percentage", QT_TRANSLATE_NOOP("GameProfileDialog", "Processor speed")},
    Text{"use_hw_shader", QT_TRANSLATE_NOOP("GameProfileDialog", "Hardware shader")},
    Text{"shaders_accurate_mul", QT_TRANSLATE_NOOP("GameProfileDialog", "Accurate multiplication")},
    Text{"disable_right_eye_render",
         QT_TRANSLATE_NOOP("GameProfileDialog", "Leave out the right eye")},
    Text{"simulate_3ds_gpu_timings",
         QT_TRANSLATE_NOOP("GameProfileDialog", "Simulate 3DS GPU timings")},
    Text{"delay_game_render_thread_us",
         QT_TRANSLATE_NOOP("GameProfileDialog", "Delay game render thread")},
    Text{"resolution_factor", QT_TRANSLATE_NOOP("GameProfileDialog", "Resolution")},
};

/// The words that are values. What is not here is shown as it is, such as "16:9" or "4x".
constexpr std::array ValueNames{
    Text{"on", QT_TRANSLATE_NOOP("GameProfileDialog", "On")},
    Text{"off", QT_TRANSLATE_NOOP("GameProfileDialog", "Off")},
    Text{"normal", QT_TRANSLATE_NOOP("GameProfileDialog", "Normal")},
    Text{"strong", QT_TRANSLATE_NOOP("GameProfileDialog", "Strong")},
    Text{"auto", QT_TRANSLATE_NOOP("GameProfileDialog", "Auto (window size)")},
    Text{"original", QT_TRANSLATE_NOOP("GameProfileDialog", "Original")},
    Text{"single", QT_TRANSLATE_NOOP("GameProfileDialog", "Single screen")},
    Text{"large", QT_TRANSLATE_NOOP("GameProfileDialog", "Large screen")},
    Text{"side by side", QT_TRANSLATE_NOOP("GameProfileDialog", "Side by side")},
    Text{"separate windows", QT_TRANSLATE_NOOP("GameProfileDialog", "Separate windows")},
    Text{"hybrid", QT_TRANSLATE_NOOP("GameProfileDialog", "Hybrid")},
    Text{"overlay", QT_TRANSLATE_NOOP("GameProfileDialog", "Overlay")},
    Text{"top right", QT_TRANSLATE_NOOP("GameProfileDialog", "Upper right")},
    Text{"middle right", QT_TRANSLATE_NOOP("GameProfileDialog", "Middle right")},
    Text{"bottom right", QT_TRANSLATE_NOOP("GameProfileDialog", "Bottom right")},
    Text{"top left", QT_TRANSLATE_NOOP("GameProfileDialog", "Upper left")},
    Text{"middle left", QT_TRANSLATE_NOOP("GameProfileDialog", "Middle left")},
    Text{"bottom left", QT_TRANSLATE_NOOP("GameProfileDialog", "Bottom left")},
    Text{"above", QT_TRANSLATE_NOOP("GameProfileDialog", "Above the large screen")},
    Text{"below", QT_TRANSLATE_NOOP("GameProfileDialog", "Below the large screen")},
    Text{"game", QT_TRANSLATE_NOOP("GameProfileDialog", "Game decides")},
    Text{"nearest", QT_TRANSLATE_NOOP("GameProfileDialog", "Nearest neighbor")},
    Text{"linear", QT_TRANSLATE_NOOP("GameProfileDialog", "Linear")},
    Text{"anime4k", "Anime4K"},
    Text{"bicubic", "Bicubic"},
    Text{"scaleforce", "ScaleForce"},
    Text{"xbrz", "xBRZ"},
    Text{"mmpx", "MMPX"},
};

template <std::size_t size>
QString Named(const std::array<Text, size>& texts, std::string_view word) {
    const auto found = std::ranges::find(texts, word, &Text::word);
    return found == texts.end()
               ? QString::fromUtf8(word.data(), static_cast<qsizetype>(word.size()))
               : QCoreApplication::translate("GameProfileDialog", found->text);
}

QString NameOf(Group group) {
    switch (group) {
    case Group::Screens:
        return GameProfileDialog::tr("Screens");
    case Group::Look:
        return GameProfileDialog::tr("Look");
    case Group::Effects:
        return GameProfileDialog::tr("Effects");
    case Group::Running:
        return GameProfileDialog::tr("How the game runs");
    case Group::Resolution:
        return GameProfileDialog::tr("Depends on your device");
    }
    return {};
}

QString NameOf(const Value& value) {
    const std::string_view key = value.field->key;
    if (key == "screen_look") {
        const auto look = Fusion::Look::Parse(value.text);
        const auto* const ready = Fusion::Look::FindReady(look);
        return ScreenLooks::Translated(ready ? ready->name : Fusion::Look::OwnLookName);
    }
    if (key == "small_screen_place") {
        using Kind = Fusion::SmallScreen::Place::Kind;
        const auto place = Fusion::SmallScreen::Parse(value.text);
        switch (place ? place->kind : Kind::Usual) {
        case Kind::Usual:
            return GameProfileDialog::tr("Not moved");
        case Kind::Free:
            return GameProfileDialog::tr("Moved by hand");
        case Kind::Left:
            return GameProfileDialog::tr("Left of the picture");
        case Kind::Right:
            return GameProfileDialog::tr("Right of the picture");
        }
    }
    if (key == "screen_pieces") {
        std::size_t count = 0;
        for (const auto& page :
             Fusion::Pieces::Parse(value.text).value_or(Fusion::Pieces::Pages{})) {
            count += page.pieces.size();
        }
        return count == 0 ? GameProfileDialog::tr("None") : QString::number(count);
    }
    const QString text = Named(ValueNames, value.text);
    if (key == "cpu_clock_percentage" || key == "sun_darkness") {
        return text + QStringLiteral(" %");
    }
    if (key == "sun_direction" || key == "sun_height") {
        return text + QStringLiteral("°");
    }
    if (key == "delay_game_render_thread_us") {
        return text + QStringLiteral(" µs");
    }
    return text;
}

QString FileFilter() {
    return GameProfileDialog::tr("Game profile") +
           QStringLiteral(" (*.%1)").arg(
               QString::fromLatin1(Extension.data(), static_cast<qsizetype>(Extension.size())));
}

/// Text of somebody else, which must not become a link or a picture
QLabel* PlainLabel(QWidget* parent) {
    auto* const label = new WrappedText(parent);
    label->setTextFormat(Qt::PlainText);
    return label;
}

QLabel* TitleLabel(const std::string& title, QWidget* parent) {
    auto* const label = PlainLabel(parent);
    label->setText(QString::fromStdString(title).simplified());
    QFont bold = label->font();
    bold.setBold(true);
    label->setFont(bold);
    return label;
}

/// The one file that is dragged along, if there is no other
QString DraggedFile(const QDropEvent* event) {
    const auto urls = event->mimeData()->urls();
    return urls.size() == 1 ? urls.front().toLocalFile() : QString{};
}

} // Anonymous namespace

GameProfileDialog::GameProfileDialog(Game game_, QWidget* parent)
    : QDialog(parent), game{std::move(game_)} {
    setWindowTitle(tr("Game Profile"));

    pages = new QStackedWidget(this);
    pages->addWidget(MakeFirstPage());
    pages->addWidget(MakeLoadPage());

    auto* const layout = new QVBoxLayout(this);
    layout->addWidget(pages);
    // Its texts adapt to any width, so nothing else asks for one
    resize(fontMetrics().averageCharWidth() * 90, fontMetrics().lineSpacing() * 32);
    setAcceptDrops(true);
}

GameProfileDialog::~GameProfileDialog() = default;

QWidget* GameProfileDialog::MakeFirstPage() {
    auto* const page = new QWidget;
    auto* const layout = new QVBoxLayout(page);

    layout->addWidget(TitleLabel(game.title, page));

    auto* const share = new QGroupBox(tr("Share yours"), page);
    auto* const share_layout = new QVBoxLayout(share);
    auto* const explanation = new WrappedText(share);
    explanation->setText(
        tr("A profile is a small file with the settings of this game: its screens, its look, the "
           "effects and what helps it to run. Nothing about you, your PC or your saves is in it, "
           "and nothing from the game."));
    share_layout->addWidget(explanation);
    name = new QLineEdit(share);
    name->setMaxLength(static_cast<int>(MaxNameLength));
    name->setPlaceholderText(tr("Name, for example: Steam Deck"));
    name->setAccessibleName(tr("Name"));
    share_layout->addWidget(name);
    note = new QLineEdit(share);
    note->setMaxLength(static_cast<int>(MaxNoteLength));
    note->setPlaceholderText(tr("Note, for example: runs at full speed"));
    note->setAccessibleName(tr("Note"));
    share_layout->addWidget(note);
    if (Settings::values.layout_option.GetValue() == Settings::LayoutOption::CustomLayout) {
        auto* const custom = new WrappedText(share);
        custom->setText(tr("Your custom screen layout stays here, because a profile cannot hold "
                           "one yet."));
        share_layout->addWidget(custom);
    }
    auto* const share_buttons = new QHBoxLayout;
    auto* const save = new QPushButton(tr("Save Profile..."), share);
    auto* const copy = new QPushButton(tr("Copy as Text"), share);
    share_buttons->addWidget(save);
    share_buttons->addWidget(copy);
    share_buttons->addStretch();
    share_layout->addLayout(share_buttons);
    layout->addWidget(share);

    auto* const get = new QGroupBox(tr("Use one from somebody else"), page);
    auto* const get_layout = new QVBoxLayout(get);
    auto* const get_explanation = new WrappedText(get);
    get_explanation->setText(tr("You see what it changes before anything happens."));
    get_layout->addWidget(get_explanation);
    auto* const get_buttons = new QHBoxLayout;
    auto* const open = new QPushButton(tr("Open Profile..."), get);
    auto* const paste = new QPushButton(tr("Paste Text"), get);
    get_buttons->addWidget(open);
    get_buttons->addWidget(paste);
    if (game.has_old_settings) {
        auto* const back = new QPushButton(tr("Bring Back My Old Settings"), get);
        back->setToolTip(tr("The settings that this game had before you used a profile"));
        get_buttons->addWidget(back);
        connect(back, &QPushButton::clicked, this, [this] { done(BringBack); });
    }
    get_buttons->addStretch();
    get_layout->addLayout(get_buttons);
    layout->addWidget(get);

    answer = PlainLabel(page);
    layout->addWidget(answer);
    layout->addStretch();

    connect(save, &QPushButton::clicked, this, &GameProfileDialog::SaveFile);
    connect(copy, &QPushButton::clicked, this, [this] {
        QGuiApplication::clipboard()->setText(QString::fromStdString(ToText(Made())));
        Say(tr("Copied. Paste it into a message, and others can use it with \"Paste Text\"."));
    });
    connect(open, &QPushButton::clicked, this, [this] {
        const QString path =
            QFileDialog::getOpenFileName(this, tr("Open Profile"), {}, FileFilter());
        if (!path.isEmpty()) {
            LoadFile(path);
        }
    });
    connect(paste, &QPushButton::clicked, this,
            [this] { Load(QGuiApplication::clipboard()->text().toStdString()); });
    return ConfigurationShared::Scrollable(page);
}

QWidget* GameProfileDialog::MakeLoadPage() {
    auto* const page = new QWidget;
    auto* const layout = new QVBoxLayout(page);

    auto* const content = new QWidget;
    around = new QVBoxLayout(content);
    about = PlainLabel(content);
    around->addWidget(TitleLabel(game.title, content));
    around->addWidget(about);
    summary = new WrappedText(content);
    around->addWidget(summary);
    list = new QWidget(content);
    around->addWidget(list);
    around->addStretch();
    layout->addWidget(ConfigurationShared::Scrollable(content), 1);

    auto* const buttons = new QHBoxLayout;
    use = new QPushButton(tr("Use These Settings"), page);
    use->setDefault(true);
    auto* const cancel = new QPushButton(tr("Back"), page);
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(use);
    layout->addLayout(buttons);

    connect(use, &QPushButton::clicked, this, &GameProfileDialog::Use);
    connect(cancel, &QPushButton::clicked, this, &GameProfileDialog::StepBack);
    return page;
}

Profile GameProfileDialog::Made() const {
    return {
        .game = game.id,
        .title = game.title,
        .name = name->text().toStdString(),
        .note = note->text().toStdString(),
        .made_with = Common::g_build_fullname,
        .values = CurrentValues(),
    };
}

void GameProfileDialog::SaveFile() {
    const Profile profile = Made();
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(
        this, tr("Save Profile"),
        folder + QLatin1Char{'/'} + QString::fromStdString(FileNameFor(profile)), FileFilter());
    if (path.isEmpty()) {
        return;
    }
    if (QFileInfo(path).suffix().isEmpty()) {
        path += QStringLiteral(".") + QString::fromLatin1(Extension.data(), Extension.size());
    }
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) &&
        file.write(QByteArray::fromStdString(ToText(profile))) > 0 && file.commit()) {
        Say(tr("Saved. Send the file to a friend or post it."));
    } else {
        Say(tr("The profile could not be written there. Choose another folder."));
    }
}

std::string GameProfileDialog::ReadFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > static_cast<qint64>(MaxFileSize)) {
        return {};
    }
    return file.read(static_cast<qint64>(MaxFileSize)).toStdString();
}

void GameProfileDialog::LoadFile(const QString& path) {
    Load(ReadFile(path));
}

void GameProfileDialog::Load(const std::string& text) {
    const Found found = Parse(text);
    switch (found.problem) {
    case Problem::NoProfile:
        Say(tr("There is no game profile in it, or a part is missing."));
        return;
    case Problem::Newer:
        Say(tr("This profile needs a newer version of Fusion3DS."));
        return;
    case Problem::Empty:
        Say(tr("There is nothing in this profile that this version of Fusion3DS can use."));
        return;
    case Problem::None:
        break;
    }
    if (FitOf(found.profile, game.id, game.title) == Fit::OtherGame) {
        const QString other =
            found.profile.title.empty()
                ? QStringLiteral("%1").arg(found.profile.game, 16, 16, QLatin1Char{'0'})
                : QString::fromStdString(found.profile.title);
        Say(tr("This profile is for another game: %1").arg(other));
        return;
    }
    Say({});
    ShowChanges(found);
}

void GameProfileDialog::ShowChanges(const Found& found) {
    const Profile& profile = found.profile;
    QStringList lines;
    if (!profile.name.empty()) {
        lines << QString::fromStdString(profile.name);
    }
    if (!profile.note.empty()) {
        lines << QString::fromStdString(profile.note);
    }
    if (!profile.made_with.empty()) {
        lines << tr("Made with %1").arg(QString::fromStdString(profile.made_with));
    }
    about->setText(lines.join(QLatin1Char{'\n'}));
    about->setVisible(!lines.isEmpty());

    changes.clear();
    auto* const made = new QWidget;
    auto* const layout = new QVBoxLayout(made);
    layout->setContentsMargins(0, 0, 0, 0);
    for (const Group group :
         {Group::Screens, Group::Look, Group::Effects, Group::Running, Group::Resolution}) {
        QVBoxLayout* box_layout = nullptr;
        for (const Value& value : profile.values) {
            const Value now{value.field, value.field->get()};
            if (value.field->group != group || now == value) {
                continue;
            }
            if (!box_layout) {
                auto* const box = new QGroupBox(NameOf(group), made);
                box_layout = new QVBoxLayout(box);
                layout->addWidget(box);
            }
            const QString old = now.text.empty() ? tr("Custom layout") : NameOf(now);
            QString change =
                tr("%1: %2 (now %3)").arg(Named(FieldNames, value.field->key), NameOf(value), old);
            auto* const box = new QCheckBox(change.replace(QLatin1Char{'&'}, QStringLiteral("&&")));
            box->setChecked(group != Group::Resolution);
            connect(box, &QCheckBox::toggled, this, &GameProfileDialog::UpdateUseButton);
            box_layout->addWidget(box);
            changes.emplace_back(box, value);
        }
    }
    delete around->replaceWidget(list, made);
    delete std::exchange(list, made);

    QString text = changes.empty() ? tr("This game is already set like this.")
                                   : tr("This is what changes, only for this game. Untick what you "
                                        "do not want.");
    if (FitOf(profile, game.id, game.title) == Fit::OtherRegion) {
        text += QStringLiteral(" ") + tr("The profile was made with the game of another region.");
    }
    if (found.skipped > 0) {
        text +=
            QStringLiteral(" ") +
            tr("Settings left out, because this version or this computer does not have them: %1.")
                .arg(found.skipped);
    }
    if (game.is_running && !changes.empty()) {
        text += QStringLiteral(" ") +
                tr("The game is running, so some of it only works after you start it again.");
    }
    summary->setText(text);
    UpdateUseButton();
    pages->setCurrentIndex(1);
    (changes.empty() ? static_cast<QWidget*>(use) : changes.front().first)->setFocus();
}

void GameProfileDialog::UpdateUseButton() {
    use->setEnabled(
        std::ranges::any_of(changes, [](const auto& change) { return change.first->isChecked(); }));
}

void GameProfileDialog::Use() {
    chosen.clear();
    for (const auto& [box, value] : changes) {
        if (box->isChecked()) {
            chosen.push_back(value);
        }
    }
    accept();
}

void GameProfileDialog::Say(const QString& text) {
    answer->setText(text);
}

bool GameProfileDialog::StepBack() {
    if (pages->currentIndex() == 0) {
        return false;
    }
    pages->setCurrentIndex(0);
    return true;
}

void GameProfileDialog::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier && StepBack()) {
        return;
    }
    QDialog::keyPressEvent(event);
}

void GameProfileDialog::dragEnterEvent(QDragEnterEvent* event) {
    if (!DraggedFile(event).isEmpty()) {
        event->acceptProposedAction();
    }
}

void GameProfileDialog::dropEvent(QDropEvent* event) {
    event->acceptProposedAction();
    pages->setCurrentIndex(0); // Where the answer is, if it cannot be used
    LoadFile(DraggedFile(event));
}

void GMainWindow::OnGameProfileFile(const QString& profile) {
    if (emulation_running) {
        OnGameProfile({}, profile);
        return;
    }
    const Found found = Parse(GameProfileDialog::ReadFile(profile));
    const QString game = game_list->FindGameOf(found.profile);
    if (!game.isEmpty()) {
        OnGameProfile(game, profile);
        return;
    }
    // Without its game nothing can be done with it
    const QString title = QString::fromStdString(found.profile.title);
    const QString text = found.problem == Problem::NoProfile
                             ? tr("There is no game profile in it, or a part is missing.")
                         : title.isEmpty()
                             ? tr("The game of this profile is not in your list.")
                             : tr("This profile is for %1, which is not in your list.").arg(title);
    // The title is from somebody else, and a tag in it could load a picture from a server
    Popups::Information(this, tr("Game Profile"), Qt::convertFromPlainText(text));
}

void GMainWindow::OnGameProfile(const QString& file, const QString& profile) {
    const auto say = [this](const QString& text) {
        Popups::Information(this, tr("Game Profile"), text);
    };
    std::unique_ptr<Loader::AppLoader> found;
    Loader::AppLoader* loader = nullptr;
    const bool is_running = emulation_running && system.IsPoweredOn();
    if (emulation_running && (!is_running || !file.isEmpty())) {
        // Opening it reads all settings of its game, and the running one would go on with those
        say(tr("While a game is running, you can only open its own profile. Stop the game first."));
        return;
    }
    if (is_running) {
        loader = &system.GetAppLoader();
    } else {
        found = Loader::GetLoader(file.toStdString());
        loader = found.get();
    }
    u64 id{};
    if (!loader || loader->ReadProgramId(id) != Loader::ResultStatus::Success || id == 0) {
        say(tr("Only games can have a profile."));
        return;
    }
    const std::string config_name = fmt::format("{:016X}", id);
    std::string title;
    loader->ReadTitle(title, false);

    Settings::SetConfiguringGlobal(false);
    settings_are_open = true;
    bool is_changed = false;
    bool has_worked = true;
    bool is_back = false;
    {
        // As for its properties: this loads all settings of the game. While it runs, they are
        // loaded already, and the player may have changed some of them only until it ends.
        std::optional<QtConfig> game_config;
        if (!is_running) {
            game_config.emplace(config_name, QtConfig::ConfigType::PerGameConfig);
        }
        GameProfileDialog dialog({.id = id,
                                  .title = title,
                                  .has_old_settings = HasOldSettings(config_name),
                                  .is_running = is_running},
                                 this);
        if (!profile.isEmpty()) {
            dialog.LoadFile(profile);
        }
        const int result = Popups::Exec(dialog, Popups::Shape::Page);
        if (result == QDialog::Accepted) {
            has_worked = KeepOldSettings(config_name);
            if (has_worked) {
                QStringList keys;
                for (const Value& value : dialog.Chosen()) {
                    value.field->set(value.text);
                    keys << QString::fromUtf8(value.field->key.data(),
                                              static_cast<qsizetype>(value.field->key.size()));
                }
                if (game_config) {
                    game_config->Save();
                } else {
                    has_worked = QtConfig::SaveSomeOfGame(config_name, keys);
                }
                is_changed = has_worked;
            }
        } else if (result == GameProfileDialog::BringBack) {
            has_worked = is_changed = is_back = BringBackOldSettings(config_name);
        }
    }
    if (is_changed && is_running) {
        if (is_back) { // They are only in the file
            QtConfig game_config(config_name, QtConfig::ConfigType::PerGameConfig);
        }
        system.ApplySettings();
        render_window->OnFramebufferSizeChanged();
    }
    OnSettingsClosed();

    if (!has_worked) {
        Popups::Warning(this, tr("Game Profile"),
                        tr("The settings of this game could not be written, so nothing has "
                           "changed. Look for a full disk or a folder that cannot be written to."));
    } else if (is_changed) {
        QString name = QString::fromStdString(title).simplified();
        if (name.isEmpty()) {
            name = tr("this game");
        }
        say(Qt::convertFromPlainText(
            is_back ? tr("The old settings of %1 are back.").arg(name)
                    : tr("The settings of %1 have changed. To go back, open Game Profile again.")
                          .arg(name)));
    }
}
