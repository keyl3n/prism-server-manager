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

#include "ServerSoftwarePage.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "Application.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "icons/IconList.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ServerSoftwareDialog.h"

ServerSoftwarePage::ServerSoftwarePage(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* layout = new QVBoxLayout(this);

    auto* header = new QHBoxLayout();
    m_icon = new QLabel(this);
    m_icon->setFixedSize(48, 48);
    header->addWidget(m_icon, 0, Qt::AlignTop);
    auto* text = new QVBoxLayout();
    m_summary = new QLabel(this);
    QFont font = m_summary->font();
    font.setPointSizeF(font.pointSizeF() * 1.4);
    font.setBold(true);
    m_summary->setFont(font);
    m_details = new QLabel(this);
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    text->addWidget(m_summary);
    text->addWidget(m_details);
    header->addLayout(text, 1);
    layout->addLayout(header);

    auto* buttons = new QHBoxLayout();
    m_change = new QPushButton(tr("&Change Version..."), this);
    m_change->setToolTip(tr("Switch to another version, build or kind of server software."));
    m_reinstall = new QPushButton(tr("&Reinstall"), this);
    m_reinstall->setToolTip(tr("Download and install the server software again on the next start."));
    m_selectJar = new QPushButton(tr("Select &JAR..."), this);
    auto* openFolder = new QPushButton(tr("Open Server &Folder"), this);
    buttons->addWidget(m_change);
    buttons->addWidget(m_reinstall);
    buttons->addWidget(m_selectJar);
    buttons->addStretch(1);
    buttons->addWidget(openFolder);
    layout->addLayout(buttons);
    layout->addStretch(1);

    connect(m_change, &QPushButton::clicked, this, &ServerSoftwarePage::changeSoftware);
    connect(m_reinstall, &QPushButton::clicked, this, &ServerSoftwarePage::reinstall);
    connect(m_selectJar, &QPushButton::clicked, this, &ServerSoftwarePage::selectCustomJar);
    connect(openFolder, &QPushButton::clicked, this, [this] {
        FS::ensureFolderPathExists(m_instance->gameRoot());
        DesktopServices::openPath(m_instance->gameRoot(), true);
    });
    connect(m_instance, &BaseInstance::propertiesChanged, this, &ServerSoftwarePage::refresh);
    connect(m_instance, &BaseInstance::runningStatusChanged, this, &ServerSoftwarePage::refresh);
    refresh();
}

QIcon ServerSoftwarePage::icon() const
{
    return APPLICATION->icons()->getIcon(m_instance->typeInfo().iconKey);
}

void ServerSoftwarePage::refresh()
{
    const auto& info = m_instance->typeInfo();
    m_icon->setPixmap(APPLICATION->icons()->getIcon(info.iconKey).pixmap(48, 48));
    m_summary->setText(m_instance->softwareDescription());

    QStringList details;
    details << info.description;
    if (m_instance->isInstalled()) {
        auto mode = m_instance->settings()->get("LaunchMode").toString();
        auto file = m_instance->settings()->get("LaunchFile").toString();
        details << tr("Installed. Starts with: %1").arg(mode == "argfile" ? "@" + file : file);
    } else {
        details << tr("Not installed yet. It will be downloaded and installed the next time the server starts.");
    }
    if (m_instance->requiredJavaMajor() > 0) {
        details << tr("Needs Java %1 or newer.").arg(m_instance->requiredJavaMajor());
    }
    m_details->setText(details.join("\n\n"));

    const bool custom = m_instance->serverType() == Server::Type::Custom;
    const bool running = m_instance->isRunning();
    m_change->setVisible(!custom);
    m_reinstall->setVisible(!custom);
    m_selectJar->setVisible(custom);
    m_change->setEnabled(!running);
    m_reinstall->setEnabled(!running);
    m_selectJar->setEnabled(!running);
}

void ServerSoftwarePage::changeSoftware()
{
    ServerSoftwareDialog dialog(m_instance->serverType(), m_instance->gameVersion(), m_instance->buildVersion(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    auto oldType = m_instance->serverType();
    auto newType = dialog.selectedType();
    if (oldType != newType && Server::info(oldType).content != Server::info(newType).content) {
        auto answer = CustomMessageBox::selectable(this, tr("Change server software?"),
                                                   tr("%1 and %2 load different kinds of extensions (mods or plugins). "
                                                      "Existing ones will no longer be loaded.\n\nContinue?")
                                                       .arg(Server::info(oldType).name, Server::info(newType).name),
                                                   QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                          ->exec();
        if (answer != QMessageBox::Yes) {
            return;
        }
    }
    m_instance->setSoftware(newType, dialog.selectedVersion(), dialog.selectedBuild());
    // follow the software change if the icon is still the default one
    if (oldType != newType && m_instance->iconKey() == Server::info(oldType).iconKey) {
        m_instance->setIconKey(Server::info(newType).iconKey);
    }
    refresh();
}

void ServerSoftwarePage::reinstall()
{
    m_instance->invalidateInstall();
    refresh();
}

void ServerSoftwarePage::selectCustomJar()
{
    auto path = QFileDialog::getOpenFileName(this, tr("Select server JAR"), QString(), tr("Java archives (*.jar)"));
    if (path.isEmpty()) {
        return;
    }
    QFileInfo jar(path);
    auto target = FS::PathCombine(m_instance->gameRoot(), jar.fileName());
    if (QFileInfo(target).absoluteFilePath() != jar.absoluteFilePath()) {
        FS::ensureFolderPathExists(m_instance->gameRoot());
        QFile::remove(target);
        if (!QFile::copy(jar.absoluteFilePath(), target)) {
            CustomMessageBox::selectable(this, tr("Error"), tr("Could not copy the JAR into the server folder."), QMessageBox::Critical)
                ->exec();
            return;
        }
    }
    m_instance->setInstalled("jar", jar.fileName());
    refresh();
}
