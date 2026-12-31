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

#include <QString>
#include <QStringList>
#include <optional>

#include "PlayerData.h"

class ServerInstance;

/// Changing the data of players: in their file while they are offline, with console commands while they are on the server
namespace Server {

/// survival, creative, adventure, spectator
const QStringList& gameModeIds();

/// The experience it takes to get from a level to the next one
int xpForNextLevel(int level);
/// The experience it takes to reach a level
int xpForLevel(int level);

/// "minecraft:story/mine_stone" -> "Story: mine stone"
QString readableId(QString id);
/// What the value of a statistic means: "1.2 km", "3 hours". Empty if it is just a number.
QString statMeaning(const QString& stat, qint64 value);

struct PlayerChanges {
    // these can only be changed in the file
    std::optional<double> health;
    std::optional<int> food;
    std::optional<double> saturation;
    std::optional<bool> canFly;

    int level = 0;
    int progress = 0;  //!< percent of the way to the next level
    int gameMode = 0;
    double x = 0;
    double y = 0;
    double z = 0;
    QString dimension;
};

/// The percentage of the way to the next level
int xpPercent(const PlayerData& data);
void applyChanges(PlayerData& data, const PlayerChanges& changes);
/// The commands that make the changes for a player who is on the server
QStringList changeCommands(const PlayerData& data, const PlayerChanges& changes, const QString& player);

/// Saves the data of a player who isn't on the server. The old file is kept next to it, like the game does.
bool savePlayerData(const PlayerData& data, const QString& path, QString* error);

/// The command that takes an item away from a player on the server, empty if this version of the game has none
QString removeItemCommand(const QString& gameVersion, const QString& player, const ItemStack& item, bool enderChest);
/// The commands that empty an inventory
QStringList clearItemsCommands(const QString& gameVersion, const QString& player, bool enderChest);

/// The slots of an inventory that have nothing in them
QList<ItemStack> freeSlots(const QList<ItemStack>& items, bool enderChest, bool usesEquipmentTag);
/// In the order of the inventory: hotbar, inventory, armor, off hand
void sortItems(QList<ItemStack>& items);

}  // namespace Server
