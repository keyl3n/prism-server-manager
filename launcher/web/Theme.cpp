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

#include "Theme.h"

#include <QBuffer>
#include <QCache>
#include <QPalette>
#include <QRegularExpression>

#include "Application.h"
#include "settings/SettingsObject.h"
#include "ui/themes/ThemeManager.h"

namespace Web::Theme {

namespace {

/// Font names come from the settings, and must not end the declaration they're in
QString fontFamily(const QString& name)
{
    auto clean = name;
    clean.remove(QRegularExpression(R"([^\w \-])", QRegularExpression::UseUnicodePropertiesOption));
    return "\"" + clean + "\"";
}

}  // namespace

QByteArray stylesheet()
{
    const auto palette = QApplication::palette();
    const std::pair<const char*, QPalette::ColorRole> roles[] = {
        { "window", QPalette::Window },
        { "window-text", QPalette::WindowText },
        { "base", QPalette::Base },
        { "alternate-base", QPalette::AlternateBase },
        { "text", QPalette::Text },
        { "button", QPalette::Button },
        { "button-text", QPalette::ButtonText },
        { "highlight", QPalette::Highlight },
        { "highlighted-text", QPalette::HighlightedText },
        { "link", QPalette::Link },
        { "tooltip", QPalette::ToolTipBase },
        { "tooltip-text", QPalette::ToolTipText },
        { "placeholder", QPalette::PlaceholderText },
        { "light", QPalette::Light },
        { "mid", QPalette::Mid },
        { "dark", QPalette::Dark },
    };
    QString css = ":root {\n";
    const auto rgba = [](const QColor& color) {
        return QString("rgba(%1, %2, %3, %4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alphaF(), 0, 'f', 3);
    };
    for (const auto& [name, role] : roles) {
        css += QString("  --%1: %2;\n").arg(QLatin1String(name), rgba(palette.color(QPalette::Active, role)));
    }
    css += QString("  --disabled-text: %1;\n").arg(rgba(palette.color(QPalette::Disabled, QPalette::Text)));
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    css += QString("  color-scheme: %1;\n").arg(dark ? "dark" : "light");
    css += QString("  --font: %1, system-ui, sans-serif;\n").arg(fontFamily(QApplication::font().family()));
    auto* settings = APPLICATION->settings();
    css += QString("  --console-font: %1, ui-monospace, monospace;\n").arg(fontFamily(settings->get("ConsoleFont").toString()));
    css += QString("  --console-size: %1pt;\n").arg(qBound(6, settings->get("ConsoleFontSize").toInt(), 32));
    css += "}\n";

    const auto& colors = APPLICATION->themeManager()->getLogColors();
    for (int level = 0; level <= static_cast<int>(MessageLevel::Fatal); level++) {
        const MessageLevel key(static_cast<MessageLevel::Enum>(level));
        const auto foreground = colors.foreground.value(key);
        const auto background = colors.background.value(key);
        if (foreground.isValid()) {
            css += QString(".log-colors .level-%1 { color: %2; }\n").arg(level).arg(foreground.name());
        }
        if (background.isValid()) {
            css += QString(".log-colors .level-%1 { background: %2; }\n").arg(level).arg(background.name());
        }
    }
    return css.toUtf8();
}

int iconSize(int wanted)
{
    for (const int size : { 16, 24, 32, 48, 64, 96 }) {
        if (wanted <= size) {
            return size;
        }
    }
    return 128;
}

QByteArray toPng(const QPixmap& pixmap)
{
    if (pixmap.isNull()) {
        return {};
    }
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    pixmap.save(&buffer, "PNG");
    return data;
}

QByteArray toPng(const QIcon& icon, int size)
{
    return toPng(icon.pixmap(QSize(size, size), 1.0));
}

QByteArray icon(const QString& name, int size)
{
    // names with slashes or dots would be paths
    static const QRegularExpression s_name(R"(^[\w\-]{1,64}$)");
    if (!s_name.match(name).hasMatch() || !QIcon::hasThemeIcon(name)) {
        return {};
    }
    static QCache<QString, QByteArray> s_cache(512);
    const auto key = QString("%1/%2/%3").arg(QIcon::themeName(), name).arg(size);
    if (auto* cached = s_cache.object(key)) {
        return *cached;
    }
    const auto png = toPng(QIcon::fromTheme(name), size);
    s_cache.insert(key, new QByteArray(png));
    return png;
}

}  // namespace Web::Theme
