// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (c) 2022 flowln <flowlnlnln@gmail.com>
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
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "InstanceImportTask.h"

#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "NullInstance.h"

#include "QObjectPtr.h"
#include "archive/ArchiveReader.h"
#include "archive/ExtractZipTask.h"
#include "icons/IconList.h"
#include "icons/IconUtils.h"


#include "server/ServerDetection.h"
#include "server/ServerInstance.h"
#include "settings/INISettingsObject.h"
#include "tasks/Task.h"

#include "net/ApiDownload.h"
#include "net/NetJob.h"

#include <QDirIterator>
#include <QFileInfo>
#include <QtConcurrentRun>
#include <algorithm>
#include <memory>

InstanceImportTask::InstanceImportTask(const QUrl& sourceUrl, bool trustedSource, QWidget* parent, QMap<QString, QString>&& extra_info)
    : m_sourceUrl(sourceUrl), m_trustedSource(trustedSource), m_extra_info(extra_info), m_parent(parent)
{}

bool InstanceImportTask::abort()
{
    if (!canAbort())
        return false;

    if (m_copyFuture.isRunning()) {
        // the copy skips the remaining files and finishes
        m_copyAborted = true;
        return true;
    }
    bool wasAborted = false;
    if (m_task)
        wasAborted = m_task->abort();
    return wasAborted;
}

void InstanceImportTask::executeTask()
{
    setAbortable(true);

    if (m_sourceUrl.isLocalFile()) {
        if (QFileInfo source(m_sourceUrl.toLocalFile()); source.isDir()) {
            importFolder(source.absoluteFilePath());
            return;
        }
        m_archivePath = m_sourceUrl.toLocalFile();
        processZipPack();
    } else {
        setStatus(tr("Downloading server archive:\n%1").arg(m_sourceUrl.toString()));

        downloadFromUrl();
    }
}

void InstanceImportTask::downloadFromUrl()
{
    const QString path(m_sourceUrl.host() + '/' + m_sourceUrl.path());

    auto entry = APPLICATION->metacache()->resolveEntry("general", path);
    entry->setStale(true);
    m_archivePath = entry->getFullPath();

    auto filesNetJob = makeShared<NetJob>(tr("Modpack download"), APPLICATION->network());
    filesNetJob->addNetAction(Net::ApiDownload::makeCached(m_sourceUrl, entry));

    connect(filesNetJob.get(), &NetJob::succeeded, this, &InstanceImportTask::processZipPack);
    connect(filesNetJob.get(), &NetJob::progress, this, &InstanceImportTask::setProgress);
    connect(filesNetJob.get(), &NetJob::stepProgress, this, &InstanceImportTask::propagateStepProgress);
    connect(filesNetJob.get(), &NetJob::failed, this, &InstanceImportTask::emitFailed);
    connect(filesNetJob.get(), &NetJob::aborted, this, &InstanceImportTask::emitAborted);
    m_task.reset(filesNetJob);
    filesNetJob->start();
}

QString cleanPath(QString path)
{
    if (path == ".")
        return QString();
    QString result = path;
    if (result.startsWith("./"))
        result = result.mid(2);
    return result;
}

