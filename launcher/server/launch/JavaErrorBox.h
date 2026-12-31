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

#include <QString>

namespace Server {

/// Closes the message box that a Java process shows when it can't start, and returns what it said. Empty if there is none.
///
/// On Windows, javaw.exe (the Java without a console window) reports things like a wrong JVM argument in a message box, and doesn't exit
/// before somebody closes it. The box is on the screen of the PC, where nobody may be looking.
QString takeJavaErrorBox(qint64 pid);

}  // namespace Server
