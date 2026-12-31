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

#include "ServerLaunch.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#include "Commandline.h"
#include "FileSystem.h"
#include "JavaErrorBox.h"
#include "launch/LaunchTask.h"
#include "logs/TerminalFormatting.h"
#include "server/ServerInstance.h"

ServerLaunch::ServerLaunch(LaunchTask* parent) : LaunchStep(parent), m_instance(parent->instance()), m_process(QStringConverter::Utf8)
{
    connect(&m_process, &LoggedProcess::log, this, &ServerLaunch::onLog);
    connect(&m_process, &LoggedProcess::stateChanged, this, &ServerLaunch::onStateChanged);

    m_stopTimer.setSingleShot(true);
    connect(&m_stopTimer, &QTimer::timeout, this, [this] {
        if (m_process.state() == LoggedProcess::Running) {
            emit logLine(tr("The server did not stop within %1 seconds, killing it.").arg(m_instance->stopTimeoutSeconds()),
                         MessageLevel::Warning);
            m_process.kill();
        }
    });

    m_errorBoxTimer.setInterval(1000);
    connect(&m_errorBoxTimer, &QTimer::timeout, this, &ServerLaunch::checkErrorBox);
}

void ServerLaunch::executeTask()
{
    const auto root = m_instance->gameRoot();
    const auto launchMode = m_instance->settings()->get("LaunchMode").toString();
    const auto launchFile = m_instance->settings()->get("LaunchFile").toString();

    QString program;
    QStringList args;

    if (launchMode == "native") {
        program = FS::PathCombine(root, launchFile);
        if (!QFileInfo::exists(program)) {
            emitFailed(tr("The server executable %1 does not exist. Try reinstalling the server.").arg(program));
            return;
        }
#ifndef Q_OS_WIN
        QFile::setPermissions(program, QFile::permissions(program) | QFile::ExeOwner | QFile::ExeUser);
#endif
    } else {
        program = FS::ResolveExecutable(m_instance->settings()->get("JavaPath").toString());
        if (program.isEmpty()) {
            emitFailed(tr("No Java installation is configured for this server."));
            return;
        }
        args = m_instance->javaArguments();
        if (launchMode == "argfile") {
            // Forge/NeoForge: the installer writes the class path and main class into an arguments file
            args << "@" + QDir::fromNativeSeparators(launchFile);
        } else {
            args << "-jar" << launchFile;
        }
        if (!QFileInfo::exists(FS::PathCombine(root, launchFile))) {
            emitFailed(tr("The server file %1 does not exist. Try reinstalling the server.").arg(launchFile));
            return;
        }
    }
    args << m_instance->serverArguments();

    m_process.setProcessEnvironment(m_instance->createLaunchEnvironment());
    m_process.setWorkingDirectory(root);

    auto wrapperCommandStr = m_instance->getWrapperCommand().trimmed();
    if (!wrapperCommandStr.isEmpty()) {
        auto wrapperArgs = Commandline::splitArgs(m_parent->substituteVariables(wrapperCommandStr));
        auto wrapperCommand = wrapperArgs.takeFirst();
        auto realWrapperCommand = QStandardPaths::findExecutable(wrapperCommand);
        if (realWrapperCommand.isEmpty()) {
            emitFailed(tr("The wrapper command \"%1\" couldn't be found.").arg(wrapperCommand));
            return;
        }
        emit logLine("Wrapper command is:\n  " + wrapperCommandStr + "\n", MessageLevel::Launcher);
        args.prepend(program);
        program = realWrapperCommand;
        args = wrapperArgs + args;
    }

    emit logLine(tr("Starting server:\n  %1 %2\n").arg(program, args.join(' ')), MessageLevel::Launcher);
    m_instance->setServerState(ServerInstance::ServerState::Starting);
    m_process.start(program, args);
}

