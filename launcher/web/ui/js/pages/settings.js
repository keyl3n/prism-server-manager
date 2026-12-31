// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { attempt, button, checkableGroup, checkBox, form, groupBox, h, hint, lineEdit, replace, row, SaveBar, spinBox, tabs, textArea } from "/js/ui.js";

/// Name and value pairs
class Variables {
    constructor(changed) {
        this.changed = changed;
        this.rows = [];
        this.list = h("div", { class: "pairs" });
        this.element = h("div", {}, this.list, row(button("Add", { onclick: () => { this.add("", "").focus(); changed(); } })));
    }
    add(name, value) {
        const nameField = lineEdit(name, { placeholder: "Name", "aria-label": "Name" });
        const valueField = lineEdit(value, { placeholder: "Value", "aria-label": "Value" });
        const entry = { nameField, valueField };
        const element = h("div", { class: "row pair" }, nameField, valueField, button("Remove", {
            onclick: () => {
                this.rows = this.rows.filter((other) => other !== entry);
                element.remove();
                this.changed();
            },
        }));
        this.rows.push(entry);
        this.list.append(element);
        return nameField;
    }
    set(values) {
        this.rows = [];
        replace(this.list);
        Object.entries(values).forEach(([name, value]) => this.add(name, value));
    }
    get() {
        return Object.fromEntries(this.rows.map((entry) => [entry.nameField.value.trim(), entry.valueField.value]).filter(([name]) => name));
    }
}

