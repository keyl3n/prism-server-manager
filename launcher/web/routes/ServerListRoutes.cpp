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
#include <QRegularExpression>
#include <QTemporaryFile>

#include "Application.h"
#include "InstanceCopyTask.h"
#include "InstanceList.h"
#include "InstanceTask.h"
#include "icons/IconList.h"
#include "server/LuckPerms.h"
#include "server/ServerCreationTask.h"
#include "server/ServerMonitor.h"
#include "server/ServerVersionList.h"
#include "settings/SettingsObject.h"
#include "web/Panel.h"
#include "web/Theme.h"

namespace Web {

namespace {

QString stateId(ServerInstance::ServerState state)
{
    switch (state) {
        case ServerInstance::ServerState::Stopped:
            return "stopped";
        case ServerInstance::ServerState::Starting:
            return "starting";
        case ServerInstance::ServerState::Running:
            return "running";
        case ServerInstance::ServerState::Stopping:
            return "stopping";
    }
    return {};
}

QJsonObject describeServer(ServerInstance* server, const Call& call)
{
    const auto& info = server->typeInfo();
    QJsonObject object{
        { "id", server->id() },
        { "name", server->name() },
        { "icon", server->iconKey() },
        { "group", APPLICATION->instances()->getInstanceGroup(server->id()) },
        { "type", info.id },
        { "typeName", info.name },
        { "software", server->softwareDescription() },
        { "java", info.runtime == Server::Runtime::Java },
        { "proxy", info.proxy },
        { "content", info.content == Server::Content::Plugins ? "plugins" : info.content == Server::Content::Mods ? "mods" : "" },
        { "luckPerms", server->luckPerms()->isInstalled() },
        { "state", stateId(server->serverState()) },
        // servers start with steps like the installation before their process runs
        { "running", server->isRunning() },
        { "status", call.shown(server->getStatusbarDescription()) },
        { "canStart", server->canLaunch() },
        { "needsEula", server->needsEula() && !server->eulaAccepted() },
        { "restarting", APPLICATION->isRestartQueued(server) },
        { "players", server->onlinePlayers().size() },
        { "updates", server->contentUpdates().size() },
        { "crashed", server->lastCrash() != nullptr || server->hasCrashed() },
    };
    return object;
}

QJsonArray describeVersions(const Server::ServerVersionList& list)
{
    QJsonArray array;
    for (const auto& version : list.versions()) {
        array.append(QJsonObject{ { "id", version->id },
                                  { "name", version->name() },
                                  { "type", version->type },
                                  { "stable", version->isStable() },
                                  { "recommended", version->recommended },
                                  { "latest", version->latest },
                                  { "time", version->time.isValid() ? version->time.toString(Qt::ISODate) : QString() } });
    }
    return array;
}

/// Loads a list of versions unless that was done before
Steps::Step loadVersions(const std::shared_ptr<Server::ServerVersionList>& list)
{
    return [list](QString&) -> Task::Ptr { return list->isLoaded() ? nullptr : list->getLoadTask(); };
}

/// Only versions that exist are accepted, because they become parts of addresses and paths
Steps::Step checkVersions(Server::Type type, const QString& version, const QString& build)
{
    return [type, version, build](QString& error) -> Task::Ptr {
        const auto versions = Server::Versions::primary(type);
        if (!versions || !versions->find(version)) {
            error = tr("%1 %2 doesn't exist.").arg(Server::info(type).name, version);
            return nullptr;
        }
        if (Server::info(type).builds != Server::BuildKind::None && !Server::Versions::builds(type, version)->find(build)) {
            error = tr("The build %1 doesn't exist.").arg(build);
        }
        return nullptr;
    };
}

QString cleanName(const QString& name)
{
    static const QRegularExpression s_control(R"([\x00-\x1f])");
    return QString(name).remove(s_control).simplified().left(128);
}

/// The groups of the servers that the login may know about
QJsonArray visibleGroups(const Call& call)
{
    QStringList groups;
    for (const auto* server : visibleServers(call)) {
        groups << APPLICATION->instances()->getInstanceGroup(server->id());
    }
    groups.removeDuplicates();
    groups.sort(Qt::CaseInsensitive);
    return QJsonArray::fromStringList(groups);
}

/// Moves all servers of a group to another one, or to none. Whoever doesn't see all of them only moves the ones they see.
void moveGroup(const Call& call, const QString& group, const QString& name)
{
    auto* instances = APPLICATION->instances();
    if (!call.servers) {
        name.isEmpty() ? instances->deleteGroup(group) : instances->renameGroup(group, name);
        return;
    }
    for (const auto* server : visibleServers(call)) {
        if (instances->getInstanceGroup(server->id()) == group) {
            instances->setInstanceGroup(server->id(), name);
        }
    }
}

/// What the "Add Server" dialog of the app does at the end
void prepareCreation(ServerCreationTask* creation, const QJsonObject& body, Server::Type type)
{
    const auto port = body["port"].toInt();
    creation->setName(cleanName(body["name"].toString()));
    creation->setGroup(cleanName(body["group"].toString()));
    const auto icon = body["icon"].toString();
    creation->setIcon(APPLICATION->icons()->icon(icon) ? icon : Server::info(type).iconKey);
    creation->setPort(port >= 1 && port <= 65535 ? port : ServerCreationTask::suggestPort(type));
    creation->setEulaAccepted(body["eula"].toBool());
}

}  // namespace

QList<ServerInstance*> visibleServers(const Call& call)
{
    QList<ServerInstance*> servers;
    auto* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        if (call.maySee(list->at(i)->id())) {
            servers << list->at(i);
        }
    }
    return servers;
}

