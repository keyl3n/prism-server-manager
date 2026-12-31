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
#include <QList>
#include <QString>

class Resource;
class ResourceFolderModel;
class ServerInstance;

namespace Server {

/**
 * The old versions of plugins and mods. An update puts the jar it replaces in here, so it can be put back when the new
 * version turns out to be broken.
 *
 * They're in the folder "plugin-history" next to the settings of the server, with one folder for each plugin:
 *   plugin-history/luckperms/20260101-120000/{LuckPerms-5.5.91.jar, version.json, luckperms.pw.toml}
 */
class ContentHistory {
   public:
    /// Older ones are deleted
    static constexpr int maxVersions = 3;

    struct Version {
        QString key;        //!< the plugin
        QString id;         //!< the folder of this version
        QString name;       //!< of the plugin
        QString version;
        QString fileName;   //!< without ".disabled"
        QDateTime replaced;
        qint64 size = 0;
        QString jar;        //!< the path of the kept file
    };

    explicit ContentHistory(QString folder) : m_folder(std::move(folder)) {}
    explicit ContentHistory(const ServerInstance* instance);

    /// What versions of the same plugin have in common: its own ID, or its name on the site it's from
    static QString keyOf(const Resource& resource);

    /// Keeps a copy of the installed file. Returns what went wrong, or nothing.
    QString keep(const Resource& resource);

    /// The kept versions of a plugin, newest first, without the installed one
    QList<Version> versions(const Resource& resource) const;

    /// Puts an old version in the place of the installed one, which is kept instead. Returns what went wrong, or nothing.
    QString restore(const Version& version, const Resource& installed, ResourceFolderModel* model);

   private:
    QList<Version> all(const QString& key) const;
    void prune(const QString& key);

    QString m_folder;
};

}  // namespace Server
