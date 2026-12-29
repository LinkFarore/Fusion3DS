// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTranslator>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include "citra_qt/azahar_import.h"
#include "citra_qt/popups.h"
#include "citra_qt/uisettings.h"
#include "citra_qt/util/util.h"
#include "common/logging/log.h"
#include "fusion/import/running.h"

using namespace Fusion::Import;

namespace {

constexpr std::size_t NumKinds = static_cast<std::size_t>(Kind::Title) + 1;
/// More than anybody reads. The log has all of them.
constexpr std::size_t MostProblems = 100;
constexpr int BarSteps = 1000;

QString ToQString(const std::filesystem::path& path) {
    return QDir::toNativeSeparators(QString::fromStdString(ToText(path)));
}

QString TimeText(std::filesystem::file_time_type time) {
    // The clock of the files does not have to be that of the system
    const auto age = std::chrono::duration_cast<std::chrono::seconds>(
        std::filesystem::file_time_type::clock::now() - time);
    return QLocale().toString(QDateTime::currentDateTime().addSecs(-age.count()),
                              QLocale::ShortFormat);
}

/// How many there are of each kind
using Numbers = std::array<std::size_t, NumKinds>;

void Add(Numbers& numbers, const Item& item) {
    ++numbers[static_cast<std::size_t>(item.kind)];
}

/// Such as "3 texture packs". `brief` leaves out what only belongs to other things.
QStringList Names(const Numbers& numbers, bool brief) {
    QStringList names;
    const auto add = [&](Kind kind, const QString& one, const QString& many) {
        const std::size_t number = numbers[static_cast<std::size_t>(kind)];
        if (number != 0) {
            names += number == 1 ? one : many.arg(number);
        }
    };
    add(Kind::Save, AzaharImportDialog::tr("1 save"), AzaharImportDialog::tr("%1 saves"));
    if (!brief) {
        add(Kind::ExtraData, AzaharImportDialog::tr("extra data of 1 game"),
            AzaharImportDialog::tr("extra data of %1 games"));
        add(Kind::ConsoleSettings, AzaharImportDialog::tr("name and settings of the console"), {});
        add(Kind::SystemSave, AzaharImportDialog::tr("1 save of the console"),
            AzaharImportDialog::tr("%1 saves of the console"));
        add(Kind::Miis, AzaharImportDialog::tr("Miis"), {});
        add(Kind::PlayTime, AzaharImportDialog::tr("play times"), {});
    }
    add(Kind::Title, AzaharImportDialog::tr("1 installed game, update or DLC"),
        AzaharImportDialog::tr("%1 installed games, updates and DLC"));
    add(Kind::Textures, AzaharImportDialog::tr("1 texture pack"),
        AzaharImportDialog::tr("%1 texture packs"));
    add(Kind::Mod, AzaharImportDialog::tr("1 mod"), AzaharImportDialog::tr("%1 mods"));
    add(Kind::Filter, AzaharImportDialog::tr("1 picture filter"),
        AzaharImportDialog::tr("%1 picture filters"));
    add(Kind::Cheats, AzaharImportDialog::tr("cheats for 1 game"),
        AzaharImportDialog::tr("cheats for %1 games"));
    if (!brief) {
        add(Kind::GameSettings, AzaharImportDialog::tr("settings of 1 game"),
            AzaharImportDialog::tr("settings of %1 games"));
        add(Kind::SystemFile, AzaharImportDialog::tr("1 file or folder of the console"),
            AzaharImportDialog::tr("%1 files and folders of the console"));
        add(Kind::SdFile, AzaharImportDialog::tr("1 file or folder of the SD card"),
            AzaharImportDialog::tr("%1 files and folders of the SD card"));
    }
    return names;
}

QString TextOf(Section section) {
    switch (section) {
    case Section::Saves:
        return AzaharImportDialog::tr("Saves and extra data");
    case Section::Titles:
        return AzaharImportDialog::tr("Installed games");
    case Section::Packs:
        return AzaharImportDialog::tr("Texture packs and mods");
    case Section::Cheats:
        return AzaharImportDialog::tr("Cheats");
    case Section::Console:
        return AzaharImportDialog::tr("Console and SD card");
    case Section::GameSettings:
        break;
    }
    return AzaharImportDialog::tr("Settings of single games");
}

/// Why something did not come over
QString TextOf(Reason reason) {
    switch (reason) {
    case Reason::NoAccess:
        return AzaharImportDialog::tr("you are not allowed to read it");
    case Reason::CannotRead:
        return AzaharImportDialog::tr("it cannot be read");
    case Reason::CannotWrite:
        return AzaharImportDialog::tr("it cannot be written");
    case Reason::NoRoom:
        return AzaharImportDialog::tr("the drive is full");
    case Reason::Changed:
        return AzaharImportDialog::tr("another program is writing to it");
    case Reason::LinkBroken:
        return AzaharImportDialog::tr("it is a link to something that is not there");
    case Reason::LinkLoops:
        return AzaharImportDialog::tr("it is a link to a folder around it");
    case Reason::NoFile:
        break;
    }
    return AzaharImportDialog::tr("it is no file");
}

QString List(const QStringList& lines) {
    QString html;
    for (const QString& line : lines) {
        html += QStringLiteral("<li>%1</li>").arg(line.toHtmlEscaped());
    }
    return QStringLiteral("<ul style=\"margin-left: 14px; -qt-list-indent: 0;\">%1</ul>").arg(html);
}

QString Bold(const QString& text) {
    return QStringLiteral("<b>%1</b>").arg(text.toHtmlEscaped());
}

/// Whether the player has chosen another language than the one that the first start takes from the
/// system (GMainWindow::LoadTranslation)
bool HasOwnLanguage() {
    const QString own = UISettings::values.language;
    if (own.isEmpty()) {
        return false; // That of the system
    }
    const QString english = QStringLiteral("en");
    for (QString language : QLocale::system().uiLanguages()) {
        language.replace(QLatin1Char('-'), QLatin1Char('_'));
        if (language == english || QTranslator{}.load(language, QStringLiteral(":/languages/"))) {
            return own != language;
        }
    }
    return own != english;
}

} // Anonymous namespace

