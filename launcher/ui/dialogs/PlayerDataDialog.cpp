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

#include "PlayerDataDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <cmath>

#include "FileSystem.h"
#include "MMCTime.h"
#include "Version.h"
#include "server/PlayerHeads.h"
#include "server/PlayerHistory.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/CustomMessageBox.h"

using Server::ItemStack;

namespace {
/// asks for an item to add: its id, count and (for offline players) the slot
bool askForItem(QWidget* parent, const QString& title, const QStringList& slotNames, QString* id, int* count, int* slot)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto* form = new QFormLayout(&dialog);
    QComboBox* slotBox = nullptr;
    if (!slotNames.isEmpty()) {
        slotBox = new QComboBox(&dialog);
        slotBox->addItems(slotNames);
        form->addRow(QObject::tr("Slot:"), slotBox);
    }
    auto* idEdit = new QLineEdit("minecraft:", &dialog);
    idEdit->setPlaceholderText("minecraft:diamond");
    form->addRow(QObject::tr("Item:"), idEdit);
    auto* countBox = new QSpinBox(&dialog);
    countBox->setRange(1, 99);
    form->addRow(QObject::tr("Count:"), countBox);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    auto text = idEdit->text().trimmed().toLower();
    if (text.isEmpty() || text == "minecraft:") {
        return false;
    }
    if (!text.contains(':')) {
        text = "minecraft:" + text;
    }
    *id = text;
    *count = countBox->value();
    if (slot) {
        *slot = slotBox ? slotBox->currentIndex() : -1;
    }
    return true;
}
}  // namespace

QString PlayerDataDialog::dataPath(ServerInstance* instance, const QString& uuid)
{
    return Server::PlayerFiles::of(instance->worldDir()).data(uuid);
}

