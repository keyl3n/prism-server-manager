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

#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>

#include "Application.h"
#include "FileSystem.h"
#include "minecraft/mod/DataPackFolderModel.h"
#include "minecraft/mod/ModFolderModel.h"
#include "server/ContentHistory.h"
#include "server/ContentUpdateTask.h"
#include "settings/SettingsObject.h"
#include "web/Theme.h"

namespace Web {

ResourceFolderModel* contentFolder(ServerInstance* server, const QString& kind)
{
    if (kind == "datapacks") {
        return server->dataPackList();
    }
    return kind == "content" && server->typeInfo().content != Server::Content::None ? server->contentList() : nullptr;
}

namespace {

/// The pages of the app watch the folder while they are open, but the browser only asks now and then
void readAgain(const ResourceFolderModel* model, bool now)
{
    static QHash<const ResourceFolderModel*, QElapsedTimer> s_read;
    auto& age = s_read[model];
    if (now || !age.isValid() || age.elapsed() > 4000) {
        const_cast<ResourceFolderModel*>(model)->update();
        age.start();
    }
}

Resource::Ptr findFile(const ResourceFolderModel* model, const QString& file)
{
    for (const auto& resource : model->sharedResources()) {
        if (resource->fileinfo().fileName() == file) {
            return resource;
        }
    }
    return nullptr;
}

QJsonObject describe(const ResourceFolderModel* model, const Resource& resource, const ServerInstance* server)
{
    QJsonObject object{ { "file", resource.fileinfo().fileName() },
                        { "name", resource.name() },
                        { "enabled", resource.enabled() },
                        { "folder", resource.type() == ResourceType::FOLDER },
                        { "size", resource.sizeStr() },
                        { "bytes", resource.sizeInfo() },
                        { "changed", resource.dateTimeChanged().toString(Qt::ISODate) },
                        { "provider", resource.provider() },
                        { "homepage", resource.homepage() } };
    if (const auto metadata = resource.metadata()) {
        object["source"] = ModPlatform::ProviderCapabilities::name(metadata->provider);
        object["project"] = metadata->project_id.toString();
        object["installed"] = metadata->file_id.toString();
    }
    if (const auto* mod = dynamic_cast<const Mod*>(&resource)) {
        object["version"] = mod->version();
        object["description"] = mod->description();
        object["authors"] = mod->authors().join(", ");
        object["icon"] = !mod->iconPath().isEmpty();
        object["releaseType"] = mod->releaseType();
        object["minecraft"] = mod->mcVersions();
        object["requires"] = mod->requiresCount();
        object["requiredBy"] = mod->requiredByCount();
        for (const auto& update : server->contentUpdates()) {
            if (update.file == resource.fileinfo().fileName()) {
                object["update"] = update.newVersion;
            }
        }
    } else if (const auto* pack = dynamic_cast<const DataPack*>(&resource)) {
        object["description"] = pack->description();
        object["version"] = pack->packFormatStr();
        object["icon"] = true;
    }
    Q_UNUSED(model)
    return object;
}

QStringList filesOf(const Call& call)
{
    QStringList files;
    for (const auto& file : call.body["files"].toArray()) {
        files << file.toString();
    }
    return files;
}

/// The rows of the files that were asked for
QModelIndexList rowsOf(ResourceFolderModel* model, const QStringList& files)
{
    QModelIndexList rows;
    for (int i = 0; i < model->size(); i++) {
        if (files.contains(model->at(i).fileinfo().fileName())) {
            rows.append(model->index(i, 0));
        }
    }
    return rows;
}

/// Runs a handler with the folder that belongs to the address
Router::Handler withFolder(std::function<void(const CallPtr&, ResourceFolderModel*)> handler)
{
    return [handler = std::move(handler)](const CallPtr& call) {
        if (auto* model = contentFolder(call->server, call->path["kind"])) {
            handler(call, model);
        } else {
            call->fail(404, tr("This server software has no plugins or mods."));
        }
    };
}

QString word(const ServerInstance* server)
{
    return server->typeInfo().content == Server::Content::Plugins ? tr("plugins") : tr("mods");
}

}  // namespace

void addContentRoutes(Router& router, Services& services)
{
    router.get("/api/servers/:server/files/:kind", withFolder([](const CallPtr& call, ResourceFolderModel* model) {
                   readAgain(model, false);
                   QJsonArray items;
                   for (const auto& resource : model->sharedResources()) {
                       items.append(describe(model, *resource, call->server));
                   }
                   const auto checked = call->server->contentUpdatesChecked();
                   call->ok({ { "items", items },
                              { "loading", model->isUpdating() },
                              { "running", call->server->isRunning() },
                              { "canUpdate", model == call->server->contentList() && Server::ContentUpdateTask::supports(call->server) },
                              { "updatesChecked", checked.isValid() ? checked.toString(Qt::ISODate) : QString() } });
               }));

    router.get("/api/servers/:server/files/:kind/icon", withFolder([](const CallPtr& call, ResourceFolderModel* model) {
                   const auto resource = findFile(model, call->parameter("file"));
                   QPixmap icon;
                   if (const auto* mod = dynamic_cast<const Mod*>(resource.get())) {
                       icon = mod->icon({ 64, 64 }, Qt::KeepAspectRatio);
                   } else if (const auto* pack = dynamic_cast<const DataPack*>(resource.get())) {
                       icon = pack->image({ 64, 64 }, Qt::KeepAspectRatio);
                   }
                   Response response;
                   response.type = "image/png";
                   response.body = icon.isNull() ? Theme::icon("screenshot-placeholder", 64) : Theme::toPng(icon, 64);
                   response.headers.emplaceBack("Cache-Control", "private, max-age=300");
                   call->send(response);
               }));

    router.post("/api/servers/:server/files/:kind/enable", withFolder([](const CallPtr& call, ResourceFolderModel* model) {
                    const auto rows = rowsOf(model, filesOf(*call));
                    if (rows.isEmpty()) {
                        call->fail(404, tr("The file isn't there any more."));
                        return;
                    }
                    // the browser asks about running servers, a dialog here would wait for nobody
                    model->setAsksWhileRunning(false);
                    const bool done = model->setResourceEnabled(rows, call->body["enabled"].toBool() ? EnableAction::ENABLE : EnableAction::DISABLE);
                    model->setAsksWhileRunning(true);
                    readAgain(model, true);
                    if (done) {
                        call->ok();
                    } else {
                        call->fail(409, tr("Not all files could be renamed. Files that a running server uses can't be changed; stop it first."));
                    }
                }));

    router.post("/api/servers/:server/files/:kind/remove", withFolder([](const CallPtr& call, ResourceFolderModel* model) {
                    const auto files = filesOf(*call);
                    const auto rows = rowsOf(model, files);
                    if (rows.isEmpty()) {
                        call->fail(404, tr("The file isn't there any more."));
                        return;
                    }
                    QStringList paths;
                    for (const auto& row : rows) {
                        paths << model->at(row.row()).fileinfo().filePath();
                    }
                    model->setAsksWhileRunning(false);
                    model->deleteResources(rows);
                    model->setAsksWhileRunning(true);
                    readAgain(model, true);
                    paths.removeIf([](const QString& path) { return !QFileInfo::exists(path); });
                    if (paths.isEmpty()) {
                        call->ok();
                    } else {
                        call->fail(409, tr("Not everything could be deleted. Files that a running server uses can't be changed; stop it first."));
                    }
                }));

    // plugins and mods are programs, data packs aren't
    router.upload("/api/servers/:server/files/:kind/add", withFolder([](const CallPtr& call, ResourceFolderModel* model) {
                      const bool dataPack = model != call->server->contentList();
                      const auto name = QFileInfo(call->parameter("name")).fileName();
                      if (!dataPack && !call->isAdmin()) {
                          call->fail(403, tr("Only admins can upload plugins and mods, because they can be any program. You can download them "
                                             "from Modrinth, CurseForge and Hangar."));
                          return;
                      }
                      if (name.startsWith('.') || FS::RemoveInvalidFilenameChars(name) != name ||
                          !name.endsWith(dataPack ? ".zip" : ".jar", Qt::CaseInsensitive)) {
                          call->fail(400, dataPack ? tr("\"%1\" isn't a ZIP file.").arg(name) : tr("\"%1\" isn't a JAR file.").arg(name));
                          return;
                      }
                      const QTemporaryDir folder;
                      const auto path = folder.filePath(name);
                      // the folder takes the name of the file, and the upload has a made up one
                      if (!folder.isValid() || !QFile::copy(call->request.upload->fileName(), path) || !model->installResource(path)) {
                          call->fail(409, tr("%1 couldn't be added. Files that a running server uses can't be replaced; stop it first.").arg(name));
                          return;
                      }
                      readAgain(model, true);
                      call->ok();
                  }));

    // --- updates ---

    router.post("/api/servers/:server/updates/check", [&services](const CallPtr& call) {
        if (!Server::ContentUpdateTask::supports(call->server)) {
            call->fail(409, tr("There is no site with updates for this server software."));
            return;
        }
        auto steps = std::make_unique<Steps>();
        steps->changesServer = false;
        auto* raw = steps.get();
        const auto task = makeShared<Server::ContentUpdateTask>(call->server, Server::ContentUpdateTask::Mode::Check);
        steps->add([task](QString&) { return task; });
        steps->add([raw, task, guard = call->server](QString& error) -> Task::Ptr {
            if (task->nothingRecognized()) {
                error = tr("No site knows any of the files, or none could be reached.");
                return nullptr;
            }
            QList<Server::ContentUpdate> updates;
            QJsonArray found;
            for (const auto& entry : task->found()) {
                updates << entry.update;
                found.append(QJsonObject{ { "file", entry.update.file },
                                          { "name", entry.update.name },
                                          { "old", entry.update.oldVersion },
                                          { "new", entry.update.newVersion },
                                          { "provider", entry.update.provider } });
            }
            QJsonArray problems;
            for (const auto& problem : task->problems()) {
                problems.append(QJsonObject{ { "file", problem.file },
                                             { "name", problem.name },
                                             { "reason", problem.reason },
                                             { "url", problem.url.toString() } });
            }
            if (guard) {
                guard->setContentUpdates(updates);
            }
            raw->result = { { "updates", found }, { "problems", problems } };
            return nullptr;
        });
        services.jobs.run(call, tr("Checking for updates of %1").arg(word(call->server)), std::move(steps));
    });

    router.post("/api/servers/:server/updates/install", [&services](const CallPtr& call) {
        const auto files = filesOf(*call);
        if (files.isEmpty() || !Server::ContentUpdateTask::supports(call->server)) {
            call->fail(400, tr("Select something first."));
            return;
        }
        if (services.jobs.isBusy(call->server->id())) {
            call->fail(409, tr("Something else is being done with this server. Wait until it is finished."));
            return;
        }
        auto steps = std::make_unique<Steps>();
        auto* raw = steps.get();
        const auto task = makeShared<Server::ContentUpdateTask>(call->server, Server::ContentUpdateTask::Mode::Install, files);
        steps->add([task](QString&) { return task; });
        steps->add([raw, task, guard = call->server](QString& error) -> Task::Ptr {
            if (task->found().isEmpty()) {
                error = task->nothingRecognized() ? tr("No site knows any of the files, or none could be reached.") : tr("There are no updates.");
                return nullptr;
            }
            for (const auto& entry : task->found()) {
                raw->add([raw, entry](QString&) {
                    raw->note(tr("%1: %2").arg(entry.update.name, entry.update.newVersion));
                    return entry.install;
                });
            }
            raw->add([raw, guard](QString&) -> Task::Ptr {
                if (guard) {
                    readAgain(guard->contentList(), true);
                    if (guard->isRunning()) {
                        raw->note(tr("Restart the server so that it uses the new versions."));
                    }
                }
                return nullptr;
            });
            return nullptr;
        });
        services.jobs.run(call, tr("Updating %1").arg(word(call->server)), std::move(steps));
    });

    // --- old versions ---

    router.get("/api/servers/:server/history", [](const CallPtr& call) {
        const auto resource = findFile(call->server->contentList(), call->parameter("file"));
        QJsonArray versions;
        if (resource) {
            for (const auto& version : Server::ContentHistory(call->server).versions(*resource)) {
                versions.append(QJsonObject{ { "id", version.id },
                                             { "version", version.version.isEmpty() ? version.fileName : version.version },
                                             { "replaced", version.replaced.toString(Qt::ISODate) } });
            }
        }
        call->ok({ { "versions", versions } });
    });

    router.post("/api/servers/:server/rollback", [](const CallPtr& call) {
        auto* model = call->server->contentList();
        const auto resource = findFile(model, call->body["file"].toString());
        if (!resource) {
            call->fail(404, tr("The file isn't there any more."));
            return;
        }
        if (call->server->isRunning()) {
            call->fail(409, tr("Stop the server before you put an old version of %1 back.").arg(resource->name()));
            return;
        }
        Server::ContentHistory history(call->server);
        for (const auto& version : history.versions(*resource)) {
            if (version.id == call->body["id"].toString()) {
                if (const auto problem = history.restore(version, *resource, model); !problem.isEmpty()) {
                    call->fail(500, problem);
                } else {
                    readAgain(model, true);
                    call->ok();
                }
                return;
            }
        }
        call->fail(404, tr("This version isn't kept any more."));
    });
}

}  // namespace Web
