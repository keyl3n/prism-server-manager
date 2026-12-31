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

#include "Panel.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>

#include "Application.h"
#include "BuildConfig.h"
#include "InstanceList.h"
#include "Routes.h"
#include "Theme.h"
#include "server/NetworkAddresses.h"
#include "settings/SettingsObject.h"

namespace Web {

namespace {

constexpr qint64 s_maxLogin = 4096;

Response redirectToPath(const QByteArray& path)
{
    Response response;
    response.status = 302;
    response.headers.emplaceBack("Location", path);
    return response;
}

}  // namespace

void Panel::registerSettings(SettingsObject* settings)
{
    settings->registerSetting("WebPanelEnabled", false);
    settings->registerSetting("WebPanelPort", defaultPort);
    // "any" or "local"
    settings->registerSetting("WebPanelAddress", "any");
    settings->registerSetting("WebPanelUsers", "[]");
    settings->registerSetting("WebPanelSecure", false);
    settings->registerSetting("WebPanelCertificate", "");
    settings->registerSetting("WebPanelKey", "");
}

Panel::Panel(SettingsObject* settings, FindServer findServer)
    : m_settings(settings), m_findServer(std::move(findServer)), m_services(std::make_unique<Services>())
{
    if (!m_findServer) {
        m_findServer = [](const QString& id) { return APPLICATION->instances()->getInstanceById(id); };
    }
    m_hashing.setMaxThreadCount(2);
    m_users = Users::fromJson(m_settings->get("WebPanelUsers").toString());
    m_services->panel = this;
    addSessionRoutes();
    addServerListRoutes(m_router, *m_services);
    addServerRoutes(m_router, *m_services);
    addConsoleRoutes(m_router, *m_services);
    addSoftwareRoutes(m_router, *m_services);
    addPropertiesRoutes(m_router, *m_services);
    addPlayerRoutes(m_router, *m_services);
    addLuckPermsRoutes(m_router, *m_services);
    addContentRoutes(m_router, *m_services);
    addDownloadRoutes(m_router, *m_services);
    addWorldRoutes(m_router, *m_services);
    addConfigRoutes(m_router, *m_services);
    addBackupRoutes(m_router, *m_services);
    addScheduleRoutes(m_router, *m_services);
    addSettingsRoutes(m_router, *m_services);
    addLogRoutes(m_router, *m_services);
    addPanelRoutes(m_router, *m_services);
}

Panel::~Panel()
{
    // answers that are still on their way must not find half of this gone
    if (m_server) {
        m_server->close();
    }
    m_hashing.waitForDone();
}

// --- starting and stopping --------------------------------------------------------------------------------------------------

void Panel::applySettingsSoon()
{
    using namespace std::chrono_literals;
    QTimer::singleShot(500ms, this, &Panel::applySettings);
}

void Panel::applySettings()
{
    m_problem.clear();
    m_secure = false;
    m_server.reset();
    if (!m_settings->get("WebPanelEnabled").toBool()) {
        m_sessions.clear();
        emit stateChanged();
        return;
    }
    std::optional<QSslConfiguration> tls;
    if (m_users.isEmpty()) {
        m_problem = tr("Add a login first.");
    } else if (m_settings->get("WebPanelSecure").toBool()) {
        tls = loadCertificate(m_settings->get("WebPanelCertificate").toString(), m_settings->get("WebPanelKey").toString(), m_problem);
    }
    if (m_problem.isEmpty()) {
        const int port = m_settings->get("WebPanelPort").toInt();
        const bool local = m_settings->get("WebPanelAddress").toString() == "local";
        m_server = std::make_unique<HttpServer>([this](const Request& request) { return admit(request); },
                                                [this](const Request& request, const Reply& reply) { handle(request, reply); });
        if (port < 1 || port > 65535) {
            m_problem = tr("%1 is not a port.").arg(port);
        } else if (!m_server->listen(local ? QHostAddress(QHostAddress::LocalHost) : QHostAddress(QHostAddress::Any), port, tls)) {
            m_problem = tr("Port %1 can't be used: %2").arg(port).arg(m_server->errorString());
        }
        m_secure = tls.has_value();
    }
    if (!m_problem.isEmpty()) {
        m_server.reset();
        qWarning() << "The web panel can't start:" << m_problem;
    } else {
        qInfo() << "The web panel listens on port" << m_server->port();
    }
    emit stateChanged();
}

bool Panel::isListening() const
{
    return m_server && m_server->isListening();
}

QStringList Panel::addresses() const
{
    if (!isListening()) {
        return {};
    }
    const auto scheme = m_secure ? QString("https") : QString("http");
    QStringList hosts{ "localhost" };
    if (m_settings->get("WebPanelAddress").toString() != "local") {
        hosts += Server::localAddresses();
    }
    QStringList result;
    for (const auto& host : hosts) {
        result << QString("%1://%2:%3").arg(scheme, host).arg(m_server->port());
    }
    return result;
}

std::optional<QSslConfiguration> Panel::loadCertificate(const QString& certificate, const QString& key, QString& error)
{
    if (!QSslSocket::supportsSsl()) {
        error = tr("Encrypted connections aren't supported by this build.");
        return std::nullopt;
    }
    QFile certificateFile(certificate);
    if (certificate.isEmpty() || !certificateFile.open(QFile::ReadOnly)) {
        error = tr("The certificate file can't be read.");
        return std::nullopt;
    }
    const auto chain = QSslCertificate::fromData(certificateFile.readAll(), QSsl::Pem);
    if (chain.isEmpty() || chain.first().isNull()) {
        error = tr("There is no certificate in the certificate file. It has to be a PEM file.");
        return std::nullopt;
    }
    QFile keyFile(key);
    if (key.isEmpty() || !keyFile.open(QFile::ReadOnly)) {
        error = tr("The key file can't be read.");
        return std::nullopt;
    }
    const auto keyData = keyFile.readAll();
    QSslKey privateKey;
    for (const auto algorithm : { QSsl::Rsa, QSsl::Ec }) {
        privateKey = QSslKey(keyData, algorithm, QSsl::Pem, QSsl::PrivateKey);
        if (!privateKey.isNull()) {
            break;
        }
    }
    if (privateKey.isNull()) {
        error = tr("There is no private key in the key file. It has to be a PEM file without a password.");
        return std::nullopt;
    }
    auto configuration = QSslConfiguration::defaultConfiguration();
    configuration.setLocalCertificateChain(chain);
    configuration.setPrivateKey(privateKey);
    configuration.setPeerVerifyMode(QSslSocket::VerifyNone);
    configuration.setProtocol(QSsl::TlsV1_2OrLater);
    return configuration;
}

// --- logins -------------------------------------------------------------------------------------------------------------------

Users Panel::users() const
{
    return m_users;
}

void Panel::setUsers(const Users& users)
{
    for (const auto& old : m_users.all()) {
        const auto* now = users.find(old.name);
        if (!now || now->hash != old.hash) {
            m_sessions.removeUser(old.name);
        }
    }
    m_users = users;
    m_settings->set("WebPanelUsers", users.toJson());
    emit usersChanged();
}

void Panel::serverAdded(const QString& id)
{
    m_newServer = id;
    if (auto users = m_users; users.forgetServer(id)) {
        setUsers(users);
    }
}

void Panel::shareNewServer(const QString& user)
{
    if (auto users = m_users; users.shareServer(user, m_newServer)) {
        setUsers(users);
    }
}

void Panel::serverRenamed(const QString& oldId, const QString& newId)
{
    if (auto users = m_users; users.renameServer(oldId, newId)) {
        setUsers(users);
    }
}

QByteArray Panel::cookieName() const
{
    // cookies don't know about ports, so two managers on one computer would log each other out
    return "psm_session_" + QByteArray::number(port());
}

/// Reverse proxies on this computer tell whom they speak for
QString Panel::clientAddress(const Request& request)
{
    if (request.peer.isLoopback()) {
        // the last entry is the one the proxy added itself
        const QHostAddress forwarded(QString::fromLatin1(request.header("x-forwarded-for").split(',').last().trimmed()));
        if (!forwarded.isNull()) {
            return forwarded.toString();
        }
    }
    bool isIPv4 = false;
    const auto ipv4 = request.peer.toIPv4Address(&isIPv4);
    if (isIPv4) {
        return QHostAddress(ipv4).toString();
    }
    // one connection gets a whole network of IPv6 addresses
    const auto subnet = request.peer.toIPv6Address();
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(&subnet), 8).toHex());
}

