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

#include <QByteArray>
#include <QIcon>
#include <QString>

/// Makes the web panel look like the app: its colors, fonts and icons
namespace Web::Theme {

/// A stylesheet that defines the colors and fonts of the current theme as variables
QByteArray stylesheet();

/// An icon of the icon theme as a PNG, empty if there is none with that name
QByteArray icon(const QString& name, int size);
QByteArray toPng(const QIcon& icon, int size);
QByteArray toPng(const QPixmap& pixmap);

/// The next size icons are made in, so nobody can ask for huge ones
int iconSize(int wanted);

}  // namespace Web::Theme
