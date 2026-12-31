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

#include "ContentHistory.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>

#include "FileSystem.h"
#include "minecraft/mod/MetadataHandler.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ResourceFolderModel.h"
#include "modplatform/helpers/HashUtils.h"
#include "server/ServerInstance.h"

namespace Server {

namespace {

constexpr auto infoFile = "version.json";
constexpr auto disabledSuffix = ".disabled";

struct Text {
    Q_DECLARE_TR_FUNCTIONS(ContentHistory)
};

QString plainName(QString fileName)
{
    if (fileName.endsWith(disabledSuffix)) {
        fileName.chop(static_cast<int>(qstrlen(disabledSuffix)));
    }
    return fileName;
}

bool sameContent(const QString& a, const QString& b)
{
    return QFileInfo(a).size() == QFileInfo(b).size() &&
           Hashing::hash(a, Hashing::Algorithm::Sha1) == Hashing::hash(b, Hashing::Algorithm::Sha1);
}

}  // namespace

ContentHistory::ContentHistory(const ServerInstance* instance) : m_folder(FS::PathCombine(instance->instanceRoot(), "plugin-history")) {}

QString ContentHistory::keyOf(const Resource& resource)
{
    QString key;
    if (const auto* mod = dynamic_cast<const Mod*>(&resource)) {
        key = mod->mod_id();
    }
    if (key.isEmpty() && resource.metadata()) {
        key = resource.metadata()->slug;
    }
    if (key.isEmpty()) {
        key = resource.name();
    }
    key = FS::RemoveInvalidFilenameChars(key.trimmed().toLower());
    // never the folder above
    while (key.startsWith('.')) {
        key.remove(0, 1);
    }
    return key;
}

QString ContentHistory::keep(const Resource& resource)
{
    const auto key = keyOf(resource);
    const auto file = resource.fileinfo();
    if (key.isEmpty() || !file.isFile()) {
        return Text::tr("There is no file to keep.");
    }
    for (const auto& version : all(key)) {
        if (sameContent(version.jar, file.absoluteFilePath())) {
            return {};  // an update that failed before, or a version that was put back
        }
    }

    const auto now = QDateTime::currentDateTimeUtc();
    auto folder = FS::PathCombine(m_folder, key, now.toString("yyyyMMdd-HHmmss-zzz"));
    const auto fileName = plainName(file.fileName());
    if (!QDir().mkpath(folder) || !QFile::copy(file.absoluteFilePath(), FS::PathCombine(folder, fileName))) {
        QDir(folder).removeRecursively();
        return Text::tr("Couldn't keep a copy of %1 in %2.").arg(fileName, folder);
    }
    const auto* mod = dynamic_cast<const Mod*>(&resource);
    auto version = mod ? mod->version() : QString();
    if (version.isEmpty() && resource.metadata()) {
        version = resource.metadata()->version_number;
    }
    const QJsonObject info{ { "name", resource.name() },
                            { "version", version },
                            { "file", fileName },
                            { "replaced", now.toString(Qt::ISODateWithMs) } };
    QFile json(FS::PathCombine(folder, infoFile));
    if (!json.open(QFile::WriteOnly) || json.write(QJsonDocument(info).toJson()) < 0) {
        QDir(folder).removeRecursively();
        return Text::tr("Couldn't keep a copy of %1 in %2.").arg(fileName, folder);
    }
    json.close();
    if (resource.metadata()) {
        auto metadata = *resource.metadata();
        metadata.filename = fileName;
        Metadata::update(QDir(folder), metadata);
    }
    prune(key);
    return {};
}

QList<ContentHistory::Version> ContentHistory::all(const QString& key) const
{
    QList<Version> versions;
    if (key.isEmpty()) {
        return versions;
    }
    const QDir folder(FS::PathCombine(m_folder, key));
    for (const auto& entry : folder.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed)) {
        QFile json(FS::PathCombine(entry.absoluteFilePath(), infoFile));
        if (!json.open(QFile::ReadOnly)) {
            continue;
        }
        const auto info = QJsonDocument::fromJson(json.readAll()).object();
        Version version;
        version.key = key;
        version.id = entry.fileName();
        version.name = info["name"].toString();
        version.version = info["version"].toString();
        version.fileName = QFileInfo(info["file"].toString()).fileName();
        version.replaced = QDateTime::fromString(info["replaced"].toString(), Qt::ISODateWithMs);
        version.jar = FS::PathCombine(entry.absoluteFilePath(), version.fileName);
        const QFileInfo jar(version.jar);
        if (version.fileName.isEmpty() || !jar.isFile()) {
            continue;
        }
        version.size = jar.size();
        versions.append(version);
    }
    return versions;
}

QList<ContentHistory::Version> ContentHistory::versions(const Resource& resource) const
{
    auto versions = all(keyOf(resource));
    const auto installed = resource.fileinfo().absoluteFilePath();
    versions.removeIf([&installed](const Version& version) { return sameContent(version.jar, installed); });
    return versions;
}

void ContentHistory::prune(const QString& key)
{
    const auto versions = all(key);
    for (qsizetype i = maxVersions; i < versions.size(); i++) {
        QDir(FS::PathCombine(m_folder, key, versions[i].id)).removeRecursively();
    }
}

QString ContentHistory::restore(const Version& version, const Resource& installed, ResourceFolderModel* model)
{
    const auto current = installed.fileinfo();
    const auto folder = current.dir();
    auto targetName = version.fileName;
    if (!installed.enabled()) {
        targetName += disabledSuffix;
    }
    const auto target = folder.absoluteFilePath(targetName);
    if (QFileInfo(target) != current && QFileInfo::exists(target)) {
        return Text::tr("%1 is already in the folder.").arg(targetName);
    }

    // The copy comes first: keeping the installed version may delete the oldest one, and nothing is lost when the disk is full.
    // The server doesn't load files with this name.
    const auto copy = target + ".restoring";
    QFile::remove(copy);
    if (!QFile::copy(version.jar, copy)) {
        return Text::tr("Couldn't copy %1 to %2.").arg(version.fileName, folder.absolutePath());
    }
    const QDir versionFolder(QFileInfo(version.jar).absolutePath());
    std::optional<Metadata::ModStruct> metadata;
    for (const auto& index : versionFolder.entryList({ "*.pw.toml" }, QDir::Files)) {
        auto found = Metadata::get(versionFolder, index);
        if (found.isValid()) {
            metadata = found;
            break;
        }
    }

    if (const auto problem = keep(installed); !problem.isEmpty()) {
        QFile::remove(copy);
        return problem;
    }
    // a running server has its jars open, which keeps Windows from removing them
    if (!QFile::remove(current.absoluteFilePath())) {
        QFile::remove(copy);
        return Text::tr("%1 is in use. Stop the server and try again.").arg(current.fileName());
    }
    if (!QFile::rename(copy, target)) {
        return Text::tr("Couldn't rename %1 to %2. Rename it yourself before starting the server.").arg(QFileInfo(copy).fileName(), targetName);
    }

    if (installed.metadata()) {
        Metadata::remove(model->indexDir(), installed.metadata()->slug);
    }
    if (metadata) {
        FS::ensureFolderPathExists(model->indexDir().absolutePath());
        Metadata::update(model->indexDir(), *metadata);
    }
    model->update();
    return {};
}

}  // namespace Server
