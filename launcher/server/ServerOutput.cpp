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

#include "ServerOutput.h"

#include <QRegularExpression>

namespace Server::Output {

namespace {
// numbers are formatted with the locale of the server, so they may use a decimal comma
double number(const QString& text)
{
    auto copy = text;
    copy.replace(',', '.');
    return copy.toDouble();
}

QString ipFromAddress(QString address)
{
    // "/127.0.0.1:51093" or "/[0:0:0:0:0:0:0:1]:51093"
    if (address.startsWith('/')) {
        address = address.mid(1);
    }
    auto colon = address.lastIndexOf(':');
    if (colon > 0) {
        address = address.left(colon);
    }
    if (address.startsWith('[') && address.endsWith(']')) {
        address = address.mid(1, address.size() - 2);
    }
    return address;
}
}  // namespace

std::optional<PlayerEvent> parsePlayerEvent(const QString& line)
{
    // newer versions log broadcasts as "]: System chat: Steve joined the game"
    static const QRegularExpression s_joined(R"(\]: (?:System chat: )?([A-Za-z0-9_.]{1,16}) joined the game\s*$)");
    static const QRegularExpression s_left(R"(\]: (?:System chat: )?([A-Za-z0-9_.]{1,16}) left the game\s*$)");
    // "]: Steve[/127.0.0.1:51093] logged in with entity id 1 at (...)" and "]: Steve lost connection: Disconnected"
    // are printed by every Java server, even when the join/leave broadcast is changed or hidden by a plugin
    // (IPv6 addresses come in brackets of their own: "Steve[/[0:0:0:0:0:0:0:1]:51093]")
    static const QRegularExpression s_loggedIn(R"(\]: ([A-Za-z0-9_.]{1,16})\[(.*?)\] logged in with entity id )");
    static const QRegularExpression s_lostConnection(R"(\]: ([A-Za-z0-9_.]{1,16}) lost connection: )");
    static const QRegularExpression s_bedrockJoined(R"(Player connected: (.+?), xuid)");
    static const QRegularExpression s_bedrockLeft(R"(Player disconnected: (.+?), xuid)");

    if (line.contains('<')) {
        // chat message, don't let players fake join/leave messages
        return std::nullopt;
    }
    if (auto match = s_loggedIn.match(line); match.hasMatch()) {
        return PlayerEvent{ PlayerEvent::Kind::Joined, match.captured(1), ipFromAddress(match.captured(2)) };
    }
    if (auto match = s_joined.match(line); match.hasMatch()) {
        return PlayerEvent{ PlayerEvent::Kind::Joined, match.captured(1), {} };
    }
    if (auto match = s_left.match(line); match.hasMatch()) {
        return PlayerEvent{ PlayerEvent::Kind::Left, match.captured(1), {} };
    }
    if (auto match = s_lostConnection.match(line); match.hasMatch()) {
        return PlayerEvent{ PlayerEvent::Kind::Left, match.captured(1), {} };
    }
    if (auto match = s_bedrockJoined.match(line); match.hasMatch()) {
        return PlayerEvent{ PlayerEvent::Kind::Joined, match.captured(1), {} };
    }
    if (auto match = s_bedrockLeft.match(line); match.hasMatch()) {
        return PlayerEvent{ PlayerEvent::Kind::Left, match.captured(1), {} };
    }
    return std::nullopt;
}

std::optional<TpsLine> parseTpsLine(const QString& line)
{
    static const QString s_number = R"((\d+(?:[.,]\d+)?))";
    // Paper, Spigot, Purpur: "TPS from last 1m, 5m, 15m: 20.0, 20.0, 20.0" (capped values are marked with *)
    static const QRegularExpression s_bukkit("TPS from last [^:]*:\\s*\\*?" + s_number);
    // Forge: "Overall: Mean tick time: 0.519 ms. Mean TPS: 20.000", the same for every dimension
    static const QRegularExpression s_forge("Mean tick time: " + s_number + " ms\\. Mean TPS: " + s_number);
    // NeoForge: "Overall: 20.000 TPS (0.519 ms/tick)", the same for every dimension
    static const QRegularExpression s_neoForge(s_number + " TPS \\(" + s_number + " ms/tick\\)");
    // vanilla "tick query" (1.20.3+): the status, "Target tick rate: 20.0 per second.",
    // "Average time per tick: 0.5ms (Target: 50.0ms)" and "Percentiles: P50: ..."
    static const QRegularExpression s_targetRate("Target tick rate: " + s_number + " per second");
    static const QRegularExpression s_averageTick("Average time per tick: " + s_number + " ?ms");
    static const QRegularExpression s_vanillaOther(R"(The game is (running|frozen|sprinting)|Percentiles: P50: )");

    if (auto match = s_bukkit.match(line); match.hasMatch()) {
        TpsLine result;
        result.tps = number(match.captured(1));
        return result;
    }
    if (auto match = s_forge.match(line); match.hasMatch()) {
        TpsLine result;
        if (line.contains("Overall")) {
            result.mspt = number(match.captured(1));
            result.tps = number(match.captured(2));
        }
        return result;
    }
    if (auto match = s_neoForge.match(line); match.hasMatch()) {
        TpsLine result;
        if (line.contains("Overall")) {
            result.tps = number(match.captured(1));
            result.mspt = number(match.captured(2));
        }
        return result;
    }
    if (auto match = s_targetRate.match(line); match.hasMatch()) {
        TpsLine result;
        result.targetTps = number(match.captured(1));
        return result;
    }
    if (auto match = s_averageTick.match(line); match.hasMatch()) {
        TpsLine result;
        result.mspt = number(match.captured(1));
        return result;
    }
    if (s_vanillaOther.match(line).hasMatch()) {
        return TpsLine{};
    }
    return std::nullopt;
}

bool isUnknownCommandLine(const QString& line)
{
    return line.contains("Unknown or incomplete command") || line.contains("Unknown command") || line.trimmed().endsWith("<--[HERE]");
}

}  // namespace Server::Output
