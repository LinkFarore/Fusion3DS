// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Draws the home screen with made-up games into PNG files, to look at themes
// without any game:
//   fusion_launcher_preview <folder> [--themes id,id] [--size 1280x720] [--rows
//   3] [--games 30]
//                           [--pages games,details,themes] [--ratio 1]
//                           [--import file]
// More pages: folders (the grid with folders in it), folder (an open one),
// empty (one without games), drag (a tile in the player's hand) and drop (over
// a folder, over a game and on the way out of a folder). With any of these, the
// other pages show the folders, too. "controls" has all controls of windows in
// all states, and prints texts that are hard to read in the colors of a theme.
// "miis" is what a game shows to choose a Mii.
// "switch" goes through the themes while windows and menus are open.

#include <array>
#include <cmath>
#include <cstdio>
#include <random>
#include <QApplication>
#include <QCommandLineParser>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QVBoxLayout>
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "controls.h"
#include "fusion/launcher/arrangement.h"
#include "fusion/launcher/home_screen.h"
#include "fusion/launcher/mii_grid.h"
#include "fusion/launcher/popups.h"
#include "fusion/launcher/style.h"

using namespace Fusion::Launcher;

namespace {

/// An icon that belongs to no real game.
QImage MakeIcon(int number) {
    QImage icon(48, 48, QImage::Format_RGB32);
    QPainter painter(&icon);
    painter.setRenderHint(QPainter::Antialiasing);
    const int hue = number * 67 % 360, kind = number % 6;
    QLinearGradient gradient(0, 0, 48, 48);
    gradient.setColorAt(0, QColor::fromHsv(hue, kind == 5 ? 40 : 170, 245));
    gradient.setColorAt(1, QColor::fromHsv((hue + 40) % 360, kind == 5 ? 60 : 210, 130));
    painter.fillRect(icon.rect(), gradient);
    painter.setPen(Qt::NoPen);
    painter.setBrush(kind % 2 ? QColor(255, 255, 255, 225) : QColor(20, 22, 30, 205));
    if (kind < 2) {
        painter.drawEllipse(QPointF(24, 26), 13, 13);
        painter.setBrush(QColor(255, 255, 255, 110));
        painter.drawEllipse(QPointF(20, 21), 5, 4);
    } else if (kind < 4) {
        QPolygonF star;
        for (int i = 0; i < 10; ++i) {
            const double angle = i * 3.14159265 / 5 - 3.14159265 / 2, radius = i % 2 ? 7 : 17;
            star << QPointF(24 + radius * std::cos(angle), 25 + radius * std::sin(angle));
        }
        painter.drawPolygon(star);
    } else {
        painter.drawRoundedRect(QRectF(9, 14, 30, 20), 5, 5);
        painter.setBrush(QColor(255, 90, 90));
        painter.drawEllipse(QPointF(31, 24), 4, 4);
    }
    painter.setPen(QPen(QColor(255, 255, 255, 90), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(QRectF(0.5, 0.5, 47, 47));
    return icon.convertToFormat(QImage::Format_RGB16);
}

/// The page to choose one of some made-up Miis, over a picture of the window.
QPixmap PaintMiis(const QPixmap& behind, int count) {
    static constexpr std::array names{"Ada", "Bruno", "Cleo", "Dex", "Wilhelmina", "Fay"};
    std::mt19937 random(7);
    const auto pick = [&random](int most) { return static_cast<int>(random() % (most + 1)); };
    std::vector<MiiGrid::Entry> entries;
    for (int i = 0; i < count; ++i) {
        Mii::MiiData mii{};
        mii.mii_details.favorite_color.Assign(pick(11));
        mii.face_style.type.Assign(pick(11));
        mii.face_style.skin_color.Assign(pick(5));
        mii.hair_style = static_cast<u8>(pick(131));
        mii.hair_details.color.Assign(pick(7));
        mii.eye_details.type.Assign(pick(59));
        mii.eye_details.color.Assign(pick(5));
        mii.eye_details.scale.Assign(4);
        mii.eye_details.aspect.Assign(3);
        mii.eye_details.rotate.Assign(4);
        mii.eye_details.x.Assign(2);
        mii.eye_details.y.Assign(12);
        mii.eyebrow_details.style.Assign(pick(23));
        mii.eyebrow_details.color.Assign(mii.hair_details.color);
        mii.eyebrow_details.scale.Assign(4);
        mii.eyebrow_details.aspect.Assign(3);
        mii.eyebrow_details.rotate.Assign(6);
        mii.eyebrow_details.x.Assign(2);
        mii.eyebrow_details.y.Assign(10);
        mii.nose_details.type.Assign(pick(17));
        mii.nose_details.scale.Assign(4);
        mii.nose_details.y.Assign(9);
        mii.mouth_details.type.Assign(pick(35));
        mii.mouth_details.color.Assign(pick(4));
        mii.mouth_details.scale.Assign(4);
        mii.mouth_details.aspect.Assign(3);
        mii.mustache_details.mouth_y.Assign(13);
        mii.glasses_details.type.Assign(i % 4 == 2 ? pick(7) + 1 : 0);
        mii.glasses_details.scale.Assign(4);
        mii.glasses_details.y.Assign(10);
        entries.push_back({mii, QLatin1String(names[i % names.size()]), i != 3});
    }

    QMainWindow window;
    auto* const label = new QLabel;
    label->setPixmap(behind);
    window.setCentralWidget(label);
    window.resize(behind.deviceIndependentSize().toSize());
    window.show();
    Popups::SetMainWindow(&window);
    QDialog dialog(&window);
    dialog.setWindowTitle(QStringLiteral("Who do you want to use?"));
    auto* const layout = new QVBoxLayout(&dialog);
    auto* const grid = new MiiGrid(std::move(entries), 1);
    layout->addWidget(grid);
    auto* const buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    grid->setFocus();
    Popups::Show(&dialog);
    QEventLoop loop;
    QTimer::singleShot(1500, &loop, &QEventLoop::quit);
    loop.exec();
    const QPixmap picture = window.grab();
    dialog.close();
    Popups::SetMainWindow(nullptr);
    return picture;
}

std::vector<Game> MakeGames(int count) {
    static constexpr std::array names{"The Lost Compass: Isles of Dawn",
                                      "Star Courier",
                                      "Paper Kingdom",
                                      "Moss & Marble",
                                      "Hyper Garden 2",
                                      "Little Lantern",
                                      "Deep Signal",
                                      "Kart Carnival",
                                      "Quiet Harbor",
                                      "Puzzle Orchard",
                                      "Crystal Relay",
                                      "Night Bakery",
                                      "Dragon Post Office",
                                      "Skyline Rally",
                                      "Cloud Shepherd",
                                      "Rune Mechanics",
                                      "Tiny Orchestra",
                                      "Winter Ferry",
                                      "Copper Falcon",
                                      "Fossil Friends"};
    std::vector<Game> games;
    for (int i = 0; i < count; ++i) {
        Game game;
        game.title = QString::fromUtf8(names[static_cast<std::size_t>(i) % names.size()]);
        if (i >= static_cast<int>(names.size())) {
            game.title += QStringLiteral(" %1").arg(i / static_cast<int>(names.size()) + 1);
        }
        game.long_title = game.title;
        game.path = QStringLiteral("/games/%1.cci").arg(i);
        game.publisher = QStringLiteral("Example Studio");
        game.icon = MakeIcon(i * 7 + 3);
        game.program_id = 0x0004000000F00000ULL + static_cast<quint64>(i) * 0x100;
        game.region = QStringLiteral("North America");
        game.file_type = QStringLiteral("CCI");
        game.size = 1024ULL * 1024 * (300 + static_cast<unsigned>(i) * 97 % 1700);
        game.compatibility = QStringLiteral("Great");
        game.compatibility_color = QColor(0x47, 0xd3, 0x5c);
        game.favorite = i == 0 || i == 5;
        games.push_back(game);
    }
    return games;
}

/// An own order with folders in it, in the file that the home screen reads.
void WriteFolders(const std::string& path, const std::vector<Game>& games) {
    std::vector<Arrangement::GameFile> files;
    std::vector<int> order;
    for (const Game& game : games) {
        order.push_back(static_cast<int>(files.size()));
        files.push_back({game.path.toStdString(), game.program_id});
    }
    Arrangement arrangement;
    arrangement.Update(std::move(files), order, true);
    const auto fill = [&](const char* name, int place, std::initializer_list<int> inside) {
        const int folder = arrangement.MakeFolder(name, place);
        for (const int game : inside) {
            arrangement.Move({.folder = 0, .game = game}, folder, 1000);
        }
    };
    fill("Role Playing", 2, {3, 9, 12, 14, 17, 18, 19});
    fill("Puzzles", 4, {11, 13});
    fill("Racing", 9, {7});
    fill("To Finish", 10, {15, 16, 20});
    fill("Empty One", 13, {});
    arrangement.SetOrder(arrangement.Grid());
    SaveArrangement(path, arrangement.Write());
}

void Wait(int milliseconds) {
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

void Mouse(QWidget& widget, QEvent::Type type, const QPointF& position) {
    const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons held =
        type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, position, widget.mapToGlobal(position), button, held, Qt::NoModifier);
    QCoreApplication::sendEvent(&widget, &event);
}

/// Takes the tile at one place and holds it at another one.
void Drag(QWidget& widget, const QPointF& from, const QPointF& to, int rest) {
    Wait(300); // Right after a change of the page, clicks do not count
    Mouse(widget, QEvent::MouseButtonPress, from);
    Wait(450);
    for (int i = 1; i <= 8; ++i) {
        Mouse(widget, QEvent::MouseMove, from + (to - from) * i / 8);
        Wait(12);
    }
    Wait(rest);
}

} // Anonymous namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QCommandLineParser parser;
    const auto option = [&parser](const char* name, const char* value) {
        const QCommandLineOption added(QLatin1String(name), {}, QStringLiteral("value"),
                                       QLatin1String(value));
        parser.addOption(added);
        return added;
    };
    const auto themes = option("themes", "white"), size = option("size", "1280x720"),
               rows = option("rows", "3"), count = option("games", "30"),
               pages = option("pages", "games,details,themes"), import = option("import", ""),
               user = option("user", ""), speed = option("speed", "0");
    parser.addPositionalArgument(QStringLiteral("folder"), {});
    parser.process(app);
    if (parser.positionalArguments().isEmpty()) {
        std::puts("Which folder?");
        return 1;
    }
    const QDir folder(parser.positionalArguments().front());
    folder.mkpath(QStringLiteral("."));
    if (!parser.value(user).isEmpty()) {
        FileUtil::SetUserPath(parser.value(user).toStdString() + "/");
    } else {
        FileUtil::SetUserPath(folder.filePath(QStringLiteral("user")).toStdString() + "/");
    }
    if (!parser.value(import).isEmpty()) {
        QElapsedTimer clock;
        clock.start();
        const ImportResult result = ImportThemes(parser.value(import).split(QLatin1Char(',')));
        std::printf("added %zu, there %d, encrypted %d, damaged %d, not written %d "
                    "in %lld ms\n",
                    result.added.size(), result.already_there, result.encrypted, result.damaged,
                    result.not_written, static_cast<long long>(clock.elapsed()));
    }

    QStringList ids = parser.value(themes).split(QLatin1Char(','));
    if (ids.front() == QStringLiteral("all") || ids.front() == QStringLiteral("own")) {
        const bool all = ids.front() == QStringLiteral("all");
        ids.clear();
        for (const ThemeEntry& entry : ListThemes()) {
            if (all || entry.group == ThemeGroup::Yours) {
                ids << entry.id;
            }
        }
    }
    // Nothing is changed in a folder with themes that is only looked at
    const QString config = folder.absoluteFilePath(QStringLiteral("config")) + QLatin1Char('/');
    folder.mkpath(QStringLiteral("config"));
    FileUtil::UpdateUserPath(FileUtil::UserPath::ConfigDir, config.toStdString());
    const std::string arrangement_file = config.toStdString() + "home_screen.json";
    FileUtil::Delete(arrangement_file);
    const QStringList wanted = parser.value(pages).split(QLatin1Char(','));
    const auto wants = [&wanted](const char* page) { return wanted.contains(QLatin1String(page)); };
    const bool with_folders =
        wants("folders") || wants("folder") || wants("empty") || wants("drag") || wants("drop");
    const std::vector<Game> games = MakeGames(parser.value(count).toInt());
    if (with_folders) {
        WriteFolders(arrangement_file, games);
    }

    const QStringList parts = parser.value(size).split(QLatin1Char('x'));
    HomeOptions options;
    options.theme = ids.front();
    options.rows = parser.value(rows).toInt();
    options.sort = with_folders ? SortOrder::Own : SortOrder::Title;
    HomeScreen home(options, [](const Game& game) {
        GameDetails details;
        details.play_time =
            game.program_id % 0x700 == 0 ? QString{} : QStringLiteral("12 h 40 min");
        details.can_recompile = true;
        details.recompiled = game.program_id % 0x200 == 0;
        details.recompiled_before = game.program_id % 0x400 == 0;
        details.recompiled_refused = game.program_id % 0x600 == 0;
        details.can_export = details.recompiled && !details.recompiled_refused;
        details.has_update = true;
        details.has_save_data = true;
        return details;
    });
    home.resize(parts[0].toInt(), parts[1].toInt());
    home.show();
    home.SetGames(games, true);
    if (wanted.contains(QStringLiteral("switch"))) {
        std::vector<Theme> list;
        for (const QString& id : ids) {
            home.SetTheme(id);
            list.push_back(*home.CurrentTheme());
        }
        for (const QString& line : CheckSwitching(list)) {
            std::printf("%s\n", line.toUtf8().constData());
        }
    }
    for (const QString& id : ids) {
        home.SetTheme(id);
        home.Settle();
        const QString name = QString(id).replace(QLatin1Char('/'), QLatin1Char('_'));
        const auto save = [&](const char* page) {
            home.Settle();
            const QString file =
                folder.filePath(QStringLiteral("%1-%2.png").arg(name, QLatin1String(page)));
            home.grab().save(file);
            std::printf("%s\n", file.toUtf8().constData());
        };
        const auto press = [&home](int key) {
            QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier);
            QCoreApplication::sendEvent(&home, &down);
        };
        if (wants("games")) {
            if (parser.value(count).toInt() > 8) {
                home.OpenGame(QStringLiteral("/games/4.cci"));
                home.Settle();
                press(Qt::Key_Escape);
            }
            save("games");
        }
        if (parser.value(speed).toInt() > 0) {
            home.Settle();
            QElapsedTimer clock;
            clock.start();
            const int frames = parser.value(speed).toInt();
            for (int i = 0; i < frames; ++i) {
                home.repaint();
            }
            std::printf("%.2f ms for a picture\n",
                        static_cast<double>(clock.nsecsElapsed()) / 1e6 / frames);
        }
        const auto tile = [&home](const char* title) {
            return home.TileOf(QString::fromUtf8(title));
        };
        const auto in_sight = [&home](const QRectF& area) {
            return !area.isEmpty() && home.rect().contains(area.center().toPoint());
        };
        const auto show = [&](const char* title) {
            press(Qt::Key_Home);
            home.Settle();
            for (int i = 0; i < 100 && !in_sight(tile(title)); ++i) {
                press(Qt::Key_Right);
                home.Settle();
            }
            return tile(title);
        };
        // The game to drag to `target`: this one if it can be seen, otherwise one
        // that is near
        const auto game_for = [&](const char* title, const QRectF& target) {
            QRectF best = tile(title);
            double way = in_sight(best) ? 0 : 1e9;
            for (const Game& game : games) {
                const QRectF area = home.TileOf(game.title);
                const double length = (area.center() - target.center()).manhattanLength();
                if (in_sight(area) && length > 1 && length < way) {
                    best = area;
                    way = length;
                }
            }
            return best.center();
        };
        const auto open = [&](const char* title) {
            const QPointF place = show(title).center();
            Wait(300);
            Mouse(home, QEvent::MouseButtonPress, place);
            Mouse(home, QEvent::MouseButtonRelease, place);
            home.Settle();
        };
        const auto put_back = [&] {
            press(Qt::Key_Escape);
            Mouse(home, QEvent::MouseButtonRelease, {});
            home.Settle();
        };
        if (wants("folders")) {
            show("Role Playing");
            save("folders");
        }
        if (wants("folder")) {
            open("Role Playing");
            save("folder");
            press(Qt::Key_Escape);
            home.Settle();
        }
        if (wants("empty")) {
            open("Empty One");
            save("empty");
            press(Qt::Key_Escape);
            home.Settle();
        }
        if (wants("drag")) {
            const QRectF to = show("Little Lantern");
            Drag(home, game_for("Paper Kingdom", to),
                 to.topLeft() + QPointF(to.width() * 0.1, to.height() * 0.6), 400);
            save("drag");
            put_back();
        }
        if (wants("drop")) {
            QRectF to = show("Puzzles");
            Drag(home, game_for("Paper Kingdom", to), to.center(), 300);
            save("drop-folder");
            put_back();
            to = show("Little Lantern"); // Beside another game, also in a grid with one row
            Drag(home, game_for("Paper Kingdom", to), to.center(), 600);
            save("drop-game");
            put_back();
            open("Role Playing");
            to = tile("Moss & Marble");
            Drag(home, to.center(), to.topLeft() + QPointF(180, -46) * (to.left() / 48), 300);
            save("drop-out");
            put_back();
            press(Qt::Key_Escape);
            home.Settle();
        }
        if (wants("details")) {
            home.OpenGame(QStringLiteral("/games/0.cci"));
            save("details");
            press(Qt::Key_Escape);
            home.Settle();
        }
        if (wants("themes")) {
            home.OpenThemes();
            save("themes");
            press(Qt::Key_Escape);
            home.Settle();
        }
        if (wants("miis")) {
            UseStyle(*home.CurrentTheme());
            const QString file = folder.filePath(name + QStringLiteral("-miis.png"));
            PaintMiis(home.grab(), 11).save(file);
            std::printf("%s\n", file.toUtf8().constData());
        }
        if (wanted.contains(QStringLiteral("controls"))) {
            QElapsedTimer clock;
            clock.start();
            UseStyle(*home.CurrentTheme());
            const double used = static_cast<double>(clock.nsecsElapsed()) / 1e6;
            const QString file = folder.filePath(name + QStringLiteral("-controls.png"));
            PaintControls().save(file);
            std::printf("%s (%.1f ms to change the style)\n", file.toUtf8().constData(), used);
            for (const QString& line : CheckLook(CurrentStyle()->GetLook())) {
                std::printf("  %s\n", line.toUtf8().constData());
            }
        }
    }
    return 0;
}
