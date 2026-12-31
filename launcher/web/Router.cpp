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

#include "Router.h"

#include <algorithm>

#include "Mask.h"
#include "server/launch/CheckServerPorts.h"

namespace Web {

QString Call::withoutServers(const QString& line) const
{
    return servers ? CheckServerPorts::hideOtherServer(line) : line;
}

QString Call::shown(const QString& line) const
{
    const auto text = withoutServers(line);
    return hidesSecrets() ? Mask::line(text) : text;
}

QString Call::shownText(const QString& text) const
{
    return hidesSecrets() ? Mask::text(text) : text;
}

void Router::add(const QByteArray& method, const QString& path, Role role, bool upload, Handler handler)
{
    m_routes.push_back({ method, path.split('/', Qt::SkipEmptyParts), role, upload, std::move(handler) });
}

void Router::get(const QString& path, Handler handler, Role role)
{
    add("GET", path, role, false, std::move(handler));
}

void Router::post(const QString& path, Handler handler, Role role)
{
    add("POST", path, std::max(role, Role::Write), false, std::move(handler));
}

void Router::upload(const QString& path, Handler handler, Role role)
{
    add("POST", path, std::max(role, Role::Write), true, std::move(handler));
}

Router::Match Router::find(const QByteArray& method, const QString& path) const
{
    Match match;
    const auto parts = path.split('/', Qt::SkipEmptyParts);
    for (const auto& route : m_routes) {
        if (route.parts.size() != parts.size()) {
            continue;
        }
        QHash<QString, QString> captured;
        bool fits = true;
        for (qsizetype i = 0; i < parts.size() && fits; i++) {
            if (route.parts[i].startsWith(':')) {
                captured.insert(route.parts[i].mid(1), parts[i]);
            } else {
                fits = route.parts[i] == parts[i];
            }
        }
        if (!fits) {
            continue;
        }
        if (route.method != method && !(method == "HEAD" && route.method == "GET")) {
            match.wrongMethod = true;
            continue;
        }
        // addresses without a placeholder come first: "/servers/create" isn't a server
        if (!match.route || captured.size() < match.path.size()) {
            match.route = &route;
            match.path = captured;
        }
    }
    return match;
}

}  // namespace Web
