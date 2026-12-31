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

#include "HangarAPI.h"
#include "modplatform/CheckUpdateTask.h"

/// Finds newer versions of the plugins that come from Hangar
class HangarCheckUpdate : public CheckUpdateTask {
    Q_OBJECT

   public:
    HangarCheckUpdate(QList<Resource*>& resources,
                      std::vector<Version>& mcVersions,
                      QList<ModPlatform::ModLoaderType> loadersList,
                      ResourceFolderModel* resourceModel);

    /// The newest version to update to: not less stable than the installed one, unless there is nothing else
    static std::optional<ModPlatform::IndexedVersion> newest(QList<ModPlatform::IndexedVersion> versions,
                                                             ModPlatform::IndexedVersionType installedType);

   public slots:
    bool abort() override;

   protected slots:
    void executeTask() override;

   private:
    void check(Resource* resource, const QJsonDocument& answer);

    HangarAPI m_api;
    shared_qobject_ptr<HangarRequests> m_requests;
};
