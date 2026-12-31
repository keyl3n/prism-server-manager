// SPDX-License-Identifier: GPL-3.0-only
// Says in plain words why a server crashed or didn't start, like the banner above the console in the app.

import { attempt, button, copyText, dialog, formatDate, h, icon, replace, row, stretch } from "/js/ui.js";

const pageNames = { content: "Show Plugins", console: "Show Console", properties: "Show Properties", settings: "Show Settings", software: "Show Software", worlds: "Show Worlds", players: "Show Players", configs: "Show Configs" };

export class CrashBanner {
    constructor(context, page) {
        this.context = context;
        this.page = page;
        this.shown = "";
        this.element = h("div", { class: "crash-banner", hidden: true });
    }
    set(info) {
        this.element.hidden = !info;
        if (!info || JSON.stringify(info) === this.shown) {
            return;
        }
        this.shown = JSON.stringify(info);
        replace(this.element, row(icon("status-bad", 24), h("b", {}, info.duringStart ? "The server couldn't start" : "The server crashed"), h("span", { class: "hint" }, formatDate(info.time)), stretch(),
            info.report && button("Show Crash Report", { onclick: () => this.showReport() })),
        info.findings.length === 0 && h("p", {}, info.summary || info.reason),
        info.findings.map((finding) => h("div", { class: "finding" }, h("b", {}, finding.title), h("p", {}, finding.explanation), finding.advice && h("p", {}, finding.advice),
            finding.evidence && h("code", {}, finding.evidence),
            pageNames[finding.page] && finding.page !== this.page && h("div", {}, button(pageNames[finding.page], { onclick: () => this.context.open(finding.page) })))));
    }
    async showReport() {
        const report = await attempt(() => this.context.get("crash-report"));
        if (report) {
            dialog({ title: report.name, className: "large", content: h("pre", { class: "text-view" }, report.text), buttons: [{ text: "Copy", action: () => { copyText(report.text); return false; } }, { text: "Close", primary: true }] });
        }
    }
}
