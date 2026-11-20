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

#include "ServerTypePage.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

#include "Application.h"
#include "Filter.h"
#include "icons/IconList.h"
#include "server/ServerCreationTask.h"
#include "server/ServerVersionList.h"
#include "ui/dialogs/NewInstanceDialog.h"
#include "ui/widgets/VersionSelectWidget.h"

ServerTypePage::ServerTypePage(NewInstanceDialog* dialog, Server::Type type, QWidget* parent)
    : QWidget(parent), m_dialog(dialog), m_type(type)
{
    const auto& info = Server::info(type);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    auto* description = new QLabel(info.description, this);
    description->setWordWrap(true);
    layout->addWidget(description);

    if (type == Server::Type::Custom) {
        auto* jarGroup = new QGroupBox(tr("Server JAR"), this);
        auto* jarLayout = new QHBoxLayout(jarGroup);
        m_customJar = new QLineEdit(jarGroup);
        m_customJar->setPlaceholderText(tr("Path to the server JAR file"));
        auto* browse = new QPushButton(tr("Browse..."), jarGroup);
        jarLayout->addWidget(m_customJar);
        jarLayout->addWidget(browse);
        layout->addWidget(jarGroup);
        layout->addStretch(1);
        connect(browse, &QPushButton::clicked, this, &ServerTypePage::browseCustomJar);
        connect(m_customJar, &QLineEdit::textChanged, this, &ServerTypePage::suggestCurrent);
    } else {
        auto* splitter = new QSplitter(Qt::Vertical, this);
        splitter->setChildrenCollapsible(false);

        auto* versionGroup = new QGroupBox(info.versionLabel, splitter);
        auto* versionLayout = new QVBoxLayout(versionGroup);
        m_versionSelect = new VersionSelectWidget(versionGroup);
        m_versionSelect->setEmptyString(tr("No versions are available."));
        m_versionSelect->setEmptyErrorString(tr("Couldn't load or download the version list!"));
        versionLayout->addWidget(m_versionSelect);
        auto* versionButtons = new QHBoxLayout();
        m_showSnapshots = new QCheckBox(type == Server::Type::Bedrock ? tr("Show previews") : tr("Show snapshots and pre-releases"),
                                        versionGroup);
        auto* refresh = new QPushButton(tr("Refresh"), versionGroup);
        versionButtons->addWidget(m_showSnapshots);
        versionButtons->addStretch(1);
        versionButtons->addWidget(refresh);
        versionLayout->addLayout(versionButtons);
        splitter->addWidget(versionGroup);

        connect(m_versionSelect, &VersionSelectWidget::selectedVersionChanged, this, &ServerTypePage::primaryVersionChanged);
        connect(m_showSnapshots, &QCheckBox::toggled, this, &ServerTypePage::updateFilter);
        connect(refresh, &QPushButton::clicked, this, [this] { m_versionSelect->loadList(true); });

        if (info.builds != Server::BuildKind::None) {
            m_buildGroup = new QGroupBox(info.buildLabel, splitter);
            auto* buildLayout = new QVBoxLayout(m_buildGroup);
            m_buildSelect = new VersionSelectWidget(m_buildGroup);
            m_buildSelect->setEmptyString(tr("Select a version first."));
            m_buildSelect->setEmptyErrorString(tr("Couldn't load or download the list of builds!"));
            buildLayout->addWidget(m_buildSelect);
            auto* buildButtons = new QHBoxLayout();
            auto* refreshBuilds = new QPushButton(tr("Refresh"), m_buildGroup);
            buildButtons->addStretch(1);
            buildButtons->addWidget(refreshBuilds);
            buildLayout->addLayout(buildButtons);
            splitter->addWidget(m_buildGroup);

            connect(m_buildSelect, &VersionSelectWidget::selectedVersionChanged, this, &ServerTypePage::buildVersionChanged);
            connect(refreshBuilds, &QPushButton::clicked, this, [this] {
                if (m_buildList) {
                    m_buildSelect->loadList(true);
                }
            });
        }
        layout->addWidget(splitter, 1);
    }

    // network and EULA
    auto* options = new QHBoxLayout();
    if (!info.proxy) {
        options->addWidget(new QLabel(tr("Port:"), this));
        m_port = new QSpinBox(this);
        m_port->setRange(1, 65535);
        m_port->setToolTip(tr("Port players connect to. Servers that run at the same time need different ports."));
        options->addWidget(m_port);
        connect(m_port, &QSpinBox::valueChanged, this, &ServerTypePage::suggestCurrent);
    }
    options->addStretch(1);
    if (type != Server::Type::Custom && !info.proxy) {
        m_eula = new QCheckBox(this);
        auto* eulaLabel = new QLabel(
            type == Server::Type::Bedrock
                ? tr("I agree to the <a href=\"https://aka.ms/MinecraftEULA\">Minecraft EULA</a> and the "
                     "<a href=\"https://go.microsoft.com/fwlink/?LinkId=521839\">Privacy Policy</a>")
                : tr("I agree to the <a href=\"https://aka.ms/MinecraftEULA\">Minecraft EULA</a>"),
            this);
        eulaLabel->setOpenExternalLinks(true);
        eulaLabel->setToolTip(tr("Minecraft servers only start after you accept the EULA. You can also accept it on the first start."));
        options->addWidget(m_eula);
        options->addWidget(eulaLabel);
        connect(m_eula, &QCheckBox::toggled, this, &ServerTypePage::suggestCurrent);
    }
    layout->addLayout(options);
}

