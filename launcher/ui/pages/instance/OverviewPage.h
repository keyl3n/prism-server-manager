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

#include <QTimer>
#include <QWidget>

#include "net/NetJob.h"
#include "ui/pages/BasePage.h"

class ServerInstance;
class StatTile;
class QLabel;
class QPushButton;

/// The state of a server at a glance: status, resource usage and how players connect to it
class OverviewPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit OverviewPage(ServerInstance* instance, QWidget* parent = nullptr);
    ~OverviewPage() override;

    QString displayName() const override { return tr("Overview"); }
    QIcon icon() const override { return QIcon::fromTheme("status-good"); }
    QString id() const override { return "overview"; }
    QString helpPage() const override { return "Server-overview"; }
    void openedImpl() override;
    void closedImpl() override;

    /// IPv4 addresses of this computer in its local networks
    static QStringList localAddresses();

   private:
    void updateStatus();
    void updateUsage();
    void updateTps();
    void updateAddresses();
    void lookUpPublicAddress();
    void testReachability();
    QString addressWithPort(const QString& ip) const;

    ServerInstance* m_instance;
    QTimer m_clock;

    QLabel* m_status;
    QLabel* m_software;
    StatTile* m_cpu;
    StatTile* m_memory;
    StatTile* m_tps;

    QLabel* m_localAddress;
    QPushButton* m_copyLocal;
    QLabel* m_publicAddress;
    QPushButton* m_lookUpPublic;
    QPushButton* m_copyPublic;
    QPushButton* m_test;
    QLabel* m_testResult;
    QLabel* m_portHint;

    QString m_publicIp;
    NetJob::Ptr m_job;
};
