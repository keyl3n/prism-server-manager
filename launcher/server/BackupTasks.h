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

#include <QFutureWatcher>
#include <QTimer>

#include "server/ServerBackups.h"
#include "tasks/Task.h"

class ServerInstance;

namespace Server {

/// Writes a backup archive. See ServerBackups for how running servers are handled.
class BackupTask : public Task {
    Q_OBJECT
   public:
    BackupTask(ServerInstance* instance, ServerBackups* backups, QString target, Backup::Contents contents);
    ~BackupTask() override;

    QString target() const { return m_target; }

   protected:
    void executeTask() override;
    bool abort() override;

   private:
    enum class Waiting { Nothing, JavaSave, BedrockSave };

    void serverOutput(const QStringList& lines);
    void serverStateChanged();
    void stopWaiting();
    void copyBedrockFiles(const QString& fileList);
    void startZip(const QString& root, const QFileInfoList& files);
    void zipFinished(bool success, const QString& reason, bool aborted);
    void resumeSaving();
    void finish(bool success, const QString& reason, bool aborted = false);

    ServerInstance* m_instance;
    ServerBackups* m_backups;
    QString m_target;
    Backup::Contents m_contents;

    Waiting m_waiting = Waiting::Nothing;
    bool m_expectFileList = false;
    bool m_savingPaused = false;
    QString m_staging;
    QTimer m_timeout;
    QTimer m_bedrockPoll;
    QMetaObject::Connection m_outputConnection;
    QMetaObject::Connection m_stateConnection;
    QFutureWatcher<QString> m_copyWatcher;
    Task::Ptr m_zip;
};

/// Puts the worlds and files of a backup back into the server folder. The server has to be stopped.
class RestoreTask : public Task {
    Q_OBJECT
   public:
    RestoreTask(ServerInstance* instance, Backup backup);

   protected:
    void executeTask() override;
    bool abort() override;

   private:
    ServerInstance* m_instance;
    Backup m_backup;
    Task::Ptr m_extract;
};

}  // namespace Server
