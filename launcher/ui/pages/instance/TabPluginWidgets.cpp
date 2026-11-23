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

#include "TabPluginWidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include "server/LuckPerms.h"
#include "server/ServerInstance.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/pages/instance/TabPluginTextEditor.h"

namespace TabPluginUi {

// --- context -------------------------------------------------------------------------------------------------------------

Context::Context(ServerInstance* instance, QObject* parent) : QObject(parent), m_instance(instance), m_manager(instance->tabPlugin()) {}

bool Context::run(const QStringList& commands, QWidget* parent)
{
    if (m_manager->run(commands)) {
        return true;
    }
    CustomMessageBox::selectable(parent, tr("TAB"), tr("Start the server to use this. TAB's commands only work while it runs."),
                                 QMessageBox::Information)
        ->exec();
    return false;
}

QString Context::animationFrame(const QString& name)
{
    auto root = m_files.root(File::Animations);
    auto animation = root ? root->get(name) : nullptr;
    if (!animation || !animation->isMap()) {
        return {};
    }
    auto texts = animation->get("texts");
    const auto frames = texts ? texts->strings() : QStringList();
    return frames.isEmpty() ? QString("") : frames.first();
}

QString Context::previewHtml(const QString& text)
{
    return Server::TabPlugin::toHtml(Server::TabPlugin::withAnimations(text, [this](const QString& name) { return animationFrame(name); }));
}

QStringList Context::animationNames()
{
    auto root = m_files.root(File::Animations);
    return root ? root->keys() : QStringList();
}

QStringList Context::conditionNames()
{
    auto root = m_files.root(File::Config);
    auto conditions = root ? root->get("conditions") : nullptr;
    return conditions && conditions->isMap() ? conditions->keys() : QStringList();
}

QStringList Context::onlinePlayers() const
{
    return m_instance->onlinePlayers();
}

QStringList Context::groupSuggestions()
{
    QStringList groups;
    if (auto* luckPerms = m_instance->luckPerms(); luckPerms && luckPerms->data()) {
        for (const auto& group : luckPerms->data()->groups) {
            groups << group.name;
        }
    }
    for (const auto& holder : Server::TabPlugin::holders(m_files.root(File::Groups))) {
        if (!groups.contains(holder)) {
            groups << holder;
        }
    }
    if (!groups.contains("_DEFAULT_")) {
        groups << "_DEFAULT_";
    }
    return groups;
}

// --- previews ------------------------------------------------------------------------------------------------------------

Preview::Preview(Context* context, QWidget* parent) : QLabel(parent), m_context(context)
{
    setTextFormat(Qt::RichText);
    setStyleSheet("QLabel { background-color: #1d1d20; padding: 6px; border-radius: 3px; }");
    setTextInteractionFlags(Qt::TextSelectableByMouse);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    setToolTip(tr("How it looks in Minecraft. Placeholders are shown the way they are written."));
}

void Preview::showText(const QString& text)
{
    setText(QString("<span style=\"white-space:pre\">%1</span>").arg(text.isEmpty() ? QString("&nbsp;") : m_context->previewHtml(text)));
}

void Preview::showLines(const QStringList& lines, bool centered)
{
    QStringList html;
    for (const auto& line : lines) {
        html << (line.isEmpty() ? QString("&nbsp;") : m_context->previewHtml(line));
    }
    if (html.isEmpty()) {
        html << "&nbsp;";
    }
    setText(QString("<div align=\"%1\" style=\"white-space:pre\">%2</div>").arg(centered ? "center" : "left", html.join("<br>")));
}

void Preview::showScoreboard(const QString& title, const QStringList& lines)
{
    constexpr int maxLines = 15;
    QString html = "<table cellspacing=\"0\" cellpadding=\"1\" style=\"white-space:pre\">";
    html += QString("<tr><td colspan=\"2\" align=\"center\">%1</td></tr>")
                .arg(title.isEmpty() ? QString("&nbsp;") : m_context->previewHtml(title));
    for (int i = 0; i < qMin(maxLines, static_cast<int>(lines.size())); i++) {
        auto line = lines[i];
        if (line.startsWith("Long|")) {
            line = line.mid(5);
        }
        // "text||number format||score": the number format replaced the red score in 1.20.3
        const auto parts = line.split("||");
        const auto left = parts.value(0);
        auto right = parts.value(1);
        QString rightHtml;
        if (!right.isEmpty()) {
            rightHtml = m_context->previewHtml(right);
        } else if (!parts.value(2).isEmpty()) {
            rightHtml = QString("<span style=\"color:#ff5555\">%1</span>").arg(parts.value(2).toHtmlEscaped());
        }
        html += QString("<tr><td>%1</td><td align=\"right\">&nbsp;&nbsp;%2</td></tr>")
                    .arg(left.isEmpty() ? QString("&nbsp;") : m_context->previewHtml(left), rightHtml);
    }
    if (lines.size() > maxLines) {
        html +=
            QString("<tr><td colspan=\"2\"><span style=\"color:#888888\">%1</span></td></tr>")
                .arg(tr("+%n more line(s), which Minecraft doesn't show", "", static_cast<int>(lines.size()) - maxLines).toHtmlEscaped());
    }
    setText(html + "</table>");
}

// --- lines ---------------------------------------------------------------------------------------------------------------

LinesEdit::LinesEdit(QWidget* parent) : QPlainTextEdit(parent)
{
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTabChangesFocus(true);
    setMinimumHeight(fontMetrics().lineSpacing() * 5 + 12);
    connect(this, &QPlainTextEdit::textChanged, this, [this] {
        if (!m_setting) {
            emit edited();
        }
    });
}

QStringList LinesEdit::lines() const
{
    const auto text = toPlainText();
    return text.isEmpty() ? QStringList() : text.split('\n');
}

void LinesEdit::setLines(const QStringList& lines)
{
    if (lines == this->lines()) {
        return;
    }
    m_setting = true;
    setPlainText(lines.join('\n'));
    m_setting = false;
}

// --- forms ---------------------------------------------------------------------------------------------------------------

Form::Form(Context* context, Root root, QObject* parent) : QObject(parent), m_context(context), m_root(std::move(root)) {}

void Form::load()
{
    m_loading = true;
    for (const auto& loader : m_loaders) {
        loader();
    }
    m_loading = false;
}

Yaml::NodePtr Form::node(const QStringList& path) const
{
    auto root = m_root ? m_root(false) : nullptr;
    return root && (path.isEmpty() || root->isMap()) ? root->at(path) : nullptr;
}

Yaml::NodePtr Form::ensure(const QStringList& path)
{
    auto root = m_root ? m_root(true) : nullptr;
    return root ? root->ensure(path) : nullptr;
}

void Form::remove(const QStringList& path)
{
    auto root = m_root ? m_root(false) : nullptr;
    if (root) {
        root->removeAt(path);
    }
}

QLabel* Form::label(const QString& text, const QString& help)
{
    auto* widget = new QLabel(text + ":");
    widget->setToolTip(help);
    return widget;
}

QCheckBox* Form::addBool(QFormLayout* form, const QString& label, const QStringList& path, bool fallback, const QString& help)
{
    auto* box = new QCheckBox(label);
    box->setToolTip(help);
    form->addRow(box);
    m_loaders << [this, box, path, fallback] {
        auto value = node(path);
        const auto flag = value ? value->toBool() : std::nullopt;
        box->setChecked(flag.value_or(fallback));
    };
    connect(box, &QCheckBox::toggled, this, [this, path](bool on) {
        if (m_loading) {
            return;
        }
        if (auto value = ensure(path)) {
            value->setBool(on);
            edited();
        }
    });
    return box;
}

QLineEdit* Form::addText(QFormLayout* form,
                         const QString& label,
                         const QStringList& path,
                         const QString& fallback,
                         const QString& help,
                         int flags)
{
    auto* edit = new QLineEdit();
    edit->setToolTip(help);
    if (flags & Password) {
        edit->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    }
    if (flags & RemoveWhenEmpty) {
        edit->setPlaceholderText(fallback);
    }
    if (flags & (WithPreview | Formatted)) {
        auto* row = new QWidget();
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addWidget(edit, 1);
        rowLayout->addWidget(formatButton(m_context, edit, label, row));
        form->addRow(this->label(label, help), row);
    } else {
        form->addRow(this->label(label, help), edit);
    }
    Preview* preview = nullptr;
    if (flags & WithPreview) {
        preview = new Preview(m_context);
        form->addRow(QString(), preview);
    }
    m_loaders << [this, edit, path, fallback, flags, preview] {
        auto value = node(path);
        QString text;
        if (value && !value->isNull()) {
            text = value->isScalar() ? value->text() : value->strings().join(' ');
        } else if (!(flags & RemoveWhenEmpty)) {
            text = fallback;
        }
        if (edit->text() != text) {
            edit->setText(text);
        }
        if (preview) {
            preview->showText(text);
        }
    };
    connect(edit, &QLineEdit::textChanged, this, [this, path, flags, preview](const QString& text) {
        if (preview) {
            preview->showText(text);
        }
        if (m_loading) {
            return;
        }
        if (text.isEmpty() && (flags & RemoveWhenEmpty)) {
            remove(path);
            edited();
            return;
        }
        if (auto value = ensure(path)) {
            value->setText(text);
            edited();
        }
    });
    return edit;
}

QSpinBox* Form::addInt(QFormLayout* form,
                       const QString& label,
                       const QStringList& path,
                       int fallback,
                       int minimum,
                       int maximum,
                       const QString& help,
                       const QString& suffix)
{
    auto* spin = new QSpinBox();
    spin->setRange(minimum, maximum);
    spin->setSuffix(suffix);
    spin->setToolTip(help);
    form->addRow(this->label(label, help), spin);
    m_loaders << [this, spin, path, fallback] {
        auto value = node(path);
        const auto number = value ? value->toInt() : std::nullopt;
        spin->setValue(number ? static_cast<int>(*number) : fallback);
    };
    connect(spin, &QSpinBox::valueChanged, this, [this, path](int number) {
        if (m_loading) {
            return;
        }
        if (auto value = ensure(path)) {
            value->setInt(number);
            edited();
        }
    });
    return spin;
}

QDoubleSpinBox* Form::addDouble(QFormLayout* form,
                                const QString& label,
                                const QStringList& path,
                                double fallback,
                                double minimum,
                                double maximum,
                                const QString& help,
                                const QString& suffix)
{
    auto* spin = new QDoubleSpinBox();
    spin->setRange(minimum, maximum);
    spin->setDecimals(2);
    spin->setSingleStep(0.5);
    spin->setSuffix(suffix);
    spin->setToolTip(help);
    form->addRow(this->label(label, help), spin);
    m_loaders << [this, spin, path, fallback] {
        auto value = node(path);
        const auto number = value ? value->toDouble() : std::nullopt;
        spin->setValue(number.value_or(fallback));
    };
    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, path](double number) {
        if (m_loading) {
            return;
        }
        if (auto value = ensure(path)) {
            if (number == static_cast<double>(static_cast<qint64>(number))) {
                value->setInt(static_cast<qint64>(number));
            } else {
                value->setDouble(number);
            }
            edited();
        }
    });
    return spin;
}

