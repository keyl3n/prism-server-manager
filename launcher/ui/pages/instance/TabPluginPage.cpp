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

#include "TabPluginPage.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "DesktopServices.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/CustomMessageBox.h"

using namespace Server::TabPlugin;

TabPluginPage::TabPluginPage(ServerInstance* instance, QWidget* parent)
    : QWidget(parent), m_instance(instance), m_manager(instance->tabPlugin()), m_context(new TabPluginUi::Context(instance, this))
{
    auto* layout = new QVBoxLayout(this);

    auto* statusRow = new QHBoxLayout();
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    statusRow->addWidget(m_status, 1);
    m_create = new QPushButton(tr("Create TAB's Files"), this);
    m_create->setToolTip(tr("Writes the files TAB comes with, so it can be set up before the server first runs it"));
    m_reloadTab = new QPushButton(tr("Reload TAB"), this);
    m_reloadTab->setToolTip(tr("Makes TAB read its files again (/tab reload)"));
    m_openFolder = new QPushButton(tr("Open Folder"), this);
    statusRow->addWidget(m_create);
    statusRow->addWidget(m_reloadTab);
    statusRow->addWidget(m_openFolder);
    layout->addLayout(statusRow);
    m_replies = new QLabel(this);
    m_replies->setWordWrap(true);
    m_replies->setForegroundRole(QPalette::PlaceholderText);
    m_replies->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_replies->hide();
    layout->addWidget(m_replies);

    m_diskBar = new QWidget(this);
    auto* diskLayout = new QHBoxLayout(m_diskBar);
    diskLayout->setContentsMargins(0, 0, 0, 0);
    m_diskNotice = new QLabel(m_diskBar);
    m_diskNotice->setWordWrap(true);
    auto* useDisk = new QPushButton(tr("Use the Files on Disk"), m_diskBar);
    useDisk->setToolTip(tr("Throws away the changes here to those files and reads them again"));
    diskLayout->addWidget(m_diskNotice, 1);
    diskLayout->addWidget(useDisk);
    m_diskBar->hide();
    layout->addWidget(m_diskBar);

    auto* splitter = new QSplitter(this);
    m_nav = new QListWidget(splitter);
    auto* right = new QWidget(splitter);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    m_brokenBar = new QWidget(right);
    auto* brokenLayout = new QHBoxLayout(m_brokenBar);
    brokenLayout->setContentsMargins(0, 0, 0, 0);
    m_brokenNotice = new QLabel(m_brokenBar);
    m_brokenNotice->setWordWrap(true);
    m_brokenNotice->setStyleSheet("QLabel { color: #d03b3b; }");
    auto* fix = new QPushButton(tr("Fix It in Files"), m_brokenBar);
    brokenLayout->addWidget(m_brokenNotice, 1);
    brokenLayout->addWidget(fix);
    m_brokenBar->hide();
    rightLayout->addWidget(m_brokenBar);
    m_stack = new QStackedWidget(right);
    rightLayout->addWidget(m_stack, 1);
    splitter->addWidget(m_nav);
    splitter->addWidget(right);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 190, 900 });
    splitter->setChildrenCollapsible(false);
    layout->addWidget(splitter, 1);

    auto* buttonBar = new QHBoxLayout();
    m_unsaved = new QLabel(tr("You have unsaved changes."), this);
    m_revert = new QPushButton(tr("Revert"), this);
    m_revert->setToolTip(tr("Throw away the changes and read TAB's files again"));
    m_save = new QPushButton(tr("Save"), this);
    m_save->setToolTip(tr("Save TAB's files (Ctrl+S). While the server runs, TAB reloads them."));
    m_save->setDefault(true);
    buttonBar->addWidget(m_unsaved);
    buttonBar->addStretch(1);
    buttonBar->addWidget(m_revert);
    buttonBar->addWidget(m_save);
    layout->addLayout(buttonBar);
    m_unsaved->hide();
    m_save->setEnabled(false);
    m_revert->setEnabled(false);

    m_watcher = new QFileSystemWatcher(this);
    // TAB writes groups.yml and users.yml itself after /tab group and /tab player; wait until it is done
    auto* diskTimer = new QTimer(this);
    diskTimer->setSingleShot(true);
    diskTimer->setInterval(300);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, diskTimer, qOverload<>(&QTimer::start));
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, diskTimer, qOverload<>(&QTimer::start));
    connect(diskTimer, &QTimer::timeout, this, &TabPluginPage::filesChangedOnDisk);

    connect(m_create, &QPushButton::clicked, this, &TabPluginPage::createFiles);
    connect(m_reloadTab, &QPushButton::clicked, this, [this] { m_context->run({ "reload" }, this); });
    connect(m_openFolder, &QPushButton::clicked, this, [this] { DesktopServices::openPath(m_context->files().folder(), true); });
    connect(useDisk, &QPushButton::clicked, this, &TabPluginPage::useDiskFiles);
    connect(fix, &QPushButton::clicked, this, [this] {
        const int index = currentSection();
        if (index < 0 || !m_filesEditor) {
            return;
        }
        const auto file = m_sections[index].file;
        for (int row = 0; row < m_nav->count(); row++) {
            const auto data = m_nav->item(row)->data(Qt::UserRole);
            if (data.isValid() && m_sections[data.toInt()].widget == m_filesEditor) {
                m_nav->setCurrentRow(row);
                m_filesEditor->showFile(file);
                return;
            }
        }
    });
    connect(m_save, &QPushButton::clicked, this, [this] { apply(); });
    connect(m_revert, &QPushButton::clicked, this, &TabPluginPage::revert);
    auto* saveShortcut = new QShortcut(QKeySequence::Save, this);
    saveShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(saveShortcut, &QShortcut::activated, this, [this] { apply(); });
    connect(m_nav, &QListWidget::currentRowChanged, this, &TabPluginPage::showSection);
    connect(m_context, &TabPluginUi::Context::edited, this, &TabPluginPage::updateModified);
    connect(m_instance, &ServerInstance::serverStateChanged, this, &TabPluginPage::updateStatus);
    connect(m_manager, &Manager::repliesChanged, this, [this] {
        auto replies = m_manager->replies();
        while (replies.size() > 4) {
            replies.removeFirst();
        }
        m_replies->setText(replies.join('\n'));
        m_replies->setVisible(!replies.isEmpty());
    });
}

