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

#include "BackupTasks.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QtConcurrent>

#include "FileSystem.h"
#include "MMCZip.h"
#include "archive/ArchiveReader.h"
#include "archive/ExportToZipTask.h"
#include "archive/ExtractZipTask.h"
#include "server/ServerInstance.h"

namespace Server {

namespace {
// how long the server may take to save its worlds before the backup gives up
constexpr int saveTimeoutMs = 10 * 60 * 1000;
}  // namespace

BackupTask::BackupTask(ServerInstance* instance, ServerBackups* backups, QString target, Backup::Contents contents)
    : m_instance(instance), m_backups(backups), m_target(std::move(target)), m_contents(contents)
{
    setAbortable(true);
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        stopWaiting();
        finish(false, tr("The server didn't finish saving its worlds in time."));
    });
    m_bedrockPoll.setInterval(1000);
    connect(&m_bedrockPoll, &QTimer::timeout, this, [this] { m_instance->sendCommand("save query"); });
}

BackupTask::~BackupTask()
{
    // never leave the server with saving turned off
    resumeSaving();
    if (!m_staging.isEmpty()) {
        FS::deletePath(m_staging);
    }
}

void BackupTask::executeTask()
{
    setStatus(tr("Preparing the backup..."));
    FS::ensureFolderPathExists(QFileInfo(m_target).absolutePath());

    const auto state = m_instance->serverState();
    if (m_instance->isRunning() && state != ServerInstance::ServerState::Running) {
        emitFailed(tr("The server is starting or stopping. Back it up once it is running or stopped."));
        return;
    }
    if (state != ServerInstance::ServerState::Running || m_instance->typeInfo().proxy) {
        // nothing writes to the files right now (proxies only keep their configuration there)
        startZip(m_instance->gameRoot(), m_backups->collectFiles(m_contents));
        return;
    }

    m_outputConnection = connect(m_instance, &ServerInstance::serverOutput, this, &BackupTask::serverOutput);
    m_stateConnection = connect(m_instance, &ServerInstance::serverStateChanged, this, &BackupTask::serverStateChanged);
    m_savingPaused = true;
    m_timeout.start(saveTimeoutMs);
    setStatus(tr("Waiting for the server to save its worlds..."));
    if (m_instance->serverType() == Server::Type::Bedrock) {
        m_waiting = Waiting::BedrockSave;
        m_instance->sendCommand("save hold");
        m_bedrockPoll.start();
    } else {
        m_waiting = Waiting::JavaSave;
        m_instance->sendCommand("save-off");
        m_instance->sendCommand("save-all flush");
    }
}

void BackupTask::stopWaiting()
{
    m_waiting = Waiting::Nothing;
    m_timeout.stop();
    m_bedrockPoll.stop();
    disconnect(m_outputConnection);
    disconnect(m_stateConnection);
}

void BackupTask::serverStateChanged()
{
    if (m_waiting == Waiting::Nothing || m_instance->serverState() != ServerInstance::ServerState::Stopped) {
        return;
    }
    // the server stopped and saved everything on its way out
    stopWaiting();
    m_savingPaused = false;
    startZip(m_instance->gameRoot(), m_backups->collectFiles(m_contents));
}

void BackupTask::serverOutput(const QStringList& lines)
{
    for (const auto& line : lines) {
        if (m_waiting == Waiting::JavaSave && line.contains("Saved the game")) {
            stopWaiting();
            startZip(m_instance->gameRoot(), m_backups->collectFiles(m_contents));
            return;
        }
        if (m_waiting == Waiting::BedrockSave) {
            if (m_expectFileList) {
                // "Bedrock level/db/000005.ldb:2111, Bedrock level/level.dat:2588, ..."
                stopWaiting();
                copyBedrockFiles(line);
                return;
            }
            if (line.contains("Files are now ready to be copied")) {
                m_bedrockPoll.stop();
                m_expectFileList = true;
            }
        }
    }
}

void BackupTask::copyBedrockFiles(const QString& fileList)
{
    // the files have to be copied up to the given lengths, then the server may go on writing
    setStatus(tr("Copying the world..."));
    m_staging = FS::PathCombine(QFileInfo(m_target).absolutePath(), "." + QFileInfo(m_target).completeBaseName() + "-staging");
    FS::deletePath(m_staging);
    const auto root = m_instance->gameRoot();
    const auto staging = m_staging;
    const bool wholeServer = m_contents == Backup::Contents::Server;
    const auto otherFiles = wholeServer ? m_backups->collectFiles(Backup::Contents::Server) : QFileInfoList();

    auto future = QtConcurrent::run([root, staging, fileList, otherFiles]() -> QString {
        const QDir worlds(FS::PathCombine(root, "worlds"));
        for (auto entry : fileList.split(", ", Qt::SkipEmptyParts)) {
            entry = entry.trimmed();
            auto colon = entry.lastIndexOf(':');
            if (colon <= 0) {
                continue;
            }
            const auto relative = entry.left(colon);
            const auto length = entry.mid(colon + 1).toLongLong();
            const auto source = worlds.absoluteFilePath(relative);
            const auto target = FS::PathCombine(staging, "worlds", relative);
            FS::ensureFilePathExists(target);
            if (!QFile::copy(source, target)) {
                return QObject::tr("Couldn't copy %1.").arg(relative);
            }
            QFile copy(target);
            copy.setPermissions(copy.permissions() | QFile::WriteOwner);
            if (!copy.resize(length)) {
                return QObject::tr("Couldn't truncate %1.").arg(relative);
            }
        }
        // the rest of the server, for whole-server backups
        const QDir rootDir(root);
        for (const auto& file : otherFiles) {
            const auto relative = rootDir.relativeFilePath(file.absoluteFilePath());
            if (relative.startsWith("worlds/")) {
                continue;
            }
            const auto target = FS::PathCombine(staging, relative);
            FS::ensureFilePathExists(target);
            if (!QFile::copy(file.absoluteFilePath(), target)) {
                return QObject::tr("Couldn't copy %1.").arg(relative);
            }
        }
        return {};
    });
    connect(&m_copyWatcher, &QFutureWatcher<QString>::finished, this, [this] {
        resumeSaving();
        const auto error = m_copyWatcher.result();
        if (!error.isEmpty()) {
            finish(false, error);
            return;
        }
        QFileInfoList files;
        MMCZip::collectFileListRecursively(m_staging, nullptr, &files, nullptr);
        startZip(m_staging, files);
    });
    m_copyWatcher.setFuture(future);
}

