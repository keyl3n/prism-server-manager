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

#include <QDialog>
#include <QWidget>

#include "ui/pages/BasePage.h"
#include "web/Users.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTreeWidget;

/// Adds a login of the web panel or changes one
class WebLoginDialog : public QDialog {
    Q_OBJECT

   public:
    /// Without a user for a new login
    WebLoginDialog(const Web::Users& users, const Web::User* user, QWidget* parent);

    const Web::Users& users() const { return m_users; }
    void accept() override;

   private:
    void addServers(const std::optional<QStringList>& chosen);
    /// Shows what belongs to the chosen access
    void updateControls();
    /// Keeps the width, unlike adjustSize()
    void fitHeight();
    std::optional<QStringList> chosenServers() const;

    Web::Users m_users;
    bool m_isNew;
    QLineEdit* m_name;
    QLineEdit* m_password;
    QLineEdit* m_repeated;
    QComboBox* m_role;
    QLabel* m_description;
    QCheckBox* m_addsServers;
    QCheckBox* m_deletesServers;
    QLabel* m_serversLabel;
    QComboBox* m_which;
    QListWidget* m_servers;
    QLabel* m_serversHint;
    QLabel* m_problem;
};

/// Turns on the web panel, and decides who may use it
class WebPanelPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit WebPanelPage(QWidget* parent = nullptr);
    ~WebPanelPage() override = default;

    QString displayName() const override { return tr("Web Panel"); }
    QIcon icon() const override { return QIcon::fromTheme("server"); }
    QString id() const override { return "web-panel-settings"; }
    QString helpPage() const override { return "Web-Panel"; }
    bool apply() override;

   private:
    QWidget* createLogins();
    QWidget* createConnection();
    void loadSettings();
    void showLogins();
    void showStatus();
    void updateControls();
    void enableToggled();
    /// Returns whether it was saved
    bool editLogin(const Web::User* user);
    void removeLogin();
    void saveUsers(const Web::Users& users);
    QString selectedLogin() const;

    QCheckBox* m_enabled;
    QLabel* m_status;
    QLabel* m_warning;
    QTreeWidget* m_logins;
    QPushButton* m_edit;
    QPushButton* m_remove;
    QSpinBox* m_port;
    QComboBox* m_address;
    QCheckBox* m_secure;
    QLineEdit* m_certificate;
    QLineEdit* m_key;
    QList<QPushButton*> m_browse;
};
