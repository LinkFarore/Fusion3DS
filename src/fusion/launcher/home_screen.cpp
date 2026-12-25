// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// What the home screen does. How it looks is in home_paint.cpp.

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCollator>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QScreen>
#include <QToolTip>
#include <QUrl>
#include <QtConcurrentRun>
#include "common/logging/log.h"
#include "common/settings.h"
#include "fusion/launcher/home_screen.h"

// Needed for resources in a static library, and only allowed outside of namespaces
static void InitResources() {
    Q_INIT_RESOURCE(launcher_fonts);
    Q_INIT_RESOURCE(launcher_colours);
    Q_INIT_RESOURCE(launcher_aero);
    Q_INIT_RESOURCE(launcher_vaporwave);
    Q_INIT_RESOURCE(launcher_wood);
    Q_INIT_RESOURCE(launcher_stone);
    Q_INIT_RESOURCE(launcher_cybercore);
    Q_INIT_RESOURCE(launcher_metalheart);
}

namespace Fusion::Launcher {

namespace {

constexpr int PULSE_MS = 40;
constexpr int REST_MS = 140;
constexpr int SOUND_MS = 120; ///< So that a window that shows up only for a moment stays quiet
constexpr qint64 IGNORE_CLICKS_MS = 260; ///< After another page has come up
const QString DEFAULT_THEME = QStringLiteral("white");

/// The plural of an English text, which Qt leaves as "game(s)". Translations have their own.
QString Plural(QString text, int count) {
    return text.replace(QStringLiteral("(s)"), count == 1 ? QString{} : QStringLiteral("s"));
}

float Loudness(int percent) {
    // Ears hear steps like these as even
    const float part = static_cast<float>(std::clamp(percent, 0, 100)) / 100.0f;
    return part * part;
}

/// Runs work on another thread, and done with its result back on this one, unless the owner is
/// gone.
template <typename Work, typename Done>
void InBackground(QObject* owner, QThreadPool& pool, Work&& work, Done&& done) {
    using Result = std::invoke_result_t<Work>;
    auto* const watcher = new QFutureWatcher<Result>(owner);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, owner,
                     [watcher, done = std::forward<Done>(done)]() mutable {
                         done(watcher->result());
                         watcher->deleteLater();
                     });
    watcher->setFuture(QtConcurrent::run(&pool, std::forward<Work>(work)));
}

/// For the search: "pokemon" finds "Pokémon", and "luigis" finds "Luigi's".
QString Plain(const QString& text) {
    QString plain;
    for (const QChar character : text.normalized(QString::NormalizationForm_KD)) {
        if (character.isSpace()) {
            plain += QLatin1Char(' ');
        } else if (character.isLetterOrNumber() || character.isSurrogate()) {
            plain += character.toLower();
        }
    }
    return plain;
}

} // Anonymous namespace

bool HomeScreen::Fade::Step(double dt) {
    if (at == target) {
        return false;
    }
    const double step = dt / seconds;
    at = at < target ? std::min(target, at + step) : std::max(target, at - step);
    return true;
}

bool HomeScreen::Glide::Step(double dt) {
    if (at == target) {
        return false;
    }
    at += (target - at) * (1 - std::exp(-dt * rate));
    if (std::abs(target - at) < 0.4) {
        at = target;
    }
    return true;
}

HomeScreen::HomeScreen(HomeOptions options_, LookUp look_up_, QWidget* parent)
    : QWidget{parent}, options{std::move(options_)}, look_up{std::move(look_up_)} {
    InitResources();
    setMouseTracking(true);
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(480, 320);
    options.rows = std::clamp(options.rows, MIN_ROWS, MAX_ROWS);
    icon_cache.setMaxCost(96 * 1024); // Of 256 pixels, 1 KB each
    workers.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 2, 4));
    import_workers.setMaxThreadCount(1); // One after the other, or two could add the same theme
    sound_workers.setMaxThreadCount(1);
    preview_workers.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 3, 1, 3));
    preview_workers.setThreadPriority(QThread::LowPriority);

    search = new QLineEdit(this);
    search->setFrame(false);
    search->setPlaceholderText(tr("Search your games"));
    search->setAttribute(Qt::WA_MacShowFocusRect, false);
    search->installEventFilter(this);
    connect(search, &QLineEdit::textChanged, this, [this] {
        // The game that was found stays chosen when all of them are back
        const Game* const game = search->text().isEmpty() ? ChosenGame() : nullptr;
        const QString keep = game ? game->path : QString{};
        Reorder(keep);
        scroll.at = scroll.target = 0;
        picked = !keep.isEmpty();
        if (picked) {
            Arrange();
            ScrollTo(chosen);
            scroll.at = scroll.target;
        } else {
            chosen = 0;
        }
        hovered = NONE; // Another game lies there now
        Animate();
        Changed();
    });

    frame_clock.start();
    pulse_clock.start();
    page_age.start();
    frame_age.start();
    cursor_sound_age.start();
    frame_timer.setTimerType(Qt::PreciseTimer);
    connect(&frame_timer, &QTimer::timeout, this, &HomeScreen::Tick);
    pulse_timer.setInterval(PULSE_MS);
    connect(&pulse_timer, &QTimer::timeout, this, [this] {
        // Only the cursor is painted again
        if (page == Page::Games && to_details.at == 0 && !frame_timer.isActive() &&
            chosen < static_cast<int>(shown.size())) {
            UpdateTile(chosen);
        }
    });
    rest_timer.setInterval(REST_MS);
    rest_timer.setSingleShot(true);
    connect(&rest_timer, &QTimer::timeout, this, [this] {
        // From here on in the new size
        hurried = false;
        icon_cache.clear();
        tile_frames.clear();
        if (page == Page::Themes) {
            LoadPreviews();
        }
        update();
    });
    sound_timer.setInterval(SOUND_MS);
    sound_timer.setSingleShot(true);
    connect(&sound_timer, &QTimer::timeout, this, [this] {
        audio_started = true;
        UpdateAudio();
        audio.Start();
        if (std::exchange(welcome_waits, false)) {
            PlaySound(Effect::Welcome);
        }
    });
    message_timer.setSingleShot(true);
    connect(&message_timer, &QTimer::timeout, this, [this] {
        message_shown.target = 0;
        Animate();
    });

    // Queued, because a timer stands still while what it calls has a menu open
    connect(
        &gamepad, &Gamepad::Pressed, this,
        [this](Gamepad::Button button) { HandleGamepad(button); }, Qt::QueuedConnection);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this] { UpdateActivity(); });

    themes = ListThemes();
    int index = ThemeIndex(options.theme);
    if (index < 0) {
        index = std::max(0, ThemeIndex(DEFAULT_THEME));
    }
    std::shared_ptr<const Theme> first = LoadTheme(themes[static_cast<std::size_t>(index)]);
    if (!first && themes[static_cast<std::size_t>(index)].id != DEFAULT_THEME) {
        index = std::max(0, ThemeIndex(DEFAULT_THEME));
        first = LoadTheme(themes[static_cast<std::size_t>(index)]);
    }
    if (!first) {
        LOG_CRITICAL(Frontend, "The pictures of the home screen are missing");
        first = MakeTheme(ConsoleTheme{}, Quality::Full);
    }
    wanted_theme = themes[static_cast<std::size_t>(index)].id;
    ApplyTheme(std::move(first));
    LoadThemeSounds(themes[static_cast<std::size_t>(index)], true);
    UpdateAudio();
}

