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

#include <QLabel>
#include <QPlainTextEdit>
#include <QStyledItemDelegate>
#include <QWidget>
#include <functional>

#include "server/TabPlugin.h"

class ServerInstance;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;

/// The parts of the TAB page
namespace TabPluginUi {

namespace Yaml = Server::Yaml;
using Server::TabPlugin::File;

class RichTextEdit;

/// What the parts of the page share: the files being edited and the plugin
class Context : public QObject {
    Q_OBJECT
   public:
    Context(ServerInstance* instance, QObject* parent);

    ServerInstance* instance() const { return m_instance; }
    Server::TabPlugin::Manager* manager() const { return m_manager; }
    Server::TabPlugin::Files& files() { return m_files; }
    Yaml::NodePtr root(File file) { return m_files.root(file); }

    /// Tells the page that a file was changed
    void markEdited() { emit edited(); }
    /// Runs TAB commands; explains that the server has to run if it doesn't
    bool run(const QStringList& commands, QWidget* parent);

    /// The first text of an animation, or a null string if there is no such animation
    QString animationFrame(const QString& name);
    /// Text as HTML for previews, with animations in their first frame
    QString previewHtml(const QString& text);
    QStringList animationNames();
    QStringList conditionNames();
    QStringList onlinePlayers() const;
    /// Groups from LuckPerms and groups.yml
    QStringList groupSuggestions();

   signals:
    void edited();

   private:
    ServerInstance* m_instance;
    Server::TabPlugin::Manager* m_manager;
    Server::TabPlugin::Files m_files;
};

/// Text the way Minecraft draws it, on a dark background
class Preview : public QLabel {
   public:
    explicit Preview(Context* context, QWidget* parent = nullptr);
    void showText(const QString& text);
    void showLines(const QStringList& lines, bool centered);
    /// A sidebar scoreboard: the title above the lines, with what comes after || on the right
    void showScoreboard(const QString& title, const QStringList& lines);

   private:
    Context* m_context;
};

/// A list of texts, one per line
class LinesEdit : public QPlainTextEdit {
    Q_OBJECT
   public:
    explicit LinesEdit(QWidget* parent = nullptr);
    QStringList lines() const;
    /// Shows lines without counting it as an edit
    void setLines(const QStringList& lines);

   signals:
    /// the user changed the text
    void edited();

   private:
    bool m_setting = false;
};

/// Widgets that show and change the values under a map of a file. Changes go into the file right away.
class Form : public QObject {
   public:
    /// The map the paths start at; with create, it is made if it is missing
    using Root = std::function<Yaml::NodePtr(bool create)>;
    /// WithPreview and Formatted are for text players see: they get a button for the visual editor
    enum TextFlag { RemoveWhenEmpty = 1, WithPreview = 2, Password = 4, Formatted = 8 };

    Form(Context* context, Root root, QObject* parent);
    void setRoot(Root root) { m_root = std::move(root); }
    /// Fills the widgets from the file
    void load();
    bool isLoading() const { return m_loading; }

    QCheckBox* addBool(QFormLayout* form, const QString& label, const QStringList& path, bool fallback, const QString& help = {});
    QLineEdit* addText(QFormLayout* form,
                       const QString& label,
                       const QStringList& path,
                       const QString& fallback,
                       const QString& help = {},
                       int flags = 0);
    QSpinBox* addInt(QFormLayout* form,
                     const QString& label,
                     const QStringList& path,
                     int fallback,
                     int minimum,
                     int maximum,
                     const QString& help = {},
                     const QString& suffix = {});
    QDoubleSpinBox* addDouble(QFormLayout* form,
                              const QString& label,
                              const QStringList& path,
                              double fallback,
                              double minimum,
                              double maximum,
                              const QString& help = {},
                              const QString& suffix = {});
    /// A choice of constants like COLUMNS; editable ones also take placeholders
    QComboBox* addChoice(QFormLayout* form,
                         const QString& label,
                         const QStringList& path,
                         const QStringList& choices,
                         const QString& fallback,
                         bool editable,
                         const QString& help = {});
    /// true, false, or a condition
    QComboBox* addBoolOrCondition(QFormLayout* form,
                                  const QString& label,
                                  const QStringList& path,
                                  bool fallback,
                                  const QString& help = {});
    LinesEdit* addLines(QFormLayout* form,
                        const QString& label,
                        const QStringList& path,
                        const QStringList& fallback,
                        const QString& help = {},
                        const std::function<void(const QStringList&)>& changed = {});
    /// Lines of text players see, in the visual editor
    RichTextEdit* addRichLines(QFormLayout* form,
                               const QString& label,
                               const QStringList& path,
                               const QStringList& fallback,
                               const QString& help = {},
                               bool centered = false,
                               const std::function<void(const QStringList&)>& changed = {});
    /// Something else to fill in load()
    void addLoader(std::function<void()> loader) { m_loaders.append(std::move(loader)); }

