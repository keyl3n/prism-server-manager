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

#include <QDialog>
#include <memory>

#include "BaseVersion.h"
#include "server/ServerType.h"

class VersionSelectWidget;
class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QGroupBox;
namespace Server {
class ServerVersionList;
}

/// Lets the user pick server software, version and build for an existing server.
class ServerSoftwareDialog : public QDialog {
    Q_OBJECT
   public:
    ServerSoftwareDialog(Server::Type type, const QString& version, const QString& build, QWidget* parent = nullptr);
    ~ServerSoftwareDialog() override;

    Server::Type selectedType() const { return m_type; }
    QString selectedVersion() const;
    QString selectedBuild() const;

   private slots:
    void typeChanged();
    void primaryVersionChanged(BaseVersion::Ptr version);
    void updateFilter();
    void updateButtons();

   private:
    Server::Type m_type;
    QString m_initialVersion;
    QString m_initialBuild;

    std::shared_ptr<Server::ServerVersionList> m_primaryList;
    std::shared_ptr<Server::ServerVersionList> m_buildList;
    BaseVersion::Ptr m_selectedVersion;

    QComboBox* m_typeBox = nullptr;
    QGroupBox* m_versionGroup = nullptr;
    QGroupBox* m_buildGroup = nullptr;
    VersionSelectWidget* m_versionSelect = nullptr;
    VersionSelectWidget* m_buildSelect = nullptr;
    QCheckBox* m_showSnapshots = nullptr;
    QDialogButtonBox* m_buttons = nullptr;
};
