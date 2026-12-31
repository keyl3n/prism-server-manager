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

#include "ServerInstance.h"

#include <QActionGroup>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMenu>
#include <QRegularExpression>
#include <QSaveFile>

#include "Application.h"
#include "Commandline.h"
#include "FileSystem.h"
#include "Json.h"
#include "MMCTime.h"
#include "icons/IconList.h"
#include "java/JavaUtils.h"
#include "launch/LaunchTask.h"
#include "launch/steps/AutoInstallJava.h"
#include "launch/steps/CheckJava.h"
#include "launch/steps/EnsureAvailableMemory.h"
#include "launch/steps/PostLaunchCommand.h"
#include "launch/steps/PreLaunchCommand.h"
#include "launch/steps/PrintInstanceInfo.h"
#include "launch/steps/TextPrint.h"
#include "launch/steps/VerifyJavaInstall.h"
#include "minecraft/WorldList.h"
#include "minecraft/mod/DataPackFolderModel.h"
#include "minecraft/mod/ModFolderModel.h"
#include "server/LuckPerms.h"
#include "server/PlayerHistory.h"
#include "server/ServerBackups.h"
#include "server/ServerMonitor.h"
#include "server/ServerScheduler.h"
#include "server/TabPlugin.h"
#include "server/ServerOutput.h"
#include "server/ServerProperties.h"
#include "server/launch/CheckServerPorts.h"
#include "server/launch/InstallServer.h"
#include "server/launch/ServerLaunch.h"
#include "settings/Setting.h"
#include "tools/BaseProfiler.h"

ServerInstance::ServerInstance(SettingsObject* globalSettings, std::unique_ptr<SettingsObject> settings, const QString& rootDir)
    : BaseInstance(globalSettings, std::move(settings), rootDir)
{
    m_settings->registerSetting("ServerType", "vanilla");
    m_settings->registerSetting("GameVersion", "");
    m_settings->registerSetting("BuildVersion", "");
    m_settings->registerSetting("InstalledSoftware", "");
    m_settings->registerSetting("LaunchMode", "jar");
    m_settings->registerSetting("LaunchFile", "");
    m_settings->registerSetting("RequiredJavaMajor", 0);
    m_settings->registerSetting("ServerArgs", "");
    m_settings->registerSetting("StopCommand", "");
    m_settings->registerSetting("StartWithManager", false);
    m_settings->registerSetting("EulaAccepted", false);
    m_settings->registerSetting("ConsoleHistory", "");

    // backups
    m_settings->registerSetting("BackupFolder", "");
    m_settings->registerSetting("BackupContents", "worlds");
    m_settings->registerSetting("BackupKeep", 10);
    m_settings->registerSetting("BackupAutomatically", false);
    m_settings->registerSetting("BackupInterval", 6);
    m_settings->registerSetting("BackupSkipWhenNobodyPlayed", true);
    m_settings->registerSetting("BackupBeforeUpdate", true);

    // scheduled restarts, backups and commands
    m_settings->registerSetting("ScheduledTasks", "");

    // what the last check for newer plugins or mods found
    m_settings->registerSetting("ContentUpdates", "");
    m_settings->registerSetting("ContentUpdatesChecked", "");
    m_contentUpdates = Server::ContentUpdate::listFromJson(m_settings->get("ContentUpdates").toString());

    m_monitor = new ServerMonitor(this);
    m_backups = std::make_unique<Server::ServerBackups>(this);
    m_scheduler = new Server::ServerScheduler(this);
    m_history = new Server::PlayerHistory(this);
    m_luckPerms = new Server::LuckPerms::Manager(this);
    m_tabPlugin = new Server::TabPlugin::Manager(this);
    connect(m_backups.get(), &Server::ServerBackups::finished, this,
            [this](bool success, const QString& message) { logToConsole(message, success ? MessageLevel::Launcher : MessageLevel::Error); });
    setUpdateAvailable(!m_contentUpdates.isEmpty());
}

ServerInstance::~ServerInstance() = default;

