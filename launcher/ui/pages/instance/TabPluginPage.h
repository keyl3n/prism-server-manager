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

#include "ui/pages/BasePage.h"
#include "ui/pages/instance/TabPluginSections.h"

class ServerInstance;
class QFileSystemWatcher;
class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;

/**
 * The TAB plugin: every feature of its config.yml, the prefixes and suffixes of groups and players, animations,
 * conditions, messages, its commands, and the files themselves. Saving reloads TAB while the server runs.
 */
class TabPluginPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit TabPluginPage(ServerInstance* instance, QWidget* parent = nullptr);

    QString displayName() const override { return tr("TAB"); }
    QIcon icon() const override { return QIcon::fromTheme("tag"); }
    QString id() const override { return "tab-plugin"; }
    QString helpPage() const override { return "Server-tab"; }
    bool shouldDisplay() const override;
    bool apply() override;
    void openedImpl() override;
    void closedImpl() override;

   private:
    void build();
    void showSection();
    void revert();
    void createFiles();
    void updateStatus();
    void updateModified();
    void watchFiles();
    void filesChangedOnDisk();
    void useDiskFiles();
    int currentSection() const;

    ServerInstance* m_instance;
    Server::TabPlugin::Manager* m_manager;
    TabPluginUi::Context* m_context;
    QList<TabPluginUi::Section> m_sections;
    TabPluginUi::FilesEditor* m_filesEditor = nullptr;
    bool m_built = false;

    QLabel* m_status;
    QPushButton* m_create;
    QPushButton* m_reloadTab;
    QPushButton* m_openFolder;
    QLabel* m_replies;
    QWidget* m_diskBar;
    QLabel* m_diskNotice;
    QWidget* m_brokenBar;
    QLabel* m_brokenNotice;
    QListWidget* m_nav;
    QStackedWidget* m_stack;
    QLabel* m_unsaved;
    QPushButton* m_revert;
    QPushButton* m_save;
    QFileSystemWatcher* m_watcher;
};
