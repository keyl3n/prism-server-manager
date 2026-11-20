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

#include <QList>
#include <QString>
#include <QStringList>
#include <cstdint>

namespace Server {

/// Every kind of server software the manager knows how to install and run.
enum class Type : std::uint8_t {
    Vanilla,
    Fabric,
    Quilt,
    Forge,
    NeoForge,
    Paper,
    Folia,
    Purpur,
    Spigot,
    Bukkit,
    Velocity,
    Bedrock,
    Custom,
};

/// What the server runs on.
enum class Runtime : std::uint8_t { Java, Native };

/// Which extension folder the server software loads.
enum class Content : std::uint8_t { None, Mods, Plugins };

/// How the second version list ("builds") relates to the first one.
enum class BuildKind : std::uint8_t {
    None,         //!< there is only one version list
    Loader,       //!< mod loader versions (Fabric/Quilt: independent of the game version)
    PerVersion,   //!< builds that belong to the selected game version (Paper, Forge, ...)
};

struct TypeInfo {
    Type type;
    QString id;           //!< stable identifier stored in instance.cfg
    QString name;         //!< user visible name
    QString description;  //!< short description shown when creating a server
    QString iconKey;      //!< default instance icon
    Runtime runtime;
    Content content;
    BuildKind builds;
    bool proxy;                   //!< proxies (Velocity) have no worlds and no server.properties
    int defaultPort;              //!< port used by a fresh install of this software
    QString versionLabel;         //!< label of the first version list
    QString buildLabel;           //!< label of the second version list
    QStringList modrinthLoaders;  //!< Modrinth loader tags for content compatible with this software
};

const QList<TypeInfo>& allTypes();
const TypeInfo& info(Type type);

QString toId(Type type);
/// Parse an id written by toId(). Unknown ids map to Type::Custom.
Type fromId(const QString& id);

inline bool isJava(Type type)
{
    return info(type).runtime == Runtime::Java;
}

}  // namespace Server
