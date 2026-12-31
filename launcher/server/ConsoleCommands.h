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

#include <QStringList>

class ServerInstance;

namespace Server {

/// The commands that the console of a server suggests, without a slash
QStringList consoleCommands(const ServerInstance& server);
/// What it suggests after the command: the players on the server and the selectors for them
QStringList commandArguments(const ServerInstance& server);

/// The last commands that were typed into the console, the newest one last
QStringList consoleHistory(ServerInstance& server);
/// Sends a command like somebody typed it into the console: it is shown there, and remembered. Returns false if the server
/// doesn't run.
bool sendConsoleCommand(ServerInstance& server, const QString& command, const QString& sender = {});

}  // namespace Server
