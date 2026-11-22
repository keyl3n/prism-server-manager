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

#include "server/ServerScheduler.h"
#include "ui/pages/BasePage.h"

class ServerInstance;
class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QTimeEdit;
class QTreeWidget;

/// Edits one scheduled task
class ScheduledTaskDialog : public QDialog {
    Q_OBJECT
   public:
    ScheduledTaskDialog(const Server::ScheduledTask& task, bool proxy, QWidget* parent = nullptr);
    Server::ScheduledTask task() const;

   private:
    void updateControls();

    Server::ScheduledTask m_task;
    QComboBox* m_action;
    QLabel* m_commandsLabel;
    QPlainTextEdit* m_commands;
    QRadioButton* m_daily;
    QTimeEdit* m_time;
    QList<QCheckBox*> m_days;
    QRadioButton* m_interval;
    QSpinBox* m_intervalValue;
    QComboBox* m_intervalUnit;
    QLabel* m_warnLabel;
    QSpinBox* m_warn;
    QCheckBox* m_enabled;
};

/// Lists the scheduled tasks of a server
class SchedulePage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit SchedulePage(ServerInstance* instance, QWidget* parent = nullptr);
    ~SchedulePage() override = default;

    QString displayName() const override { return tr("Schedule"); }
    QIcon icon() const override { return QIcon::fromTheme("custom-commands"); }
    QString id() const override { return "schedule"; }
    QString helpPage() const override { return "Server-schedule"; }

   private:
    void refresh();
    void updateControls();
    int selectedIndex() const;
    void addTask();
    void editTask();
    void removeTask();
    void runTask();

    ServerInstance* m_instance;
    QTreeWidget* m_list;
    QPushButton* m_edit;
    QPushButton* m_remove;
    QPushButton* m_run;
    bool m_refreshing = false;
};
