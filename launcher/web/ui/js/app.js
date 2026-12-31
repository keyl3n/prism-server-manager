// SPDX-License-Identifier: GPL-3.0-only
// Decides what to show: the login, the main window, or the window of a server.

import { logIn, logOut, onLoggedOut, resume } from "/js/api.js";
import { attempt, button, h, lineEdit, replace } from "/js/ui.js";
import { startPolling, state, stopPolling, subscribe } from "/js/state.js";
import { MainWindow } from "/js/main.js";
import { ServerWindow } from "/js/server.js";

const app = document.getElementById("app");
const banner = h("div", { class: "banner", role: "alert", hidden: true }, "The connection to the manager is lost. Trying again...");
let current = null;

function show(view) {
    current?.dispose?.();
    current = view;
    replace(app, banner, view.element);
    view.opened?.();
}

function showLogin(note = "") {
    stopPolling();
    document.querySelectorAll("dialog, .menu").forEach((element) => element.remove());
    document.title = "Log In";
    const name = lineEdit("", { name: "username", autocomplete: "username", autocapitalize: "none", required: true });
    const password = h("input", { type: "password", name: "password", autocomplete: "current-password", required: true });
    const problem = h("div", { class: "login-problem", role: "alert" }, note);
    const enter = h("button", { type: "submit", class: "button primary" }, "Log In");
    const element = h("form", {
        class: "login", onsubmit: async (event) => {
            event.preventDefault();
            enter.disabled = true;
            problem.textContent = "";
            try {
                await logIn(name.value.trim(), password.value);
                await open();
            } catch (error) {
                problem.textContent = error.message;
                password.value = "";
                password.focus();
            }
            enter.disabled = false;
        },
    }, h("img", { src: "/logo.png", alt: "", width: 64, height: 64 }), h("h1", {}, "Prism Server Manager"),
        h("label", {}, "Username", name), h("label", {}, "Password", password), enter, problem);
    show({ element: h("div", { class: "login-page" }, element) });
    name.focus();
}

/// "#/server/<id>/<page>", so the browser's back button works and pages can be opened in tabs of their own
function route() {
    const [, kind, id, page] = location.hash.split("/").map(decodeURIComponent);
    if (kind === "server" && id) {
        if (current instanceof ServerWindow && current.id === id) {
            current.select(page);
        } else {
            show(new ServerWindow(id, page));
        }
    } else if (!(current instanceof MainWindow)) {
        show(new MainWindow({ logOut: leave }));
    }
}

async function open() {
    await startPolling();
    subscribe(() => banner.hidden = state.connected);
    current = null;
    route();
}

async function leave() {
    if (await attempt(logOut) !== undefined) {
        showLogin();
    }
}

window.addEventListener("hashchange", async () => {
    if (!state.loaded) {
        return;
    }
    // pages with changes ask before they go
    if (current?.leaving && location.hash !== current.address && !await current.leaving()) {
        history.replaceState(null, "", current.address);
        return;
    }
    route();
});
window.addEventListener("beforeunload", (event) => {
    if (current?.hasChanges?.()) {
        event.preventDefault();
    }
});

onLoggedOut(() => {
    if (state.loaded) {
        showLogin("You were logged out. Please log in again.");
    }
});

try {
    await resume();
    await open();
} catch (error) {
    if (error.status === 401) {
        showLogin();
    } else {
        replace(app, h("div", { class: "login-page" }, h("div", { class: "login" }, h("p", {}, error.message),
            button("Try Again", { onclick: () => location.reload() }))));
    }
}
