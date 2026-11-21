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
#include <QJsonObject>
#include <QList>
#include <QString>

#include <cstdint>

namespace Server {

/// The player lists a Java server keeps next to server.properties
enum class PlayerList : std::uint8_t {
    Operators,      //!< ops.json
    Whitelist,      //!< whitelist.json
    BannedPlayers,  //!< banned-players.json
    BannedIps,      //!< banned-ips.json
};

/// One entry of a player list. Fields a list doesn't use stay empty.
struct PlayerEntry {
    QString name;
    QString uuid;  //!< with dashes
    QString ip;    //!< banned IPs only
    int level = 4;  //!< operators only
    bool bypassesPlayerLimit = false;  //!< operators only
    QString created;
    QString source;
    QString expires;
    QString reason;
    QJsonObject extra;  //!< fields this model doesn't know about, kept when saving

    /// The name, or the IP for banned IPs
    QString key(PlayerList list) const { return list == PlayerList::BannedIps ? ip : name; }
};

QString playerListFileName(PlayerList list);

/// Reads a player list file. A missing file is an empty list; returns false if the file is broken.
bool readPlayerList(const QString& path, PlayerList list, QList<PlayerEntry>& entries, QString* error = nullptr);
bool writePlayerList(const QString& path, PlayerList list, const QList<PlayerEntry>& entries);
QList<PlayerEntry> parsePlayerList(const QByteArray& data, PlayerList list, bool* ok = nullptr);
QByteArray serializePlayerList(PlayerList list, const QList<PlayerEntry>& entries);

/// New entry for a list, with the defaults the server would use
PlayerEntry makePlayerEntry(PlayerList list, const QString& nameOrIp, const QString& uuid, const QString& reason = {});
/// Timestamp format of the ban lists, e.g. "2024-05-01 10:00:00 +0000"
QString banTimestamp(const QDateTime& time);

/// The UUID an offline mode (online-mode=false) server gives a player name
QString offlinePlayerUuid(const QString& name);
/// Adds the dashes to a 32 digit UUID as returned by the Mojang API
QString formatUuid(const QString& uuid);

bool isValidPlayerName(const QString& name);
bool isValidIp(const QString& ip);

/// Console command that adds a player (or IP) to a list
QString addCommand(PlayerList list, const QString& nameOrIp, const QString& reason = {});
/// Console command that removes a player (or IP) from a list
QString removeCommand(PlayerList list, const QString& nameOrIp);

}  // namespace Server
