// SPDX-License-Identifier: GPL-3.0-only
// The settings of the web panel and its logins, for admins.

import { get, post } from "/js/api.js";
import { findServer, serverIcon, state } from "/js/state.js";
import { attempt, button, checkBox, comboBox, confirm, dialog, form, formatDate, h, hint, lineEdit, link, List, message, plural, row, spinBox, tabs } from "/js/ui.js";

const roles = [
    ["read-only", "Read-only", "Can look at the servers, but change nothing. Passwords, tokens and the IP addresses of players are hidden."],
    ["write", "Write access", "Can control and change the servers, but not the web panel, its logins, or the settings that run programs on the computer. Plugins are programs, too, so only give it to people you trust."],
    ["admin", "Admin", "Can do everything, including the settings and the logins of the web panel."],
];
const roleName = (id) => roles.find(([role]) => role === id)?.[1] ?? id;
function describeAccess({ role, addsServers, deletesServers }) {
    const missing = [!addsServers && "add", !deletesServers && "delete"].filter(Boolean);
    return roleName(role) + (role === "write" && missing.length > 0 ? ` (can't ${missing.join(" or ")} servers)` : "");
}

/// Which servers a login gets to see, in a few words
function describeServers({ servers }) {
    if (!servers) {
        return "All";
    }
    const names = servers.map((id) => findServer(id)?.name).filter(Boolean);
    return names.length === 0 ? "None" : names.length > 2 ? plural(names.length, "server", "servers") : names.join(", ");
}

/// Lets an admin choose the servers that a login gets to see. The value is a list of IDs, or null for all of them.
function serverChoice(chosen) {
    const boxes = [...state.servers].sort((a, b) => a.name.localeCompare(b.name)).map((server) => {
        const check = checkBox([serverIcon(server.icon, 20), server.name], chosen?.includes(server.id), { value: server.id });
        check.title = server.id;
        return check;
    });
    const list = h("div", { class: "check-list" }, boxes.length > 0 ? boxes : hint("There are no servers yet."));
    const note = hint("The login can't tell that there are other servers. New servers aren't on its list until you add them, except for those it creates itself.");
    const which = comboBox([["all", "All servers"], ["some", "Only these servers"]], chosen ? "some" : "all", { onchange: () => update() });
    const update = () => list.hidden = note.hidden = which.value === "all";
    update();
    return {
        element: h("div", { class: "stacked" }, which, list, note),
        value: () => which.value === "all" ? null : boxes.filter(({ box }) => box.checked).map(({ box }) => box.value),
    };
}

/// Adds or changes a login. Returns whether it was saved.
async function askLogin(user, minimum) {
    const name = lineEdit(user?.name ?? "", { readOnly: Boolean(user), autocomplete: "off", autofocus: !user });
    const password = h("input", { type: "password", autocomplete: "new-password", placeholder: user ? "Unchanged" : "", minLength: minimum });
    const again = h("input", { type: "password", autocomplete: "new-password" });
    const role = comboBox(roles, user?.role ?? "read-only", { disabled: Boolean(user?.self), onchange: () => describe() });
    const description = hint("");
    const adding = checkBox("Can add new servers and copy existing ones", user?.addsServers ?? true);
    const deleting = checkBox("Can delete servers", user?.deletesServers ?? true);
    const servers = serverChoice(user?.servers);
    const fields = form(["Username:", name], ["Password:", password, `At least ${minimum} characters.`], ["Repeat it:", again], ["Access:", h("div", { class: "stacked" }, role, description, adding, deleting)], ["Servers:", servers.element]);
    const describe = () => {
        description.textContent = roles.find(([id]) => id === role.value)[2];
        adding.hidden = deleting.hidden = role.value !== "write";
        // admins could give themselves access to all of them anyway
        const field = servers.element.parentElement;
        field.hidden = field.previousElementSibling.hidden = role.value === "admin";
    };
    describe();
    const answer = await dialog({
        title: user ? "Edit Login" : "Add Login", icon: "accounts", className: "small", content: fields,
        buttons: [{
            text: "OK", primary: true, action: async () => {
                if (password.value !== again.value) {
                    await message("Password", "The two passwords aren't the same.");
                    return false;
                }
                return post("panel/users/set", { name: name.value.trim(), role: role.value, password: password.value, servers: role.value === "admin" ? null : servers.value(), addsServers: adding.box.checked, deletesServers: deleting.box.checked, new: !user });
            },
        }, { text: "Cancel" }],
    }).done;
    if (answer?.loggedOut) {
        // with the new password somebody has to log in again
        location.reload();
    }
    return Boolean(answer);
}