HomeScreen::~HomeScreen() {
    *closing = true;
    ++*sound_run;
    for (QThreadPool* pool : {&preview_workers, &sound_workers, &import_workers, &workers}) {
        pool->clear();
    }
    for (QThreadPool* pool : {&preview_workers, &sound_workers, &import_workers, &workers}) {
        pool->waitForDone();
    }
}

// Games

const Game* HomeScreen::ChosenGame() const {
    return chosen < static_cast<int>(shown.size())
               ? &games[static_cast<std::size_t>(shown[static_cast<std::size_t>(chosen)])]
               : nullptr;
}

int HomeScreen::PlaceOf(const QString& path) const {
    const auto at = std::ranges::find_if(
        shown, [&](int index) { return games[static_cast<std::size_t>(index)].path == path; });
    return at == shown.end() ? -1 : static_cast<int>(at - shown.begin());
}

void HomeScreen::SetGames(std::vector<Game> games_, bool complete_) {
    Arrange();
    const int before = chosen;
    // Where the grid is going to counts, not where it is on its way. An empty grid shows nothing,
    // but the game that was lost has to come into sight again.
    const QRectF area =
        shown.empty() ? QRectF{} : TileArea(chosen).translated(scroll.at - scroll.target, 0);
    const bool was_seen =
        shown.empty() || (area.right() > panel.left() + pad && area.left() < width());
    // While the list fills up, the first place stays the chosen one until the player moves
    const Game* const game = picked || complete ? ChosenGame() : nullptr;
    const QString keep = game ? game->path : QString{};
    games = std::move(games_);
    const bool was_complete = std::exchange(complete, complete_);
    icon_cache.clear();
    Reorder(keep);
    if (!keep.isEmpty() && PlaceOf(keep) < 0) {
        // The list is being read anew. The first place is chosen until this game is there again.
        picked = false;
        lost_choice = keep;
    } else if (const int place = PlaceOf(lost_choice); !picked && place >= 0) {
        chosen = place;
        picked = true;
    }
    if (complete || picked) {
        lost_choice.clear();
    }
    if (opened) {
        // Its star may have changed. The page stays open if the game is gone.
        const auto same = std::ranges::find(games, opened->path, &Game::path);
        if (same != games.end()) {
            opened = *same;
            details = look_up(*opened);
        }
    }
    Arrange();
    scroll.target = std::clamp(scroll.target, 0.0, MaxScroll());
    scroll.at = std::clamp(scroll.at, 0.0, MaxScroll());
    if (chosen != before && was_seen) {
        const QRectF now = TileArea(chosen);
        if (by_keys || page != Page::Games || !was_complete) {
            ScrollTo(chosen);
        } else if (now.right() <= panel.left() + pad || now.left() >= width()) {
            // Marked with the mouse: the view stays, and the next game takes the place
            chosen = std::clamp(before, 0, std::max(0, static_cast<int>(shown.size()) - 1));
            hovered = NONE;
            Animate();
        }
    }
    Changed();
}

