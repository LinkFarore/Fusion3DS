// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <set>
#include <span>
#include <thread>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/polyfill_thread.h"
#include "fusion/launcher/theme.h"
#include "fusion/launcher/wave_file.h"

namespace Fusion::Launcher {

namespace {

constexpr int TILE_SIZE = 576;   // Of the picture of a tile
constexpr int TILE_MARGIN = 24;  // Around its frame, for a shadow
constexpr int BIG_HEIGHT = 1440; // Of a background made from a small one
constexpr int PREVIEW_HEIGHT = 480;

struct BuiltIn {
    const char* id;
    const char* name;
    ThemeGroup group;
};

constexpr std::array BUILT_INS{
    BuiltIn{"red", QT_TRANSLATE_NOOP("HomeScreen", "Red"), ThemeGroup::Colors},
    BuiltIn{"orange", QT_TRANSLATE_NOOP("HomeScreen", "Orange"), ThemeGroup::Colors},
    BuiltIn{"yellow", QT_TRANSLATE_NOOP("HomeScreen", "Yellow"), ThemeGroup::Colors},
    BuiltIn{"green", QT_TRANSLATE_NOOP("HomeScreen", "Green"), ThemeGroup::Colors},
    BuiltIn{"blue", QT_TRANSLATE_NOOP("HomeScreen", "Blue"), ThemeGroup::Colors},
    BuiltIn{"violet", QT_TRANSLATE_NOOP("HomeScreen", "Violet"), ThemeGroup::Colors},
    BuiltIn{"pink", QT_TRANSLATE_NOOP("HomeScreen", "Pink"), ThemeGroup::Colors},
    BuiltIn{"white", QT_TRANSLATE_NOOP("HomeScreen", "White"), ThemeGroup::Colors},
    BuiltIn{"grey", QT_TRANSLATE_NOOP("HomeScreen", "Grey"), ThemeGroup::Colors},
    BuiltIn{"black", QT_TRANSLATE_NOOP("HomeScreen", "Black"), ThemeGroup::Colors},
    BuiltIn{"aero", QT_TRANSLATE_NOOP("HomeScreen", "Frutiger Aero"), ThemeGroup::Styles},
    BuiltIn{"vaporwave", QT_TRANSLATE_NOOP("HomeScreen", "Vaporwave"), ThemeGroup::Styles},
    BuiltIn{"wood", QT_TRANSLATE_NOOP("HomeScreen", "Wood"), ThemeGroup::Styles},
    BuiltIn{"stone", QT_TRANSLATE_NOOP("HomeScreen", "Stone"), ThemeGroup::Styles},
    BuiltIn{"cybercore", QT_TRANSLATE_NOOP("HomeScreen", "Cybercore"), ThemeGroup::Styles},
    BuiltIn{"metalheart", QT_TRANSLATE_NOOP("HomeScreen", "Metalheart"), ThemeGroup::Styles},
};

const QString THEME_JSON = QStringLiteral("theme.json"); // A theme in the form of the built-in ones
const QString INFO_JSON = QStringLiteral("info.json");   // Beside a theme of the console
const QString BODY = QStringLiteral("body_LZ.bin");
const QString MUSIC = QStringLiteral("bgm.bcstm");
const QString SMDH = QStringLiteral("info.smdh");
const QString USER_PREFIX = QStringLiteral("user/");

QByteArray ReadFile(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

bool WriteFile(const QString& path, std::span<const u8> data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) &&
           file.write(reinterpret_cast<const char*>(data.data()),
                      static_cast<qint64>(data.size())) == static_cast<qint64>(data.size()) &&
           file.flush();
}

std::span<const u8> Bytes(const QByteArray& data) {
    return {reinterpret_cast<const u8*>(data.constData()), static_cast<std::size_t>(data.size())};
}

// Colours

QColor Mix(const QColor& a, const QColor& b, double t) {
    const auto mix = [t](int x, int y) { return static_cast<int>(std::lround(x + (y - x) * t)); };
    return QColor(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue()),
                  mix(a.alpha(), b.alpha()));
}

QColor WithAlpha(QColor color, int alpha) {
    color.setAlpha(alpha);
    return color;
}

double Luminance(const QColor& color) {
    const auto linear = [](double c) {
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
           0.0722 * linear(color.blueF());
}

double Contrast(const QColor& a, const QColor& b) {
    const double x = Luminance(a), y = Luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

/// The colour, moved towards white or black until it can be read on the background.
QColor Readable(QColor color, const QColor& background, double contrast = 4.5) {
    const QColor goal = Contrast(Qt::white, background) > Contrast(Qt::black, background)
                            ? QColor(Qt::white)
                            : QColor(Qt::black);
    const QColor start = color;
    for (int step = 1; step <= 10 && Contrast(color, background) < contrast; ++step) {
        color = Mix(start, goal, step / 10.0);
    }
    return color;
}

QColor ToQt(const Color& color) {
    return QColor(color.r, color.g, color.b);
}

QColor ParseColor(const QJsonValue& value) {
    const QString text = value.toString();
    bool ok = false;
    const uint number = text.mid(1).toUInt(&ok, 16);
    if (!ok || !text.startsWith(QLatin1Char('#'))) {
        return {};
    }
    if (text.size() == 7) {
        return QColor::fromRgb(number);
    }
    if (text.size() == 9) { // Alpha comes last, unlike in Qt
        return QColor(number >> 24, (number >> 16) & 0xFF, (number >> 8) & 0xFF, number & 0xFF);
    }
    return {};
}

Gradient ParseGradient(const QJsonValue& value) {
    const QJsonArray array = value.toArray();
    return {ParseColor(array.at(0)), ParseColor(array.at(1))};
}

/// Colours a grey picture: each grey value has its place on the ramp.
QImage Tint(QImage picture, const QJsonArray& stops) {
    if (stops.size() < 2 || picture.isNull()) {
        return picture;
    }
    std::array<QRgb, 256> table;
    qsizetype stop = 0;
    for (std::size_t i = 0; i < table.size(); ++i) {
        const double at = static_cast<double>(i) / 255.0;
        while (stop + 2 < stops.size() && at > stops.at(stop + 1).toArray().at(1).toDouble()) {
            ++stop;
        }
        const QJsonArray from = stops.at(stop).toArray(), to = stops.at(stop + 1).toArray();
        const double start = from.at(1).toDouble(), length = to.at(1).toDouble() - start;
        const double t = length <= 0.0 ? 0.0 : std::clamp((at - start) / length, 0.0, 1.0);
        table[i] = Mix(ParseColor(from.at(0)), ParseColor(to.at(0)), t).rgb();
    }
    picture = std::move(picture).convertToFormat(picture.hasAlphaChannel() ? QImage::Format_ARGB32
                                                                           : QImage::Format_RGB32);
    for (int y = 0; y < picture.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(picture.scanLine(y));
        for (int x = 0; x < picture.width(); ++x) {
            line[x] = (line[x] & 0xFF000000) | (table[qGreen(line[x])] & 0x00FFFFFF);
        }
    }
    return picture;
}

QColor Average(const QImage& picture) {
    if (picture.isNull()) {
        return Qt::gray;
    }
    return picture.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .pixelColor(0, 0);
}

// Enlarging

struct FloatPicture {
    int width = 0;
    int height = 0;
    std::vector<float> rgb;

    FloatPicture(int width_, int height_)
        : width{width_}, height{height_},
          rgb(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 3) {}

    float* Row(int y) {
        return rgb.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 3;
    }
    const float* Row(int y) const {
        return rgb.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 3;
    }
};

/// Runs work(first, last) for parts of the rows on a few threads.
template <typename Work>
void ForRows(int rows, std::size_t cost, Work&& work) {
    const int threads =
        cost < 1'000'000
            ? 1
            : static_cast<int>(std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u));
    std::vector<std::jthread> pool;
    for (int i = 1; i < threads; ++i) {
        pool.emplace_back(
            [&work, rows, threads, i] { work(rows * i / threads, rows * (i + 1) / threads); });
    }
    work(0, rows / threads);
}

/// The console stores 5 or 6 bits for each colour. Averages neighbours that differ by no more than
/// such a step or a bit of dither, which gives back soft gradients and leaves outlines alone.
FloatPicture SmoothSteps(const FloatPicture& in) {
    constexpr int RADIUS = 2;
    constexpr float LIMIT = 10.0f;
    FloatPicture out(in.width, in.height);
    ForRows(in.height, in.rgb.size() * 8, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            float* to = out.Row(y);
            for (int x = 0; x < in.width; ++x, to += 3) {
                const float* here = in.Row(y) + x * 3;
                std::array<float, 3> sum{};
                float count = 0;
                for (int v = std::max(0, y - RADIUS); v <= std::min(in.height - 1, y + RADIUS);
                     ++v) {
                    for (int u = std::max(0, x - RADIUS); u <= std::min(in.width - 1, x + RADIUS);
                         ++u) {
                        const float* there = in.Row(v) + u * 3;
                        if (std::abs(there[0] - here[0]) <= LIMIT &&
                            std::abs(there[1] - here[1]) <= LIMIT &&
                            std::abs(there[2] - here[2]) <= LIMIT) {
                            sum[0] += there[0];
                            sum[1] += there[1];
                            sum[2] += there[2];
                            ++count;
                        }
                    }
                }
                for (int c = 0; c < 3; ++c) {
                    to[c] = sum[c] / count;
                }
            }
        }
    });
    return out;
}

