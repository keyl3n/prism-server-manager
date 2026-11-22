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

#include "ServerScheduler.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QUuid>

#include "Application.h"
#include "server/ServerBackups.h"
#include "server/ServerInstance.h"
#include "settings/SettingsObject.h"

namespace Server {

namespace {
QString actionId(ScheduledTask::Action action)
{
    switch (action) {
        case ScheduledTask::Action::Restart:
            return "restart";
        case ScheduledTask::Action::Stop:
            return "stop";
        case ScheduledTask::Action::Start:
            return "start";
        case ScheduledTask::Action::Backup:
            return "backup";
        case ScheduledTask::Action::Command:
            return "command";
    }
    return "restart";
}

ScheduledTask::Action actionFromId(const QString& id)
{
    if (id == "stop") {
        return ScheduledTask::Action::Stop;
    }
    if (id == "start") {
        return ScheduledTask::Action::Start;
    }
    if (id == "backup") {
        return ScheduledTask::Action::Backup;
    }
    if (id == "command") {
        return ScheduledTask::Action::Command;
    }
    return ScheduledTask::Action::Restart;
}

/// how long before a restart or stop the players are told, in seconds
const QList<qint64> s_warningPoints = { 3600, 1800, 900, 600, 300, 180, 120, 60, 30, 10, 5, 4, 3, 2, 1 };

/// a run that was missed by more than this (the computer was asleep, the manager closed) is skipped
constexpr qint64 s_maxLateSeconds = 5 * 60;

QString inTime(qint64 seconds)
{
    if (seconds >= 60) {
        const auto minutes = (seconds + 30) / 60;
        return minutes == 1 ? QString("1 minute") : QString("%1 minutes").arg(minutes);
    }
    return seconds == 1 ? QString("1 second") : QString("%1 seconds").arg(seconds);
}
}  // namespace

QJsonObject ScheduledTask::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["enabled"] = enabled;
    object["action"] = actionId(action);
    if (action == Action::Command) {
        object["commands"] = commands;
    }
    object["repeat"] = repeat == Repeat::Daily ? "daily" : "interval";
    object["time"] = time.toString("HH:mm");
    QJsonArray dayList;
    for (auto day : days) {
        dayList.append(day);
    }
    object["days"] = dayList;
    object["intervalMinutes"] = intervalMinutes;
    object["warnMinutes"] = warnMinutes;
    return object;
}

ScheduledTask ScheduledTask::fromJson(const QJsonObject& object)
{
    ScheduledTask task;
    task.id = object.value("id").toString();
    if (task.id.isEmpty()) {
        task.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    task.enabled = object.value("enabled").toBool(true);
    task.action = actionFromId(object.value("action").toString());
    task.commands = object.value("commands").toString();
    task.repeat = object.value("repeat").toString() == "interval" ? Repeat::Interval : Repeat::Daily;
    auto time = QTime::fromString(object.value("time").toString(), "HH:mm");
    task.time = time.isValid() ? time : QTime(4, 0);
    if (object.contains("days")) {
        task.days.clear();
        for (const auto& day : object.value("days").toArray()) {
            if (day.toInt() >= 1 && day.toInt() <= 7) {
                task.days.append(day.toInt());
            }
        }
    }
    task.intervalMinutes = qMax(1, object.value("intervalMinutes").toInt(60));
    task.warnMinutes = qBound(0, object.value("warnMinutes").toInt(5), 60);
    return task;
}

QString ScheduledTask::describeAction() const
{
    switch (action) {
        case Action::Restart:
            return QObject::tr("Restart the server");
        case Action::Stop:
            return QObject::tr("Stop the server");
        case Action::Start:
            return QObject::tr("Start the server");
        case Action::Backup:
            return QObject::tr("Back up the server");
        case Action::Command: {
            auto lines = commands.split('\n', Qt::SkipEmptyParts);
            if (lines.isEmpty()) {
                return QObject::tr("Run commands (none set)");
            }
            if (lines.size() == 1) {
                return QObject::tr("Run \"%1\"").arg(lines.first().trimmed());
            }
            return QObject::tr("Run \"%1\" and %n more command(s)", "", lines.size() - 1).arg(lines.first().trimmed());
        }
    }
    return {};
}

QString ScheduledTask::describeSchedule() const
{
    if (repeat == Repeat::Interval) {
        if (intervalMinutes % 60 == 0) {
            return QObject::tr("Every %n hour(s) while the server runs", "", intervalMinutes / 60);
        }
        return QObject::tr("Every %n minute(s) while the server runs", "", intervalMinutes);
    }
    const auto timeText = QLocale().toString(time, QLocale::ShortFormat);
    auto sorted = days;
    std::sort(sorted.begin(), sorted.end());
    if (sorted.size() == 7) {
        return QObject::tr("Every day at %1").arg(timeText);
    }
    if (sorted.isEmpty()) {
        return QObject::tr("Never (no days chosen)");
    }
    if (sorted == QList<int>{ 1, 2, 3, 4, 5 }) {
        return QObject::tr("Weekdays at %1").arg(timeText);
    }
    if (sorted == QList<int>{ 6, 7 }) {
        return QObject::tr("Weekends at %1").arg(timeText);
    }
    QStringList names;
    for (auto day : sorted) {
        names << QLocale().dayName(day, QLocale::ShortFormat);
    }
    return QObject::tr("%1 at %2").arg(names.join(", "), timeText);
}

ServerScheduler::ServerScheduler(ServerInstance* instance) : QObject(instance), m_instance(instance)
{
    load();
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &ServerScheduler::tick);
    m_timer.start();
    connect(instance, &ServerInstance::serverStateChanged, this, &ServerScheduler::serverStateChanged);
}

