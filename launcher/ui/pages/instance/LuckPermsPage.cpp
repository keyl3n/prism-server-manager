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

#include "LuckPermsPage.h"

#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "MMCTime.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/CustomMessageBox.h"

using namespace Server::LuckPerms;

namespace {
const QRegularExpression s_name(R"(^[a-z0-9_\-]+$)");
const QRegularExpression s_contextEntry(R"(^[^=\s]+=[^=\s]+$)");
const QRegularExpression s_duration(R"(^(\d+(mo|[smhdwy]))+$)", QRegularExpression::CaseInsensitiveOption);

QString expires(const Node& node)
{
    if (!node.isTemporary()) {
        return {};
    }
    const auto left = QDateTime::currentDateTime().secsTo(QDateTime::fromSecsSinceEpoch(node.expiry));
    return left > 0 ? QObject::tr("in %1").arg(Time::prettifyDuration(left)) : QObject::tr("expired");
}

QString contextOrGlobal(const Node& node)
{
    auto text = node.contextText();
    return text.isEmpty() ? QObject::tr("everywhere") : text;
}

/// "server=lobby world=nether" or "server=lobby, world=nether" -> arguments; nullopt if an entry isn't key=value
std::optional<QStringList> contextArguments(const QString& text)
{
    QStringList arguments;
    for (auto entry : text.split(QRegularExpression(R"([\s,]+)"), Qt::SkipEmptyParts)) {
        if (!s_contextEntry.match(entry).hasMatch()) {
            return std::nullopt;
        }
        arguments << entry;
    }
    return arguments;
}

QTreeWidget* makeTree(const QStringList& headers, QWidget* parent)
{
    auto* tree = new QTreeWidget(parent);
    tree->setRootIsDecorated(false);
    tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree->setHeaderLabels(headers);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setStretchLastSection(false);
    return tree;
}

QWidget* withButtons(QWidget* main, const QList<QPushButton*>& buttons, QWidget* parent)
{
    auto* widget = new QWidget(parent);
    auto* row = new QHBoxLayout(widget);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(main, 1);
    auto* column = new QVBoxLayout();
    for (auto* button : buttons) {
        column->addWidget(button);
    }
    column->addStretch(1);
    row->addLayout(column);
    return widget;
}
}  // namespace

// --- adding a node --------------------------------------------------------------------------------------------------------

LuckPermsNodeDialog::LuckPermsNodeDialog(Kind kind, const QStringList& groups, const QStringList& knownPermissions, QWidget* parent)
    : QDialog(parent), m_kind(kind)
{
    auto* form = new QFormLayout(this);
    switch (kind) {
        case Kind::Permission: {
            setWindowTitle(tr("Add Permission"));
            m_node = new QLineEdit(this);
            m_node->setPlaceholderText("essentials.home");
            auto* completer = new QCompleter(knownPermissions, m_node);
            completer->setCaseSensitivity(Qt::CaseInsensitive);
            completer->setFilterMode(Qt::MatchContains);
            m_node->setCompleter(completer);
            form->addRow(tr("Permission:"), m_node);
            m_value = new QComboBox(this);
            m_value->addItems({ tr("Allowed (true)"), tr("Denied (false)") });
            form->addRow(tr("Value:"), m_value);
            break;
        }
        case Kind::Parent:
            setWindowTitle(tr("Add Parent Group"));
            m_group = new QComboBox(this);
            m_group->addItems(groups);
            form->addRow(tr("Group:"), m_group);
            break;
        case Kind::ChatMeta:
            setWindowTitle(tr("Add Prefix, Suffix or Meta"));
            m_metaKind = new QComboBox(this);
            m_metaKind->addItems({ tr("Prefix"), tr("Suffix"), tr("Meta value") });
            form->addRow(tr("Kind:"), m_metaKind);
            m_priority = new QSpinBox(this);
            m_priority->setRange(0, 1000000);
            m_priority->setValue(100);
            m_priority->setToolTip(tr("Where several apply, the one with the highest priority is used"));
            form->addRow(tr("Priority:"), m_priority);
            m_metaKey = new QLineEdit(this);
            m_metaKey->setPlaceholderText("color");
            form->addRow(tr("Key:"), m_metaKey);
            m_text = new QLineEdit(this);
            m_text->setPlaceholderText("&a[Member] ");
            m_text->setToolTip(tr("Prefixes and suffixes take & color codes, like &a for green"));
            form->addRow(tr("Text:"), m_text);
            connect(m_metaKind, &QComboBox::currentIndexChanged, this, &LuckPermsNodeDialog::updateControls);
            break;
    }
    m_context = new QLineEdit(this);
    m_context->setPlaceholderText(tr("everywhere, or e.g. server=lobby world=world_nether"));
    form->addRow(tr("Where:"), m_context);
    m_duration = new QLineEdit(this);
    m_duration->setPlaceholderText(tr("for good, or e.g. 1h, 30m, 7d"));
    form->addRow(tr("For how long:"), m_duration);
    m_error = new QLabel(this);
    m_error->setWordWrap(true);
    m_error->hide();
    form->addRow(m_error);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &LuckPermsNodeDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    updateControls();
    resize(460, sizeHint().height());
}

