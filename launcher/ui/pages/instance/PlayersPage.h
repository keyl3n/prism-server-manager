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
#include <QWidget>

#include <functional>

#include "net/NetJob.h"
#include "server/PlayerLists.h"
#include "ui/pages/BasePage.h"

class ServerInstance;
class QCheckBox;
class QFileSystemWatcher;
class QLabel;
class QListWidget;
class QPushButton;
class QTimer;
class QTreeWidget;

/// Online and known players, operators, whitelist and bans of a Java server.
/// Right-clicking a player opens their data (health, items, statistics, ...).
/// While the server runs, changes are sent as console commands so the server stays in sync;
/// otherwise the JSON files are edited directly.
class PlayersPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit PlayersPage(ServerInstance* instance, QWidget* parent = nullptr);
    ~PlayersPage() override = default;

    QString displayName() const override { return tr("Players"); }
    QIcon icon() const override { return QIcon::fromTheme("accounts"); }
    QString id() const override { return "players"; }
    QString helpPage() const override { return "Server-players"; }
    bool shouldDisplay() const override;
    void openedImpl() override;
    void closedImpl() override;

   private slots:
    void refresh();
    void updateControls();
    void scheduleRefresh();

   private:
    /// a player the server has seen, with what is known about them
    struct KnownPlayer {
        QString name;
        QString uuid;
        bool online = false;
        QStringList lists;
        QDateTime firstSeen;
        QDateTime lastSeen;
        QString lastIp;
        qint64 playSeconds = -1;
        int sessions = 0;
    };

    struct ListTab {
        Server::PlayerList list;
        QTreeWidget* tree = nullptr;
        QPushButton* removeButton = nullptr;
        QList<Server::PlayerEntry> entries;
    };

    QWidget* createOnlineTab();
    QWidget* createAllPlayersTab();
    void refreshKnownPlayers();
    void refreshHeads();
    /// UUID of a player: from the server's caches and lists, or the offline UUID of offline mode servers
    QString uuidFor(const QString& name) const;
    void showPlayerMenu(const QString& name, const QPoint& globalPosition);
    void openPlayerData(const QString& name);
    QWidget* createListTab(ListTab& tab);
    void fillTree(ListTab& tab);
    ListTab& tab(Server::PlayerList list);
    QString listPath(Server::PlayerList list) const;
    bool isRunning() const;

    void addTo(Server::PlayerList list);
    void addTo(Server::PlayerList list, const QString& nameOrIp, const QString& reason);
    void removeSelected(ListTab& tab);
    void addOffline(Server::PlayerList list, const QString& name, const QString& uuid, const QString& reason);
    /// Finds the UUID of a player the way the server would (Mojang account or offline UUID)
    void resolvePlayer(const QString& name, std::function<void(const QString& name, const QString& uuid)> callback);
    QStringList selectedOnlinePlayers() const;
    void setWhitelistEnabled(bool enabled);
    void runCommand(const QString& command);

    ServerInstance* m_instance;
    QList<ListTab> m_tabs;
    QListWidget* m_online = nullptr;
    QList<QPushButton*> m_onlineButtons;
    QCheckBox* m_whitelistEnabled = nullptr;
    QTreeWidget* m_allPlayers = nullptr;
    QList<KnownPlayer> m_known;
    QLabel* m_hint = nullptr;
    QFileSystemWatcher* m_watcher = nullptr;
    QTimer* m_refreshTimer = nullptr;
    NetJob::Ptr m_lookupJob;
};
