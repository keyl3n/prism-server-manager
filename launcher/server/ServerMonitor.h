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

#include <QDateTime>
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QTimer>

class ServerInstance;

/**
 * Tracks the resource usage of a running server: CPU and memory of its process, and the ticks per
 * second of server software that can report them.
 *
 * CPU and memory are sampled every two seconds while the server runs. TPS needs a console command,
 * so it is only queried while something shows it (see watchTps), and the answer is hidden from the console.
 */
class ServerMonitor : public QObject {
    Q_OBJECT
   public:
    struct Sample {
        QDateTime time;
        double value;
    };

    explicit ServerMonitor(ServerInstance* instance);

    /// how far back the history goes
    static constexpr int historySeconds = 5 * 60;

    bool hasUsage() const { return !m_cpu.isEmpty(); }
    /// percent of the whole CPU (all cores)
    const QList<Sample>& cpuHistory() const { return m_cpu; }
    const QList<Sample>& memoryHistory() const { return m_memory; }
    double cpuPercent() const { return m_cpu.isEmpty() ? -1 : m_cpu.last().value; }
    qint64 memoryBytes() const { return m_memory.isEmpty() ? -1 : static_cast<qint64>(m_memory.last().value); }

    /// The console command that reports the TPS of this server, empty if there is none
    QString tpsCommand() const;
    bool hasTps() const { return !m_tps.isEmpty(); }
    const QList<Sample>& tpsHistory() const { return m_tps; }
    double tps() const { return m_tps.isEmpty() ? -1 : m_tps.last().value; }
    /// milliseconds per tick of the last TPS answer, -1 if unknown
    double mspt() const { return m_mspt; }
    /// the tick rate the server aims for
    double targetTps() const { return m_targetTps; }
    /// true once the server didn't know the TPS command
    bool tpsUnsupported() const { return m_tpsUnsupported; }

    /// Asks for TPS updates while at least one watcher wants them
    void watchTps(bool watch);

    /// Looks at a line of server output. Returns true for lines that answer our TPS query and should not be shown.
    bool consumeLine(const QString& line);

   signals:
    void usageChanged();
    void tpsChanged();

   private:
    void serverStateChanged();
    void sample();
    void queryTps();
    void finishTpsQuery();
    void append(QList<Sample>& history, double value);

    ServerInstance* m_instance;
    QTimer m_sampleTimer;
    QTimer m_tpsTimer;
    QElapsedTimer m_wallClock;
    qint64 m_lastCpuMs = -1;
    qint64 m_lastWallMs = 0;
    qint64 m_pid = -1;
    int m_cores = 1;
    QList<Sample> m_cpu;
    QList<Sample> m_memory;
    QList<Sample> m_tps;

    int m_tpsWatchers = 0;
    bool m_tpsPending = false;
    bool m_tpsUnsupported = false;
    QElapsedTimer m_tpsSent;
    double m_mspt = -1;
    double m_targetTps = 20;
    double m_pendingTps = -1;
    double m_pendingMspt = -1;
};
