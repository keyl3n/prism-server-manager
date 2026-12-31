// SPDX-License-Identifier: GPL-3.0-only
// The config files of the server, its plugins and mods. YAML files are shown as a tree of settings, too.

import { session } from "/js/api.js";
import { ask, attempt, button, confirm, h, hint, icon, lineEdit, replace, row, SaveBar, stretch, tabs, textArea, toast } from "/js/ui.js";

const keyOf = (path) => path.join("\n");
const typeOf = (text) => text === "true" || text === "false" ? "bool" : /^-?(0|[1-9]\d*)(\.\d+)?$/.test(text) ? "number" : "text";

/// The settings of a YAML file. Remembers the changes, which the manager applies to the file one after the other.
class SettingsTree {
    constructor(changed) {
        this.changed = changed;
        this.closed = new Set();
        this.rows = h("div", { class: "tree" });
        this.description = h("div", { class: "hint tree-comment" });
        this.add = button("Add List Item...", { hidden: !session.canWrite, onclick: () => this.addItem() });
        this.remove = button("Remove", { hidden: !session.canWrite, onclick: () => this.removeEntry() });
        this.element = h("div", { class: "fill" }, this.rows, this.description, row(this.add, this.remove));
        this.set(null);
    }

    set(tree) {
        this.tree = tree;
        this.changes = [];
        this.show();
    }

    at(path) {
        return path.reduce((node, part) => node?.type === "map" ? node.entries.find((entry) => entry.key === part)?.value : node?.items?.[Number(part)], this.tree);
    }

    show() {
        const place = this.rows.scrollTop;
        this.elements = new Map();
        replace(this.rows, this.tree && (this.children(this.tree, []).length > 0 ? this.children(this.tree, []) : hint("The file is empty.")));
        this.rows.scrollTop = place;
        this.select(this.selected && this.at(this.selected) ? this.selected : null);
    }

    children(node, path) {
        if (node.type === "map") {
            return node.entries.map((entry) => this.entry(entry.key, entry.value, entry.comment, [...path, entry.key]));
        }
        return (node.items ?? []).map((item, index) => this.entry(String(index + 1), item, "", [...path, String(index)], true));
    }

    entry(label, node, comment, path, isItem = false) {
        const id = keyOf(path);
        const name = h("span", { class: "tree-key" + (isItem ? " item" : ""), title: comment, onclick: (event) => { event.preventDefault(); this.select(path); } }, label);
        let element;
        if (node.type === "map" || node.type === "list") {
            const count = (node.entries ?? node.items).length;
            element = h("details", { open: !this.closed.has(id), ontoggle: (event) => event.target === element && (element.open ? this.closed.delete(id) : this.closed.add(id)) },
                h("summary", {}, name, h("span", { class: "hint" }, node.type === "list" ? (count === 1 ? "1 item" : `${count} items`) : "")),
                h("div", { class: "tree-children" }, this.children(node, path)));
            name.addEventListener("dblclick", () => element.open = !element.open);
        } else {
            element = h("div", { class: "tree-leaf" }, name, this.field(node, path, label));
        }
        element.comment = comment;
        this.elements.set(id, element);
        return element;
    }

    field(node, path, label) {
        const common = { "aria-label": label, disabled: !session.canWrite, onfocus: () => this.select(path) };
        if (node.type === "bool") {
            return h("input", { type: "checkbox", checked: node.text === "true", ...common, onchange: (event) => this.edit(path, event.target.checked ? "true" : "false") });
        }
        const change = (event) => this.edit(path, event.target.value);
        // an ordinary field would lose the line breaks
        return node.text.includes("\n") ? textArea(node.text, { rows: Math.min(8, node.text.split("\n").length), ...common, oninput: change })
            : lineEdit(node.text, { ...common, oninput: change });
    }

    edit(path, text) {
        const node = this.at(path);
        const last = this.changes.at(-1);
        if (last?.action === "set" && keyOf(last.path) === keyOf(path)) {
            last.text = text;
        } else {
            this.changes.push({ action: "set", path, text });
        }
        node.text = text;
        if (node.type !== "text") {
            node.type = typeOf(text);
        }
        this.changed();
    }

    select(path) {
        this.selected = path;
        this.rows.querySelector(".selected")?.classList.remove("selected");
        const element = path && this.elements.get(keyOf(path));
        element?.classList.add("selected");
        this.description.textContent = element?.comment ?? "";
        this.description.hidden = !this.description.textContent;
        this.list = path && [path, path.slice(0, -1)].find((candidate, index) => {
            const type = this.at(candidate)?.type;
            return type === "list" || (index === 0 && type === "null");
        });
        this.add.disabled = !this.list;
        this.remove.disabled = !path;
    }

    async addItem() {
        const path = this.list;
        const text = await ask("Add List Item", `New item of ${path.join(" > ")}:`, "", { empty: true });
        if (text === undefined) {
            return;
        }
        const node = this.at(path);
        if (node.type === "null") {
            Object.assign(node, { type: "list", items: [] });
        }
        node.items.push({ type: typeOf(text), text });
        this.changes.push({ action: "add", path, text });
        this.changed();
        this.show();
    }