AzaharImportDialog::AzaharImportDialog(QWidget* parent, Host host_, Folders ours_, bool asked_)
    : QDialog(parent), host{std::move(host_)}, ours{std::move(ours_)}, asked{asked_} {
    source_row = new QWidget(this);
    source_label = new QLabel(source_row);
    source_box = new QComboBox(source_row);
    source_box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    source_box->setMinimumContentsLength(12);
    source_box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    folder_button = new QPushButton(source_row);
    folder_button->setAutoDefault(false);
    auto* const source_layout = new QHBoxLayout(source_row);
    source_layout->setContentsMargins({});
    source_layout->addWidget(source_label);
    source_layout->addWidget(source_box, 1);
    source_layout->addWidget(folder_button);

    // Everything between the folder and the buttons. This part can scroll.
    auto* const area = new QScrollArea(this);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setFocusPolicy(Qt::NoFocus);
    auto* const inside = new QWidget(area);
    const auto add_label = [inside] {
        auto* const label = new QLabel(inside);
        label->setWordWrap(true);
        label->setTextFormat(Qt::RichText);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        return label;
    };
    headline = add_label();
    warning = add_label();
    text = add_label();
    status = add_label();
    status->setTextFormat(Qt::PlainText);
    again_button = new QPushButton(inside);
    again_button->setAutoDefault(false);
    again_button->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    choices = new QWidget(inside);
    grid = new QGridLayout(choices);
    grid->setContentsMargins({});
    grid->setColumnStretch(1, 1);
    bar = new QProgressBar(inside);
    bar->setTextVisible(false);
    auto* const inside_layout = new QVBoxLayout(inside);
    inside_layout->setContentsMargins({});
    inside_layout->addWidget(headline);
    inside_layout->addWidget(warning);
    inside_layout->addWidget(again_button);
    inside_layout->addWidget(choices);
    inside_layout->addWidget(bar);
    inside_layout->addWidget(status);
    inside_layout->addSpacing(8);
    inside_layout->addWidget(text);
    inside_layout->addStretch();
    area->setWidget(inside);
    area->viewport()->setAutoFillBackground(false);
    inside->setAutoFillBackground(false);

    never_button = new QPushButton(this);
    never_button->setAutoDefault(false);
    back_button = new QPushButton(this);
    back_button->setAutoDefault(false);
    main_button = new QPushButton(this);
    main_button->setDefault(true);
    auto* const buttons = new QHBoxLayout;
    buttons->addWidget(never_button);
    buttons->addStretch();
    buttons->addWidget(back_button);
    buttons->addWidget(main_button);

    auto* const layout = new QVBoxLayout(this);
    layout->addWidget(source_row);
    layout->addWidget(area, 1);
    layout->addLayout(buttons);
    resize(620, 560);

    connect(source_box, &QComboBox::activated, this, &AzaharImportDialog::Look);
    connect(folder_button, &QPushButton::clicked, this, &AzaharImportDialog::ChooseFolder);
    connect(again_button, &QPushButton::clicked, this, &AzaharImportDialog::Look);
    connect(never_button, &QPushButton::clicked, this, [this] {
        is_done = true;
        QDialog::reject();
    });
    connect(back_button, &QPushButton::clicked, this, &AzaharImportDialog::reject);
    connect(main_button, &QPushButton::clicked, this, [this] {
        if (page == Page::Finished) {
            accept();
        } else if (page == Page::Nothing) {
            ChooseFolder();
        } else {
            Start();
        }
    });
    connect(&looking, &QFutureWatcher<Plan>::finished, this, &AzaharImportDialog::OnLooked);
    connect(&copying, &QFutureWatcher<Outcome>::finished, this, &AzaharImportDialog::OnCopied);
    connect(&timer, &QTimer::timeout, this, [this] {
        if (page == Page::Copying) {
            ShowProgress();
        } else {
            UpdateWarnings();
        }
    });

    sources = FindSources(SystemPlaces());
    // A copy of Fusion3DS that was told to use the folder of another one
    std::erase_if(sources, [this](const Source& source) {
        return IsSameFolder(source.folders.user, ours.user);
    });
    FillSources();
    if (sources.empty()) {
        ShowPage(Page::Nothing);
    } else {
        Look();
    }
}

