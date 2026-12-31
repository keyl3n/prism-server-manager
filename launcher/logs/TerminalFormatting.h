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

#include <QColor>
#include <QList>
#include <QString>
#include <optional>

/**
 * The colors and styles servers put into their console output: ANSI escape codes (what Paper, Forge,
 * Velocity and most tools print) and Minecraft's § formatting codes (what some plugins print directly).
 */
namespace TerminalFormatting {

/// A color: one of the 16 colors of the terminal palette, or an exact color
struct Color {
    int index = -1;  //!< 0-15 for the palette (8-15 are the bright variants), -1 for rgb
    QColor rgb;

    bool isPalette() const { return index >= 0; }
    bool operator==(const Color& other) const { return index == other.index && rgb == other.rgb; }
};

struct Style {
    std::optional<Color> foreground;
    std::optional<Color> background;
    bool bold = false;
    bool faint = false;
    bool italic = false;
    bool underline = false;
    bool strikeOut = false;
    bool inverse = false;

    bool operator==(const Style& other) const = default;
};

struct Span {
    QString text;
    Style style;
};

/// true if the line has escape or § codes in it
bool hasCodes(const QString& line);
/// Splits a line into runs of text with the style they are shown in. Codes that aren't styles are dropped.
QList<Span> parse(const QString& line);
/// The text of a line without any codes
QString strip(const QString& line);

/// The colors of the 256 color palette above the 16 basic ones (16-231 a color cube, 232-255 grays)
QColor extendedColor(int index);

/// The colors a style is shown with
struct Look {
    QColor foreground;
    std::optional<QColor> background;  //!< only if it differs from the one of the line
    bool bold = false;
};

/// How a style looks in a line with these colors. Colors that couldn't be read on their background are made lighter or darker.
/// The paper is the background of the whole console, which decides between the palettes for dark and light themes.
Look look(const Style& style, const QColor& text, const QColor& surface, const QColor& paper);

}  // namespace TerminalFormatting
