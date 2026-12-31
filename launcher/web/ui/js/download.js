// SPDX-License-Identifier: GPL-3.0-only
// The dialog to get plugins, mods and data packs from Modrinth, CurseForge and Hangar.

import { attempt, button, checkBox, comboBox, dialog, formatDate, h, hint, image, lineEdit, link, List, plural, replace, row, setOptions, tabs } from "/js/ui.js";
import { run } from "/js/state.js";

const key = (pack) => pack.source + "/" + pack.project;

function versionText(version) {
    return [version.name || version.number || version.file, version.type && version.type.toLowerCase() !== "release" && `(${version.type.toLowerCase()})`, version.installed && "[installed]"].filter(Boolean).join(" ");
}

function projectPicture(pack, size) {
    return /^https:\/\//.test(pack.icon ?? "") ? image(pack.icon, size) : h("span", { class: "icon missing" });
}

/// Shows what will be installed, with everything else that is needed for it. Returns whether something was installed.
async function review(context, kind, chosen) {
    const checked = await attempt(() => context.post(`downloads/${kind}/review`, { items: chosen }), "Confirm Downloads");
    if (!checked) {
        return false;
    }
    const skipped = new Set(checked.items.filter((item) => item.maybeInstalled).map(key));
    const list = new List({
        columns: [
            { title: "", width: "32px", content: (item) => h("input", { type: "checkbox", checked: !skipped.has(key(item)), "aria-label": item.name, onchange: (event) => event.target.checked ? skipped.delete(key(item)) : skipped.add(key(item)) }) },
            { title: "Name", text: (item) => item.name }, { title: "Version", text: (item) => item.versionName || item.number }, { title: "File", text: (item) => item.file }, { title: "Provider", text: (item) => item.source },
            { title: "Required by", text: (item) => (item.requiredBy ?? []).join(", ") + (item.maybeInstalled ? " (may be installed already)" : "") }],
        key,
    });
    list.set(checked.items);
    const answer = await dialog({
        title: "Confirm Downloads", icon: "new", className: "medium",
        content: h("div", { class: "fill" }, h("p", {}, "You're about to download the following files:"), list.element, (checked.warnings ?? []).map((warning) => h("p", { class: "warning" }, warning))),
        buttons: [{ text: "OK", primary: true, action: () => checked.items.some((item) => !skipped.has(key(item))) }, { text: "Cancel" }],
    }).done;
    if (answer !== true) {
        return false;
    }
    const items = checked.items.filter((item) => !skipped.has(key(item))).map(({ source, project, version, name }) => ({ source, project, version, name }));
    return await run(() => context.post(`downloads/${kind}/install`, { items }), "Download") !== undefined;
}

/// One of the sites
class SourcePage {
    constructor(dialogState, source) {
        this.state = dialogState;
        this.source = source;
        this.search = lineEdit("", { type: "search", placeholder: `Search ${source.name}...`, oninput: () => this.later() });
        this.sort = comboBox(source.sorting.map((method) => [method.index, method.name]), source.sorting[0]?.index, { onchange: () => this.load() });
        this.results = new List({
            columns: [{
                title: "Name", content: (pack) => h("div", { class: "project" }, projectPicture(pack, 48),
                    h("div", {}, h("div", { class: "project-name" }, pack.name, pack.installed && h("span", { class: "hint" }, " [installed]"), this.state.chosen.has(key(pack)) && " ✔"), h("div", { class: "hint" }, pack.description))),
            }],
            key: (pack) => pack.project, className: "plain projects", empty: "Loading...", onSelect: ([pack]) => pack && this.open(pack),
        });
        this.results.element.addEventListener("scroll", () => {
            const view = this.results.element;
            if (this.more && !this.loading && view.scrollHeight - view.scrollTop - view.clientHeight < 300) {
                this.load(this.next);
            }
        });
        this.details = h("div", { class: "project-details" }, hint("Select something to see more about it."));
        this.packs = [];
        this.element = h("div", { class: "fill" }, row(this.search, h("span", {}, "Sort by:"), this.sort), h("div", { class: "split wide-left" }, h("div", { class: "split-left" }, this.results.element), h("div", { class: "split-right" }, this.details)));
    }

    shown() {
        if (this.packs.length === 0) {
            this.load();
        }
    }

    later() {
        clearTimeout(this.timer);
        this.timer = setTimeout(() => this.load(), 400);
    }

    async load(offset = 0) {
        const turn = this.turn = {};
        this.loading = true;
        if (offset === 0) {
            this.packs = [];
            this.results.empty = "Loading...";
            this.results.set([]);
        }
        try {
            const answer = await this.state.context.get(`downloads/${this.state.kind}/search`, { source: this.source.id, text: this.search.value.trim(), sort: this.sort.value, offset, all: this.state.all });
            if (this.turn !== turn) {
                return;
            }
            const known = new Set(this.packs.map((pack) => pack.project));
            this.packs = [...this.packs, ...answer.packs.filter((pack) => !known.has(pack.project))];
            this.next = answer.next;
            this.more = answer.more;
            this.results.empty = "Nothing was found.";
        } catch (error) {
            if (this.turn !== turn) {
                return;
            }
            this.more = false;
            this.results.empty = error.message;
        }
        this.loading = false;
        this.results.set(this.packs);
    }

