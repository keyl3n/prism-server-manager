// SPDX-License-Identifier: GPL-3.0-only
// What the main window shows: the servers and running jobs. Asked for every other second.

import { ApiError, get, post } from "/js/api.js";
import { attempt, dialog, h, image, message, plural, scale, toast } from "/js/ui.js";

export const state = { servers: [], groups: [], jobs: [], running: 0, mayAddServers: false, mayDeleteServers: false, connected: true, loaded: false };

const listeners = new Set();
let timer;
let active = false;
let hurry = 0;

export function subscribe(listener) {
    listeners.add(listener);
    if (state.loaded) {
        listener(state);
    }
    return () => listeners.delete(listener);
}

export function findServer(id) {
    return state.servers.find((server) => server.id === id);
}

export async function refresh() {
    clearTimeout(timer);
    try {
        Object.assign(state, await get("state"), { connected: true, loaded: true });
    } catch (error) {
        if (!(error instanceof ApiError) || error.status === 401) {
            return;
        }
        state.connected = false;
    }
    for (const listener of [...listeners]) {
        listener(state);
    }
    schedule();
}

function schedule() {
    clearTimeout(timer);
    if (active) {
        // nobody looks at hidden tabs, but the title should stay up to date
        timer = setTimeout(refresh, hurry > 0 ? 500 : document.hidden ? 15000 : 2000);
    }
}

document.addEventListener("visibilitychange", () => active && !document.hidden && refresh());

export function startPolling() {
    active = true;
    return refresh();
}

export function stopPolling() {
    active = false;
    clearTimeout(timer);
    listeners.clear();
    state.loaded = false;
}

/**
 * Shows the progress of a job until it is done, like the progress dialogs of the app do. Returns the job if it worked.
 *
 * The answer is what the manager sent when it was started. The dialog can be closed, the job goes on without it.
 */
export async function followJob(answer, { quiet = false } = {}) {
    if (!answer?.job) {
        return answer;
    }
    const status = h("div", { class: "job-status" }, "Starting...");
    const details = h("div", { class: "hint" });
    const bar = h("progress", { max: 1 });
    let aborting = false;
    const shown = dialog({
        title: "Please wait...", className: "small", closable: false, content: h("div", { class: "job" }, status, bar, details),
        buttons: [{
            text: "Abort", disabled: true, action: async () => {
                aborting = true;
                await post(`jobs/${encodeURIComponent(answer.job)}/abort`);
                return false;
            },
        }, { text: "Hide", result: "hidden" }],
    });
    hurry++;
    let finished;
    const watch = subscribe(() => {
        const job = state.jobs.find((entry) => entry.id === answer.job);
        if (!job) {
            return;
        }
        shown.element.querySelector(".dialog-title span").textContent = job.title;
        status.textContent = job.status || "Working...";
        details.textContent = job.details;
        if (job.total > 0) {
            bar.value = job.progress / job.total;
        } else {
            bar.removeAttribute("value");
        }
        shown.buttons[0].disabled = !job.canAbort || aborting;
        if (job.state !== "running") {
            finished = job;
            shown.close("finished");
        }
    });
    refresh();
    const result = await shown.done;
    watch();
    hurry--;
    if (result === "hidden") {
        toast("It goes on in the background. The status bar tells when it's done.");
        return undefined;
    }
    if (finished.state === "failed") {
        await message(finished.title, finished.error || "It didn't work.");
        return undefined;
    }
    if (finished.state === "aborted") {
        return undefined;
    }
    if (finished.notes.length > 0 && !quiet) {
        await message(finished.title, finished.notes.join("\n"));
    }
    return finished;
}

/// Asks the manager to do something, shows its progress if it takes long, and what went wrong
export async function run(work, title, options) {
    const answer = await attempt(work, title);
    if (answer === undefined) {
        return undefined;
    }
    const result = await followJob(answer, options);
    refresh();
    return result;
}

export function describeJobs() {
    const jobs = state.jobs.filter((job) => job.state === "running");
    if (jobs.length === 0) {
        return "";
    }
    const [job] = jobs;
    const percent = job.total > 0 ? ` (${Math.floor(job.progress / job.total * 100)} %)` : "";
    return job.title + percent + (jobs.length > 1 ? ` and ${plural(jobs.length - 1, "other job", "other jobs")}` : "");
}

export function serverIcon(key, size) {
    return image(`/api/server-icon/${encodeURIComponent(key)}?size=${size * scale}`, size);
}

export function serverAddress(id, page = "") {
    return "#/server/" + encodeURIComponent(id) + (page ? "/" + page : "");
}
