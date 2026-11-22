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

#include "ServerDetection.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <limits>
#include <optional>

#include "Commandline.h"
#include "FileSystem.h"
#include "Version.h"
#include "archive/ArchiveReader.h"
#include "server/ServerProperties.h"

namespace Server {

namespace {

#ifdef Q_OS_WIN
const QString s_argsFile = "win_args.txt";
const QString s_bedrockExecutable = "bedrock_server.exe";
#else
const QString s_argsFile = "unix_args.txt";
const QString s_bedrockExecutable = "bedrock_server";
#endif

QByteArray readSmallFile(const QString& path, qint64 limit = 1024 * 1024)
{
    QFile file(path);
    if (file.size() > limit || !file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

/// The main section of a JAR manifest
QHash<QString, QString> parseManifest(const QByteArray& data)
{
    QHash<QString, QString> result;
    QString key;
    for (auto line : QString::fromUtf8(data).split('\n')) {
        if (line.endsWith('\r')) {
            line.chop(1);
        }
        if (line.isEmpty()) {
            break;  // the per-entry sections follow
        }
        if (line.startsWith(' ')) {
            if (!key.isEmpty()) {
                result[key] += line.mid(1);
            }
            continue;
        }
        auto colon = line.indexOf(':');
        if (colon <= 0) {
            continue;
        }
        key = line.left(colon).trimmed();
        result[key] = line.mid(colon + 1).trimmed();
    }
    return result;
}

/// The files in a server JAR that tell what it is
struct Jar {
    QString name;
    QHash<QString, QString> manifest;
    QJsonObject versionJson;   //!< version.json of Mojang's server (also in Paperclip JARs)
    QString listedVersion;     //!< version in META-INF/versions.list (bundler and Paperclip JARs)
    QString listedFile;        //!< file name in META-INF/versions.list ("paper-26.3.jar")
    ServerProperties install;  //!< install.properties of the Fabric server launcher
    ServerProperties patch;    //!< patch.properties of old Paperclip JARs

    QString mainClass() const { return manifest.value("Main-Class"); }
    QString minecraftVersion() const
    {
        auto id = versionJson.value("id").toString();
        if (!id.isEmpty()) {
            return id;
        }
        if (!listedVersion.isEmpty()) {
            return listedVersion;
        }
        return patch.value("version");
    }
    int javaMajor() const { return versionJson.value("java_version").toInt(); }
};

Jar readJar(const QString& path, bool manifestOnly = false)
{
    static const QSet<QString> s_wanted{ "META-INF/MANIFEST.MF", "version.json", "META-INF/versions.list", "install.properties",
                                         "patch.properties" };
    Jar jar;
    jar.name = QFileInfo(path).fileName();
    int found = 0;
    MMCZip::ArchiveReader reader(path);
    reader.parse([&](MMCZip::ArchiveReader::File* file, bool& stop) {
        const auto name = file->filename();
        if (!s_wanted.contains(name)) {
            return true;
        }
        const auto data = file->readAll();
        if (name == "META-INF/MANIFEST.MF") {
            jar.manifest = parseManifest(data);
            if (manifestOnly) {
                stop = true;
            }
        } else if (name == "version.json") {
            jar.versionJson = QJsonDocument::fromJson(data).object();
        } else if (name == "META-INF/versions.list") {
            // "<sha256>\t<version>\t<path>"
            auto columns = QString::fromUtf8(data).split('\n').first().trimmed().split('\t');
            if (columns.size() >= 3) {
                jar.listedVersion = columns[1];
                jar.listedFile = QFileInfo(columns[2]).fileName();
            }
        } else if (name == "install.properties") {
            jar.install = ServerProperties::parse(data);
        } else if (name == "patch.properties") {
            jar.patch = ServerProperties::parse(data);
        }
        if (++found == s_wanted.size()) {
            stop = true;
        }
        return true;
    });
    return jar;
}

/// The highest version among the subfolders of a folder
QString highestSubfolder(const QString& path)
{
    auto names = QDir(path).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    if (names.isEmpty()) {
        return {};
    }
    return *std::max_element(names.begin(), names.end(), [](const QString& a, const QString& b) { return Version(a) < Version(b); });
}

/// The build in version_history.json, which Bukkit based servers write: "1.21.10-130-8043efd (MC: 1.21.10)" or
/// "git-Paper-794 (MC: 1.16.5)"
QString versionHistoryBuild(const QString& dir, const QString& minecraftVersion)
{
    auto current =
        QJsonDocument::fromJson(readSmallFile(FS::PathCombine(dir, "version_history.json"))).object().value("currentVersion").toString();
    static const QRegularExpression s_mc(R"(\(MC: ([^)]+)\))");
    auto mc = s_mc.match(current);
    if (!mc.hasMatch() || mc.captured(1) != minecraftVersion) {
        return {};
    }
    static const QRegularExpression s_build(R"(^(?:git-[A-Za-z]+-(\d+)|[^\s-]+-(\d+)-))");
    auto build = s_build.match(current);
    if (!build.hasMatch()) {
        return {};
    }
    return build.captured(1).isEmpty() ? build.captured(2) : build.captured(1);
}

struct StartScript {
    QString jar;      //!< the JAR after -jar
    QString argFile;  //!< the Forge/NeoForge arguments file (@libraries/.../win_args.txt)
    int minMemory = 0;
    int maxMemory = 0;
    QStringList jvmArgs;
};

void addJvmArgs(const QStringList& args, StartScript& script)
{
    for (const auto& arg : args) {
        // variables of the script can't be resolved here
        if (arg.contains('%') || arg.contains('$')) {
            continue;
        }
        if (arg.startsWith("-Xmx")) {
            script.maxMemory = parseMemorySize(arg.mid(4));
        } else if (arg.startsWith("-Xms")) {
            script.minMemory = parseMemorySize(arg.mid(4));
        } else if (arg.startsWith('-') && !script.jvmArgs.contains(arg)) {
            script.jvmArgs << arg;
        }
    }
}

bool isJavaCommand(QString token)
{
    token = QDir::fromNativeSeparators(token).section('/', -1).toLower();
    if (token.endsWith(".exe")) {
        token.chop(4);
    }
    return token == "java" || token == "javaw";
}

/// Reads the java command line of the scripts that started the server
StartScript readStartScripts(const QString& dir)
{
    StartScript result;

    auto scripts = QDir(dir).entryInfoList({ "*.bat", "*.cmd", "*.sh", "*.command" }, QDir::Files, QDir::Name);
    // scripts of this platform first, then the usual names
    auto rank = [](const QFileInfo& info) {
        const auto suffix = info.suffix().toLower();
#ifdef Q_OS_WIN
        const bool native = suffix == "bat" || suffix == "cmd";
#else
        const bool native = suffix == "sh" || suffix == "command";
#endif
        const auto name = info.completeBaseName().toLower();
        const bool usual = name.startsWith("start") || name.startsWith("run") || name.startsWith("launch");
        return (native ? 0 : 2) + (usual ? 0 : 1);
    };
    std::stable_sort(scripts.begin(), scripts.end(), [&rank](const QFileInfo& a, const QFileInfo& b) { return rank(a) < rank(b); });

    static const QRegularExpression s_continuation(R"([\^\\][ \t]*\r?\n)");
    bool found = false;
    for (const auto& script : scripts) {
        auto text = QString::fromUtf8(readSmallFile(script.absoluteFilePath(), 64 * 1024));
        text.replace(s_continuation, " ");
        for (auto line : text.split('\n')) {
            line = line.trimmed().replace('\t', ' ');
            if (line.startsWith('@')) {
                line = line.mid(1);
            }
            static const QRegularExpression s_skip(R"(^(?:#|::|(?:rem|echo|title|set|printf|read|pause)\b))",
                                                   QRegularExpression::CaseInsensitiveOption);
            if (line.isEmpty() || s_skip.match(line).hasMatch()) {
                continue;
            }
            auto tokens = Commandline::splitArgs(line);
            auto java = std::find_if(tokens.begin(), tokens.end(), isJavaCommand);
            if (java == tokens.end()) {
                continue;
            }
            QStringList jvmArgs;
            for (auto it = java + 1; it != tokens.end(); ++it) {
                const auto& token = *it;
                if (token == "-jar") {
                    if (it + 1 != tokens.end()) {
                        result.jar = QDir::fromNativeSeparators(*(it + 1)).section('/', -1);
                    }
                    break;
                }
                if (token.startsWith('@')) {
                    auto file = QDir::fromNativeSeparators(token.mid(1));
                    if (file.endsWith("_args.txt") && !file.endsWith("user_jvm_args.txt")) {
                        result.argFile = file;
                        break;
                    }
                    continue;  // user_jvm_args.txt is read below
                }
                if (!token.startsWith('-')) {
                    break;  // the main class
                }
                jvmArgs << token;
            }
            addJvmArgs(jvmArgs, result);
            found = true;
            break;
        }
        if (found) {
            break;
        }
    }

    // Forge and NeoForge keep the JVM arguments in a file of their own
    auto userArgs = QString::fromUtf8(readSmallFile(FS::PathCombine(dir, "user_jvm_args.txt"), 64 * 1024));
    for (auto line : userArgs.split('\n')) {
        line = line.trimmed();
        if (!line.isEmpty() && !line.startsWith('#')) {
            addJvmArgs(Commandline::splitArgs(line), result);
        }
    }
    return result;
}

struct Candidate {
    DetectedServer server;
    int priority = 0;
};

/// The Minecraft version of a server that runs on top of Mojang's server JAR (Fabric, Quilt)
QString minecraftVersionOfFolder(const QString& dir, const QList<Jar>& jars)
{
    for (const auto& jar : jars) {
        auto main = jar.mainClass();
        if (main == "net.minecraft.bundler.Main" || main.startsWith("net.minecraft.server.")) {
            auto version = jar.minecraftVersion();
            if (!version.isEmpty()) {
                return version;
            }
        }
    }
    auto version = highestSubfolder(FS::PathCombine(dir, "versions"));
    if (!version.isEmpty()) {
        return version;
    }
    return highestSubfolder(FS::PathCombine(dir, "libraries/net/minecraft/server"));
}

std::optional<Candidate> identifyJar(const QString& dir, const Jar& jar, const QList<Jar>& jars)
{
    const auto main = jar.mainClass();
    const auto lower = jar.name.toLower();

    Candidate candidate;
    candidate.priority = 3;
    auto& server = candidate.server;
    server.launchMode = "jar";
    server.launchFile = jar.name;
    server.javaMajor = jar.javaMajor();

    if (main == "net.fabricmc.installer.ServerLauncher") {
        // the Fabric server launcher downloads Minecraft and the loader itself
        server.type = Type::Fabric;
        server.version = jar.install.value("game-version");
        server.build = jar.install.value("fabric-loader-version");
    } else if (main.startsWith("net.fabricmc.loader")) {
        // fabric-server-launch.jar of the Fabric installer
        server.type = Type::Fabric;
        server.version = minecraftVersionOfFolder(dir, jars);
        server.build = highestSubfolder(FS::PathCombine(dir, "libraries/net/fabricmc/fabric-loader"));
    } else if (main.startsWith("org.quiltmc.loader")) {
        server.type = Type::Quilt;
        server.version = minecraftVersionOfFolder(dir, jars);
        server.build = highestSubfolder(FS::PathCombine(dir, "libraries/org/quiltmc/quilt-loader"));
    } else if (main.startsWith("io.papermc.paperclip")) {
        // Paper and its forks
        auto product = jar.listedFile.section('-', 0, 0).toLower();
        if (product.isEmpty()) {
            product = lower.section('-', 0, 0).section('.', 0, 0);
        }
        server.version = jar.minecraftVersion();
        if (product == "paper") {
            server.type = Type::Paper;
        } else if (product == "folia") {
            server.type = Type::Folia;
        } else if (product == "purpur") {
            server.type = Type::Purpur;
        } else {
            server.type = Type::Custom;
            candidate.priority = 2;
            return candidate;
        }
        // "paper-26.3-235.jar" as downloaded from PaperMC
        QRegularExpression fileName(QString("^%1-%2-(\\d+)\\.jar$").arg(product, QRegularExpression::escape(server.version)),
                                    QRegularExpression::CaseInsensitiveOption);
        if (auto match = fileName.match(jar.name); match.hasMatch()) {
            server.build = match.captured(1);
        }
        // the server JAR Paperclip unpacked on the last start
        if (server.build.isEmpty() && !jar.listedFile.isEmpty()) {
            auto unpacked = FS::PathCombine(dir, "versions", server.version, jar.listedFile);
            if (QFileInfo::exists(unpacked)) {
                server.build = readJar(unpacked, true).manifest.value("Build-Number");
            }
        }
        if (server.build.isEmpty()) {
            server.build = versionHistoryBuild(dir, server.version);
        }
    } else if (main == "com.velocitypowered.proxy.Velocity") {
        server.type = Type::Velocity;
        // "3.4.0-SNAPSHOT (git-8b33e2fd-b500)"
        auto version = jar.manifest.value("Implementation-Version");
        server.version = version.section(' ', 0, 0);
        static const QRegularExpression s_build(R"(-b(\d+)\))");
        server.build = s_build.match(version).captured(1);
    } else if (main == "net.minecraft.bundler.Main" || main == "net.minecraft.server.Main" ||
               main == "net.minecraft.server.MinecraftServer") {
        server.type = Type::Vanilla;
        server.version = jar.minecraftVersion();
        static const QRegularExpression s_old(R"(^minecraft_server\.(.+)\.jar$)", QRegularExpression::CaseInsensitiveOption);
        if (auto match = s_old.match(jar.name); server.version.isEmpty() && match.hasMatch()) {
            server.version = match.captured(1);
        }
        // Fabric and Quilt servers keep Mojang's server next to their own launcher
        candidate.priority = 1;
    } else if (main.startsWith("org.bukkit.craftbukkit")) {
        if (jar.manifest.value("Brand-Id").startsWith("papermc:")) {
            // a Paper server JAR without Paperclip around it
            server.type = Type::Paper;
            server.version = jar.manifest.value("Implementation-Version").section('-', 0, 0);
            server.build = jar.manifest.value("Build-Number");
        } else {
            server.type = lower.startsWith("craftbukkit") ? Type::Bukkit : Type::Spigot;
            server.version = jar.minecraftVersion();
            static const QRegularExpression s_name(R"(^(?:spigot|craftbukkit)-(\d[^-]*)(?:-.*)?\.jar$)",
                                                   QRegularExpression::CaseInsensitiveOption);
            if (auto match = s_name.match(jar.name); server.version.isEmpty() && match.hasMatch()) {
                server.version = match.captured(1);
            }
        }
    } else if (lower.startsWith("forge-") || main.contains("minecraftforge")) {
        // the runnable JAR of older Forge versions, or the shim JAR of new ones
        static const QRegularExpression s_name(R"(^forge-(\d[^-]*-.+?)(?:-(?:universal|shim|server))?\.jar$)",
                                               QRegularExpression::CaseInsensitiveOption);
        auto match = s_name.match(jar.name);
        server.type = Type::Forge;
        if (match.hasMatch()) {
            server.build = match.captured(1);
            server.version = server.build.section('-', 0, 0);
        }
    } else {
        // BungeeCord, Waterfall, other forks and anything else
        server.type = Type::Custom;
        candidate.priority = main.isEmpty() ? 0 : 1;
    }
    return candidate;
}

}  // namespace

int parseMemorySize(const QString& size)
{
    static const QRegularExpression s_size(R"(^(\d+)([kKmMgGtT]?)$)");
    auto match = s_size.match(size.trimmed());
    if (!match.hasMatch()) {
        return 0;
    }
    qint64 value = match.captured(1).toLongLong();
    const auto unit = match.captured(2).toLower();
    switch (unit.isEmpty() ? 0 : unit.front().unicode()) {
        case 'k':
            value /= 1024;
            break;
        case 'm':
            break;
        case 'g':
            value *= 1024;
            break;
        case 't':
            value *= 1024 * 1024;
            break;
        default:  // bytes
            value /= 1024 * 1024;
            break;
    }
    return static_cast<int>(std::clamp<qint64>(value, 0, std::numeric_limits<int>::max()));
}

QString neoForgeMinecraftVersion(const QString& neoForgeVersion)
{
    // NeoForge for 1.20.1 still used Forge's version scheme
    if (neoForgeVersion.contains('-')) {
        return neoForgeVersion.section('-', 0, 0);
    }
    auto parts = neoForgeVersion.split('.');
    bool ok = false;
    int major = parts.value(0).toInt(&ok);
    if (!ok || parts.size() < 3) {
        return {};
    }
    // since 26.1 the version starts with the full Minecraft version: 26.1.0.12 is for 26.1, 26.1.1.3 for 26.1.1
    if (major >= 26) {
        auto version = parts[0] + "." + parts[1];
        if (parts.size() >= 4 && parts[2] != "0") {
            version += "." + parts[2];
        }
        return version;
    }
    // before that, it left out the "1.": 21.1.77 is for 1.21.1, 21.0.167 for 1.21
    auto version = "1." + parts[0];
    if (parts[1] != "0") {
        version += "." + parts[1];
    }
    return version;
}

bool looksLikeServerFolder(const QString& dir)
{
    QDir folder(dir);
    for (const auto& marker : { "server.properties", "eula.txt", "velocity.toml", "bedrock_server.exe", "bedrock_server" }) {
        if (folder.exists(marker)) {
            return true;
        }
    }
    // a server that never ran yet: its JAR, and the folders it loads
    if (folder.entryList({ "*.jar" }, QDir::Files).isEmpty()) {
        return false;
    }
    for (const auto& sub : { "libraries", "plugins", "mods", "world", "versions" }) {
        if (QFileInfo(folder.filePath(sub)).isDir()) {
            return true;
        }
    }
    return false;
}

bool archiveHoldsServer(const QString& archive)
{
    static const QSet<QString> s_markers{ "instance.cfg",  "server.properties",  "eula.txt",
                                          "velocity.toml", "bedrock_server.exe", "bedrock_server" };
    bool found = false;
    MMCZip::ArchiveReader reader(archive);
    reader.parse([&found](MMCZip::ArchiveReader::File* file, bool& stop) {
        if (s_markers.contains(QFileInfo(file->filename()).fileName())) {
            found = true;
            stop = true;
        }
        return true;
    });
    return found;
}

QString findServerFolder(const QString& dir)
{
    if (looksLikeServerFolder(dir)) {
        return dir;
    }
    QString found;
    for (const auto& sub : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
        if (looksLikeServerFolder(sub.absoluteFilePath())) {
            if (!found.isEmpty()) {
                return {};  // several servers; let the user pick one
            }
            found = sub.absoluteFilePath();
        }
    }
    return found;
}

DetectedServer detectServer(const QString& dir)
{
    const auto script = readStartScripts(dir);

    QList<Candidate> candidates;

    // Bedrock Dedicated Server
    if (QFileInfo::exists(FS::PathCombine(dir, s_bedrockExecutable))) {
        Candidate bedrock;
        bedrock.server.type = Type::Bedrock;
        bedrock.server.launchMode = "native";
        bedrock.server.launchFile = s_bedrockExecutable;
        bedrock.priority = 5;
        candidates << bedrock;
    }

    // Forge 1.17+ and NeoForge: started with an arguments file the installer wrote
    struct ArgsLocation {
        QString path;
        Type type;
    };
    for (const auto& [path, type] : { ArgsLocation{ "libraries/net/minecraftforge/forge", Type::Forge },
                                      ArgsLocation{ "libraries/net/neoforged/neoforge", Type::NeoForge },
                                      ArgsLocation{ "libraries/net/neoforged/forge", Type::NeoForge } }) {
        auto versions = QDir(FS::PathCombine(dir, path)).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        // newest first, so it wins when nothing says which one is used
        std::sort(versions.begin(), versions.end(), [](const QString& a, const QString& b) { return Version(b) < Version(a); });
        for (const auto& version : versions) {
            const auto relative = path + "/" + version + "/" + s_argsFile;
            if (!QFileInfo::exists(FS::PathCombine(dir, relative))) {
                continue;
            }
            Candidate candidate;
            candidate.server.type = type;
            candidate.server.build = version;
            candidate.server.launchMode = "argfile";
            candidate.server.launchFile = relative;
            if (type == Type::Forge) {
                candidate.server.version = version.section('-', 0, 0);
            } else {
                candidate.server.version = neoForgeMinecraftVersion(version);
            }
            candidate.priority = 3;
            if (!script.argFile.isEmpty() && script.argFile.contains("/" + version + "/")) {
                candidate.priority += 10;
            }
            candidates << candidate;
        }
    }

    // the JARs in the server folder
    QList<Jar> jars;
    for (const auto& file : QDir(dir).entryInfoList({ "*.jar" }, QDir::Files, QDir::Name)) {
        if (file.fileName().contains("installer", Qt::CaseInsensitive)) {
            continue;
        }
        jars << readJar(file.absoluteFilePath());
    }
    for (const auto& jar : jars) {
        auto candidate = identifyJar(dir, jar, jars);
        if (!candidate) {
            continue;
        }
        if (jar.name.compare(script.jar, Qt::CaseInsensitive) == 0) {
            candidate->priority += 10;
        }
        candidates << *candidate;
    }

    DetectedServer result;
    int best = -1;
    for (const auto& candidate : candidates) {
        if (candidate.priority > best) {
            best = candidate.priority;
            result = candidate.server;
        }
    }

    // a server we can't install ourselves without knowing its version is run as it is
    if (isJava(result.type) && result.type != Type::Custom && result.version.isEmpty()) {
        result.type = Type::Custom;
        result.build.clear();
    }
    if (result.type == Type::Custom) {
        result.version.clear();
        result.build.clear();
    }

    // the Java version of Mojang's server JAR, if the server's own JAR doesn't say
    if (result.javaMajor <= 0 && !result.version.isEmpty()) {
        for (const auto& jar : jars) {
            if (jar.minecraftVersion() == result.version && jar.javaMajor() > 0) {
                result.javaMajor = jar.javaMajor();
                break;
            }
        }
    }

    result.minMemory = script.minMemory;
    result.maxMemory = script.maxMemory;
    result.jvmArgs = script.jvmArgs;
    return result;
}

}  // namespace Server