/// Where each row or column of the enlarged picture takes its colour from.
struct Weights {
    struct Place {
        std::array<int, 4> from;
        std::array<float, 4> weight;
    };
    std::vector<Place> places;

    Weights(int in, int out) : places(static_cast<std::size_t>(out)) {
        for (int i = 0; i < out; ++i) {
            const double center = (i + 0.5) * in / out - 0.5;
            const int base = static_cast<int>(std::floor(center));
            const float t = static_cast<float>(center - base);
            // Catmull-Rom
            const float t2 = t * t, t3 = t2 * t;
            const std::array weight{-0.5f * t3 + t2 - 0.5f * t, 1.5f * t3 - 2.5f * t2 + 1.0f,
                                    -1.5f * t3 + 2.0f * t2 + 0.5f * t, 0.5f * t3 - 0.5f * t2};
            Place& place = places[static_cast<std::size_t>(i)];
            for (int k = 0; k < 4; ++k) {
                place.from[k] = std::clamp(base - 1 + k, 0, in - 1);
                place.weight[k] = weight[k];
            }
        }
    }
};

// A picture from the console

QImage ToQt(const Picture& picture) {
    if (picture.Empty()) {
        return {};
    }
    return QImage(picture.rgb.data(), static_cast<int>(picture.width),
                  static_cast<int>(picture.height), static_cast<qsizetype>(picture.width) * 3,
                  QImage::Format_RGB888)
        .convertToFormat(QImage::Format_RGB32);
}

QImage EnlargeToHeight(const QImage& picture, int height) {
    return picture.isNull()
               ? picture
               : Enlarge(picture, QSize(picture.width() * height / picture.height(), height), true);
}

/// A background for themes that only give a colour.
QImage PlainBackground(int height, const QColor& top, const QColor& bottom,
                       const QImage& pattern = {}, double opacity = 0) {
    QImage picture(height * 16 / 9, height, QImage::Format_RGB32);
    QPainter painter(&picture);
    QLinearGradient gradient(0, 0, 0, picture.height());
    gradient.setColorAt(0, top);
    gradient.setColorAt(1, bottom);
    painter.fillRect(picture.rect(), gradient);
    if (!pattern.isNull()) {
        painter.setOpacity(std::clamp(opacity, 0.0, 1.0));
        painter.setCompositionMode(QPainter::CompositionMode_SoftLight);
        painter.fillRect(picture.rect(), QBrush(Enlarge(pattern, pattern.size() * 5, true)));
    }
    return picture;
}

void PaintTileShadow(QPainter& painter, const QRectF& frame, double radius) {
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 9));
    for (int i = TILE_MARGIN - 6; i > 0; i -= 2) {
        painter.drawRoundedRect(frame.adjusted(-i, -i + 6, i, i + 5), radius + i, radius + i);
    }
}