void ServerInstance::loadSpecificSettings()
{
    if (isSpecificSettingsLoaded()) {
        return;
    }

    auto* global = globalSettings();

    // Java
    auto locationOverride = m_settings->registerSetting("OverrideJavaLocation", false);
    auto argsOverride = m_settings->registerSetting("OverrideJavaArgs", false);
    m_settings->registerSetting("AutomaticJava", false);
    if (auto* global_settings = global) {
        m_settings->registerOverride(global_settings->getSetting("JavaPath"), locationOverride);
        m_settings->registerOverride(global_settings->getSetting("JvmArgs"), argsOverride);
        m_settings->registerOverride(global_settings->getSetting("IgnoreJavaCompatibility"), locationOverride);

        // special!
        m_settings->registerPassthrough(global_settings->getSetting("JavaSignature"), locationOverride);
        m_settings->registerPassthrough(global_settings->getSetting("JavaArchitecture"), locationOverride);
        m_settings->registerPassthrough(global_settings->getSetting("JavaRealArchitecture"), locationOverride);
        m_settings->registerPassthrough(global_settings->getSetting("JavaVersion"), locationOverride);
        m_settings->registerPassthrough(global_settings->getSetting("JavaVendor"), locationOverride);

        // Memory
        auto memorySetting = m_settings->registerSetting("OverrideMemory", false);
        m_settings->registerOverride(global_settings->getSetting("MinMemAlloc"), memorySetting);
        m_settings->registerOverride(global_settings->getSetting("MaxMemAlloc"), memorySetting);
        m_settings->registerOverride(global_settings->getSetting("PermGen"), memorySetting);
        m_settings->registerOverride(global_settings->getSetting("LowMemWarning"), memorySetting);

        // Server behaviour
        auto behaviourSetting = m_settings->registerSetting("OverrideServerBehaviour", false);
        m_settings->registerOverride(global_settings->getSetting("AutoRestart"), behaviourSetting);
        m_settings->registerOverride(global_settings->getSetting("AutoRestartDelay"), behaviourSetting);
        m_settings->registerOverride(global_settings->getSetting("StopTimeout"), behaviourSetting);

        auto notificationSetting = m_settings->registerSetting("OverrideNotifications", false);
        for (const auto* id : { "NotifyDesktop", "NotifyDiscord", "DiscordWebhook", "NotifyTpsBelow" }) {
            m_settings->registerOverride(global_settings->getSetting(id), notificationSetting);
        }

        auto envSetting = m_settings->registerSetting("OverrideEnv", false);
        m_settings->registerOverride(global_settings->getSetting("Env"), envSetting);
    }

    qDebug() << "Instance-type specific settings were loaded!";
    setSpecificSettingsLoaded(true);
    updateRuntimeContext();
}

void ServerInstance::populateLaunchMenu(QMenu* menu)
{
    QAction* start = menu->addAction(tr("&Start"));
    start->setShortcut(QKeySequence::Open);
    connect(start, &QAction::triggered, this, [this] { APPLICATION->launch(this); });

    if (!Server::isJava(serverType())) {
        return;
    }

    menu->addSeparator()->setText(tr("Profilers"));

    auto* profilers = new QActionGroup(menu);
    profilers->setExclusive(true);
    connect(profilers, &QActionGroup::triggered, this, [this](QAction* action) {
        settings()->set("Profiler", action->data());
        emit profilerChanged();
    });

    QAction* noProfilerAction = menu->addAction(tr("&No Profiler"));
    noProfilerAction->setData("");
    noProfilerAction->setCheckable(true);
    noProfilerAction->setChecked(true);
    profilers->addAction(noProfilerAction);

    for (auto profiler = APPLICATION->profilers().begin(); profiler != APPLICATION->profilers().end(); profiler++) {
        QAction* profilerAction = menu->addAction(profiler.value()->name());
        profilers->addAction(profilerAction);
        profilerAction->setData(profiler.key());
        profilerAction->setCheckable(true);
        profilerAction->setChecked(settings()->get("Profiler").toString() == profiler.key());

        QString error;
        profilerAction->setEnabled(profiler.value()->check(&error));
    }
}

// --- software -------------------------------------------------------------------------------------------------------------

Server::Type ServerInstance::serverType() const
{
    return Server::fromId(m_settings->get("ServerType").toString());
}

const Server::TypeInfo& ServerInstance::typeInfo() const
{
    return Server::info(serverType());
}

QString ServerInstance::gameVersion() const
{
    return m_settings->get("GameVersion").toString();
}

QString ServerInstance::buildVersion() const
{
    return m_settings->get("BuildVersion").toString();
}

QString ServerInstance::softwareDescription() const
{
    const auto& info = typeInfo();
    auto version = gameVersion();
    auto build = buildVersion();
    if (serverType() == Server::Type::Custom) {
        return tr("Custom JAR (%1)").arg(QFileInfo(m_settings->get("LaunchFile").toString()).fileName());
    }
    if (build.isEmpty()) {
        return QString("%1 %2").arg(info.name, version);
    }
    if (info.builds == Server::BuildKind::Loader) {
        return tr("%1 %2 (loader %3)").arg(info.name, version, build);
    }
    // Forge style builds already contain the Minecraft version
    if (build.startsWith(version + "-")) {
        build = build.mid(version.size() + 1);
    }
    return tr("%1 %2 (build %3)").arg(info.name, version, build);
}

