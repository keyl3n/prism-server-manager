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
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <functional>
#include <optional>

#include "Router.h"
#include "net/NetJob.h"
#include "tasks/Task.h"

namespace Web {

/// Does one thing after the other. Each step makes its task when it's its turn, or does its work right away.
class Steps : public Task {
    Q_OBJECT
   public:
    /// Returns the task of the step, or nullptr if it is done already. Sets the error if it can't be done.
    using Step = std::function<Task::Ptr(QString& error)>;

    /// Failures of optional steps end up in the notes of the job
    void add(Step step) { m_steps.append(std::move(step)); }

    /// something to tell in the end
    void note(const QString& text) { m_notes.append(text); }
    const QStringList& notes() const { return m_notes; }
    /// Nothing else may be done with the server at the same time
    bool changesServer = true;
    /// extra data for the page that started it
    QJsonObject result;

    bool canAbort() const override { return !m_current || m_current->canAbort(); }

   public slots:
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void next();

    // downloads that fail must not ask the person at the computer whether to try again
    std::optional<NetJob::Quiet> m_quiet;
    QList<Step> m_steps;
    QStringList m_notes;
    Task::Ptr m_current;
    bool m_aborted = false;
};

/// Does something slow in another thread, like copying a folder
class Work : public Task {
    Q_OBJECT
   public:
    /// The function returns what went wrong, or nothing
    Work(QString status, std::function<QString()> work) : m_text(std::move(status)), m_work(std::move(work)) {}

   protected:
    void executeTask() override;

   private:
    QString m_text;
    std::function<QString()> m_work;
};

/// The long tasks that were started in the web panel. The pages ask for their progress, like the progress dialogs show it.
class Jobs : public QObject {
    Q_OBJECT
   public:
    using QObject::QObject;
    ~Jobs() override;

    /// Starts the steps and answers with the ID of the job
    void run(const CallPtr& call, const QString& title, std::unique_ptr<Steps> steps);

    QJsonArray toJson(const Call& call) const;
    /// Returns false if there is no such job for the login, or it can't be stopped
    bool abort(const Call& call, const QString& id);
    /// Whether something that was started here still changes the server
    bool isBusy(const QString& serverId) const;

   private:
    struct Job {
        QString id;
        QString title;
        QString serverId;
        QString user;
        std::shared_ptr<Steps> task;
        QDateTime finished;
    };
    /// Whether the login may know about it
    static bool isFor(const Call& call, const Job& job);
    void removeOld();

    QList<Job> m_jobs;
};

}  // namespace Web
