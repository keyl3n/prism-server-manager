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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QString>

namespace Server {

/// A newer version of an installed plugin or mod
struct ContentUpdate {
    QString file;        //!< the installed file
    QString name;
    QString oldVersion;
    QString newVersion;
    QString provider;    //!< "Modrinth", "Hangar", ...

    static QString listToJson(const QList<ContentUpdate>& updates)
    {
        QJsonArray array;
        for (const auto& update : updates) {
            array.append(QJsonObject{ { "file", update.file },
                                      { "name", update.name },
                                      { "old", update.oldVersion },
                                      { "new", update.newVersion },
                                      { "provider", update.provider } });
        }
        return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
    }

    static QList<ContentUpdate> listFromJson(const QString& json)
    {
        QList<ContentUpdate> updates;
        const auto array = QJsonDocument::fromJson(json.toUtf8()).array();
        for (const auto& value : array) {
            const auto object = value.toObject();
            updates.append({ object["file"].toString(), object["name"].toString(), object["old"].toString(), object["new"].toString(),
                             object["provider"].toString() });
        }
        return updates;
    }
};

}  // namespace Server
