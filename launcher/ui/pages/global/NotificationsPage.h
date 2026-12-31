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
#include "ui/widgets/NotificationSettingsWidget.h"

/// Notifications of all servers that don't have settings of their own
class NotificationsPage : public NotificationSettingsWidget, public BasePage {
    Q_OBJECT

   public:
    explicit NotificationsPage(QWidget* parent = nullptr) : NotificationSettingsWidget(nullptr, parent) {}
    ~NotificationsPage() override = default;

    QString displayName() const override { return tr("Notifications"); }
    QIcon icon() const override { return QIcon::fromTheme("news"); }
    QString id() const override { return "notification-settings"; }
    QString helpPage() const override { return "Notifications"; }
    bool apply() override
    {
        saveSettings();
        return true;
    }
};
