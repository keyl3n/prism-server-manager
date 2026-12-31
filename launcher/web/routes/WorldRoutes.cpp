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
#include <QElapsedTimer>
#include <QJsonArray>
#include <QTemporaryDir>

#include "FileSystem.h"
#include "MMCZip.h"
#include "minecraft/WorldList.h"
#include "server/ServerProperties.h"
#include "web/Theme.h"

namespace Web {

namespace {

/// Reads the folder again. That's a lot of work with large worlds, so not each time somebody asks.
void readAgain(WorldList* worlds, bool now)
{
    static QHash<const WorldList*, QElapsedTimer> s_read;
    auto& age = s_read[worlds];
    if (now || !age.isValid() || age.elapsed() > 60000) {
        worlds->update();
        age.start();
    }
}

int findWorld(const WorldList* worlds, const QString& folder)
{
    const auto& all = worlds->allWorlds();
    for (int i = 0; i < all.size(); i++) {
        if (all[i].folderName() == folder) {
            return i;
        }
    }
    return -1;
}

QString levelName(const ServerInstance* server)
{
    Server::ServerProperties properties;
    properties.load(server->serverPropertiesPath());
    return properties.value("level-name", "world");
}

/// The files of worlds can't be moved while a server has them open, and copies of them would be broken
bool isFree(const CallPtr& call, Services& services)
{
    if (call->server->isRunning()) {
        call->fail(409, tr("Stop the server before you change its worlds."));
        return false;
    }
    if (services.jobs.isBusy(call->server->id())) {
        call->fail(409, tr("Something else is being done with this server. Wait until it is finished."));
        return false;
    }
    return true;
}

/// Finds the world a request is about. Answers itself if there is none.
std::optional<World> worldOf(const CallPtr& call)
{
    auto* worlds = call->server->worldList();
    const int index = findWorld(worlds, call->body["world"].toString());
    if (index < 0) {
        call->fail(404, tr("The world isn't there any more."));
        return std::nullopt;
    }
    return worlds->allWorlds()[index];
}

/// Whether everything in the archive stays inside of the folder it is unpacked to
bool isHarmless(const QString& archive)
{
    MMCZip::ArchiveReader reader(archive);
    if (!reader.collectFiles(false)) {
        return false;
    }
    for (auto name : reader.getFiles()) {
        name.replace('\\', '/');
        if (name.startsWith('/') || name.contains(':') || name.split('/').contains("..")) {
            return false;
        }
    }
    return true;
}

}  // namespace

void addWorldRoutes(Router& router, Services& services)
{
    router.get("/api/servers/:server/worlds", [](const CallPtr& call) {
        auto* worlds = call->server->worldList();
        readAgain(worlds, call->parameter("refresh") == "true");
        const auto level = levelName(call->server);
        QJsonArray array;
        for (const auto& world : worlds->allWorlds()) {
            const auto played = world.lastPlayed();
            array.append(QJsonObject{ { "folder", world.folderName() },
                                      { "name", world.name() },
                                      { "gameMode", world.gameType().toTranslatedString() },
                                      { "lastPlayed", played.isValid() ? played.toString(Qt::ISODate) : QString() },
                                      { "seed", QString::number(world.seed()) },
                                      { "size", static_cast<double>(world.bytes()) },
                                      { "icon", !world.iconFile().isEmpty() },
                                      { "active", world.folderName() == level || world.folderName().startsWith(level + "_") } });
        }
        call->ok({ { "worlds", array }, { "running", call->server->isRunning() } });
    });

    router.get("/api/servers/:server/worlds/icon", [](const CallPtr& call) {
        auto* worlds = call->server->worldList();
        const int index = findWorld(worlds, call->parameter("world"));
        const QPixmap icon(index < 0 ? QString() : worlds->allWorlds()[index].iconFile());
        Response response;
        response.type = "image/png";
        response.body = icon.isNull() ? Theme::icon("unknown_server", 64) : Theme::toPng(icon, 64);
        response.headers.emplaceBack("Cache-Control", "private, max-age=60");
        call->send(response);
    });

    router.post("/api/servers/:server/worlds/rename", [&services](const CallPtr& call) {
        const auto name = call->body["name"].toString().trimmed();
        auto world = isFree(call, services) ? worldOf(call) : std::nullopt;
        if (!world) {
            return;
        }
        if (name.isEmpty() || name.size() > 100) {
            call->fail(400, tr("Enter a name for the world."));
            return;
        }
        const bool active = world->folderName() == levelName(call->server);
        if (active) {
            // the folder would get another name, and the server would make a new world the next time
            call->fail(409, tr("This is the world the server uses. Choose another one as \"level-name\" in the server properties first."));
            return;
        }
        if (world->rename(name)) {
            readAgain(call->server->worldList(), true);
            call->ok();
        } else {
            call->fail(500, tr("The world couldn't be renamed."));
        }
    });

    router.post("/api/servers/:server/worlds/copy", [&services](const CallPtr& call) {
        const auto name = call->body["name"].toString().trimmed();
        const auto world = isFree(call, services) ? worldOf(call) : std::nullopt;
        if (!world) {
            return;
        }
        if (name.isEmpty() || name.size() > 100) {
            call->fail(400, tr("Enter a name for the world."));
            return;
        }
        const auto folder = call->server->worldList()->dir().absolutePath();
        auto steps = std::make_unique<Steps>();
        steps->add([world = *world, folder, name](QString&) {
            return makeShared<Work>(tr("Copying %1...").arg(world.name()), [world, folder, name]() mutable {
                return world.install(folder, name) ? QString() : tr("The world couldn't be copied.");
            });
        });
        steps->add([guard = call->server](QString&) -> Task::Ptr {
            if (guard) {
                readAgain(guard->worldList(), true);
            }
            return nullptr;
        });
        services.jobs.run(call, tr("Copying a world"), std::move(steps));
    });

    router.post("/api/servers/:server/worlds/delete", [&services](const CallPtr& call) {
        if (!isFree(call, services) || !worldOf(call)) {
            return;
        }
        auto* worlds = call->server->worldList();
        const bool deleted = worlds->deleteWorld(findWorld(worlds, call->body["world"].toString()));
        readAgain(worlds, true);
        if (deleted) {
            call->ok();
        } else {
            call->fail(500, tr("The world couldn't be deleted. Another program may have it open."));
        }
    });

    router.post("/api/servers/:server/worlds/reset-icon", [](const CallPtr& call) {
        if (!worldOf(call)) {
            return;
        }
        auto* worlds = call->server->worldList();
        worlds->resetIcon(findWorld(worlds, call->body["world"].toString()));
        call->ok();
    });

    router.upload("/api/servers/:server/worlds/add", [&services](const CallPtr& call) {
        if (!isFree(call, services)) {
            return;
        }
        const auto folder = call->server->worldList()->dir().absolutePath();
        FS::ensureFolderPathExists(folder);
        // worlds without a name of their own are called like the file
        const auto name = FS::RemoveInvalidFilenameChars(QFileInfo(call->parameter("name")).completeBaseName()).left(100);
        const auto upload = call->request.upload;
        const auto unpacked = std::make_shared<QTemporaryDir>();
        const auto archive = unpacked->filePath((name.isEmpty() || name.startsWith('.') ? "world" : name) + ".zip");
        auto steps = std::make_unique<Steps>();
        steps->add([upload, unpacked, archive, folder](QString&) {
            return makeShared<Work>(tr("Unpacking the world..."), [upload, unpacked, archive, folder] {
                if (!QFile::copy(upload->fileName(), archive)) {
                    return tr("There isn't enough space for the world.");
                }
                World world{ QFileInfo(archive) };
                if (!world.isValid() || !isHarmless(archive)) {
                    return tr("There is no world in this file. It has to be a ZIP file with the folder of a world, with its level.dat.");
                }
                return world.install(folder) ? QString() : tr("The world couldn't be unpacked.");
            });
        });
        steps->add([guard = call->server](QString&) -> Task::Ptr {
            if (guard) {
                readAgain(guard->worldList(), true);
            }
            return nullptr;
        });
        services.jobs.run(call, tr("Adding a world"), std::move(steps));
    });
}

}  // namespace Web