void HomeScreen::Reorder(const QString& keep) {
    const QStringList words = Plain(search->text()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    shown.clear();
    for (int i = 0; i < static_cast<int>(games.size()); ++i) {
        const Game& game = games[static_cast<std::size_t>(i)];
        if (only_favorites && !game.favorite) {
            continue;
        }
        if (!words.isEmpty()) {
            const QString text = Plain(QStringLiteral("%1 %2 %3 %4 %5")
                                           .arg(game.title, game.long_title, game.publisher,
                                                QFileInfo(game.path).fileName())
                                           .arg(game.program_id, 16, 16, QLatin1Char('0')));
            if (!std::ranges::all_of(
                    words, [&text](const QString& word) { return text.contains(word); })) {
                continue;
            }
        }
        shown.push_back(i);
    }

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::ranges::stable_sort(shown, [&](int first, int second) {
        const Game& a = games[static_cast<std::size_t>(first)];
        const Game& b = games[static_cast<std::size_t>(second)];
        if (options.favorites_first && a.favorite != b.favorite) {
            return a.favorite;
        }
        switch (options.sort) {
        case SortOrder::Folder:
            return first < second;
        case SortOrder::PlayTime:
            if (a.play_seconds != b.play_seconds) {
                return a.play_seconds > b.play_seconds;
            }
            break;
        case SortOrder::Size:
            if (a.size != b.size) {
                return a.size > b.size;
            }
            break;
        case SortOrder::Title:
            break;
        }
        return collator.compare(a.title, b.title) < 0;
    });
    const int place = keep.isEmpty() ? -1 : PlaceOf(keep);
    chosen =
        place >= 0 ? place : std::clamp(chosen, 0, std::max(0, static_cast<int>(shown.size()) - 1));
    arranged = false;
}

void HomeScreen::SetLoading(bool loading_) {
    loading = loading_;
    if (loading) {
        sound_timer.stop();
        audio_started = false;
        welcome_waits = false;
        audio.Stop(true);
    }
    UpdateActivity();
}

void HomeScreen::SetRunning(bool running_) {
    loading = false;
    if (running != running_) {
        running = running_;
        if (!running) {
            // Back from a game: the grid, where it was
            ShowPage(Page::Games);
            to_details.at = to_details.target = 0;
            focused = NONE;
        }
    }
    UpdateActivity();
    Changed();
}

void HomeScreen::FocusSearch() {
    if (!isVisible() || launching.target > 0) {
        return; // The keys belong to the game
    }
    ShowPage(Page::Games);
    search->setFocus();
    search->selectAll();
}

void HomeScreen::ClearSearch() {
    search->clear();
}

void HomeScreen::ReloadSettings() {
    gamepad.Reload();
    UpdateAudio(); // The player may have chosen another device
    UpdateActivity();
    if (opened) {
        details = look_up(*opened);
    }
    Changed();
}

// Pages

void HomeScreen::ShowPage(Page next) {
    if (page == next) {
        return;
    }
    page = next;
    page_age.restart();
    pressed = NONE;
    hovered = NONE;
    hover_levels.clear();
    dragging = false;
    press_taken = false; // A button that is still held belongs to the page before
    setCursor(Qt::ArrowCursor);
    focused = next == Page::Details  ? LAUNCH
              : next == Page::Themes ? FIRST_THEME + std::max(0, ThemeIndex(wanted_theme))
                                     : NONE;
    to_details.target = next == Page::Details ? 1 : 0;
    to_themes.target = next == Page::Themes ? 1 : 0;
    search->setVisible(next == Page::Games);
    if (isVisible() && (next != Page::Games || !search->hasFocus())) {
        setFocus();
    }
    QToolTip::hideText();
    Changed();
    Animate();
}

void HomeScreen::Open(int place) {
    if (place < 0 || place >= static_cast<int>(shown.size())) {
        return;
    }
    Arrange();
    chosen = place;
    picked = true;
    opened = games[static_cast<std::size_t>(shown[static_cast<std::size_t>(place)])];
    details = look_up(*opened);
    opened_from = TileArea(place);
    PlaySound(Effect::Open);
    ShowPage(Page::Details);
}

void HomeScreen::Close() {
    if (page == Page::Games) {
        return;
    }
    PlaySound(Effect::Back);
    if (page == Page::Details && opened) {
        // The tile flies back to where it is now
        if (const int place = PlaceOf(opened->path); place >= 0) {
            chosen = place;
            Arrange();
            ScrollTo(place);
            scroll.at = scroll.target;
            opened_from = TileArea(place);
        } else {
            opened_from = details_tile; // Not in the grid any more: it fades out where it is
        }
    }
    ShowPage(Page::Games);
}

void HomeScreen::Launch() {
    if (!opened || launching.target > 0) {
        return;
    }
    PlaySound(Effect::Launch);
    launching.target = 1;
    UpdateAudio();
    Animate();
}

void HomeScreen::OpenGame(const QString& path) {
    if (const int place = PlaceOf(path); place >= 0) {
        Choose(place, true);
        Open(place);
    }
}

void HomeScreen::OpenThemes() {
    PlaySound(Effect::Open);
    themes = ListThemes();
    ShowPage(Page::Themes);
    // The theme in use is in sight, also for the keys that go on from it
    Arrange();
    if (const Spot* const card = FindSpot(focused);
        card && (card->area.top() < 0 || card->area.bottom() > height() - 60 * unit)) {
        theme_scroll.at = theme_scroll.target =
            std::clamp(theme_scroll.at + card->area.top() - height() * 0.4, 0.0, MaxThemeScroll());
        Changed();
    }
    LoadPreviews();
}

// Choosing and scrolling

void HomeScreen::Choose(int place, bool scroll_to_it) {
    if (page == Page::Games && std::exchange(focused, NONE) != NONE) {
        update(); // The ring around a button of the bar goes away
    }
    const int count = static_cast<int>(shown.size());
    if (count == 0) {
        return;
    }
    place = std::clamp(place, 0, count - 1);
    picked = picked || scroll_to_it; // The mouse only passes over it
    if (place != chosen) {
        if (place / options.rows != chosen / options.rows) {
            NextFrame();
        }
        // Only these change, which is a lot less to paint than everything
        UpdateTile(chosen);
        chosen = place;
        UpdateTile(chosen);
        update(
            QRect(0, height() - static_cast<int>(56 * unit), width(), static_cast<int>(56 * unit)));
        if (cursor_sound_age.elapsed() > 45) {
            cursor_sound_age.restart();
            PlaySound(Effect::Cursor);
        }
    }
    if (scroll_to_it) {
        ScrollTo(place);
    }
}

void HomeScreen::UpdateTile(int place) {
    const double grow = 15 * unit; // The glow of the cursor reaches 13.4 units out
    update(TileArea(place).adjusted(-grow, -grow, grow, grow).toAlignedRect());
}

void HomeScreen::ScrollTo(int place) {
    Arrange();
    const double step = cell + gap;
    const int column = place / options.rows;
    const int whole = WholeColumns();
    const int first = static_cast<int>(std::lround(scroll.target / step));
    if (column < first) {
        SetScrollTarget(column * step, false);
    } else if (column >= first + whole) {
        SetScrollTarget((column - whole + 1) * step, false);
    }
}

void HomeScreen::SetScrollTarget(double target, bool sound) {
    Arrange();
    target = std::clamp(target, 0.0, MaxScroll());
    if (target == scroll.target) {
        return;
    }
    if (sound) {
        PlaySound(Effect::Scroll);
    }
    NextFrame();
    scroll.target = target;
    Animate();
}

void HomeScreen::ScrollBy(int columns) {
    Arrange();
    const double step = cell + gap;
    SetScrollTarget((std::round(scroll.target / step) + columns) * step, true);
}

void HomeScreen::SetRows(int rows, bool keep_place) {
    rows = std::clamp(rows, MIN_ROWS, MAX_ROWS);
    if (rows == options.rows) {
        return;
    }
    options.rows = rows;
    arranged = false;
    Arrange();
    scroll.at = scroll.target = 0;
    if (keep_place && !shown.empty()) {
        // The chosen game stays in sight, about in the middle
        const double step = cell + gap;
        const int column = chosen / options.rows - VisibleColumns() / 2;
        scroll.at = scroll.target = std::clamp(column * step, 0.0, MaxScroll());
    }
    PlaySound(Effect::Scroll);
    hover_levels.clear();
    Changed();
    SetOptions();
}

void HomeScreen::NextFrame() {
    // Backgrounds with three pictures: a step for each column
    if (frame_age.elapsed() < 70 || (theme->home_motion != Theme::Motion::Flip &&
                                     theme->home_motion != Theme::Motion::Bounce)) {
        return;
    }
    frame_age.restart();
    ++background_step;
    static constexpr std::array bounce{0, 1, 2, 1};
    background_frame = theme->home_motion == Theme::Motion::Flip
                           ? background_step % 3
                           : bounce[static_cast<std::size_t>(background_step % 4)];
    PlaySound(static_cast<Effect>(static_cast<int>(Effect::Frame0) + background_frame));
    update();
}

void HomeScreen::Move(int dx, int dy) {
    by_keys = true;
    if (page != Page::Games) {
        MoveFocus(dx, dy);
        return;
    }
    const int count = static_cast<int>(shown.size());
    if (focused == NONE && count > 0) {
        const int row = chosen % options.rows, column = chosen / options.rows;
        if (dy < 0 && row == 0) {
            // To the bar above, at the same place
            const double x = TileArea(chosen).center().x();
            double best = 1e9;
            for (const Spot& spot : *spots) {
                if (spot.id >= MENU && spot.id <= SMALL_TILES && spot.id != SIZE_SLIDER &&
                    std::abs(spot.area.center().x() - x) < best) {
                    best = std::abs(spot.area.center().x() - x);
                    focused = spot.id;
                }
            }
            PlaySound(Effect::Cursor);
            Changed();
            return;
        }
        if (dy > 0 && row == options.rows - 1) {
            return;
        }
        if (dx > 0 && column == (count - 1) / options.rows) {
            return;
        }
        if (dx < 0 && column == 0) {
            return;
        }
        if (dy > 0 && chosen + 1 >= count) {
            return;
        }
        Choose(chosen + dy + dx * options.rows, true);
        return;
    }
    if (focused == NONE) {
        // No games: Return presses the button in the middle, and the bar is above it
        if (dy < 0) {
            MoveFocus(dx, dy);
        }
        return;
    }
    if (dy > 0) {
        focused = NONE;
        PlaySound(Effect::Cursor);
        Changed();
        return;
    }
    if (dx != 0 && focused == SIZE_SLIDER) {
        SetRows(options.rows + dx, true);
        return;
    }
    MoveFocus(dx, dy);
}

void HomeScreen::MoveFocus(int dx, int dy) {
    Arrange();
    if (dx != 0 && (focused == MUSIC_SLIDER || focused == EFFECTS_SLIDER)) {
        const int value = focused == MUSIC_SLIDER ? options.music_volume : options.effects_volume;
        SetSlider(focused, (value + dx * 5) / 100.0);
        SetOptions();
        return;
    }
    const Spot* from = FindSpot(focused);
    if (!from) {
        focused = page == Page::Details  ? LAUNCH
                  : page == Page::Themes ? FIRST_THEME + std::max(0, ThemeIndex(wanted_theme))
                                         : MENU;
        Changed();
        return;
    }
    const auto area = [this](const Spot& spot) {
        // The bar above the themes lies on another plane than what scrolls
        return page == Page::Themes && spot.id >= FIRST_THEME
                   ? spot.area.translated(0, theme_scroll.at - theme_scroll.target)
                   : spot.area;
    };
    const QRectF here = area(*from);
    const Spot* best = nullptr;
    double best_score = 1e9;
    for (const Spot& spot : *spots) {
        if (&spot == from || (page == Page::Games && spot.id >= PAGE_LEFT)) {
            continue;
        }
        const QRectF there = area(spot);
        const QPointF way = there.center() - here.center();
        const double along = way.x() * dx + way.y() * dy;
        double aside = std::abs(way.x() * dy) + std::abs(way.y() * dx);
        // Things that lie side by side with it are close, however long they are
        const double overlap =
            dx != 0 ? std::min(here.bottom(), there.bottom()) - std::max(here.top(), there.top())
                    : std::min(here.right(), there.right()) - std::max(here.left(), there.left());
        if (overlap > 0) {
            aside *= 0.25;
        }
        if (along < 2) {
            continue;
        }
        const double score = along + 2.5 * aside;
        if (score < best_score) {
            best_score = score;
            best = &spot;
        }
    }
    if (!best) {
        return;
    }
    focused = best->id;
    if (page == Page::Themes && focused >= FIRST_THEME) {
        const QRectF there = area(*best);
        const double top = 70 * unit, bottom = height() - 60 * unit;
        const double limit = MaxThemeScroll();
        if (there.top() < top) {
            theme_scroll.target = std::clamp(theme_scroll.target + there.top() - top, 0.0, limit);
        } else if (there.bottom() > bottom) {
            theme_scroll.target =
                std::clamp(theme_scroll.target + there.bottom() - bottom, 0.0, limit);
        }
        Animate();
    }
    PlaySound(Effect::Cursor);
    Changed();
}

// Pressing

void HomeScreen::SetOptions() {
    emit OptionsChanged();
}

void HomeScreen::SetSlider(int id, double value) {
    value = std::clamp(value, 0.0, 1.0);
    if (id == SIZE_SLIDER) {
        SetRows(MIN_ROWS + static_cast<int>(std::lround(value * (MAX_ROWS - MIN_ROWS))), true);
        return;
    }
    const int percent = static_cast<int>(std::lround(value * 100));
    int& volume = id == MUSIC_SLIDER ? options.music_volume : options.effects_volume;
    if (volume == percent) {
        return;
    }
    volume = percent;
    UpdateAudio();
    Changed();
}

void HomeScreen::Activate(int id) {
    Arrange();
    const Spot* const spot = FindSpot(id);
    const QRectF area = spot ? spot->area : QRectF{};
    const QPoint below = mapToGlobal(area.bottomLeft().toPoint() + QPoint(4, 2));
    if (id >= FIRST_TILE) {
        Open(id - FIRST_TILE);
        return;
    }
    if (id >= FIRST_DELETE) {
        AskDeleteTheme(id - FIRST_DELETE);
        return;
    }
    if (id >= FIRST_THEME) {
        const auto index = static_cast<std::size_t>(id - FIRST_THEME);
        if (index < themes.size()) {
            SetTheme(themes[index].id);
        }
        return;
    }
    switch (id) {
    case MENU:
        emit MenuRequested(below);
        break;
    case SETTINGS:
        emit SettingsRequested();
        break;
    case SEARCH:
        search->setFocus();
        break;
    case FAVORITES:
        only_favorites = !only_favorites;
        PlaySound(only_favorites ? Effect::Open : Effect::Back);
        Reorder({});
        scroll.at = scroll.target = 0;
        chosen = 0;
        picked = false;
        Changed();
        break;
    case SORT:
        ShowSortMenu();
        break;
    case THEMES:
        OpenThemes();
        break;
    case BIG_TILES:
        SetRows(options.rows - 1, true);
        break;
    case SMALL_TILES:
        SetRows(options.rows + 1, true);
        break;
    case PAGE_LEFT:
    case PAGE_RIGHT:
        ScrollBy(id == PAGE_LEFT ? -WholeColumns() : WholeColumns());
        break;
    case ADD_GAMES:
        emit AddFoldersRequested({});
        break;
    case BACK:
        Close();
        break;
    case LAUNCH:
        Launch();
        break;
    case FAVORITE:
        if (opened && opened->program_id != 0) {
            PlaySound(opened->favorite ? Effect::Back : Effect::Open);
            emit FavoriteToggled(opened->program_id);
        }
        break;
    case RECOMPILE:
        if (opened) {
            emit RecompileRequested(opened->path, opened->title, opened->program_id);
        }
        break;
    case GAME_SETTINGS:
        if (opened) {
            emit GameSettingsRequested(opened->path);
        }
        break;
    case SAVE_FOLDER:
        if (opened && details.has_save_data) {
            emit SaveFolderRequested(opened->program_id);
        }
        break;
    case MORE:
        OpenDetailsMenu();
        break;
    case ADD_THEMES:
        AddThemes();
        break;
    case THEME_FOLDER:
        QDir().mkpath(UserThemeFolder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(UserThemeFolder()));
        break;
    default:
        break;
    }
}

void HomeScreen::OpenDetailsMenu() {
    const Spot* spot = FindSpot(MORE);
    if (opened && spot) {
        emit GameMenuRequested(opened->path,
                               mapToGlobal(spot->area.bottomLeft().toPoint() + QPoint(0, 4)));
    }
}

void HomeScreen::ShowSortMenu() {
    QMenu menu(this);
    QActionGroup group(&menu);
    for (const auto& [order, name] : {std::pair{SortOrder::Title, tr("By name")},
                                      std::pair{SortOrder::PlayTime, tr("By play time")},
                                      std::pair{SortOrder::Size, tr("By size")},
                                      std::pair{SortOrder::Folder, tr("By folder")}}) {
        QAction* action = menu.addAction(name);
        group.addAction(action);
        action->setCheckable(true);
        action->setChecked(options.sort == order);
        action->setData(static_cast<int>(order));
    }
    menu.addSeparator();
    QAction* first = menu.addAction(tr("Favorites first"));
    first->setCheckable(true);
    first->setChecked(options.favorites_first);

    const Spot* spot = FindSpot(SORT);
    const QAction* choice =
        menu.exec(mapToGlobal(spot ? spot->area.bottomLeft().toPoint() + QPoint(0, 6) : QPoint()));
    if (!choice) {
        return;
    }
    if (choice == first) {
        options.favorites_first = first->isChecked();
    } else {
        options.sort = static_cast<SortOrder>(choice->data().toInt());
    }
    const Game* const game = ChosenGame();
    Reorder(game ? game->path : QString{});
    ScrollTo(chosen);
    Changed();
    SetOptions();
}

void HomeScreen::ShowMessage(const QString& text) {
    message = text;
    message_shown.target = 1;
    message_timer.start(3500 + static_cast<int>(text.size()) * 35);
    Animate();
    update();
}

// Themes

int HomeScreen::ThemeIndex(const QString& id) const {
    const auto it = std::ranges::find(themes, id, &ThemeEntry::id);
    return it == themes.end() ? -1 : static_cast<int>(it - themes.begin());
}

void HomeScreen::ApplyTheme(std::shared_ptr<const Theme> next) {
    if (theme && isVisible()) {
        before_theme = grab();
        theme_change.at = 0;
        Animate();
    }
    theme = std::move(next);
    tile_frames.clear();
    home_backdrops = {};
    details_backdrop = {};
    background_frame = background_step = 0;
    // White texts lie on this picture on the page with the themes
    const QRgb average =
        theme->home.scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixel(0, 0);
    home_shade = 84 + 76 * qGray(average) / 255;
    const auto css = [](const QColor& color) {
        return QStringLiteral("rgba(%1,%2,%3,%4)")
            .arg(color.red())
            .arg(color.green())
            .arg(color.blue())
            .arg(color.alpha());
    };
    search->setStyleSheet(
        QStringLiteral("QLineEdit{background:transparent;border:none;padding:0;color:%1;"
                       "selection-background-color:%2;}")
            .arg(css(theme->bar_text), css(theme->accent)));
    QPalette palette = search->palette();
    QColor hint = theme->bar_text;
    hint.setAlpha(185);
    palette.setColor(QPalette::PlaceholderText, hint);
    search->setPalette(palette);
    Changed();
}

void HomeScreen::SetTheme(const QString& id) {
    const int index = ThemeIndex(id);
    if (index < 0 || id == wanted_theme) {
        return;
    }
    wanted_theme = id;
    PlaySound(Effect::Cursor);
    const ThemeEntry entry = themes[static_cast<std::size_t>(index)];
    InBackground(
        this, workers, [entry] { return LoadTheme(entry); },
        [this, entry](std::shared_ptr<const Theme> loaded) {
            if (entry.id != wanted_theme) {
                return; // The player has gone on to another one
            }
            if (!loaded) {
                wanted_theme = theme->id;
                ShowMessage(tr("The theme “%1” cannot be read.").arg(entry.name));
                return;
            }
            // The old picture fades over the new one, so it must not be taken while things move
            when_still = [this, entry, loaded = std::move(loaded)] {
                if (entry.id != wanted_theme) {
                    return;
                }
                ApplyTheme(loaded);
                options.theme = entry.id;
                SetOptions();
                LoadThemeSounds(entry, true);
            };
            Animate();
        });
    Changed();
}

void HomeScreen::LoadThemeSounds(const ThemeEntry& entry, bool welcome) {
    const int run = ++*sound_run;
    InBackground(
        this, sound_workers,
        [entry, run, newest = sound_run] {
            return run == *newest ? std::make_shared<SoundBank>(LoadSounds(entry)) : nullptr;
        },
        [this, run, welcome](std::shared_ptr<SoundBank> bank) {
            if (!bank || run != *sound_run) {
                return; // Another theme is shown by now
            }
            audio.SetSounds(std::move(*bank));
            if (welcome && audio_started) {
                PlaySound(Effect::Welcome);
            } else if (welcome) {
                welcome_waits = !running && !loading; // Not after a game
            }
        });
}

void HomeScreen::ReloadThemes() {
    auto now = ListThemes();
    if (now == themes) {
        return;
    }
    // The numbers of the cards are not those of before
    const auto find = [&](int id) {
        if (id < FIRST_THEME || id >= FIRST_TILE) {
            return id;
        }
        const auto index = static_cast<std::size_t>(id - FIRST_THEME);
        const auto at = index < themes.size()
                            ? std::ranges::find(now, themes[index].id, &ThemeEntry::id)
                            : now.end();
        return at == now.end() ? NONE : FIRST_THEME + static_cast<int>(at - now.begin());
    };
    focused = find(focused);
    hovered = find(hovered);
    pressed = NONE;
    hover_levels.clear();
    themes = std::move(now);
    if (page == Page::Themes) {
        Arrange();
        LoadPreviews();
    }
    Changed();
}

void HomeScreen::LoadPreviews() {
    Arrange();
    const Spot* const card = FindSpot(FIRST_THEME);
    const int wanted =
        static_cast<int>(std::ceil((card ? card->area.width() : 320) * devicePixelRatioF()));
    if (wanted > preview_width * 1.15) {
        // Those of before stay until the sharper ones come
        preview_width = std::min(wanted, 960);
        previews_asked.clear();
    }
    const QSize pixels(preview_width, preview_width * 9 / 16);
    for (const ThemeEntry& entry : themes) {
        if (!previews_asked.insert(entry.id).second) {
            continue;
        }
        InBackground(
            this, preview_workers,
            [entry, pixels] {
                const auto small = LoadTheme(entry, Quality::Preview);
                return small ? Draw::Preview(*small, pixels) : QImage();
            },
            [this, id = entry.id](const QImage& picture) {
                if (picture.isNull()) {
                    previews_asked.erase(id); // It may be whole the next time
                    return;
                }
                previews[id] = QPixmap::fromImage(picture);
                update();
            });
    }
}

void HomeScreen::AddThemes() {
    QMenu menu(this);
    const QAction* files = menu.addAction(tr("Choose files…"));
    const QAction* folder = menu.addAction(tr("Choose a folder…"));
    const Spot* spot = FindSpot(ADD_THEMES);
    const QPoint position =
        spot ? mapToGlobal(spot->area.topLeft().toPoint() - QPoint(0, menu.sizeHint().height() + 4))
             : QCursor::pos();
    const QAction* choice = menu.exec(position);
    if (choice == files) {
        const QStringList paths = QFileDialog::getOpenFileNames(
            this, tr("Add themes"), {},
            tr("3DS themes") +
                QStringLiteral(" (*.zip *.cia *.cci *.3ds *.cxi *.app body_LZ.bin BodyCache.bin)"));
        if (!paths.isEmpty()) {
            Import(paths);
        }
    } else if (choice == folder) {
        const QString path = QFileDialog::getExistingDirectory(this, tr("Add themes"));
        if (!path.isEmpty()) {
            Import({path});
        }
    }
}

void HomeScreen::Import(const QStringList& paths) {
    ++import_running;
    Changed();
    InBackground(
        this, import_workers, [paths, stop = closing] { return ImportThemes(paths, stop.get()); },
        [this](const ImportResult& result) {
            --import_running;
            themes = ListThemes();
            const int added = static_cast<int>(result.added.size());
            QStringList text;
            if (added > 0) {
                text << Plural(tr("%n theme(s) added.", nullptr, added), added);
            }
            if (result.already_there > 0) {
                text << tr("%n already there.", nullptr, result.already_there);
            }
            if (result.encrypted > 0) {
                text << Plural(tr("%n file(s) still encrypted. Only decrypted ones can be read.",
                                  nullptr, result.encrypted),
                               result.encrypted);
            }
            if (result.damaged > 0) {
                text << Plural(tr("%n theme(s) could not be read.", nullptr, result.damaged),
                               result.damaged);
            }
            if (result.not_written > 0) {
                text << Plural(tr("%n theme(s) could not be saved. Is the disk full?", nullptr,
                                  result.not_written),
                               result.not_written);
            }
            if (text.isEmpty()) {
                text << tr("No theme was found in what you chose.");
            }
            ShowMessage(text.join(QLatin1Char(' ')));
            if (added > 0) {
                if (launching.target == 0) {
                    ShowPage(Page::Themes);
                }
                SetTheme(result.added.front());
                LoadPreviews();
                // Down to the new ones
                Arrange();
                if (const Spot* spot = FindSpot(FIRST_THEME + ThemeIndex(result.added.front()))) {
                    theme_scroll.target = std::clamp(
                        theme_scroll.at + spot->area.top() - height() * 0.4, 0.0, MaxThemeScroll());
                    Animate();
                }
            }
            Changed();
        });
}

void HomeScreen::AskDeleteTheme(int index) {
    if (index < 0 || index >= static_cast<int>(themes.size())) {
        return;
    }
    const ThemeEntry entry = themes[static_cast<std::size_t>(index)];
    QMessageBox question(this);
    question.setIcon(QMessageBox::Question);
    question.setWindowTitle(tr("Delete theme"));
    question.setTextFormat(Qt::PlainText); // The name comes from a stranger's file
    question.setText(tr("Move the theme “%1” to the recycle bin?").arg(entry.name));
    question.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    if (question.exec() != QMessageBox::Yes) {
        return;
    }
    if (!DeleteTheme(entry)) {
        // Some drives have no recycle bin
        question.setText(
            tr("“%1” could not be moved to the recycle bin. Delete it for good?").arg(entry.name));
        question.setIcon(QMessageBox::Warning);
        question.setDefaultButton(QMessageBox::No);
        if (question.exec() != QMessageBox::Yes) {
            return;
        }
        if (!DeleteTheme(entry, true)) {
            ShowMessage(tr("The theme “%1” could not be deleted.").arg(entry.name));
            return;
        }
    }
    if (entry.id == wanted_theme) {
        SetTheme(DEFAULT_THEME);
    }
    previews.erase(entry.id);
    previews_asked.erase(entry.id);
    themes = ListThemes();
    focused = NONE;
    hover_levels.clear();
    Changed();
}

// Sound

void HomeScreen::PlaySound(Effect effect) {
    if (audio_started) {
        audio.Play(effect);
    }
}

void HomeScreen::UpdateAudio() {
    const bool muted = Settings::values.audio_muted;
    // The music makes room for the sound of a launch
    audio.SetVolumes(muted || launching.target > 0 ? 0.0f : Loudness(options.music_volume),
                     muted ? 0.0f : Loudness(options.effects_volume));
}

void HomeScreen::UpdateActivity() {
    const bool in_front = isVisible() && !running && !loading && !window()->isMinimized() &&
                          QGuiApplication::applicationState() == Qt::ApplicationActive;
    if (!in_front) {
        sound_timer.stop();
        if (std::exchange(audio_started, false)) {
            audio.Stop();
        }
    } else if (!audio_started && !sound_timer.isActive()) {
        sound_timer.start();
    }
    gamepad.SetActive(in_front);
    if (in_front) {
        pulse_timer.start();
    } else {
        pulse_timer.stop();
    }
}

// Time

void HomeScreen::Animate() {
    if (!frame_timer.isActive()) {
        const QScreen* const display = screen();
        frame_timer.setInterval(
            std::clamp(static_cast<int>(1000 / (display ? display->refreshRate() : 60)), 6, 16));
        frame_clock.restart();
        frame_timer.start();
    }
}

void HomeScreen::Tick() {
    const double dt = std::min(0.05, static_cast<double>(frame_clock.nsecsElapsed()) / 1e9);
    frame_clock.restart();
    if (when_still && scroll.at == scroll.target && theme_scroll.at == theme_scroll.target &&
        to_details.at == to_details.target && to_themes.at == to_themes.target) {
        std::exchange(when_still, nullptr)();
    }
    bool all = false; // Everything has to be painted again
    const bool grid_moved = scroll.Step(dt);
    const bool themes_moved = theme_scroll.Step(dt);
    if (grid_moved || themes_moved) {
        all = true;
        arranged = false;
    }
    for (Fade* fade : {&to_details, &to_themes, &message_shown, &launching}) {
        all |= fade->Step(dt);
    }
    // The old picture does not scroll along
    all |= theme_change.Step(themes_moved ? 4 * dt : dt);
    if (theme_change.at >= 1) {
        before_theme = {};
    }
    if ((grid_moved || themes_moved) && scroll.at == scroll.target &&
        theme_scroll.at == theme_scroll.target && !by_keys && underMouse()) {
        // Something else lies under the mouse now
        Arrange();
        if (pressed == NONE && !QApplication::activePopupWidget()) {
            TouchedByMouse(mapFromGlobal(QCursor::pos()));
        }
    }

    bool moving = all;
    const int lit = page_age.elapsed() > IGNORE_CLICKS_MS || page == Page::Games ? hovered : NONE;
    moving |= lit != hovered; // Until what is under the mouse may light up
    if (lit != NONE) {
        hover_levels.try_emplace(lit, 0.0);
    }
    for (auto it = hover_levels.begin(); it != hover_levels.end();) {
        Fade fade{.at = it->second, .target = it->first == lit ? 1.0 : 0.0, .seconds = 0.11};
        if (fade.Step(dt)) {
            moving = true;
            if (const Spot* const spot = all ? nullptr : FindSpot(it->first)) {
                const double grow = std::max(8 * unit, spot->area.width() * 0.03);
                update(spot->area.adjusted(-grow, -grow, grow, grow).toAlignedRect());
            }
        }
        it->second = fade.at;
        it = fade.at == 0 && it->first != lit ? hover_levels.erase(it) : std::next(it);
    }
    if (all) {
        update();
    }
    if (!moving && !when_still) {
        frame_timer.stop();
    }
    if (launching.target > 0 && launching.at >= 1 && opened && !launch_sent) {
        launch_sent = true;
        // Not from the timer, because it would stand still while the game loads or a question is
        // open
        QTimer::singleShot(0, this, [this] {
            const QPointer<HomeScreen> self(this);
            emit LaunchRequested(opened->path);
            if (!self) {
                return;
            }
            // Back here at once if the game did not start, or if this window stays beside it
            launch_sent = false;
            launching.at = launching.target = 0;
            if (running) {
                ShowPage(Page::Games);
            }
            UpdateAudio();
            Changed();
        });
    }
}

void HomeScreen::Settle() {
    workers.waitForDone();
    for (int i = 0; i < 200; ++i) {
        QCoreApplication::processEvents();
        Tick();
        scroll.at = scroll.target;
        theme_scroll.at = theme_scroll.target;
        for (Fade* fade : {&to_details, &to_themes, &theme_change}) {
            fade->at = fade->target;
        }
        if (!frame_timer.isActive() && workers.activeThreadCount() == 0 &&
            preview_workers.activeThreadCount() == 0 && i > 3) {
            break;
        }
        preview_workers.waitForDone();
    }
    hurried = false;
    Changed();
}

// Events

void HomeScreen::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    UpdateActivity();
    if (!search->hasFocus()) {
        setFocus();
    }
}

