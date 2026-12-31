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

#include "ServerProperties.h"

#include <QCoreApplication>
#include <QFile>
#include <QMap>
#include <QSaveFile>

namespace Server {

namespace {

bool isLineTerminatedByContinuation(const QString& line)
{
    int backslashes = 0;
    for (int i = line.size() - 1; i >= 0 && line[i] == '\\'; --i) {
        ++backslashes;
    }
    return backslashes % 2 == 1;
}

bool isWhitespace(QChar c)
{
    return c == ' ' || c == '\t' || c == '\f';
}

// Splits a logical line into its (still escaped) key and value parts.
void splitEntry(const QString& logical, QString& key, QString& value)
{
    int i = 0;
    const int len = logical.size();
    while (i < len && isWhitespace(logical[i])) {
        ++i;
    }
    int keyStart = i;
    bool escaped = false;
    for (; i < len; ++i) {
        QChar c = logical[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (c == '=' || c == ':' || isWhitespace(c)) {
            break;
        }
    }
    key = logical.mid(keyStart, i - keyStart);
    while (i < len && isWhitespace(logical[i])) {
        ++i;
    }
    if (i < len && (logical[i] == '=' || logical[i] == ':')) {
        ++i;
    }
    while (i < len && isWhitespace(logical[i])) {
        ++i;
    }
    value = logical.mid(i);
}

QString escape(const QString& text, bool isKey)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        QChar c = text[i];
        switch (c.unicode()) {
            case ' ':
                if (i == 0 || isKey) {
                    out += "\\ ";
                } else {
                    out += c;
                }
                break;
            case '\t':
                out += "\\t";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\f':
                out += "\\f";
                break;
            case '=':
            case ':':
            case '#':
            case '!':
            case '\\':
                out += '\\';
                out += c;
                break;
            default:
                if (c.unicode() < 0x20 || c.unicode() > 0x7e) {
                    out += "\\u" + QString("%1").arg(static_cast<uint>(c.unicode()), 4, 16, QChar('0')).toUpper();
                } else {
                    out += c;
                }
        }
    }
    return out;
}

}  // namespace

QString ServerProperties::unescape(const QString& text)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        QChar c = text[i];
        if (c != '\\' || i + 1 >= text.size()) {
            out += c;
            continue;
        }
        QChar next = text[++i];
        switch (next.unicode()) {
            case 't':
                out += '\t';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 'f':
                out += '\f';
                break;
            case 'u': {
                bool ok = false;
                ushort code = 0;
                if (text.size() - (i + 1) >= 4) {
                    code = text.mid(i + 1, 4).toUShort(&ok, 16);
                }
                if (ok) {
                    out += QChar(code);
                    i += 4;
                } else {
                    out += 'u';
                }
                break;
            }
            default:
                out += next;
        }
    }
    return out;
}

QString ServerProperties::escapeKey(const QString& key)
{
    return escape(key, true);
}

QString ServerProperties::escapeValue(const QString& value)
{
    return escape(value, false);
}

ServerProperties ServerProperties::parse(const QByteArray& data)
{
    ServerProperties props;
    // Minecraft writes ISO-8859-1 with \u escapes, but newer versions also read UTF-8. Try UTF-8 first.
    QString text = QString::fromUtf8(data);
    if (text.contains(QChar::ReplacementCharacter)) {
        text = QString::fromLatin1(data);
    }
    text.replace("\r\n", "\n");
    text.replace('\r', '\n');
    QStringList physical = text.split('\n');
    if (!physical.isEmpty() && physical.last().isEmpty()) {
        physical.removeLast();
    }

    for (int i = 0; i < physical.size(); ++i) {
        Line line;
        line.raw = physical[i];
        QString trimmed = physical[i].trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith('#') || trimmed.startsWith('!')) {
            props.m_lines.append(line);
            continue;
        }
        // join continuation lines
        QString logical = physical[i];
        while (isLineTerminatedByContinuation(logical) && i + 1 < physical.size()) {
            logical.chop(1);
            ++i;
            line.raw += "\n" + physical[i];
            QString cont = physical[i];
            int j = 0;
            while (j < cont.size() && isWhitespace(cont[j])) {
                ++j;
            }
            logical += cont.mid(j);
        }
        QString rawKey;
        QString rawValue;
        splitEntry(logical, rawKey, rawValue);
        line.key = unescape(rawKey);
        line.value = unescape(rawValue);
        props.m_lines.append(line);
    }
    return props;
}

