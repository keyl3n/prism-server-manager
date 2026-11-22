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
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include "Application.h"
#include "BuildConfig.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "Version.h"
#include "icons/IconList.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ServerSoftwareDialog.h"
#include "ui/pages/instance/BackupsPage.h"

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

    // updates
    auto* updates = new QGroupBox(tr("Updates"), this);
    auto* updateLayout = new QHBoxLayout(updates);
    m_updateStatus = new QLabel(updates);
    m_updateStatus->setWordWrap(true);
    m_updateStatus->setTextFormat(Qt::PlainText);
    updateLayout->addWidget(m_updateStatus, 1);
    m_applyUpdate = new QPushButton(updates);
    m_applyUpdate->hide();
    updateLayout->addWidget(m_applyUpdate);
    m_checkUpdates = new QPushButton(tr("Check &Again"), updates);
    updateLayout->addWidget(m_checkUpdates);
    layout->addWidget(updates);
    layout->addStretch(1);
    connect(m_checkUpdates, &QPushButton::clicked, this, &ServerSoftwarePage::checkForUpdates);
    connect(m_applyUpdate, &QPushButton::clicked, this, &ServerSoftwarePage::applyUpdate);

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

void ServerSoftwarePage::openedImpl()
{
    refresh();
    // the version lists are cached for the session, so this is cheap after the first time
    if (!m_checked) {
        checkForUpdates();
    }
}

void ServerSoftwarePage::checkForUpdates()
{
    if (m_pendingLists > 0) {
        return;
    }
    m_checked = true;
    m_updateVersion.clear();
    m_updateBuild.clear();
    m_applyUpdate->hide();
    const auto type = m_instance->serverType();
    if (type == Server::Type::Custom) {
        m_updateStatus->setText(tr("Custom JARs are not updated by %1.").arg(BuildConfig.LAUNCHER_DISPLAYNAME));
        m_checkUpdates->hide();
        return;
    }
    m_updateStatus->setText(tr("Checking for updates..."));
    m_checkUpdates->setEnabled(false);

    m_versionList = Server::Versions::primary(type);
    m_buildList = m_instance->typeInfo().builds == Server::BuildKind::None ? nullptr
                                                                             : Server::Versions::builds(type, m_instance->gameVersion());
    for (const auto& list : { m_versionList, m_buildList }) {
        if (!list) {
            continue;
        }
        auto task = list->getLoadTask();
        if (!task || task->isFinished()) {
            continue;
        }
        m_pendingLists++;
        connect(task.get(), &Task::finished, this, [this] {
            if (--m_pendingLists == 0) {
                evaluateUpdates();
            }
        });
        if (!task->isRunning()) {
            task->start();
        }
    }
    if (m_pendingLists == 0) {
        evaluateUpdates();
    }
}

void ServerSoftwarePage::evaluateUpdates()
{
    m_checkUpdates->setEnabled(true);
    const auto& info = m_instance->typeInfo();
    const auto version = m_instance->gameVersion();
    const auto build = m_instance->buildVersion();
    QStringList lines;

    // a newer build or loader for the same game version can be installed right away
    if (m_buildList && m_buildList->isLoaded() && !build.isEmpty()) {
        auto recommended = std::dynamic_pointer_cast<Server::ServerVersion>(m_buildList->getRecommended());
        if (recommended && recommended->id != build && Version(recommended->id) > Version(build)) {
            m_updateVersion = version;
            m_updateBuild = recommended->id;
            lines << tr("%1 %2 is available (you have %3).").arg(info.buildLabel, recommended->name(), build);
        }
    }

    // newer game versions are only suggested: worlds can't go back to older versions
    if (m_versionList && m_versionList->isLoaded()) {
        auto latest = std::dynamic_pointer_cast<Server::ServerVersion>(m_versionList->getRecommended());
        if (latest && latest->id != version && Version(latest->id) > Version(version)) {
            if (m_instance->serverType() == Server::Type::Bedrock) {
                // Bedrock worlds are upgraded by newer servers without trouble
                m_updateVersion = latest->id;
                m_updateBuild.clear();
                lines << tr("Bedrock %1 is available (you have %2).").arg(latest->name(), version);
            } else {
                lines << tr("%1 %2 is out. Use \"Change Version\" to move to it; worlds can't be opened by older versions afterwards.")
                             .arg(info.versionLabel, latest->name());
            }
        }
    } else if (m_versionList) {
        lines << tr("Couldn't look up the versions of %1.").arg(info.name);
    }

    if (lines.isEmpty()) {
        m_updateStatus->setText(tr("%1 is up to date.").arg(m_instance->softwareDescription()));
    } else {
        m_updateStatus->setText(lines.join('\n'));
    }
    if (!m_updateVersion.isEmpty()) {
        m_applyUpdate->setText(m_updateBuild.isEmpty() ? tr("&Update to %1").arg(m_updateVersion) : tr("&Update"));
        m_applyUpdate->setToolTip(tr("Install the update the next time the server starts"));
        m_applyUpdate->show();
    }
}

void ServerSoftwarePage::applyUpdate()
{
    if (m_updateVersion.isEmpty()) {
        return;
    }
    if (!BackupsPage::backUpBeforeUpdate(m_instance, this)) {
        return;
    }
    m_instance->setSoftware(m_instance->serverType(), m_updateVersion, m_updateBuild);
    refresh();
    if (m_instance->isRunning()) {
        auto answer = CustomMessageBox::selectable(this, tr("Update Server"),
                                                   tr("The update is installed when the server starts the next time. Restart it now?"),
                                                   QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)
                          ->exec();
        if (answer == QMessageBox::Yes) {
            APPLICATION->restart(m_instance);
        }
    }
    checkForUpdates();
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
    const bool changed = newType != oldType || dialog.selectedVersion() != m_instance->gameVersion() ||
                         dialog.selectedBuild() != m_instance->buildVersion();
    if (changed && !BackupsPage::backUpBeforeUpdate(m_instance, this)) {
        return;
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
