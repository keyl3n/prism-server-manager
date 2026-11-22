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
#include <QWidget>
#include <functional>

#include "server/LuckPerms.h"
#include "ui/pages/BasePage.h"

class ServerInstance;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTreeWidget;

/// Asks for a permission, parent group or prefix/suffix/meta value to add
class LuckPermsNodeDialog : public QDialog {
    Q_OBJECT
   public:
    enum class Kind { Permission, Parent, ChatMeta };

    LuckPermsNodeDialog(Kind kind, const QStringList& groups, const QStringList& knownPermissions, QWidget* parent = nullptr);
    /// the command to give to the group or user, e.g. "permission set some.node true server=lobby"
    QString command() const;

   private:
    void updateControls();
    bool validate();
    void accept() override;

    Kind m_kind;
    QLineEdit* m_node = nullptr;
    QComboBox* m_value = nullptr;
    QComboBox* m_group = nullptr;
    QComboBox* m_metaKind = nullptr;
    QSpinBox* m_priority = nullptr;
    QLineEdit* m_metaKey = nullptr;
    QLineEdit* m_text = nullptr;
    QLineEdit* m_context = nullptr;
    QLineEdit* m_duration = nullptr;
    QLabel* m_error = nullptr;
};

/// The parents, permissions, prefixes, suffixes and meta values of a group or user
class LuckPermsHolderEditor : public QWidget {
    Q_OBJECT
   public:
    using Runner = std::function<void(const QStringList& commands)>;

    explicit LuckPermsHolderEditor(Runner runner, QWidget* parent = nullptr);

    /// holderCommand is how the commands address the holder: "group admin" or "user Steve"
    void setHolder(const QString& holderCommand, const Server::LuckPerms::Holder* holder, const QStringList& groups,
                   const QStringList& knownPermissions);
    void setLive(bool live);

   private:
    void updateButtons();
    void addNode(LuckPermsNodeDialog::Kind kind);
    void removeSelected(QTreeWidget* tree);
    void toggleSelected();
    void filterPermissions();
    static QString removeCommand(const Server::LuckPerms::Node& node);

    Runner m_runner;
    QString m_holderCommand;
    QList<Server::LuckPerms::Node> m_parents;
    QList<Server::LuckPerms::Node> m_permissions;
    QList<Server::LuckPerms::Node> m_chatMeta;
    QStringList m_groups;
    QStringList m_knownPermissions;
    bool m_live = false;
    bool m_hasHolder = false;

    QTabWidget* m_tabs;
    QLineEdit* m_permissionFilter;
    QTreeWidget* m_permissionTree;
    QTreeWidget* m_parentTree;
    QTreeWidget* m_metaTree;
    QList<QPushButton*> m_addButtons;
    QPushButton* m_removePermission;
    QPushButton* m_togglePermission;
    QPushButton* m_removeParent;
    QPushButton* m_removeMeta;
};

/// The groups, users and tracks of LuckPerms, kept up to date while the page is open
class LuckPermsPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit LuckPermsPage(ServerInstance* instance, QWidget* parent = nullptr);
    ~LuckPermsPage() override;

    QString displayName() const override { return tr("LuckPerms"); }
    QIcon icon() const override { return QIcon::fromTheme("accounts"); }
    QString id() const override { return "luckperms"; }
    QString helpPage() const override { return "Server-luckperms"; }
    bool shouldDisplay() const override;
    void openedImpl() override;
    void closedImpl() override;

   private:
    QWidget* createGroupsTab();
    QWidget* createUsersTab();
    QWidget* createTracksTab();
    void refresh();
    void updateStatus();
    void fillGroups();
    void fillUsers();
    void fillTracks();
    void showGroup();
    void showUser();
    void showTrack();
    void run(const QStringList& commands);
    QString selectedGroup() const;
    QString selectedUser() const;
    QString selectedTrack() const;
    QStringList groupNames() const;
    QStringList knownPermissions() const;

    ServerInstance* m_instance;
    Server::LuckPerms::Manager* m_manager;

    QLabel* m_status;
    QPushButton* m_refresh;
    QLabel* m_replies;

    QListWidget* m_groupList;
    QPushButton* m_newGroup;
    QPushButton* m_deleteGroup;
    QLabel* m_groupTitle;
    QLineEdit* m_displayName;
    QPushButton* m_setDisplayName;
    QSpinBox* m_weight;
    QPushButton* m_setWeight;
    LuckPermsHolderEditor* m_groupEditor;

    QLineEdit* m_userFilter;
    QListWidget* m_userList;
    QLabel* m_userTitle;
    QComboBox* m_userTrack;
    QPushButton* m_promote;
    QPushButton* m_demote;
    LuckPermsHolderEditor* m_userEditor;

    QListWidget* m_trackList;
    QPushButton* m_newTrack;
    QPushButton* m_deleteTrack;
    QListWidget* m_trackGroups;
    QPushButton* m_addTrackGroup;
    QPushButton* m_removeTrackGroup;
    QPushButton* m_moveUp;
    QPushButton* m_moveDown;
};