QComboBox* Form::addChoice(QFormLayout* form,
                           const QString& label,
                           const QStringList& path,
                           const QStringList& choices,
                           const QString& fallback,
                           bool editable,
                           const QString& help)
{
    auto* combo = new QComboBox();
    combo->setEditable(editable);
    combo->addItems(choices);
    combo->setToolTip(help);
    form->addRow(this->label(label, help), combo);
    m_loaders << [this, combo, path, fallback] {
        auto value = node(path);
        const auto text = value && value->isScalar() ? value->text() : fallback;
        if (!combo->isEditable() && combo->findText(text) < 0) {
            combo->addItem(text);
        }
        combo->setCurrentText(text);
    };
    connect(combo, &QComboBox::currentTextChanged, this, [this, path](const QString& text) {
        if (m_loading) {
            return;
        }
        if (auto value = ensure(path)) {
            value->setText(text, Yaml::Node::Style::Plain);
            edited();
        }
    });
    return combo;
}

QComboBox* Form::addBoolOrCondition(QFormLayout* form, const QString& label, const QStringList& path, bool fallback, const QString& help)
{
    auto* combo = new QComboBox();
    combo->setEditable(true);
    combo->setToolTip(help);
    form->addRow(this->label(label, help), combo);
    m_loaders << [this, combo, path, fallback] {
        combo->clear();
        combo->addItems({ "true", "false" });
        combo->addItems(m_context->conditionNames());
        auto value = node(path);
        QString text = fallback ? "true" : "false";
        if (value && value->isScalar()) {
            const auto flag = value->toBool();
            text = flag ? (*flag ? "true" : "false") : value->text();
        }
        combo->setCurrentText(text);
    };
    connect(combo, &QComboBox::currentTextChanged, this, [this, path](const QString& text) {
        if (m_loading) {
            return;
        }
        if (auto value = ensure(path)) {
            const auto lower = text.trimmed().toLower();
            if (lower == "true" || lower == "false") {
                value->setBool(lower == "true");
            } else {
                value->setText(text);
            }
            edited();
        }
    });
    return combo;
}

