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

#include "ServerVersionList.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

#include "Application.h"
#include "Version.h"
#include "meta/VersionList.h"
#include "net/ApiDownload.h"
#include "net/NetJob.h"
#include "server/ServerApis.h"

namespace Server {

bool ServerVersion::isStable() const
{
    return type == "release" || type == "stable";
}

namespace {

// responses downloaded during this session, keyed by URL
QHash<QUrl, QByteArray>& responseCache()
{
    static QHash<QUrl, QByteArray> s_cache;
    return s_cache;
}

class LoadTask : public Task {
    Q_OBJECT
   public:
    LoadTask(QList<QUrl> urls, ServerVersionList::Parser parser, bool forceReload)
        : m_urls(std::move(urls)), m_parser(std::move(parser)), m_forceReload(forceReload)
    {}

    QList<ServerVersion::Ptr> result() const { return m_result; }

   protected:
    void executeTask() override
    {
        setStatus(tr("Loading version list..."));
        auto& cache = responseCache();
        m_job.reset(new NetJob(tr("Server version list"), APPLICATION->network()));
        for (const auto& url : m_urls) {
            if (!m_forceReload && cache.contains(url)) {
                continue;
            }
            auto [request, response] = Net::ApiDownload::makeByteArray(url);
            m_responses.insert(url, response);
            m_job->addNetAction(request);
        }
        if (m_job->size() == 0) {
            finish();
            return;
        }
        connect(m_job.get(), &Task::succeeded, this, [this] {
            for (auto it = m_responses.cbegin(); it != m_responses.cend(); ++it) {
                responseCache().insert(it.key(), *it.value());
            }
            finish();
        });
        connect(m_job.get(), &Task::failed, this, [this](const QString& reason) { emitFailed(reason); });
        connect(m_job.get(), &Task::aborted, this, [this] { emitAborted(); });
        connect(m_job.get(), &Task::progress, this, &Task::setProgress);
        m_job->start();
    }

   private:
    void finish()
    {
        QList<QByteArray> data;
        for (const auto& url : m_urls) {
            data.append(responseCache().value(url));
        }
        auto parsed = m_parser(data);
        if (!parsed) {
            // don't keep responses that can't be parsed (rate limiting pages, outages, ...)
            for (const auto& url : m_urls) {
                responseCache().remove(url);
            }
            emitFailed(parsed.error());
            return;
        }
        m_result = parsed.value();
        emitSucceeded();
    }

    QList<QUrl> m_urls;
    ServerVersionList::Parser m_parser;
    bool m_forceReload;
    NetJob::Ptr m_job;
    QHash<QUrl, QByteArray*> m_responses;
    QList<ServerVersion::Ptr> m_result;
};

Server::Expected<QJsonDocument> parseJson(const QByteArray& data, const QString& what)
{
    QJsonParseError error;
    auto doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError) {
        return Server::unexpected(QObject::tr("Could not parse %1: %2").arg(what, error.errorString()));
    }
    return doc;
}

ServerVersion::Ptr makeVersion(const QString& id, const QString& type)
{
    auto version = std::make_shared<ServerVersion>();
    version->id = id;
    version->type = type;
    return version;
}

QString preReleaseType(const QString& id)
{
    static const QRegularExpression s_preRelease(R"((pre|rc|snapshot|beta|alpha|\bw\d|[0-9]w[0-9]))", QRegularExpression::CaseInsensitiveOption);
    return s_preRelease.match(id).hasMatch() ? "snapshot" : "release";
}

void markFirstStableRecommended(QList<ServerVersion::Ptr>& list)
{
    for (auto& version : list) {
        if (version->isStable()) {
            version->recommended = true;
            return;
        }
    }
    if (!list.isEmpty()) {
        list.first()->recommended = true;
    }
}

// --- Mojang ---------------------------------------------------------------------------------------------------------

Server::Expected<QList<ServerVersion::Ptr>> parseMojangManifest(const QList<QByteArray>& data)
{
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), "Mojang version manifest"));
    auto root = doc.object();
    auto latestRelease = root["latest"].toObject()["release"].toString();
    QList<ServerVersion::Ptr> list;
    for (const auto& value : root["versions"].toArray()) {
        auto obj = value.toObject();
        auto version = makeVersion(obj["id"].toString(), obj["type"].toString());
        version->time = QDateTime::fromString(obj["releaseTime"].toString(), Qt::ISODate);
        version->sha1 = obj["sha1"].toString();
        version->recommended = version->id == latestRelease;
        list.append(version);
    }
    return list;
}

