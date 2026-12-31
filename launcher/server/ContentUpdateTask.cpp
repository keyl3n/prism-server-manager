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

#include "ContentUpdateTask.h"

#include "Application.h"
#include "LuckPermsUpdate.h"
#include "ServerInstance.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ModFolderModel.h"
#include "modplatform/EnsureMetadataTask.h"
#include "modplatform/flame/FlameCheckUpdate.h"
#include "modplatform/hangar/HangarCheckUpdate.h"
#include "modplatform/modrinth/ModrinthCheckUpdate.h"

namespace Server {

namespace {
bool usable(ModPlatform::ResourceProvider provider, ServerInstance* instance)
{
    switch (provider) {
        case ModPlatform::ResourceProvider::FLAME:
            return (APPLICATION->capabilities() & Application::SupportsFlame) != 0;
        case ModPlatform::ResourceProvider::HANGAR:
            return HangarAPI::validateModLoaders(instance->supportedModLoaders().value_or(ModPlatform::ModLoaderTypes()));
        case ModPlatform::ResourceProvider::MODRINTH:
            break;
    }
    return true;
}

constexpr ModPlatform::ResourceProvider allProviders[] = { ModPlatform::ResourceProvider::MODRINTH, ModPlatform::ResourceProvider::HANGAR,
                                                           ModPlatform::ResourceProvider::FLAME };
}  // namespace

ContentUpdateTask::ContentUpdateTask(ServerInstance* instance, Mode mode, QStringList files)
    : m_instance(instance), m_mode(mode), m_files(std::move(files)), m_gameVersions{ Version(instance->minecraftVersion()) }
{
    m_wait.setInterval(100);
    connect(&m_wait, &QTimer::timeout, this, &ContentUpdateTask::waitForFolder);
}

ContentUpdateTask::~ContentUpdateTask() = default;

bool ContentUpdateTask::supports(ServerInstance* instance)
{
    return instance->typeInfo().content != Content::None && instance->supportedModLoaders().has_value() &&
           !APPLICATION->settings()->get("ModMetadataDisabled").toBool();
}

bool ContentUpdateTask::abort()
{
    if (m_aborted) {
        return true;
    }
    m_aborted = true;
    m_wait.stop();
    m_steps.clear();
    if (m_current && m_current->isRunning()) {
        m_current->abort();
    }
    emitAborted();
    return true;
}

void ContentUpdateTask::executeTask()
{
    if (!supports(m_instance)) {
        emitFailed(tr("There are no updates for the software of this server."));
        return;
    }
    setStatus(tr("Reading the installed files..."));
    m_instance->contentList()->update();
    m_wait.start();
}

void ContentUpdateTask::waitForFolder()
{
    // the names and versions inside of the files are read in other threads
    constexpr int maxWaits = 1200;
    auto* model = m_instance->contentList();
    if (++m_waited < maxWaits && (model->isUpdating() || model->hasPendingParseTasks())) {
        return;
    }
    m_wait.stop();
    begin();
}

void ContentUpdateTask::begin()
{
    for (const auto& shared : m_instance->contentList()->sharedResources()) {
        const auto* mod = dynamic_cast<const Mod*>(shared.get());
        if (!mod || mod->type() == ResourceType::FOLDER || !mod->fileinfo().isFile() ||
            (!m_files.isEmpty() && !m_files.contains(mod->fileinfo().fileName()))) {
            continue;
        }
        Resource::Ptr resource = shared;
        if (m_mode == Mode::Check) {
            // The metadata that is found goes in the resource. The ones in the model must only have what is in the folder, or
            // an update would later not know that it replaces something.
            auto copy = makeShared<Mod>(mod->fileinfo());
            copy->setDetails(mod->details());
            copy->setStatus(mod->status());
            if (mod->metadata()) {
                copy->setMetadata(*mod->metadata());
            }
            resource = copy;
        }
        m_resources.append(resource);

        if (LuckPerms::isLuckPerms(resource.get())) {
            // luckperms.net has builds that the other sites don't have
            m_luckPerms.append(resource.get());
        } else if (resource->metadata() && resource->status() != ResourceStatus::NO_METADATA) {
            m_known[resource->metadata()->provider].append(resource.get());
        } else {
            m_unknown.append(resource.get());
        }
    }
    m_candidates = m_resources.size();
    m_recognized = m_candidates - m_unknown.size();

    for (const auto provider : allProviders) {
        if (usable(provider, m_instance)) {
            m_steps.append([this, provider] { identify(provider); });
        }
    }
    for (const auto provider : allProviders) {
        if (usable(provider, m_instance)) {
            m_steps.append([this, provider] { check(provider); });
        }
    }
    m_steps.append([this] { checkLuckPerms(); });
    next();
}

void ContentUpdateTask::next()
{
    if (m_aborted) {
        return;
    }
    if (m_steps.isEmpty()) {
        emitSucceeded();
        return;
    }
    const auto step = m_steps.takeFirst();
    step();
}

void ContentUpdateTask::startStep(const Task::Ptr& task)
{
    // the last one is done, but this may be called from one of its signals
    if (m_current) {
        m_current->disconnect(this);
        auto old = m_current;
        QTimer::singleShot(0, this, [old] {});
    }
    m_current = task;
    connect(task.get(), &Task::status, this, &ContentUpdateTask::setStatus);
    // a site that can't be reached must not keep the others from being asked
    connect(task.get(), &Task::finished, this, &ContentUpdateTask::next, Qt::QueuedConnection);
    task->start();
}

void ContentUpdateTask::identify(Provider provider)
{
    if (m_unknown.isEmpty()) {
        next();
        return;
    }
    const auto index = m_mode == Mode::Check ? QDir(m_index.path()) : m_instance->contentList()->indexDir();
    auto task = makeShared<EnsureMetadataTask>(m_unknown, index, provider);
    connect(task.get(), &EnsureMetadataTask::metadataReady, this, [this](Resource* resource) {
        if (resource->metadata() && m_unknown.removeOne(resource)) {
            m_known[resource->metadata()->provider].append(resource);
            m_recognized++;
        }
    });
    if (const auto hashing = task->getHashingTask()) {
        m_steps.prepend([this, task] { startStep(task); });
        startStep(hashing);
    } else {
        startStep(task);
    }
}

void ContentUpdateTask::check(Provider provider)
{
    auto& resources = m_known[provider];
    if (resources.isEmpty()) {
        next();
        return;
    }
    const auto loaders = m_instance->modLoadersList();
    auto* model = m_instance->contentList();
    const auto name = ModPlatform::ProviderCapabilities::readableName(provider);
    switch (provider) {
        case Provider::MODRINTH:
            runCheck(new ModrinthCheckUpdate(resources, m_gameVersions, loaders, model), name);
            break;
        case Provider::FLAME:
            runCheck(new FlameCheckUpdate(resources, m_gameVersions, loaders, model), name);
            break;
        case Provider::HANGAR:
            runCheck(new HangarCheckUpdate(resources, m_gameVersions, loaders, model), name);
            break;
    }
}

void ContentUpdateTask::checkLuckPerms()
{
    if (m_luckPerms.isEmpty()) {
        next();
        return;
    }
    runCheck(new LuckPerms::CheckUpdate(m_luckPerms, m_gameVersions, m_instance->contentList()), "luckperms.net");
}

void ContentUpdateTask::runCheck(CheckUpdateTask* task, const QString& providerName)
{
    const shared_qobject_ptr<CheckUpdateTask> shared(task);
    connect(task, &CheckUpdateTask::checkFailed, this, [this](Resource* resource, const QString& reason, const QUrl& url) {
        m_problems.append({ resource->fileinfo().fileName(), resource->name(), reason, url });
    });
    connect(task, &Task::finished, this, [this, task, providerName] {
        for (const auto& update : task->getUpdates()) {
            Found found;
            found.update = { update.file, update.name, update.oldVersion, update.newVersion, providerName };
            found.changelog = update.changelog;
            if (m_mode == Mode::Install) {
                found.install = update.download;
            }
            m_found.append(found);
        }
    });
    startStep(shared);
}

}  // namespace Server
