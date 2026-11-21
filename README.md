# Prism Server Manager

Prism Server Manager sets up and runs Minecraft servers. Each instance is a server with its own folder, software, settings and console, and you can run as many at once as your computer can handle.

It is a **fork** of [Prism Launcher](https://prismlauncher.org) 11.1.1. It is **not** Prism Launcher, and it is not endorsed by or affiliated with the Prism Launcher project.

## Features

- **Server software:** Vanilla, Fabric, Quilt, Forge, NeoForge, Paper, Folia, Purpur, Spigot, CraftBukkit, Velocity, Bedrock Dedicated Server, or your own server JAR. Pick a version (and loader or build) and the server is downloaded and installed on its first start:
  - Forge, NeoForge and Quilt run their installers;
  - Spigot and CraftBukkit are compiled with SpigotMC's BuildTools.
- **Java:** each server gets a Java version that matches its Minecraft version. Java can be downloaded automatically.
- **Console:** live server output, a command input with history, and Start / Stop / Kill. Stop asks the server to save and shut down, and kills it after a timeout.
- **Server properties editor:** a form for `server.properties` (or `velocity.toml`), plus raw text editing.
- **Players:** see who is online, and manage operators, the whitelist, banned players and banned IPs. While the server runs, changes are sent as console commands; while it's stopped, the files are edited directly.
- **Mods and plugins:** download mods for modded servers and plugins for plugin servers from Modrinth (mods also from CurseForge), with dependencies and updates. Data packs and worlds can be managed too.
- **Running many servers:** before starting a server, its ports are checked against other running servers and other programs. Servers can restart automatically after a crash, with crash-loop protection, and can start together with the manager.
- **Per-server settings:** Java, memory, JVM and server arguments, stop command and timeout, environment variables, and pre-launch / post-exit commands. Everything can also be set as global defaults.

## Building

The build instructions of Prism Launcher apply ([build instructions](https://prismlauncher.org/wiki/development/build-instructions)). On Windows with the MinGW toolchain that comes with Qt, there are scripts that set everything up:

```powershell
.\scripts\build.ps1            # configure (first run) and build into build-dev
.\scripts\build.ps1 -Test      # build and run the tests
.\scripts\build.ps1 -Release   # optimized build into build-release
.\scripts\run.ps1 -Build       # build, then run
```

The scripts expect:
- Qt 6 (MinGW 64-bit) in `C:\Qt`;
- a JDK 17 for the Java helper programs (newer JDKs can't target the Java version they need);
- Git.

The C++ dependencies are built with vcpkg. It is cloned into `cmake\vcpkg` on the first run, unless `VCPKG_ROOT` points at an existing checkout. Edit `scripts\env.ps1` if your tools are elsewhere.

On Windows, `ctest -E FileSystem` skips the FileSystem test. That test creates symbolic links, which asks for administrator rights.

## API keys

[CMakeLists.txt](CMakeLists.txt) still contains Prism Launcher's CurseForge API key (`Launcher_CURSEFORGE_API_KEY`). Before distributing builds, replace it with your own, or set it to an empty string (`""`) to turn CurseForge downloads off.

Building with Prism Launcher's key means accepting the [CurseForge 3rd Party API Terms and Conditions](https://support.curseforge.com/en/support/solutions/articles/9000207405-curse-forge-3rd-party-api-terms-and-conditions).

## License

All code is available under the GPL-3.0-only license, like Prism Launcher's. See [LICENSE](LICENSE).

The logo and related assets are under the CC BY-SA 4.0 license.