RichTextEdit* Form::addRichLines(QFormLayout* form,
                                 const QString& label,
                                 const QStringList& path,
                                 const QStringList& fallback,
                                 const QString& help,
                                 bool centered,
                                 const std::function<void(const QStringList&)>& changed)
{
    auto* edit = new RichTextEdit(m_context, true);
    edit->setCentered(centered);
    form->addRow(this->label(label, help), edit);
    m_loaders << [this, edit, path, fallback, changed] {
        auto value = node(path);
        const auto lines = value ? value->strings() : fallback;
        edit->setLines(lines);
        if (changed) {
            changed(lines);
        }
    };
    connect(edit, &RichTextEdit::edited, this, [this, edit, path, changed] {
        const auto lines = edit->lines();
        if (changed) {
            changed(lines);
        }
        if (m_loading) {
            return;
        }
        if (auto value = ensure(path)) {
            value->setStrings(lines);
            edited();
        }
    });
    return edit;
}

LinesEdit* Form::addLines(QFormLayout* form,
                          const QString& label,
                          const QStringList& path,
                          const QStringList& fallback,
                          const QString& help,
                          const std::function<void(const QStringList&)>& changed)
{
    auto* edit = new LinesEdit();
    edit->setToolTip(help);
    if (label.isEmpty()) {
        form->addRow(edit);
    } else {
        form->addRow(this->label(label, help), edit);
    }
    m_loaders << [this, edit, path, fallback, changed] {
        auto value = node(path);
        const auto lines = value ? value->strings() : fallback;
        edit->setLines(lines);
        if (changed) {
            changed(lines);
        }
    };
    connect(edit, &LinesEdit::edited, this, [this, edit, path, changed] {
        const auto lines = edit->lines();
        if (changed) {
            changed(lines);
        }
        if (m_loading) {
            return;
        }
        if (auto value = ensure(path)) {
            value->setStrings(lines);
            edited();
        }
    });
    return edit;
}

