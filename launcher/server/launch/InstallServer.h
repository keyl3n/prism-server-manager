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

#pragma once

#include <QJsonObject>
#include <QUrl>
#include <functional>
#include <memory>

#include "LoggedProcess.h"
#include "launch/LaunchStep.h"
#include "net/NetJob.h"

class ServerInstance;

namespace Server {

/// What InstallServer has to do. Filled in by ResolveServerInstall.
struct InstallPlan {
    enum class Kind { None, Jar, ForgeInstaller, QuiltInstaller, BuildTools, BedrockZip };
    Kind kind = Kind::None;
    QUrl url;
    QString sha1;
    QString sha256;
    QString targetFile;  //!< file name inside the server folder (Kind::Jar)
};

/// Java major version needed by a Minecraft version, guessed from the version number
int guessJavaMajor(const QString& minecraftVersion);

}  // namespace Server

/**
 * Looks up the download for the configured server software and the Java version it needs.
 * Does nothing if the software is already installed.
 */
class ResolveServerInstall : public LaunchStep {
    Q_OBJECT
   public:
    ResolveServerInstall(LaunchTask* parent, std::shared_ptr<Server::InstallPlan> plan);
    ~ResolveServerInstall() override = default;

    void executeTask() override;
    bool canAbort() const override { return true; }
    bool abort() override;

   private:
    using JsonCallback = std::function<void(const QByteArray&)>;
    void fetch(const QUrl& url, JsonCallback callback);
    /// Fetches the Mojang version JSON of the instance's Minecraft version (empty object if unknown) and records the Java requirement
    void fetchMojangVersion(std::function<void(const QJsonObject&)> callback);
    void setRequiredJava(int major);
    void finish(Server::InstallPlan::Kind kind, const QUrl& url = {}, const QString& targetFile = {});

    void resolveVanilla();
    void resolveFabric();
    void resolveQuilt();
    void resolveFill();
    void resolveBedrock();

    ServerInstance* m_instance;
    std::shared_ptr<Server::InstallPlan> m_plan;
    NetJob::Ptr m_job;
};

/// Downloads and installs the server software resolved by ResolveServerInstall.
class InstallServer : public LaunchStep {
    Q_OBJECT
   public:
    InstallServer(LaunchTask* parent, std::shared_ptr<Server::InstallPlan> plan);
    ~InstallServer() override = default;

    void executeTask() override;
    bool canAbort() const override { return true; }
    bool abort() override;

   private:
    void download(const QUrl& url, const QString& path, std::function<void()> next, const QString& sha1 = {}, const QString& sha256 = {});
    void runJava(const QString& workingDir, const QStringList& args, std::function<void()> next);
    void installJar();
    void installForge();
    void installQuilt();
    void installBuildTools();
    void installBedrock();
    void finishForge();
    void finishBedrock(const QString& extracted);
    QString stagingDir() const;
    void cleanupStaging();

    ServerInstance* m_instance;
    std::shared_ptr<Server::InstallPlan> m_plan;
    Task::Ptr m_task;
    std::unique_ptr<LoggedProcess> m_process;
    bool m_aborted = false;
};
