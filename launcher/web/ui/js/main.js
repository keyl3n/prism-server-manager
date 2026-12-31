// SPDX-License-Identifier: GPL-3.0-only
// The main window: the servers in their groups, with a toolbar on top and one for the selected server on the right.

import { post, serverPath, session } from "/js/api.js";
import { ask, attempt, button, confirm, h, icon, menu, message, plural, replace, stretch } from "/js/ui.js";
import { describeJobs, findServer, refresh, run, serverAddress, serverIcon, state, subscribe } from "/js/state.js";
import { addServer, changeGroup, chooseIcon, copyServer, deleteServer, killServer, startServer } from "/js/dialogs.js";
import { panelSettings } from "/js/panel.js";

const collapsed = new Set(JSON.parse(localStorage.getItem("collapsed-groups") ?? "[]"));
let selected = null;

export class MainWindow {
    constructor({ logOut }) {
        const write = session.canWrite;
        this.stopAll = button("Stop All Servers", { icon: "status-yellow", className: "tool", hidden: !write, onclick: () => this.stopEverything() });
        const user = button(session.user, { icon: "accounts", className: "tool", title: `Logged in as ${session.user} (${session.role})` });
        user.addEventListener("click", () => {
            const place = user.getBoundingClientRect();
            menu(place.right, place.bottom, [{ text: "Log Out", icon: "status-bad", action: logOut }]);
        });
        this.add = button("Add Server...", { icon: "new", className: "tool", hidden: true, onclick: () => addServer() });
        const toolbar = h("div", { class: "toolbar", role: "toolbar" },
            this.add,
            this.stopAll,
            session.isAdmin && button("Settings...", { icon: "settings", className: "tool", onclick: () => panelSettings() }),
            button("Help", { icon: "help", className: "tool", onclick: () => this.about() }), stretch(), user);
        this.view = h("div", { class: "server-view", onclick: (event) => event.target === this.view && this.select(null) });
        this.side = h("div", { class: "side-toolbar", role: "toolbar" });
        this.status = h("span");
        this.jobs = h("span");
        this.element = h("div", { class: "window main-window" }, toolbar, h("div", { class: "main-body" }, this.view, this.side),
            h("div", { class: "status-bar" }, this.status, stretch(), this.jobs));
        this.unsubscribe = subscribe(() => this.update());
        this.keys = (event) => this.keyPressed(event);
        document.addEventListener("keydown", this.keys);
    }

    opened() {
        document.title = session.app;
        this.fingerprint = null;
        this.update();
    }

    dispose() {
        this.unsubscribe();
        document.removeEventListener("keydown", this.keys);
    }

    select(id) {
        selected = id;
        this.update();
    }

    update() {
        const server = findServer(selected);
        this.stopAll.disabled = state.running === 0;
        this.add.hidden = !state.mayAddServers;
        this.jobs.textContent = describeJobs();
        this.status.textContent = server ? `${server.name}, ${server.status}` : `${plural(state.servers.length, "server", "servers")}, ${state.running} running`;
        document.title = (state.running > 0 ? `(${state.running}) ` : "") + session.app;
        // nothing is drawn again while nothing changes, so nothing flickers
        const fingerprint = JSON.stringify([state.servers, state.mayAddServers, state.mayDeleteServers, [...collapsed], selected]);
        if (fingerprint === this.fingerprint) {
            return;
        }
        this.fingerprint = fingerprint;
        this.showServers();
        this.showSide(server);
    }

    showServers() {
        if (state.servers.length === 0) {
            replace(this.view, h("div", { class: "empty-view" }, h("p", {}, "There are no servers yet."),
                state.mayAddServers && button("Add Server...", { icon: "new", onclick: () => addServer() })));
            return;
        }
        const groups = new Map();
        for (const server of [...state.servers].sort((a, b) => a.name.localeCompare(b.name, undefined, { numeric: true }))) {
            groups.set(server.group, [...groups.get(server.group) ?? [], server]);
        }
        const names = [...groups.keys()].sort((a, b) => (a === "") - (b === "") || a.localeCompare(b));
        const scroll = this.view.scrollTop;
        replace(this.view, names.map((name) => {
            const closed = collapsed.has(name);
            const title = h("button", {
                type: "button", class: "group-title" + (closed ? " closed" : ""), "aria-expanded": !closed, onclick: () => {
                    closed ? collapsed.delete(name) : collapsed.add(name);
                    localStorage.setItem("collapsed-groups", JSON.stringify([...collapsed]));
                    this.update();
                },
                oncontextmenu: (event) => this.groupMenu(event, name),
            }, h("span", { class: "arrow" }), h("span", {}, name || "Ungrouped"));
            return h("section", {}, title, closed ? null : h("div", { class: "servers" }, groups.get(name).map((server) => this.item(server))));
        }));
        this.view.scrollTop = scroll;
    }