AzaharImportDialog::~AzaharImportDialog() {
    StopWork();
}

void AzaharImportDialog::reject() {
    if (page == Page::Copying) {
        stop = true; // Closes only when the player has seen how far it came
        ShowProgress();
        return;
    }
    QDialog::reject();
}

void AzaharImportDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        ShowPage(page);
    }
    QDialog::changeEvent(event);
}

void AzaharImportDialog::StopWork() {
    stop = true;
    timer.stop();
    looking.waitForFinished();
    copying.waitForFinished();
}

// Where from

QString AzaharImportDialog::SourceName() const {
    const int index = source_box->currentIndex();
    return index < 0 ? QStringLiteral("Azahar")
                     : QString::fromStdString(sources[static_cast<std::size_t>(index)].name);
}

void AzaharImportDialog::FillSources() {
    const QSignalBlocker blocker(source_box);
    source_box->clear();
    for (const Source& source : sources) {
        const QString path = ToQString(source.folders.user);
        source_box->addItem(
            QStringLiteral("%1 (%2)").arg(QString::fromStdString(source.name), path));
        source_box->setItemData(source_box->count() - 1, path, Qt::ToolTipRole);
    }
}

void AzaharImportDialog::ChooseFolder() {
    const QString path = QFileDialog::getExistingDirectory(this, tr("Choose the Folder of Azahar"),
                                                           QDir::homePath());
    if (path.isEmpty()) {
        return;
    }
    auto source = OpenSource(FromText(path.toStdString()), SystemPlaces());
    if (!source) {
        Popups::Warning(this, windowTitle(),
                        tr("There is nothing of Azahar, Citra or Lime3DS in this folder. Choose "
                           "the one with the folders \"sdmc\" and \"nand\". For a portable copy, "
                           "this is the folder \"user\" beside the program."));
        return;
    }
    if (IsSameFolder(source->folders.user, ours.user)) {
        Popups::Information(this, windowTitle(), tr("This is the folder of Fusion3DS itself."));
        return;
    }
    const auto known = std::ranges::find_if(sources, [&source](const Source& other) {
        return IsSameFolder(other.folders.user, source->folders.user);
    });
    const auto index = known - sources.begin();
    if (known == sources.end()) {
        sources.push_back(std::move(*source));
    }
    FillSources();
    source_box->setCurrentIndex(static_cast<int>(index));
    Look();
}

// What is there

