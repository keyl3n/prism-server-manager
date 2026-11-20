// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023-2024 Trial97 <alexandru.tripon97@gmail.com>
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

#include "AutoInstallJava.h"
#include <QDir>
#include <QFileInfo>
#include <memory>

#include "Application.h"
#include "FileSystem.h"
#include "MessageLevel.h"
#include "QObjectPtr.h"
#include "SysInfo.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "java/JavaUtils.h"
#include "java/JavaVersion.h"
#include "java/download/ArchiveDownloadTask.h"
#include "java/download/ManifestDownloadTask.h"
#include "meta/Index.h"
#include "net/Mode.h"
#include "server/ServerInstance.h"
#if defined(Q_OS_MACOS)
#include "java/download/SymlinkTask.h"
#include "tasks/SequentialTask.h"
#endif
AutoInstallJava::AutoInstallJava(LaunchTask* parent)
    : LaunchStep(parent), m_instance(m_parent->instance()), m_supported_arch(SysInfo::getSupportedJavaArchitecture()) {};

void AutoInstallJava::executeTask()
{
    auto* settings = m_instance->settings();
    if (!APPLICATION->settings()->get("AutomaticJavaSwitch").toBool() ||
        (settings->get("OverrideJavaLocation").toBool() && QFileInfo::exists(settings->get("JavaPath").toString()))) {
        emitSucceeded();
        return;
    }
    const auto majors = m_instance->compatibleJavaMajors();
    if (majors.isEmpty()) {
        emit logLine(tr("The Java version needed by this server is unknown. Using the default Java path."), MessageLevel::Warning);
        emitSucceeded();
        return;
    }
    // java installations the user pinned to a specific major in the global settings win over
    // both the detected installations and the downloads
    for (int major : majors) {
        auto pinned = JavaUtils::getPinnedPath(major);
        if (pinned.isEmpty()) {
            continue;
        }
        auto resolved = FS::ResolveExecutable(pinned);
        if (resolved.isNull()) {
            emit logLine(tr("The Java %1 path pinned in the settings does not exist: %2").arg(major).arg(pinned), MessageLevel::Warning);
            continue;
        }
        setJavaPath(resolved);
        return;
    }
    if (!APPLICATION->settings()->get("AutomaticJavaDownload").toBool()) {
        auto* javas = APPLICATION->javalist();
        m_current_task = javas->getLoadTask();
        connect(m_current_task.get(), &Task::finished, this, [this, javas, majors] {
            // prefer the oldest compatible major, it is the one the server was made for
            for (int major : majors) {
                for (auto i = 0; i < javas->count(); i++) {
                    auto java = std::dynamic_pointer_cast<JavaInstall>(javas->at(i));
                    if (java && java->id.major() == major) {
                        if (!java->is_64bit) {
                            emit logLine(tr("The automatic Java mechanism detected a 32-bit installation of Java."),
                                         MessageLevel::Launcher);
                        }
                        setJavaPath(java->path);
                        return;
                    }
                }
            }
            emit logLine(tr("No compatible Java version was found. Using the default one."), MessageLevel::Warning);
            emitSucceeded();
        });
        connect(m_current_task.get(), &Task::progress, this, &AutoInstallJava::setProgress);
        connect(m_current_task.get(), &Task::stepProgress, this, &AutoInstallJava::propagateStepProgress);
        connect(m_current_task.get(), &Task::status, this, &AutoInstallJava::setStatus);
        connect(m_current_task.get(), &Task::details, this, &AutoInstallJava::setDetails);
        emit progressReportingRequest();
        return;
    }
    if (m_supported_arch.isEmpty()) {
        emit logLine(tr("Your system (%1-%2) is not compatible with automatic Java installation. Using the default Java path.")
                         .arg(SysInfo::currentSystem(), SysInfo::useQTForArch()),
                     MessageLevel::Warning);
        emitSucceeded();
        return;
    }
    auto versionList = APPLICATION->metadataIndex()->get("net.minecraft.java");
    m_current_task = versionList->getLoadTask();
    connect(m_current_task.get(), &Task::succeeded, this, &AutoInstallJava::tryNextMajorJava);
    connect(m_current_task.get(), &Task::failed, this, &AutoInstallJava::emitFailed);
    connect(m_current_task.get(), &Task::progress, this, &AutoInstallJava::setProgress);
    connect(m_current_task.get(), &Task::stepProgress, this, &AutoInstallJava::propagateStepProgress);
    connect(m_current_task.get(), &Task::status, this, &AutoInstallJava::setStatus);
    connect(m_current_task.get(), &Task::details, this, &AutoInstallJava::setDetails);
    if (!m_current_task->isRunning()) {
        m_current_task->start();
    }
    emit progressReportingRequest();
}

void AutoInstallJava::setJavaPath(QString path)
{
    auto* settings = m_instance->settings();
    settings->set("OverrideJavaLocation", true);
    settings->set("JavaPath", path);
    settings->set("AutomaticJava", true);
    emit logLine(tr("Compatible Java found at: %1.").arg(path), MessageLevel::Launcher);
    emitSucceeded();
}

void AutoInstallJava::setJavaPathFromPartial(QString javaName)
{
    QDir javaDir(APPLICATION->javaPath());
    // just checking if the executable is there should suffice
    auto relativeBinary = FS::PathCombine(javaName, "bin", JavaUtils::javaExecutable);
    auto finalPath = javaDir.absoluteFilePath(relativeBinary);
    if (QFileInfo::exists(finalPath)) {
        setJavaPath(finalPath);
    } else {
        emit logLine(tr("No compatible Java version was found (the binary file does not exist). Using the default one."),
                     MessageLevel::Warning);
        emitSucceeded();
    }
}

