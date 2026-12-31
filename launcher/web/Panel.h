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

#include <QObject>
#include <QStringList>
#include <QThreadPool>
#include <memory>

#include "HttpServer.h"
#include "Router.h"
#include "Users.h"

class SettingsObject;

namespace Web {

struct Services;

/**
 * The web panel: control of the servers from a browser, for everybody with a login.
 *
 * It decides who gets in and what they may do; the pages themselves are answered by the routes (see Routes.h).
 */
class Panel : public QObject {
    Q_OBJECT
   public:
    static constexpr int defaultPort = 8850;

    using FindServer = std::function<ServerInstance*(const QString& id)>;

    /// Without a function it looks for the servers in the instance list of the application
    explicit Panel(SettingsObject* settings, FindServer findServer = {});
    ~Panel() override;

    static void registerSettings(SettingsObject* settings);

    /// Starts, restarts or stops the web server to match the settings. Not while it is answering, that would cut off the answer.
    void applySettings();
    void applySettingsSoon();

    bool isListening() const;
    /// Why it isn't running although it is turned on
    QString problem() const { return m_problem; }
    bool isSecure() const { return m_secure; }
    int port() const { return m_server ? m_server->port() : 0; }
    /// Where to open it, the address for this computer first
    QStringList addresses() const;

    Users users() const;
    /// Saves the logins. Those who are gone, or whose password changed, are logged out.
    void setUsers(const Users& users);
    Sessions& sessions() { return m_sessions; }

    /// The server with an ID, or nullptr
    ServerInstance* findServer(const QString& id) const { return m_findServer(id); }
    /// Logins that only see some servers don't see new ones, even if there was a server with the same ID before
    void serverAdded(const QString& id);
    /// Lets a login see the server that was just added, because it is the one that added it
    void shareNewServer(const QString& user);
    void serverRenamed(const QString& oldId, const QString& newId);

    /// Reads a certificate and its key from PEM files. Returns nothing and sets the error if they don't work.
    static std::optional<QSslConfiguration> loadCertificate(const QString& certificate, const QString& key, QString& error);

    const Router& router() const { return m_router; }

   signals:
    /// It started or stopped
    void stateChanged();
    void usersChanged();

   private:
    struct Access {
        const User* user = nullptr;
        Sessions::Session* session = nullptr;
        Router::Match match;
        ServerInstance* server = nullptr;
        std::optional<Response> refusal;
    };

    Admission admit(const Request& request);
    void handle(const Request& request, const Reply& reply);
    Access authorize(const Request& request);
    void logIn(const Request& request, const Reply& reply);
    QJsonObject describeSession(const User& user, const Sessions::Session& session) const;
    Response resource(const Request& request) const;
    QByteArray cookieName() const;
    static bool isSameOrigin(const Request& request);
    static QString clientAddress(const Request& request);
    static bool isEncrypted(const Request& request);
    void addSessionRoutes();

    SettingsObject* m_settings;
    FindServer m_findServer;
    std::unique_ptr<HttpServer> m_server;
    Router m_router;
    std::unique_ptr<Services> m_services;
    Users m_users;
    QString m_newServer;
    Sessions m_sessions;
    LoginGuard m_guard;
    /// checking passwords takes a while on purpose, and must not hold up everything else
    QThreadPool m_hashing;
    int m_waitingLogins = 0;
    QString m_problem;
    bool m_secure = false;
};

}  // namespace Web
