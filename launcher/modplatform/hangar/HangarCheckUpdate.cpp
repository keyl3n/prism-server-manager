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

#include "HangarCheckUpdate.h"

#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>

#include "Json.h"
#include "ResourceDownloadTask.h"
#include "minecraft/mod/ResourceFolderModel.h"
#include "modplatform/helpers/HashUtils.h"

namespace {
ModPlatform::ModLoaderTypes toFlags(const QList<ModPlatform::ModLoaderType>& list)
{
    ModPlatform::ModLoaderTypes flags;
    for (auto loader : list) {
        flags |= loader;
    }
    return flags;
}
}  // namespace

HangarCheckUpdate::HangarCheckUpdate(QList<Resource*>& resources,
                                     std::vector<Version>& mcVersions,
                                     QList<ModPlatform::ModLoaderType> loadersList,
                                     ResourceFolderModel* resourceModel)
    : CheckUpdateTask(resources, mcVersions, std::move(loadersList), resourceModel), m_api(toFlags(m_loadersList))
{}

bool HangarCheckUpdate::abort()
{
    if (m_requests && m_requests->isRunning()) {
        m_requests->abort();
    }
    emitAborted();
    return true;
}

void HangarCheckUpdate::executeTask()
{
    setStatus(tr("Asking Hangar for the newest versions..."));
    m_requests = makeShared<HangarRequests>();
    QHash<QString, Resource*> byKey;
    const auto minecraft = !m_gameVersions.empty() && !toFlags(m_loadersList).testFlag(ModPlatform::Velocity) ? m_gameVersions.front().toString()
                                                                                                             : QString();
    for (qsizetype i = 0; i < m_resources.size(); i++) {
        const auto key = QString::number(i);
        byKey.insert(key, m_resources[i]);
        m_requests->add(key, m_api.versionsUrl(m_resources[i]->metadata()->project_id.toString(), minecraft));
    }
    connect(m_requests.get(), &HangarRequests::answered, this, [this, byKey](const QString& key, const QJsonDocument& answer) {
        check(byKey.value(key), answer);
    });
    connect(m_requests.get(), &Task::progress, this, &HangarCheckUpdate::setProgress);
    connect(m_requests.get(), &Task::succeeded, this, &HangarCheckUpdate::emitSucceeded);
    m_requests->start();
}

std::optional<ModPlatform::IndexedVersion> HangarCheckUpdate::newest(QList<ModPlatform::IndexedVersion> versions,
                                                                     ModPlatform::IndexedVersionType installedType)
{
    std::stable_sort(versions.begin(), versions.end(), [](const auto& a, const auto& b) { return a.date > b.date; });
    // release, beta, alpha: a higher number is less stable
    const auto limit = installedType.isValid() ? installedType : ModPlatform::IndexedVersionType(ModPlatform::IndexedVersionType::Release);
    for (const auto& version : versions) {
        if (version.version_type <= limit) {
            return version;
        }
    }
    if (versions.isEmpty()) {
        return std::nullopt;
    }
    return versions.first();
}

void HangarCheckUpdate::check(Resource* resource, const QJsonDocument& answer)
{
    if (answer.isNull()) {
        emit checkFailed(resource, tr("Hangar didn't answer or doesn't know this plugin anymore."), {});
        return;
    }
    QList<ModPlatform::IndexedVersion> versions;
    QHash<QString, QString> external;
    try {
        for (const auto& value : answer.object()["result"].toArray()) {
            auto object = value.toObject();
            versions.append(m_api.loadIndexedPackVersion(object));
            external.insert(versions.last().version, m_api.externalUrl(object));
        }
    } catch (const Json::JsonException& e) {
        emit checkFailed(resource, tr("Hangar sent an unexpected answer: %1").arg(e.cause()), {});
        return;
    }
    const auto metadata = resource->metadata();
    const auto latest = newest(versions, metadata->releaseType);
    if (!latest) {
        emit checkFailed(resource, tr("There is no version for this Minecraft version on Hangar."), {});
        return;
    }

    auto pack = std::make_shared<ModPlatform::IndexedPack>();
    pack->name = resource->name();
    pack->slug = metadata->slug;
    pack->addonId = metadata->project_id;
    pack->provider = ModPlatform::ResourceProvider::HANGAR;

    // the metadata may hold another kind of hash than Hangar uses
    auto installedHash = metadata->hash.toLower();
    if (metadata->hash_format != "sha256" && resource->fileinfo().exists()) {
        installedHash = Hashing::hash(resource->fileinfo().absoluteFilePath(), Hashing::Algorithm::Sha256);
    }
    const bool installed = latest->hash.isEmpty() ? latest->version == metadata->version_number : latest->hash == installedHash;
    if (!installed || resource->status() == ResourceStatus::NOT_INSTALLED) {
        if (latest->downloadUrl.isEmpty()) {
            emit checkFailed(resource, tr("Version %1 is out, but it can't be downloaded from Hangar itself.").arg(latest->version),
                             QUrl(external.value(latest->version)));
            return;
        }
        auto oldVersion = metadata->version_number;
        if (oldVersion.isEmpty()) {
            oldVersion = resource->status() == ResourceStatus::NOT_INSTALLED ? tr("Not installed") : tr("Unknown");
        }
        auto download = makeShared<ResourceDownloadTask>(pack, *latest, m_resourceModel, true, "update");
        m_updates.emplace_back(pack->name, installedHash, oldVersion, latest->version, latest->version_type, latest->changelog,
                               ModPlatform::ResourceProvider::HANGAR, download, resource->enabled());
        m_updates.back().file = resource->fileinfo().fileName();
    }
    m_deps.append(std::make_shared<GetModDependenciesTask::PackDependency>(pack, *latest));
}