PlayerDataDialog::PlayerDataDialog(ServerInstance* instance, QString name, QString uuid, QWidget* parent)
    : QDialog(parent), m_instance(instance), m_name(std::move(name)), m_uuid(std::move(uuid))
{
    setWindowTitle(tr("Player Data: %1").arg(m_name));
    setAttribute(Qt::WA_DeleteOnClose);
    resize(760, 620);
    auto* layout = new QVBoxLayout(this);

    // header
    auto* header = new QHBoxLayout();
    m_head = new QLabel(this);
    m_head->setFixedSize(64, 64);
    m_head->setPixmap(Server::PlayerHeads::instance()->head(m_uuid).pixmap(64, 64));
    header->addWidget(m_head);
    auto* headerText = new QVBoxLayout();
    m_title = new QLabel(m_name, this);
    QFont titleFont = m_title->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.5);
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_status = new QLabel(this);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_mode = new QLabel(this);
    m_mode->setWordWrap(true);
    m_mode->setForegroundRole(QPalette::PlaceholderText);
    headerText->addWidget(m_title);
    headerText->addWidget(m_status);
    headerText->addWidget(m_mode);
    header->addLayout(headerText, 1);
    layout->addLayout(header);
    connect(Server::PlayerHeads::instance(), &Server::PlayerHeads::headLoaded, this, [this](const QString& loaded) {
        if (loaded.compare(m_uuid, Qt::CaseInsensitive) == 0) {
            m_head->setPixmap(Server::PlayerHeads::instance()->head(m_uuid).pixmap(64, 64));
        }
    });

    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs, 1);

    // --- the player ---
    auto* playerPage = new QWidget();
    auto* form = new QFormLayout(playerPage);

    auto* healthRow = new QHBoxLayout();
    m_health = new QDoubleSpinBox(playerPage);
    m_health->setRange(0, 1024);
    m_health->setSingleStep(1);
    m_health->setDecimals(1);
    m_health->setToolTip(tr("Hit points; 20 are 10 hearts"));
    m_heal = new QPushButton(tr("Heal"), playerPage);
    m_heal->setToolTip(tr("Give the player Instant Health"));
    m_kill = new QPushButton(tr("Kill"), playerPage);
    healthRow->addWidget(m_health);
    healthRow->addWidget(m_heal);
    healthRow->addWidget(m_kill);
    healthRow->addStretch(1);
    form->addRow(tr("Health:"), healthRow);

    auto* foodRow = new QHBoxLayout();
    m_food = new QSpinBox(playerPage);
    m_food->setRange(0, 20);
    m_saturation = new QDoubleSpinBox(playerPage);
    m_saturation->setRange(0, 20);
    m_saturation->setDecimals(1);
    m_feed = new QPushButton(tr("Feed"), playerPage);
    m_feed->setToolTip(tr("Give the player Saturation"));
    foodRow->addWidget(m_food);
    foodRow->addWidget(new QLabel(tr("Saturation:"), playerPage));
    foodRow->addWidget(m_saturation);
    foodRow->addWidget(m_feed);
    foodRow->addStretch(1);
    form->addRow(tr("Food:"), foodRow);

    auto* xpRow = new QHBoxLayout();
    m_level = new QSpinBox(playerPage);
    m_level->setRange(0, 21863);
    m_progress = new QSpinBox(playerPage);
    m_progress->setRange(0, 99);
    m_progress->setSuffix(tr(" % to the next level"));
    m_totalXp = new QLabel(playerPage);
    m_totalXp->setForegroundRole(QPalette::PlaceholderText);
    xpRow->addWidget(m_level);
    xpRow->addWidget(m_progress);
    xpRow->addWidget(m_totalXp);
    xpRow->addStretch(1);
    form->addRow(tr("Experience level:"), xpRow);

    m_gameMode = new QComboBox(playerPage);
    m_gameMode->addItems({ tr("Survival"), tr("Creative"), tr("Adventure"), tr("Spectator") });
    form->addRow(tr("Game mode:"), m_gameMode);
    m_canFly = new QCheckBox(tr("Can fly, also outside of creative mode"), playerPage);
    form->addRow(m_canFly);

    auto* positionRow = new QHBoxLayout();
    for (auto** box : { &m_x, &m_y, &m_z }) {
        *box = new QDoubleSpinBox(playerPage);
        (*box)->setRange(-30000000, 30000000);
        (*box)->setDecimals(2);
        positionRow->addWidget(*box);
    }
    m_dimension = new QComboBox(playerPage);
    m_dimension->setEditable(true);
    m_dimension->addItems({ "minecraft:overworld", "minecraft:the_nether", "minecraft:the_end" });
    positionRow->addWidget(new QLabel(tr("in"), playerPage));
    positionRow->addWidget(m_dimension, 1);
    form->addRow(tr("Position:"), positionRow);

    m_spawn = new QLabel(playerPage);
    m_spawn->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(tr("Spawn point:"), m_spawn);

    auto* effectsRow = new QHBoxLayout();
    m_effects = new QLabel(playerPage);
    m_effects->setWordWrap(true);
    m_clearEffects = new QPushButton(tr("Clear Effects"), playerPage);
    effectsRow->addWidget(m_effects, 1);
    effectsRow->addWidget(m_clearEffects);
    form->addRow(tr("Effects:"), effectsRow);

    m_history = new QLabel(playerPage);
    m_history->setWordWrap(true);
    m_history->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(tr("On the server:"), m_history);

    auto* playerScroll = new QScrollArea(m_tabs);
    playerScroll->setWidgetResizable(true);
    playerScroll->setFrameShape(QFrame::NoFrame);
    playerScroll->setWidget(playerPage);
    m_tabs->addTab(playerScroll, tr("Player"));

    // --- inventories ---
    auto makeInventoryTab = [this](Inventory inventory, const QString& title) {
        auto* page = new QWidget();
        auto* row = new QHBoxLayout(page);
        auto* tableWidget = new QTableWidget(page);
        tableWidget->setColumnCount(4);
        tableWidget->setHorizontalHeaderLabels({ tr("Slot"), tr("Item"), tr("Count"), tr("Details") });
        tableWidget->horizontalHeader()->setStretchLastSection(true);
        tableWidget->verticalHeader()->hide();
        tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
        tableWidget->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
        row->addWidget(tableWidget, 1);
        auto* buttons = new QVBoxLayout();
        auto* add = new QPushButton(tr("Add..."), page);
        auto* remove = new QPushButton(tr("Remove"), page);
        auto* clear = new QPushButton(tr("Clear All"), page);
        buttons->addWidget(add);
        buttons->addWidget(remove);
        buttons->addWidget(clear);
        buttons->addStretch(1);
        row->addLayout(buttons);
        connect(add, &QPushButton::clicked, this, [this, inventory] { addItem(inventory); });
        connect(remove, &QPushButton::clicked, this, [this, inventory] { removeItems(inventory); });
        connect(clear, &QPushButton::clicked, this, [this, inventory] { clearItems(inventory); });
        connect(tableWidget, &QTableWidget::cellChanged, this, [this, inventory, tableWidget](int row, int column) {
            if (m_filling) {
                return;
            }
            auto& items = inventory == Inventory::Main ? m_inventory : m_enderChest;
            if (row < 0 || row >= items.size()) {
                return;
            }
            auto text = tableWidget->item(row, column)->text().trimmed();
            if (column == 1) {
                items[row].id = text.contains(':') ? text : "minecraft:" + text;
            } else if (column == 2) {
                items[row].count = qBound(0, text.toInt(), 127);
            }
        });
        m_tabs->addTab(page, title);
        return tableWidget;
    };
    m_inventoryTable = makeInventoryTab(Inventory::Main, tr("Inventory"));
    m_enderTable = makeInventoryTab(Inventory::EnderChest, tr("Ender Chest"));

    // --- statistics ---
    auto* statsPage = new QWidget();
    auto* statsLayout = new QVBoxLayout(statsPage);
    m_statsSummary = new QLabel(statsPage);
    m_statsSummary->setWordWrap(true);
    statsLayout->addWidget(m_statsSummary);
    m_statsTree = new QTreeWidget(statsPage);
    m_statsTree->setHeaderLabels({ tr("Statistic"), tr("Value"), tr("Means") });
    m_statsTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    statsLayout->addWidget(m_statsTree, 1);
    connect(m_statsTree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (m_filling || column != 1 || !m_stats || !item->parent()) {
            return;
        }
        bool ok = false;
        auto value = item->text(1).toLongLong(&ok);
        if (!ok) {
            return;
        }
        const auto category = item->parent()->data(0, Qt::UserRole).toString();
        const auto stat = item->data(0, Qt::UserRole).toString();
        m_stats->setValue(category, stat, value);
        m_statsChanged = true;
        m_filling = true;
        item->setText(2, Server::statMeaning(stat, value));
        m_filling = false;
    });
    m_tabs->addTab(statsPage, tr("Statistics"));

    m_advancements = new QListWidget(this);
    m_tabs->addTab(m_advancements, tr("Advancements"));

    // buttons
    auto* buttons = new QDialogButtonBox(this);
    m_refresh = buttons->addButton(tr("&Refresh"), QDialogButtonBox::ResetRole);
    m_apply = buttons->addButton(tr("&Apply"), QDialogButtonBox::ApplyRole);
    buttons->addButton(QDialogButtonBox::Close);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    connect(m_refresh, &QPushButton::clicked, this, &PlayerDataDialog::reload);
    connect(m_apply, &QPushButton::clicked, this, &PlayerDataDialog::apply);

    // online actions
    connect(m_heal, &QPushButton::clicked, this, [this] { command(QString("effect give %1 minecraft:instant_health 1 3 true").arg(m_name)); });
    connect(m_feed, &QPushButton::clicked, this, [this] { command(QString("effect give %1 minecraft:saturation 1 20 true").arg(m_name)); });
    connect(m_kill, &QPushButton::clicked, this, [this] {
        auto answer = CustomMessageBox::selectable(this, tr("Kill Player"), tr("Kill %1? They drop their items, unless keepInventory is on.").arg(m_name),
                                                   QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                          ->exec();
        if (answer == QMessageBox::Yes) {
            command("kill " + m_name);
        }
    });
    connect(m_clearEffects, &QPushButton::clicked, this, [this] {
        if (isOnline()) {
            command("effect clear " + m_name);
        } else if (m_data) {
            m_data->clearEffects();
            m_effects->setText(tr("None (save to apply)"));
        }
    });
    connect(m_level, &QSpinBox::valueChanged, this, [this] {
        if (!m_filling) {
            m_totalXp->setText(tr("%1 experience in total").arg(Server::xpForLevel(m_level->value()) +
                                                                qRound(m_progress->value() / 100.0 * Server::xpForNextLevel(m_level->value()))));
        }
    });

    m_saveTimeout.setSingleShot(true);
    connect(&m_saveTimeout, &QTimer::timeout, this, [this] {
        // the server didn't answer; show what is on disk
        disconnect(m_outputConnection);
        m_waitingForSave = false;
        load();
    });
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(1500);
    connect(&m_refreshTimer, &QTimer::timeout, this, &PlayerDataDialog::reload);
    connect(m_instance, &ServerInstance::onlinePlayersChanged, this, &PlayerDataDialog::updateMode);

    reload();
}