// --- Fabric / Quilt ---------------------------------------------------------------------------------------------------

Server::Expected<QList<ServerVersion::Ptr>> parseStableList(const QList<QByteArray>& data, const QString& what, bool gameVersions)
{
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), what));
    QList<ServerVersion::Ptr> list;
    for (const auto& value : doc.array()) {
        auto obj = value.toObject();
        auto id = obj["version"].toString();
        bool stable = obj.contains("stable") ? obj["stable"].toBool() : preReleaseType(id) == "release";
        auto type = gameVersions ? (stable ? "release" : "snapshot") : (stable ? "stable" : "beta");
        list.append(makeVersion(id, type));
    }
    markFirstStableRecommended(list);
    return list;
}

// --- Forge ------------------------------------------------------------------------------------------------------------

Server::Expected<QList<ServerVersion::Ptr>> parseForgeGameVersions(const QList<QByteArray>& data)
{
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), "Forge version list"));
    QList<ServerVersion::Ptr> list;
    const Version oldest("1.5.2");  // first Forge release with a server installer
    for (const auto& mcVersion : doc.object().keys()) {
        if (Version(mcVersion) < oldest) {
            continue;
        }
        list.append(makeVersion(mcVersion, preReleaseType(mcVersion)));
    }
    Versions::sortNewestFirst(list);
    markFirstStableRecommended(list);
    return list;
}

Server::Expected<QList<ServerVersion::Ptr>> parseForgeBuilds(const QList<QByteArray>& data, const QString& mcVersion)
{
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), "Forge version list"));
    QJsonObject promos;
    if (auto promoDoc = parseJson(data.value(1), "Forge promotions")) {
        promos = promoDoc->object()["promos"].toObject();
    }
    auto recommended = promos[mcVersion + "-recommended"].toString();
    auto latest = promos[mcVersion + "-latest"].toString();

    QList<ServerVersion::Ptr> list;
    for (const auto& value : doc.object()[mcVersion].toArray()) {
        auto full = value.toString();
        auto display = full;
        if (display.startsWith(mcVersion + "-")) {
            display = display.mid(mcVersion.size() + 1);
        }
        if (display.endsWith("-" + mcVersion)) {
            display.chop(mcVersion.size() + 1);
        }
        auto version = makeVersion(full, "stable");
        version->displayName = display;
        version->recommended = !recommended.isEmpty() && display == recommended;
        version->latest = !latest.isEmpty() && display == latest;
        list.prepend(version);
    }
    if (recommended.isEmpty() && !list.isEmpty()) {
        list.first()->recommended = true;
    }
    return list;
}

// --- NeoForge ---------------------------------------------------------------------------------------------------------

struct NeoForgeEntry {
    QString id;       //!< value stored in the instance (artifact version)
    QString display;  //!< shown to the user
    QString mc;       //!< target Minecraft version
    bool beta;
};

QList<NeoForgeEntry> parseNeoForgeEntries(const QList<QByteArray>& data)
{
    QList<NeoForgeEntry> entries;
    if (auto doc = parseJson(data.value(0), "NeoForge version list")) {
        for (const auto& value : doc->object()["versions"].toArray()) {
            auto id = value.toString();
            if (id.contains("+snapshot") || id.contains("alpha")) {
                continue;  // builds for Minecraft snapshots
            }
            auto mc = Versions::neoForgeMinecraftVersion(id);
            if (mc.isEmpty()) {
                continue;
            }
            entries.append({ id, id, mc, id.contains("beta") });
        }
    }
    // the 1.20.1 releases were published under the old "forge" artifact id
    if (auto doc = parseJson(data.value(1), "NeoForge 1.20.1 version list")) {
        for (const auto& value : doc->object()["versions"].toArray()) {
            auto id = value.toString();
            if (!id.startsWith("1.20.1-")) {
                continue;
            }
            entries.append({ id, id.mid(7), "1.20.1", false });
        }
    }
    return entries;
}

