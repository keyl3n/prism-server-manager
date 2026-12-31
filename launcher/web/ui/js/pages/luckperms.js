// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { ask, attempt, button, comboBox, confirm, dialog, form, formatDate, formatDuration, h, hint, lineEdit, List, message, replace, row, setOptions, spinBox, tabs } from "/js/ui.js";

const namePattern = /^[a-z0-9_-]+$/;
const contextPattern = /^[^=\s]+=[^=\s]+$/;
const durationPattern = /^(\d+(mo|[smhdwy]))+$/i;

const isPermission = (node) => node.type === "permission" || node.type === "regex_permission";
const isMeta = (node) => ["prefix", "suffix", "meta"].includes(node.type);

function expires(node) {
    if (!node.expiry) {
        return "";
    }
    const left = node.expiry - Date.now() / 1000;
    return left > 0 ? `in ${formatDuration(left)}` : "expired";
}

/// Asks for a new permission, parent or prefix. Returns the arguments of the command that adds it.
async function askNode(kind, groups, permissions) {
    const context = lineEdit("", { placeholder: "everywhere, or e.g. server=lobby world=world_nether" });
    const duration = lineEdit("", { placeholder: "for good, or e.g. 1h, 30m, 7d" });
    const problem = h("div", { class: "warning", role: "alert" });
    const rows = [["Where:", context], ["For how long:", duration], problem];
    let title;
    /// throws a text if something is wrong
    let read;
    if (kind === "permission") {
        title = "Add Permission";
        const node = lineEdit("", { placeholder: "essentials.home", list: "known-permissions", autofocus: true });
        const value = comboBox([["true", "Allowed (true)"], ["false", "Denied (false)"]], "true");
        rows.unshift(["Permission:", h("div", {}, node, h("datalist", { id: "known-permissions" }, permissions.map((known) => h("option", { value: known }))))], ["Value:", value]);
        read = (temporary) => {
            const text = node.value.trim();
            if (!text || /\s/.test(text)) {
                throw "Enter a permission without spaces.";
            }
            return ["permission", temporary ? "settemp" : "set", text, value.value];
        };
    } else if (kind === "parent") {
        title = "Add Parent Group";
        const group = comboBox(groups, groups[0]);
        rows.unshift(["Group:", group]);
        read = (temporary) => {
            if (!group.value) {
                throw "There is no group to add.";
            }
            return ["parent", temporary ? "addtemp" : "add", group.value];
        };
    } else {
        title = "Add Prefix, Suffix or Meta";
        const what = comboBox([["prefix", "Prefix"], ["suffix", "Suffix"], ["meta", "Meta value"]], "prefix", { onchange: () => update() });
        const priority = spinBox(100, 0, 1000000, { title: "Where several apply, the one with the highest priority is used" });
        const key = lineEdit("", { placeholder: "color" });
        const text = lineEdit("", { placeholder: "&a[Member] ", title: "Prefixes and suffixes take & color codes, like &a for green" });
        const update = () => {
            priority.disabled = what.value === "meta";
            key.disabled = what.value !== "meta";
        };
        update();
        rows.unshift(["Kind:", what], ["Priority:", priority], ["Key:", key], ["Text:", text]);
        read = (temporary) => {
            if (!text.value) {
                throw "Enter the text.";
            }
            if (what.value !== "meta") {
                return ["meta", (temporary ? "addtemp" : "add") + what.value, String(priority.valueAsNumber || 0), text.value];
            }
            const name = key.value.trim().toLowerCase();
            if (!namePattern.test(name)) {
                throw "Enter a key of letters, digits, _ and -.";
            }
            return ["meta", temporary ? "settemp" : "set", name, text.value];
        };
    }
    return dialog({
        title, className: "small", content: form(...rows),
        buttons: [{
            text: "OK", primary: true, action: () => {
                const places = context.value.split(/[\s,]+/).filter(Boolean);
                const time = duration.value.trim().toLowerCase();
                try {
                    const command = read(Boolean(time));
                    if (!places.every((place) => contextPattern.test(place))) {
                        throw "Write the places as key=value, like server=lobby.";
                    }
                    if (time && !durationPattern.test(time)) {
                        throw "Write the time like 30m, 12h, 7d or 1d12h.";
                    }
                    return [...command, ...time ? [time] : [], ...places];
                } catch (text) {
                    problem.textContent = text;
                    return false;
                }
            },
        }, { text: "Cancel" }],
    }).done;
}

