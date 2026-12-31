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

#include "WebPanelPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "Application.h"
#include "InstanceList.h"
#include "icons/IconList.h"
#include "server/ServerInstance.h"
#include "settings/SettingsObject.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "web/Panel.h"

using Web::Role;

namespace {

struct RoleText {
    Role role;
    QString name;
    QString description;
};

QList<RoleText> roleTexts()
{
    return {
        { Role::ReadOnly, QObject::tr("Read-only"),
          QObject::tr("Can look at the servers, but change nothing. Passwords, tokens and the IP addresses of players are hidden.") },
        { Role::Write, QObject::tr("Write access"),
          QObject::tr("Can control and change the servers, but not the web panel, its logins, or the settings that run programs on this "
                      "computer. Plugins are programs, too, so only give it to people you trust.") },
        { Role::Admin, QObject::tr("Admin"), QObject::tr("Can do everything, including the settings and the logins of the web panel.") },
    };
}

QString roleName(Role role)
{
    for (const auto& text : roleTexts()) {
        if (text.role == role) {
            return text.name;
        }
    }
    return {};
}

QString describeAccess(const Web::User& user)
{
    const auto role = roleName(user.role);
    if (user.role != Role::Write || (user.addsServers && user.deletesServers)) {
        return role;
    }
    const auto text = user.deletesServers ? QObject::tr("%1 (can't add servers)")
                      : user.addsServers  ? QObject::tr("%1 (can't delete servers)")
                                          : QObject::tr("%1 (can't add or delete servers)");
    return text.arg(role);
}

/// Which servers a login gets to see, in a few words
QString describeServers(const Web::User& user)
{
    const auto limit = user.limit();
    if (!limit) {
        return QObject::tr("All");
    }
    QStringList names;
    for (const auto& id : *limit) {
        if (const auto* server = APPLICATION->instances()->getInstanceById(id)) {
            names << server->name();
        }
    }
    if (names.isEmpty()) {
        return QObject::tr("None");
    }
    return names.size() > 2 ? QObject::tr("%n server(s)", "", static_cast<int>(names.size())) : names.join(", ");
}

QLabel* makeHint(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

}  // namespace

// --- a login --------------------------------------------------------------------------------------------------------------

WebLoginDialog::WebLoginDialog(const Web::Users& users, const Web::User* user, QWidget* parent)
    : QDialog(parent), m_users(users), m_isNew(user == nullptr)
{
    setWindowTitle(m_isNew ? tr("Add Login") : tr("Edit Login"));
    auto* form = new QFormLayout(this);
    m_name = new QLineEdit(user ? user->name : QString(), this);
    m_name->setReadOnly(!m_isNew);
    form->addRow(tr("&Username:"), m_name);
    m_password = new QLineEdit(this);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(m_isNew ? tr("At least %1 characters").arg(Web::Users::minPasswordLength) : tr("Unchanged"));
    form->addRow(tr("&Password:"), m_password);
    m_repeated = new QLineEdit(this);
    m_repeated->setEchoMode(QLineEdit::Password);
    form->addRow(tr("&Repeat it:"), m_repeated);

    m_role = new QComboBox(this);
    for (const auto& text : roleTexts()) {
        m_role->addItem(text.name, static_cast<int>(text.role));
    }
    // the first login is most likely the one of the owner
    const auto role = user ? user->role : users.isEmpty() ? Role::Admin : Role::ReadOnly;
    m_role->setCurrentIndex(m_role->findData(static_cast<int>(role)));
    form->addRow(tr("&Access:"), m_role);
    m_description = makeHint({}, this);
    form->addRow(m_description);
    m_addsServers = new QCheckBox(tr("Can add &new servers and copy existing ones"), this);
    m_addsServers->setChecked(!user || user->addsServers);
    form->addRow(m_addsServers);
    m_deletesServers = new QCheckBox(tr("Can &delete servers"), this);
    m_deletesServers->setChecked(!user || user->deletesServers);
    form->addRow(m_deletesServers);
    addServers(user ? user->limit() : std::nullopt);
    connect(m_role, &QComboBox::currentIndexChanged, this, &WebLoginDialog::updateControls);
    connect(m_which, &QComboBox::currentIndexChanged, this, &WebLoginDialog::updateControls);

    m_problem = new QLabel(this);
    m_problem->setWordWrap(true);
    m_problem->hide();
    form->addRow(m_problem);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &WebLoginDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize(420, height());
    updateControls();
    (m_isNew ? m_name : m_password)->setFocus();
}

void WebLoginDialog::addServers(const std::optional<QStringList>& chosen)
{
    auto* layout = static_cast<QFormLayout*>(this->layout());
    m_which = new QComboBox(this);
    m_which->addItems({ tr("All servers"), tr("Only these servers") });
    m_which->setCurrentIndex(chosen ? 1 : 0);
    m_serversLabel = new QLabel(tr("&Servers:"), this);
    m_serversLabel->setBuddy(m_which);
    layout->addRow(m_serversLabel, m_which);

    m_servers = new QListWidget(this);
    m_servers->setMinimumHeight(120);
    auto* instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        const auto* server = instances->at(i);
        auto* item = new QListWidgetItem(APPLICATION->icons()->getIcon(server->iconKey()), server->name(), m_servers);
        item->setData(Qt::UserRole, server->id());
        item->setToolTip(server->id());
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(chosen && chosen->contains(server->id()) ? Qt::Checked : Qt::Unchecked);
    }
    m_servers->sortItems();
    layout->addRow(m_servers);
    m_serversHint = makeHint(tr("The login can't tell that there are other servers. New servers aren't on its list until you add them, "
                                "except for those it creates itself."),
                             this);
    layout->addRow(m_serversHint);
}

