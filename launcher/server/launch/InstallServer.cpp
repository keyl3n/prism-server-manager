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

#include "InstallServer.h"

#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

#include "Application.h"
#include "FileSystem.h"
#include "Version.h"
#include "archive/ExtractZipTask.h"
#include "launch/LaunchTask.h"
#include "net/ApiDownload.h"
#include "net/ChecksumValidator.h"
#include "server/ServerApis.h"
#include "server/ServerInstance.h"

namespace Server {

int guessJavaMajor(const QString& minecraftVersion)
{
    Version version(minecraftVersion);
    if (version >= Version("26.1")) {
        return 25;
    }
    if (version >= Version("1.20.5")) {
        return 21;
    }
    if (version >= Version("1.18")) {
        return 17;
    }
    if (version >= Version("1.17")) {
        return 16;
    }
    return 8;
}

}  // namespace Server

namespace {
QJsonDocument parse(const QByteArray& data)
{
    return QJsonDocument::fromJson(data);
}
}  // namespace

// --- ResolveServerInstall -------------------------------------------------------------------------------------------------

ResolveServerInstall::ResolveServerInstall(LaunchTask* parent, std::shared_ptr<Server::InstallPlan> plan)
    : LaunchStep(parent), m_instance(parent->instance()), m_plan(std::move(plan))
{}

void ResolveServerInstall::executeTask()
{
    using Server::Type;
    m_plan->kind = Server::InstallPlan::Kind::None;

    const auto type = m_instance->serverType();
    const bool needsJavaInfo = Server::isJava(type) && m_instance->requiredJavaMajor() <= 0;

    if (type == Type::Custom) {
        if (!m_instance->isInstalled()) {
            emitFailed(tr("The server JAR of this custom server is missing. Select it again in the server's Version page."));
            return;
        }
        emitSucceeded();
        return;
    }
    if (m_instance->isInstalled() && !needsJavaInfo) {
        emitSucceeded();
        return;
    }
    if (m_instance->gameVersion().isEmpty()) {
        emitFailed(tr("No version is selected for this server."));
        return;
    }

    emit logLine(tr("Looking up %1...").arg(m_instance->softwareDescription()), MessageLevel::Launcher);

    switch (type) {
        case Type::Vanilla:
            resolveVanilla();
            return;
        case Type::Fabric:
            resolveFabric();
            return;
        case Type::Quilt:
            resolveQuilt();
            return;
        case Type::Forge:
            fetchMojangVersion([this](const QJsonObject&) {
                finish(Server::InstallPlan::Kind::ForgeInstaller, QUrl(Server::Apis::forgeInstallerUrl(m_instance->buildVersion())));
            });
            return;
        case Type::NeoForge:
            fetchMojangVersion([this](const QJsonObject&) {
                finish(Server::InstallPlan::Kind::ForgeInstaller, QUrl(Server::Apis::neoForgeInstallerUrl(m_instance->buildVersion())));
            });
            return;
        case Type::Paper:
        case Type::Folia:
        case Type::Velocity:
            resolveFill();
            return;
        case Type::Purpur:
            fetchMojangVersion([this](const QJsonObject&) {
                auto build = m_instance->buildVersion().isEmpty() ? QString("latest") : m_instance->buildVersion();
                finish(Server::InstallPlan::Kind::Jar, QUrl(Server::Apis::purpurDownloadUrl(m_instance->gameVersion(), build)), "purpur.jar");
            });
            return;
        case Type::Spigot:
        case Type::Bukkit:
            fetchMojangVersion([this](const QJsonObject&) { finish(Server::InstallPlan::Kind::BuildTools, QUrl(Server::Apis::buildToolsUrl())); });
            return;
        case Type::Bedrock:
            resolveBedrock();
            return;
        case Type::Custom:
            break;
    }
    emitSucceeded();
}

