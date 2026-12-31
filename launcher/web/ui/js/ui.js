// SPDX-License-Identifier: GPL-3.0-only
// The widgets that the pages are made of. Texts are always set as text, never as HTML.

import { ApiError } from "/js/api.js";

/// Makes an element: h("button", { class: "x", onclick: f, disabled: true }, "Text", otherElement)
export function h(tag, properties = {}, ...children) {
    const element = document.createElement(tag);
    for (const [name, value] of Object.entries(properties)) {
        if (value === undefined || value === null) {
            continue;
        }
        if (name === "class") {
            element.className = value;
        } else if (name === "data") {
            Object.assign(element.dataset, value);
        } else if (name.startsWith("on")) {
            element.addEventListener(name.slice(2), value);
        } else if (name.startsWith("aria-") || name === "role" || name === "for" || name === "colspan" || name === "list") {
            element.setAttribute(name, value);
        } else {
            element[name] = value;
        }
    }
    append(element, children);
    return element;
}

export function append(element, children) {
    for (const child of children.flat(Infinity)) {
        if (child !== undefined && child !== null && child !== false) {
            element.append(child instanceof Node ? child : String(child));
        }
    }
    return element;
}

export function replace(element, ...children) {
    element.replaceChildren();
    return append(element, children);
}

export function icon(name, size = 16, className = "") {
    return image(`/api/icon/${encodeURIComponent(name)}?size=${size * scale}`, size, className);
}

export const scale = Math.min(2, Math.ceil(window.devicePixelRatio || 1));

export function image(source, size, className = "") {
    const element = h("img", { class: "icon " + className, width: size, height: size, alt: "", draggable: false });
    element.addEventListener("error", () => element.classList.add("missing"));
    element.src = source;
    return element;
}

export function button(text, options = {}) {
    const { icon: iconName, className = "", ...properties } = options;
    return h("button", { type: "button", class: "button " + className, ...properties }, iconName && icon(iconName), text && h("span", {}, text));
}

// --- fields ---------------------------------------------------------------------------------------------------------------

export function lineEdit(value = "", properties = {}) {
    return h("input", { type: "text", value: value ?? "", spellcheck: false, autocomplete: "off", ...properties });
}

/// Only takes whole numbers in its range
export function spinBox(value, min, max, properties = {}) {
    const element = h("input", {
        type: "number", min, max, step: 1, onchange: () => {
            const number = element.valueAsNumber;
            element.value = isNaN(number) ? value : Math.max(min, Math.min(max, Math.round(number)));
        },
    });
    for (const [name, option] of Object.entries(properties)) {
        name.startsWith("on") ? element.addEventListener(name.slice(2), option) : element[name] = option;
    }
    element.value = value;
    return element;
}

export function textArea(value = "", properties = {}) {
    const element = h("textarea", { spellcheck: false, ...properties });
    element.value = value;
    return element;
}

export function checkBox(label, checked = false, properties = {}) {
    const box = h("input", { type: "checkbox", checked, ...properties });
    const element = h("label", { class: "check" }, box, h("span", {}, label));
    element.box = box;
    return element;
}

export function radio(label, name, checked = false, properties = {}) {
    const box = h("input", { type: "radio", name, checked, ...properties });
    const element = h("label", { class: "check" }, box, h("span", {}, label));
    element.box = box;
    return element;
}

/// The options are texts or [value, text]
export function comboBox(options, value, properties = {}) {
    const element = h("select", properties);
    setOptions(element, options, value);
    return element;
}

export function setOptions(element, options, value) {
    replace(element, options.map((option) => {
        const [id, text] = Array.isArray(option) ? option : [option, option];
        return h("option", { value: id }, text);
    }));
    if (value !== undefined && value !== null) {
        element.value = value;
        if (element.selectedIndex < 0 && options.length > 0) {
            element.selectedIndex = 0;
        }
    }
}

/// Rows of [label, field, hint]. Rows with only a field take the whole width.
export function form(...rows) {
    return h("div", { class: "form" }, rows.filter(Boolean).map((row) => {
        const [label, field, hint] = Array.isArray(row) ? row : [null, row];
        const note = hint && h("div", { class: "hint" }, hint);
        if (!label) {
            return h("div", { class: "wide" }, field, note);
        }
        return [h("label", { class: "form-label" }, label), h("div", { class: "form-field" }, field, note)];
    }));
}

