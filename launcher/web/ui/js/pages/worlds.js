// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { ask, attempt, button, chooseFiles, confirm, copyText, formatBytes, formatDate, h, hint, icon, image, List } from "/js/ui.js";
import { run } from "/js/state.js";
import { uploadFile } from "/js/dialogs.js";

export const worldsPage = {
    id: "worlds",
    title: "Worlds",
    icon: "worlds",
    visible: (server) => server.java && !server.proxy,
    create(context) {
        const write = session.canWrite;
        const running = h("div", { class: "notice", hidden: true }, "Stop the server to change its worlds.");
        let busy = false;
        const list = new List({
            columns: [
                { title: "Name", sort: (world) => world.name, content: (world) => h("span", { class: "with-icon" }, world.icon ? image(`/api/${context.path("worlds/icon")}?world=${encodeURIComponent(world.folder)}`, 32) : icon("worlds", 32), h("span", {}, world.name, world.active && h("span", { class: "hint" }, " (in use)"))) },
                { title: "Folder", text: (world) => world.folder, sort: (world) => world.folder }, { title: "Game Mode", text: (world) => world.gameMode, sort: (world) => world.gameMode },
                { title: "Last Played", text: (world) => formatDate(world.lastPlayed), sort: (world) => world.lastPlayed }, { title: "Size", text: (world) => formatBytes(world.size), sort: (world) => world.size, right: true }],
            key: (world) => world.folder, sorted: [0, "up"], empty: "There are no worlds yet.", onSelect: () => showButtons(),
            onMenu: ([world]) => write ? [{ text: "Rename...", disabled: busy || world.active, action: rename }, { text: "Copy...", disabled: busy, action: copy }, { text: "Copy Seed", action: copySeed }, null, { text: "Remove", icon: "delete", disabled: busy, action: remove }]
                : [{ text: "Copy Seed", action: copySeed }],
        });
        const chosen = () => list.selected()[0];
        const change = async (work, title) => {
            await run(work, title);
            await read();
        };
        const add = async () => {
            const [file] = await chooseFiles(".zip");
            if (file) {
                await change(() => uploadFile(context.path("worlds/add"), file, { name: file.name }), "Add World");
            }
        };
        const rename = async () => {
            const world = chosen();
            const name = await ask("World name", "Enter a new world name.", world.name);
            if (name) {
                await change(() => context.post("worlds/rename", { world: world.folder, name }), "Rename World");
            }
        };
        const copy = async () => {
            const world = chosen();
            const name = await ask("World name", "Enter a new name for the copy.", world.name);
            if (name) {
                await change(() => context.post("worlds/copy", { world: world.folder, name }), "Copy World");
            }
        };
        const remove = async () => {
            const world = chosen();
            if (await confirm("Confirm Deletion", `You are about to delete "${world.name}".\nIt goes to the recycle bin of the computer, if there is one.${world.active ? "\n\nThis is the world the server uses. It makes a new one the next time it starts." : ""}\n\nAre you sure?`, "Delete", true)) {
                await change(() => context.post("worlds/delete", { world: world.folder }), "Delete World");
            }
        };
        const resetIcon = () => change(() => context.post("worlds/reset-icon", { world: chosen().folder }), "Reset Icon");
        const copySeed = () => copyText(chosen().seed);
        const buttons = [
            write && [button("Add...", { title: "Upload a ZIP file with a world", onclick: add }), () => !busy],
            write && [button("Rename...", { onclick: rename }), (world) => !busy && world && !world.active],
            write && [button("Copy...", { onclick: copy }), (world) => !busy && world],
            write && [button("Remove", { onclick: remove }), (world) => !busy && world],
            write && [button("Reset Icon", { title: "Remove the icon of the world", onclick: resetIcon }), (world) => world?.icon],
            [button("Copy Seed", { onclick: copySeed }), (world) => world],
        ].filter(Boolean);
        const showButtons = () => buttons.forEach(([made, allowed]) => made.disabled = !allowed(chosen()));
        const read = context.every(10000, async () => {
            const answer = await context.get("worlds");
            busy = answer.running;
            running.hidden = !write || !busy;
            list.set(answer.worlds);
            showButtons();
        });
        const refreshButton = button("Refresh", { onclick: () => attempt(() => context.get("worlds", { refresh: "true" })).then(read) });
        showButtons();
        return {
            element: h("div", { class: "fill" }, running, h("div", { class: "with-buttons" }, list.element, h("div", { class: "side-buttons" }, buttons.map(([made]) => made), refreshButton)),
                hint("The server uses the world that is named in its properties (\"level-name\").")),
        };
    },
};
