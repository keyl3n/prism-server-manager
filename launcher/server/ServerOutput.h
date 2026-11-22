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

#include <QString>
#include <optional>

/// Recognizes interesting lines in the console output of servers
namespace Server::Output {

struct PlayerEvent {
    enum class Kind { Joined, Left };
    Kind kind;
    QString name;
    QString ip;  //!< only known for "logged in" lines
};

/// Player joins and leaves, from the Java (vanilla, Paper, Forge, ...) and Bedrock log formats.
/// Chat lines are never player events, so players can't fake them.
std::optional<PlayerEvent> parsePlayerEvent(const QString& line);

/// A line of the answer to a TPS query (see tpsCommand)
struct TpsLine {
    double tps = -1;         //!< ticks per second, if the line has it
    double mspt = -1;        //!< milliseconds per tick, if the line has it
    double targetTps = -1;   //!< the tick rate the server aims for (vanilla "tick query")
};

/// Recognizes the lines printed by "tps" (Paper, Spigot, Purpur), "forge tps", "neoforge tps" and "tick query".
std::optional<TpsLine> parseTpsLine(const QString& line);

/// Recognizes the error a server prints for an unknown command
bool isUnknownCommandLine(const QString& line);

}  // namespace Server::Output
