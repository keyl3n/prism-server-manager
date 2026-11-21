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

#include "ServerPropertiesPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

#include "FileSystem.h"
#include "server/ServerInstance.h"
#include "server/launch/CheckServerPorts.h"

namespace {
QString humanize(const QString& key)
{
    static const QMap<QString, QString> s_names{
        { "motd", QObject::tr("MOTD") },
        { "pvp", QObject::tr("PvP") },
        { "server-ip", QObject::tr("Server IP") },
        { "server-portv6", QObject::tr("Server port (IPv6)") },
        { "white-list", QObject::tr("Whitelist") },
        { "level-name", QObject::tr("World folder name") },
        { "level-seed", QObject::tr("World seed") },
        { "level-type", QObject::tr("World type") },
        { "enable-rcon", QObject::tr("Enable RCON") },
        { "rcon.port", QObject::tr("RCON port") },
        { "rcon.password", QObject::tr("RCON password") },
        { "broadcast-rcon-to-ops", QObject::tr("Broadcast RCON to ops") },
        { "query.port", QObject::tr("Query port") },
        { "enable-jmx-monitoring", QObject::tr("Enable JMX monitoring") },
        { "max-tick-time", QObject::tr("Max tick time (ms)") },
        { "player-idle-timeout", QObject::tr("Player idle timeout (minutes)") },
        { "view-distance", QObject::tr("View distance (chunks)") },
        { "simulation-distance", QObject::tr("Simulation distance (chunks)") },
        { "tick-distance", QObject::tr("Tick distance (chunks)") },
        { "resource-pack-sha1", QObject::tr("Resource pack SHA-1") },
        { "resource-pack-id", QObject::tr("Resource pack ID") },
        { "op-permission-level", QObject::tr("Op permission level") },
    };
    if (s_names.contains(key)) {
        return s_names.value(key);
    }
    QString text = key;
    text.replace('-', ' ').replace('.', ' ');
    if (!text.isEmpty()) {
        text[0] = text[0].toUpper();
    }
    return text;
}
}  // namespace

ServerPropertiesPage::ServerPropertiesPage(ServerInstance* instance, QWidget* parent) : QWidget(parent), m_instance(instance)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_runningHint = new QLabel(tr("The server is running. Changes take effect after it is restarted."), this);
    m_runningHint->setWordWrap(true);
    m_runningHint->setStyleSheet("QLabel { padding: 4px; }");
    layout->addWidget(m_runningHint);

    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs, 1);

    if (usesForm()) {
        auto* formContent = new QWidget();
        buildForm(formContent);
        auto* scroll = new QScrollArea(m_tabs);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(formContent);
        m_tabs->addTab(scroll, tr("Settings"));
    }

    m_rawEdit = new QPlainTextEdit(m_tabs);
    m_rawEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_rawEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_rawTabIndex = m_tabs->addTab(m_rawEdit, usesForm() ? tr("File") : QFileInfo(filePath()).fileName());

    // kept outside the tabs and the scroll area so it is always visible
    auto* buttonBar = new QHBoxLayout();
    buttonBar->setContentsMargins(6, 0, 6, 6);
    m_unsavedLabel = new QLabel(tr("You have unsaved changes."), this);
    m_revertButton = new QPushButton(tr("Revert"), this);
    m_revertButton->setToolTip(tr("Discard unsaved changes and reload the file"));
    m_saveButton = new QPushButton(tr("Save"), this);
    m_saveButton->setToolTip(tr("Save the changes (Ctrl+S)"));
    m_saveButton->setDefault(true);
    buttonBar->addWidget(m_unsavedLabel);
    buttonBar->addStretch(1);
    buttonBar->addWidget(m_revertButton);
    buttonBar->addWidget(m_saveButton);
    layout->addLayout(buttonBar);

    connect(m_saveButton, &QPushButton::clicked, this, [this] { apply(); });
    connect(m_revertButton, &QPushButton::clicked, this, &ServerPropertiesPage::load);
    auto* saveShortcut = new QShortcut(QKeySequence::Save, this);
    saveShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(saveShortcut, &QShortcut::activated, this, [this] { apply(); });

    connect(m_rawEdit, &QPlainTextEdit::textChanged, this, &ServerPropertiesPage::markModified);
    connect(m_tabs, &QTabWidget::currentChanged, this, &ServerPropertiesPage::tabChanged);
    connect(m_instance, &BaseInstance::runningStatusChanged, this, &ServerPropertiesPage::updateRunningHint);
    load();
    updateRunningHint();
}