// --- entries -------------------------------------------------------------------------------------------------------------

EntryList::EntryList(Context* context, Form::Root map, Options options, QWidget* parent)
    : QWidget(parent), m_context(context), m_map(std::move(map)), m_options(std::move(options))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_list = new QListWidget(this);
    layout->addWidget(m_list, 1);
    if (!m_options.hint.isEmpty()) {
        auto* hint = new QLabel(m_options.hint, this);
        hint->setWordWrap(true);
        hint->setForegroundRole(QPalette::PlaceholderText);
        layout->addWidget(hint);
    }
    auto* buttons = new QGridLayout();
    auto* add = new QPushButton(tr("Add..."), this);
    m_rename = new QPushButton(tr("Rename..."), this);
    m_copy = new QPushButton(tr("Copy"), this);
    m_remove = new QPushButton(tr("Remove"), this);
    buttons->addWidget(add, 0, 0);
    buttons->addWidget(m_rename, 0, 1);
    buttons->addWidget(m_copy, 1, 0);
    buttons->addWidget(m_remove, 1, 1);
    if (m_options.ordered) {
        m_up = new QPushButton(tr("Move Up"), this);
        m_down = new QPushButton(tr("Move Down"), this);
        buttons->addWidget(m_up, 2, 0);
        buttons->addWidget(m_down, 2, 1);
        connect(m_up, &QPushButton::clicked, this, [this] { moveCurrent(-1); });
        connect(m_down, &QPushButton::clicked, this, [this] { moveCurrent(1); });
    }
    layout->addLayout(buttons);

    connect(add, &QPushButton::clicked, this, &EntryList::add);
    connect(m_rename, &QPushButton::clicked, this, &EntryList::renameCurrent);
    connect(m_copy, &QPushButton::clicked, this, &EntryList::copyCurrent);
    connect(m_remove, &QPushButton::clicked, this, &EntryList::removeCurrent);
    connect(m_list, &QListWidget::currentRowChanged, this, [this] {
        updateButtons();
        emit currentChanged(current());
    });
    updateButtons();
}