void HomeScreen::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    ForgetPictures(); // The game can use the memory
    UpdateActivity();
}

void HomeScreen::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    // The same column stays at the left
    const double column = std::round(scroll.target / (cell + gap));
    arranged = false;
    hurried = event->oldSize().isValid();
    rest_timer.start();
    Arrange();
    scroll.at = scroll.target = std::clamp(column * (cell + gap), 0.0, MaxScroll());
    if (page != Page::Games && chosen < static_cast<int>(shown.size())) {
        opened_from = TileArea(chosen);
    }
    theme_scroll.target = theme_scroll.at = std::clamp(theme_scroll.target, 0.0, MaxThemeScroll());
    Changed();
}

bool HomeScreen::KeysAreForGame() const {
    return launching.target > 0 || loading || !isVisible();
}

bool HomeScreen::MouseTakesOver() {
    if (!std::exchange(by_keys, false)) {
        return false;
    }
    if (page == Page::Games) {
        focused = NONE; // Its ring is hidden now, and the cursor is on a game again
    }
    update();
    return true;
}

void HomeScreen::TouchedByMouse(const QPointF& position) {
    const bool back = MouseTakesOver();
    const Spot* spot = SpotAt(position);
    const int id = spot ? spot->id : NONE;
    if (id != hovered) {
        hovered = id;
        setCursor(id == NONE ? Qt::ArrowCursor : Qt::PointingHandCursor);
        Animate();
    } else if (!back) {
        return;
    }
    if (id >= FIRST_TILE && pressed == NONE) {
        Choose(id - FIRST_TILE, false);
    }
}

