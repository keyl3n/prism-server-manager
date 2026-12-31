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

#include <QHash>
#include <QList>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <vector>

#include "ContentUpdates.h"
#include "modplatform/CheckUpdateTask.h"
#include "net/NetJob.h"
#include "tasks/Task.h"

class ServerInstance;

namespace Server {

/**
 * Finds newer versions of the plugins or mods of a server without asking anything, for the check in the background and for
 * the web panel. The dialog of the desktop asks which site each unknown file is from, this looks on all of them.
 *
 * It succeeds even when sites can't be reached; problems() tells what couldn't be checked.
 */
class ContentUpdateTask : public Task {
    Q_OBJECT
   public:
    enum class Mode {
        /// only looks. What is found out about files of unknown origin isn't written down.
        Check,
        /// the found updates can be installed with their tasks
        Install
    };

    struct Found {
        ContentUpdate update;
        QString changelog;
        /// installs the update, only for Mode::Install
        Task::Ptr install;
    };
    struct Problem {
        QString file;
        QString name;
        QString reason;
        /// where to get the update by hand, may be empty
        QUrl url;
    };

    ContentUpdateTask(ServerInstance* instance, Mode mode, QStringList files = {});
    ~ContentUpdateTask() override;

    /// Whether there are sites with plugins or mods for the server
    static bool supports(ServerInstance* instance);

    const QList<Found>& found() const { return m_found; }
    const QList<Problem>& problems() const { return m_problems; }
    /// No file could be recognized by any site. This also happens without a connection to the internet.
    bool nothingRecognized() const { return m_recognized == 0 && m_candidates > 0; }

    bool canAbort() const override { return true; }

   public slots:
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    using Provider = ModPlatform::ResourceProvider;

    void waitForFolder();
    void begin();
    void identify(Provider provider);
    void check(Provider provider);
    void checkLuckPerms();
    void startStep(const Task::Ptr& task);
    void runCheck(CheckUpdateTask* task, const QString& providerName);
    void next();

    ServerInstance* m_instance;
    Mode m_mode;
    QStringList m_files;

    NetJob::Quiet m_quiet;
    QTemporaryDir m_index;
    QTimer m_wait;
    int m_waited = 0;
    /// keeps the resources alive, the model may drop them when the folder changes
    QList<Resource::Ptr> m_resources;
    QList<Resource*> m_unknown;
    QHash<Provider, QList<Resource*>> m_known;
    QList<Resource*> m_luckPerms;
    std::vector<Version> m_gameVersions;

    QList<std::function<void()>> m_steps;
    Task::Ptr m_current;
    bool m_aborted = false;

    QList<Found> m_found;
    QList<Problem> m_problems;
    qsizetype m_candidates = 0;
    qsizetype m_recognized = 0;
};

}  // namespace Server
