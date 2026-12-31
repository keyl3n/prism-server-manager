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

#include <QList>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QWidget>

#include "net/NetJob.h"
#include "updater/ExternalUpdater.h"

/**
 * Checks the GitHub releases of the project for a newer version and installs it.
 *
 * The check runs in the launcher itself. Installing depends on how the program was installed:
 * - the external updater program (Windows installer and portable builds, Linux portable builds)
 *   downloads the release and replaces the installation
 * - AppImages download the new AppImage and replace themselves
 * - everything else (macOS, distribution packages) opens the release page in the browser
 *
 * Running servers are stopped (after asking) before the program quits to install an update.
 */
class GitHubUpdater : public ExternalUpdater {
    Q_OBJECT
   public:
    struct Asset {
        QString name;
        QUrl url;
    };
    struct Release {
        QString tag;
        QString name;
        QString notes;
        QUrl page;
        QList<Asset> assets;
    };

    GitHubUpdater(QWidget* parent, QString repoUrl);
    ~GitHubUpdater() override = default;

    void checkForUpdates() override;
    bool getAutomaticallyChecksForUpdates() override;
    double getUpdateCheckInterval() override;
    bool getBetaAllowed() override { return false; }
    void setAutomaticallyChecksForUpdates(bool check) override;
    void setUpdateCheckInterval(double seconds) override;
    void setBetaAllowed(bool) override {}
    void setParentWidget(QWidget* parent) override { m_parent = parent; }

    /// "owner/repo" of a https://github.com/owner/repo URL, empty if it isn't one
    static QString repoPath(const QUrl& url);
    /// Parses a release object of the GitHub REST API. Returns a release with an empty tag on failure.
    static Release parseRelease(const QByteArray& json);
    /// true if the release tag (1.2.3 or v1.2.3) is newer than the given version
    static bool isNewer(const QString& tag, const QString& currentVersion);

   private:
    void check(bool userTriggered);
    void checkFinished(bool userTriggered, const QByteArray& data, const QString& error);
    void offerUpdate(const Release& release, bool userTriggered);
    void installUpdate(const Release& release);
    void installWhenServersStopped(const Release& release);
    void installNow(const Release& release);
    bool installWithUpdater(const Release& release);
    void installAppImage(const Release& release);
    void resetTimer();
    QWidget* dialogParent() const;

    QPointer<QWidget> m_parent;
    QString m_repoPath;
    QTimer m_timer;
    NetJob::Ptr m_job;
    QByteArray* m_response = nullptr;
    QMetaObject::Connection m_waitForStop;
};