void ServerLaunch::onLog(const QStringList& lines, MessageLevel level)
{
    // the console shows the colors of the server; everything else looks at the plain text
    QStringList raw;
    QStringList plain;
    raw.reserve(lines.size());
    plain.reserve(lines.size());
    for (auto line : lines) {
        line.remove('\r');
        auto text = TerminalFormatting::strip(line);
        // JLine prompts are prefixed with "> "
        if (text.startsWith("> ")) {
            text = text.mid(2);
            line.remove(line.indexOf("> "), 2);
        }
        raw << line;
        plain << text;
    }
    const auto shown = m_instance->handleServerOutput(plain);
    QStringList visible;
    visible.reserve(raw.size());
    for (qsizetype i = 0; i < raw.size(); i++) {
        if (shown.value(i)) {
            visible << raw[i];
        }
    }
    if (!visible.isEmpty()) {
        emit logLines(visible, level);
    }
}

void ServerLaunch::onStateChanged(LoggedProcess::State state)
{
    switch (state) {
        case LoggedProcess::FailedToStart: {
            m_instance->setServerState(ServerInstance::ServerState::Stopped);
            emitFailed(tr("Could not start the server: %1").arg(m_process.errorString()));
            return;
        }
        case LoggedProcess::Running:
            emit logLine(tr("Server process ID: %1\n").arg(m_process.processId()), MessageLevel::Launcher);
            m_parent->setPid(m_process.processId());
            m_instance->setMinecraftRunning(true);
#ifdef Q_OS_WIN
            m_errorBoxTimer.start();
#endif
            // let profilers attach, if any
            emit readyForLaunch();
            break;
        case LoggedProcess::Aborted:
        case LoggedProcess::Crashed:
        case LoggedProcess::Finished: {
            m_stopTimer.stop();
            m_errorBoxTimer.stop();
            m_parent->setPid(-1);
            m_instance->setMinecraftRunning(false);
            // custom JARs may never print that they finished starting
            const bool neverStarted =
                m_instance->serverState() == ServerInstance::ServerState::Starting && m_instance->serverType() != Server::Type::Custom;
            m_instance->setServerState(ServerInstance::ServerState::Stopped);
            if (m_stopRequested) {
                // a requested stop always counts as a clean shutdown, even if we had to kill the process
                emit logLine(tr("Server stopped."), MessageLevel::Launcher);
                emitSucceeded();
                return;
            }
            if (state == LoggedProcess::Aborted) {
                emitFailed(tr("Server was killed."));
                return;
            }
            if (state == LoggedProcess::Crashed || m_process.exitCode() != 0) {
                emitFailed(tr("Server exited unexpectedly (exit code %1).").arg(m_process.exitCode()));
                return;
            }
            if (neverStarted) {
                // servers often exit "successfully" when they fail to start
                emitFailed(tr("The server stopped before it finished starting."));
                return;
            }
            emitSucceeded();
            return;
        }
        default:
            break;
    }
}

void ServerLaunch::checkErrorBox()
{
    if (m_instance->serverState() != ServerInstance::ServerState::Starting) {
        m_errorBoxTimer.stop();
        return;
    }
    const auto text = Server::takeJavaErrorBox(m_process.processId());
    if (!text.isEmpty()) {
        onLog(text.split('\n', Qt::SkipEmptyParts), MessageLevel::Error);
    }
}

bool ServerLaunch::sendInput(const QString& line)
{
    if (m_process.state() != LoggedProcess::Running) {
        return false;
    }
    auto text = line;
    text.remove('\n').remove('\r');
    m_process.write((text + "\n").toUtf8());
    return true;
}

bool ServerLaunch::requestStop()
{
    if (m_process.state() != LoggedProcess::Running) {
        return false;
    }
    if (m_stopRequested) {
        return true;
    }
    m_stopRequested = true;
    emit logLine(tr("Stopping server..."), MessageLevel::Launcher);
    sendInput(m_instance->stopCommand());
    auto timeout = m_instance->stopTimeoutSeconds();
    if (timeout > 0) {
        m_stopTimer.start(timeout * 1000);
    }
    return true;
}

bool ServerLaunch::abort()
{
    auto state = m_process.state();
    if (state == LoggedProcess::Running || state == LoggedProcess::Starting) {
        m_process.kill();
    } else {
        emitAborted();
    }
    return true;
}