Server::Expected<QList<ServerVersion::Ptr>> parseNeoForgeGameVersions(const QList<QByteArray>& data)
{
    auto entries = parseNeoForgeEntries(data);
    if (entries.isEmpty()) {
        return Server::unexpected(QObject::tr("The NeoForge version list is empty."));
    }
    QSet<QString> seen;
    QList<ServerVersion::Ptr> list;
    for (const auto& entry : entries) {
        if (!seen.contains(entry.mc)) {
            seen.insert(entry.mc);
            list.append(makeVersion(entry.mc, "release"));
        }
    }
    Versions::sortNewestFirst(list);
    markFirstStableRecommended(list);
    return list;
}

Server::Expected<QList<ServerVersion::Ptr>> parseNeoForgeBuilds(const QList<QByteArray>& data, const QString& mcVersion)
{
    QList<ServerVersion::Ptr> list;
    for (const auto& entry : parseNeoForgeEntries(data)) {
        if (entry.mc != mcVersion) {
            continue;
        }
        auto version = makeVersion(entry.id, entry.beta ? "beta" : "stable");
        version->displayName = entry.display;
        list.append(version);
    }
    Versions::sortNewestFirst(list);
    markFirstStableRecommended(list);
    return list;
}

// --- PaperMC (Paper, Folia, Velocity) ---------------------------------------------------------------------------------

Server::Expected<QList<ServerVersion::Ptr>> parseFillVersions(const QList<QByteArray>& data)
{
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), "PaperMC project"));
    QList<ServerVersion::Ptr> list;
    auto groups = doc.object()["versions"].toObject();
    for (const auto& group : groups) {
        for (const auto& value : group.toArray()) {
            auto id = value.toString();
            list.append(makeVersion(id, preReleaseType(id)));
        }
    }
    Versions::sortNewestFirst(list);
    markFirstStableRecommended(list);
    return list;
}

Server::Expected<QList<ServerVersion::Ptr>> parseFillBuilds(const QList<QByteArray>& data)
{
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), "PaperMC builds"));
    int javaMajor = 0;
    if (auto versionDoc = parseJson(data.value(1), "PaperMC version")) {
        javaMajor = versionDoc->object()["version"].toObject()["java"].toObject()["version"].toObject()["minimum"].toInt();
    }
    QList<ServerVersion::Ptr> list;
    for (const auto& value : doc.array()) {
        auto obj = value.toObject();
        auto channel = obj["channel"].toString().toLower();
        auto version = makeVersion(QString::number(obj["id"].toInt()), channel == "recommended" ? "stable" : channel);
        version->time = QDateTime::fromString(obj["time"].toString(), Qt::ISODate);
        auto download = obj["downloads"].toObject()["server:default"].toObject();
        version->url = QUrl(download["url"].toString());
        version->sha256 = download["checksums"].toObject()["sha256"].toString();
        version->javaMajor = javaMajor;
        list.append(version);
    }
    // the API returns the newest build first
    std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a->id.toInt() > b->id.toInt(); });
    markFirstStableRecommended(list);
    return list;
}

// --- Purpur -----------------------------------------------------------------------------------------------------------

Server::Expected<QList<ServerVersion::Ptr>> parsePurpurVersions(const QList<QByteArray>& data)
{
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), "Purpur version list"));
    QList<ServerVersion::Ptr> list;
    for (const auto& value : doc.object()["versions"].toArray()) {
        list.append(makeVersion(value.toString(), preReleaseType(value.toString())));
    }
    Versions::sortNewestFirst(list);
    markFirstStableRecommended(list);
    return list;
}