void LuckPermsNodeDialog::updateControls()
{
    if (m_kind != Kind::ChatMeta) {
        return;
    }
    const bool meta = m_metaKind->currentIndex() == 2;
    auto* form = static_cast<QFormLayout*>(layout());
    form->setRowVisible(m_priority, !meta);
    form->setRowVisible(m_metaKey, meta);
    m_text->setPlaceholderText(meta ? QString("green") : QString("&a[Member] "));
    form->labelForField(m_text)->setProperty("text", meta ? tr("Value:") : tr("Text:"));
}

bool LuckPermsNodeDialog::validate()
{
    QString problem;
    if (m_node && (m_node->text().trimmed().isEmpty() || m_node->text().trimmed().contains(' '))) {
        problem = tr("Enter a permission without spaces.");
    } else if (m_group && m_group->currentText().isEmpty()) {
        problem = tr("There is no group to add.");
    } else if (m_kind == Kind::ChatMeta && m_text->text().isEmpty()) {
        problem = tr("Enter the text.");
    } else if (m_kind == Kind::ChatMeta && m_metaKind->currentIndex() == 2 && !s_name.match(m_metaKey->text().trimmed().toLower()).hasMatch()) {
        problem = tr("Enter a key of letters, digits, _ and -.");
    } else if (!contextArguments(m_context->text())) {
        problem = tr("Write the places as key=value, like server=lobby.");
    } else if (!m_duration->text().trimmed().isEmpty() && !s_duration.match(m_duration->text().trimmed()).hasMatch()) {
        problem = tr("Write the time like 30m, 12h, 7d or 1d12h.");
    }
    m_error->setText(problem);
    m_error->setVisible(!problem.isEmpty());
    return problem.isEmpty();
}

void LuckPermsNodeDialog::accept()
{
    if (validate()) {
        QDialog::accept();
    }
}

QString LuckPermsNodeDialog::command() const
{
    const auto duration = m_duration->text().trimmed().toLower();
    const bool temporary = !duration.isEmpty();
    QStringList parts;
    switch (m_kind) {
        case Kind::Permission:
            parts << "permission" << (temporary ? "settemp" : "set") << argument(m_node->text().trimmed())
                  << (m_value->currentIndex() == 0 ? "true" : "false");
            break;
        case Kind::Parent:
            parts << "parent" << (temporary ? "addtemp" : "add") << argument(m_group->currentText());
            break;
        case Kind::ChatMeta:
            switch (m_metaKind->currentIndex()) {
                case 0:
                    parts << "meta" << (temporary ? "addtempprefix" : "addprefix") << QString::number(m_priority->value()) << argument(m_text->text());
                    break;
                case 1:
                    parts << "meta" << (temporary ? "addtempsuffix" : "addsuffix") << QString::number(m_priority->value()) << argument(m_text->text());
                    break;
                default:
                    parts << "meta" << (temporary ? "settemp" : "set") << argument(m_metaKey->text().trimmed().toLower()) << argument(m_text->text());
                    break;
            }
            break;
    }
    if (temporary) {
        parts << duration;
    }
    parts << contextArguments(m_context->text()).value_or(QStringList());
    return parts.join(' ');
}

// --- the nodes of a group or user -------------------------------------------------------------------------------------------

LuckPermsHolderEditor::LuckPermsHolderEditor(Runner runner, QWidget* parent) : QWidget(parent), m_runner(std::move(runner))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs);

    // permissions
    auto* permissionPage = new QWidget(m_tabs);
    auto* permissionLayout = new QVBoxLayout(permissionPage);
    m_permissionFilter = new QLineEdit(permissionPage);
    m_permissionFilter->setPlaceholderText(tr("Search permissions"));
    m_permissionFilter->setClearButtonEnabled(true);
    permissionLayout->addWidget(m_permissionFilter);
    m_permissionTree = makeTree({ tr("Permission"), tr("Value"), tr("Where"), tr("Expires") }, permissionPage);
    auto* addPermission = new QPushButton(tr("Add..."), permissionPage);
    m_removePermission = new QPushButton(tr("Remove"), permissionPage);
    m_togglePermission = new QPushButton(tr("Allow/Deny"), permissionPage);
    m_togglePermission->setToolTip(tr("Turn the selected permissions from allowed to denied, or the other way around"));
    permissionLayout->addWidget(withButtons(m_permissionTree, { addPermission, m_removePermission, m_togglePermission }, permissionPage), 1);
    m_tabs->addTab(permissionPage, tr("Permissions"));

    // parents
    m_parentTree = makeTree({ tr("Group"), tr("Where"), tr("Expires") }, m_tabs);
    auto* addParent = new QPushButton(tr("Add..."), m_tabs);
    m_removeParent = new QPushButton(tr("Remove"), m_tabs);
    m_tabs->addTab(withButtons(m_parentTree, { addParent, m_removeParent }, m_tabs), tr("Parent Groups"));

    // prefixes, suffixes and meta
    m_metaTree = makeTree({ tr("Text or value"), tr("Kind"), tr("Priority or key"), tr("Where"), tr("Expires") }, m_tabs);
    auto* addMeta = new QPushButton(tr("Add..."), m_tabs);
    m_removeMeta = new QPushButton(tr("Remove"), m_tabs);
    m_tabs->addTab(withButtons(m_metaTree, { addMeta, m_removeMeta }, m_tabs), tr("Prefix, Suffix and Meta"));

    m_addButtons = { addPermission, addParent, addMeta };
    connect(addPermission, &QPushButton::clicked, this, [this] { addNode(LuckPermsNodeDialog::Kind::Permission); });
    connect(addParent, &QPushButton::clicked, this, [this] { addNode(LuckPermsNodeDialog::Kind::Parent); });
    connect(addMeta, &QPushButton::clicked, this, [this] { addNode(LuckPermsNodeDialog::Kind::ChatMeta); });
    connect(m_removePermission, &QPushButton::clicked, this, [this] { removeSelected(m_permissionTree); });
    connect(m_removeParent, &QPushButton::clicked, this, [this] { removeSelected(m_parentTree); });
    connect(m_removeMeta, &QPushButton::clicked, this, [this] { removeSelected(m_metaTree); });
    connect(m_togglePermission, &QPushButton::clicked, this, &LuckPermsHolderEditor::toggleSelected);
    connect(m_permissionFilter, &QLineEdit::textChanged, this, &LuckPermsHolderEditor::filterPermissions);
    for (auto* tree : { m_permissionTree, m_parentTree, m_metaTree }) {
        connect(tree, &QTreeWidget::itemSelectionChanged, this, &LuckPermsHolderEditor::updateButtons);
    }
    updateButtons();
}

