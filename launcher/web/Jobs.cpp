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

#include "Jobs.h"

#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>
#include <algorithm>

namespace Web {

void Steps::executeTask()
{
    m_quiet.emplace();
    connect(this, &Task::finished, this, [this] { m_quiet.reset(); });
    next();
}

void Steps::next()
{
    while (!m_steps.isEmpty()) {
        const auto step = m_steps.takeFirst();
        QString error;
        m_current = step(error);
        if (!error.isEmpty()) {
            m_current.reset();
            emitFailed(error);
            return;
        }
        if (!m_current) {
            continue;
        }
        auto* task = m_current.get();
        const auto done = [this, task] {
            if (m_current.get() != task) {
                return;
            }
            for (const auto& warning : task->warnings()) {
                note(warning);
            }
            const auto state = task->getState();
            const auto reason = task->failReason();
            m_current.reset();
            if (state == Task::State::AbortedByUser || (m_aborted && state != Task::State::Succeeded)) {
                emitAborted();
            } else if (state == Task::State::Failed) {
                emitFailed(reason);
            } else if (m_aborted) {
                emitAborted();
            } else {
                next();
            }
        };
        if (task->isFinished()) {
            // the queue keeps deep recursion away
            QMetaObject::invokeMethod(this, done, Qt::QueuedConnection);
            return;
        }
        connect(task, &Task::finished, this, done, Qt::QueuedConnection);
        connect(task, &Task::status, this, &Task::setStatus);
        connect(task, &Task::details, this, &Task::setDetails);
        connect(task, &Task::progress, this, &Task::setProgress);
        setStatus(task->getStatus());
        setDetails(task->getDetails());
        setProgress(task->getProgress(), task->getTotalProgress());
        if (!task->isRunning()) {
            task->start();
        }
        return;
    }
    emitSucceeded();
}

bool Steps::abort()
{
    m_aborted = true;
    if (!m_current) {
        return true;
    }
    return m_current->canAbort() && m_current->abort();
}

void Work::executeTask()
{
    setStatus(m_text);
    // it goes on in the thread if this is gone
    QThreadPool::globalInstance()->start([guard = QPointer<Work>(this), work = m_work] {
        const auto problem = work();
        QMetaObject::invokeMethod(
            qApp,
            [guard, problem] {
                if (!guard) {
                    return;
                }
                if (problem.isEmpty()) {
                    guard->emitSucceeded();
                } else {
                    guard->emitFailed(problem);
                }
            },
            Qt::QueuedConnection);
    });
}

Jobs::~Jobs()
{
    for (const auto& job : m_jobs) {
        job.task->disconnect(this);
        if (job.task->isRunning()) {
            job.task->abort();
        }
    }
}

void Jobs::run(const CallPtr& call, const QString& title, std::unique_ptr<Steps> steps)
{
    removeOld();
    Job job;
    job.id = QString::fromLatin1(randomToken().left(16));
    job.title = title;
    job.serverId = call->server ? call->server->id() : QString();
    job.user = call->user;
    job.task = std::move(steps);
    m_jobs.append(job);
    connect(job.task.get(), &Task::finished, this, [this, id = job.id] {
        for (auto& finished : m_jobs) {
            if (finished.id == id) {
                finished.finished = QDateTime::currentDateTimeUtc();
            }
        }
    });
    call->ok({ { "job", job.id } });
    QMetaObject::invokeMethod(job.task.get(), &Task::start, Qt::QueuedConnection);
}

bool Jobs::isFor(const Call& call, const Job& job)
{
    // the ones without a server add one, which not everybody will see
    return job.serverId.isEmpty() ? !call.servers || job.user == call.user : call.maySee(job.serverId);
}

QJsonArray Jobs::toJson(const Call& call) const
{
    QJsonArray array;
    for (const auto& job : m_jobs) {
        if (!isFor(call, job)) {
            continue;
        }
        auto* task = job.task.get();
        QString state = "running";
        if (task->isFinished()) {
            state = task->wasSuccessful() ? "succeeded" : task->getState() == Task::State::Failed ? "failed" : "aborted";
        }
        QJsonArray notes;
        for (const auto& note : task->notes()) {
            notes.append(call.shown(note));
        }
        array.append(QJsonObject{ { "id", job.id },
                                  { "title", job.title },
                                  { "server", job.serverId },
                                  { "mine", job.user == call.user },
                                  { "state", state },
                                  { "status", call.shown(task->getStatus()) },
                                  { "details", call.shown(task->getDetails()) },
                                  { "progress", task->getProgress() },
                                  { "total", task->getTotalProgress() },
                                  { "canAbort", task->isRunning() && task->canAbort() },
                                  { "error", call.shown(task->failReason()) },
                                  { "notes", notes },
                                  { "result", task->isFinished() ? task->result : QJsonObject() } });
    }
    return array;
}

bool Jobs::abort(const Call& call, const QString& id)
{
    for (const auto& job : m_jobs) {
        if (job.id == id && isFor(call, job) && job.task->isRunning()) {
            return job.task->abort();
        }
    }
    return false;
}

bool Jobs::isBusy(const QString& serverId) const
{
    return std::ranges::any_of(m_jobs, [&](const Job& job) { return job.serverId == serverId && job.task->changesServer && !job.task->isFinished(); });
}

void Jobs::removeOld()
{
    const auto now = QDateTime::currentDateTimeUtc();
    m_jobs.removeIf([&](const Job& job) { return job.finished.isValid() && job.finished.secsTo(now) > 10 * 60; });
}

}  // namespace Web
