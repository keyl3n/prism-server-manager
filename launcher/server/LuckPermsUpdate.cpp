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

#include "LuckPermsUpdate.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include "Application.h"
#include "Version.h"
#include "minecraft/mod/MetadataHandler.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ResourceFolderModel.h"
#include "minecraft/mod/tasks/LocalModParseTask.h"
#include "net/Download.h"
#include "server/ContentHistory.h"
#include "server/ServerInstance.h"

namespace Server::LuckPerms {

namespace {
const QRegularExpression s_version(R"(^\d+(\.\d+)+([-+][0-9A-Za-z.]+)?$)");
const QRegularExpression s_commit(R"(^[0-9a-f]{7,40}$)");
// "LuckPerms-Bukkit-5.5.91.jar", "LuckPerms-Bukkit-Legacy-5.5.91.jar"
const QRegularExpression s_platformInName(R"(^LuckPerms-([A-Za-z]+(-Legacy)?)-)", QRegularExpression::CaseInsensitiveOption);
const QRegularExpression s_jarName(R"(^[A-Za-z0-9._+-]+\.jar$)");

bool readable(const QString& version)
{
    return s_version.match(version.trimmed()).hasMatch();
}
}  // namespace

std::optional<Release> Release::parse(const QByteArray& json, QString* error)
{
    auto fail = [error](const QString& problem) -> std::optional<Release> {
        if (error) {
            *error = problem;
        }
        return std::nullopt;
    };
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return fail(parseError.errorString());
    }
    if (!document.isObject()) {
        return fail(QObject::tr("not a JSON object"));
    }
    const auto object = document.object();

    Release release;
    release.version = object.value("version").toString().trimmed();
    if (!readable(release.version)) {
        return fail(QObject::tr("no version number"));
    }
    const auto timestamp = object.value("versionTimestamp").toDouble();
    if (timestamp > 0) {
        release.published = QDateTime::fromMSecsSinceEpoch(qint64(timestamp));
    }
    const auto downloads = object.value("downloads").toObject();
    for (auto it = downloads.begin(); it != downloads.end(); ++it) {
        const QUrl url(it.value().toString());
        // only files from LuckPerms itself
        if (url.scheme() == "https" && (url.host() == "luckperms.net" || url.host().endsWith(".luckperms.net"))) {
            release.downloads.insert(it.key(), url);
        }
    }
    if (release.downloads.isEmpty()) {
        return fail(QObject::tr("no downloads"));
    }
    for (const auto& value : object.value("changeLog").toArray()) {
        const auto entry = value.toObject();
        Change change{ entry.value("version").toString().trimmed(), entry.value("title").toString().trimmed(),
                       entry.value("commit").toString().trimmed().toLower() };
        if (!change.version.isEmpty() && !change.title.isEmpty()) {
            release.changes.append(change);
        }
    }
    return release;
}

bool isLuckPerms(const Resource* resource)
{
    const auto* mod = dynamic_cast<const Mod*>(resource);
    // the name in plugin.yml, the id of the others (velocity-plugin.json, fabric.mod.json, mods.toml)
    return mod && mod->mod_id().compare("luckperms", Qt::CaseInsensitive) == 0;
}

QString platformFor(Server::Type type, const QString& fileName)
{
    switch (type) {
        case Server::Type::Paper:
        case Server::Type::Folia:
        case Server::Type::Purpur:
        case Server::Type::Spigot:
        case Server::Type::Bukkit:
            // the legacy build is for servers older than 1.8.8
            return fileName.contains("legacy", Qt::CaseInsensitive) ? "bukkit-legacy" : "bukkit";
        case Server::Type::Velocity:
            return "velocity";
        case Server::Type::Fabric:
        case Server::Type::Quilt:
            return "fabric";
        case Server::Type::Forge:
            return "forge";
        case Server::Type::NeoForge:
            return "neoforge";
        default:
            break;
    }
    // own server jars: the name of the installed file tells
    const auto match = s_platformInName.match(fileName);
    return match.hasMatch() ? match.captured(1).toLower() : QString();
}

bool isNewer(const QString& version, const QString& installed)
{
    if (!readable(installed)) {
        return true;
    }
    return Version(version.trimmed()) > Version(installed.trimmed());
}