void LuckPermsHolderEditor::setHolder(const QString& holderCommand, const Holder* holder, const QStringList& groups,
                                      const QStringList& knownPermissions)
{
    m_holderCommand = holderCommand;
    m_hasHolder = holder != nullptr;
    m_groups = groups;
    m_knownPermissions = knownPermissions;
    m_parents = holder ? holder->parents() : QList<Node>();
    m_permissions = holder ? holder->permissions() : QList<Node>();
    m_chatMeta = holder ? holder->chatMeta() : QList<Node>();

    // keep the selection over the refreshes
    auto selectedKeys = [](QTreeWidget* tree) {
        QSet<QString> keys;
        for (auto* item : tree->selectedItems()) {
            keys.insert(item->data(0, Qt::UserRole).toString());
        }
        return keys;
    };
    auto select = [](QTreeWidgetItem* item, const QSet<QString>& keys, const QString& key) {
        item->setData(0, Qt::UserRole, key);
        item->setSelected(keys.contains(key));
    };

    const auto permissionKeys = selectedKeys(m_permissionTree);
    m_permissionTree->clear();
    for (int i = 0; i < m_permissions.size(); i++) {
        const auto& node = m_permissions[i];
        auto* item = new QTreeWidgetItem(m_permissionTree, { node.key, node.value ? tr("allowed") : tr("denied"), contextOrGlobal(node), expires(node) });
        item->setForeground(1, node.value ? QColor(0x0c, 0xa3, 0x0c) : QColor(0xd0, 0x3b, 0x3b));
        item->setData(1, Qt::UserRole, i);
        select(item, permissionKeys, node.key + "|" + node.contextText());
    }
    const auto parentKeys = selectedKeys(m_parentTree);
    m_parentTree->clear();
    for (int i = 0; i < m_parents.size(); i++) {
        const auto& node = m_parents[i];
        auto* item = new QTreeWidgetItem(m_parentTree, { node.group(), contextOrGlobal(node), expires(node) });
        item->setData(1, Qt::UserRole, i);
        select(item, parentKeys, node.key + "|" + node.contextText());
    }
    const auto metaKeys = selectedKeys(m_metaTree);
    m_metaTree->clear();
    for (int i = 0; i < m_chatMeta.size(); i++) {
        const auto& node = m_chatMeta[i];
        const bool meta = node.type == "meta";
        auto kind = meta ? tr("Meta") : node.type == "prefix" ? tr("Prefix") : tr("Suffix");
        auto* item = new QTreeWidgetItem(m_metaTree, { meta ? node.metaValue() : node.text(), kind,
                                                       meta ? node.metaKey() : QString::number(node.priority()), contextOrGlobal(node), expires(node) });
        item->setData(1, Qt::UserRole, i);
        select(item, metaKeys, node.key + "|" + node.contextText());
    }
    for (auto* tree : { m_permissionTree, m_parentTree, m_metaTree }) {
        for (int column = 1; column < tree->columnCount(); column++) {
            tree->resizeColumnToContents(column);
        }
    }
    m_tabs->setTabText(0, tr("Permissions (%1)").arg(m_permissions.size()));
    m_tabs->setTabText(1, tr("Parent Groups (%1)").arg(m_parents.size()));
    m_tabs->setTabText(2, tr("Prefix, Suffix and Meta (%1)").arg(m_chatMeta.size()));
    filterPermissions();
    updateButtons();
}

