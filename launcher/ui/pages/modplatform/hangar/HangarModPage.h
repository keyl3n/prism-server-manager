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

#include "ui/pages/modplatform/ModPage.h"

namespace ResourceDownload {

namespace Hangar {
static inline QString displayName()
{
    return "Hangar";
}
static inline QIcon icon()
{
    return QIcon::fromTheme("hangar");
}
static inline QString id()
{
    return "hangar";
}
static inline QString debugName()
{
    return "Hangar";
}
static inline QString metaEntryBase()
{
    return "HangarPlugins";
}
}  // namespace Hangar

/// Downloads plugins from Hangar, the plugin repository of PaperMC
class HangarModPage : public ModPage {
    Q_OBJECT

   public:
    static HangarModPage* create(ModDownloadDialog* dialog, BaseInstance& instance)
    {
        return ModPage::create<HangarModPage>(dialog, instance);
    }

    HangarModPage(ModDownloadDialog* dialog, BaseInstance& instance);
    ~HangarModPage() override = default;

    bool shouldDisplay() const override { return true; }

    auto displayName() const -> QString override { return Hangar::displayName(); }
    auto icon() const -> QIcon override { return Hangar::icon(); }
    auto id() const -> QString override { return Hangar::id(); }
    auto debugName() const -> QString override { return Hangar::debugName(); }
    auto metaEntryBase() const -> QString override { return Hangar::metaEntryBase(); }

    auto helpPage() const -> QString override { return "Mod-platform"; }

    std::unique_ptr<ModFilterWidget> createFilterWidget() override;
};

}  // namespace ResourceDownload