void InstanceImportTask::processZipPack()
{
    setStatus(tr("Attempting to determine server type"));
    QDir extractDir(m_stagingPath);
    qDebug() << "Attempting to create instance from" << m_archivePath;

    // open the zip and find relevant files in it
    MMCZip::ArchiveReader packZip(m_archivePath);
    qDebug() << "Attempting to determine instance type";

    QString root;
    bool found = false;
    // without instance.cfg, the archive may hold a plain server folder: the shallowest one with one of these files in it
    static const QStringList s_serverFiles{ "server.properties", "eula.txt", "velocity.toml", "bedrock_server.exe", "bedrock_server" };
    QString serverRoot;
    int serverDepth = -1;
    auto detectInstance = [this, &root, &found, &serverRoot, &serverDepth](MMCZip::ArchiveReader::File* f, bool& stop) {
        if (!isRunning()) {
            stop = true;
            return true;
        }
        QFileInfo fileInfo(f->filename());
        if (fileInfo.fileName() == "instance.cfg") {
            root = cleanPath(fileInfo.path());
            found = true;
            stop = true;
        } else if (s_serverFiles.contains(fileInfo.fileName())) {
            auto path = cleanPath(fileInfo.path());
            int depth = path.isEmpty() ? 0 : static_cast<int>(path.count('/')) + 1;
            if (serverDepth < 0 || depth < serverDepth) {
                serverRoot = path;
                serverDepth = depth;
            }
        }
        QCoreApplication::processEvents();
        return true;
    };
    if (!packZip.parse(detectInstance)) {
        emitFailed(tr("Unable to open supplied zip file."));
        return;
    }
    if (!found && serverDepth < 0) {
        emitFailed(
            tr("The archive contains neither an exported server nor a server folder (no instance.cfg, server.properties or "
               "eula.txt was found)."));
        return;
    }
    m_plainServer = !found;
    if (m_plainServer) {
        root = serverRoot;
        extractDir.setPath(FS::PathCombine(m_stagingPath, "server"));
    }
    setStatus(tr("Extracting server"));

    // make sure we extract just the pack
    auto zipTask = makeShared<MMCZip::ExtractZipTask>(m_archivePath, extractDir, root);

    auto progressStep = std::make_shared<TaskStepProgress>();
    connect(zipTask.get(), &Task::finished, this, [this, progressStep] {
        progressStep->state = TaskStepState::Succeeded;
        stepProgress(*progressStep);
    });

    connect(zipTask.get(), &Task::succeeded, this, &InstanceImportTask::extractFinished, Qt::QueuedConnection);
    connect(zipTask.get(), &Task::aborted, this, &InstanceImportTask::emitAborted);
    connect(zipTask.get(), &Task::failed, this, [this, progressStep](QString reason) {
        progressStep->state = TaskStepState::Failed;
        stepProgress(*progressStep);
        emitFailed(reason);
    });
    connect(zipTask.get(), &Task::stepProgress, this, &InstanceImportTask::propagateStepProgress);

    connect(zipTask.get(), &Task::progress, this, [this, progressStep](qint64 current, qint64 total) {
        progressStep->update(current, total);
        stepProgress(*progressStep);
    });
    connect(zipTask.get(), &Task::status, this, [this, progressStep](QString status) {
        progressStep->status = status;
        stepProgress(*progressStep);
    });
    connect(zipTask.get(), &Task::warningLogged, this, [this](const QString& line) { m_Warnings.append(line); });
    m_task.reset(zipTask);
    zipTask->start();
}

void InstanceImportTask::extractFinished()
{
    setAbortable(false);
    QDir extractDir(m_stagingPath);

    qDebug() << "Fixing permissions for extracted pack files...";
    QDirIterator it(extractDir, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        auto filepath = it.next();
        QFileInfo file(filepath);
        auto permissions = QFile::permissions(filepath);
        auto origPermissions = permissions;
        if (file.isDir()) {
            // Folder +rwx for current user
            permissions |= QFileDevice::Permission::ReadUser | QFileDevice::Permission::WriteUser | QFileDevice::Permission::ExeUser;
        } else {
            // File +rw for current user
            permissions |= QFileDevice::Permission::ReadUser | QFileDevice::Permission::WriteUser;
        }
        if (origPermissions != permissions) {
            if (!QFile::setPermissions(filepath, permissions)) {
                logWarning(tr("Could not fix permissions for %1").arg(filepath));
            } else {
                qDebug() << "Fixed" << filepath;
            }
        }
    }

    if (m_plainServer) {
        processServerFolder();
    } else {
        processMultiMC();
    }
}

void InstanceImportTask::importFolder(const QString& path)
{
    QString source;
    QString target;
    if (QFileInfo::exists(FS::PathCombine(path, "instance.cfg"))) {
        // an unpacked exported server, or a server folder of another installation of the manager
        source = path;
        target = m_stagingPath;
        m_plainServer = false;
    } else {
        source = Server::findServerFolder(path);
        if (source.isEmpty()) {
            emitFailed(tr("%1 doesn't look like the folder of a Minecraft server: it has no server.properties, eula.txt or server JAR.")
                           .arg(QDir::toNativeSeparators(path)));
            return;
        }
        target = FS::PathCombine(m_stagingPath, "server");
        m_plainServer = true;
    }

    // copying a folder into itself never ends
    const auto from = QDir::cleanPath(QFileInfo(source).absoluteFilePath());
    const auto staging = QDir::cleanPath(QFileInfo(m_stagingPath).absoluteFilePath());
    if (staging.compare(from, Qt::CaseInsensitive) == 0 || staging.startsWith(from + '/', Qt::CaseInsensitive)) {
        emitFailed(tr("This folder contains the servers of %1 and can't be imported.").arg(BuildConfig.LAUNCHER_DISPLAYNAME));
        return;
    }

    setStatus(tr("Copying the server folder"));
    m_copyAborted = false;
    // returns the files that couldn't be copied
    m_copyFuture = QtConcurrent::run(QThreadPool::globalInstance(), [this, source, target]() -> QStringList {
        FS::copy folderCopy(source, target);
        folderCopy.matcher([this](const QString&) { return m_copyAborted.load(); });
        folderCopy(true);
        setProgress(0, folderCopy.totalCopied());
        connect(&folderCopy, &FS::copy::fileCopied, [this] { setProgress(m_progress + 1, m_progressTotal); });
        folderCopy();
        QStringList failed;
        for (const auto& file : folderCopy.failed()) {
            failed << QDir(target).relativeFilePath(file);
        }
        return failed;
    });
    connect(&m_copyWatcher, &QFutureWatcher<QStringList>::finished, this, &InstanceImportTask::copyFinished);
    m_copyWatcher.setFuture(m_copyFuture);
}

