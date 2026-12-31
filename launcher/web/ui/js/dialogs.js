// SPDX-License-Identifier: GPL-3.0-only
// Dialogs that the main window and the window of a server share.

import { get, post, serverPath, session, upload } from "/js/api.js";
import { button, checkBox, chooseFiles, comboBox, confirm, dialog, form, h, lineEdit, link, List, message, replace, row, setOptions, spinBox } from "/js/ui.js";
import { run, serverIcon, state } from "/js/state.js";

// --- starting and stopping ------------------------------------------------------------------------------------------------

export async function startServer(server) {
    if (!server?.canStart) {
        return;
    }
    let acceptEula = false;
    if (server.needsEula) {
        const answer = await dialog({
            title: "Minecraft EULA", className: "small",
            content: h("div", { class: "message" },
                h("p", {}, "To run a Minecraft server you need to agree to the ", link("https://aka.ms/MinecraftEULA", "Minecraft End User License Agreement"), "."),
                h("p", {}, `Do you agree to the EULA for the server "${server.name}"?`)),
            buttons: [{ text: "I Agree", primary: true, result: true }, { text: "Cancel" }],
        }).done;
        if (answer !== true) {
            return;
        }
        acceptEula = true;
    }
    await run(() => post(serverPath(server.id, "start"), { acceptEula }), "Start Server");
}

export async function killServer(server) {
    if (server?.running && await confirm("Kill Server", `Kill ${server.name}? What it didn't save yet is lost.\n\n"Stop" lets it save first.`, "Kill", true)) {
        await run(() => post(serverPath(server.id, "kill")), "Kill Server");
    }
}

// --- the toolbar ----------------------------------------------------------------------------------------------------------

export async function deleteServer(server) {
    const answer = await message("Delete Server", `Delete the server "${server.name}" with its worlds and everything else in its folder?\n\nIts files go to the recycle bin of the computer, if there is one.`,
        [{ text: "Delete", danger: true, result: true }, { text: "Cancel" }]);
    if (answer === true) {
        await run(() => post(serverPath(server.id, "delete"), { name: server.name }), "Delete Server");
    }
}

export async function copyServer(server) {
    const name = lineEdit(`Copy of ${server.name}`, { autofocus: true });
    const worlds = checkBox("Copy the worlds", true);
    const answer = await dialog({
        title: "Copy Server", icon: "copy", className: "small", content: form(["Name:", name], worlds),
        buttons: [{ text: "Copy", primary: true, action: () => name.value.trim() ? { name: name.value.trim(), worlds: worlds.box.checked } : false }, { text: "Cancel" }],
    }).done;
    if (answer) {
        await run(() => post(serverPath(server.id, "copy"), answer), "Copy Server");
    }
}

function groupField(value) {
    const names = h("datalist", { id: "groups" }, state.groups.filter(Boolean).map((name) => h("option", { value: name })));
    const field = lineEdit(value, { list: "groups", placeholder: "No group" });
    return { field, element: h("div", {}, field, names) };
}

export async function changeGroup(server) {
    const group = groupField(server.group);
    const answer = await dialog({
        title: "Change Group", icon: "tag", className: "small", content: h("label", { class: "stacked" }, "Enter a new group name, or leave it empty:", group.element),
        buttons: [{ text: "OK", primary: true, action: () => ({ group: group.field.value.trim() }) }, { text: "Cancel" }],
    }).done;
    if (answer) {
        await run(() => post(serverPath(server.id, "edit"), answer), "Change Group");
    }
}

/// Returns the name of an icon
async function pickIcon(current) {
    const { icons } = await get("server-icons");
    let picked = current;
    const tiles = icons.map((key) => h("button", {
        type: "button", class: "icon-tile" + (key === current ? " selected" : ""), title: key,
        onclick: (event) => {
            picked = key;
            tiles.forEach((tile) => tile.classList.toggle("selected", tile === event.currentTarget));
        },
        ondblclick: () => asked.close(key),
    }, serverIcon(key, 48), h("span", {}, key)));
    const asked = dialog({
        title: "Pick an Icon", icon: "appearance", className: "medium", content: h("div", { class: "icon-grid" }, tiles),
        buttons: [{ text: "OK", primary: true, action: () => picked }, { text: "Cancel" }],
    });
    return asked.done;
}

