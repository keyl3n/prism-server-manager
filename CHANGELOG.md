# Changelog

Each release's section is used as its release notes. Add a `## X.Y.Z` section here before tagging a new version.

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
