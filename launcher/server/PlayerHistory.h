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

#include <QDateTime>
#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <optional>

class ServerInstance;

namespace Server {

/// What the manager knows about a player from the server's console
struct PlayerRecord {
    QString name;
    QDateTime firstSeen;
    QDateTime lastSeen;
    QString lastIp;
    int sessions = 0;
    /// time on the server, as far as the manager saw it
    qint64 onlineSeconds = 0;
};

using PlayerRecords = QHash<QString, PlayerRecord>;

/**
 * When players were first and last on a server and where they connected from, kept in
 * player-history.json in the instance folder. The first time, it is filled from the old log files.
 */
class PlayerHistory : public QObject {
    Q_OBJECT
   public:
    explicit PlayerHistory(ServerInstance* instance);
    ~PlayerHistory() override;

    QList<PlayerRecord> records() const;
    std::optional<PlayerRecord> record(const QString& name) const;

    void playerJoined(const QString& name, const QString& ip);
    void playerLeft(const QString& name);
    /// closes the sessions of everyone still on the server
    void serverStopped();

    /// Reads the player joins and leaves of log files (latest.log and the gzipped older logs)
    static PlayerRecords importLogs(const QString& logsFolder);

   signals:
    void changed();

   private:
    QString path() const;
    void load();
    void save();
    void scheduleSave();
    void closeSession(PlayerRecord& record, const QDateTime& now);

    ServerInstance* m_instance;
    PlayerRecords m_records;
    QHash<QString, QDateTime> m_sessionStart;
    QTimer m_saveTimer;
    QFutureWatcher<PlayerRecords> m_import;
};

}  // namespace Server