bool PlayerDataDialog::isOnline() const
{
    return m_instance->serverState() == ServerInstance::ServerState::Running &&
           m_instance->onlinePlayers().contains(m_name, Qt::CaseInsensitive);
}

void PlayerDataDialog::reload()
{
    if (m_waitingForSave) {
        return;
    }
    if (isOnline()) {
        // the server keeps online players in memory; have it write them to disk first
        m_waitingForSave = true;
        m_status->setText(tr("Asking the server to save..."));
        disconnect(m_outputConnection);
        m_outputConnection = connect(m_instance, &ServerInstance::serverOutput, this, [this](const QStringList& lines) {
            for (const auto& line : lines) {
                if (line.contains("Saved the game")) {
                    disconnect(m_outputConnection);
                    m_saveTimeout.stop();
                    m_waitingForSave = false;
                    load();
                    return;
                }
            }
        });
        m_saveTimeout.start(10000);
        m_instance->sendCommand("save-all");
        return;
    }
    load();
}

void PlayerDataDialog::load()
{
    QString error;
    m_data = Server::PlayerData::load(dataPath(m_instance, m_uuid), &error);
    m_stats = Server::PlayerStats::load(Server::PlayerFiles::of(m_instance->worldDir()).stats(m_uuid));
    m_statsChanged = false;
    if (!m_data) {
        m_status->setText(tr("No data found for this player (%1): %2").arg(m_uuid, error));
    }
    fill();
}