    async open(pack) {
        this.opened = pack;
        const versions = comboBox([["", "Loading versions..."]], "");
        const choose = button("Select for download", { className: "primary", disabled: true, onclick: () => this.choose(pack, versions) });
        const note = hint("");
        versions.addEventListener("change", () => this.showChoice(pack, versions, choose));
        replace(this.details, row(projectPicture(pack, 64), h("div", {}, h("h2", {}, pack.name), pack.authors && h("div", {}, `by ${pack.authors}`), pack.website && link(pack.website, "Open the page"))),
            h("p", {}, pack.description), row(h("span", {}, "Version:"), versions), note, row(choose));
        try {
            const answer = await this.state.context.get(`downloads/${this.state.kind}/versions`, { source: this.source.id, project: pack.project, all: this.state.all });
            if (this.opened !== pack) {
                return;
            }
            versions.known = answer.versions;
            setOptions(versions, answer.versions.map((version) => [version.id, `${versionText(version)} – ${formatDate(version.date)}`]), this.state.chosen.get(key(pack))?.version);
            if (answer.versions.length === 0) {
                setOptions(versions, [["", "No version fits this server."]]);
                note.textContent = this.state.all ? "" : "Show versions for all versions of Minecraft to see the others.";
            }
            if (!pack.description) {
                Object.assign(pack, answer.pack);
            }
            this.showChoice(pack, versions, choose);
        } catch (error) {
            setOptions(versions, [["", error.message]]);
        }
    }

    showChoice(pack, versions, choose) {
        const chosen = this.state.chosen.get(key(pack));
        choose.disabled = !versions.value;
        choose.querySelector("span").textContent = chosen && chosen.version === versions.value ? "Deselect for download" : "Select for download";
    }

    choose(pack, versions) {
        const old = this.state.chosen.get(key(pack));
        if (old?.version === versions.value) {
            this.state.chosen.delete(key(pack));
        } else {
            const version = versions.known.find((entry) => entry.id === versions.value);
            this.state.chosen.set(key(pack), { source: this.source.id, project: pack.project, version: version.id, name: pack.name });
        }
        this.results.renew();
        this.showChoice(pack, versions, this.details.querySelector(".button.primary"));
        this.state.update();
    }
}

/// Returns whether something was installed
export async function showDownloads(context, kind, many) {
    const answer = await attempt(() => context.get(`downloads/${kind}/sources`));
    if (!answer) {
        return false;
    }
    const state = { context, kind, chosen: new Map(), all: false, update: () => {
        shown.buttons[0].disabled = state.chosen.size === 0;
        summary.textContent = state.chosen.size === 0 ? "Nothing selected" : `Selected: ${[...state.chosen.values()].map((item) => item.name).join(", ")}`;
    } };
    const pages = answer.sources.map((source) => new SourcePage(state, source));
    const summary = h("div", { class: "hint one-line" });
    const all = checkBox("Show files for all versions of Minecraft", false, {
        onchange: () => {
            state.all = all.box.checked;
            pages.forEach((page) => page.packs = []);
            pages[choice.current].load();
        },
    });
    const choice = tabs(pages.map((page) => ({ title: page.source.name, content: page.element, shown: () => page.shown() })));
    const shown = dialog({
        title: `Download ${many.charAt(0).toUpperCase()}${many.slice(1)}`, icon: "new", className: "large",
        content: h("div", { class: "fill" }, choice, row(kind === "content" && answer.minecraft && all, summary)),
        buttons: [{ text: "Review and confirm", primary: true, disabled: true, action: () => review(context, kind, [...state.chosen.values()]) }, { text: "Cancel" }],
    });
    state.update();
    return await shown.done === true;
}

/// Lets somebody choose another version of something that is installed
export async function changeVersion(context, kind, item) {
    const versions = comboBox([["", "Loading versions..."]], "");
    const all = checkBox("Show files for all versions of Minecraft", false, { onchange: () => load() });
    const note = hint("");
    const load = async () => {
        shown.buttons[0].disabled = true;
        try {
            const answer = await context.get(`downloads/${kind}/versions`, { source: item.source, project: item.project, all: all.box.checked });
            const installed = answer.versions.find((version) => version.installed);
            setOptions(versions, answer.versions.map((version) => [version.id, `${versionText(version)} – ${formatDate(version.date)}`]), installed?.id);
            note.textContent = plural(answer.versions.length, "version", "versions");
            shown.buttons[0].disabled = answer.versions.length === 0;
        } catch (error) {
            note.textContent = error.message;
        }
    };
    const shown = dialog({
        title: `Change Version of ${item.name}`, className: "small", content: h("div", { class: "stacked" }, versions, kind === "content" && all, note),
        buttons: [{ text: "OK", primary: true, disabled: true, action: () => review(context, kind, [{ source: item.source, project: item.project, version: versions.value, name: item.name }]) }, { text: "Cancel" }],
    });
    load();
    return await shown.done === true;
}