void LuckPermsHolderEditor::setLive(bool live)
{
    m_live = live;
    updateButtons();
}

void LuckPermsHolderEditor::updateButtons()
{
    const bool editable = m_live && m_hasHolder;
    for (auto* button : m_addButtons) {
        button->setEnabled(editable);
    }
    m_removePermission->setEnabled(editable && !m_permissionTree->selectedItems().isEmpty());
    m_removeParent->setEnabled(editable && !m_parentTree->selectedItems().isEmpty());
    m_removeMeta->setEnabled(editable && !m_metaTree->selectedItems().isEmpty());
    bool permanent = !m_permissionTree->selectedItems().isEmpty();
    for (auto* item : m_permissionTree->selectedItems()) {
        permanent &= !m_permissions.value(item->data(1, Qt::UserRole).toInt()).isTemporary();
    }
    m_togglePermission->setEnabled(editable && permanent);
}

void LuckPermsHolderEditor::filterPermissions()
{
    const auto filter = m_permissionFilter->text().trimmed();
    for (int i = 0; i < m_permissionTree->topLevelItemCount(); i++) {
        auto* item = m_permissionTree->topLevelItem(i);
        item->setHidden(!filter.isEmpty() && !item->text(0).contains(filter, Qt::CaseInsensitive));
    }
}

void LuckPermsHolderEditor::addNode(LuckPermsNodeDialog::Kind kind)
{
    auto groups = m_groups;
    if (m_holderCommand.startsWith("group ")) {
        groups.removeAll(m_holderCommand.mid(6));
    }
    for (const auto& parent : m_parents) {
        if (parent.context.isEmpty() && !parent.isTemporary()) {
            groups.removeAll(parent.group());
        }
    }
    LuckPermsNodeDialog dialog(kind, groups, m_knownPermissions, this);
    if (dialog.exec() == QDialog::Accepted) {
        m_runner({ m_holderCommand + " " + dialog.command() });
    }
}

QString LuckPermsHolderEditor::removeCommand(const Node& node)
{
    const bool temporary = node.isTemporary();
    QStringList parts;
    if (node.type == "inheritance") {
        parts << "parent" << (temporary ? "removetemp" : "remove") << argument(node.group());
    } else if (node.type == "prefix" || node.type == "suffix") {
        parts << "meta" << QString(temporary ? "removetemp%1" : "remove%1").arg(node.type) << QString::number(node.priority()) << argument(node.text());
    } else if (node.type == "meta") {
        parts << "meta" << (temporary ? "unsettemp" : "unset") << argument(node.metaKey());
    } else {
        parts << "permission" << (temporary ? "unsettemp" : "unset") << argument(node.key);
    }
    parts << node.contextArguments();
    return parts.join(' ');
}

void LuckPermsHolderEditor::removeSelected(QTreeWidget* tree)
{
    const auto& nodes = tree == m_permissionTree ? m_permissions : tree == m_parentTree ? m_parents : m_chatMeta;
    QStringList commands;
    for (auto* item : tree->selectedItems()) {
        const int index = item->data(1, Qt::UserRole).toInt();
        if (index >= 0 && index < nodes.size()) {
            commands << m_holderCommand + " " + removeCommand(nodes[index]);
        }
    }
    if (!commands.isEmpty()) {
        m_runner(commands);
    }
}

void LuckPermsHolderEditor::toggleSelected()
{
    QStringList commands;
    for (auto* item : m_permissionTree->selectedItems()) {
        const int index = item->data(1, Qt::UserRole).toInt();
        if (index < 0 || index >= m_permissions.size() || m_permissions[index].isTemporary()) {
            continue;
        }
        const auto& node = m_permissions[index];
        QStringList parts{ m_holderCommand, "permission", "set", argument(node.key), node.value ? "false" : "true" };
        parts << node.contextArguments();
        commands << parts.join(' ');
    }
    if (!commands.isEmpty()) {
        m_runner(commands);
    }
}

// --- the page -------------------------------------------------------------------------------------------------------------

LuckPermsPage::LuckPermsPage(ServerInstance* instance, QWidget* parent)
    : QWidget(parent), m_instance(instance), m_manager(instance->luckPerms())
{
    auto* layout = new QVBoxLayout(this);
    auto* statusRow = new QHBoxLayout();
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    statusRow->addWidget(m_status, 1);
    m_refresh = new QPushButton(tr("&Refresh"), this);
    statusRow->addWidget(m_refresh);
    layout->addLayout(statusRow);
    m_replies = new QLabel(this);
    m_replies->setWordWrap(true);
    m_replies->setForegroundRole(QPalette::PlaceholderText);
    m_replies->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_replies->hide();
    layout->addWidget(m_replies);

    auto* tabs = new QTabWidget(this);
    tabs->addTab(createGroupsTab(), tr("Groups"));
    tabs->addTab(createUsersTab(), tr("Users"));
    tabs->addTab(createTracksTab(), tr("Tracks"));
    layout->addWidget(tabs, 1);

    connect(m_refresh, &QPushButton::clicked, m_manager, &Manager::refresh);
    connect(m_manager, &Manager::changed, this, &LuckPermsPage::refresh);
    connect(m_manager, &Manager::repliesChanged, this, [this] {
        auto replies = m_manager->replies();
        while (replies.size() > 6) {
            replies.removeFirst();
        }
        m_replies->setText(replies.join('\n'));
        m_replies->setVisible(!replies.isEmpty());
    });
    refresh();
}