void ServerInstance::setSoftware(Server::Type type, const QString& version, const QString& build)
{
    SettingsObject::Lock lock(m_settings.get());
    m_settings->set("ServerType", Server::toId(type));
    m_settings->set("GameVersion", version);
    m_settings->set("BuildVersion", build);
    if (m_settings->get("ServerArgs").toString().isEmpty() && Server::isJava(type) && !Server::info(type).proxy) {
        m_settings->set("ServerArgs", "nogui");
    }
    // the java requirement depends on the version
    m_settings->reset("RequiredJavaMajor");
    emit propertiesChanged(this);
}

QString ServerInstance::softwareKey() const
{
    return QStringList{ Server::toId(serverType()), gameVersion(), buildVersion() }.join('|');
}

bool ServerInstance::isInstalled() const
{
    if (serverType() == Server::Type::Custom) {
        auto file = m_settings->get("LaunchFile").toString();
        return !file.isEmpty() && QFileInfo::exists(FS::PathCombine(gameRoot(), file));
    }
    if (m_settings->get("InstalledSoftware").toString() != softwareKey()) {
        return false;
    }
    auto file = m_settings->get("LaunchFile").toString();
    return !file.isEmpty() && QFileInfo::exists(FS::PathCombine(gameRoot(), file));
}

void ServerInstance::setInstalled(const QString& launchMode, const QString& launchFile)
{
    SettingsObject::Lock lock(m_settings.get());
    m_settings->set("LaunchMode", launchMode);
    m_settings->set("LaunchFile", launchFile);
    m_settings->set("InstalledSoftware", softwareKey());
    emit propertiesChanged(this);
}

void ServerInstance::invalidateInstall()
{
    m_settings->reset("InstalledSoftware");
    emit propertiesChanged(this);
}

// --- paths ----------------------------------------------------------------------------------------------------------------

QString ServerInstance::gameRoot() const
{
    return FS::PathCombine(instanceRoot(), "server");
}

QString ServerInstance::modsRoot() const
{
    if (typeInfo().content == Server::Content::Plugins) {
        return FS::PathCombine(gameRoot(), "plugins");
    }
    return FS::PathCombine(gameRoot(), "mods");
}

QString ServerInstance::instanceConfigFolder() const
{
    return FS::PathCombine(gameRoot(), "config");
}

QString ServerInstance::serverPropertiesPath() const
{
    return FS::PathCombine(gameRoot(), "server.properties");
}

QString ServerInstance::eulaPath() const
{
    return FS::PathCombine(gameRoot(), "eula.txt");
}

QString ServerInstance::worldDir() const
{
    Server::ServerProperties props;
    props.load(serverPropertiesPath());
    auto defaultName = serverType() == Server::Type::Bedrock ? QString("worlds/Bedrock level") : QString("world");
    auto name = props.value("level-name");
    if (name.isEmpty()) {
        return FS::PathCombine(gameRoot(), defaultName);
    }
    if (serverType() == Server::Type::Bedrock) {
        return FS::PathCombine(gameRoot(), "worlds", name);
    }
    return FS::PathCombine(gameRoot(), name);
}

// --- EULA -----------------------------------------------------------------------------------------------------------------

bool ServerInstance::needsEula() const
{
    // proxies don't run the Minecraft server code, and custom jars may be anything
    return !typeInfo().proxy && serverType() != Server::Type::Custom;
}

bool ServerInstance::eulaAccepted() const
{
    if (serverType() == Server::Type::Bedrock) {
        return m_settings->get("EulaAccepted").toBool();
    }
    QFile file(eulaPath());
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    auto props = Server::ServerProperties::parse(file.readAll());
    return props.boolValue("eula", false);
}

bool ServerInstance::acceptEula()
{
    m_settings->set("EulaAccepted", true);
    if (serverType() == Server::Type::Bedrock) {
        return true;
    }
    if (!FS::ensureFolderPathExists(gameRoot())) {
        return false;
    }
    QSaveFile file(eulaPath());
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write("#By changing the setting below to TRUE you are indicating your agreement to our EULA "
               "(https://aka.ms/MinecraftEULA).\n");
    file.write(QString("#Accepted in %1\n").arg(BuildConfig.LAUNCHER_DISPLAYNAME).toUtf8());
    file.write("eula=true\n");
    return file.commit();
}

// --- network --------------------------------------------------------------------------------------------------------------

