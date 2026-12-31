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

#include "ConfigsPage.h"

#include <QComboBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "DesktopServices.h"
#include "FileSystem.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/CustomMessageBox.h"

using Server::ConfigFiles;
using Server::YamlChange;

namespace {

enum Role {
    PathRole = Qt::UserRole,  //!< of a file, or the keys of a setting
    TypeRole,
    CommentRole,
};

/// Only values can be edited; on and off are chosen from a list
class ValueDelegate : public QStyledItemDelegate {
   public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.column() != 1) {
            return nullptr;
        }
        if (index.data(TypeRole).toString() == "bool") {
            auto* box = new QComboBox(parent);
            box->addItems({ "true", "false" });
            // one click less than having to leave the field
            connect(box, &QComboBox::activated, this, [this, box] {
                auto* delegate = const_cast<ValueDelegate*>(this);
                emit delegate->commitData(box);
                emit delegate->closeEditor(box);
            });
            return box;
        }
        return QStyledItemDelegate::createEditor(parent, option, index);
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        if (auto* box = qobject_cast<QComboBox*>(editor)) {
            box->setCurrentText(index.data().toString());
            return;
        }
        QStyledItemDelegate::setEditorData(editor, index);
    }

    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override
    {
        if (auto* box = qobject_cast<QComboBox*>(editor)) {
            model->setData(index, box->currentText());
            return;
        }
        QStyledItemDelegate::setModelData(editor, model, index);
    }
};

void fill(QTreeWidgetItem* parent, const QStringList& path, const QJsonObject& node)
{
    const auto addChild = [&](const QString& key, const QString& label, const QString& comment, const QJsonObject& value) {
        const auto childPath = path + QStringList{ key };
        const auto type = value["type"].toString();
        auto* item = new QTreeWidgetItem(parent, { label });
        item->setData(0, PathRole, childPath);
        item->setData(0, CommentRole, comment);
        item->setToolTip(0, comment);
        item->setData(1, TypeRole, type);
        if (type == "map" || type == "list") {
            fill(item, childPath, value);
            if (item->childCount() == 0) {
                item->setText(1, type == "map" ? "{}" : "[]");
            }
        } else {
            item->setText(1, value["text"].toString());
            item->setFlags(item->flags() | Qt::ItemIsEditable);
        }
    };
    if (node["type"] == "map") {
        for (const auto& value : node["entries"].toArray()) {
            const auto entry = value.toObject();
            addChild(entry["key"].toString(), entry["key"].toString(), entry["comment"].toString(), entry["value"].toObject());
        }
    } else {
        int index = 0;
        for (const auto& value : node["items"].toArray()) {
            addChild(QString::number(index), QString::number(index + 1), {}, value.toObject());
            index++;
        }
    }
}

void forEach(QTreeWidgetItem* parent, const std::function<void(QTreeWidgetItem*)>& callback)
{
    for (int i = 0; i < parent->childCount(); i++) {
        callback(parent->child(i));
        forEach(parent->child(i), callback);
    }
}

}  // namespace

