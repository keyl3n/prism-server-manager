// SPDX-License-Identifier: GPL-3.0-only
// The window of a server: its pages on the left, and the buttons to start and stop it at the bottom.

import { ApiError, get, post, serverPath, session } from "/js/api.js";
import { attempt, button, h, icon, message, replace, stretch } from "/js/ui.js";
import { describeJobs, findServer, refresh, serverAddress, state, subscribe } from "/js/state.js";
import { killServer, startServer } from "/js/dialogs.js";
import { overviewPage } from "/js/pages/overview.js";
import { consolePage } from "/js/pages/console.js";
import { softwarePage } from "/js/pages/software.js";
import { propertiesPage } from "/js/pages/properties.js";
import { playersPage } from "/js/pages/players.js";
import { luckPermsPage } from "/js/pages/luckperms.js";
import { contentPage, dataPacksPage } from "/js/pages/content.js";
import { worldsPage } from "/js/pages/worlds.js";
import { configsPage } from "/js/pages/configs.js";
import { backupsPage } from "/js/pages/backups.js";
import { schedulePage } from "/js/pages/schedule.js";
import { settingsPage } from "/js/pages/settings.js";
import { notesPage } from "/js/pages/notes.js";
import { logsPage } from "/js/pages/logs.js";

/// { id, title or title(server), icon, visible(server), create(context) }
/// create() returns { element, hasChanges(), save(), update(server) }, all but the element are optional
const pages = [overviewPage, consolePage, softwarePage, propertiesPage, playersPage, luckPermsPage, contentPage, dataPacksPage, worldsPage,
    configsPage, backupsPage, schedulePage, settingsPage, notesPage, logsPage];

/// What pages get to work with
class Context {
    constructor(window) {
        this.window = window;
        this.id = window.id;
        this.timers = new Set();
        this.closed = false;
    }
    get server() { return findServer(this.id); }
    get(path, params) { return get(serverPath(this.id, path), params); }
    post(path, body) { return post(serverPath(this.id, path), body); }
    path(path) { return serverPath(this.id, path); }
    open(page) { this.window.go(page); }

    /// Calls something now and again and again while the page is open. Errors are shown once, and end when it works again.
    every(milliseconds, work) {
        let timer;
        let busy = false;
        const next = () => {
            clearTimeout(timer);
            if (!this.closed) {
                timer = setTimeout(turn, milliseconds);
            }
        };
        const turn = async () => {
            if (this.closed || busy) {
                return;
            }
            if (document.hidden) {
                next();
                return;
            }
            busy = true;
            try {
                await work();
                this.window.showProblem("");
            } catch (error) {
                if (!this.closed && error.status !== 401) {
                    // those of the manager are for the user, anything else is a mistake in the scripts
                    if (!(error instanceof ApiError)) {
                        console.error(error);
                    }
                    this.window.showProblem(error.message);
                }
            }
            busy = false;
            next();
        };
        this.timers.add(() => clearTimeout(timer));
        turn();
        return turn;
    }

    close() {
        this.closed = true;
        this.timers.forEach((stop) => stop());
    }
}

export class ServerWindow {
    constructor(id, page) {
        this.id = id;
        this.list = h("nav", { class: "page-list" });
        this.title = h("h1");
        this.titleIcon = h("span", { class: "page-icon" });
        this.problem = h("div", { class: "page-problem", role: "alert", hidden: true });
        this.body = h("div", { class: "page-body" });
        const write = session.canWrite;
        this.start = button("Start", { title: "Start the server", hidden: !write, onclick: () => startServer(this.server) });
        this.restart = button("Restart", { title: "Stop the server gracefully and start it again", onclick: () => this.call("restart") });
        this.stop = button("Stop", { title: "Ask the server to save and shut down", onclick: () => this.call("stop") });
        this.kill = button("Kill", { title: "Kill the server process immediately, without saving", hidden: !write, onclick: () => killServer(this.server) });
        this.status = h("span", { class: "window-status" });
        this.element = h("div", { class: "window server-window" },
            h("div", { class: "window-title" }, button("", { icon: "server", className: "flat back", title: "Back to all servers", onclick: () => this.close() }), this.name = h("span"), stretch(), this.jobs = h("span", { class: "hint" })),
            h("div", { class: "server-body" }, this.list,
                h("div", { class: "page" }, h("div", { class: "page-title" }, this.titleIcon, this.title), this.problem, this.body)),
            h("div", { class: "button-bar" }, this.status, stretch(), this.start, this.restart, this.stop, this.kill, button("Close", { onclick: () => this.close() })));
        this.wanted = page || "overview";
        this.unsubscribe = subscribe(() => this.update());
        this.keys = (event) => {
            if (event.key.toLowerCase() === "s" && (event.ctrlKey || event.metaKey)) {
                event.preventDefault();
                if (this.hasChanges() && !document.querySelector("dialog[open]")) {
                    this.view.save();
                }
            }
        };
        document.addEventListener("keydown", this.keys);
    }

