// SPDX-License-Identifier: GPL-3.0-only
// The data the server saves about a player: health, experience, position, items, statistics and advancements.

import { session } from "/js/api.js";
import { attempt, button, checkBox, comboBox, confirm, dialog, form, formatDate, formatDuration, h, hint, image, lineEdit, List, message, plural, row, scale, spinBox, tabs } from "/js/ui.js";

const gameModes = ["Survival", "Creative", "Adventure", "Spectator"];

function numberField(properties) {
    return h("input", { type: "number", step: "any", ...properties });
}

async function askItem(title, { id = "", count = 1, slots = null } = {}) {
    const item = lineEdit(id, { placeholder: "minecraft:diamond", autofocus: true });
    const amount = spinBox(count, 1, 99);
    const slot = slots && comboBox(slots.map((entry, index) => [index, entry.name]), 0);
    const answer = await dialog({
        title, className: "small", content: form(slot && ["Slot:", slot], ["Item:", item], ["Count:", amount]),
        buttons: [{ text: "OK", primary: true, action: () => item.value.trim() ? { id: item.value.trim(), count: amount.valueAsNumber || 1, slot: slots?.[Number(slot.value)] } : false }, { text: "Cancel" }],
    }).done;
    return answer;
}

export function showPlayerData(context, name, uuid) {
    const write = session.canWrite;
    const status = h("div", { class: "selectable" });
    const mode = hint("Loading...");
    let data = null;

    // --- the player ---
    const health = numberField({ min: 0, max: 1024, title: "Hit points; 20 are 10 hearts" });
    const food = spinBox(20, 0, 20);
    const saturation = numberField({ min: 0, max: 20 });
    const level = spinBox(0, 0, 21863);
    const progress = spinBox(0, 0, 99);
    const total = h("span", { class: "hint" });
    const gameMode = comboBox(gameModes.map((title, index) => [index, title]), 0);
    const canFly = checkBox("Can fly, also outside of creative mode");
    const position = [0, 1, 2].map(() => numberField({ min: -30000000, max: 30000000 }));
    const dimension = lineEdit("", { list: "dimensions" });
    const spawn = h("span", { class: "selectable" });
    const effects = h("span");
    const history = h("span", { class: "selectable" });
    const act = async (action) => {
        if (await attempt(() => context.post("players/data/action", { name, uuid, action }), "Player Data") !== undefined) {
            setTimeout(load, 500);
        }
    };
    const heal = button("Heal", { title: "Give the player Instant Health", onclick: () => act("heal") });
    const kill = button("Kill", { onclick: async () => await confirm("Kill Player", `Kill ${name}? They drop their items, unless keepInventory is on.`, "Kill", true) && act("kill") });
    const feed = button("Feed", { title: "Give the player Saturation", onclick: () => act("feed") });
    const clearEffects = button("Clear Effects", { onclick: () => act("clear-effects") });
    const whileOffline = [health, food, saturation, canFly.box];
    const fields = h("fieldset", { class: "bare", disabled: !write }, form(
        ["Health:", row(health, write && [heal, kill])],
        ["Food:", row(food, h("span", {}, "Saturation:"), saturation, write && feed)],
        ["Experience level:", row(level, progress, h("span", {}, "% to the next level"), total)],
        ["Game mode:", gameMode],
        canFly,
        ["Position:", row(position, h("span", {}, "in"), dimension, h("datalist", { id: "dimensions" }, ["minecraft:overworld", "minecraft:the_nether", "minecraft:the_end"].map((value) => h("option", { value }))))],
        ["Spawn point:", spawn],
        ["Effects:", row(effects, write && clearEffects)],
        ["On the server:", history]));

    // --- the items ---
    const itemTab = (enderChest) => {
        const send = async (body) => {
            if (await attempt(() => context.post("players/data/items", { name, uuid, enderChest, ...body }), "Player Data") !== undefined) {
                await load();
            }
        };
        const list = new List({
            columns: [{ title: "Slot", text: (item) => item.slotName }, { title: "Item", text: (item) => item.id, sort: (item) => item.id }, { title: "Count", text: (item) => item.count, right: true }, { title: "Details", text: (item) => item.extra }],
            key: (item) => item.slot + item.equipment, multiple: true, empty: "Empty",
            onSelect: () => showButtons(),
            onOpen: !write ? null : async (item) => {
                if (data.online) {
                    message("Change Item", "That's only possible while the player is offline.");
                    return;
                }
                const answer = await askItem("Change Item", item);
                if (answer) {
                    await send({ action: "change", slot: item.slot, equipment: item.equipment, id: answer.id, count: answer.count });
                }
            },
        });
        const add = button("Add...", {
            onclick: async () => {
                if (data.online) {
                    if (enderChest) {
                        message("Add Item", "Items can only be put into the ender chest of players who are offline.");
                        return;
                    }
                    const answer = await askItem("Give Item");
                    if (answer) {
                        await send({ action: "add", id: answer.id, count: answer.count });
                    }
                    return;
                }
                const slots = enderChest ? data.freeEnderChest : data.freeInventory;
                if (slots.length === 0) {
                    message("Add Item", "There is no free slot.");
                    return;
                }
                const answer = await askItem("Add Item", { slots });
                if (answer) {
                    await send({ action: "add", slot: answer.slot.slot, equipment: answer.slot.equipment, id: answer.id, count: answer.count });
                }
            },
        });
        const remove = button("Remove", {
            onclick: async () => {
                for (const item of list.selected()) {
                    await send({ action: "remove", slot: item.slot, equipment: item.equipment });
                }
            },
        });
        const clear = button("Clear All", {
            onclick: async () => await confirm("Clear All", `Remove everything from the ${enderChest ? "ender chest" : "inventory"} of ${name}?`, "Clear", true) && send({ action: "clear" }),
        });
        const showButtons = () => {
            add.disabled = !data?.loaded;
            clear.disabled = !data?.loaded || list.rows.length === 0;
            remove.disabled = list.selected().length === 0;
        };
        return { list, showButtons, content: h("div", { class: "with-buttons" }, list.element, write && h("div", { class: "side-buttons" }, add, remove, clear)) };
    };
    const inventory = itemTab(false);
    const enderChest = itemTab(true);
    const statistics = new List({
        columns: [{ title: "Statistic", text: (stat) => stat.name, sort: (stat) => stat.name }, { title: "Value", text: (stat) => stat.value.toLocaleString(), sort: (stat) => stat.value, right: true },
            { title: "Means", text: (stat) => stat.meaning }, { title: "Kind", text: (stat) => stat.kind, sort: (stat) => stat.kind }],
        key: (stat) => stat.kind + "/" + stat.name, sorted: [3, "up"], empty: "The server hasn't saved any statistics for this player yet.",
    });
    const statSearch = lineEdit("", { type: "search", placeholder: "Search", oninput: () => showStatistics() });
    const advancements = new List({ columns: [{ title: "Advancement", text: (line) => line, sort: (line) => line }], empty: "None yet", sorted: [0, "up"] });

    const showStatistics = () => {
        const text = statSearch.value.trim().toLowerCase();
        statistics.set(data.stats.flatMap((category) => category.stats.map((stat) => ({ ...stat, kind: category.name })))
            .filter((stat) => (stat.name + " " + stat.kind).toLowerCase().includes(text)));
    };
    const show = () => {
        status.textContent = `${data.online ? "Online" : "Offline"} · ${uuid}`;
        if (!data.loaded) {
            mode.textContent = `No data found for this player (${uuid}): ${data.error}`;
        } else if (!write) {
            mode.textContent = data.online ? "This is what the server saved last." : "";
        } else if (data.online) {
            mode.textContent = `${name} is online, so the server has their data in memory. Changes are sent to it as commands, which can't change everything.`;
        } else {
            mode.textContent = `${name} is offline. Changes are saved to their data file, and the server uses them when they join.`;
        }
        fields.disabled = !write || !data.loaded;
        whileOffline.forEach((field) => field.disabled = data.online);
        [heal, kill, feed].forEach((made) => made.hidden = !data.online);
        if (data.values) {
            const { values } = data;
            health.value = Math.round(values.health * 10) / 10;
            food.value = values.food;
            saturation.value = Math.round(values.saturation * 10) / 10;
            canFly.box.checked = values.canFly;
            level.value = values.level;
            progress.value = values.progress;
            total.textContent = `${values.xpTotal.toLocaleString()} experience in total`;
            gameMode.value = values.gameMode;
            position.forEach((field, index) => field.value = Math.round((values.position[index] ?? 0) * 100) / 100);
            dimension.value = values.dimension;
            spawn.textContent = values.spawn || "The world spawn";
            effects.textContent = data.effects.map((effect) => `${effect.name} ${effect.level} (${effect.seconds < 0 ? "infinite" : formatDuration(effect.seconds)})`).join(", ") || "None";
            clearEffects.disabled = data.effects.length === 0;
        }
        history.textContent = [data.online ? "online now" : data.lastSeen && `last seen ${formatDate(data.lastSeen)}`, data.firstSeen && `first seen ${formatDate(data.firstSeen)}`,
            data.sessions > 0 && plural(data.sessions, "visit", "visits"), data.address && `last address ${data.address}`].filter(Boolean).join(", ") || "Nothing known yet";
        inventory.list.set(data.inventory ?? []);
        enderChest.list.set(data.enderChest ?? []);
        inventory.showButtons();
        enderChest.showButtons();
        showStatistics();
        advancements.set(data.advancements);
        pages.setTitle(4, `Advancements (${data.advancements.length})`);
        if (write) {
            saveButton.querySelector("span").textContent = data.online ? "Apply" : "Save";
            saveButton.disabled = !data.loaded;
        }
    };
    const load = async () => {
        if (write && data?.online !== false) {
            mode.textContent = "Loading...";
        }
        try {
            data = await context.get("players/data", { name, uuid });
        } catch (error) {
            mode.textContent = error.message;
            return;
        }
        show();
    };
    const save = async () => {
        const values = {
            level: level.valueAsNumber || 0, progress: progress.valueAsNumber || 0, gameMode: Number(gameMode.value), x: position[0].valueAsNumber || 0, y: position[1].valueAsNumber || 0, z: position[2].valueAsNumber || 0,
            dimension: dimension.value, health: health.valueAsNumber || 0, food: food.valueAsNumber || 0, saturation: saturation.valueAsNumber || 0, canFly: canFly.box.checked,
        };
        await context.post("players/data", { name, uuid, values });
        await load();
        return false;
    };

    const pages = tabs([
        { title: "Player", content: h("div", { class: "scroll" }, fields) },
        { title: "Inventory", content: inventory.content },
        { title: "Ender Chest", content: enderChest.content },
        { title: "Statistics", content: h("div", { class: "fill" }, row(statSearch), statistics.element) },
        { title: "Advancements", content: h("div", { class: "fill" }, advancements.element) },
    ]);
    const shown = dialog({
        title: `Player Data: ${name}`, icon: "accounts", className: "large",
        content: h("div", { class: "fill" }, h("div", { class: "player-head" }, image(`/api/heads/${encodeURIComponent(uuid)}?size=${64 * scale}`, 64, "head"), h("div", {}, h("h2", {}, name), status, mode)), pages),
        buttons: [{ text: "Refresh", action: async () => { await load(); return false; } }, write && { text: "Save", primary: true, disabled: true, action: save }, { text: "Close" }].filter(Boolean),
    });
    const saveButton = shown.buttons[1];
    load();
}
