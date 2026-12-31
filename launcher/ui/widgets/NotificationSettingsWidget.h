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

#include <QHash>
#include <QWidget>

class QCheckBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class ServerInstance;
class SettingsObject;

/// Which events are reported on the desktop and on Discord, for all servers or for one of them
class NotificationSettingsWidget : public QWidget {
    Q_OBJECT
   public:
    /// Pass nullptr to edit the global settings
    explicit NotificationSettingsWidget(ServerInstance* instance, QWidget* parent = nullptr);

    void loadSettings();
    void saveSettings();

   private:
    SettingsObject* settings() const;
    void updateState();
    void test();

    ServerInstance* m_instance;
    QGroupBox* m_group = nullptr;
    QHash<QString, QCheckBox*> m_desktop;
    QHash<QString, QCheckBox*> m_discord;
    QSpinBox* m_tpsBelow = nullptr;
    QLineEdit* m_webhook = nullptr;
    QPushButton* m_test = nullptr;
    QLabel* m_webhookStatus = nullptr;
    // only for all servers
    QCheckBox* m_checkUpdates = nullptr;
    QSpinBox* m_updateInterval = nullptr;
};
