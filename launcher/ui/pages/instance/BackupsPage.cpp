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

#include "BackupsPage.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "DesktopServices.h"
#include "FileSystem.h"
#include "server/ServerInstance.h"
#include "settings/SettingsObject.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ProgressDialog.h"

using Server::Backup;

BackupsPage::BackupsPage(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* layout = new QVBoxLayout(this);

    auto* listRow = new QHBoxLayout();
    m_list = new QTreeWidget(this);
    m_list->setRootIsDecorated(false);
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setHeaderLabels({ tr("Made"), tr("Contents"), tr("Kind"), tr("Size") });
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    listRow->addWidget(m_list, 1);

    auto* buttons = new QVBoxLayout();
    m_backUp = new QPushButton(tr("Back Up &Now"), this);
    m_backUp->setToolTip(tr("Make a backup now. Running servers keep running while it is made."));
    m_restore = new QPushButton(tr("&Restore..."), this);
    m_restore->setToolTip(tr("Put the worlds and files of the selected backup back into the server"));
    m_delete = new QPushButton(tr("&Delete"), this);
    auto* openFolder = new QPushButton(tr("Open &Folder"), this);
    buttons->addWidget(m_backUp);
    buttons->addWidget(m_restore);
    buttons->addWidget(m_delete);
    buttons->addStretch(1);
    buttons->addWidget(openFolder);
    listRow->addLayout(buttons);
    layout->addLayout(listRow, 1);

    m_summary = new QLabel(this);
    m_summary->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(m_summary);

    // settings
    auto* settingsBox = new QGroupBox(tr("Settings"), this);
    auto* form = new QFormLayout(settingsBox);

    auto* contentsRow = new QHBoxLayout();
    m_worldsOnly = new QRadioButton(tr("Worlds only"), settingsBox);
    m_wholeServer = new QRadioButton(tr("The whole server folder"), settingsBox);
    m_wholeServer->setToolTip(tr("Everything except logs, crash reports and downloaded libraries: worlds, configuration, mods and plugins."));
    contentsRow->addWidget(m_worldsOnly);
    contentsRow->addWidget(m_wholeServer);
    contentsRow->addStretch(1);
    form->addRow(tr("Back up:"), contentsRow);
    if (m_instance->typeInfo().proxy) {
        // proxies have no worlds
        m_worldsOnly->hide();
        m_wholeServer->setChecked(true);
        m_wholeServer->setEnabled(false);
    }

    auto* automaticRow = new QHBoxLayout();
    m_automatic = new QCheckBox(tr("Back up automatically every"), settingsBox);
    m_interval = new QSpinBox(settingsBox);
    m_interval->setRange(1, 168);
    m_interval->setSuffix(tr(" hours"));
    automaticRow->addWidget(m_automatic);
    automaticRow->addWidget(m_interval);
    automaticRow->addWidget(new QLabel(tr("while the server runs"), settingsBox));
    automaticRow->addStretch(1);
    form->addRow(automaticRow);

    m_skipIdle = new QCheckBox(tr("Skip automatic backups when nobody played since the last backup"), settingsBox);
    form->addRow(m_skipIdle);
    m_beforeUpdate = new QCheckBox(tr("Back up before the server software or its version changes"), settingsBox);
    form->addRow(m_beforeUpdate);

    m_keep = new QSpinBox(settingsBox);
    m_keep->setRange(0, 1000);
    m_keep->setSpecialValueText(tr("All of them"));
    m_keep->setToolTip(tr("Older automatic backups are deleted. Backups you make yourself are kept until you delete them."));
    form->addRow(tr("Automatic backups to keep:"), m_keep);

    auto* folderRow = new QHBoxLayout();
    m_folder = new QLineEdit(settingsBox);
    m_folder->setPlaceholderText(FS::PathCombine(m_instance->instanceRoot(), "backups"));
    auto* browse = new QPushButton(tr("Browse..."), settingsBox);
    folderRow->addWidget(m_folder, 1);
    folderRow->addWidget(browse);
    form->addRow(tr("Backup folder:"), folderRow);
    layout->addWidget(settingsBox);

    loadSettings();

    connect(m_backUp, &QPushButton::clicked, this, &BackupsPage::backUpNow);
    connect(m_restore, &QPushButton::clicked, this, &BackupsPage::restoreSelected);
    connect(m_delete, &QPushButton::clicked, this, &BackupsPage::deleteSelected);
    connect(m_list, &QTreeWidget::itemSelectionChanged, this, &BackupsPage::updateControls);
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, [this] { restoreSelected(); });
    connect(openFolder, &QPushButton::clicked, this, [this] {
        FS::ensureFolderPathExists(m_instance->backups()->folder());
        DesktopServices::openPath(m_instance->backups()->folder(), true);
    });
    connect(browse, &QPushButton::clicked, this, [this] {
        auto dir = QFileDialog::getExistingDirectory(this, tr("Backup folder"), m_instance->backups()->folder());
        if (!dir.isEmpty()) {
            m_folder->setText(QDir::toNativeSeparators(dir));
            saveSettings();
        }
    });

    for (auto* button : { m_worldsOnly, m_wholeServer }) {
        connect(button, &QRadioButton::toggled, this, &BackupsPage::saveSettings);
    }
    for (auto* box : { m_automatic, m_skipIdle, m_beforeUpdate }) {
        connect(box, &QCheckBox::toggled, this, &BackupsPage::saveSettings);
    }
    for (auto* spin : { m_interval, m_keep }) {
        connect(spin, &QSpinBox::valueChanged, this, &BackupsPage::saveSettings);
    }
    connect(m_folder, &QLineEdit::editingFinished, this, &BackupsPage::saveSettings);

    connect(m_instance->backups(), &Server::ServerBackups::changed, this, &BackupsPage::refresh);
    connect(m_instance->backups(), &Server::ServerBackups::busyChanged, this, &BackupsPage::updateControls);
    connect(m_instance, &BaseInstance::runningStatusChanged, this, &BackupsPage::updateControls);
    connect(m_instance, &ServerInstance::serverStateChanged, this, &BackupsPage::updateControls);
    connect(m_instance, &ServerInstance::settingsReplaced, this, &BackupsPage::loadSettings);
    refresh();
}

