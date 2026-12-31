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

#include "CheckServerPorts.h"

#include <QRegularExpression>
#include <QTcpServer>
#include <QUdpSocket>

#include "Application.h"
#include "InstanceList.h"
#include "launch/LaunchTask.h"
#include "server/ServerInstance.h"

bool CheckServerPorts::isPortFree(int port, bool udp)
{
    if (udp) {
        QUdpSocket socket;
        bool ok = socket.bind(QHostAddress::AnyIPv4, port, QAbstractSocket::DontShareAddress);
        socket.close();
        return ok;
    }
    QTcpServer server;
    bool ok = server.listen(QHostAddress::AnyIPv4, port);
    server.close();
    return ok;
}

ServerInstance* CheckServerPorts::findConflictingInstance(const ServerInstance* self,
                                                          const QList<int>& ports,
                                                          bool onlyRunning,
                                                          const Filter& filter)
{
    auto* instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        auto* other = instances->at(i);
        if (other == self || other->id() == self->id()) {
            continue;
        }
        if ((onlyRunning && !other->isRunning()) || (filter && !filter(*other))) {
            continue;
        }
        // Bedrock uses UDP, Java uses TCP, they can share port numbers
        bool otherUdp = other->serverType() == Server::Type::Bedrock;
        bool selfUdp = self->serverType() == Server::Type::Bedrock;
        if (otherUdp != selfUdp) {
            continue;
        }
        for (auto port : other->boundPorts()) {
            if (ports.contains(port)) {
                return other;
            }
        }
    }
    return nullptr;
}

QString CheckServerPorts::usedByServer()
{
    return tr("Port %1 is already used by the running server \"%2\". Change the port in the server properties of one of them.");
}

QString CheckServerPorts::usedByProgram()
{
    return tr("Port %1 is already in use by another program. Stop that program or change the server port.");
}

QString CheckServerPorts::hideOtherServer(QString line)
{
    auto pattern = QRegularExpression::escape(usedByServer());
    pattern.replace("\\%1", "(?<port>\\d+)").replace("\\%2", ".*");
    if (const auto match = QRegularExpression(pattern).match(line); match.hasMatch()) {
        line.replace(match.capturedStart(), match.capturedLength(), usedByProgram().arg(match.captured("port")));
    }
    // the crash explainer quotes the message
    static const QRegularExpression s_quote("the running server \".*\"");
    return line.replace(s_quote, "another program");
}

void CheckServerPorts::executeTask()
{
    auto* instance = m_parent->instance();
    auto ports = instance->boundPorts();
    bool udp = instance->serverType() == Server::Type::Bedrock;

    if (auto* other = findConflictingInstance(instance, ports, true)) {
        emitFailed(usedByServer().arg(QString::number(instance->serverPort()), other->name()));
        return;
    }

    for (auto port : ports) {
        if (!isPortFree(port, udp)) {
            emitFailed(usedByProgram().arg(port));
            return;
        }
    }

    QStringList portList;
    for (auto port : ports) {
        portList << QString::number(port);
    }
    emit logLine(tr("Ports available: %1 (%2)").arg(portList.join(", "), udp ? "UDP" : "TCP"), MessageLevel::Launcher);
    emitSucceeded();
}
