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

#include "CrashAnalyzer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

namespace Server {

namespace {

using Options = QRegularExpression::PatternOptions;

QRegularExpression re(const QString& pattern, Options options = QRegularExpression::NoPatternOption)
{
    return QRegularExpression(pattern, options);
}

/// The line without its time and thread, and not longer than a line of a dialog needs
QString shorten(QString line)
{
    static const QRegularExpression s_prefix(R"(^(?:\[[^\]]{1,60}\]:?\s*){1,3})");
    line.remove(s_prefix);
    line = line.trimmed();
    constexpr int maxLength = 300;
    if (line.size() > maxLength) {
        line = line.left(maxLength) + QStringLiteral("…");
    }
    return line;
}

/// Java 8 writes class files of version 52, every later version one more
int javaOfClassFile(const QString& version)
{
    return qRound(version.toDouble()) - 44;
}

/// "plugins/Foo-1.2.jar" or "/srv/plugins/Foo-1.2.jar" -> "Foo-1.2.jar"
QString fileNameOf(QString path)
{
    path.replace('\\', '/');
    return path.section('/', -1);
}

class Analyzer {
    Q_DECLARE_TR_FUNCTIONS(CrashAnalyzer)
   public:
    explicit Analyzer(const CrashContext& context) : m_context(context)
    {
        m_lines = context.output;
        m_lines.append(context.reason.split('\n'));
        m_lines.append(context.report.split('\n'));
    }

    QList<CrashFinding> run()
    {
        java();
        network();
        jvm();
        memory();
        eula();
        files();
        mods();
        plugins();
        world();
        crashReport();
        freeze();
        exitCode();
        std::stable_sort(m_findings.begin(), m_findings.end(), [](const auto& a, const auto& b) { return a.certain && !b.certain; });
        constexpr int maxFindings = 6;
        if (m_findings.size() > maxFindings) {
            m_findings.resize(maxFindings);
        }
        return m_findings;
    }

   private:
    struct Hit {
        qsizetype line = -1;
        QRegularExpressionMatch match;
        explicit operator bool() const { return line >= 0; }
        QString captured(int i) const { return match.captured(i).trimmed(); }
    };

    /// The last line the pattern matches: what was printed last is closest to the crash
    Hit find(const QRegularExpression& pattern) const
    {
        for (qsizetype i = m_lines.size() - 1; i >= 0; i--) {
            auto match = pattern.match(m_lines[i]);
            if (match.hasMatch()) {
                return { i, match };
            }
        }
        return {};
    }

    QList<Hit> findAll(const QRegularExpression& pattern) const
    {
        QList<Hit> hits;
        for (qsizetype i = 0; i < m_lines.size(); i++) {
            auto match = pattern.match(m_lines[i]);
            if (match.hasMatch()) {
                hits.append({ i, match });
            }
        }
        return hits;
    }

    /// The closest line above (or at) the given one that matches
    Hit findBefore(const QRegularExpression& pattern, qsizetype line, int distance) const
    {
        for (qsizetype i = line; i >= 0 && i >= line - distance; i--) {
            auto match = pattern.match(m_lines[i]);
            if (match.hasMatch()) {
                return { i, match };
            }
        }
        return {};
    }

    Hit findAfter(const QRegularExpression& pattern, qsizetype line, int distance) const
    {
        for (qsizetype i = line; i < m_lines.size() && i <= line + distance; i++) {
            auto match = pattern.match(m_lines[i]);
            if (match.hasMatch()) {
                return { i, match };
            }
        }
        return {};
    }

    void add(const Hit& hit, const QString& title, const QString& explanation, const QString& advice, const QString& page = {}, bool certain = true)
    {
        for (const auto& finding : m_findings) {
            if (finding.title == title) {
                return;
            }
        }
        m_findings.append({ title, explanation, advice, hit ? shorten(m_lines[hit.line]) : QString(), page, certain });
    }

    bool hasCertain() const
    {
        return std::any_of(m_findings.begin(), m_findings.end(), [](const auto& finding) { return finding.certain; });
    }

    bool plugins(Type type) const { return info(type).content == Content::Plugins; }
    /// "plugin" or "mod", whatever this server loads
    QString contentWord() const { return plugins(m_context.type) ? tr("plugin") : tr("mod"); }

