// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { attempt, button, checkBox, comboBox, dialog, form, formatDate, h, hint, List, radio, row, spinBox, textArea } from "/js/ui.js";

const actions = [["restart", "Restart the server"], ["stop", "Stop the server"], ["start", "Start the server"], ["backup", "Back up the server"], ["command", "Run console commands"]];

/// 1 is Monday
function dayName(day) {
    return new Date(2024, 0, day).toLocaleDateString(undefined, { weekday: "short" });
}

/// Returns the edited task
async function askTask(task, proxy) {
    const action = comboBox(actions, task.action, { onchange: () => update() });
    const commands = textArea(task.commands ?? "", { rows: 5, placeholder: "One command per line, e.g.\nsay Remember to vote!\nweather clear" });
    const daily = radio("At", "when", task.repeat !== "interval", { onchange: () => update() });
    const time = h("input", { type: "time", value: task.time });
    const days = [1, 2, 3, 4, 5, 6, 7].map((day) => checkBox(dayName(day), task.days.includes(day)));
    const interval = radio("Every", "when", task.repeat === "interval", { onchange: () => update() });
    const hours = task.intervalMinutes % 60 === 0;
    const amount = spinBox(hours ? task.intervalMinutes / 60 : task.intervalMinutes, 1, 1000);
    const unit = comboBox([[1, "minutes"], [60, "hours"]], hours ? 60 : 1);
    const warn = spinBox(task.warnMinutes, 0, 60, { title: "Players are told how long they have left, counting down until the server goes down. 0 announces nothing." });
    const enabled = checkBox("Enabled", task.enabled);
    const commandsRow = h("div", { class: "stacked" }, "Commands:", commands);
    const warnRow = row(h("span", {}, "Announce it"), warn, h("span", {}, "minutes before, in the chat"));
    const update = () => {
        commandsRow.hidden = action.value !== "command";
        warnRow.hidden = proxy || (action.value !== "restart" && action.value !== "stop");
        // a stopped server has no interval to count; starting it needs a time
        interval.box.disabled = action.value === "start";
        if (action.value === "start") {
            daily.box.checked = true;
        }
        time.disabled = !daily.box.checked;
        days.forEach((day) => day.box.disabled = !daily.box.checked);
        amount.disabled = unit.disabled = daily.box.checked;
    };
    update();
    return dialog({
        title: "Scheduled Task", icon: "custom-commands", className: "medium",
        content: form(["Do:", action], commandsRow, ["When:", h("div", {}, row(daily, time, h("span", {}, "on"), days), row(interval, amount, unit, h("span", {}, "while the server runs")))], warnRow, enabled),
        buttons: [{
            text: "OK", primary: true, action: () => ({
                id: task.id, action: action.value, commands: commands.value.trim(), repeat: daily.box.checked ? "daily" : "interval", time: time.value || "04:00",
                days: days.flatMap((day, index) => day.box.checked ? [index + 1] : []), intervalMinutes: (amount.valueAsNumber || 1) * Number(unit.value), warnMinutes: warn.valueAsNumber || 0, enabled: enabled.box.checked,
            }),
        }, { text: "Cancel" }],
    }).done;
}

export const schedulePage = {
    id: "schedule",
    title: "Schedule",
    icon: "custom-commands",
    create(context) {
        const write = session.canWrite;
        const change = async (work, title = "Scheduled Task") => {
            await attempt(work, title);
            await read();
            list.renew();
        };
        const list = new List({
            columns: [
                { title: "Task", content: (task) => h("span", { class: "with-icon" }, h("input", { type: "checkbox", checked: task.enabled, disabled: !write, "aria-label": "Enabled", onchange: (event) => change(() => context.post("schedule/set", { task: { ...task, enabled: event.target.checked } })) }), task.what) },
                { title: "When", text: (task) => task.when }, { title: "Next time", text: (task) => !task.enabled ? "Turned off" : task.next ? formatDate(task.next) : "When the server runs" }],
            key: (task) => task.id, empty: "Nothing is planned.", onSelect: () => showButtons(), onOpen: write ? () => edit() : null,
        });
        const proxy = () => Boolean(context.server?.proxy);
        const add = async () => {
            const task = await askTask({ id: "", action: "restart", repeat: "daily", time: "04:00", days: [1, 2, 3, 4, 5, 6, 7], intervalMinutes: 60, warnMinutes: 5, enabled: true }, proxy());
            if (task) {
                await change(() => context.post("schedule/set", { task }));
            }
        };
        const edit = async () => {
            const [old] = list.selected();
            const task = await askTask(old, proxy());
            if (task) {
                await change(() => context.post("schedule/set", { task }));
            }
        };
        const editButton = button("Edit...", { onclick: edit });
        const removeButton = button("Remove", { onclick: () => change(() => context.post("schedule/remove", { id: list.selected()[0].id })) });
        const runButton = button("Run Now", { title: "Do it right away, without announcing it", onclick: () => change(() => context.post("schedule/run", { id: list.selected()[0].id }), "Run Task") });
        const showButtons = () => editButton.disabled = removeButton.disabled = runButton.disabled = list.selected().length === 0;
        const read = context.every(5000, async () => list.set((await context.get("schedule")).tasks));
        showButtons();
        return {
            element: h("div", { class: "fill" }, hint(`Tasks run while ${session.app} is open. Restarts and stops can be announced to the players in the chat first.`),
                h("div", { class: "with-buttons" }, list.element, write && h("div", { class: "side-buttons" }, button("Add...", { onclick: add }), editButton, removeButton, h("div", { class: "side-line" }), runButton))),
        };
    },
};
