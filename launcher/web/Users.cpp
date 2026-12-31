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

#include "Users.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <algorithm>

namespace Web {

namespace {

struct Text {
    Q_DECLARE_TR_FUNCTIONS(WebUsers)
};

constexpr auto hashName = "pbkdf2-sha512";
// what OWASP recommends for it
constexpr int rounds = 210000;
constexpr int saltSize = 16;
constexpr int keySize = 32;

QByteArray randomBytes(int size)
{
    QByteArray bytes(size, Qt::Uninitialized);
    auto* generator = QRandomGenerator::system();
    for (auto& byte : bytes) {
        byte = static_cast<char>(generator->bounded(256));
    }
    return bytes;
}

QByteArray derive(const QString& password, const QByteArray& salt, int iterations)
{
    // the same letter can be typed in different ways, like ü as one or two characters
    const auto text = password.normalized(QString::NormalizationForm_KC).toUtf8();
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha512, text, salt, iterations, keySize);
}

QByteArray tokenHash(const QByteArray& token)
{
    return QCryptographicHash::hash(token, QCryptographicHash::Sha256);
}

}  // namespace

QString toId(Role role)
{
    switch (role) {
        case Role::ReadOnly:
            return "read-only";
        case Role::Write:
            return "write";
        case Role::Admin:
            return "admin";
    }
    return {};
}

std::optional<Role> roleFromId(const QString& id)
{
    for (const auto role : { Role::ReadOnly, Role::Write, Role::Admin }) {
        if (toId(role) == id) {
            return role;
        }
    }
    return std::nullopt;
}

QByteArray hashPassword(const QString& password)
{
    const auto salt = randomBytes(saltSize);
    return QByteArray(hashName) + '$' + QByteArray::number(rounds) + '$' + salt.toBase64() + '$' + derive(password, salt, rounds).toBase64();
}

bool verifyPassword(const QString& password, const QByteArray& hash)
{
    const auto parts = hash.split('$');
    if (parts.size() == 4 && parts[0] == hashName) {
        const int iterations = parts[1].toInt();
        const auto salt = QByteArray::fromBase64(parts[2]);
        const auto key = QByteArray::fromBase64(parts[3]);
        if (iterations > 0 && iterations <= 100 * rounds && key.size() == keySize && !salt.isEmpty()) {
            return equalsInConstantTime(derive(password, salt, iterations), key);
        }
    }
    derive(password, QByteArray(saltSize, 'x'), rounds);
    return false;
}

bool equalsInConstantTime(const QByteArray& a, const QByteArray& b)
{
    if (a.size() != b.size()) {
        return false;
    }
    unsigned char difference = 0;
    for (qsizetype i = 0; i < a.size(); i++) {
        difference |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
    }
    return difference == 0;
}

