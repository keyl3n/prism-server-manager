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
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace Web {

/// What a login may do. Each one may also do everything the ones before it may.
enum class Role {
    ReadOnly,  //!< sees everything except passwords and addresses, changes nothing
    Write,     //!< controls the servers, but nothing that runs programs on the computer, and not the web panel
    Admin,     //!< everything
};

QString toId(Role role);
std::optional<Role> roleFromId(const QString& id);

/// A hash of a password that can be stored: "pbkdf2-sha512$<rounds>$<salt>$<key>"
QByteArray hashPassword(const QString& password);
/// Takes just as long for hashes that are broken or missing, so it doesn't tell which usernames exist
bool verifyPassword(const QString& password, const QByteArray& hash);
/// Compares without telling by the time it takes where the difference is
bool equalsInConstantTime(const QByteArray& a, const QByteArray& b);
/// Random letters and digits that nobody can guess
QByteArray randomToken();

struct User {
    QString name;
    Role role = Role::ReadOnly;
    QByteArray hash;
    /// The IDs of the only servers it may know about, or nothing for all of them, also those that are added later
    std::optional<QStringList> servers;
    /// Whether it may add and copy servers, if it has write access
    bool addsServers = true;
    /// Whether it may delete servers, if it has write access
    bool deletesServers = true;

    bool mayAddServers() const { return role == Role::Admin || (role == Role::Write && addsServers); }
    bool mayDeleteServers() const { return role == Role::Admin || (role == Role::Write && deletesServers); }
    /// The servers it may know about, but admins always see everything
    std::optional<QStringList> limit() const { return role == Role::Admin ? std::nullopt : servers; }
};

/// The logins, as they are stored in the settings
class Users {
   public:
    static constexpr int minPasswordLength = 8;

    static Users fromJson(const QString& json);
    QString toJson() const;

    const QList<User>& all() const { return m_users; }
    bool isEmpty() const { return m_users.isEmpty(); }
    /// Usernames don't care about upper and lower case
    const User* find(const QString& name) const;
    bool hasAdmin() const;

    /// Adds a login or changes the one with that name. An empty password keeps the old one. Returns what is wrong, or nothing.
    QString set(const QString& name, Role role, const QString& password);
    bool remove(const QString& name);

    /// Decides which servers a login gets to see, see User::servers
    void setServers(const QString& name, const std::optional<QStringList>& servers);
    /// Decides whether a login with write access may add servers
    void setAddsServers(const QString& name, bool adds);
    /// Decides whether a login with write access may delete servers
    void setDeletesServers(const QString& name, bool deletes);
    /// Adds a server to those that a login sees. Returns whether that changed anything.
    bool shareServer(const QString& name, const QString& serverId);
    /// Takes a server away from everybody who doesn't see all of them. Returns whether that changed anything.
    bool forgetServer(const QString& serverId);
    /// Those who saw the server still do when it has another ID. Returns whether that changed anything.
    bool renameServer(const QString& oldId, const QString& newId);

    static bool isValidName(const QString& name);

   private:
    User* edit(const QString& name);

    QList<User> m_users;
};

/// Who is logged in. Sessions are only kept in memory, so everybody has to log in again after a restart.
class Sessions {
   public:
    struct Session {
        QString user;
        /// has to be sent with everything that changes something, which other websites can't do
        QByteArray csrf;
        QDateTime created;
        QDateTime lastSeen;
        QString address;
    };

    static constexpr int idleHours = 12;
    static constexpr int maxDays = 14;

    /// Returns the token for the cookie
    QByteArray create(const QString& user, const QString& address);
    /// The session of a token, or nullptr. Counts as a sign of life.
    Session* find(const QByteArray& token);
    void remove(const QByteArray& token);
    /// Logs somebody out everywhere, except for one session
    void removeUser(const QString& user, const QByteArray& exceptToken = {});
    void clear() { m_sessions.clear(); }
    QList<Session> all();

   private:
    void removeExpired();
    /// by the hash of the token
    QHash<QByteArray, Session> m_sessions;
};

/// Slows down whoever tries out passwords
class LoginGuard {
   public:
    static constexpr int maxFailures = 5;
    static constexpr int banMinutes = 15;

    /// How many more seconds the address has to wait, 0 if it may try
    qint64 waitSeconds(const QString& address, const QDateTime& now = QDateTime::currentDateTimeUtc()) const;
    void failed(const QString& address, const QDateTime& now = QDateTime::currentDateTimeUtc());
    void succeeded(const QString& address) { m_failures.remove(address); }

   private:
    struct Failures {
        int count = 0;
        QDateTime last;
    };
    QHash<QString, Failures> m_failures;
};

}  // namespace Web