void ResolveServerInstall::fetch(const QUrl& url, JsonCallback callback)
{
    auto [request, response] = Net::ApiDownload::makeByteArray(url);
    m_job.reset(new NetJob(tr("Server metadata"), APPLICATION->network()));
    m_job->addNetAction(request);
    connect(m_job.get(), &Task::succeeded, this, [callback, response] { callback(*response); });
    connect(m_job.get(), &Task::failed, this, [this, url](const QString& reason) {
        emitFailed(tr("Could not download %1: %2").arg(url.toString(), reason));
    });
    connect(m_job.get(), &Task::aborted, this, [this] { emitAborted(); });
    m_job->start();
}

void ResolveServerInstall::fetchMojangVersion(std::function<void(const QJsonObject&)> callback)
{
    const auto mcVersion = m_instance->gameVersion();
    fetch(QUrl(Server::Apis::mojangManifestUrl()), [this, callback, mcVersion](const QByteArray& data) {
        QString versionUrl;
        for (const auto& value : parse(data).object()["versions"].toArray()) {
            auto obj = value.toObject();
            if (obj["id"].toString() == mcVersion) {
                versionUrl = obj["url"].toString();
                break;
            }
        }
        if (versionUrl.isEmpty()) {
            setRequiredJava(Server::guessJavaMajor(mcVersion));
            callback({});
            return;
        }
        fetch(QUrl(versionUrl), [this, callback, mcVersion](const QByteArray& versionData) {
            auto json = parse(versionData).object();
            int major = json["javaVersion"].toObject()["majorVersion"].toInt();
            setRequiredJava(major > 0 ? major : Server::guessJavaMajor(mcVersion));
            callback(json);
        });
    });
}

void ResolveServerInstall::setRequiredJava(int major)
{
    if (major > 0) {
        m_instance->settings()->set("RequiredJavaMajor", major);
    }
}

void ResolveServerInstall::finish(Server::InstallPlan::Kind kind, const QUrl& url, const QString& targetFile)
{
    if (m_instance->isInstalled()) {
        // we only needed the java requirement
        m_plan->kind = Server::InstallPlan::Kind::None;
    } else {
        m_plan->kind = kind;
        m_plan->url = url;
        m_plan->targetFile = targetFile;
    }
    if (m_instance->requiredJavaMajor() > 0) {
        emit logLine(tr("This server needs Java %1 or newer.").arg(m_instance->requiredJavaMajor()), MessageLevel::Launcher);
    }
    emitSucceeded();
}

void ResolveServerInstall::resolveVanilla()
{
    fetchMojangVersion([this](const QJsonObject& json) {
        auto server = json["downloads"].toObject()["server"].toObject();
        auto url = server["url"].toString();
        if (url.isEmpty()) {
            emitFailed(tr("Minecraft %1 has no official server download.").arg(m_instance->gameVersion()));
            return;
        }
        m_plan->sha1 = server["sha1"].toString();
        finish(Server::InstallPlan::Kind::Jar, QUrl(url), "server.jar");
    });
}

void ResolveServerInstall::resolveFabric()
{
    fetchMojangVersion([this](const QJsonObject&) {
        fetch(QUrl(Server::Apis::fabricMetaUrl() + "/versions/installer"), [this](const QByteArray& data) {
            QString installer;
            for (const auto& value : parse(data).array()) {
                auto obj = value.toObject();
                if (obj["stable"].toBool()) {
                    installer = obj["version"].toString();
                    break;
                }
            }
            if (installer.isEmpty()) {
                emitFailed(tr("Could not find a Fabric installer version."));
                return;
            }
            auto url = Server::Apis::fabricServerJarUrl(m_instance->gameVersion(), m_instance->buildVersion(), installer);
            finish(Server::InstallPlan::Kind::Jar, QUrl(url), "fabric-server-launch.jar");
        });
    });
}

void ResolveServerInstall::resolveQuilt()
{
    fetchMojangVersion([this](const QJsonObject&) {
        fetch(QUrl(Server::Apis::quiltMetaUrl() + "/versions/installer"), [this](const QByteArray& data) {
            auto installers = parse(data).array();
            auto url = installers.isEmpty() ? QString() : installers.first().toObject()["url"].toString();
            if (url.isEmpty()) {
                emitFailed(tr("Could not find a Quilt installer version."));
                return;
            }
            finish(Server::InstallPlan::Kind::QuiltInstaller, QUrl(url));
        });
    });
}