    void java()
    {
        // the server itself says what it needs
        static const auto s_requires = re(R"(requires (?:running the server with )?Java (\d+)(?: or (?:above|newer|later))?)", QRegularExpression::CaseInsensitiveOption);
        static const auto s_unsupported = re(R"(Unsupported Java detected \(([\d.]+)\)\. (.*))");
        static const auto s_classVersion =
            re(R"(UnsupportedClassVersionError: (\S+) has been compiled by a more recent version of the Java Runtime \(class file version ([\d.]+)\), this version of the Java Runtime only recognizes class file versions up to ([\d.]+))");
        static const auto s_loading = re(R"((?:Could not load|Error loading|Failed to load) (?:plugin )?'?([^'\n]*?\.jar)'?)");
        static const auto s_asm = re(R"(Unsupported class file major version (\d+))");
        static const auto s_urlClassLoader = re(R"(AppClassLoader cannot be cast to (?:class )?java\.net\.URLClassLoader)");

        const auto advice = tr("Choose a matching Java version under Settings > Java, or turn on finding a suitable one automatically.");
        if (auto hit = find(s_classVersion)) {
            const int needed = javaOfClassFile(hit.captured(2));
            const int has = javaOfClassFile(hit.captured(3));
            // plugins that were compiled for a newer Java don't stop the server
            if (auto jar = findBefore(s_loading, hit.line, 8)) {
                add(hit, tr("%1 needs Java %2").arg(fileNameOf(jar.captured(1))).arg(needed),
                    tr("It was made for Java %1 or newer, but the server runs on Java %2, so it couldn't be loaded.").arg(needed).arg(has), advice,
                    "settings", false);
            } else {
                add(hit, tr("The server needs Java %1").arg(needed),
                    tr("It was made for Java %1 or newer, but was started with Java %2.").arg(needed).arg(has), advice, "settings");
            }
        }
        if (auto hit = find(s_requires); hit && !m_lines[hit.line].contains("plugin", Qt::CaseInsensitive)) {
            const auto needed = hit.captured(1);
            if (m_context.javaMajor == 0 || m_context.javaMajor < needed.toInt()) {
                add(hit, tr("The server needs Java %1").arg(needed),
                    m_context.javaMajor > 0 ? tr("It was started with Java %1.").arg(m_context.javaMajor)
                                            : tr("It was started with an older Java version."),
                    advice, "settings");
            }
        }
        if (auto hit = find(s_unsupported)) {
            add(hit, tr("This Java version doesn't work with the server"),
                tr("The server was started with Java %1. It says: %2").arg(javaOfClassFile(hit.captured(1))).arg(hit.captured(2)), advice, "settings");
        }
        if (auto hit = find(s_asm)) {
            add(hit, tr("Java %1 is too new for this server").arg(javaOfClassFile(hit.captured(1))),
                tr("The server or one of its %1s can't read the files of such a new Java version yet.").arg(contentWord()), advice, "settings",
                !find(s_loading));
        }
        if (auto hit = find(s_urlClassLoader)) {
            add(hit, tr("The server needs Java 8"), tr("Servers for old Minecraft versions with mods only run on Java 8."), advice, "settings");
        }
        static const auto s_noJava = re(R"(No Java installation is configured)");
        if (auto hit = find(s_noJava)) {
            add(hit, tr("No Java is set up for this server"), tr("The server needs Java to run, and none was chosen or found."), advice, "settings");
        }
    }

    void network()
    {
        static const auto s_bind = re(R"((FAILED TO BIND TO PORT|Address already in use|Can't bind to|BindException))", QRegularExpression::CaseInsensitiveOption);
        static const auto s_starting = re(R"(Starting (?:Minecraft server|query|remote control listener|listener)? ?on \S*?:(\d+))", QRegularExpression::CaseInsensitiveOption);
        static const auto s_cannotAssign = re(R"(Cannot assign requested address)", QRegularExpression::CaseInsensitiveOption);
        static const auto s_port = re(R"(Port (\d+) is already (?:used|in use) by (.*))");
        if (auto hit = find(s_port)) {
            add(hit, tr("Port %1 is already in use").arg(hit.captured(1)),
                tr("Two programs can't listen on the same port. This one is used by %1").arg(hit.captured(2).section(". ", 0, 0).remove(QRegularExpression("\\.$")) + "."),
                tr("Stop the other program, or give this server another port in its properties."), "server-properties");
            return;
        }
        if (auto hit = find(s_cannotAssign)) {
            add(hit, tr("The server can't use the address in server-ip"), tr("This computer doesn't have the address the server should listen on."),
                tr("Leave \"Server IP\" empty in the server properties, so the server listens on all addresses."), "server-properties");
            return;
        }
        if (auto hit = find(s_bind)) {
            auto port = findBefore(s_starting, hit.line, 60);
            add(hit, port ? tr("Port %1 is already in use").arg(port.captured(1)) : tr("The port of the server is already in use"),
                tr("Another program, maybe another copy of this server, already listens on it."),
                tr("Stop the other program, or give this server another port in its properties."), "server-properties");
        }
        static const auto s_offline = re(R"((java\.net\.(?:UnknownHostException|ConnectException|NoRouteToHostException)|Could not download (\S+): (.*)|Failed to download))");
        if (auto hit = find(s_offline); hit && !hasCertain()) {
            add(hit, tr("A download failed"), tr("The server or the manager couldn't reach a server on the internet."),
                tr("Check the internet connection and try again. The website may also be down for the moment."), {}, m_context.reason.contains("ownload"));
        }
    }