void BackupsPage::openedImpl()
{
    refresh();
}

void BackupsPage::loadSettings()
{
    m_loading = true;
    auto* s = m_instance->settings();
    if (!m_instance->typeInfo().proxy) {
        (s->get("BackupContents").toString() == "server" ? m_wholeServer : m_worldsOnly)->setChecked(true);
    }
    m_automatic->setChecked(s->get("BackupAutomatically").toBool());
    m_interval->setValue(s->get("BackupInterval").toInt());
    m_skipIdle->setChecked(s->get("BackupSkipWhenNobodyPlayed").toBool());
    m_beforeUpdate->setChecked(s->get("BackupBeforeUpdate").toBool());
    m_keep->setValue(s->get("BackupKeep").toInt());
    m_folder->setText(QDir::toNativeSeparators(s->get("BackupFolder").toString()));
    m_loading = false;
    m_interval->setEnabled(m_automatic->isChecked());
    m_skipIdle->setEnabled(m_automatic->isChecked());
}

void BackupsPage::saveSettings()
{
    if (m_loading) {
        return;
    }
    auto* s = m_instance->settings();
    SettingsObject::Lock lock(s);
    if (!m_instance->typeInfo().proxy) {
        s->set("BackupContents", m_wholeServer->isChecked() ? "server" : "worlds");
    }
    s->set("BackupAutomatically", m_automatic->isChecked());
    s->set("BackupInterval", m_interval->value());
    s->set("BackupSkipWhenNobodyPlayed", m_skipIdle->isChecked());
    s->set("BackupBeforeUpdate", m_beforeUpdate->isChecked());
    s->set("BackupKeep", m_keep->value());
    const auto folder = m_folder->text().trimmed();
    s->set("BackupFolder", folder.isEmpty() ? QString() : QDir::fromNativeSeparators(folder));
    m_interval->setEnabled(m_automatic->isChecked());
    m_skipIdle->setEnabled(m_automatic->isChecked());
    refresh();
}

void BackupsPage::refresh()
{
    QStringList selected;
    for (const auto& backup : selectedBackups()) {
        selected << backup.path;
    }
    m_backups = m_instance->backups()->list();
    m_list->clear();
    qint64 total = 0;
    for (const auto& backup : m_backups) {
        auto* item = new QTreeWidgetItem(m_list);
        item->setText(0, QLocale().toString(backup.created, QLocale::LongFormat));
        item->setText(1, Backup::contentsName(backup.contents));
        item->setText(2, m_instance->backups()->describe(backup));
        item->setText(3, QLocale().formattedDataSize(backup.size, 1, QLocale::DataSizeTraditionalFormat));
        item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        item->setData(0, Qt::UserRole, backup.path);
        item->setToolTip(0, backup.path);
        item->setSelected(selected.contains(backup.path));
        total += backup.size;
    }
    for (int i = 1; i < m_list->columnCount(); i++) {
        m_list->resizeColumnToContents(i);
    }
    if (m_backups.isEmpty()) {
        m_summary->setText(tr("No backups yet."));
    } else {
        m_summary->setText(tr("%n backup(s), %1 in total.", "", m_backups.size())
                               .arg(QLocale().formattedDataSize(total, 1, QLocale::DataSizeTraditionalFormat)));
    }
    updateControls();
}

void BackupsPage::updateControls()
{
    const bool busy = m_instance->backups()->isBusy();
    const auto selection = selectedBackups();
    const bool between = m_instance->isRunning() && m_instance->serverState() != ServerInstance::ServerState::Running;
    m_backUp->setEnabled(!busy && !between);
    m_restore->setEnabled(!busy && selection.size() == 1);
    m_delete->setEnabled(!busy && !selection.isEmpty());
    if (busy) {
        m_backUp->setToolTip(tr("A backup or restore is running."));
    } else if (between) {
        m_backUp->setToolTip(tr("Wait until the server has started or stopped."));
    } else {
        m_backUp->setToolTip(tr("Make a backup now. Running servers keep running while it is made."));
    }
}