ConfigsPage::ConfigsPage(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* layout = new QVBoxLayout(this);
    auto* splitter = new QSplitter(this);
    splitter->setChildrenCollapsible(false);
    layout->addWidget(splitter, 1);

    // the files
    auto* left = new QWidget(splitter);
    auto* leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    m_filter = new QLineEdit(left);
    m_filter->setPlaceholderText(tr("Search files..."));
    m_filter->setClearButtonEnabled(true);
    leftLayout->addWidget(m_filter);
    m_files = new QTreeWidget(left);
    m_files->setHeaderHidden(true);
    leftLayout->addWidget(m_files, 1);

    // the open file
    auto* right = new QWidget(splitter);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    m_title = new QLabel(right);
    auto titleFont = m_title->font();
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setTextFormat(Qt::PlainText);
    rightLayout->addWidget(m_title);

    m_tabs = new QTabWidget(right);
    auto* settingsTab = new QWidget(m_tabs);
    auto* settingsLayout = new QVBoxLayout(settingsTab);
    m_mistake = new QLabel(settingsTab);
    m_mistake->setWordWrap(true);
    m_mistake->setTextFormat(Qt::PlainText);
    settingsLayout->addWidget(m_mistake);
    m_settings = new QTreeWidget(settingsTab);
    m_settings->setHeaderLabels({ tr("Setting"), tr("Value") });
    m_settings->setItemDelegate(new ValueDelegate(m_settings));
    m_settings->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
    m_settings->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_settings->header()->resizeSection(0, 280);
    settingsLayout->addWidget(m_settings, 1);
    m_description = new QLabel(settingsTab);
    m_description->setWordWrap(true);
    m_description->setTextFormat(Qt::PlainText);
    m_description->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_description->setForegroundRole(QPalette::PlaceholderText);
    settingsLayout->addWidget(m_description);
    auto* itemButtons = new QHBoxLayout();
    m_add = new QPushButton(tr("Add List Item..."), settingsTab);
    m_remove = new QPushButton(tr("Remove"), settingsTab);
    itemButtons->addWidget(m_add);
    itemButtons->addWidget(m_remove);
    itemButtons->addStretch(1);
    settingsLayout->addLayout(itemButtons);
    m_tabs->addTab(settingsTab, tr("Settings"));

    m_text = new QPlainTextEdit(m_tabs);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setTabStopDistance(m_text->fontMetrics().horizontalAdvance(' ') * 4);
    m_tabs->addTab(m_text, tr("Text"));
    rightLayout->addWidget(m_tabs, 1);

    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({ 230, 600 });

    m_hint = new QLabel(tr("The server reads its configs when it starts. Many plugins have a command that reads theirs again."), this);
    m_hint->setWordWrap(true);
    m_hint->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(m_hint);

    auto* buttons = new QHBoxLayout();
    m_save = new QPushButton(tr("Save"), this);
    m_revert = new QPushButton(tr("Revert"), this);
    m_revert->setToolTip(tr("Throw the changes away and read the file again"));
    m_openFile = new QPushButton(tr("Open in Another Program"), this);
    auto* refresh = new QPushButton(tr("Refresh List"), this);
    buttons->addWidget(m_save);
    buttons->addWidget(m_revert);
    buttons->addStretch(1);
    buttons->addWidget(m_openFile);
    buttons->addWidget(refresh);
    layout->addLayout(buttons);

    connect(m_filter, &QLineEdit::textChanged, this, &ConfigsPage::filterFiles);
    connect(m_files, &QTreeWidget::currentItemChanged, this, &ConfigsPage::fileSelected);
    connect(m_tabs, &QTabWidget::currentChanged, this, &ConfigsPage::tabChanged);
    connect(m_text, &QPlainTextEdit::textChanged, this, &ConfigsPage::textEdited);
    connect(m_settings, &QTreeWidget::itemChanged, this, &ConfigsPage::valueEdited);
    connect(m_settings, &QTreeWidget::currentItemChanged, this, &ConfigsPage::settingSelected);
    connect(m_add, &QPushButton::clicked, this, &ConfigsPage::addItem);
    connect(m_remove, &QPushButton::clicked, this, &ConfigsPage::removeItem);
    connect(m_save, &QPushButton::clicked, this, &ConfigsPage::save);
    connect(m_revert, &QPushButton::clicked, this, [this] { open(m_path); });
    connect(m_openFile, &QPushButton::clicked, this, [this] {
        if (const auto path = files().resolve(m_path)) {
            DesktopServices::openPath(*path);
        }
    });
    connect(refresh, &QPushButton::clicked, this, &ConfigsPage::listFiles);
    showContent();
}

ConfigFiles ConfigsPage::files() const
{
    return ConfigFiles(m_instance->gameRoot(), QFileInfo(m_instance->worldDir()).fileName());
}

