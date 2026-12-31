// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include <cstring>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QUuid>
#include "citra_qt/discord_presence.h"
#include "common/logging/log.h"
#include "common/swap.h"

using namespace std::chrono_literals;

namespace {

/// Of our application at Discord, a public number
const QString ClientId = QStringLiteral(FUSION3DS_DISCORD_ID);

/// What comes before every message, in little endian
constexpr qsizetype HeaderSize = 8;
constexpr u32 MaxMessageSize = 64 * 1024;

/// Where the Discord app may listen
QStringList Places() {
    QStringList folders;
#ifdef _WIN32
    folders << QString{}; // They are names of pipes
#else
    for (const char* variable : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"}) {
        if (const QString folder = qEnvironmentVariable(variable); !folder.isEmpty()) {
            folders << folder + QLatin1Char('/');
            // Discord from Flatpak and from Snap
            folders << folder + QStringLiteral("/app/com.discordapp.Discord/");
            folders << folder + QStringLiteral("/snap.discord/");
        }
    }
    folders << QStringLiteral("/tmp/");
#endif
    QStringList places;
    for (const QString& folder : folders) {
        for (int i = 0; i < 10; i++) {
            const QString place = folder + QStringLiteral("discord-ipc-%1").arg(i);
#ifndef _WIN32
            if (!QFileInfo::exists(place)) {
                continue;
            }
#endif
            places << place;
        }
    }
    places.removeDuplicates();
    return places;
}

/// Discord takes 2 to 128 letters.
QString Fit(QString text) {
    if (text.size() > 128) {
        text = text.left(125);
        if (text.back().isHighSurrogate()) {
            text.chop(1);
        }
        text += QStringLiteral("...");
    }
    return text.leftJustified(2);
}

} // Anonymous namespace

DiscordPresence::DiscordPresence(QObject* parent) : QObject(parent) {
    retry_timer.setSingleShot(true);
    retry_timer.setInterval(30s);
    send_timer.setSingleShot(true);
    send_timer.setInterval(4s);
    connect(&retry_timer, &QTimer::timeout, this, [this] {
        next_place = 0;
        TryNextPlace();
    });
    connect(&send_timer, &QTimer::timeout, this, &DiscordPresence::SendActivity);
    connect(&socket, &QLocalSocket::connected, this, [this] {
        Send(Operation::Handshake,
             QJsonObject{{QStringLiteral("v"), 1}, {QStringLiteral("client_id"), ClientId}});
    });
    connect(&socket, &QLocalSocket::readyRead, this, &DiscordPresence::OnReadyRead);
    // Not at once, as this can come while the socket still connects
    connect(
        &socket, &QLocalSocket::errorOccurred, this,
        [this] {
            if (is_enabled && !is_ready && !retry_timer.isActive()) {
                TryNextPlace();
            }
        },
        Qt::QueuedConnection);
    connect(
        &socket, &QLocalSocket::disconnected, this,
        [this] {
            if (is_ready) {
                LoseConnection();
            }
        },
        Qt::QueuedConnection);
}

DiscordPresence::~DiscordPresence() {
    socket.disconnect(this);
    socket.abort(); // Discord then takes the game out of the status
}

bool DiscordPresence::IsAvailable() {
    return !ClientId.isEmpty();
}

void DiscordPresence::SetEnabled(bool enabled) {
    enabled = enabled && IsAvailable();
    if (enabled == is_enabled) {
        return;
    }
    is_enabled = enabled;
    is_ready = false;
    received.clear();
    send_timer.stop();
    retry_timer.stop();
    socket.abort();
    if (is_enabled) {
        // The program has enough to do while it starts
        retry_timer.start(3s);
    }
}

void DiscordPresence::StartGame(const QString& name) {
    has_game = true;
    is_recompiled = false;
    game = name.simplified();
    start_time = QDateTime::currentSecsSinceEpoch();
    send_timer.start();
}

void DiscordPresence::SetRecompiled(bool recompiled) {
    if (has_game && recompiled != is_recompiled) {
        is_recompiled = recompiled;
        send_timer.start();
    }
}

void DiscordPresence::EndGame() {
    if (has_game) {
        has_game = false;
        send_timer.start();
    }
}

