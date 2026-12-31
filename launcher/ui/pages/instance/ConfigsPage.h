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
#include <optional>

#include "server/ConfigFiles.h"
#include "ui/pages/BasePage.h"

class ServerInstance;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;

/// Editor for the configuration files of the server and its plugins or mods
class ConfigsPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit ConfigsPage(ServerInstance* instance, QWidget* parent = nullptr);
    ~ConfigsPage() override = default;

    QString displayName() const override { return tr("Configs"); }
    QIcon icon() const override { return QIcon::fromTheme("instance-settings"); }
    QString id() const override { return "configs"; }
    QString helpPage() const override { return "Server-configs"; }
    bool apply() override;
    void openedImpl() override;

   private:
    Server::ConfigFiles files() const;
    void listFiles();
    void filterFiles();
    void fileSelected();
    void open(const QString& path);
    bool save();
    void showDocument();
    void showContent();
    void tabChanged(int tab);
    void textEdited();
    void valueEdited(QTreeWidgetItem* item, int column);
    void settingSelected();
    void addItem();
    void removeItem();
    void documentChanged();
    void setModified(bool modified);
    QString currentText() const;

    ServerInstance* m_instance;
    QString m_path;
    QString m_revision;
    std::optional<Server::Yaml::Document> m_document;
    bool m_modified = false;
    bool m_updating = false;  //!< the page fills its widgets, so that doesn't count as an edit

    QLineEdit* m_filter;
    QTreeWidget* m_files;
    QLabel* m_title;
    QLabel* m_hint;
    QTabWidget* m_tabs;
    QTreeWidget* m_settings;
    QLabel* m_mistake;
    QLabel* m_description;
    QPushButton* m_add;
    QPushButton* m_remove;
    QPlainTextEdit* m_text;
    QPushButton* m_save;
    QPushButton* m_revert;
    QPushButton* m_openFile;
};
