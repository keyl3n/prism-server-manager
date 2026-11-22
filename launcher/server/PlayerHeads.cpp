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

#include "PlayerHeads.h"

#include <QDateTime>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPointer>
#include <QTimer>

#include "Application.h"
#include "FileSystem.h"
#include "icons/IconList.h"
#include "net/Download.h"

namespace Server {

namespace {
constexpr int s_headSize = 32;
constexpr qint64 s_cacheSeconds = 24 * 60 * 60;

/// "069a79f444e94726a5befca90e38aaf5" or "069A79F4-44E9-..." -> "069a79f4-44e9-4726-a5be-fca90e38aaf5"
QString normalize(QString uuid)
{
    uuid = uuid.trimmed().toLower();
    if (uuid.size() == 32 && !uuid.contains('-')) {
        uuid = uuid.left(8) + "-" + uuid.mid(8, 4) + "-" + uuid.mid(12, 4) + "-" + uuid.mid(16, 4) + "-" + uuid.mid(20);
    }
    return uuid.size() == 36 ? uuid : QString();
}
}  // namespace

PlayerHeads* PlayerHeads::instance()
{
    static QPointer<PlayerHeads> s_instance;
    if (!s_instance) {
        s_instance = new PlayerHeads(APPLICATION);
    }
    return s_instance;
}

PlayerHeads::PlayerHeads(QObject* parent) : QObject(parent) {}

QIcon PlayerHeads::defaultHead() const
{
    return APPLICATION->icons()->getIcon("steve");
}

QString PlayerHeads::cachePath(const QString& uuid) const
{
    return FS::PathCombine(APPLICATION->dataRoot(), "cache", "heads", uuid + ".png");
}

QImage PlayerHeads::faceFromSkin(const QImage& skin, int size)
{
    if (skin.width() < 64 || skin.height() < 32) {
        return {};
    }
    QImage face = skin.copy(8, 8, 8, 8).convertToFormat(QImage::Format_ARGB32);
    QImage hat = skin.copy(40, 8, 8, 8).convertToFormat(QImage::Format_ARGB32);
    // old skins without transparency have a solid hat layer, which the game doesn't draw either
    bool transparent = false;
    for (int y = 0; y < hat.height() && !transparent; y++) {
        for (int x = 0; x < hat.width(); x++) {
            if (qAlpha(hat.pixel(x, y)) < 128) {
                transparent = true;
                break;
            }
        }
    }
    if (transparent) {
        QPainter painter(&face);
        painter.drawImage(0, 0, hat);
    }
    return face.scaled(size, size, Qt::IgnoreAspectRatio, Qt::FastTransformation);
}

QIcon PlayerHeads::head(const QString& rawUuid)
{
    const auto uuid = normalize(rawUuid);
    if (uuid.isEmpty()) {
        return defaultHead();
    }
    if (auto it = m_heads.find(uuid); it != m_heads.end()) {
        return it.value();
    }

    QFileInfo cached(cachePath(uuid));
    if (cached.exists()) {
        QImage image(cached.absoluteFilePath());
        if (!image.isNull()) {
            QIcon icon(QPixmap::fromImage(image));
            m_heads.insert(uuid, icon);
            // skins change; look again once in a while
            if (cached.lastModified().secsTo(QDateTime::currentDateTime()) > s_cacheSeconds && !m_done.contains(uuid)) {
                m_queue.append(uuid);
                fetchNext();
            }
            return icon;
        }
    }

    // offline mode UUIDs (version 3) don't belong to an account
    if (uuid.at(14) != '4') {
        m_heads.insert(uuid, defaultHead());
        return defaultHead();
    }
    if (!m_done.contains(uuid) && !m_queue.contains(uuid)) {
        m_queue.append(uuid);
        fetchNext();
    }
    return defaultHead();
}

void PlayerHeads::fetchNext()
{
    if ((m_job && m_job->isRunning()) || m_queue.isEmpty()) {
        return;
    }
    const auto uuid = m_queue.takeFirst();
    m_done.insert(uuid);

    auto profileUrl = QUrl("https://sessionserver.mojang.com/session/minecraft/profile/" + QString(uuid).remove('-'));
    auto [download, response] = Net::Download::makeByteArray(profileUrl);
    m_job.reset(new NetJob(tr("Look up skin"), APPLICATION->network()));
    m_job->addNetAction(download);
    m_response = response;
    connect(m_job.get(), &Task::finished, this, [this, uuid] {
        if (!m_job->wasSuccessful()) {
            finishFetch(uuid, {});
            return;
        }
        // properties: [{name: "textures", value: base64 of {textures: {SKIN: {url: ...}}}}]
        QUrl skinUrl;
        const auto properties = QJsonDocument::fromJson(*m_response).object().value("properties").toArray();
        for (const auto& property : properties) {
            const auto object = property.toObject();
            if (object.value("name").toString() != "textures") {
                continue;
            }
            const auto textures = QJsonDocument::fromJson(QByteArray::fromBase64(object.value("value").toString().toUtf8())).object();
            skinUrl = QUrl(textures.value("textures").toObject().value("SKIN").toObject().value("url").toString());
        }
        if (!skinUrl.isValid() || skinUrl.isEmpty()) {
            // the player uses one of the default skins
            finishFetch(uuid, {});
            return;
        }
        skinUrl.setScheme("https");
        auto [skinDownload, skinResponse] = Net::Download::makeByteArray(skinUrl);
        m_job.reset(new NetJob(tr("Download skin"), APPLICATION->network()));
        m_job->addNetAction(skinDownload);
        m_response = skinResponse;
        connect(m_job.get(), &Task::finished, this, [this, uuid] {
            QImage face;
            if (m_job->wasSuccessful()) {
                face = faceFromSkin(QImage::fromData(*m_response, "PNG"), s_headSize);
            }
            finishFetch(uuid, face);
        });
        m_job->start();
    });
    m_job->start();
}

void PlayerHeads::finishFetch(const QString& uuid, const QImage& face)
{
    if (!face.isNull()) {
        const auto path = cachePath(uuid);
        FS::ensureFilePathExists(path);
        face.save(path, "PNG");
        m_heads.insert(uuid, QIcon(QPixmap::fromImage(face)));
        emit headLoaded(uuid);
    } else if (!m_heads.contains(uuid)) {
        m_heads.insert(uuid, defaultHead());
    }
    // gently, one player after another
    QTimer::singleShot(200, this, &PlayerHeads::fetchNext);
}

}  // namespace Server
