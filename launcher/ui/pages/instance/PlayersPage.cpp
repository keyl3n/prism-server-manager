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

#include "PlayersPage.h"

#include <QCheckBox>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "MMCTime.h"
#include "net/ApiDownload.h"
#include "server/PlayerHeads.h"
#include "server/PlayerHistory.h"
#include "server/ServerApis.h"
#include "server/ServerInstance.h"
#include "server/ServerProperties.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/PlayerDataDialog.h"

using Server::PlayerList;

namespace {
QStringList listColumns(PlayerList list)
{
    switch (list) {
        case PlayerList::Operators:
            return { QObject::tr("Name"), QObject::tr("Level"), QObject::tr("UUID") };
        case PlayerList::Whitelist:
            return { QObject::tr("Name"), QObject::tr("UUID") };
        case PlayerList::BannedPlayers:
            return { QObject::tr("Name"), QObject::tr("Reason"), QObject::tr("Since"), QObject::tr("Expires") };
        case PlayerList::BannedIps:
            return { QObject::tr("IP"), QObject::tr("Reason"), QObject::tr("Since"), QObject::tr("Expires") };
    }
    return {};
}

bool isBanList(PlayerList list)
{
    return list == PlayerList::BannedPlayers || list == PlayerList::BannedIps;
}

/// sorts by the value in Qt::UserRole where there is one (dates, durations), by the text otherwise
class SortableItem : public QTreeWidgetItem {
   public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(const QTreeWidgetItem& other) const override
    {
        const int column = treeWidget() ? treeWidget()->sortColumn() : 0;
        const auto a = data(column, Qt::UserRole);
        const auto b = other.data(column, Qt::UserRole);
        if (a.isValid() && b.isValid()) {
            return QVariant::compare(a, b) == QPartialOrdering::Less;
        }
        if (a.isValid() != b.isValid()) {
            return !a.isValid();
        }
        return text(column).compare(other.text(column), Qt::CaseInsensitive) < 0;
    }
};
}  // namespace

PlayersPage::PlayersPage(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_hint = new QLabel(this);
    m_hint->setWordWrap(true);
    layout->addWidget(m_hint);

    auto* tabs = new QTabWidget(this);
    layout->addWidget(tabs);
    tabs->addTab(createOnlineTab(), tr("Online"));
    tabs->addTab(createAllPlayersTab(), tr("All Players"));
    for (auto list : { PlayerList::Operators, PlayerList::Whitelist, PlayerList::BannedPlayers, PlayerList::BannedIps }) {
        m_tabs.append(ListTab{ list });
    }
    for (auto& listTab : m_tabs) {
        tabs->addTab(createListTab(listTab), Server::playerListTitle(listTab.list));
    }

    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &PlayersPage::scheduleRefresh);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &PlayersPage::scheduleRefresh);

    // the server writes the files a moment after a command, and editors often save in several steps
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setSingleShot(true);
    m_refreshTimer->setInterval(750);
    connect(m_refreshTimer, &QTimer::timeout, this, &PlayersPage::refresh);

    connect(m_instance, &ServerInstance::serverStateChanged, this, &PlayersPage::updateControls);
    connect(m_instance, &ServerInstance::onlinePlayersChanged, this, &PlayersPage::refresh);
    connect(m_instance->playerHistory(), &Server::PlayerHistory::changed, this, &PlayersPage::scheduleRefresh);
    connect(Server::PlayerHeads::instance(), &Server::PlayerHeads::headLoaded, this, &PlayersPage::refreshHeads);
}

bool PlayersPage::shouldDisplay() const
{
    const auto& info = m_instance->typeInfo();
    return info.runtime == Server::Runtime::Java && !info.proxy;
}

