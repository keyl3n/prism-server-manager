// SPDX-License-Identifier: GPL-3.0-only

import { button, checkBox, copyText, h, lineEdit, stretch } from "/js/ui.js";

const styles = { bold: ["fontWeight", "bold"], italic: ["fontStyle", "italic"] };

/// Shows lines of the console or of a log: [level, text] or [level, [text or [text, style], ...]]
export class LogView {
    constructor({ limit = 5000, extra = [] } = {}) {
        this.limit = limit;
        this.lines = h("div", { class: "log-lines" });
        this.view = h("div", { class: "log", tabIndex: 0 }, this.lines);
        this.wrap = checkBox("Wrap lines", localStorage.getItem("log-wrap") !== "off", { onchange: () => this.applyOptions() });
        this.colors = checkBox("Color lines", localStorage.getItem("log-colors") !== "off", { onchange: () => this.applyOptions() });
        this.search = lineEdit("", { type: "search", placeholder: "Search", onkeydown: (event) => event.key === "Enter" && this.find(event.shiftKey), oninput: () => this.found = null });
        this.tools = h("div", { class: "row log-tools" }, this.wrap, this.colors, stretch(), extra,
            button("Copy", { title: "Copy the whole log into the clipboard", onclick: () => copyText(this.text()) }));
        this.finder = h("div", { class: "row" }, this.search, button("Find", { onclick: () => this.find(false) }),
            button("Bottom", { title: "Scroll all the way to bottom", onclick: () => this.toBottom() }));
        this.applyOptions();
        this.follow = true;
        this.view.addEventListener("scroll", () => this.follow = this.isAtBottom());
    }

    applyOptions() {
        localStorage.setItem("log-wrap", this.wrap.box.checked ? "on" : "off");
        localStorage.setItem("log-colors", this.colors.box.checked ? "on" : "off");
        this.view.classList.toggle("wrap", this.wrap.box.checked);
        this.view.classList.toggle("log-colors", this.colors.box.checked);
        if (this.follow) {
            this.toBottom();
        }
    }

    isAtBottom() {
        return this.view.scrollHeight - this.view.scrollTop - this.view.clientHeight < 8;
    }

    toBottom() {
        this.view.scrollTop = this.view.scrollHeight;
        this.follow = true;
    }

    clear() {
        this.lines.replaceChildren();
    }

    add(lines) {
        const follow = this.follow;
        const added = document.createDocumentFragment();
        for (const [level, content] of lines.slice(-this.limit)) {
            const line = document.createElement("div");
            line.className = "level-" + level;
            if (typeof content === "string") {
                line.textContent = content || " ";
            } else {
                line.append(...content.map((part) => this.span(part)));
            }
            added.append(line);
        }
        this.lines.append(added);
        while (this.lines.childElementCount > this.limit) {
            this.lines.firstElementChild.remove();
        }
        if (follow) {
            this.toBottom();
        }
    }

    span(part) {
        if (typeof part === "string") {
            return document.createTextNode(part);
        }
        const [text, look] = part;
        const element = document.createElement("span");
        element.textContent = text;
        // set one by one, because the page forbids styles as text
        element.style.color = look.color ?? "";
        element.style.backgroundColor = look.background ?? "";
        for (const [name, [property, value]] of Object.entries(styles)) {
            if (look[name]) {
                element.style[property] = value;
            }
        }
        element.style.textDecoration = [look.underline && "underline", look.strike && "line-through"].filter(Boolean).join(" ");
        return element;
    }

    text() {
        return [...this.lines.children].map((line) => line.textContent).join("\n");
    }

    find(backwards) {
        const text = this.search.value.toLowerCase();
        if (!text) {
            return;
        }
        const lines = [...this.lines.children];
        const from = this.found ? lines.indexOf(this.found) : backwards ? lines.length : -1;
        for (let i = 1; i <= lines.length; i++) {
            const line = lines[(from + (backwards ? -i : i) + 2 * lines.length) % lines.length];
            if (line.textContent.toLowerCase().includes(text)) {
                this.lines.querySelector(".found")?.classList.remove("found");
                line.classList.add("found");
                line.scrollIntoView({ block: "center" });
                this.found = line;
                this.search.classList.remove("nothing");
                return;
            }
        }
        this.search.classList.add("nothing");
    }
}