int ServerInstance::serverPort() const
{
    const auto& info = typeInfo();
    if (serverType() == Server::Type::Velocity) {
        QFile file(FS::PathCombine(gameRoot(), "velocity.toml"));
        if (file.open(QIODevice::ReadOnly)) {
            static const QRegularExpression s_bind(R"re(^\s*bind\s*=\s*"[^"]*:(\d+)"\s*$)re", QRegularExpression::MultilineOption);
            auto match = s_bind.match(QString::fromUtf8(file.readAll()));
            if (match.hasMatch()) {
                return match.captured(1).toInt();
            }
        }
        return info.defaultPort;
    }
    Server::ServerProperties props;
    props.load(serverPropertiesPath());
    return props.intValue("server-port", info.defaultPort);
}

QList<int> ServerInstance::boundPorts() const
{
    QList<int> ports{ serverPort() };
    if (serverType() == Server::Type::Velocity) {
        return ports;
    }
    Server::ServerProperties props;
    props.load(serverPropertiesPath());
    if (serverType() == Server::Type::Bedrock) {
        ports.append(props.intValue("server-portv6", 19133));
        return ports;
    }
    if (props.boolValue("enable-rcon", false)) {
        ports.append(props.intValue("rcon.port", 25575));
    }
    if (props.boolValue("enable-query", false)) {
        auto query = props.intValue("query.port", 25565);
        if (!ports.contains(query)) {
            ports.append(query);
        }
    }
    return ports;
}

void ServerInstance::setServerPort(int port)
{
    if (serverType() == Server::Type::Velocity) {
        // velocity.toml is created by the proxy on first start; only adjust it if it exists
        auto path = FS::PathCombine(gameRoot(), "velocity.toml");
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return;
        }
        auto text = QString::fromUtf8(file.readAll());
        file.close();
        static const QRegularExpression s_bind(R"re(^(\s*bind\s*=\s*"[^"]*:)(\d+)("\s*)$)re", QRegularExpression::MultilineOption);
        text.replace(s_bind, QString("\\1%1\\3").arg(port));
        FS::write(path, text.toUtf8());
        return;
    }
    Server::ServerProperties props;
    props.load(serverPropertiesPath());
    props.setValue("server-port", QString::number(port));
    if (serverType() != Server::Type::Bedrock) {
        props.setValue("query.port", QString::number(port));
    }
    FS::ensureFolderPathExists(gameRoot());
    props.save(serverPropertiesPath());
}

// --- runtime --------------------------------------------------------------------------------------------------------------

QString ServerInstance::serverStateString() const
{
    switch (m_state) {
        case ServerState::Stopped:
            return tr("Stopped");
        case ServerState::Starting:
            return tr("Starting");
        case ServerState::Running:
            return tr("Running");
        case ServerState::Stopping:
            return tr("Stopping");
    }
    return {};
}

bool ServerInstance::sendCommand(const QString& command)
{
    if (!m_launchProcess || !isRunning()) {
        return false;
    }
    return m_launchProcess->sendInput(command);
}

bool ServerInstance::requestStop()
{
    if (!m_launchProcess || !isRunning()) {
        return false;
    }
    if (m_launchProcess->requestStop()) {
        setServerState(ServerState::Stopping);
        return true;
    }
    // not at the server process yet (installing, checking java...) - just abort
    return m_launchProcess->abort();
}

QString ServerInstance::stopCommand() const
{
    auto command = m_settings->get("StopCommand").toString().trimmed();
    if (!command.isEmpty()) {
        return command;
    }
    return serverType() == Server::Type::Velocity ? "end" : "stop";
}

int ServerInstance::stopTimeoutSeconds() const
{
    return m_settings->get("StopTimeout").toInt();
}

void ServerInstance::setServerState(ServerState state)
{
    if (m_state == state) {
        return;
    }
    m_state = state;
    if (state == ServerState::Stopped || state == ServerState::Starting) {
        setOnlinePlayers({});
    }
    if (state == ServerState::Starting) {
        m_startedAt = QDateTime::currentDateTime();
    }
    if (state == ServerState::Stopped) {
        m_history->serverStopped();
    }
    emit serverStateChanged(state);
    emit propertiesChanged(this);
}

bool ServerInstance::registerAutoRestart()
{
    // give up after 5 crashes within 10 minutes, the server is most likely broken
    constexpr qint64 window = 10 * 60 * 1000;
    constexpr int maxRestarts = 5;
    auto now = QDateTime::currentMSecsSinceEpoch();
    m_autoRestarts.removeIf([now](qint64 time) { return now - time > window; });
    if (m_autoRestarts.size() >= maxRestarts) {
        logToConsole(tr("The server crashed %1 times within 10 minutes, so it isn't restarted automatically anymore.").arg(maxRestarts),
                     MessageLevel::Error);
        emit autoRestartGaveUp();
        return false;
    }
    m_autoRestarts.append(now);
    return true;
}

void ServerInstance::setOnlinePlayers(QStringList players)
{
    if (players == m_onlinePlayers) {
        return;
    }
    m_onlinePlayers = std::move(players);
    emit onlinePlayersChanged(m_onlinePlayers);
}