void WebLoginDialog::updateControls()
{
    m_description->setText(roleTexts().value(m_role->currentIndex()).description);
    const auto role = static_cast<Role>(m_role->currentData().toInt());
    m_addsServers->setVisible(role == Role::Write);
    m_deletesServers->setVisible(role == Role::Write);
    // admins could give themselves access to all of them anyway
    const bool admin = role == Role::Admin;
    m_serversLabel->setVisible(!admin);
    m_which->setVisible(!admin);
    const bool some = !admin && m_which->currentIndex() == 1;
    m_servers->setVisible(some);
    m_serversHint->setVisible(some);
    fitHeight();
}

void WebLoginDialog::fitHeight()
{
    layout()->activate();
    resize(width(), layout()->totalHeightForWidth(width()));
}

std::optional<QStringList> WebLoginDialog::chosenServers() const
{
    // not isVisible(), which is false as long as the dialog is
    if (m_servers->isHidden()) {
        return std::nullopt;
    }
    QStringList servers;
    for (int i = 0; i < m_servers->count(); i++) {
        if (m_servers->item(i)->checkState() == Qt::Checked) {
            servers << m_servers->item(i)->data(Qt::UserRole).toString();
        }
    }
    return servers;
}

void WebLoginDialog::accept()
{
    const auto name = m_name->text().trimmed();
    QString problem;
    // the logins may have changed in the meantime, for example because somebody added a server in a browser
    m_users = APPLICATION->webPanel()->users();
    if (m_password->text() != m_repeated->text()) {
        problem = tr("The two passwords aren't the same.");
    } else if (m_isNew && m_users.find(name)) {
        problem = tr("There is a login named \"%1\" already.").arg(name);
    } else {
        problem = m_users.set(name, static_cast<Role>(m_role->currentData().toInt()), m_password->text());
    }
    if (problem.isEmpty()) {
        m_users.setServers(name, chosenServers());
        m_users.setAddsServers(name, m_addsServers->isChecked());
        m_users.setDeletesServers(name, m_deletesServers->isChecked());
        QDialog::accept();
        return;
    }
    m_problem->setText(problem);
    m_problem->show();
    fitHeight();
}

// --- the page -------------------------------------------------------------------------------------------------------------

WebPanelPage::WebPanelPage(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(makeHint(tr("The web panel shows your servers in a browser, so you can look after them from your phone or another computer. "
                                  "It stays available when all windows are closed, as long as there is an icon in the system tray."), this));
    m_enabled = new QCheckBox(tr("&Turn on the web panel"), this);
    layout->addWidget(m_enabled);
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextBrowserInteraction);
    m_status->setOpenExternalLinks(true);
    layout->addWidget(m_status);
    layout->addWidget(createLogins(), 1);
    layout->addWidget(createConnection());
    m_warning = new QLabel(tr("Without HTTPS, others in the same network can read what is sent, passwords included. Don't make the panel "
                              "reachable from the internet like this; use HTTPS or a VPN like Tailscale or WireGuard."),
                           this);
    m_warning->setWordWrap(true);
    layout->addWidget(m_warning);

    connect(m_enabled, &QCheckBox::clicked, this, &WebPanelPage::enableToggled);
    // the web panel can also be changed in a browser
    connect(APPLICATION->webPanel(), &Web::Panel::usersChanged, this, &WebPanelPage::showLogins);
    connect(APPLICATION->webPanel(), &Web::Panel::stateChanged, this, &WebPanelPage::loadSettings);
    loadSettings();
    showLogins();
}

