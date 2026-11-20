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

#include "ServerSoftwareDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QVBoxLayout>

#include "Application.h"
#include "Filter.h"
#include "icons/IconList.h"
#include "server/ServerVersionList.h"
#include "ui/widgets/VersionSelectWidget.h"

ServerSoftwareDialog::ServerSoftwareDialog(Server::Type type, const QString& version, const QString& build, QWidget* parent)
    : QDialog(parent), m_type(type), m_initialVersion(version), m_initialBuild(build)
{
    setWindowTitle(tr("Change Server Software"));
    resize(640, 640);
    auto* layout = new QVBoxLayout(this);

    auto* typeRow = new QFormLayout();
    m_typeBox = new QComboBox(this);
    for (const auto& info : Server::allTypes()) {
        if (info.type == Server::Type::Custom) {
            continue;
        }
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
        if (info.type == Server::Type::Bedrock) {
            continue;
        }
#endif
        m_typeBox->addItem(APPLICATION->icons()->getIcon(info.iconKey), info.name, static_cast<int>(info.type));
    }
    m_typeBox->setCurrentIndex(qMax(0, m_typeBox->findData(static_cast<int>(type))));
    typeRow->addRow(tr("Server &software:"), m_typeBox);
    layout->addLayout(typeRow);

    auto* warning = new QLabel(tr("The new software is installed the next time the server starts. Your worlds and configuration are kept, "
                                  "but switching between different kinds of software (for example from Forge to Paper) may require "
                                  "removing incompatible mods or plugins. Make a backup first."),
                               this);
    warning->setWordWrap(true);
    layout->addWidget(warning);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);

    m_versionGroup = new QGroupBox(splitter);
    auto* versionLayout = new QVBoxLayout(m_versionGroup);
    m_versionSelect = new VersionSelectWidget(m_versionGroup);
    m_versionSelect->setEmptyErrorString(tr("Couldn't load or download the version list!"));
    versionLayout->addWidget(m_versionSelect);
    m_showSnapshots = new QCheckBox(tr("Show snapshots, pre-releases and previews"), m_versionGroup);
    versionLayout->addWidget(m_showSnapshots);
    splitter->addWidget(m_versionGroup);

    m_buildGroup = new QGroupBox(splitter);
    auto* buildLayout = new QVBoxLayout(m_buildGroup);
    m_buildSelect = new VersionSelectWidget(m_buildGroup);
    m_buildSelect->setEmptyErrorString(tr("Couldn't load or download the list of builds!"));
    buildLayout->addWidget(m_buildSelect);
    splitter->addWidget(m_buildGroup);
    layout->addWidget(splitter, 1);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(m_buttons);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_typeBox, &QComboBox::currentIndexChanged, this, &ServerSoftwareDialog::typeChanged);
    connect(m_showSnapshots, &QCheckBox::toggled, this, &ServerSoftwareDialog::updateFilter);
    connect(m_versionSelect, &VersionSelectWidget::selectedVersionChanged, this, &ServerSoftwareDialog::primaryVersionChanged);
    connect(m_buildSelect, &VersionSelectWidget::selectedVersionChanged, this, &ServerSoftwareDialog::updateButtons);

    typeChanged();
}

ServerSoftwareDialog::~ServerSoftwareDialog() = default;

QString ServerSoftwareDialog::selectedVersion() const
{
    auto version = m_versionSelect->selectedVersion();
    return version ? version->descriptor() : QString();
}

QString ServerSoftwareDialog::selectedBuild() const
{
    if (Server::info(m_type).builds == Server::BuildKind::None) {
        return {};
    }
    auto build = m_buildSelect->selectedVersion();
    return build ? build->descriptor() : QString();
}

void ServerSoftwareDialog::typeChanged()
{
    m_type = static_cast<Server::Type>(m_typeBox->currentData().toInt());
    const auto& info = Server::info(m_type);
    m_versionGroup->setTitle(info.versionLabel);
    m_buildGroup->setTitle(info.buildLabel);
    m_buildGroup->setVisible(info.builds != Server::BuildKind::None);

    updateFilter();
    m_versionSelect->setCurrentVersion(m_initialVersion);
    auto list = Server::Versions::primary(m_type);
    m_versionSelect->initialize(list.get());
    m_primaryList = list;

    if (info.builds == Server::BuildKind::Loader) {
        m_buildSelect->setCurrentVersion(m_initialBuild);
        auto builds = Server::Versions::builds(m_type, {});
        m_buildSelect->initialize(builds.get());
        m_buildList = builds;
    }
    updateButtons();
}

void ServerSoftwareDialog::primaryVersionChanged(BaseVersion::Ptr version)
{
    m_selectedVersion = std::move(version);
    if (m_selectedVersion && Server::info(m_type).builds == Server::BuildKind::PerVersion) {
        m_buildSelect->setCurrentVersion(m_initialBuild);
        m_buildSelect->setEmptyString(tr("No builds are available for %1.").arg(m_selectedVersion->name()));
        auto builds = Server::Versions::builds(m_type, m_selectedVersion->descriptor());
        m_buildSelect->initialize(builds.get());
        m_buildList = builds;
    }
    updateButtons();
}

void ServerSoftwareDialog::updateFilter()
{
    QString pattern = m_showSnapshots->isChecked() ? "^(release|snapshot|old_beta|old_alpha|preview)$" : "^release$";
    m_versionSelect->setFilter(BaseVersionList::TypeRole, Filters::regexp(QRegularExpression(pattern)));
}

void ServerSoftwareDialog::updateButtons()
{
    bool ok = !selectedVersion().isEmpty() && (Server::info(m_type).builds == Server::BuildKind::None || !selectedBuild().isEmpty());
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(ok);
}
