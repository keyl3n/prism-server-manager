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

#include "InstanceTask.h"
#include "server/ServerType.h"

/// Creates a new server instance. The server software itself is installed on the first start.
class ServerCreationTask final : public InstanceTask {
    Q_OBJECT
   public:
    ServerCreationTask(Server::Type type, QString version, QString build);

    /// For Server::Type::Custom: the JAR that is copied into the server folder
    void setCustomJar(const QString& path) { m_customJar = path; }
    void setPort(int port) { m_port = port; }
    void setEulaAccepted(bool accepted) { m_eulaAccepted = accepted; }

    /// A port of the given software that no other server instance is configured to use
    static int suggestPort(Server::Type type);

   protected:
    void executeTask() override;

   private:
    Server::Type m_type;
    QString m_version;
    QString m_build;
    QString m_customJar;
    int m_port = 0;
    bool m_eulaAccepted = false;
};