    get server() { return findServer(this.id); }
    get address() { return serverAddress(this.id, this.page?.id); }

    opened() {
        this.update();
        if (this.server) {
            this.select(this.wanted);
        }
    }

    dispose() {
        this.unsubscribe();
        document.removeEventListener("keydown", this.keys);
        this.context?.close();
    }

    /// Opens a page, by its address so the back button works
    go(page) {
        location.hash = serverAddress(this.id, page);
    }

    select(id) {
        const server = this.server;
        const visible = pages.filter((page) => !page.visible || page.visible(server));
        const page = visible.find((entry) => entry.id === id) ?? visible[0];
        if (page === this.page) {
            return;
        }
        this.context?.close();
        this.page = page;
        this.showProblem("");
        this.context = new Context(this);
        history.replaceState(null, "", this.address);
        this.title.textContent = this.titleOf(page, server);
        replace(this.titleIcon, icon(page.icon, 24));
        this.view = page.create(this.context, server);
        replace(this.body, this.view.element);
        this.showPages(server);
        this.view.update?.(server);
    }

    titleOf(page, server) {
        return typeof page.title === "function" ? page.title(server) : page.title;
    }

    showPages(server) {
        const fingerprint = JSON.stringify([this.page?.id, pages.map((page) => !page.visible || page.visible(server)), server.updates > 0]);
        if (fingerprint === this.listFingerprint) {
            return;
        }
        this.listFingerprint = fingerprint;
        replace(this.list, pages.filter((page) => !page.visible || page.visible(server)).map((page) =>
            h("a", { href: serverAddress(this.id, page.id), class: page === this.page ? "selected" : "", "aria-current": page === this.page ? "page" : "false" },
                icon(page.icon, 24), h("span", {}, this.titleOf(page, server)), page.id === "content" && server.updates > 0 ? h("span", { class: "count" }, server.updates) : null)));
        // on phones the pages are in a row that is too long for the screen
        this.list.querySelector(".selected")?.scrollIntoView({ block: "nearest", inline: "center" });
    }

    update() {
        const server = this.server;
        if (!server) {
            // somebody deleted it, or took it away from this login
            if (state.loaded && !this.gone) {
                this.gone = true;
                this.view = null;
                location.hash = "#/";
                message("Server", "This server doesn't exist (any more).");
            }
            return;
        }
        const write = session.canWrite;
        const stopping = server.state === "stopping";
        this.name.textContent = server.name;
        this.jobs.textContent = describeJobs();
        this.status.textContent = server.status;
        document.title = `${server.name} – ${session.app}`;
        this.start.disabled = !server.canStart;
        this.restart.hidden = !write || !server.running;
        this.restart.disabled = stopping || server.restarting;
        this.stop.hidden = !write || !server.running;
        this.stop.disabled = stopping;
        this.kill.disabled = !server.running;
        if (this.page) {
            this.showPages(server);
            this.view?.update?.(server);
        }
    }

    showProblem(text) {
        this.problem.textContent = text;
        this.problem.hidden = !text;
    }

    call(what) {
        attempt(() => post(serverPath(this.id, what))).then(refresh);
    }

    close() {
        location.hash = "#/";
    }

    hasChanges() {
        return Boolean(this.view?.hasChanges?.());
    }

    /// Asks about changes that aren't saved. Returns whether the page may be left.
    async leaving() {
        if (!this.hasChanges()) {
            return true;
        }
        const answer = await message("Unsaved Changes", "Save the changes on this page?", [
            { text: "Save", primary: true, result: "save" }, { text: "Discard", result: "discard" }, { text: "Cancel" }]);
        if (answer === "save") {
            return await this.view.save() !== false;
        }
        return answer === "discard";
    }
}
