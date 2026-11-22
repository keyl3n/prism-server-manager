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
#include <QStringList>

#include "server/ServerType.h"

namespace Server {

/// What runs a server folder that was set up outside the manager, and how it was started.
struct DetectedServer {
    Type type = Type::Custom;
    QString version;     //!< Minecraft (or Velocity) version, empty if unknown
    QString build;       //!< loader version or build, empty if unknown or there is none
    QString launchMode;  //!< "jar", "argfile" or "native" (as in ServerInstance::setInstalled), empty if nothing runnable was found
    QString launchFile;  //!< relative to the server folder
    int javaMajor = 0;   //!< Java the server needs, 0 if unknown
    // taken from the start script (start.bat, run.sh, user_jvm_args.txt, ...)
    int minMemory = 0;  //!< MiB, 0 if not set
    int maxMemory = 0;  //!< MiB, 0 if not set
    QStringList jvmArgs;
};

/// Whether the folder holds a server: server.properties, eula.txt, a Bedrock server or a known server JAR
bool looksLikeServerFolder(const QString& dir);

/// The folder itself if it looks like a server folder, otherwise its only subfolder that does (archives and downloads often
/// wrap the server in a folder). Empty if there is none.
QString findServerFolder(const QString& dir);

/// Whether a ZIP holds an exported server or a server folder (instance.cfg, server.properties, eula.txt, ...)
bool archiveHoldsServer(const QString& archive);

/// Works out the software, version and start-up settings of the server in the folder. Only reads files.
DetectedServer detectServer(const QString& dir);

/// The Minecraft version of a NeoForge version ("21.1.77" -> "1.21.1", "26.2.0.88" -> "26.2", "1.20.1-47.1.106" -> "1.20.1")
QString neoForgeMinecraftVersion(const QString& neoForgeVersion);

/// A Java memory size ("24G", "16384M", "512k", "1073741824") in MiB, 0 if it can't be read
int parseMemorySize(const QString& size);

}  // namespace Server