void HomeScreen::mousePressEvent(QMouseEvent* event) {
    press_taken = page_age.elapsed() >= IGNORE_CLICKS_MS && launching.target == 0;
    if (!press_taken) {
        return;
    }
    if (event->button() == Qt::BackButton) {
        Close();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    Arrange();
    TouchedByMouse(event->position());
    if (search->hasFocus()) {
        setFocus();
    }
    pressed = hovered;
    press_position = event->position();
    press_scroll = page == Page::Themes ? theme_scroll.at : scroll.at;
    dragging = false;
    if (page == Page::Games) {
        focused = NONE;
    } else if (page == Page::Details) {
        focused = LAUNCH;
    } else if (pressed != NONE) {
        focused = pressed; // Where the keys go on
    }
    if (pressed == SIZE_SLIDER || pressed == MUSIC_SLIDER || pressed == EFFECTS_SLIDER) {
        mouseMoveEvent(event);
    }
    update();
}

void HomeScreen::mouseDoubleClickEvent(QMouseEvent* event) {
    mousePressEvent(event);
}

void HomeScreen::mouseMoveEvent(QMouseEvent* event) {
    const QPointF position = event->position();
    if (!(event->buttons() & Qt::LeftButton)) {
        // Windows sends moves also when only something under the mouse has changed
        if (event->globalPosition().toPoint() != last_mouse) {
            last_mouse = event->globalPosition().toPoint();
            Arrange();
            TouchedByMouse(position);
        }
        return;
    }
    if (!press_taken) {
        return; // Nothing to drag
    }
    Arrange();
    if (pressed == SIZE_SLIDER || pressed == MUSIC_SLIDER || pressed == EFFECTS_SLIDER) {
        if (const Spot* spot = FindSpot(pressed)) {
            SetSlider(pressed, (position.x() - spot->area.left() - 11 * unit) /
                                   (spot->area.width() - 22 * unit));
        }
        return;
    }
    const QPointF way = position - press_position;
    const bool on_grid = page == Page::Games && panel.contains(press_position) &&
                         pressed != PAGE_LEFT && pressed != PAGE_RIGHT;
    const bool on_themes = page == Page::Themes && theme_view.contains(press_position);
    if (!dragging && ((on_grid && std::abs(way.x()) > 10 * unit && MaxScroll() > 0) ||
                      (on_themes && std::abs(way.y()) > 10 * unit))) {
        dragging = true;
        setCursor(Qt::ClosedHandCursor);
    }
    if (dragging && on_grid) {
        scroll.at = scroll.target = std::clamp(press_scroll - way.x(), 0.0, MaxScroll());
        Changed();
    } else if (dragging && on_themes) {
        theme_scroll.at = theme_scroll.target =
            std::clamp(press_scroll - way.y(), 0.0, MaxThemeScroll());
        Changed();
    }
}

void HomeScreen::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const int id = std::exchange(pressed, NONE);
    update();
    if (std::exchange(dragging, false)) {
        // Comes to rest on a whole column
        setCursor(Qt::ArrowCursor);
        hovered = NONE;
        if (page == Page::Games) {
            const double step = cell + gap;
            const double moved = scroll.at - press_scroll;
            const double push = std::abs(moved) > step * 0.2 ? std::copysign(0.35, moved) : 0.0;
            SetScrollTarget(std::round(scroll.at / step + push) * step, true);
        }
        return;
    }
    if (id == MUSIC_SLIDER || id == EFFECTS_SLIDER) {
        if (id == EFFECTS_SLIDER) {
            PlaySound(Effect::Cursor);
        }
        SetOptions();
        return;
    }
    Arrange();
    const Spot* spot = SpotAt(event->position());
    if (id != NONE && id != SIZE_SLIDER && spot && spot->id == id) {
        Activate(id);
    }
}

