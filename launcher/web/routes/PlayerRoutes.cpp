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

#include "web/Routes.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>

#include "Application.h"
#include "net/ApiDownload.h"
#include "server/KnownPlayers.h"
#include "server/PlayerEditing.h"
#include "server/PlayerHeads.h"
#include "server/PlayerHistory.h"
#include "server/ServerApis.h"
#include "server/ServerProperties.h"
#include "web/Mask.h"
#include "web/Theme.h"

namespace Web {

using Server::PlayerList;

namespace {

const QList<QPair<QString, PlayerList>> s_lists = {
    { "operators", PlayerList::Operators },
    { "whitelist", PlayerList::Whitelist },
    { "banned-players", PlayerList::BannedPlayers },
    { "banned-ips", PlayerList::BannedIps },
};

QString listId(PlayerList list)
{
    for (const auto& [id, known] : s_lists) {
        if (known == list) {
            return id;
        }
    }
    return {};
}

std::optional<PlayerList> listFromId(const QString& id)
{
    for (const auto& [known, list] : s_lists) {
        if (known == id) {
            return list;
        }
    }
    return std::nullopt;
}

bool isRunning(const ServerInstance* server)
{
    return server->serverState() == ServerInstance::ServerState::Running;
}

bool isOnline(const ServerInstance* server, const QString& name)
{
    return isRunning(server) && server->onlinePlayers().contains(name, Qt::CaseInsensitive);
}

QString isoDate(const QDateTime& time)
{
    return time.isValid() ? time.toString(Qt::ISODate) : QString();
}

/// Reading the files of all players takes a while on large servers
const QList<Server::KnownPlayer>& playersOf(ServerInstance* server)
{
    struct Cached {
        QList<Server::KnownPlayer> players;
        QStringList online;
        QElapsedTimer age;
    };
    static QHash<QString, Cached> s_cache;
    auto& cached = s_cache[server->id()];
    if (!cached.age.isValid() || cached.age.elapsed() > 4000 || cached.online != server->onlinePlayers()) {
        cached.players = Server::knownPlayers(*server);
        cached.online = server->onlinePlayers();
        cached.age.start();
    }
    return cached.players;
}

QJsonObject describePlayers(ServerInstance* server, const Call& call)
{
    const auto address = [&call](const QString& ip) { return call.hidesSecrets() && !ip.isEmpty() ? Mask::hidden() : ip; };
    const auto& known = playersOf(server);
    QJsonArray players;
    for (const auto& player : known) {
        QJsonArray lists;
        for (const auto list : player.lists) {
            lists.append(listId(list));
        }
        players.append(QJsonObject{ { "name", player.name },
                                    { "uuid", player.uuid },
                                    { "online", player.online },
                                    { "lists", lists },
                                    { "playSeconds", player.playSeconds },
                                    { "firstSeen", isoDate(player.firstSeen) },
                                    { "lastSeen", isoDate(player.lastSeen) },
                                    { "address", address(player.lastIp) } });
    }
    QJsonArray online;
    for (const auto& name : server->onlinePlayers()) {
        online.append(QJsonObject{ { "name", name }, { "uuid", Server::uuidOfPlayer(*server, known, name) } });
    }
    QJsonObject lists;
    for (const auto& [id, list] : s_lists) {
        QList<Server::PlayerEntry> entries;
        Server::readPlayerList(Server::playerListPath(*server, list), list, entries);
        QJsonArray array;
        for (const auto& entry : entries) {
            array.append(QJsonObject{ { "key", list == PlayerList::BannedIps ? address(entry.ip) : entry.name },
                                      { "uuid", entry.uuid },
                                      { "level", entry.level },
                                      { "reason", call.shown(entry.reason) },
                                      { "created", entry.created },
                                      { "expires", entry.expires } });
        }
        lists[id] = array;
    }
    Server::ServerProperties properties;
    properties.load(server->serverPropertiesPath());
    return { { "players", players },
             { "online", online },
             { "lists", lists },
             { "whitelist", properties.boolValue("white-list", false) },
             { "running", isRunning(server) },
             { "stopped", server->serverState() == ServerInstance::ServerState::Stopped } };
}

/// Sends commands to the running server and answers
void run(const CallPtr& call, const QStringList& commands)
{
    for (const auto& command : commands) {
        if (command.contains('\n') || command.contains('\r')) {
            call->fail(400, tr("Commands have only one line."));
            return;
        }
        if (!call->server->sendCommand(command)) {
            call->fail(409, tr("The command couldn't be sent because the server isn't running."));
            return;
        }
    }
    call->ok();
}

/// Finds out the UUID the server would give a player: the one of their Minecraft account, or a made up one in offline mode
void resolvePlayer(const CallPtr& call, const QString& name, std::function<void(const QString& name, const QString& uuid)> found)
{
    Server::ServerProperties properties;
    properties.load(call->server->serverPropertiesPath());
    if (!properties.boolValue("online-mode", true)) {
        found(name, Server::offlinePlayerUuid(name));
        return;
    }
    NetJob::Ptr job(new NetJob("Look up player", APPLICATION->network()));
    auto [request, response] = Net::ApiDownload::makeByteArray(QUrl(Server::Apis::mojangProfileUrl(name)));
    job->addNetAction(request);
    startRequest(job, [job = job.get(), call, name, response, found = std::move(found)] {
        const auto object = QJsonDocument::fromJson(*response).object();
        const auto uuid = Server::formatUuid(object["id"].toString());
        if (!job->wasSuccessful() || uuid.isEmpty()) {
            call->fail(404, tr("There is no Minecraft account named \"%1\". If the server runs in offline mode, turn off online-mode in the "
                               "server properties first.")
                                .arg(name));
        } else if (call->server) {
            found(object["name"].toString(name), uuid);
        }
    });
}

void addToList(const CallPtr& call, PlayerList list, const QString& name, const QString& reason)
{
    if (list == PlayerList::BannedIps ? !Server::isValidIp(name) : !Server::isValidPlayerName(name)) {
        call->fail(400, list == PlayerList::BannedIps
                            ? tr("\"%1\" is not a valid IP address.").arg(name)
                            : tr("\"%1\" is not a valid player name. Names have 1 to 16 letters, digits or underscores.").arg(name));
        return;
    }
    if (isRunning(call->server)) {
        run(call, { Server::addCommand(list, name, reason) });
        return;
    }
    const auto add = [call, list, reason](const QString& name, const QString& uuid) {
        if (const auto problem = Server::addToPlayerList(*call->server, list, name, uuid, reason); !problem.isEmpty()) {
            call->fail(500, problem);
        } else {
            call->ok();
        }
    };
    if (list == PlayerList::BannedIps) {
        add(name, {});
    } else {
        resolvePlayer(call, name, add);
    }
}

// --- the data of one player ---

/// UUIDs become parts of paths
bool isUuid(const QString& text)
{
    static const QRegularExpression s_uuid("^[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}$");
    return s_uuid.match(text).hasMatch();
}

QJsonArray describeItems(QList<Server::ItemStack> items, bool enderChest)
{
    Server::sortItems(items);
    QJsonArray array;
    for (const auto& item : items) {
        array.append(QJsonObject{ { "slot", item.slot },
                                  { "equipment", item.equipmentSlot },
                                  { "slotName", Server::slotName(item, enderChest) },
                                  { "id", item.id },
                                  { "count", item.count },
                                  { "extra", item.extra } });
    }
    return array;
}

QList<Server::ItemStack> itemsOf(const Server::PlayerData& data, bool enderChest)
{
    return enderChest ? data.items("EnderItems") : data.items("Inventory") + data.equipment();
}

void setItems(Server::PlayerData& data, const QList<Server::ItemStack>& items, bool enderChest)
{
    if (enderChest) {
        data.setItems("EnderItems", items);
        return;
    }
    QList<Server::ItemStack> inventory;
    QList<Server::ItemStack> equipment;
    for (const auto& item : items) {
        (item.equipmentSlot.isEmpty() ? inventory : equipment).append(item);
    }
    data.setItems("Inventory", inventory);
    if (data.usesEquipmentTag()) {
        data.setEquipment(equipment);
    }
}

QJsonObject describeData(const ServerInstance* server, const QString& name, const QString& uuid, const Call& call)
{
    const auto files = Server::PlayerFiles::of(server->worldDir());
    QString error;
    const auto data = Server::PlayerData::load(files.data(uuid), &error);
    QJsonObject answer{ { "name", name }, { "uuid", uuid }, { "online", isOnline(server, name) }, { "loaded", data.has_value() } };
    if (!data) {
        answer["error"] = error;
    } else {
        QJsonArray effects;
        for (const auto& effect : data->effects()) {
            effects.append(QJsonObject{ { "name", Server::readableId(effect.id) },
                                        { "level", effect.amplifier + 1 },
                                        { "seconds", effect.durationTicks < 0 ? -1 : effect.durationTicks / 20 } });
        }
        QJsonArray position;
        for (const auto value : data->position()) {
            position.append(value);
        }
        answer["values"] = QJsonObject{ { "health", data->health() },
                                        { "food", data->foodLevel() },
                                        { "saturation", data->saturation() },
                                        { "canFly", data->canFly() },
                                        { "level", data->xpLevel() },
                                        { "progress", Server::xpPercent(*data) },
                                        { "xpTotal", data->xpTotal() },
                                        { "gameMode", data->gameMode() },
                                        { "position", position },
                                        { "dimension", data->dimension() },
                                        { "spawn", data->spawnPoint() } };
        answer["effects"] = effects;
        answer["inventory"] = describeItems(itemsOf(*data, false), false);
        answer["enderChest"] = describeItems(itemsOf(*data, true), true);
        const auto freeOf = [&data](bool enderChest) {
            QJsonArray slots_;
            for (const auto& slot : Server::freeSlots(itemsOf(*data, enderChest), enderChest, data->usesEquipmentTag())) {
                slots_.append(QJsonObject{ { "slot", slot.slot }, { "equipment", slot.equipmentSlot }, { "name", Server::slotName(slot, enderChest) } });
            }
            return slots_;
        };
        answer["freeInventory"] = freeOf(false);
        answer["freeEnderChest"] = freeOf(true);
    }

    QJsonArray categories;
    if (const auto stats = Server::PlayerStats::load(files.stats(uuid))) {
        const auto all = stats->categories();
        for (auto category = all.begin(); category != all.end(); ++category) {
            QJsonArray entries;
            const auto values = category->toObject();
            for (auto stat = values.begin(); stat != values.end(); ++stat) {
                const auto value = stat->toInteger();
                entries.append(QJsonObject{ { "name", Server::statName(stat.key()) }, { "value", value }, { "meaning", Server::statMeaning(stat.key(), value) } });
            }
            categories.append(QJsonObject{ { "name", Server::readableId(category.key()) }, { "stats", entries } });
        }
    }
    answer["stats"] = categories;
    QJsonArray advancements;
    for (const auto& advancement : Server::completedAdvancements(files.advancements(uuid))) {
        advancements.append(Server::readableId(advancement));
    }
    answer["advancements"] = advancements;

    if (const auto record = server->playerHistory()->record(name)) {
        answer["firstSeen"] = isoDate(record->firstSeen);
        answer["lastSeen"] = isoDate(record->lastSeen);
        answer["sessions"] = record->sessions;
        answer["address"] = call.hidesSecrets() && !record->lastIp.isEmpty() ? Mask::hidden() : record->lastIp;
    }
    return answer;
}

/// The server keeps the data of players in memory, and writes it to the files when it saves
void saveServer(ServerInstance* server, const QObject* context, const std::function<void()>& done)
{
    auto* waiting = new QObject(server);
    const auto finish = [waiting, done] {
        waiting->deleteLater();
        waiting->disconnect();
        done();
    };
    QObject::connect(server, &ServerInstance::serverOutput, waiting, [finish](const QStringList& lines) {
        for (const auto& line : lines) {
            if (line.contains("Saved the game")) {
                finish();
                return;
            }
        }
    });
    auto* timeout = new QTimer(waiting);
    timeout->setSingleShot(true);
    QObject::connect(timeout, &QTimer::timeout, context, finish);
    timeout->start(10000);
    server->sendCommand("save-all");
}

/// Changes the file of a player who isn't on the server
void editFile(const CallPtr& call, const QString& name, const QString& uuid, const std::function<QString(Server::PlayerData&)>& edit)
{
    // the server would overwrite the file when they leave
    if (isOnline(call->server, name)) {
        call->fail(409, tr("%1 is on the server. Reload the page and try again.").arg(name));
        return;
    }
    const auto path = Server::PlayerFiles::of(call->server->worldDir()).data(uuid);
    QString error;
    auto data = Server::PlayerData::load(path, &error);
    if (data) {
        error = edit(*data);
        if (error.isEmpty() && Server::savePlayerData(*data, path, &error)) {
            call->ok();
            return;
        }
    }
    call->fail(500, error.isEmpty() ? tr("The data of the player couldn't be saved.") : error);
}

bool readTarget(const CallPtr& call, QString& name, QString& uuid)
{
    name = call->body["name"].toString();
    uuid = call->body["uuid"].toString().toLower();
    if (!Server::isValidPlayerName(name) || !isUuid(uuid)) {
        call->fail(400, tr("\"%1\" is not a valid player name. Names have 1 to 16 letters, digits or underscores.").arg(name));
        return false;
    }
    return true;
}

QString cleanItemId(const QString& text)
{
    static const QRegularExpression s_id(R"(^[a-z0-9_.\-]+:[a-z0-9_./\-]+$)");
    auto id = text.trimmed().toLower();
    if (!id.contains(':')) {
        id = "minecraft:" + id;
    }
    return s_id.match(id).hasMatch() ? id : QString();
}

}  // namespace

void addPlayerRoutes(Router& router, Services&)
{
    router.get("/api/servers/:server/players", [](const CallPtr& call) { call->ok(describePlayers(call->server, *call)); });

    router.post("/api/servers/:server/players/kick", [](const CallPtr& call) {
        const auto name = call->body["name"].toString();
        const auto reason = call->body["reason"].toString().trimmed();
        if (!Server::isValidPlayerName(name)) {
            call->fail(400, tr("\"%1\" is not a valid player name. Names have 1 to 16 letters, digits or underscores.").arg(name));
            return;
        }
        run(call, { reason.isEmpty() ? "kick " + name : QString("kick %1 %2").arg(name, reason) });
    });

    router.post("/api/servers/:server/players/whitelist", [](const CallPtr& call) {
        const bool enabled = call->body["enabled"].toBool();
        if (isRunning(call->server)) {
            run(call, { enabled ? "whitelist on" : "whitelist off" });
            return;
        }
        Server::ServerProperties properties;
        properties.load(call->server->serverPropertiesPath());
        properties.setValue("white-list", enabled ? "true" : "false");
        if (properties.save(call->server->serverPropertiesPath())) {
            call->ok();
        } else {
            call->fail(500, tr("Couldn't save the server properties."));
        }
    });

    router.post("/api/servers/:server/players/list/:list/add", [](const CallPtr& call) {
        const auto list = listFromId(call->path["list"]);
        if (!list) {
            call->fail(404, tr("There is nothing here."));
            return;
        }
        addToList(call, *list, call->body["name"].toString().trimmed(), call->body["reason"].toString().trimmed());
    });
    router.post("/api/servers/:server/players/list/:list/remove", [](const CallPtr& call) {
        const auto list = listFromId(call->path["list"]);
        QStringList names;
        for (const auto& name : call->body["names"].toArray()) {
            names << name.toString();
        }
        if (!list || names.isEmpty()) {
            call->fail(400, tr("Select somebody first."));
            return;
        }
        if (isRunning(call->server)) {
            QStringList commands;
            for (const auto& name : names) {
                commands << Server::removeCommand(*list, name);
            }
            run(call, commands);
        } else if (const auto problem = Server::removeFromPlayerList(*call->server, *list, names); !problem.isEmpty()) {
            call->fail(500, problem);
        } else {
            call->ok();
        }
    });

    router.get("/api/heads/:uuid", [](const CallPtr& call) {
        const auto uuid = call->path["uuid"].toLower();
        auto* heads = Server::PlayerHeads::instance();
        Response response;
        response.type = "image/png";
        response.body = Theme::toPng(isUuid(uuid) ? heads->head(uuid) : heads->defaultHead(), Theme::iconSize(call->parameter("size").toInt()));
        // it may still be on its way from Mojang
        response.headers.emplaceBack("Cache-Control", "private, max-age=20");
        call->send(response);
    });

    // --- player data ---

    router.get("/api/servers/:server/players/data", [](const CallPtr& call) {
        const auto name = call->parameter("name");
        const auto uuid = call->parameter("uuid").toLower();
        if (!isUuid(uuid)) {
            call->fail(404, tr("The UUID of %1 isn't known yet, so their data can't be found. It is known once they joined the server.").arg(name));
            return;
        }
        const auto answer = [call, name, uuid] {
            if (call->server) {
                call->ok(describeData(call->server, name, uuid, *call));
            } else {
                call->fail(404, tr("This server doesn't exist (any more)."));
            }
        };
        // read-only logins see what the server saved last
        if (isOnline(call->server, name) && call->role != Role::ReadOnly) {
            saveServer(call->server, APPLICATION, answer);
        } else {
            answer();
        }
    });

    router.post("/api/servers/:server/players/data", [](const CallPtr& call) {
        QString name;
        QString uuid;
        if (!readTarget(call, name, uuid)) {
            return;
        }
        static const QRegularExpression s_dimension(R"(^[a-z0-9_.\-]+:[a-z0-9_./\-]+$)");
        const auto values = call->body["values"].toObject();
        Server::PlayerChanges changes;
        changes.level = qBound(0, values["level"].toInt(), 21863);
        changes.progress = qBound(0, values["progress"].toInt(), 99);
        changes.gameMode = qBound(0, values["gameMode"].toInt(), 3);
        changes.x = values["x"].toDouble();
        changes.y = values["y"].toDouble();
        changes.z = values["z"].toDouble();
        changes.dimension = values["dimension"].toString().trimmed();
        if (!s_dimension.match(changes.dimension).hasMatch()) {
            call->fail(400, tr("\"%1\" isn't a dimension.").arg(changes.dimension));
            return;
        }
        if (isOnline(call->server, name)) {
            const auto data = Server::PlayerData::load(Server::PlayerFiles::of(call->server->worldDir()).data(uuid));
            run(call, data ? Server::changeCommands(*data, changes, name) : QStringList());
            return;
        }
        changes.health = qBound(0.0, values["health"].toDouble(20), 1024.0);
        changes.food = qBound(0, values["food"].toInt(20), 20);
        changes.saturation = qBound(0.0, values["saturation"].toDouble(5), 20.0);
        changes.canFly = values["canFly"].toBool();
        editFile(call, name, uuid, [changes](Server::PlayerData& data) {
            Server::applyChanges(data, changes);
            return QString();
        });
    });

    // the buttons of the dialog: heal, feed, kill, clear the effects
    router.post("/api/servers/:server/players/data/action", [](const CallPtr& call) {
        QString name;
        QString uuid;
        if (!readTarget(call, name, uuid)) {
            return;
        }
        const auto action = call->body["action"].toString();
        if (isOnline(call->server, name)) {
            static const QHash<QString, QString> s_commands = { { "heal", "effect give %1 minecraft:instant_health 1 3 true" },
                                                                { "feed", "effect give %1 minecraft:saturation 1 20 true" },
                                                                { "kill", "kill %1" },
                                                                { "clear-effects", "effect clear %1" } };
            if (!s_commands.contains(action)) {
                call->fail(400, tr("There is nothing here."));
                return;
            }
            run(call, { s_commands[action].arg(name) });
        } else if (action == "clear-effects") {
            editFile(call, name, uuid, [](Server::PlayerData& data) {
                data.clearEffects();
                return QString();
            });
        } else {
            call->fail(409, tr("%1 isn't on the server.").arg(name));
        }
    });

    router.post("/api/servers/:server/players/data/items", [](const CallPtr& call) {
        QString name;
        QString uuid;
        if (!readTarget(call, name, uuid)) {
            return;
        }
        const bool enderChest = call->body["enderChest"].toBool();
        const auto action = call->body["action"].toString();
        Server::ItemStack slot;
        slot.slot = call->body["slot"].toInt();
        slot.equipmentSlot = call->body["equipment"].toString();
        const auto id = cleanItemId(call->body["id"].toString());
        const int count = qBound(1, call->body["count"].toInt(1), 99);
        const bool needsId = action == "add" || action == "change";
        if (needsId && id.isEmpty()) {
            call->fail(400, tr("\"%1\" isn't an item.").arg(call->body["id"].toString()));
            return;
        }

        if (isOnline(call->server, name)) {
            const auto version = call->server->gameVersion();
            if (action == "add" && !enderChest) {
                run(call, { QString("give %1 %2 %3").arg(name, id).arg(count) });
            } else if (action == "remove") {
                const auto command = Server::removeItemCommand(version, name, slot, enderChest);
                if (command.isEmpty()) {
                    call->fail(409, tr("This version of Minecraft has no command for that."));
                } else {
                    run(call, { command });
                }
            } else if (action == "clear") {
                run(call, Server::clearItemsCommands(version, name, enderChest));
            } else {
                call->fail(409, tr("That's only possible while the player is offline."));
            }
            return;
        }
        editFile(call, name, uuid, [=](Server::PlayerData& data) -> QString {
            auto items = itemsOf(data, enderChest);
            const auto found = std::ranges::find_if(
                items, [&](const Server::ItemStack& item) { return item.slot == slot.slot && item.equipmentSlot == slot.equipmentSlot; });
            if (action == "clear") {
                items.clear();
            } else if (action == "add") {
                if (found != items.end()) {
                    return tr("There is something else in this slot by now.");
                }
                auto item = slot;
                item.id = id;
                item.count = count;
                items.append(item);
            } else if (found == items.end()) {
                return tr("The item isn't there any more.");
            } else if (action == "remove") {
                items.erase(found);
            } else if (action == "change") {
                found->id = id;
                found->count = count;
            } else {
                return tr("There is nothing here.");
            }
            setItems(data, items, enderChest);
            return {};
        });
    });
}

}  // namespace Web
