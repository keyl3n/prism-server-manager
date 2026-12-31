// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { ask, attempt, button, checkBox, formatDate, formatDuration, h, hint, image, List, message, row, scale, tabs } from "/js/ui.js";
import { showPlayerData } from "/js/playerdata.js";

const lists = [["operators", "Operators"], ["whitelist", "Whitelist"], ["banned-players", "Banned Players"], ["banned-ips", "Banned IPs"]];

export function playerHead(uuid, size) {
    return image(`/api/heads/${encodeURIComponent(uuid || "none")}?size=${size * scale}`, size, "head");
}

export const playersPage = {
    id: "players",
    title: "Players",
    icon: "accounts",
    visible: (server) => server.java && !server.proxy,
    create(context) {
        const write = session.canWrite;
        const note = hint("");
        let data = null;

        const change = async (work, title) => {
            if (await attempt(work, title) !== undefined) {
                // the server writes its lists a moment after a command
                setTimeout(read, 800);
                read();
            }
        };
        const add = (list, name, reason = "") => change(() => context.post(`players/list/${list}/add`, { name, reason }), "Players");
        const remove = (list, names) => change(() => context.post(`players/list/${list}/remove`, { names }), "Players");
        const askReason = (title) => ask(title, "Reason (optional):", "", { empty: true });
        const kick = async (name) => {
            const reason = await askReason(`Kick ${name}`);
            if (reason !== undefined) {
                await change(() => context.post("players/kick", { name, reason }), "Kick");
            }
        };
        const ban = async (name) => {
            const reason = await askReason(`Ban ${name}`);
            if (reason !== undefined) {
                await add("banned-players", name, reason);
            }
        };
        const openData = (name) => {
            const known = [...data.players, ...data.online].find((player) => player.name.toLowerCase() === name.toLowerCase() && player.uuid);
            const entry = known ?? Object.values(data.lists).flat().find((player) => player.key.toLowerCase() === name.toLowerCase() && player.uuid);
            if (entry) {
                showPlayerData(context, name, entry.uuid);
            } else {
                message("Player Data", `The UUID of ${name} isn't known yet, so their data can't be found. It is known once they joined the server.`);
            }
        };
        const playerMenu = (name) => {
            const inList = (list) => data.lists[list].some((entry) => entry.key.toLowerCase() === name.toLowerCase());
            const show = { text: "Player Data...", icon: "accounts", action: () => openData(name) };
            if (!write) {
                return [show];
            }
            const online = data.online.some((player) => player.name.toLowerCase() === name.toLowerCase());
            const toggle = (list, added, removed) => inList(list) ? { text: removed, action: () => remove(list, [name]) } : { text: added, action: () => add(list, name) };
            return [show, null, { text: "Kick...", disabled: !online, action: () => kick(name) }, toggle("operators", "Make Operator", "Remove Operator"),
                toggle("whitelist", "Add to Whitelist", "Remove from Whitelist"),
                inList("banned-players") ? { text: "Pardon", action: () => remove("banned-players", [name]) } : { text: "Ban...", action: () => ban(name) }];
        };
        const nameColumn = (size) => ({ title: "Name", sort: (player) => player.name, content: (player) => h("span", { class: "with-icon" }, playerHead(player.uuid, size), player.name) });

        // --- who is on the server ---
        const online = new List({
            columns: [nameColumn(24)], key: (player) => player.name, multiple: true, empty: "Nobody is on the server.", className: "plain",
            onSelect: () => showButtons(), onOpen: (player) => openData(player.name), onMenu: ([player]) => playerMenu(player.name),
        });
        const forEach = (action) => async () => {
            for (const player of online.selected()) {
                await action(player.name);
            }
        };
        const onlineButtons = [
            button("Kick", { title: "Disconnect the player from the server", onclick: forEach(kick) }),
            button("Make Operator", { title: "Give the player operator permissions", onclick: forEach((name) => add("operators", name)) }),
            button("Add to Whitelist", { title: "Allow the player to join while the whitelist is on", onclick: forEach((name) => add("whitelist", name)) }),
            button("Ban", { title: "Ban the player from the server", onclick: forEach(ban) }),
        ];

        // --- everyone the server knows ---
        const search = h("input", { type: "search", placeholder: "Search", oninput: () => showPlayers() });
        const everyone = new List({
            columns: [nameColumn(24),
                { title: "Status", text: (player) => [player.online ? "Online" : "Offline", ...lists.filter(([id]) => player.lists.includes(id)).map(([id]) => ({ operators: "operator", whitelist: "whitelisted", "banned-players": "banned" })[id])].filter(Boolean).join(", "), sort: (player) => player.online ? 0 : 1 },
                { title: "Play time", text: (player) => player.playSeconds > 0 ? formatDuration(player.playSeconds) : "", sort: (player) => player.playSeconds },
                { title: "Last seen", text: (player) => player.online ? "Now" : formatDate(player.lastSeen), sort: (player) => player.online ? "9999" : player.lastSeen },
                { title: "First seen", text: (player) => formatDate(player.firstSeen), sort: (player) => player.firstSeen },
                { title: "Last address", text: (player) => player.address, sort: (player) => player.address }],
            key: (player) => player.uuid || player.name, empty: "Nobody has joined the server yet.", sorted: [3, "down"],
            onOpen: (player) => openData(player.name), onMenu: ([player]) => playerMenu(player.name),
        });
        const showPlayers = () => {
            const text = search.value.trim().toLowerCase();
            everyone.set(data.players.filter((player) => player.name.toLowerCase().includes(text) || player.uuid.includes(text)));
        };

        // --- the lists of the server ---
        const whitelist = checkBox("Only allow players on the whitelist to join", false, {
            disabled: !write, onchange: () => change(() => context.post("players/whitelist", { enabled: whitelist.box.checked }), "Whitelist"),
        });
        const listTabs = lists.map(([id, title]) => {
            const ips = id === "banned-ips";
            const bans = id.startsWith("banned");
            const columns = [ips ? { title: "IP", text: (entry) => entry.key, sort: (entry) => entry.key } : { title: "Name", text: (entry) => entry.key, sort: (entry) => entry.key }];
            if (bans) {
                columns.push({ title: "Reason", text: (entry) => entry.reason, sort: (entry) => entry.reason }, { title: "Since", text: (entry) => entry.created, sort: (entry) => entry.created },
                    { title: "Expires", text: (entry) => entry.expires, sort: (entry) => entry.expires });
            } else {
                if (id === "operators") {
                    columns.push({ title: "Level", text: (entry) => entry.level, sort: (entry) => entry.level });
                }
                columns.push({ title: "UUID", text: (entry) => entry.uuid, sort: (entry) => entry.uuid });
            }
            const removeButton = button(bans ? "Pardon" : "Remove", { disabled: true, onclick: () => remove(id, list.selected().map((entry) => entry.key)) });
            const list = new List({
                columns, key: (entry) => entry.key + entry.uuid, multiple: true, sorted: [0, "up"], empty: "The list is empty.",
                onSelect: (rows) => removeButton.disabled = rows.length === 0,
                onOpen: ips ? null : (entry) => openData(entry.key), onMenu: ips ? null : ([entry]) => playerMenu(entry.key),
            });
            const addButton = button(ips ? "Ban IP..." : "Add...", {
                onclick: async () => {
                    const name = await ask(title, ips ? "IP address to ban:" : "Player name:");
                    const reason = name && bans ? await askReason(title) : "";
                    if (name && reason !== undefined) {
                        await add(id, name, reason);
                    }
                },
            });
            return { id, title, list, content: h("div", { class: "fill" }, id === "whitelist" && whitelist, h("div", { class: "with-buttons" }, list.element, write && h("div", { class: "side-buttons" }, addButton, removeButton))) };
        });

        const showButtons = () => onlineButtons.forEach((made) => made.disabled = !data?.running || online.selected().length === 0);
        const read = context.every(4000, async () => {
            data = await context.get("players");
            online.set(data.online);
            showPlayers();
            listTabs.forEach((tab) => tab.list.set(data.lists[tab.id]));
            whitelist.box.checked = data.whitelist;
            note.hidden = !write;
            note.textContent = data.running ? "The server is running: changes are sent to it as console commands."
                : data.stopped ? "The server is stopped: changes are saved to its player lists and apply on the next start."
                    : "The server is starting or stopping: changes are saved to its player lists, but the server may overwrite them.";
            pages.setTitle(0, `Online (${data.online.length})`);
            showButtons();
        });
        const pages = tabs([
            { title: "Online", content: h("div", { class: "with-buttons" }, online.element, write && h("div", { class: "side-buttons" }, onlineButtons)) },
            { title: "All Players", content: h("div", { class: "fill" }, row(search), everyone.element, hint("Right-click a player for more, or double-click to see their data.")) },
            ...listTabs,
        ]);
        showButtons();
        return { element: h("div", { class: "fill" }, note, pages) };
    },
};
