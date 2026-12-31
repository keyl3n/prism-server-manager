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

#include "LoggedProcess.h"
#include "launch/LaunchStep.h"

class ServerInstance;

/// Runs the server process. Stays active until the server exits.
class ServerLaunch : public LaunchStep {
    Q_OBJECT
   public:
    explicit ServerLaunch(LaunchTask* parent);
    ~ServerLaunch() override = default;

    void executeTask() override;
    bool abort() override;
    bool canAbort() const override { return true; }
    void proceed() override {}

    bool sendInput(const QString& line) override;
    bool requestStop() override;

   private slots:
    void onStateChanged(LoggedProcess::State state);
    void onLog(const QStringList& lines, MessageLevel level);
    /// Java may wait for somebody to close a message box about why it can't start.
    void checkErrorBox();

   private:
    ServerInstance* m_instance;
    LoggedProcess m_process;
    QTimer m_stopTimer;
    QTimer m_errorBoxTimer;
    bool m_stopRequested = false;
};