LuckPermsPage::~LuckPermsPage()
{
    // the window may close without switching pages first
    if (isOpened) {
        m_manager->watch(false);
    }
}

bool LuckPermsPage::shouldDisplay() const
{
    return m_manager->isInstalled();
}

void LuckPermsPage::openedImpl()
{
    m_manager->watch(true);
    refresh();
}

void LuckPermsPage::closedImpl()
{
    m_manager->watch(false);
}

QWidget* LuckPermsPage::createGroupsTab()
{
    auto* splitter = new QSplitter(this);

    auto* left = new QWidget(splitter);
    auto* leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    m_groupList = new QListWidget(left);
    leftLayout->addWidget(m_groupList, 1);
    auto* groupButtons = new QHBoxLayout();
    m_newGroup = new QPushButton(tr("New..."), left);
    m_deleteGroup = new QPushButton(tr("Delete"), left);
    groupButtons->addWidget(m_newGroup);
    groupButtons->addWidget(m_deleteGroup);
    leftLayout->addLayout(groupButtons);

    auto* right = new QWidget(splitter);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    m_groupTitle = new QLabel(right);
    QFont titleFont = m_groupTitle->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.2);
    m_groupTitle->setFont(titleFont);
    rightLayout->addWidget(m_groupTitle);
    auto* form = new QFormLayout();
    auto* nameRow = new QHBoxLayout();
    m_displayName = new QLineEdit(right);
    m_displayName->setPlaceholderText(tr("the group name"));
    m_setDisplayName = new QPushButton(tr("Set"), right);
    nameRow->addWidget(m_displayName, 1);
    nameRow->addWidget(m_setDisplayName);
    form->addRow(tr("Display name:"), nameRow);
    auto* weightRow = new QHBoxLayout();
    m_weight = new QSpinBox(right);
    m_weight->setRange(0, 1000000);
    m_weight->setToolTip(tr("Groups with more weight win when their permissions or prefixes disagree"));
    m_setWeight = new QPushButton(tr("Set"), right);
    weightRow->addWidget(m_weight);
    weightRow->addWidget(m_setWeight);
    weightRow->addStretch(1);
    form->addRow(tr("Weight:"), weightRow);
    rightLayout->addLayout(form);
    m_groupEditor = new LuckPermsHolderEditor([this](const QStringList& commands) { run(commands); }, right);
    rightLayout->addWidget(m_groupEditor, 1);
    splitter->setStretchFactor(1, 3);

    connect(m_groupList, &QListWidget::currentRowChanged, this, &LuckPermsPage::showGroup);
    connect(m_newGroup, &QPushButton::clicked, this, [this] {
        bool ok = false;
        auto name = QInputDialog::getText(this, tr("New Group"), tr("Name (lowercase letters, digits, _ and -):"), QLineEdit::Normal, {}, &ok)
                        .trimmed()
                        .toLower();
        if (!ok || name.isEmpty()) {
            return;
        }
        if (!s_name.match(name).hasMatch()) {
            CustomMessageBox::selectable(this, tr("New Group"), tr("\"%1\" can't be a group name.").arg(name), QMessageBox::Warning)->exec();
            return;
        }
        run({ "creategroup " + name });
    });
    connect(m_deleteGroup, &QPushButton::clicked, this, [this] {
        const auto group = selectedGroup();
        if (group.isEmpty()) {
            return;
        }
        auto answer = CustomMessageBox::selectable(this, tr("Delete Group"), tr("Delete the group %1? Its members lose what it gave them.").arg(group),
                                                   QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                          ->exec();
        if (answer == QMessageBox::Yes) {
            run({ "deletegroup " + group });
        }
    });
    connect(m_setDisplayName, &QPushButton::clicked, this, [this] {
        const auto group = selectedGroup();
        const auto* data = m_manager->data() ? m_manager->data()->group(group) : nullptr;
        if (!data) {
            return;
        }
        const auto name = m_displayName->text().trimmed();
        if (name.isEmpty()) {
            // removing the display name node shows the group name again
            if (!data->displayName().isEmpty()) {
                run({ QString("group %1 permission unset %2").arg(group, argument("displayname." + data->displayName())) });
            }
            return;
        }
        run({ QString("group %1 setdisplayname %2").arg(group, argument(name)) });
    });
    connect(m_setWeight, &QPushButton::clicked, this, [this] {
        const auto group = selectedGroup();
        if (!group.isEmpty()) {
            run({ QString("group %1 setweight %2").arg(group).arg(m_weight->value()) });
        }
    });
    return splitter;
}

