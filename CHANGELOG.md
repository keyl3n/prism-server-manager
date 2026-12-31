# Changelog

Each release's section is used as its release notes. Add a `## X.Y.Z` section here before tagging a new version.

## Unreleased

### Added

- **TAB:** with the TAB plugin or mod installed, a TAB page sets up all of it: the header and footer, the names in the player list and the value next to them, layouts, per-world and global player lists, nametags and sorting, the line below names, scoreboards, boss bars, animations, conditions, placeholder formats, refresh intervals and replacements, messages, MySQL and proxy support. Prefixes, names and suffixes of groups and players are set for everywhere or for single worlds and servers. Previews show colors, gradients and MiniMessage tags the way Minecraft draws them, scoreboards as a sidebar, layouts as their grid of slots, and animations as they play. The files keep their comments and can also be edited as text. They are edited while the server is stopped too; while it runs, saving reloads TAB. The page also runs TAB's commands: announcing scoreboards and boss bars, turning them and nametags on and off for players, testing placeholders, and TAB's diagnostics.
- **Text editor for colors and styles:** texts players see are edited like in a word processor instead of with & codes. Select text and pick one of Minecraft's sixteen colors, any other color, a gradient, bold, italic, underlined, strikethrough or magic text, and insert placeholders, animations, conditions and symbols from a menu. The header and footer, scoreboard lines, animations and messages are edited this way right on the page (a "Codes" button shows the codes instead); other texts, the prefixes and suffixes of groups and players (double-click one) and the texts of layout slots open the editor in a window. Copying copies the codes, and pasting codes brings their colors along. Lines that weren't changed keep the codes they were written with, MiniMessage tags included.
- **Web panel:** control the servers from a browser on another computer or a phone. It looks and works like the app: the list of servers, and the pages of each server for its overview, console, software, properties, players, LuckPerms, plugins or mods, data packs, worlds, configs, backups, schedule, settings, notes and logs. Everybody gets a login of their own with one of three roles. Admins have full control. Logins with write access can do everything except set up the web panel and its logins, and except what runs programs on the computer (commands, Java path, JVM arguments, uploaded JARs). Read-only logins see the pages but can't change anything, and passwords, tokens and IP addresses are hidden from them, also in the console and logs. For each login that isn't an admin you can choose which servers it sees; the others look as if they didn't exist. For each one with write access you can also choose whether it may add and copy servers, and whether it may delete them. It is turned off until you turn it on under Settings > Web Panel, where you also add logins, choose the port and set up HTTPS.
- **Icon in the system tray:** it shows whether servers are running or one crashed and how many players are online. Its menu starts, stops and restarts servers and opens their consoles. The manager can go on running in the tray when its window is closed.
- **Notifications:** on the desktop and in a Discord channel (through a webhook), when a server crashes, a backup fails, the TPS stay low, there are newer plugins, a server starts or stops, or players join and leave. You choose which of them are reported where, for all servers or for single ones.
- **Crash explainer:** when a server crashes or can't start, a banner above the console says in plain words what happened and what helps, with a button that opens the crash report. It recognizes wrong Java versions, too little memory, ports in use, missing, broken, duplicate or client-only mods and plugins, damaged worlds, the watchdog and more.
- **Configs page:** edit the config files of any plugin or mod as a tree of settings, with the comments of their authors next to them, or as text. YAML files keep their comments.
- **Hangar:** download and update plugins from PaperMC's Hangar, next to Modrinth.
- **Roll back plugins and mods:** updates keep the versions they replace, and "Roll Back..." on the Plugins and Mods pages puts one back.
- **Automatic update checks:** newer versions of plugins and mods are looked for in the background. Servers that have some get a badge in the list.

### Changed

- Quitting while servers are running asks whether to stop them first.

### Fixed

- On Windows, backing up a running server failed with "Could not read and compress ...", and left an unfinished `.zip.part` file behind.
- A server that stopped by itself while it was starting was treated as stopped normally. It now counts as crashed.
- On Windows, a server that Java couldn't start (because of a wrong JVM argument, for example) stayed on "Starting" until somebody closed Java's message box. The message now goes to the console and the server counts as crashed.
- A server you killed was shown as crashed.
- Searching plugins for Velocity found nothing until the version filter was cleared.
- "Copy Seed" on the Worlds page gave 0 for worlds of Paper 26.1 and newer.
- A server could be started while a backup of it was being restored.
- Servers that use the same backup folder deleted each other's automatic backups, skipped automatic backups because another server had just made one, and overwrote each other's backup when both made one at the same moment. The names of backups now say which server they are from. A shared folder can have automatic backups of earlier versions in it: they stay there until you delete them, or until only one server uses the folder.
- A server whose folder was copied by hand had the same ID as the original, so a shortcut to one of them could start the other. New shortcuts start the right one.

## 1.1.0

### Added

- **Import server folders:** the Import tab takes the folder of a server you set up yourself or with another server manager, a ZIP of one, or a link to such a ZIP (dropping one on the main window works too). It finds out which software runs the server (Vanilla, Paper, Folia, Purpur, Spigot, CraftBukkit, Fabric, Quilt, Forge, NeoForge, Velocity or Bedrock) by looking inside its JAR, along with the Minecraft version and build. The server keeps running on the files it has instead of downloading them again. The memory and JVM flags of its start script (`start.bat`, `run.sh`, `user_jvm_args.txt`, ...) are carried over. Servers it doesn't recognize run as a custom JAR. The folder is copied, so the original stays as it is.

### Fixed

