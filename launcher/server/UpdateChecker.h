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
#include <QObject>
#include <QPointer>
#include <QTimer>

#include "ContentUpdateTask.h"

class InstanceList;
class ServerInstance;
class SettingsObject;

namespace Server {

/// Looks for newer versions of the plugins and mods of all servers every now and then
class UpdateChecker : public QObject {
    Q_OBJECT
   public:
    UpdateChecker(SettingsObject* settings, InstanceList* instances);
    ~UpdateChecker() override;

    static void registerSettings(SettingsObject* settings);

    /// Checks a server now, or as soon as the current check is done
    void check(ServerInstance* instance);
    bool isChecking(const ServerInstance* instance) const { return m_current == instance || m_queue.contains(instance->id()); }

   signals:
    /// There are updates that the last check didn't find
    void updatesFound(ServerInstance* instance);
    void checkFinished(ServerInstance* instance);

   private:
    void tick();
    void next();
    void finished();

    SettingsObject* m_settings;
    InstanceList* m_instances;
    QTimer m_timer;
    QStringList m_queue;
    QPointer<ServerInstance> m_current;
    shared_qobject_ptr<ContentUpdateTask> m_task;
    /// servers whose files no site knew, which also happens when there is no connection
    QHash<QString, QDateTime> m_tryAgain;
};

}  // namespace Server
