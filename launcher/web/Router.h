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

#include <QHash>
#include <QPointer>
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>

#include "HttpServer.h"
#include "Users.h"
#include "server/ServerInstance.h"

namespace Web {

/// A request of somebody who is logged in and may do what it asks for
class Call {
   public:
    Call(Request request, Reply reply) : request(std::move(request)), m_reply(std::move(reply)) {}

    const Request request;
    QString user;
    Role role = Role::ReadOnly;
    /// the IDs of the only servers it may know about, or nothing for all of them
    std::optional<QStringList> servers;
    bool mayAddServers = false;
    bool mayDeleteServers = false;
    /// the ":name" parts of the address
    QHash<QString, QString> path;
    /// the server of addresses with ":server"
    QPointer<ServerInstance> server;
    /// the JSON object that was sent
    QJsonObject body;

    bool isAdmin() const { return role == Role::Admin; }
    /// Read-only logins don't get to see passwords and the addresses of players
    bool hidesSecrets() const { return role == Role::ReadOnly; }
    /// For everything that isn't about 'server': the others must look as if they didn't exist
    bool maySee(const QString& serverId) const { return !servers || servers->contains(serverId); }
    /// A line of text, without the names of other servers if the login doesn't see all of them
    QString withoutServers(const QString& line) const;
    /// A line of text, also without secrets if the login may not see them
    QString shown(const QString& line) const;
    /// The same for a file
    QString shownText(const QString& text) const;
    QString parameter(const QString& name) const { return request.parameter(name); }

    void ok(const QJsonObject& object = {}) const { m_reply(Response::json(object)); }
    void fail(int status, const QString& message) const { m_reply(Response::error(status, message)); }
    void send(const Response& response) const { m_reply(response); }

   private:
    Reply m_reply;
};

/// Handlers may keep it to answer later. If they drop it without an answer, the browser runs into a timeout.
using CallPtr = std::shared_ptr<Call>;

/**
 * Knows who may do what: every address has a handler and the role it needs.
 *
 * Reading (GET) is for everybody who is logged in unless the route asks for more. Everything that changes something is a POST and
 * needs at least write access, so a route that forgets about roles can't let read-only logins change anything.
 */
class Router {
   public:
    using Handler = std::function<void(const CallPtr&)>;

    static constexpr qint64 maxJson = 8 * 1024 * 1024;
    static constexpr qint64 maxUpload = 4LL * 1024 * 1024 * 1024;

    struct Route {
        QByteArray method;
        QStringList parts;
        Role role = Role::Admin;
        /// the body is a file instead of JSON
        bool upload = false;
        Handler handler;
        /// not for logins that may not add servers
        bool addsServer = false;
        /// not for logins that may not delete servers
        bool deletesServer = false;
    };
    struct Match {
        const Route* route = nullptr;
        QHash<QString, QString> path;
        /// there is something at the address, but not for this method
        bool wrongMethod = false;
    };

    void get(const QString& path, Handler handler, Role role = Role::ReadOnly);
    void post(const QString& path, Handler handler, Role role = Role::Write);
    void upload(const QString& path, Handler handler, Role role = Role::Write);
    /// Marks the route that was added last as one that adds a server, see User::mayAddServers()
    void addsServer() { m_routes.back().addsServer = true; }
    /// Marks the route that was added last as one that deletes a server, see User::mayDeleteServers()
    void deletesServer() { m_routes.back().deletesServer = true; }

    Match find(const QByteArray& method, const QString& path) const;
    const std::vector<Route>& routes() const { return m_routes; }

   private:
    void add(const QByteArray& method, const QString& path, Role role, bool upload, Handler handler);
    std::vector<Route> m_routes;
};

}  // namespace Web
