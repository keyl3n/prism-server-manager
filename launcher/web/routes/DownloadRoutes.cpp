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

#include <QCache>
#include <QJsonArray>
#include <QRegularExpression>

#include "Application.h"
#include "ResourceDownloadTask.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/tasks/GetModDependenciesTask.h"
#include "modplatform/flame/FlameAPI.h"
#include "modplatform/hangar/HangarAPI.h"
#include "modplatform/modrinth/ModrinthAPI.h"
#include "settings/SettingsObject.h"

namespace Web {

namespace {

using ModPlatform::IndexedPack;
using ModPlatform::IndexedVersion;
using Provider = ModPlatform::ResourceProvider;
using Dependencies = GetModDependenciesTask;

constexpr auto s_pageSize = 25;

/// Whose files are looked for, and for what
struct Target {
    ServerInstance* server = nullptr;
    ResourceFolderModel* folder = nullptr;
    bool dataPacks = false;
    ModPlatform::ModLoaderTypes loaders;

    std::shared_ptr<ResourceAPI> api(Provider provider) const
    {
        const bool flame = (APPLICATION->capabilities() & Application::SupportsFlame) != 0;
        switch (provider) {
            case Provider::MODRINTH:
                return dataPacks || ModrinthAPI::validateModLoaders(loaders) ? std::make_shared<ModrinthAPI>() : nullptr;
            case Provider::FLAME:
                return flame && (dataPacks || FlameAPI::validateModLoaders(loaders)) ? std::make_shared<FlameAPI>() : nullptr;
            case Provider::HANGAR:
                return !dataPacks && HangarAPI::validateModLoaders(loaders) ? std::make_shared<HangarAPI>(loaders) : nullptr;
        }
        return nullptr;
    }
};

std::optional<Target> targetOf(const CallPtr& call)
{
    const auto kind = call->path["kind"];
    Target target{ .server = call->server, .folder = contentFolder(call->server, kind), .dataPacks = kind == "datapacks" };
    if (target.dataPacks) {
        target.loaders = ModPlatform::DataPack;
    } else if (const auto loaders = call->server->supportedModLoaders()) {
        target.loaders = *loaders;
    } else {
        target.folder = nullptr;
    }
    if (!target.folder) {
        call->fail(404, tr("This server software has no plugins or mods."));
        return std::nullopt;
    }
    return target;
}

std::optional<Provider> providerOf(const QString& id)
{
    for (const auto provider : { Provider::MODRINTH, Provider::FLAME, Provider::HANGAR }) {
        if (id == ModPlatform::ProviderCapabilities::name(provider)) {
            return provider;
        }
    }
    return std::nullopt;
}

/// The projects that were shown to somebody. What gets installed is taken from here and not from the browser, so it always is something
/// that comes from one of the sites.
class Known {
   public:
    static Known& instance()
    {
        static Known s_known;
        return s_known;
    }

    IndexedPack::Ptr get(const Target& target, Provider provider, const QString& project) const
    {
        const auto* entry = m_packs.object(key(target, provider, project));
        return entry ? *entry : nullptr;
    }
    void add(const Target& target, const IndexedPack::Ptr& pack)
    {
        m_packs.insert(key(target, pack->provider, pack->addonId.toString()), new IndexedPack::Ptr(pack));
    }