- The Import tab listed CurseForge, Modrinth and Technic modpacks, which can't be imported.

## 1.0.0

### Added

- **Overview page:** the status, uptime and players of a server at a glance, with live graphs of its CPU, memory and ticks per second (TPS for Paper, Spigot, Purpur, Forge, NeoForge and Minecraft 1.20.3 or newer). It shows the address players on your network connect to, can look up your public address, and can test whether the server is reachable from the internet.
- **Backups:** back up the worlds or the whole server folder, also while the server runs (it pauses saving for a consistent copy). Back up automatically every few hours, skip that when nobody played, and back up before the server software changes. The newest automatic backups are kept, and backups are restored with a click.
- **Schedule:** restart, stop, start or back up a server and run console commands every day at set times or every few minutes while it runs. Restarts and stops are announced in the chat with a countdown.
- **Players:** an "All Players" tab with everyone who joined, their skin's face, play time, first and last visit and last address. Right-click a player to see their health, food, experience, game mode, position, inventory, ender chest, effects, statistics and advancements. The data of offline players is edited in their data file; online players are changed with commands.
- **Server software updates:** the Software page shows newer builds of the server software and newer game versions, and installs an update with a backup first.
- **Updates of Prism Server Manager:** like Prism Launcher, it can check its GitHub releases and install updates, stopping running servers first. This stays turned off until the releases are public.
- **Start when you log in**, optionally minimized. Servers set to start with Prism Server Manager then come back after the computer restarts.
- **Console:** it shows the colors servers print (ANSI colors and Minecraft's § codes, readable on light and dark themes). Filter it by level, use the command history of each server, and complete commands and player names with Tab.
- **LuckPerms:** with the LuckPerms plugin or mod installed, a LuckPerms page shows its groups, players and tracks and updates itself while it is open. Add and remove permissions (also temporary ones and ones for certain servers or worlds), parent groups, prefixes, suffixes and meta values, set weights and display names, and edit tracks and promote players. It works with every storage type, as it uses LuckPerms' own export and commands.
- **LuckPerms updates:** "Check for Updates" on the Plugins and Mods pages gets LuckPerms from luckperms.net, which has every build. Modrinth only has some of them, so LuckPerms jars from luckperms.net couldn't be matched there. The update list shows the changes since the installed build, the download is checked before it replaces the installed jar, and a jar a running server has open is left alone.

### Changed

- The license, credits and man page name Prism Server Manager. Prism Launcher's news, community links and wiki help buttons are gone.
- Warnings and errors of Paper, Velocity, Bedrock and newer Forge servers are colored in the console too.
- Restarting from the console window and scheduled restarts work the same way, also with the console window closed.

### Fixed

- Players weren't listed as online on newer Minecraft versions, which log joins as "System chat: ... joined the game".
- The console wasn't shown when a server started while its window was open.

## 0.1.3

### Fixed

- The plugins page listed the folders plugins keep their configs in, like `plugins/LuckPerms`, as if they were plugins. It now only lists plugin files.

## 0.1.2

### Added

- Linux (x86_64) builds: an AppImage and a portable tarball.
- macOS builds for Intel and Apple Silicon (macOS 12 or newer): a disk image and a zip.

### Changed

- The mod browser only shows mods that run on a server by default. Client-only mods like minimaps and shaders are hidden; untick "Server" in the filters to see everything.
- Bedrock servers aren't offered on macOS, as Mojang only publishes the Bedrock Dedicated Server for Windows and Linux.
- On Linux and macOS, building Spigot or CraftBukkit checks that Git is installed first and explains how to get it.

### Fixed

- A deleted server stayed in the list when some of its files couldn't be removed. It now disappears, and a message says where the leftover files are.

## 0.1.1

### Fixed

- The Download, Check for Updates and Change Version buttons on the Mods/Plugins and Data Packs pages did nothing.

### Changed

- The server properties editor has Save and Revert buttons that are always visible, and Ctrl+S saves. Changes are still saved automatically when the window is closed or the server is started.

## 0.1.0

The first release of Prism Server Manager, a Minecraft server manager based on Prism Launcher 11.1.1.

### Servers

- Every instance is a server with its own folder, software, settings and console. Run as many at once as your computer can handle.
- Server software: Vanilla, Fabric, Quilt, Forge, NeoForge, Paper, Folia, Purpur, Spigot, CraftBukkit, Velocity, Bedrock Dedicated Server, or a custom server JAR.
- The chosen software is downloaded and installed on the first start. Forge, NeoForge and Quilt run their installers; Spigot and CraftBukkit are compiled with BuildTools.
- A matching Java version is picked for each server and can be downloaded automatically.
- The Minecraft EULA is accepted once per server before its first start.

### Running

- Console with live output, a command input and Start / Restart / Stop / Kill. Stop saves and shuts the server down gracefully, and kills it after a timeout.
- Ports are checked against other running servers and other programs before a server starts.
- Optional automatic restart after crashes, with crash-loop protection, and servers that start together with the manager.

### Managing

- Editor for `server.properties` (or `velocity.toml`), with a form and a raw text view.
- Players page: online players, operators, whitelist, banned players and banned IPs.
- Download mods (Modrinth, CurseForge) and plugins (Modrinth), with dependencies and updates. Installed plugins show their name, version and authors.
- Data packs and worlds pages.
- Per-server and global settings for Java, memory, arguments, the stop command, environment variables and pre-launch / post-exit commands.

### Removed from Prism Launcher

- Accounts, game client launching, modpack platforms, resource packs, texture packs, shader packs, screenshots, the multiplayer server list and game options.
