// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Draws the home screen with made-up games into PNG files, to look at themes without any game:
//   fusion_launcher_preview <folder> [--themes id,id] [--size 1280x720] [--rows 3] [--games 30]
//                           [--pages games,details,themes] [--ratio 1] [--import file]

#include <array>
#include <cmath>
#include <cstdio>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include "common/file_util.h"
#include "common/logging/backend.h"
#include "fusion/launcher/home_screen.h"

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
        std::printf("added %zu, there %d, encrypted %d, damaged %d, not written %d in %lld ms\n",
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
    const QStringList parts = parser.value(size).split(QLatin1Char('x'));
    HomeOptions options;
    options.theme = ids.front();
    options.rows = parser.value(rows).toInt();
    HomeScreen home(options, [](const Game& game) {
        GameDetails details;
        details.play_time =
            game.program_id % 0x700 == 0 ? QString{} : QStringLiteral("12 h 40 min");
        details.can_recompile = true;
        details.recompiled = game.program_id % 0x200 == 0;
        details.has_update = true;
        details.has_save_data = true;
        return details;
    });
    home.resize(parts[0].toInt(), parts[1].toInt());
    home.show();
    home.SetGames(MakeGames(parser.value(count).toInt()), true);
    const QStringList wanted = parser.value(pages).split(QLatin1Char(','));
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
        if (wanted.contains(QStringLiteral("games"))) {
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
        if (wanted.contains(QStringLiteral("details"))) {
            home.OpenGame(QStringLiteral("/games/0.cci"));
            save("details");
            press(Qt::Key_Escape);
            home.Settle();
        }
        if (wanted.contains(QStringLiteral("themes"))) {
            home.OpenThemes();
            save("themes");
            press(Qt::Key_Escape);
            home.Settle();
        }
    }
    return 0;
}