void PlayerDataDialog::fill()
{
    m_filling = true;
    if (m_data) {
        const auto& data = *m_data;
        m_health->setValue(data.health());
        m_food->setValue(data.foodLevel());
        m_saturation->setValue(data.saturation());
        m_level->setValue(data.xpLevel());
        m_progress->setValue(Server::xpPercent(data));
        m_totalXp->setText(tr("%1 experience in total").arg(data.xpTotal()));
        m_gameMode->setCurrentIndex(qBound(0, data.gameMode(), 3));
        m_canFly->setChecked(data.canFly());
        auto position = data.position();
        if (position.size() == 3) {
            m_x->setValue(position[0]);
            m_y->setValue(position[1]);
            m_z->setValue(position[2]);
        }
        m_dimension->setCurrentText(data.dimension());
        auto spawn = data.spawnPoint();
        m_spawn->setText(spawn.isEmpty() ? tr("The world spawn") : spawn);

        QStringList effects;
        for (const auto& effect : data.effects()) {
            effects << tr("%1 %2 (%3)")
                           .arg(Server::readableId(effect.id))
                           .arg(effect.amplifier + 1)
                           .arg(effect.durationTicks < 0 ? tr("infinite") : Time::prettifyDuration(effect.durationTicks / 20));
        }
        m_effects->setText(effects.isEmpty() ? tr("None") : effects.join(", "));

        m_inventory = data.items("Inventory") + data.equipment();
        m_enderChest = data.items("EnderItems");
    } else {
        m_inventory.clear();
        m_enderChest.clear();
    }
    fillItems(Inventory::Main);
    fillItems(Inventory::EnderChest);

    // what the manager saw of the player, and the time played from the statistics
    QStringList history;
    const auto record = m_instance->playerHistory()->record(m_name);
    qint64 playTime = m_stats ? m_stats->playTimeSeconds() : -1;
    if (playTime < 0 && record) {
        playTime = record->onlineSeconds;
    }
    if (playTime >= 0) {
        history << tr("Played for %1").arg(Time::prettifyDuration(playTime));
    }
    QDateTime firstSeen = record ? record->firstSeen : QDateTime();
    if (!firstSeen.isValid() && m_data) {
        firstSeen = m_data->firstPlayed();
    }
    if (firstSeen.isValid()) {
        history << tr("first seen %1").arg(QLocale().toString(firstSeen, QLocale::ShortFormat));
    }
    if (isOnline()) {
        history << tr("online now");
    } else {
        QDateTime lastSeen = record ? record->lastSeen : QDateTime();
        if (!lastSeen.isValid() && m_data) {
            lastSeen = m_data->lastPlayed();
        }
        if (lastSeen.isValid()) {
            history << tr("last seen %1").arg(QLocale().toString(lastSeen, QLocale::ShortFormat));
        }
    }
    if (record && record->sessions > 0) {
        history << tr("%n visit(s)", "", record->sessions);
    }
    if (record && !record->lastIp.isEmpty()) {
        history << tr("last address %1").arg(record->lastIp);
    }
    m_history->setText(history.isEmpty() ? tr("Nothing known yet") : history.join(", "));

    // statistics
    m_statsTree->clear();
    if (m_stats) {
        const auto categories = m_stats->categories();
        for (auto it = categories.begin(); it != categories.end(); ++it) {
            auto* category = new QTreeWidgetItem(m_statsTree, { Server::readableId(it.key()) });
            category->setData(0, Qt::UserRole, it.key());
            const auto stats = it.value().toObject();
            for (auto stat = stats.begin(); stat != stats.end(); ++stat) {
                const auto value = stat.value().toInteger();
                auto* item = new QTreeWidgetItem(category, { Server::statName(stat.key()), QString::number(value), Server::statMeaning(stat.key(), value) });
                item->setData(0, Qt::UserRole, stat.key());
                item->setFlags(item->flags() | Qt::ItemIsEditable);
            }
            category->setText(1, tr("%n statistic(s)", "", category->childCount()));
            category->setFlags(category->flags() & ~Qt::ItemIsEditable);
        }
        m_statsTree->sortItems(0, Qt::AscendingOrder);
        if (auto* custom = m_statsTree->topLevelItemCount() > 0 ? m_statsTree->findItems(Server::readableId("minecraft:custom"), Qt::MatchExactly).value(0)
                                                                : nullptr) {
            custom->setExpanded(true);
        }
        m_statsTree->resizeColumnToContents(1);
        const auto deaths = m_stats->value("minecraft:custom", "minecraft:deaths");
        const auto mobKills = m_stats->value("minecraft:custom", "minecraft:mob_kills");
        const auto playerKills = m_stats->value("minecraft:custom", "minecraft:player_kills");
        QStringList summary;
        if (playTime >= 0) {
            summary << tr("Played for %1").arg(Time::prettifyDuration(playTime));
        }
        summary << tr("%n death(s)", "", static_cast<int>(qMax<qint64>(0, deaths)));
        summary << tr("%n mob(s) killed", "", static_cast<int>(qMax<qint64>(0, mobKills)));
        summary << tr("%n player(s) killed", "", static_cast<int>(qMax<qint64>(0, playerKills)));
        m_statsSummary->setText(summary.join(" · "));
    } else {
        m_statsSummary->setText(tr("The server hasn't saved any statistics for this player yet."));
    }

    // advancements
    m_advancements->clear();
    const auto advancements = Server::completedAdvancements(Server::PlayerFiles::of(m_instance->worldDir()).advancements(m_uuid));
    for (const auto& advancement : advancements) {
        m_advancements->addItem(Server::readableId(advancement));
    }
    m_tabs->setTabText(m_tabs->indexOf(m_advancements), tr("Advancements (%1)").arg(advancements.size()));

    m_filling = false;
    updateMode();
}