void AutoInstallJava::downloadJava(Meta::Version::Ptr version)
{
    auto runtimes = version->data()->runtimes;
    Java::MetadataPtr selected;
    for (const auto& java : runtimes) {
        if (java->runtimeOS != m_supported_arch) {
            continue;
        }
        // Mojang's runtimes are small JREs, which is all a server needs
        if (!selected || (java->vendor == "mojang" && selected->vendor != "mojang")) {
            selected = java;
        }
    }
    if (!selected) {
        tryNextMajorJava();
        return;
    }

    QDir javaDir(APPLICATION->javaPath());
    const auto javaName = selected->m_name;
    if (QFileInfo::exists(javaDir.absoluteFilePath(FS::PathCombine(javaName, "bin", JavaUtils::javaExecutable)))) {
        setJavaPathFromPartial(javaName);
        return;
    }

    auto finalPath = javaDir.absoluteFilePath(javaName);
    auto deletePath = [finalPath] { FS::deletePath(finalPath); };
    switch (selected->downloadType) {
        case Java::DownloadType::Manifest:
            m_current_task = makeShared<Java::ManifestDownloadTask>(selected->url, finalPath, selected->checksumType, selected->checksumHash);
            break;
        case Java::DownloadType::Archive:
            m_current_task = makeShared<Java::ArchiveDownloadTask>(selected->url, finalPath, selected->checksumType, selected->checksumHash);
            break;
        case Java::DownloadType::Unknown:
            deletePath();
            emitFailed(tr("Could not determine Java download type!"));
            return;
    }
#if defined(Q_OS_MACOS)
    auto seq = makeShared<SequentialTask>(tr("Install Java"));
    seq->addTask(m_current_task);
    seq->addTask(makeShared<Java::SymlinkTask>(finalPath));
    m_current_task = seq;
#endif
    emit logLine(tr("Downloading Java %1 (%2)...").arg(selected->version.toString(), javaName), MessageLevel::Launcher);
    connect(m_current_task.get(), &Task::failed, this, [this, deletePath](const QString& reason) {
        deletePath();
        emit logLine(tr("Java download failed: %1").arg(reason), MessageLevel::Warning);
        tryNextMajorJava();
    });
    connect(m_current_task.get(), &Task::aborted, this, deletePath);
    connect(m_current_task.get(), &Task::succeeded, this, [this, javaName] { setJavaPathFromPartial(javaName); });
    connect(m_current_task.get(), &Task::progress, this, &AutoInstallJava::setProgress);
    connect(m_current_task.get(), &Task::stepProgress, this, &AutoInstallJava::propagateStepProgress);
    connect(m_current_task.get(), &Task::status, this, &AutoInstallJava::setStatus);
    connect(m_current_task.get(), &Task::details, this, &AutoInstallJava::setDetails);
    m_current_task->start();
}

void AutoInstallJava::tryNextMajorJava()
{
    if (!isRunning()) {
        return;
    }
    auto versionList = APPLICATION->metadataIndex()->get("net.minecraft.java");
    auto majorJavaVersions = m_instance->compatibleJavaMajors();
    while (m_majorJavaVersionIndex < majorJavaVersions.length() &&
           !versionList->hasVersion(QString("java%1").arg(majorJavaVersions[m_majorJavaVersionIndex]))) {
        m_majorJavaVersionIndex++;
    }
    if (m_majorJavaVersionIndex >= majorJavaVersions.length()) {
        emit logLine(
            tr("No versions of Java were found for your operating system: %1-%2").arg(SysInfo::currentSystem(), SysInfo::useQTForArch()),
            MessageLevel::Warning);
        emit logLine(tr("No compatible version of Java was found. Using the default one."), MessageLevel::Warning);
        emitSucceeded();
        return;
    }
    auto majorJavaVersion = majorJavaVersions[m_majorJavaVersionIndex];
    m_majorJavaVersionIndex++;

    auto javaMajor = versionList->getVersion(QString("java%1").arg(majorJavaVersion));

    if (javaMajor->isLoaded()) {
        downloadJava(javaMajor);
    } else {
        m_current_task = APPLICATION->metadataIndex()->loadVersion("net.minecraft.java", javaMajor->version(), Net::Mode::Online);
        connect(m_current_task.get(), &Task::succeeded, this, [this, javaMajor] { downloadJava(javaMajor); });
        connect(m_current_task.get(), &Task::failed, this, &AutoInstallJava::tryNextMajorJava);
        connect(m_current_task.get(), &Task::progress, this, &AutoInstallJava::setProgress);
        connect(m_current_task.get(), &Task::stepProgress, this, &AutoInstallJava::propagateStepProgress);
        connect(m_current_task.get(), &Task::status, this, &AutoInstallJava::setStatus);
        connect(m_current_task.get(), &Task::details, this, &AutoInstallJava::setDetails);
        if (!m_current_task->isRunning()) {
            m_current_task->start();
        }
    }
}
bool AutoInstallJava::abort()
{
    if (m_current_task && m_current_task->canAbort()) {
        auto status = m_current_task->abort();
        emitAborted();
        return status;
    }
    return Task::abort();
}
