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

#include "ServerType.h"

#include <QCoreApplication>

namespace Server {

namespace {
QString tr(const char* text)
{
    return QCoreApplication::translate("ServerType", text);
}

QList<TypeInfo> buildTypes()
{
    // clang-format off
    return {
        { Type::Vanilla, "vanilla", "Vanilla",
          tr("The official Minecraft: Java Edition server from Mojang."),
          "grass", Runtime::Java, Content::None, BuildKind::None, false, 25565,
          tr("Minecraft version"), QString(), {} },
        { Type::Fabric, "fabric", "Fabric",
          tr("Lightweight mod loader. Runs Fabric server-side mods."),
          "fabricmc", Runtime::Java, Content::Mods, BuildKind::Loader, false, 25565,
          tr("Minecraft version"), tr("Fabric Loader version"), { "fabric" } },
        { Type::Quilt, "quilt", "Quilt",
          tr("Fabric-compatible mod loader. Runs Quilt and most Fabric mods."),
          "quiltmc", Runtime::Java, Content::Mods, BuildKind::Loader, false, 25565,
          tr("Minecraft version"), tr("Quilt Loader version"), { "quilt", "fabric" } },
        { Type::Forge, "forge", "Forge",
          tr("The classic Minecraft Forge mod loader."),
          "forge", Runtime::Java, Content::Mods, BuildKind::PerVersion, false, 25565,
          tr("Minecraft version"), tr("Forge version"), { "forge" } },
        { Type::NeoForge, "neoforge", "NeoForge",
          tr("Community fork of Forge for modern Minecraft versions."),
          "neoforged", Runtime::Java, Content::Mods, BuildKind::PerVersion, false, 25565,
          tr("Minecraft version"), tr("NeoForge version"), { "neoforge" } },
        { Type::Paper, "paper", "Paper",
          tr("High performance Spigot fork. Runs Bukkit, Spigot and Paper plugins."),
          "server_paper", Runtime::Java, Content::Plugins, BuildKind::PerVersion, false, 25565,
          tr("Minecraft version"), tr("Paper build"), { "paper", "spigot", "bukkit" } },
        { Type::Folia, "folia", "Folia",
          tr("Paper fork with regionized multithreading for very large servers. Needs Folia-compatible plugins."),
          "server_folia", Runtime::Java, Content::Plugins, BuildKind::PerVersion, false, 25565,
          tr("Minecraft version"), tr("Folia build"), { "folia" } },
        { Type::Purpur, "purpur", "Purpur",
          tr("Paper fork with many extra gameplay and configuration options."),
          "server_purpur", Runtime::Java, Content::Plugins, BuildKind::PerVersion, false, 25565,
          tr("Minecraft version"), tr("Purpur build"), { "purpur", "paper", "spigot", "bukkit" } },
        { Type::Spigot, "spigot", "Spigot",
          tr("The original plugin server. Compiled locally with SpigotMC BuildTools on first start."),
          "server_spigot", Runtime::Java, Content::Plugins, BuildKind::None, false, 25565,
          tr("Minecraft version"), QString(), { "spigot", "bukkit" } },
        { Type::Bukkit, "bukkit", "CraftBukkit",
          tr("The Bukkit API reference server. Compiled locally with SpigotMC BuildTools on first start."),
          "server_bukkit", Runtime::Java, Content::Plugins, BuildKind::None, false, 25565,
          tr("Minecraft version"), QString(), { "bukkit" } },
        { Type::Velocity, "velocity", "Velocity",
          tr("Modern proxy that links several servers together into one network."),
          "server_velocity", Runtime::Java, Content::Plugins, BuildKind::PerVersion, true, 25577,
          tr("Velocity version"), tr("Velocity build"), { "velocity" } },
        { Type::Bedrock, "bedrock", "Bedrock",
          tr("The official Minecraft: Bedrock Edition dedicated server (Windows and Linux only)."),
          "server_bedrock", Runtime::Native, Content::None, BuildKind::None, false, 19132,
          tr("Bedrock version"), QString(), {} },
        { Type::Custom, "custom", tr("Custom JAR"),
          tr("Run any server JAR you provide yourself."),
          "gear", Runtime::Java, Content::None, BuildKind::None, false, 25565,
          QString(), QString(), {} },
    };
    // clang-format on
}
}  // namespace

const QList<TypeInfo>& allTypes()
{
    static const QList<TypeInfo> s_types = buildTypes();
    return s_types;
}

const TypeInfo& info(Type type)
{
    for (const auto& entry : allTypes()) {
        if (entry.type == type) {
            return entry;
        }
    }
    return allTypes().last();
}

QString toId(Type type)
{
    return info(type).id;
}

Type fromId(const QString& id)
{
    for (const auto& entry : allTypes()) {
        if (entry.id.compare(id, Qt::CaseInsensitive) == 0) {
            return entry.type;
        }
    }
    return Type::Custom;
}

}  // namespace Server
