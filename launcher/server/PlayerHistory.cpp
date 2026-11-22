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

#include "PlayerHistory.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtConcurrent>

#include "FileSystem.h"
#include "GZip.h"
#include "server/ServerInstance.h"
#include "server/ServerOutput.h"

namespace Server {

namespace {
QString key(const QString& name)
{
    return name.toLower();
}

QJsonObject toJson(const PlayerRecord& record)
{
    QJsonObject object;
    object["name"] = record.name;
    if (record.firstSeen.isValid()) {
        object["firstSeen"] = record.firstSeen.toUTC().toString(Qt::ISODate);
    }
    if (record.lastSeen.isValid()) {
        object["lastSeen"] = record.lastSeen.toUTC().toString(Qt::ISODate);
    }
    if (!record.lastIp.isEmpty()) {
        object["lastIp"] = record.lastIp;
    }
    object["sessions"] = record.sessions;
    object["onlineSeconds"] = record.onlineSeconds;
    return object;
}

PlayerRecord fromJson(const QJsonObject& object)
{
    PlayerRecord record;
    record.name = object.value("name").toString();
    record.firstSeen = QDateTime::fromString(object.value("firstSeen").toString(), Qt::ISODate).toLocalTime();
    record.lastSeen = QDateTime::fromString(object.value("lastSeen").toString(), Qt::ISODate).toLocalTime();
    record.lastIp = object.value("lastIp").toString();
    record.sessions = object.value("sessions").toInt();
    record.onlineSeconds = object.value("onlineSeconds").toInteger();
    return record;
}
}  // namespace

PlayerHistory::PlayerHistory(ServerInstance* instance) : QObject(instance), m_instance(instance)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(2000);
    connect(&m_saveTimer, &QTimer::timeout, this, &PlayerHistory::save);
    load();
}

PlayerHistory::~PlayerHistory()
{
    if (m_saveTimer.isActive()) {
        save();
    }
}

QString PlayerHistory::path() const
{
    return FS::PathCombine(m_instance->instanceRoot(), "player-history.json");
}

void PlayerHistory::load()
{
    QFile file(path());
    if (file.open(QIODevice::ReadOnly)) {
        const auto players = QJsonDocument::fromJson(file.readAll()).object().value("players").toObject();
        for (auto it = players.begin(); it != players.end(); ++it) {
            auto record = fromJson(it.value().toObject());
            if (!record.name.isEmpty()) {
                m_records.insert(key(record.name), record);
            }
        }
        return;
    }

    // the first time: learn what we can from the logs the server wrote so far
    const auto logs = FS::PathCombine(m_instance->gameRoot(), "logs");
    if (!QDir(logs).exists()) {
        return;
    }
    connect(&m_import, &QFutureWatcher<PlayerRecords>::finished, this, [this] {
        const auto imported = m_import.result();
        for (auto it = imported.begin(); it != imported.end(); ++it) {
            // whatever happened since the import started is newer
            if (!m_records.contains(it.key())) {
                m_records.insert(it.key(), it.value());
            }
        }
        qDebug() << "Imported" << imported.size() << "players from the logs of" << m_instance->name();
        save();
        emit changed();
    });
    m_import.setFuture(QtConcurrent::run([logs] { return importLogs(logs); }));
}

void PlayerHistory::save()
{
    m_saveTimer.stop();
    QJsonObject players;
    for (auto it = m_records.begin(); it != m_records.end(); ++it) {
        players[it.key()] = toJson(it.value());
    }
    QJsonObject root;
    root["players"] = players;
    QSaveFile file(path());
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "Couldn't save the player history of" << m_instance->name() << file.errorString();
        return;
    }
    file.write(QJsonDocument(root).toJson());
    file.commit();
}

void PlayerHistory::scheduleSave()
{
    m_saveTimer.start();
}

QList<PlayerRecord> PlayerHistory::records() const
{
    return m_records.values();
}

std::optional<PlayerRecord> PlayerHistory::record(const QString& name) const
{
    auto it = m_records.find(key(name));
    if (it == m_records.end()) {
        return std::nullopt;
    }
    return it.value();
}

