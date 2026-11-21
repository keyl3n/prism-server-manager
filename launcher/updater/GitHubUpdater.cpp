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

#include "GitHubUpdater.h"

#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QSysInfo>
#include <cstdio>
#include <limits>

#include "Application.h"
#include "BuildConfig.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "Version.h"
#include "net/Download.h"
#include "net/RawHeaderProxy.h"
#include "settings/SettingsObject.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ProgressDialog.h"
#include "ui/dialogs/UpdateAvailableDialog.h"

namespace {
QString appImagePath()
{
#ifdef Q_OS_LINUX
    return qEnvironmentVariable("APPIMAGE");
#else
    return {};
#endif
}

QString updaterPath()
{
    auto path = FS::PathCombine(APPLICATION->root(), APPLICATION->updaterBinaryName());
    return QFileInfo(path).isFile() ? path : QString();
}

/// The markers and log the launcher looks at on its next start (see Application)
void writeUpdateMarker(const QString& message)
{
    try {
        FS::ensureFolderPathExists(FS::PathCombine(APPLICATION->dataRoot(), "logs"));
        FS::write(FS::PathCombine(APPLICATION->dataRoot(), "logs", "prism_launcher_update.log"), message.toUtf8() + "\n");
        FS::write(FS::PathCombine(APPLICATION->dataRoot(), ".prism_launcher_update.success"), message.toUtf8() + "\n");
    } catch (const FS::FileSystemException& e) {
        qWarning() << "Couldn't write the update marker:" << e.cause();
    }
}
}  // namespace

GitHubUpdater::GitHubUpdater(QWidget* parent, QString repoUrl) : m_parent(parent), m_repoPath(repoPath(QUrl(repoUrl)))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { check(false); });
    resetTimer();
    if (getAutomaticallyChecksForUpdates() && getUpdateCheckInterval() <= 0) {
        // "on launch": give the main window a moment to show up first
        QTimer::singleShot(5000, this, [this] { check(false); });
    }
}

QString GitHubUpdater::repoPath(const QUrl& url)
{
    if (url.host() != "github.com") {
        return {};
    }
    auto parts = url.path().split('/', Qt::SkipEmptyParts);
    if (parts.size() < 2) {
        return {};
    }
    return parts[0] + "/" + parts[1];
}

GitHubUpdater::Release GitHubUpdater::parseRelease(const QByteArray& json)
{
    Release release;
    auto object = QJsonDocument::fromJson(json).object();
    if (object.value("draft").toBool()) {
        return release;
    }
    release.tag = object.value("tag_name").toString();
    release.name = object.value("name").toString();
    release.notes = object.value("body").toString();
    release.page = QUrl(object.value("html_url").toString());
    for (const auto& value : object.value("assets").toArray()) {
        auto asset = value.toObject();
        release.assets.append({ asset.value("name").toString(), QUrl(asset.value("browser_download_url").toString()) });
    }
    return release;
}

bool GitHubUpdater::isNewer(const QString& tag, const QString& currentVersion)
{
    auto version = tag.startsWith('v') ? tag.mid(1) : tag;
    if (version.isEmpty() || !version.front().isDigit()) {
        return false;
    }
    return Version(version) > Version(currentVersion);
}

QWidget* GitHubUpdater::dialogParent() const
{
    if (m_parent) {
        return m_parent;
    }
    return QApplication::activeWindow();
}

void GitHubUpdater::checkForUpdates()
{
    check(true);
}

bool GitHubUpdater::getAutomaticallyChecksForUpdates()
{
    return APPLICATION->settings()->get("UpdateCheckAutomatically").toBool();
}

double GitHubUpdater::getUpdateCheckInterval()
{
    return APPLICATION->settings()->get("UpdateCheckInterval").toInt();
}

void GitHubUpdater::setAutomaticallyChecksForUpdates(bool check)
{
    APPLICATION->settings()->set("UpdateCheckAutomatically", check);
    resetTimer();
}

void GitHubUpdater::setUpdateCheckInterval(double seconds)
{
    APPLICATION->settings()->set("UpdateCheckInterval", static_cast<int>(seconds));
    resetTimer();
}

void GitHubUpdater::resetTimer()
{
    m_timer.stop();
    const auto interval = static_cast<qint64>(getUpdateCheckInterval());
    if (!getAutomaticallyChecksForUpdates() || interval <= 0) {
        return;
    }
    auto lastCheck = QDateTime::fromString(APPLICATION->settings()->get("UpdateLastCheck").toString(), Qt::ISODate);
    qint64 remaining = 0;
    if (lastCheck.isValid()) {
        remaining = qMax<qint64>(0, interval - lastCheck.secsTo(QDateTime::currentDateTimeUtc()));
    }
    // never right at start-up, and QTimer takes an int
    auto ms = qBound<qint64>(qint64(10 * 1000), remaining * 1000, qint64(std::numeric_limits<int>::max()));
    m_timer.start(static_cast<int>(ms));
}

