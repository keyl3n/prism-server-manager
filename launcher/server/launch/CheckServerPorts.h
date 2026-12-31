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

#include <functional>

#include "launch/LaunchStep.h"

class ServerInstance;

/// Makes sure the ports of the server are not used by another running server or another program.
class CheckServerPorts : public LaunchStep {
    Q_OBJECT
   public:
    explicit CheckServerPorts(LaunchTask* parent) : LaunchStep(parent) {}
    ~CheckServerPorts() override = default;

    void executeTask() override;
    bool canAbort() const override { return false; }

    /// true if nothing else on this machine listens on the given port
    static bool isPortFree(int port, bool udp);
    using Filter = std::function<bool(const ServerInstance&)>;
    /// The other server instance (running or not) that is configured to use one of the given ports, if any
    static ServerInstance* findConflictingInstance(const ServerInstance* self, const QList<int>& ports, bool onlyRunning, const Filter& filter = {});
    /// The line without the name of the server that uses the port, for those who may not know about it
    static QString hideOtherServer(QString line);

   private:
    static QString usedByServer();
    static QString usedByProgram();
};