void ResolveServerInstall::resolveFill()
{
    const auto type = m_instance->serverType();
    const auto project = Server::Apis::fillProject(type);
    const auto base = Server::Apis::fillUrl() + "/projects/" + project + "/versions/" + m_instance->gameVersion();
    fetch(QUrl(base), [this, base, project, type](const QByteArray& versionData) {
        int major = parse(versionData).object()["version"].toObject()["java"].toObject()["version"].toObject()["minimum"].toInt();
        if (major <= 0) {
            major = type == Server::Type::Velocity ? 21 : Server::guessJavaMajor(m_instance->gameVersion());
        }
        setRequiredJava(major);
        fetch(QUrl(base + "/builds"), [this, project](const QByteArray& data) {
            auto wanted = m_instance->buildVersion();
            for (const auto& value : parse(data).array()) {
                auto obj = value.toObject();
                auto id = QString::number(obj["id"].toInt());
                if (!wanted.isEmpty() && id != wanted) {
                    continue;
                }
                auto download = obj["downloads"].toObject()["server:default"].toObject();
                m_plan->sha256 = download["checksums"].toObject()["sha256"].toString();
                finish(Server::InstallPlan::Kind::Jar, QUrl(download["url"].toString()), project + ".jar");
                return;
            }
            emitFailed(tr("Build %1 of %2 %3 was not found.").arg(wanted, m_instance->typeInfo().name, m_instance->gameVersion()));
        });
    });
}

void ResolveServerInstall::resolveBedrock()
{
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    fetch(QUrl(Server::Apis::bedrockLinksUrl()), [this](const QByteArray& data) {
        const auto wanted = m_instance->gameVersion();
        for (const auto& value : parse(data).object()["result"].toObject()["links"].toArray()) {
            auto url = value.toObject()["downloadUrl"].toString();
            if (url.contains("bedrock-server-" + wanted + ".zip")
#ifdef Q_OS_WIN
                && url.contains("/bin-win")
#else
                && url.contains("/bin-linux")
#endif
            ) {
                finish(Server::InstallPlan::Kind::BedrockZip, QUrl(url));
                return;
            }
        }
        // older versions are still available under the same naming scheme
#ifdef Q_OS_WIN
        auto url = QString("https://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-%1.zip").arg(wanted);
#else
        auto url = QString("https://www.minecraft.net/bedrockdedicatedserver/bin-linux/bedrock-server-%1.zip").arg(wanted);
#endif
        finish(Server::InstallPlan::Kind::BedrockZip, QUrl(url));
    });
#else
    emitFailed(tr("The Bedrock Dedicated Server is only available for Windows and Linux."));
#endif
}

bool ResolveServerInstall::abort()
{
    if (m_job) {
        m_job->abort();
    }
    emitAborted();
    return true;
}

// --- InstallServer --------------------------------------------------------------------------------------------------------

InstallServer::InstallServer(LaunchTask* parent, std::shared_ptr<Server::InstallPlan> plan)
    : LaunchStep(parent), m_instance(parent->instance()), m_plan(std::move(plan))
{}

QString InstallServer::stagingDir() const
{
    return FS::PathCombine(m_instance->instanceRoot(), ".install");
}

void InstallServer::cleanupStaging()
{
    FS::deletePath(stagingDir());
}

void InstallServer::executeTask()
{
    using Kind = Server::InstallPlan::Kind;
    if (m_plan->kind == Kind::None) {
        emitSucceeded();
        return;
    }
    emit logLine(tr("Installing %1...").arg(m_instance->softwareDescription()), MessageLevel::Launcher);
    if (!FS::ensureFolderPathExists(m_instance->gameRoot())) {
        emitFailed(tr("Could not create the server folder."));
        return;
    }
    switch (m_plan->kind) {
        case Kind::Jar:
            installJar();
            return;
        case Kind::ForgeInstaller:
            installForge();
            return;
        case Kind::QuiltInstaller:
            installQuilt();
            return;
        case Kind::BuildTools:
            installBuildTools();
            return;
        case Kind::BedrockZip:
            installBedrock();
            return;
        case Kind::None:
            break;
    }
    emitSucceeded();
}