export const settingsPage = {
    id: "settings",
    title: "Settings",
    icon: "instance-settings",
    create(context) {
        const write = session.canWrite;
        const body = h("div", { class: "fill" });
        const changed = () => bar.set(true);
        body.addEventListener("input", changed);
        body.addEventListener("change", changed);
        let chosen = 0;
        let fields = {};
        let groups = {};

        const show = ({ values, overrides, events, java, defaultStop, memory }) => {
            fields = {};
            groups = {};
            const bool = (id, label) => {
                const element = checkBox(label, values[id]);
                fields[id] = () => element.box.checked;
                return element;
            };
            const number = (id, min, max, title = "") => {
                const element = spinBox(values[id], min, max, { title });
                fields[id] = () => Number.isNaN(element.valueAsNumber) ? values[id] : element.valueAsNumber;
                return element;
            };
            const line = (id, properties = {}) => {
                const element = lineEdit(values[id], properties);
                fields[id] = () => element.value;
                return element;
            };
            /// A group that follows the settings of the manager as long as it is off. make() makes the fields in it.
            const inGroup = (id, title, make) => {
                const before = new Set(Object.keys(fields));
                const element = checkableGroup(title, overrides[id], make());
                groups[id] = { box: element.box, fields: Object.keys(fields).filter((field) => !before.has(field)) };
                return element;
            };

            const general = h("div", { class: "scroll" },
                groupBox("Server", form("ServerArgs" in values && ["Server arguments:", line("ServerArgs", { title: "Arguments passed to the server after the JAR, e.g. \"nogui\"." })],
                    ["Stop command:", line("StopCommand", { title: "Console command used to shut the server down gracefully.", placeholder: defaultStop })], bool("StartWithManager", `Start this server when ${session.app} starts`))),
                inGroup("OverrideServerBehaviour", "Override behaviour", () => form(bool("AutoRestart", "Restart the server automatically when it crashes"), ["Restart delay:", row(number("AutoRestartDelay", 0, 3600), h("span", {}, "seconds"))],
                    ["Stop timeout:", row(number("StopTimeout", 0, 3600, "How long to wait for the server to save and shut down before it is killed."), h("span", {}, "seconds")), "0 waits forever."])),
                inGroup("OverrideConsole", "Override console settings", () => form(bool("ShowConsole", "Show the console window when the server starts"), bool("AutoCloseConsole", "Close the console window when the server stops"),
                    bool("ShowConsoleOnError", "Show the console window when the server crashes"), hint("These are about the window on the computer the manager runs on."))));
            const pages = [{ title: "General", content: general }];

            if (java) {
                pages.push({
                    title: "Java", content: h("div", { class: "scroll" },
                        session.isAdmin && inGroup("OverrideJavaLocation", "Java Installation", () => form(["Java Executable:", line("JavaPath"), "A path on the computer the manager runs on."], bool("IgnoreJavaCompatibility", "Skip Java compatibility checks"))),
                        inGroup("OverrideMemory", "Memory", () => form(["Minimum Memory Usage:", row(number("MinMemAlloc", 8, 1048576, "The amount of memory Minecraft is started with."), h("span", {}, "MiB (-Xms)"))],
                            ["Maximum Memory Usage:", row(number("MaxMemAlloc", 8, 1048576, "The maximum amount of memory Minecraft is allowed to use."), h("span", {}, "MiB (-Xmx)")), memory > 0 && `The computer has ${memory.toLocaleString()} MiB.`],
                            ["PermGen Size:", row(number("PermGen", 4, 4096, "The amount of memory available to store loaded Java classes."), h("span", {}, "MiB (-XX:PermSize)")), "Only for Java 7 and older."],
                            bool("LowMemWarning", "Warn when there is not enough free memory"))),
                        session.isAdmin && inGroup("OverrideJavaArgs", "Java Arguments", () => {
                            const element = textArea(values.JvmArgs, { rows: 5, "aria-label": "Java Arguments" });
                            fields.JvmArgs = () => element.value;
                            return element;
                        }),
                        !session.isAdmin && write && hint("The Java installation, its arguments and custom commands can run programs on the computer, so only admins can change them.")),
                });
            }
            if (session.isAdmin) {
                pages.push({
                    title: "Custom Commands", content: h("div", { class: "scroll" }, inGroup("OverrideCommands", "Override Global Settings", () => [
                        form(["Pre-launch Command:", line("PreLaunchCommand")], ["Wrapper Command:", line("WrapperCommand")], ["Post-exit Command:", line("PostExitCommand")]),
                        hint("Pre-launch command runs before the server launches and post-exit command runs after it exits. Wrapper command allows launching using an extra wrapper program. They get the variables $INST_NAME, $INST_ID, $INST_DIR, $INST_MC_DIR, $INST_JAVA and $INST_JAVA_ARGS."),
                    ])),
                }, {
                    title: "Environment Variables", content: h("div", { class: "scroll" }, inGroup("OverrideEnv", "Override Global Settings", () => {
                        const variables = new Variables(changed);
                        variables.set(values.Env);
                        fields.Env = () => variables.get();
                        return variables.element;
                    })),
                });
            }

            const result = h("span", { class: "hint" });
            pages.push({
                title: "Notifications", content: h("div", { class: "scroll" }, inGroup("OverrideNotifications", "Override notifications", () => {
                    const columns = [["NotifyDesktop", "Desktop"], ["NotifyDiscord", "Discord"]];
                    const boxes = Object.fromEntries(columns.map(([id, title]) => {
                        const known = new Set(values[id].split(",").map((event) => event.trim()));
                        return [id, events.map((event) => h("input", { type: "checkbox", checked: known.has(event.id), "aria-label": `${event.label}: ${title}` }))];
                    }));
                    columns.forEach(([id]) => fields[id] = () => events.filter((_, index) => boxes[id][index].checked).map((event) => event.id).join(","));
                    const webhook = line("DiscordWebhook", { placeholder: "https://discord.com/api/webhooks/..." });
                    const test = button("Send Test Message", {
                        onclick: async () => {
                            result.textContent = "Sending...";
                            try {
                                await context.post("settings/test-webhook", { webhook: webhook.value });
                                result.textContent = "The message was sent. Look into the channel.";
                            } catch (error) {
                                result.textContent = error.message;
                            }
                        },
                    });
                    return [
                        h("table", { class: "events" }, h("thead", {}, h("tr", {}, h("th", {}, "Tell me when"), h("th", {}, "Desktop"), h("th", {}, "Discord"))),
                            h("tbody", {}, events.map((event, index) => h("tr", {}, h("td", {}, event.label), columns.map(([id]) => h("td", { class: "center" }, boxes[id][index])))))),
                        row(h("span", {}, "A server stays below"), number("NotifyTpsBelow", 1, 19, "Servers aim for 20 ticks per second."), h("span", {}, "TPS for a minute")),
                        form(["Discord webhook:", row(webhook, write && test)]), result,
                        hint("On Discord, open the settings of a channel, then Integrations > Webhooks > New Webhook, and copy its URL."),
                    ];
                })),
            });
            pages.forEach((page) => page.content = h("fieldset", { class: "bare fill", disabled: !write }, page.content));
            const element = tabs(pages, Math.min(chosen, pages.length - 1));
            element.addEventListener("click", () => chosen = element.current);
            replace(body, element);
        };
        const load = async () => {
            show(await context.get("settings"));
            bar.set(false);
        };
        const bar = new SaveBar({
            hidden: !write, revert: load, save: async () => {
                const overrides = Object.fromEntries(Object.entries(groups).map(([id, group]) => [id, group.box.checked]));
                const off = new Set(Object.values(groups).filter((group) => !group.box.checked).flatMap((group) => group.fields));
                const values = Object.fromEntries(Object.entries(fields).filter(([id]) => !off.has(id)).map(([id, value]) => [id, value()]));
                await context.post("settings", { values, overrides });
                await load();
            },
        });
        attempt(load);
        return {
            element: h("div", { class: "fill" }, hint("Groups that are turned off use the settings of the manager."), body, bar.element),
            hasChanges: () => bar.changed,
            save: () => bar.save(),
        };
    },
};
