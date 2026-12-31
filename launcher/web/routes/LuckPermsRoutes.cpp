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

#include <QJsonArray>

#include "server/LuckPerms.h"

namespace Web {

namespace {

namespace LuckPerms = Server::LuckPerms;

QJsonArray describeNodes(const QList<LuckPerms::Node>& nodes, const Call& call)
{
    QJsonArray array;
    for (const auto& node : nodes) {
        QJsonObject object{ { "type", node.type },
                            { "key", call.shown(node.key) },
                            { "value", node.value },
                            { "context", node.contextText() },
                            { "contextArguments", QJsonArray::fromStringList(node.contextArguments()) },
                            { "expiry", node.expiry } };
        if (node.type == "inheritance") {
            object["group"] = node.group();
        } else if (node.type == "prefix" || node.type == "suffix") {
            object["priority"] = node.priority();
            object["text"] = node.text();
        } else if (node.type == "meta") {
            object["metaKey"] = node.metaKey();
            object["metaValue"] = call.shown(node.metaValue());
        }
        array.append(object);
    }
    return array;
}

QJsonObject describe(const LuckPerms::Manager& manager, const Call& call)
{
    QJsonArray replies;
    for (const auto& reply : manager.replies()) {
        replies.append(call.shown(reply));
    }
    QJsonObject answer{ { "installed", manager.isInstalled() }, { "live", manager.isLive() },        { "refreshing", manager.isRefreshing() },
                        { "command", manager.command() },       { "error", call.shown(manager.error()) }, { "replies", replies },
                        { "updated", manager.updated().isValid() ? manager.updated().toString(Qt::ISODate) : QString() } };
    if (!manager.data()) {
        return answer;
    }
    const auto& data = *manager.data();
    QJsonArray groups;
    for (const auto& group : data.groups) {
        groups.append(QJsonObject{ { "name", group.name },
                                   { "weight", group.weight() },
                                   { "displayName", group.displayName() },
                                   { "nodes", describeNodes(group.nodes, call) } });
    }
    QJsonArray users;
    for (const auto& user : data.users) {
        users.append(QJsonObject{ { "uuid", user.uuid },
                                  { "name", user.username },
                                  { "identifier", user.identifier() },
                                  { "primaryGroup", user.primaryGroup },
                                  { "nodes", describeNodes(user.nodes, call) } });
    }
    QJsonArray tracks;
    for (const auto& track : data.tracks) {
        tracks.append(QJsonObject{ { "name", track.name }, { "groups", QJsonArray::fromStringList(track.groups) } });
    }
    answer["groups"] = groups;
    answer["users"] = users;
    answer["tracks"] = tracks;
    return answer;
}

}  // namespace

void addLuckPermsRoutes(Router& router, Services& services)
{
    router.get("/api/servers/:server/luckperms", [&services](const CallPtr& call) {
        services.watches.watchLuckPerms(call->server);
        call->ok(describe(*call->server->luckPerms(), *call));
    });

    router.post("/api/servers/:server/luckperms/refresh", [](const CallPtr& call) {
        call->server->luckPerms()->refresh();
        call->ok();
    });

    // Lists of arguments, which are quoted here: "[["group", "admin", "permission", "set", "a.b", "true"]]"
    router.post("/api/servers/:server/luckperms/run", [](const CallPtr& call) {
        QStringList commands;
        for (const auto& command : call->body["commands"].toArray()) {
            QStringList arguments;
            for (const auto& argument : command.toArray()) {
                const auto text = argument.toString();
                if (text.contains('\n') || text.contains('\r')) {
                    call->fail(400, tr("Commands have only one line."));
                    return;
                }
                arguments << LuckPerms::argument(text);
            }
            if (!arguments.isEmpty()) {
                commands << arguments.join(' ');
            }
        }
        if (commands.isEmpty()) {
            call->fail(400, tr("There is nothing to change."));
        } else if (!call->server->luckPerms()->run(commands)) {
            call->fail(409, tr("LuckPerms can only be changed while the server runs."));
        } else {
            call->ok();
        }
    });
}

}  // namespace Web
