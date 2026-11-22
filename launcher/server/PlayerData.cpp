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

#include "PlayerData.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QObject>
#include <QSaveFile>
#include <sstream>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <nbt_tags.h>
#include <text/json_formatter.h>

#include "GZip.h"

namespace Server {

namespace {
// data versions of the releases that changed the player data format
constexpr int s_itemComponentsVersion = 3837;  // 1.20.5
constexpr int s_equipmentVersion = 4325;       // 1.21.5

double toNumber(const nbt::value& value, double fallback)
{
    if (!value) {
        return fallback;
    }
    switch (value.get_type()) {
        case nbt::tag_type::Byte:
            return value.as<nbt::tag_byte>().get();
        case nbt::tag_type::Short:
            return value.as<nbt::tag_short>().get();
        case nbt::tag_type::Int:
            return value.as<nbt::tag_int>().get();
        case nbt::tag_type::Long:
            return static_cast<double>(value.as<nbt::tag_long>().get());
        case nbt::tag_type::Float:
            return value.as<nbt::tag_float>().get();
        case nbt::tag_type::Double:
            return value.as<nbt::tag_double>().get();
        default:
            return fallback;
    }
}

QString toString(const nbt::value& value)
{
    if (!value || value.get_type() != nbt::tag_type::String) {
        return {};
    }
    return QString::fromStdString(value.as<nbt::tag_string>().get());
}

double numberAt(const nbt::tag_compound& parent, const std::string& key, double fallback)
{
    return parent.has_key(key) ? toNumber(parent.at(key), fallback) : fallback;
}

QString stringAt(const nbt::tag_compound& parent, const std::string& key)
{
    return parent.has_key(key) ? toString(parent.at(key)) : QString();
}

const nbt::tag_compound* compound(const nbt::tag_compound& parent, const std::string& key)
{
    if (!parent.has_key(key, nbt::tag_type::Compound)) {
        return nullptr;
    }
    return &parent.at(key).as<nbt::tag_compound>();
}

QString describe(const nbt::tag& tag)
{
    std::ostringstream stream;
    nbt::text::json_formatter().print(stream, tag);
    auto text = QString::fromStdString(stream.str()).simplified();
    if (text.size() > 300) {
        text = text.left(300) + "...";
    }
    return text;
}

ItemStack readItem(const nbt::tag_compound& item, bool components)
{
    ItemStack stack;
    stack.slot = static_cast<int>(numberAt(item, "Slot", 0));
    stack.id = stringAt(item, "id");
    if (item.has_key("count")) {
        stack.count = static_cast<int>(toNumber(item.at("count"), 1));
    } else if (item.has_key("Count")) {
        stack.count = static_cast<int>(toNumber(item.at("Count"), 1));
    }
    const char* extraKey = components ? "components" : "tag";
    if (item.has_key(extraKey)) {
        stack.extra = describe(item.at(extraKey).get());
    }
    stack.raw = std::shared_ptr<nbt::tag_compound>(static_cast<nbt::tag_compound*>(item.clone().release()));
    return stack;
}

nbt::tag_compound writeItem(const ItemStack& stack, bool components, bool withSlot)
{
    nbt::tag_compound item;
    if (stack.raw) {
        item = *stack.raw;
    }
    item.put("id", nbt::tag_string(stack.id.toStdString()));
    if (components) {
        item.erase("Count");
        item.put("count", nbt::tag_int(stack.count));
    } else {
        item.erase("count");
        item.put("Count", nbt::tag_byte(static_cast<int8_t>(qBound(-128, stack.count, 127))));
    }
    if (withSlot) {
        item.put("Slot", nbt::tag_byte(static_cast<int8_t>(stack.slot)));
    } else {
        item.erase("Slot");
    }
    return item;
}
}  // namespace

PlayerData::PlayerData() : m_root(std::make_unique<nbt::tag_compound>()) {}
PlayerData::~PlayerData() = default;
PlayerData::PlayerData(PlayerData&&) noexcept = default;
PlayerData& PlayerData::operator=(PlayerData&&) noexcept = default;

std::optional<PlayerData> PlayerData::load(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return std::nullopt;
    }
    QByteArray data;
    if (!GZip::unzip(file.readAll(), data)) {
        if (error) {
            *error = QObject::tr("The file is not compressed with gzip.");
        }
        return std::nullopt;
    }
    std::istringstream stream(std::string(data.constData(), data.size()));
    try {
        auto pair = nbt::io::read_compound(stream);
        if (!pair.second) {
            if (error) {
                *error = QObject::tr("The file is empty.");
            }
            return std::nullopt;
        }
        PlayerData player;
        player.m_root = std::move(pair.second);
        return player;
    } catch (const std::exception& e) {
        if (error) {
            *error = QString::fromUtf8(e.what());
        }
        return std::nullopt;
    }
}