QWidget* LuckPermsPage::createUsersTab()
{
    auto* splitter = new QSplitter(this);

    auto* left = new QWidget(splitter);
    auto* leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    m_userFilter = new QLineEdit(left);
    m_userFilter->setPlaceholderText(tr("Search players"));
    m_userFilter->setClearButtonEnabled(true);
    leftLayout->addWidget(m_userFilter);
    m_userList = new QListWidget(left);
    leftLayout->addWidget(m_userList, 1);
    auto* hint = new QLabel(tr("Players show up here once they joined the server."), left);
    hint->setWordWrap(true);
    hint->setForegroundRole(QPalette::PlaceholderText);
    leftLayout->addWidget(hint);

    auto* right = new QWidget(splitter);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    m_userTitle = new QLabel(right);
    m_userTitle->setWordWrap(true);
    m_userTitle->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rightLayout->addWidget(m_userTitle);
    auto* trackRow = new QHBoxLayout();
    trackRow->addWidget(new QLabel(tr("Track:"), right));
    m_userTrack = new QComboBox(right);
    trackRow->addWidget(m_userTrack, 1);
    m_promote = new QPushButton(tr("Promote"), right);
    m_demote = new QPushButton(tr("Demote"), right);
    trackRow->addWidget(m_promote);
    trackRow->addWidget(m_demote);
    rightLayout->addLayout(trackRow);
    m_userEditor = new LuckPermsHolderEditor([this](const QStringList& commands) { run(commands); }, right);
    rightLayout->addWidget(m_userEditor, 1);
    splitter->setStretchFactor(1, 3);

    connect(m_userFilter, &QLineEdit::textChanged, this, &LuckPermsPage::fillUsers);
    connect(m_userList, &QListWidget::currentRowChanged, this, &LuckPermsPage::showUser);
    auto trackCommand = [this](const QString& action) {
        const auto* data = m_manager->data() ? m_manager->data()->user(selectedUser()) : nullptr;
        if (data && !m_userTrack->currentText().isEmpty()) {
            run({ QString("user %1 %2 %3").arg(argument(data->identifier()), action, m_userTrack->currentText()) });
        }
    };
    connect(m_promote, &QPushButton::clicked, this, [trackCommand] { trackCommand("promote"); });
    connect(m_demote, &QPushButton::clicked, this, [trackCommand] { trackCommand("demote"); });
    return splitter;
}

