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

#include <QJsonDocument>
#include <QList>
#include <QTimer>
#include <QUrl>

#include "modplatform/ResourceAPI.h"
#include "net/NetJob.h"
#include "tasks/Task.h"

/// Hangar is the plugin repository of PaperMC, with plugins for Paper and its forks and for Velocity.
/// https://hangar.papermc.io/api-docs
class HangarAPI : public ResourceAPI {
   public:
    /// Projects may have different files for Paper and for Velocity. The loaders of the server decide which one is used.
    explicit HangarAPI(ModPlatform::ModLoaderTypes loaders = ModPlatform::Paper) : m_loaders(loaders) {}

    static constexpr auto baseUrl = "https://hangar.papermc.io/api/v1";

    /// Whether there are plugins for a server with these loaders
    static bool validateModLoaders(ModPlatform::ModLoaderTypes loaders);
    /// The page of a project. Hangar redirects to the one with the name of its owner.
    static QString projectPage(const QString& slug) { return "https://hangar.papermc.io/_/" + slug; }
    /// The newest versions of a project, for a Minecraft version if there is one
    QUrl versionsUrl(const QString& projectId, const QString& minecraftVersion = {}) const;
    /// The newest versions for all platforms
    static QUrl allVersionsUrl(const QString& projectId);
    /// The version a file belongs to, from the answer to allVersionsUrl
    static std::optional<ModPlatform::IndexedVersion> findFile(const QJsonDocument& versions, const QString& sha256);
    /// Answers with the project a file belongs to
    static QUrl hashUrl(const QString& sha256);

    auto getSortingMethods() const -> QList<SortingMethod> override;

    std::pair<Task::Ptr, QByteArray*> getProjects(QStringList) const override { return { nullptr, nullptr }; }

    auto getSearchURL(const SearchArgs& args) const -> std::optional<QString> override;
    auto getInfoURL(const QString& id) const -> std::optional<QString> override;
    auto getVersionsURL(const VersionSearchArgs& args) const -> std::optional<QString> override;
    auto getDependencyURL(const DependencySearchArgs& args) const -> std::optional<QString> override;

    void loadIndexedPack(ModPlatform::IndexedPack& pack, QJsonObject& obj) const override;
    ModPlatform::IndexedVersion loadIndexedPackVersion(QJsonObject& obj, ModPlatform::ResourceType = ModPlatform::ResourceType::Mod) const override;
    QJsonArray documentToArray(QJsonDocument& doc) const override;
    void loadExtraPackInfo(ModPlatform::IndexedPack& pack, QJsonObject& obj) const override;

    /// Where to get a version that isn't on Hangar itself, empty if it is
    QString externalUrl(const QJsonObject& version) const;

   private:
    QString platform() const;

    ModPlatform::ModLoaderTypes m_loaders;
};

/// Asks Hangar one thing after the other, slowly enough for its limit of 20 requests in 5 seconds
class HangarRequests : public Task {
    Q_OBJECT
   public:
    void add(const QString& key, const QUrl& url) { m_requests.append({ key, url }); }
    bool isEmpty() const { return m_requests.isEmpty(); }
    /// Hangar couldn't be reached at all
    bool unreachable() const { return m_unreachable; }

   signals:
    /// the document is empty if Hangar doesn't know the answer
    void answered(const QString& key, const QJsonDocument& answer);

   public slots:
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    struct Request {
        QString key;
        QUrl url;
        int attempts = 0;
    };
    void next();

    QList<Request> m_requests;
    qsizetype m_index = 0;
    NetJob::Ptr m_job;
    QTimer m_pause;
    int m_networkErrors = 0;
    bool m_unreachable = false;
    bool m_aborted = false;
};