Server::Expected<QList<ServerVersion::Ptr>> parsePurpurBuilds(const QList<QByteArray>& data, const QString& mcVersion)
{
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), "Purpur builds"));
    auto builds = doc.object()["builds"].toObject();
    auto latest = builds["latest"].toString();
    QList<ServerVersion::Ptr> list;
    for (const auto& value : builds["all"].toArray()) {
        auto version = makeVersion(value.toString(), "stable");
        version->url = QUrl(Apis::purpurDownloadUrl(mcVersion, version->id));
        version->latest = version->id == latest;
        version->recommended = version->latest;
        list.prepend(version);
    }
    return list;
}

// --- Spigot / CraftBukkit (BuildTools) --------------------------------------------------------------------------------

Server::Expected<QList<ServerVersion::Ptr>> parseSpigotVersions(const QList<QByteArray>& data)
{
    static const QRegularExpression s_entry(R"(href="(\d+(?:\.\d+)+(?:-(?:pre|rc)\d+)?)\.json")");
    QList<ServerVersion::Ptr> list;
    QSet<QString> seen;
    auto it = s_entry.globalMatch(QString::fromUtf8(data.value(0)));
    while (it.hasNext()) {
        auto id = it.next().captured(1);
        if (seen.contains(id)) {
            continue;
        }
        seen.insert(id);
        list.append(makeVersion(id, preReleaseType(id)));
    }
    if (list.isEmpty()) {
        return Server::unexpected(QObject::tr("Could not read the list of versions supported by BuildTools."));
    }
    Versions::sortNewestFirst(list);
    markFirstStableRecommended(list);
    return list;
}

// --- Bedrock ----------------------------------------------------------------------------------------------------------

Server::Expected<QList<ServerVersion::Ptr>> parseBedrockVersions(const QList<QByteArray>& data)
{
#if defined(Q_OS_WIN)
    const QString release = "serverBedrockWindows";
    const QString preview = "serverBedrockPreviewWindows";
#elif defined(Q_OS_LINUX)
    const QString release = "serverBedrockLinux";
    const QString preview = "serverBedrockPreviewLinux";
#else
    Q_UNUSED(data)
    return Server::unexpected(QObject::tr("The Bedrock Dedicated Server is only available for Windows and Linux."));
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    SERVER_TRY_INTO(auto doc, parseJson(data.value(0), "Bedrock download links"));
    static const QRegularExpression s_version(R"(bedrock-server-([\d.]+)\.zip)");
    QList<ServerVersion::Ptr> list;
    for (const auto& value : doc.object()["result"].toObject()["links"].toArray()) {
        auto obj = value.toObject();
        auto kind = obj["downloadType"].toString();
        if (kind != release && kind != preview) {
            continue;
        }
        auto url = obj["downloadUrl"].toString();
        auto match = s_version.match(url);
        if (!match.hasMatch()) {
            continue;
        }
        auto version = makeVersion(match.captured(1), kind == release ? "release" : "preview");
        version->url = QUrl(url);
        version->recommended = kind == release;
        list.append(version);
    }
    if (list.isEmpty()) {
        return Server::unexpected(QObject::tr("No Bedrock server downloads were found for this platform."));
    }
    return list;
#endif
}

using ListCache = QHash<QString, std::weak_ptr<ServerVersionList>>;
ListCache& listCache()
{
    static ListCache s_cache;
    return s_cache;
}

std::shared_ptr<ServerVersionList> cached(const QString& key,
                                           const QString& name,
                                           QList<QUrl> urls,
                                           ServerVersionList::Parser parser)
{
    auto& cache = listCache();
    if (auto existing = cache.value(key).lock()) {
        return existing;
    }
    auto list = std::make_shared<ServerVersionList>(name, std::move(urls), std::move(parser));
    cache.insert(key, list);
    return list;
}

}  // namespace

// --- ServerVersionList --------------------------------------------------------------------------------------------------

ServerVersionList::ServerVersionList(QString name, QList<QUrl> urls, Parser parser, QObject* parent)
    : BaseVersionList(parent), m_name(std::move(name)), m_urls(std::move(urls)), m_parser(std::move(parser))
{}

