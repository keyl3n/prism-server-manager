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

#include "server/ServerVersionList.h"
#include "ui/pages/BasePage.h"

class ServerInstance;
class QLabel;
class QPushButton;

/// Shows which server software is installed and lets the user change or reinstall it.
class ServerSoftwarePage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit ServerSoftwarePage(ServerInstance* instance, QWidget* parent = nullptr);
    ~ServerSoftwarePage() override = default;

    QString displayName() const override { return tr("Software"); }
    QIcon icon() const override;
    QString id() const override { return "software"; }
    QString helpPage() const override { return "Server-software"; }
    void openedImpl() override;

   private slots:
    void refresh();
    void changeSoftware();
    void reinstall();
    void selectCustomJar();
    void checkForUpdates();
    void applyUpdate();

   private:
    ServerInstance* m_instance;
    QLabel* m_icon = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_details = nullptr;
    QPushButton* m_change = nullptr;
    QPushButton* m_reinstall = nullptr;
    QPushButton* m_selectJar = nullptr;

    // updates of the server software
    void evaluateUpdates();
    QLabel* m_updateStatus = nullptr;
    QPushButton* m_checkUpdates = nullptr;
    QPushButton* m_applyUpdate = nullptr;
    std::shared_ptr<Server::ServerVersionList> m_buildList;
    std::shared_ptr<Server::ServerVersionList> m_versionList;
    int m_pendingLists = 0;
    bool m_checked = false;
    /// the version and build to update to, if there is one
    QString m_updateVersion;
    QString m_updateBuild;
};
