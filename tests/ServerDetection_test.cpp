#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "FileSystem.h"
#include "archive/ArchiveWriter.h"
#include "server/ServerDetection.h"

using namespace Server;

namespace {
using JarEntries = QList<QPair<QString, QByteArray>>;

bool writeJar(const QString& path, const JarEntries& entries)
{
    MMCZip::ArchiveWriter writer(path);
    if (!writer.open()) {
        return false;
    }
    for (const auto& [name, data] : entries) {
        if (!writer.addFile(name, data)) {
            return false;
        }
    }
    return writer.close();
}

QByteArray manifest(const QByteArray& attributes)
{
    return "Manifest-Version: 1.0\r\n" + attributes + "\r\n\r\nName: org/bukkit\r\nSealed: true\r\n";
}

QByteArray versionJson(const QString& id, int java)
{
    return QString("{\n    \"id\": \"%1\",\n    \"name\": \"%1\",\n    \"java_version\": %2\n}\n").arg(id).arg(java).toUtf8();
}

bool writeFile(const QString& path, const QByteArray& data)
{
    if (!FS::ensureFilePathExists(path)) {
        return false;
    }
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

#ifdef Q_OS_WIN
const QString s_argsFile = "win_args.txt";
#else
const QString s_argsFile = "unix_args.txt";
#endif
}  // namespace

class ServerDetectionTest : public QObject {
    Q_OBJECT

   private slots:
    void test_parseMemorySize()
    {
        QCOMPARE(parseMemorySize("24G"), 24576);
        QCOMPARE(parseMemorySize("16384M"), 16384);
        QCOMPARE(parseMemorySize("6g"), 6144);
        QCOMPARE(parseMemorySize("524288k"), 512);
        QCOMPARE(parseMemorySize("1073741824"), 1024);
        QCOMPARE(parseMemorySize("lots"), 0);
        QCOMPARE(parseMemorySize(""), 0);
    }

    void test_neoForgeMinecraftVersion()
    {
        QCOMPARE(neoForgeMinecraftVersion("21.1.77"), QString("1.21.1"));
        QCOMPARE(neoForgeMinecraftVersion("21.0.167"), QString("1.21"));
        QCOMPARE(neoForgeMinecraftVersion("20.4.237"), QString("1.20.4"));
        QCOMPARE(neoForgeMinecraftVersion("26.2.0.88"), QString("26.2"));
        QCOMPARE(neoForgeMinecraftVersion("26.1.1.3"), QString("26.1.1"));
        QCOMPARE(neoForgeMinecraftVersion("1.20.1-47.1.106"), QString("1.20.1"));
        QCOMPARE(neoForgeMinecraftVersion("nonsense"), QString());
    }

    // paper-26.3-235.jar as downloaded from PaperMC, never started by a script
    void test_paper()
    {
        QTemporaryDir dir;
        QVERIFY(
            writeJar(dir.filePath("paper-26.3-235.jar"), { { "META-INF/MANIFEST.MF", manifest("Main-Class: io.papermc.paperclip.Main") },
                                                           { "version.json", versionJson("26.3", 25) },
                                                           { "META-INF/versions.list", "894d7f6c\t26.3\t26.3/paper-26.3.jar\n" } }));
        QVERIFY(writeFile(dir.filePath("eula.txt"), "eula=true\n"));
        QVERIFY(writeFile(dir.filePath("ngrok.exe"), "MZ"));

        QVERIFY(looksLikeServerFolder(dir.path()));
        auto server = detectServer(dir.path());
        QCOMPARE(server.type, Type::Paper);
        QCOMPARE(server.version, QString("26.3"));
        QCOMPARE(server.build, QString("235"));
        QCOMPARE(server.launchMode, QString("jar"));
        QCOMPARE(server.launchFile, QString("paper-26.3-235.jar"));
        QCOMPARE(server.javaMajor, 25);
        QCOMPARE(server.maxMemory, 0);
    }

