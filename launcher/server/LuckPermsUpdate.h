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
#include <QMap>
#include <QUrl>

#include <optional>

#include "modplatform/CheckUpdateTask.h"
#include "net/NetJob.h"
#include "server/ServerType.h"
#include "tasks/Task.h"

class Resource;
class ResourceFolderModel;

/// Updates of LuckPerms come from luckperms.net, which has every build. Modrinth only gets some of them, so most LuckPerms jars
/// can't be found there.
namespace Server::LuckPerms {

/// What the download page of luckperms.net shows: the newest build and where to get it for each platform
inline constexpr auto s_metadataUrl = "https://metadata.luckperms.net/data/all";
inline constexpr auto s_downloadPage = "https://luckperms.net/download";

struct Change {
    QString version;
    QString title;
    QString commit;
};

struct Release {
    QString version;
    QDateTime published;
    /// by platform: "bukkit", "bukkit-legacy", "velocity", "fabric", "forge", "neoforge", ...
    QMap<QString, QUrl> downloads;
    /// the changes of the newest builds, newest first
    QList<Change> changes;

    static std::optional<Release> parse(const QByteArray& json, QString* error = nullptr);
};

/// Whether the resource is the LuckPerms plugin or mod
bool isLuckPerms(const Resource* resource);

/// The build a server needs ("bukkit", "velocity", ...), by its software, or by the name of the installed file for others
QString platformFor(Server::Type type, const QString& fileName);

/// Whether the version is newer than the installed one. A version that couldn't be read is older than all of them.
bool isNewer(const QString& version, const QString& installed);

/// The changes since the installed version, as HTML
QString changelog(const Release& release, const QString& installed);

/// Whether the jar is LuckPerms of the version. Builds whose version can't be read count as that version.
bool isLuckPermsJar(const QString& path, const QString& version);

/**
 * Puts a downloaded jar in the place of the installed one once it turned out to be LuckPerms of the version.
 * Returns what went wrong otherwise; the download is removed then and the installed jar stays, so the server
 * never ends up with two copies of LuckPerms or none.
 */
QString install(const QString& downloaded, const QString& version, const QString& installed, const QString& target);

/// Finds updates of LuckPerms jars on luckperms.net, for the update check of the plugins and mods pages
class CheckUpdate : public CheckUpdateTask {
    Q_OBJECT

   public:
    CheckUpdate(QList<Resource*>& resources, std::vector<Version>& gameVersions, ResourceFolderModel* resourceModel);

   public slots:
    bool abort() override;

   protected slots:
    void executeTask() override;

   private:
    void checkResponse();

    NetJob::Ptr m_job;
    QByteArray* m_response = nullptr;
};

/// Downloads a build of LuckPerms and puts it in the place of the installed jar
class UpdateTask : public Task {
    Q_OBJECT

   public:
    UpdateTask(QUrl url,
               QString version,
               QString installedPath,
               QString targetPath,
               QString metadataSlug,
               ResourceFolderModel* resourceModel);

    bool canAbort() const override { return true; }

   public slots:
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void downloaded();

    QUrl m_url;
    QString m_version;
    QString m_installedPath;
    QString m_targetPath;
    QString m_metadataSlug;
    ResourceFolderModel* m_resourceModel;
    NetJob::Ptr m_job;
};

}  // namespace Server::LuckPerms