void BackupTask::startZip(const QString& root, const QFileInfoList& files)
{
    if (files.isEmpty()) {
        finish(false, tr("There is nothing to back up yet."));
        return;
    }
    setStatus(tr("Compressing..."));
    // written under another name first, so an unfinished archive never looks like a backup
    auto zip = makeShared<MMCZip::ExportToZipTask>(m_target + ".part", root, files);
    m_zip = zip;
    propagateFromOther(zip.get());
    connect(zip.get(), &Task::succeeded, this, [this] { zipFinished(true, {}, false); });
    connect(zip.get(), &Task::failed, this, [this](QString reason) { zipFinished(false, reason, false); });
    connect(zip.get(), &Task::aborted, this, [this] { zipFinished(false, tr("Aborted"), true); });
    zip->start();
}

void BackupTask::zipFinished(bool success, const QString& reason, bool aborted)
{
    resumeSaving();
    if (success) {
        QFile::remove(m_target);
        if (!QFile::rename(m_target + ".part", m_target)) {
            QFile::remove(m_target + ".part");
            finish(false, tr("Couldn't save the backup as %1.").arg(m_target));
            return;
        }
    } else {
        QFile::remove(m_target + ".part");
    }
    finish(success, reason, aborted);
}

void BackupTask::resumeSaving()
{
    if (!m_savingPaused) {
        return;
    }
    m_savingPaused = false;
    if (m_instance->serverType() == Server::Type::Bedrock) {
        m_instance->sendCommand("save resume");
    } else {
        m_instance->sendCommand("save-on");
    }
}

void BackupTask::finish(bool success, const QString& reason, bool aborted)
{
    resumeSaving();
    if (!m_staging.isEmpty()) {
        FS::deletePath(m_staging);
        m_staging.clear();
    }
    if (aborted) {
        emitAborted();
    } else if (success) {
        emitSucceeded();
    } else {
        emitFailed(reason);
    }
}

bool BackupTask::abort()
{
    if (m_zip && m_zip->isRunning()) {
        return m_zip->abort();
    }
    if (m_copyWatcher.isRunning()) {
        // the copy finishes on its own; the result is thrown away
        m_copyWatcher.disconnect(this);
    }
    stopWaiting();
    finish(false, tr("Aborted"), true);
    return true;
}

RestoreTask::RestoreTask(ServerInstance* instance, Backup backup) : m_instance(instance), m_backup(std::move(backup))
{
    setAbortable(false);
}

void RestoreTask::executeTask()
{
    if (m_instance->isRunning()) {
        emitFailed(tr("Stop the server before restoring a backup."));
        return;
    }
    setStatus(tr("Reading the backup..."));
    MMCZip::ArchiveReader reader(m_backup.path);
    if (!reader.collectFiles()) {
        emitFailed(tr("Couldn't read %1.").arg(m_backup.path));
        return;
    }

    // worlds are replaced as a whole, so no newer region files are left behind in them
    QSet<QString> worlds;
    for (const auto& file : reader.getFiles()) {
        const auto parts = QDir::fromNativeSeparators(file).split('/', Qt::SkipEmptyParts);
        if (parts.size() == 2 && parts[1] == "level.dat") {
            worlds.insert(parts[0]);
        } else if (parts.size() == 3 && parts[0] == "worlds" && parts[2] == "level.dat") {
            worlds.insert("worlds/" + parts[1]);
        }
    }
    const auto root = m_instance->gameRoot();
    for (const auto& world : worlds) {
        const auto path = FS::PathCombine(root, world);
        if (QFileInfo::exists(path) && !FS::deletePath(path)) {
            emitFailed(tr("Couldn't remove the current %1 before restoring it.").arg(world));
            return;
        }
    }

    FS::ensureFolderPathExists(root);
    setStatus(tr("Restoring..."));
    auto extract = makeShared<MMCZip::ExtractZipTask>(m_backup.path, QDir(root));
    m_extract = extract;
    propagateFromOther(extract.get());
    connect(extract.get(), &Task::succeeded, this, &RestoreTask::emitSucceeded);
    connect(extract.get(), &Task::failed, this, &RestoreTask::emitFailed);
    connect(extract.get(), &Task::aborted, this, &RestoreTask::emitAborted);
    extract->start();
}

bool RestoreTask::abort()
{
    return false;
}

}  // namespace Server
