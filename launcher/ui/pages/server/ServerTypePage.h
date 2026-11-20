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

#include <QWidget>
#include <memory>

#include "BaseVersion.h"
#include "server/ServerType.h"
#include "ui/pages/BasePage.h"

class NewInstanceDialog;
class VersionSelectWidget;
class QCheckBox;
class QGroupBox;
class QLineEdit;
class QSpinBox;
namespace Server {
class ServerVersionList;
}

/// Page of the "new server" dialog for one kind of server software.
class ServerTypePage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    ServerTypePage(NewInstanceDialog* dialog, Server::Type type, QWidget* parent = nullptr);
    ~ServerTypePage() override;

    QString displayName() const override;
    QIcon icon() const override;
    QString id() const override;
    QString helpPage() const override { return "Creating-Servers"; }
    bool shouldDisplay() const override;
    void openedImpl() override;

   private slots:
    void primaryVersionChanged(BaseVersion::Ptr version);
    void buildVersionChanged(BaseVersion::Ptr version);
    void updateFilter();
    void browseCustomJar();
    void suggestCurrent();

   private:
    NewInstanceDialog* m_dialog;
    Server::Type m_type;
    bool m_initialized = false;

    std::shared_ptr<Server::ServerVersionList> m_primaryList;
    std::shared_ptr<Server::ServerVersionList> m_buildList;
    BaseVersion::Ptr m_selectedVersion;
    BaseVersion::Ptr m_selectedBuild;

    VersionSelectWidget* m_versionSelect = nullptr;
    VersionSelectWidget* m_buildSelect = nullptr;
    QGroupBox* m_buildGroup = nullptr;
    QCheckBox* m_showSnapshots = nullptr;
    QLineEdit* m_customJar = nullptr;
    QSpinBox* m_port = nullptr;
    QCheckBox* m_eula = nullptr;
};
