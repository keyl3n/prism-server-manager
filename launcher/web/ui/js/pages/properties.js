// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { attempt, button, checkBox, comboBox, form, groupBox, h, hint, lineEdit, message, replace, row, SaveBar, spinBox, tabs, textArea, toast } from "/js/ui.js";

/// Makes the field of a property: { element, value() }
function makeField(property, changed) {
    const title = `${property.key}\n${property.description}`;
    switch (property.kind) {
        case "bool": {
            const element = checkBox("", property.value.trim().toLowerCase() === "true", { title, onchange: changed });
            return { element, value: () => String(element.box.checked) };
        }
        case "int": {
            const element = spinBox(Number.parseInt(property.value, 10) || 0, property.min, property.max, { title, onchange: changed, oninput: changed });
            return { element, value: () => element.value };
        }
        case "enum": {
            if (property.editable) {
                const id = "options-" + property.key;
                const element = lineEdit(property.value, { title, list: id, oninput: changed });
                return { element: h("div", {}, element, h("datalist", { id }, property.options.map((value) => h("option", { value })))), value: () => element.value.trim() };
            }
            const known = property.options.find((option) => option.toLowerCase() === property.value.trim().toLowerCase());
            const options = known === undefined && property.value.trim() ? [...property.options, property.value.trim()] : property.options;
            const element = comboBox(options, known ?? property.value.trim(), { title, onchange: changed });
            return { element, value: () => element.value };
        }
        default: {
            const element = lineEdit(property.value, { title, oninput: changed });
            if (property.kind === "password" && session.canWrite) {
                element.type = "password";
                element.autocomplete = "new-password";
                element.addEventListener("focus", () => element.type = "text");
                element.addEventListener("blur", () => element.type = "password");
            }
            return { element, value: () => element.value };
        }
    }
}

export const propertiesPage = {
    id: "properties",
    title: "Properties",
    icon: "settings",
    create(context) {
        const write = session.canWrite;
        const running = h("div", { class: "notice", hidden: true }, "The server is running. Changes take effect after it is restarted.");
        const settings = h("fieldset", { class: "bare scroll", disabled: !write });
        const text = textArea("", { class: "editor", readOnly: !write, oninput: () => bar.set(true) });
        const body = h("div", { class: "fill" });
        let data = null;
        let fields = [];
        let others = [];
        let pages = null;

        const addOther = (key, value) => {
            const name = lineEdit(key, { "aria-label": "Property", oninput: () => bar.set(true) });
            const content = lineEdit(value, { "aria-label": "Value", oninput: () => bar.set(true) });
            const remove = button("Remove", {
                onclick: () => {
                    others = others.filter((other) => other !== entry);
                    entry.element.remove();
                    bar.set(true);
                },
            });
            const entry = { name, content, element: h("div", { class: "row pair" }, name, content, write && remove) };
            others.push(entry);
            return entry;
        };

        const showForm = () => {
            fields = data.form.map((property) => ({ property, ...makeField(property, () => bar.set(true)) }));
            fields.forEach((field) => field.before = field.value());
            others = [];
            const list = h("div", { class: "pairs" }, data.others.map((other) => addOther(other.key, other.value).element));
            const categories = [...new Set(data.form.map((property) => property.category))];
            replace(settings, categories.map((category) => groupBox(category, form(...fields.filter((field) => field.property.category === category)
                .map((field) => [h("span", { title: `${field.property.key}\n${field.property.description}` }, field.property.name + ":"), field.element])))),
            groupBox("Other properties", data.others.length === 0 && !write && hint("There are none."), list, write && row(button("Add", {
                onclick: () => {
                    const entry = addOther("", "");
                    list.append(entry.element);
                    entry.name.focus();
                    bar.set(true);
                },
            }))));
        };

        const load = async () => {
            data = await context.get("properties");
            text.value = data.text;
            if (!pages) {
                const filePage = { title: "File", content: text };
                pages = data.form ? tabs([{ title: "Settings", content: settings }, filePage], 0, () => {
                    if (bar.changed) {
                        toast("Save or revert your changes first.");
                    }
                    return !bar.changed;
                }) : text;
                replace(body, pages);
            }
            if (data.form) {
                const place = settings.scrollTop;
                showForm();
                settings.scrollTop = place;
            }
            bar.set(false);
        };

        /// Only what was changed, so the rest of the file stays as it is
        const changes = () => {
            const changed = {};
            for (const field of fields) {
                if (field.value() !== field.before && field.value() !== "" || field.property.kind !== "int" && field.value() !== field.before) {
                    changed[field.property.key] = field.value();
                }
            }
            const known = new Set(data.form.map((property) => property.key));
            const now = new Map(others.map((other) => [other.name.value.trim(), other.content.value]).filter(([key]) => key && !known.has(key)));
            for (const { key, value } of data.others) {
                if (!now.has(key)) {
                    changed[key] = null;
                } else if (now.get(key) === value) {
                    now.delete(key);
                }
            }
            return { ...changed, ...Object.fromEntries(now) };
        };

        const bar = new SaveBar({
            hidden: !write, revert: load, save: async () => {
                const asText = !data.form || pages.current === 1;
                const answer = await context.post("properties", { revision: data.revision, ...(asText ? { text: text.value } : { changes: changes() }) });
                await load();
                if (answer.warning) {
                    message("Port in use", answer.warning);
                }
            },
        });
        attempt(load);
        return {
            element: h("div", { class: "fill" }, running, body, bar.element),
            hasChanges: () => bar.changed,
            save: () => bar.save(),
            update: (server) => running.hidden = !server.running,
        };
    },
};
