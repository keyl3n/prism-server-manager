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

/// Online players, operators, whitelist and bans of a Java server.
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
    struct ListTab {
        Server::PlayerList list;
        QTreeWidget* tree = nullptr;
        QPushButton* removeButton = nullptr;
        QList<Server::PlayerEntry> entries;
    };

    QWidget* createOnlineTab();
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
    QLabel* m_hint = nullptr;
    QFileSystemWatcher* m_watcher = nullptr;
    QTimer* m_refreshTimer = nullptr;
    NetJob::Ptr m_lookupJob;
};