void ServerScheduler::load()
{
    m_tasks.clear();
    auto json = QJsonDocument::fromJson(m_instance->settings()->get("ScheduledTasks").toString().toUtf8());
    for (const auto& value : json.array()) {
        m_tasks.append(ScheduledTask::fromJson(value.toObject()));
    }
    m_next.clear();
    m_lastWarning.clear();
}

void ServerScheduler::save()
{
    QJsonArray array;
    for (const auto& task : m_tasks) {
        array.append(task.toJson());
    }
    m_instance->settings()->set("ScheduledTasks", QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
}

void ServerScheduler::setTasks(const QList<ScheduledTask>& tasks)
{
    m_tasks = tasks;
    m_next.clear();
    m_lastWarning.clear();
    save();
    tick();
    emit tasksChanged();
}

QDateTime ServerScheduler::nextDailyRun(const ScheduledTask& task, const QDateTime& after)
{
    if (task.days.isEmpty()) {
        return {};
    }
    for (int i = 0; i <= 7; i++) {
        QDateTime candidate(after.date().addDays(i), task.time);
        if (candidate > after && task.days.contains(candidate.date().dayOfWeek())) {
            return candidate;
        }
    }
    return {};
}

QDateTime ServerScheduler::computeNext(const ScheduledTask& task, const QDateTime& after) const
{
    if (!task.enabled) {
        return {};
    }
    if (task.repeat == ScheduledTask::Repeat::Daily) {
        return nextDailyRun(task, after);
    }
    // intervals count while the server runs, from its start or the last run
    if (m_instance->serverState() != ServerInstance::ServerState::Running) {
        return {};
    }
    auto base = m_lastRun.value(task.id);
    const auto started = m_instance->startedAt();
    if (!base.isValid() || (started.isValid() && base < started)) {
        base = started.isValid() ? started : after;
    }
    auto next = base.addSecs(task.intervalMinutes * 60LL);
    return next > after ? next : after.addSecs(1);
}

void ServerScheduler::serverStateChanged()
{
    // interval tasks start counting when the server is up, and stop when it isn't
    for (const auto& task : m_tasks) {
        if (task.repeat == ScheduledTask::Repeat::Interval) {
            m_next.remove(task.id);
            m_lastWarning.remove(task.id);
        }
    }
    emit tasksChanged();
}

void ServerScheduler::tick()
{
    const auto now = QDateTime::currentDateTime();
    bool changed = false;
    for (const auto& task : m_tasks) {
        if (!task.enabled) {
            continue;
        }
        auto next = m_next.value(task.id);
        if (!next.isValid()) {
            next = computeNext(task, now);
            if (!next.isValid()) {
                continue;
            }
            m_next[task.id] = next;
            changed = true;
        }
        // in milliseconds: whole seconds would count a run as due up to a second early
        const auto leftMs = now.msecsTo(next);
        if (leftMs > 0) {
            warnPlayers(task, (leftMs + 999) / 1000);
            continue;
        }
        m_lastWarning.remove(task.id);
        if (-leftMs <= s_maxLateSeconds * 1000) {
            execute(task);
            m_lastRun[task.id] = now;
        } else {
            qDebug() << "Skipping the scheduled task" << task.describeAction() << "of" << m_instance->name() << "that was due at" << next;
        }
        // the next run comes after this one, never this one again
        m_next[task.id] = computeNext(task, qMax(now, next));
        changed = true;
    }
    if (changed) {
        emit tasksChanged();
    }
}

void ServerScheduler::warnPlayers(const ScheduledTask& task, qint64 secondsLeft)
{
    if ((task.action != ScheduledTask::Action::Restart && task.action != ScheduledTask::Action::Stop) || task.warnMinutes <= 0) {
        return;
    }
    // proxies have no chat to announce it in
    if (m_instance->serverState() != ServerInstance::ServerState::Running || m_instance->typeInfo().proxy) {
        return;
    }
    const qint64 warnSeconds = task.warnMinutes * 60LL;
    const auto last = m_lastWarning.value(task.id, std::numeric_limits<qint64>::max());
    for (auto point : s_warningPoints) {
        if (point > warnSeconds || secondsLeft > point || point >= last) {
            continue;
        }
        // the first announcement may come late, when the task was set up shortly before it runs
        const auto text = task.action == ScheduledTask::Action::Restart ? QString("Server restarting in %1").arg(inTime(secondsLeft))
                                                                        : QString("Server stopping in %1").arg(inTime(secondsLeft));
        m_instance->sendCommand("say " + text);
        m_lastWarning[task.id] = point;
        return;
    }
}

void ServerScheduler::runNow(const ScheduledTask& task)
{
    execute(task);
    m_lastRun[task.id] = QDateTime::currentDateTime();
    m_next.remove(task.id);
    m_lastWarning.remove(task.id);
    emit tasksChanged();
}

void ServerScheduler::execute(const ScheduledTask& task)
{
    const bool running = m_instance->isRunning();
    const bool up = m_instance->serverState() == ServerInstance::ServerState::Running;
    switch (task.action) {
        case ScheduledTask::Action::Restart:
            // a server that is still starting up was just (re)started
            if (up) {
                m_instance->logToConsole(tr("Restarting the server as scheduled."));
                APPLICATION->restart(m_instance);
            }
            break;
        case ScheduledTask::Action::Stop:
            if (running) {
                m_instance->logToConsole(tr("Stopping the server as scheduled."));
                APPLICATION->stop(m_instance);
            }
            break;
        case ScheduledTask::Action::Start:
            if (!running) {
                qDebug() << "Starting" << m_instance->name() << "as scheduled";
                APPLICATION->launch(m_instance);
            }
            break;
        case ScheduledTask::Action::Backup: {
            QString error;
            if (auto backup = m_instance->backups()->create(Backup::Reason::Scheduled, &error)) {
                m_instance->logToConsole(tr("Backing up the server as scheduled."));
                backup->start();
            } else {
                m_instance->logToConsole(tr("The scheduled backup was skipped: %1").arg(error), MessageLevel::Warning);
            }
            break;
        }
        case ScheduledTask::Action::Command:
            if (up) {
                for (const auto& line : task.commands.split('\n', Qt::SkipEmptyParts)) {
                    auto command = line.trimmed();
                    if (command.startsWith('/')) {
                        command = command.mid(1);
                    }
                    if (!command.isEmpty()) {
                        m_instance->sendCommand(command);
                    }
                }
            }
            break;
    }
}

}  // namespace Server
