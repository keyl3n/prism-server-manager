// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { attempt, h, SaveBar, textArea } from "/js/ui.js";

export const notesPage = {
    id: "notes",
    title: "Notes",
    icon: "notes",
    create(context) {
        const text = textArea("", { class: "editor plain", readOnly: !session.canWrite, "aria-label": "Notes", oninput: () => bar.set(true) });
        const load = async () => {
            text.value = (await context.get("notes")).notes;
            bar.set(false);
        };
        const bar = new SaveBar({ hidden: !session.canWrite, revert: load, save: () => context.post("notes", { notes: text.value }) });
        attempt(load);
        return { element: h("div", { class: "fill" }, text, bar.element), hasChanges: () => bar.changed, save: () => bar.save() };
    },
};