    // an old Paperclip renamed to paper.jar: the version is in patch.properties, the build in version_history.json
    void test_oldPaper()
    {
        QTemporaryDir dir;
        QVERIFY(writeJar(
            dir.filePath("paper.jar"),
            { { "META-INF/MANIFEST.MF", manifest("Main-Class: io.papermc.paperclip.Paperclip") },
              { "patch.properties", "patch=paperMC.patch\nsourceUrl=https\\://launcher.mojang.com/server.jar\nversion=1.16.5\n" } }));
        QVERIFY(writeFile(dir.filePath("version_history.json"), "{\"currentVersion\":\"git-Paper-794 (MC: 1.16.5)\"}"));
        QVERIFY(writeFile(dir.filePath("start.bat"), "java -Xmx16384M -Xms16384M -jar paper.jar nogui\n"));

        auto server = detectServer(dir.path());
        QCOMPARE(server.type, Type::Paper);
        QCOMPARE(server.version, QString("1.16.5"));
        QCOMPARE(server.build, QString("794"));
        QCOMPARE(server.launchFile, QString("paper.jar"));
        QCOMPARE(server.minMemory, 16384);
        QCOMPARE(server.maxMemory, 16384);
        QVERIFY(server.jvmArgs.isEmpty());
    }

    // the Fabric server launcher renamed to server.jar, next to the vanilla server it unpacked, started by a script with
    // line continuations
    void test_fabricLauncherAsServerJar()
    {
        QTemporaryDir dir;
        QVERIFY(writeJar(dir.filePath("server.jar"),
                         { { "META-INF/MANIFEST.MF", manifest("Main-Class: net.fabricmc.installer.ServerLauncher") },
                           { "install.properties", "fabric-loader-version=0.19.3\ngame-version=1.21.10\n" } }));
        QVERIFY(QDir(dir.path()).mkpath("versions/1.21.10"));
        QVERIFY(QDir(dir.path()).mkpath("libraries"));
        QVERIFY(writeFile(dir.filePath("start.bat"),
                          "@echo on\r\ntitle Minecraft Fabric 1.21.10 Server\r\n\r\n"
                          "java -Xms24G -Xmx24G ^\r\n  -XX:+UseG1GC ^\r\n  -XX:MaxGCPauseMillis=200 ^\r\n"
                          "  -jar server.jar nogui\r\n"));

        QVERIFY(looksLikeServerFolder(dir.path()));
        auto server = detectServer(dir.path());
        QCOMPARE(server.type, Type::Fabric);
        QCOMPARE(server.version, QString("1.21.10"));
        QCOMPARE(server.build, QString("0.19.3"));
        QCOMPARE(server.launchFile, QString("server.jar"));
        QCOMPARE(server.minMemory, 24576);
        QCOMPARE(server.maxMemory, 24576);
        QCOMPARE(server.jvmArgs, QStringList({ "-XX:+UseG1GC", "-XX:MaxGCPauseMillis=200" }));
    }

    void test_vanilla()
    {
        QTemporaryDir dir;
        QVERIFY(writeJar(dir.filePath("server.jar"),
                         { { "META-INF/MANIFEST.MF", manifest("Main-Class: net.minecraft.bundler.Main\r\nBundler-Format: 1.0") },
                           { "version.json", versionJson("1.18.2", 17) },
                           { "META-INF/versions.list", "ed066d09\t1.18.2\t1.18.2/server-1.18.2.jar\n" } }));
        QVERIFY(writeFile(dir.filePath("server.properties"), "server-port=25565\n"));

        auto server = detectServer(dir.path());
        QCOMPARE(server.type, Type::Vanilla);
        QCOMPARE(server.version, QString("1.18.2"));
        QCOMPARE(server.build, QString());
        QCOMPARE(server.javaMajor, 17);
    }

