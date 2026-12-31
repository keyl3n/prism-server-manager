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

#include "NetworkAddresses.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QNetworkInterface>
#include <algorithm>

#include "ServerInstance.h"

namespace Server {

namespace {
bool isPrivateIPv4(const QHostAddress& address)
{
    const auto ip = address.toIPv4Address();
    return (ip >> 24) == 10                     // 10.0.0.0/8
           || (ip >> 20) == ((172 << 4) | 1)    // 172.16.0.0/12
           || (ip >> 16) == ((192 << 8) | 168)  // 192.168.0.0/16
           || (ip >> 22) == ((100 << 2) | 1);   // 100.64.0.0/10, used by VPNs like Tailscale
}
}  // namespace

QStringList localAddresses()
{
    // virtual adapters of virtual machines and containers are not where players come from
    static const QStringList s_virtual = { "virtualbox", "vmware", "vethernet", "hyper-v", "wsl", "docker", "virbr", "veth", "br-", "bluetooth" };
    QStringList preferred;
    QStringList others;
    for (const auto& iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack) || iface.type() == QNetworkInterface::Virtual) {
            continue;
        }
        const auto name = (iface.humanReadableName() + " " + iface.name()).toLower();
        if (std::any_of(s_virtual.begin(), s_virtual.end(), [&](const QString& word) { return name.contains(word); })) {
            continue;
        }
        for (const auto& entry : iface.addressEntries()) {
            const auto ip = entry.ip();
            if (ip.protocol() != QAbstractSocket::IPv4Protocol || ip.isLoopback() || ip.isLinkLocal()) {
                continue;
            }
            (isPrivateIPv4(ip) ? preferred : others).append(ip.toString());
        }
    }
    return preferred + others;
}

QString playerAddress(const ServerInstance& server, const QString& ip)
{
    const int port = server.serverPort();
    const auto host = ip.contains(':') ? QString("[%1]").arg(ip) : ip;
    if (port == server.typeInfo().defaultPort) {
        return host;
    }
    if (server.serverType() == Server::Type::Bedrock) {
        // Bedrock clients take the port in a field of its own
        return QCoreApplication::translate("OverviewPage", "%1, port %2").arg(host).arg(port);
    }
    return QString("%1:%2").arg(host).arg(port);
}

}  // namespace Server
