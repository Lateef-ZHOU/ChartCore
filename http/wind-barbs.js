import * as THREE from "./vendor/three.module.js";
import { TimePlot } from "./time-plot.js";

// The WASM result stores height, east, north and up for each layer.
export const profileFields = 4;
const historyMs = 24 * 60 * 60 * 1000;
const emptySpanSeconds = 20;
const glyphSpacing = 32;
const halfStem = 10;
const halfFeatherSpeed = 2;
const maxSpeed = 24;
const maxVerticesPerBarb = (1 + maxSpeed / (2 * halfFeatherSpeed)) * 2;
const timeOptions = { hour: "2-digit", minute: "2-digit", second: "2-digit", hourCycle: "h23" };
const clock = new Intl.DateTimeFormat("zh-CN", timeOptions);
const millisecondClock = new Intl.DateTimeFormat("zh-CN", { ...timeOptions, fractionalSecondDigits: 3 });
const calendarClock = new Intl.DateTimeFormat("zh-CN", {
    month: "2-digit", day: "2-digit", hour: "2-digit", minute: "2-digit", hourCycle: "h23",
});

function writeBarb(segment, x, y, east, north, speed) {
    if (speed < halfFeatherSpeed / 2) {
        const r = 2.5;
        segment(x - r, y, x, y + r);
        segment(x, y + r, x + r, y);
        segment(x + r, y, x, y - r);
        segment(x, y - r, x - r, y);
        return;
    }

    // Pixel axes increase to the right and up. The stem points into the wind.
    const dx = -east / speed;
    const dy = -north / speed;
    segment(x - dx * halfStem, y - dy * halfStem, x + dx * halfStem, y + dy * halfStem);
    const halfFeathers = Math.round(Math.min(speed, maxSpeed) / halfFeatherSpeed);
    for (let feather = 0; feather < Math.ceil(halfFeathers / 2); ++feather) {
        const position = halfStem - feather * 3;
        const length = 2 * feather + 1 === halfFeathers ? 4.2 : 8.4;
        const rootX = x + dx * position;
        const rootY = y + dy * position;
        segment(rootX, rootY, rootX + dy * length + dx * 3, rootY - dx * length + dy * 3);
    }
}

export class WindBarbPlot extends TimePlot {
    constructor(element, status, resetButton) {
        super(element, null, "高度 (m)");
        this.status = status;
        this.resetButton = resetButton;
        this.columns = [];
        this.emptyTimeMs = Date.now();
        this.view = this.fullView();
        this.formatTime = (seconds, decimals) => {
            const labels = this.view.width >= 7200 ? calendarClock : (decimals ? millisecondClock : clock);
            return labels.format(seconds * 1000);
        };

        this.listen();
        resetButton.addEventListener("click", () => this.reset());
        this.resizeObserver = new ResizeObserver(() => this.resize());
        this.resizeObserver.observe(element);
    }

    fullView() {
        const end = this.columns.at(-1)?.timeMs ?? this.emptyTimeMs;
        const first = this.columns[0]?.timeMs ?? end;
        const span = (end - first) / 1000 || emptySpanSeconds;
        let top = 1;
        for (const { layers } of this.columns) top = Math.max(top, layers.at(-profileFields));
        // A little room for glyphs centered on the first and last samples.
        return { x: end / 1000 - span * 1.025, width: span * 1.05, y: -top * 0.025, height: top * 1.05 };
    }

    append(timeMs, layers) {
        this.columns.push({ timeMs, layers });
        const cutoff = timeMs - historyMs;
        let expired = 0;
        while (this.columns[expired].timeMs < cutoff) ++expired;
        if (expired) this.columns.splice(0, expired);
        if (this.following) this.view = this.fullView();
        this.status.textContent = `${this.columns.length} 列 · ${clock.format(timeMs)}`;
        this.resetButton.disabled = false;
        this.requestDraw();
    }

    resize() {
        const { clientWidth: width, clientHeight: height } = this.viewport;
        if (!width || !height) return;
        if (!this.renderer) {
            this.geometry = new THREE.BufferGeometry();
            this.scene = new THREE.Scene();
            const glyphs = new THREE.LineSegments(this.geometry, new THREE.LineBasicMaterial({ color: "#8fddd1" }));
            glyphs.frustumCulled = false;
            this.scene.add(glyphs);
            this.camera = new THREE.OrthographicCamera(0, width, height, 0, 0.1, 10);
            this.camera.position.z = 1;
            this.renderer = new THREE.WebGLRenderer({ antialias: true, powerPreference: "high-performance" });
            this.renderer.setClearColor("#131920");
            this.viewport.appendChild(this.renderer.domElement);
        }
        const vertices = (Math.floor(width / glyphSpacing) + 1) * (Math.floor(height / glyphSpacing) + 1)
            * maxVerticesPerBarb;
        if (!this.positions || this.positions.count < vertices) {
            this.geometry.dispose();
            this.positions = new THREE.BufferAttribute(new Float32Array(vertices * 3), 3);
            this.positions.setUsage(THREE.DynamicDrawUsage);
            this.geometry.setAttribute("position", this.positions);
        }
        const ratio = Math.min(devicePixelRatio, 2);
        this.renderer.setPixelRatio(ratio);
        this.renderer.setSize(width, height, false);
        this.camera.right = width;
        this.camera.top = height;
        this.camera.updateProjectionMatrix();
        this.resizeAxes(ratio);
        this.requestDraw();
    }

    requestDraw() {
        if (!this.renderer || this.frame || !this.viewport.clientWidth) return;
        this.frame = requestAnimationFrame(() => {
            this.frame = 0;
            if (this.viewport.clientWidth) this.draw();
        });
    }

    draw() {
        const { clientWidth: width, clientHeight: height } = this.viewport;
        const view = this.view;
        let count = 0;
        function segment(x1, y1, x2, y2) {
            positions.setXYZ(count++, x1, y1, 0);
            positions.setXYZ(count++, x2, y2, 0);
        }
        const positions = this.positions;
        let nextX = 0;
        for (const { timeMs, layers } of this.columns) {
            const x = (timeMs / 1000 - view.x) * width / view.width;
            if (x > width) break;
            if (x < nextX) continue;
            nextX = x + glyphSpacing;
            let nextY = 0;
            for (let i = 0; i < layers.length; i += profileFields) {
                const y = (layers[i] - view.y) * height / view.height;
                if (y > height) break;
                if (!(y >= nextY)) continue;
                nextY = y + glyphSpacing;
                const east = layers[i + 1], north = layers[i + 2];
                const speed = Math.hypot(east, north);
                if (Number.isFinite(speed)) writeBarb(segment, x, y, east, north, speed);
            }
        }
        if (count) {
            positions.clearUpdateRanges();
            positions.addUpdateRange(0, count * 3);
            positions.needsUpdate = true;
        }
        this.geometry.setDrawRange(0, count);
        this.renderer.render(this.scene, this.camera);
        this.drawAxes(this.columns.length !== 0);
    }
}