void ConfigsPage::openedImpl()
{
    listFiles();
    // the file may have changed while another page was open
    if (!m_path.isEmpty() && !m_modified) {
        open(m_path);
    }
}

void ConfigsPage::listFiles()
{
    const QSignalBlocker blocker(m_files);
    QSet<QString> expanded;
    forEach(m_files->invisibleRootItem(), [&expanded](QTreeWidgetItem* item) {
        if (item->isExpanded()) {
            expanded.insert(item->data(0, PathRole).toString());
        }
    });
    m_files->clear();
    const auto folderIcon = QIcon::fromTheme("viewfolder");
    const auto fileIcon = QIcon::fromTheme("notes");
    QHash<QString, QTreeWidgetItem*> folders;
    const std::function<QTreeWidgetItem*(const QString&)> folderItem = [&](const QString& folder) {
        if (folder.isEmpty()) {
            return m_files->invisibleRootItem();
        }
        if (auto* known = folders.value(folder)) {
            return known;
        }
        const auto slash = folder.lastIndexOf('/');
        auto* item = new QTreeWidgetItem(folderItem(slash < 0 ? QString() : folder.left(slash)), { folder.mid(slash + 1) });
        item->setIcon(0, folderIcon);
        item->setData(0, PathRole, folder + '/');
        item->setFlags(Qt::ItemIsEnabled);
        folders.insert(folder, item);
        return item;
    };
    for (const auto& file : files().list()) {
        const auto slash = file.path.lastIndexOf('/');
        auto* item = new QTreeWidgetItem(folderItem(slash < 0 ? QString() : file.path.left(slash)), { file.path.mid(slash + 1) });
        item->setIcon(0, fileIcon);
        item->setToolTip(0, file.path);
        item->setData(0, PathRole, file.path);
        if (file.path == m_path) {
            m_files->setCurrentItem(item);
        }
    }
    const bool first = expanded.isEmpty();
    forEach(m_files->invisibleRootItem(), [&expanded, first](QTreeWidgetItem* item) {
        const auto path = item->data(0, PathRole).toString();
        // "plugins" and "config" are open at first, the plugins in them aren't
        item->setExpanded(expanded.contains(path) || (first && path.count('/') == 1));
    });
    filterFiles();
}

void ConfigsPage::filterFiles()
{
    const auto filter = m_filter->text().trimmed();
    const std::function<bool(QTreeWidgetItem*)> show = [&](QTreeWidgetItem* parent) {
        bool any = false;
        for (int i = 0; i < parent->childCount(); i++) {
            auto* item = parent->child(i);
            const bool visible = item->childCount() > 0 ? show(item) : item->data(0, PathRole).toString().contains(filter, Qt::CaseInsensitive);
            item->setHidden(!visible);
            if (visible && !filter.isEmpty()) {
                item->setExpanded(true);
            }
            any = any || visible;
        }
        return any;
    };
    show(m_files->invisibleRootItem());
}

void ConfigsPage::fileSelected()
{
    const auto* item = m_files->currentItem();
    const auto path = item ? item->data(0, PathRole).toString() : QString();
    if (path.isEmpty() || path.endsWith('/') || path == m_path) {
        return;
    }
    if (m_modified) {
        const auto answer = CustomMessageBox::selectable(this, tr("Unsaved Changes"), tr("Save the changes to %1?").arg(m_path),
                                                         QMessageBox::Question, QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                                         QMessageBox::Save)
                                ->exec();
        if (answer == QMessageBox::Cancel || (answer == QMessageBox::Save && !save())) {
            const QSignalBlocker blocker(m_files);
            forEach(m_files->invisibleRootItem(), [this](QTreeWidgetItem* other) {
                if (other->data(0, PathRole).toString() == m_path) {
                    m_files->setCurrentItem(other);
                }
            });
            return;
        }
    }
    open(path);
}

