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

#include "HangarAPI.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QUrlQuery>

#include "Application.h"
#include "Json.h"
#include "net/ApiDownload.h"

namespace {

ModPlatform::IndexedVersionType versionType(const QJsonObject& channel)
{
    // authors name their channels as they like, "Release" and "Snapshot" are the usual ones
    const auto name = channel["name"].toString().toLower();
    if (name.contains("alpha") || name.contains("snapshot") || name.contains("dev") || name.contains("nightly")) {
        return ModPlatform::IndexedVersionType::Alpha;
    }
    if (name.contains("beta") || name.contains("pre") || name.contains("rc")) {
        return ModPlatform::IndexedVersionType::Beta;
    }
    for (const auto& flag : channel["flags"].toArray()) {
        if (flag.toString() == "UNSTABLE") {
            return ModPlatform::IndexedVersionType::Beta;
        }
    }
    return ModPlatform::IndexedVersionType::Release;
}

QString idOf(const QJsonValue& id)
{
    return id.isDouble() ? QString::number(id.toInteger()) : id.toString();
}

}  // namespace

bool HangarAPI::validateModLoaders(ModPlatform::ModLoaderTypes loaders)
{
    // plugins on Hangar are made for Paper, so Spigot and CraftBukkit can't run many of them
    return (loaders & (ModPlatform::Paper | ModPlatform::Purpur | ModPlatform::Folia | ModPlatform::Velocity)) != 0U;
}

QString HangarAPI::platform() const
{
    return (m_loaders & ModPlatform::Velocity) != 0U ? QStringLiteral("VELOCITY") : QStringLiteral("PAPER");
}

QUrl HangarAPI::versionsUrl(const QString& projectId, const QString& minecraftVersion) const
{
    QUrl url(QString("%1/projects/%2/versions").arg(baseUrl, QString::fromLatin1(QUrl::toPercentEncoding(projectId))));
    QUrlQuery query{ { "limit", "25" }, { "offset", "0" }, { "platform", platform() } };
    if (!minecraftVersion.isEmpty()) {
        query.addQueryItem("platformVersion", minecraftVersion);
    }
    url.setQuery(query);
    return url;
}

QUrl HangarAPI::allVersionsUrl(const QString& projectId)
{
    return QUrl(QString("%1/projects/%2/versions?limit=25&offset=0").arg(baseUrl, QString::fromLatin1(QUrl::toPercentEncoding(projectId))));
}

std::optional<ModPlatform::IndexedVersion> HangarAPI::findFile(const QJsonDocument& versions, const QString& sha256)
{
    for (const auto loader : { ModPlatform::Paper, ModPlatform::Velocity }) {
        const HangarAPI api(loader);
        for (const auto& value : versions.object()["result"].toArray()) {
            auto object = value.toObject();
            try {
                auto version = api.loadIndexedPackVersion(object);
                if (!version.hash.isEmpty() && version.hash.compare(sha256, Qt::CaseInsensitive) == 0) {
                    return version;
                }
            } catch (const Json::JsonException& e) {
                qDebug() << "Unexpected version from Hangar:" << e.cause();
            }
        }
    }
    return std::nullopt;
}

QUrl HangarAPI::hashUrl(const QString& sha256)
{
    return QUrl(QString("%1/versions/hash/%2").arg(baseUrl, sha256));
}

auto HangarAPI::getSortingMethods() const -> QList<SortingMethod>
{
    // https://hangar.papermc.io/api-docs
    return { { 1, "-downloads", QObject::tr("Sort by Downloads") },
             { 2, "-recent_downloads", QObject::tr("Sort by Recent Downloads") },
             { 3, "-stars", QObject::tr("Sort by Stars") },
             { 4, "-updated", QObject::tr("Sort by Last Updated") },
             { 5, "-newest", QObject::tr("Sort by Newest") } };
}