bool TabPluginPage::shouldDisplay() const
{
    return m_manager->isInstalled();
}

void TabPluginPage::build()
{
    if (m_built) {
        return;
    }
    m_built = true;
    m_context->files().setFolder(m_manager->dataFolder());
    m_context->files().load();
    m_sections = TabPluginUi::makeSections(m_context, m_stack);
    QString category;
    for (int i = 0; i < m_sections.size(); i++) {
        const auto& section = m_sections[i];
        if (section.category != category) {
            category = section.category;
            auto* heading = new QListWidgetItem(category, m_nav);
            auto font = heading->font();
            font.setBold(true);
            heading->setFont(font);
            heading->setFlags(Qt::NoItemFlags);
        }
        auto* item = new QListWidgetItem(section.title, m_nav);
        item->setData(Qt::UserRole, i);
        m_stack->addWidget(section.widget);
        if (auto* files = qobject_cast<TabPluginUi::FilesEditor*>(section.widget)) {
            m_filesEditor = files;
        }
    }
    m_nav->setCurrentRow(1);
}

int TabPluginPage::currentSection() const
{
    auto* item = m_nav->currentItem();
    const auto data = item ? item->data(Qt::UserRole) : QVariant();
    return data.isValid() ? data.toInt() : -1;
}

void TabPluginPage::showSection()
{
    const int index = currentSection();
    if (index < 0) {
        return;
    }
    // text just typed into the Files section goes into the files before another section reads them
    if (m_filesEditor && m_sections[index].widget != m_filesEditor) {
        m_filesEditor->flush();
    }
    const auto& section = m_sections[index];
    auto& files = m_context->files();
    QString problem;
    if (section.needsFile && !files.document(section.file)) {
        problem = tr("%1 can't be read, so this section is off: %2").arg(fileName(section.file), files.error(section.file));
    }
    m_brokenNotice->setText(problem);
    m_brokenBar->setVisible(!problem.isEmpty());
    const bool hasFiles = files.exists(File::Config);
    section.widget->setEnabled(problem.isEmpty() && (hasFiles || !section.needsFile));
    section.load();
    m_stack->setCurrentWidget(section.widget);
}

void TabPluginPage::openedImpl()
{
    build();
    auto& files = m_context->files();
    const auto folder = m_manager->dataFolder();
    if (folder != files.folder() && !files.isModified()) {
        files.setFolder(folder);
        files.load();
    } else if (!files.isModified()) {
        // changes made while the page was closed, e.g. by TAB's commands
        files.load();
    } else {
        filesChangedOnDisk();
    }
    watchFiles();
    updateStatus();
    updateModified();
    showSection();
}

void TabPluginPage::closedImpl()
{
    if (!m_watcher->files().isEmpty()) {
        m_watcher->removePaths(m_watcher->files());
    }
    if (!m_watcher->directories().isEmpty()) {
        m_watcher->removePaths(m_watcher->directories());
    }
}