void AzaharImportDialog::Look() {
    StopWork();
    ShowPage(Page::Looking);
    stop = false;
    Source& source = sources[static_cast<std::size_t>(source_box->currentIndex())];
    // Its settings can be other ones by now, and a drive can be there again
    if (auto now = OpenSource(source.folders.user, SystemPlaces())) {
        source = std::move(*now);
    }
    looking.setFuture(QtConcurrent::run([this, source, folders = ours] {
        return MakePlan(source, folders, [this] { return !stop; });
    }));
}

void AzaharImportDialog::OnLooked() {
    if (stop) {
        return; // Another folder was chosen
    }
    plan = looking.result();
    is_new = !HasOwnSettings(ours) && !HasOwnLanguage();
    ShowChoices();
    ShowPage(Page::Choosing);
    timer.start(3000);
}

void AzaharImportDialog::UpdateWarnings() {
    QStringList lines;
    if (IsRunning(plan.source.name)) {
        lines += Bold(tr("%1 is running.").arg(SourceName())) + QLatin1Char(' ') +
                 tr("Close it first, so that it has written all of your saves.").toHtmlEscaped();
    }
    if (plan.states != 0) {
        lines += Bold(plan.states == 1 ? tr("1 save state stays behind.")
                                       : tr("%1 save states stay behind.").arg(plan.states)) +
                 QLatin1Char(' ') +
                 tr("They load only in the version of %1 that made them. To go on from there, save "
                    "inside the game in %1 first.")
                     .arg(SourceName())
                     .toHtmlEscaped();
    }
    if (shortage) {
        lines += Bold(tr("There is not enough room.")) + QLatin1Char(' ') +
                 tr("This needs %1, and %2 are free. Untick something, or make room.")
                     .arg(ReadableByteSize(shortage->needed), ReadableByteSize(shortage->available))
                     .toHtmlEscaped();
    }
    if (!plan.source.missing.empty()) {
        lines +=
            Bold((plan.source.only_console_missing
                      ? tr("The folder that %1 keeps the data of the console in is not there:")
                      : tr("The folder that %1 keeps your saves in is not there:"))
                     .arg(SourceName())) +
            QLatin1Char(' ') +
            QDir::toNativeSeparators(QString::fromStdString(plan.source.missing)).toHtmlEscaped() +
            QStringLiteral("<br>") +
            tr("If it is on another drive, connect that one and look again.").toHtmlEscaped();
    }
    if (!plan.problems.empty()) {
        lines +=
            tr("Some folders cannot be read: %1")
                .arg(QDir::toNativeSeparators(QString::fromStdString(plan.problems.front().path)))
                .toHtmlEscaped();
    }
    const QString all = lines.join(QStringLiteral("<br><br>"));
    if (warning->text() != all) {
        warning->setText(all);
    }
    warning->setVisible(!lines.isEmpty());
    again_button->setVisible(!plan.source.missing.empty());
}