    /// The value at a path, or nullptr if it isn't there
    Yaml::NodePtr node(const QStringList& path) const;
    /// The value at a path, made if it is missing; nullptr if the file can't be changed
    Yaml::NodePtr ensure(const QStringList& path);
    void remove(const QStringList& path);
    void edited() { m_context->markEdited(); }

   private:
    QLabel* label(const QString& text, const QString& help);

    Context* m_context;
    Root m_root;
    QList<std::function<void()>> m_loaders;
    bool m_loading = false;
};

/// The entries of a map, like the scoreboards or the animations, with buttons to add, rename, copy, remove and order them
class EntryList : public QWidget {
    Q_OBJECT
   public:
    struct Options {
        /// what an entry is, for the dialogs: "scoreboard"
        QString noun;
        /// whether the order matters, so the entries can be moved
        bool ordered = false;
        /// a hint below the list
        QString hint;
        /// fills a new entry
        std::function<void(const Yaml::NodePtr&)> initialize;
        /// names offered when adding one
        std::function<QStringList()> suggestions;
        /// keys of the map that aren't entries
        QStringList hiddenKeys;
        /// how an entry is shown in the list
        std::function<QString(const QString&)> label;
        /// what a new entry is: a map (default), a list or text
        Yaml::Node::Type type = Yaml::Node::Type::Map;
    };

    EntryList(Context* context, Form::Root map, Options options, QWidget* parent = nullptr);
    /// Reads the entries again, keeping the selection
    void reload();
    QString current() const;
    void select(const QString& name);

   signals:
    void currentChanged(const QString& name);

   private:
    void updateButtons();
    void add();
    void renameCurrent();
    void copyCurrent();
    void removeCurrent();
    void moveCurrent(int by);
    std::optional<QString> askName(const QString& title, const QString& current);

    Context* m_context;
    Form::Root m_map;
    Options m_options;
    QListWidget* m_list;
    QPushButton* m_rename;
    QPushButton* m_copy;
    QPushButton* m_remove;
    QPushButton* m_up = nullptr;
    QPushButton* m_down = nullptr;
};

/// Offers choices for a column of a table, while still taking any text
class ChoiceDelegate : public QStyledItemDelegate {
   public:
    ChoiceDelegate(QStringList choices, bool editable, QObject* parent);
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;

   private:
    QStringList m_choices;
    bool m_editable;
};

/// A list of texts made of parts, like "GROUPS:admin,default" or "1|text|skin", as a table with a column per part
class ListTable : public QWidget {
    Q_OBJECT
   public:
    struct Column {
        QString title;
        QStringList choices;
        bool editable = true;
        QString fallback;
    };
    using Split = std::function<QStringList(const QString&)>;
    using Join = std::function<QString(const QStringList&)>;

    ListTable(QList<Column> columns, Split split, Join join, QWidget* parent = nullptr);
    void setStrings(const QStringList& strings);
    QStringList strings() const;
    QTableWidget* table() const { return m_table; }
    /// The column that takes the room that is left
    void setStretchColumn(int column);
    /// A button that edits the text of a column of the current row in the visual editor
    void addFormatButton(Context* context, int column, const QString& title);

   signals:
    void edited();

   private:
    void addRow(const QStringList& cells);
    void moveRow(int by);

    QList<Column> m_columns;
    Split m_split;
    Join m_join;
    QTableWidget* m_table;
    QVBoxLayout* m_buttons;
    bool m_updating = false;
};

/// The keys and values of a map as a table, like refresh intervals or output replacements
class MapTable : public QWidget {
    Q_OBJECT
   public:
    MapTable(Context* context, const QString& keyTitle, const QString& valueTitle, bool numbers, QWidget* parent = nullptr);
    void setRoot(Form::Root root, QStringList hiddenKeys = {});
    /// what a new row starts with
    void setNewRow(const QString& key, const QString& value);
    void load();
    /// A button that edits the value of the current row in the visual editor
    void addFormatButton(const QString& title);

   private:
    void cellChanged(int row, int column);

    Context* m_context;
    Form::Root m_root;
    QStringList m_hidden;
    bool m_numbers;
    QString m_newKey = "%placeholder%";
    QString m_newValue;
    QTableWidget* m_table;
    QPushButton* m_add;
    QPushButton* m_remove;
    QVBoxLayout* m_buttons;
    bool m_updating = false;
};

/// A gray explanation with a link to the TAB wiki
QLabel* intro(const QString& text, const QString& wikiPage, QWidget* parent);
/// Puts a widget into a scroll area without a frame
QWidget* scrollable(QWidget* content, QWidget* parent);

}  // namespace TabPluginUi
