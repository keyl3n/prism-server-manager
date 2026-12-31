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

#include "HangarModPage.h"
#include "ui_ResourcePage.h"

#include "modplatform/hangar/HangarAPI.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/ResourceDownloadDialog.h"
#include "ui/pages/modplatform/ModModel.h"

namespace ResourceDownload {

HangarModPage::HangarModPage(ModDownloadDialog* dialog, BaseInstance& instance) : ModPage(dialog, instance)
{
    const auto loaders = static_cast<ServerInstance&>(instance).supportedModLoaders().value_or(ModPlatform::Paper);
    m_model = new ModModel(instance, new HangarAPI(loaders), Hangar::debugName(), Hangar::metaEntryBase());
    m_ui->packView->setModel(m_model);

    addSortings();

    // sometimes Qt just ignores virtual slots and doesn't work as intended it seems,
    // so it's best not to connect them in the parent's constructor...
    connect(m_ui->sortByBox, &QComboBox::currentIndexChanged, this, &HangarModPage::triggerSearch);
    connect(m_ui->packView->selectionModel(), &QItemSelectionModel::currentChanged, this, &HangarModPage::onSelectionChanged);
    connect(m_ui->versionSelectionBox, &QComboBox::currentIndexChanged, this, &HangarModPage::onVersionSelectionChanged);
    connect(m_ui->resourceSelectionButton, &QPushButton::clicked, this, &HangarModPage::onResourceSelected);

    m_ui->packDescription->setMetaEntry(metaEntryBase());
}

std::unique_ptr<ModFilterWidget> HangarModPage::createFilterWidget()
{
    return ModFilterWidget::create(&static_cast<ServerInstance&>(m_baseInstance), false);
}

}  // namespace ResourceDownload
