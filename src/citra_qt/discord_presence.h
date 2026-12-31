// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QByteArray>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QTimer>
#include "common/common_types.h"

class QJsonObject;

/**
 * Shows the game in the player's Discord status ("Rich Presence"). It talks to the Discord app on
 * this computer over the app's local connection, never to a server. If Discord does not run, it
 * looks again now and then.
 */
class DiscordPresence : public QObject {
    Q_OBJECT

public:
    explicit DiscordPresence(QObject* parent);
    ~DiscordPresence() override;

    /// Discord only shows applications that have an ID there. Without ours, nothing happens.
    static bool IsAvailable();

    void SetEnabled(bool enabled);

    void StartGame(const QString& name);
    /// Whether the game runs on its recompiled code, which can change while it runs
    void SetRecompiled(bool recompiled);
    void EndGame();

private:
    enum class Operation : u32 { Handshake, Frame, Close, Ping, Pong };

    void TryNextPlace();
    void OnReadyRead();
    void Handle(Operation operation, const QByteArray& message);
    void Send(Operation operation, const QByteArray& message);
    void Send(Operation operation, const QJsonObject& message);
    void SendActivity();
    /// Ends the connection and looks for Discord again later
    void LoseConnection();

    QLocalSocket socket;
    QTimer retry_timer;
    QTimer send_timer; ///< Discord takes five changes in 20 seconds
    QByteArray received;
    int next_place = 0;
    bool is_enabled = false;
    bool is_ready = false;

    bool has_game = false;
    bool is_recompiled = false;
    QString game;
    s64 start_time = 0; ///< In seconds since 1970
};
