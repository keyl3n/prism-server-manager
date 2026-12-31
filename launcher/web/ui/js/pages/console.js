// SPDX-License-Identifier: GPL-3.0-only

import { session } from "/js/api.js";
import { attempt, button, h, lineEdit, row } from "/js/ui.js";
import { CrashBanner } from "/js/crashbanner.js";
import { LogView } from "/js/textview.js";

export const consolePage = {
    id: "console",
    title: "Console",
    icon: "log",
    create(context) {
        const log = new LogView({
            extra: session.canWrite ? [button("Clear", { title: "Clear the log", onclick: () => attempt(() => context.post("console/clear")).then(ask) })] : [],
        });
        let epoch = 0;
        let next = -1;
        const read = async () => {
            const answer = await context.get("console", { epoch, since: next });
            if (answer.clear) {
                log.clear();
            }
            if (answer.skipped) {
                log.add([[0, "[...]"]]);
            }
            log.add(answer.lines);
            epoch = answer.epoch;
            next = answer.next;
        };
        const ask = context.every(1000, read);

        // --- the command line ---
        let known = { commands: [], arguments: [], history: [] };
        let place = 0;
        let draft = "";
        const load = async () => {
            if (session.canWrite) {
                known = await context.get("console/commands");
                place = known.history.length;
            }
        };
        const suggestions = h("div", { class: "suggestions", hidden: true });
        const input = lineEdit("", { class: "console-input", placeholder: "Type a command and press Enter", "aria-label": "Command" });
        let candidates = [];
        let candidate = -1;
        const hideSuggestions = () => {
            candidates = [];
            candidate = -1;
            suggestions.hidden = true;
        };
        const accept = (word) => {
            input.value = input.value.replace(/[^\s]*$/, "") + word;
        };
        const complete = (backwards) => {
            if (candidates.length === 0) {
                const typed = input.value.match(/[^\s]*$/)[0];
                const first = !/\s/.test(input.value.trimStart());
                const wanted = typed.replace(/^\//, "").toLowerCase();
                const words = first ? known.commands : known.arguments;
                candidates = [...new Set(words)].filter((word) => word.replace(/^\//, "").toLowerCase().startsWith(wanted)).slice(0, 50);
                if (candidates.length === 0) {
                    return;
                }
                suggestions.replaceChildren(...candidates.map((word) => h("button", { type: "button", tabIndex: -1, onclick: () => { accept(word); hideSuggestions(); input.focus(); } }, word)));
                suggestions.hidden = candidates.length < 2;
                candidate = -1;
            }
            candidate = (candidate + (backwards ? -1 : 1) + candidates.length) % candidates.length;
            accept(candidates[candidate]);
            [...suggestions.children].forEach((element, index) => element.classList.toggle("selected", index === candidate));
            suggestions.children[candidate].scrollIntoView({ block: "nearest" });
            if (candidates.length === 1) {
                input.value += " ";
                hideSuggestions();
            }
        };
        const send = async () => {
            const command = input.value.trim();
            if (!command) {
                return;
            }
            input.value = "";
            hideSuggestions();
            if (await attempt(() => context.post("console", { command })) === undefined) {
                input.value = command;
                return;
            }
            known.history = [...known.history.filter((old) => old !== command), command];
            place = known.history.length;
            log.toBottom();
            ask();
        };
        input.addEventListener("input", hideSuggestions);
        input.addEventListener("keydown", (event) => {
            if (event.key === "Enter") {
                send();
            } else if (event.key === "Tab" && input.value.trim()) {
                event.preventDefault();
                complete(event.shiftKey);
            } else if (event.key === "Escape") {
                hideSuggestions();
            } else if (event.key === "ArrowUp" || event.key === "ArrowDown") {
                event.preventDefault();
                hideSuggestions();
                if (place === known.history.length) {
                    draft = input.value;
                }
                place = Math.max(0, Math.min(known.history.length, place + (event.key === "ArrowUp" ? -1 : 1)));
                input.value = known.history[place] ?? draft;
                input.setSelectionRange(input.value.length, input.value.length);
            }
        });
        const enter = button("Send", { onclick: send });
        const line = session.canWrite && h("div", { class: "console-line" }, suggestions, row(input, enter));

        const crash = new CrashBanner(context, "console");
        const showCrash = async () => crash.set((await context.get("overview")).crash);
        let crashed = false;

        let state = "";
        return {
            element: h("div", { class: "fill console" }, crash.element, log.tools, log.view, line, log.finder),
            update(server) {
                input.disabled = enter.disabled = server.state !== "running" && server.state !== "starting";
                if (server.state !== state && server.state === "running") {
                    attempt(load);
                }
                if (!state) {
                    attempt(load);
                }
                if (!server.crashed) {
                    crash.set(null);
                } else if (!crashed || server.state !== state) {
                    attempt(showCrash);
                }
                crashed = server.crashed;
                state = server.state;
            },
        };
    },
};