bool TabPluginPage::apply()
{
    if (!m_built) {
        return true;
    }
    if (m_filesEditor) {
        m_filesEditor->flush();
    }
    auto& files = m_context->files();
    if (!files.isModified()) {
        return true;
    }
    QStringList changedOnDisk;
    for (const auto file : allFiles()) {
        if (files.isModified(file) && files.changedOnDisk(file) && files.diskText(file) != files.text(file)) {
            changedOnDisk << fileName(file);
        }
    }
    if (!changedOnDisk.isEmpty()) {
        const auto answer =
            CustomMessageBox::selectable(
                this, tr("Save TAB's Files"),
                tr("%1 changed on disk since this page read it, for example by TAB's own commands. Save your changes over it?")
                    .arg(changedOnDisk.join(", ")),
                QMessageBox::Warning, QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel)
                ->exec();
        if (answer != QMessageBox::Save) {
            return false;
        }
    }
    const bool holdersChanged = files.isModified(File::Groups) || files.isModified(File::Users);
    QString error;
    if (!files.save(&error)) {
        CustomMessageBox::selectable(this, tr("Save TAB's Files"), error, QMessageBox::Critical)->exec();
        return false;
    }
    m_diskBar->hide();
    // TAB reads its files again; with MySQL, the groups and players go to the database first
    if (m_manager->isLive()) {
        QStringList commands;
        auto config = files.root(File::Config);
        auto mysql = config ? config->at({ "mysql", "enabled" }) : nullptr;
        if (holdersChanged && mysql && mysql->toBool().value_or(false)) {
            commands << "mysql upload";
        }
        commands << "reload";
        m_manager->run(commands);
    }
    watchFiles();
    updateStatus();
    updateModified();
    return true;
}

void TabPluginPage::revert()
{
    m_context->files().load();
    m_diskBar->hide();
    watchFiles();
    updateModified();
    showSection();
}

void TabPluginPage::createFiles()
{
    QString error;
    if (!m_manager->createDefaultFiles(&error)) {
        CustomMessageBox::selectable(this, tr("Create TAB's Files"), error, QMessageBox::Critical)->exec();
        return;
    }
    auto& files = m_context->files();
    files.setFolder(m_manager->dataFolder());
    files.load();
    watchFiles();
    updateStatus();
    updateModified();
    showSection();
}

void TabPluginPage::updateStatus()
{
    const bool hasFiles = m_manager->hasFiles();
    const auto version = m_manager->version();
    const auto name = version.isEmpty() ? tr("TAB") : tr("TAB %1").arg(version);
    QString text;
    if (!hasFiles) {
        text = tr("%1 hasn't written its files yet. Start the server once, or create them now from the ones TAB comes with.").arg(name);
    } else if (m_manager->isLive()) {
        text = tr("%1 · The server is running: saving reloads TAB, so changes apply right away.").arg(name);
    } else {
        text = tr("%1 · The server is stopped: changes are saved to TAB's files and apply when it starts.").arg(name);
    }
    m_status->setText(text);
    m_status->setToolTip(m_context->files().folder());
    m_create->setVisible(!hasFiles);
    m_reloadTab->setEnabled(m_manager->isLive());
    m_openFolder->setEnabled(QDir(m_context->files().folder()).exists() || QDir(m_instance->gameRoot()).exists());
}

void TabPluginPage::updateModified()
{
    const bool modified = m_context->files().isModified();
    m_unsaved->setVisible(modified);
    m_save->setEnabled(modified);
    m_revert->setEnabled(modified);
}

void TabPluginPage::watchFiles()
{
    if (!m_watcher->files().isEmpty()) {
        m_watcher->removePaths(m_watcher->files());
    }
    if (!m_watcher->directories().isEmpty()) {
        m_watcher->removePaths(m_watcher->directories());
    }
    auto& files = m_context->files();
    QStringList paths;
    if (QDir(files.folder()).exists()) {
        paths << files.folder();
    }
    for (const auto file : allFiles()) {
        if (QFileInfo::exists(files.path(file))) {
            paths << files.path(file);
        }
    }
    if (!paths.isEmpty()) {
        m_watcher->addPaths(paths);
    }
}

void TabPluginPage::filesChangedOnDisk()
{
    if (!m_built) {
        return;
    }
    auto& files = m_context->files();
    if (files.folder() != m_manager->dataFolder() && !files.isModified()) {
        // TAB made its folder on its first start
        files.setFolder(m_manager->dataFolder());
    }
    bool reloaded = false;
    QStringList conflicts;
    for (const auto file : allFiles()) {
        if (!files.changedOnDisk(file)) {
            continue;
        }
        if (!files.isModified(file)) {
            files.load(file);
            reloaded = true;
        } else if (files.diskText(file) != files.text(file)) {
            conflicts << fileName(file);
        }
    }
    if (!conflicts.isEmpty()) {
        m_diskNotice->setText(
            tr("%1 changed on disk while you have changes here (TAB writes groups.yml and users.yml itself after /tab group "
               "and /tab player). Saving writes your changes over it.")
                .arg(conflicts.join(", ")));
        m_diskBar->show();
    }
    if (reloaded && isOpened) {
        showSection();
    }
    updateStatus();
    updateModified();
    if (isOpened) {
        watchFiles();
    }
}

void TabPluginPage::useDiskFiles()
{
    auto& files = m_context->files();
    for (const auto file : allFiles()) {
        if (files.changedOnDisk(file)) {
            files.load(file);
        }
    }
    m_diskBar->hide();
    watchFiles();
    updateModified();
    showSection();
}