bool PlayerData::save(const QString& path, QString* error) const
{
    std::ostringstream stream;
    try {
        nbt::io::write_tag("", *m_root, stream);
    } catch (const std::exception& e) {
        if (error) {
            *error = QString::fromUtf8(e.what());
        }
        return false;
    }
    const auto raw = stream.str();
    QByteArray compressed;
    if (!GZip::zip(QByteArray(raw.data(), static_cast<qsizetype>(raw.size())), compressed)) {
        if (error) {
            *error = QObject::tr("Couldn't compress the data.");
        }
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(compressed) != compressed.size() || !file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

int PlayerData::dataVersion() const
{
    return static_cast<int>(number("DataVersion"));
}

bool PlayerData::usesItemComponents() const
{
    return dataVersion() >= s_itemComponentsVersion;
}

bool PlayerData::usesEquipmentTag() const
{
    return m_root->has_key("equipment", nbt::tag_type::Compound) || dataVersion() >= s_equipmentVersion;
}

double PlayerData::number(const QString& key, double fallback) const
{
    const auto name = key.toStdString();
    if (!m_root->has_key(name)) {
        return fallback;
    }
    return toNumber(m_root->at(name), fallback);
}

void PlayerData::setFloat(const QString& key, float value)
{
    m_root->put(key.toStdString(), nbt::tag_float(value));
}

void PlayerData::setInt(const QString& key, int value)
{
    m_root->put(key.toStdString(), nbt::tag_int(value));
}

QString PlayerData::string(const QString& key) const
{
    const auto name = key.toStdString();
    return m_root->has_key(name) ? toString(m_root->at(name)) : QString();
}

QList<double> PlayerData::position() const
{
    QList<double> result;
    if (m_root->has_key("Pos", nbt::tag_type::List)) {
        for (const auto& value : m_root->at("Pos").as<nbt::tag_list>()) {
            result.append(toNumber(value, 0));
        }
    }
    return result;
}

void PlayerData::setPosition(double x, double y, double z)
{
    m_root->put("Pos", nbt::tag_list{ x, y, z });
}

QString PlayerData::dimension() const
{
    if (!m_root->has_key("Dimension")) {
        return "minecraft:overworld";
    }
    const auto& value = m_root->at("Dimension");
    if (value.get_type() == nbt::tag_type::String) {
        return toString(value);
    }
    // before 1.16 dimensions were numbers
    switch (static_cast<int>(toNumber(value, 0))) {
        case -1:
            return "minecraft:the_nether";
        case 1:
            return "minecraft:the_end";
        default:
            return "minecraft:overworld";
    }
}

void PlayerData::setDimension(const QString& dimension)
{
    if (m_root->has_key("Dimension") && m_root->at("Dimension").get_type() != nbt::tag_type::String) {
        int id = 0;
        if (dimension == "minecraft:the_nether") {
            id = -1;
        } else if (dimension == "minecraft:the_end") {
            id = 1;
        }
        m_root->put("Dimension", nbt::tag_int(id));
        return;
    }
    m_root->put("Dimension", nbt::tag_string(dimension.toStdString()));
}

QString PlayerData::spawnPoint() const
{
    // 1.21.5 and newer: respawn: {pos: [I; x, y, z], dimension: "..."}
    if (const auto* respawn = compound(*m_root, "respawn")) {
        QStringList coordinates;
        if (respawn->has_key("pos", nbt::tag_type::Int_Array)) {
            for (auto value : respawn->at("pos").as<nbt::tag_int_array>()) {
                coordinates << QString::number(value);
            }
        }
        auto dimension = respawn->has_key("dimension") ? toString(respawn->at("dimension")) : QString("minecraft:overworld");
        return QObject::tr("%1 in %2").arg(coordinates.join(", "), dimension);
    }
    if (m_root->has_key("SpawnX") && m_root->has_key("SpawnY") && m_root->has_key("SpawnZ")) {
        auto dimension = string("SpawnDimension");
        return QObject::tr("%1, %2, %3 in %4")
            .arg(number("SpawnX"))
            .arg(number("SpawnY"))
            .arg(number("SpawnZ"))
            .arg(dimension.isEmpty() ? QString("minecraft:overworld") : dimension);
    }
    return {};
}

bool PlayerData::canFly() const
{
    if (const auto* abilities = compound(*m_root, "abilities"); abilities && abilities->has_key("mayfly")) {
        return toNumber(abilities->at("mayfly"), 0) != 0;
    }
    return false;
}

void PlayerData::setCanFly(bool canFly)
{
    if (!m_root->has_key("abilities", nbt::tag_type::Compound)) {
        m_root->put("abilities", nbt::tag_compound());
    }
    auto& abilities = m_root->at("abilities").as<nbt::tag_compound>();
    abilities.put("mayfly", nbt::tag_byte(canFly ? 1 : 0));
    if (!canFly) {
        abilities.put("flying", nbt::tag_byte(0));
    }
}

QList<ItemStack> PlayerData::items(const QString& list) const
{
    QList<ItemStack> result;
    const auto key = list.toStdString();
    if (!m_root->has_key(key, nbt::tag_type::List)) {
        return result;
    }
    const bool components = usesItemComponents();
    for (const auto& value : m_root->at(key).as<nbt::tag_list>()) {
        if (value.get_type() == nbt::tag_type::Compound) {
            result.append(readItem(value.as<nbt::tag_compound>(), components));
        }
    }
    return result;
}

void PlayerData::setItems(const QString& list, const QList<ItemStack>& items)
{
    const bool components = usesItemComponents();
    nbt::tag_list result(nbt::tag_type::Compound);
    for (const auto& item : items) {
        if (item.id.isEmpty() || item.count <= 0) {
            continue;
        }
        result.push_back(writeItem(item, components, true));
    }
    m_root->put(list.toStdString(), std::move(result));
}

QList<ItemStack> PlayerData::equipment() const
{
    QList<ItemStack> result;
    const auto* equipment = compound(*m_root, "equipment");
    if (!equipment) {
        return result;
    }
    for (const auto& [slot, value] : *equipment) {
        if (value.get_type() != nbt::tag_type::Compound) {
            continue;
        }
        auto item = readItem(value.as<nbt::tag_compound>(), true);
        item.equipmentSlot = QString::fromStdString(slot);
        result.append(item);
    }
    return result;
}

void PlayerData::setEquipment(const QList<ItemStack>& items)
{
    nbt::tag_compound equipment;
    for (const auto& item : items) {
        if (item.id.isEmpty() || item.count <= 0 || item.equipmentSlot.isEmpty()) {
            continue;
        }
        equipment.put(item.equipmentSlot.toStdString(), writeItem(item, true, false));
    }
    if (equipment.size() == 0) {
        m_root->erase("equipment");
    } else {
        m_root->put("equipment", std::move(equipment));
    }
}

QList<StatusEffect> PlayerData::effects() const
{
    QList<StatusEffect> result;
    // 1.20.2 and newer: active_effects: [{id: "minecraft:speed", amplifier: 0b, duration: 100}]
    // older versions: ActiveEffects: [{Id: 1b, Amplifier: 0b, Duration: 100}]
    for (const std::string key : { "active_effects", "ActiveEffects" }) {
        if (!m_root->has_key(key, nbt::tag_type::List)) {
            continue;
        }
        for (const auto& value : m_root->at(key).as<nbt::tag_list>()) {
            if (value.get_type() != nbt::tag_type::Compound) {
                continue;
            }
            const auto& effect = value.as<nbt::tag_compound>();
            StatusEffect entry;
            if (effect.has_key("id")) {
                entry.id = effect.at("id").get_type() == nbt::tag_type::String ? toString(effect.at("id"))
                                                                                : QString("#%1").arg(toNumber(effect.at("id"), 0));
            } else if (effect.has_key("Id")) {
                entry.id = QString("#%1").arg(toNumber(effect.at("Id"), 0));
            }
            for (const std::string amplifier : { "amplifier", "Amplifier" }) {
                if (effect.has_key(amplifier)) {
                    entry.amplifier = static_cast<int>(toNumber(effect.at(amplifier), 0));
                }
            }
            for (const std::string duration : { "duration", "Duration" }) {
                if (effect.has_key(duration)) {
                    entry.durationTicks = static_cast<int>(toNumber(effect.at(duration), 0));
                }
            }
            result.append(entry);
        }
    }
    return result;
}

void PlayerData::clearEffects()
{
    m_root->erase("active_effects");
    m_root->erase("ActiveEffects");
}

QDateTime PlayerData::firstPlayed() const
{
    if (const auto* bukkit = compound(*m_root, "bukkit"); bukkit && bukkit->has_key("firstPlayed")) {
        return QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(toNumber(bukkit->at("firstPlayed"), 0)));
    }
    return {};
}

QDateTime PlayerData::lastPlayed() const
{
    if (const auto* bukkit = compound(*m_root, "bukkit"); bukkit && bukkit->has_key("lastPlayed")) {
        return QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(toNumber(bukkit->at("lastPlayed"), 0)));
    }
    return {};
}