bool Panel::isEncrypted(const Request& request)
{
    return request.secure || (request.peer.isLoopback() && request.header("x-forwarded-proto").toLower() == "https");
}

bool Panel::isSameOrigin(const Request& request)
{
    // browsers send it with every POST. Programs that don't are no danger: they don't carry around anybody's cookies.
    const auto origin = request.header("origin");
    if (origin.isEmpty()) {
        return request.header("sec-fetch-site").isEmpty() || request.header("sec-fetch-site") == "same-origin";
    }
    const auto host = QUrl(QString::fromUtf8(origin)).authority().toLower();
    return !host.isEmpty() && (host == QString::fromUtf8(request.header("host")).toLower() ||
                               host == QString::fromUtf8(request.header("x-forwarded-host")).toLower());
}

Panel::Access Panel::authorize(const Request& request)
{
    Access access;
    const auto refuse = [&access](int status, const QString& message) {
        access.refusal = Response::error(status, message);
        return access;
    };
    access.session = m_sessions.find(request.cookie(cookieName()));
    access.user = access.session ? m_users.find(access.session->user) : nullptr;
    if (!access.user) {
        return refuse(401, tr("You're not logged in."));
    }
    access.match = m_router.find(request.method, request.path);
    if (!access.match.route) {
        return access.match.wrongMethod ? refuse(405, tr("That's not how it works.")) : refuse(404, tr("There is nothing here."));
    }
    if (access.user->role < access.match.route->role) {
        return refuse(403, access.match.route->role == Role::Admin ? tr("Only admins may do that.") : tr("Your login may only look at things."));
    }
    if (access.match.route->addsServer && !access.user->mayAddServers()) {
        return refuse(403, tr("Your login may not add servers."));
    }
    if (access.match.route->deletesServer && !access.user->mayDeleteServers()) {
        return refuse(403, tr("Your login may not delete servers."));
    }
    if (request.changesSomething() &&
        (!isSameOrigin(request) || !equalsInConstantTime(request.header("x-csrf-token"), access.session->csrf))) {
        return refuse(403, tr("The request didn't come from the web panel. Reload the page and try again."));
    }
    if (const auto id = access.match.path.constFind("server"); id != access.match.path.constEnd()) {
        // nobody can tell apart whether a server is hidden from them or doesn't exist
        const auto limit = access.user->limit();
        access.server = limit && !limit->contains(*id) ? nullptr : m_findServer(*id);
        if (!access.server) {
            return refuse(404, tr("This server doesn't exist (any more)."));
        }
    }
    return access;
}

