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

/// Hides what read-only logins must not see: passwords, tokens, webhooks and the addresses of players
namespace Web::Mask {

/// what is shown instead
QString hidden();

/// Whether something with this name holds a secret: "rcon.password", "bot-token", ...
bool isSecretName(const QString& name);

/// A line of the console or a log
QString line(const QString& line);
/// A config file or a whole log
QString text(const QString& text);

}  // namespace Web::Mask
