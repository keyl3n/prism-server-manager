// SPDX-License-Identifier: GPL-3.0-only

import { address, session } from "/js/api.js";
import { attempt, button, checkBox, confirm, dialog, form, formatBytes, formatDate, groupBox, h, hint, lineEdit, List, plural, radio, row, SaveBar, spinBox } from "/js/ui.js";
import { run } from "/js/state.js";

export const backupsPage = {
    id: "backups",
    title: "Backups",
    icon: "export",
    create(context) {
        const write = session.canWrite;
        let data = null;
        const list = new List({
            columns: [{ title: "Made", text: (backup) => formatDate(backup.created), sort: (backup) => backup.created }, { title: "Contents", text: (backup) => backup.contents, sort: (backup) => backup.contents },
                { title: "Kind", text: (backup) => backup.reason, sort: (backup) => backup.reason }, { title: "Size", text: (backup) => formatBytes(backup.size), sort: (backup) => backup.size, right: true }],
            key: (backup) => backup.name, multiple: true, sorted: [0, "down"], empty: "No backups yet.", onSelect: () => showButtons(),
        });
        const total = h("span", { class: "hint" });

        const create = button("Back Up Now", {
            title: "Make a backup now. Running servers keep running while it is made.", onclick: async () => {
                await run(() => context.post("backups/create"), "Back Up");
                await read();
            },
        });
        const restore = button("Restore...", {
            title: "Put the worlds and files of the selected backup back into the server", onclick: async () => {
                const [backup] = list.selected();
                const safety = checkBox("Back up the current state first", true);
                const answer = await dialog({
                    title: "Restore Backup", className: "small",
                    content: h("div", { class: "message" }, h("p", {}, `Restore the backup from ${formatDate(backup.created)}?`),
                        h("p", {}, backup.worlds ? "The worlds of the server are replaced by the ones in the backup." : "The worlds of the server are replaced by the ones in the backup, and the other files of the server by their versions in the backup. Files that aren't in the backup stay."), data.hasWorlds && safety),
                    buttons: [{ text: "Restore", primary: true, result: true }, { text: "Cancel" }],
                }).done;
                if (answer === true) {
                    await run(() => context.post("backups/restore", { name: backup.name, safety: safety.box.checked }), "Restore Backup");
                    await read();
                }
            },
        });
        const remove = button("Delete", {
            onclick: async () => {
                const names = list.selected().map((backup) => backup.name);
                if (await confirm("Delete Backups", `Delete ${plural(names.length, "backup", "backups")}? This can't be undone.`, "Delete", true)) {
                    await attempt(() => context.post("backups/delete", { names }), "Delete Backups");
                    await read();
                }
            },
        });
        const download = button("Download", { title: "Download the selected backup to your computer", onclick: () => location.assign(address(context.path("backups/download"), { name: list.selected()[0].name })) });
        const showButtons = () => {
            const count = list.selected().length;
            create.disabled = !data || data.busy || !data.settled;
            create.title = data?.busy ? "A backup or restore is running." : data?.settled === false ? "Wait until the server has started or stopped." : "Make a backup now. Running servers keep running while it is made.";
            restore.disabled = count !== 1 || data.busy || data.running;
            restore.title = data?.running ? "Stop the server before restoring a backup." : "Put the worlds and files of the selected backup back into the server";
            remove.disabled = count === 0 || data.busy;
            download.disabled = count !== 1;
        };

        // --- settings ---
        const worlds = radio("Worlds only", "contents");
        const everything = radio("The whole server folder", "contents", false, { title: "Everything except logs, crash reports and downloaded libraries: worlds, configuration, mods and plugins." });
        const automatic = checkBox("Back up automatically every");
        const interval = spinBox(6, 1, 168);
        const skipIdle = checkBox("Skip automatic backups when nobody played since the last backup");
        const beforeUpdate = checkBox("Back up before the server software or its version changes");
        const keep = spinBox(10, 0, 1000, { title: "Older automatic backups are deleted. Backups you make yourself are kept until you delete them." });
        const folder = lineEdit("");
        const what = h("div", {}, row(worlds, everything));
        const settings = h("fieldset", {
            class: "bare", disabled: !write, oninput: () => {
                interval.disabled = skipIdle.box.disabled = !automatic.box.checked;
                bar.set(true);
            },
        }, form(["Back up:", what], row(automatic, interval, h("span", {}, "hours while the server runs")), skipIdle, beforeUpdate, ["Automatic backups to keep:", keep, "0 keeps all of them."],
            session.isAdmin && ["Backup folder:", folder, "A folder on the computer the manager runs on."]));
        const showSettings = () => {
            const { settings: values } = data;
            what.parentElement.hidden = what.parentElement.previousElementSibling.hidden = data.proxy;
            worlds.box.checked = values.contents !== "server";
            everything.box.checked = !worlds.box.checked;
            automatic.box.checked = values.automatic;
            interval.value = values.interval;
            skipIdle.box.checked = values.skipIdle;
            beforeUpdate.box.checked = values.beforeUpdate;
            keep.value = values.keep;
            interval.disabled = skipIdle.box.disabled = !values.automatic;
            folder.value = values.folder ?? "";
            folder.placeholder = values.defaultFolder ?? "";
        };
        const bar = new SaveBar({
            hidden: !write, revert: () => {
                showSettings();
                bar.set(false);
            }, save: async () => {
                const body = {
                    contents: everything.box.checked ? "server" : "worlds", automatic: automatic.box.checked, interval: interval.valueAsNumber || 6, skipIdle: skipIdle.box.checked,
                    beforeUpdate: beforeUpdate.box.checked, keep: Number.isNaN(keep.valueAsNumber) ? 10 : keep.valueAsNumber,
                };
                await context.post("backups/settings", session.isAdmin ? { ...body, folder: folder.value } : body);
                data = await context.get("backups");
                showSettings();
            },
        });

        const read = context.every(5000, async () => {
            data = await context.get("backups");
            list.set(data.backups);
            total.textContent = data.backups.length === 0 ? "" : `${plural(data.backups.length, "backup", "backups")}, ${formatBytes(data.backups.reduce((sum, backup) => sum + backup.size, 0))} in total.`;
            if (!bar.changed && !settings.contains(document.activeElement)) {
                showSettings();
            }
            showButtons();
        });
        showButtons();
        return {
            element: h("div", { class: "fill" }, h("div", { class: "with-buttons" }, list.element, write && h("div", { class: "side-buttons" }, create, restore, remove, download)), total, groupBox("Settings", settings, bar.element),
                !write && hint("Read-only logins can't make or download backups.")),
            hasChanges: () => bar.changed,
            save: () => bar.save(),
        };
    },
};
