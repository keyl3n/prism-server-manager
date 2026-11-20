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

#include "ServerCreationTask.h"

#include <QFileInfo>
#include <QSet>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "server/ServerInstance.h"
#include "server/ServerProperties.h"
#include "settings/INISettingsObject.h"

ServerCreationTask::ServerCreationTask(Server::Type type, QString version, QString build)
    : m_type(type), m_version(std::move(version)), m_build(std::move(build))
{}

int ServerCreationTask::suggestPort(Server::Type type)
{
    const bool udp = type == Server::Type::Bedrock;
    QSet<int> used;
    auto* instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        auto* instance = instances->at(i);
        if ((instance->serverType() == Server::Type::Bedrock) != udp) {
            continue;
        }
        for (auto port : instance->boundPorts()) {
            used.insert(port);
        }
    }
    // bedrock binds two consecutive ports (IPv4 and IPv6)
    const int step = udp ? 2 : 1;
    for (int port = Server::info(type).defaultPort; port < 65535; port += step) {
        if (!used.contains(port) && !(udp && used.contains(port + 1))) {
            return port;
        }
    }
    return Server::info(type).defaultPort;
}

void ServerCreationTask::executeTask()
{
    const auto& info = Server::info(m_type);
    setStatus(tr("Creating %1 server").arg(info.name));

    ServerInstance instance(m_globalSettings, std::make_unique<INISettingsObject>(FS::PathCombine(m_stagingPath, "instance.cfg")),
                            m_stagingPath);
    {
        SettingsObject::Lock lock(instance.settings());
        instance.settings()->set("InstanceType", "Server");
        instance.setSoftware(m_type, m_version, m_build);
        instance.setName(name());
        instance.setIconKey(m_instIcon);
    }

    if (!FS::ensureFolderPathExists(instance.gameRoot())) {
        emitFailed(tr("Could not create the server folder."));
        return;
    }

    if (m_type == Server::Type::Custom) {
        QFileInfo jar(m_customJar);
        if (!jar.exists()) {
            emitFailed(tr("The selected server JAR does not exist."));
            return;
        }
        auto target = FS::PathCombine(instance.gameRoot(), jar.fileName());
        if (!QFile::copy(jar.absoluteFilePath(), target)) {
            emitFailed(tr("Could not copy the server JAR into the server folder."));
            return;
        }
        instance.setInstalled("jar", jar.fileName());
    }

    // initial configuration; the server adds all the other keys on first start
    int port = m_port > 0 ? m_port : suggestPort(m_type);
    if (m_type == Server::Type::Bedrock) {
        Server::ServerProperties props;
        props.setValue("server-name", name());
        props.setValue("server-port", QString::number(port));
        props.setValue("server-portv6", QString::number(port + 1));
        props.save(instance.serverPropertiesPath());
    } else if (!info.proxy) {
        Server::ServerProperties props;
        props.setValue("motd", name());
        props.setValue("server-port", QString::number(port));
        props.setValue("query.port", QString::number(port));
        // keep remote console ports apart as well, in case it gets enabled
        props.setValue("rcon.port", QString::number(25575 + (port - info.defaultPort)));
        props.save(instance.serverPropertiesPath());
    }

    if (m_eulaAccepted && instance.needsEula()) {
        instance.acceptEula();
    }

    emitSucceeded();
}
