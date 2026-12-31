// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { attempt, button, comboBox, confirm, formatBytes, formatDate, h, hint, row, setOptions } from "/js/ui.js";
import { LogView } from "/js/textview.js";

export const logsPage = {
    id: "logs",
    title: "Log Files",
    icon: "log",
    create(context) {
        const log = new LogView({ limit: 20000 });
        const problem = hint("");
        const files = comboBox([], "", { "aria-label": "Log file", onchange: () => attempt(open) });
        const reload = button("Reload", { title: "Reload the contents of the log from the disk", onclick: () => attempt(load) });
        const removeOne = button("Delete", {
            title: "Delete the selected log", onclick: async () => {
                if (await confirm("Confirm Deletion", `Delete ${files.value}?`, "Delete", true)) {
                    await attempt(() => context.post("logs/delete", { paths: [files.value] }), "Error");
                    await attempt(load);
                }
            },
        });
        const removeAll = button("Clean Up", {
            title: "Delete all log files", onclick: async () => {
                if (await confirm("Confirm Cleanup", "Are you sure you want to delete all log files?", "Delete", true)) {
                    await attempt(() => context.post("logs/delete", { paths: [...files.options].map((option) => option.value) }), "Error");
                    await attempt(load);
                }
            },
        });

        const open = async () => {
            const path = files.value;
            log.clear();
            problem.textContent = path ? "Loading..." : "There are no logs yet.";
            if (!path) {
                return;
            }
            try {
                const answer = await context.get("logs/file", { path });
                if (files.value !== path) {
                    return;
                }
                problem.textContent = answer.skipped > 0 ? `Only the end of the log is shown. ${answer.skipped.toLocaleString()} lines before it are left out.` : "";
                log.clear();
                log.add(answer.lines);
                log.toBottom();
            } catch (error) {
                problem.textContent = error.message;
            }
        };
        const load = async () => {
            const answer = await context.get("logs");
            setOptions(files, answer.files.map((file) => [file.path, `${file.path} (${formatDate(file.changed)}, ${formatBytes(file.size)})`]), files.value);
            removeOne.disabled = removeAll.disabled = answer.files.length === 0;
            await open();
        };
        attempt(load);
        return { element: h("div", { class: "fill" }, row(files, reload, session.canWrite && [removeOne, removeAll]), problem, log.tools, log.view, log.finder) };
    },
};