    void test_neoForge()
    {
        QTemporaryDir dir;
        const auto args = "libraries/net/neoforged/neoforge/26.2.0.88/" + s_argsFile;
        QVERIFY(writeFile(dir.filePath(args), "-p libraries\n"));
        QVERIFY(writeFile(dir.filePath("run.bat"),
                          "@echo off\r\nREM Forge requires a configured set of both JVM and program arguments.\r\n"
                          "java @user_jvm_args.txt @libraries/net/neoforged/neoforge/26.2.0.88/win_args.txt %*\r\n"
                          "pause\r\n"));
        QVERIFY(writeFile(dir.filePath("user_jvm_args.txt"), "# A good default for a modded server is 4GB.\n-Xmx6G\n-Xms6G\n"));
        QVERIFY(writeFile(dir.filePath("eula.txt"), "eula=true\n"));

        auto server = detectServer(dir.path());
        QCOMPARE(server.type, Type::NeoForge);
        QCOMPARE(server.version, QString("26.2"));
        QCOMPARE(server.build, QString("26.2.0.88"));
        QCOMPARE(server.launchMode, QString("argfile"));
        QCOMPARE(server.launchFile, args);
        QCOMPARE(server.minMemory, 6144);
        QCOMPARE(server.maxMemory, 6144);
    }

    // after an update, the arguments file the run script names wins over the newest one
    void test_forgeUsesScriptVersion()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath("libraries/net/minecraftforge/forge/1.20.1-47.4.10/" + s_argsFile), "-p libraries\n"));
        QVERIFY(writeFile(dir.filePath("libraries/net/minecraftforge/forge/1.20.1-47.4.12/" + s_argsFile), "-p libraries\n"));
        QVERIFY(writeFile(dir.filePath("run.sh"),
                          "#!/usr/bin/env sh\njava @user_jvm_args.txt "
                          "@libraries/net/minecraftforge/forge/1.20.1-47.4.10/unix_args.txt \"$@\"\n"));
        QVERIFY(writeFile(dir.filePath("run.bat"),
                          "java @user_jvm_args.txt "
                          "@libraries/net/minecraftforge/forge/1.20.1-47.4.10/win_args.txt %*\r\n"));

        auto server = detectServer(dir.path());
        QCOMPARE(server.type, Type::Forge);
        QCOMPARE(server.version, QString("1.20.1"));
        QCOMPARE(server.build, QString("1.20.1-47.4.10"));
    }

    // a JAR we can't tell the version of is run as a custom JAR
    void test_unknownJar()
    {
        QTemporaryDir dir;
        QVERIFY(writeJar(dir.filePath("waterfall.jar"), { { "META-INF/MANIFEST.MF", manifest("Main-Class: net.md_5.bungee.Bootstrap") } }));
        QVERIFY(writeFile(dir.filePath("config.yml"), "listeners: []\n"));
        QVERIFY(QDir(dir.path()).mkpath("plugins"));

        QVERIFY(looksLikeServerFolder(dir.path()));
        auto server = detectServer(dir.path());
        QCOMPARE(server.type, Type::Custom);
        QCOMPARE(server.version, QString());
        QCOMPARE(server.launchMode, QString("jar"));
        QCOMPARE(server.launchFile, QString("waterfall.jar"));
    }

    void test_findServerFolder()
    {
        QTemporaryDir dir;
        QVERIFY(!looksLikeServerFolder(dir.path()));
        QCOMPARE(findServerFolder(dir.path()), QString());

        // a ZIP or download that wraps the server in a folder
        const auto inner = QDir(dir.path()).absoluteFilePath(".My Server");
        QVERIFY(writeFile(FS::PathCombine(inner, "server.properties"), "motd=hi\n"));
        QVERIFY(writeFile(dir.filePath("readme.txt"), "hello\n"));
        QCOMPARE(findServerFolder(dir.path()), inner);

        // two servers: ambiguous
        QVERIFY(writeFile(dir.filePath("other/eula.txt"), "eula=true\n"));
        QCOMPARE(findServerFolder(dir.path()), QString());
    }
};

QTEST_GUILESS_MAIN(ServerDetectionTest)

#include "ServerDetection_test.moc"