void EntryList::reload()
{
    const auto selected = current();
    QStringList names;
    auto map = m_map(false);
    if (map && map->isMap()) {
        for (const auto& key : map->keys()) {
            if (!m_options.hiddenKeys.contains(key)) {
                names << key;
            }
        }
    }
    {
        QSignalBlocker blocker(m_list);
        m_list->clear();
        for (const auto& name : names) {
            auto* item = new QListWidgetItem(m_options.label ? m_options.label(name) : name, m_list);
            item->setData(Qt::UserRole, name);
        }
        const auto row = names.indexOf(selected);
        m_list->setCurrentRow(row >= 0 ? row : (names.isEmpty() ? -1 : 0));
    }
    updateButtons();
    emit currentChanged(current());
}

QString EntryList::current() const
{
    auto* item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void EntryList::select(const QString& name)
{
    for (int i = 0; i < m_list->count(); i++) {
        if (m_list->item(i)->data(Qt::UserRole).toString() == name) {
            m_list->setCurrentRow(i);
            return;
        }
    }
}

void EntryList::updateButtons()
{
    const int row = m_list->currentRow();
    const bool selected = row >= 0;
    m_rename->setEnabled(selected);
    m_copy->setEnabled(selected);
    m_remove->setEnabled(selected);
    if (m_up) {
        m_up->setEnabled(selected && row > 0);
        m_down->setEnabled(selected && row < m_list->count() - 1);
    }
}

std::optional<QString> EntryList::askName(const QString& title, const QString& current)
{
    auto map = m_map(false);
    QStringList suggestions;
    if (m_options.suggestions && current.isEmpty()) {
        for (const auto& suggestion : m_options.suggestions()) {
            if (!(map && map->contains(suggestion))) {
                suggestions << suggestion;
            }
        }
    }
    bool ok = false;
    QString name;
    if (!suggestions.isEmpty()) {
        name = QInputDialog::getItem(this, title, tr("Name:"), suggestions, 0, true, &ok);
    } else {
        name = QInputDialog::getText(this, title, tr("Name:"), QLineEdit::Normal, current, &ok);
    }
    name = name.trimmed();
    if (!ok || name.isEmpty() || name == current) {
        return std::nullopt;
    }
    if ((map && map->contains(name)) || m_options.hiddenKeys.contains(name)) {
        CustomMessageBox::selectable(this, title, tr("There is already a %1 named \"%2\".").arg(m_options.noun.toLower(), name),
                                     QMessageBox::Warning)
            ->exec();
        return std::nullopt;
    }
    return name;
}

void EntryList::add()
{
    auto name = askName(tr("New %1").arg(m_options.noun), {});
    if (!name) {
        return;
    }
    auto map = m_map(true);
    if (!map) {
        return;
    }
    Yaml::NodePtr value;
    switch (m_options.type) {
        case Yaml::Node::Type::List:
            value = Yaml::Node::makeList();
            break;
        case Yaml::Node::Type::Scalar:
            value = Yaml::Node::makeScalar("");
            break;
        default:
            value = Yaml::Node::makeMap();
    }
    map->insert(-1, *name, value);
    if (m_options.initialize) {
        m_options.initialize(value);
    }
    reload();
    select(*name);
    m_context->markEdited();
}

void EntryList::renameCurrent()
{
    const auto old = current();
    auto map = m_map(false);
    if (old.isEmpty() || !map) {
        return;
    }
    auto name = askName(tr("Rename %1").arg(m_options.noun), old);
    if (!name || !map->rename(old, *name)) {
        return;
    }
    reload();
    select(*name);
    m_context->markEdited();
}

void EntryList::copyCurrent()
{
    const auto old = current();
    auto map = m_map(false);
    auto value = map ? map->get(old) : nullptr;
    if (!value) {
        return;
    }
    auto name = old + "-copy";
    for (int i = 2; map->contains(name); i++) {
        name = QString("%1-copy%2").arg(old).arg(i);
    }
    map->insert(map->indexOf(old) + 1, name, value->clone());
    reload();
    select(name);
    m_context->markEdited();
}

void EntryList::removeCurrent()
{
    const auto old = current();
    auto map = m_map(false);
    if (old.isEmpty() || !map) {
        return;
    }
    const auto answer = CustomMessageBox::selectable(this, tr("Remove %1").arg(m_options.noun),
                                                     tr("Remove the %1 \"%2\"?").arg(m_options.noun.toLower(), old), QMessageBox::Question,
                                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                            ->exec();
    if (answer != QMessageBox::Yes) {
        return;
    }
    const int row = m_list->currentRow();
    map->remove(old);
    reload();
    m_list->setCurrentRow(qMin(row, m_list->count() - 1));
    m_context->markEdited();
}

void EntryList::moveCurrent(int by)
{
    const int row = m_list->currentRow();
    const int target = row + by;
    auto map = m_map(false);
    if (!map || row < 0 || target < 0 || target >= m_list->count()) {
        return;
    }
    const auto name = current();
    const auto other = m_list->item(target)->data(Qt::UserRole).toString();
    map->move(map->indexOf(name), map->indexOf(other));
    reload();
    select(name);
    m_context->markEdited();
}

// --- tables --------------------------------------------------------------------------------------------------------------

ChoiceDelegate::ChoiceDelegate(QStringList choices, bool editable, QObject* parent)
    : QStyledItemDelegate(parent), m_choices(std::move(choices)), m_editable(editable)
{}

QWidget* ChoiceDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const
{
    auto* combo = new QComboBox(parent);
    combo->setEditable(m_editable);
    combo->addItems(m_choices);
    return combo;
}

void ChoiceDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    auto* combo = static_cast<QComboBox*>(editor);
    const auto text = index.data(Qt::EditRole).toString();
    if (!combo->isEditable() && combo->findText(text) < 0) {
        combo->addItem(text);
    }
    combo->setCurrentText(text);
}

void ChoiceDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    model->setData(index, static_cast<QComboBox*>(editor)->currentText(), Qt::EditRole);
}

