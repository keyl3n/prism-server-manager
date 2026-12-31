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

#include "ServerBackups.h"

#include <QDir>
#include <QLocale>
#include <QRegularExpression>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "MMCZip.h"
#include "server/BackupTasks.h"
#include "server/ServerInstance.h"
#include "server/ServerProperties.h"
#include "settings/SettingsObject.h"

namespace Server {

namespace {
const QString s_timeFormat = "yyyy-MM-dd_HH-mm-ss";

QString contentsId(Backup::Contents contents)
{
    return contents == Backup::Contents::Worlds ? "worlds" : "server";
}

QString reasonId(Backup::Reason reason)
{
    switch (reason) {
        case Backup::Reason::Manual:
            return "manual";
        case Backup::Reason::Scheduled:
            return "scheduled";
        case Backup::Reason::Update:
            return "update";
        case Backup::Reason::Restore:
            return "restore";
    }
    return "manual";
}
}  // namespace

QString Backup::contentsName(Contents contents)
{
    return contents == Contents::Worlds ? QObject::tr("Worlds") : QObject::tr("Whole server");
}

QString Backup::reasonName(Reason reason)
{
    switch (reason) {
        case Reason::Manual:
            return QObject::tr("Made by you");
        case Reason::Scheduled:
            return QObject::tr("Automatic");
        case Reason::Update:
            return QObject::tr("Before a software change");
        case Reason::Restore:
            return QObject::tr("Before restoring a backup");
    }
    return {};
}

QString Backup::fileName(const QDateTime& created, Contents contents, Reason reason, const QString& maker)
{
    return QString("%1_%2_%3_%4.zip").arg(created.toString(s_timeFormat), contentsId(contents), reasonId(reason), maker);
}

Backup Backup::fromFile(const QFileInfo& file)
{
    static const QRegularExpression s_name(R"(^(\d{4}-\d\d-\d\d_\d\d-\d\d-\d\d)_(worlds|server)_(manual|scheduled|update|restore)(?:_([0-9a-f]{8}))?(?:_\d+)?\.zip$)");
    Backup backup;
    backup.path = file.absoluteFilePath();
    backup.size = file.size();
    backup.created = file.lastModified();
    auto match = s_name.match(file.fileName());
    if (!match.hasMatch()) {
        return backup;
    }
    auto created = QDateTime::fromString(match.captured(1), s_timeFormat);
    if (created.isValid()) {
        backup.created = created;
    }
    backup.contents = match.captured(2) == "worlds" ? Contents::Worlds : Contents::Server;
    const auto reason = match.captured(3);
    if (reason == "scheduled") {
        backup.reason = Reason::Scheduled;
    } else if (reason == "update") {
        backup.reason = Reason::Update;
    } else if (reason == "restore") {
        backup.reason = Reason::Restore;
    }
    backup.maker = match.captured(4);
    return backup;
}

bool Backup::isOf(const QString& server, const QStringList& sharing, bool defaultFolder) const
{
    if (maker == server) {
        return true;
    }
    if (maker.isEmpty()) {
        // it could be from any of them
        return sharing.isEmpty();
    }
    // a server that was copied has copies of the original's backups in its folder
    return defaultFolder && !sharing.contains(maker);
}

const QStringList& backupExcludedFolders()
{
    static const QStringList s_folders = { "logs", "crash-reports", "cache", "libraries", "versions", "bundler", ".fabric", ".quilt", "debug" };
    return s_folders;
}

ServerBackups::ServerBackups(ServerInstance* instance) : m_instance(instance)
{
    m_automaticTimer.setInterval(60 * 1000);
    connect(&m_automaticTimer, &QTimer::timeout, this, &ServerBackups::checkAutomaticBackup);
    m_automaticTimer.start();
    connect(instance, &ServerInstance::onlinePlayersChanged, this, [this](const QStringList& players) {
        if (!players.isEmpty()) {
            m_playedSinceBackup = true;
        }
    });
}

QString ServerBackups::folder() const
{
    auto custom = m_instance->settings()->get("BackupFolder").toString().trimmed();
    if (!custom.isEmpty()) {
        return QDir(custom).absolutePath();
    }
    return defaultFolder();
}

QString ServerBackups::defaultFolder() const
{
    return FS::PathCombine(m_instance->instanceRoot(), "backups");
}

QList<ServerInstance*> ServerBackups::sharingServers() const
{
    QList<ServerInstance*> servers;
    const QDir own(folder());
    auto* instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        auto* other = instances->at(i);
        if (other != m_instance && QDir(other->backups()->folder()) == own) {
            servers << other;
        }
    }
    return servers;
}

