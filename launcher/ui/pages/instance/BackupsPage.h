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

#include <QWidget>

#include "server/ServerBackups.h"
#include "ui/pages/BasePage.h"

class ServerInstance;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QTreeWidget;

/// Lists the backups of a server, makes and restores them, and holds the backup settings
class BackupsPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit BackupsPage(ServerInstance* instance, QWidget* parent = nullptr);
    ~BackupsPage() override = default;

    QString displayName() const override { return tr("Backups"); }
    QIcon icon() const override { return QIcon::fromTheme("export"); }
    QString id() const override { return "backups"; }
    QString helpPage() const override { return "Server-backups"; }
    void openedImpl() override;

    /// Backs the server up before its software changes, if that is turned on. Returns false if the change should not go ahead.
    static bool backUpBeforeUpdate(ServerInstance* instance, QWidget* parent);

   private:
    void refresh();
    void updateControls();
    void loadSettings();
    void saveSettings();
    void backUpNow();
    void restoreSelected();
    void deleteSelected();
    QList<Server::Backup> selectedBackups() const;
    /// runs a backup or restore task with a progress dialog; returns true on success
    static bool runTask(Task::Ptr task, const QString& title, QWidget* parent);

    ServerInstance* m_instance;
    QList<Server::Backup> m_backups;
    bool m_loading = false;

    QTreeWidget* m_list;
    QLabel* m_summary;
    QPushButton* m_backUp;
    QPushButton* m_restore;
    QPushButton* m_delete;

    QRadioButton* m_worldsOnly;
    QRadioButton* m_wholeServer;
    QCheckBox* m_automatic;
    QSpinBox* m_interval;
    QCheckBox* m_skipIdle;
    QCheckBox* m_beforeUpdate;
    QSpinBox* m_keep;
    QLineEdit* m_folder;
};