function removeCommand(node) {
    const temporary = Boolean(node.expiry);
    const what = node.type === "inheritance" ? ["parent", temporary ? "removetemp" : "remove", node.group]
        : node.type === "prefix" || node.type === "suffix" ? ["meta", (temporary ? "removetemp" : "remove") + node.type, String(node.priority), node.text]
            : node.type === "meta" ? ["meta", temporary ? "unsettemp" : "unset", node.metaKey]
                : ["permission", temporary ? "unsettemp" : "unset", node.key];
    return [...what, ...node.contextArguments];
}

/// The permissions, parents, prefixes and so on of a group or a player
class HolderEditor {
    constructor(run) {
        this.run = run;
        this.holder = null;
        const where = { title: "Where", text: (node) => node.context || "everywhere", sort: (node) => node.context };
        const until = { title: "Expires", text: expires, sort: (node) => node.expiry };
        const make = (columns, empty) => new List({ columns: [...columns, where, until], key: (node) => [node.key, node.context, node.expiry].join("|"), multiple: true, empty, onSelect: () => this.showButtons() });
        this.permissions = make([{ title: "Permission", text: (node) => node.key, sort: (node) => node.key },
            { title: "Value", content: (node) => h("span", { class: node.value ? "allowed" : "denied" }, node.value ? "allowed" : "denied"), sort: (node) => node.value ? 0 : 1 }], "No permissions");
        this.parents = make([{ title: "Group", text: (node) => node.group, sort: (node) => node.group }], "No parent groups");
        this.meta = make([{ title: "Text or value", text: (node) => node.type === "meta" ? node.metaValue : node.text },
            { title: "Kind", text: (node) => ({ prefix: "Prefix", suffix: "Suffix", meta: "Meta" })[node.type], sort: (node) => node.type },
            { title: "Priority or key", text: (node) => node.type === "meta" ? node.metaKey : node.priority }], "No prefixes, suffixes or meta values");
        this.search = lineEdit("", { type: "search", placeholder: "Search permissions", oninput: () => this.showPermissions() });
        this.toggle = button("Allow/Deny", {
            title: "Turn the selected permissions from allowed to denied, or the other way around",
            onclick: () => this.run(this.permissions.selected().filter((node) => !node.expiry)
                .map((node) => [...this.command, "permission", "set", node.key, node.value ? "false" : "true", ...node.contextArguments])),
        });
        this.adders = [];
        this.removers = [];
        const page = (list, kind, ...more) => {
            const add = button("Add...", { onclick: () => this.add(kind) });
            const remove = button("Remove", { onclick: () => this.run(list.selected().map((node) => [...this.command, ...removeCommand(node)])) });
            this.adders.push(add);
            this.removers.push([list, remove]);
            return h("div", { class: "with-buttons" }, list.element, session.canWrite && h("div", { class: "side-buttons" }, add, remove, more));
        };
        this.element = tabs([
            { title: "Permissions", content: h("div", { class: "fill" }, row(this.search), page(this.permissions, "permission", this.toggle)) },
            { title: "Parent Groups", content: page(this.parents, "parent") },
            { title: "Prefix, Suffix and Meta", content: page(this.meta, "meta") },
        ]);
    }

