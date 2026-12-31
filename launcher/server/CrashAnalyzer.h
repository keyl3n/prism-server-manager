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

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include "server/ServerType.h"

/// Finds out in plain words why a server crashed or didn't start, from its console output and crash report
namespace Server {

struct CrashFinding {
    QString title;        //!< "Port 25565 is already in use"
    QString explanation;  //!< what that means
    QString advice;       //!< what to do about it
    QString evidence;     //!< the line it was recognized by
    QString page;         //!< id of the page of the server to fix it on, may be empty
    bool certain = true;  //!< false for problems that may have nothing to do with the crash
};

struct CrashContext {
    Type type = Type::Vanilla;
    QString reason;       //!< why the launch task failed
    QStringList output;   //!< the last lines of the console, without colors
    QString report;       //!< the contents of the crash report, if the server wrote one
    int javaMajor = 0;    //!< the Java version the server ran on, 0 if unknown
    int maxMemoryMiB = 0;
};

/// The most likely cause first. Empty if nothing known was found.
QList<CrashFinding> explainCrash(const CrashContext& context);

/// The newest crash report (or JVM error file) in the server folder that was written after the given time
QString findCrashReport(const QString& gameRoot, const QDateTime& since);

/// A crash or failed start of a server
struct Crash {
    QDateTime time;
    bool duringStart = false;  //!< the server never finished starting
    QString reason;
    QString reportPath;
    QList<CrashFinding> findings;

    /// One line that says what happened: the title of the first certain finding, or the reason
    QString summary() const;
};

}  // namespace Server
