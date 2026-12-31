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
#include <QFileInfoList>
#include <QObject>
#include <QTimer>

#include "tasks/Task.h"

class ServerInstance;

namespace Server {

struct Backup {
    enum class Contents { Worlds, Server };
    enum class Reason { Manual, Scheduled, Update, Restore };

    QString path;
    QDateTime created;
    Contents contents = Contents::Server;
    Reason reason = Reason::Manual;
    qint64 size = 0;
    /// The server that made it, see ServerBackups::makerId(). Empty for backups of earlier versions and files with other names.
    QString maker;
    /// Whether it belongs to the server whose list it is in, because servers can share a folder for their backups
    bool own = true;

    bool isAutomatic() const { return reason != Reason::Manual; }
    static QString contentsName(Contents contents);
    static QString reasonName(Reason reason);
    /// "2026-11-21_16-47-15_worlds_manual_1a2b3c4d.zip"
    static QString fileName(const QDateTime& created, Contents contents, Reason reason, const QString& maker);
    /// Reads a backup's details from its file name. Files with other names count as manual backups of the whole server.
    static Backup fromFile(const QFileInfo& file);

    /// Whether it belongs to a server. "sharing" are the makers of the other servers that use the same folder, and defaultFolder is
    /// true if that is the one inside of the server's own folder.
    bool isOf(const QString& server, const QStringList& sharing, bool defaultFolder) const;
};

/// Folders that the server software creates again and that are left out of whole-server backups
const QStringList& backupExcludedFolders();

/**
 * The backups of a server: zip archives of its worlds or of the whole server folder.
 *
 * Backups of a running server turn off automatic saving while the files are read ("save-off" and
 * "save-all flush" on Java servers, "save hold" on Bedrock), so the worlds in the backup are consistent.
 */
class ServerBackups : public QObject {
    Q_OBJECT
   public:
    explicit ServerBackups(ServerInstance* instance);

    QString folder() const;
    Backup::Contents defaultContents() const;
    /// newest first. Includes those of other servers if they are in the same folder.
    QList<Backup> list() const;
    /// The other servers that keep their backups in the same folder
    QList<ServerInstance*> sharingServers() const;
    /// Tells apart the backups of different servers. It is the start of the UUID, which stays the same when a server is renamed.
    static QString makerId(const ServerInstance& server);
    /// The server that made a backup, or nullptr if it is gone or the backup doesn't tell
    static ServerInstance* makerOf(const Backup& backup);
    /// Why a backup was made, and for which server if it isn't one of this server
    QString describe(const Backup& backup) const;
    /// true while a backup or restore runs
    bool isBusy() const { return m_task != nullptr; }
    /// The server must not be started while its files are replaced
    bool isRestoring() const { return m_task && m_restoring; }
    Task::Ptr currentTask() const { return m_task; }

    /// Starts a backup. Returns nullptr (and sets error) if it can't be made right now.
    Task::Ptr create(Backup::Reason reason, QString* error = nullptr);
    /// Starts restoring a backup. The server has to be stopped.
    Task::Ptr restore(const Backup& backup, QString* error = nullptr);
    bool remove(const Backup& backup);
    /// Deletes the oldest automatic backups of this server beyond the number to keep
    void prune();
    /// true if there is anything to back up yet
    bool hasWorlds() const;

    /// files to put into a backup, relative to the server folder
    QFileInfoList collectFiles(Backup::Contents contents) const;
    /// the world folders, relative to the server folder
    QStringList worldFolders() const;

   signals:
    void changed();
    void busyChanged(bool busy);
    /// a backup or restore finished; message is shown in the console
    void finished(bool success, const QString& message);

   private:
    QString defaultFolder() const;
    Task::Ptr track(Task::Ptr task, const QString& successMessage);
    void checkAutomaticBackup();

    ServerInstance* m_instance;
    Task::Ptr m_task;
    bool m_restoring = false;
    QTimer m_automaticTimer;
    bool m_playedSinceBackup = false;
};

}  // namespace Server
