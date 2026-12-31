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

#include "UpdateChecker.h"

#include <algorithm>
#include <chrono>

#include "InstanceList.h"
#include "ServerInstance.h"
#include "settings/SettingsObject.h"

namespace Server {

using namespace std::chrono_literals;

void UpdateChecker::registerSettings(SettingsObject* settings)
{
    settings->registerSetting("CheckContentUpdates", true);
    settings->registerSetting("ContentUpdateInterval", 24);  // hours
}

UpdateChecker::UpdateChecker(SettingsObject* settings, InstanceList* instances) : m_settings(settings), m_instances(instances)
{
    // not while everything is starting
    m_timer.setInterval(1min);
    connect(&m_timer, &QTimer::timeout, this, &UpdateChecker::tick);
    m_timer.start();
}

UpdateChecker::~UpdateChecker()
{
    if (m_task) {
        m_task->disconnect(this);
        m_task->abort();
    }
}

void UpdateChecker::check(ServerInstance* instance)
{
    if (!instance || isChecking(instance) || !ContentUpdateTask::supports(instance)) {
        return;
    }
    m_queue.append(instance->id());
    next();
}

void UpdateChecker::tick()
{
    if (m_task || !m_queue.isEmpty() || !m_settings->get("CheckContentUpdates").toBool()) {
        return;
    }
    const auto now = QDateTime::currentDateTimeUtc();
    const auto interval = std::chrono::hours(std::max(1, m_settings->get("ContentUpdateInterval").toInt()));
    for (int i = 0; i < m_instances->count(); i++) {
        auto* instance = dynamic_cast<ServerInstance*>(m_instances->at(i));
        if (!instance || !ContentUpdateTask::supports(instance) || m_tryAgain.value(instance->id()) > now) {
            continue;
        }
        const auto checked = instance->contentUpdatesChecked();
        // a clock that was wrong must not put this off for years
        if (!checked.isValid() || checked.addDuration(interval) <= now || checked > now) {
            check(instance);
            return;  // the others follow with the next ticks
        }
    }
}

void UpdateChecker::next()
{
    while (!m_task && !m_queue.isEmpty()) {
        m_current = dynamic_cast<ServerInstance*>(m_instances->getInstanceById(m_queue.takeFirst()));
        if (!m_current) {
            continue;  // deleted in the meantime
        }
        m_task = makeShared<ContentUpdateTask>(m_current, ContentUpdateTask::Mode::Check);
        connect(m_current, &QObject::destroyed, m_task.get(), &Task::abort);
        // the task may still be in the middle of something when it says that it's done
        connect(m_task.get(), &Task::finished, this, &UpdateChecker::finished, Qt::QueuedConnection);
        m_task->start();
    }
}

void UpdateChecker::finished()
{
    const auto task = m_task;
    m_task.reset();
    ServerInstance* instance = m_current;
    m_current.clear();

    if (instance && task && task->wasSuccessful()) {
        if (task->nothingRecognized()) {
            m_tryAgain.insert(instance->id(), QDateTime::currentDateTimeUtc().addDuration(1h));
        } else {
            m_tryAgain.remove(instance->id());
            const auto old = instance->contentUpdates();
            QList<ContentUpdate> updates;
            for (const auto& found : task->found()) {
                updates.append(found.update);
            }
            // what couldn't be checked this time is still outdated
            for (const auto& problem : task->problems()) {
                const auto known = std::ranges::find(old, problem.file, &ContentUpdate::file);
                if (known != old.end() && std::ranges::find(updates, problem.file, &ContentUpdate::file) == updates.end()) {
                    updates.append(*known);
                }
            }
            std::ranges::sort(updates, [](const auto& a, const auto& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
            instance->setContentUpdates(updates);

            const bool isNew = std::ranges::any_of(updates, [&old](const ContentUpdate& update) {
                return std::ranges::none_of(
                    old, [&update](const ContentUpdate& known) { return known.file == update.file && known.newVersion == update.newVersion; });
            });
            if (isNew) {
                emit updatesFound(instance);
            }
        }
    }
    if (instance) {
        emit checkFinished(instance);
    }
    next();
}

}  // namespace Server