    item(server) {
        const badges = h("span", { class: "badges" },
            server.running ? icon("status-running", 24) : server.crashed ? icon("status-bad", 24) : null,
            server.updates > 0 ? icon("checkupdate", 24) : null);
        const element = h("a", {
            href: serverAddress(server.id), class: "server" + (server.id === selected ? " selected" : ""), draggable: false,
            title: `${server.name}\n${server.status}` + (server.updates > 0 ? `\n${plural(server.updates, "update", "updates")} for plugins or mods` : ""),
        }, badges, serverIcon(server.icon, 48), h("span", { class: "server-name" }, server.name));
        // one click selects and two open, like in the app. On touch screens the second tap opens it.
        element.addEventListener("click", (event) => {
            if (event.ctrlKey || event.metaKey || event.shiftKey) {
                return;
            }
            event.preventDefault();
            if (selected === server.id && event.pointerType === "touch") {
                location.hash = serverAddress(server.id);
            } else {
                this.select(server.id);
            }
        });
        element.addEventListener("dblclick", () => location.hash = serverAddress(server.id));
        element.addEventListener("contextmenu", (event) => {
            event.preventDefault();
            this.select(server.id);
            menu(event.clientX, event.clientY, this.actions(server));
        });
        return element;
    }

    actions(server) {
        const write = session.canWrite;
        const open = { text: write ? "Edit..." : "Open...", icon: "settings", title: "Open the pages of the server", action: () => location.hash = serverAddress(server.id) };
        if (!write) {
            return [open];
        }
        const call = (what) => attempt(() => post(serverPath(server.id, what))).then(refresh);
        return [
            { text: "Start", icon: "launch", disabled: !server.canStart, action: () => startServer(server) },
            { text: "Stop", icon: "status-yellow", disabled: !server.running || server.state === "stopping", title: "Ask the server to save and shut down", action: () => call("stop") },
            { text: "Kill", icon: "status-bad", disabled: !server.running, title: "Kill the server process immediately, without saving", action: () => killServer(server) },
            null,
            open,
            { text: "Rename...", icon: "rename", action: () => this.rename(server) },
            { text: "Change Icon...", icon: "appearance", action: () => chooseIcon(server) },
            { text: "Change Group...", icon: "tag", action: () => changeGroup(server) },
            state.mayAddServers && { text: "Copy...", icon: "copy", disabled: server.running, action: () => copyServer(server) },
            state.mayDeleteServers && { text: "Delete", icon: "delete", disabled: server.running, action: () => deleteServer(server) },
        ].filter((action) => action !== false);
    }

    showSide(server) {
        this.side.hidden = !server;
        if (!server) {
            return;
        }
        const write = session.canWrite;
        const picture = h("button", { type: "button", class: "side-icon", title: write ? "Change the icon" : "", disabled: !write, onclick: () => chooseIcon(server) }, serverIcon(server.icon, 80));
        const name = h("button", { type: "button", class: "side-name", title: write ? "Rename the server" : "", disabled: !write, onclick: () => this.rename(server) }, server.name);
        replace(this.side, picture, name, this.actions(server).filter((action) => !["Rename...", "Change Icon..."].includes(action?.text)).map((action) => action === null
            ? h("div", { class: "side-line" })
            : button(action.text, { icon: action.icon, className: "tool", disabled: action.disabled ?? false, title: action.title ?? "", onclick: action.action })));
    }

    async rename(server) {
        const name = await ask("Rename Server", "Name:", server.name);
        if (name) {
            run(() => post(serverPath(server.id, "edit"), { name }), "Rename Server");
        }
    }

    groupMenu(event, name) {
        event.preventDefault();
        if (!session.canWrite || !name) {
            return;
        }
        menu(event.clientX, event.clientY, [
            {
                text: "Rename Group...", icon: "rename", action: async () => {
                    const next = await ask("Rename Group", "Name:", name);
                    if (next && next !== name) {
                        run(() => post("groups/rename", { group: name, name: next }));
                    }
                },
            },
            {
                text: "Delete Group", icon: "delete", action: async () => {
                    if (await confirm("Delete Group", `Delete the group ${name}? Its servers stay.`)) {
                        run(() => post("groups/delete", { group: name }));
                    }
                },
            },
        ]);
    }

    async stopEverything() {
        if (await confirm("Stop All Servers", `Stop all ${plural(state.running, "running server", "running servers")}?`)) {
            run(() => post("stop-all"));
        }
    }

    about() {
        message(`About ${session.app}`, `${session.app} ${session.version}\nWeb panel, logged in as ${session.user}.`);
    }

    keyPressed(event) {
        const server = findServer(selected);
        if (!server || event.target.closest("input, textarea, select, dialog, button") || document.querySelector("dialog[open]")) {
            return;
        }
        if (event.key === "Enter") {
            location.hash = serverAddress(server.id);
        } else if (event.key === "F2" && session.canWrite) {
            this.rename(server);
        } else if (event.key === "Delete" && state.mayDeleteServers && !server.running) {
            deleteServer(server);
        }
    }
}