QString PlayerData::lastKnownName() const
{
    if (const auto* bukkit = compound(*m_root, "bukkit"); bukkit && bukkit->has_key("lastKnownName")) {
        return toString(bukkit->at("lastKnownName"));
    }
    return {};
}

QString slotName(const ItemStack& item, bool enderChest)
{
    if (!item.equipmentSlot.isEmpty()) {
        static const QHash<QString, QString> s_names = {
            { "head", QObject::tr("Helmet") },     { "chest", QObject::tr("Chestplate") }, { "legs", QObject::tr("Leggings") },
            { "feet", QObject::tr("Boots") },      { "offhand", QObject::tr("Off hand") }, { "body", QObject::tr("Body") },
            { "saddle", QObject::tr("Saddle") },
        };
        return s_names.value(item.equipmentSlot, item.equipmentSlot);
    }
    if (enderChest) {
        return QObject::tr("Slot %1").arg(item.slot + 1);
    }
    if (item.slot >= 0 && item.slot <= 8) {
        return QObject::tr("Hotbar %1").arg(item.slot + 1);
    }
    if (item.slot >= 9 && item.slot <= 35) {
        return QObject::tr("Inventory %1").arg(item.slot - 8);
    }
    switch (item.slot) {
        case 100:
            return QObject::tr("Boots");
        case 101:
            return QObject::tr("Leggings");
        case 102:
            return QObject::tr("Chestplate");
        case 103:
            return QObject::tr("Helmet");
        case -106:
            return QObject::tr("Off hand");
        default:
            return QObject::tr("Slot %1").arg(item.slot);
    }
}