QList<bool> ServerInstance::handleServerOutput(const QStringList& lines)
{
    // Java: "[12:00:00] [Server thread/INFO]: Done (3.123s)! For help, type "help""
    // Velocity: "[12:00:00 INFO]: Done (1.23s)!"
    // Bedrock: "[2026-01-01 12:00:00:000 INFO] Server started."
    static const QRegularExpression s_ready(R"((\]:? Done \([\d.,]+m?s\)!)|(\] Server started\.))");
    static const QRegularExpression s_stopping(R"((\]: Stopping (the )?server)|(\] Server stop requested\.))");

    QList<bool> shown;
    shown.reserve(lines.size());
    QStringList visible;
    visible.reserve(lines.size());
    auto players = m_onlinePlayers;
    QStringList joined;
    QStringList left;
    for (const auto& line : lines) {
        const bool consumed = m_monitor->consumeLine(line) || m_luckPerms->consumeLine(line);
        shown.append(!consumed);
        if (consumed) {
            continue;
        }
        m_tabPlugin->consumeLine(line);
        visible.append(line);
        if (m_state == ServerState::Starting && s_ready.match(line).hasMatch()) {
            m_startedUp = true;
            setServerState(ServerState::Running);
            continue;
        }
        if (m_state != ServerState::Stopping && s_stopping.match(line).hasMatch()) {
            setServerState(ServerState::Stopping);
            continue;
        }
        auto event = Server::Output::parsePlayerEvent(line);
        if (!event) {
            continue;
        }
        if (event->kind == Server::Output::PlayerEvent::Kind::Joined) {
            if (!players.contains(event->name)) {
                players.append(event->name);
                joined.append(event->name);
            }
            m_history->playerJoined(event->name, event->ip);
        } else {
            if (players.removeAll(event->name) > 0) {
                left.append(event->name);
            }
            m_history->playerLeft(event->name);
        }
    }
    m_recentOutput.append(visible);
    constexpr qsizetype maxRecentOutput = 1500;
    if (m_recentOutput.size() > maxRecentOutput) {
        m_recentOutput.remove(0, m_recentOutput.size() - maxRecentOutput);
    }
    setOnlinePlayers(players);
    for (const auto& name : joined) {
        emit playerJoined(name);
    }
    for (const auto& name : left) {
        emit playerLeft(name);
    }
    if (!visible.isEmpty()) {
        emit serverOutput(visible);
    }
    return shown;
}

void ServerInstance::launchFailed(const QString& reason)
{
    // a server that was stopped, killed or aborted on purpose didn't crash
    if (m_stopRequested) {
        setCrashed(false);
        return;
    }
    Server::Crash crash;
    crash.time = QDateTime::currentDateTime();
    crash.duringStart = !m_startedUp;
    crash.reason = reason;
    crash.reportPath = Server::findCrashReport(gameRoot(), m_launchTime);

    Server::CrashContext context;
    context.type = serverType();
    context.reason = reason;
    context.output = m_recentOutput;
    if (Server::isJava(serverType())) {
        context.javaMajor = getJavaVersion().major();
        context.maxMemoryMiB = settings()->get("MaxMemAlloc").toInt();
    }
    if (!crash.reportPath.isEmpty()) {
        QFile file(crash.reportPath);
        if (file.open(QIODevice::ReadOnly)) {
            context.report = QString::fromUtf8(file.read(512 * 1024));
        }
    }
    crash.findings = Server::explainCrash(context);

    for (const auto& finding : crash.findings) {
        if (!finding.certain) {
            continue;
        }
        logToConsole(tr("Why it stopped: %1").arg(finding.title), MessageLevel::Launcher);
        logToConsole("  " + finding.explanation, MessageLevel::Launcher);
        if (!finding.advice.isEmpty()) {
            logToConsole("  " + finding.advice, MessageLevel::Launcher);
        }
    }
    m_lastCrash = std::move(crash);
    emit lastCrashChanged();
    emit crashed();
}

void ServerInstance::logToConsole(const QString& message, MessageLevel level)
{
    if (m_launchProcess) {
        m_launchProcess->getLogModel()->append(level, message);
    }
}

// --- java -----------------------------------------------------------------------------------------------------------------

JavaVersion ServerInstance::getJavaVersion()
{
    return JavaVersion(settings()->get("JavaVersion").toString());
}

int ServerInstance::requiredJavaMajor() const
{
    return m_settings->get("RequiredJavaMajor").toInt();
}

QList<int> ServerInstance::compatibleJavaMajors() const
{
    int required = requiredJavaMajor();
    if (required <= 0) {
        return {};
    }
    // Old Forge versions only run on Java 8. Everything else generally runs fine on newer LTS releases.
    if (required == 8) {
        return { 8 };
    }
    QList<int> majors{ required };
    for (int lts : { 17, 21, 25 }) {
        if (lts > required) {
            majors.append(lts);
        }
    }
    return majors;
}

QStringList ServerInstance::extraArguments()
{
    return BaseInstance::extraArguments();
}

