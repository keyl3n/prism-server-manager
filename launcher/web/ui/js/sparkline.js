// SPDX-License-Identifier: GPL-3.0-only

import { h } from "/js/ui.js";

const space = "http://www.w3.org/2000/svg";

function shape(name, className) {
    const element = document.createElementNS(space, name);
    element.setAttribute("class", className);
    return element;
}

/// A small graph of values over the last minutes. Shows the value under the mouse.
export class Sparkline {
    constructor(format) {
        this.format = format;
        this.points = [];
        this.area = shape("path", "spark-area");
        this.line = shape("path", "spark-line");
        this.cross = shape("line", "spark-cross");
        this.dot = shape("circle", "spark-dot");
        this.dot.setAttribute("r", 4);
        this.svg = shape("svg", "spark");
        this.svg.append(this.area, this.line, this.cross, this.dot);
        this.note = h("div", { class: "spark-empty" });
        this.tip = h("div", { class: "spark-tip", hidden: true });
        this.element = h("div", { class: "spark-box" }, this.svg, this.note, this.tip);
        this.element.addEventListener("pointermove", (event) => {
            this.mouse = event.clientX - this.element.getBoundingClientRect().left;
            this.hover();
        });
        this.element.addEventListener("pointerleave", () => {
            this.mouse = undefined;
            this.hover();
        });
        new ResizeObserver(() => this.draw()).observe(this.element);
        this.hover();
    }

    /// Points are [seconds ago, value], the oldest first
    set(points, maximum, seconds, empty) {
        this.points = points;
        this.maximum = maximum > 0 ? maximum : 1;
        this.seconds = seconds;
        this.note.textContent = points.length < 2 ? empty : "";
        this.draw();
    }

    draw() {
        this.width = this.element.clientWidth;
        this.height = this.element.clientHeight;
        if (!this.width || !this.seconds) {
            return;
        }
        const top = 5;
        this.places = this.points.map(([ago, value]) => [
            this.width - 5 - ago / this.seconds * (this.width - 5),
            top + (this.height - top - 1) * (1 - Math.min(1, Math.max(0, value / this.maximum))),
        ]);
        // a hole shows where nothing was measured
        let path = "";
        let area = "";
        let start = 0;
        const usual = this.points.length > 1 ? (this.points[0][0] - this.points.at(-1)[0]) / (this.points.length - 1) : 1;
        this.places.forEach(([x, y], i) => {
            const gap = i > 0 && this.points[i - 1][0] - this.points[i][0] > Math.max(10, usual * 4);
            if (i === 0 || gap) {
                if (gap) {
                    area += `L${this.places[i - 1][0]},${this.height}L${this.places[start][0]},${this.height}Z`;
                }
                start = i;
                path += `M${x},${y}`;
                area += `M${x},${y}`;
            } else {
                path += `L${x},${y}`;
                area += `L${x},${y}`;
            }
        });
        if (this.places.length > 0) {
            area += `L${this.places.at(-1)[0]},${this.height}L${this.places[start][0]},${this.height}Z`;
        }
        this.line.setAttribute("d", this.points.length > 1 ? path : "");
        this.area.setAttribute("d", this.points.length > 1 ? area : "");
        this.hover();
    }

    hover() {
        const many = this.points.length > 1 && this.places;
        let index = many ? this.points.length - 1 : -1;
        const hovering = many && this.mouse !== undefined;
        if (hovering) {
            index = this.places.reduce((best, [x], i) => Math.abs(x - this.mouse) < Math.abs(this.places[best][0] - this.mouse) ? i : best, 0);
        }
        this.dot.style.display = index < 0 ? "none" : "";
        this.cross.style.display = hovering ? "" : "none";
        this.tip.hidden = !hovering;
        if (index < 0) {
            return;
        }
        const [x, y] = this.places[index];
        this.dot.setAttribute("cx", x);
        this.dot.setAttribute("cy", y);
        if (hovering) {
            for (const [name, value] of [["x1", x], ["x2", x], ["y1", 0], ["y2", this.height]]) {
                this.cross.setAttribute(name, value);
            }
            const [ago, value] = this.points[index];
            this.tip.textContent = `${this.format(value)} · ${ago < 5 ? "now" : ago < 90 ? `${Math.round(ago)} s ago` : `${Math.round(ago / 60)} min ago`}`;
            this.tip.style.left = Math.min(Math.max(0, x - this.tip.offsetWidth / 2), this.width - this.tip.offsetWidth) + "px";
        }
    }
}