QString ServerBackups::makerId(const ServerInstance& server)
{
    return server.uuid().left(8).toLower();
}

ServerInstance* ServerBackups::makerOf(const Backup& backup)
{
    auto* instances = APPLICATION->instances();
    for (int i = 0; i < instances->count() && !backup.maker.isEmpty(); i++) {
        if (makerId(*instances->at(i)) == backup.maker) {
            return instances->at(i);
        }
    }
    return nullptr;
}

QString ServerBackups::describe(const Backup& backup) const
{
    const auto reason = Backup::reasonName(backup.reason);
    if (backup.own || backup.maker.isEmpty()) {
        return reason;
    }
    const auto* maker = makerOf(backup);
    return maker ? tr("%1 (server \"%2\")").arg(reason, maker->name()) : tr("%1 (another server)").arg(reason);
}

Backup::Contents ServerBackups::defaultContents() const
{
    if (m_instance->typeInfo().proxy) {
        return Backup::Contents::Server;
    }
    return m_instance->settings()->get("BackupContents").toString() == "server" ? Backup::Contents::Server : Backup::Contents::Worlds;
}

QList<Backup> ServerBackups::list() const
{
    QList<Backup> backups;
    const QDir dir(folder());
    const auto self = makerId(*m_instance);
    const bool inDefaultFolder = dir == QDir(defaultFolder());
    QStringList sharing;
    for (const auto* server : sharingServers()) {
        sharing << makerId(*server);
    }
    for (const auto& file : dir.entryInfoList({ "*.zip" }, QDir::Files)) {
        auto backup = Backup::fromFile(file);
        backup.own = backup.isOf(self, sharing, inDefaultFolder);
        backups.append(backup);
    }
    std::sort(backups.begin(), backups.end(), [](const Backup& a, const Backup& b) { return a.created > b.created; });
    return backups;
}

QStringList ServerBackups::worldFolders() const
{
    QStringList folders;
    if (m_instance->typeInfo().proxy) {
        return folders;
    }
    Server::ServerProperties props;
    props.load(m_instance->serverPropertiesPath());
    auto level = props.value("level-name");
    const auto root = m_instance->gameRoot();
    if (m_instance->serverType() == Server::Type::Bedrock) {
        auto path = "worlds/" + (level.isEmpty() ? QString("Bedrock level") : level);
        if (QDir(FS::PathCombine(root, path)).exists()) {
            folders << path;
        }
        return folders;
    }
    if (level.isEmpty()) {
        level = "world";
    }
    // Bukkit based servers keep the other dimensions in folders of their own
    for (const auto& suffix : { "", "_nether", "_the_end" }) {
        auto path = level + suffix;
        if (QDir(FS::PathCombine(root, path)).exists()) {
            folders << path;
        }
    }
    return folders;
}

bool ServerBackups::hasWorlds() const
{
    return !worldFolders().isEmpty();
}

QFileInfoList ServerBackups::collectFiles(Backup::Contents contents) const
{
    QFileInfoList files;
    const auto root = m_instance->gameRoot();
    // held open by a running Java server, and of no use in a backup
    auto skip = [](const QFileInfo& file) { return file.fileName() == "session.lock"; };

    if (contents == Backup::Contents::Worlds && !m_instance->typeInfo().proxy) {
        for (const auto& world : worldFolders()) {
            MMCZip::collectFileListRecursively(root, FS::PathCombine(root, world), &files, skip);
        }
        return files;
    }

    QDir rootDir(root);
    const auto backupFolder = QFileInfo(folder()).absoluteFilePath();
    for (const auto& entry : rootDir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        if (entry.isDir()) {
            if (backupExcludedFolders().contains(entry.fileName()) || entry.absoluteFilePath() == backupFolder) {
                continue;
            }
            MMCZip::collectFileListRecursively(root, entry.absoluteFilePath(), &files, skip);
        } else if (!skip(entry)) {
            files.append(entry);
        }
    }
    return files;
}