QStringList ServerInstance::javaArguments()
{
    QStringList args;

    // custom args go first. we want to override them if we have our own here.
    args.append(extraArguments());

    int min = settings()->get("MinMemAlloc").toInt();
    int max = settings()->get("MaxMemAlloc").toInt();
    if (min < max) {
        args << QString("-Xms%1m").arg(min);
        args << QString("-Xmx%1m").arg(max);
    } else {
        args << QString("-Xms%1m").arg(max);
        args << QString("-Xmx%1m").arg(min);
    }

    JavaVersion javaVersion = getJavaVersion();
    if (javaVersion.requiresPermGen()) {
        auto permgen = settings()->get("PermGen").toInt();
        if (permgen != 64) {
            args << QString("-XX:PermSize=%1m").arg(permgen);
        }
    }

    // read the console output reliably, whatever the system code page is
    args << "-Dfile.encoding=UTF-8" << "-Dstdout.encoding=UTF-8" << "-Dstderr.encoding=UTF-8";
    // we are not a terminal: no JLine console, but colors, which the console shows
    args << "-Dterminal.jline=false" << "-Dterminal.ansi=true";
    return args;
}

QStringList ServerInstance::serverArguments() const
{
    return Commandline::splitArgs(m_settings->get("ServerArgs").toString());
}

// --- content --------------------------------------------------------------------------------------------------------------

QString ServerInstance::minecraftVersion() const
{
    switch (serverType()) {
        case Server::Type::Velocity:
        case Server::Type::Bedrock:
        case Server::Type::Custom:
            return {};
        default:
            return gameVersion();
    }
}

QList<ModPlatform::ModLoaderType> ServerInstance::modLoadersList() const
{
    switch (serverType()) {
        case Server::Type::Fabric:
            return { ModPlatform::Fabric };
        case Server::Type::Quilt:
            return { ModPlatform::Quilt, ModPlatform::Fabric };
        case Server::Type::Forge:
            return { ModPlatform::Forge };
        case Server::Type::NeoForge:
            return { ModPlatform::NeoForge };
        // plugin servers also run the plugins of the platforms they are forked from
        case Server::Type::Bukkit:
            return { ModPlatform::Bukkit };
        case Server::Type::Spigot:
            return { ModPlatform::Spigot, ModPlatform::Bukkit };
        case Server::Type::Paper:
            return { ModPlatform::Paper, ModPlatform::Spigot, ModPlatform::Bukkit };
        case Server::Type::Purpur:
            return { ModPlatform::Purpur, ModPlatform::Paper, ModPlatform::Spigot, ModPlatform::Bukkit };
        case Server::Type::Folia:
            return { ModPlatform::Folia };
        case Server::Type::Velocity:
            return { ModPlatform::Velocity };
        default:
            return {};
    }
}

std::optional<ModPlatform::ModLoaderTypes> ServerInstance::supportedModLoaders() const
{
    auto loaders = modLoadersList();
    if (loaders.isEmpty()) {
        return std::nullopt;
    }
    ModPlatform::ModLoaderTypes result;
    for (auto loader : loaders) {
        result |= loader;
    }
    return result;
}

ModFolderModel* ServerInstance::contentList()
{
    if (typeInfo().content == Server::Content::None) {
        return nullptr;
    }
    if (!m_contentList) {
        bool isIndexed = !APPLICATION->settings()->get("ModMetadataDisabled").toBool();
        m_contentList.reset(new ModFolderModel(modsRoot(), this, isIndexed, true));
        if (typeInfo().content == Server::Content::Plugins) {
            // plugins keep their configs and data in folders next to their jars, e.g. plugins/LuckPerms/, and those aren't plugins
            m_contentList->setListsDirectories(false);
        }
        connect(m_contentList.get(), &ResourceFolderModel::updateFinished, this, &ServerInstance::pruneContentUpdates);
    }
    return m_contentList.get();
}

QList<ResourceFolderModel*> ServerInstance::resourceLists()
{
    QList<ResourceFolderModel*> lists;
    if (auto* content = contentList()) {
        lists.append(content);
    }
    if (auto* dataPacks = dataPackList()) {
        lists.append(dataPacks);
    }
    return lists;
}