void PlayerDataDialog::updateMode()
{
    const bool online = isOnline();
    const bool loaded = m_data.has_value();
    if (loaded) {
        m_status->setText(online ? tr("Online · %1").arg(m_uuid) : tr("Offline · %1").arg(m_uuid));
    }
    if (online) {
        m_mode->setText(tr("%1 is online, so the server has their data in memory. Changes are sent to it as commands; health, food and "
                           "flying can only be changed with the buttons.")
                            .arg(m_name));
        m_apply->setText(tr("&Apply"));
    } else if (m_instance->isRunning()) {
        m_mode->setText(tr("%1 is offline. Changes are saved to their data file, and the server uses them when they join.").arg(m_name));
        m_apply->setText(tr("&Save"));
    } else {
        m_mode->setText(tr("The server is stopped. Changes are saved to the data file of %1.").arg(m_name));
        m_apply->setText(tr("&Save"));
    }

    for (QWidget* widget : std::initializer_list<QWidget*>{ m_level, m_progress, m_gameMode, m_x, m_y, m_z, m_dimension, m_clearEffects }) {
        widget->setEnabled(loaded);
    }
    for (QWidget* widget : std::initializer_list<QWidget*>{ m_health, m_food, m_saturation, m_canFly }) {
        widget->setEnabled(loaded && !online);
    }
    for (auto* button : { m_heal, m_feed, m_kill }) {
        button->setVisible(online);
    }
    m_apply->setEnabled(loaded && !m_waitingForSave);
    m_refresh->setEnabled(!m_waitingForSave);
    for (auto* tableWidget : { m_inventoryTable, m_enderTable }) {
        tableWidget->setEditTriggers(online || !loaded ? QAbstractItemView::NoEditTriggers
                                                       : QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    }
    m_statsTree->setEditTriggers(online || !m_stats ? QAbstractItemView::NoEditTriggers : QAbstractItemView::DoubleClicked);
}

QTableWidget* PlayerDataDialog::table(Inventory inventory) const
{
    return inventory == Inventory::Main ? m_inventoryTable : m_enderTable;
}

QList<ItemStack> PlayerDataDialog::itemsOf(Inventory inventory) const
{
    return inventory == Inventory::Main ? m_inventory : m_enderChest;
}

void PlayerDataDialog::fillItems(Inventory inventory)
{
    const bool wasFilling = m_filling;
    m_filling = true;
    auto* tableWidget = table(inventory);
    auto& items = inventory == Inventory::Main ? m_inventory : m_enderChest;
    Server::sortItems(items);
    tableWidget->setRowCount(static_cast<int>(items.size()));
    for (int row = 0; row < items.size(); row++) {
        const auto& item = items[row];
        auto* slot = new QTableWidgetItem(Server::slotName(item, inventory == Inventory::EnderChest));
        slot->setFlags(slot->flags() & ~Qt::ItemIsEditable);
        auto* details = new QTableWidgetItem(item.extra);
        details->setFlags(details->flags() & ~Qt::ItemIsEditable);
        details->setToolTip(item.extra);
        tableWidget->setItem(row, 0, slot);
        tableWidget->setItem(row, 1, new QTableWidgetItem(item.id));
        tableWidget->setItem(row, 2, new QTableWidgetItem(QString::number(item.count)));
        tableWidget->setItem(row, 3, details);
    }
    tableWidget->resizeColumnsToContents();
    m_tabs->setTabText(m_tabs->indexOf(tableWidget->parentWidget()), QString("%1 (%2)")
                                                                          .arg(inventory == Inventory::Main ? tr("Inventory") : tr("Ender Chest"))
                                                                          .arg(items.size()));
    m_filling = wasFilling;
}

void PlayerDataDialog::command(const QString& text)
{
    if (!m_instance->sendCommand(text)) {
        CustomMessageBox::selectable(this, tr("Server not running"), tr("The command couldn't be sent because the server isn't running."),
                                     QMessageBox::Warning)
            ->exec();
        return;
    }
    // show the result once the server has done it
    m_refreshTimer.start();
}

void PlayerDataDialog::addItem(Inventory inventory)
{
    if (!m_data) {
        return;
    }
    QString id;
    int count = 1;
    if (isOnline()) {
        if (inventory == Inventory::EnderChest) {
            CustomMessageBox::selectable(this, tr("Add Item"), tr("Items can only be put into the ender chest of players who are offline."),
                                         QMessageBox::Information)
                ->exec();
            return;
        }
        if (askForItem(this, tr("Give Item"), {}, &id, &count, nullptr)) {
            command(QString("give %1 %2 %3").arg(m_name, id).arg(count));
        }
        return;
    }

    // free slots of the inventory
    auto& items = inventory == Inventory::Main ? m_inventory : m_enderChest;
    const auto freeSlots = Server::freeSlots(items, inventory == Inventory::EnderChest, m_data->usesEquipmentTag());
    if (freeSlots.isEmpty()) {
        CustomMessageBox::selectable(this, tr("Add Item"), tr("There is no free slot."), QMessageBox::Information)->exec();
        return;
    }
    QStringList names;
    for (const auto& free : freeSlots) {
        names << Server::slotName(free, inventory == Inventory::EnderChest);
    }
    int chosen = 0;
    if (!askForItem(this, tr("Add Item"), names, &id, &count, &chosen) || chosen < 0) {
        return;
    }
    auto item = freeSlots[chosen];
    item.id = id;
    item.count = count;
    items.append(item);
    fillItems(inventory);
}

void PlayerDataDialog::removeItems(Inventory inventory)
{
    auto* tableWidget = table(inventory);
    QList<int> rows;
    for (const auto& range : tableWidget->selectedRanges()) {
        for (int row = range.topRow(); row <= range.bottomRow(); row++) {
            rows.append(row);
        }
    }
    if (rows.isEmpty()) {
        return;
    }
    std::sort(rows.begin(), rows.end(), std::greater<>());
    auto& items = inventory == Inventory::Main ? m_inventory : m_enderChest;
    if (isOnline()) {
        for (int row : rows) {
            const auto text = Server::removeItemCommand(m_instance->gameVersion(), m_name, items.value(row), inventory == Inventory::EnderChest);
            if (!text.isEmpty()) {
                command(text);
            }
        }
        return;
    }
    for (int row : rows) {
        if (row < items.size()) {
            items.removeAt(row);
        }
    }
    fillItems(inventory);
}

void PlayerDataDialog::clearItems(Inventory inventory)
{
    auto answer = CustomMessageBox::selectable(this, tr("Clear All"),
                                               inventory == Inventory::Main ? tr("Remove everything from the inventory of %1?").arg(m_name)
                                                                            : tr("Remove everything from the ender chest of %1?").arg(m_name),
                                               QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                      ->exec();
    if (answer != QMessageBox::Yes) {
        return;
    }
    if (isOnline()) {
        for (const auto& text : Server::clearItemsCommands(m_instance->gameVersion(), m_name, inventory == Inventory::EnderChest)) {
            command(text);
        }
        return;
    }
    (inventory == Inventory::Main ? m_inventory : m_enderChest).clear();
    fillItems(inventory);
}

void PlayerDataDialog::apply()
{
    if (!m_data) {
        return;
    }
    if (isOnline()) {
        applyOnline();
        return;
    }
    QString error;
    if (!saveOffline(&error)) {
        CustomMessageBox::selectable(this, tr("Couldn't Save"), error, QMessageBox::Warning)->exec();
        return;
    }
    load();
}

bool PlayerDataDialog::saveOffline(QString* error)
{
    // joining loads the file into the server, which would overwrite it again when they leave
    if (isOnline()) {
        *error = tr("%1 joined the server meanwhile. Their changes now have to be sent as commands; refresh and try again.").arg(m_name);
        return false;
    }
    auto& data = *m_data;
    auto changes = this->changes();
    changes.health = m_health->value();
    changes.food = m_food->value();
    changes.saturation = m_saturation->value();
    changes.canFly = m_canFly->isChecked();
    Server::applyChanges(data, changes);

    QList<ItemStack> listItems;
    QList<ItemStack> equipment;
    for (const auto& item : m_inventory) {
        (item.equipmentSlot.isEmpty() ? listItems : equipment).append(item);
    }
    data.setItems("Inventory", listItems);
    if (data.usesEquipmentTag()) {
        data.setEquipment(equipment);
    }
    data.setItems("EnderItems", m_enderChest);

    if (!Server::savePlayerData(data, dataPath(m_instance, m_uuid), error)) {
        return false;
    }
    if (m_statsChanged && m_stats && !m_stats->save(Server::PlayerFiles::of(m_instance->worldDir()).stats(m_uuid), error)) {
        return false;
    }
    return true;
}

Server::PlayerChanges PlayerDataDialog::changes() const
{
    Server::PlayerChanges changes;
    changes.level = m_level->value();
    changes.progress = m_progress->value();
    changes.gameMode = m_gameMode->currentIndex();
    changes.x = m_x->value();
    changes.y = m_y->value();
    changes.z = m_z->value();
    changes.dimension = m_dimension->currentText().trimmed();
    return changes;
}

void PlayerDataDialog::applyOnline()
{
    for (const auto& text : Server::changeCommands(*m_data, changes(), m_name)) {
        command(text);
    }
}