    async removeEntry() {
        const path = this.selected;
        const node = this.at(path);
        if ((node.entries ?? node.items ?? []).length > 0 && !await confirm("Remove", `Remove ${path.join(" > ")} and everything in it?`)) {
            return;
        }
        const parent = this.at(path.slice(0, -1));
        if (parent.type === "map") {
            parent.entries = parent.entries.filter((entry) => entry.key !== path.at(-1));
        } else {
            parent.items.splice(Number(path.at(-1)), 1);
        }
        this.changes.push({ action: "remove", path });
        this.changed();
        this.show();
    }
}

export const configsPage = {
    id: "configs",
    title: "Configs",
    icon: "instance-settings",
    create(context) {
        const write = session.canWrite;
        const search = lineEdit("", { type: "search", placeholder: "Search files...", oninput: () => showFiles() });
        const fileTree = h("div", { class: "tree files" });
        const title = h("span", { class: "config-title" }, "Choose a file from the list");
        const problem = h("div", { class: "warning", hidden: true });
        const content = h("div", { class: "fill" });
        let files = [];
        let file = null;
        /// folders that are open. The plugins in "plugins" and "config" are closed at first.
        const open = new Set();
        let first = true;

        // --- the files ---
        const showFiles = () => {
            const text = search.value.trim().toLowerCase();
            const root = { folders: new Map(), files: [] };
            for (const entry of files) {
                if (!entry.path.toLowerCase().includes(text)) {
                    continue;
                }
                const parts = entry.path.split("/");
                const name = parts.pop();
                let folder = root;
                for (const part of parts) {
                    if (!folder.folders.has(part)) {
                        folder.folders.set(part, { folders: new Map(), files: [] });
                    }
                    folder = folder.folders.get(part);
                }
                folder.files.push({ name, path: entry.path });
            }
            const draw = (folder, path) => [
                ...[...folder.folders].map(([name, child]) => {
                    const id = path + name + "/";
                    if (first && path === "") {
                        open.add(id);
                    }
                    const element = h("details", { open: open.has(id) || text !== "", ontoggle: (event) => event.target === element && !search.value && (element.open ? open.add(id) : open.delete(id)) },
                        h("summary", {}, icon("viewfolder"), h("span", {}, name)), h("div", { class: "tree-children" }, draw(child, id)));
                    return element;
                }),
                ...folder.files.map((entry) => h("button", { type: "button", class: "tree-file" + (entry.path === file?.path ? " selected" : ""), title: entry.path, onclick: () => choose(entry.path) }, icon("notes"), h("span", {}, entry.name))),
            ];
            replace(fileTree, files.length === 0 ? hint("There are no config files yet. Most are made when the server starts for the first time.") : draw(root, ""));
        };
        const listFiles = async () => {
            files = (await context.get("configs")).files;
            showFiles();
            first = files.length === 0;
        };

        // --- the chosen file ---
        const tree = new SettingsTree(() => bar.set(true));
        const text = textArea("", { class: "editor", "aria-label": "Text", oninput: () => bar.set(true) });
        const treePage = h("div", { class: "fill" }, problem, tree.element);
        const pages = tabs([{ title: "Settings", content: treePage }, { title: "Text", content: text }], 0, () => {
            if (bar.changed) {
                toast("Save or revert your changes first.");
            }
            return !bar.changed;
        });
        const load = async (path) => {
            const same = path === file?.path;
            file = await context.get("configs/file", { path });
            title.textContent = file.path;
            const yaml = file.kind === "yaml";
            text.value = file.text;
            text.readOnly = !write || file.treeOnly;
            tree.set(file.tree ?? null);
            tree.element.hidden = !file.tree;
            problem.hidden = Boolean(file.tree);
            problem.textContent = `This file has a mistake in it, so its settings can't be shown. Fix it on the Text tab.\n${file.mistake}`;
            pages.setVisible(0, yaml);
            if (!same || !yaml) {
                pages.select(yaml ? 0 : 1);
            }
            if (!content.contains(pages)) {
                replace(content, pages);
            }
            bar.set(false);
        };
        const choose = async (path) => {
            if (path === file?.path || !await context.window.leaving()) {
                return;
            }
            bar.set(false);
            await attempt(() => load(path), "Configs");
            showFiles();
        };
        const send = async (body) => {
            await context.post("configs/file", { path: file.path, revision: file.revision, ...body });
            await load(file.path);
        };
        const save = async () => {
            if (pages.current === 0) {
                await send({ changes: tree.changes });
                return true;
            }
            let options = {};
            for (;;) {
                try {
                    await send({ text: text.value, ...options });
                    return true;
                } catch (error) {
                    if (error.status === 422 && await confirm("Mistake in the File", `${error.message}\n\nSave it anyway?`, "Save")) {
                        options = { ...options, force: true };
                    } else if (error.status === 409 && await confirm("Changed Elsewhere", `${error.message}\n\nDo you want to replace it with your version?`, "Replace")) {
                        options = { force: true, revision: "" };
                    } else if (error.status === 422 || error.status === 409) {
                        return false;
                    } else {
                        throw error;
                    }
                }
            }
        };
        const bar = new SaveBar({ hidden: !write, revert: () => load(file.path), save });
        attempt(listFiles);
        return {
            element: h("div", { class: "split" }, h("div", { class: "split-left" }, search, fileTree, row(button("Refresh List", { onclick: () => attempt(listFiles) }))),
                h("div", { class: "split-right" }, row(title, stretch()), content, hint("The server reads its configs when it starts. Many plugins have a command that reads theirs again."), bar.element)),
            hasChanges: () => bar.changed,
            save: () => bar.save(),
        };
    },
};
