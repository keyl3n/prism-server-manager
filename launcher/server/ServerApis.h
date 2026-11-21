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

#include "server/ServerType.h"

/// Upstream endpoints used to list and download server software.
namespace Server::Apis {

// Mojang
inline QString mojangManifestUrl()
{
    return "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json";
}

/// Profile (UUID and exact name) of a Java Edition account; 404 if there is none
inline QString mojangProfileUrl(const QString& name)
{
    return "https://api.mojang.com/users/profiles/minecraft/" + name;
}

// Fabric
inline QString fabricMetaUrl()
{
    return "https://meta.fabricmc.net/v2";
}
inline QString fabricServerJarUrl(const QString& game, const QString& loader, const QString& installer)
{
    return QString("%1/versions/loader/%2/%3/%4/server/jar").arg(fabricMetaUrl(), game, loader, installer);
}

// Quilt
inline QString quiltMetaUrl()
{
    return "https://meta.quiltmc.org/v3";
}

// Forge
inline QString forgeMetadataUrl()
{
    return "https://files.minecraftforge.net/net/minecraftforge/forge/maven-metadata.json";
}
inline QString forgePromotionsUrl()
{
    return "https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json";
}
inline QString forgeInstallerUrl(const QString& fullVersion)
{
    return QString("https://maven.minecraftforge.net/net/minecraftforge/forge/%1/forge-%1-installer.jar").arg(fullVersion);
}

// NeoForge
inline QString neoForgeVersionsUrl()
{
    return "https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge";
}
inline QString neoForgeLegacyVersionsUrl()
{
    return "https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/forge";
}
inline QString neoForgeInstallerUrl(const QString& version)
{
    if (version.startsWith("1.20.1-")) {
        return QString("https://maven.neoforged.net/releases/net/neoforged/forge/%1/forge-%1-installer.jar").arg(version);
    }
    return QString("https://maven.neoforged.net/releases/net/neoforged/neoforge/%1/neoforge-%1-installer.jar").arg(version);
}

// PaperMC (Paper, Folia, Velocity)
inline QString fillUrl()
{
    return "https://fill.papermc.io/v3";
}
inline QString fillProject(Type type)
{
    switch (type) {
        case Type::Folia:
            return "folia";
        case Type::Velocity:
            return "velocity";
        default:
            return "paper";
    }
}

// Purpur
inline QString purpurUrl()
{
    return "https://api.purpurmc.org/v2/purpur";
}
inline QString purpurDownloadUrl(const QString& version, const QString& build)
{
    return QString("%1/%2/%3/download").arg(purpurUrl(), version, build);
}

// SpigotMC BuildTools (Spigot, CraftBukkit)
inline QString spigotVersionsUrl()
{
    return "https://hub.spigotmc.org/versions/";
}
inline QString buildToolsUrl()
{
    return "https://hub.spigotmc.org/jenkins/job/BuildTools/lastSuccessfulBuild/artifact/target/BuildTools.jar";
}

// Bedrock Dedicated Server
inline QString bedrockLinksUrl()
{
    return "https://net-secondary.web.minecraft-services.net/api/v1.0/download/links";
}

}  // namespace Server::Apis