void AzaharImportDialog::ClearChoices() {
    while (QLayoutItem* const item = grid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    sections = {};
    settings.clear();
    both.clear();
    last_row = 0;
}

void AzaharImportDialog::AddHeading(const QString& heading) {
    auto* const label = new QLabel(heading, choices);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    grid->addWidget(label, last_row++, 0, 1, 2);
}

AzaharImportDialog::Row AzaharImportDialog::AddRow(const QString& name, const QString& detail,
                                                   const QString& hint, bool possible,
                                                   bool ticked) {
    // Names of games can have this letter, which would underline the next one
    auto* const box =
        new QCheckBox(QString(name).replace(QLatin1Char('&'), QStringLiteral("&&")), choices);
    box->setEnabled(possible);
    box->setChecked(possible && ticked);
    box->setToolTip(hint);
    auto* const label = new QLabel(detail, choices);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    label->setEnabled(possible);
    label->setToolTip(hint);
    grid->addWidget(box, last_row, 0);
    grid->addWidget(label, last_row++, 1);
    connect(box, &QCheckBox::toggled, this, &AzaharImportDialog::UpdateRoom);
    return {.box = box, .detail = label};
}

void AzaharImportDialog::ShowChoices() {
    ClearChoices();

    const auto add_section = [this](Section section, const QString& hint) {
        std::size_t added = 0;
        std::size_t kept = 0;
        std::size_t shared = 0;
        u64 bytes = 0;
        for (const Item& item : plan.items) {
            if (SectionOf(item.kind) != section) {
                continue;
            }
            if (item.state == State::New && !item.is_part) {
                ++added;
                bytes += item.bytes;
            } else if (item.state == State::Shared) {
                ++shared;
            } else {
                ++kept;
            }
        }
        if (added + kept + shared == 0) {
            return;
        }
        QStringList parts;
        if (added != 0) {
            // The size of little things matters to nobody
            parts += bytes < (1 << 20) ? tr("%1 new").arg(added)
                                       : tr("%1 new (%2)").arg(added).arg(ReadableByteSize(bytes));
        }
        if (kept != 0) {
            parts += tr("%1 you already have").arg(kept);
        }
        if (shared != 0) {
            parts += tr("%1 in a folder that both use").arg(shared);
        }
        sections[static_cast<std::size_t>(section)] =
            AddRow(TextOf(section), parts.join(QStringLiteral(", ")), hint, added != 0, true);
    };
    add_section(Section::Saves,
                tr("Saves and extra data of games, Miis, friends and other data of the console, "
                   "and how long you have played"));
    add_section(Section::Titles, tr("Games, updates and DLC"));
    add_section(Section::Packs, tr("Texture packs, mods and picture filters"));
    add_section(Section::Cheats, {});
    add_section(Section::Console,
                tr("System files, tickets and keys of the console, homebrew and photos"));
    add_section(Section::GameSettings, {});

    const auto add_settings = [this](u32 parts, const QString& name, const QString& detail,
                                     const QString& hint, bool ticked) {
        if (plan.settings.parts & parts) {
            settings.emplace(parts, AddRow(name, detail, hint, true, ticked));
        }
    };
    const std::size_t folders = plan.settings.game_folders.size();
    QStringList folder_names;
    for (const std::string& folder : plan.settings.game_folders) {
        folder_names += QDir::toNativeSeparators(QString::fromStdString(folder));
    }
    add_settings(GameFolders, tr("Folders with your games"),
                 folders == 1 ? tr("1 folder") : tr("%1 folders").arg(folders),
                 folder_names.join(QLatin1Char('\n')), true);
    const QString instead = is_new ? tr("as in %1").arg(SourceName()) : tr("in place of yours");
    add_settings(ControlSettings, tr("Controls"), instead,
                 tr("Buttons, controllers and keyboard shortcuts"), is_new);
    if (is_new) {
        add_settings(PictureSettings | OtherSettings, tr("Other settings"), instead,
                     tr("Graphics, screen layout, sound, language and system"), true);
    } else {
        add_settings(PictureSettings, tr("Graphics, layout, sound"), instead, {}, false);
    }

    // Saves that are here and there. The settings of the console have no title.
    constexpr u64 console = 0;
    std::map<u64, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const Item& item = plan.items[i];
        if (item.CanReplace() && (item.title_id != 0 || item.kind == Kind::ConsoleSettings)) {
            groups[item.title_id].push_back(i);
        }
    }
    // Extra data without a save says nothing to anybody
    std::erase_if(groups, [this](const auto& group) {
        return group.first != console &&
               std::ranges::none_of(plan.items, [&group](const Item& item) {
                   return item.kind == Kind::Save && item.title_id == group.first;
               });
    });
    if (groups.empty()) {
        return;
    }
    QString heading = tr("These are here and in %1. Yours stay. Tick what you want to have from %1 "
                         "instead, then yours is kept beside it.")
                          .arg(SourceName());
    const auto has_extra = [this](const auto& group) {
        return std::ranges::any_of(
            group.second, [this](std::size_t i) { return plan.items[i].kind == Kind::ExtraData; });
    };
    if (std::ranges::any_of(groups, has_extra)) {
        heading += QLatin1Char(' ') + tr("The save and the extra data of a game go together.");
    }
    AddHeading(heading);
    for (auto& [title_id, items] : groups) {
        QString name = tr("Name and settings of the console");
        if (title_id != console) {
            name = NameOf(title_id);
        }
        if (name.isEmpty()) {
            name = QStringLiteral("%1").arg(title_id, 16, 16, QLatin1Char('0')).toUpper();
        }
        auto time = std::filesystem::file_time_type::min();
        auto our_time = time;
        // Without any save, somebody has only just begun here
        bool ticked = title_id == console && !plan.ours_has_saves;
        for (const std::size_t i : items) {
            const Item& item = plan.items[i];
            time = std::max(time, item.time);
            if (item.state == State::Kept) { // We have none of a part that is new
                our_time = std::max(our_time, item.our_time);
            }
            ticked = ticked || (item.kind == Kind::Save && item.state == State::New);
        }
        QString detail =
            tr("%1: %2\nYours: %3").arg(SourceName(), TimeText(time), TimeText(our_time));
        if (title_id == console && plan.brings_miis) {
            detail +=
                QLatin1Char('\n') +
                tr("With yours, the Miis from %1 count as made on another console. Some games, "
                   "such as Tomodachi Life, can then refuse them.")
                    .arg(SourceName());
        }
        Row row = AddRow(name, detail, {}, true, ticked);
        row.items = std::move(items);
        both.push_back(std::move(row));
    }
}