void HomeScreen::leaveEvent(QEvent*) {
    if (hovered != NONE) {
        hovered = NONE;
        Animate();
    }
}

void HomeScreen::wheelEvent(QWheelEvent* event) {
    event->accept();
    if (launching.target > 0) {
        return;
    }
    if (by_keys) {
        // Also chooses the tile that the mouse has rested on
        Arrange();
        TouchedByMouse(event->position());
    }
    const QPoint angle = event->angleDelta();
    const double notches =
        (std::abs(angle.x()) > std::abs(angle.y()) ? angle.x() : angle.y()) / 120.0;
    if (page == Page::Themes) {
        Arrange();
        theme_scroll.target =
            std::clamp(theme_scroll.target - notches * 130 * unit, 0.0, MaxThemeScroll());
        Animate();
        return;
    }
    if (page != Page::Games) {
        return;
    }
    wheel_rest += notches;
    const int steps = static_cast<int>(wheel_rest);
    if (steps == 0) {
        return;
    }
    wheel_rest -= steps;
    if (event->modifiers() & Qt::ControlModifier) {
        SetRows(options.rows - steps, true);
    } else {
        ScrollBy(-steps);
    }
}

bool HomeScreen::event(QEvent* event) {
    switch (event->type()) {
    case QEvent::ShortcutOverride: {
        // Some of these keys are shortcuts for a running game
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool plain = !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier));
        const bool ours =
            plain &&
            (key->key() == Qt::Key_Plus || key->key() == Qt::Key_Minus ||
             key->key() == Qt::Key_Equal ||
             (key->key() == Qt::Key_Escape &&
              (page != Page::Games || !search->text().isEmpty() || focused != NONE)) ||
             (key->key() >= Qt::Key_Space && key->key() <= Qt::Key_Z && !key->text().isEmpty()));
        if (ours) {
            event->accept();
            return true;
        }
        break;
    }
    case QEvent::ToolTip: {
        const auto* help = static_cast<QHelpEvent*>(event);
        const Spot* spot = SpotAt(help->pos());
        if (spot && !spot->tip.isEmpty()) {
            QToolTip::showText(help->globalPos(), spot->tip, this, spot->area.toAlignedRect());
        } else {
            QToolTip::hideText();
        }
        return true;
    }
    case QEvent::LanguageChange:
        search->setPlaceholderText(tr("Search your games"));
        themes = ListThemes();
        Changed();
        break;
    case QEvent::WindowStateChange:
    case QEvent::ParentChange:
        UpdateActivity();
        break;
    case QEvent::WindowActivate:
        // Something else may have changed what is shown here: a file manager, the recompiler
        if (isVisible() && page == Page::Details && opened) {
            details = look_up(*opened);
            Changed();
        } else if (isVisible() && page == Page::Themes) {
            ReloadThemes();
        }
        break;
    default:
        break;
    }
    return QWidget::event(event);
}