QWidget* PlayersPage::createOnlineTab()
{
    auto* widget = new QWidget(this);
    auto* layout = new QHBoxLayout(widget);

    m_online = new QListWidget(widget);
    m_online->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_online->setIconSize(QSize(24, 24));
    m_online->setContextMenuPolicy(Qt::CustomContextMenu);
    m_online->setToolTip(tr("Right-click a player for more, or double-click to see their data"));
    layout->addWidget(m_online, 1);
    connect(m_online, &QListWidget::itemSelectionChanged, this, &PlayersPage::updateControls);
    connect(m_online, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) { openPlayerData(item->text()); });
    connect(m_online, &QWidget::customContextMenuRequested, this, [this](const QPoint& position) {
        if (auto* item = m_online->itemAt(position)) {
            showPlayerMenu(item->text(), m_online->viewport()->mapToGlobal(position));
        }
    });

    auto* buttons = new QVBoxLayout();
    layout->addLayout(buttons);

    auto addButton = [this, widget, buttons](const QString& text, const QString& tooltip, std::function<void(const QString&)> action) {
        auto* button = new QPushButton(text, widget);
        button->setToolTip(tooltip);
        buttons->addWidget(button);
        m_onlineButtons.append(button);
        connect(button, &QPushButton::clicked, this, [this, action] {
            for (const auto& player : selectedOnlinePlayers()) {
                action(player);
            }
        });
    };
    addButton(tr("Kick"), tr("Disconnect the player from the server"), [this](const QString& player) {
        bool ok = false;
        auto reason = QInputDialog::getText(this, tr("Kick %1").arg(player), tr("Reason (optional):"), QLineEdit::Normal, {}, &ok);
        if (ok) {
            runCommand(reason.trimmed().isEmpty() ? "kick " + player : QString("kick %1 %2").arg(player, reason.trimmed()));
        }
    });
    addButton(tr("Make Operator"), tr("Give the player operator permissions"),
              [this](const QString& player) { runCommand(Server::addCommand(PlayerList::Operators, player)); });
    addButton(tr("Add to Whitelist"), tr("Allow the player to join while the whitelist is on"),
              [this](const QString& player) { runCommand(Server::addCommand(PlayerList::Whitelist, player)); });
    addButton(tr("Ban"), tr("Ban the player from the server"), [this](const QString& player) {
        bool ok = false;
        auto reason = QInputDialog::getText(this, tr("Ban %1").arg(player), tr("Reason (optional):"), QLineEdit::Normal, {}, &ok);
        if (ok) {
            runCommand(Server::addCommand(PlayerList::BannedPlayers, player, reason.trimmed()));
        }
    });
    buttons->addStretch();
    return widget;
}

QWidget* PlayersPage::createListTab(ListTab& listTab)
{
    const auto list = listTab.list;
    auto* widget = new QWidget(this);
    auto* outer = new QVBoxLayout(widget);

    if (list == PlayerList::Whitelist) {
        m_whitelistEnabled = new QCheckBox(tr("Only allow players on the whitelist to join"), widget);
        outer->addWidget(m_whitelistEnabled);
        connect(m_whitelistEnabled, &QCheckBox::clicked, this, &PlayersPage::setWhitelistEnabled);
    }

    auto* layout = new QHBoxLayout();
    outer->addLayout(layout);

    listTab.tree = new QTreeWidget(widget);
    listTab.tree->setRootIsDecorated(false);
    listTab.tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    listTab.tree->setHeaderLabels(listColumns(list));
    listTab.tree->header()->setStretchLastSection(true);
    listTab.tree->setSortingEnabled(true);
    listTab.tree->sortByColumn(0, Qt::AscendingOrder);
    layout->addWidget(listTab.tree, 1);
    if (list != PlayerList::BannedIps) {
        auto* tree = listTab.tree;
        tree->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tree, &QWidget::customContextMenuRequested, this, [this, tree](const QPoint& position) {
            if (auto* item = tree->itemAt(position)) {
                showPlayerMenu(item->text(0), tree->viewport()->mapToGlobal(position));
            }
        });
    }
    connect(listTab.tree, &QTreeWidget::itemSelectionChanged, this, &PlayersPage::updateControls);

    auto* buttons = new QVBoxLayout();
    layout->addLayout(buttons);
    auto* add = new QPushButton(list == PlayerList::BannedIps ? tr("Ban IP...") : tr("Add..."), widget);
    buttons->addWidget(add);
    connect(add, &QPushButton::clicked, this, [this, list] { addTo(list); });
    listTab.removeButton = new QPushButton(isBanList(list) ? tr("Pardon") : tr("Remove"), widget);
    buttons->addWidget(listTab.removeButton);
    connect(listTab.removeButton, &QPushButton::clicked, this, [this, list] { removeSelected(tab(list)); });
    buttons->addStretch();
    return widget;
}

