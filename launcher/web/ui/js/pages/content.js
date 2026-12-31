// SPDX-License-Identifier: GPL-3.0-only
// Plugins or mods, and data packs. Both are files in a folder.

import { session } from "/js/api.js";
import { attempt, button, chooseFiles, comboBox, confirm, dialog, formatDate, h, hint, icon, image, lineEdit, link, List, message, openLink, plural, replace, row } from "/js/ui.js";
import { run } from "/js/state.js";
import { uploadFile } from "/js/dialogs.js";
import { changeVersion, showDownloads } from "/js/download.js";

/// Asks which of the found updates should be installed. Returns their files.
async function askUpdates({ updates, problems }) {
    const chosen = new Set(updates.map((update) => update.file));
    const list = new List({
        columns: [
            {
                title: "", width: "32px", content: (update) => h("input", {
                    type: "checkbox", checked: chosen.has(update.file), "aria-label": update.name,
                    onchange: (event) => {
                        event.target.checked ? chosen.add(update.file) : chosen.delete(update.file);
                        shown.buttons[0].disabled = chosen.size === 0;
                    },
                }),
            },
            { title: "Name", text: (update) => update.name, sort: (update) => update.name }, { title: "Installed", text: (update) => update.old }, { title: "Update", text: (update) => update.new },
            { title: "Provider", text: (update) => update.provider, sort: (update) => update.provider }],
        key: (update) => update.file, sorted: [1, "up"], empty: "There are no updates.",
    });
    list.set(updates);
    const shown = dialog({
        title: "Confirm Updates", icon: "checkupdate", className: "medium",
        content: h("div", { class: "fill" }, list.element, problems.length > 0 && h("details", {}, h("summary", {}, `${plural(problems.length, "file", "files")} couldn't be checked`),
            h("ul", {}, problems.map((problem) => h("li", {}, h("b", {}, problem.name), `: ${problem.reason} `, problem.url && link(problem.url, "Open the page")))))),
        buttons: [{ text: "Update", primary: true, disabled: updates.length === 0, action: () => ({ files: [...chosen] }) }, { text: "Cancel" }],
    });
    return (await shown.done)?.files;
}