ListTable::ListTable(QList<Column> columns, Split split, Join join, QWidget* parent)
    : QWidget(parent), m_columns(std::move(columns)), m_split(std::move(split)), m_join(std::move(join))
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_table = new QTableWidget(0, m_columns.size(), this);
    QStringList titles;
    for (int i = 0; i < m_columns.size(); i++) {
        titles << m_columns[i].title;
        if (!m_columns[i].choices.isEmpty()) {
            m_table->setItemDelegateForColumn(i, new ChoiceDelegate(m_columns[i].choices, m_columns[i].editable, m_table));
        }
    }
    m_table->setHorizontalHeaderLabels(titles);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setMinimumHeight(150);
    layout->addWidget(m_table, 1);

    m_buttons = new QVBoxLayout();
    auto* add = new QPushButton(tr("Add"), this);
    auto* remove = new QPushButton(tr("Remove"), this);
    auto* up = new QPushButton(tr("Move Up"), this);
    auto* down = new QPushButton(tr("Move Down"), this);
    for (auto* button : { add, remove, up, down }) {
        m_buttons->addWidget(button);
    }
    m_buttons->addStretch(1);
    layout->addLayout(m_buttons);

    connect(m_table, &QTableWidget::itemChanged, this, [this] {
        if (!m_updating) {
            emit edited();
        }
    });
    connect(add, &QPushButton::clicked, this, [this] {
        QStringList cells;
        for (const auto& column : m_columns) {
            cells << column.fallback;
        }
        m_updating = true;
        addRow(cells);
        m_updating = false;
        emit edited();
        const int row = m_table->rowCount() - 1;
        m_table->setCurrentCell(row, 0);
        m_table->editItem(m_table->item(row, m_columns.size() > 1 && !m_columns[0].choices.isEmpty() ? 1 : 0));
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        QList<int> rows;
        for (const auto& index : m_table->selectionModel()->selectedRows()) {
            rows << index.row();
        }
        if (rows.isEmpty() && m_table->currentRow() >= 0) {
            rows << m_table->currentRow();
        }
        std::sort(rows.begin(), rows.end(), std::greater<>());
        for (const int row : rows) {
            m_table->removeRow(row);
        }
        if (!rows.isEmpty()) {
            emit edited();
        }
    });
    connect(up, &QPushButton::clicked, this, [this] { moveRow(-1); });
    connect(down, &QPushButton::clicked, this, [this] { moveRow(1); });
}