QString ServerPropertiesPage::filePath() const
{
    if (m_instance->serverType() == Server::Type::Velocity) {
        return FS::PathCombine(m_instance->gameRoot(), "velocity.toml");
    }
    return m_instance->serverPropertiesPath();
}

bool ServerPropertiesPage::usesForm() const
{
    return m_instance->serverType() != Server::Type::Velocity;
}

QStringList ServerPropertiesPage::knownKeys() const
{
    QStringList keys;
    for (const auto& editor : m_editors) {
        keys << editor.spec.key;
    }
    return keys;
}

void ServerPropertiesPage::buildForm(QWidget* container)
{
    auto* layout = new QVBoxLayout(container);
    const auto& specs = m_instance->serverType() == Server::Type::Bedrock ? Server::bedrockPropertySpecs() : Server::javaPropertySpecs();

    QMap<QString, QFormLayout*> groups;
    QStringList order;
    for (const auto& spec : specs) {
        if (!groups.contains(spec.category)) {
            auto* box = new QGroupBox(spec.category, container);
            auto* form = new QFormLayout(box);
            form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
            groups.insert(spec.category, form);
            order << spec.category;
            layout->addWidget(box);
        }
        auto* form = groups.value(spec.category);

        QWidget* widget = nullptr;
        switch (spec.kind) {
            case Server::PropertySpec::Kind::Bool: {
                widget = new QCheckBox(container);
                break;
            }
            case Server::PropertySpec::Kind::Int: {
                auto* spin = new QSpinBox(container);
                spin->setRange(spec.min, spec.max);
                widget = spin;
                break;
            }
            case Server::PropertySpec::Kind::Enum: {
                auto* combo = new QComboBox(container);
                combo->addItems(spec.options);
                combo->setEditable(spec.editableEnum);
                widget = combo;
                break;
            }
            case Server::PropertySpec::Kind::Password: {
                auto* edit = new QLineEdit(container);
                edit->setEchoMode(QLineEdit::PasswordEchoOnEdit);
                widget = edit;
                break;
            }
            case Server::PropertySpec::Kind::String: {
                widget = new QLineEdit(container);
                break;
            }
        }
        connectModified(widget, spec.kind);
        auto tooltip = QString("<b>%1</b><br>%2").arg(spec.key.toHtmlEscaped(), spec.description.toHtmlEscaped());
        widget->setToolTip(tooltip);
        auto* label = new QLabel(humanize(spec.key) + ":", container);
        label->setToolTip(tooltip);
        label->setBuddy(widget);
        form->addRow(label, widget);
        m_editors.append({ spec, widget });
    }

    // anything the editor doesn't know about (mods, newer Minecraft versions, ...)
    auto* otherBox = new QGroupBox(tr("Other properties"), container);
    auto* otherLayout = new QVBoxLayout(otherBox);
    m_otherTable = new QTableWidget(0, 2, otherBox);
    m_otherTable->setHorizontalHeaderLabels({ tr("Property"), tr("Value") });
    m_otherTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_otherTable->horizontalHeader()->setStretchLastSection(true);
    m_otherTable->verticalHeader()->hide();
    m_otherTable->setMinimumHeight(160);
    otherLayout->addWidget(m_otherTable);
    auto* buttons = new QHBoxLayout();
    auto* add = new QPushButton(tr("Add"), otherBox);
    auto* remove = new QPushButton(tr("Remove"), otherBox);
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch(1);
    otherLayout->addLayout(buttons);
    layout->addWidget(otherBox);
    layout->addStretch(1);

    connect(add, &QPushButton::clicked, this, &ServerPropertiesPage::addOtherProperty);
    connect(remove, &QPushButton::clicked, this, &ServerPropertiesPage::removeOtherProperty);
    connect(m_otherTable, &QTableWidget::itemChanged, this, &ServerPropertiesPage::markModified);
}

