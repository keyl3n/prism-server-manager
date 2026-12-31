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

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <algorithm>

#include "server/ServerBackups.h"
#include "settings/SettingsObject.h"

namespace Web {

namespace {

using Server::Backup;

/// The backups the login may know about, because servers can share a folder for them
QList<Backup> backupsOf(const Call& call)
{
    auto backups = call.server->backups()->list();
    if (!call.servers) {
        return backups;
    }
    const auto sharing = call.server->backups()->sharingServers();
    const bool sharesWithHidden = std::ranges::any_of(sharing, [&call](const auto* server) { return !call.maySee(server->id()); });
    backups.removeIf([&](const Backup& backup) {
        if (backup.own) {
            return false;
        }
        if (backup.maker.isEmpty()) {
            return sharesWithHidden;
        }
        // nobody knows any more who was allowed to see servers that are gone
        const auto* maker = Server::ServerBackups::makerOf(backup);
        return !maker || !call.maySee(maker->id());
    });
    return backups;
}

/// The names are looked up in the list, so nothing else can be asked for
std::optional<Backup> backupOf(const Call& call, const QString& name)
{
    for (const auto& backup : backupsOf(call)) {
        if (QFileInfo(backup.path).fileName() == name) {
            return backup;
        }
    }
    return std::nullopt;
}

QJsonObject describeSettings(const ServerInstance* server, const Call& call)
{
    auto* settings = const_cast<ServerInstance*>(server)->settings();
    QJsonObject object{ { "contents", settings->get("BackupContents").toString() },
                        { "automatic", settings->get("BackupAutomatically").toBool() },
                        { "interval", settings->get("BackupInterval").toInt() },
                        { "skipIdle", settings->get("BackupSkipWhenNobodyPlayed").toBool() },
                        { "beforeUpdate", settings->get("BackupBeforeUpdate").toBool() },
                        { "keep", settings->get("BackupKeep").toInt() } };
    if (call.isAdmin()) {
        object["folder"] = QDir::toNativeSeparators(settings->get("BackupFolder").toString());
        object["defaultFolder"] = QDir::toNativeSeparators(const_cast<ServerInstance*>(server)->backups()->folder());
    }
    return object;
}

}  // namespace

void addBackupRoutes(Router& router, Services& services)
{
    router.get("/api/servers/:server/backups", [](const CallPtr& call) {
        auto* server = call->server.data();
        QJsonArray array;
        for (const auto& backup : backupsOf(*call)) {
            array.append(QJsonObject{ { "name", QFileInfo(backup.path).fileName() },
                                      { "created", backup.created.toString(Qt::ISODate) },
                                      { "contents", Backup::contentsName(backup.contents) },
                                      { "worlds", backup.contents == Backup::Contents::Worlds },
                                      { "reason", server->backups()->describe(backup) },
                                      { "size", static_cast<double>(backup.size) } });
        }
        const auto state = server->serverState();
        call->ok({ { "backups", array },
                   { "busy", server->backups()->isBusy() },
                   { "hasWorlds", server->backups()->hasWorlds() },
                   { "proxy", server->typeInfo().proxy },
                   { "running", server->isRunning() },
                   { "settled", state == ServerInstance::ServerState::Running || state == ServerInstance::ServerState::Stopped },
                   { "settings", describeSettings(server, *call) } });
    });

    router.post("/api/servers/:server/backups/create", [&services](const CallPtr& call) {
        if (services.jobs.isBusy(call->server->id()) || call->server->backups()->isBusy()) {
            call->fail(409, tr("Something else is being done with this server. Wait until it is finished."));
            return;
        }
        auto steps = std::make_unique<Steps>();
        steps->add([guard = call->server](QString& error) -> Task::Ptr {
            return guard ? guard->backups()->create(Backup::Reason::Manual, &error) : nullptr;
        });
        services.jobs.run(call, tr("Backing up %1").arg(call->server->name()), std::move(steps));
    });

    router.post("/api/servers/:server/backups/restore", [&services](const CallPtr& call) {
        const auto backup = backupOf(*call, call->body["name"].toString());
        if (!backup) {
            call->fail(404, tr("The backup isn't there any more."));
            return;
        }
        if (call->server->isRunning()) {
            call->fail(409, tr("Stop the server before restoring a backup."));
            return;
        }
        if (services.jobs.isBusy(call->server->id()) || call->server->backups()->isBusy()) {
            call->fail(409, tr("Something else is being done with this server. Wait until it is finished."));
            return;
        }
        auto steps = std::make_unique<Steps>();
        if (call->body["safety"].toBool(true) && call->server->backups()->hasWorlds()) {
            steps->add([guard = call->server](QString& error) -> Task::Ptr {
                return guard ? guard->backups()->create(Backup::Reason::Restore, &error) : nullptr;
            });
        }
        auto* raw = steps.get();
        steps->add([raw, guard = call->server, backup = *backup](QString& error) -> Task::Ptr {
            raw->note(tr("The backup was restored."));
            return guard ? guard->backups()->restore(backup, &error) : nullptr;
        });
        services.jobs.run(call, tr("Restoring a backup of %1").arg(call->server->name()), std::move(steps));
    });

    router.post("/api/servers/:server/backups/delete", [](const CallPtr& call) {
        QStringList failed;
        for (const auto& name : call->body["names"].toArray()) {
            const auto backup = backupOf(*call, name.toString());
            if (backup && !call->server->backups()->remove(*backup)) {
                failed << name.toString();
            }
        }
        if (failed.isEmpty()) {
            call->ok();
        } else {
            call->fail(500, tr("Couldn't delete %1.").arg(failed.join(", ")));
        }
    });

    // they hold everything the server knows, passwords included
    router.get(
        "/api/servers/:server/backups/download",
        [](const CallPtr& call) {
            const auto backup = backupOf(*call, call->parameter("name"));
            if (!backup) {
                call->fail(404, tr("The backup isn't there any more."));
                return;
            }
            Response response;
            response.type = "application/zip";
            response.file = backup->path;
            response.download(QFileInfo(backup->path).fileName());
            call->send(response);
        },
        Role::Write);

    router.post("/api/servers/:server/backups/settings", [](const CallPtr& call) {
        auto* settings = call->server->settings();
        const auto& body = call->body;
        if (body.contains("folder") && !call->isAdmin()) {
            call->fail(403, tr("Only admins can change where the backups are."));
            return;
        }
        if (const auto folder = body["folder"].toString().trimmed(); !folder.isEmpty() && !QDir::isAbsolutePath(QDir::fromNativeSeparators(folder))) {
            call->fail(400, tr("\"%1\" isn't the full path of a folder.").arg(folder));
            return;
        }
        {
            const SettingsObject::Lock lock(settings);
            if (body.contains("contents") && !call->server->typeInfo().proxy) {
                settings->set("BackupContents", body["contents"].toString() == "server" ? "server" : "worlds");
            }
            if (body.contains("automatic")) {
                settings->set("BackupAutomatically", body["automatic"].toBool());
            }
            if (body.contains("interval")) {
                settings->set("BackupInterval", qBound(1, body["interval"].toInt(6), 168));
            }
            if (body.contains("skipIdle")) {
                settings->set("BackupSkipWhenNobodyPlayed", body["skipIdle"].toBool());
            }
            if (body.contains("beforeUpdate")) {
                settings->set("BackupBeforeUpdate", body["beforeUpdate"].toBool());
            }
            if (body.contains("keep")) {
                settings->set("BackupKeep", qBound(0, body["keep"].toInt(10), 1000));
            }
            if (body.contains("folder")) {
                settings->set("BackupFolder", QDir::fromNativeSeparators(body["folder"].toString().trimmed()));
            }
        }
        emit call->server->settingsReplaced();
        call->ok();
    });
}

}  // namespace Web