bool HomeScreen::eventFilter(QObject* watched, QEvent* event) {
    if (watched != search) {
        return QWidget::eventFilter(watched, event);
    }
    if (event->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            event->accept();
            return true;
        }
    } else if (event->type() == QEvent::KeyPress) {
        if (KeysAreForGame()) {
            return true;
        }
        const auto* key = static_cast<QKeyEvent*>(event);
        switch (key->key()) {
        case Qt::Key_Escape:
            search->clear();
            setFocus();
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            setFocus();
            by_keys = true;
            focused = NONE;
            if (shown.size() == 1) {
                Open(0);
            }
            update();
            return true;
        case Qt::Key_Down:
            setFocus();
            by_keys = true;
            focused = NONE;
            update();
            return true;
        default:
            break;
        }
    } else if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) {
        update();
    }
    return QWidget::eventFilter(watched, event);
}

void HomeScreen::keyPressEvent(QKeyEvent* event) {
    if (KeysAreForGame()) {
        return;
    }
    by_keys = true;
    switch (event->key()) {
    case Qt::Key_Left:
        Move(-1, 0);
        return;
    case Qt::Key_Right:
        Move(1, 0);
        return;
    case Qt::Key_Up:
        Move(0, -1);
        return;
    case Qt::Key_Down:
        Move(0, 1);
        return;
    case Qt::Key_PageUp:
        HandleButton(Gamepad::Button::PageLeft);
        return;
    case Qt::Key_PageDown:
        HandleButton(Gamepad::Button::PageRight);
        return;
    case Qt::Key_Home:
        if (page == Page::Games) {
            Choose(0, true);
        }
        return;
    case Qt::Key_End:
        if (page == Page::Games) {
            Choose(static_cast<int>(shown.size()) - 1, true);
        }
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
    case Qt::Key_Select:
        if (!event->isAutoRepeat()) {
            HandleButton(Gamepad::Button::Confirm);
        }
        return;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
    case Qt::Key_Back:
        if (!event->isAutoRepeat()) {
            HandleButton(Gamepad::Button::Back);
        }
        return;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        if (page == Page::Games) {
            SetRows(options.rows - 1, true);
        }
        return;
    case Qt::Key_Minus:
        if (page == Page::Games) {
            SetRows(options.rows + 1, true);
        }
        return;
    default:
        break;
    }
    // Typing searches
    const QString text = event->text();
    if (page == Page::Games && !text.isEmpty() && text.front().isPrint() &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        search->setFocus();
        search->setText(search->text() + text);
        return;
    }
    QWidget::keyPressEvent(event);
}