void ServerPropertiesPage::connectModified(QWidget* widget, Server::PropertySpec::Kind kind)
{
    switch (kind) {
        case Server::PropertySpec::Kind::Bool:
            connect(static_cast<QCheckBox*>(widget), &QCheckBox::toggled, this, &ServerPropertiesPage::markModified);
            break;
        case Server::PropertySpec::Kind::Int:
            connect(static_cast<QSpinBox*>(widget), &QSpinBox::valueChanged, this, &ServerPropertiesPage::markModified);
            break;
        case Server::PropertySpec::Kind::Enum:
            connect(static_cast<QComboBox*>(widget), &QComboBox::currentTextChanged, this, &ServerPropertiesPage::markModified);
            break;
        case Server::PropertySpec::Kind::Password:
        case Server::PropertySpec::Kind::String:
            connect(static_cast<QLineEdit*>(widget), &QLineEdit::textChanged, this, &ServerPropertiesPage::markModified);
            break;
    }
}

void ServerPropertiesPage::markModified()
{
    if (!m_updating) {
        setModified(true);
    }
}

void ServerPropertiesPage::setModified(bool modified)
{
    if (!m_saveButton) {
        return;  // still building the page
    }
    m_saveButton->setEnabled(modified);
    m_revertButton->setEnabled(modified);
    m_unsavedLabel->setVisible(modified);
}

void ServerPropertiesPage::openedImpl()
{
    load();
    updateRunningHint();
}

void ServerPropertiesPage::updateRunningHint()
{
    m_runningHint->setVisible(m_instance->isRunning());
}

void ServerPropertiesPage::load()
{
    QScopedValueRollback updating(m_updating, true);
    QFile file(filePath());
    QByteArray data;
    if (file.open(QIODevice::ReadOnly)) {
        data = file.readAll();
    }
    m_loadedText = QString::fromUtf8(data);
    m_props = Server::ServerProperties::parse(data);
    m_rawEdit->setPlainText(m_loadedText);
    m_rawEdit->document()->setModified(false);
    if (usesForm()) {
        propsToForm();
    }
    setModified(false);
}

QString ServerPropertiesPage::editorValue(const Editor& editor) const
{
    switch (editor.spec.kind) {
        case Server::PropertySpec::Kind::Bool:
            return static_cast<QCheckBox*>(editor.widget)->isChecked() ? "true" : "false";
        case Server::PropertySpec::Kind::Int:
            return QString::number(static_cast<QSpinBox*>(editor.widget)->value());
        case Server::PropertySpec::Kind::Enum:
            return static_cast<QComboBox*>(editor.widget)->currentText().trimmed();
        case Server::PropertySpec::Kind::Password:
        case Server::PropertySpec::Kind::String:
            return static_cast<QLineEdit*>(editor.widget)->text();
    }
    return {};
}

void ServerPropertiesPage::setEditorValue(const Editor& editor, const QString& value)
{
    switch (editor.spec.kind) {
        case Server::PropertySpec::Kind::Bool:
            static_cast<QCheckBox*>(editor.widget)->setChecked(value.trimmed().compare("true", Qt::CaseInsensitive) == 0);
            break;
        case Server::PropertySpec::Kind::Int: {
            bool ok = false;
            int number = value.trimmed().toInt(&ok);
            static_cast<QSpinBox*>(editor.widget)->setValue(ok ? number : editor.spec.defaultValue.toInt());
            break;
        }
        case Server::PropertySpec::Kind::Enum: {
            auto* combo = static_cast<QComboBox*>(editor.widget);
            int index = combo->findText(value.trimmed(), Qt::MatchFixedString);
            if (index < 0 && !value.trimmed().isEmpty()) {
                combo->addItem(value.trimmed());
                index = combo->count() - 1;
            }
            combo->setCurrentIndex(qMax(0, index));
            break;
        }
        case Server::PropertySpec::Kind::Password:
        case Server::PropertySpec::Kind::String:
            static_cast<QLineEdit*>(editor.widget)->setText(value);
            break;
    }
}

void ServerPropertiesPage::propsToForm()
{
    m_formBaseline.clear();
    for (const auto& editor : m_editors) {
        setEditorValue(editor, m_props.value(editor.spec.key, editor.spec.defaultValue));
        m_formBaseline.insert(editor.spec.key, editorValue(editor));
    }
    auto known = knownKeys();
    m_otherTable->setRowCount(0);
    for (const auto& key : m_props.keys()) {
        if (known.contains(key)) {
            continue;
        }
        int row = m_otherTable->rowCount();
        m_otherTable->insertRow(row);
        m_otherTable->setItem(row, 0, new QTableWidgetItem(key));
        m_otherTable->setItem(row, 1, new QTableWidgetItem(m_props.value(key)));
    }
}