Admission Panel::admit(const Request& request)
{
    Admission admission;
    if (request.method != "GET" && request.method != "HEAD" && request.method != "POST") {
        admission.refusal = Response::error(405, tr("That's not how it works."));
        return admission;
    }
    if (request.path == "/api/login") {
        admission.maxBody = s_maxLogin;
        return admission;
    }
    if (!request.path.startsWith("/api/")) {
        return admission;
    }
    // nobody gets to send anything large before it is clear that they may
    const auto access = authorize(request);
    admission.refusal = access.refusal;
    if (!admission.refusal && request.changesSomething()) {
        admission.toFile = access.match.route->upload;
        admission.maxBody = admission.toFile ? Router::maxUpload : Router::maxJson;
    }
    return admission;
}

void Panel::handle(const Request& request, const Reply& reply)
{
    if (request.path == "/api/login") {
        logIn(request, reply);
        return;
    }
    if (!request.path.startsWith("/api/")) {
        reply(resource(request));
        return;
    }
    // an upload may take long enough for the login to be deleted
    const auto access = authorize(request);
    if (access.refusal) {
        reply(*access.refusal);
        return;
    }
    auto call = std::make_shared<Call>(request, reply);
    call->user = access.user->name;
    call->role = access.user->role;
    call->servers = access.user->limit();
    call->mayAddServers = access.user->mayAddServers();
    call->mayDeleteServers = access.user->mayDeleteServers();
    call->path = access.match.path;
    call->server = access.server;
    if (!request.body.isEmpty()) {
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(request.body, &error);
        if (!document.isObject()) {
            call->fail(400, tr("The request is broken."));
            return;
        }
        call->body = document.object();
    }
    access.match.route->handler(call);
}

QJsonObject Panel::describeSession(const User& user, const Sessions::Session& session) const
{
    return { { "user", user.name },
             { "role", toId(user.role) },
             { "csrf", QString::fromLatin1(session.csrf) },
             { "app", BuildConfig.LAUNCHER_DISPLAYNAME },
             { "version", BuildConfig.printableVersionString() } };
}