PlayersPage::ListTab& PlayersPage::tab(PlayerList list)
{
    for (auto& listTab : m_tabs) {
        if (listTab.list == list) {
            return listTab;
        }
    }
    Q_UNREACHABLE();
}

bool PlayersPage::isRunning() const
{
    return m_instance->serverState() == ServerInstance::ServerState::Running;
}

void PlayersPage::openedImpl()
{
    FS::ensureFolderPathExists(m_instance->gameRoot());
    m_watcher->addPath(m_instance->gameRoot());
    refresh();
}

void PlayersPage::closedImpl()
{
    if (!m_watcher->files().isEmpty()) {
        m_watcher->removePaths(m_watcher->files());
    }
    if (!m_watcher->directories().isEmpty()) {
        m_watcher->removePaths(m_watcher->directories());
    }
}

void PlayersPage::scheduleRefresh()
{
    m_refreshTimer->start();
}

void PlayersPage::refresh()
{
    QStringList errors;
    for (auto& listTab : m_tabs) {
        QString error;
        if (!Server::readPlayerList(Server::playerListPath(*m_instance, listTab.list), listTab.list, listTab.entries, &error)) {
            errors << error;
        }
        fillTree(listTab);
        // files are replaced on save, which drops them from the watcher
        auto path = Server::playerListPath(*m_instance, listTab.list);
        if (QFileInfo::exists(path) && !m_watcher->files().contains(path)) {
            m_watcher->addPath(path);
        }
    }

    refreshKnownPlayers();

    auto selected = selectedOnlinePlayers();
    m_online->clear();
    for (const auto& player : m_instance->onlinePlayers()) {
        auto* item = new QListWidgetItem(Server::PlayerHeads::instance()->head(uuidFor(player)), player, m_online);
        item->setSelected(selected.contains(player));
    }

    if (m_whitelistEnabled) {
        Server::ServerProperties props;
        props.load(m_instance->serverPropertiesPath());
        m_whitelistEnabled->setChecked(props.boolValue("white-list", false));
    }

    if (!errors.isEmpty()) {
        qWarning() << "Couldn't read player lists of" << m_instance->name() << errors;
    }
    updateControls();
}

void PlayersPage::fillTree(ListTab& listTab)
{
    QStringList selected;
    for (auto* item : listTab.tree->selectedItems()) {
        selected << item->text(0);
    }
    listTab.tree->clear();
    for (const auto& entry : listTab.entries) {
        QStringList columns;
        switch (listTab.list) {
            case PlayerList::Operators:
                columns = { entry.name, QString::number(entry.level), entry.uuid };
                break;
            case PlayerList::Whitelist:
                columns = { entry.name, entry.uuid };
                break;
            case PlayerList::BannedPlayers:
            case PlayerList::BannedIps:
                columns = { entry.key(listTab.list), entry.reason, entry.created, entry.expires };
                break;
        }
        auto* item = new QTreeWidgetItem(listTab.tree, columns);
        item->setSelected(selected.contains(columns.first()));
    }
    for (int i = 0; i < listTab.tree->columnCount() - 1; i++) {
        listTab.tree->resizeColumnToContents(i);
    }
}

void PlayersPage::updateControls()
{
    const bool running = isRunning();
    const bool hasSelection = !m_online->selectedItems().isEmpty();
    for (auto* button : m_onlineButtons) {
        button->setEnabled(running && hasSelection);
    }
    for (auto& listTab : m_tabs) {
        listTab.removeButton->setEnabled(!listTab.tree->selectedItems().isEmpty());
    }

    switch (m_instance->serverState()) {
        case ServerInstance::ServerState::Running:
            m_hint->setText(tr("The server is running: changes are sent to it as console commands."));
            break;
        case ServerInstance::ServerState::Stopped:
            m_hint->setText(tr("The server is stopped: changes are saved to its player lists and apply on the next start."));
            break;
        default:
            m_hint->setText(tr("The server is starting or stopping: changes are saved to its player lists, but the server may "
                               "overwrite them. Wait until it is running or stopped to be safe."));
            break;
    }
}

QStringList PlayersPage::selectedOnlinePlayers() const
{
    QStringList players;
    for (auto* item : m_online->selectedItems()) {
        players << item->text();
    }
    return players;
}