void GitHubUpdater::check(bool userTriggered)
{
    if (m_job && m_job->isRunning()) {
        return;
    }
    if (m_repoPath.isEmpty()) {
        qWarning() << "No GitHub repository to check for updates";
        return;
    }
    // automatic checks only offer updates while the main window is shown; the next check will try again
    if (!userTriggered && (!m_parent || !m_parent->isVisible())) {
        resetTimer();
        return;
    }

    auto [download, response] = Net::Download::makeByteArray(QUrl(QString("https://api.github.com/repos/%1/releases/latest").arg(m_repoPath)));
    auto headers = std::make_unique<Net::RawHeaderProxy>();
    headers->addHeaders({ { "Accept", "application/vnd.github+json" }, { "X-GitHub-Api-Version", "2022-11-28" } });
    download->addHeaderProxy(std::move(headers));
    m_job.reset(new NetJob(tr("Check for updates"), APPLICATION->network()));
    m_job->addNetAction(download);
    m_response = response;

    if (userTriggered) {
        ProgressDialog progress(dialogParent());
        progress.execWithTask(m_job.get());
        checkFinished(true, *m_response, m_job->wasSuccessful() ? QString() : m_job->failReason());
        return;
    }
    connect(m_job.get(), &Task::finished, this, [this] {
        checkFinished(false, *m_response, m_job->wasSuccessful() ? QString() : m_job->failReason());
    });
    m_job->start();
}