void HomeScreen::HandleGamepad(Gamepad::Button button) {
    if (running) {
        return;
    }
    // Menus and questions understand keys
    QWidget* const modal = QApplication::activeModalWidget();
    QWidget* const target =
        QApplication::activePopupWidget()
            ? QApplication::activePopupWidget()
            : (qobject_cast<QMessageBox*>(modal) ? QApplication::focusWidget() : nullptr);
    if (target) {
        const auto key = [button] {
            switch (button) {
            case Gamepad::Button::Up:
                return Qt::Key_Up;
            case Gamepad::Button::Down:
                return Qt::Key_Down;
            case Gamepad::Button::Left:
                return Qt::Key_Left;
            case Gamepad::Button::Right:
                return Qt::Key_Right;
            case Gamepad::Button::Confirm:
                return Qt::Key_Return;
            case Gamepad::Button::Back:
                return Qt::Key_Escape;
            default:
                return Qt::Key_unknown;
            }
        }();
        if (key != Qt::Key_unknown) {
            for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
                QCoreApplication::postEvent(target, new QKeyEvent(type, key, Qt::NoModifier));
            }
        }
        return;
    }
    const QWidget* const focus_window = QApplication::activeWindow();
    if (launching.target > 0 || modal || (focus_window && focus_window != window())) {
        return;
    }
    HandleButton(button);
}

void HomeScreen::HandleButton(Gamepad::Button button) {
    by_keys = true;
    Arrange();
    switch (button) {
    case Gamepad::Button::Up:
        Move(0, -1);
        break;
    case Gamepad::Button::Down:
        Move(0, 1);
        break;
    case Gamepad::Button::Left:
        Move(-1, 0);
        break;
    case Gamepad::Button::Right:
        Move(1, 0);
        break;
    case Gamepad::Button::Confirm:
        if (page_age.elapsed() < IGNORE_CLICKS_MS / 2) {
            break;
        }
        if (focused != NONE) {
            Activate(focused);
        } else if (page == Page::Games) {
            if (!shown.empty()) {
                Open(chosen);
            } else if (games.empty() && complete) {
                Activate(ADD_GAMES);
            }
        }
        break;
    case Gamepad::Button::Back:
        if (page != Page::Games) {
            Close();
        } else if (focused != NONE) {
            focused = NONE;
            PlaySound(Effect::Cursor);
        } else if (!search->text().isEmpty()) {
            search->clear();
        } else if (only_favorites) {
            Activate(FAVORITES);
        }
        update();
        break;
    case Gamepad::Button::Favorite:
        if (page == Page::Details) {
            Activate(FAVORITE);
        } else if (page == Page::Games && !shown.empty()) {
            const Game* const game = ChosenGame();
            if (game->program_id != 0) {
                PlaySound(game->favorite ? Effect::Back : Effect::Open);
                emit FavoriteToggled(game->program_id);
            }
        }
        break;
    case Gamepad::Button::Options:
        page == Page::Themes ? Close() : page == Page::Games ? OpenThemes() : void();
        break;
    case Gamepad::Button::PageLeft:
    case Gamepad::Button::PageRight: {
        const int direction = button == Gamepad::Button::PageLeft ? -1 : 1;
        if (page == Page::Games && !shown.empty()) {
            const int columns = WholeColumns();
            const int last = (static_cast<int>(shown.size()) - 1) / options.rows;
            const int column = std::clamp(chosen / options.rows + direction * columns, 0, last);
            Choose(column * options.rows + chosen % options.rows, true);
        } else if (page == Page::Themes) {
            theme_scroll.target =
                std::clamp(theme_scroll.target + direction * height() * 0.7, 0.0, MaxThemeScroll());
            Animate();
        }
        break;
    }
    case Gamepad::Button::Launch:
        if (page == Page::Details) {
            Launch();
        } else if (page == Page::Games && focused == NONE) {
            Open(chosen);
        }
        break;
    case Gamepad::Button::Count:
        break;
    }
}

void HomeScreen::contextMenuEvent(QContextMenuEvent* event) {
    Arrange();
    if (page == Page::Details) {
        OpenDetailsMenu();
        return;
    }
    if (page != Page::Games || shown.empty()) {
        return;
    }
    int place = chosen;
    QPoint position = event->globalPos();
    if (event->reason() == QContextMenuEvent::Mouse) {
        const Spot* spot = SpotAt(event->pos());
        if (!spot || spot->id < FIRST_TILE) {
            return;
        }
        place = spot->id - FIRST_TILE;
        Choose(place, false);
    } else {
        position = mapToGlobal(TileArea(chosen).center().toPoint());
    }
    emit GameMenuRequested(
        games[static_cast<std::size_t>(shown[static_cast<std::size_t>(place)])].path, position);
}

void HomeScreen::dragEnterEvent(QDragEnterEvent* event) {
    const auto urls = event->mimeData()->urls();
    if (!urls.isEmpty() && std::ranges::all_of(urls, &QUrl::isLocalFile)) {
        // Never a move: the file manager would delete the files afterwards
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

void HomeScreen::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls()) {
        paths << url.toLocalFile();
    }
    if (paths.isEmpty()) {
        return;
    }
    event->setDropAction(Qt::CopyAction);
    event->accept();
    if (page == Page::Themes) {
        Import(paths);
        return;
    }
    // Themes and games can have the same kind of file, so look inside. Later, because the program
    // that the files come from waits until this function is done.
    struct Kinds {
        QStringList themes, folders, files;
    };
    QTimer::singleShot(0, this, [this, paths] {
        InBackground(
            this, workers,
            [paths, stop = closing] {
                Kinds kinds;
                for (const QString& path : paths) {
                    const bool is_folder = QFileInfo(path).isDir();
                    const bool holds_theme = HoldsTheme(path, stop.get());
                    if (holds_theme) {
                        kinds.themes << path;
                    }
                    if (is_folder && (!holds_theme || HoldsGame(path, stop.get()))) {
                        kinds.folders << path;
                    } else if (!is_folder && !holds_theme) {
                        kinds.files << path;
                    }
                }
                return kinds;
            },
            [this](const Kinds& kinds) {
                if (!kinds.themes.isEmpty()) {
                    Import(kinds.themes);
                }
                if (!kinds.folders.isEmpty()) {
                    emit AddFoldersRequested(kinds.folders);
                }
                if (!kinds.files.isEmpty()) {
                    emit FilesDropped(kinds.files);
                }
            });
    });
}

} // namespace Fusion::Launcher
