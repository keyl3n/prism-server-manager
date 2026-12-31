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

class ServerInstance;
class SettingsObject;
class JavaSettingsWidget;
class CustomCommands;
class EnvironmentVariables;
class NotificationSettingsWidget;
class QCheckBox;
class QGroupBox;
class QLineEdit;
class QSpinBox;
class QTabWidget;

/// Settings of a server instance, or the global defaults for all servers if no instance is given.
class ServerSettingsWidget : public QWidget {
    Q_OBJECT
   public:
    explicit ServerSettingsWidget(ServerInstance* instance, QWidget* parent = nullptr);
    ~ServerSettingsWidget() override = default;

    void loadSettings();
    void saveSettings();

   protected:
    ServerInstance* m_instance;

   private:
    SettingsObject* settings() const;

    QTabWidget* m_tabs = nullptr;

    // instance only
    QLineEdit* m_serverArgs = nullptr;
    QLineEdit* m_stopCommand = nullptr;
    QCheckBox* m_startWithManager = nullptr;

    QGroupBox* m_behaviourGroup = nullptr;
    QCheckBox* m_autoRestart = nullptr;
    QSpinBox* m_autoRestartDelay = nullptr;
    QSpinBox* m_stopTimeout = nullptr;

    QGroupBox* m_consoleGroup = nullptr;
    QCheckBox* m_showConsole = nullptr;
    QCheckBox* m_autoCloseConsole = nullptr;
    QCheckBox* m_showConsoleOnError = nullptr;

    JavaSettingsWidget* m_java = nullptr;
    CustomCommands* m_customCommands = nullptr;
    EnvironmentVariables* m_environment = nullptr;
    // the global ones have a page of their own
    NotificationSettingsWidget* m_notifications = nullptr;
};