void PlayersPage::runCommand(const QString& command)
{
    if (!m_instance->sendCommand(command)) {
        CustomMessageBox::selectable(this, tr("Server not running"), tr("The command couldn't be sent because the server isn't running."),
                                     QMessageBox::Warning)
            ->show();
        return;
    }
    scheduleRefresh();
}

void PlayersPage::addTo(PlayerList list)
{
    bool ok = false;
    const bool ip = list == PlayerList::BannedIps;
    auto value = QInputDialog::getText(this, Server::playerListTitle(list), ip ? tr("IP address to ban:") : tr("Player name:"), QLineEdit::Normal, {}, &ok)
                     .trimmed();
    if (!ok || value.isEmpty()) {
        return;
    }
    if (ip ? !Server::isValidIp(value) : !Server::isValidPlayerName(value)) {
        CustomMessageBox::selectable(this, Server::playerListTitle(list),
                                     ip ? tr("\"%1\" is not a valid IP address.").arg(value)
                                        : tr("\"%1\" is not a valid player name. Names have 1 to 16 letters, digits or underscores.").arg(value),
                                     QMessageBox::Warning)
            ->show();
        return;
    }
    QString reason;
    if (isBanList(list)) {
        reason = QInputDialog::getText(this, Server::playerListTitle(list), tr("Reason (optional):"), QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok) {
            return;
        }
    }
    addTo(list, value, reason);
}

void PlayersPage::addTo(PlayerList list, const QString& nameOrIp, const QString& reason)
{
    if (isRunning()) {
        runCommand(Server::addCommand(list, nameOrIp, reason));
        return;
    }
    if (list == PlayerList::BannedIps) {
        addOffline(list, nameOrIp, {}, reason);
        return;
    }
    resolvePlayer(nameOrIp, [this, list, reason](const QString& name, const QString& uuid) { addOffline(list, name, uuid, reason); });
}

void PlayersPage::addOffline(PlayerList list, const QString& nameOrIp, const QString& uuid, const QString& reason)
{
    if (const auto problem = Server::addToPlayerList(*m_instance, list, nameOrIp, uuid, reason); !problem.isEmpty()) {
        CustomMessageBox::selectable(this, Server::playerListTitle(list), problem, QMessageBox::Critical)->show();
    }
    refresh();
}

void PlayersPage::removeSelected(ListTab& listTab)
{
    QStringList keys;
    for (auto* item : listTab.tree->selectedItems()) {
        keys << item->text(0);
    }
    if (keys.isEmpty()) {
        return;
    }
    if (isRunning()) {
        for (const auto& key : keys) {
            runCommand(Server::removeCommand(listTab.list, key));
        }
        return;
    }
    if (const auto problem = Server::removeFromPlayerList(*m_instance, listTab.list, keys); !problem.isEmpty()) {
        CustomMessageBox::selectable(this, Server::playerListTitle(listTab.list), problem, QMessageBox::Critical)->show();
    }
    refresh();
}

void PlayersPage::resolvePlayer(const QString& name, std::function<void(const QString&, const QString&)> callback)
{
    Server::ServerProperties props;
    props.load(m_instance->serverPropertiesPath());
    if (!props.boolValue("online-mode", true)) {
        callback(name, Server::offlinePlayerUuid(name));
        return;
    }
    if (m_lookupJob && m_lookupJob->isRunning()) {
        return;
    }

    // online mode servers know players by the UUID of their Minecraft account
    m_lookupJob.reset(new NetJob(tr("Look up player"), APPLICATION->network()));
    auto [request, response] = Net::ApiDownload::makeByteArray(QUrl(Server::Apis::mojangProfileUrl(name)));
    m_lookupJob->addNetAction(request);
    setEnabled(false);
    connect(m_lookupJob.get(), &Task::succeeded, this, [this, name, response, callback] {
        auto object = QJsonDocument::fromJson(*response).object();
        auto uuid = Server::formatUuid(object.value("id").toString());
        if (uuid.isEmpty()) {
            CustomMessageBox::selectable(this, tr("Player not found"), tr("There is no Minecraft account named \"%1\".").arg(name),
                                         QMessageBox::Warning)
                ->show();
            return;
        }
        callback(object.value("name").toString(name), uuid);
    });
    connect(m_lookupJob.get(), &Task::failed, this, [this, name](const QString& reason) {
        CustomMessageBox::selectable(this, tr("Player not found"),
                                     tr("Couldn't find the Minecraft account \"%1\": %2\n\nIf the server runs in offline mode, turn off "
                                        "online-mode in the server properties first.")
                                         .arg(name, reason),
                                     QMessageBox::Warning)
            ->show();
    });
    connect(m_lookupJob.get(), &Task::finished, this, [this] { setEnabled(true); });
    m_lookupJob->start();
}

