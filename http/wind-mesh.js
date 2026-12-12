import * as THREE from "./vendor/three.module.js";
import { TimePlot } from "./time-plot.js";

const vertexShader = `
    in float windSpeed;
    uniform vec4 view;
    out float speed;

    void main() {
        speed = abs(windSpeed);
        vec2 unitPosition = (position.xy - view.xy) * view.zw;
        gl_Position = vec4(unitPosition * 2.0 - 1.0, 0.0, 1.0);
    }
`;

const fragmentShader = `
    in float speed;
    out vec4 outputColor;

    void main() {
        float level = clamp(speed / 24.0, 0.0, 1.0) * 5.0;
        vec3 paleBlue = vec3(0.098, 0.145, 0.235);
        vec3 blue = vec3(0.141, 0.341, 0.604);
        vec3 cyan = vec3(0.094, 0.663, 0.737);
        vec3 green = vec3(0.345, 0.804, 0.475);
        vec3 yellow = vec3(0.949, 0.839, 0.357);
        vec3 red = vec3(0.882, 0.353, 0.263);
        vec3 color;
        if (level < 1.0) color = mix(paleBlue, blue, level);
        else if (level < 2.0) color = mix(blue, cyan, level - 1.0);
        else if (level < 3.0) color = mix(cyan, green, level - 2.0);
        else if (level < 4.0) color = mix(green, yellow, level - 3.0);
        else color = mix(yellow, red, level - 4.0);
        outputColor = vec4(color, 1.0);
    }
`;

export class WindMesh extends TimePlot {
    constructor(element, ranges, capacity, sourceColumn, interval, formatTime) {
        super(element, formatTime, "斜距 (m)");
        this.ranges = ranges;
        this.rows = ranges.length;
        this.capacity = capacity;
        this.interval = interval;
        this.times = new Float64Array(capacity);
        this.oldest = 0;
        this.count = sourceColumn ? capacity : 0;
        this.latest = this.count - 1;

        const vertexCount = capacity * this.rows;
        this.positions = new THREE.BufferAttribute(new Float32Array(vertexCount * 3), 3);
        this.positions.setUsage(THREE.DynamicDrawUsage);
        this.speeds = new THREE.BufferAttribute(new Float32Array(vertexCount), 1);
        this.speeds.setUsage(THREE.DynamicDrawUsage);
        for (let column = 0; column < capacity; ++column) {
            const time = column * interval;
            this.times[column] = time;
            for (let gate = 0; gate < this.rows; ++gate)
                this.positions.setXYZ(column * this.rows + gate, time, ranges[gate], 0);
            if (sourceColumn) this.speeds.array.set(sourceColumn, column * this.rows);
        }

        this.geometry = new THREE.BufferGeometry();
        this.geometry.setAttribute("position", this.positions);
        this.geometry.setAttribute("windSpeed", this.speeds);
        this.stripSize = (this.rows - 1) * 6;
        const indexCount = capacity * this.stripSize;
        const indices = new Uint32Array(indexCount * 2);
        // A second copy lets the active strips span the ring wrap in one draw call.
        // The strip joining the newest column to the oldest stays outside the draw range.
        for (let column = 0; column < capacity; ++column) {
            const left = column * this.rows;
            const right = ((column + 1) % capacity) * this.rows;
            for (let gate = 0; gate < this.rows - 1; ++gate) {
                const a = left + gate;
                const b = right + gate;
                indices.set([a, b, a + 1, b, b + 1, a + 1], column * this.stripSize + gate * 6);
            }
        }
        indices.copyWithin(indexCount, 0, indexCount);
        this.geometry.setIndex(new THREE.BufferAttribute(indices, 1));
        this.geometry.setDrawRange(0, Math.max(0, this.count - 1) * this.stripSize);

        this.uniformView = new THREE.Vector4();
        const material = new THREE.ShaderMaterial({
            glslVersion: THREE.GLSL3,
            vertexShader,
            fragmentShader,
            uniforms: { view: { value: this.uniformView } },
            depthTest: false,
            depthWrite: false,
        });
        const mesh = new THREE.Mesh(this.geometry, material);
        mesh.frustumCulled = false;
        this.scene = new THREE.Scene();
        this.scene.add(mesh);
        this.camera = new THREE.Camera();
        this.renderer = new THREE.WebGLRenderer({ antialias: false, powerPreference: "high-performance" });
        this.renderer.setClearColor("#131920");
        this.viewport.appendChild(this.renderer.domElement);
        const gl = this.renderer.getContext();
        const debug = gl.getExtension("WEBGL_debug_renderer_info");
        this.adapter = debug ? gl.getParameter(debug.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER);

        this.view = this.fullView();
        this.listen();
        this.resizeObserver = new ResizeObserver(() => this.resize());
        this.resizeObserver.observe(this.element);
        this.resize();
    }

    fullView() {
        const latest = this.count ? this.times[this.latest] : 0;
        const start = this.count > 1 ? this.times[this.oldest] : latest - this.interval;
        return {
            x: start,
            width: latest - start,
            y: this.ranges[0],
            height: this.ranges.at(-1) - this.ranges[0],
        };
    }

    append(sourceColumn, time) {
        if (sourceColumn.length !== this.rows || !Number.isFinite(time)
            || (this.count && !(time > this.times[this.latest])))
            throw new Error("Unexpected radial wind column or timestamp");
        const column = (this.latest + 1) % this.capacity;
        if (this.count === this.capacity) this.oldest = (this.oldest + 1) % this.capacity;
        else ++this.count;
        this.latest = column;
        this.times[column] = time;
        const start = column * this.rows;
        for (let gate = 0; gate < this.rows; ++gate)
            this.positions.setX(start + gate, time);
        this.speeds.array.set(sourceColumn, start);
        this.positions.addUpdateRange(start * 3, this.rows * 3);
        this.speeds.addUpdateRange(start, this.rows);
        this.positions.needsUpdate = true;
        this.speeds.needsUpdate = true;
        this.geometry.setDrawRange(this.oldest * this.stripSize, (this.count - 1) * this.stripSize);
        if (this.following) this.view = this.fullView();
        this.requestDraw();
    }

    resize() {
        const pixelRatio = Math.min(devicePixelRatio, 2);
        this.renderer.setPixelRatio(pixelRatio);
        this.renderer.setSize(Math.max(1, this.viewport.clientWidth), Math.max(1, this.viewport.clientHeight), false);
        this.resizeAxes(pixelRatio);
        this.requestDraw();
    }

    requestDraw() {
        if (this.frame) return;
        this.frame = requestAnimationFrame(() => {
            this.frame = 0;
            const { x, width, y, height } = this.view;
            this.uniformView.set(x, y, 1 / width, 1 / height);
            this.renderer.render(this.scene, this.camera);
            this.drawAxes();
        });
    }
}
