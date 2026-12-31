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

#include <QFile>
#include <QJsonArray>
#include <QRegularExpression>
#include <QTemporaryFile>

#include "FileSystem.h"
#include "Version.h"
#include "server/ServerBackups.h"
#include "server/ServerVersionList.h"
#include "settings/SettingsObject.h"

namespace Web {

namespace {

/// The same advice the software page of the app gives
QJsonObject describeUpdates(ServerInstance* server)
{
    const auto& info = server->typeInfo();
    const auto version = server->gameVersion();
    const auto build = server->buildVersion();
    const auto versions = Server::Versions::primary(info.type);
    const auto builds = info.builds == Server::BuildKind::None ? nullptr : Server::Versions::builds(info.type, version);
    QJsonArray lines;
    QJsonObject update;

    if (builds && builds->isLoaded() && !build.isEmpty()) {
        const auto newest = std::dynamic_pointer_cast<Server::ServerVersion>(builds->getRecommended());
        if (newest && newest->id != build && Version(newest->id) > Version(build)) {
            update = { { "version", version }, { "build", newest->id }, { "label", tr("Update") } };
            lines.append(tr("%1 %2 is available (you have %3).").arg(info.buildLabel, newest->name(), build));
        }
    }
    if (versions && versions->isLoaded()) {
        const auto newest = std::dynamic_pointer_cast<Server::ServerVersion>(versions->getRecommended());
        if (newest && newest->id != version && Version(newest->id) > Version(version)) {
            if (info.type == Server::Type::Bedrock) {
                update = { { "version", newest->id }, { "build", "" }, { "label", tr("Update to %1").arg(newest->id) } };
                lines.append(tr("Bedrock %1 is available (you have %2).").arg(newest->name(), version));
            } else {
                lines.append(tr("%1 %2 is out. Use \"Change Version\" to move to it; worlds can't be opened by older versions afterwards.")
                                 .arg(info.versionLabel, newest->name()));
            }
        }
    } else if (versions) {
        lines.append(tr("Couldn't look up the versions of %1.").arg(info.name));
    }
    if (lines.isEmpty()) {
        lines.append(tr("%1 is up to date.").arg(server->softwareDescription()));
    }
    return { { "lines", lines }, { "update", update } };
}

}  // namespace

void addBackupBeforeUpdate(Steps& steps, ServerInstance* server)
{
    steps.add([guard = QPointer<ServerInstance>(server)](QString& error) -> Task::Ptr {
        if (!guard || !guard->settings()->get("BackupBeforeUpdate").toBool() || !guard->backups()->hasWorlds()) {
            return nullptr;
        }
        auto task = guard->backups()->create(Server::Backup::Reason::Update, &error);
        if (!task && error.isEmpty()) {
            error = tr("The backup could not be made.");
        }
        return task;
    });
}

void addSoftwareRoutes(Router& router, Services& services)
{
    router.get("/api/servers/:server/software", [](const CallPtr& call) {
        auto* server = call->server.data();
        const auto& info = server->typeInfo();
        auto* settings = server->settings();
        const auto file = settings->get("LaunchFile").toString();
        call->ok({ { "type", info.id },
                   { "icon", info.iconKey },
                   { "software", server->softwareDescription() },
                   { "description", info.description },
                   { "version", server->gameVersion() },
                   { "build", server->buildVersion() },
                   { "installed", server->isInstalled() },
                   { "startsWith", settings->get("LaunchMode").toString() == "argfile" ? "@" + file : file },
                   { "java", server->requiredJavaMajor() },
                   { "backupFirst", settings->get("BackupBeforeUpdate").toBool() && server->backups()->hasWorlds() },
                   { "custom", info.type == Server::Type::Custom } });
    });

    router.get("/api/servers/:server/software/updates", [](const CallPtr& call) {
        const auto& info = call->server->typeInfo();
        if (info.type == Server::Type::Custom) {
            call->ok({ { "lines", QJsonArray{ tr("Custom JARs are not updated automatically.") } } });
            return;
        }
        QList<std::shared_ptr<Server::ServerVersionList>> lists{ Server::Versions::primary(info.type) };
        if (info.builds != Server::BuildKind::None) {
            lists << Server::Versions::builds(info.type, call->server->gameVersion());
        }
        const auto waiting = std::make_shared<int>(1);
        const auto answer = [call, lists, waiting] {
            if (--*waiting > 0) {
                return;
            }
            if (call->server) {
                call->ok(describeUpdates(call->server));
            } else {
                call->fail(404, tr("This server doesn't exist (any more)."));
            }
        };
        for (const auto& list : lists) {
            auto task = list && !list->isLoaded() ? list->getLoadTask() : nullptr;
            if (!task || task->isFinished()) {
                continue;
            }
            ++*waiting;
            QObject::connect(task.get(), &Task::finished, list.get(), answer, Qt::QueuedConnection);
            if (!task->isRunning()) {
                task->start();
            }
        }
        answer();
    });

    router.post("/api/servers/:server/software", [&services](const CallPtr& call) {
        auto* server = call->server.data();
        const auto type = serverTypeFromId(call->body["type"].toString());
        const auto version = call->body["version"].toString();
        const auto build = call->body["build"].toString();
        if (!type || *type == Server::Type::Custom || server->serverType() == Server::Type::Custom || !isValidVersionText(version) ||
            (!build.isEmpty() && !isValidVersionText(build))) {
            call->fail(400, tr("Choose the server software and its version first."));
            return;
        }
        if (server->isRunning() && (*type != server->serverType() || version != server->gameVersion())) {
            call->fail(409, tr("Stop the server before you change its software."));
            return;
        }
        if (services.jobs.isBusy(server->id()) || server->backups()->isBusy()) {
            call->fail(409, tr("Something else is being done with this server. Wait until it is finished."));
            return;
        }
        auto steps = std::make_unique<Steps>();
        addVersionSteps(*steps, *type, version, build);
        addBackupBeforeUpdate(*steps, server);
        auto* raw = steps.get();
        steps->add([raw, guard = QPointer<ServerInstance>(server), type = *type, version, build](QString& error) -> Task::Ptr {
            if (!guard) {
                error = tr("This server doesn't exist (any more).");
                return nullptr;
            }
            const auto oldType = guard->serverType();
            guard->setSoftware(type, version, Server::info(type).builds == Server::BuildKind::None ? QString() : build);
            // follow the software change if the icon is still the default one
            if (oldType != type && guard->iconKey() == Server::info(oldType).iconKey) {
                guard->setIconKey(Server::info(type).iconKey);
            }
            raw->note(tr("%1 is installed when the server starts the next time.").arg(guard->softwareDescription()));
            return nullptr;
        });
        services.jobs.run(call, tr("Changing the server software"), std::move(steps));
    });

    router.post("/api/servers/:server/software/reinstall", [](const CallPtr& call) {
        if (call->server->isRunning() || call->server->serverType() == Server::Type::Custom) {
            call->fail(409, tr("Stop the server before you change its software."));
            return;
        }
        call->server->invalidateInstall();
        call->ok();
    });

    // a custom JAR can be any program
    router.upload(
        "/api/servers/:server/software/jar",
        [](const CallPtr& call) {
            static const QRegularExpression s_jarName(R"(^[\w\-+][\w.\-+ ()]{0,120}\.jar$)", QRegularExpression::CaseInsensitiveOption);
            const auto name = call->parameter("name");
            auto* server = call->server.data();
            if (server->serverType() != Server::Type::Custom || server->isRunning()) {
                call->fail(409, tr("Stop the server before you change its software."));
                return;
            }
            if (!s_jarName.match(name).hasMatch()) {
                call->fail(400, tr("\"%1\" isn't the name of a JAR file.").arg(name));
                return;
            }
            const auto target = FS::PathCombine(server->gameRoot(), name);
            FS::ensureFolderPathExists(server->gameRoot());
            QFile::remove(target);
            if (!QFile::copy(call->request.upload->fileName(), target)) {
                call->fail(500, tr("Could not copy the JAR into the server folder."));
                return;
            }
            // temporary files are only readable for their owner, and so is the copy
            server->setInstalled("jar", name);
            call->ok();
        },
        Role::Admin);
}

}  // namespace Web
