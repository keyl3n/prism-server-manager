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

#include <QProcessEnvironment>
#include <QStringList>
#include <memory>
#include <optional>

#include "BaseInstance.h"
#include "MessageLevel.h"
#include "java/JavaVersion.h"
#include "modplatform/ModIndex.h"
#include "server/ContentUpdates.h"
#include "server/CrashAnalyzer.h"
#include "server/ServerType.h"

class DataPackFolderModel;
class ModFolderModel;
class ResourceFolderModel;
class ServerMonitor;
class WorldList;

namespace Server {
namespace LuckPerms {
class Manager;
}
namespace TabPlugin {
class Manager;
}
class PlayerHistory;
class ServerBackups;
class ServerScheduler;
}

/**
 * A Minecraft server managed by the launcher.
 *
 * The instance folder contains instance.cfg and a "server" folder that is the working directory of the
 * server process. The server software is installed into that folder on first start (see InstallServer).
 */
class ServerInstance : public BaseInstance {
    Q_OBJECT
   public:
    enum class ServerState : std::uint8_t {
        Stopped,   //!< not running
        Starting,  //!< launch steps or server start-up in progress
        Running,   //!< server reported that it finished starting
        Stopping,  //!< a graceful stop was requested
    };
    Q_ENUM(ServerState)

    ServerInstance(SettingsObject* globalSettings, std::unique_ptr<SettingsObject> settings, const QString& rootDir);
    ~ServerInstance() override;

    void saveNow() override {}
    void loadSpecificSettings() override;
    QSet<QString> traits() const override { return {}; }
    QString typeName() const override { return "Server"; }
    bool canEdit() const override { return true; }
    bool canExport() const override { return true; }
    void populateLaunchMenu(QMenu* menu) override;

    // --- server software ---
    Server::Type serverType() const;
    const Server::TypeInfo& typeInfo() const;
    /// Minecraft version (or Velocity/Bedrock version, see TypeInfo::versionLabel)
    QString gameVersion() const;
    /// Loader version or build, empty if the software has none
    QString buildVersion() const;
    /// "Paper 1.21.4 (build 232)"
    QString softwareDescription() const;
    /// Change the software. The new software is installed on the next start.
    void setSoftware(Server::Type type, const QString& version, const QString& build);
    /// Identifies the configured software; compared against the installed one
    QString softwareKey() const;
    bool isInstalled() const;
    void setInstalled(const QString& launchMode, const QString& launchFile);
    /// Forces a reinstall on the next start
    void invalidateInstall();

    // --- paths ---
    QString gameRoot() const override;
    QString modsRoot() const override;
    QString instanceConfigFolder() const override;
    QString serverPropertiesPath() const;
    QString eulaPath() const;
    QString worldDir() const;

    // --- EULA ---
    bool needsEula() const;
    bool eulaAccepted() const;
    bool acceptEula();

    // --- network ---
    /// The main port players connect to
    int serverPort() const;
    /// Every port the server will try to bind when started
    QList<int> boundPorts() const;
    void setServerPort(int port);

    // --- runtime ---
    ServerState serverState() const { return m_state; }
    QString serverStateString() const;
    /// when the server was last started, invalid if it never was
    QDateTime startedAt() const { return m_startedAt; }
    /// CPU, memory and TPS of the running server
    ServerMonitor* monitor() const { return m_monitor; }
    Server::ServerBackups* backups() const { return m_backups.get(); }
    Server::ServerScheduler* scheduler() const { return m_scheduler; }
    /// when players were first and last seen, and from where
    Server::PlayerHistory* playerHistory() const { return m_history; }
    /// groups, users and tracks of the LuckPerms plugin, if it is installed
    Server::LuckPerms::Manager* luckPerms() const { return m_luckPerms; }
    /// the files and commands of the TAB plugin, if it is installed
    Server::TabPlugin::Manager* tabPlugin() const { return m_tabPlugin; }
    /// Shows a message of the manager in the console of the server (if it was started)
    void logToConsole(const QString& message, MessageLevel level = MessageLevel::Launcher);
    QStringList onlinePlayers() const { return m_onlinePlayers; }
    /// Sends a console command to the running server. Returns false if the server isn't running.
    bool sendCommand(const QString& command);
    /// Asks the server to shut down gracefully (it is killed after the stop timeout).
    bool requestStop();
    QString stopCommand() const;
    int stopTimeoutSeconds() const;
    void setServerState(ServerState state);
    /// Set when the user asked the server to stop or killed it, so it isn't restarted automatically
    void setStopRequested(bool requested) { m_stopRequested = requested; }
    bool stopRequested() const { return m_stopRequested; }
    /// Records an automatic restart. Returns false if the server crashed too often recently.
    bool registerAutoRestart();
    /// Why the server crashed or didn't start the last time. nullptr if it didn't, or was started again since.
    const Server::Crash* lastCrash() const { return m_lastCrash ? &*m_lastCrash : nullptr; }
    /// Fed with the console output of the server process (as plain text) to track start-up and players.
    /// Returns which of the lines to show in the console: answers to our own queries are left out.
    QList<bool> handleServerOutput(const QStringList& lines);