void InstallServer::download(const QUrl& url, const QString& path, std::function<void()> next, const QString& sha1, const QString& sha256)
{
    emit logLine(tr("Downloading %1").arg(url.toString()), MessageLevel::Launcher);
    auto request = Net::ApiDownload::makeFile(url, path);
    if (!sha256.isEmpty()) {
        request->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha256, sha256));
    } else if (!sha1.isEmpty()) {
        request->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, sha1));
    }
    auto job = makeShared<NetJob>(tr("Server download"), APPLICATION->network());
    job->addNetAction(request);
    auto lastReported = std::make_shared<int>(-1);
    connect(job.get(), &Task::progress, this, [this, lastReported](qint64 current, qint64 total) {
        setProgress(current, total);
        if (total <= 0) {
            return;
        }
        int percent = static_cast<int>(current * 100 / total);
        if (percent / 25 > *lastReported / 25) {
            *lastReported = percent;
            emit logLine(tr("  %1% of %2 MiB").arg(percent).arg(total / 1024.0 / 1024.0, 0, 'f', 1), MessageLevel::Launcher);
        }
    });
    connect(job.get(), &Task::succeeded, this, [next] { next(); });
    connect(job.get(), &Task::failed, this, [this, url](const QString& reason) {
        cleanupStaging();
        emitFailed(tr("Download of %1 failed: %2").arg(url.toString(), reason));
    });
    connect(job.get(), &Task::aborted, this, [this] { emitAborted(); });
    m_task = job;
    job->start();
}

void InstallServer::runJava(const QString& workingDir, const QStringList& args, std::function<void()> next)
{
    auto java = FS::ResolveExecutable(m_instance->settings()->get("JavaPath").toString());
    if (java.isEmpty()) {
        cleanupStaging();
        emitFailed(tr("No Java installation is configured for this server."));
        return;
    }
    FS::ensureFolderPathExists(workingDir);
    m_process = std::make_unique<LoggedProcess>(QStringConverter::System);
    m_process->setWorkingDirectory(workingDir);
    m_process->setProcessEnvironment(m_instance->createEnvironment());
    connect(m_process.get(), &LoggedProcess::log, this, [this](const QStringList& lines, MessageLevel) {
        emit logLines(lines, MessageLevel::Info);
    });
    connect(m_process.get(), &LoggedProcess::stateChanged, this, [this, next](LoggedProcess::State state) {
        switch (state) {
            case LoggedProcess::FailedToStart:
                cleanupStaging();
                emitFailed(tr("Could not start the installer: %1").arg(m_process->errorString()));
                return;
            case LoggedProcess::Aborted:
                cleanupStaging();
                emitAborted();
                return;
            case LoggedProcess::Crashed:
            case LoggedProcess::Finished:
                if (m_aborted) {
                    return;
                }
                if (state == LoggedProcess::Crashed || m_process->exitCode() != 0) {
                    cleanupStaging();
                    emitFailed(tr("The installer failed (exit code %1). See the log above for details.").arg(m_process->exitCode()));
                    return;
                }
                next();
                return;
            default:
                return;
        }
    });
    emit logLine(tr("Running: %1 %2").arg(java, args.join(' ')), MessageLevel::Launcher);
    m_process->start(java, args);
}

void InstallServer::installJar()
{
    auto target = FS::PathCombine(m_instance->gameRoot(), m_plan->targetFile);
    download(
        m_plan->url, target,
        [this] {
            m_instance->setInstalled("jar", m_plan->targetFile);
            emit logLine(tr("Installed %1.").arg(m_plan->targetFile), MessageLevel::Launcher);
            emitSucceeded();
        },
        m_plan->sha1, m_plan->sha256);
}

