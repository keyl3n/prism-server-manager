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

#include <QMap>
#include <QWidget>

#include "server/ServerProperties.h"
#include "ui/pages/BasePage.h"

class ServerInstance;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTabWidget;

/// Editor for server.properties (or velocity.toml for Velocity proxies).
class ServerPropertiesPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit ServerPropertiesPage(ServerInstance* instance, QWidget* parent = nullptr);
    ~ServerPropertiesPage() override = default;

    QString displayName() const override { return tr("Properties"); }
    QIcon icon() const override { return QIcon::fromTheme("settings"); }
    QString id() const override { return "server-properties"; }
    QString helpPage() const override { return "Server-properties"; }
    bool apply() override;
    void openedImpl() override;

   private slots:
    void tabChanged(int index);
    void addOtherProperty();
    void removeOtherProperty();
    void updateRunningHint();
    void markModified();

   private:
    struct Editor {
        Server::PropertySpec spec;
        QWidget* widget = nullptr;
    };

    QString filePath() const;
    bool usesForm() const;
    void buildForm(QWidget* container);
    void connectModified(QWidget* widget, Server::PropertySpec::Kind kind);
    void setModified(bool modified);
    void load();
    void propsToForm();
    void formToProps();
    QString editorValue(const Editor& editor) const;
    void setEditorValue(const Editor& editor, const QString& value);
    QStringList knownKeys() const;

    ServerInstance* m_instance;
    Server::ServerProperties m_props;
    QString m_loadedText;
    QMap<QString, QString> m_formBaseline;  //!< values shown after loading, to detect user edits
    QList<Editor> m_editors;

    QTabWidget* m_tabs = nullptr;
    QTableWidget* m_otherTable = nullptr;
    QPlainTextEdit* m_rawEdit = nullptr;
    QLabel* m_runningHint = nullptr;
    QPushButton* m_saveButton = nullptr;
    QPushButton* m_revertButton = nullptr;
    QLabel* m_unsavedLabel = nullptr;
    int m_rawTabIndex = -1;
    bool m_updating = false;  //!< set while the page fills its widgets, so that doesn't count as an edit
};