void ServerPropertiesPage::formToProps()
{
    for (const auto& editor : m_editors) {
        auto value = editorValue(editor);
        // only touch keys the user changed, so we don't fill the file with defaults
        if (value != m_formBaseline.value(editor.spec.key)) {
            m_props.setValue(editor.spec.key, value);
        }
    }
    auto known = knownKeys();
    QStringList tableKeys;
    for (int row = 0; row < m_otherTable->rowCount(); row++) {
        auto* keyItem = m_otherTable->item(row, 0);
        auto* valueItem = m_otherTable->item(row, 1);
        auto key = keyItem ? keyItem->text().trimmed() : QString();
        if (key.isEmpty() || known.contains(key)) {
            continue;
        }
        tableKeys << key;
        auto value = valueItem ? valueItem->text() : QString();
        if (!m_props.contains(key) || m_props.value(key) != value) {
            m_props.setValue(key, value);
        }
    }
    for (const auto& key : m_props.keys()) {
        if (!known.contains(key) && !tableKeys.contains(key)) {
            m_props.remove(key);
        }
    }
}

void ServerPropertiesPage::tabChanged(int index)
{
    if (!usesForm()) {
        return;
    }
    QScopedValueRollback updating(m_updating, true);
    if (index == m_rawTabIndex) {
        formToProps();
        m_rawEdit->setPlainText(QString::fromUtf8(m_props.serialize()));
    } else if (m_rawEdit->document()->isModified()) {
        m_props = Server::ServerProperties::parse(m_rawEdit->toPlainText().toUtf8());
        propsToForm();
        // the form now reflects the raw text; edits on the form are compared against it
        m_rawEdit->document()->setModified(false);
        // keep the edited raw text as the reference so unchanged keys are preserved verbatim
        for (const auto& editor : m_editors) {
            m_formBaseline.insert(editor.spec.key, editorValue(editor));
        }
    }
}

void ServerPropertiesPage::addOtherProperty()
{
    int row = m_otherTable->rowCount();
    m_otherTable->insertRow(row);
    m_otherTable->setItem(row, 0, new QTableWidgetItem());
    m_otherTable->setItem(row, 1, new QTableWidgetItem());
    m_otherTable->editItem(m_otherTable->item(row, 0));
    markModified();
}

void ServerPropertiesPage::removeOtherProperty()
{
    auto rows = m_otherTable->selectionModel()->selectedRows();
    QList<int> indexes;
    for (const auto& row : rows) {
        indexes << row.row();
    }
    if (indexes.isEmpty() && m_otherTable->currentRow() >= 0) {
        indexes << m_otherTable->currentRow();
    }
    std::sort(indexes.begin(), indexes.end(), std::greater<>());
    for (int row : indexes) {
        m_otherTable->removeRow(row);
    }
    if (!indexes.isEmpty()) {
        markModified();
    }
}

bool ServerPropertiesPage::apply()
{
    QByteArray output;
    if (!usesForm() || m_tabs->currentIndex() == m_rawTabIndex) {
        if (!m_rawEdit->document()->isModified()) {
            setModified(false);
            return true;
        }
        output = m_rawEdit->toPlainText().toUtf8();
    } else {
        formToProps();
        output = m_props.serialize();
    }
    if (QString::fromUtf8(output) == m_loadedText) {
        setModified(false);
        return true;
    }

    FS::ensureFolderPathExists(m_instance->gameRoot());
    QSaveFile file(filePath());
    if (!file.open(QIODevice::WriteOnly) || file.write(output) != output.size() || !file.commit()) {
        QMessageBox::critical(this, tr("Error"), tr("Could not save %1.").arg(QFileInfo(filePath()).fileName()));
        return false;
    }
    m_loadedText = QString::fromUtf8(output);
    m_rawEdit->document()->setModified(false);

    // let the user know about port clashes right away instead of on the next start
    if (auto* other = CheckServerPorts::findConflictingInstance(m_instance, m_instance->boundPorts(), false)) {
        QMessageBox::warning(this, tr("Port in use"),
                             tr("The server \"%1\" is configured to use the same port. Only one of them can run at a time.")
                                 .arg(other->name()));
    }
    load();
    return true;
}