export async function chooseIcon(server) {
    if (!session.canWrite) {
        return;
    }
    const key = await run(async () => ({ key: await pickIcon(server.icon) }));
    if (key?.key && key.key !== server.icon) {
        await run(() => post(serverPath(server.id, "edit"), { icon: key.key }), "Change Icon");
    }
}

// --- server software ------------------------------------------------------------------------------------------------------

/// Lists to choose the version and build of a kind of server software from
export class VersionPicker {
    constructor(onChange = () => {}) {
        this.onChange = onChange;
        this.type = null;
        this.versions = [];
        this.search = lineEdit("", { type: "search", placeholder: "Search", oninput: () => this.show() });
        this.previews = checkBox("Show snapshots, pre-releases and previews", false, { onchange: () => this.show() });
        const columns = [
            { title: "Version", content: (version) => h("span", {}, version.name, version.recommended ? h("span", { class: "star", title: "Recommended" }, " ★") : null) },
            { title: "Released", text: (version) => version.time ? new Date(version.time).toLocaleDateString() : "" },
        ];
        this.list = new List({ columns, key: (version) => version.id, onSelect: () => this.versionChosen(), empty: "" });
        this.builds = comboBox([], "", { onchange: () => this.onChange() });
        this.buildLabel = h("label", { class: "form-label" }, "Build:");
        this.buildRow = h("div", { class: "row" }, this.buildLabel, this.builds);
        this.element = h("div", { class: "version-picker" }, row(this.search, this.previews), this.list.element, this.buildRow);
    }

    async setType(type, version, build) {
        this.type = type;
        this.versions = [];
        this.wantedBuild = build;
        this.buildRow.hidden = type.builds === "none";
        this.buildLabel.textContent = type.buildLabel + ":";
        setOptions(this.builds, []);
        this.list.empty = "Loading...";
        this.list.select([], false);
        this.show();
        this.onChange();
        try {
            const { versions } = await get("versions", { type: type.id });
            if (this.type !== type) {
                return;
            }
            this.versions = versions;
            this.list.empty = "No versions are available.";
        } catch (error) {
            this.list.empty = error.message;
        }
        const chosen = this.versions.find((entry) => entry.id === version) ?? this.versions.find((entry) => entry.recommended) ?? this.versions.find((entry) => entry.stable) ?? this.versions[0];
        if (chosen && !chosen.stable) {
            this.previews.box.checked = true;
        }
        this.show();
        if (chosen) {
            this.list.select([chosen.id]);
            this.list.body.querySelector(".selected")?.scrollIntoView({ block: "nearest" });
        }
    }

    show() {
        const text = this.search.value.trim().toLowerCase();
        const previews = this.previews.box.checked || this.versions.every((version) => !version.stable);
        this.list.set(this.versions.filter((version) => (previews || version.stable) && version.name.toLowerCase().includes(text)));
    }

    async versionChosen() {
        const [version] = this.list.selected();
        const type = this.type;
        setOptions(this.builds, []);
        this.onChange();
        if (!version || type.builds === "none") {
            return;
        }
        setOptions(this.builds, [["", "Loading..."]]);
        try {
            const { versions } = await get("versions", { type: type.id, version: version.id });
            if (this.type !== type || this.list.selected()[0]?.id !== version.id) {
                return;
            }
            const chosen = versions.find((build) => build.id === this.wantedBuild) ?? versions.find((build) => build.recommended) ?? versions[0];
            setOptions(this.builds, versions.map((build) => [build.id, build.name + (build.stable ? "" : ` (${build.type || "unstable"})`)]), chosen?.id);
            if (versions.length === 0) {
                setOptions(this.builds, [["", `No builds are available for ${version.name}.`]]);
            }
        } catch (error) {
            setOptions(this.builds, [["", error.message]]);
        }
        this.onChange();
    }

    /// { type, version, build }, or null as long as something is missing
    get value() {
        const [version] = this.list.selected();
        if (!this.type || !version || (this.type.builds !== "none" && !this.builds.value)) {
            return null;
        }
        return { type: this.type.id, version: version.id, build: this.type.builds === "none" ? "" : this.builds.value };
    }
}