void Panel::logIn(const Request& request, const Reply& reply)
{
    if (request.method != "POST") {
        reply(Response::error(405, tr("That's not how it works.")));
        return;
    }
    if (!isSameOrigin(request)) {
        reply(Response::error(403, tr("The request didn't come from the web panel. Reload the page and try again.")));
        return;
    }
    const auto address = clientAddress(request);
    if (const auto wait = m_guard.waitSeconds(address); wait > 0) {
        reply(Response::error(429, tr("Too many wrong passwords. Try again in %n minute(s).", "", static_cast<int>((wait + 59) / 60))));
        return;
    }
    if (m_waitingLogins >= 8) {
        reply(Response::error(429, tr("Too many people are logging in right now. Try again in a moment.")));
        return;
    }
    const auto body = QJsonDocument::fromJson(request.body).object();
    const auto name = body["username"].toString();
    const auto password = body["password"].toString();
    const auto* user = m_users.find(name);
    const auto hash = user ? user->hash : QByteArray();
    // counted before the result is there, so many attempts at once don't get around it
    m_guard.failed(address);
    m_waitingLogins++;
    m_hashing.start([this, password, hash, name, address, reply, request] {
        const bool right = verifyPassword(password, hash);
        QMetaObject::invokeMethod(this, [this, right, hash, name, address, reply, request] {
            m_waitingLogins--;
            // the login may have been changed in the meantime
            const auto* user = m_users.find(name);
            if (!right || !user || user->hash != hash) {
                qWarning() << "Somebody at" << address << "tried to log in to the web panel with a wrong username or password";
                reply(Response::error(401, tr("The username or password is wrong.")));
                return;
            }
            m_guard.succeeded(address);
            m_sessions.remove(request.cookie(cookieName()));
            const auto token = m_sessions.create(user->name, address);
            auto response = Response::json(describeSession(*user, *m_sessions.find(token)));
            QByteArray cookie = cookieName() + "=" + token + "; Path=/; HttpOnly; SameSite=Strict";
            if (isEncrypted(request)) {
                cookie += "; Secure";
            }
            response.headers.emplaceBack("Set-Cookie", cookie);
            qInfo() << user->name << "logged in to the web panel from" << address;
            reply(response);
        });
    });
}

void Panel::addSessionRoutes()
{
    m_router.get("/api/session", [this](const CallPtr& call) {
        const auto* session = m_sessions.find(call->request.cookie(cookieName()));
        call->ok(describeSession(*m_users.find(call->user), *session));
    });

    // everybody may log out, so this can't be a POST for those with write access. The token makes sure they mean it.
    m_router.get("/api/logout", [this](const CallPtr& call) {
        const auto cookie = call->request.cookie(cookieName());
        const auto* session = m_sessions.find(cookie);
        if (!equalsInConstantTime(call->parameter("token").toLatin1(), session->csrf)) {
            call->fail(403, tr("The request didn't come from the web panel. Reload the page and try again."));
            return;
        }
        m_sessions.remove(cookie);
        auto response = Response::json({});
        response.headers.emplaceBack("Set-Cookie", cookieName() + "=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
        call->send(response);
    });

    m_router.get("/api/icon/:name", [](const CallPtr& call) {
        Response response;
        response.type = "image/png";
        response.body = Theme::icon(call->path["name"], Theme::iconSize(call->parameter("size").toInt()));
        if (response.body.isEmpty()) {
            call->fail(404, tr("There is no such icon."));
            return;
        }
        response.headers.emplaceBack("Cache-Control", "private, max-age=3600");
        call->send(response);
    });
}

// --- files --------------------------------------------------------------------------------------------------------------------

/// The parts of the page itself, which are the same for everybody and hold no secrets
Response Panel::resource(const Request& request) const
{
    static const QRegularExpression s_safe(R"(^(?:/[\w\-]+)*/[\w\-]+\.(?:html|js|css)$)");
    Response response;
    if (request.path == "/theme.css") {
        response.type = "text/css; charset=utf-8";
        response.body = Theme::stylesheet();
    } else if (request.path == "/logo.png" || request.path == "/favicon.ico") {
        response.type = "image/png";
        response.body = Theme::toPng(APPLICATION->logo(), 64);
    } else {
        const auto path = request.path == "/" ? QString("/index.html") : request.path;
        if (path == "/index.html" && request.path != "/") {
            return redirectToPath("/");
        }
        QFile file(":/web" + path);
        if (!s_safe.match(path).hasMatch() || !file.open(QFile::ReadOnly)) {
            return Response::error(404, tr("There is nothing here."));
        }
        response.body = file.readAll();
        response.type = path.endsWith(".js") ? "text/javascript; charset=utf-8" : path.endsWith(".css") ? "text/css; charset=utf-8" : "text/html; charset=utf-8";
    }
    // the browser asks every time, but only gets what changed
    const auto tag = '"' + QCryptographicHash::hash(response.body, QCryptographicHash::Sha1).toHex() + '"';
    response.headers.emplaceBack("ETag", tag);
    response.headers.emplaceBack("Cache-Control", "no-cache");
    if (request.header("if-none-match") == tag) {
        response.status = 304;
        response.body.clear();
    }
    return response;
}

}  // namespace Web