    void jvm()
    {
        static const auto s_option = re(R"(Unrecognized (?:VM )?option:? '?([^'\s]+)'?)");
        static const auto s_experimental = re(R"(VM option '([^']+)' is (experimental|diagnostic) and must be enabled)");
        static const auto s_conflict = re(R"((Conflicting collector combinations|Multiple garbage collectors selected))");
        static const auto s_heap = re(R"((Invalid (?:maximum|initial) heap size|Initial heap size set to a larger value|specified size exceeds the maximum representable size))");
        static const auto s_noReserve = re(R"((Could not reserve enough space for|insufficient memory for the Java Runtime Environment|Native memory allocation .* failed|os::commit_memory))");
        static const auto s_jar = re(R"((?:Unable to access jarfile|Invalid or corrupt jarfile|no main manifest attribute, in) (.+))");
        static const auto s_mainClass = re(R"(Could not find or load main class (\S+))");
        static const auto s_missingFile = re(R"(The server (?:file|executable) (.+) does not exist)");
        static const auto s_fatal = re(R"(A fatal error has been detected by the Java Runtime Environment)");
        static const auto s_frame = re(R"(^#\s+[CVJj]\s+\[?(.+?)\]?\s*$)");

        const auto argumentsAdvice = tr("Fix the JVM arguments under Settings > Java.");
        if (auto hit = find(s_option)) {
            add(hit, tr("Java doesn't know the argument %1").arg(hit.captured(1)),
                tr("Java refuses to start with arguments it doesn't know. They differ between Java versions."), argumentsAdvice, "settings");
        }
        if (auto hit = find(s_experimental)) {
            add(hit, tr("The Java argument %1 has to be unlocked").arg(hit.captured(1)), tr("Java only accepts it together with another argument."),
                hit.captured(2) == "experimental" ? tr("Add -XX:+UnlockExperimentalVMOptions in front of it under Settings > Java.")
                                                  : tr("Add -XX:+UnlockDiagnosticVMOptions in front of it under Settings > Java."),
                "settings");
        }
        if (auto hit = find(s_conflict)) {
            add(hit, tr("The JVM arguments contradict each other"), tr("They choose more than one garbage collector."), argumentsAdvice, "settings");
        }
        if (auto hit = find(s_heap)) {
            add(hit, tr("Java can't use the memory settings"), tr("The amount of memory is too large for this Java, which is probably a 32-bit version, or the minimum is above the maximum."),
                tr("Use a 64-bit Java and check the memory under Settings > Java."), "settings");
        }
        if (auto hit = find(s_noReserve)) {
            add(hit, tr("This computer doesn't have enough free memory"),
                m_context.maxMemoryMiB > 0 ? tr("The server may use up to %1 MiB, more than the computer could give it.").arg(m_context.maxMemoryMiB)
                                           : tr("Java asked for more memory than the computer could give it."),
                tr("Close other programs or stop other servers, or lower the maximum memory under Settings > Java."), "settings");
        }
        if (auto hit = find(s_jar)) {
            add(hit, tr("The server file is missing or damaged"), tr("Java can't open %1.").arg(fileNameOf(hit.captured(1).remove('"'))),
                tr("Reinstall the server on the Software page."), "software");
        } else if (auto missing = find(s_missingFile)) {
            add(missing, tr("The server file is missing"), tr("%1 doesn't exist anymore.").arg(fileNameOf(missing.captured(1))), tr("Reinstall the server on the Software page."), "software");
        }
        if (auto hit = find(s_mainClass)) {
            // "Could not find or load main class -XX:..." comes from a typo in the arguments
            add(hit, tr("Java didn't find the program to start"), tr("There is a mistake in the JVM arguments, or the server isn't installed completely."),
                tr("Check the JVM arguments under Settings > Java, or reinstall the server on the Software page."), "settings");
        }
        if (auto hit = find(s_fatal)) {
            auto frame = find(re(R"(Problematic frame)"));
            auto where = frame ? findAfter(s_frame, frame.line + 1, 3) : Hit{};
            add(where ? where : hit, tr("Java itself crashed"),
                tr("This isn't an ordinary error of the server. Broken memory, drivers, or a %1 with native code can cause it.").arg(contentWord()),
                tr("Try another Java version. If it happens again, look at the hs_err_pid file in the server folder and test the memory of the computer."), "settings");
        }
    }