export async function addServer() {
    const types = await run(() => get("types"), "Add Server");
    if (!types) {
        return;
    }
    let iconKey = "";
    let type = null;
    let jar = null;
    let named = false;
    const name = lineEdit("", { autofocus: true, oninput: () => { named = true; check(); } });
    const group = groupField("");
    const port = spinBox(25565, 1, 65535, { title: "Port players connect to. Servers that run at the same time need different ports." });
    const eula = checkBox(h("span", {}, "I agree to the ", link("https://aka.ms/MinecraftEULA", "Minecraft End User License Agreement")), false,
        { title: "Minecraft servers only start after you accept the EULA. You can also accept it on the first start." });
    const picture = h("button", {
        type: "button", class: "side-icon", title: "Choose an icon", onclick: async () => {
            const key = await run(async () => ({ key: await pickIcon(iconKey) }));
            if (key?.key) {
                iconKey = key.key;
                replace(picture, serverIcon(iconKey, 64));
            }
        },
    });
    const picker = new VersionPicker(() => check());
    const jarName = h("span", {}, "No file selected");
    const jarRow = row(button("Browse...", {
        onclick: async () => {
            const [file] = await chooseFiles(".jar");
            if (file) {
                jar = file;
                jarName.textContent = file.name;
                check();
            }
        },
    }), jarName);
    const custom = h("div", { class: "version-picker" }, h("p", {}, "Server JAR:"), jarRow);
    const description = h("div", { class: "hint" });
    const right = h("div", { class: "add-right" });
    const typeButtons = types.types.map((entry) => h("button", { type: "button", onclick: () => choose(entry) }, serverIcon(entry.icon, 32), h("span", {}, entry.name)));

    const choose = (entry) => {
        const old = type;
        type = entry;
        typeButtons.forEach((made, index) => made.classList.toggle("selected", types.types[index] === entry));
        description.textContent = entry.description;
        if (!iconKey || iconKey === old?.icon) {
            iconKey = entry.icon;
            replace(picture, serverIcon(iconKey, 64));
        }
        port.value = entry.port;
        eula.hidden = !entry.eula;
        replace(right, description, entry.custom ? custom : picker.element);
        if (!entry.custom) {
            picker.setType(entry);
        }
        check();
    };
    const check = () => {
        const value = type?.custom ? jar : picker.value;
        if (!named && type) {
            name.value = type.custom ? jar?.name.replace(/\.jar$/i, "") ?? "" : [type.name, picker.value?.version].filter(Boolean).join(" ");
        }
        shown.buttons[0].disabled = !value || !name.value.trim();
    };

    const shown = dialog({
        title: "Add Server", icon: "new", className: "large",
        content: h("div", { class: "add-server" },
            h("div", { class: "add-head" }, picture, form(["Name:", name], ["Group:", group.element])),
            h("div", { class: "add-body" }, h("div", { class: "type-list" }, typeButtons), right),
            row(h("span", {}, "Port:"), port, eula)),
        buttons: [{
            text: "OK", primary: true, disabled: true, action: () => {
                const common = { name: name.value.trim(), group: group.field.value.trim(), icon: iconKey, port: port.valueAsNumber || type.port, eula: eula.box.checked && type.eula };
                return type.custom ? { jar, common } : { body: { ...common, ...picker.value } };
            },
        }, { text: "Cancel" }],
    });
    choose(types.types[0]);
    const answer = await shown.done;
    if (answer?.body) {
        await run(() => post("servers/create", answer.body), "Add Server", { quiet: true });
    } else if (answer?.jar) {
        await run(() => uploadFile("servers/create-custom", answer.jar, answer.common), "Add Server", { quiet: true });
    }
}

/// Uploads with a dialog that shows how far it is
export async function uploadFile(path, file, params = {}) {
    const bar = h("progress", { max: 1, value: 0 });
    const sending = upload(path, file, params, (progress) => bar.value = progress);
    const shown = dialog({
        title: "Uploading", className: "small", closable: false, content: h("div", { class: "job" }, h("div", {}, file.name), bar),
        buttons: [{ text: "Abort", action: () => sending.abort() }],
    });
    try {
        return await sending;
    } finally {
        shown.close();
    }
}