Task::Ptr ServerVersionList::getLoadTask(bool forceReload)
{
    if (m_loadTask && m_loadTask->isRunning()) {
        return m_loadTask;
    }
    auto task = makeShared<LoadTask>(m_urls, m_parser, forceReload);
    auto* raw = task.get();
    connect(raw, &Task::succeeded, this, [this, raw] { setVersions(raw->result()); });
    m_loadTask = task;
    return m_loadTask;
}

const BaseVersion::Ptr ServerVersionList::at(int i) const
{
    return m_versions.value(i);
}

int ServerVersionList::count() const
{
    return m_versions.count();
}

QVariant ServerVersionList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_versions.count()) {
        return {};
    }
    const auto& version = m_versions.at(index.row());
    switch (role) {
        case RecommendedRole:
            return version->recommended;
        case LatestRole:
            return version->latest;
        case SortRole:
            return index.row();
        case Meta::VersionList::TimeRole:
            return version->time;
        default:
            return BaseVersionList::data(index, role);
    }
}

BaseVersionList::RoleList ServerVersionList::providesRoles() const
{
    RoleList roles{ VersionPointerRole, VersionRole, VersionIdRole, TypeRole, RecommendedRole, LatestRole };
    bool hasTime = std::any_of(m_versions.begin(), m_versions.end(), [](const auto& v) { return v->time.isValid(); });
    if (hasTime) {
        roles.append(Meta::VersionList::TimeRole);
    }
    return roles;
}

BaseVersion::Ptr ServerVersionList::getRecommended() const
{
    for (const auto& version : m_versions) {
        if (version->recommended) {
            return version;
        }
    }
    return m_versions.value(0);
}

ServerVersion::Ptr ServerVersionList::find(const QString& id) const
{
    for (const auto& version : m_versions) {
        if (version->id == id) {
            return version;
        }
    }
    return nullptr;
}

void ServerVersionList::updateListData(QList<BaseVersion::Ptr> versions)
{
    QList<ServerVersion::Ptr> converted;
    for (const auto& version : versions) {
        if (auto server = std::dynamic_pointer_cast<ServerVersion>(version)) {
            converted.append(server);
        }
    }
    setVersions(converted);
}

void ServerVersionList::setVersions(QList<ServerVersion::Ptr> versions)
{
    beginResetModel();
    m_versions = std::move(versions);
    m_loaded = true;
    endResetModel();
}

// --- Factories --------------------------------------------------------------------------------------------------------