QString changelog(const Release& release, const QString& installed)
{
    QString items;
    bool complete = false;
    for (const auto& change : release.changes) {
        if (!isNewer(change.version, installed)) {
            // the list goes back to the installed build
            complete = true;
            continue;
        }
        items += QString("<li><b>%1</b>: %2").arg(change.version.toHtmlEscaped(), change.title.toHtmlEscaped());
        if (s_commit.match(change.commit).hasMatch()) {
            items += QString(" (<a href=\"https://github.com/LuckPerms/LuckPerms/commit/%1\">%2</a>)").arg(change.commit, change.commit.left(7));
        }
        items += "</li>";
    }
    QString html;
    if (!items.isEmpty()) {
        html += "<ul>" + items + "</ul>";
    }
    if (!complete) {
        html += QObject::tr("<p>All changes: <a href=\"https://github.com/LuckPerms/LuckPerms/commits\">github.com/LuckPerms/LuckPerms</a></p>");
    }
    return html;
}

bool isLuckPermsJar(const QString& path, const QString& version)
{
    Mod mod{ QFileInfo(path) };
    if (!ModUtils::processZIP(mod) || !isLuckPerms(&mod)) {
        return false;
    }
    const auto found = mod.version().trimmed();
    return found == version || !readable(found);
}

QString install(const QString& downloaded, const QString& version, const QString& installed, const QString& target)
{
    const auto targetName = QFileInfo(target).fileName();
    // luckperms.net publishes no checksums, so this is what tells a broken or wrong download
    if (!isLuckPermsJar(downloaded, version)) {
        QFile::remove(downloaded);
        return QObject::tr("The file from luckperms.net isn't LuckPerms %1, so it wasn't installed.").arg(version);
    }
    const bool sameName = QFileInfo(installed) == QFileInfo(target);
    if (!sameName && QFileInfo::exists(target) && !QFile::remove(target)) {
        QFile::remove(downloaded);
        return QObject::tr("LuckPerms %1 wasn't installed: %2 is in the way and couldn't be removed.").arg(version, targetName);
    }
    // a running server has its jars open, which keeps Windows from removing them
    if (QFileInfo::exists(installed) && !QFile::remove(installed)) {
        QFile::remove(downloaded);
        return QObject::tr("LuckPerms %1 wasn't installed: %2 is in use. Stop the server and update again.")
            .arg(version, QFileInfo(installed).fileName());
    }
    if (!QFile::rename(downloaded, target)) {
        return QObject::tr("LuckPerms %1 was downloaded to %2, but it couldn't be renamed to %3. Rename it yourself before starting the server.")
            .arg(version, QFileInfo(downloaded).fileName(), targetName);
    }
    return {};
}

// --- the update check -----------------------------------------------------------------------------------------------------

CheckUpdate::CheckUpdate(QList<Resource*>& resources, std::vector<Version>& gameVersions, ResourceFolderModel* resourceModel)
    : CheckUpdateTask(resources, gameVersions, {}, resourceModel)
{}

bool CheckUpdate::abort()
{
    if (m_job) {
        return m_job->abort();
    }
    return true;
}

void CheckUpdate::executeTask()
{
    setStatus(tr("Asking luckperms.net for the newest LuckPerms"));
    auto [download, response] = Net::Download::makeByteArray(QUrl(s_metadataUrl));
    m_response = response;
    m_job.reset(new NetJob(tr("LuckPerms update check"), APPLICATION->network()));
    m_job->addNetAction(download);
    connect(m_job.get(), &Task::finished, this, &CheckUpdate::checkResponse);
    m_job->start();
}

