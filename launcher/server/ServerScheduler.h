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
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QTimer>

class ServerInstance;

namespace Server {

/// Something to do with a server at certain times
struct ScheduledTask {
    enum class Action { Restart, Stop, Start, Backup, Command };
    enum class Repeat { Daily, Interval };

    QString id;
    bool enabled = true;
    Action action = Action::Restart;
    /// console commands, one per line (Action::Command)
    QString commands;
    Repeat repeat = Repeat::Daily;
    /// time of day (Repeat::Daily)
    QTime time = QTime(4, 0);
    /// ISO days of the week, 1 = Monday (Repeat::Daily)
    QList<int> days = { 1, 2, 3, 4, 5, 6, 7 };
    /// minutes between runs while the server runs (Repeat::Interval)
    int intervalMinutes = 60;
    /// announce restarts and stops this many minutes before in the chat, 0 for no announcement
    int warnMinutes = 5;

    QJsonObject toJson() const;
    static ScheduledTask fromJson(const QJsonObject& object);
    /// "Restart the server"
    QString describeAction() const;
    /// "Every day at 04:00", "Every 2 hours while the server runs"
    QString describeSchedule() const;
    /// whether the action only makes sense while the server runs
    bool needsRunningServer() const { return action != Action::Start && action != Action::Backup; }
};

/**
 * Runs the scheduled tasks of a server: restarts (announced to the players), stops, starts,
 * backups and console commands, every day at set times or every few minutes while the server runs.
 */
class ServerScheduler : public QObject {
    Q_OBJECT
   public:
    explicit ServerScheduler(ServerInstance* instance);

    QList<ScheduledTask> tasks() const { return m_tasks; }
    void setTasks(const QList<ScheduledTask>& tasks);
    /// when the task runs next, invalid if it doesn't (disabled, or waiting for the server to start)
    QDateTime nextRun(const QString& id) const { return m_next.value(id); }
    void runNow(const ScheduledTask& task);

    /// The next time a daily task runs after the given moment
    static QDateTime nextDailyRun(const ScheduledTask& task, const QDateTime& after);

   signals:
    void tasksChanged();

   private:
    void load();
    void save();
    void tick();
    void serverStateChanged();
    QDateTime computeNext(const ScheduledTask& task, const QDateTime& after) const;
    void warnPlayers(const ScheduledTask& task, qint64 secondsLeft);
    void execute(const ScheduledTask& task);

    ServerInstance* m_instance;
    QTimer m_timer;
    QList<ScheduledTask> m_tasks;
    QHash<QString, QDateTime> m_next;
    QHash<QString, QDateTime> m_lastRun;
    QHash<QString, qint64> m_lastWarning;
};

}  // namespace Server
