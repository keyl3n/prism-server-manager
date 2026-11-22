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

/**
 * Starting the program when the user logs in: a Run registry value on Windows, an autostart
 * desktop entry on Linux and a launch agent on macOS.
 */
namespace Autostart {

struct State {
    bool enabled = false;
    bool minimized = false;
};

bool isSupported();
State state();
/// Adds or removes the login item. Returns false and sets error if that failed.
bool apply(const State& state, QString* error = nullptr);

}  // namespace Autostart
