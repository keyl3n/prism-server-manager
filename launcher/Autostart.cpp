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

#include "Autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>

#include "BuildConfig.h"
#include "FileSystem.h"

namespace Autostart {

namespace {
const QString s_minimizedArgument = "--minimized";

/// the file to start: the AppImage itself rather than the program inside of it
QString programPath()
{
#ifdef Q_OS_LINUX
    auto appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty()) {
        return appImage;
    }
#endif
    return QCoreApplication::applicationFilePath();
}

#if defined(Q_OS_WIN)
QSettings runKey()
{
    return QSettings("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
}
#elif defined(Q_OS_MACOS)
QString agentPath()
{
    return QDir::homePath() + "/Library/LaunchAgents/" + BuildConfig.LAUNCHER_APPID + ".plist";
}
#elif defined(Q_OS_UNIX)
QString desktopEntryPath()
{
    return FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation), "autostart",
                           BuildConfig.LAUNCHER_APPID + ".desktop");
}

/// quotes an argument for the Exec key of a desktop entry
QString desktopQuote(QString argument)
{
    for (const auto& special : { QString("\\"), QString("\""), QString("`"), QString("$") }) {
        argument.replace(special, "\\" + special);
    }
    return "\"" + argument + "\"";
}
#endif
}  // namespace

bool isSupported()
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS) || defined(Q_OS_UNIX)
    return true;
#else
    return false;
#endif
}

State state()
{
    State result;
#if defined(Q_OS_WIN)
    auto command = runKey().value(BuildConfig.LAUNCHER_NAME).toString();
    result.enabled = !command.isEmpty();
    result.minimized = command.contains(s_minimizedArgument);
#elif defined(Q_OS_MACOS)
    QFile file(agentPath());
    if (file.open(QIODevice::ReadOnly)) {
        auto contents = QString::fromUtf8(file.readAll());
        result.enabled = true;
        result.minimized = contents.contains(s_minimizedArgument);
    }
#elif defined(Q_OS_UNIX)
    QFile file(desktopEntryPath());
    if (file.open(QIODevice::ReadOnly)) {
        auto contents = QString::fromUtf8(file.readAll());
        result.enabled = !contents.contains("Hidden=true");
        result.minimized = contents.contains(s_minimizedArgument);
    }
#endif
    return result;
}

bool apply(const State& state, QString* error)
{
    const auto program = programPath();
#if defined(Q_OS_WIN)
    auto key = runKey();
    if (state.enabled) {
        auto command = "\"" + QDir::toNativeSeparators(program) + "\"";
        if (state.minimized) {
            command += " " + s_minimizedArgument;
        }
        key.setValue(BuildConfig.LAUNCHER_NAME, command);
    } else {
        key.remove(BuildConfig.LAUNCHER_NAME);
    }
    key.sync();
    if (key.status() != QSettings::NoError) {
        if (error) {
            *error = QObject::tr("Couldn't change the Run entries in the registry.");
        }
        return false;
    }
    return true;
#elif defined(Q_OS_MACOS)
    const auto path = agentPath();
    if (!state.enabled) {
        return !QFile::exists(path) || QFile::remove(path);
    }
    auto escape = [](QString text) { return text.toHtmlEscaped(); };
    QString arguments = "    <string>" + escape(program) + "</string>\n";
    if (state.minimized) {
        arguments += "    <string>" + s_minimizedArgument + "</string>\n";
    }
    const auto plist = QString(
                           "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                           "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                           "<plist version=\"1.0\">\n<dict>\n"
                           "  <key>Label</key>\n  <string>%1</string>\n"
                           "  <key>ProgramArguments</key>\n  <array>\n%2  </array>\n"
                           "  <key>RunAtLoad</key>\n  <true/>\n"
                           "  <key>ProcessType</key>\n  <string>Interactive</string>\n"
                           "</dict>\n</plist>\n")
                           .arg(escape(BuildConfig.LAUNCHER_APPID), arguments);
    try {
        FS::ensureFilePathExists(path);
        FS::write(path, plist.toUtf8());
    } catch (const FS::FileSystemException& e) {
        if (error) {
            *error = e.cause();
        }
        return false;
    }
    return true;
#elif defined(Q_OS_UNIX)
    const auto path = desktopEntryPath();
    if (!state.enabled) {
        return !QFile::exists(path) || QFile::remove(path);
    }
    auto exec = desktopQuote(program);
    if (state.minimized) {
        exec += " " + s_minimizedArgument;
    }
    const auto entry = QString(
                           "[Desktop Entry]\n"
                           "Type=Application\n"
                           "Name=%1\n"
                           "Exec=%2\n"
                           "Icon=%3\n"
                           "Terminal=false\n"
                           "X-GNOME-Autostart-enabled=true\n")
                           .arg(BuildConfig.LAUNCHER_DISPLAYNAME, exec, BuildConfig.LAUNCHER_APPID);
    try {
        FS::ensureFilePathExists(path);
        FS::write(path, entry.toUtf8());
    } catch (const FS::FileSystemException& e) {
        if (error) {
            *error = e.cause();
        }
        return false;
    }
    return true;
#else
    Q_UNUSED(state)
    Q_UNUSED(program)
    if (error) {
        *error = QObject::tr("Starting at login is not supported on this system.");
    }
    return false;
#endif
}

}  // namespace Autostart
