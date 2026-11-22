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

#include <QDialog>
#include <QTimer>
#include <optional>

#include "server/PlayerData.h"

class ServerInstance;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;

/**
 * Shows and edits what the server stores about a player: health, food, experience, game mode,
 * position, inventories, effects, statistics and advancements.
 *
 * The data of players who are offline is edited in their data file. Players who are online have
 * their data in the server's memory, so changes are sent as console commands where there are any.
 */
class PlayerDataDialog : public QDialog {
    Q_OBJECT
   public:
    PlayerDataDialog(ServerInstance* instance, QString name, QString uuid, QWidget* parent = nullptr);

    /// world/playerdata/<uuid>.dat of the server
    static QString dataPath(ServerInstance* instance, const QString& uuid);

   private:
    enum class Inventory { Main, EnderChest };

    bool isOnline() const;
    void reload();
    void load();
    void fill();
    void updateMode();
    void fillItems(Inventory inventory);
    QList<Server::ItemStack> itemsOf(Inventory inventory) const;
    QTableWidget* table(Inventory inventory) const;
    void addItem(Inventory inventory);
    void removeItems(Inventory inventory);
    void clearItems(Inventory inventory);
    void apply();
    bool saveOffline(QString* error);
    void applyOnline();
    /// runs a command for this player; refreshes the data shortly after
    void command(const QString& command);
    /// the slot argument of /item for an item, empty if there is none
    QString itemCommandSlot(const Server::ItemStack& item, Inventory inventory) const;
    bool hasItemCommand() const;

    ServerInstance* m_instance;
    QString m_name;
    QString m_uuid;

    std::optional<Server::PlayerData> m_data;
    std::optional<Server::PlayerStats> m_stats;
    QList<Server::ItemStack> m_inventory;
    QList<Server::ItemStack> m_enderChest;
    bool m_statsChanged = false;
    bool m_filling = false;
    bool m_waitingForSave = false;
    QTimer m_saveTimeout;
    QTimer m_refreshTimer;
    QMetaObject::Connection m_outputConnection;

    QLabel* m_head;
    QLabel* m_title;
    QLabel* m_status;
    QLabel* m_mode;
    QTabWidget* m_tabs;

    QDoubleSpinBox* m_health;
    QPushButton* m_heal;
    QPushButton* m_kill;
    QSpinBox* m_food;
    QDoubleSpinBox* m_saturation;
    QPushButton* m_feed;
    QSpinBox* m_level;
    QSpinBox* m_progress;
    QLabel* m_totalXp;
    QComboBox* m_gameMode;
    QCheckBox* m_canFly;
    QDoubleSpinBox* m_x;
    QDoubleSpinBox* m_y;
    QDoubleSpinBox* m_z;
    QComboBox* m_dimension;
    QLabel* m_spawn;
    QLabel* m_effects;
    QPushButton* m_clearEffects;
    QLabel* m_history;

    QTableWidget* m_inventoryTable;
    QTableWidget* m_enderTable;
    QTreeWidget* m_statsTree;
    QLabel* m_statsSummary;
    QListWidget* m_advancements;

    QPushButton* m_apply;
    QPushButton* m_refresh;
};
