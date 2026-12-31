# Prism Server Manager

Prism Server Manager sets up and runs Minecraft servers. Each instance is a server with its own folder, software, settings and console, and you can run as many at once as your computer can handle.

It is a **fork** of [Prism Launcher](https://prismlauncher.org) 11.1.1. It is **not** Prism Launcher, and it is not endorsed by or affiliated with the Prism Launcher project.

## Features

- **Server software:** Vanilla, Fabric, Quilt, Forge, NeoForge, Paper, Folia, Purpur, Spigot, CraftBukkit, Velocity, Bedrock Dedicated Server, or your own server JAR. Pick a version (and loader or build) and the server is downloaded and installed on its first start:
  - Forge, NeoForge and Quilt run their installers;
  - Spigot and CraftBukkit are compiled with SpigotMC's BuildTools.
- **Java:** each server gets a Java version that matches its Minecraft version. Java can be downloaded automatically.
- **Web panel:** control the servers from a browser, with pages that look and work like the ones of the app. Everybody gets a login of their own: admins have full control, write access is everything but the web panel itself and what runs programs on the computer, and read-only logins see everything but passwords and IP addresses. See [Web panel](#web-panel).
- **Overview:** status, uptime and players at a glance, live CPU, memory and TPS graphs, and the addresses players connect to, with a public address lookup and a test whether the server can be reached from the internet.
- **Console:** live server output in the colors the server prints, with a level filter, a command input with history per server and Tab completion, and Start / Restart / Stop / Kill. Stop asks the server to save and shut down, and kills it after a timeout.
- **Crash explainer:** when a server crashes or can't start, a banner says in plain words why and what helps, and opens the crash report.
- **Server properties editor:** a form for `server.properties` (or `velocity.toml`), plus raw text editing.
- **Players:** see who is online and everyone who ever joined, with skin heads, play time, first and last seen and the last address. Right-click a player to see and edit their health, food, experience, game mode, position, inventory, ender chest, effects and statistics. Manage operators, the whitelist, banned players and banned IPs. While the server runs, changes are sent as console commands; while it's stopped, the files are edited directly.
- **LuckPerms:** when the LuckPerms plugin or mod is installed, a page shows its groups, players and tracks and keeps them up to date. Permissions, parent groups, prefixes, suffixes, meta values, weights and tracks are changed with LuckPerms' own commands, so every storage type works.
- **TAB:** when the TAB plugin or mod is installed, a page covers all of its settings: header and footer, player list names and values, layouts, nametags, sorting, scoreboards, boss bars, groups and players, animations, conditions, placeholders, messages, MySQL and proxy support, with previews of colors, scoreboards and layouts. Texts are edited in a visual editor with color and style buttons, so nobody has to remember & codes. The files keep their comments, and saving reloads TAB while the server runs. TAB's commands for players and its diagnostics are on the page too.
- **Configs:** the config files of every plugin and mod as a tree of settings with their comments, or as text.
- **Backups:** back up the worlds or the whole server, also while it runs, by hand, every few hours and before the server software changes. Old automatic backups are cleaned up, and a backup is restored with a click.
- **Schedule:** restart, stop, start or back up servers and run commands at set times or every few minutes. Restarts and stops are announced to the players with a countdown.
- **Notifications and tray icon:** hear about crashes, failed backups, low TPS, updates and players on the desktop or in a Discord channel. The icon in the system tray starts and stops servers, and keeps the manager running without a window.
- **Updates:** the Software page shows newer builds and versions of the server software. Prism Server Manager can check its GitHub releases for updates of itself; that is turned off until the releases are public (`-DLauncher_ENABLE_UPDATES=ON`).
- **Mods and plugins:** download mods for modded servers and plugins for plugin servers from Modrinth and Hangar (mods also from CurseForge), with dependencies. Newer versions are looked for in the background, and an update that causes trouble is rolled back with a click. LuckPerms is updated from luckperms.net, which has every build. Data packs and worlds can be managed too.
- **Running many servers:** before starting a server, its ports are checked against other running servers and other programs. Servers can restart automatically after a crash, with crash-loop protection, and can start together with the manager, which can start when you log in.
- **Per-server settings:** Java, memory, JVM and server arguments, stop command and timeout, environment variables, and pre-launch / post-exit commands. Everything can also be set as global defaults.

## Web panel

Turn it on under Settings > Web Panel, after adding at least one login there. The page then shows the addresses to open, by default on port 8850. The panel runs as long as the manager does, also when only its icon in the system tray is left.

| | Admin | Write access | Read-only |
| --- | --- | --- | --- |
| See the servers and their pages | yes, all of them | yes | yes, without passwords, tokens and IP addresses |
| Start and stop servers, send commands, change settings, files, players, worlds and backups | yes | yes | no |
| Add and copy servers | yes | yes, unless you turn it off for the login | no |
| Delete servers | yes | yes, unless you turn it off for the login | no |
| Commands that run on the computer, Java path, JVM arguments, custom and uploaded JARs | yes | no | no |
| Settings and logins of the web panel | yes | no | no |

- Logins with write access and read-only logins see all servers, or only the ones you choose when you add or edit the login. The others look as if they didn't exist: they aren't in the list, and their addresses, groups and running tasks aren't shown either. New servers are hidden from these logins until you add them, except for servers that the login created or copied itself.
- Hiding servers doesn't lock up plugins: one that somebody with write access installs can still reach the files of the other servers.
- If servers share a backup folder, a login only sees the backups of the servers it sees. Backups made by version 1.1.0 or earlier don't tell which server they are from, so they are hidden if the login doesn't see all of these servers.
- Only give write access to people you trust: plugins and mods they download, and commands of plugins, run on your computer too.
- Without HTTPS, passwords and everything else can be read by others in the same network. For access over the internet, use a VPN such as Tailscale or WireGuard, a reverse proxy with HTTPS, or a certificate of your own (Settings > Web Panel). Don't forward the port without one of them.
- Addresses that keep guessing passwords are locked out for a while.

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
