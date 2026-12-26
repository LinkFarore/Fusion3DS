// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// The part of the home screen that lets the player arrange it: the own order, folders, and tiles
// that are moved with the mouse, a finger, keys or a controller.

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numeric>
#include <utility>
#include <QCollator>
#include <QCursor>
#include <QDir>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QToolTip>
#include "common/file_util.h"
#include "fusion/launcher/home_screen.h"
#include "fusion/launcher/popups.h"

namespace Fusion::Launcher {

namespace {

constexpr double SLIDE_SECONDS = 0.15;
// How long the pointer has to be over something
constexpr qint64 PLACE_MS = 130;        ///< Before the gap comes to this place
constexpr qint64 PLACE_BESIDE_MS = 180; ///< The same, beside the middle of a tile
constexpr qint64 JOIN_MS = 300;         ///< Before two games become a folder
constexpr qint64 EDGE_MS = 220;         ///< Before the grid scrolls
// The middle of a tile, as a part of its width to both sides
constexpr double MIDDLE_GAME = 0.25;
constexpr double MIDDLE_FOLDER = 0.33;
constexpr double MIDDLE_KEEP = 0.05; ///< More than that is needed to leave it again
constexpr double NEARER = 0.01;      ///< The least step on the way to it
constexpr double REST = 0.1;         ///< A pointer that moves less than that rests
constexpr double SMALL = 0.58;       ///< The size of a tile in the hand that is about to go in

const QCollator& Collator() {
    static const QCollator collator = [] {
        QCollator made;
        made.setNumericMode(true);
        made.setCaseSensitivity(Qt::CaseInsensitive);
        return made;
    }();
    return collator;
}

double Eased(double part) {
    const double rest = 1 - std::clamp(part, 0.0, 1.0);
    return 1 - rest * rest * rest;
}

/// In the text of an action, this sign marks the letter that is pressed for it.
QString MenuText(QString text) {
    return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

} // Anonymous namespace

// The order

bool HomeScreen::Filtering() const {
    return only_favorites || !search->text().isEmpty();
}

int HomeScreen::ShownFolder() const {
    return Filtering() ? 0 : open_folder;
}

void HomeScreen::UpdateArrangement() {
    std::vector<Arrangement::GameFile> files;
    files.reserve(games.size());
    for (const Game& game : games) {
        files.push_back(
            {.path = QDir::cleanPath(game.path).toStdString(), .program_id = game.program_id});
    }
    // New ones come by their names
    std::vector<int> order(games.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::stable_sort(order, [this](int a, int b) {
        return Collator().compare(GameAt(a).title, GameAt(b).title) < 0;
    });
    if (arrangement_unread) {
        ReadArrangement(1); // Whatever had it open may be done now
    }
    if (arrangement.Update(std::move(files), order, complete) && !arrangement_keep) {
        SaveArrangement();
    }
}

void HomeScreen::ReadArrangement(int tries) {
    ArrangementFile loaded = LoadArrangement(arrangement_file, tries);
    arrangement = std::move(loaded.arrangement);
    arrangement_unread = loaded.unread;
    arrangement_keep = loaded.keep;
    arrangement_saved = FileUtil::Exists(arrangement_file);
}

void HomeScreen::SaveArrangement() {
    if (!arrangement.WorthWriting() && !arrangement_saved) {
        return; // Nobody has arranged anything yet
    }
    arrangement_saved = true;
    arrangement_unread = false; // What is there now is the player's
    file_workers.start([this, path = arrangement_file, text = arrangement.Write()] {
        if (Launcher::SaveArrangement(path, text, arrangement_keep)) {
            arrangement_failed = arrangement_keep = false;
        } else {
            arrangement_failed = true;
            QMetaObject::invokeMethod(
                this,
                [this] {
                    ShowMessage(
                        tr("Your folders and your order could not be saved. Is the disk full?"));
                },
                Qt::QueuedConnection);
        }
    });
}

void HomeScreen::SortGames(std::vector<int>& list) const {
    if (options.sort == SortOrder::Own) {
        return; // It comes in this order
    }
    std::ranges::stable_sort(list, [this](int first, int second) {
        const Game& a = GameAt(first);
        const Game& b = GameAt(second);
        if (options.favorites_first && a.favorite != b.favorite) {
            return a.favorite;
        }
        if (options.sort == SortOrder::Folder) {
            return first < second;
        }
        if (options.sort == SortOrder::PlayTime && a.play_seconds != b.play_seconds) {
            return a.play_seconds > b.play_seconds;
        }
        if (options.sort == SortOrder::Size && a.size != b.size) {
            return a.size > b.size;
        }
        return Collator().compare(a.title, b.title) < 0;
    });
}

std::vector<HomeScreen::Entry> HomeScreen::SeenGrid() const {
    const std::vector<Entry> grid = arrangement.Grid();
    if (options.sort == SortOrder::Own) {
        return grid;
    }
    std::vector<Entry> seen;
    std::vector<int> outside;
    for (const Entry& entry : grid) {
        if (entry.folder != 0) {
            seen.push_back(entry);
        } else {
            outside.push_back(entry.game);
        }
    }
    std::ranges::stable_sort(seen, [this](const Entry& a, const Entry& b) {
        return Collator().compare(FolderTitle(a.folder), FolderTitle(b.folder)) < 0;
    });
    SortGames(outside);
    for (const int game : outside) {
        seen.push_back({.folder = 0, .game = game});
    }
    return seen;
}

bool HomeScreen::SeesOwnOrder() const {
    if (options.sort == SortOrder::Own) {
        return true;
    }
    return SeenGrid() == arrangement.Grid() &&
           std::ranges::all_of(arrangement.Folders(), [this](int folder) {
               const std::vector<int> own = arrangement.GamesIn(folder);
               std::vector<int> seen = own;
               SortGames(seen);
               return seen == own;
           });
}

void HomeScreen::TakeSeenOrder() {
    const std::vector<Entry> grid = SeenGrid();
    for (const int folder : arrangement.Folders()) {
        std::vector<int> inside = arrangement.GamesIn(folder);
        SortGames(inside);
        arrangement.SetOrder(folder, inside);
    }
    arrangement.SetOrder(grid);
}

void HomeScreen::PlaceInOrder(const Entry& what, int folder, int place) {
    if (options.sort != SortOrder::Own) {
        TakeSeenOrder();
        options.sort = SortOrder::Own;
        SetOptions();
        ShowMessage(tr("This is your own order now. The button to sort brings back the others."));
    } else if (!arrangement.Ordered()) {
        TakeSeenOrder(); // The file with the order got lost, and what is seen counts from now on
    }
    arrangement.Move(what, folder, place);
    SaveArrangement();
}

void HomeScreen::AskPlaceInOrder(const Name& name, int folder, int place) {
    const QPointer<HomeScreen> self(this);
    const bool replace =
        isVisible() && !running && !loading &&
        Popups::Ask(this, Popups::Kind::Question, tr("My Order"),
                    tr("You already have an order of your own. Replace it with the one that you "
                       "see now?"),
                    {tr("Replace"), tr("Cancel")}, 1, 1) == 0;
    if (!self) {
        return;
    }
    // The list of games may be another one by now
    const Entry what{.folder = name.folder, .game = name.folder != 0 ? -1 : IndexOf(name.path)};
    const bool there = arrangement.HasFolder(what.folder) || what.game >= 0;
    const int inside = arrangement.FolderOf(what.game);
    SlideTo([&] {
        if (there && replace && (folder == 0 || arrangement.HasFolder(folder))) {
            PlaceInOrder(what, folder, place);
        } else if (there && folder == 0 && inside != 0) {
            // The player has taken it out of its folder, and that needs no order
            PlaceBehind(what, inside);
            SaveArrangement();
        }
        return name;
    });
    ScrollTo(chosen);
}

// Tiles that slide to their places

QRectF HomeScreen::SeenArea(int place) const {
    const QRectF area = TileArea(place);
    if (slides.empty()) {
        return area;
    }
    const auto slide = slides.find(KeyOf(EntryAt(place)));
    if (slide == slides.end()) {
        return area;
    }
    const QPointF from = slide->second.from + QPointF(panel.left() + pad - scroll.at, grid_top);
    return area.translated((from - area.topLeft()) * (1 - Eased(slide->second.part)));
}

std::unordered_map<int, QPointF> HomeScreen::TilePlaces() const {
    const QPointF origin(panel.left() + pad - scroll.at, grid_top);
    std::unordered_map<int, QPointF> places;
    places.reserve(shown.size());
    for (int place = 0; place < static_cast<int>(shown.size()); ++place) {
        places.emplace(KeyOf(EntryAt(place)), SeenArea(place).topLeft() - origin);
    }
    return places;
}

void HomeScreen::StartSlides(const std::unordered_map<int, QPointF>& before,
                             const std::optional<QPointF>& origin) {
    slides.clear();
    if (!isVisible()) {
        return;
    }
    Arrange();
    // Only what is in sight before or after
    const double left = std::min(scroll.at, scroll.target) - 2 * (cell + gap);
    const double right = std::max(scroll.at, scroll.target) + width() + cell;
    const auto in_sight = [&](const QPointF& point) {
        return point.x() > left && point.x() < right;
    };
    const QPointF corner(panel.left() + pad - scroll.at, grid_top);
    for (int place = 0; place < static_cast<int>(shown.size()); ++place) {
        const int key = KeyOf(EntryAt(place));
        const auto at = before.find(key);
        if (at == before.end() && !origin) {
            continue; // It has come from somewhere else
        }
        const QPointF from = at == before.end() ? *origin : at->second;
        const QPointF to = TileArea(place).topLeft() - corner;
        if ((from - to).manhattanLength() > 0.5 && (in_sight(from) || in_sight(to))) {
            slides[key] = {.from = from, .part = 0, .place = place};
        }
    }
    Animate();
}

bool HomeScreen::StepSlides(double dt) {
    if (slides.empty()) {
        return false;
    }
    std::erase_if(slides, [dt](auto& slide) {
        slide.second.part += dt / SLIDE_SECONDS;
        return slide.second.part >= 1;
    });
    return true;
}

void HomeScreen::SlideTo(const std::function<Name()>& change,
                         const std::optional<QPointF>& origin) {
    Arrange();
    const auto before = TilePlaces();
    Reorder(change());
    Arrange();
    scroll.target = std::clamp(scroll.target, 0.0, MaxScroll());
    StartSlides(before, origin);
    hovered = NONE; // Another tile lies there now
    Changed();
    Animate();
}

// Folders

QString HomeScreen::FolderTitle(int folder) const {
    const std::string& name = arrangement.Name(folder);
    return name.empty() ? tr("Folder") : QString::fromStdString(name);
}

QString HomeScreen::FreeFolderName() const {
    const std::vector<int> folders = arrangement.Folders();
    QString name = tr("New Folder");
    for (int i = 2;
         std::ranges::any_of(folders, [&](int folder) { return FolderTitle(folder) == name; });
         ++i) {
        name = tr("New Folder %1").arg(i);
    }
    return name;
}

int HomeScreen::IndexOf(const QString& path) const {
    const auto it = std::ranges::find(games, path, &Game::path);
    return it == games.end() ? -1 : static_cast<int>(it - games.begin());
}

void HomeScreen::OpenFolder(int folder) {
    if (held) {
        PutBack(false); // CarryInto() is what takes it along
    }
    if (!arrangement.HasFolder(folder) || folder == open_folder) {
        return;
    }
    PlaySound(Effect::Open);
    SwitchGrid(folder);
}

void HomeScreen::CloseFolder() {
    if (held) {
        PutBack(false);
    }
    if (open_folder == 0) {
        return;
    }
    PlaySound(Effect::Back);
    SwitchGrid(0);
}

void HomeScreen::SwitchGrid(int folder, int held_place) {
    if (folder == open_folder) {
        return;
    }
    Arrange();
    hold_timer.stop();
    pressed = NONE;
    hovered = NONE;
    focused = NONE;
    dragging = false;
    hover_levels.clear();
    aim_levels.clear();
    page_age.restart();
    if (const int place = PlaceOf(Name{.folder = folder, .path = {}}); place >= 0) {
        folder_tile = SeenArea(place);
    }
    grid_before = isVisible() && page == Page::Games ? GridPicture() : QPixmap{};
    panel_before = header.isEmpty() ? panel : panel.united(header);
    if (held) {
        held->place = held_place;
    }
    if (open_folder == 0) {
        const double most = MaxScroll();
        outer_scroll = std::round(scroll.target / (cell + gap));
        outer_pan = most > 0 ? std::clamp(scroll.at / most, 0.0, 1.0) : 0.0;
    }
    const int left = std::exchange(open_folder, folder);
    slides.clear();
    scroll.at = scroll.target = 0;
    chosen = 0;
    picked = true;
    Reorder(folder == 0 ? Name{.folder = left, .path = {}} : Name{});
    Arrange();
    if (folder == 0) {
        // The tiles may have another size now
        scroll.target = outer_scroll * (cell + gap);
    }
    scroll.at = scroll.target = std::clamp(scroll.target, 0.0, MaxScroll());
    if (const int place = PlaceOf(Name{.folder = left, .path = {}}); folder == 0 && place >= 0) {
        ScrollTo(place); // The number of rows may be another one now
        scroll.at = scroll.target;
        folder_tile = TileArea(place);
    }
    to_grid.at = grid_before.isNull() ? 1 : 0;
    QToolTip::hideText();
    Changed();
    Animate();
}

void HomeScreen::AskFolderName(int folder, const QString& title) {
    const QPointer<HomeScreen> self(this);
    const std::optional<QString> name =
        Popups::AskText(this, title, tr("Name of the folder"), FolderTitle(folder));
    if (!self || !arrangement.HasFolder(folder)) {
        return;
    }
    if (name && !name->simplified().isEmpty()) {
        arrangement.Rename(folder, name->simplified().toStdString());
        SaveArrangement();
    }
    // In the other orders it goes to its place among the folders
    SlideTo([folder] { return Name{.folder = folder, .path = {}}; });
    if (ShownFolder() == 0) {
        ScrollTo(chosen);
    }
}

void HomeScreen::RenameFolder(int folder) {
    if (arrangement.HasFolder(folder)) {
        AskFolderName(folder, tr("Rename Folder"));
    }
}

void HomeScreen::NewFolder(const QString& path, int place) {
    const QPointer<HomeScreen> self(this);
    const std::optional<QString> name =
        Popups::AskText(this, tr("New Folder"), tr("Name of the folder"), FreeFolderName());
    if (!self || !name) {
        return;
    }
    const int game = IndexOf(path);
    if (!path.isEmpty() && game < 0) {
        return;
    }
    if (path.isEmpty() && Filtering()) {
        // The new folder has to be seen
        only_favorites = false;
        search->clear();
        Reorder({});
        SwitchGrid(0);
    }
    if (game >= 0 && arrangement.FolderOf(game) == Arrangement::GRID) {
        const std::vector<Entry> grid = arrangement.Grid();
        place = static_cast<int>(std::ranges::find(grid, Entry{.folder = 0, .game = game}) -
                                 grid.begin());
    }
    const QString title = name->simplified();
    const int folder =
        arrangement.MakeFolder((title.isEmpty() ? FreeFolderName() : title).toStdString(), place);
    PlaySound(Effect::Open);
    if (game >= 0) {
        MoveToFolder(path, folder);
        return;
    }
    SaveArrangement();
    SlideTo([folder] { return Name{.folder = folder, .path = {}}; });
    picked = true;
    ScrollTo(chosen);
}

void HomeScreen::DeleteFolder(int folder) {
    if (!arrangement.HasFolder(folder)) {
        return;
    }
    if (!arrangement.GamesIn(folder).empty() || arrangement.MissingIn(folder) > 0) {
        const QPointer<HomeScreen> self(this);
        const QString text =
            (complete && arrangement.GamesIn(folder).empty()
                 ? tr("Delete the folder “%1”? Its games are not there right now. If they come "
                      "back, they go to the grid.")
                 : tr("Delete the folder “%1”? The games in it go back to the grid, and their "
                      "files stay where they are."))
                .arg(InMessage(FolderTitle(folder)));
        const int answer = Popups::Ask(this, Popups::Kind::Question, tr("Delete Folder"), text,
                                       {tr("Delete Folder"), tr("Cancel")}, 0, 1);
        if (!self || answer != 0 || !arrangement.HasFolder(folder)) {
            return;
        }
    }
    PlaySound(Effect::Back);
    if (held) {
        PutBack(false);
    }
    if (open_folder == folder) {
        SwitchGrid(0);
    }
    Arrange();
    const int place = PlaceOf(Name{.folder = folder, .path = {}});
    std::optional<QPointF> origin;
    if (place >= 0) {
        origin = TileArea(place).topLeft() - QPointF(panel.left() + pad - scroll.at, grid_top);
    }
    SlideTo(
        [&] {
            const std::vector<int> inside = contents[folder];
            arrangement.RemoveFolder(folder);
            return inside.empty() ? Name{} : NameOf({.folder = 0, .game = inside.front()});
        },
        origin);
    ScrollTo(chosen);
    SaveArrangement();
}

void HomeScreen::MoveToFolder(const QString& path, int folder) {
    const int game = IndexOf(path);
    if (game < 0 || !arrangement.HasFolder(folder) || arrangement.FolderOf(game) == folder) {
        return;
    }
    Arrange();
    const int place = PlaceOf(path);
    const Entry what{.folder = 0, .game = game};
    const QPointF from = SeenArea(place).center();
    const bool seen = place >= 0 && page == Page::Games && isVisible();
    SlideTo([&] {
        arrangement.Move(what, folder, static_cast<int>(arrangement.GamesIn(folder).size()));
        return ShownFolder() == 0 && !Filtering() ? Name{.folder = folder, .path = {}}
                                                  : NameOf(what);
    });
    SaveArrangement();
    if (seen && !Filtering()) {
        Land({.what = what, .from = from, .into = folder});
        ScrollTo(chosen);
    }
    if (!seen || PlaceOf(Name{.folder = folder, .path = {}}) < 0) {
        ShowMessage(
            tr("“%1” is in the folder “%2” now.").arg(GameAt(game).title, FolderTitle(folder)));
    }
}

void HomeScreen::MoveOut(const QString& path) {
    const int game = IndexOf(path);
    const int folder = arrangement.FolderOf(game);
    if (folder == Arrangement::GRID) {
        return;
    }
    Arrange();
    const int place = PlaceOf(path);
    const Entry what{.folder = 0, .game = game};
    const QPointF from = SeenArea(place).center();
    const bool seen = place >= 0 && page == Page::Games && isVisible() && !Filtering();
    SlideTo([&] {
        PlaceBehind(what, folder);
        return NameOf(what);
    });
    SaveArrangement();
    if (seen) {
        Land({.what = what, .from = from});
    }
    ShowMessage(tr("“%1” is out of the folder “%2”.").arg(GameAt(game).title, FolderTitle(folder)));
}

void HomeScreen::PlaceBehind(const Entry& what, int folder) {
    const std::vector<Entry> grid = arrangement.Grid();
    const auto at = std::ranges::find(grid, folder, &Entry::folder);
    arrangement.Move(what, Arrangement::GRID,
                     static_cast<int>(at - grid.begin()) + (at == grid.end() ? 0 : 1));
}

// Menus. What they do waits until they are closed, because it may ask something itself, and because
// the list of games may be updated in between.

void HomeScreen::AddArrangeActions(QMenu& menu, const QString& path) {
    const int game = IndexOf(path);
    if (game < 0) {
        return;
    }
    const auto add = [this](QMenu& to, const QString& text, const std::function<void()>& work) {
        connect(to.addAction(text), &QAction::triggered, this,
                [this, work] { QTimer::singleShot(0, this, work); });
    };
    if (page == Page::Games) {
        add(menu, tr("Move"), [this, path] {
            if (CanMove()) {
                PickUp(PlaceOf(path), PointerForMove());
            }
        });
    }
    QMenu* const targets = menu.addMenu(tr("Move to Folder"));
    const int inside = arrangement.FolderOf(game);
    std::vector<int> folders = arrangement.Folders();
    std::erase(folders, inside);
    std::ranges::stable_sort(folders, [this](int a, int b) {
        return Collator().compare(FolderTitle(a), FolderTitle(b)) < 0;
    });
    for (const int folder : folders) {
        add(*targets, MenuText(FolderTitle(folder)), [this, path, folder] {
            PlaySound(Effect::Open);
            MoveToFolder(path, folder);
        });
    }
    if (!folders.empty()) {
        targets->addSeparator();
    }
    add(*targets, tr("New Folder..."), [this, path] { NewFolder(path, 0); });
    if (inside != Arrangement::GRID) {
        add(menu, tr("Out of the Folder"), [this, path] {
            PlaySound(Effect::Back);
            MoveOut(path);
        });
    }
}

void HomeScreen::ShowTileMenu(int place, const QPoint& position) {
    const Entry entry = EntryAt(place);
    Choose(place, false);
    if (entry.folder != 0) {
        ShowFolderMenu(entry.folder, position);
    } else if (entry.game >= 0) {
        emit GameMenuRequested(GameAt(entry.game).path, position);
    }
}

void HomeScreen::ShowFolderMenu(int folder, const QPoint& position) {
    if (!arrangement.HasFolder(folder)) {
        return;
    }
    QMenu menu(this);
    const auto add = [&](const QString& text, const std::function<void()>& work) {
        connect(menu.addAction(text), &QAction::triggered, this,
                [this, work] { QTimer::singleShot(0, this, work); });
    };
    if (folder != ShownFolder()) {
        add(tr("Open"), [this, folder] { OpenFolder(folder); });
    }
    add(tr("Rename..."), [this, folder] { RenameFolder(folder); });
    if (folder != ShownFolder()) {
        add(tr("Move"), [this, folder] {
            if (CanMove()) {
                PickUp(PlaceOf(Name{.folder = folder, .path = {}}), PointerForMove());
            }
        });
    }
    menu.addSeparator();
    add(tr("Delete Folder"), [this, folder] { DeleteFolder(folder); });
    Popups::ShowMenu(this, menu, position);
}

void HomeScreen::ShowGridMenu(const QPoint& position) {
    QMenu menu(this);
    if (ShownFolder() == 0) {
        connect(menu.addAction(tr("New Folder...")), &QAction::triggered, this, [this] {
            QTimer::singleShot(0, this, [this] { NewFolder({}, static_cast<int>(shown.size())); });
        });
        menu.addSeparator();
    }
    AddSortActions(menu);
    Popups::ShowMenu(this, menu, position);
}

// A tile in the player's hand

bool HomeScreen::CanMove() {
    if (page != Page::Games || KeysAreForGame() || running) {
        return false;
    }
    if (Filtering()) {
        ShowMessage(search->text().isEmpty()
                        ? tr("Show all games to move the tiles. These are only your favorites.")
                        : tr("Clear the search to move the tiles. These are only some of them."));
        return false;
    }
    return true;
}

void HomeScreen::HoldReached() {
    hold_timer.stop();
    if (page != Page::Games || pressed < FIRST_TILE || dragging || held) {
        return;
    }
    pressed = NONE; // It does not open any more when the button is let go
    if (const int place = PlaceOf(pressed_thing); place >= 0 && CanMove()) {
        PickUp(place, hold_position);
        held->button = true;
        press_taken = false; // Without a tile it does nothing more, until the next one
    }
    Changed();
}

std::optional<QPointF> HomeScreen::PointerForMove() const {
    // The last thing that chose a tile or opened a menu says what the player holds. A menu may
    // reach out of the window, and then the tile waits for the mouse.
    const QPoint position = mapFromGlobal(QCursor::pos());
    return by_keys || !rect().contains(position) ? std::nullopt : std::optional<QPointF>(position);
}

void HomeScreen::PickUp(int place, const std::optional<QPointF>& pointer) {
    EndLanding();
    Arrange();
    const Entry what = EntryAt(place);
    if (what == Entry{}) {
        return;
    }
    const QPointF center = SeenArea(place).center();
    slides.erase(KeyOf(what));
    held = Held{};
    held->what = what;
    held->home = open_folder;
    held->home_place = held->place = place;
    held->by_pointer = pointer.has_value();
    held->pointer = pointer.value_or(center);
    held->offset = center - held->pointer;
    held->target = {.aim = Aim::Place, .place = place};
    held->target_age.start();
    held->rest = held->pointer;
    pressed = hovered = focused = NONE;
    hover_levels.clear();
    aim_levels.clear();
    chosen = place;
    picked = true;
    by_keys = !held->by_pointer;
    PlaySound(Effect::Cursor);
    if (held->by_pointer) {
        setCursor(Qt::ClosedHandCursor);
    } else {
        ScrollTo(place);
    }
    QToolTip::hideText();
    Changed();
    Animate();
}

QPointF HomeScreen::HeldCenter() const {
    return held->by_pointer ? held->pointer + held->offset : SeenArea(held->place).center();
}

double HomeScreen::HeldScale() const {
    return (1 + 0.08 * held->lift.Eased()) * (1 + (held->small - 1) * held->shrink.Eased());
}

QRect HomeScreen::HeldRect(const QPointF& center, double scale) const {
    const double side = cell * (scale * 0.65 + 0.07) + 2; // With its shadow
    return QRectF(center.x() - side, center.y() - side, 2 * side, 2 * side).toAlignedRect();
}

void HomeScreen::MoveGap(int place) {
    place = std::clamp(place, 0, static_cast<int>(shown.size()) - 1);
    if (place == held->place) {
        return;
    }
    const auto before = TilePlaces();
    shown.erase(shown.begin() + held->place);
    shown.insert(shown.begin() + place, held->what);
    held->place = chosen = place;
    StartSlides(before);
    if (held->by_pointer) {
        slides.erase(KeyOf(held->what));
    }
    Changed();
    Animate();
}

void HomeScreen::HoldInGap() {
    if (!held->by_pointer) {
        return;
    }
    Arrange();
    const QPointF corner = HeldCenter() - QPointF(cell / 2, cell / 2) -
                           QPointF(panel.left() + pad - scroll.at, grid_top);
    slides[KeyOf(held->what)] = {.from = corner, .part = 0, .place = held->place};
    held->by_pointer = false;
    held->shrink.target = 0;
    LeaveEdge();
    setCursor(Qt::ArrowCursor);
    Changed();
    Animate();
}

void HomeScreen::MoveHeld(int dx, int dy) {
    if (held->button) {
        return; // It is in the hand that holds the mouse
    }
    HoldInGap();
    by_keys = true;
    const int count = static_cast<int>(shown.size());
    const int row = held->place % options.rows, column = held->place / options.rows;
    const int last = (count - 1) / options.rows;
    int place = held->place;
    if (dy != 0 && row + dy >= 0 && row + dy < options.rows) {
        place = std::min(count - 1, place + dy);
    } else if (dx != 0) {
        place = std::min(count - 1, std::clamp(column + dx, 0, last) * options.rows + row);
    }
    if (place != held->place) {
        MoveGap(place);
        ScrollTo(place);
        if (cursor_sound_age.elapsed() > 45) {
            cursor_sound_age.restart();
            PlaySound(Effect::Cursor);
        }
    }
    Changed();
    Animate();
}

void HomeScreen::PointHeld(const QPointF& position) {
    if (!held->by_pointer) {
        held->offset = HeldCenter() - position;
        held->by_pointer = true;
        by_keys = false;
        slides.erase(KeyOf(held->what));
        setCursor(Qt::ClosedHandCursor);
        Changed();
    }
    held->pointer = position;
    UpdateTarget();
    Animate();
}

double HomeScreen::OffMiddle(int place, const QPointF& at) const {
    const QPointF way = at - TileArea(place).center();
    return std::max(std::abs(way.x()), std::abs(way.y())) / cell;
}

HomeScreen::Target HomeScreen::TargetAt(const QPointF& position) const {
    const Target stay{.aim = Aim::Place, .place = held->place};
    if (!header.isEmpty() && position.y() < panel.top() &&
        header.adjusted(-30 * unit, -20 * unit, 60 * unit, 0).contains(position)) {
        return {.aim = Aim::Out, .place = 0};
    }
    const double around = 24 * unit;
    if (position.y() < panel.top() - around || position.y() > panel.bottom() + around) {
        return stay;
    }
    const double step = cell + gap;
    // Beside the window, it is the outermost column that counts
    const double left = panel.left() + pad;
    const double x =
        (std::clamp(position.x(), left, std::max(left, width() - 1.0)) - left + scroll.at) / step;
    const double y = (position.y() - grid_top) / step;
    const int column = std::max(0, static_cast<int>(std::floor(x)));
    const int row = std::clamp(static_cast<int>(std::floor(y)), 0, options.rows - 1);
    const int last = static_cast<int>(shown.size()) - 1;
    const int place = column * options.rows + row;
    if (place > last) {
        return {.aim = Aim::Place, .place = last};
    }
    if (place == held->place || !FitsIn()) {
        return {.aim = Aim::Place, .place = place};
    }
    // Its middle takes the game in, the rest moves aside
    const bool folder = EntryAt(place).folder != 0;
    const bool before = held->target.aim != Aim::Place && held->target.place == place;
    const double middle = (folder ? MIDDLE_FOLDER : MIDDLE_GAME) + (before ? MIDDLE_KEEP : 0);
    return {.aim = OffMiddle(place, position) > middle ? Aim::Place
                   : folder                            ? Aim::Folder
                                                       : Aim::Join,
            .place = place};
}

bool HomeScreen::FitsIn() const {
    return held->what.folder == 0 && open_folder == 0;
}

void HomeScreen::UpdateTarget() {
    Arrange();
    const QPointF& at = held->pointer;
    const Target target = TargetAt(at);
    bool on_its_way = target != held->target;
    if (on_its_way) {
        held->target = target;
        held->nearest = 1;
        Changed();
    }
    if (target.aim == Aim::Place && FitsIn()) {
        // While the pointer comes closer to the middle of a tile, the player may want to go there,
        // and the tile must not run away
        const double off = OffMiddle(target.place, at);
        if (off < held->nearest - NEARER) {
            held->nearest = off;
            on_its_way = true;
        }
    } else if (target.aim == Aim::Folder || (target.aim == Aim::Join && !Joins())) {
        // It only passes over the others
        on_its_way |= (at - held->rest).manhattanLength() > std::max(REST * cell, 8 * unit);
    }
    if (on_its_way) {
        held->rest = at;
        held->target_age.restart();
    }
}

bool HomeScreen::Joins() const {
    return held && held->target.aim == Aim::Join && held->target_age.elapsed() >= JOIN_MS;
}

void HomeScreen::LeaveEdge() {
    if (!held->edge_age.isValid()) {
        return;
    }
    // Comes to rest on a whole column
    held->edge_age.invalidate();
    hovered = NONE;
    const double step = cell + gap;
    SetScrollTarget(std::round(scroll.at / step) * step, false);
}

void HomeScreen::ScrollAtEdge(double dt) {
    const double zone = 70 * unit;
    const QPointF& at = held->pointer;
    const double most = MaxScroll();
    const double right = at.x() - (width() - zone), left = panel.left() + zone - at.x();
    const bool beside = at.y() > panel.top() - zone && at.y() < panel.bottom() + zone;
    const int id = !beside                         ? NONE
                   : right > 0 && scroll.at < most ? PAGE_RIGHT
                   : left > 0 && scroll.at > 0     ? PAGE_LEFT
                                                   : NONE;
    if (id == NONE) {
        LeaveEdge();
        return;
    }
    if (hovered != id) {
        hovered = id; // Lights up the arrow there
        held->edge_age.start();
    }
    const qint64 age = held->edge_age.elapsed() - EDGE_MS;
    if (age <= 0) {
        return;
    }
    const double part = std::clamp((id == PAGE_RIGHT ? right : left) / zone, 0.0, 1.0);
    const double speed =
        (160 + 2500 * part * part) * unit * std::min(1.0, 0.3 + static_cast<double>(age) / 700.0);
    scroll.at = scroll.target =
        std::clamp(scroll.at + (id == PAGE_RIGHT ? speed : -speed) * dt, 0.0, most);
    held->target_age.restart(); // The tiles only run by under the pointer
    Changed();
}

bool HomeScreen::StepHeld(double dt) {
    // Folders open and close under it
    bool moving = false;
    std::optional<int> aimed;
    if (held && held->by_pointer && (held->target.aim == Aim::Folder || Joins())) {
        aimed = KeyOf(EntryAt(held->target.place));
        aim_levels.try_emplace(*aimed, 0.0);
    }
    for (auto it = aim_levels.begin(); it != aim_levels.end();) {
        const bool on = aimed == it->first;
        Fade fade{.at = it->second, .target = on ? 1.0 : 0.0, .seconds = 0.14};
        if (fade.Step(dt)) {
            moving = true;
            update(); // A few times only
        }
        it->second = fade.at;
        it = fade.at == 0 && !on ? aim_levels.erase(it) : std::next(it);
    }

    if (landing) {
        landing->part.Step(dt);
        const QPointF center = LandingCenter();
        const QRect now = HeldRect(center, 1.1);
        update(landing->painted.united(now));
        landing->painted = now;
        if (landing->part.at >= 1) {
            EndLanding();
        }
        moving = true;
    }
    if (!held) {
        return moving;
    }

    const bool lifting = held->lift.Step(dt);
    const bool out = held->by_pointer && held->target.aim == Aim::Out;
    held->shrink.target = aimed || out ? 1 : 0;
    if (held->shrink.target > 0) {
        // The header is not hidden by a large one
        const double small = out ? std::min(SMALL, 84 * unit / cell) : SMALL;
        const double part = held->shrink.at > 0 ? 1 - std::exp(-dt * 20) : 1;
        held->small += (small - held->small) * part;
    }
    const bool shrinking = held->shrink.Step(dt);
    if (held->by_pointer) {
        held->offset *= std::exp(-dt * 16);
        if (held->offset.manhattanLength() < 0.3) {
            held->offset = {};
        }
        ScrollAtEdge(dt);
        UpdateTarget();
        const qint64 age = held->target_age.elapsed();
        switch (held->target.aim) {
        case Aim::Place: {
            if (held->target.place != held->place &&
                age >= (FitsIn() ? PLACE_BESIDE_MS : PLACE_MS)) {
                MoveGap(held->target.place);
            }
            break;
        }
        case Aim::Folder:
            if (age >= CARRY_MS) {
                CarryInto(EntryAt(held->target.place).folder);
            }
            break;
        case Aim::Out:
            if (age >= CARRY_MS) {
                CarryInto(0);
            } else {
                update(header.adjusted(-8, -8, 8, 8).toAlignedRect()); // It fills up
            }
            break;
        case Aim::Join:
            break;
        }
    }
    const QRect now = HeldRect(HeldCenter(), HeldScale());
    if (now != held->painted || lifting || shrinking) {
        update(held->painted.united(now));
        held->painted = now;
    }
    return moving || lifting || shrinking || held->by_pointer;
}

void HomeScreen::CarryInto(int folder) {
    int place = held->home_place;
    if (folder == held->home) {
        // Back to where it was
    } else if (folder != 0) {
        place = static_cast<int>(contents[folder].size());
    } else {
        // Behind the folder that it leaves
        std::vector<Entry> grid = SeenGrid();
        std::erase(grid, held->what);
        const auto at = std::ranges::find(grid, open_folder, &Entry::folder);
        place = static_cast<int>(at - grid.begin()) + (at == grid.end() ? 0 : 1);
    }
    PlaySound(folder != 0 ? Effect::Open : Effect::Back);
    held->edge_age.invalidate();
    SwitchGrid(folder, place);
    held->target = {.aim = Aim::Place, .place = held->place};
    held->target_age.restart();
}

void HomeScreen::PutDown() {
    Arrange();
    const Held hand = *held;
    const Entry what = hand.what;
    const QPointF from = HeldCenter();
    const double scale = HeldScale();
    Target target = hand.target;
    if (!hand.by_pointer || (target.aim == Aim::Join && !Joins())) {
        target.aim = Aim::Place;
    }
    if (!hand.by_pointer) {
        target.place = hand.place;
    }
    if (target.aim == Aim::Out && hand.home == 0) {
        PutBack(); // It was never in the folder
        return;
    }
    held_age.restart();
    setCursor(Qt::ArrowCursor);
    hovered = NONE;

    const int into = target.aim == Aim::Folder ? EntryAt(target.place).folder : 0;
    if (target.aim == Aim::Place) {
        MoveGap(target.place); // The button may be let go before the others have moved
        const auto before = TilePlaces();
        const int place = held->place;
        held.reset();
        const bool carried = hand.home != open_folder;
        bool asks = false;
        if (carried && open_folder != 0 && options.sort != SortOrder::Own) {
            // A game that comes into a folder does not change the order that is set
            arrangement.Move(what, open_folder, place);
            SaveArrangement();
        } else if (carried || place != hand.home_place) {
            asks = arrangement.Ordered() && !SeesOwnOrder();
            if (asks) {
                when_landed = [this, name = NameOf(what), folder = open_folder, place] {
                    AskPlaceInOrder(name, folder, place);
                };
            } else {
                PlaceInOrder(what, open_folder, place);
            }
        }
        PlaySound(Effect::Cursor);
        if (!asks) { // Until then it lies where the player has put it
            Reorder(NameOf(what));
        }
        StartSlides(before);
        slides.erase(KeyOf(what));
        Land({.what = what, .from = from, .scale = scale, .lift = 1});
    } else {
        auto before = TilePlaces();
        before.erase(KeyOf(what));
        int folder = into;
        if (target.aim == Aim::Folder) {
            held.reset();
            arrangement.Move(what, folder, static_cast<int>(contents[folder].size()));
            Reorder(Name{.folder = folder, .path = {}});
        } else if (target.aim == Aim::Join) {
            // The folder takes the place of the other game. In an order where folders come first,
            // it goes there when it has its name.
            const Entry other = EntryAt(target.place);
            held.reset();
            const std::vector<Entry> grid = arrangement.Grid();
            folder = arrangement.MakeFolder(
                FreeFolderName().toStdString(),
                static_cast<int>(std::ranges::find(grid, other) - grid.begin()));
            arrangement.Move(other, folder, 0);
            arrangement.Move(what, folder, 1);
            contents[folder] = {other.game, what.game};
            const Entry made{.folder = folder, .game = -1};
            before.emplace(KeyOf(made), before.at(KeyOf(other)));
            aim_levels.clear();
            aim_levels.emplace(KeyOf(made), 1.0);
            std::erase(shown, what);
            std::ranges::replace(shown, other, made);
            chosen = PlaceOf(Name{.folder = folder, .path = {}});
            when_landed = [this, folder] {
                if (isVisible() && !running && !loading && arrangement.HasFolder(folder)) {
                    AskFolderName(folder, tr("New Folder"));
                }
            };
        } else {
            const int left = open_folder;
            held.reset();
            PlaceBehind(what, left);
            Reorder({});
            ShowMessage(tr("“%1” is out of the folder “%2”.")
                            .arg(GameAt(what.game).title, FolderTitle(left)));
        }
        SaveArrangement();
        PlaySound(target.aim == Aim::Out ? Effect::Back : Effect::Open);
        arranged = false;
        StartSlides(before);
        Land({.what = what, .from = from, .scale = scale, .lift = 1, .into = folder});
    }
    Arrange();
    const double step = cell + gap;
    scroll.target = std::clamp(std::round(scroll.target / step) * step, 0.0, MaxScroll());
    if (!hand.by_pointer || target.aim == Aim::Place) {
        ScrollTo(chosen); // It may have come to lie in a column that is only half in sight
    }
    Changed();
}

void HomeScreen::PutBack(bool animate) {
    if (!animate) {
        EndLanding();
    }
    if (!held) {
        return;
    }
    Arrange();
    const Held hand = *held;
    const QPointF from = HeldCenter();
    const double scale = HeldScale();
    const auto before = TilePlaces();
    held_age.restart();
    hovered = NONE;
    setCursor(Qt::ArrowCursor);
    const Name name = NameOf(hand.what);
    if (hand.home != open_folder) {
        SwitchGrid(hand.home, hand.home_place);
        if (!animate) {
            to_grid.at = 1;
        }
        held.reset();
        Reorder(name);
    } else {
        held.reset();
        Reorder(name);
        if (animate) {
            StartSlides(before);
            slides.erase(KeyOf(hand.what));
        } else {
            slides.clear();
        }
    }
    Arrange();
    const double step = cell + gap;
    scroll.target = std::clamp(std::round(scroll.target / step) * step, 0.0, MaxScroll());
    if (animate) {
        PlaySound(Effect::Back);
        Land({.what = hand.what, .from = from, .scale = scale, .lift = 1});
    }
    Changed();
    Animate();
}

void HomeScreen::Land(const Landing& next) {
    landing = next;
    if (!isVisible()) {
        EndLanding();
        return;
    }
    Animate();
}

void HomeScreen::EndLanding() {
    if (!landing) {
        return;
    }
    landing.reset();
    if (when_landed) {
        // Later, because it asks something, and the time stands still in what calls this
        QTimer::singleShot(0, this, [this, work = std::exchange(when_landed, nullptr)] {
            PutBack(); // The player may have the next one in the hand already
            work();
        });
    }
    Changed();
}

QPointF HomeScreen::LandingCenter() const {
    const double part = Eased(landing->part.at);
    QPointF to = landing->from;
    if (landing->into != 0) {
        if (const int place = PlaceOf(Name{.folder = landing->into, .path = {}}); place >= 0) {
            to = SeenArea(place).center();
        }
    } else if (const int place = PlaceOf(NameOf(landing->what)); place >= 0) {
        to = SeenArea(place).center();
    } else if (!header.isEmpty()) {
        to = header.center(); // Out of this folder
    }
    return landing->from + (to - landing->from) * part;
}

} // namespace Fusion::Launcher