void PlayersPage::setWhitelistEnabled(bool enabled)
{
    if (isRunning()) {
        runCommand(enabled ? "whitelist on" : "whitelist off");
        return;
    }
    Server::ServerProperties props;
    props.load(m_instance->serverPropertiesPath());
    props.setValue("white-list", enabled ? "true" : "false");
    if (!props.save(m_instance->serverPropertiesPath())) {
        CustomMessageBox::selectable(this, Server::playerListTitle(PlayerList::Whitelist), tr("Couldn't save the server properties."), QMessageBox::Critical)
            ->show();
    }
    refresh();
}

QWidget* PlayersPage::createAllPlayersTab()
{
    auto* widget = new QWidget(this);
    auto* layout = new QVBoxLayout(widget);
    m_allPlayers = new QTreeWidget(widget);
    m_allPlayers->setRootIsDecorated(false);
    m_allPlayers->setIconSize(QSize(24, 24));
    m_allPlayers->setHeaderLabels({ tr("Player"), tr("Status"), tr("Play time"), tr("Last seen"), tr("First seen"), tr("Last address") });
    m_allPlayers->setSortingEnabled(true);
    m_allPlayers->sortByColumn(3, Qt::DescendingOrder);
    m_allPlayers->setContextMenuPolicy(Qt::CustomContextMenu);
    m_allPlayers->setToolTip(tr("Right-click a player for more, or double-click to see their data"));
    layout->addWidget(m_allPlayers, 1);
    auto* hint = new QLabel(tr("Everyone the server knows: from its player data and caches, and the joins %1 saw in the console and logs.")
                                .arg(BuildConfig.LAUNCHER_DISPLAYNAME),
                            widget);
    hint->setWordWrap(true);
    hint->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(hint);

    connect(m_allPlayers, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) { openPlayerData(item->text(0)); });
    connect(m_allPlayers, &QWidget::customContextMenuRequested, this, [this](const QPoint& position) {
        if (auto* item = m_allPlayers->itemAt(position)) {
            showPlayerMenu(item->text(0), m_allPlayers->viewport()->mapToGlobal(position));
        }
    });
    return widget;
}

void PlayersPage::refreshKnownPlayers()
{
    m_known = Server::knownPlayers(*m_instance);
    m_allPlayers->setSortingEnabled(false);
    m_allPlayers->clear();
    for (const auto& player : m_known) {
        auto* item = new SortableItem(m_allPlayers);
        item->setIcon(0, Server::PlayerHeads::instance()->head(player.uuid));
        item->setText(0, player.name);
        item->setToolTip(0, player.uuid.isEmpty() ? tr("UUID unknown") : player.uuid);
        QStringList status{ player.online ? tr("Online") : tr("Offline") };
        for (const auto list : player.lists) {
            status << Server::playerListTitle(list);
        }
        item->setText(1, status.join(", "));
        if (player.playSeconds >= 0) {
            item->setText(2, Time::prettifyDuration(player.playSeconds));
            item->setData(2, Qt::UserRole, player.playSeconds);
        }
        if (player.online) {
            item->setText(3, tr("Now"));
            item->setData(3, Qt::UserRole, QDateTime::currentDateTime().addYears(100));
        } else if (player.lastSeen.isValid()) {
            item->setText(3, QLocale().toString(player.lastSeen, QLocale::ShortFormat));
            item->setData(3, Qt::UserRole, player.lastSeen);
        }
        if (player.firstSeen.isValid()) {
            item->setText(4, QLocale().toString(player.firstSeen, QLocale::ShortFormat));
            item->setData(4, Qt::UserRole, player.firstSeen);
        }
        item->setText(5, player.lastIp);
    }
    m_allPlayers->setSortingEnabled(true);
    for (int i = 0; i < m_allPlayers->columnCount(); i++) {
        m_allPlayers->resizeColumnToContents(i);
    }
}

