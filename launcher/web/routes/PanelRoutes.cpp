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

#include "web/Routes.h"

#include <QJsonArray>
#include <QTcpServer>

#include "Application.h"
#include "settings/SettingsObject.h"
#include "web/Panel.h"

namespace Web {

namespace {

QJsonObject describe(Panel* panel, const Call& call)
{
    auto* settings = APPLICATION->settings();
    QJsonArray users;
    const auto logins = panel->users();
    for (const auto& user : logins.all()) {
        const auto limit = user.limit();
        users.append(QJsonObject{ { "name", user.name },
                                  { "role", toId(user.role) },
                                  { "servers", limit ? QJsonValue(QJsonArray::fromStringList(*limit)) : QJsonValue() },
                                  { "addsServers", user.addsServers },
                                  { "deletesServers", user.deletesServers },
                                  { "self", user.name == call.user } });
    }
    QJsonArray sessions;
    for (const auto& session : panel->sessions().all()) {
        sessions.append(QJsonObject{ { "user", session.user },
                                     { "address", session.address },
                                     { "created", session.created.toString(Qt::ISODate) },
                                     { "lastSeen", session.lastSeen.toString(Qt::ISODate) } });
    }
    return { { "users", users },
             { "sessions", sessions },
             { "minPasswordLength", Users::minPasswordLength },
             { "encrypted", panel->isSecure() },
             { "addresses", QJsonArray::fromStringList(panel->addresses()) },
             { "settings", QJsonObject{ { "port", settings->get("WebPanelPort").toInt() },
                                        { "address", settings->get("WebPanelAddress").toString() },
                                        { "secure", settings->get("WebPanelSecure").toBool() },
                                        { "certificate", settings->get("WebPanelCertificate").toString() },
                                        { "key", settings->get("WebPanelKey").toString() } } } };
}

}  // namespace

void addPanelRoutes(Router& router, Services& services)
{
    auto* panel = services.panel;

    router.get("/api/panel", [panel](const CallPtr& call) { call->ok(describe(panel, *call)); }, Role::Admin);

    router.post(
        "/api/panel/users/set",
        [panel](const CallPtr& call) {
            const auto name = call->body["name"].toString().trimmed();
            const auto role = roleFromId(call->body["role"].toString());
            auto users = panel->users();
            const auto* old = users.find(name);
            if (!role) {
                call->fail(400, tr("Choose what the login may do."));
                return;
            }
            if (call->body["new"].toBool() == (old != nullptr)) {
                call->fail(409, old ? tr("There is a login named \"%1\" already.").arg(name) : tr("The login isn't there any more."));
                return;
            }
            const bool self = old && old->name == call->user;
            if (self && *role != Role::Admin) {
                call->fail(409, tr("You can't take the admin rights away from yourself. Another admin can do that."));
                return;
            }
            if (const auto problem = users.set(name, *role, call->body["password"].toString()); !problem.isEmpty()) {
                call->fail(400, problem);
                return;
            }
            // an array of IDs, or null for all of them
            if (const auto servers = call->body.value("servers"); servers.isArray()) {
                QStringList known;
                for (const auto& server : servers.toArray()) {
                    if (panel->findServer(server.toString())) {
                        known << server.toString();
                    }
                }
                users.setServers(name, known);
            } else if (servers.isNull()) {
                users.setServers(name, std::nullopt);
            } else if (!servers.isUndefined()) {
                call->fail(400, tr("The request is broken."));
                return;
            }
            if (const auto adds = call->body.value("addsServers"); adds.isBool()) {
                users.setAddsServers(name, adds.toBool());
            } else if (!adds.isUndefined()) {
                call->fail(400, tr("The request is broken."));
                return;
            }
            if (const auto deletes = call->body.value("deletesServers"); deletes.isBool()) {
                users.setDeletesServers(name, deletes.toBool());
            } else if (!deletes.isUndefined()) {
                call->fail(400, tr("The request is broken."));
                return;
            }
            qInfo() << call->user << "saved the login" << name << "of the web panel as" << toId(*role);
            panel->setUsers(users);
            call->ok({ { "loggedOut", self && !call->body["password"].toString().isEmpty() } });
        },
        Role::Admin);

    router.post(
        "/api/panel/users/remove",
        [panel](const CallPtr& call) {
            const auto name = call->body["name"].toString();
            auto users = panel->users();
            const auto* user = users.find(name);
            if (user && user->name == call->user) {
                call->fail(409, tr("You can't delete the login you are using."));
                return;
            }
            if (!user || !users.remove(name)) {
                call->fail(404, tr("The login isn't there any more."));
                return;
            }
            qInfo() << call->user << "deleted the login" << name << "of the web panel";
            panel->setUsers(users);
            call->ok();
        },
        Role::Admin);

    router.post(
        "/api/panel/users/log-out",
        [panel](const CallPtr& call) {
            panel->sessions().removeUser(call->body["name"].toString());
            call->ok();
        },
        Role::Admin);

    // It can only be turned off in the app, because nobody could turn it on again from here
    router.post(
        "/api/panel/settings",
        [panel](const CallPtr& call) {
            auto* settings = APPLICATION->settings();
            const int port = call->body["port"].toInt();
            const bool local = call->body["address"].toString() == "local";
            const bool secure = call->body["secure"].toBool();
            const auto certificate = call->body["certificate"].toString().trimmed();
            const auto key = call->body["key"].toString().trimmed();
            if (port < 1 || port > 65535) {
                call->fail(400, tr("%1 is not a port.").arg(port));
                return;
            }
            QString error;
            if (secure && !Panel::loadCertificate(certificate, key, error)) {
                call->fail(400, error);
                return;
            }
            // whoever saves a port that something else uses would have to walk to the computer
            if (QTcpServer probe; port != panel->port() && !probe.listen(QHostAddress::Any, port)) {
                call->fail(409, tr("Port %1 can't be used: %2").arg(port).arg(probe.errorString()));
                return;
            }
            {
                const SettingsObject::Lock lock(settings);
                settings->set("WebPanelPort", port);
                settings->set("WebPanelAddress", local ? "local" : "any");
                settings->set("WebPanelSecure", secure);
                settings->set("WebPanelCertificate", certificate);
                settings->set("WebPanelKey", key);
            }
            qInfo() << call->user << "changed the settings of the web panel";
            call->ok({ { "port", port }, { "secure", secure } });
            panel->applySettingsSoon();
        },
        Role::Admin);
}

}  // namespace Web
