// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Server Manager - Minecraft Server Manager
 *  Copyright (C) 2026 Prism Server Manager Contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include "PlayerLists.h"

class ServerInstance;

namespace Server {

/// Everything the manager could find out about a player of a server
struct KnownPlayer {
    QString name;
    QString uuid;  //!< empty if nobody knows it
    bool online = false;
    QList<PlayerList> lists;  //!< the player lists they're on
    qint64 playSeconds = -1;
    int sessions = 0;
    QDateTime firstSeen;
    QDateTime lastSeen;
    QString lastIp;
};

/// Everyone the server knows: from its caches, player lists and player files, and from what the manager saw of them
QList<KnownPlayer> knownPlayers(const ServerInstance& server);

/// The UUID of a player, from the known ones or made up like servers in offline mode do. Empty if it isn't known.
QString uuidOfPlayer(const ServerInstance& server, const QList<KnownPlayer>& players, const QString& name);

/// "Operators"
QString playerListTitle(PlayerList list);
QString playerListPath(const ServerInstance& server, PlayerList list);

/// Puts a player on a list of a server that doesn't run. Returns what went wrong, or nothing.
QString addToPlayerList(const ServerInstance& server, PlayerList list, const QString& nameOrIp, const QString& uuid, const QString& reason);
/// Takes players off a list of a server that doesn't run
QString removeFromPlayerList(const ServerInstance& server, PlayerList list, const QStringList& namesOrIps);

}  // namespace Server