void ListTable::setStretchColumn(int column)
{
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::Stretch);
}

void ListTable::addFormatButton(Context* context, int column, const QString& title)
{
    auto* button = new QPushButton(tr("Colors..."), this);
    button->setToolTip(tr("Edits the text of the selected row with colors and styles instead of codes"));
    m_buttons->insertWidget(m_buttons->count() - 1, button);
    connect(button, &QPushButton::clicked, this, [this, context, column, title] { formatTableCell(context, m_table, column, title); });
}

void ListTable::addRow(const QStringList& cells)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);
    for (int column = 0; column < m_columns.size(); column++) {
        m_table->setItem(row, column, new QTableWidgetItem(cells.value(column)));
    }
}

void ListTable::setStrings(const QStringList& strings)
{
    if (strings == this->strings()) {
        return;
    }
    m_updating = true;
    m_table->setRowCount(0);
    for (const auto& text : strings) {
        addRow(m_split(text));
    }
    m_updating = false;
    m_table->resizeColumnsToContents();
}

QStringList ListTable::strings() const
{
    QStringList result;
    for (int row = 0; row < m_table->rowCount(); row++) {
        QStringList cells;
        for (int column = 0; column < m_columns.size(); column++) {
            auto* item = m_table->item(row, column);
            cells << (item ? item->text() : QString());
        }
        result << m_join(cells);
    }
    return result;
}

void ListTable::moveRow(int by)
{
    const int row = m_table->currentRow();
    const int target = row + by;
    if (row < 0 || target < 0 || target >= m_table->rowCount()) {
        return;
    }
    m_updating = true;
    for (int column = 0; column < m_columns.size(); column++) {
        auto* a = m_table->takeItem(row, column);
        auto* b = m_table->takeItem(target, column);
        m_table->setItem(row, column, b);
        m_table->setItem(target, column, a);
    }
    m_updating = false;
    m_table->setCurrentCell(target, m_table->currentColumn());
    emit edited();
}

MapTable::MapTable(Context* context, const QString& keyTitle, const QString& valueTitle, bool numbers, QWidget* parent)
    : QWidget(parent), m_context(context), m_numbers(numbers)
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_table = new QTableWidget(0, 2, this);
    m_table->setHorizontalHeaderLabels({ keyTitle, valueTitle });
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->resizeSection(0, 220);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setMinimumHeight(150);
    layout->addWidget(m_table, 1);
    m_buttons = new QVBoxLayout();
    m_add = new QPushButton(tr("Add"), this);
    m_remove = new QPushButton(tr("Remove"), this);
    m_buttons->addWidget(m_add);
    m_buttons->addWidget(m_remove);
    m_buttons->addStretch(1);
    layout->addLayout(m_buttons);

    connect(m_table, &QTableWidget::cellChanged, this, &MapTable::cellChanged);
    connect(m_add, &QPushButton::clicked, this, [this] {
        auto root = m_root ? m_root(true) : nullptr;
        if (!root) {
            return;
        }
        auto key = m_newKey;
        for (int i = 2; root->contains(key) || m_hidden.contains(key); i++) {
            key = QString("%1%2").arg(m_newKey).arg(i);
        }
        bool isNumber = false;
        const auto number = m_newValue.toLongLong(&isNumber);
        auto value = root->child(key);
        if (m_numbers && isNumber) {
            value->setInt(number);
        } else {
            value->setText(m_newValue);
        }
        load();
        for (int row = 0; row < m_table->rowCount(); row++) {
            if (m_table->item(row, 0)->text() == key) {
                m_table->setCurrentCell(row, 0);
                m_table->editItem(m_table->item(row, 0));
            }
        }
        m_context->markEdited();
    });
    connect(m_remove, &QPushButton::clicked, this, [this] {
        auto root = m_root ? m_root(false) : nullptr;
        if (!root) {
            return;
        }
        QStringList keys;
        for (const auto& index : m_table->selectionModel()->selectedRows()) {
            keys << m_table->item(index.row(), 0)->data(Qt::UserRole).toString();
        }
        if (keys.isEmpty() && m_table->currentRow() >= 0) {
            keys << m_table->item(m_table->currentRow(), 0)->data(Qt::UserRole).toString();
        }
        for (const auto& key : keys) {
            root->remove(key);
        }
        load();
        if (!keys.isEmpty()) {
            m_context->markEdited();
        }
    });
}