void DiscordPresence::TryNextPlace() {
    if (!is_enabled || is_ready) {
        return;
    }
    received.clear();
    socket.abort();
    const QStringList places = Places();
    if (next_place >= places.size()) {
        retry_timer.start(30s);
        return;
    }
    socket.connectToServer(places[next_place++]);
}

void DiscordPresence::LoseConnection() {
    is_ready = false;
    received.clear();
    socket.abort();
    retry_timer.start(30s);
}

void DiscordPresence::OnReadyRead() {
    received += socket.readAll();
    while (received.size() >= HeaderSize) {
        u32_le header[2];
        std::memcpy(header, received.constData(), HeaderSize);
        const u32 size = header[1];
        if (size > MaxMessageSize) {
            LOG_WARNING(Frontend, "Discord sent a message of {} bytes", size);
            LoseConnection();
            return;
        }
        if (received.size() < HeaderSize + static_cast<qsizetype>(size)) {
            return;
        }
        const QByteArray message = received.mid(HeaderSize, size);
        received.remove(0, HeaderSize + size);
        Handle(static_cast<Operation>(static_cast<u32>(header[0])), message);
    }
}

void DiscordPresence::Handle(Operation operation, const QByteArray& message) {
    const QJsonObject content = QJsonDocument::fromJson(message).object();
    switch (operation) {
    case Operation::Frame: {
        const QString event = content[QStringLiteral("evt")].toString();
        if (event == QStringLiteral("READY")) {
            LOG_INFO(Frontend, "Connected to Discord");
            is_ready = true;
            SendActivity();
        } else if (event == QStringLiteral("ERROR")) {
            LOG_WARNING(Frontend, "Discord refused the status: {}", message.toStdString());
        }
        return;
    }
    case Operation::Ping:
        Send(Operation::Pong, message);
        return;
    case Operation::Pong:
        return;
    case Operation::Close:
        LOG_WARNING(Frontend, "Discord closed the connection: {}", message.toStdString());
        break;
    default:
        LOG_WARNING(Frontend, "Discord sent something unknown");
        break;
    }
    LoseConnection();
}

void DiscordPresence::Send(Operation operation, const QByteArray& message) {
    const u32_le header[2]{static_cast<u32>(operation), static_cast<u32>(message.size())};
    socket.write(QByteArray{reinterpret_cast<const char*>(header), HeaderSize} + message);
    socket.flush();
}

void DiscordPresence::Send(Operation operation, const QJsonObject& message) {
    Send(operation, QJsonDocument{message}.toJson(QJsonDocument::Compact));
}

void DiscordPresence::SendActivity() {
    send_timer.stop();
    if (!is_ready) {
        return; // It is sent as soon as there is a connection
    }
    // Others see this, so it is in English
    QJsonObject activity{
        {QStringLiteral("details"), !has_game        ? QStringLiteral("Choosing a game")
                                    : game.isEmpty() ? QStringLiteral("Playing a game")
                                                     : Fit(game)},
        {QStringLiteral("assets"),
         QJsonObject{{QStringLiteral("large_image"), QStringLiteral("logo")},
                     {QStringLiteral("large_text"), QStringLiteral("fusion3ds.app")}}},
        {QStringLiteral("buttons"),
         QJsonArray{QJsonObject{{QStringLiteral("label"), QStringLiteral("Get Fusion3DS")},
                                {QStringLiteral("url"), QStringLiteral("https://fusion3ds.app")}}}},
        {QStringLiteral("instance"), false},
    };
    if (has_game) {
        activity[QStringLiteral("timestamps")] =
            QJsonObject{{QStringLiteral("start"), static_cast<qint64>(start_time)}};
        if (is_recompiled) {
            activity[QStringLiteral("state")] = QStringLiteral("Recompiled");
        }
    }
    Send(Operation::Frame,
         QJsonObject{{QStringLiteral("cmd"), QStringLiteral("SET_ACTIVITY")},
                     {QStringLiteral("nonce"), QUuid::createUuid().toString(QUuid::WithoutBraces)},
                     {QStringLiteral("args"),
                      QJsonObject{{QStringLiteral("pid"), QCoreApplication::applicationPid()},
                                  {QStringLiteral("activity"), activity}}}});
}
