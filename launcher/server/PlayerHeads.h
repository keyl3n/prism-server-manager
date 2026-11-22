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
#include <QIcon>
#include <QObject>
#include <QSet>
#include <QStringList>

#include "net/NetJob.h"

namespace Server {

/**
 * The faces of the skins of Minecraft accounts, for showing players in lists.
 *
 * Skins are looked up on Mojang's session server (one at a time) and cached for a day in the data folder.
 * Players of offline mode servers have no account, and get the default face.
 */
class PlayerHeads : public QObject {
    Q_OBJECT
   public:
    static PlayerHeads* instance();

    /// The face of the player with this UUID; the default face until it is loaded
    QIcon head(const QString& uuid);
    QIcon defaultHead() const;

    /// Cuts the face (and the hat layer on top of it) out of a skin image
    static QImage faceFromSkin(const QImage& skin, int size);

   signals:
    void headLoaded(const QString& uuid);

   private:
    explicit PlayerHeads(QObject* parent);
    QString cachePath(const QString& uuid) const;
    void fetchNext();
    void finishFetch(const QString& uuid, const QImage& face);

    QHash<QString, QIcon> m_heads;
    QStringList m_queue;
    QSet<QString> m_done;
    NetJob::Ptr m_job;
    QByteArray* m_response = nullptr;
};

}  // namespace Server
