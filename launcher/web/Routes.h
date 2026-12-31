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

#include <QCoreApplication>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include "ConsoleFeed.h"
#include "Jobs.h"
#include "Router.h"

class InstanceTask;
class ResourceFolderModel;

namespace Web {

class Panel;

/// Keeps something going that is only needed while a page is open, until nobody has asked for it for a while
class Watches : public QObject {
    Q_OBJECT
   public:
    using QObject::QObject;
    ~Watches() override;

    /// ticks per second
    void watchTps(ServerInstance* server);
    void watchLuckPerms(ServerInstance* server);

   private:
    void watch(const QString& key, QObject* owner, const std::function<void(bool)>& turn);
    struct Watch {
        std::shared_ptr<QTimer> timer;
        std::function<void()> stop;
    };
    QHash<QString, Watch> m_watches;
};

/// What the routes share
struct Services {
    Panel* panel = nullptr;
    Jobs jobs;
    Watches watches;
    QHash<QString, QPointer<ConsoleFeed>> consoles;
};

// The pages of the web panel. Each function adds the addresses that one part of it asks.
void addServerListRoutes(Router& router, Services& services);
void addServerRoutes(Router& router, Services& services);
void addConsoleRoutes(Router& router, Services& services);
void addSoftwareRoutes(Router& router, Services& services);
void addPropertiesRoutes(Router& router, Services& services);
void addPlayerRoutes(Router& router, Services& services);
void addLuckPermsRoutes(Router& router, Services& services);
void addContentRoutes(Router& router, Services& services);
void addDownloadRoutes(Router& router, Services& services);
void addWorldRoutes(Router& router, Services& services);
void addConfigRoutes(Router& router, Services& services);
void addBackupRoutes(Router& router, Services& services);
void addScheduleRoutes(Router& router, Services& services);
void addSettingsRoutes(Router& router, Services& services);
void addLogRoutes(Router& router, Services& services);
void addPanelRoutes(Router& router, Services& services);

inline QString tr(const char* text)
{
    return QCoreApplication::translate("Web", text);
}

/// Whether something from a browser may be a version, before it becomes part of an address
bool isValidVersionText(const QString& text);
/// Adds steps that make sure that a version and build of server software exist
void addVersionSteps(Steps& steps, Server::Type type, const QString& version, const QString& build);
std::optional<Server::Type> serverTypeFromId(const QString& id);

/// The servers that the login may know about
QList<ServerInstance*> visibleServers(const Call& call);
/// Makes the task that adds a server. The login will see it, even if it doesn't see all servers.
Task::Ptr addServer(const Call& call, Panel* panel, InstanceTask* task);

/// Whether the login may save this server.properties. Backups and players come from the world it names, so only admins may
/// choose one that isn't in the folder of the server.
bool mayChangeWorld(const Call& call, const QByteArray& properties);

/// The folder behind "content" (plugins or mods) or "datapacks", nullptr if the server has none
ResourceFolderModel* contentFolder(ServerInstance* server, const QString& kind);

/// Starts a request to a site, keeps it until it is done, and calls the function then
void startRequest(const Task::Ptr& job, const std::function<void()>& finished);

/// Makes a backup before the server software changes, if the server is set up to do that
void addBackupBeforeUpdate(Steps& steps, ServerInstance* server);

}  // namespace Web
