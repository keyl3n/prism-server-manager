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
#include <QJsonObject>
#include <QObject>
#include <QPointer>

#include "MessageLevel.h"

class LogModel;
class ServerInstance;

namespace Web {

class Call;

/// "[level, text]" or "[level, [[text, style], ...]]" for lines with colors, for the browser to show. Only what the login may see.
QJsonArray lineToJson(MessageLevel level, const QString& text, const Call& call);

/**
 * Numbers the lines in the console of a server, so browsers can ask for what is new since the last time.
 *
 * The console throws old lines away when it gets too long, and starts anew with each launch of the server. The epoch tells the
 * browser when it has to do the same.
 */
class ConsoleFeed : public QObject {
    Q_OBJECT
   public:
    explicit ConsoleFeed(ServerInstance* server);

    /// The lines since the given number, at most the newest 'limit' ones
    QJsonObject read(int epoch, qint64 since, int limit, const Call& call) const;

   private:
    void attach();

    QPointer<ServerInstance> m_server;
    QPointer<LogModel> m_log;
    int m_epoch = 0;
    /// the number of the oldest line that is still there
    qint64 m_first = 0;
};

}  // namespace Web