PlayerFiles PlayerFiles::of(const QString& worldFolder)
{
    const QDir world(worldFolder);
    const bool modern = world.exists("players") || !world.exists("playerdata");
    // a world without any player yet gets the layout of the newer versions only if it has the newer dimension folders
    const bool fresh = !world.exists("players") && !world.exists("playerdata");
    if (modern && (!fresh || world.exists("dimensions"))) {
        return { world.filePath("players/data"), world.filePath("players/stats"), world.filePath("players/advancements") };
    }
    return { world.filePath("playerdata"), world.filePath("stats"), world.filePath("advancements") };
}

QString PlayerFiles::data(const QString& uuid) const
{
    return QDir(dataFolder).filePath(uuid + ".dat");
}

QString PlayerFiles::stats(const QString& uuid) const
{
    return QDir(statsFolder).filePath(uuid + ".json");
}

QString PlayerFiles::advancements(const QString& uuid) const
{
    return QDir(advancementsFolder).filePath(uuid + ".json");
}

std::optional<PlayerStats> PlayerStats::load(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return std::nullopt;
    }
    QJsonParseError parseError;
    auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = parseError.errorString();
        }
        return std::nullopt;
    }
    return PlayerStats{ document.object() };
}

bool PlayerStats::save(const QString& path, QString* error) const
{
    QSaveFile file(path);
    auto data = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

QJsonObject PlayerStats::categories() const
{
    return root.value("stats").toObject();
}

qint64 PlayerStats::value(const QString& category, const QString& stat) const
{
    return categories().value(category).toObject().value(stat).toInteger(-1);
}

void PlayerStats::setValue(const QString& category, const QString& stat, qint64 value)
{
    auto stats = root.value("stats").toObject();
    auto group = stats.value(category).toObject();
    group[stat] = value;
    stats[category] = group;
    root["stats"] = stats;
}

qint64 PlayerStats::playTimeSeconds() const
{
    // in ticks; play_one_minute was renamed to play_time in 1.17
    for (const auto& stat : { "minecraft:play_time", "minecraft:play_one_minute" }) {
        auto ticks = value("minecraft:custom", stat);
        if (ticks >= 0) {
            return ticks / 20;
        }
    }
    // before 1.13
    if (root.contains("stat.playOneMinute")) {
        return root.value("stat.playOneMinute").toInteger() / 20;
    }
    return -1;
}

QString statName(const QString& id)
{
    auto name = id.section(':', -1);
    name.replace('_', ' ').replace('.', ' ');
    if (!name.isEmpty()) {
        name[0] = name[0].toUpper();
    }
    return name;
}

QStringList completedAdvancements(const QString& path)
{
    QStringList result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return result;
    }
    const auto object = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!it.value().isObject() || it.key().contains(":recipes/")) {
            continue;
        }
        if (it.value().toObject().value("done").toBool()) {
            result.append(it.key());
        }
    }
    result.sort();
    return result;
}

}  // namespace Server