void ServerInstance::setContentUpdates(const QList<Server::ContentUpdate>& updates)
{
    m_contentUpdates = updates;
    {
        SettingsObject::Lock lock(m_settings.get());
        m_settings->set("ContentUpdates", updates.isEmpty() ? QString() : Server::ContentUpdate::listToJson(updates));
        m_settings->set("ContentUpdatesChecked", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    }
    setUpdateAvailable(!updates.isEmpty());
    emit contentUpdatesChanged();
}

void ServerInstance::pruneContentUpdates()
{
    const auto checked = contentUpdatesChecked();
    const auto old = m_contentUpdates.size();
    m_contentUpdates.removeIf([this, &checked](const Server::ContentUpdate& update) {
        // it may have been enabled or disabled since then
        auto name = update.file;
        if (name.endsWith(".disabled")) {
            name.chop(9);
        }
        QFileInfo file(FS::PathCombine(modsRoot(), name));
        if (!file.isFile()) {
            file.setFile(FS::PathCombine(modsRoot(), name + ".disabled"));
        }
        return !file.isFile() || file.lastModified() > checked;
    });
    if (m_contentUpdates.size() == old) {
        return;
    }
    m_settings->set("ContentUpdates", m_contentUpdates.isEmpty() ? QString() : Server::ContentUpdate::listToJson(m_contentUpdates));
    setUpdateAvailable(!m_contentUpdates.isEmpty());
    emit contentUpdatesChanged();
}

QDateTime ServerInstance::contentUpdatesChecked() const
{
    return QDateTime::fromString(m_settings->get("ContentUpdatesChecked").toString(), Qt::ISODate);
}

DataPackFolderModel* ServerInstance::dataPackList()
{
    if (!Server::isJava(serverType()) || typeInfo().proxy) {
        return nullptr;
    }
    if (!m_dataPackList) {
        bool isIndexed = !APPLICATION->settings()->get("ModMetadataDisabled").toBool();
        m_dataPackList.reset(new DataPackFolderModel(FS::PathCombine(worldDir(), "datapacks"), this, isIndexed, false));
    }
    return m_dataPackList.get();
}

WorldList* ServerInstance::worldList()
{
    if (typeInfo().proxy) {
        return nullptr;
    }
    if (!m_worldList) {
        auto dir = serverType() == Server::Type::Bedrock ? FS::PathCombine(gameRoot(), "worlds") : gameRoot();
        m_worldList.reset(new WorldList(dir, this));
    }
    return m_worldList.get();
}

// --- launching ------------------------------------------------------------------------------------------------------------

LaunchTask* ServerInstance::createLaunchTask()
{
    updateRuntimeContext();
    auto process = LaunchTask::create(this);
    auto* pptr = process.get();

    m_recentOutput.clear();
    m_startedUp = false;
    m_launchTime = QDateTime::currentDateTime();
    if (m_lastCrash) {
        m_lastCrash.reset();
        emit lastCrashChanged();
    }
    connect(pptr, &Task::failed, this, &ServerInstance::launchFailed);

    APPLICATION->icons()->saveIcon(iconKey(), FS::PathCombine(instanceRoot(), "icon.png"), "PNG");
    FS::ensureFolderPathExists(gameRoot());

    process->appendStep(makeShared<TextPrint>(pptr, "Server folder is:\n  " + gameRoot() + "\n", MessageLevel::Launcher));

    // make sure no other server (or program) holds our ports
    process->appendStep(makeShared<CheckServerPorts>(pptr));

    // find out what to install and which java is needed
    auto plan = std::make_shared<Server::InstallPlan>();
    process->appendStep(makeShared<ResolveServerInstall>(pptr, plan));

    if (Server::isJava(serverType())) {
        process->appendStep(makeShared<AutoInstallJava>(pptr));
        process->appendStep(makeShared<CheckJava>(pptr));
        process->appendStep(makeShared<VerifyJavaInstall>(pptr));
    }

    process->appendStep(makeShared<InstallServer>(pptr, plan));

    if (Server::isJava(serverType())) {
        process->appendStep(makeShared<EnsureAvailableMemory>(pptr, this));
    }

    process->appendStep(makeShared<PrintInstanceInfo>(pptr));

    if (!getPreLaunchCommand().isEmpty()) {
        auto step = makeShared<PreLaunchCommand>(pptr);
        step->setWorkingDirectory(gameRoot());
        process->appendStep(step);
    }

    process->appendStep(makeShared<ServerLaunch>(pptr));

    if (!getPostExitCommand().isEmpty()) {
        auto step = makeShared<PostLaunchCommand>(pptr);
        step->setWorkingDirectory(gameRoot());
        process->appendStep(step);
    }

    m_launchProcess = std::move(process);
    emit launchTaskChanged(m_launchProcess.get());
    return m_launchProcess.get();
}

QStringList ServerInstance::verboseDescription()
{
    QStringList out;
    out << "Server:" << "  " + softwareDescription() << "";
    out << "Server folder:" << "  " + gameRoot() << "";
    out << "Ports:";
    for (auto port : boundPorts()) {
        out << "  " + QString::number(port);
    }
    out << "";

    if (Server::isJava(serverType())) {
        out << "Java path:" << "  " + settings()->get("JavaPath").toString() << "";
        out << "Java arguments:" << "  " + javaArguments().join(' ') << "";
    }
    auto serverArgs = serverArguments();
    if (!serverArgs.isEmpty()) {
        out << "Server arguments:" << "  " + serverArgs.join(' ') << "";
    }

    auto* mods = contentList();
    if (mods) {
        mods->update();
        QStringList enabled;
        QStringList disabled;
        for (auto* mod : mods->allMods()) {
            (mod->enabled() ? enabled : disabled) << mod->fileinfo().completeBaseName();
        }
        out << (typeInfo().content == Server::Content::Plugins ? "Plugins:" : "Mods:");
        for (const auto& name : enabled) {
            out << "  [✔] " + name;
        }
        for (const auto& name : disabled) {
            out << "  [✘] " + name;
        }
        out << "";
    }
    return out;
}

QMap<QString, QString> ServerInstance::getVariables()
{
    QMap<QString, QString> out;
    out.insert("INST_NAME", name());
    out.insert("INST_ID", id());
    out.insert("INST_DIR", QDir::toNativeSeparators(QDir(instanceRoot()).absolutePath()));
    out.insert("INST_MC_DIR", QDir::toNativeSeparators(QDir(gameRoot()).absolutePath()));
    out.insert("INST_SERVER_DIR", QDir::toNativeSeparators(QDir(gameRoot()).absolutePath()));
    out.insert("INST_SERVER_TYPE", Server::toId(serverType()));
    out.insert("INST_SERVER_VERSION", gameVersion());
    out.insert("INST_SERVER_PORT", QString::number(serverPort()));
    out.insert("INST_JAVA", QDir::toNativeSeparators(QDir(settings()->get("JavaPath").toString()).absolutePath()));
    out.insert("INST_JAVA_ARGS", javaArguments().join(' '));
    return out;
}

QProcessEnvironment ServerInstance::createEnvironment()
{
    QProcessEnvironment env = CleanEnviroment();

    auto variables = getVariables();
    for (auto it = variables.begin(); it != variables.end(); ++it) {
        env.insert(it.key(), it.value());
    }

    auto envMap = Json::toMap(settings()->get("Env").toString());
    for (auto iter = envMap.begin(); iter != envMap.end(); iter++) {
        env.insert(iter.key(), iter.value().toString());
    }
    return env;
}

QProcessEnvironment ServerInstance::createLaunchEnvironment()
{
    auto env = createEnvironment();
    // the console shows exact colors, so the server software doesn't have to round them to the 16 basic ones
    if (!env.contains("COLORTERM")) {
        env.insert("COLORTERM", "truecolor");
    }
#ifdef Q_OS_LINUX
    if (serverType() == Server::Type::Bedrock) {
        // the dedicated server ships its own shared libraries next to the executable
        auto libraryPath = env.value("LD_LIBRARY_PATH");
        env.insert("LD_LIBRARY_PATH", libraryPath.isEmpty() ? QString(".") : QString(".:") + libraryPath);
    }
#endif
    return env;
}

QStringList ServerInstance::getLogFileSearchPaths()
{
    return { FS::PathCombine(gameRoot(), "logs"), FS::PathCombine(gameRoot(), "crash-reports"), gameRoot() };
}

QString ServerInstance::getStatusbarDescription()
{
    QStringList parts;
    parts << softwareDescription();
    if (isRunning()) {
        parts << serverStateString();
        if (m_state == ServerState::Running) {
            parts << tr("%n player(s) online", "", m_onlinePlayers.size());
        }
        if (m_monitor->cpuPercent() >= 0) {
            parts << tr("CPU %1 %").arg(QLocale().toString(m_monitor->cpuPercent(), 'f', 0));
        }
        if (m_monitor->memoryBytes() >= 0) {
            parts << tr("%1 RAM").arg(QLocale().formattedDataSize(m_monitor->memoryBytes(), 1, QLocale::DataSizeTraditionalFormat));
        }
        if (m_monitor->hasTps()) {
            parts << tr("%1 TPS").arg(QLocale().toString(m_monitor->tps(), 'f', 1));
        }
    }
    parts << tr("port %1").arg(serverPort());
    if (lastLaunch() > 0 && m_settings->get("ShowGameTime").toBool()) {
        parts << tr("last started %1").arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(lastLaunch()), QLocale::ShortFormat));
        if (totalTimePlayed() > 0) {
            parts << tr("total uptime %1")
                         .arg(Time::prettifyDuration(totalTimePlayed(), APPLICATION->settings()->get("ShowGameTimeWithoutDays").toBool()));
        }
    }
    if (m_lastCrash) {
        parts << tr("crashed: %1").arg(m_lastCrash->summary());
    } else if (hasCrashed()) {
        parts << tr("crashed");
    }
    if (!m_contentUpdates.isEmpty()) {
        parts << (typeInfo().content == Server::Content::Plugins ? tr("%n plugin update(s)", "", static_cast<int>(m_contentUpdates.size()))
                                                                 : tr("%n mod update(s)", "", static_cast<int>(m_contentUpdates.size())));
    }
    return parts.join(", ");
}