void InstallServer::installForge()
{
    auto installer = FS::PathCombine(stagingDir(), "installer.jar");
    download(m_plan->url, installer, [this, installer] {
        auto root = m_instance->gameRoot();
        runJava(root, { "-jar", installer, "--installServer", root }, [this] { finishForge(); });
    });
}

void InstallServer::finishForge()
{
    const auto root = m_instance->gameRoot();
    const auto build = m_instance->buildVersion();
    cleanupStaging();
    // the installer leaves its log next to the server
    for (const auto& entry : QDir(root).entryInfoList({ "*installer*.log", "installer.log" }, QDir::Files)) {
        QFile::remove(entry.absoluteFilePath());
    }

#ifdef Q_OS_WIN
    const QString argsFile = "win_args.txt";
#else
    const QString argsFile = "unix_args.txt";
#endif
    // modern Forge/NeoForge: arguments file in the libraries folder
    QDirIterator it(FS::PathCombine(root, "libraries"), { argsFile }, QDir::Files, QDirIterator::Subdirectories);
    QString fallbackArgs;
    while (it.hasNext()) {
        auto path = it.next();
        auto relative = QDir(root).relativeFilePath(path);
        if (relative.contains(build)) {
            m_instance->setInstalled("argfile", relative);
            emit logLine(tr("Installed, using %1.").arg(relative), MessageLevel::Launcher);
            emitSucceeded();
            return;
        }
        fallbackArgs = relative;
    }

    // older versions (and new shim based installers) produce a runnable jar
    QString best;
    int bestScore = -1;
    for (const auto& entry : QDir(root).entryInfoList({ "*.jar" }, QDir::Files)) {
        auto name = entry.fileName();
        auto lower = name.toLower();
        if (lower.contains("installer") || lower.startsWith("minecraft_server") || lower == "server.jar") {
            continue;
        }
        if (!lower.startsWith("forge") && !lower.startsWith("neoforge")) {
            continue;
        }
        int score = 0;
        if (lower.contains("shim")) {
            score += 4;
        }
        if (name.contains(build) || build.contains(name.section('-', 1, -1).section(".jar", 0, 0))) {
            score += 2;
        }
        if (lower.contains("universal")) {
            score += 1;
        }
        if (score > bestScore) {
            bestScore = score;
            best = name;
        }
    }
    if (!best.isEmpty()) {
        m_instance->setInstalled("jar", best);
        emit logLine(tr("Installed, using %1.").arg(best), MessageLevel::Launcher);
        emitSucceeded();
        return;
    }
    if (!fallbackArgs.isEmpty()) {
        m_instance->setInstalled("argfile", fallbackArgs);
        emitSucceeded();
        return;
    }
    emitFailed(tr("The installer finished, but no server file was found."));
}

void InstallServer::installQuilt()
{
    auto installer = FS::PathCombine(stagingDir(), "quilt-installer.jar");
    download(m_plan->url, installer, [this, installer] {
        auto root = m_instance->gameRoot();
        QStringList args{ "-jar", installer, "install", "server", m_instance->gameVersion() };
        if (!m_instance->buildVersion().isEmpty()) {
            args << m_instance->buildVersion();
        }
        args << "--download-server" << "--install-dir=" + root;
        runJava(stagingDir(), args, [this] {
            cleanupStaging();
            if (!QFileInfo::exists(FS::PathCombine(m_instance->gameRoot(), "quilt-server-launch.jar"))) {
                emitFailed(tr("The Quilt installer finished, but quilt-server-launch.jar was not created."));
                return;
            }
            m_instance->setInstalled("jar", "quilt-server-launch.jar");
            emitSucceeded();
        });
    });
}