export function groupBox(title, ...children) {
    return h("fieldset", { class: "group" }, h("legend", {}, title), children);
}

/// A group with a checkbox in its title that turns the contents on
export function checkableGroup(title, checked, ...children) {
    const check = checkBox(title, checked);
    const body = h("fieldset", { class: "bare" }, children);
    const update = () => body.disabled = !check.box.checked;
    check.box.addEventListener("change", update);
    update();
    const element = h("fieldset", { class: "group" }, h("legend", {}, check), body);
    element.box = check.box;
    element.update = update;
    return element;
}

export function row(...children) {
    return h("div", { class: "row" }, children);
}

export function stretch() {
    return h("div", { class: "stretch" });
}

export function hint(text) {
    return h("div", { class: "hint" }, text);
}

/// "You have unsaved changes.", and buttons to save them or to throw them away
export class SaveBar {
    /// save() may return false if it wasn't saved
    constructor({ save, revert, hidden = false }) {
        this.changed = false;
        this.work = save;
        this.note = h("span", {}, "You have unsaved changes.");
        this.revertButton = button("Revert", { title: "Throw the unsaved changes away", onclick: () => attempt(revert) });
        this.saveButton = button("Save", { className: "primary", onclick: () => this.save() });
        this.element = h("div", { class: "row save-bar", hidden }, this.note, stretch(), this.revertButton, this.saveButton);
        this.set(false);
    }

    set(changed) {
        this.changed = changed;
        this.note.hidden = !changed;
        this.revertButton.disabled = this.saveButton.disabled = !changed;
    }

    /// Returns whether it worked
    async save() {
        this.saveButton.disabled = true;
        const result = await attempt(this.work);
        const saved = result !== undefined && result !== false;
        if (saved) {
            this.set(false);
        } else {
            this.saveButton.disabled = !this.changed;
        }
        return saved;
    }
}

/// Tabs of { title, content, shown() }. The tab stays if mayLeave() is false.
export function tabs(pages, chosen = 0, mayLeave = () => true) {
    const bar = h("div", { class: "tab-bar", role: "tablist" });
    const body = h("div", { class: "tab-body" });
    const element = h("div", { class: "tabs" }, bar, body);
    const buttons = pages.map((page, index) => h("button", { type: "button", class: "tab", role: "tab", onclick: () => index !== element.current && mayLeave() && element.select(index) }, page.title));
    append(bar, buttons);
    element.select = (index) => {
        element.current = index;
        buttons.forEach((entry, i) => {
            entry.classList.toggle("selected", i === index);
            entry.setAttribute("aria-selected", i === index);
        });
        replace(body, pages[index].content);
        pages[index].shown?.();
    };
    element.setTitle = (index, title) => buttons[index].textContent = title;
    element.setVisible = (index, visible) => buttons[index].hidden = !visible;
    element.select(chosen);
    return element;
}

// --- lists ----------------------------------------------------------------------------------------------------------------

/**
 * A list with columns: { title, text(row), content(row), sort(row), width, right }.
 *
 * Rows keep their place and stay selected when the list is filled again, as long as key(row) stays the same.
 */
export class List {
    constructor({ columns, key = (row) => row, multiple = false, empty = "", className = "", onSelect = () => {}, onOpen = null, onMenu = null, sorted = null, rowClass = () => "" }) {
        Object.assign(this, { columns, key, multiple, empty, onSelect, onOpen, onMenu, rowClass });
        this.rows = [];
        this.chosen = new Set();
        this.sorting = sorted ? { column: sorted[0], down: sorted[1] === "down" } : null;
        this.head = h("tr", {}, columns.map((column, index) => {
            const cell = h("th", { class: column.right ? "right" : "", onclick: () => this.sortBy(index) }, h("span", {}, column.title));
            if (column.width) {
                cell.style.width = column.width;
            }
            return cell;
        }));
        this.body = h("tbody");
        this.note = h("div", { class: "list-empty" });
        this.element = h("div", { class: "list " + className, tabIndex: 0, onkeydown: (event) => this.keyPressed(event) },
            h("table", {}, h("thead", {}, this.head), this.body), this.note);
        this.element.addEventListener("click", (event) => {
            if (event.target === this.element) {
                this.select([]);
            }
        });
        this.set([]);
    }

    set(rows) {
        this.rows = rows;
        const known = new Set(rows.map(this.key));
        const before = this.chosen.size;
        for (const key of this.chosen) {
            if (!known.has(key)) {
                this.chosen.delete(key);
            }
        }
        this.show();
        if (before !== this.chosen.size) {
            this.onSelect(this.selected());
        }
    }

