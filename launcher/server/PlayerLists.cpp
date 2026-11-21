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

#include "PlayerLists.h"

#include <QCryptographicHash>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

namespace Server {

namespace {
const QStringList s_knownKeys = { "name", "uuid", "ip", "level", "bypassesPlayerLimit", "created", "source", "expires", "reason" };
}

QString playerListFileName(PlayerList list)
{
    switch (list) {
        case PlayerList::Operators:
            return "ops.json";
        case PlayerList::Whitelist:
            return "whitelist.json";
        case PlayerList::BannedPlayers:
            return "banned-players.json";
        case PlayerList::BannedIps:
            return "banned-ips.json";
    }
    return {};
}

QList<PlayerEntry> parsePlayerList(const QByteArray& data, PlayerList list, bool* ok)
{
    QList<PlayerEntry> entries;
    if (ok) {
        *ok = true;
    }
    if (data.trimmed().isEmpty()) {
        return entries;
    }
    QJsonParseError error;
    auto doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray()) {
        if (ok) {
            *ok = false;
        }
        return entries;
    }
    for (const auto& value : doc.array()) {
        auto object = value.toObject();
        PlayerEntry entry;
        entry.name = object.value("name").toString();
        entry.uuid = object.value("uuid").toString();
        entry.ip = object.value("ip").toString();
        entry.level = object.value("level").toInt(4);
        entry.bypassesPlayerLimit = object.value("bypassesPlayerLimit").toBool();
        entry.created = object.value("created").toString();
        entry.source = object.value("source").toString();
        entry.expires = object.value("expires").toString();
        entry.reason = object.value("reason").toString();
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (!s_knownKeys.contains(it.key())) {
                entry.extra.insert(it.key(), it.value());
            }
        }
        if (entry.key(list).isEmpty() && entry.uuid.isEmpty()) {
            continue;
        }
        entries.append(entry);
    }
    return entries;
}

QByteArray serializePlayerList(PlayerList list, const QList<PlayerEntry>& entries)
{
    QJsonArray array;
    for (const auto& entry : entries) {
        QJsonObject object = entry.extra;
        switch (list) {
            case PlayerList::Operators:
                object.insert("uuid", entry.uuid);
                object.insert("name", entry.name);
                object.insert("level", entry.level);
                object.insert("bypassesPlayerLimit", entry.bypassesPlayerLimit);
                break;
            case PlayerList::Whitelist:
                object.insert("uuid", entry.uuid);
                object.insert("name", entry.name);
                break;
            case PlayerList::BannedPlayers:
                object.insert("uuid", entry.uuid);
                object.insert("name", entry.name);
                [[fallthrough]];
            case PlayerList::BannedIps:
                if (list == PlayerList::BannedIps) {
                    object.insert("ip", entry.ip);
                }
                object.insert("created", entry.created);
                object.insert("source", entry.source);
                object.insert("expires", entry.expires);
                object.insert("reason", entry.reason);
                break;
        }
        array.append(object);
    }
    return QJsonDocument(array).toJson(QJsonDocument::Indented);
}

bool readPlayerList(const QString& path, PlayerList list, QList<PlayerEntry>& entries, QString* error)
{
    entries.clear();
    QFile file(path);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    bool ok = false;
    entries = parsePlayerList(file.readAll(), list, &ok);
    if (!ok && error) {
        *error = QObject::tr("%1 is not a valid player list").arg(playerListFileName(list));
    }
    return ok;
}

bool writePlayerList(const QString& path, PlayerList list, const QList<PlayerEntry>& entries)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(serializePlayerList(list, entries));
    return file.commit();
}

QString banTimestamp(const QDateTime& time)
{
    const int offset = time.offsetFromUtc() / 60;
    const QChar sign = offset < 0 ? '-' : '+';
    const int minutes = qAbs(offset);
    return time.toString("yyyy-MM-dd HH:mm:ss ") + QString("%1%2%3").arg(sign).arg(minutes / 60, 2, 10, QChar('0')).arg(minutes % 60, 2, 10, QChar('0'));
}

PlayerEntry makePlayerEntry(PlayerList list, const QString& nameOrIp, const QString& uuid, const QString& reason)
{
    PlayerEntry entry;
    if (list == PlayerList::BannedIps) {
        entry.ip = nameOrIp;
    } else {
        entry.name = nameOrIp;
        entry.uuid = uuid;
    }
    if (list == PlayerList::BannedPlayers || list == PlayerList::BannedIps) {
        entry.created = banTimestamp(QDateTime::currentDateTime());
        entry.source = "Server";
        entry.expires = "forever";
        entry.reason = reason.isEmpty() ? QString("Banned by an operator.") : reason;
    }
    return entry;
}

QString formatUuid(const QString& uuid)
{
    QString hex = uuid;
    hex.remove('-');
    if (hex.size() != 32) {
        return uuid;
    }
    hex = hex.toLower();
    return QString("%1-%2-%3-%4-%5").arg(hex.mid(0, 8), hex.mid(8, 4), hex.mid(12, 4), hex.mid(16, 4), hex.mid(20, 12));
}

QString offlinePlayerUuid(const QString& name)
{
    // same as Java's UUID.nameUUIDFromBytes("OfflinePlayer:" + name): an MD5 based (version 3) UUID
    auto hash = QCryptographicHash::hash(("OfflinePlayer:" + name).toUtf8(), QCryptographicHash::Md5);
    hash[6] = static_cast<char>((hash[6] & 0x0f) | 0x30);
    hash[8] = static_cast<char>((hash[8] & 0x3f) | 0x80);
    return formatUuid(QString::fromLatin1(hash.toHex()));
}

bool isValidPlayerName(const QString& name)
{
    // Java names, optionally with the "." prefix Floodgate gives Bedrock players
    static const QRegularExpression s_name("^\\.?[A-Za-z0-9_]{1,16}$");
    return s_name.match(name).hasMatch();
}

bool isValidIp(const QString& ip)
{
    QHostAddress address;
    return address.setAddress(ip);
}

QString addCommand(PlayerList list, const QString& nameOrIp, const QString& reason)
{
    switch (list) {
        case PlayerList::Operators:
            return "op " + nameOrIp;
        case PlayerList::Whitelist:
            return "whitelist add " + nameOrIp;
        case PlayerList::BannedPlayers:
            return reason.isEmpty() ? "ban " + nameOrIp : QString("ban %1 %2").arg(nameOrIp, reason);
        case PlayerList::BannedIps:
            return reason.isEmpty() ? "ban-ip " + nameOrIp : QString("ban-ip %1 %2").arg(nameOrIp, reason);
    }
    return {};
}

QString removeCommand(PlayerList list, const QString& nameOrIp)
{
    switch (list) {
        case PlayerList::Operators:
            return "deop " + nameOrIp;
        case PlayerList::Whitelist:
            return "whitelist remove " + nameOrIp;
        case PlayerList::BannedPlayers:
            return "pardon " + nameOrIp;
        case PlayerList::BannedIps:
            return "pardon-ip " + nameOrIp;
    }
    return {};
}

}  // namespace Server