function createPage(context, kind) {
    const dataPacks = kind === "datapacks";
    const write = session.canWrite;
    const [one, many] = dataPacks ? ["data pack", "data packs"] : context.server.content === "mods" ? ["mod", "mods"] : ["plugin", "plugins"];
    let data = { items: [] };

    const search = lineEdit("", { type: "search", placeholder: "Search", oninput: () => show() });
    const count = h("span", { class: "hint" });
    const info = h("div", { class: "content-info" });
    const enable = async (items, enabled) => {
        if (!enabled) {
            const needed = items.filter((item) => item.requiredBy > 0);
            if (needed.length > 0 && !await confirm("Confirm Disable", `${needed.map((item) => item.name).join(", ")} ${needed.length === 1 ? "is" : "are"} required by other ${many}. Disable anyway?`)) {
                list.renew();
                return;
            }
        }
        await attempt(() => context.post(`files/${kind}/enable`, { files: items.map((item) => item.file), enabled }), "Error");
        await read();
        list.renew();
    };
    const list = new List({
        columns: [
            { title: "Enable", width: "60px", content: (item) => h("input", { type: "checkbox", checked: item.enabled, disabled: !write, "aria-label": `Enable ${item.name}`, onchange: (event) => enable([item], event.target.checked) }), sort: (item) => item.enabled ? 0 : 1 },
            { title: "Name", content: (item) => h("span", { class: "with-icon" }, item.icon ? image(`/api/${context.path(`files/${kind}/icon`)}?file=${encodeURIComponent(item.file)}`, 24) : h("span", { class: "icon" }), item.name, item.update && h("span", { class: "with-icon update" }, icon("checkupdate"), item.update)), sort: (item) => item.name },
            { title: dataPacks ? "Pack Format" : "Version", text: (item) => item.version ?? "", sort: (item) => item.version ?? "" },
            { title: "Last Modified", text: (item) => formatDate(item.changed), sort: (item) => item.changed },
            { title: "Provider", text: (item) => item.provider, sort: (item) => item.provider },
            { title: "Size", text: (item) => item.size, sort: (item) => item.bytes, right: true }],
        key: (item) => item.file, multiple: true, sorted: [1, "up"], rowClass: (item) => item.enabled ? "" : "off",
        onSelect: () => showSelection(), onMenu: (items) => actionsFor(items), onOpen: (item) => write && enable([item], !item.enabled),
    });

    const remove = async (items) => {
        const what = items.length === 1 ? items[0].name : plural(items.length, one, many);
        const running = context.server?.running ? `\n\nThe server is running. Removing ${many} it uses may crash it.` : "";
        if (await confirm("Confirm Removal", `Remove ${what}?${running}`, "Remove", true)) {
            await attempt(() => context.post(`files/${kind}/remove`, { files: items.map((item) => item.file) }), "Error");
            await read();
        }
    };
    const rollBack = async (item) => {
        const answer = await attempt(() => context.get("history", { file: item.file }));
        if (!answer) {
            return;
        }
        if (answer.versions.length === 0) {
            message("Roll Back", `No old versions of ${item.name} are kept. The manager keeps the ones that updates replace.`);
            return;
        }
        const version = comboBox(answer.versions.map((old) => [old.id, `${old.version} (replaced on ${formatDate(old.replaced)})`]), answer.versions[0].id);
        const chosen = await dialog({
            title: "Roll Back", className: "small",
            content: h("label", { class: "stacked" }, `Which version of ${item.name} should be put back? The installed one (${item.version || item.file}) is kept too, so you can return to it.`, version),
            buttons: [{ text: "OK", primary: true, action: () => context.post("rollback", { file: item.file, id: version.value }).then(() => true) }, { text: "Cancel" }],
        }).done;
        if (chosen) {
            await read();
        }
    };
    const checkUpdates = async (items) => {
        const files = new Set(items.map((item) => item.file));
        const job = await run(() => context.post("updates/check"), "Check for Updates");
        if (!job) {
            return;
        }
        const wanted = (entry) => files.size === 0 || files.has(entry.file);
        const updates = job.result.updates.filter(wanted);
        const problems = job.result.problems.filter(wanted);
        read();
        if (updates.length === 0 && problems.length === 0) {
            message("Update checker", files.size === 1 ? `'${items[0].name}' is up-to-date! :)` : `All ${files.size > 0 ? "selected " : ""}${many} are up-to-date! :)`);
            return;
        }
        const chosen = await askUpdates({ updates, problems });
        if (chosen?.length > 0) {
            await run(() => context.post("updates/install", { files: chosen }), "Update");
            await read();
        }
    };
    const addFiles = async (files) => {
        for (const file of files) {
            if (await attempt(() => uploadFile(context.path(`files/${kind}/add`), file, { name: file.name }), "Add File") === undefined) {
                break;
            }
        }
        await read();
    };
    const download = async () => {
        if (await showDownloads(context, kind, many)) {
            await read();
        }
    };
    const change = async (item) => {
        if (await changeVersion(context, kind, item)) {
            await read();
        }
    };

    const actionsFor = (items) => {
        const [item] = items;
        const single = items.length === 1;
        const homepage = { text: "View Homepage", disabled: !items.some((entry) => entry.homepage), action: () => items.filter((entry) => entry.homepage).forEach((entry) => openLink(entry.homepage)) };
        if (!write) {
            return [homepage];
        }
        return [
            { text: "Enable", disabled: items.every((entry) => entry.enabled), action: () => enable(items, true) },
            { text: "Disable", disabled: !items.some((entry) => entry.enabled), action: () => enable(items, false) },
            { text: "Remove", icon: "delete", action: () => remove(items) }, null,
            !dataPacks && { text: "Check for Updates", icon: "checkupdate", disabled: !data.canUpdate, action: () => checkUpdates(items) },
            { text: "Change Version...", disabled: !single || !item.project, action: () => change(item) },
            !dataPacks && { text: "Roll Back...", disabled: !single, action: () => rollBack(item) },
            homepage,
        ].filter((entry) => entry !== false);
    };

    // the same buttons as on the right side of the page in the app
    const selected = () => list.selected();
    const tools = [
        write && button("Download...", { icon: "new", title: `Download ${many} from online mod platforms`, onclick: download }),
        write && !dataPacks && button("Check for Updates", { icon: "checkupdate", title: `Try to check or update all selected ${many} (all ${many} if none are selected)`, onclick: () => checkUpdates(selected()) }),
        write && (dataPacks || session.isAdmin) && button("Add File...", { title: "Add a file from your computer.", onclick: async () => addFiles(await chooseFiles(dataPacks ? ".zip" : ".jar", true)) }),
    ];
    const chosenTools = !write ? [] : [
        [button("Remove", { title: "Remove all selected items.", onclick: () => remove(selected()) }), (items) => items.length > 0],
        [button("Enable", { title: "Enable all selected items.", onclick: () => enable(selected(), true) }), (items) => items.some((item) => !item.enabled)],
        [button("Disable", { title: "Disable all selected items.", onclick: () => enable(selected(), false) }), (items) => items.some((item) => item.enabled)],
        [button("Change Version...", { title: `Change the version of the selected ${one}.`, onclick: () => change(selected()[0]) }), (items) => items.length === 1 && Boolean(items[0].project)],
        ...dataPacks ? [] : [[button("Roll Back...", { title: "Put an old version back that an update replaced.", onclick: () => rollBack(selected()[0]) }), (items) => items.length === 1]],
    ];
    const homepageTool = [button("View Homepage", { title: "View the homepages of all selected items.", onclick: () => selected().filter((item) => item.homepage).forEach((item) => openLink(item.homepage)) }), (items) => items.some((item) => item.homepage)];
    chosenTools.push(homepageTool);

    const showSelection = () => {
        const items = selected();
        chosenTools.forEach(([made, allowed]) => made.disabled = !allowed(items));
        count.textContent = `${data.items.length} installed` + (items.length > 0 ? `, ${items.length} selected` : "");
        if (items.length !== 1) {
            replace(info);
            return;
        }
        const [item] = items;
        replace(info, h("b", {}, item.name), item.authors && ` by ${item.authors}`, item.description && h("p", {}, item.description),
            h("p", { class: "hint" }, [item.file, item.minecraft && `Minecraft ${item.minecraft}`, item.requires > 0 && `requires ${item.requires}`, item.requiredBy > 0 && `required by ${item.requiredBy}`].filter(Boolean).join(" · ")));
    };
    const show = () => {
        const text = search.value.trim().toLowerCase();
        list.empty = data.loading ? "Loading..." : text ? "Nothing matches." : `There are no ${many} yet.`;
        list.set(data.items.filter((item) => `${item.name} ${item.file} ${item.authors ?? ""}`.toLowerCase().includes(text)));
        showSelection();
    };
    const read = context.every(5000, async () => {
        data = await context.get(`files/${kind}`);
        if (tools[1]) {
            tools[1].disabled = !data.canUpdate;
        }
        show();
    });
    const element = h("div", { class: "fill" }, row(search, count), h("div", { class: "with-buttons" }, list.element, h("div", { class: "side-buttons" }, tools, h("div", { class: "side-line" }), chosenTools.map(([made]) => made))), info);

    // files can be dropped on the page like in the app
    if (write && (dataPacks || session.isAdmin)) {
        element.addEventListener("dragover", (event) => event.preventDefault());
        element.addEventListener("drop", (event) => {
            event.preventDefault();
            addFiles([...event.dataTransfer.files]);
        });
    }
    showSelection();
    const note = hint(dataPacks ? "Data packs of the active world. They are loaded when the server starts, or with \"/reload\"." : `The server loads its ${many} when it starts.`);
    element.append(note);
    return { element };
}

export const contentPage = {
    id: "content",
    title: (server) => server.content === "mods" ? "Mods" : "Plugins",
    icon: "loadermods",
    visible: (server) => server.content !== "",
    create: (context) => createPage(context, "content"),
};

export const dataPacksPage = {
    id: "datapacks",
    title: "Data Packs",
    icon: "datapacks",
    visible: (server) => server.java && !server.proxy,
    create: (context) => createPage(context, "datapacks"),
};