    selected() {
        return this.rows.filter((row) => this.chosen.has(this.key(row)));
    }

    select(keys, tell = true) {
        this.chosen = new Set(keys);
        this.mark();
        if (tell) {
            this.onSelect(this.selected());
        }
    }

    sortBy(index) {
        if (!this.columns[index].sort) {
            return;
        }
        this.sorting = { column: index, down: this.sorting?.column === index && !this.sorting.down };
        this.show();
    }

    order() {
        if (!this.sorting) {
            return this.rows;
        }
        const { column, down } = this.sorting;
        const value = this.columns[column].sort;
        const sorted = [...this.rows].sort((a, b) => {
            const x = value(a);
            const y = value(b);
            return typeof x === "number" && typeof y === "number" ? x - y : String(x).localeCompare(String(y), undefined, { numeric: true, sensitivity: "base" });
        });
        return down ? sorted.reverse() : sorted;
    }

    show() {
        this.columns.forEach((column, index) => {
            const cell = this.head.children[index];
            cell.classList.toggle("sortable", Boolean(column.sort));
            cell.classList.toggle("sorted-up", this.sorting?.column === index && !this.sorting.down);
            cell.classList.toggle("sorted-down", this.sorting?.column === index && this.sorting.down);
        });
        this.shown = this.order();
        const old = new Map([...this.body.children].map((element) => [element.rowKey, element]));
        const elements = this.shown.map((row) => {
            const key = this.key(row);
            // rows that look the same stay, so nothing flickers and nobody loses the field they type in
            const fingerprint = JSON.stringify(row);
            const known = old.get(key);
            if (known && known.fingerprint === fingerprint) {
                known.row = row;
                return known;
            }
            const element = h("tr", { class: this.rowClass(row) }, this.columns.map((column) => h("td", { class: column.right ? "right" : "" },
                column.content ? column.content(row) : h("span", {}, column.text(row)))));
            Object.assign(element, { row, rowKey: key, fingerprint });
            element.addEventListener("mousedown", (event) => this.pressed(event, element));
            element.addEventListener("dblclick", (event) => !event.target.closest("input, button, a") && this.onOpen?.(element.row));
            element.addEventListener("contextmenu", (event) => this.menuWanted(event, element));
            return element;
        });
        if (elements.length !== this.body.children.length || elements.some((element, i) => this.body.children[i] !== element)) {
            this.body.replaceChildren(...elements);
        }
        this.note.textContent = this.rows.length === 0 ? this.empty : "";
        this.mark();
    }

    /// Makes all rows again, for when something they show isn't a part of them
    renew() {
        this.body.replaceChildren();
        this.show();
    }

    mark() {
        for (const element of this.body.children) {
            const chosen = this.chosen.has(element.rowKey);
            element.classList.toggle("selected", chosen);
            element.setAttribute("aria-selected", chosen);
        }
    }

    pressed(event, element) {
        if (event.target.closest("input, button, a, select") || event.button > 0) {
            return;
        }
        const key = element.rowKey;
        if (this.multiple && (event.ctrlKey || event.metaKey)) {
            this.chosen.has(key) ? this.chosen.delete(key) : this.chosen.add(key);
        } else if (this.multiple && event.shiftKey && this.anchor !== undefined) {
            const keys = this.shown.map(this.key);
            const [from, to] = [keys.indexOf(this.anchor), keys.indexOf(key)].sort((a, b) => a - b);
            this.chosen = new Set(keys.slice(Math.max(0, from), to + 1));
            event.preventDefault();
        } else {
            this.chosen = new Set([key]);
        }
        if (!event.shiftKey) {
            this.anchor = key;
        }
        this.mark();
        this.onSelect(this.selected());
    }

    menuWanted(event, element) {
        if (!this.onMenu) {
            return;
        }
        event.preventDefault();
        if (!this.chosen.has(element.rowKey)) {
            this.select([element.rowKey]);
        }
        const entries = this.onMenu(this.selected());
        if (entries?.length) {
            menu(event.clientX, event.clientY, entries);
        }
    }