    void memory()
    {
        static const auto s_outOfMemory = re(R"(java\.lang\.OutOfMemoryError(?:: (.*))?)");
        auto hit = find(s_outOfMemory);
        if (!hit) {
            return;
        }
        const auto kind = hit.captured(1);
        if (kind.contains("native thread")) {
            add(hit, tr("The server couldn't start more threads"), tr("The system refused to create another thread for the server."),
                tr("Check the process limits of the system, and whether a %1 starts threads without end.").arg(contentWord()), "mods");
            return;
        }
        add(hit, tr("The server ran out of memory"),
            m_context.maxMemoryMiB > 0 ? tr("It used up all of the %1 MiB it may use.").arg(m_context.maxMemoryMiB) : tr("It used up all of the memory it may use."),
            tr("Raise the maximum memory under Settings > Java. If it happens again after some hours, a %1 probably never frees its memory.").arg(contentWord()),
            "settings");
    }

    void eula()
    {
        static const auto s_eula = re(R"(You need to agree to the EULA)");
        if (auto hit = find(s_eula)) {
            add(hit, tr("The Minecraft EULA wasn't accepted"), tr("Mojang's server software only runs once you have agreed to it."),
                tr("Start the server again and accept the EULA when you are asked."));
        }
    }

    void files()
    {
        static const auto s_diskFull = re(R"((No space left on device|not enough space on the disk|There is not enough space))", QRegularExpression::CaseInsensitiveOption);
        static const auto s_locked = re(R"(being used by another process)");
        static const auto s_denied = re(R"(AccessDeniedException: (.+))");
        static const auto s_sessionLock = re(R"((session\.lock: already locked|Failed to check session lock))");
        static const auto s_yaml = re(R"((?:Cannot load|Could not load|Failed to load|Error loading)\b.*?([\w\-./\\ ]+\.ya?ml))");
        static const auto s_yamlError = re(R"((?:org\.yaml\.snakeyaml|InvalidConfigurationException|ScannerException|ParserException))");
        static const auto s_yamlLine = re(R"(line (\d+), column (\d+))");

        if (auto hit = find(s_diskFull)) {
            add(hit, tr("The disk is full"), tr("The server couldn't write its files, which can damage worlds."),
                tr("Free up space, for example by deleting old backups, before you start the server again."), "backups");
        }
        if (auto hit = find(s_sessionLock)) {
            add(hit, tr("The world is already open"), tr("Another copy of the server, or the game, has the same world open."),
                tr("Close it. If nothing is running, look for a leftover Java process, or restart the computer."), "worlds");
        } else if (auto locked = find(s_locked)) {
            add(locked, tr("Another program uses a file of the server"), tr("The server can't open it at the same time."),
                tr("Close the program, or look for a leftover Java process of an earlier start."));
        } else if (auto denied = find(s_denied)) {
            add(denied, tr("The server isn't allowed to open a file"), tr("The system denied access to %1.").arg(shorten(denied.captured(1))),
                tr("Check the permissions of the server folder, and whether an antivirus program blocks it."));
        }
        if (auto hit = find(s_yamlError)) {
            auto file = findBefore(s_yaml, hit.line, 12);
            auto where = findAfter(s_yamlLine, hit.line, 30);
            const auto name = file ? fileNameOf(file.captured(1)) : QString();
            const bool ownConfig = name == "bukkit.yml" || name == "spigot.yml" || name.startsWith("paper-") || name == "purpur.yml";
            add(file ? file : hit, name.isEmpty() ? tr("A config file has a mistake in it") : tr("%1 has a mistake in it").arg(name),
                where ? tr("The file can't be read. The mistake is at line %1 or just above it.").arg(where.captured(1)) : tr("The file can't be read."),
                tr("Open it on the Configs page. Often it is a tab, a missing space after a colon, or an unclosed quote."), "configs", ownConfig);
        }
    }