void ConfigsPage::open(const QString& path)
{
    ConfigFiles::Problem problem = ConfigFiles::Problem::None;
    const auto content = files().read(path, &problem);
    const bool same = path == m_path;
    m_document.reset();
    m_path = content ? path : QString();
    m_revision = content ? content->revision : QString();
    {
        QScopedValueRollback updating(m_updating, true);
        m_text->setPlainText(content ? content->text : QString());
    }
    const bool yaml = content && ConfigFiles::kindOf(path) == ConfigFiles::Kind::Yaml;
    {
        const QSignalBlocker blocker(m_tabs);
        m_tabs->setTabVisible(0, yaml);
        if (!same || !yaml) {
            m_tabs->setCurrentIndex(yaml ? 0 : 1);
        }
    }
    showDocument();
    setModified(false);
    showContent();
    if (!content) {
        CustomMessageBox::selectable(this, tr("Configs"), ConfigFiles::describe(problem, path), QMessageBox::Warning)->exec();
    }
}

void ConfigsPage::showContent()
{
    const bool open = !m_path.isEmpty();
    m_title->setText(open ? m_path : tr("Choose a file on the left"));
    m_tabs->setVisible(open);
    // keeps the title at the top
    m_title->setAlignment(open ? Qt::AlignLeft : Qt::AlignCenter);
    m_openFile->setEnabled(open);
}

QString ConfigsPage::currentText() const
{
    return m_tabs->currentIndex() == 0 && m_document ? m_document->serialize() : m_text->toPlainText();
}

/// Reads the text into the tree of settings
void ConfigsPage::showDocument()
{
    QScopedValueRollback updating(m_updating, true);
    m_document.reset();
    if (!m_path.isEmpty() && ConfigFiles::kindOf(m_path) == ConfigFiles::Kind::Yaml) {
        QString error;
        m_document = Server::Yaml::Document::parse(m_text->toPlainText(), &error);
        m_mistake->setText(tr("This file has a mistake in it, so its settings can't be shown. Fix it on the Text tab.\n%1").arg(error));
    }
    m_mistake->setVisible(!m_document);
    m_settings->setVisible(m_document.has_value());

    QSet<QString> collapsed;
    forEach(m_settings->invisibleRootItem(), [&collapsed](QTreeWidgetItem* item) {
        if (item->childCount() > 0 && !item->isExpanded()) {
            collapsed.insert(item->data(0, PathRole).toStringList().join('\n'));
        }
    });
    m_settings->clear();
    if (m_document) {
        fill(m_settings->invisibleRootItem(), {}, Server::yamlToJson(m_document->root()));
        forEach(m_settings->invisibleRootItem(),
                [&collapsed](QTreeWidgetItem* item) { item->setExpanded(!collapsed.contains(item->data(0, PathRole).toStringList().join('\n'))); });
    }
    settingSelected();
}

void ConfigsPage::tabChanged(int tab)
{
    if (tab == 0) {
        showDocument();
    } else if (m_document) {
        const auto text = m_document->serialize();
        if (text != m_text->toPlainText()) {
            QScopedValueRollback updating(m_updating, true);
            m_text->setPlainText(text);
        }
    }
}

void ConfigsPage::textEdited()
{
    if (!m_updating) {
        setModified(true);
    }
}

void ConfigsPage::valueEdited(QTreeWidgetItem* item, int column)
{
    if (m_updating || column != 1 || !m_document) {
        return;
    }
    const auto path = item->data(0, PathRole).toStringList();
    const auto before = Server::yamlAt(m_document->root(), path);
    if (!before || before->text() == item->text(1)) {
        return;
    }
    if (YamlChange{ YamlChange::Action::Set, path, item->text(1) }.apply(*m_document)) {
        // text that became a number or the other way around is edited differently from now on
        QScopedValueRollback updating(m_updating, true);
        item->setData(1, TypeRole, Server::yamlToJson(Server::yamlAt(m_document->root(), path))["type"].toString());
        setModified(true);
    }
}