    set(command, holder, data) {
        Object.assign(this, { command, holder, data });
        const nodes = holder?.nodes ?? [];
        this.showPermissions();
        this.parents.set(nodes.filter((node) => node.type === "inheritance"));
        this.meta.set(nodes.filter(isMeta));
        this.element.setTitle(0, `Permissions (${nodes.filter(isPermission).length})`);
        this.element.setTitle(1, `Parent Groups (${this.parents.rows.length})`);
        this.element.setTitle(2, `Prefix, Suffix and Meta (${this.meta.rows.length})`);
        this.showButtons();
    }

    showPermissions() {
        const text = this.search.value.trim().toLowerCase();
        this.permissions.set((this.holder?.nodes ?? []).filter((node) => isPermission(node) && node.key.toLowerCase().includes(text)).sort((a, b) => a.key < b.key ? -1 : 1));
    }

    showButtons() {
        const editable = Boolean(this.data?.live && this.holder);
        this.adders.forEach((add) => add.disabled = !editable);
        this.removers.forEach(([list, remove]) => remove.disabled = !editable || list.selected().length === 0);
        const chosen = this.permissions.selected();
        this.toggle.disabled = !editable || chosen.length === 0 || chosen.some((node) => node.expiry);
    }

    async add(kind) {
        const taken = this.holder.nodes.filter((node) => node.type === "inheritance" && !node.context && !node.expiry).map((node) => node.group);
        const groups = this.data.groups.map((group) => group.name).filter((name) => !taken.includes(name) && !(this.command[0] === "group" && this.command[1] === name));
        const known = new Set([...this.data.groups, ...this.data.users].flatMap((holder) => holder.nodes.filter(isPermission).map((node) => node.key)));
        const command = await askNode(kind, groups, [...known].sort());
        if (command) {
            await this.run([[...this.command, ...command]]);
        }
    }
}

