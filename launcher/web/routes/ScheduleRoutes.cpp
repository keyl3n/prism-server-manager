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

#include "web/Routes.h"

#include <QJsonArray>

#include "server/ServerScheduler.h"

namespace Web {

using Server::ScheduledTask;

void addScheduleRoutes(Router& router, Services&)
{
    router.get("/api/servers/:server/schedule", [](const CallPtr& call) {
        auto* scheduler = call->server->scheduler();
        QJsonArray tasks;
        for (const auto& task : scheduler->tasks()) {
            auto object = task.toJson();
            const auto next = scheduler->nextRun(task.id);
            object["commands"] = call->shownText(task.commands);
            object["what"] = call->shown(task.describeAction());
            object["when"] = task.describeSchedule();
            object["next"] = next.isValid() ? next.toString(Qt::ISODate) : QString();
            object["needsRunning"] = task.needsRunningServer();
            tasks.append(object);
        }
        call->ok({ { "tasks", tasks }, { "running", call->server->isRunning() } });
    });

    router.post("/api/servers/:server/schedule/set", [](const CallPtr& call) {
        const auto object = call->body["task"].toObject();
        auto task = ScheduledTask::fromJson(object);
        if (task.action == ScheduledTask::Action::Command && task.commands.trimmed().isEmpty()) {
            call->fail(400, tr("Enter the commands to run."));
            return;
        }
        if (task.repeat == ScheduledTask::Repeat::Daily && task.days.isEmpty()) {
            call->fail(400, tr("Choose at least one day."));
            return;
        }
        auto* scheduler = call->server->scheduler();
        auto tasks = scheduler->tasks();
        const auto found = std::ranges::find_if(tasks, [&](const ScheduledTask& known) { return known.id == task.id; });
        if (found != tasks.end()) {
            *found = task;
        } else if (!object["id"].toString().isEmpty()) {
            call->fail(404, tr("The task isn't there any more."));
            return;
        } else {
            tasks.append(task);
        }
        scheduler->setTasks(tasks);
        call->ok();
    });

    router.post("/api/servers/:server/schedule/remove", [](const CallPtr& call) {
        auto* scheduler = call->server->scheduler();
        auto tasks = scheduler->tasks();
        tasks.removeIf([&](const ScheduledTask& task) { return task.id == call->body["id"].toString(); });
        scheduler->setTasks(tasks);
        call->ok();
    });

    router.post("/api/servers/:server/schedule/run", [](const CallPtr& call) {
        auto* scheduler = call->server->scheduler();
        for (const auto& task : scheduler->tasks()) {
            if (task.id == call->body["id"].toString()) {
                if (task.needsRunningServer() && !call->server->isRunning()) {
                    call->fail(409, tr("The server isn't running."));
                } else {
                    scheduler->runNow(task);
                    call->ok();
                }
                return;
            }
        }
        call->fail(404, tr("The task isn't there any more."));
    });
}

}  // namespace Web