void ConfigsPage::settingSelected()
{
    const auto* item = m_settings->currentItem();
    m_description->setText(item ? item->data(0, CommentRole).toString() : QString());
    m_description->setVisible(!m_description->text().isEmpty());

    const auto type = item ? item->data(1, TypeRole).toString() : QString();
    const auto parentType = item && item->parent() ? item->parent()->data(1, TypeRole).toString() : QString();
    m_add->setEnabled(type == "list" || type == "null" || parentType == "list");
    m_remove->setEnabled(item != nullptr);
}

void ConfigsPage::addItem()
{
    const auto* item = m_settings->currentItem();
    if (!item || !m_document) {
        return;
    }
    const auto type = item->data(1, TypeRole).toString();
    const auto path = (type == "list" || type == "null" ? item : item->parent())->data(0, PathRole).toStringList();
    bool ok = false;
    const auto text = QInputDialog::getText(this, tr("Add List Item"), tr("New item of %1:").arg(path.join(" > ")), QLineEdit::Normal, {}, &ok);
    if (ok && YamlChange{ YamlChange::Action::Add, path, text }.apply(*m_document)) {
        documentChanged();
    }
}

void ConfigsPage::removeItem()
{
    const auto* item = m_settings->currentItem();
    if (!item || !m_document) {
        return;
    }
    const auto path = item->data(0, PathRole).toStringList();
    if (item->childCount() > 0 &&
        CustomMessageBox::selectable(this, tr("Remove"), tr("Remove %1 and everything in it?").arg(path.join(" > ")), QMessageBox::Question,
                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                ->exec() != QMessageBox::Yes) {
        return;
    }
    if (YamlChange{ YamlChange::Action::Remove, path, {} }.apply(*m_document)) {
        documentChanged();
    }
}

void ConfigsPage::documentChanged()
{
    {
        QScopedValueRollback updating(m_updating, true);
        m_text->setPlainText(m_document->serialize());
    }
    const int scroll = m_settings->verticalScrollBar()->value();
    showDocument();
    m_settings->verticalScrollBar()->setValue(scroll);
    setModified(true);
}

void ConfigsPage::setModified(bool modified)
{
    m_modified = modified;
    m_save->setEnabled(modified);
    m_revert->setEnabled(modified);
    if (!m_path.isEmpty()) {
        m_title->setText(modified ? tr("%1 (not saved)").arg(m_path) : m_path);
    }
}

bool ConfigsPage::save()
{
    if (m_path.isEmpty() || !m_modified) {
        return true;
    }
    const auto text = currentText();
    if (const auto mistake = ConfigFiles::findMistake(ConfigFiles::kindOf(m_path), text); !mistake.isEmpty()) {
        const auto answer = CustomMessageBox::selectable(this, tr("Mistake in the File"),
                                                         tr("%1 has a mistake in it, so the server probably can't read it:\n\n%2\n\nSave it anyway?")
                                                             .arg(m_path, mistake),
                                                         QMessageBox::Warning, QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel)
                                ->exec();
        if (answer != QMessageBox::Save) {
            return false;
        }
    }
    ConfigFiles::Problem problem = ConfigFiles::Problem::None;
    auto revision = files().write(m_path, text, m_revision, &problem);
    if (problem == ConfigFiles::Problem::Changed) {
        const auto answer = CustomMessageBox::selectable(this, tr("Changed Elsewhere"),
                                                         ConfigFiles::describe(problem, m_path) + ' ' +
                                                             tr("Do you want to replace it with your version?"),
                                                         QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                                ->exec();
        if (answer != QMessageBox::Yes) {
            return false;
        }
        revision = files().write(m_path, text, {}, &problem);
    }
    if (!revision) {
        CustomMessageBox::selectable(this, tr("Configs"), ConfigFiles::describe(problem, m_path), QMessageBox::Critical)->exec();
        return false;
    }
    m_revision = *revision;
    setModified(false);
    return true;
}

bool ConfigsPage::apply()
{
    return save();
}