    keyPressed(event) {
        if (event.target !== this.element || this.shown.length === 0) {
            return;
        }
        const keys = this.shown.map(this.key);
        const current = keys.indexOf(this.anchor);
        if (event.key === "ArrowDown" || event.key === "ArrowUp") {
            const index = Math.max(0, Math.min(keys.length - 1, current + (event.key === "ArrowDown" ? 1 : -1)));
            this.anchor = keys[index];
            this.select([keys[index]]);
            this.body.children[index].scrollIntoView({ block: "nearest" });
            event.preventDefault();
        } else if (event.key === "Enter" && this.selected().length === 1) {
            this.onOpen?.(this.selected()[0]);
        } else if (event.key === "a" && (event.ctrlKey || event.metaKey) && this.multiple) {
            this.select(keys);
            event.preventDefault();
        }
    }
}

/// Entries are { text, icon, action, disabled } or null for a line
export function menu(x, y, entries) {
    document.querySelector(".menu")?.remove();
    const element = h("div", { class: "menu", role: "menu" }, entries.map((entry) => entry === null
        ? h("div", { class: "menu-line" })
        : h("button", {
            type: "button", role: "menuitem", disabled: entry.disabled ?? false, title: entry.title ?? "",
            onclick: () => {
                close();
                entry.action();
            },
        }, entry.icon ? icon(entry.icon) : h("span", { class: "icon" }), h("span", {}, entry.text))));
    const close = () => {
        element.remove();
        document.removeEventListener("mousedown", outside, true);
        document.removeEventListener("keydown", escape, true);
        window.removeEventListener("blur", close);
    };
    const outside = (event) => !element.contains(event.target) && close();
    const escape = (event) => {
        if (event.key === "Escape") {
            event.stopPropagation();
            event.preventDefault();
            close();
        }
    };
    // dialogs cover everything that isn't in them
    (document.querySelector("dialog[open]:last-of-type") ?? document.body).append(element);
    const size = element.getBoundingClientRect();
    element.style.left = Math.max(0, Math.min(x, window.innerWidth - size.width - 4)) + "px";
    element.style.top = Math.max(0, Math.min(y, window.innerHeight - size.height - 4)) + "px";
    document.addEventListener("mousedown", outside, true);
    document.addEventListener("keydown", escape, true);
    window.addEventListener("blur", close);
    return element;
}

// --- dialogs --------------------------------------------------------------------------------------------------------------

/**
 * Opens a dialog. Buttons are { text, result, primary, danger, action }: an action may return false to keep it open, and what else
 * it returns is the result. The promise "done" gets the result, or undefined if the dialog was closed.
 */
export function dialog({ title, icon: iconName, content, buttons = [{ text: "Close" }], className = "", closable = true }) {
    let finish;
    const done = new Promise((resolve) => finish = resolve);
    const bar = h("div", { class: "dialog-buttons" });
    const element = h("dialog", { class: "dialog " + className },
        h("form", { method: "dialog", onsubmit: (event) => event.preventDefault() },
            h("div", { class: "dialog-title" }, iconName ? icon(iconName) : null, h("span", {}, title),
                closable && h("button", { type: "button", class: "dialog-close", "aria-label": "Close", onclick: () => close() }, "✕")),
            h("div", { class: "dialog-content" }, content), bar));
    const close = (result) => {
        if (element.isConnected) {
            element.close();
            element.remove();
            finish(result);
        }
    };
    const run = async (entry, pressed) => {
        if (!entry.action) {
            close(entry.result);
            return;
        }
        const others = [...bar.children].map((other) => [other, other.disabled]);
        others.forEach(([other]) => other.disabled = true);
        let result;
        try {
            result = await entry.action();
        } catch (error) {
            others.forEach(([other, disabled]) => other.disabled = disabled);
            await showError(error, title);
            return;
        }
        others.forEach(([other, disabled]) => other.disabled = disabled);
        if (result !== false) {
            close(result ?? true);
        } else {
            pressed.focus();
        }
    };
    const made = buttons.map((entry) => {
        const made = button(entry.text, { className: (entry.primary ? "primary " : "") + (entry.danger ? "danger" : ""), disabled: entry.disabled ?? false });
        made.type = entry.primary ? "submit" : "button";
        made.addEventListener("click", (event) => {
            event.preventDefault();
            run(entry, made);
        });
        return made;
    });
    append(bar, made);
    element.addEventListener("cancel", (event) => {
        event.preventDefault();
        if (closable) {
            close();
        }
    });
    document.body.append(element);
    element.showModal();
    element.querySelector("[autofocus], .dialog-content input:not([type=checkbox]):not([type=radio]), .dialog-content textarea, .dialog-content select")?.focus();
    return { element, close, done, buttons: made };
}