    void mods()
    {
        // Fabric and Quilt: "- Mod 'Foo' (foo) 1.0 requires version 0.90 or later of fabric-api, which is missing!"
        static const auto s_fabric = re(R"re(Mod '([^']+)' \(([^)]+)\) \S+ requires (.+?) of (?:mod )?(?:'([^']+)' \(([^)]+)\)|([\w\-]+)), (which is missing|but only the wrong version)(?: is present: ([^!]+))?)re");
        static const auto s_fabricBreaks = re(R"re(Mod '([^']+)' \(([^)]+)\) \S+ is incompatible with (.+?) of (?:mod )?(?:'([^']+)' \(([^)]+)\)|([\w\-]+)))re");
        // Forge: "Mod ID: 'foo', Requested by: 'bar', Expected range: '[1,)', Actual version: '[MISSING]'"
        static const auto s_forge = re(R"re(Mod ID: '([^']+)', Requested by: '([^']+)', Expected range: '([^']+)', Actual version: '([^']+)')re");
        // NeoForge: "Mod bar requires foo 1.2 or above" + "Currently, foo is not installed"
        static const auto s_neoforge = re(R"re(Mod (?:§.)?([\w\- ]+?)(?:§.)? requires (?:§.)?([\w\-]+)(?:§.)? (?:§.)?(.+?)(?:§.)?$)re");
        static const auto s_neoforgeMissing = re(R"re(Currently, (?:§.)?([\w\-]+)(?:§.)? is (?:§.)?(not installed|[^§]+))re");

        static const QSet<QString> s_builtIn = { "minecraft", "java", "fabricloader", "quilt_loader", "forge", "neoforge" };
        const auto requirement = [this](const Hit& hit, const QString& mod, const QString& needs, const QString& range, bool missing) {
            const auto id = needs.toLower();
            if (id == "minecraft") {
                add(hit, tr("%1 is made for another Minecraft version").arg(mod), tr("It needs Minecraft %1.").arg(range),
                    tr("Install the version of the mod that fits your server on the Mods page, or remove it."), "mods");
            } else if (id == "java") {
                add(hit, tr("%1 needs another Java version").arg(mod), tr("It needs Java %1.").arg(range), tr("Choose a matching Java version under Settings > Java."), "settings");
            } else if (s_builtIn.contains(id)) {
                add(hit, tr("%1 needs another version of the mod loader").arg(mod), tr("It needs %1 %2.").arg(needs, range),
                    tr("Change the loader on the Software page."), "software");
            } else if (missing) {
                add(hit, tr("%1 needs the mod %2").arg(mod, needs), tr("%1 isn't installed, and %2 can't run without it.").arg(needs, mod),
                    tr("Download %1 on the Mods page, or remove %2.").arg(needs, mod), "mods");
            } else {
                add(hit, tr("%1 needs another version of %2").arg(mod, needs), tr("It needs %1 of it.").arg(range),
                    tr("Update both mods on the Mods page, or remove %1.").arg(mod), "mods");
            }
        };
        for (const auto& hit : findAll(s_fabric)) {
            auto needs = hit.captured(4).isEmpty() ? hit.captured(6) : hit.captured(4);
            if (s_builtIn.contains(hit.captured(5))) {
                needs = hit.captured(5);
            }
            requirement(hit, hit.captured(1), needs, hit.captured(3), hit.captured(7).contains("missing"));
        }
        for (const auto& hit : findAll(s_fabricBreaks)) {
            const auto other = hit.captured(4).isEmpty() ? hit.captured(6) : hit.captured(4);
            add(hit, tr("%1 and %2 don't work together").arg(hit.captured(1), other), tr("%1 refuses to run with %2 of %3.").arg(hit.captured(1), hit.captured(3), other),
                tr("Update both mods on the Mods page, or remove one of them."), "mods");
        }
        for (const auto& hit : findAll(s_forge)) {
            requirement(hit, hit.captured(2), hit.captured(1), hit.captured(3), hit.captured(4).contains("MISSING"));
        }
        for (const auto& hit : findAll(s_neoforge)) {
            auto current = findAfter(s_neoforgeMissing, hit.line, 2);
            if (current && current.captured(1) == hit.captured(2)) {
                requirement(hit, hit.captured(1), hit.captured(2), hit.captured(3), current.captured(2) == "not installed");
            }
        }

        static const auto s_duplicate = re(R"((?:Duplicate(?:d)? mods found|Found duplicate mods|DuplicateModsFoundException|Mod ID: '?([^']+)'? from mod files: (.+)))", QRegularExpression::CaseInsensitiveOption);
        if (auto hit = find(s_duplicate)) {
            add(hit, tr("A mod is installed twice"), hit.captured(2).isEmpty() ? tr("There are two files of the same mod in the mods folder.") : tr("These files are the same mod: %1").arg(hit.captured(2)),
                tr("Remove the older file on the Mods page."), "mods");
        }

        static const auto s_clientOnly = re(R"((for invalid dist DEDICATED_SERVER|in environment type SERVER|(?:NoClassDefFoundError|ClassNotFoundException): net[/.]minecraft[/.]client))");
        static const auto s_provided = re(R"((?:provided by '([^']+)'|from mod ([\w\-]+)|for mod(?:id)? '?([\w\-]+)'?|TRANSFORMER/([\w\-]+)@))");
        static const auto s_notServer = re(R"re((?:Could not execute entrypoint stage 'main' due to errors, provided by '([^']+)'|Failure message: ([^(]+?) \())re");
        if (auto hit = find(s_clientOnly)) {
            QString mod;
            if (auto by = find(s_notServer)) {
                mod = by.captured(1) + by.captured(2);
            } else if (auto near = findBefore(s_provided, hit.line, 40)) {
                mod = near.captured(1) + near.captured(2) + near.captured(3) + near.captured(4);
            }
            add(hit, mod.isEmpty() ? tr("A mod only works in the game, not on servers") : tr("%1 only works in the game, not on servers").arg(mod),
                tr("It needs parts of Minecraft that servers don't have, like the screen or the sound."), tr("Remove it on the Mods page. Players can still use it on their own."), "mods");
        }

        static const auto s_mixin = re(R"((?:Mixin apply (?:for mod ([\w\-]+) )?failed|InvalidInjectionException|InvalidMixinException|MixinTransformerError|Critical injection failure))");
        static const auto s_mixinMod = re(R"((?:from mod ([\w\-]+)|Mixin apply for mod ([\w\-]+) failed|([\w\-]+)\.mixins\.json))");
        if (auto hit = find(s_mixin); hit && !hasCertain()) {
            auto by = findBefore(s_mixinMod, hit.line, 30);
            if (!by) {
                by = findAfter(s_mixinMod, hit.line, 10);
            }
            const auto mod = by ? by.captured(1) + by.captured(2) + by.captured(3) : QString();
            add(hit, mod.isEmpty() ? tr("A mod couldn't change the game code") : tr("%1 couldn't change the game code").arg(mod),
                tr("Usually the mod is made for another Minecraft version, or it doesn't get along with another mod."), tr("Update it on the Mods page, or remove it."), "mods");
        }
        static const auto s_entrypoint = re(R"re((?:Could not execute entrypoint stage '\w+' due to errors, provided by '([^']+)'|Failure message: (.+?) \((\S+)\) (?:has failed to load correctly|encountered an error)))re");
        if (auto hit = find(s_entrypoint); hit && !hasCertain()) {
            const auto mod = hit.captured(1) + hit.captured(2);
            add(hit, tr("The mod %1 couldn't start").arg(mod), tr("It ran into an error while the server was starting."), tr("Update it on the Mods page, or remove it. Its log lines above may say more."), "mods");
        }
    }

