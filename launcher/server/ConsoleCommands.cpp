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

#include "ConsoleCommands.h"

#include <QJsonArray>
#include <QJsonDocument>

#include "ServerInstance.h"
#include "settings/SettingsObject.h"

namespace Server {

namespace {
// commands of the Java server, plus the most used ones of popular server software
const QStringList s_javaCommands = {
    "advancement", "attribute", "ban",        "ban-ip",   "banlist",     "bossbar",        "clear",       "clone",
    "damage",      "data",      "datapack",   "debug",    "defaultgamemode", "deop",       "difficulty",  "effect",
    "enchant",     "execute",   "experience", "fill",     "fillbiome",   "forceload",      "function",    "gamemode",
    "gamerule",    "give",      "help",       "item",     "jfr",         "kick",           "kill",        "list",
    "locate",      "loot",      "me",         "msg",      "op",          "pardon",         "pardon-ip",   "particle",
    "perf",        "place",     "playsound",  "random",   "recipe",      "reload",         "ride",        "save-all",
    "save-off",    "save-on",   "say",        "schedule", "scoreboard",  "seed",           "setblock",    "setidletimeout",
    "setworldspawn", "spawnpoint", "spectate", "spreadplayers", "stop",  "stopsound",      "summon",      "tag",
    "team",        "teammsg",   "teleport",   "tell",     "tellraw",     "tick",           "time",        "title",
    "tm",          "tp",        "transfer",   "trigger",  "w",           "weather",        "whitelist",   "worldborder",
    "xp",
};
const QStringList s_pluginServerCommands = { "plugins", "pl", "version", "ver", "tps", "mspt", "timings", "restart" };
const QStringList s_velocityCommands = { "velocity", "server", "glist", "send", "shutdown", "end", "callback" };
const QStringList s_bedrockCommands = {
    "allowlist", "changesetting", "clear",    "clearspawnpoint", "clone",    "damage",  "deop",     "difficulty",
    "effect",    "enchant",       "execute",  "fill",            "gamemode", "gamerule", "give",    "kick",
    "kill",      "list",          "locate",   "me",              "msg",      "op",      "permission", "playsound",
    "reload",    "save",          "say",      "scoreboard",      "setblock", "setmaxplayers", "setworldspawn",
    "spawnpoint", "stop",         "summon",   "tag",             "teleport", "tell",    "tellraw",  "time",
    "title",     "tp",            "transfer", "weather",         "xp",
};
}  // namespace

QStringList consoleCommands(const ServerInstance& server)
{
    const auto type = server.serverType();
    if (type == Type::Bedrock) {
        return s_bedrockCommands;
    }
    if (type == Type::Velocity) {
        return s_velocityCommands;
    }
    QStringList commands = s_javaCommands;
    switch (server.typeInfo().content) {
        case Content::Plugins:
            commands << s_pluginServerCommands;
            break;
        case Content::Mods:
            if (type == Type::Forge) {
                commands << "forge";
            } else if (type == Type::NeoForge) {
                commands << "neoforge";
            }
            break;
        case Content::None:
            break;
    }
    return commands;
}

QStringList commandArguments(const ServerInstance& server)
{
    auto arguments = server.onlinePlayers();
    if (isJava(server.serverType()) && !server.typeInfo().proxy) {
        arguments << "@a" << "@e" << "@p" << "@r" << "@s";
    }
    return arguments;
}

QStringList consoleHistory(ServerInstance& server)
{
    QStringList history;
    for (const auto& entry : QJsonDocument::fromJson(server.settings()->get("ConsoleHistory").toString().toUtf8()).array()) {
        if (entry.isString()) {
            history.append(entry.toString());
        }
    }
    return history;
}

bool sendConsoleCommand(ServerInstance& server, const QString& text, const QString& sender)
{
    auto command = text.trimmed();
    // commands typed into the server console don't take a leading slash
    if (command.startsWith('/')) {
        command = command.mid(1);
    }
    if (command.isEmpty() || !server.sendCommand(command)) {
        return false;
    }
    server.logToConsole(sender.isEmpty() ? "> " + command : QString("%1> %2").arg(sender, command));
    auto history = consoleHistory(server);
    history.removeAll(command);
    history.append(command);
    while (history.size() > 100) {
        history.removeFirst();
    }
    server.settings()->set("ConsoleHistory", QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(history)).toJson(QJsonDocument::Compact)));
    return true;
}

}  // namespace Server
