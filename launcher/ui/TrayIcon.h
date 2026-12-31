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

#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>
#include <QTimer>

/// The icon in the system tray: shows how the servers are doing, starts and stops them, and shows notifications
class TrayIcon : public QObject {
    Q_OBJECT
   public:
    explicit TrayIcon(QObject* parent = nullptr);
    ~TrayIcon() override;

    /// Whether there is an icon the user can bring the window back with
    bool isShown() const;
    /// The first time the window is closed into the tray, says where it went
    void explainOnce();

   public slots:
    void notify(const QString& title, const QString& text, const QString& instanceId, bool problem);

   private:
    void applySettings();
    void updateStatus();
    void buildMenu();
    void openWindow();

    QSystemTrayIcon m_icon;
    QMenu m_menu;
    QTimer m_updateTimer;
    QString m_messageInstance;
};