    void plugins()
    {
        if (!plugins(m_context.type)) {
            return;
        }
        static const auto s_missing = re(R"(Unknown/missing dependency plugins: \[([^\]]+)\]\. Please download and install these plugins to run '([^']+)')");
        static const auto s_unknown = re(R"(UnknownDependencyException: ([\w\-, ]+)$)");
        static const auto s_velocity = re(R"(Can't load plugin (\S+) due to missing dependency (\S+))");
        static const auto s_enabling = re(R"(Error occurred while enabling (\S+) v?(\S+))");
        static const auto s_invalid = re(R"(Could not load (?:plugin )?'([^']+\.jar)' in (?:folder )?'?[^']*'?)");
        static const auto s_ambiguous = re(R"(Ambiguous plugin name [`']?([^`']+?)[`']? for files)");

        const auto installAdvice = tr("Download it on the Plugins page.");
        for (const auto& hit : findAll(s_missing)) {
            add(hit, tr("%1 needs the plugin %2").arg(hit.captured(2), hit.captured(1)), tr("%1 isn't installed, so %2 was not loaded.").arg(hit.captured(1), hit.captured(2)),
                installAdvice, "mods", false);
        }
        for (const auto& hit : findAll(s_velocity)) {
            add(hit, tr("%1 needs the plugin %2").arg(hit.captured(1), hit.captured(2)), tr("%1 isn't installed, so %2 was not loaded.").arg(hit.captured(2), hit.captured(1)),
                installAdvice, "mods", false);
        }
        for (const auto& hit : findAll(s_unknown)) {
            auto jar = findBefore(s_invalid, hit.line, 4);
            const auto name = jar ? fileNameOf(jar.captured(1)) : tr("A plugin");
            add(hit, tr("%1 needs the plugin %2").arg(name, hit.captured(1)), tr("%1 isn't installed, so %2 was not loaded.").arg(hit.captured(1), name), installAdvice, "mods", false);
        }
        if (auto hit = find(s_ambiguous)) {
            add(hit, tr("The plugin %1 is installed twice").arg(hit.captured(1)), tr("There are two files of it in the plugins folder."), tr("Remove the older file on the Plugins page."), "mods", false);
        }
        for (const auto& hit : findAll(s_enabling)) {
            add(hit, tr("The plugin %1 couldn't start").arg(hit.captured(1)), tr("It ran into an error while the server was starting. The server goes on without it."),
                tr("Update it on the Plugins page, or look at its config on the Configs page."), "mods", false);
        }
    }