export async function panelSettings() {
    let data = await attempt(() => get("panel"));
    if (!data) {
        return;
    }
    const load = async () => {
        data = await get("panel");
        show();
    };

    // --- logins ---
    const users = new List({
        columns: [{ title: "Username", text: (user) => user.name + (user.self ? " (you)" : ""), sort: (user) => user.name }, { title: "Access", text: describeAccess, sort: (user) => user.role },
            { title: "Servers", text: describeServers, sort: describeServers }],
        key: (user) => user.name, sorted: [0, "up"], onSelect: () => showButtons(), onOpen: (user) => edit(user),
    });
    const edit = async (user) => await askLogin(user, data.minPasswordLength) && attempt(load);
    const editButton = button("Edit...", { onclick: () => edit(users.selected()[0]) });
    const removeButton = button("Delete", {
        onclick: async () => {
            const [{ name }] = users.selected();
            if (await confirm("Delete Login", `Delete the login "${name}"?`, "Delete", true)) {
                await attempt(() => post("panel/users/remove", { name }));
                await attempt(load);
            }
        },
    });
    const showButtons = () => {
        const [user] = users.selected();
        editButton.disabled = !user;
        removeButton.disabled = !user || user.self;
    };
    const logins = h("div", { class: "with-buttons" }, users.element, h("div", { class: "side-buttons" }, button("Add...", { onclick: () => edit(null) }), editButton, removeButton));

    // --- who is logged in ---
    const sessions = new List({
        columns: [{ title: "Username", text: (entry) => entry.user, sort: (entry) => entry.user }, { title: "Address", text: (entry) => entry.address }, { title: "Logged in", text: (entry) => formatDate(entry.created), sort: (entry) => entry.created },
            { title: "Last seen", text: (entry) => formatDate(entry.lastSeen), sort: (entry) => entry.lastSeen }],
        key: (entry) => JSON.stringify([entry.user, entry.address, entry.created]), sorted: [3, "down"], onSelect: ([entry]) => logOutButton.disabled = !entry,
    });
    const logOutButton = button("Log Out", {
        title: "Ends all sessions of this login", disabled: true, onclick: async () => {
            await attempt(() => post("panel/users/log-out", { name: sessions.selected()[0].user }));
            await attempt(load);
        },
    });

    // --- the connection ---
    const { settings } = data;
    const port = spinBox(settings.port, 1, 65535);
    const listen = comboBox([["any", "All devices that can reach this computer"], ["local", "Only this computer"]], settings.address);
    const secure = checkBox("Use HTTPS", settings.secure, { onchange: () => update() });
    const certificate = lineEdit(settings.certificate, { placeholder: "C:\\certificates\\panel.crt" });
    const key = lineEdit(settings.key, { placeholder: "C:\\certificates\\panel.key" });
    const update = () => certificate.disabled = key.disabled = !secure.box.checked;
    update();
    const apply = button("Apply", {
        className: "primary", onclick: async () => {
            const answer = await attempt(() => post("panel/settings", { port: port.valueAsNumber || settings.port, address: listen.value, secure: secure.box.checked, certificate: certificate.value, key: key.value }), "Web Panel");
            if (!answer) {
                return;
            }
            const next = `${answer.secure ? "https" : "http"}://${location.hostname}:${answer.port}/`;
            if (next === location.origin + "/") {
                message("Web Panel", "The settings were saved.");
            } else {
                shown.close();
                message("Web Panel", `The web panel moves to ${next}`, []);
                setTimeout(() => location.assign(next), 2500);
            }
        },
    });
    const connection = h("div", { class: "scroll" }, form(["Port:", port], ["Reachable for:", listen], secure, ["Certificate:", certificate, "The paths of PEM files on the computer the manager runs on."], ["Private key:", key]), row(apply),
        h("p", {}, "The web panel is available at:"), h("ul", {}, data.addresses.map((address) => h("li", {}, link(address)))),
        !data.encrypted && h("p", { class: "warning" }, "Without HTTPS, others in the same network can read what is sent, passwords included. Don't make the panel reachable from the internet like this; use HTTPS or a VPN like Tailscale or WireGuard."),
        hint("The web panel can only be turned off in the app, because nobody could turn it on again from here."));

    const show = () => {
        users.set(data.users);
        sessions.set(data.sessions);
        showButtons();
    };
    const shown = dialog({
        title: "Settings", icon: "settings", className: "medium",
        content: tabs([{ title: "Logins", content: logins }, { title: "Logged In", content: h("div", { class: "with-buttons" }, sessions.element, h("div", { class: "side-buttons" }, logOutButton)) }, { title: "Connection", content: connection }]),
        buttons: [{ text: "Close", primary: true }],
    });
    show();
}