void GitHubUpdater::checkFinished(bool userTriggered, const QByteArray& data, const QString& error)
{
    APPLICATION->settings()->set("UpdateLastCheck", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    resetTimer();

    if (!error.isEmpty()) {
        qWarning() << "Update check failed:" << error;
        if (userTriggered) {
            CustomMessageBox::selectable(dialogParent(), tr("Update Check Failed"),
                                         tr("Couldn't check for updates: %1\n\nThe releases are looked up at %2.")
                                             .arg(error, BuildConfig.UPDATER_GITHUB_REPO + "/releases"),
                                         QMessageBox::Warning)
                ->exec();
        }
        return;
    }
    auto release = parseRelease(data);
    if (release.tag.isEmpty()) {
        qWarning() << "Update check: couldn't read the latest release";
        if (userTriggered) {
            CustomMessageBox::selectable(dialogParent(), tr("Update Check Failed"), tr("Couldn't read the latest release."),
                                         QMessageBox::Warning)
                ->exec();
        }
        return;
    }
    qDebug() << "Latest release is" << release.tag;
    if (!isNewer(release.tag, BuildConfig.versionString())) {
        if (userTriggered) {
            CustomMessageBox::selectable(dialogParent(), tr("No Update Available"),
                                         tr("You are running the latest version (%1).").arg(BuildConfig.printableVersionString()),
                                         QMessageBox::Information)
                ->exec();
        }
        return;
    }
    if (!userTriggered && APPLICATION->settings()->get("UpdateSkippedVersion").toString() == release.tag) {
        qDebug() << "Update" << release.tag << "was skipped by the user";
        return;
    }
    offerUpdate(release, userTriggered);
}

void GitHubUpdater::offerUpdate(const Release& release, bool userTriggered)
{
    Q_UNUSED(userTriggered)
    UpdateAvailableDialog dialog(BuildConfig.printableVersionString(), release.name.isEmpty() ? release.tag : release.name, release.notes,
                                 dialogParent());
    auto result = dialog.exec();
    if (result == UpdateAvailableDialog::Skip) {
        APPLICATION->settings()->set("UpdateSkippedVersion", release.tag);
        return;
    }
    APPLICATION->settings()->reset("UpdateSkippedVersion");
    if (result == UpdateAvailableDialog::Install) {
        installUpdate(release);
    }
}

void GitHubUpdater::installUpdate(const Release& release)
{
    // without a way to install it here, the release page has the downloads
    if (appImagePath().isEmpty() && updaterPath().isEmpty()) {
        DesktopServices::openUrl(release.page);
        return;
    }

    const int running = APPLICATION->runningInstanceCount();
    if (running == 0) {
        installNow(release);
        return;
    }
    auto answer = CustomMessageBox::selectable(dialogParent(), tr("Servers are running"),
                                               tr("%n server(s) still running. %1 closes to install the update, so they have to be "
                                                  "stopped first.\n\nStop them and install the update?",
                                                  "", running)
                                                   .arg(BuildConfig.LAUNCHER_DISPLAYNAME),
                                               QMessageBox::Question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                      ->exec();
    if (answer == QMessageBox::Yes) {
        installWhenServersStopped(release);
    }
}

void GitHubUpdater::installWhenServersStopped(const Release& release)
{
    auto* progress = new QProgressDialog(tr("Waiting for the servers to stop..."), tr("Cancel"), 0, 0, dialogParent());
    progress->setWindowTitle(tr("Installing Update"));
    progress->setAttribute(Qt::WA_DeleteOnClose);
    progress->setMinimumDuration(0);
    progress->show();

    disconnect(m_waitForStop);
    m_waitForStop = connect(APPLICATION, &Application::updateAllowedChanged, this, [this, release, progress](bool allowed) {
        if (!allowed) {
            return;
        }
        disconnect(m_waitForStop);
        progress->close();
        // let the stopped servers finish cleaning up first
        QTimer::singleShot(0, this, [this, release] { installNow(release); });
    });
    connect(progress, &QProgressDialog::canceled, this, [this] { disconnect(m_waitForStop); });
    APPLICATION->stopAll();
}

void GitHubUpdater::installNow(const Release& release)
{
    if (APPLICATION->runningInstanceCount() > 0) {
        return;
    }
    if (!appImagePath().isEmpty()) {
        installAppImage(release);
        return;
    }
    if (installWithUpdater(release)) {
        APPLICATION->quit();
        return;
    }
    CustomMessageBox::selectable(dialogParent(), tr("Update Failed"),
                                 tr("Couldn't start the updater. The release page with the downloads opens instead."), QMessageBox::Warning)
        ->exec();
    DesktopServices::openUrl(release.page);
}

bool GitHubUpdater::installWithUpdater(const Release& release)
{
    auto updater = updaterPath();
    if (updater.isEmpty()) {
        return false;
    }
    QProcess process;
#ifdef Q_OS_WIN32
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("__COMPAT_LAYER", "RUNASINVOKER");
    process.setProcessEnvironment(env);
#endif
    process.setProgram(updater);
    process.setArguments({ "--dir", APPLICATION->dataRoot(), "--install-version", release.tag });
    if (!process.startDetached()) {
        qWarning() << "Couldn't start the updater:" << process.errorString();
        return false;
    }
    return true;
}

void GitHubUpdater::installAppImage(const Release& release)
{
    const auto appImage = appImagePath();
    const auto arch = QSysInfo::currentCpuArchitecture();
    QUrl url;
    for (const auto& asset : release.assets) {
        if (!asset.name.endsWith(".AppImage", Qt::CaseInsensitive)) {
            continue;
        }
        if (asset.name.contains(arch) || (arch == "arm64" && asset.name.contains("aarch64"))) {
            url = asset.url;
            break;
        }
    }
    if (!url.isValid()) {
        CustomMessageBox::selectable(dialogParent(), tr("Update Failed"),
                                     tr("Release %1 has no AppImage for this computer. The release page opens instead.").arg(release.tag),
                                     QMessageBox::Warning)
            ->exec();
        DesktopServices::openUrl(release.page);
        return;
    }

    // next to the old AppImage, so the new one can atomically replace it
    const auto target = appImage + ".new";
    QFile::remove(target);
    NetJob::Ptr job(new NetJob(tr("Download update"), APPLICATION->network()));
    job->addNetAction(Net::Download::makeFile(url, target));
    ProgressDialog progress(dialogParent());
    progress.setSkipButton(true, tr("Abort"));
    progress.execWithTask(job.get());
    if (!job->wasSuccessful()) {
        QFile::remove(target);
        if (job->getState() != Task::State::AbortedByUser) {
            CustomMessageBox::selectable(dialogParent(), tr("Update Failed"), tr("Couldn't download the update: %1").arg(job->failReason()),
                                         QMessageBox::Warning)
                ->exec();
        }
        return;
    }
    QFile::setPermissions(target, QFile::permissions(appImage) | QFile::ExeOwner | QFile::ExeUser | QFile::ExeGroup | QFile::ExeOther);
    if (std::rename(QFile::encodeName(target).constData(), QFile::encodeName(appImage).constData()) != 0) {
        QFile::remove(target);
        CustomMessageBox::selectable(dialogParent(), tr("Update Failed"), tr("Couldn't replace %1 with the new version.").arg(appImage),
                                     QMessageBox::Warning)
            ->exec();
        return;
    }
    writeUpdateMarker(QString("Updated %1 from %2 to %3").arg(appImage, BuildConfig.printableVersionString(), release.tag));
    QProcess::startDetached(appImage, {});
    APPLICATION->quit();
}