void InstallServer::installBuildTools()
{
    const bool craftbukkit = m_instance->serverType() == Server::Type::Bukkit;
    const QString finalName = craftbukkit ? "craftbukkit.jar" : "spigot.jar";
    // BuildTools keeps its git checkouts between runs, which makes rebuilding much faster
    const auto buildToolsDir = FS::PathCombine(APPLICATION->dataRoot(), "cache", "buildtools");
    const auto jar = FS::PathCombine(buildToolsDir, "BuildTools.jar");

#ifndef Q_OS_WIN
    // BuildTools downloads its own copy of Git only on Windows
    if (QStandardPaths::findExecutable("git").isEmpty()) {
        emitFailed(tr("Building Spigot and CraftBukkit needs Git, which wasn't found. Install Git (for example through your package "
                      "manager, or on macOS with \"xcode-select --install\") and start the server again."));
        return;
    }
#endif

    emit logLine(tr("Spigot and CraftBukkit can't be downloaded directly; they are compiled locally with SpigotMC BuildTools. "
                    "This takes a few minutes the first time."),
                 MessageLevel::Launcher);
    download(m_plan->url, jar, [this, buildToolsDir, jar, craftbukkit, finalName] {
        QStringList args{ "-jar", jar, "--rev", m_instance->gameVersion(), "--output-dir", m_instance->gameRoot(), "--final-name", finalName,
                          "--nogui" };
        if (craftbukkit) {
            args << "--compile" << "craftbukkit";
        }
        runJava(FS::PathCombine(buildToolsDir, "work"), args, [this, finalName] {
            if (!QFileInfo::exists(FS::PathCombine(m_instance->gameRoot(), finalName))) {
                emitFailed(tr("BuildTools finished, but %1 was not created.").arg(finalName));
                return;
            }
            m_instance->setInstalled("jar", finalName);
            emitSucceeded();
        });
    });
}

void InstallServer::installBedrock()
{
    auto archive = FS::PathCombine(stagingDir(), "bedrock-server.zip");
    download(m_plan->url, archive, [this, archive] {
        auto extracted = FS::PathCombine(stagingDir(), "extracted");
        emit logLine(tr("Extracting the server..."), MessageLevel::Launcher);
        auto task = makeShared<MMCZip::ExtractZipTask>(archive, QDir(extracted));
        connect(task.get(), &Task::succeeded, this, [this, extracted] { finishBedrock(extracted); });
        connect(task.get(), &Task::failed, this, [this](const QString& reason) {
            cleanupStaging();
            emitFailed(tr("Could not extract the server: %1").arg(reason));
        });
        m_task = task;
        task->start();
    });
}

void InstallServer::finishBedrock(const QString& extracted)
{
    // keep the user's configuration when updating
    static const QStringList s_preserve{ "server.properties", "allowlist.json", "permissions.json", "whitelist.json" };
    const auto root = m_instance->gameRoot();
    QDirIterator it(extracted, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        auto source = it.next();
        auto relative = QDir(extracted).relativeFilePath(source);
        auto target = FS::PathCombine(root, relative);
        if (s_preserve.contains(relative) && QFileInfo::exists(target)) {
            continue;
        }
        FS::ensureFilePathExists(target);
        QFile::remove(target);
        if (!QFile::rename(source, target) && !QFile::copy(source, target)) {
            cleanupStaging();
            emitFailed(tr("Could not install %1.").arg(relative));
            return;
        }
    }
    cleanupStaging();
#ifdef Q_OS_WIN
    const QString executable = "bedrock_server.exe";
#else
    const QString executable = "bedrock_server";
    auto exePath = FS::PathCombine(root, executable);
    QFile::setPermissions(exePath, QFile::permissions(exePath) | QFile::ExeOwner | QFile::ExeUser);
#endif
    m_instance->setInstalled("native", executable);
    emit logLine(tr("Installed Bedrock Dedicated Server %1.").arg(m_instance->gameVersion()), MessageLevel::Launcher);
    emitSucceeded();
}

bool InstallServer::abort()
{
    m_aborted = true;
    if (m_process && m_process->state() == LoggedProcess::Running) {
        m_process->kill();
    }
    if (m_task && m_task->isRunning()) {
        m_task->abort();
    }
    cleanupStaging();
    emitAborted();
    return true;
}
