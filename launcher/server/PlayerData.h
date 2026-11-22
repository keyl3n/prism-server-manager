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
#include <QJsonObject>
#include <QList>
#include <QString>
#include <memory>
#include <optional>

namespace nbt {
class tag_compound;
}

namespace Server {

/// A stack of items in an inventory
struct ItemStack {
    /// "Slot" of the item in its list; for equipment of 1.21.5+ the slot names below are used instead
    int slot = 0;
    /// equipment slot of 1.21.5+ ("head", "chest", "legs", "feet", "offhand", "body", "saddle"), empty for list slots
    QString equipmentSlot;
    QString id;
    int count = 1;
    /// the rest of the item (enchantments, names, ...) as text, for display
    QString extra;
    /// the whole item as it was read, so saving keeps everything we don't edit
    std::shared_ptr<nbt::tag_compound> raw;
};

struct StatusEffect {
    QString id;
    int amplifier = 0;
    int durationTicks = 0;
};

/**
 * The data file of a player of a Java server (world/playerdata/<uuid>.dat): health, food, experience,
 * position, inventories and so on. Everything that isn't edited here is kept when it is saved.
 */
class PlayerData {
   public:
    PlayerData();
    ~PlayerData();
    PlayerData(PlayerData&&) noexcept;
    PlayerData& operator=(PlayerData&&) noexcept;

    static std::optional<PlayerData> load(const QString& path, QString* error = nullptr);
    bool save(const QString& path, QString* error = nullptr) const;

    int dataVersion() const;
    /// 1.20.5 and newer store items with components and an int count
    bool usesItemComponents() const;
    /// 1.21.5 and newer keep armor and the off hand in "equipment" instead of the inventory list
    bool usesEquipmentTag() const;

    double number(const QString& key, double fallback = 0) const;
    void setFloat(const QString& key, float value);
    void setInt(const QString& key, int value);
    QString string(const QString& key) const;

    double health() const { return number("Health", 20); }
    int foodLevel() const { return static_cast<int>(number("foodLevel", 20)); }
    double saturation() const { return number("foodSaturationLevel", 5); }
    int xpLevel() const { return static_cast<int>(number("XpLevel")); }
    /// progress to the next level, 0 to 1
    double xpProgress() const { return number("XpP"); }
    int xpTotal() const { return static_cast<int>(number("XpTotal")); }
    /// 0 survival, 1 creative, 2 adventure, 3 spectator
    int gameMode() const { return static_cast<int>(number("playerGameType")); }
    void setGameMode(int mode) { setInt("playerGameType", mode); }

    QList<double> position() const;
    void setPosition(double x, double y, double z);
    /// "minecraft:overworld"
    QString dimension() const;
    void setDimension(const QString& dimension);
    /// "x, y, z in dimension", empty if the player has no spawn point of their own
    QString spawnPoint() const;

    bool canFly() const;
    void setCanFly(bool canFly);

    QList<ItemStack> items(const QString& list) const;
    void setItems(const QString& list, const QList<ItemStack>& items);
    QList<ItemStack> equipment() const;
    void setEquipment(const QList<ItemStack>& items);

    QList<StatusEffect> effects() const;
    void clearEffects();

    /// first and last time the player was on the server, kept by Bukkit based servers
    QDateTime firstPlayed() const;
    QDateTime lastPlayed() const;
    QString lastKnownName() const;

   private:
    std::unique_ptr<nbt::tag_compound> m_root;
};

/// Name of an inventory slot ("Hotbar 1", "Helmet", "Off hand", ...)
QString slotName(const ItemStack& item, bool enderChest = false);

/// Where a world keeps its player files: world/players/{data,stats,advancements} since Minecraft 26.1,
/// world/{playerdata,stats,advancements} before that
struct PlayerFiles {
    QString dataFolder;
    QString statsFolder;
    QString advancementsFolder;

    static PlayerFiles of(const QString& worldFolder);
    QString data(const QString& uuid) const;
    QString stats(const QString& uuid) const;
    QString advancements(const QString& uuid) const;
};

/// The statistics of a player (world/stats/<uuid>.json)
struct PlayerStats {
    QJsonObject root;

    static std::optional<PlayerStats> load(const QString& path, QString* error = nullptr);
    bool save(const QString& path, QString* error = nullptr) const;

    /// category ("minecraft:custom", "minecraft:mined", ...) -> stat -> value
    QJsonObject categories() const;
    qint64 value(const QString& category, const QString& stat) const;
    void setValue(const QString& category, const QString& stat, qint64 value);
    /// time played in seconds, -1 if unknown
    qint64 playTimeSeconds() const;
};

/// Readable name of a statistic: "minecraft:walk_one_cm" -> "Walk one cm"
QString statName(const QString& id);

/// The advancements a player has made (world/advancements/<uuid>.json), without recipes
QStringList completedAdvancements(const QString& path);

}  // namespace Server