Task::Ptr addServer(const Call& call, Panel* panel, InstanceTask* task)
{
    Task::Ptr adding(APPLICATION->instances()->wrapInstanceTask(task));
    // right after the panel heard about the server
    QObject::connect(adding.get(), &Task::succeeded, panel, [panel, user = call.user] { panel->shareNewServer(user); });
    return adding;
}

std::optional<Server::Type> serverTypeFromId(const QString& id)
{
    for (const auto& info : Server::allTypes()) {
        if (info.id == id) {
            return info.type;
        }
    }
    return std::nullopt;
}

bool isValidVersionText(const QString& text)
{
    static const QRegularExpression s_version(R"(^[\w.\-+ ()]{1,80}$)");
    return s_version.match(text).hasMatch() && !text.contains("..");
}

void addVersionSteps(Steps& steps, Server::Type type, const QString& version, const QString& build)
{
    steps.add(loadVersions(Server::Versions::primary(type)));
    if (Server::info(type).builds != Server::BuildKind::None) {
        steps.add(loadVersions(Server::Versions::builds(type, version)));
    }
    steps.add(checkVersions(type, version, build));
}

void addServerListRoutes(Router& router, Services& services)
{
    // everything the main window shows. The browser asks for it every other second.
    router.get("/api/state", [&services](const CallPtr& call) {
        QJsonArray servers;
        int running = 0;
        for (auto* server : visibleServers(*call)) {
            servers.append(describeServer(server, *call));
            running += server->isRunning() ? 1 : 0;
        }
        call->ok({ { "servers", servers },
                   { "groups", visibleGroups(*call) },
                   { "running", running },
                   { "mayAddServers", call->mayAddServers },
                   { "mayDeleteServers", call->mayDeleteServers },
                   { "jobs", services.jobs.toJson(*call) } });
    });

    router.post("/api/jobs/:job/abort", [&services](const CallPtr& call) {
        if (services.jobs.abort(*call, call->path["job"])) {
            call->ok();
        } else {
            call->fail(409, tr("It can't be stopped (any more)."));
        }
    });

    router.post("/api/stop-all", [](const CallPtr& call) {
        int count = 0;
        for (auto* server : visibleServers(*call)) {
            count += server->isRunning() && APPLICATION->stop(server) ? 1 : 0;
        }
        call->ok({ { "count", count } });
    });

    // --- adding servers ---

    router.get("/api/types", [](const CallPtr& call) {
        QJsonArray types;
        for (const auto& info : Server::allTypes()) {
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
            if (info.type == Server::Type::Bedrock) {
                continue;
            }
#endif
            if (info.type == Server::Type::Custom && !call->isAdmin()) {
                continue;
            }
            types.append(QJsonObject{ { "id", info.id },
                                      { "name", info.name },
                                      { "description", info.description },
                                      { "icon", info.iconKey },
                                      { "custom", info.type == Server::Type::Custom },
                                      { "eula", !info.proxy },
                                      { "versionLabel", info.versionLabel },
                                      { "buildLabel", info.buildLabel },
                                      { "builds", info.builds == Server::BuildKind::None     ? "none"
                                                  : info.builds == Server::BuildKind::Loader ? "loader"
                                                                                             : "version" },
                                      { "port", ServerCreationTask::suggestPort(info.type) } });
        }
        call->ok({ { "types", types }, { "groups", visibleGroups(*call) } });
    });

    // the versions of a kind of server software, or the builds of one version
    router.get(
        "/api/versions",
        [](const CallPtr& call) {
            const auto type = serverTypeFromId(call->parameter("type"));
            const auto version = call->parameter("version");
            if (!type || (!version.isEmpty() && !isValidVersionText(version))) {
                call->fail(400, tr("There is no such server software."));
                return;
            }
            const auto list = version.isEmpty() ? Server::Versions::primary(*type) : Server::Versions::builds(*type, version);
            if (!list) {
                call->ok({ { "versions", QJsonArray() } });
                return;
            }
            const auto answer = [call, list] {
                if (list->isLoaded()) {
                    call->ok({ { "versions", describeVersions(*list) } });
                } else {
                    call->fail(502, tr("Couldn't load or download the version list!"));
                }
            };
            auto task = list->isLoaded() ? nullptr : list->getLoadTask();
            if (!task || task->isFinished()) {
                answer();
                return;
            }
            QObject::connect(task.get(), &Task::finished, list.get(), answer, Qt::QueuedConnection);
            if (!task->isRunning()) {
                task->start();
            }
        },
        Role::Write);

    router.post("/api/servers/create", [&services](const CallPtr& call) {
        const auto type = serverTypeFromId(call->body["type"].toString());
        const auto version = call->body["version"].toString();
        const auto build = call->body["build"].toString();
        if (!type || *type == Server::Type::Custom || !isValidVersionText(version) || (!build.isEmpty() && !isValidVersionText(build))) {
            call->fail(400, tr("Choose the server software and its version first."));
            return;
        }
        if (cleanName(call->body["name"].toString()).isEmpty()) {
            call->fail(400, tr("The server needs a name."));
            return;
        }
        auto steps = std::make_unique<Steps>();
        addVersionSteps(*steps, *type, version, build);
        steps->add([call, panel = services.panel, type = *type, version, build](QString&) -> Task::Ptr {
            auto* creation = new ServerCreationTask(type, version, build);
            prepareCreation(creation, call->body, type);
            return addServer(*call, panel, creation);
        });
        services.jobs.run(call, tr("Adding %1").arg(cleanName(call->body["name"].toString())), std::move(steps));
    });
    router.addsServer();

    // a custom JAR can be any program
    router.upload(
        "/api/servers/create-custom",
        [&services](const CallPtr& call) {
            QJsonObject body{ { "name", call->parameter("name") },
                              { "group", call->parameter("group") },
                              { "icon", call->parameter("icon") },
                              { "port", call->parameter("port").toInt() },
                              { "eula", call->parameter("eula") == "true" } };
            if (cleanName(body["name"].toString()).isEmpty()) {
                call->fail(400, tr("The server needs a name."));
                return;
            }
            auto* creation = new ServerCreationTask(Server::Type::Custom, {}, {});
            // the file is called like the upload, which would be a strange name for a server
            const auto folder = std::make_shared<QTemporaryDir>();
            const auto jar = folder->filePath("server.jar");
            if (!folder->isValid() || !QFile::copy(call->request.upload->fileName(), jar)) {
                delete creation;
                call->fail(500, tr("The upload couldn't be saved."));
                return;
            }
            creation->setCustomJar(jar);
            prepareCreation(creation, body, Server::Type::Custom);
            auto steps = std::make_unique<Steps>();
            // the folder lives as long as the step
            steps->add([folder, task = addServer(*call, services.panel, creation)](QString&) { return task; });
            services.jobs.run(call, tr("Adding %1").arg(cleanName(body["name"].toString())), std::move(steps));
        },
        Role::Admin);
    router.addsServer();

    // --- groups and icons ---

    router.post("/api/groups/rename", [](const CallPtr& call) {
        const auto name = cleanName(call->body["name"].toString());
        if (name.isEmpty()) {
            call->fail(400, tr("The group needs a name."));
            return;
        }
        moveGroup(*call, call->body["group"].toString(), name);
        call->ok();
    });
    router.post("/api/groups/delete", [](const CallPtr& call) {
        moveGroup(*call, call->body["group"].toString(), {});
        call->ok();
    });

    router.get("/api/server-icons", [](const CallPtr& call) {
        auto* icons = APPLICATION->icons();
        QJsonArray keys;
        for (int i = 0; i < icons->rowCount(); i++) {
            keys.append(icons->index(i).data(Qt::UserRole).toString());
        }
        call->ok({ { "icons", keys } });
    });
    router.get("/api/server-icon/:key", [](const CallPtr& call) {
        Response response;
        response.type = "image/png";
        response.body = Theme::toPng(APPLICATION->icons()->getIcon(call->path["key"]), Theme::iconSize(call->parameter("size").toInt()));
        response.headers.emplaceBack("Cache-Control", "private, max-age=600");
        call->send(response);
    });
}

}  // namespace Web
