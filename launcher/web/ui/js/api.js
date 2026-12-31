// SPDX-License-Identifier: GPL-3.0-only
// Talks to the manager. Everything throws an ApiError with a message to show if it doesn't work.

export class ApiError extends Error {
    constructor(status, message) {
        super(message);
        this.status = status;
    }
}

const ranks = { "read-only": 0, "write": 1, "admin": 2 };

export const session = {
    user: "",
    role: "read-only",
    csrf: "",
    app: "",
    version: "",
    get canWrite() { return ranks[this.role] >= 1; },
    get isAdmin() { return ranks[this.role] >= 2; },
};

let loggedOut = () => {};
export function onLoggedOut(handler) {
    loggedOut = handler;
}

export function address(path, params = {}) {
    const query = new URLSearchParams();
    for (const [key, value] of Object.entries(params)) {
        if (value !== undefined && value !== null) {
            query.set(key, value);
        }
    }
    const text = query.toString();
    return "/api/" + path + (text ? "?" + text : "");
}

/// The part of an address that belongs to one server
export function serverPath(id, path = "") {
    return "servers/" + encodeURIComponent(id) + (path ? "/" + path : "");
}

async function read(response, isLogin) {
    let answer = {};
    try {
        answer = await response.json();
    } catch {
        // errors of proxies in between are pages for people
    }
    if (response.ok) {
        return answer;
    }
    if (response.status === 401 && !isLogin) {
        loggedOut();
    }
    throw new ApiError(response.status, answer.error || `The manager answered with the error ${response.status}.`);
}

async function send(path, options, params, isLogin = false) {
    let response;
    try {
        response = await fetch(address(path, params), { credentials: "same-origin", cache: "no-store", ...options });
    } catch {
        throw new ApiError(0, "The manager can't be reached. Is it still running?");
    }
    return read(response, isLogin);
}

export function get(path, params) {
    return send(path, {}, params);
}

export function post(path, body = {}) {
    return send(path, {
        method: "POST",
        headers: { "Content-Type": "application/json", "X-CSRF-Token": session.csrf },
        body: JSON.stringify(body),
    });
}

/// Sends a file. The progress goes from 0 to 1.
export function upload(path, file, params, progress = () => {}) {
    const request = new XMLHttpRequest();
    const promise = new Promise((resolve, reject) => {
        request.open("POST", address(path, params));
        request.setRequestHeader("Content-Type", "application/octet-stream");
        request.setRequestHeader("X-CSRF-Token", session.csrf);
        request.upload.onprogress = (event) => event.lengthComputable && progress(event.loaded / event.total);
        request.onload = () => {
            let answer = {};
            try {
                answer = JSON.parse(request.responseText);
            } catch {
                // see above
            }
            if (request.status >= 200 && request.status < 300) {
                resolve(answer);
                return;
            }
            if (request.status === 401) {
                loggedOut();
            }
            reject(new ApiError(request.status, answer.error || `The manager answered with the error ${request.status}.`));
        };
        request.onerror = () => reject(new ApiError(0, "The upload was cut off."));
        request.onabort = () => reject(new ApiError(-1, "The upload was stopped."));
        request.send(file);
    });
    promise.abort = () => request.abort();
    return promise;
}

export async function logIn(username, password) {
    const answer = await send("login", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ username, password }),
    }, {}, true);
    Object.assign(session, answer);
}

export async function resume() {
    Object.assign(session, await send("session", {}, {}, true));
}

export function logOut() {
    return get("logout", { token: session.csrf });
}
