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

#include "ui/pages/BasePage.h"
#include "ui/widgets/ServerSettingsWidget.h"

/// Global defaults for all servers
class ServerPage : public ServerSettingsWidget, public BasePage {
    Q_OBJECT

   public:
    explicit ServerPage(QWidget* parent = nullptr) : ServerSettingsWidget(nullptr, parent) {}
    ~ServerPage() override = default;

    QString displayName() const override { return tr("Servers"); }
    QIcon icon() const override { return QIcon::fromTheme("minecraft"); }
    QString id() const override { return "server-settings"; }
    QString helpPage() const override { return "Server-settings"; }
    bool apply() override
    {
        saveSettings();
        return true;
    }
};
