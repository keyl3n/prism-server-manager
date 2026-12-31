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

#include "KnownPlayers.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include "FileSystem.h"
#include "PlayerData.h"
#include "PlayerHistory.h"
#include "ServerInstance.h"
#include "ServerProperties.h"

namespace Server {

namespace {
QString tr(const char* text)
{
    return QCoreApplication::translate("PlayersPage", text);
}
}  // namespace

QString playerListTitle(PlayerList list)
{
    switch (list) {
        case PlayerList::Operators:
            return tr("Operators");
        case PlayerList::Whitelist:
            return tr("Whitelist");
        case PlayerList::BannedPlayers:
            return tr("Banned Players");
        case PlayerList::BannedIps:
            return tr("Banned IPs");
    }
    return {};
}

QString playerListPath(const ServerInstance& server, PlayerList list)
{
    return FS::PathCombine(server.gameRoot(), playerListFileName(list));
}

QList<KnownPlayer> knownPlayers(const ServerInstance& server)
{
    QHash<QString, KnownPlayer> players;
    auto add = [&players](const QString& name, const QString& uuid) -> KnownPlayer& {
        auto& player = players[name.toLower()];
        if (player.name.isEmpty()) {
            player.name = name;
        }
        if (player.uuid.isEmpty() && !uuid.isEmpty()) {
            player.uuid = uuid.toLower();
        }
        return player;
    };

    // names and UUIDs the server looked up
    QFile cache(FS::PathCombine(server.gameRoot(), "usercache.json"));
    if (cache.open(QIODevice::ReadOnly)) {
        for (const auto& value : QJsonDocument::fromJson(cache.readAll()).array()) {
            const auto object = value.toObject();
            const auto name = object.value("name").toString();
            if (!name.isEmpty()) {
                add(name, object.value("uuid").toString());
            }
        }
    }
    for (const auto list : { PlayerList::Operators, PlayerList::Whitelist, PlayerList::BannedPlayers }) {
        QList<PlayerEntry> entries;
        readPlayerList(playerListPath(server, list), list, entries);
        for (const auto& entry : entries) {
            if (!entry.name.isEmpty()) {
                add(entry.name, entry.uuid).lists << list;
            }
        }
    }
    for (const auto& record : server.playerHistory()->records()) {
        auto& player = add(record.name, {});
        player.firstSeen = record.firstSeen;
        player.lastSeen = record.lastSeen;
        player.lastIp = record.lastIp;
        player.sessions = record.sessions;
        player.playSeconds = record.onlineSeconds > 0 ? record.onlineSeconds : -1;
    }
    for (const auto& name : server.onlinePlayers()) {
        add(name, {}).online = true;
    }

    // offline mode servers make the UUIDs up from the names
    ServerProperties props;
    props.load(server.serverPropertiesPath());
    const bool onlineMode = props.boolValue("online-mode", true);
    for (auto& player : players) {
        if (player.uuid.isEmpty() && !onlineMode) {
            player.uuid = offlinePlayerUuid(player.name);
        }
    }

    // players with a data file nobody named yet
    const auto files = PlayerFiles::of(server.worldDir());
    const QDir playerData(files.dataFolder);
    QSet<QString> knownUuids;
    for (const auto& player : players) {
        knownUuids.insert(player.uuid);
    }
    for (const auto& file : playerData.entryInfoList({ "*.dat" }, QDir::Files)) {
        const auto uuid = file.completeBaseName().toLower();
        if (knownUuids.contains(uuid)) {
            continue;
        }
        auto data = PlayerData::load(file.absoluteFilePath());
        auto name = data ? data->lastKnownName() : QString();
        add(name.isEmpty() ? uuid : name, uuid);
    }

    // the statistics know the play time best, the data files when someone was last there
    const auto statsFolder = files.statsFolder;
    for (auto& player : players) {
        if (player.uuid.isEmpty()) {
            continue;
        }
        if (auto stats = PlayerStats::load(FS::PathCombine(statsFolder, player.uuid + ".json"))) {
            auto seconds = stats->playTimeSeconds();
            if (seconds >= 0) {
                player.playSeconds = seconds;
            }
        }
        if (!player.lastSeen.isValid()) {
            QFileInfo dataFile(playerData.absoluteFilePath(player.uuid + ".dat"));
            if (dataFile.exists()) {
                player.lastSeen = dataFile.lastModified();
            }
        }
    }
    return players.values();
}

QString uuidOfPlayer(const ServerInstance& server, const QList<KnownPlayer>& players, const QString& name)
{
    for (const auto& player : players) {
        if (player.name.compare(name, Qt::CaseInsensitive) == 0 && !player.uuid.isEmpty()) {
            return player.uuid;
        }
    }
    ServerProperties props;
    props.load(server.serverPropertiesPath());
    if (!props.boolValue("online-mode", true)) {
        return offlinePlayerUuid(name);
    }
    return {};
}

QString addToPlayerList(const ServerInstance& server, PlayerList list, const QString& nameOrIp, const QString& uuid, const QString& reason)
{
    // read again, so nothing the server wrote in the meantime is lost
    QList<PlayerEntry> entries;
    QString error;
    if (!readPlayerList(playerListPath(server, list), list, entries, &error)) {
        return tr("Couldn't read %1: %2").arg(playerListFileName(list), error);
    }
    entries.removeIf([&](const PlayerEntry& entry) {
        return entry.key(list).compare(nameOrIp, Qt::CaseInsensitive) == 0 || (!uuid.isEmpty() && entry.uuid == uuid);
    });
    auto entry = makePlayerEntry(list, nameOrIp, uuid, reason);
    if (list == PlayerList::Operators) {
        ServerProperties props;
        props.load(server.serverPropertiesPath());
        entry.level = props.intValue("op-permission-level", 4);
    }
    entries.append(entry);
    if (!writePlayerList(playerListPath(server, list), list, entries)) {
        return tr("Couldn't save %1.").arg(playerListFileName(list));
    }
    return {};
}

QString removeFromPlayerList(const ServerInstance& server, PlayerList list, const QStringList& namesOrIps)
{
    QList<PlayerEntry> entries;
    QString error;
    if (!readPlayerList(playerListPath(server, list), list, entries, &error)) {
        return tr("Couldn't read %1: %2").arg(playerListFileName(list), error);
    }
    entries.removeIf([&](const PlayerEntry& entry) { return namesOrIps.contains(entry.key(list)); });
    if (!writePlayerList(playerListPath(server, list), list, entries)) {
        return tr("Couldn't save %1.").arg(playerListFileName(list));
    }
    return {};
}

}  // namespace Server
