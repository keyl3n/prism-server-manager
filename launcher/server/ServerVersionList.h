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
#include <QList>
#include <QUrl>
#include <functional>
#include <memory>

#include "BaseVersion.h"
#include "BaseVersionList.h"
#include "server/Expected.h"
#include "server/ServerType.h"

namespace Server {

/// A game version or a build of some server software, as offered by its upstream API.
class ServerVersion : public BaseVersion {
   public:
    using Ptr = std::shared_ptr<ServerVersion>;

    QString descriptor() const override { return id; }
    QString name() const override { return displayName.isEmpty() ? id : displayName; }
    QString typeString() const override { return type; }

    /// true for full releases / stable builds
    bool isStable() const;

    QString id;           //!< value stored in the instance configuration
    QString displayName;  //!< shown to the user (defaults to id)
    QString type;         //!< "release", "snapshot", "beta", "alpha", "stable", "preview", ...
    bool recommended = false;
    bool latest = false;
    QDateTime time;

    // optional install metadata
    QUrl url;            //!< direct download if known
    QString sha1;        //!< hex digest of the download
    QString sha256;      //!< hex digest of the download
    int javaMajor = 0;   //!< minimum Java major version if known
};

/**
 * A version list fed by one or more JSON/HTML documents from an upstream API.
 *
 * Responses are cached in memory for the lifetime of the process, so opening the
 * "new server" dialog repeatedly does not hammer the upstream APIs.
 */
class ServerVersionList : public BaseVersionList {
    Q_OBJECT
   public:
    using Parser = std::function<Server::Expected<QList<ServerVersion::Ptr>>(const QList<QByteArray>&)>;

    ServerVersionList(QString name, QList<QUrl> urls, Parser parser, QObject* parent = nullptr);

    QString name() const { return m_name; }

    Task::Ptr getLoadTask(bool forceReload = false) override;
    bool isLoaded() override { return m_loaded; }
    const BaseVersion::Ptr at(int i) const override;
    int count() const override;
    void sortVersions() override {}
    QVariant data(const QModelIndex& index, int role) const override;
    RoleList providesRoles() const override;
    BaseVersion::Ptr getRecommended() const override;

    QList<ServerVersion::Ptr> versions() const { return m_versions; }
    ServerVersion::Ptr find(const QString& id) const;

   protected slots:
    void updateListData(QList<BaseVersion::Ptr> versions) override;

   private:
    void setVersions(QList<ServerVersion::Ptr> versions);

    QString m_name;
    QList<QUrl> m_urls;
    Parser m_parser;
    QList<ServerVersion::Ptr> m_versions;
    bool m_loaded = false;
    Task::Ptr m_loadTask;
};

/// Shared, cached version lists for each server type.
namespace Versions {
/// Primary version list of a server type (Minecraft versions, or Velocity/Bedrock versions).
/// Returns nullptr for types without one (Custom).
std::shared_ptr<ServerVersionList> primary(Type type);
/// Builds/loader versions for the given primary version. Returns nullptr if the type has no builds.
std::shared_ptr<ServerVersionList> builds(Type type, const QString& primaryVersion);

/// Sort helper: newest version first using Prism's version comparison
void sortNewestFirst(QList<ServerVersion::Ptr>& list);

/// Map a NeoForge version (e.g. 21.1.77 or 26.1.0.12-beta) to the Minecraft version it targets.
QString neoForgeMinecraftVersion(const QString& neoForgeVersion);
}  // namespace Versions

}  // namespace Server
