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

#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "server/ConsoleCommands.h"

namespace Web {

void addConsoleRoutes(Router& router, Services& services)
{
    router.get("/api/servers/:server/console", [&services](const CallPtr& call) {
        auto& feed = services.consoles[call->server->id()];
        if (!feed) {
            feed = new ConsoleFeed(call->server);
        }
        constexpr int maxLines = 3000;
        bool known = false;
        const auto since = call->parameter("since").toLongLong(&known);
        call->ok(feed->read(call->parameter("epoch").toInt(), known ? since : -1, maxLines, call->hidesSecrets()));
    });

    router.post("/api/servers/:server/console", [](const CallPtr& call) {
        const auto command = call->body["command"].toString();
        // each line would be a command of its own
        if (command.contains('\n') || command.contains('\r') || command.size() > 32767) {
            call->fail(400, tr("Commands have only one line."));
        } else if (!Server::sendConsoleCommand(*call->server, command, call->user)) {
            call->fail(409, tr("The command couldn't be sent because the server isn't running."));
        } else {
            call->ok();
        }
    });

    router.post("/api/servers/:server/console/clear", [](const CallPtr& call) {
        if (auto* task = call->server->getLaunchTask()) {
            task->getLogModel()->clear();
        }
        call->ok();
    });

    // for the input line, so only for those who may use it: old commands can have passwords in them
    router.get(
        "/api/servers/:server/console/commands",
        [](const CallPtr& call) {
            call->ok({ { "commands", QJsonArray::fromStringList(Server::consoleCommands(*call->server)) },
                       { "arguments", QJsonArray::fromStringList(Server::commandArguments(*call->server)) },
                       { "history", QJsonArray::fromStringList(Server::consoleHistory(*call->server)) } });
        },
        Role::Write);
}

}  // namespace Web
