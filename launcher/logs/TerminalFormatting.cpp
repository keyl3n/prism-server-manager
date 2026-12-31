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

#include "TerminalFormatting.h"

#include <QStringList>
#include <cmath>
#include <utility>

namespace TerminalFormatting {

namespace {
const QChar s_escape(0x1b);
const QChar s_section(0x00a7);
const QChar s_bell(0x07);

// Minecraft's text colors, §0 to §f
const QColor s_minecraftColors[16] = {
    QColor(0x00, 0x00, 0x00), QColor(0x00, 0x00, 0xAA), QColor(0x00, 0xAA, 0x00), QColor(0x00, 0xAA, 0xAA),
    QColor(0xAA, 0x00, 0x00), QColor(0xAA, 0x00, 0xAA), QColor(0xFF, 0xAA, 0x00), QColor(0xAA, 0xAA, 0xAA),
    QColor(0x55, 0x55, 0x55), QColor(0x55, 0x55, 0xFF), QColor(0x55, 0xFF, 0x55), QColor(0x55, 0xFF, 0xFF),
    QColor(0xFF, 0x55, 0x55), QColor(0xFF, 0x55, 0xFF), QColor(0xFF, 0xFF, 0x55), QColor(0xFF, 0xFF, 0xFF),
};

int hexValue(QChar c)
{
    const auto lower = c.toLower().unicode();
    if (lower >= '0' && lower <= '9') {
        return lower - '0';
    }
    if (lower >= 'a' && lower <= 'f') {
        return lower - 'a' + 10;
    }
    return -1;
}

Color paletteOrExtended(int index)
{
    if (index >= 0 && index < 16) {
        return Color{ index, {} };
    }
    return Color{ -1, extendedColor(index) };
}

/// The color of 38/48 parameters: "5;n" (256 colors) or "2;r;g;b" (true color). Advances k past what it used.
std::optional<Color> extendedParameter(const QStringList& parameters, qsizetype& k)
{
    if (k + 1 >= parameters.size()) {
        return std::nullopt;
    }
    const auto kind = parameters[k + 1].toInt();
    if (kind == 5 && k + 2 < parameters.size()) {
        auto color = paletteOrExtended(parameters[k + 2].toInt());
        k += 2;
        return color;
    }
    if (kind == 2 && k + 4 < parameters.size()) {
        QColor rgb(qBound(0, parameters[k + 2].toInt(), 255), qBound(0, parameters[k + 3].toInt(), 255), qBound(0, parameters[k + 4].toInt(), 255));
        k += 4;
        return Color{ -1, rgb };
    }
    return std::nullopt;
}

/// The same with colon separated sub-parameters: "38:5:n", "38:2:r:g:b" or "38:2:colorspace:r:g:b"
std::optional<Color> colonParameter(const QStringList& sub)
{
    const auto kind = sub.value(1).toInt();
    if (kind == 5 && sub.size() >= 3) {
        return paletteOrExtended(sub[2].toInt());
    }
    if (kind == 2 && sub.size() >= 5) {
        const qsizetype first = sub.size() >= 6 ? 3 : 2;
        return Color{ -1, QColor(qBound(0, sub[first].toInt(), 255), qBound(0, sub[first + 1].toInt(), 255),
                                 qBound(0, sub[first + 2].toInt(), 255)) };
    }
    return std::nullopt;
}

/// Select Graphic Rendition: the "...m" escape sequences
void applySgr(Style& style, const QString& text)
{
    auto parameters = text.split(';');
    for (qsizetype k = 0; k < parameters.size(); k++) {
        const auto& parameter = parameters[k];
        if (parameter.contains(':')) {
            const auto sub = parameter.split(':');
            const auto code = sub[0].toInt();
            if (code == 38) {
                style.foreground = colonParameter(sub);
            } else if (code == 48) {
                style.background = colonParameter(sub);
            } else if (code == 4) {
                style.underline = sub.value(1) != "0";
            }
            continue;
        }
        const int code = parameter.isEmpty() ? 0 : parameter.toInt();
        switch (code) {
            case 0:
                style = Style{};
                break;
            case 1:
            case 21:  // TerminalConsoleAppender prints §l (bold) as 21
                style.bold = true;
                break;
            case 2:
                style.faint = true;
                break;
            case 3:
                style.italic = true;
                break;
            case 4:
                style.underline = true;
                break;
            case 7:
                style.inverse = true;
                break;
            case 9:
                style.strikeOut = true;
                break;
            case 22:
                style.bold = false;
                style.faint = false;
                break;
            case 23:
                style.italic = false;
                break;
            case 24:
                style.underline = false;
                break;
            case 27:
                style.inverse = false;
                break;
            case 29:
                style.strikeOut = false;
                break;
            case 38:
                if (auto color = extendedParameter(parameters, k)) {
                    style.foreground = color;
                }
                break;
            case 39:
                style.foreground.reset();
                break;
            case 48:
                if (auto color = extendedParameter(parameters, k)) {
                    style.background = color;
                }
                break;
            case 49:
                style.background.reset();
                break;
            default:
                if (code >= 30 && code <= 37) {
                    style.foreground = Color{ code - 30, {} };
                } else if (code >= 40 && code <= 47) {
                    style.background = Color{ code - 40, {} };
                } else if (code >= 90 && code <= 97) {
                    style.foreground = Color{ code - 90 + 8, {} };
                } else if (code >= 100 && code <= 107) {
                    style.background = Color{ code - 100 + 8, {} };
                }
                // blinking, hidden text and fonts are left out
                break;
        }
    }
}
}  // namespace

QColor extendedColor(int index)
{
    index = qBound(0, index, 255);
    if (index < 16) {
        // only reached for exact colors; the view has its own palette for these
        static const int s_basic[16][3] = { { 0, 0, 0 },       { 205, 0, 0 },   { 0, 205, 0 },   { 205, 205, 0 },
                                            { 0, 0, 238 },     { 205, 0, 205 }, { 0, 205, 205 }, { 229, 229, 229 },
                                            { 127, 127, 127 }, { 255, 0, 0 },   { 0, 255, 0 },   { 255, 255, 0 },
                                            { 92, 92, 255 },   { 255, 0, 255 }, { 0, 255, 255 }, { 255, 255, 255 } };
        return QColor(s_basic[index][0], s_basic[index][1], s_basic[index][2]);
    }
    if (index < 232) {
        static const int s_levels[6] = { 0, 95, 135, 175, 215, 255 };
        const int cube = index - 16;
        return QColor(s_levels[cube / 36], s_levels[(cube / 6) % 6], s_levels[cube % 6]);
    }
    const int gray = 8 + (index - 232) * 10;
    return QColor(gray, gray, gray);
}

bool hasCodes(const QString& line)
{
    return line.contains(s_escape) || line.contains(s_section);
}

QList<Span> parse(const QString& line)
{
    QList<Span> spans;
    Style style;
    QString text;
    auto flush = [&spans, &style, &text] {
        if (text.isEmpty()) {
            return;
        }
        if (!spans.isEmpty() && spans.last().style == style) {
            spans.last().text += text;
        } else {
            spans.append({ text, style });
        }
        text.clear();
    };

    const auto size = line.size();
    qsizetype i = 0;
    while (i < size) {
        const QChar c = line[i];
        if (c == s_escape) {
            const QChar next = i + 1 < size ? line[i + 1] : QChar();
            if (next == '[') {
                // control sequence: parameters, then a final byte from @ to ~
                qsizetype end = i + 2;
                while (end < size && (line[end] < '@' || line[end] > '~')) {
                    end++;
                }
                if (end >= size) {
                    break;  // cut off in the middle
                }
                if (line[end] == 'm') {
                    flush();
                    applySgr(style, line.mid(i + 2, end - i - 2));
                }
                // anything else (cursor movement, erasing) has no meaning in a log
                i = end + 1;
                continue;
            }
            if (next == ']') {
                // operating system command (window titles, links), ended by BEL or ESC backslash
                qsizetype end = i + 2;
                while (end < size && line[end] != s_bell && !(line[end] == s_escape && end + 1 < size && line[end + 1] == '\\')) {
                    end++;
                }
                i = end < size && line[end] == s_escape ? end + 2 : end + 1;
                continue;
            }
            // character set selections like ESC ( B, or a stray escape
            i += (next == '(' || next == ')') ? 3 : (next.isNull() ? 1 : 2);
            continue;
        }

        if (c == s_section && i + 1 < size) {
            const QChar code = line[i + 1].toLower();
            // hex colors: §x§R§R§G§G§B§B
            if (code == 'x' && i + 13 < size) {
                bool valid = true;
                int rgb = 0;
                for (int digit = 0; digit < 6; digit++) {
                    const auto marker = i + 2 + digit * 2;
                    const int value = marker + 1 < size && line[marker] == s_section ? hexValue(line[marker + 1]) : -1;
                    if (value < 0) {
                        valid = false;
                        break;
                    }
                    rgb = rgb * 16 + value;
                }
                if (valid) {
                    flush();
                    style = Style{};
                    style.foreground = Color{ -1, QColor::fromRgb(static_cast<QRgb>(rgb)) };
                    i += 14;
                    continue;
                }
            }
            const int color = hexValue(code);
            if (color >= 0) {
                // a color code also ends bold, italics and so on
                flush();
                style = Style{};
                style.foreground = Color{ -1, s_minecraftColors[color] };
                i += 2;
                continue;
            }
            bool known = true;
            switch (code.unicode()) {
                case 'l':
                    flush();
                    style.bold = true;
                    break;
                case 'm':
                    flush();
                    style.strikeOut = true;
                    break;
                case 'n':
                    flush();
                    style.underline = true;
                    break;
                case 'o':
                    flush();
                    style.italic = true;
                    break;
                case 'k':
                    // obfuscated text is shown as it is
                    break;
                case 'r':
                    flush();
                    style = Style{};
                    break;
                default:
                    known = false;
                    break;
            }
            if (known) {
                i += 2;
                continue;
            }
        }
        text += c;
        i++;
    }
    flush();
    return spans;
}

QString strip(const QString& line)
{
    if (!hasCodes(line)) {
        return line;
    }
    QString result;
    result.reserve(line.size());
    for (const auto& span : parse(line)) {
        result += span.text;
    }
    return result;
}

namespace {
// the 16 terminal colors (normal, then bright), tuned for dark and for light backgrounds
const QColor s_darkPalette[16] = {
    QColor("#000000"), QColor("#cd3131"), QColor("#0dbc79"), QColor("#e5e510"), QColor("#2472c8"), QColor("#bc3fbc"),
    QColor("#11a8cd"), QColor("#e5e5e5"), QColor("#666666"), QColor("#f14c4c"), QColor("#23d18b"), QColor("#f5f543"),
    QColor("#3b8eea"), QColor("#d670d6"), QColor("#29b8db"), QColor("#ffffff"),
};
const QColor s_lightPalette[16] = {
    QColor("#000000"), QColor("#cd3131"), QColor("#00bc00"), QColor("#949800"), QColor("#0451a5"), QColor("#bc05bc"),
    QColor("#0598bc"), QColor("#555555"), QColor("#666666"), QColor("#cd3131"), QColor("#14ce14"), QColor("#b5ba00"),
    QColor("#0451a5"), QColor("#bc05bc"), QColor("#0598bc"), QColor("#a5a5a5"),
};

double luminance(const QColor& color)
{
    auto channel = [](double value) { return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
    return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) + 0.0722 * channel(color.blueF());
}

double contrast(const QColor& a, const QColor& b)
{
    auto la = luminance(a);
    auto lb = luminance(b);
    return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
}

/// Lightens or darkens a color until it can be read on the background, keeping its hue
QColor readable(QColor color, const QColor& background)
{
    constexpr double minimum = 3.0;
    if (contrast(color, background) >= minimum) {
        return color;
    }
    const bool darkBackground = luminance(background) < 0.2;
    auto hsl = color.toHsl();
    for (int step = 0; step < 24 && contrast(hsl, background) < minimum; step++) {
        const int lightness = darkBackground ? qMin(255, hsl.lightness() + 12) : qMax(0, hsl.lightness() - 12);
        hsl.setHsl(hsl.hslHue(), hsl.hslSaturation(), lightness);
    }
    return hsl.toRgb();
}

QColor mix(const QColor& a, const QColor& b, double amount)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount, a.greenF() + (b.greenF() - a.greenF()) * amount,
                            a.blueF() + (b.blueF() - a.blueF()) * amount);
}

QColor resolve(const Color& color, const QColor& background, const QColor& paper)
{
    if (color.isPalette()) {
        const bool dark = luminance(paper) < 0.2;
        return readable((dark ? s_darkPalette : s_lightPalette)[qBound(0, color.index, 15)], background);
    }
    return readable(color.rgb, background);
}
}  // namespace

Look look(const Style& style, const QColor& text, const QColor& surface, const QColor& paper)
{
    auto foregroundColor = style.foreground;
    // like most terminals: bold makes the eight basic colors bright, and is shown as bold type otherwise
    Look look;
    look.bold = style.bold;
    if (style.bold && foregroundColor && foregroundColor->isPalette() && foregroundColor->index < 8) {
        foregroundColor->index += 8;
        look.bold = false;
    }

    QColor background = style.background ? resolve(*style.background, surface, paper) : surface;
    QColor foreground = foregroundColor ? resolve(*foregroundColor, background, paper) : text;
    if (style.inverse) {
        std::swap(foreground, background);
    }
    if (style.faint) {
        foreground = mix(foreground, background, 0.4);
    }
    if (style.background || style.inverse) {
        look.background = background;
    }
    look.foreground = readable(foreground, background);
    return look;
}

}  // namespace TerminalFormatting