QList<Backup> BackupsPage::selectedBackups() const
{
    QList<Backup> backups;
    for (auto* item : m_list->selectedItems()) {
        const auto path = item->data(0, Qt::UserRole).toString();
        for (const auto& backup : m_backups) {
            if (backup.path == path) {
                backups.append(backup);
            }
        }
    }
    return backups;
}

bool BackupsPage::runTask(Task::Ptr task, const QString& title, QWidget* parent)
{
    ProgressDialog dialog(parent);
    dialog.setSkipButton(true, tr("Abort"));
    dialog.execWithTask(task.get());
    if (task->wasSuccessful()) {
        return true;
    }
    if (task->getState() != Task::State::AbortedByUser) {
        CustomMessageBox::selectable(parent, title, task->failReason(), QMessageBox::Warning)->exec();
    }
    return false;
}

void BackupsPage::backUpNow()
{
    QString error;
    auto task = m_instance->backups()->create(Backup::Reason::Manual, &error);
    if (!task) {
        CustomMessageBox::selectable(this, tr("Back Up"), error, QMessageBox::Warning)->exec();
        return;
    }
    runTask(task, tr("Backup failed"), this);
    refresh();
}

void BackupsPage::restoreSelected()
{
    auto selection = selectedBackups();
    if (selection.size() != 1) {
        return;
    }
    const auto backup = selection.first();
    if (m_instance->isRunning()) {
        CustomMessageBox::selectable(this, tr("Restore Backup"), tr("Stop the server before restoring a backup."), QMessageBox::Information)
            ->exec();
        return;
    }

    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(tr("Restore Backup"));
    box.setText(tr("Restore the backup from %1?").arg(QLocale().toString(backup.created, QLocale::LongFormat)));
    box.setInformativeText(backup.contents == Backup::Contents::Worlds
                               ? tr("The worlds of the server are replaced by the ones in the backup.")
                               : tr("The worlds of the server are replaced by the ones in the backup, and the other files of the "
                                    "backup overwrite the ones in the server folder."));
    auto* safety = new QCheckBox(tr("Back up the current state first"), &box);
    safety->setChecked(m_instance->backups()->hasWorlds());
    safety->setEnabled(m_instance->backups()->hasWorlds());
    box.setCheckBox(safety);
    auto* restore = box.addButton(tr("Restore"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != restore) {
        return;
    }

    if (safety->isChecked()) {
        QString error;
        auto task = m_instance->backups()->create(Backup::Reason::Restore, &error);
        if (!task) {
            CustomMessageBox::selectable(this, tr("Restore Backup"), error, QMessageBox::Warning)->exec();
            return;
        }
        if (!runTask(task, tr("Backup failed"), this)) {
            return;
        }
    }
    QString error;
    auto task = m_instance->backups()->restore(backup, &error);
    if (!task) {
        CustomMessageBox::selectable(this, tr("Restore Backup"), error, QMessageBox::Warning)->exec();
        return;
    }
    if (runTask(task, tr("Restore failed"), this)) {
        CustomMessageBox::selectable(this, tr("Restore Backup"), tr("The backup was restored."), QMessageBox::Information)->exec();
    }
    refresh();
}

void BackupsPage::deleteSelected()
{
    auto selection = selectedBackups();
    if (selection.isEmpty()) {
        return;
    }
    auto answer = CustomMessageBox::selectable(this, tr("Delete Backups"), tr("Delete %n backup(s)? This can't be undone.", "", selection.size()),
                                               QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                      ->exec();
    if (answer != QMessageBox::Yes) {
        return;
    }
    for (const auto& backup : selection) {
        if (!m_instance->backups()->remove(backup)) {
            CustomMessageBox::selectable(this, tr("Delete Backups"), tr("Couldn't delete %1.").arg(backup.path), QMessageBox::Warning)->exec();
        }
    }
    refresh();
}

bool BackupsPage::backUpBeforeUpdate(ServerInstance* instance, QWidget* parent)
{
    if (!instance->settings()->get("BackupBeforeUpdate").toBool() || !instance->backups()->hasWorlds()) {
        return true;
    }
    QString error;
    auto task = instance->backups()->create(Backup::Reason::Update, &error);
    if (task && runTask(task, tr("Backup failed"), parent)) {
        return true;
    }
    if (!task) {
        error = error.isEmpty() ? tr("The backup could not be made.") : error;
        CustomMessageBox::selectable(parent, tr("Backup failed"), error, QMessageBox::Warning)->exec();
    }
    auto answer = CustomMessageBox::selectable(parent, tr("Backup failed"), tr("Change the server software without a backup?"),
                                               QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                      ->exec();
    return answer == QMessageBox::Yes;
}
