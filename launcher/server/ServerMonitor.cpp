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

#include "ServerMonitor.h"

#include <QThread>

#include "Version.h"
#include "launch/LaunchTask.h"
#include "server/ProcessStats.h"
#include "server/ServerInstance.h"
#include "server/ServerOutput.h"

namespace {
constexpr int sampleIntervalMs = 2000;
constexpr int tpsIntervalMs = 20000;
// an answer that takes longer than this is not waited for anymore
constexpr int tpsTimeoutMs = 5000;
}  // namespace

ServerMonitor::ServerMonitor(ServerInstance* instance) : QObject(instance), m_instance(instance)
{
    m_cores = qMax(1, QThread::idealThreadCount());
    m_wallClock.start();

    m_sampleTimer.setInterval(sampleIntervalMs);
    connect(&m_sampleTimer, &QTimer::timeout, this, &ServerMonitor::sample);
    m_tpsTimer.setInterval(tpsIntervalMs);
    connect(&m_tpsTimer, &QTimer::timeout, this, &ServerMonitor::queryTps);
    connect(instance, &ServerInstance::serverStateChanged, this, &ServerMonitor::serverStateChanged);
}

QString ServerMonitor::tpsCommand() const
{
    switch (m_instance->serverType()) {
        case Server::Type::Paper:
        case Server::Type::Purpur:
        case Server::Type::Spigot:
            return "tps";
        case Server::Type::Forge:
            return "forge tps";
        case Server::Type::NeoForge:
            return "neoforge tps";
        case Server::Type::Vanilla:
        case Server::Type::Fabric:
        case Server::Type::Quilt:
        case Server::Type::Bukkit:
            // "tick query" was added in 1.20.3
            if (Version(m_instance->gameVersion()) >= Version("1.20.3")) {
                return "tick query";
            }
            return {};
        default:
            return {};
    }
}

void ServerMonitor::serverStateChanged()
{
    switch (m_instance->serverState()) {
        case ServerInstance::ServerState::Starting:
            m_cpu.clear();
            m_memory.clear();
            m_tps.clear();
            m_pid = -1;
            m_lastCpuMs = -1;
            m_mspt = -1;
            m_targetTps = 20;
            m_tpsPending = false;
            m_tpsUnsupported = false;
            m_sampleTimer.start();
            emit usageChanged();
            emit tpsChanged();
            break;
        case ServerInstance::ServerState::Running:
            if (!m_sampleTimer.isActive()) {
                m_sampleTimer.start();
            }
            if (m_tpsWatchers > 0) {
                m_tpsTimer.start();
                // give the server a moment after starting up
                QTimer::singleShot(3000, this, &ServerMonitor::queryTps);
            }
            break;
        case ServerInstance::ServerState::Stopping:
            m_tpsTimer.stop();
            break;
        case ServerInstance::ServerState::Stopped:
            m_sampleTimer.stop();
            m_tpsTimer.stop();
            m_tpsPending = false;
            m_pid = -1;
            emit usageChanged();
            emit tpsChanged();
            break;
    }
}

void ServerMonitor::append(QList<Sample>& history, double value)
{
    auto now = QDateTime::currentDateTimeUtc();
    history.append({ now, value });
    auto oldest = now.addSecs(-historySeconds);
    while (!history.isEmpty() && history.first().time < oldest) {
        history.removeFirst();
    }
}

void ServerMonitor::sample()
{
    auto* task = m_instance->getLaunchTask();
    const auto pid = task ? task->pid() : -1;
    if (pid <= 0) {
        return;
    }
    if (pid != m_pid) {
        m_pid = pid;
        m_lastCpuMs = -1;
    }
    auto usage = ProcessStats::read(pid);
    if (!usage.valid) {
        return;
    }
    const auto now = m_wallClock.elapsed();
    if (m_lastCpuMs >= 0 && now > m_lastWallMs) {
        double percent = 100.0 * static_cast<double>(usage.cpuTimeMs - m_lastCpuMs) / static_cast<double>((now - m_lastWallMs) * m_cores);
        append(m_cpu, qBound(0.0, percent, 100.0));
    }
    m_lastCpuMs = usage.cpuTimeMs;
    m_lastWallMs = now;
    append(m_memory, static_cast<double>(usage.memoryBytes));
    emit usageChanged();
}

void ServerMonitor::watchTps(bool watch)
{
    m_tpsWatchers = qMax(0, m_tpsWatchers + (watch ? 1 : -1));
    if (m_tpsWatchers == 0) {
        m_tpsTimer.stop();
        return;
    }
    if (!m_tpsTimer.isActive() && m_instance->serverState() == ServerInstance::ServerState::Running) {
        m_tpsTimer.start();
        queryTps();
    }
}

void ServerMonitor::queryTps()
{
    if (m_tpsUnsupported || m_instance->serverState() != ServerInstance::ServerState::Running) {
        return;
    }
    if (m_tpsPending && m_tpsSent.elapsed() < tpsTimeoutMs) {
        return;
    }
    const auto command = tpsCommand();
    if (command.isEmpty()) {
        return;
    }
    m_pendingTps = -1;
    m_pendingMspt = -1;
    if (!m_instance->sendCommand(command)) {
        return;
    }
    m_tpsPending = true;
    m_tpsSent.start();
    QTimer::singleShot(tpsTimeoutMs, this, [this] {
        if (m_tpsPending && m_tpsSent.elapsed() >= tpsTimeoutMs) {
            finishTpsQuery();
        }
    });
}

bool ServerMonitor::consumeLine(const QString& line)
{
    if (!m_tpsPending) {
        return false;
    }
    if (m_tpsSent.elapsed() > tpsTimeoutMs) {
        finishTpsQuery();
        return false;
    }
    if (Server::Output::isUnknownCommandLine(line)) {
        // this server doesn't have the command after all
        m_tpsUnsupported = true;
        m_tpsPending = false;
        m_tpsTimer.stop();
        emit tpsChanged();
        return true;
    }
    auto parsed = Server::Output::parseTpsLine(line);
    if (!parsed) {
        return false;
    }
    if (parsed->targetTps > 0) {
        m_targetTps = parsed->targetTps;
    }
    if (parsed->tps >= 0) {
        m_pendingTps = parsed->tps;
    }
    if (parsed->mspt >= 0) {
        m_pendingMspt = parsed->mspt;
    }
    // the last line of each kind of answer
    if (line.contains("TPS from last") || line.contains("Overall") || line.contains("Percentiles: ")) {
        finishTpsQuery();
    }
    return true;
}

void ServerMonitor::finishTpsQuery()
{
    m_tpsPending = false;
    auto tps = m_pendingTps;
    if (m_pendingMspt > 0) {
        m_mspt = m_pendingMspt;
        if (tps < 0) {
            // a server that keeps up runs at its target rate, a slower one at one tick per tick time
            tps = qMin(m_targetTps, 1000.0 / m_pendingMspt);
        }
    }
    if (tps >= 0) {
        append(m_tps, tps);
        emit tpsChanged();
    }
}