    void world()
    {
        static const auto s_newer = re(R"((saved with newer version of minecraft|was last saved with a newer version|Level (?:is|was) (?:saved )?(?:from|in) (?:a )?(?:newer|future) version|DataVersion .* newer))", QRegularExpression::CaseInsensitiveOption);
        static const auto s_broken = re(R"((Failed to load level|Exception reading .*level\.dat|Failed to (?:access|load) world|Couldn't load level|level\.dat.*(?:ZipException|EOFException)))", QRegularExpression::CaseInsensitiveOption);
        if (auto hit = find(s_newer)) {
            add(hit, tr("The world is from a newer Minecraft version"), tr("Worlds can't be opened with an older version than the one that saved them last."),
                tr("Go back to the newer version on the Software page, or restore a backup from before the update."), "backups");
        } else if (auto broken = find(s_broken); broken && !hasCertain()) {
            add(broken, tr("The world couldn't be loaded"), tr("Its files are damaged or can't be read."), tr("Restore a backup of the world."), "backups");
        }
    }

    void crashReport()
    {
        if (m_context.report.isEmpty()) {
            return;
        }
        static const auto s_description = re(R"(^Description: (.+))");
        static const auto s_entityType = re(R"(^\s*Entity Type: (\S+))");
        static const auto s_entityPlace = re(R"(^\s*Entity's Block location: .*?(\(-?\d+, ?-?\d+, ?-?\d+\)))");
        static const auto s_blockName = re(R"(^\s*Name: (\S+))");
        static const auto s_blockPlace = re(R"(^\s*Block location: .*?(\(-?\d+, ?-?\d+, ?-?\d+\)))");
        static const auto s_level = re(R"(^\s*(?:Server level|Level dimension|All players|Dimension): .*?(minecraft:[\w/]+|ResourceKey\[[^\]]+\]))");
        static const auto s_suspected = re(R"(^Suspected (?:Mods?|Plugins?): (.+))");
        static const auto s_exception = re(R"(^([\w.$]+(?:Exception|Error)\b.*))");

        auto description = find(s_description);
        if (!description) {
            return;
        }
        const auto what = description.captured(1);
        auto suspected = find(s_suspected);
        const auto suspects = suspected && suspected.captured(1) != "NONE" ? suspected.captured(1) : QString();
        const auto blame = suspects.isEmpty() ? QString() : " " + tr("The crash report suspects: %1.").arg(suspects);
        auto exception = findAfter(s_exception, description.line, 6);
        const auto& evidence = exception ? exception : description;

        if (what.contains("Ticking entity", Qt::CaseInsensitive)) {
            auto type = find(s_entityType);
            auto place = find(s_entityPlace);
            const auto where = place ? tr(" at %1").arg(place.captured(1)) : QString();
            add(evidence, type ? tr("The entity %1 crashed the server").arg(type.captured(1)) : tr("An entity crashed the server"),
                tr("The server failed while it was moving the entity%1. It will crash again when the area around it is loaded.").arg(where) + blame,
                tr("Update the %1 it comes from. If it keeps crashing, restore a backup or remove the entity with a world editor.").arg(contentWord()), "mods");
            return;
        }
        if (what.contains("Ticking block entity", Qt::CaseInsensitive)) {
            auto name = find(s_blockName);
            auto place = find(s_blockPlace);
            const auto where = place ? tr(" at %1").arg(place.captured(1)) : QString();
            add(evidence, name ? tr("The block %1 crashed the server").arg(name.captured(1)) : tr("A block crashed the server"),
                tr("The server failed while it was updating the block%1. It will crash again when the area around it is loaded.").arg(where) + blame,
                tr("Update the %1 it comes from. If it keeps crashing, restore a backup or remove the block with a world editor.").arg(contentWord()), "mods");
            return;
        }
        if (what.contains("Watching Server", Qt::CaseInsensitive)) {
            return;  // see freeze()
        }
        if (hasCertain()) {
            return;
        }
        if (!suspects.isEmpty()) {
            add(evidence, tr("%1 probably crashed the server").arg(suspects), tr("The crash report says: %1.").arg(what), tr("Update it, or remove it to see whether that helps."), "mods");
            return;
        }
        add(evidence, what, tr("That is how the crash report of the server describes the problem."),
            tr("If you changed something lately, like a %1 or a config, undo it. The crash report has the details.").arg(contentWord()));
    }