QByteArray randomToken()
{
    return randomBytes(32).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

// --- logins ---------------------------------------------------------------------------------------------------------------

Users Users::fromJson(const QString& json)
{
    Users users;
    for (const auto& value : QJsonDocument::fromJson(json.toUtf8()).array()) {
        const auto object = value.toObject();
        const auto name = object["name"].toString();
        const auto role = roleFromId(object["role"].toString());
        const auto hash = object["hash"].toString().toLatin1();
        // somebody without a role must not get one by accident
        if (isValidName(name) && role && !hash.isEmpty() && !users.find(name)) {
            User user{ name, *role, hash, std::nullopt, true, true };
            if (object.contains("servers")) {
                // with a broken list it is better to see too little
                user.servers = object["servers"].toVariant().toStringList();
            }
            if (object.contains("addsServers")) {
                user.addsServers = object["addsServers"].toBool();
            }
            if (object.contains("deletesServers")) {
                user.deletesServers = object["deletesServers"].toBool();
            }
            users.m_users.append(user);
        }
    }
    return users;
}

QString Users::toJson() const
{
    QJsonArray array;
    for (const auto& user : m_users) {
        QJsonObject object{ { "name", user.name }, { "role", toId(user.role) }, { "hash", QString::fromLatin1(user.hash) } };
        if (user.servers) {
            object["servers"] = QJsonArray::fromStringList(*user.servers);
        }
        if (!user.addsServers) {
            object["addsServers"] = false;
        }
        if (!user.deletesServers) {
            object["deletesServers"] = false;
        }
        array.append(object);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

const User* Users::find(const QString& name) const
{
    const auto found = std::ranges::find_if(m_users, [&name](const User& user) { return user.name.compare(name, Qt::CaseInsensitive) == 0; });
    return found == m_users.end() ? nullptr : &*found;
}

User* Users::edit(const QString& name)
{
    const auto* user = find(name);
    return user ? &m_users[user - m_users.constData()] : nullptr;
}

bool Users::hasAdmin() const
{
    return std::ranges::any_of(m_users, [](const User& user) { return user.role == Role::Admin; });
}

bool Users::isValidName(const QString& name)
{
    static const QRegularExpression s_name(R"(^[\p{L}\p{N}._@-]{1,32}$)", QRegularExpression::UseUnicodePropertiesOption);
    return s_name.match(name).hasMatch();
}

QString Users::set(const QString& name, Role role, const QString& password)
{
    if (!isValidName(name)) {
        return Text::tr("Usernames consist of up to 32 letters, digits, dots, dashes, underscores and @ signs.");
    }
    auto* existing = edit(name);
    if (password.isEmpty() && !existing) {
        return Text::tr("%1 needs a password.").arg(name);
    }
    if (!password.isEmpty() && password.size() < minPasswordLength) {
        return Text::tr("Passwords need at least %1 characters.").arg(minPasswordLength);
    }
    if (existing) {
        existing->role = role;
        if (!password.isEmpty()) {
            existing->hash = hashPassword(password);
        }
    } else {
        m_users.append({ name, role, hashPassword(password), std::nullopt, true, true });
    }
    return {};
}

bool Users::remove(const QString& name)
{
    return m_users.removeIf([&name](const User& user) { return user.name.compare(name, Qt::CaseInsensitive) == 0; }) > 0;
}

void Users::setServers(const QString& name, const std::optional<QStringList>& servers)
{
    if (auto* user = edit(name)) {
        user->servers = servers;
        if (user->servers) {
            user->servers->removeDuplicates();
        }
    }
}

void Users::setAddsServers(const QString& name, bool adds)
{
    if (auto* user = edit(name)) {
        user->addsServers = adds;
    }
}

void Users::setDeletesServers(const QString& name, bool deletes)
{
    if (auto* user = edit(name)) {
        user->deletesServers = deletes;
    }
}

bool Users::shareServer(const QString& name, const QString& serverId)
{
    auto* user = edit(name);
    if (!user || !user->servers || user->servers->contains(serverId)) {
        return false;
    }
    user->servers->append(serverId);
    return true;
}

bool Users::forgetServer(const QString& serverId)
{
    bool changed = false;
    for (auto& user : m_users) {
        changed |= user.servers && user.servers->removeAll(serverId) > 0;
    }
    return changed;
}

bool Users::renameServer(const QString& oldId, const QString& newId)
{
    if (oldId == newId) {
        return false;
    }
    // an entry with the new ID can only be left over from a server that is gone
    bool changed = forgetServer(newId);
    for (auto& user : m_users) {
        if (const auto index = user.servers ? user.servers->indexOf(oldId) : -1; index >= 0) {
            user.servers->replace(index, newId);
            changed = true;
        }
    }
    return changed;
}

// --- sessions -------------------------------------------------------------------------------------------------------------

QByteArray Sessions::create(const QString& user, const QString& address)
{
    removeExpired();
    const auto token = randomToken();
    const auto now = QDateTime::currentDateTimeUtc();
    m_sessions.insert(tokenHash(token), { user, randomToken(), now, now, address });
    return token;
}

Sessions::Session* Sessions::find(const QByteArray& token)
{
    if (token.isEmpty()) {
        return nullptr;
    }
    removeExpired();
    const auto found = m_sessions.find(tokenHash(token));
    if (found == m_sessions.end()) {
        return nullptr;
    }
    found->lastSeen = QDateTime::currentDateTimeUtc();
    return &*found;
}

void Sessions::remove(const QByteArray& token)
{
    m_sessions.remove(tokenHash(token));
}

void Sessions::removeUser(const QString& user, const QByteArray& exceptToken)
{
    const auto except = exceptToken.isEmpty() ? QByteArray() : tokenHash(exceptToken);
    m_sessions.removeIf([&](const auto& session) { return session.value().user.compare(user, Qt::CaseInsensitive) == 0 && session.key() != except; });
}

QList<Sessions::Session> Sessions::all()
{
    removeExpired();
    return m_sessions.values();
}

void Sessions::removeExpired()
{
    const auto now = QDateTime::currentDateTimeUtc();
    m_sessions.removeIf([&now](const auto& session) {
        return session.value().lastSeen.addSecs(idleHours * 3600) < now || session.value().created.addDays(maxDays) < now;
    });
}

// --- wrong passwords ------------------------------------------------------------------------------------------------------

qint64 LoginGuard::waitSeconds(const QString& address, const QDateTime& now) const
{
    const auto found = m_failures.find(address);
    if (found == m_failures.end() || found->count < maxFailures) {
        return 0;
    }
    return std::max<qint64>(0, now.secsTo(found->last.addSecs(banMinutes * 60)));
}

void LoginGuard::failed(const QString& address, const QDateTime& now)
{
    // forgets old ones, so the list can't grow forever
    m_failures.removeIf([&now](const auto& failure) { return failure.value().last.addSecs(banMinutes * 60) <= now; });
    auto& failures = m_failures[address];
    failures.count++;
    failures.last = now;
}

}  // namespace Web
