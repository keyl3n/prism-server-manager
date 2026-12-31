// SPDX-License-Identifier: GPL-3.0-only

import { button, copyText, formatBytes, formatDuration, groupBox, h, icon, plural, replace } from "/js/ui.js";
import { session } from "/js/api.js";
import { CrashBanner } from "/js/crashbanner.js";
import { Sparkline } from "/js/sparkline.js";

class StatTile {
    constructor(title, format) {
        this.value = h("div", { class: "stat-value" }, "–");
        this.detail = h("div", { class: "hint" });
        this.note = h("div", { class: "stat-note" });
        this.line = new Sparkline(format);
        this.element = h("div", { class: "stat-tile" }, h("div", { class: "stat-title" }, title), this.value, this.detail, this.line.element, this.note);
    }
    set(value, detail, note = null) {
        this.value.textContent = value;
        this.detail.textContent = detail;
        replace(this.note, note);
    }
}

const number = (value, digits) => value.toLocaleString(undefined, { maximumFractionDigits: digits, minimumFractionDigits: digits });
const newest = (points) => points.length > 0 ? points.at(-1)[1] : null;

export const overviewPage = {
    id: "overview",
    title: "Overview",
    icon: "status-good",
    create(context) {
        const status = h("div", { class: "overview-status" });
        const software = h("div", { class: "hint" });
        const crash = new CrashBanner(context, "overview");
        const cpu = new StatTile("CPU", (value) => number(value, 1) + " %");
        const memory = new StatTile("Memory", formatBytes);
        const tps = new StatTile("Ticks per second", (value) => number(value, 1) + " TPS");
        const minutes = h("div", { class: "hint" });

        // how players get on the server
        const local = h("span", { class: "selectable" });
        const copyLocal = button("Copy", { title: "Copy the address players in your network connect to", onclick: () => copyText(localAddress) });
        const internet = h("span", { class: "selectable" }, "Not looked up yet");
        const copyInternet = button("Copy", { title: "Copy the address players on the internet connect to", disabled: true, onclick: () => copyText(publicAddress) });
        const result = h("div");
        const port = h("div", { class: "hint" });
        let localAddress = "";
        let publicAddress = "";
        let publicIp = "";
        const lookUp = button("Look Up", {
            title: "Ask ipify.org for the public address of the internet connection", onclick: async () => {
                lookUp.disabled = true;
                internet.textContent = "Looking up...";
                try {
                    const answer = await context.post("public-address");
                    publicIp = answer.ip;
                    publicAddress = internet.textContent = answer.address;
                    copyInternet.disabled = false;
                } catch (error) {
                    internet.textContent = `Couldn't look it up: ${error.message}`;
                }
                lookUp.disabled = false;
                showTest();
            },
        });
        const test = button("Test", {
            title: "Ask mcsrvstat.us to connect to the server from the internet, to see whether players can reach it", disabled: true, onclick: async () => {
                test.disabled = true;
                result.textContent = "Testing...";
                try {
                    const { online } = await context.post("test", { ip: publicIp });
                    result.textContent = online ? "✔ Players can reach the server from the internet."
                        : "✘ The server can't be reached from the internet. Check the port forwarding in your router and the firewall. (mcsrvstat.us may take a minute to notice changes.)";
                } catch (error) {
                    result.textContent = `Couldn't test the server: ${error.message}`;
                }
                showTest();
            },
        });
        const showTest = () => test.disabled = !publicIp || context.server?.state !== "running";

        const show = (data) => {
            const server = context.server;
            const running = server?.state === "running";
            const parts = [data.stateText];
            if (running) {
                parts.push(data.maxPlayers > 0 ? `${data.players} of ${data.maxPlayers} players online` : plural(data.players, "player online", "players online"));
            }
            if (data.uptime >= 0) {
                parts.push(`up ${formatDuration(data.uptime)}`);
            }
            status.textContent = parts.join(" · ");
            software.textContent = data.software;
            minutes.textContent = `The last ${data.window / 60} minutes. Hover over a graph to see its values.`;
            const empty = server?.running ? "Measuring..." : "Not running";

            const load = newest(data.cpu);
            cpu.set(load === null ? "–" : number(load, load < 10 ? 1 : 0) + " %", `of all ${plural(data.cores, "core", "cores")}`);
            cpu.line.set(data.cpu, 100, data.window, empty);
            const used = newest(data.memory);
            const highest = Math.max(data.maxHeap * 1.25, ...data.memory.map(([, value]) => value * 1.1));
            memory.set(used === null ? "–" : formatBytes(used), data.maxHeap > 0 ? `Java may use up to ${formatBytes(data.maxHeap)} for the server` : "");
            memory.line.set(data.memory, highest, data.window, empty);
            const speed = newest(data.tps);
            if (!data.tpsCommand || data.tpsUnsupported) {
                tps.set("–", data.tpsCommand ? `The server doesn't know the command "${data.tpsCommand}".` : `${server?.typeName ?? "It"} doesn't report it.`);
                tps.line.set([], 20, data.window, "Not available");
            } else {
                const late = speed !== null && speed < data.targetTps * 0.9;
                tps.set(speed === null ? "–" : number(speed, 1), speed === null ? "Asked every 20 seconds while this page is open"
                    : data.mspt >= 0 ? `${number(data.mspt, 1)} ms per tick` : `of ${number(data.targetTps, 0)} per second`,
                late && [icon("status-yellow"), " The server can't keep up and is lagging."]);
                tps.line.set(data.tps, Math.max(data.targetTps, ...data.tps.map(([, value]) => value)), data.window, running ? "Measuring..." : "Not running");
            }

            const [first, ...others] = data.addresses;
            localAddress = first ?? "";
            local.textContent = first ? first + (others.length > 0 ? `  (also ${others.join(", ")})` : "") : "No network connection found";
            copyLocal.disabled = !first;
            port.textContent = `Players outside your network need ${data.udp ? "UDP" : "TCP"} port ${data.port} forwarded to the computer of the server in your router. The firewall of the computer also has to let them through.`
                + (data.bind ? ` The server only listens on ${data.bind} (server-ip in the server properties).` : "");
            crash.set(data.crash);
        };

        context.every(2000, async () => show(await context.get("overview")));
        const element = h("div", { class: "overview scroll" }, status, software, crash.element, h("div", { class: "tiles" }, cpu.element, memory.element, tps.element), minutes,
            groupBox("Connecting", h("div", { class: "connecting" }, h("span", {}, "On your network:"), local, h("div", {}, copyLocal),
                h("span", {}, "Over the internet:"), internet, h("div", {}, session.canWrite && [lookUp, copyInternet, test])), result, port));
        return { element, update: showTest };
    },
};