    void freeze()
    {
        static const auto s_tick = re(R"((?:A single server tick took ([\d.]+) seconds|The server has (?:stopped responding|not responded for (\d+) seconds)|Considering it to be crashed, server will forcibly shutdown))");
        static const auto s_pluginFrame = re(R"((?:Plugin: (\S+)|\[?([\w\-]+)-[\w.\-]+\.jar))");
        auto hit = find(s_tick);
        if (!hit) {
            return;
        }
        const auto seconds = hit.captured(1) + hit.captured(2);
        add(hit, tr("The server froze and shut itself down"),
            seconds.isEmpty() ? tr("It didn't finish a tick in time, so its watchdog stopped it.")
                              : tr("One tick took %1 seconds instead of a twentieth of a second, so its watchdog stopped it.").arg(seconds),
            tr("Look in the log for what it was doing: very many entities, huge edits, or a %1 that waits for something. A higher max-tick-time in the server properties gives it more time.")
                .arg(contentWord()),
            "server-properties");
    }

    void exitCode()
    {
        if (!m_findings.isEmpty()) {
            return;
        }
        static const auto s_code = re(R"(exit code (-?\d+))");
        const auto match = s_code.match(m_context.reason);
        if (!match.hasMatch()) {
            return;
        }
        const auto code = static_cast<quint32>(match.captured(1).toLongLong());
        Hit none;
        if (code == 0xC0000135u) {
            add(none, tr("A part of Windows the server needs is missing"), tr("Windows didn't find a library (DLL) the server is built on."),
                tr("Install the latest \"Microsoft Visual C++ Redistributable\" (x64) and start the server again."));
        } else if (code == 137) {
            add(none, tr("The system killed the server"), tr("Linux does that to the largest program when the memory of the computer runs out."),
                tr("Lower the maximum memory under Settings > Java, or stop other servers."), "settings");
        } else if (code == 143 || code == 0xC000013Au) {
            add(none, tr("The server was ended from outside"), tr("The system or another program told it to quit, for example while the computer was shutting down."), QString());
        }
    }

    const CrashContext& m_context;
    QStringList m_lines;
    QList<CrashFinding> m_findings;
};

}  // namespace

QList<CrashFinding> explainCrash(const CrashContext& context)
{
    return Analyzer(context).run();
}

QString findCrashReport(const QString& gameRoot, const QDateTime& since)
{
    QFileInfoList files = QDir(gameRoot + "/crash-reports").entryInfoList({ "crash-*.txt" }, QDir::Files);
    files += QDir(gameRoot).entryInfoList({ "hs_err_pid*.log" }, QDir::Files);
    QFileInfo newest;
    for (const auto& file : files) {
        // some file systems only store full seconds
        if (file.lastModified().addSecs(1) >= since && (newest.fileName().isEmpty() || file.lastModified() > newest.lastModified())) {
            newest = file;
        }
    }
    return newest.fileName().isEmpty() ? QString() : newest.absoluteFilePath();
}

QString Crash::summary() const
{
    for (const auto& finding : findings) {
        if (finding.certain) {
            return finding.title;
        }
    }
    return reason;
}

}  // namespace Server