void PlayersPage::refreshHeads()
{
    auto* heads = Server::PlayerHeads::instance();
    for (int i = 0; i < m_online->count(); i++) {
        auto* item = m_online->item(i);
        item->setIcon(heads->head(uuidFor(item->text())));
    }
    for (int i = 0; i < m_allPlayers->topLevelItemCount(); i++) {
        auto* item = m_allPlayers->topLevelItem(i);
        item->setIcon(0, heads->head(uuidFor(item->text(0))));
    }
}

QString PlayersPage::uuidFor(const QString& name) const
{
    return Server::uuidOfPlayer(*m_instance, m_known, name);
}

void PlayersPage::showPlayerMenu(const QString& name, const QPoint& globalPosition)
{
    // removing goes through the list tab, which knows whether to send a command or edit the file
    auto removeFrom = [this](PlayerList list, const QString& player) {
        auto& listTab = tab(list);
        listTab.tree->clearSelection();
        for (int i = 0; i < listTab.tree->topLevelItemCount(); i++) {
            auto* item = listTab.tree->topLevelItem(i);
            item->setSelected(item->text(0).compare(player, Qt::CaseInsensitive) == 0);
        }
        removeSelected(listTab);
    };
    auto has = [this](PlayerList list, const QString& player) {
        const auto& entries = tab(list).entries;
        return std::any_of(entries.begin(), entries.end(),
                           [&player](const Server::PlayerEntry& entry) { return entry.name.compare(player, Qt::CaseInsensitive) == 0; });
    };

    QMenu menu(this);
    auto* data = menu.addAction(tr("Player &Data..."), this, [this, name] { openPlayerData(name); });
    data->setEnabled(!uuidFor(name).isEmpty());
    menu.setDefaultAction(data);
    menu.addSeparator();

    const bool online = isRunning() && m_instance->onlinePlayers().contains(name, Qt::CaseInsensitive);
    auto* kick = menu.addAction(tr("&Kick..."), this, [this, name] {
        bool ok = false;
        auto reason = QInputDialog::getText(this, tr("Kick %1").arg(name), tr("Reason (optional):"), QLineEdit::Normal, {}, &ok);
        if (ok) {
            runCommand(reason.trimmed().isEmpty() ? "kick " + name : QString("kick %1 %2").arg(name, reason.trimmed()));
        }
    });
    kick->setEnabled(online);

    if (has(PlayerList::Operators, name)) {
        menu.addAction(tr("Remove &Operator"), this, [removeFrom, name] { removeFrom(PlayerList::Operators, name); });
    } else {
        menu.addAction(tr("Make &Operator"), this, [this, name] { addTo(PlayerList::Operators, name, {}); });
    }
    if (has(PlayerList::Whitelist, name)) {
        menu.addAction(tr("Remove from &Whitelist"), this, [removeFrom, name] { removeFrom(PlayerList::Whitelist, name); });
    } else {
        menu.addAction(tr("Add to &Whitelist"), this, [this, name] { addTo(PlayerList::Whitelist, name, {}); });
    }
    if (has(PlayerList::BannedPlayers, name)) {
        menu.addAction(tr("&Pardon"), this, [removeFrom, name] { removeFrom(PlayerList::BannedPlayers, name); });
    } else {
        menu.addAction(tr("&Ban..."), this, [this, name] {
            bool ok = false;
            auto reason = QInputDialog::getText(this, tr("Ban %1").arg(name), tr("Reason (optional):"), QLineEdit::Normal, {}, &ok);
            if (ok) {
                addTo(PlayerList::BannedPlayers, name, reason.trimmed());
            }
        });
    }
    menu.exec(globalPosition);
}

void PlayersPage::openPlayerData(const QString& name)
{
    const auto uuid = uuidFor(name);
    if (uuid.isEmpty()) {
        CustomMessageBox::selectable(this, tr("Player Data"),
                                     tr("The UUID of %1 isn't known yet, so their data can't be found. It is known once they joined the server.")
                                         .arg(name),
                                     QMessageBox::Information)
            ->exec();
        return;
    }
    auto* dialog = new PlayerDataDialog(m_instance, name, uuid, this);
    dialog->show();
}