   private:
    static QString key(const Target& target, Provider provider, const QString& project)
    {
        return QStringList{ target.server->id(), target.folder->id(), ModPlatform::ProviderCapabilities::name(provider), project }.join('/');
    }
    QCache<QString, IndexedPack::Ptr> m_packs{ 2000 };
};

/// The ID of the installed version, if the project is installed
QString installedVersion(const Target& target, const IndexedPack& pack)
{
    for (const auto& resource : target.folder->sharedResources()) {
        if (const auto metadata = resource->metadata();
            metadata && metadata->provider == pack.provider && metadata->project_id.toString() == pack.addonId.toString()) {
            return metadata->file_id.toString();
        }
    }
    return {};
}

QJsonObject describePack(const Target& target, const IndexedPack& pack)
{
    QStringList authors;
    for (const auto& author : pack.authors) {
        authors << author.name;
    }
    return { { "project", pack.addonId.toString() },
             { "source", ModPlatform::ProviderCapabilities::name(pack.provider) },
             { "name", pack.name },
             { "description", pack.description },
             { "authors", authors.join(", ") },
             { "icon", pack.logoUrl },
             { "website", pack.websiteUrl },
             { "installed", !installedVersion(target, pack).isEmpty() } };
}

QJsonObject describeVersion(const IndexedVersion& version, const QString& installed)
{
    return { { "id", version.fileId.toString() },
             { "name", version.version },
             { "number", version.version_number },
             { "type", version.version_type.toString() },
             { "minecraft", QJsonArray::fromStringList(version.mcVersion) },
             { "date", version.date },
             { "file", version.fileName },
             { "installed", version.fileId.toString() == installed } };
}

/// Starts a request and makes sure that there is an answer, whatever the site sends
void start(const CallPtr& call, const std::shared_ptr<ResourceAPI>& api, const Task::Ptr& job, const std::shared_ptr<bool>& answered)
{
    if (!job) {
        call->fail(502, tr("This site can't be asked for that."));
        return;
    }
    startRequest(job, [call, api, answered] {
        if (!*answered) {
            call->fail(502, tr("The site sent an answer that couldn't be read."));
        }
    });
}

template <typename T>
ResourceAPI::Callback<T> callbacks(const CallPtr& call, const std::shared_ptr<bool>& answered, std::function<void(T&)> succeeded)
{
    return { .on_succeed =
                 [call, answered, succeeded = std::move(succeeded)](T& result) {
                     *answered = true;
                     if (call->server) {
                         succeeded(result);
                     } else {
                         call->fail(404, tr("This server doesn't exist (any more)."));
                     }
                 },
             .on_fail =
                 [call, answered](const QString& reason, int) {
                     *answered = true;
                     call->fail(502, tr("The site couldn't be reached: %1").arg(reason));
                 },
             .on_abort =
                 [call, answered] {
                     *answered = true;
                     call->fail(502, tr("The site couldn't be reached."));
                 } };
}

void loadVersions(const CallPtr& call, const Target& target, const std::shared_ptr<ResourceAPI>& api, const IndexedPack::Ptr& pack)
{
    ResourceAPI::VersionSearchArgs args{ .pack = pack,
                                         .mcVersions = {},
                                         .loaders = target.loaders,
                                         .resourceType = target.dataPacks ? ModPlatform::ResourceType::DataPack : ModPlatform::ResourceType::Mod };
    const auto minecraft = target.server->minecraftVersion();
    if (!target.dataPacks && !minecraft.isEmpty() && call->parameter("all") != "true") {
        args.mcVersions = std::vector<Version>{ Version(minecraft) };
    }
    const auto answered = std::make_shared<bool>(false);
    auto handlers = callbacks<QVector<IndexedVersion>>(call, answered, [call, target, pack](QVector<IndexedVersion>& versions) {
        const auto installed = installedVersion(target, *pack);
        QJsonArray array;
        pack->versions.clear();
        for (const auto& version : versions) {
            if (version.downloadUrl.isEmpty() || (target.loaders && version.loaders && !(version.loaders & target.loaders))) {
                continue;
            }
            pack->versions.append(version);
            array.append(describeVersion(version, installed));
        }
        pack->versionsLoaded = true;
        Known::instance().add(target, pack);
        call->ok({ { "pack", describePack(target, *pack) }, { "versions", array } });
    });
    start(call, api, api->getProjectVersions(std::move(args), std::move(handlers)), answered);
}

/// The things somebody chose in the browser. Answers itself if one is unknown.
std::optional<QList<std::shared_ptr<Dependencies::PackDependency>>> chosenOf(const CallPtr& call, const Target& target)
{
    QList<std::shared_ptr<Dependencies::PackDependency>> chosen;
    for (const auto& value : call->body["items"].toArray()) {
        const auto item = value.toObject();
        const auto provider = providerOf(item["source"].toString());
        const auto pack = provider ? Known::instance().get(target, *provider, item["project"].toString()) : nullptr;
        const auto version = pack ? std::ranges::find_if(pack->versions, [&](const IndexedVersion& known) {
            return known.fileId.toString() == item["version"].toString();
        })
                                  : QList<IndexedVersion>::iterator();
        if (!pack || version == pack->versions.end()) {
            call->fail(409, tr("%1 isn't known any more. Search for it again.").arg(item["name"].toString()));
            return std::nullopt;
        }
        chosen.append(std::make_shared<Dependencies::PackDependency>(pack, *version));
    }
    if (chosen.isEmpty()) {
        call->fail(400, tr("Select something first."));
        return std::nullopt;
    }
    return chosen;
}

QJsonObject describeChoice(const Target& target, const Dependencies::PackDependency& choice)
{
    auto object = describeVersion(choice.version, installedVersion(target, *choice.pack));
    object["version"] = choice.version.fileId.toString();
    object["versionName"] = choice.version.version;
    object["name"] = choice.pack->name;
    object["project"] = choice.pack->addonId.toString();
    object["source"] = ModPlatform::ProviderCapabilities::name(choice.pack->provider);
    return object;
}

}  // namespace

void startRequest(const Task::Ptr& job, const std::function<void()>& finished)
{
    // nobody sits at the computer to answer whether to try again
    auto quiet = std::make_shared<NetJob::Quiet>();
    QObject::connect(
        job.get(), &Task::finished, APPLICATION,
        [job, quiet, finished] {
            finished();
            // the connection holds the job, which can only go when this is over
            QMetaObject::invokeMethod(APPLICATION, [job] { job->disconnect(APPLICATION); }, Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
    job->start();
}

void addDownloadRoutes(Router& router, Services& services)
{
    // Read-only logins can't install anything, so they have no reason to search either

    router.get(
        "/api/servers/:server/downloads/:kind/sources",
        [](const CallPtr& call) {
            const auto target = targetOf(call);
            if (!target) {
                return;
            }
            QJsonArray sources;
            for (const auto provider : { Provider::MODRINTH, Provider::FLAME, Provider::HANGAR }) {
                const auto api = target->api(provider);
                if (!api) {
                    continue;
                }
                QJsonArray sorting;
                for (const auto& method : api->getSortingMethods()) {
                    sorting.append(QJsonObject{ { "index", static_cast<int>(method.index) }, { "name", method.readable_name } });
                }
                sources.append(QJsonObject{ { "id", ModPlatform::ProviderCapabilities::name(provider) },
                                            { "name", ModPlatform::ProviderCapabilities::readableName(provider) },
                                            { "sorting", sorting } });
            }
            call->ok({ { "sources", sources }, { "minecraft", target->server->minecraftVersion() }, { "running", target->server->isRunning() } });
        },
        Role::Write);

    router.get(
        "/api/servers/:server/downloads/:kind/search",
        [](const CallPtr& call) {
            const auto target = targetOf(call);
            if (!target) {
                return;
            }
            const auto provider = providerOf(call->parameter("source"));
            const auto api = provider ? target->api(*provider) : nullptr;
            if (!api) {
                call->fail(400, tr("There is nothing here."));
                return;
            }
            const auto offset = qMax(0, call->parameter("offset").toInt());
            ResourceAPI::SearchArgs args;
            args.type = target->dataPacks ? ModPlatform::ResourceType::DataPack : ModPlatform::ResourceType::Mod;
            args.offset = offset;
            args.search = call->parameter("text").left(200);
            args.loaders = target->loaders;
            const auto sort = call->parameter("sort").toUInt();
            for (const auto& method : api->getSortingMethods()) {
                if (method.index == sort || !args.sorting) {
                    args.sorting = method;
                }
            }
            const auto minecraft = target->server->minecraftVersion();
            if (!target->dataPacks) {
                if (!minecraft.isEmpty() && call->parameter("all") != "true") {
                    args.versions = std::vector<Version>{ Version(minecraft) };
                }
                // mods that only do something for players are of no use here
                if (!ModPlatform::isPluginLoaders(target->loaders)) {
                    args.side = ModPlatform::Side::ServerSide;
                }
            }
            const auto answered = std::make_shared<bool>(false);
            auto handlers = callbacks<QList<IndexedPack::Ptr>>(call, answered, [call, target = *target, offset](QList<IndexedPack::Ptr>& packs) {
                QJsonArray array;
                for (const auto& pack : packs) {
                    // the versions that are already known stay
                    if (!Known::instance().get(target, pack->provider, pack->addonId.toString())) {
                        Known::instance().add(target, pack);
                    }
                    array.append(describePack(target, *pack));
                }
                call->ok({ { "packs", array }, { "next", offset + s_pageSize }, { "more", packs.size() >= s_pageSize } });
            });
            start(call, api, api->searchProjects(std::move(args), std::move(handlers)), answered);
        },
        Role::Write);

    router.get(
        "/api/servers/:server/downloads/:kind/versions",
        [](const CallPtr& call) {
            // it becomes a part of addresses
            static const QRegularExpression s_project(R"(^[\w.\-]{1,100}$)");
            const auto target = targetOf(call);
            if (!target) {
                return;
            }
            const auto provider = providerOf(call->parameter("source"));
            const auto project = call->parameter("project");
            const auto api = provider ? target->api(*provider) : nullptr;
            if (!api || !s_project.match(project).hasMatch()) {
                call->fail(400, tr("There is nothing here."));
                return;
            }
            if (const auto pack = Known::instance().get(*target, *provider, project)) {
                loadVersions(call, *target, api, pack);
                return;
            }
            // something that is installed and wasn't searched for
            const auto pack = std::make_shared<IndexedPack>();
            pack->addonId = project;
            pack->provider = *provider;
            const auto answered = std::make_shared<bool>(false);
            auto handlers = callbacks<IndexedPack::Ptr>(call, answered, [call, target = *target, api](IndexedPack::Ptr& loaded) {
                loadVersions(call, target, api, loaded);
            });
            start(call, api, api->getProjectInfo({ pack }, std::move(handlers), false), answered);
        },
        Role::Write);

    // Finds out what else the chosen things need, for the review before the installation
    router.post("/api/servers/:server/downloads/:kind/review", [](const CallPtr& call) {
        const auto target = targetOf(call);
        const auto chosen = target ? chosenOf(call, *target) : std::nullopt;
        if (!chosen) {
            return;
        }
        QJsonArray items;
        for (const auto& choice : *chosen) {
            items.append(describeChoice(*target, *choice));
        }
        auto* mods = dynamic_cast<ModFolderModel*>(target->folder);
        if (!mods || APPLICATION->settings()->get("ModDependenciesDisabled").toBool()) {
            call->ok({ { "items", items } });
            return;
        }
        const auto task = makeShared<Dependencies>(target->server, mods, *chosen);
        const auto weak = task.toWeakRef();
        startRequest(task, [call, target = *target, weak, items]() mutable {
            const auto task = weak.lock();
            if (!call->server || !task) {
                call->fail(404, tr("This server doesn't exist (any more)."));
                return;
            }
            const auto extra = task->getExtraInfo();
            for (const auto& dependency : task->getDependecies()) {
                const auto& pack = dependency->pack;
                if (dependency->version.downloadUrl.isEmpty()) {
                    continue;
                }
                if (!std::ranges::any_of(pack->versions, [&](const IndexedVersion& version) { return version.fileId == dependency->version.fileId; })) {
                    pack->versions.append(dependency->version);
                }
                Known::instance().add(target, pack);
                auto object = describeChoice(target, *dependency);
                const auto info = extra.value(pack->addonId.toString());
                object["requiredBy"] = QJsonArray::fromStringList(info.required_by);
                object["maybeInstalled"] = info.maybe_installed;
                items.append(object);
            }
            QJsonArray warnings = QJsonArray::fromStringList(task->warnings());
            if (!task->wasSuccessful()) {
                warnings.append(tr("Couldn't find out what else is needed: %1").arg(task->failReason()));
            }
            call->ok({ { "items", items }, { "warnings", warnings } });
        });
    });

    router.post("/api/servers/:server/downloads/:kind/install", [&services](const CallPtr& call) {
        const auto target = targetOf(call);
        const auto chosen = target ? chosenOf(call, *target) : std::nullopt;
        if (!chosen) {
            return;
        }
        if (services.jobs.isBusy(target->server->id())) {
            call->fail(409, tr("Something else is being done with this server. Wait until it is finished."));
            return;
        }
        const bool indexed = !APPLICATION->settings()->get("ModMetadataDisabled").toBool();
        auto steps = std::make_unique<Steps>();
        auto* raw = steps.get();
        const auto guard = call->server;
        const QPointer<ResourceFolderModel> folder(target->folder);
        for (const auto& choice : *chosen) {
            steps->add([choice, folder, indexed](QString& error) -> Task::Ptr {
                if (!folder) {
                    error = tr("This server doesn't exist (any more).");
                    return nullptr;
                }
                return makeShared<ResourceDownloadTask>(choice->pack, choice->version, folder, indexed);
            });
        }
        steps->add([raw, folder, guard, dataPacks = target->dataPacks](QString&) -> Task::Ptr {
            if (folder) {
                folder->update();
            }
            if (guard && guard->isRunning()) {
                raw->note(dataPacks ? tr("Type \"/reload\" in the console or restart the server so that it loads the data packs.")
                                    : tr("Restart the server so that it loads the new files."));
            }
            return nullptr;
        });
        services.jobs.run(call, target->dataPacks ? tr("Downloading data packs") : tr("Downloading plugins and mods"), std::move(steps));
    });
}

}  // namespace Web