QByteArray ServerProperties::serialize() const
{
    QString out;
    for (const auto& line : m_lines) {
        if (line.key.isEmpty() || !line.dirty) {
            out += line.raw;
        } else {
            out += escapeKey(line.key) + "=" + escapeValue(line.value);
        }
        out += '\n';
    }
    return out.toUtf8();
}

bool ServerProperties::load(const QString& path)
{
    m_lines.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    *this = parse(file.readAll());
    return true;
}

bool ServerProperties::save(const QString& path) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(serialize());
    return file.commit();
}

bool ServerProperties::contains(const QString& key) const
{
    for (const auto& line : m_lines) {
        if (line.key == key) {
            return true;
        }
    }
    return false;
}

QString ServerProperties::value(const QString& key, const QString& defaultValue) const
{
    // like java.util.Properties, the last occurrence wins
    for (auto it = m_lines.crbegin(); it != m_lines.crend(); ++it) {
        if (it->key == key) {
            return it->value;
        }
    }
    return defaultValue;
}

int ServerProperties::intValue(const QString& key, int defaultValue) const
{
    bool ok = false;
    int result = value(key).trimmed().toInt(&ok);
    return ok ? result : defaultValue;
}

bool ServerProperties::boolValue(const QString& key, bool defaultValue) const
{
    auto text = value(key).trimmed().toLower();
    if (text == "true") {
        return true;
    }
    if (text == "false") {
        return false;
    }
    return defaultValue;
}

void ServerProperties::setValue(const QString& key, const QString& value)
{
    for (auto it = m_lines.rbegin(); it != m_lines.rend(); ++it) {
        if (it->key == key) {
            if (it->value != value) {
                it->value = value;
                it->dirty = true;
            }
            return;
        }
    }
    Line line;
    line.key = key;
    line.value = value;
    line.dirty = true;
    m_lines.append(line);
}

void ServerProperties::remove(const QString& key)
{
    m_lines.removeIf([&key](const Line& line) { return line.key == key; });
}

QStringList ServerProperties::keys() const
{
    QStringList result;
    for (const auto& line : m_lines) {
        if (!line.key.isEmpty() && !result.contains(line.key)) {
            result.append(line.key);
        }
    }
    return result;
}

// --- known keys -------------------------------------------------------------------------------------------------------