QWidget* WebPanelPage::createLogins()
{
    auto* group = new QGroupBox(tr("Logins"), this);
    auto* layout = new QHBoxLayout(group);
    m_logins = new QTreeWidget(group);
    m_logins->setRootIsDecorated(false);
    m_logins->setHeaderLabels({ tr("Username"), tr("Access"), tr("Servers") });
    m_logins->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_logins->header()->setStretchLastSection(false);
    layout->addWidget(m_logins, 1);
    auto* buttons = new QVBoxLayout();
    auto* add = new QPushButton(tr("&Add..."), group);
    m_edit = new QPushButton(tr("&Edit..."), group);
    m_remove = new QPushButton(tr("&Delete"), group);
    for (auto* button : { add, m_edit, m_remove }) {
        buttons->addWidget(button);
    }
    buttons->addStretch(1);
    layout->addLayout(buttons);

    const auto edit = [this] {
        const auto users = APPLICATION->webPanel()->users();
        if (const auto* user = users.find(selectedLogin())) {
            editLogin(user);
        }
    };
    connect(add, &QPushButton::clicked, this, [this] { editLogin(nullptr); });
    connect(m_edit, &QPushButton::clicked, this, edit);
    connect(m_remove, &QPushButton::clicked, this, &WebPanelPage::removeLogin);
    connect(m_logins, &QTreeWidget::itemSelectionChanged, this, &WebPanelPage::updateControls);
    connect(m_logins, &QTreeWidget::itemDoubleClicked, this, edit);
    return group;
}

QWidget* WebPanelPage::createConnection()
{
    auto* group = new QGroupBox(tr("Connection"), this);
    auto* form = new QFormLayout(group);
    m_port = new QSpinBox(group);
    m_port->setRange(1, 65535);
    form->addRow(tr("&Port:"), m_port);
    m_address = new QComboBox(group);
    m_address->addItem(tr("All devices that can reach this computer"), "any");
    m_address->addItem(tr("Only this computer"), "local");
    form->addRow(tr("&Reachable for:"), m_address);
    m_secure = new QCheckBox(tr("Use &HTTPS"), group);
    form->addRow(m_secure);
    const auto addFile = [this, group, form](const QString& label, const QString& title) {
        auto* row = new QHBoxLayout();
        auto* edit = new QLineEdit(group);
        edit->setPlaceholderText(tr("A PEM file"));
        auto* browse = new QPushButton(tr("Browse..."), group);
        row->addWidget(edit, 1);
        row->addWidget(browse);
        auto* text = new QLabel(label, group);
        text->setBuddy(edit);
        form->addRow(text, row);
        connect(edit, &QLineEdit::editingFinished, this, &WebPanelPage::apply);
        connect(browse, &QPushButton::clicked, this, [this, edit, title] {
            const auto file = QFileDialog::getOpenFileName(this, title, edit->text(), tr("PEM files") + " (*.pem *.crt *.cer *.key);;" + tr("All files") + " (*)");
            if (!file.isEmpty()) {
                edit->setText(QDir::toNativeSeparators(file));
                apply();
            }
        });
        m_browse.append(browse);
        return edit;
    };
    m_certificate = addFile(tr("&Certificate:"), tr("Choose the Certificate"));
    m_key = addFile(tr("Private &key:"), tr("Choose the Private Key"));

    connect(m_port, &QSpinBox::editingFinished, this, &WebPanelPage::apply);
    connect(m_address, &QComboBox::activated, this, &WebPanelPage::apply);
    connect(m_secure, &QCheckBox::clicked, this, [this] {
        updateControls();
        apply();
    });
    return group;
}

void WebPanelPage::loadSettings()
{
    auto* settings = APPLICATION->settings();
    m_enabled->setChecked(settings->get("WebPanelEnabled").toBool());
    m_port->setValue(settings->get("WebPanelPort").toInt());
    m_address->setCurrentIndex(settings->get("WebPanelAddress").toString() == "local" ? 1 : 0);
    m_secure->setChecked(settings->get("WebPanelSecure").toBool());
    m_certificate->setText(QDir::toNativeSeparators(settings->get("WebPanelCertificate").toString()));
    m_key->setText(QDir::toNativeSeparators(settings->get("WebPanelKey").toString()));
    updateControls();
    showStatus();
}