ServerTypePage::~ServerTypePage() = default;

QString ServerTypePage::displayName() const
{
    return Server::info(m_type).name;
}

QIcon ServerTypePage::icon() const
{
    return APPLICATION->icons()->getIcon(Server::info(m_type).iconKey);
}

QString ServerTypePage::id() const
{
    return "server-" + Server::toId(m_type);
}

bool ServerTypePage::shouldDisplay() const
{
#if !defined(Q_OS_WIN) && !defined(Q_OS_LINUX)
    if (m_type == Server::Type::Bedrock) {
        return false;
    }
#endif
    return true;
}

void ServerTypePage::openedImpl()
{
    if (m_port && (!m_initialized || m_port->value() == 0)) {
        m_port->blockSignals(true);
        m_port->setValue(ServerCreationTask::suggestPort(m_type));
        m_port->blockSignals(false);
    }
    if (!m_initialized) {
        m_initialized = true;
        if (m_versionSelect) {
            updateFilter();
            m_primaryList = Server::Versions::primary(m_type);
            m_versionSelect->initialize(m_primaryList.get());
        }
        if (m_buildSelect && Server::info(m_type).builds == Server::BuildKind::Loader) {
            m_buildList = Server::Versions::builds(m_type, {});
            m_buildSelect->initialize(m_buildList.get());
        }
    }
    suggestCurrent();
}

void ServerTypePage::updateFilter()
{
    if (!m_versionSelect) {
        return;
    }
    QString pattern = m_showSnapshots->isChecked() ? "^(release|snapshot|old_beta|old_alpha|preview)$" : "^release$";
    m_versionSelect->setFilter(BaseVersionList::TypeRole, Filters::regexp(QRegularExpression(pattern)));
}

void ServerTypePage::primaryVersionChanged(BaseVersion::Ptr version)
{
    m_selectedVersion = std::move(version);
    if (m_buildSelect && Server::info(m_type).builds == Server::BuildKind::PerVersion) {
        m_selectedBuild.reset();
        std::shared_ptr<Server::ServerVersionList> list;
        if (m_selectedVersion) {
            list = Server::Versions::builds(m_type, m_selectedVersion->descriptor());
            m_buildSelect->setEmptyString(tr("No builds are available for %1.").arg(m_selectedVersion->name()));
        } else {
            list = std::make_shared<Server::ServerVersionList>(
                QString(), QList<QUrl>{},
                [](const QList<QByteArray>&) -> Server::Expected<QList<Server::ServerVersion::Ptr>> { return QList<Server::ServerVersion::Ptr>{}; });
            m_buildSelect->setEmptyString(tr("Select a version first."));
        }
        // switch the widget over before releasing the previous list
        m_buildSelect->initialize(list.get());
        m_buildList = list;
    }
    suggestCurrent();
}

void ServerTypePage::buildVersionChanged(BaseVersion::Ptr version)
{
    m_selectedBuild = std::move(version);
    suggestCurrent();
}

void ServerTypePage::browseCustomJar()
{
    auto path = QFileDialog::getOpenFileName(this, tr("Select server JAR"), m_customJar->text(), tr("Java archives (*.jar)"));
    if (!path.isEmpty()) {
        m_customJar->setText(QDir::toNativeSeparators(path));
    }
}

void ServerTypePage::suggestCurrent()
{
    if (!isOpened) {
        return;
    }
    const auto& info = Server::info(m_type);
    ServerCreationTask* task = nullptr;
    QString name;

    if (m_type == Server::Type::Custom) {
        QFileInfo jar(m_customJar->text().trimmed());
        if (jar.isFile()) {
            task = new ServerCreationTask(m_type, QString(), QString());
            task->setCustomJar(jar.absoluteFilePath());
            name = jar.completeBaseName();
        }
    } else if (m_selectedVersion && (info.builds == Server::BuildKind::None || m_selectedBuild)) {
        auto build = m_selectedBuild ? m_selectedBuild->descriptor() : QString();
        task = new ServerCreationTask(m_type, m_selectedVersion->descriptor(), build);
        name = QString("%1 %2").arg(info.name, m_selectedVersion->name());
    }

    if (!task) {
        m_dialog->setSuggestedPack();
        return;
    }
    if (m_port) {
        task->setPort(m_port->value());
    }
    if (m_eula) {
        task->setEulaAccepted(m_eula->isChecked());
    }
    m_dialog->setSuggestedPack(name, task);
    m_dialog->setSuggestedIcon(info.iconKey);
}