export function message(title, text, buttons) {
    const lines = String(text).split("\n").map((line) => h("p", {}, line));
    return dialog({ title, content: h("div", { class: "message" }, lines), className: "small", buttons: buttons ?? [{ text: "OK", primary: true }] }).done;
}

/// Asks a question, and returns whether the answer is yes
export async function confirm(title, text, yes = "Yes", danger = false) {
    return await message(title, text, [{ text: yes, primary: !danger, danger, result: true }, { text: yes === "Yes" ? "No" : "Cancel" }]) === true;
}

/// Asks for a text. Returns undefined if there is none.
export async function ask(title, label, value = "", { ok = "OK", empty = false } = {}) {
    const field = lineEdit(value, { autofocus: true });
    const asked = dialog({
        title, className: "small", content: h("label", { class: "stacked" }, label, field),
        buttons: [{ text: ok, primary: true, action: () => field.value.trim() || empty ? { text: field.value.trim() } : false }, { text: "Cancel" }],
    });
    field.select();
    return (await asked.done)?.text;
}

export function showError(error, title = "Error") {
    if (!(error instanceof ApiError)) {
        console.error(error);
    } else if (error.status === 401 || error.status === -1) {
        return Promise.resolve();
    }
    return message(title === "Error" ? "Error" : title, error.message);
}

/// Runs something and shows what went wrong. Returns undefined then.
export async function attempt(work, title) {
    try {
        return await work() ?? true;
    } catch (error) {
        await showError(error, title);
        return undefined;
    }
}

let toastTimer;
export function toast(text) {
    let element = document.querySelector(".toast");
    if (!element) {
        element = h("div", { class: "toast", role: "status" });
        document.body.append(element);
    }
    element.textContent = text;
    element.classList.add("shown");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => element.classList.remove("shown"), 3000);
}

export async function copyText(text) {
    try {
        // only available over HTTPS and on localhost
        await navigator.clipboard.writeText(text);
    } catch {
        const field = textArea(text, { class: "off-screen" });
        (document.querySelector("dialog[open]") ?? document.body).append(field);
        field.select();
        document.execCommand("copy");
        field.remove();
    }
    toast("Copied");
}

/// Lets somebody choose files of their computer
export function chooseFiles(accept, multiple = false) {
    return new Promise((resolve) => {
        const input = h("input", { type: "file", accept, multiple });
        input.addEventListener("change", () => resolve([...input.files]));
        input.addEventListener("cancel", () => resolve([]));
        input.click();
    });
}

// --- texts ----------------------------------------------------------------------------------------------------------------

export function formatBytes(bytes) {
    if (!(bytes >= 0)) {
        return "–";
    }
    const units = ["B", "KB", "MB", "GB", "TB"];
    let unit = 0;
    while (bytes >= 1024 && unit < units.length - 1) {
        bytes /= 1024;
        unit++;
    }
    return bytes.toLocaleString(undefined, { maximumFractionDigits: unit > 0 && bytes < 100 ? 1 : 0 }) + " " + units[unit];
}

export function formatDate(text) {
    const date = text instanceof Date ? text : new Date(text);
    return text && !isNaN(date) ? date.toLocaleString(undefined, { dateStyle: "medium", timeStyle: "short" }) : "";
}

export function formatDuration(seconds) {
    const days = Math.floor(seconds / 86400);
    const hours = Math.floor(seconds / 3600) % 24;
    const minutes = Math.floor(seconds / 60) % 60;
    if (days > 0) {
        return `${days}d ${hours}h ${minutes}min`;
    }
    if (hours > 0) {
        return `${hours}h ${minutes}min`;
    }
    return minutes > 0 ? `${minutes}min` : `${Math.max(0, Math.floor(seconds))}s`;
}

export function plural(count, one, many) {
    return count === 1 ? `1 ${one}` : `${count.toLocaleString()} ${many}`;
}

/// Only web addresses become links; anything else could be a script
export function link(url, text = url) {
    return /^https?:\/\//i.test(url) ? h("a", { href: url, target: "_blank", rel: "noopener noreferrer" }, text) : h("span", {}, text);
}

export function openLink(url) {
    if (/^https?:\/\//i.test(url)) {
        window.open(url, "_blank", "noopener,noreferrer");
    }
}