/// The frame of a tile from the right half that the console stores.
QImage TileFromHalf(const QImage& half) {
    QImage whole(half.width() * 2, half.height(), QImage::Format_RGB32);
    {
        QPainter painter(&whole);
        painter.drawImage(half.width(), 0, half);
        painter.drawImage(0, 0, half.mirrored(true, false));
    }
    const QRectF frame(TILE_MARGIN, TILE_MARGIN, TILE_SIZE - 2 * TILE_MARGIN,
                       TILE_SIZE - 2 * TILE_MARGIN);
    const double radius = frame.width() * 14 / 72;
    QImage tile(TILE_SIZE, TILE_SIZE, QImage::Format_ARGB32_Premultiplied);
    tile.fill(Qt::transparent);
    QPainter painter(&tile);
    painter.setRenderHint(QPainter::Antialiasing);
    PaintTileShadow(painter, frame, radius);
    QBrush brush(Enlarge(whole, frame.size().toSize(), true));
    brush.setTransform(QTransform::fromTranslate(frame.x(), frame.y()));
    painter.setBrush(brush);
    painter.drawRoundedRect(frame, radius, radius);
    return tile;
}

/// The same for themes that only give its colours.
QImage TileFromColors(const ConsoleTheme::Shaded& colors) {
    const QColor dark = ToQt(colors.dark), main = ToQt(colors.main), light = ToQt(colors.light);
    const QRectF frame(TILE_MARGIN, TILE_MARGIN, TILE_SIZE - 2 * TILE_MARGIN,
                       TILE_SIZE - 2 * TILE_MARGIN);
    const double radius = frame.width() * 14 / 72;
    QImage tile(TILE_SIZE, TILE_SIZE, QImage::Format_ARGB32_Premultiplied);
    tile.fill(Qt::transparent);
    QPainter painter(&tile);
    painter.setRenderHint(QPainter::Antialiasing);
    PaintTileShadow(painter, frame, radius);
    QLinearGradient body(frame.topLeft(), frame.bottomLeft());
    body.setColorAt(0, light);
    body.setColorAt(0.45, Mix(light, main, 0.6));
    body.setColorAt(1, main);
    painter.setPen(QPen(Mix(main, dark, 0.7), 5));
    painter.setBrush(body);
    painter.drawRoundedRect(frame.adjusted(2, 2, -2, -2), radius, radius);
    const QRectF gloss = frame.adjusted(9, 9, -9, -9);
    painter.setPen(QPen(WithAlpha(Mix(light, Qt::white, 0.5), 200), 6));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(gloss, radius - 8, radius - 8);
    const double inset = frame.width() * 10.5 / 72;
    const QRectF hole = frame.adjusted(inset, inset, -inset, -inset);
    QLinearGradient recess(hole.topLeft(), hole.bottomLeft());
    recess.setColorAt(0, Mix(main, dark, 0.75));
    recess.setColorAt(1, Mix(main, dark, 0.35));
    painter.setPen(QPen(WithAlpha(dark, 150), 3));
    painter.setBrush(recess);
    painter.drawRoundedRect(hole, radius * 0.45, radius * 0.45);
    return tile;
}

// Folders. The console has pictures of 74x64 (closed) and 82x64 (open) for them and cuts them out
// in these shapes. Fusion3DS draws its own in the same shapes.

constexpr double FOLDER_STEP = 0.82 / 74; // One of these pixels, as a part of the tile

struct FolderColors {
    QColor dark, main, light;
};

QSizeF FolderSize(bool open) {
    return QSizeF(open ? 82 : 74, 64);
}

/// The side at the back with its tab.
QPainterPath FolderBack(bool open) {
    const double left = open ? 5.5 : 1.5, right = open ? 76.5 : 72.5;
    constexpr double TOP = 1, SHOULDER = 5.5, ROUND = 3;
    QPainterPath path;
    path.moveTo(left, 58);
    path.lineTo(left, TOP + ROUND);
    path.quadTo(left, TOP, left + ROUND, TOP);
    path.lineTo(left + 24, TOP);
    path.cubicTo(left + 28, TOP, left + 28, SHOULDER, left + 32, SHOULDER);
    path.lineTo(right - ROUND, SHOULDER);
    path.quadTo(right, SHOULDER, right, SHOULDER + ROUND);
    path.lineTo(right, 58);
    path.closeSubpath();
    return path;
}

QPainterPath FolderFlap(bool open) {
    QPainterPath path;
    if (!open) {
        path.addRoundedRect(QRectF(1, 9, 72, 54), 4, 4);
        return path;
    }
    // It leans towards the player
    path.moveTo(5, 21.5);
    path.lineTo(77, 21.5);
    path.quadTo(81, 21.5, 80.4, 25.5);
    path.lineTo(76.2, 59.5);
    path.quadTo(75.6, 63, 72, 63);
    path.lineTo(10, 63);
    path.quadTo(6.4, 63, 5.8, 59.5);
    path.lineTo(1.6, 25.5);
    path.quadTo(1, 21.5, 5, 21.5);
    path.closeSubpath();
    return path;
}