namespace Versions {

void sortNewestFirst(QList<ServerVersion::Ptr>& list)
{
    std::stable_sort(list.begin(), list.end(), [](const ServerVersion::Ptr& a, const ServerVersion::Ptr& b) {
        return Version(a->id) > Version(b->id);
    });
}

QString neoForgeMinecraftVersion(const QString& neoForgeVersion)
{
    auto base = neoForgeVersion.section('-', 0, 0).section('+', 0, 0);
    auto parts = base.split('.');
    if (parts.size() < 3) {
        return {};
    }
    bool ok = false;
    int major = parts[0].toInt(&ok);
    if (!ok || major <= 0) {
        return {};
    }
    int minor = parts[1].toInt();
    if (major >= 25) {
        // year based Minecraft versions: 26.1.0.x -> 26.1, 26.1.2.x -> 26.1.2
        if (parts.size() < 4) {
            return {};
        }
        int patch = parts[2].toInt();
        return patch == 0 ? QString("%1.%2").arg(major).arg(minor) : QString("%1.%2.%3").arg(major).arg(minor).arg(patch);
    }
    // 20.4.x -> 1.20.4, 21.0.x -> 1.21
    return minor == 0 ? QString("1.%1").arg(major) : QString("1.%1.%2").arg(major).arg(minor);
}

std::shared_ptr<ServerVersionList> primary(Type type)
{
    switch (type) {
        case Type::Vanilla:
            return cached("vanilla", QObject::tr("Minecraft"), { QUrl(Apis::mojangManifestUrl()) }, parseMojangManifest);
        case Type::Fabric:
            return cached("fabric-game", QObject::tr("Minecraft"), { QUrl(Apis::fabricMetaUrl() + "/versions/game") },
                          [](const QList<QByteArray>& data) { return parseStableList(data, "Fabric game versions", true); });
        case Type::Quilt:
            return cached("quilt-game", QObject::tr("Minecraft"), { QUrl(Apis::quiltMetaUrl() + "/versions/game") },
                          [](const QList<QByteArray>& data) { return parseStableList(data, "Quilt game versions", true); });
        case Type::Forge:
            return cached("forge-game", QObject::tr("Minecraft"), { QUrl(Apis::forgeMetadataUrl()) }, parseForgeGameVersions);
        case Type::NeoForge:
            return cached("neoforge-game", QObject::tr("Minecraft"),
                          { QUrl(Apis::neoForgeVersionsUrl()), QUrl(Apis::neoForgeLegacyVersionsUrl()) }, parseNeoForgeGameVersions);
        case Type::Paper:
        case Type::Folia:
        case Type::Velocity: {
            auto project = Apis::fillProject(type);
            return cached(project + "-versions", info(type).name, { QUrl(Apis::fillUrl() + "/projects/" + project) }, parseFillVersions);
        }
        case Type::Purpur:
            return cached("purpur-versions", QObject::tr("Minecraft"), { QUrl(Apis::purpurUrl()) }, parsePurpurVersions);
        case Type::Spigot:
        case Type::Bukkit:
            return cached("buildtools-versions", QObject::tr("Minecraft"), { QUrl(Apis::spigotVersionsUrl()) }, parseSpigotVersions);
        case Type::Bedrock:
            return cached("bedrock-versions", QObject::tr("Bedrock"), { QUrl(Apis::bedrockLinksUrl()) }, parseBedrockVersions);
        case Type::Custom:
            break;
    }
    return nullptr;
}

std::shared_ptr<ServerVersionList> builds(Type type, const QString& primaryVersion)
{
    switch (type) {
        case Type::Fabric:
            return cached("fabric-loader", QObject::tr("Fabric Loader"), { QUrl(Apis::fabricMetaUrl() + "/versions/loader") },
                          [](const QList<QByteArray>& data) { return parseStableList(data, "Fabric loader versions", false); });
        case Type::Quilt:
            return cached("quilt-loader", QObject::tr("Quilt Loader"), { QUrl(Apis::quiltMetaUrl() + "/versions/loader") },
                          [](const QList<QByteArray>& data) { return parseStableList(data, "Quilt loader versions", false); });
        case Type::Forge:
            return cached("forge-builds-" + primaryVersion, QObject::tr("Forge"),
                          { QUrl(Apis::forgeMetadataUrl()), QUrl(Apis::forgePromotionsUrl()) },
                          [primaryVersion](const QList<QByteArray>& data) { return parseForgeBuilds(data, primaryVersion); });
        case Type::NeoForge:
            return cached("neoforge-builds-" + primaryVersion, QObject::tr("NeoForge"),
                          { QUrl(Apis::neoForgeVersionsUrl()), QUrl(Apis::neoForgeLegacyVersionsUrl()) },
                          [primaryVersion](const QList<QByteArray>& data) { return parseNeoForgeBuilds(data, primaryVersion); });
        case Type::Paper:
        case Type::Folia:
        case Type::Velocity: {
            auto project = Apis::fillProject(type);
            auto base = Apis::fillUrl() + "/projects/" + project + "/versions/" + primaryVersion;
            return cached(project + "-builds-" + primaryVersion, info(type).name, { QUrl(base + "/builds"), QUrl(base) }, parseFillBuilds);
        }
        case Type::Purpur:
            return cached("purpur-builds-" + primaryVersion, QObject::tr("Purpur"), { QUrl(Apis::purpurUrl() + "/" + primaryVersion) },
                          [primaryVersion](const QList<QByteArray>& data) { return parsePurpurBuilds(data, primaryVersion); });
        default:
            break;
    }
    return nullptr;
}

}  // namespace Versions

}  // namespace Server

#include "ServerVersionList.moc"