QString AzaharImportDialog::NameOf(u64 title_id) const {
    return title_id != 0 && host.name_of ? host.name_of(title_id).simplified() : QString{};
}

Choice AzaharImportDialog::Chosen() const {
    Choice choice{};
    for (std::size_t i = 0; i < choice.size(); ++i) {
        choice[i] = sections[i].box && sections[i].box->isChecked();
    }
    return choice;
}

u32 AzaharImportDialog::ChosenSettings() const {
    u32 parts = 0;
    for (const auto& [part, row] : settings) {
        parts |= row.box->isChecked() ? part : 0;
    }
    return parts;
}

void AzaharImportDialog::UpdateRoom() {
    if (page != Page::Choosing) {
        return;
    }
    const Choice choice = Chosen();
    bool any = ChosenSettings() != 0 || std::ranges::find(choice, true) != choice.end();
    for (const Row& row : both) {
        for (const std::size_t i : row.items) {
            plan.items[i].replace = row.box->isChecked();
        }
        any = any || row.box->isChecked();
    }
    shortage = FindShortage(plan, choice);
    main_button->setEnabled(any && !shortage);
    UpdateWarnings();
}

// Bringing it over

void AzaharImportDialog::Start() {
    if (IsRunning(plan.source.name) &&
        Popups::Question(this, windowTitle(),
                         tr("%1 is still running. A save that it is writing right now does not "
                            "come over. Go on anyway?")
                             .arg(SourceName()),
                         QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    if (page != Page::Choosing) {
        return;
    }
    if (host.prepare) {
        host.prepare();
    }
    stop = false;
    copied = 0;
    to_copy = 0;
    ShowPage(Page::Copying);
    copying.setFuture(QtConcurrent::run([this, choice = Chosen()] {
        return Run(plan, choice, {.progress = [this](const Progress& progress) {
                       copied = progress.done;
                       to_copy = progress.total;
                       current = progress.item;
                       return !stop;
                   }});
    }));
    timer.start(100);
}

void AzaharImportDialog::ShowProgress() {
    const u64 total = to_copy;
    bar->setValue(total == 0 ? 0
                             : static_cast<int>(static_cast<double>(copied) /
                                                static_cast<double>(total) * BarSteps));
    if (stop) {
        status->setText(tr("Stopping..."));
        back_button->setEnabled(false);
        return;
    }
    const std::size_t index = current;
    if (total == 0 || index >= plan.items.size()) {
        status->clear();
        return;
    }
    // What this reads does not change while it is copied
    const Item& item = plan.items[index];
    const QString name = NameOf(item.title_id);
    status->setText(name.isEmpty()
                        ? TextOf(SectionOf(item.kind))
                        : QStringLiteral("%1: %2").arg(TextOf(SectionOf(item.kind)), name));
}

void AzaharImportDialog::OnCopied() {
    timer.stop();
    const Outcome outcome = copying.result();
    std::vector<Problem> settings_problems;
    std::vector<std::string> left_folders;
    u32 parts = 0;
    if (!outcome.stopped && !outcome.shortage && !outcome.drive_full) {
        parts = ChosenSettings();
        if (parts != 0) {
            host.change_settings([&] {
                for (const std::string& key :
                     TakeSettings(plan.source, ours, parts, settings_problems)) {
                    LOG_INFO(Frontend, "Not taken over, because it leads into that folder: {}",
                             key);
                }
            });
        }
        // Without this box, there was nothing else to bring
        if (!settings.contains(GameFolders) || (parts & GameFolders)) {
            left_folders = plan.settings.left_folders;
        }
        // The saves can still come over once their drive is there
        is_done = plan.source.missing.empty();
    }
    has_brought_files =
        std::ranges::any_of(plan.items, [](const Item& item) { return item.state == State::Done; });
    LOG_INFO(Frontend, "Brought over from {}: {} files or folders, {} problems, settings {:#x}",
             plan.source.name, std::ranges::count(plan.items, State::Done, &Item::state),
             outcome.problems.size() + settings_problems.size(), parts);
    for (const std::string& folder : left_folders) {
        LOG_INFO(Frontend, "This folder with games is in that of {}: {}", plan.source.name, folder);
    }
    ShowResult(outcome, settings_problems, left_folders, settings_problems.empty() ? parts : 0);
    ShowPage(Page::Finished);
}

void AzaharImportDialog::ShowResult(const Outcome& outcome,
                                    const std::vector<Problem>& settings_problems,
                                    const std::vector<std::string>& left_folders, u32 parts) {
    Numbers done{};
    Numbers kept{};
    QStringList aside;
    QStringList old_miis; // Nobody has asked to exchange these
    for (const Item& item : plan.items) {
        if (!item.aside.empty()) {
            (item.kind == Kind::Miis ? old_miis : aside) += ToQString(item.aside);
        }
        if (item.state == State::Done) {
            Add(done, item);
        } else if (item.state == State::Kept || item.state == State::Same) {
            Add(kept, item);
        }
    }
    QStringList names = Names(done, false);
    if (parts & GameFolders) {
        names += tr("folders with your games");
    }
    if (parts & ControlSettings) {
        names += tr("controls");
    }
    if (parts & OtherSettings) {
        names += tr("settings for graphics, layout, sound and more");
    } else if (parts & PictureSettings) {
        names += tr("settings for graphics, layout and sound");
    }

    QString html;
    const auto add = [&html](const QString& title, const QStringList& lines) {
        html += Bold(title) + List(lines);
    };
    if (outcome.shortage) {
        html += Bold(tr("There is not enough room.")) + QLatin1Char(' ') +
                tr("This needs %1, and %2 are free. Nothing was copied.")
                    .arg(ReadableByteSize(outcome.shortage->needed),
                         ReadableByteSize(outcome.shortage->available))
                    .toHtmlEscaped();
    } else if (outcome.drive_full) {
        html += Bold(tr("The drive is full.")) + QLatin1Char(' ') +
                tr("What has come over is complete. Make room and do it again to get the rest.")
                    .toHtmlEscaped();
    } else if (outcome.stopped) {
        html += Bold(tr("Stopped.")) + QLatin1Char(' ') +
                tr("What has come over is complete. Do it again to get the rest.").toHtmlEscaped();
    }
    if (!html.isEmpty()) {
        html += QStringLiteral("<br><br>");
    }
    if (!plan.source.missing.empty()) {
        const bool only_console = plan.source.only_console_missing;
        html += Bold(only_console ? tr("The data of the console did not come over.")
                                  : tr("Your saves did not come over.")) +
                QLatin1Char(' ') +
                (only_console ? tr("The folder that %1 keeps it in is not there: %2")
                              : tr("The folder that %1 keeps them in is not there: %2"))
                    .arg(SourceName(),
                         QDir::toNativeSeparators(QString::fromStdString(plan.source.missing)))
                    .toHtmlEscaped() +
                QStringLiteral("<br><br>");
    }
    if (names.isEmpty()) {
        html += Bold(tr("Nothing came over.")) + QStringLiteral("<br>");
    } else {
        add(tr("This came over:"), names);
    }
    if (const QStringList stayed = Names(kept, false); !stayed.isEmpty()) {
        add(tr("You had this already, and it stayed as it was:"), stayed);
    }
    if (!aside.isEmpty()) {
        add(tr("Your own saves that you have exchanged are still here:"), aside);
    }
    if (!old_miis.isEmpty()) {
        add(tr("Your list of Miis from before is also still here:"), old_miis);
    }

    std::vector<Problem> problems = outcome.problems;
    problems.insert(problems.end(), settings_problems.begin(), settings_problems.end());
    // What could not be looked into has not been tried
    problems.insert(problems.end(), plan.problems.begin(), plan.problems.end());
    const bool some_miis_left =
        plan.miis_without_room != 0 && std::ranges::any_of(plan.items, [](const Item& item) {
            return item.kind == Kind::Miis &&
                   (item.state == State::Done || item.state == State::Kept);
        });
    if (!problems.empty() || some_miis_left) {
        QStringList lines;
        if (some_miis_left) {
            lines +=
                plan.miis_without_room == 1
                    ? tr("1 Mii, because a console has room for 100")
                    : tr("%1 Miis, because a console has room for 100").arg(plan.miis_without_room);
        }
        std::size_t shown = 0;
        for (const Problem& problem : problems) {
            if (shown == MostProblems) {
                lines += tr("%1 more, which are in the log").arg(problems.size() - shown);
                break;
            }
            ++shown;
            lines += QStringLiteral("%1: %2").arg(
                QDir::toNativeSeparators(QString::fromStdString(problem.path)),
                TextOf(problem.reason));
        }
        add(tr("This did not come over:"), lines);
    }
    if (!left_folders.empty()) {
        QStringList lines;
        for (const std::string& folder : left_folders) {
            lines += QDir::toNativeSeparators(QString::fromStdString(folder));
        }
        add(tr("These folders with games were not added, because they are inside the folder of %1:")
                .arg(SourceName()),
            lines);
        html += tr("To play these games here, move them to another folder and add that one.")
                    .toHtmlEscaped();
    }
    text->setText(html);
}

void AzaharImportDialog::ShowPage(Page next) {
    page = next;
    setWindowTitle(asked ? tr("Bring over from Azahar") : tr("Welcome to Fusion3DS"));
    source_label->setText(tr("From:"));
    folder_button->setText(tr("Choose a Folder..."));
    again_button->setText(tr("Look Again"));
    never_button->setText(tr("No, Thanks"));

    const bool chooses = page == Page::Choosing;
    const bool busy = page == Page::Looking || page == Page::Copying;
    source_row->setVisible(page == Page::Looking || chooses);
    source_row->setEnabled(chooses);
    choices->setVisible(chooses);
    again_button->setVisible(chooses && !plan.source.missing.empty());
    bar->setVisible(busy);
    // Moves without an end while nobody knows how long it takes
    bar->setRange(0, page == Page::Looking ? 0 : BarSteps);
    bar->setValue(0);
    status->setVisible(page == Page::Copying);
    status->clear();
    text->setVisible(chooses || page == Page::Finished);
    never_button->setVisible(chooses && !asked);
    back_button->setVisible(page != Page::Finished);
    back_button->setEnabled(true);
    back_button->setText(page == Page::Copying ? tr("Cancel") : asked ? tr("Close") : tr("Later"));
    main_button->setVisible(!busy);
    main_button->setEnabled(true);
    main_button->setText(page == Page::Finished  ? tr("Close")
                         : page == Page::Nothing ? tr("Choose a Folder...")
                                                 : tr("Bring Over"));
    if (!chooses) {
        warning->hide();
    }

    switch (page) {
    case Page::Nothing:
        headline->setText(tr("There is no folder of Azahar, Citra or Lime3DS in the usual place. "
                             "If you have a portable copy, choose its folder.")
                              .toHtmlEscaped());
        break;
    case Page::Looking:
        headline->setText(tr("Looking at what is there...").toHtmlEscaped());
        break;
    case Page::Choosing: {
        Numbers all{};
        for (const Item& item : plan.items) {
            Add(all, item);
        }
        QStringList names = Names(all, true);
        if (plan.settings.parts != 0) {
            names += tr("settings");
        }
        const bool any = !names.isEmpty();
        headline->setText(
            Bold(any ? tr("Your %1 folder: %2").arg(SourceName(), names.join(QStringLiteral(", ")))
                     : tr("There is nothing in your %1 folder.").arg(SourceName())) +
            QStringLiteral("<br>") +
            tr("Choose what you want to use in Fusion3DS. It is copied, and %1 stays as it is.")
                .arg(SourceName())
                .toHtmlEscaped());

        text->setText(tr("You can also do this later: File, then \"Bring over from Azahar...\".")
                          .toHtmlEscaped());
        text->setVisible(!asked);
        UpdateRoom();
        break;
    }
    case Page::Copying:
        headline->setText(tr("Copying...").toHtmlEscaped());
        break;
    case Page::Finished:
        headline->clear();
        break;
    }
    headline->setVisible(!headline->text().isEmpty());
}
