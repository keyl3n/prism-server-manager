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
#include <QList>
#include <QObject>
#include <QPair>
#include <QStringList>
#include <QTimer>
#include <optional>

class ServerInstance;

/**
 * LuckPerms, the permissions plugin: its groups, users and tracks.
 *
 * The data comes from "lp export", which works with every storage type LuckPerms has (the default H2
 * database can't be read by anything else), and changes are made with its commands. Both need the
 * server to run; while it doesn't, the last export is shown.
 */
namespace Server::LuckPerms {

/// One entry of a group or user: a permission, a parent group, a prefix, ...
struct Node {
    /// "permission", "inheritance", "prefix", "suffix", "meta", "weight", "display_name", "regex_permission", ...
    QString type;
    QString key;
    bool value = true;
    /// where the node applies, e.g. server=lobby; empty is everywhere ("global")
    QList<QPair<QString, QString>> context;
    /// when a temporary node runs out, in seconds since 1970; 0 for permanent nodes
    qint64 expiry = 0;

    bool isTemporary() const { return expiry > 0; }
    /// the context as arguments of a LuckPerms command: server=lobby world=nether
    QStringList contextArguments() const;
    /// the context for people: "server=lobby, world=nether", or empty for everywhere
    QString contextText() const;

    /// inheritance: the parent group
    QString group() const;
    /// prefix and suffix: the priority and the text
    int priority() const;
    QString text() const;
    /// meta: the key and the value
    QString metaKey() const;
    QString metaValue() const;
};

/// A group or a user
struct Holder {
    QList<Node> nodes;

    QList<Node> parents() const;
    /// permissions, including regular expression permissions
    QList<Node> permissions() const;
    /// prefixes, suffixes and meta values
    QList<Node> chatMeta() const;
};

struct Group : Holder {
    QString name;
    int weight() const;
    QString displayName() const;
};

struct User : Holder {
    QString uuid;
    QString username;
    QString primaryGroup;
    /// the username, or the UUID if the name isn't known
    QString identifier() const { return username.isEmpty() ? uuid : username; }
};

struct Track {
    QString name;
    QStringList groups;
};

struct Data {
    QDateTime generatedAt;
    /// heaviest group first
    QList<Group> groups;
    QList<User> users;
    QList<Track> tracks;

    /// Reads the JSON of an export (LuckPerms 5)
    static std::optional<Data> parse(const QByteArray& json, QString* error = nullptr);
    /// Reads an export file (gzipped JSON)
    static std::optional<Data> load(const QString& path, QString* error = nullptr);

    const Group* group(const QString& name) const;
    const User* user(const QString& uuid) const;
    const Track* track(const QString& name) const;
};

/// An argument of a LuckPerms command, quoted if it has spaces in it
QString argument(const QString& text);

/**
 * Keeps the LuckPerms data of a server current: exports it again every 30 seconds while something
 * watches it, and a moment after changes. The export's own messages are kept out of the console.
 */
class Manager : public QObject {
    Q_OBJECT
   public:
    explicit Manager(ServerInstance* instance);

    /// true if LuckPerms is among the plugins or mods of the server
    bool isInstalled() const;
    /// "lp", or "lpv" on Velocity
    QString command() const;
    /// true while the server runs, so the data is current and can be changed
    bool isLive() const;
    bool isRefreshing() const { return m_exporting; }
    const std::optional<Data>& data() const { return m_data; }
    QDateTime updated() const { return m_updated; }
    QString error() const { return m_error; }
    /// what LuckPerms answered to the last commands
    QStringList replies() const { return m_replies; }

    /// Refreshes every 30 seconds while at least one watcher wants it
    void watch(bool watch);
    void refresh();
    /// Sends LuckPerms commands (without "lp"), shows the answers and refreshes afterwards
    bool run(const QStringList& commands);

    /// Looks at a line of server output. Returns true for the messages of our export, which the console doesn't show.
    bool consumeLine(const QString& line);

   signals:
    void changed();
    void repliesChanged();

   private:
    void serverStateChanged();
    void startExport();
    void finishExport(const QString& path);
    void failExport(const QString& error);
    void loadLastExport();
    QStringList dataFolders() const;

    ServerInstance* m_instance;
    std::optional<Data> m_data;
    QDateTime m_updated;
    QString m_error;
    QString m_exportPath;
    QStringList m_replies;

    int m_watchers = 0;
    bool m_exporting = false;
    bool m_retried = false;
    QTimer m_autoRefresh;
    QTimer m_exportTimeout;
    QTimer m_afterChange;
    QTimer m_replyWindow;
};

}  // namespace Server::LuckPerms
