// SPDX-License-Identifier: GPL-3.0-only

import { get, session } from "/js/api.js";
import { attempt, button, chooseFiles, comboBox, confirm, dialog, form, groupBox, h, hint, replace, row } from "/js/ui.js";
import { run, serverIcon } from "/js/state.js";
import { uploadFile, VersionPicker } from "/js/dialogs.js";

export const softwarePage = {
    id: "software",
    title: "Software",
    icon: "minecraft",
    create(context) {
        const write = session.canWrite;
        const head = h("div", { class: "software-head" });
        const status = h("div");
        const updates = h("div");
        let data = null;

        const install = async (choice) => {
            const done = await run(() => context.post("software", choice), "Change Server Software");
            if (done) {
                await load();
                const server = context.server;
                if (server?.running && await confirm("Update Server", "The update is installed when the server starts the next time. Restart it now?")) {
                    await run(() => context.post("restart"));
                }
            }
        };

        const change = async () => {
            const answer = await attempt(() => get("types"));
            if (!answer) {
                return;
            }
            const types = answer.types.filter((type) => !type.custom);
            const picker = new VersionPicker(() => shown.buttons[0].disabled = !picker.value);
            const warning = h("p", { class: "warning", hidden: true });
            const kind = comboBox(types.map((type) => [type.id, type.name]), data.type, { onchange: () => choose() });
            const choose = () => {
                const type = types.find((entry) => entry.id === kind.value);
                const same = type.id === data.type;
                warning.hidden = same;
                warning.textContent = `${context.server?.typeName ?? "The old software"} and ${type.name} may load different kinds of plugins or mods, and store worlds in different ways. Back up the server first.`;
                picker.setType(type, same ? data.version : undefined, same ? data.build : undefined);
            };
            const shown = dialog({
                title: "Change Version", icon: "minecraft", className: "medium",
                content: h("div", { class: "fill" }, form(["Server software:", kind]),
                    hint("The new software is installed the next time the server starts. Your worlds and configuration are kept, but worlds can't be opened by older versions."),
                    warning, picker.element),
                buttons: [{ text: "OK", primary: true, disabled: true, action: () => picker.value ?? false }, { text: "Cancel" }],
            });
            choose();
            const choice = await shown.done;
            if (choice) {
                await install(choice);
            }
        };

        const check = async () => {
            replace(updates, hint("Checking for updates..."));
            try {
                const answer = await context.get("software/updates");
                replace(updates, answer.lines.map((line) => h("p", {}, line)), row(
                    write && answer.update?.version && button(answer.update.label, {
                        icon: "checkupdate", title: "Install the update the next time the server starts",
                        onclick: () => install({ type: data.type, version: answer.update.version, build: answer.update.build }),
                    }), !data.custom && button("Check Again", { onclick: check })));
            } catch (error) {
                replace(updates, h("p", {}, error.message), row(button("Check Again", { onclick: check })));
            }
        };

        const reinstall = async () => {
            if (await confirm("Reinstall", "Download and install the server software again on the next start? Worlds, plugins and settings stay.")) {
                if (await run(() => context.post("software/reinstall"), "Reinstall")) {
                    await load();
                }
            }
        };
        const chooseJar = async () => {
            const [file] = await chooseFiles(".jar");
            if (file && await run(() => uploadFile(context.path("software/jar"), file, { name: file.name }), "Select JAR")) {
                await load();
            }
        };

        const changeButton = button("Change Version...", { title: "Switch to another version, build or kind of server software.", hidden: !write, onclick: change });
        const reinstallButton = button("Reinstall", { title: "Download and install the server software again on the next start.", hidden: !write, onclick: reinstall });
        const jarButton = button("Select JAR...", { hidden: true, onclick: chooseJar });

        const load = async () => {
            data = await context.get("software");
            replace(head, serverIcon(data.icon, 64), h("div", {}, h("h2", {}, data.software), hint(data.description)));
            replace(status, h("p", {}, data.installed ? `Installed. Starts with: ${data.startsWith}` : "Not installed yet. It will be downloaded and installed the next time the server starts."),
                data.java > 0 && h("p", {}, `Needs Java ${data.java} or newer.`));
            changeButton.hidden = !write || data.custom;
            reinstallButton.hidden = !write || data.custom;
            jarButton.hidden = !session.isAdmin || !data.custom;
            await check();
        };
        attempt(load);

        return {
            element: h("div", { class: "scroll" }, head, status, row(changeButton, reinstallButton, jarButton), groupBox("Updates", updates)),
            update(server) {
                reinstallButton.disabled = jarButton.disabled = server.running;
            },
        };
    },
};