void PlayerHistory::playerJoined(const QString& name, const QString& ip)
{
    const auto now = QDateTime::currentDateTime();
    auto& record = m_records[key(name)];
    record.name = name;
    if (!record.firstSeen.isValid()) {
        record.firstSeen = now;
    }
    record.lastSeen = now;
    if (!ip.isEmpty()) {
        record.lastIp = ip;
    }
    // "logged in" and "joined the game" are printed for the same join
    if (!m_sessionStart.contains(key(name))) {
        m_sessionStart.insert(key(name), now);
        record.sessions++;
    }
    scheduleSave();
    emit changed();
}

void PlayerHistory::closeSession(PlayerRecord& record, const QDateTime& now)
{
    auto start = m_sessionStart.take(key(record.name));
    if (start.isValid()) {
        record.onlineSeconds += qMax<qint64>(0, start.secsTo(now));
    }
    record.lastSeen = now;
}

void PlayerHistory::playerLeft(const QString& name)
{
    auto it = m_records.find(key(name));
    if (it == m_records.end()) {
        return;
    }
    closeSession(it.value(), QDateTime::currentDateTime());
    scheduleSave();
    emit changed();
}

void PlayerHistory::serverStopped()
{
    if (m_sessionStart.isEmpty()) {
        return;
    }
    const auto now = QDateTime::currentDateTime();
    for (const auto& name : m_sessionStart.keys()) {
        auto it = m_records.find(name);
        if (it != m_records.end()) {
            closeSession(it.value(), now);
        }
    }
    m_sessionStart.clear();
    save();
    emit changed();
}

PlayerRecords PlayerHistory::importLogs(const QString& logsFolder)
{
    static const QRegularExpression s_fileDate(R"(^(\d{4}-\d{2}-\d{2})-\d+\.log(\.gz)?$)");
    static const QRegularExpression s_time(R"(^\[(?:\d{2}[A-Za-z]{3}\d{4} )?(\d{2}:\d{2}:\d{2}))");

    PlayerRecords records;
    QHash<QString, QDateTime> open;
    QDir dir(logsFolder);
    // oldest first; the dated logs sort by name, latest.log is the newest
    auto files = dir.entryInfoList({ "*.log.gz", "*.log" }, QDir::Files, QDir::Name);
    std::stable_sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.fileName() != "latest.log" && b.fileName() == "latest.log";
    });
    for (const auto& file : files) {
        auto dateMatch = s_fileDate.match(file.fileName());
        // latest.log is named after nothing; it was started when the server last started
        const auto started = file.birthTime().isValid() ? file.birthTime() : file.lastModified();
        QDate date = dateMatch.hasMatch() ? QDate::fromString(dateMatch.captured(1), "yyyy-MM-dd") : started.date();
        if (!dateMatch.hasMatch() && file.fileName() != "latest.log") {
            continue;
        }
        QFile input(file.absoluteFilePath());
        if (!input.open(QIODevice::ReadOnly)) {
            continue;
        }
        QByteArray content = input.readAll();
        if (file.fileName().endsWith(".gz")) {
            QByteArray unpacked;
            if (!GZip::unzip(content, unpacked)) {
                continue;
            }
            content = unpacked;
        }
        QTime previous;
        for (const auto& rawLine : content.split('\n')) {
            const auto line = QString::fromUtf8(rawLine).trimmed();
            auto event = Output::parsePlayerEvent(line);
            if (!event) {
                continue;
            }
            auto timeMatch = s_time.match(line);
            if (!timeMatch.hasMatch()) {
                continue;
            }
            auto time = QTime::fromString(timeMatch.captured(1), "HH:mm:ss");
            // a log that goes past midnight
            if (previous.isValid() && time < previous) {
                date = date.addDays(1);
            }
            previous = time;
            const QDateTime when(date, time);
            auto& record = records[key(event->name)];
            record.name = event->name;
            if (event->kind == Output::PlayerEvent::Kind::Joined) {
                if (!record.firstSeen.isValid() || when < record.firstSeen) {
                    record.firstSeen = when;
                }
                if (!event->ip.isEmpty()) {
                    record.lastIp = event->ip;
                }
                if (!open.contains(key(event->name))) {
                    open.insert(key(event->name), when);
                    record.sessions++;
                }
            } else {
                auto start = open.take(key(event->name));
                if (start.isValid()) {
                    record.onlineSeconds += qMax<qint64>(0, start.secsTo(when));
                }
            }
            if (!record.lastSeen.isValid() || when > record.lastSeen) {
                record.lastSeen = when;
            }
        }
        // a log ends when the server stops, and with it every session
        open.clear();
    }
    return records;
}

}  // namespace Server
