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

#include <QDateTime>
#include <QFrame>
#include <functional>

class QLabel;
class QPushButton;
class ServerInstance;

/// Says why the server crashed or didn't start and what to do about it. Hidden while there is nothing to say.
class CrashBanner : public QFrame {
    Q_OBJECT
   public:
    /// selectPage opens a page of the server by its ID
    CrashBanner(ServerInstance* instance, std::function<void(const QString&)> selectPage, QWidget* parent = nullptr);

   private:
    void update();

    ServerInstance* m_instance;
    std::function<void(const QString&)> m_selectPage;
    QString m_page;
    QDateTime m_dismissed;

    QLabel* m_title;
    QLabel* m_text;
    QPushButton* m_goToPage;
    QPushButton* m_openReport;
};