void InstanceImportTask::copyFinished()
{
    if (m_copyAborted) {
        emitAborted();
        return;
    }
    QStringList failed;
    for (const auto& file : m_copyFuture.result()) {
        // a running server keeps its worlds locked; the lock file isn't needed
        if (QFileInfo(file).fileName() != "session.lock") {
            failed << QDir::toNativeSeparators(file);
        }
    }
    if (!failed.isEmpty()) {
        const int shown = 10;
        auto list = failed.mid(0, shown).join('\n');
        if (failed.size() > shown) {
            list += '\n' + tr("and %n more", nullptr, static_cast<int>(failed.size() - shown));
        }
        emitFailed(tr("Some files couldn't be copied. If the server is running, stop it and try again.\n\n%1").arg(list));
        return;
    }
    setAbortable(false);
    if (m_plainServer) {
        processServerFolder();
    } else {
        processMultiMC();
    }
}

void InstanceImportTask::processServerFolder()
{
    const auto detected = Server::detectServer(FS::PathCombine(m_stagingPath, "server"));
    const auto& info = Server::info(detected.type);

    ServerInstance instance(m_globalSettings, std::make_unique<INISettingsObject>(FS::PathCombine(m_stagingPath, "instance.cfg")),
                            m_stagingPath);
    // registers the memory and Java argument settings
    instance.loadSpecificSettings();
    auto* settings = instance.settings();
    {
        SettingsObject::Lock lock(settings);
        settings->set("InstanceType", "Server");
        instance.setSoftware(detected.type, detected.version, detected.build);
        // the server is already installed: keep what it runs instead of downloading it again
        if (!detected.launchMode.isEmpty()) {
            instance.setInstalled(detected.launchMode, detected.launchFile);
        }
        if (detected.javaMajor > 0) {
            settings->set("RequiredJavaMajor", detected.javaMajor);
        }
        // the memory and JVM flags of the start script
        if (detected.maxMemory > 0) {
            settings->set("OverrideMemory", true);
            settings->set("MaxMemAlloc", detected.maxMemory);
            auto min = detected.minMemory > 0 ? detected.minMemory : std::min(settings->get("MinMemAlloc").toInt(), detected.maxMemory);
            settings->set("MinMemAlloc", min);
        }
        if (!detected.jvmArgs.isEmpty()) {
            settings->set("OverrideJavaArgs", true);
            settings->set("JvmArgs", detected.jvmArgs.join(' '));
        }
        instance.setName(name());
        if (m_instIcon == "default") {
            m_instIcon = info.iconKey;
        }
        instance.setIconKey(m_instIcon);
    }

    qDebug() << "Imported a server folder as" << instance.softwareDescription() << "started with" << detected.launchMode
             << detected.launchFile << "memory" << detected.minMemory << detected.maxMemory << "JVM arguments" << detected.jvmArgs;
    if (detected.launchMode.isEmpty()) {
        logWarning(tr("No server JAR was found in the folder. Choose the server software in the server's Version page."));
    }
    emitSucceeded();
}

bool installIcon(QString root, QString instIconKey)
{
    auto importIconPath = IconUtils::findBestIconIn(root, instIconKey);
    if (importIconPath.isNull() || !QFile::exists(importIconPath))
        importIconPath = IconUtils::findBestIconIn(root, "icon.png");
    if (importIconPath.isNull() || !QFile::exists(importIconPath))
        importIconPath = IconUtils::findBestIconIn(FS::PathCombine(root, "overrides"), "icon.png");
    if (!importIconPath.isNull() && QFile::exists(importIconPath)) {
        // import icon
        auto iconList = APPLICATION->icons();
        if (iconList->iconFileExists(instIconKey)) {
            iconList->deleteIcon(instIconKey);
        }
        iconList->installIcon(importIconPath, instIconKey + "." + QFileInfo(importIconPath).suffix());
        return true;
    }
    return false;
}

void InstanceImportTask::processMultiMC()
{
    QString configPath = FS::PathCombine(m_stagingPath, "instance.cfg");
    auto instanceSettings = std::make_unique<INISettingsObject>(configPath);

    NullInstance instance(m_globalSettings, std::move(instanceSettings), m_stagingPath);

    // reset time played on import... because packs.
    instance.resetTimePlayed();

    // UUID is carried over on export, but this is a distinct instance, so give it its own
    instance.regenerateUuid();

    // set a new nice name
    instance.setName(name());

    // if the icon was specified by user, use that. otherwise pull icon from the pack
    if (m_instIcon != "default") {
        instance.setIconKey(m_instIcon);
    } else {
        m_instIcon = instance.iconKey();

        installIcon(instance.instanceRoot(), m_instIcon);
    }
    emitSucceeded();
}