/// `art` is a picture from the console. Without one, the colors are used.
QImage FolderPicture(const QImage& tile, bool open, const QImage& art, const FolderColors& colors) {
    const double scale = FOLDER_STEP * TILE_SIZE;
    const QSizeF size = FolderSize(open);
    QImage picture(TILE_SIZE, TILE_SIZE, QImage::Format_ARGB32_Premultiplied);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    // Many tiles have a hole for the icon, and its edge would look out around the folder. A plate
    // in the colors that the frame has above and below it closes it.
    const auto frame = [&tile](double y) {
        const QRect strip(TILE_SIZE * 3 / 8, static_cast<int>(TILE_SIZE * y), TILE_SIZE / 4,
                          TILE_SIZE / 50);
        return Average(tile.copy(strip).convertToFormat(QImage::Format_RGB32));
    };
    QLinearGradient plate(0, TILE_SIZE * 0.12, 0, TILE_SIZE * 0.88);
    plate.setColorAt(0, frame(0.115));
    plate.setColorAt(1, frame(0.875));
    painter.setPen(Qt::NoPen);
    painter.setBrush(plate);
    for (const double more : {0.012, 0.008, 0.004, 0.0}) { // With soft edges
        const double side = 0.374 + more;
        painter.setOpacity(more > 0 ? 0.35 : 1);
        painter.drawRoundedRect(QRectF(TILE_SIZE * (0.5 - side), TILE_SIZE * (0.5 - side),
                                       TILE_SIZE * 2 * side, TILE_SIZE * 2 * side),
                                TILE_SIZE * 0.075, TILE_SIZE * 0.075);
    }
    painter.translate((TILE_SIZE - size.width() * scale) / 2,
                      (TILE_SIZE - size.height() * scale) / 2);
    painter.scale(scale, scale);
    const QPainterPath back = FolderBack(open), flap = FolderFlap(open);

    // A soft shadow on the tile
    const QPainterPath whole = back.united(flap);
    painter.setBrush(Qt::NoBrush);
    for (int i = 1; i <= 7; ++i) {
        painter.setPen(
            QPen(QColor(0, 0, 0, 15), i * 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(whole.translated(0, 0.9));
    }

    if (!art.isNull()) {
        QBrush brush(Enlarge(art, (size * scale).toSize(), true));
        brush.setTransform(QTransform::fromScale(1 / scale, 1 / scale));
        painter.setPen(Qt::NoPen);
        painter.setBrush(brush);
        painter.drawPath(whole);
    } else {
        QLinearGradient behind(0, 0, 0, open ? 24 : 12);
        behind.setColorAt(0, colors.main);
        behind.setColorAt(1, colors.dark);
        painter.setPen(Qt::NoPen);
        painter.setBrush(behind);
        painter.drawPath(back);
        QLinearGradient front(0, flap.boundingRect().top(), 0, 63);
        front.setColorAt(0, colors.light);
        front.setColorAt(0.5, colors.main);
        front.setColorAt(1, Mix(colors.main, colors.dark, 0.35));
        painter.setBrush(front);
        painter.drawPath(flap);
    }
    // Light on the upper edges, and a thin line around everything
    painter.setBrush(Qt::NoBrush);
    if (art.isNull()) {
        painter.save();
        painter.setClipPath(back.subtracted(flap));
        painter.setPen(QPen(QColor(255, 255, 255, 90), 1.6));
        painter.drawPath(back.translated(0, 0.3));
        painter.setClipPath(flap);
        painter.setPen(QPen(QColor(255, 255, 255, 120), 1.6));
        painter.drawPath(flap.translated(0, 0.3));
        painter.restore();
    }
    painter.setPen(QPen(QColor(0, 0, 0, 70), 0.5));
    painter.drawPath(whole);
    if (art.isNull()) {
        painter.setPen(QPen(QColor(0, 0, 0, 40), 0.4));
        painter.drawPath(flap);
    }
    return picture;
}

void MakeFolders(Theme& theme, const FolderColors& colors, const QImage& closed = {},
                 const QImage& open = {}) {
    theme.folder = FolderPicture(theme.tile, false, closed, colors);
    theme.folder_open = FolderPicture(theme.tile, true, open, colors);
}

/// The three from a light and a dark one, or from one alone.
FolderColors FolderFrom(const Gradient& given, const QColor& other) {
    if (given.top.isValid() && given.bottom.isValid()) {
        return {Mix(given.bottom, Qt::black, 0.25), Mix(given.top, given.bottom, 0.5), given.top};
    }
    return {Mix(other, Qt::black, 0.32), other, Mix(other, Qt::white, 0.34)};
}

Theme::Motion ToMotion(ConsoleTheme::BottomFrame frame) {
    switch (frame) {
    case ConsoleTheme::BottomFrame::Scroll:
    case ConsoleTheme::BottomFrame::SlowScroll:
        return Theme::Motion::Pan;
    case ConsoleTheme::BottomFrame::Flip:
        return Theme::Motion::Flip;
    case ConsoleTheme::BottomFrame::Bounce:
        return Theme::Motion::Bounce;
    case ConsoleTheme::BottomFrame::Single:
        break;
    }
    return Theme::Motion::Still;
}

std::shared_ptr<Theme> LoadOwnFormat(const ThemeEntry& entry, Quality quality) {
    QJsonParseError error;
    const QJsonObject json =
        QJsonDocument::fromJson(ReadFile(entry.folder + QLatin1Char('/') + THEME_JSON), &error)
            .object();
    if (error.error != QJsonParseError::NoError) {
        LOG_ERROR(Frontend, "{} of the theme {}, at byte {}: {}", THEME_JSON.toStdString(),
                  entry.id.toStdString(), error.offset, error.errorString().toStdString());
        return nullptr;
    }
    bool complete = true;
    const auto color = [&](const char* key) {
        const QColor value = ParseColor(json.value(QLatin1String(key)));
        if (!value.isValid()) {
            LOG_ERROR(Frontend, "The theme {} has no color {}", entry.id.toStdString(), key);
            complete = false;
        }
        return value;
    };
    const auto gradient = [&](const char* key) {
        const Gradient value = ParseGradient(json.value(QLatin1String(key)));
        if (!value.top.isValid() || !value.bottom.isValid()) {
            LOG_ERROR(Frontend, "The theme {} has no two colors {}", entry.id.toStdString(), key);
            complete = false;
        }
        return value;
    };

    auto theme = std::make_shared<Theme>();
    QString folder = entry.folder;
    if (const QString base = json.value(QLatin1String("base")).toString();
        !base.isEmpty() && !base.contains(QLatin1Char('/')) && !base.contains(QLatin1Char('\\'))) {
        folder = QFileInfo(entry.folder).path() + QLatin1Char('/') + base;
        if (!QFileInfo(folder).isDir()) {
            // One of the player's own that builds on the pictures of the app
            folder = QStringLiteral(":/launcher_themes/") + base;
        }
    }
    const auto picture = [&](const char* file, const char* ramp) {
        return Tint(QImage(folder + QLatin1Char('/') + QLatin1String(file)),
                    json.value(QLatin1String(ramp)).toArray());
    };
    theme->home = picture("home.jpg", "home_ramp");
    theme->details = picture("details.jpg", "details_ramp");
    theme->tile =
        picture("tile.png", "tile_ramp").convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (theme->home.isNull() || theme->details.isNull() || theme->tile.isNull()) {
        LOG_ERROR(Frontend, "Pictures of the theme {} are missing", entry.id.toStdString());
        return nullptr;
    }
    theme->tile_icon = 372.0 / 576.0;
    theme->panel = color("panel");
    theme->panel_border = color("panel_border");
    theme->slot = color("slot");
    theme->bar = theme->title_bar = color("bar");
    theme->bar_text = theme->title_text = color("bar_text");
    theme->text = color("text");
    theme->text_shadow = color("text_shadow");
    theme->cursor = color("cursor");
    theme->cursor_glow = color("cursor_glow");
    theme->button = gradient("button");
    theme->button_text = color("button_text");
    theme->button_border = color("button_border");
    theme->back = gradient("back");
    theme->back_text = color("back_text");
    theme->card = color("card");
    theme->card_text = color("card_text");
    theme->card_muted = color("card_muted");
    theme->accent = color("accent");
    if (!complete) {
        return nullptr;
    }
    // Only for themes that want something else than the accent
    const FolderColors folders =
        FolderFrom(ParseGradient(json.value(QLatin1String("folder"))), theme->accent);
    theme->folder_panel = WithAlpha(Mix(folders.main, theme->panel, 0.4), 130);
    theme->folder_border = WithAlpha(Mix(folders.light, theme->panel_border, 0.5), 190);
    if (quality == Quality::Full) {
        MakeFolders(*theme, folders);
    }
    return theme;
}

SoundStyle ParseStyle(const QString& name) {
    static const std::array<std::pair<QLatin1String, SoundStyle>, 6> names{{
        {QLatin1String("aero"), SoundStyle::Aero},
        {QLatin1String("vaporwave"), SoundStyle::Vaporwave},
        {QLatin1String("wood"), SoundStyle::Wood},
        {QLatin1String("stone"), SoundStyle::Stone},
        {QLatin1String("cybercore"), SoundStyle::Cybercore},
        {QLatin1String("metalheart"), SoundStyle::Metalheart},
    }};
    const auto it = std::ranges::find(names, name, [](const auto& pair) { return pair.first; });
    return it == names.end() ? SoundStyle::Soft : it->second;
}

/// The name of a folder that all systems allow.
QString FolderName(const QString& name) {
    QString folder;
    for (const QChar c : name.simplified()) {
        folder += c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') ||
                          c == QLatin1Char(' ')
                      ? c
                      : QLatin1Char('_');
    }
    folder = folder.left(60).trimmed();
    // Names of devices on Windows
    static const QRegularExpression reserved(QStringLiteral("^(CON|PRN|AUX|NUL|(COM|LPT).)$"),
                                             QRegularExpression::CaseInsensitiveOption);
    if (reserved.match(folder).hasMatch()) {
        folder += QLatin1Char('_');
    }
    return folder.isEmpty() ? QStringLiteral("Theme") : folder;
}

/// `seen` is for the contents of the themes of this import.
void AddPackage(const ThemePackage& package, ImportResult& result, std::set<QByteArray>& seen) {
    if (!ParseThemeBody(package.body)) {
        ++result.damaged;
        return;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const std::vector<u8>* data : {&package.body, &package.music}) {
        hash.addData(QByteArrayView(data->data(), static_cast<qsizetype>(data->size())));
    }
    if (!seen.insert(hash.result()).second) {
        return; // The packed theme often lies beside the same one unpacked
    }
    const QString name = QString::fromStdString(package.name).simplified();
    const QString base = FolderName(name);
    const QDir themes(UserThemeFolder());
    // Others with this name have a number behind it. One before them may be deleted by now.
    const QRegularExpression same_name(
        QStringLiteral("^%1( \\d+)?$").arg(QRegularExpression::escape(base)),
        QRegularExpression::CaseInsensitiveOption);
    for (const QString& other :
         themes.entryList(QDir::Dirs | QDir::NoDotAndDotDot).filter(same_name)) {
        const QByteArray body = ReadFile(themes.filePath(other + QLatin1Char('/') + BODY));
        const QByteArray music = ReadFile(themes.filePath(other + QLatin1Char('/') + MUSIC));
        if (std::ranges::equal(Bytes(body), package.body) &&
            std::ranges::equal(Bytes(music), package.music)) {
            ++result.already_there;
            return;
        }
    }
    QString folder = base;
    for (int i = 2; themes.exists(folder); ++i) {
        folder = QStringLiteral("%1 %2").arg(base).arg(i);
    }
    const QString path = themes.filePath(folder) + QLatin1Char('/');
    const QJsonObject info{
        {QStringLiteral("name"), name},
        {QStringLiteral("author"), QString::fromStdString(package.author).simplified()}};
    const QByteArray info_text = QJsonDocument(info).toJson();
    if (!themes.mkpath(folder) || !WriteFile(path + BODY, package.body) ||
        (!package.music.empty() && !WriteFile(path + MUSIC, package.music)) ||
        (!package.info.empty() && !WriteFile(path + SMDH, package.info)) ||
        !WriteFile(path + INFO_JSON, Bytes(info_text))) {
        LOG_ERROR(Frontend, "Could not write the theme {}", path.toStdString());
        // Half a theme is of no use. The folder is a new one, so nothing else is in it.
        QDir(themes.filePath(folder)).removeRecursively();
        ++result.not_written;
        return;
    }
    result.added.push_back(USER_PREFIX + folder);
}

bool Stopped(const std::atomic_bool* stop) {
    return stop && stop->load(std::memory_order_relaxed);
}

/// Whether the name is one of a file that can have themes inside.
bool IsPacked(const QFileInfo& file) {
    static const QStringList extensions{QStringLiteral("zip"), QStringLiteral("cia"),
                                        QStringLiteral("cci"), QStringLiteral("3ds"),
                                        QStringLiteral("cxi"), QStringLiteral("app")};
    return extensions.contains(file.suffix(), Qt::CaseInsensitive);
}

/// Calls work(file) for the file of a theme at `path`, or for all of them in a folder and in the
/// folders in it, until it returns false. Each is read on its own, so that one damaged file
/// does not get in the way of the others.
template <typename Work>
bool ForThemeFiles(const QString& path, int depth, const std::atomic_bool* stop, Work&& work) {
    if (Stopped(stop)) {
        return false;
    }
    if (!QFileInfo(path).isDir()) {
        return work(path);
    }
    const QDir folder(path);
    // An unpacked theme takes the files beside it along. Others may lie in the same folder.
    // Upper and lower case are the same to the filter.
    for (const QString& name : {BODY, QStringLiteral("BodyCache.bin")}) {
        const QStringList body = folder.entryList({name}, QDir::Files);
        if (!body.isEmpty()) {
            if (!work(folder.filePath(body.front()))) {
                return false;
            }
            break;
        }
    }
    if (depth == 0) {
        return true;
    }
    const auto children =
        folder.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    return std::ranges::all_of(children, [&](const QFileInfo& child) {
        const bool may_hold = child.isDir() || IsPacked(child);
        return !may_hold || ForThemeFiles(child.filePath(), depth - 1, stop, work);
    });
}

constexpr int FOLDERS_DEEP = 6; // Themes/<name>/0/theme.zip on an SD card with its folders

} // Anonymous namespace

QImage Enlarge(const QImage& picture, QSize size, bool smooth_steps) {
    if (picture.isNull() || size.isEmpty()) {
        return {};
    }
    const QImage source = picture.convertToFormat(QImage::Format_RGB32);
    FloatPicture in(source.width(), source.height());
    for (int y = 0; y < in.height; ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(source.constScanLine(y));
        float* to = in.Row(y);
        for (int x = 0; x < in.width; ++x, to += 3) {
            to[0] = static_cast<float>(qRed(line[x]));
            to[1] = static_cast<float>(qGreen(line[x]));
            to[2] = static_cast<float>(qBlue(line[x]));
        }
    }
    if (smooth_steps) {
        in = SmoothSteps(in);
    }

    const Weights across(in.width, size.width()), down(in.height, size.height());
    FloatPicture wide(size.width(), in.height);
    const std::size_t cost =
        static_cast<std::size_t>(size.width()) * static_cast<std::size_t>(size.height());
    ForRows(in.height, cost, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            const float* from = in.Row(y);
            float* to = wide.Row(y);
            for (const auto& place : across.places) {
                for (int c = 0; c < 3; ++c) {
                    float sum = 0;
                    for (int k = 0; k < 4; ++k) {
                        sum += place.weight[k] * from[place.from[k] * 3 + c];
                    }
                    *to++ = sum;
                }
            }
        }
    });

    QImage out(size, QImage::Format_RGB32);
    const int stride = static_cast<int>(out.bytesPerLine());
    uchar* const bits = out.bits(); // Once: it may copy, and the threads must not
    ForRows(size.height(), cost, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            const auto& place = down.places[static_cast<std::size_t>(y)];
            std::array<const float*, 4> rows;
            for (int k = 0; k < 4; ++k) {
                rows[k] = wide.Row(place.from[k]);
            }
            u32 noise = 0x9E3779B9u * static_cast<u32>(y + 1);
            auto* to = reinterpret_cast<QRgb*>(bits + static_cast<qsizetype>(y) * stride);
            for (int x = 0; x < size.width(); ++x) {
                // Rounding by chance hides the steps between two colours
                noise ^= noise << 13;
                noise ^= noise >> 17;
                noise ^= noise << 5;
                const float chance = static_cast<float>(noise >> 8) / 16777216.0f;
                std::array<int, 3> rgb;
                for (int c = 0; c < 3; ++c) {
                    float sum = 0;
                    for (int k = 0; k < 4; ++k) {
                        sum += place.weight[k] * rows[k][x * 3 + c];
                    }
                    rgb[c] = static_cast<int>(std::clamp(sum + chance, 0.0f, 255.0f));
                }
                to[x] = qRgb(rgb[0], rgb[1], rgb[2]);
            }
        }
    });
    return out;
}