    // --- java ---
    JavaVersion getJavaVersion();
    int requiredJavaMajor() const;
    QList<int> compatibleJavaMajors() const;
    QStringList javaArguments();
    QStringList extraArguments() override;
    QStringList serverArguments() const;

    // --- content ---
    /// Minecraft version the server runs, empty if not applicable (proxies, Bedrock, custom JARs)
    QString minecraftVersion() const;
    /// Mod loaders whose mods this server can load, nullopt if it can't load mods
    std::optional<ModPlatform::ModLoaderTypes> supportedModLoaders() const;
    QList<ModPlatform::ModLoaderType> modLoadersList() const;
    ModFolderModel* contentList();
    /// every folder model with mod/plugin/data pack metadata (used for dependency resolution)
    QList<ResourceFolderModel*> resourceLists();
    DataPackFolderModel* dataPackList();
    WorldList* worldList();
    /// the newer versions of plugins or mods the last check found (see Server::UpdateChecker)
    const QList<Server::ContentUpdate>& contentUpdates() const { return m_contentUpdates; }
    /// Forgets the updates that were installed since the check, or whose plugin is gone
    void pruneContentUpdates();
    void setContentUpdates(const QList<Server::ContentUpdate>& updates);
    /// when the last check for updates finished, invalid if there was none
    QDateTime contentUpdatesChecked() const;

    // --- BaseInstance ---
    QList<Task::Ptr> createUpdateTask() override { return {}; }
    LaunchTask* createLaunchTask() override;
    QStringList verboseDescription() override;
    QProcessEnvironment createEnvironment() override;
    QProcessEnvironment createLaunchEnvironment() override;
    QStringList getLogFileSearchPaths() override;
    QString getStatusbarDescription() override;
    QMap<QString, QString> getVariables() override;

   signals:
    void serverStateChanged(ServerInstance::ServerState state);
    void onlinePlayersChanged(const QStringList& players);
    /// lines the server printed to its console
    void serverOutput(const QStringList& lines);
    void playerJoined(const QString& name);
    void playerLeft(const QString& name);
    /// the server crashed or couldn't be started, see lastCrash()
    void crashed();
    /// lastCrash() was set or cleared
    void lastCrashChanged();
    /// the server crashed too often in a short time to be restarted automatically once more
    void autoRestartGaveUp();
    void contentUpdatesChanged();
    /// Somebody changed the settings, properties or notes from the web panel, so pages that show them have to read them again
    void settingsReplaced();

   private:
    void setOnlinePlayers(QStringList players);
    void launchFailed(const QString& reason);

    ServerState m_state = ServerState::Stopped;
    QDateTime m_startedAt;
    ServerMonitor* m_monitor = nullptr;
    Server::ServerScheduler* m_scheduler = nullptr;
    Server::PlayerHistory* m_history = nullptr;
    Server::LuckPerms::Manager* m_luckPerms = nullptr;
    Server::TabPlugin::Manager* m_tabPlugin = nullptr;
    bool m_stopRequested = false;
    QList<qint64> m_autoRestarts;
    QStringList m_onlinePlayers;
    /// the last lines of the console, to find out why the server crashed
    QStringList m_recentOutput;
    /// the server finished starting since it was launched
    bool m_startedUp = false;
    QDateTime m_launchTime;
    std::optional<Server::Crash> m_lastCrash;
    QList<Server::ContentUpdate> m_contentUpdates;
    std::unique_ptr<ModFolderModel> m_contentList;
    std::unique_ptr<DataPackFolderModel> m_dataPackList;
    std::unique_ptr<WorldList> m_worldList;
    // destroyed before BaseInstance, so a running backup can still turn saving back on
    std::unique_ptr<Server::ServerBackups> m_backups;
};