auto HangarAPI::getSearchURL(const SearchArgs& args) const -> std::optional<QString>
{
    QUrlQuery query{ { "limit", "25" }, { "offset", QString::number(args.offset) }, { "platform", platform() } };
    if (args.search && !args.search->isEmpty()) {
        // QUrlQuery leaves plus signs as they are, which are spaces for the server
        query.addQueryItem("query", QString::fromLatin1(QUrl::toPercentEncoding(*args.search)));
    }
    if (args.versions && (m_loaders & ModPlatform::Velocity) == 0U) {
        for (const auto& version : *args.versions) {
            query.addQueryItem("version", version.toString());
        }
    }
    const auto loaders = args.loaders.value_or(m_loaders);
    if ((loaders & ModPlatform::Folia) != 0U && (loaders & (ModPlatform::Paper | ModPlatform::Purpur)) == 0U) {
        // only these run on the many threads of Folia
        query.addQueryItem("tag", "SUPPORTS_FOLIA");
    }
    query.addQueryItem("sort", args.sorting ? args.sorting->name : QStringLiteral("-downloads"));
    QUrl url(QString("%1/projects").arg(baseUrl));
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

auto HangarAPI::getInfoURL(const QString& id) const -> std::optional<QString>
{
    return QString("%1/projects/%2").arg(baseUrl, QString::fromLatin1(QUrl::toPercentEncoding(id)));
}

auto HangarAPI::getVersionsURL(const VersionSearchArgs& args) const -> std::optional<QString>
{
    QString version;
    if (args.mcVersions && args.mcVersions->size() == 1 && (m_loaders & ModPlatform::Velocity) == 0U) {
        version = args.mcVersions->front().toString();
    }
    return versionsUrl(args.pack->addonId.toString(), version).toString(QUrl::FullyEncoded);
}

auto HangarAPI::getDependencyURL(const DependencySearchArgs& args) const -> std::optional<QString>
{
    const auto version = (m_loaders & ModPlatform::Velocity) == 0U ? args.mcVersion.toString() : QString();
    return versionsUrl(args.dependency.addonId.toString(), version).toString(QUrl::FullyEncoded);
}

void HangarAPI::loadIndexedPack(ModPlatform::IndexedPack& pack, QJsonObject& obj) const
{
    pack.addonId = idOf(Json::requireIsType<QJsonValue>(obj, "id"));
    pack.provider = ModPlatform::ResourceProvider::HANGAR;
    pack.name = Json::requireString(obj, "name");
    const auto names = Json::requireObject(obj, "namespace");
    const auto owner = names["owner"].toString();
    pack.slug = Json::requireString(names, "slug");
    pack.websiteUrl = QString("https://hangar.papermc.io/%1/%2").arg(owner, pack.slug);
    pack.description = obj["description"].toString();
    pack.logoUrl = obj["avatarUrl"].toString();
    pack.logoName = QString("hangar_%1.%2").arg(pack.slug, QFileInfo(QUrl(pack.logoUrl).fileName()).suffix());
    pack.authors = { { owner, "https://hangar.papermc.io/" + owner } };
    pack.side = ModPlatform::Side::ServerSide;
    loadExtraPackInfo(pack, obj);
}

void HangarAPI::loadExtraPackInfo(ModPlatform::IndexedPack& pack, QJsonObject& obj) const
{
    const auto settings = obj["settings"].toObject();
    for (const auto& group : settings["links"].toArray()) {
        for (const auto& value : group.toObject()["links"].toArray()) {
            const auto link = value.toObject();
            const auto name = link["name"].toString().toLower();
            const auto url = link["url"].toString();
            if (name.contains("issue")) {
                pack.extraData.issuesUrl = url;
            } else if (name.contains("source") || name.contains("github")) {
                pack.extraData.sourceUrl = url;
            } else if (name.contains("wiki") || name.contains("doc")) {
                pack.extraData.wikiUrl = url;
            } else if (url.contains("discord")) {
                pack.extraData.discordUrl = url;
            }
        }
    }
    // only search results come with the page of the project
    if (const auto body = obj["mainPageContent"].toString(); !body.isEmpty()) {
        pack.extraData.body = body;
    }
    pack.extraDataLoaded = true;
}

ModPlatform::IndexedVersion HangarAPI::loadIndexedPackVersion(QJsonObject& obj, ModPlatform::ResourceType) const
{
    ModPlatform::IndexedVersion version;
    const auto wanted = platform();
    const auto download = obj["downloads"].toObject()[wanted].toObject();
    const auto file = download["fileInfo"].toObject();

    version.addonId = idOf(obj["projectId"]);
    version.version = Json::requireString(obj, "name");
    version.version_number = version.version;
    version.version_type = versionType(obj["channel"].toObject());
    version.date = obj["createdAt"].toString();
    version.changelog = obj["description"].toString();
    version.side = ModPlatform::Side::ServerSide;
    version.fileName = QFileInfo(file["name"].toString()).fileName();
    version.hash_type = "sha256";
    version.hash = file["sha256Hash"].toString().toLower();
    // Versions with only an external link have no file that can be downloaded from here. Without an ID, everything skips them.
    if (!version.fileName.isEmpty() && !download["downloadUrl"].toString().isEmpty()) {
        version.downloadUrl = download["downloadUrl"].toString();
        version.fileId = idOf(Json::requireIsType<QJsonValue>(obj, "id"));
    }
    if (wanted == "VELOCITY") {
        version.loaders = ModPlatform::Velocity;
    } else {
        // Purpur and Folia run plugins of Paper. Whether Folia can really run it is a tag of the project.
        version.loaders = ModPlatform::Paper | ModPlatform::Purpur | ModPlatform::Folia;
    }
    for (const auto& minecraft : obj["platformDependencies"].toObject()[wanted].toArray()) {
        version.mcVersion.append(minecraft.toString());
    }
    for (const auto& value : obj["pluginDependencies"].toObject()[wanted].toArray()) {
        const auto plugin = value.toObject();
        // others are only linked, so they can't be downloaded
        if (const auto id = idOf(plugin["projectId"]); !id.isEmpty()) {
            version.dependencies.append({ .addonId = id,
                                          .type = plugin["required"].toBool() ? ModPlatform::DependencyType::REQUIRED
                                                                              : ModPlatform::DependencyType::OPTIONAL,
                                          .version = {} });
        }
    }
    return version;
}

QString HangarAPI::externalUrl(const QJsonObject& version) const
{
    return version["downloads"].toObject()[platform()].toObject()["externalUrl"].toString();
}

QJsonArray HangarAPI::documentToArray(QJsonDocument& doc) const
{
    return doc.object()["result"].toArray();
}

// --- many requests --------------------------------------------------------------------------------------------------------

void HangarRequests::executeTask()
{
    m_pause.setSingleShot(true);
    connect(&m_pause, &QTimer::timeout, this, &HangarRequests::next);
    setStatus(tr("Asking Hangar..."));
    next();
}

bool HangarRequests::abort()
{
    m_aborted = true;
    m_pause.stop();
    if (m_job && m_job->isRunning()) {
        m_job->abort();
    }
    emitAborted();
    return true;
}

void HangarRequests::next()
{
    if (m_aborted) {
        return;
    }
    constexpr int maxNetworkErrors = 3;
    if (m_index >= m_requests.size() || m_networkErrors >= maxNetworkErrors) {
        m_unreachable = m_networkErrors >= maxNetworkErrors;
        emitSucceeded();
        return;
    }
    setProgress(m_index, m_requests.size());
    auto [action, response] = Net::ApiDownload::makeByteArray(m_requests[m_index].url);
    m_job.reset(new NetJob("Hangar", APPLICATION->network()));
    m_job->setAskRetry(false);
    m_job->addNetAction(action);
    connect(m_job.get(), &Task::finished, this, [this, action = action, response = response] {
        if (m_aborted) {
            return;
        }
        auto& request = m_requests[m_index];
        const int status = action->replyStatusCode();
        constexpr int maxAttempts = 3;
        constexpr int tooManyRequests = 429;
        if (status == tooManyRequests && ++request.attempts < maxAttempts) {
            m_pause.start(6000);
            return;
        }
        if (m_job->wasSuccessful()) {
            m_networkErrors = 0;
            emit answered(request.key, QJsonDocument::fromJson(*response));
        } else {
            m_networkErrors = status > 0 ? 0 : m_networkErrors + 1;
            emit answered(request.key, {});
        }
        m_index++;
        m_pause.start(260);
    });
    m_job->start();
}