QRectF FolderFront(bool open) {
    const auto front = [](bool is_open) {
        const QSizeF size = FolderSize(is_open);
        const QRectF flap = FolderFlap(is_open).boundingRect();
        return QRectF(0.5 + (flap.x() - size.width() / 2) * FOLDER_STEP,
                      0.5 + (flap.y() - size.height() / 2) * FOLDER_STEP,
                      flap.width() * FOLDER_STEP, flap.height() * FOLDER_STEP);
    };
    static const QRectF closed_front = front(false), open_front = front(true);
    return open ? open_front : closed_front;
}

QString UserThemeFolder() {
    return QDir::cleanPath(
        QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::UserDir) + "themes"));
}

std::vector<ThemeEntry> ListThemes() {
    std::vector<ThemeEntry> entries;
    for (const BuiltIn& built_in : BUILT_INS) {
        const QString id = QLatin1String(built_in.id);
        entries.push_back({.id = id,
                           .name = QCoreApplication::translate("HomeScreen", built_in.name),
                           .author = {},
                           .group = built_in.group,
                           .folder = QStringLiteral(":/launcher_themes/") + id});
    }
    const auto folders =
        QDir(UserThemeFolder()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& folder : folders) {
        const QDir dir(folder.filePath());
        ThemeEntry entry{.id = USER_PREFIX + folder.fileName(),
                         .name = folder.fileName(),
                         .author = {},
                         .group = ThemeGroup::Yours,
                         .folder = folder.filePath()};
        const bool own_format = dir.exists(THEME_JSON);
        const bool has_info = dir.exists(INFO_JSON);
        if (!own_format && !dir.exists(BODY)) {
            continue;
        }
        if (own_format || has_info) {
            const QJsonObject info =
                QJsonDocument::fromJson(ReadFile(dir.filePath(own_format ? THEME_JSON : INFO_JSON)))
                    .object();
            entry.name = info.value(QLatin1String("name")).toString(entry.name).simplified();
            entry.author = info.value(QLatin1String("author")).toString().simplified();
        } else {
            // The player has put it there by hand
            const ThemeNames names = ReadThemeNames(folder.filePath().toStdString());
            entry.name = QString::fromStdString(names.name).simplified();
            entry.author = QString::fromStdString(names.author).simplified();
        }
        if (entry.name.isEmpty()) {
            entry.name = folder.fileName();
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::shared_ptr<Theme> MakeTheme(const ConsoleTheme& console, Quality quality) {
    auto theme = std::make_shared<Theme>();
    const bool preview = quality == Quality::Preview;
    const int height = preview ? PREVIEW_HEIGHT : BIG_HEIGHT;

    // What the console shows where a theme leaves something out: light grey, white and teal
    const ConsoleTheme::Cursor cursor = console.cursor.value_or(
        ConsoleTheme::Cursor{{0, 120, 128}, {0, 176, 184}, {120, 232, 232}, {150, 240, 240}});
    const ConsoleTheme::Shaded file = console.file.value_or(
        ConsoleTheme::Shaded{{176, 180, 184}, {232, 234, 236}, {255, 255, 255}, {150, 154, 158}});
    const ConsoleTheme::Shaded folder = console.folder.value_or(
        ConsoleTheme::Shaded{{188, 140, 44}, {240, 200, 104}, {255, 234, 172}, {120, 90, 30}});
    const ConsoleTheme::Shaded inner = console.bottom_inner.value_or(
        ConsoleTheme::Shaded{{196, 200, 206}, {222, 225, 229}, {248, 249, 250}, {170, 174, 180}});
    const ConsoleTheme::Outer outer = console.bottom_outer.value_or(
        ConsoleTheme::Outer{{186, 190, 198}, {214, 217, 222}, {240, 242, 244}});
    const ConsoleTheme::BottomCorner corner =
        console.bottom_corner.value_or(ConsoleTheme::BottomCorner{{200, 203, 208},
                                                                  {240, 241, 243},
                                                                  {255, 255, 255},
                                                                  {150, 154, 160},
                                                                  {70, 76, 84},
                                                                  {110, 116, 124},
                                                                  {70, 76, 84}});
    ConsoleTheme::Button open_default, close_default;
    open_default.dark = {0, 104, 112};
    open_default.main = {0, 160, 168};
    open_default.light = {96, 216, 220};
    open_default.text = {255, 255, 255};
    close_default.dark = {190, 194, 200};
    close_default.main = {228, 230, 233};
    close_default.light = {252, 252, 253};
    close_default.text = {60, 66, 74};
    const ConsoleTheme::Button open = console.open_button.value_or(open_default);
    const ConsoleTheme::Button close = console.close_button.value_or(close_default);
    const ConsoleTheme::Title title = console.title.value_or(
        ConsoleTheme::Title{{250, 250, 250}, {255, 255, 255}, {190, 194, 200}, {50, 56, 64}});

    // The picture of the top screen, because it is larger. That of the bottom screen is only for
    // themes without one.
    const bool use_top = console.top_draw == ConsoleTheme::Draw::Picture && !console.top.Empty();
    const bool use_bottom =
        !use_top && console.bottom_draw == ConsoleTheme::Draw::Picture && !console.bottom.Empty();
    const QImage picture = ToQt(use_top ? console.top : console.bottom);
    if (use_top) {
        theme->home = EnlargeToHeight(picture, height);
        theme->home_motion = console.top_frame != ConsoleTheme::TopFrame::Single &&
                                     picture.width() > picture.height() * 2
                                 ? Theme::Motion::Pan
                                 : Theme::Motion::Still;
    } else if (use_bottom) {
        theme->home = EnlargeToHeight(picture, height);
        theme->home_motion = ToMotion(console.bottom_frame);
        const double shape = static_cast<double>(picture.width()) / picture.height();
        if ((theme->home_motion == Theme::Motion::Pan && shape < 2.0) ||
            (theme->home_motion != Theme::Motion::Pan && shape < 3.0)) {
            theme->home_motion = Theme::Motion::Still;
        }
    } else if (console.top_color) {
        const QColor color = ToQt(console.top_color->color);
        theme->home =
            PlainBackground(height, Mix(color, Qt::white, 0.25), Mix(color, Qt::black, 0.12),
                            ToQt(console.top), console.top_color->pattern_opacity / 255.0);
    } else {
        theme->home = PlainBackground(height, ToQt(outer.light), ToQt(outer.main));
    }
    const bool one_picture =
        theme->home_motion == Theme::Motion::Still || theme->home_motion == Theme::Motion::Pan;
    if (!preview) {
        // The page of a game does not change its picture, as pages do on the bottom screen
        theme->details =
            one_picture ? theme->home
                        : EnlargeToHeight(picture.copy(0, 0, picture.width() / 3, picture.height()),
                                          height);
        theme->details_motion = one_picture ? theme->home_motion : Theme::Motion::Still;
    }

    if (!console.file_large.Empty()) {
        theme->tile = TileFromHalf(ToQt(console.file_large));
    } else {
        theme->tile = TileFromColors(file);
    }
    theme->tile_icon = 48.0 / 72.0 * (TILE_SIZE - 2 * TILE_MARGIN) / TILE_SIZE;

    const QColor behind = Average(use_top || use_bottom ? picture : theme->home);
    theme->panel = WithAlpha(ToQt(inner.main), 70);
    theme->panel_border = WithAlpha(ToQt(inner.light), 130);
    theme->slot = WithAlpha(Mix(ToQt(inner.dark), Qt::black, 0.2), 60);

    const ConsoleTheme::Shaded inside = console.folder_background.value_or(inner);
    theme->folder_panel = WithAlpha(ToQt(inside.main), 130);
    theme->folder_border = WithAlpha(ToQt(inside.light), 190);
    if (!preview) {
        MakeFolders(*theme, {ToQt(folder.dark), ToQt(folder.main), ToQt(folder.light)},
                    ToQt(console.folder_closed), ToQt(console.folder_open));
    }

    const QColor bar = ToQt(corner.main);
    theme->bar = WithAlpha(bar, 235);
    theme->bar_text = Readable(ToQt(corner.icon_main), Mix(behind, bar, 235 / 255.0));

    // Hidden titles: on the console they stand on the top screen, which is not there here
    const bool own_title = console.title && console.title_text != ConsoleTheme::TitleText::Hidden;
    const QColor title_bar = own_title ? ToQt(title.main) : bar;
    theme->title_bar = WithAlpha(title_bar, 235);
    theme->title_text = Readable(own_title ? ToQt(title.text) : theme->bar_text,
                                 Mix(behind, title_bar, 235 / 255.0));

    theme->text = Readable(Qt::white, behind, 3.0);
    theme->text_shadow =
        WithAlpha(Luminance(theme->text) > 0.5 ? QColor(Qt::black) : QColor(Qt::white), 130);

    theme->cursor = ToQt(cursor.main);
    theme->cursor_glow = ToQt(cursor.light);

    const auto button = [](const ConsoleTheme::Button& from, Gradient& to, QColor& text) {
        to = {Mix(ToQt(from.main), ToQt(from.light), 0.35),
              Mix(ToQt(from.main), ToQt(from.dark), 0.3)};
        text = Readable(ToQt(from.text), Mix(to.top, to.bottom, 0.5));
    };
    button(open, theme->button, theme->button_text);
    button(close, theme->back, theme->back_text);
    theme->button_border = WithAlpha(ToQt(open.light), 200);

    const QColor card = own_title ? ToQt(title.main) : ToQt(inner.main);
    const QColor card_seen = Mix(behind, card, 0.9);
    theme->card = WithAlpha(card, 230);
    theme->card_text = Readable(own_title ? ToQt(title.text) : QColor(Qt::black), card_seen, 7.0);
    theme->card_muted = Readable(Mix(theme->card_text, card, 0.35), card_seen);
    theme->accent = Contrast(theme->cursor, card_seen) > 1.6 ? theme->cursor : theme->card_text;

    return theme;
}

std::shared_ptr<const Theme> LoadTheme(const ThemeEntry& entry, Quality quality) {
    std::shared_ptr<Theme> theme;
    if (QFile::exists(entry.folder + QLatin1Char('/') + THEME_JSON)) {
        theme = LoadOwnFormat(entry, quality);
    } else {
        const QByteArray body = ReadFile(entry.folder + QLatin1Char('/') + BODY);
        if (const auto console = ParseThemeBody(Bytes(body))) {
            theme = MakeTheme(*console, quality);
        }
    }
    if (theme) {
        theme->id = entry.id;
        theme->name = entry.name;
    }
    return theme;
}

SoundBank LoadSounds(const ThemeEntry& entry) {
    const QByteArray json = ReadFile(entry.folder + QLatin1Char('/') + THEME_JSON);
    if (!json.isEmpty()) {
        const QJsonObject object = QJsonDocument::fromJson(json).object();
        return MakeSounds(ParseStyle(object.value(QLatin1String("sounds")).toString()),
                          std::clamp(object.value(QLatin1String("key")).toInt(), -6, 6));
    }

    const QByteArray body = ReadFile(entry.folder + QLatin1Char('/') + BODY);
    const auto console = ParseThemeBody(Bytes(body));
    if (!console) {
        return MakeSounds(SoundStyle::Soft);
    }
    SoundBank bank = console->sounds;
    if (console->uses_music) {
        const QByteArray music = ReadFile(entry.folder + QLatin1Char('/') + MUSIC);
        if (auto sound = DecodeWave(Bytes(music))) {
            bank.music = std::make_shared<const Sound>(std::move(*sound));
        }
    }
    // The console plays its own sounds where a theme has none, and so does Fusion3DS
    constexpr std::array NEEDED{Effect::Cursor, Effect::Launch, Effect::Open, Effect::Back};
    const bool gaps = std::ranges::any_of(
        NEEDED, [&bank](Effect effect) { return !bank.effects[static_cast<std::size_t>(effect)]; });
    if (gaps || !bank.music) {
        const SoundBank own = MakeSounds(SoundStyle::Soft);
        for (const Effect effect : NEEDED) {
            const auto i = static_cast<std::size_t>(effect);
            if (!bank.effects[i]) {
                bank.effects[i] = own.effects[i];
                bank.effect_volumes[i] = own.effect_volumes[i];
            }
        }
        if (!bank.music) {
            bank.music = own.music;
            bank.music_volume = own.music_volume;
        }
    }
    return bank;
}

ImportResult ImportThemes(const QStringList& paths, const std::atomic_bool* stop) {
    ImportResult result;
    std::set<QByteArray> seen;
    const auto import = [&](const QString& path) {
        const ThemeFileResult file = OpenThemeFile(path.toStdString());
        for (const ThemePackage& package : file.themes) {
            AddPackage(package, result, seen);
        }
        result.encrypted += file.error == ThemeFileError::Encrypted ? 1 : 0;
        result.damaged += std::max(file.damaged, file.error == ThemeFileError::Damaged ? 1 : 0);
        return true;
    };
    for (const QString& path : paths) {
        ForThemeFiles(path, FOLDERS_DEEP, stop, import);
    }
    return result;
}

bool HoldsTheme(const QString& path, const std::atomic_bool* stop) {
    bool found = false;
    ForThemeFiles(path, FOLDERS_DEEP, stop, [&found](const QString& file) {
        const ThemeFileError error = QFileInfo(file).isDir() || MayHoldTheme(file)
                                         ? OpenThemeFile(file.toStdString()).error
                                         : ThemeFileError::NotATheme;
        found = error == ThemeFileError::None;
        const bool is_game = error == ThemeFileError::NotATheme && IsPacked(QFileInfo(file)) &&
                             !file.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive);
        return !found && !is_game;
    });
    return found;
}

bool HoldsGame(const QString& folder, const std::atomic_bool* stop) {
    const QStringList games{QStringLiteral("*.3ds"),  QStringLiteral("*.cci"),
                            QStringLiteral("*.cxi"),  QStringLiteral("*.app"),
                            QStringLiteral("*.3dsx"), QStringLiteral("*.zcci"),
                            QStringLiteral("*.zcxi"), QStringLiteral("*.z3dsx")};
    QDirIterator it(folder, games, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext() && !Stopped(stop)) {
        const QString file = it.next();
        if (!MayHoldTheme(file) ||
            OpenThemeFile(file.toStdString()).error == ThemeFileError::NotATheme) {
            return true;
        }
    }
    return false;
}

bool MayHoldTheme(const QString& path) {
    const QFileInfo info(path);
    if (IsPacked(info)) {
        return true;
    }
    const QString name = info.fileName();
    return name.compare(BODY, Qt::CaseInsensitive) == 0 ||
           name.compare(QLatin1String("BodyCache.bin"), Qt::CaseInsensitive) == 0;
}

bool DeleteTheme(const ThemeEntry& entry, bool for_good) {
    const QString folder = QDir::cleanPath(entry.folder);
    if (entry.group != ThemeGroup::Yours ||
        QFileInfo(folder).path() != QFileInfo(UserThemeFolder()).filePath()) {
        return false;
    }
    if (!for_good) {
        return QFile::moveToTrash(folder);
    }
    if (const QFileInfo info(folder); info.isSymLink() || info.isJunction()) {
        // Only the link. What it leads to is not in our folder.
        return QDir().rmdir(folder) || QFile::remove(folder);
    }
    return QDir(folder).removeRecursively();
}

} // namespace Fusion::Launcher