namespace {
QString tr(const char* text)
{
    return QCoreApplication::translate("ServerProperties", text);
}

using K = PropertySpec::Kind;

QList<PropertySpec> buildJavaSpecs()
{
    const QString general = tr("General");
    const QString world = tr("World");
    const QString gameplay = tr("Gameplay");
    const QString players = tr("Players & Security");
    const QString network = tr("Network");
    const QString performance = tr("Performance");
    const QString pack = tr("Resource Pack");
    const QString remote = tr("RCON & Query");
    const QString advanced = tr("Advanced");
    // clang-format off
    return {
        { "motd", K::String, "A Minecraft Server", general, tr("Message shown under the server name in the multiplayer server list. Supports § formatting codes.") },
        { "server-port", K::Int, "25565", general, tr("TCP port the server listens on. Every server running at the same time needs its own port."), {}, 1, 65535 },
        { "server-ip", K::String, "", general, tr("Bind the server to a specific IP address. Leave empty to listen on all interfaces.") },
        { "max-players", K::Int, "20", general, tr("Maximum number of players that can be online at the same time."), {}, 0, INT_MAX },

        { "level-name", K::String, "world", world, tr("Name of the world folder.") },
        { "level-seed", K::String, "", world, tr("Seed for generating a new world. Leave empty for a random seed.") },
        { "level-type", K::Enum, "minecraft:normal", world, tr("World preset used when generating a new world."),
          { "minecraft:normal", "minecraft:flat", "minecraft:large_biomes", "minecraft:amplified", "minecraft:single_biome_surface" }, 0, INT_MAX, true },
        { "generator-settings", K::String, "{}", world, tr("JSON settings for the world generator (used by flat and single biome worlds).") },
        { "generate-structures", K::Bool, "true", world, tr("Generate structures such as villages and strongholds.") },
        { "allow-nether", K::Bool, "true", world, tr("Allow players to travel to the Nether.") },
        { "max-world-size", K::Int, "29999984", world, tr("Radius of the world border in blocks."), {}, 1, 29999984 },
        { "initial-enabled-packs", K::String, "vanilla", world, tr("Comma separated list of data packs enabled when the world is created.") },
        { "initial-disabled-packs", K::String, "", world, tr("Comma separated list of data packs that are not enabled automatically when the world is created.") },

        { "gamemode", K::Enum, "survival", gameplay, tr("Default game mode for new players."), { "survival", "creative", "adventure", "spectator" } },
        { "force-gamemode", K::Bool, "false", gameplay, tr("Put players into the default game mode every time they join.") },
        { "difficulty", K::Enum, "easy", gameplay, tr("World difficulty."), { "peaceful", "easy", "normal", "hard" } },
        { "hardcore", K::Bool, "false", gameplay, tr("Players are switched to spectator mode when they die.") },
        { "pvp", K::Bool, "true", gameplay, tr("Allow players to damage each other.") },
        { "allow-flight", K::Bool, "false", gameplay, tr("Allow flying in survival mode (for example with mods). Otherwise players are kicked for flying.") },
        { "enable-command-block", K::Bool, "false", gameplay, tr("Enable command blocks.") },
        { "spawn-monsters", K::Bool, "true", gameplay, tr("Spawn hostile mobs.") },
        { "spawn-animals", K::Bool, "true", gameplay, tr("Spawn animals (Minecraft 1.21.1 and older; newer versions use game rules).") },
        { "spawn-npcs", K::Bool, "true", gameplay, tr("Spawn villagers (Minecraft 1.21.1 and older; newer versions use game rules).") },
        { "spawn-protection", K::Int, "16", gameplay, tr("Radius around world spawn that only operators can build in. 0 disables it."), {}, 0, INT_MAX },
        { "player-idle-timeout", K::Int, "0", gameplay, tr("Minutes before idle players are kicked. 0 disables kicking."), {}, 0, INT_MAX },

        { "online-mode", K::Bool, "true", players, tr("Verify that connecting players own Minecraft. Only disable this behind a proxy that authenticates players.") },
        { "white-list", K::Bool, "false", players, tr("Only allow players on the whitelist to join.") },
        { "enforce-whitelist", K::Bool, "false", players, tr("Kick players who are not on the whitelist when it is reloaded.") },
        { "enforce-secure-profile", K::Bool, "true", players, tr("Require players to have a Mojang-signed public key for chat.") },
        { "prevent-proxy-connections", K::Bool, "false", players, tr("Kick players whose IP address differs from the one seen by the authentication servers.") },
        { "op-permission-level", K::Int, "4", players, tr("Default permission level for operators."), {}, 0, 4 },
        { "function-permission-level", K::Int, "2", players, tr("Permission level of functions."), {}, 1, 4 },
        { "broadcast-console-to-ops", K::Bool, "true", players, tr("Send console command output to online operators.") },
        { "hide-online-players", K::Bool, "false", players, tr("Don't show the list of online players in the server list.") },
        { "log-ips", K::Bool, "true", players, tr("Write player IP addresses to the log.") },

        { "network-compression-threshold", K::Int, "256", network, tr("Packets larger than this many bytes are compressed. -1 disables compression."), {}, -1, INT_MAX },
        { "rate-limit", K::Int, "0", network, tr("Maximum packets per second a player may send before being kicked. 0 disables the limit."), {}, 0, INT_MAX },
        { "enable-status", K::Bool, "true", network, tr("Show the server as online in the server list.") },
        { "accepts-transfers", K::Bool, "false", network, tr("Accept players transferred from other servers.") },
        { "use-native-transport", K::Bool, "true", network, tr("Use optimized packet handling on Linux.") },

        { "view-distance", K::Int, "10", performance, tr("Chunk radius sent to players."), {}, 3, 32 },
        { "simulation-distance", K::Int, "10", performance, tr("Chunk radius around players in which entities are ticked."), {}, 3, 32 },
        { "entity-broadcast-range-percentage", K::Int, "100", performance, tr("How far away entities are sent to players, in percent of the default."), {}, 10, 1000 },
        { "max-tick-time", K::Int, "60000", performance, tr("Milliseconds a single tick may take before the watchdog stops the server. -1 disables the watchdog."), {}, -1, INT_MAX },
        { "max-chained-neighbor-updates", K::Int, "1000000", performance, tr("Limit of consecutive neighbor updates before skipping. Negative values remove the limit."), {}, INT_MIN, INT_MAX },
        { "pause-when-empty-seconds", K::Int, "60", performance, tr("Pause the server after it has been empty for this many seconds. 0 or less disables pausing."), {}, INT_MIN, INT_MAX },
        { "sync-chunk-writes", K::Bool, "true", performance, tr("Write chunks to disk synchronously.") },
        { "region-file-compression", K::Enum, "deflate", performance, tr("Compression used for region files."), { "deflate", "lz4", "none" } },

        { "resource-pack", K::String, "", pack, tr("URL of a resource pack players are asked to download.") },
        { "resource-pack-sha1", K::String, "", pack, tr("SHA-1 hash of the resource pack, used to verify downloads.") },
        { "resource-pack-id", K::String, "", pack, tr("UUID of the resource pack.") },
        { "resource-pack-prompt", K::String, "", pack, tr("Custom message shown when asking players to use the resource pack (JSON text).") },
        { "require-resource-pack", K::Bool, "false", pack, tr("Disconnect players who decline the resource pack.") },

        { "enable-rcon", K::Bool, "false", remote, tr("Enable remote console access.") },
        { "rcon.port", K::Int, "25575", remote, tr("TCP port for remote console access."), {}, 1, 65535 },
        { "rcon.password", K::Password, "", remote, tr("Password for remote console access.") },
        { "broadcast-rcon-to-ops", K::Bool, "true", remote, tr("Send remote console command output to online operators.") },
        { "enable-query", K::Bool, "false", remote, tr("Enable the GameSpy4 query protocol.") },
        { "query.port", K::Int, "25565", remote, tr("UDP port for the query protocol."), {}, 1, 65535 },

        { "enable-jmx-monitoring", K::Bool, "false", advanced, tr("Expose server tick timings over JMX.") },
        { "text-filtering-config", K::String, "", advanced, tr("Chat text filtering configuration.") },
        { "bug-report-link", K::String, "", advanced, tr("Link shown to players for reporting server bugs.") },
    };
    // clang-format on
}

QList<PropertySpec> buildBedrockSpecs()
{
    const QString general = tr("General");
    const QString world = tr("World");
    const QString gameplay = tr("Gameplay");
    const QString players = tr("Players & Security");
    const QString network = tr("Network");
    const QString performance = tr("Performance");
    // clang-format off
    return {
        { "server-name", K::String, "Dedicated Server", general, tr("Name shown in the server list.") },
        { "server-port", K::Int, "19132", general, tr("UDP port for IPv4 connections. Every server running at the same time needs its own ports."), {}, 1, 65535 },
        { "server-portv6", K::Int, "19133", general, tr("UDP port for IPv6 connections."), {}, 1, 65535 },
        { "max-players", K::Int, "10", general, tr("Maximum number of players that can be online at the same time."), {}, 1, INT_MAX },

        { "level-name", K::String, "Bedrock level", world, tr("Name of the world folder.") },
        { "level-seed", K::String, "", world, tr("Seed for generating a new world. Leave empty for a random seed.") },

        { "gamemode", K::Enum, "survival", gameplay, tr("Default game mode for new players."), { "survival", "creative", "adventure" } },
        { "force-gamemode", K::Bool, "false", gameplay, tr("Put players into the default game mode every time they join.") },
        { "difficulty", K::Enum, "easy", gameplay, tr("World difficulty."), { "peaceful", "easy", "normal", "hard" } },
        { "allow-cheats", K::Bool, "false", gameplay, tr("Allow commands such as /give for everyone with sufficient permissions.") },
        { "player-idle-timeout", K::Int, "30", gameplay, tr("Minutes before idle players are kicked. 0 disables kicking."), {}, 0, INT_MAX },
        { "texturepack-required", K::Bool, "false", gameplay, tr("Force clients to use the world's texture packs.") },

        { "online-mode", K::Bool, "true", players, tr("Require players to be signed in to Xbox Live.") },
        { "allow-list", K::Bool, "false", players, tr("Only allow players on the allow list to join.") },
        { "default-player-permission-level", K::Enum, "member", players, tr("Permission level of new players."), { "visitor", "member", "operator" } },
        { "chat-restriction", K::Enum, "None", players, tr("Restrict chat for players."), { "None", "Dropped", "Disabled" } },
        { "disable-player-interaction", K::Bool, "false", players, tr("Players can't interact with each other.") },
        { "disable-custom-skins", K::Bool, "false", players, tr("Disallow skins made outside of the in-game character creator.") },

        { "enable-lan-visibility", K::Bool, "true", network, tr("Show the server to players on the local network.") },
        { "compression-threshold", K::Int, "1", network, tr("Smallest packet size in bytes that gets compressed."), {}, 0, 65535 },
        { "compression-algorithm", K::Enum, "zlib", network, tr("Compression algorithm for network traffic."), { "zlib", "snappy" } },

        { "view-distance", K::Int, "32", performance, tr("Maximum view distance in chunks."), {}, 5, INT_MAX },
        { "tick-distance", K::Int, "4", performance, tr("Chunk radius around players that is simulated."), {}, 4, 12 },
        { "max-threads", K::Int, "8", performance, tr("Maximum number of threads the server uses. 0 lets the server decide."), {}, 0, INT_MAX },
        { "client-side-chunk-generation-enabled", K::Bool, "true", performance, tr("Let clients generate visual chunks outside of the simulation distance.") },
        { "content-log-file-enabled", K::Bool, "false", performance, tr("Write content errors to a log file.") },
    };
    // clang-format on
}
}  // namespace