void WebPanelPage::showStatus()
{
    const auto* panel = APPLICATION->webPanel();
    if (panel->isListening()) {
        QStringList links;
        for (const auto& address : panel->addresses()) {
            links << QString("<a href=\"%1\">%1</a>").arg(address.toHtmlEscaped());
        }
        m_status->setText(tr("It is available at %1").arg(links.join(", ")));
    } else if (!panel->problem().isEmpty()) {
        m_status->setText(tr("It couldn't be started: %1").arg(panel->problem().toHtmlEscaped()));
    } else {
        m_status->setText(tr("It is turned off."));
    }
    m_warning->setVisible(panel->isListening() && !panel->isSecure() && APPLICATION->settings()->get("WebPanelAddress").toString() != "local");
}

void WebPanelPage::showLogins()
{
    const auto selected = selectedLogin();
    const QSignalBlocker blocker(m_logins);
    m_logins->clear();
    const auto users = APPLICATION->webPanel()->users();
    for (const auto& user : users.all()) {
        auto* item = new QTreeWidgetItem(m_logins, { user.name, describeAccess(user), describeServers(user) });
        item->setSelected(user.name == selected);
    }
    m_logins->resizeColumnToContents(1);
    m_logins->resizeColumnToContents(2);
    updateControls();
}

QString WebPanelPage::selectedLogin() const
{
    const auto items = m_logins->selectedItems();
    return items.isEmpty() ? QString() : items.first()->text(0);
}

void WebPanelPage::updateControls()
{
    const bool selected = !selectedLogin().isEmpty();
    m_edit->setEnabled(selected);
    m_remove->setEnabled(selected);
    const bool secure = m_secure->isChecked();
    m_certificate->setEnabled(secure);
    m_key->setEnabled(secure);
    for (auto* button : m_browse) {
        button->setEnabled(secure);
    }
}

void WebPanelPage::enableToggled()
{
    // nobody could get in without one
    if (m_enabled->isChecked() && APPLICATION->webPanel()->users().isEmpty() && !editLogin(nullptr)) {
        m_enabled->setChecked(false);
        return;
    }
    apply();
}

bool WebPanelPage::editLogin(const Web::User* user)
{
    WebLoginDialog dialog(APPLICATION->webPanel()->users(), user, this);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    saveUsers(dialog.users());
    return true;
}

void WebPanelPage::removeLogin()
{
    const auto name = selectedLogin();
    auto users = APPLICATION->webPanel()->users();
    if (name.isEmpty() || CustomMessageBox::selectable(this, tr("Delete Login"), tr("Delete the login \"%1\"?").arg(name), QMessageBox::Question,
                                                       QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                                  ->exec() != QMessageBox::Yes) {
        return;
    }
    if (users.remove(name)) {
        saveUsers(users);
    }
}

void WebPanelPage::saveUsers(const Web::Users& users)
{
    auto* panel = APPLICATION->webPanel();
    panel->setUsers(users);
    // it doesn't run without logins
    if (APPLICATION->settings()->get("WebPanelEnabled").toBool() && panel->isListening() == users.isEmpty()) {
        panel->applySettings();
    }
}

bool WebPanelPage::apply()
{
    auto* settings = APPLICATION->settings();
    const QList<std::pair<QString, QVariant>> values{
        { "WebPanelEnabled", m_enabled->isChecked() },
        { "WebPanelPort", m_port->value() },
        { "WebPanelAddress", m_address->currentData() },
        { "WebPanelSecure", m_secure->isChecked() },
        { "WebPanelCertificate", QDir::fromNativeSeparators(m_certificate->text().trimmed()) },
        { "WebPanelKey", QDir::fromNativeSeparators(m_key->text().trimmed()) },
    };
    bool changed = false;
    {
        const SettingsObject::Lock lock(settings);
        for (const auto& [id, value] : values) {
            // what comes from the file is always a text
            if (settings->get(id).toString() != value.toString()) {
                settings->set(id, value);
                changed = true;
            }
        }
    }
    if (changed) {
        APPLICATION->webPanel()->applySettings();
    }
    return true;
}
