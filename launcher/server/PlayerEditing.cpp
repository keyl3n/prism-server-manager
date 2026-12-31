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

#include "PlayerEditing.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QLocale>
#include <algorithm>
#include <cmath>

#include "MMCTime.h"
#include "Version.h"

namespace Server {

namespace {
/// The slot in the arguments of /item, empty if there is none
QString itemCommandSlot(const ItemStack& item, bool enderChest)
{
    if (enderChest) {
        return QString("enderchest.%1").arg(item.slot);
    }
    if (!item.equipmentSlot.isEmpty()) {
        static const QHash<QString, QString> s_slots = { { "head", "armor.head" },   { "chest", "armor.chest" }, { "legs", "armor.legs" },
                                                          { "feet", "armor.feet" },   { "offhand", "weapon.offhand" },
                                                          { "body", "armor.body" },   { "saddle", "saddle" } };
        return s_slots.value(item.equipmentSlot);
    }
    if (item.slot >= 0 && item.slot <= 8) {
        return QString("hotbar.%1").arg(item.slot);
    }
    if (item.slot >= 9 && item.slot <= 35) {
        return QString("inventory.%1").arg(item.slot - 9);
    }
    switch (item.slot) {
        case 100:
            return "armor.feet";
        case 101:
            return "armor.legs";
        case 102:
            return "armor.chest";
        case 103:
            return "armor.head";
        case -106:
            return "weapon.offhand";
        default:
            return {};
    }
}
}  // namespace

const QStringList& gameModeIds()
{
    static const QStringList s_ids = { "survival", "creative", "adventure", "spectator" };
    return s_ids;
}

int xpForNextLevel(int level)
{
    if (level <= 15) {
        return 2 * level + 7;
    }
    if (level <= 30) {
        return 5 * level - 38;
    }
    return 9 * level - 158;
}

int xpForLevel(int level)
{
    if (level <= 16) {
        return level * level + 6 * level;
    }
    if (level <= 31) {
        return static_cast<int>(2.5 * level * level - 40.5 * level + 360);
    }
    return static_cast<int>(4.5 * level * level - 162.5 * level + 2220);
}

QString readableId(QString id)
{
    // "minecraft:story/mine_stone" -> "Story: mine stone"
    id = id.section(':', -1);
    id.replace('_', ' ');
    if (id.contains('/')) {
        auto group = id.section('/', 0, 0);
        id = id.section('/', 1);
        if (!group.isEmpty()) {
            group[0] = group[0].toUpper();
        }
        return group + ": " + id;
    }
    if (!id.isEmpty()) {
        id[0] = id[0].toUpper();
    }
    return id;
}

QString statMeaning(const QString& stat, qint64 value)
{
    if (stat.endsWith("_one_cm")) {
        return value >= 100000 ? QObject::tr("%1 km").arg(QLocale().toString(value / 100000.0, 'f', 2))
                               : QObject::tr("%1 m").arg(QLocale().toString(value / 100.0, 'f', 1));
    }
    if (stat.endsWith("play_time") || stat.endsWith("play_one_minute") || stat.endsWith("total_world_time") || stat.contains("time_since")) {
        return Time::prettifyDuration(value / 20);
    }
    if (stat.startsWith("minecraft:damage")) {
        return QObject::tr("%1 hearts").arg(QLocale().toString(value / 20.0, 'f', 1));
    }
    return {};
}

int xpPercent(const PlayerData& data)
{
    return qBound(0, static_cast<int>(std::floor(data.xpProgress() * 100)), 99);
}

void applyChanges(PlayerData& data, const PlayerChanges& changes)
{
    if (changes.health) {
        data.setFloat("Health", static_cast<float>(*changes.health));
    }
    if (changes.food) {
        data.setInt("foodLevel", *changes.food);
    }
    if (changes.saturation) {
        data.setFloat("foodSaturationLevel", static_cast<float>(*changes.saturation));
    }
    if (changes.canFly) {
        data.setCanFly(*changes.canFly);
    }
    const double progress = changes.progress / 100.0;
    data.setInt("XpLevel", changes.level);
    data.setFloat("XpP", static_cast<float>(progress));
    data.setInt("XpTotal", xpForLevel(changes.level) + qRound(progress * xpForNextLevel(changes.level)));
    data.setGameMode(changes.gameMode);
    data.setPosition(changes.x, changes.y, changes.z);
    data.setDimension(changes.dimension);
}

QStringList changeCommands(const PlayerData& data, const PlayerChanges& changes, const QString& player)
{
    QStringList commands;
    if (changes.level != data.xpLevel()) {
        commands << QString("xp set %1 %2 levels").arg(player).arg(changes.level);
    }
    if (changes.level != data.xpLevel() || changes.progress != xpPercent(data)) {
        commands << QString("xp set %1 %2 points").arg(player).arg(qRound(changes.progress / 100.0 * xpForNextLevel(changes.level)));
    }
    if (changes.gameMode != data.gameMode()) {
        commands << QString("gamemode %1 %2").arg(gameModeIds().value(changes.gameMode, "survival"), player);
    }
    const auto position = data.position();
    const bool moved = position.size() != 3 || std::abs(position[0] - changes.x) > 0.01 || std::abs(position[1] - changes.y) > 0.01 ||
                       std::abs(position[2] - changes.z) > 0.01 || changes.dimension != data.dimension();
    if (moved) {
        const auto number = [](double value) { return QString::number(value, 'f', 2); };
        commands << QString("execute in %1 run tp %2 %3 %4 %5")
                        .arg(changes.dimension, player, number(changes.x), number(changes.y), number(changes.z));
    }
    return commands;
}

bool savePlayerData(const PlayerData& data, const QString& path, QString* error)
{
    QFile::remove(path + "_old");
    QFile::copy(path, path + "_old");
    return data.save(path, error);
}

QString removeItemCommand(const QString& gameVersion, const QString& player, const ItemStack& item, bool enderChest)
{
    const Version version(gameVersion);
    const auto slot = itemCommandSlot(item, enderChest);
    if (slot.isEmpty() || version < Version("1.13")) {
        return {};
    }
    return version >= Version("1.17") ? QString("item replace entity %1 %2 with minecraft:air").arg(player, slot)
                                      : QString("replaceitem entity %1 %2 minecraft:air").arg(player, slot);
}

QStringList clearItemsCommands(const QString& gameVersion, const QString& player, bool enderChest)
{
    if (!enderChest) {
        return { "clear " + player };
    }
    QStringList commands;
    if (Version(gameVersion) >= Version("1.17")) {
        for (int slot = 0; slot < 27; slot++) {
            commands << QString("item replace entity %1 enderchest.%2 with minecraft:air").arg(player).arg(slot);
        }
    }
    return commands;
}

QList<ItemStack> freeSlots(const QList<ItemStack>& items, bool enderChest, bool usesEquipmentTag)
{
    QList<ItemStack> free;
    const auto addSlot = [&](int slot) {
        if (std::ranges::none_of(items, [slot](const ItemStack& item) { return item.equipmentSlot.isEmpty() && item.slot == slot; })) {
            ItemStack stack;
            stack.slot = slot;
            free.append(stack);
        }
    };
    for (int slot = 0; slot < (enderChest ? 27 : 36); slot++) {
        addSlot(slot);
    }
    if (enderChest) {
        return free;
    }
    if (!usesEquipmentTag) {
        for (const int slot : { 103, 102, 101, 100, -106 }) {
            addSlot(slot);
        }
        return free;
    }
    for (const QString equipment : { "head", "chest", "legs", "feet", "offhand" }) {
        if (std::ranges::none_of(items, [&](const ItemStack& item) { return item.equipmentSlot == equipment; })) {
            ItemStack stack;
            stack.equipmentSlot = equipment;
            free.append(stack);
        }
    }
    return free;
}

void sortItems(QList<ItemStack>& items)
{
    const auto order = [](const ItemStack& item) { return item.equipmentSlot.isEmpty() ? (item.slot < 0 ? 1000 - item.slot : item.slot) : 500; };
    std::ranges::stable_sort(items, [&](const ItemStack& a, const ItemStack& b) { return order(a) < order(b); });
}

}  // namespace Server