const QList<PropertySpec>& javaPropertySpecs()
{
    static const QList<PropertySpec> s_specs = buildJavaSpecs();
    return s_specs;
}

const QList<PropertySpec>& bedrockPropertySpecs()
{
    static const QList<PropertySpec> s_specs = buildBedrockSpecs();
    return s_specs;
}

QString propertyName(const QString& key)
{
    static const QMap<QString, QString> s_names{
        { "motd", QObject::tr("MOTD") },
        { "pvp", QObject::tr("PvP") },
        { "server-ip", QObject::tr("Server IP") },
        { "server-portv6", QObject::tr("Server port (IPv6)") },
        { "white-list", QObject::tr("Whitelist") },
        { "level-name", QObject::tr("World folder name") },
        { "level-seed", QObject::tr("World seed") },
        { "level-type", QObject::tr("World type") },
        { "enable-rcon", QObject::tr("Enable RCON") },
        { "rcon.port", QObject::tr("RCON port") },
        { "rcon.password", QObject::tr("RCON password") },
        { "broadcast-rcon-to-ops", QObject::tr("Broadcast RCON to ops") },
        { "query.port", QObject::tr("Query port") },
        { "enable-jmx-monitoring", QObject::tr("Enable JMX monitoring") },
        { "max-tick-time", QObject::tr("Max tick time (ms)") },
        { "player-idle-timeout", QObject::tr("Player idle timeout (minutes)") },
        { "view-distance", QObject::tr("View distance (chunks)") },
        { "simulation-distance", QObject::tr("Simulation distance (chunks)") },
        { "tick-distance", QObject::tr("Tick distance (chunks)") },
        { "resource-pack-sha1", QObject::tr("Resource pack SHA-1") },
        { "resource-pack-id", QObject::tr("Resource pack ID") },
        { "op-permission-level", QObject::tr("Op permission level") },
    };
    if (s_names.contains(key)) {
        return s_names.value(key);
    }
    QString text = key;
    text.replace('-', ' ').replace('.', ' ');
    if (!text.isEmpty()) {
        text[0] = text[0].toUpper();
    }
    return text;
}

}  // namespace Server
