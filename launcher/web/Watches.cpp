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

#include "Routes.h"

#include "server/LuckPerms.h"
#include "server/ServerMonitor.h"

namespace Web {

using namespace std::chrono_literals;

Watches::~Watches()
{
    for (const auto& watch : std::as_const(m_watches)) {
        watch.stop();
    }
}

void Watches::watch(const QString& key, QObject* owner, const std::function<void(bool)>& turn)
{
    // browsers that are gone don't say goodbye
    constexpr auto patience = 40s;
    if (const auto found = m_watches.constFind(key); found != m_watches.constEnd()) {
        found->timer->start(patience);
        return;
    }
    turn(true);
    Watch watch;
    const QPointer<QObject> guard(owner);
    watch.stop = [guard, turn] {
        if (guard) {
            turn(false);
        }
    };
    watch.timer = std::make_shared<QTimer>();
    watch.timer->setSingleShot(true);
    watch.timer->start(patience);
    connect(watch.timer.get(), &QTimer::timeout, this, [this, key] {
        const auto expired = m_watches.take(key);
        expired.stop();
        // the timer can't be deleted while it calls this
        QTimer::singleShot(0, this, [timer = expired.timer] {});
    });
    m_watches.insert(key, watch);
}

void Watches::watchTps(ServerInstance* server)
{
    auto* monitor = server->monitor();
    watch("tps/" + server->id(), monitor, [monitor](bool on) { monitor->watchTps(on); });
}

void Watches::watchLuckPerms(ServerInstance* server)
{
    auto* manager = server->luckPerms();
    watch("luckperms/" + server->id(), manager, [manager](bool on) { manager->watch(on); });
}

}  // namespace Web