export const luckPermsPage = {
    id: "luckperms",
    title: "LuckPerms",
    icon: "accounts",
    visible: (server) => server.luckPerms,
    create(context) {
        const write = session.canWrite;
        const status = h("div", { class: "hint" });
        const replies = h("div", { class: "hint selectable replies", hidden: true });
        let data = null;

        const run = async (commands) => {
            if (commands.length > 0 && await attempt(() => context.post("luckperms/run", { commands }), "LuckPerms") !== undefined) {
                setTimeout(read, 700);
            }
        };
        const refreshButton = button("Refresh", { hidden: !write, onclick: () => attempt(() => context.post("luckperms/refresh")).then(read) });
        const newName = async (title) => {
            const name = (await ask(title, "Name (lowercase letters, digits, _ and -):"))?.toLowerCase();
            if (name && !namePattern.test(name)) {
                await message(title, `"${name}" can't be a name here.`);
                return undefined;
            }
            return name;
        };

        // --- groups ---
        const groupList = new List({
            columns: [{ title: "Group", text: (group) => (group.displayName ? `${group.name} (${group.displayName})` : group.name) + ` · weight ${group.weight}` }],
            key: (group) => group.name, className: "plain", onSelect: () => showGroup(),
        });
        const groupTitle = h("h2");
        const displayName = lineEdit("", { placeholder: "the group name" });
        const weight = spinBox(0, 0, 1000000, { title: "Groups with more weight win when their permissions or prefixes disagree" });
        const setName = button("Set", {
            onclick: () => {
                const [group] = groupList.selected();
                const name = displayName.value.trim();
                // without the node of the display name the group name is shown again
                const old = group.nodes.find((node) => node.type === "display_name" && !node.context);
                run(name ? [["group", group.name, "setdisplayname", name]] : old ? [["group", group.name, "permission", "unset", old.key]] : []);
            },
        });
        const setWeight = button("Set", { onclick: () => run([["group", groupList.selected()[0].name, "setweight", String(weight.valueAsNumber || 0)]]) });
        const groupEditor = new HolderEditor(run);
        const newGroup = button("New...", {
            onclick: async () => {
                const name = await newName("New Group");
                if (name) {
                    await run([["creategroup", name]]);
                }
            },
        });
        const deleteGroup = button("Delete", {
            onclick: async () => {
                const [{ name }] = groupList.selected();
                if (await confirm("Delete Group", `Delete the group ${name}? Its members lose what it gave them.`)) {
                    await run([["deletegroup", name]]);
                }
            },
        });
        const showGroup = () => {
            const [group] = groupList.selected();
            groupTitle.textContent = group?.name ?? (data?.groups ? "No group selected" : "");
            const isNew = groupTitle.shown !== group?.name;
            groupTitle.shown = group?.name;
            if (isNew || document.activeElement !== displayName) {
                displayName.value = group?.displayName ?? "";
            }
            if (isNew || document.activeElement !== weight) {
                weight.value = group?.weight ?? 0;
            }
            groupEditor.set(["group", group?.name], group, data);
            const live = Boolean(data?.live);
            newGroup.disabled = !live;
            deleteGroup.disabled = !live || !group || group.name === "default";
            setName.disabled = setWeight.disabled = !live || !group;
        };

        // --- players ---
        const userSearch = lineEdit("", { type: "search", placeholder: "Search players", oninput: () => showUsers() });
        const userList = new List({ columns: [{ title: "Player", text: (user) => user.identifier }], key: (user) => user.uuid, className: "plain", onSelect: () => showUser() });
        const userTitle = h("div", { class: "selectable" });
        const track = comboBox([], "");
        const move = (action) => run([["user", userList.selected()[0].identifier, action, track.value]]);
        const promote = button("Promote", { onclick: () => move("promote") });
        const demote = button("Demote", { onclick: () => move("demote") });
        const userEditor = new HolderEditor(run);
        const showUsers = () => {
            const text = userSearch.value.trim().toLowerCase();
            userList.set((data?.users ?? []).filter((user) => user.identifier.toLowerCase().includes(text) || user.uuid.includes(text)));
            chooseFirst(userList);
            showUser();
        };
        const showUser = () => {
            const [user] = userList.selected();
            const parent = user?.nodes.find((node) => node.type === "inheritance")?.group;
            replace(userTitle, user ? [h("b", {}, user.identifier), h("div", {}, user.uuid), h("div", {}, `Primary group: ${user.primaryGroup || parent || "default"}`)] : data?.users && "No player selected");
            const tracks = (data?.tracks ?? []).map((entry) => entry.name);
            if (JSON.stringify(tracks) !== track.known) {
                track.known = JSON.stringify(tracks);
                setOptions(track, tracks, track.value);
            }
            userEditor.set(["user", user?.identifier], user, data);
            promote.disabled = demote.disabled = !data?.live || !user || tracks.length === 0;
        };

        // --- tracks ---
        const trackList = new List({ columns: [{ title: "Track", text: (entry) => entry.name }], key: (entry) => entry.name, className: "plain", onSelect: () => showTrack() });
        const trackGroups = new List({ columns: [{ title: "Group", text: (name) => name }], className: "plain", onSelect: () => showTrackButtons() });
        const newTrack = button("New...", {
            onclick: async () => {
                const name = await newName("New Track");
                if (name) {
                    await run([["createtrack", name]]);
                }
            },
        });
        const deleteTrack = button("Delete", {
            onclick: async () => {
                const [{ name }] = trackList.selected();
                if (await confirm("Delete Track", `Delete the track ${name}? The groups stay.`)) {
                    await run([["deletetrack", name]]);
                }
            },
        });
        const addGroup = button("Add...", {
            onclick: async () => {
                const [entry] = trackList.selected();
                const choices = data.groups.map((group) => group.name).filter((name) => !entry.groups.includes(name));
                if (choices.length === 0) {
                    await message("Add Group", "All groups are on this track already.");
                    return;
                }
                const choice = comboBox(choices, choices[0]);
                if (await dialog({
                    title: "Add Group", className: "small", content: h("label", { class: "stacked" }, `Group to add at the end of ${entry.name}:`, choice),
                    buttons: [{ text: "OK", primary: true, result: true }, { text: "Cancel" }],
                }).done === true) {
                    await run([["track", entry.name, "append", choice.value]]);
                }
            },
        });
        const removeGroup = button("Remove", { onclick: () => run([["track", trackList.selected()[0].name, "remove", trackGroups.selected()[0]]]) });
        const moveBy = (by) => {
            const [entry] = trackList.selected();
            const [group] = trackGroups.selected();
            // the positions of "track insert" start at 1
            const target = entry.groups.indexOf(group) + by + 1;
            run([["track", entry.name, "remove", group], ["track", entry.name, "insert", group, String(target)]]);
        };
        const up = button("Move Up", { onclick: () => moveBy(-1) });
        const down = button("Move Down", { onclick: () => moveBy(1) });
        const showTrack = () => {
            trackGroups.set(trackList.selected()[0]?.groups ?? []);
            showTrackButtons();
        };
        const showTrackButtons = () => {
            const live = Boolean(data?.live);
            const [entry] = trackList.selected();
            const index = entry ? entry.groups.indexOf(trackGroups.selected()[0]) : -1;
            newTrack.disabled = !live;
            deleteTrack.disabled = addGroup.disabled = !live || !entry;
            removeGroup.disabled = !live || index < 0;
            up.disabled = !live || index < 1;
            down.disabled = !live || index < 0 || index === entry.groups.length - 1;
        };

        const chooseFirst = (list) => list.selected().length === 0 && list.shown.length > 0 && list.select([list.key(list.shown[0])], false);
        const describe = () => {
            if (!data.live) {
                return data.groups ? `The server is stopped. This is what LuckPerms had on ${formatDate(data.updated)}; start the server to change it.`
                    : "Start the server to see the groups, users and tracks of LuckPerms.";
            }
            if (data.groups) {
                return `Updated ${formatDate(data.updated)}. Updates every 30 seconds while this page is open, and right after changes.`;
            }
            return data.refreshing ? "Asking LuckPerms for its data..." : "Waiting for LuckPerms...";
        };
        const read = context.every(3000, async () => {
            data = await context.get("luckperms");
            status.textContent = [describe(), data.error].filter(Boolean).join("\n");
            replies.textContent = data.replies.slice(-6).join("\n");
            replies.hidden = data.replies.length === 0;
            refreshButton.disabled = !data.live || data.refreshing;
            groupList.set(data.groups ?? []);
            chooseFirst(groupList);
            showGroup();
            showUsers();
            trackList.set(data.tracks ?? []);
            chooseFirst(trackList);
            showTrack();
        });
        showGroup();
        showUser();
        showTrack();
        const split = (left, right) => h("div", { class: "split" }, h("div", { class: "split-left" }, left), h("div", { class: "split-right" }, right));
        const fields = h("fieldset", { class: "bare", disabled: !write }, form(["Display name:", row(displayName, write && setName)], ["Weight:", row(weight, write && setWeight)]));
        return {
            element: h("div", { class: "fill" }, h("div", { class: "row" }, status, refreshButton), replies, tabs([
                { title: "Groups", content: split([groupList.element, write && row(newGroup, deleteGroup)], [groupTitle, fields, groupEditor.element]) },
                { title: "Users", content: split([userSearch, userList.element, hint("Players show up here once they joined the server.")], [userTitle, write && row(h("span", {}, "Track:"), track, promote, demote), userEditor.element]) },
                { title: "Tracks", content: split([trackList.element, write && row(newTrack, deleteTrack)],
                    [hint("Players are promoted from one group of a track to the next, from top to bottom."), h("div", { class: "with-buttons" }, trackGroups.element, write && h("div", { class: "side-buttons" }, addGroup, removeGroup, up, down))]) },
            ])),
        };
    },
};