QWidget* LuckPermsPage::createTracksTab()
{
    auto* splitter = new QSplitter(this);

    auto* left = new QWidget(splitter);
    auto* leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    m_trackList = new QListWidget(left);
    leftLayout->addWidget(m_trackList, 1);
    auto* trackButtons = new QHBoxLayout();
    m_newTrack = new QPushButton(tr("New..."), left);
    m_deleteTrack = new QPushButton(tr("Delete"), left);
    trackButtons->addWidget(m_newTrack);
    trackButtons->addWidget(m_deleteTrack);
    leftLayout->addLayout(trackButtons);

    auto* right = new QWidget(splitter);
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    auto* explanation = new QLabel(tr("Players are promoted from one group of a track to the next, from top to bottom."), right);
    explanation->setWordWrap(true);
    rightLayout->addWidget(explanation);
    m_trackGroups = new QListWidget(right);
    m_addTrackGroup = new QPushButton(tr("Add..."), right);
    m_removeTrackGroup = new QPushButton(tr("Remove"), right);
    m_moveUp = new QPushButton(tr("Move Up"), right);
    m_moveDown = new QPushButton(tr("Move Down"), right);
    rightLayout->addWidget(withButtons(m_trackGroups, { m_addTrackGroup, m_removeTrackGroup, m_moveUp, m_moveDown }, right), 1);
    splitter->setStretchFactor(1, 3);

    connect(m_trackList, &QListWidget::currentRowChanged, this, &LuckPermsPage::showTrack);
    connect(m_trackGroups, &QListWidget::currentRowChanged, this, &LuckPermsPage::showTrack);
    connect(m_newTrack, &QPushButton::clicked, this, [this] {
        bool ok = false;
        auto name = QInputDialog::getText(this, tr("New Track"), tr("Name (lowercase letters, digits, _ and -):"), QLineEdit::Normal, {}, &ok)
                        .trimmed()
                        .toLower();
        if (ok && !name.isEmpty()) {
            if (!s_name.match(name).hasMatch()) {
                CustomMessageBox::selectable(this, tr("New Track"), tr("\"%1\" can't be a track name.").arg(name), QMessageBox::Warning)->exec();
                return;
            }
            run({ "createtrack " + name });
        }
    });
    connect(m_deleteTrack, &QPushButton::clicked, this, [this] {
        const auto track = selectedTrack();
        if (track.isEmpty()) {
            return;
        }
        auto answer = CustomMessageBox::selectable(this, tr("Delete Track"), tr("Delete the track %1? The groups stay.").arg(track),
                                                   QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                          ->exec();
        if (answer == QMessageBox::Yes) {
            run({ "deletetrack " + track });
        }
    });
    connect(m_addTrackGroup, &QPushButton::clicked, this, [this] {
        const auto* track = m_manager->data() ? m_manager->data()->track(selectedTrack()) : nullptr;
        if (!track) {
            return;
        }
        QStringList choices;
        for (const auto& group : groupNames()) {
            if (!track->groups.contains(group)) {
                choices << group;
            }
        }
        if (choices.isEmpty()) {
            CustomMessageBox::selectable(this, tr("Add Group"), tr("All groups are on this track already."), QMessageBox::Information)->exec();
            return;
        }
        bool ok = false;
        auto group = QInputDialog::getItem(this, tr("Add Group"), tr("Group to add at the end of %1:").arg(track->name), choices, 0, false, &ok);
        if (ok) {
            run({ QString("track %1 append %2").arg(track->name, group) });
        }
    });
    connect(m_removeTrackGroup, &QPushButton::clicked, this, [this] {
        auto* item = m_trackGroups->currentItem();
        if (item) {
            run({ QString("track %1 remove %2").arg(selectedTrack(), item->text()) });
        }
    });
    auto move = [this](int by) {
        const int row = m_trackGroups->currentRow();
        const int target = row + by;
        if (row < 0 || target < 0 || target >= m_trackGroups->count()) {
            return;
        }
        const auto group = m_trackGroups->item(row)->text();
        // the positions of "track insert" start at 1
        run({ QString("track %1 remove %2").arg(selectedTrack(), group), QString("track %1 insert %2 %3").arg(selectedTrack(), group).arg(target + 1) });
        m_trackGroups->setCurrentRow(target);
    };
    connect(m_moveUp, &QPushButton::clicked, this, [move] { move(-1); });
    connect(m_moveDown, &QPushButton::clicked, this, [move] { move(1); });
    return splitter;
}

void LuckPermsPage::run(const QStringList& commands)
{
    if (!m_manager->run(commands)) {
        CustomMessageBox::selectable(this, tr("LuckPerms"), tr("Start the server to change permissions."), QMessageBox::Information)->exec();
        return;
    }
    updateStatus();
}

void LuckPermsPage::updateStatus()
{
    const auto& data = m_manager->data();
    QString text;
    if (!m_manager->isLive()) {
        text = data ? tr("The server is stopped. This is what LuckPerms had on %1; start the server to change it.")
                          .arg(QLocale().toString(m_manager->updated(), QLocale::ShortFormat))
                    : tr("Start the server to see the groups, users and tracks of LuckPerms.");
    } else if (m_manager->isRefreshing() && !data) {
        text = tr("Asking LuckPerms for its data...");
    } else if (data) {
        text = tr("Updated %1. Updates every 30 seconds while this page is open, and right after changes.")
                   .arg(QLocale().toString(m_manager->updated().time(), QLocale::ShortFormat));
    } else {
        text = tr("Waiting for LuckPerms...");
    }
    if (!m_manager->error().isEmpty()) {
        text += "\n" + m_manager->error();
    }
    m_status->setText(text);
    m_refresh->setEnabled(m_manager->isLive() && !m_manager->isRefreshing());

    const bool live = m_manager->isLive();
    m_newGroup->setEnabled(live);
    m_deleteGroup->setEnabled(live && !selectedGroup().isEmpty() && selectedGroup() != "default");
    m_setDisplayName->setEnabled(live && !selectedGroup().isEmpty());
    m_setWeight->setEnabled(live && !selectedGroup().isEmpty());
    m_groupEditor->setLive(live);
    m_userEditor->setLive(live);
    m_promote->setEnabled(live && !selectedUser().isEmpty() && m_userTrack->count() > 0);
    m_demote->setEnabled(m_promote->isEnabled());
    m_newTrack->setEnabled(live);
    m_deleteTrack->setEnabled(live && !selectedTrack().isEmpty());
    const bool trackSelected = live && !selectedTrack().isEmpty();
    m_addTrackGroup->setEnabled(trackSelected);
    m_removeTrackGroup->setEnabled(trackSelected && m_trackGroups->currentRow() >= 0);
    m_moveUp->setEnabled(trackSelected && m_trackGroups->currentRow() > 0);
    m_moveDown->setEnabled(trackSelected && m_trackGroups->currentRow() >= 0 && m_trackGroups->currentRow() < m_trackGroups->count() - 1);
}

QString LuckPermsPage::selectedGroup() const
{
    auto* item = m_groupList->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

QString LuckPermsPage::selectedUser() const
{
    auto* item = m_userList->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

QString LuckPermsPage::selectedTrack() const
{
    auto* item = m_trackList->currentItem();
    return item ? item->text() : QString();
}

QStringList LuckPermsPage::groupNames() const
{
    QStringList names;
    if (m_manager->data()) {
        for (const auto& group : m_manager->data()->groups) {
            names << group.name;
        }
    }
    return names;
}

QStringList LuckPermsPage::knownPermissions() const
{
    QSet<QString> permissions;
    if (m_manager->data()) {
        for (const auto& group : m_manager->data()->groups) {
            for (const auto& node : group.permissions()) {
                permissions.insert(node.key);
            }
        }
        for (const auto& user : m_manager->data()->users) {
            for (const auto& node : user.permissions()) {
                permissions.insert(node.key);
            }
        }
    }
    auto list = permissions.values();
    list.sort();
    return list;
}

void LuckPermsPage::refresh()
{
    fillGroups();
    fillUsers();
    fillTracks();
    updateStatus();
}

void LuckPermsPage::fillGroups()
{
    const auto selected = selectedGroup();
    QSignalBlocker blocker(m_groupList);
    m_groupList->clear();
    if (m_manager->data()) {
        for (const auto& group : m_manager->data()->groups) {
            auto name = group.displayName().isEmpty() ? group.name : QString("%1 (%2)").arg(group.name, group.displayName());
            auto* item = new QListWidgetItem(tr("%1 · weight %2").arg(name).arg(group.weight()), m_groupList);
            item->setData(Qt::UserRole, group.name);
            if (group.name == selected) {
                m_groupList->setCurrentItem(item);
            }
        }
    }
    if (!m_groupList->currentItem() && m_groupList->count() > 0) {
        m_groupList->setCurrentRow(0);
    }
    showGroup();
}

void LuckPermsPage::showGroup()
{
    const auto* group = m_manager->data() ? m_manager->data()->group(selectedGroup()) : nullptr;
    if (!group) {
        m_groupTitle->setText(m_manager->data() ? tr("No group selected") : QString());
        m_groupEditor->setHolder({}, nullptr, {}, {});
        updateStatus();
        return;
    }
    m_groupTitle->setText(group->name);
    if (!m_displayName->hasFocus()) {
        m_displayName->setText(group->displayName());
    }
    if (!m_weight->hasFocus()) {
        m_weight->setValue(group->weight());
    }
    m_groupEditor->setHolder("group " + group->name, group, groupNames(), knownPermissions());
    updateStatus();
}

void LuckPermsPage::fillUsers()
{
    const auto selected = selectedUser();
    const auto filter = m_userFilter->text().trimmed();
    QSignalBlocker blocker(m_userList);
    m_userList->clear();
    if (m_manager->data()) {
        for (const auto& user : m_manager->data()->users) {
            if (!filter.isEmpty() && !user.identifier().contains(filter, Qt::CaseInsensitive) && !user.uuid.contains(filter, Qt::CaseInsensitive)) {
                continue;
            }
            auto* item = new QListWidgetItem(user.identifier(), m_userList);
            item->setData(Qt::UserRole, user.uuid);
            item->setToolTip(user.uuid);
            if (user.uuid == selected) {
                m_userList->setCurrentItem(item);
            }
        }
    }
    if (!m_userList->currentItem() && m_userList->count() > 0) {
        m_userList->setCurrentRow(0);
    }
    showUser();
}

void LuckPermsPage::showUser()
{
    const auto* user = m_manager->data() ? m_manager->data()->user(selectedUser()) : nullptr;
    const auto track = m_userTrack->currentText();
    {
        QSignalBlocker blocker(m_userTrack);
        m_userTrack->clear();
        if (m_manager->data()) {
            for (const auto& entry : m_manager->data()->tracks) {
                m_userTrack->addItem(entry.name);
            }
        }
        m_userTrack->setCurrentText(track);
    }
    if (!user) {
        m_userTitle->setText(m_manager->data() ? tr("No player selected") : QString());
        m_userEditor->setHolder({}, nullptr, {}, {});
        updateStatus();
        return;
    }
    QStringList parents;
    for (const auto& parent : user->parents()) {
        parents << parent.group();
    }
    m_userTitle->setText(tr("<b>%1</b><br>%2<br>Primary group: %3")
                             .arg(user->identifier().toHtmlEscaped(), user->uuid,
                                  (user->primaryGroup.isEmpty() ? parents.value(0, "default") : user->primaryGroup).toHtmlEscaped()));
    m_userEditor->setHolder("user " + argument(user->identifier()), user, groupNames(), knownPermissions());
    updateStatus();
}

void LuckPermsPage::fillTracks()
{
    const auto selected = selectedTrack();
    QSignalBlocker blocker(m_trackList);
    m_trackList->clear();
    if (m_manager->data()) {
        for (const auto& track : m_manager->data()->tracks) {
            auto* item = new QListWidgetItem(track.name, m_trackList);
            if (track.name == selected) {
                m_trackList->setCurrentItem(item);
            }
        }
    }
    if (!m_trackList->currentItem() && m_trackList->count() > 0) {
        m_trackList->setCurrentRow(0);
    }
    const int row = m_trackGroups->currentRow();
    {
        QSignalBlocker groupsBlocker(m_trackGroups);
        m_trackGroups->clear();
        const auto* track = m_manager->data() ? m_manager->data()->track(selectedTrack()) : nullptr;
        if (track) {
            m_trackGroups->addItems(track->groups);
            m_trackGroups->setCurrentRow(qMin(row, m_trackGroups->count() - 1));
        }
    }
    updateStatus();
}

void LuckPermsPage::showTrack()
{
    // a different track was chosen: show its groups
    if (sender() == m_trackList) {
        QSignalBlocker groupsBlocker(m_trackGroups);
        m_trackGroups->clear();
        const auto* track = m_manager->data() ? m_manager->data()->track(selectedTrack()) : nullptr;
        if (track) {
            m_trackGroups->addItems(track->groups);
        }
    }
    updateStatus();
}