Task::Ptr ServerBackups::track(Task::Ptr task, const QString& successMessage)
{
    m_task = task;
    emit busyChanged(true);
    connect(task.get(), &Task::finished, this, [this, task, successMessage] {
        if (m_task == task) {
            m_task.reset();
        }
        emit busyChanged(false);
        emit changed();
        if (task->wasSuccessful()) {
            emit finished(true, successMessage);
        } else if (task->getState() != Task::State::AbortedByUser) {
            emit finished(false, task->failReason());
        }
    });
    return task;
}

Task::Ptr ServerBackups::create(Backup::Reason reason, QString* error)
{
    if (isBusy()) {
        if (error) {
            *error = tr("A backup or restore is already running.");
        }
        return nullptr;
    }
    const auto contents = defaultContents();
    const auto fileName = Backup::fileName(QDateTime::currentDateTime(), contents, reason, makerId(*m_instance));
    auto target = FS::PathCombine(folder(), fileName);
    for (int i = 2; QFileInfo::exists(target); i++) {
        target = FS::PathCombine(folder(), QString(fileName).replace(".zip", QString("_%1.zip").arg(i)));
    }
    auto task = makeShared<BackupTask>(m_instance, this, target, contents);
    connect(task.get(), &Task::succeeded, this, [this, reason] {
        if (reason != Backup::Reason::Manual) {
            prune();
        }
        m_playedSinceBackup = !m_instance->onlinePlayers().isEmpty();
    });
    const auto name = QFileInfo(target).fileName();
    m_restoring = false;
    return track(task, tr("Backup saved: %1").arg(name));
}

Task::Ptr ServerBackups::restore(const Backup& backup, QString* error)
{
    if (isBusy()) {
        if (error) {
            *error = tr("A backup or restore is already running.");
        }
        return nullptr;
    }
    if (m_instance->isRunning()) {
        if (error) {
            *error = tr("Stop the server before restoring a backup.");
        }
        return nullptr;
    }
    auto task = makeShared<RestoreTask>(m_instance, backup);
    m_restoring = true;
    return track(task, tr("Backup restored: %1").arg(QFileInfo(backup.path).fileName()));
}

bool ServerBackups::remove(const Backup& backup)
{
    bool removed = QFile::remove(backup.path);
    emit changed();
    return removed;
}

void ServerBackups::prune()
{
    const int keep = m_instance->settings()->get("BackupKeep").toInt();
    if (keep <= 0) {
        return;
    }
    int automatic = 0;
    bool removed = false;
    for (const auto& backup : list()) {
        if (!backup.own || !backup.isAutomatic()) {
            continue;
        }
        if (++automatic > keep) {
            qDebug() << "Removing old backup" << backup.path;
            removed |= QFile::remove(backup.path);
        }
    }
    if (removed) {
        emit changed();
    }
}

void ServerBackups::checkAutomaticBackup()
{
    auto* settings = m_instance->settings();
    if (!settings->get("BackupAutomatically").toBool() || isBusy()) {
        return;
    }
    if (m_instance->serverState() != ServerInstance::ServerState::Running) {
        return;
    }
    if (!m_instance->onlinePlayers().isEmpty()) {
        m_playedSinceBackup = true;
    }
    const qint64 interval = qMax(1, settings->get("BackupInterval").toInt()) * 3600LL;
    const auto now = QDateTime::currentDateTime();

    // any backup of this server counts, so one made by hand also restarts the interval
    auto backups = list();
    backups.removeIf([](const Backup& backup) { return !backup.own; });
    QDateTime last = backups.isEmpty() ? QDateTime() : backups.first().created;
    const auto started = m_instance->startedAt();
    if (!last.isValid() || (started.isValid() && last < started && started.secsTo(now) < interval)) {
        // no backup yet: the first one comes one interval after the start
        last = started.isValid() ? started : now;
    }
    if (last.secsTo(now) < interval) {
        return;
    }
    if (!backups.isEmpty() && settings->get("BackupSkipWhenNobodyPlayed").toBool() && !m_playedSinceBackup) {
        return;
    }
    if (auto task = create(Backup::Reason::Scheduled)) {
        qDebug() << "Starting an automatic backup of" << m_instance->name();
        task->start();
    }
}

}  // namespace Server
