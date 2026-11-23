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

#include "TabPluginWidgets.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QTimer;
class QTreeWidget;

namespace TabPluginUi {

/// One entry of the list on the left of the page
struct Section {
    QString title;
    /// the heading it is listed under
    QString category;
    /// the file it changes
    File file = File::Config;
    QWidget* widget = nullptr;
    /// fills the widgets from the file
    std::function<void()> load;
    /// false for the sections that work without the file being readable
    bool needsFile = true;
};

/// Everything TAB has, as sections of the page
QList<Section> makeSections(Context* context, QWidget* parent);

/// The prefixes, names and suffixes of groups (groups.yml) or players (users.yml), everywhere and per world or server
class HolderEditor : public QWidget {
    Q_OBJECT
   public:
    HolderEditor(Context* context, File file, QWidget* parent = nullptr);
    void load();

   private:
    bool isPlayers() const { return m_file == File::Users; }
    Yaml::NodePtr root(bool create = false);
    QString selected() const;
    QString displayName(const QString& holder) const;
    void fillList();
    void showHolder();
    void cellChanged(int row, int column);
    void updatePreview();
    void updateButtons();
    void addHolder();
    void renameHolder();
    void removeHolder();
    void addScope(Server::TabPlugin::Scope::Kind kind);
    void removeScope();
    /// edits the selected value in the visual editor
    void formatCell();

    Context* m_context;
    File m_file;
    QList<Server::TabPlugin::Scope> m_scopes;
    QList<Server::TabPlugin::KnownPlayer> m_known;
    bool m_updating = false;

    QLineEdit* m_filter;
    QListWidget* m_list;
    QPushButton* m_rename;
    QPushButton* m_remove;
    QLabel* m_title;
    QLabel* m_mysqlNote;
    QTableWidget* m_table;
    QPushButton* m_addWorld;
    QPushButton* m_addServer;
    QPushButton* m_removeScope;
    QPushButton* m_format;
    Preview* m_tabPreview;
    Preview* m_tagPreview;
};

/// messages.yml: every message TAB sends, including the ones in groups like "nametag"
class MessagesEditor : public QWidget {
    Q_OBJECT
   public:
    MessagesEditor(Context* context, QWidget* parent = nullptr);
    void load();

   private:
    void showMessage();

    Context* m_context;
    QLineEdit* m_filter;
    QTreeWidget* m_tree;
    QLabel* m_kind;
    RichTextEdit* m_text;
    bool m_updating = false;
};

/// The commands of TAB for online players, its diagnostics and its answers
class CommandsPanel : public QWidget {
    Q_OBJECT
   public:
    CommandsPanel(Context* context, QWidget* parent = nullptr);
    void load();

   private:
    QString player() const;
    void run(const QString& command, bool needsPlayer);
    void showReplies();

    Context* m_context;
    QComboBox* m_player;
    QComboBox* m_viewer;
    QComboBox* m_group;
    QLineEdit* m_parse;
    QWidget* m_silent;
    QLabel* m_state;
    QPlainTextEdit* m_replies;
    QList<QWidget*> m_liveOnly;
};

/// The files themselves, for anything else
class FilesEditor : public QWidget {
    Q_OBJECT
   public:
    FilesEditor(Context* context, QWidget* parent = nullptr);
    void load();
    void showFile(File file);
    /// Applies text that was typed a moment ago
    void flush();

   protected:
    void hideEvent(QHideEvent* event) override;

   private:
    void apply();

    Context* m_context;
    /// the file whose text the editor has
    File m_shown = File::Config;
    QComboBox* m_file;
    QPlainTextEdit* m_text;
    QLabel* m_error;
    QTimer* m_parse;
    bool m_updating = false;
};

}  // namespace TabPluginUi