void MapTable::addFormatButton(const QString& title)
{
    auto* button = new QPushButton(tr("Colors..."), this);
    button->setToolTip(tr("Edits the selected text with colors and styles instead of codes"));
    m_buttons->insertWidget(m_buttons->count() - 1, button);
    connect(button, &QPushButton::clicked, this, [this, title] { formatTableCell(m_context, m_table, 1, title); });
}

void MapTable::setRoot(Form::Root root, QStringList hiddenKeys)
{
    m_root = std::move(root);
    m_hidden = std::move(hiddenKeys);
}

void MapTable::setNewRow(const QString& key, const QString& value)
{
    m_newKey = key;
    m_newValue = value;
}

void MapTable::load()
{
    m_updating = true;
    m_table->setRowCount(0);
    auto root = m_root ? m_root(false) : nullptr;
    if (root && root->isMap()) {
        for (const auto& key : root->keys()) {
            if (m_hidden.contains(key)) {
                continue;
            }
            auto value = root->get(key);
            const int row = m_table->rowCount();
            m_table->insertRow(row);
            auto* keyItem = new QTableWidgetItem(key);
            keyItem->setData(Qt::UserRole, key);
            m_table->setItem(row, 0, keyItem);
            m_table->setItem(row, 1, new QTableWidgetItem(value->isScalar() ? value->text() : value->strings().join(", ")));
        }
    }
    m_updating = false;
    m_remove->setEnabled(m_table->rowCount() > 0);
}

void MapTable::cellChanged(int row, int column)
{
    if (m_updating) {
        return;
    }
    auto* keyItem = m_table->item(row, 0);
    auto* valueItem = m_table->item(row, 1);
    auto root = m_root ? m_root(true) : nullptr;
    if (!keyItem || !valueItem || !root) {
        return;
    }
    const auto oldKey = keyItem->data(Qt::UserRole).toString();
    if (column == 0) {
        const auto newKey = keyItem->text();
        if (newKey == oldKey) {
            return;
        }
        if (newKey.isEmpty() || root->contains(newKey) || m_hidden.contains(newKey) || !root->rename(oldKey, newKey)) {
            m_updating = true;
            keyItem->setText(oldKey);
            m_updating = false;
            return;
        }
        keyItem->setData(Qt::UserRole, newKey);
    } else {
        auto value = root->child(oldKey);
        bool isNumber = false;
        const auto number = valueItem->text().trimmed().toLongLong(&isNumber);
        if (m_numbers && isNumber) {
            value->setInt(number);
        } else {
            value->setText(valueItem->text());
        }
    }
    m_context->markEdited();
}

// --- small things --------------------------------------------------------------------------------------------------------

QLabel* intro(const QString& text, const QString& wikiPage, QWidget* parent)
{
    auto* label = new QLabel(parent);
    label->setWordWrap(true);
    label->setTextFormat(Qt::RichText);
    label->setOpenExternalLinks(true);
    auto html = text.toHtmlEscaped();
    if (!wikiPage.isEmpty()) {
        html += QString(" <a href=\"https://github.com/NEZNAMY/TAB/wiki/%1\">%2</a>").arg(wikiPage, QObject::tr("More on the TAB wiki"));
    }
    label->setText(html);
    return label;
}

QWidget* scrollable(QWidget* content, QWidget* parent)
{
    auto* scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(content);
    return scroll;
}

}  // namespace TabPluginUi