void CheckUpdate::checkResponse()
{
    if (m_job->getState() == Task::State::AbortedByUser) {
        emitAborted();
        return;
    }
    QString problem;
    std::optional<Release> release;
    if (!m_job->wasSuccessful()) {
        problem = tr("Couldn't reach luckperms.net: %1").arg(m_job->failReason());
    } else if (release = Release::parse(*m_response, &problem); !release) {
        problem = tr("luckperms.net sent an unexpected answer (%1).").arg(problem);
    }
    if (!release) {
        // the other updates go ahead
        for (auto* resource : m_resources) {
            emit checkFailed(resource, problem, QUrl(s_downloadPage));
        }
        emitSucceeded();
        return;
    }

    const auto* server = dynamic_cast<ServerInstance*>(m_resourceModel->instance());
    for (auto* resource : m_resources) {
        const auto* mod = dynamic_cast<const Mod*>(resource);
        if (!mod) {
            continue;
        }
        const auto file = resource->fileinfo();
        const auto platform = platformFor(server ? server->serverType() : Server::Type::Custom, file.fileName());
        if (platform.isEmpty()) {
            emit checkFailed(resource, tr("Couldn't tell which build of LuckPerms this server needs."), QUrl(s_downloadPage));
            continue;
        }
        const auto url = release->downloads.value(platform);
        if (url.isEmpty()) {
            emit checkFailed(resource, tr("luckperms.net has no %1 build of LuckPerms.").arg(platform), QUrl(s_downloadPage));
            continue;
        }
        const auto installed = mod->version().trimmed();
        if (!isNewer(release->version, installed)) {
            continue;
        }

        auto targetName = url.fileName();
        if (!s_jarName.match(targetName).hasMatch()) {
            targetName = QString("LuckPerms-%1-%2.jar").arg(platform, release->version);
        }
        if (!resource->enabled()) {
            targetName += ".disabled";
        }
        // a jar that came from Modrinth has metadata, which doesn't describe the new file
        const auto metadata = resource->metadata();
        auto task = makeShared<UpdateTask>(url, release->version, file.absoluteFilePath(), file.dir().absoluteFilePath(targetName),
                                           metadata ? metadata->slug : QString(), m_resourceModel);
        Update update(mod->name(), {}, installed.isEmpty() ? tr("unknown") : installed, release->version, std::nullopt,
                      changelog(*release, installed), std::nullopt, task);
        update.providerName = "luckperms.net";
        update.file = file.fileName();
        m_updates.push_back(std::move(update));
    }
    emitSucceeded();
}

// --- installing an update -------------------------------------------------------------------------------------------------

UpdateTask::UpdateTask(QUrl url,
                       QString version,
                       QString installedPath,
                       QString targetPath,
                       QString metadataSlug,
                       ResourceFolderModel* resourceModel)
    : m_url(std::move(url))
    , m_version(std::move(version))
    , m_installedPath(std::move(installedPath))
    , m_targetPath(std::move(targetPath))
    , m_metadataSlug(std::move(metadataSlug))
    , m_resourceModel(resourceModel)
{}

bool UpdateTask::abort()
{
    if (m_job && m_job->isRunning()) {
        return m_job->abort();
    }
    return Task::abort();
}

void UpdateTask::executeTask()
{
    setStatus(tr("Downloading LuckPerms %1").arg(m_version));
    // next to the installed jar, so it can be renamed into place, and with a name the server doesn't load
    m_job.reset(new NetJob(tr("LuckPerms download"), APPLICATION->network()));
    m_job->addNetAction(Net::Download::makeFile(m_url, m_targetPath + ".download"));
    connect(m_job.get(), &Task::progress, this, [this](qint64 current, qint64 total) { setProgress(current, total); });
    connect(m_job.get(), &Task::succeeded, this, &UpdateTask::downloaded);
    connect(m_job.get(), &Task::failed, this,
            [this](const QString& reason) { emitFailed(tr("Couldn't download LuckPerms %1: %2").arg(m_version, reason)); });
    connect(m_job.get(), &Task::aborted, this, [this] { emitAborted(); });
    m_job->start();
}

void UpdateTask::downloaded()
{
    // the installed version can be put back later
    if (auto* server = m_resourceModel ? dynamic_cast<ServerInstance*>(m_resourceModel->instance()) : nullptr) {
        for (const auto* resource : m_resourceModel->allResources()) {
            if (resource->fileinfo() == QFileInfo(m_installedPath)) {
                if (const auto problem = ContentHistory(server).keep(*resource); !problem.isEmpty()) {
                    qWarning() << "The old version of LuckPerms isn't kept:" << problem;
                }
                break;
            }
        }
    }
    const auto problem = install(m_targetPath + ".download", m_version, m_installedPath, m_targetPath);
    if (!problem.isEmpty()) {
        emitFailed(problem);
        return;
    }
    if (!m_metadataSlug.isEmpty() && m_resourceModel) {
        Metadata::remove(m_resourceModel->indexDir(), m_metadataSlug);
    }
    emitSucceeded();
}

}  // namespace Server::LuckPerms
