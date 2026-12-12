import * as THREE from "./vendor/three.module.js";
import { OrbitControls } from "./vendor/OrbitControls.js";

const plotSize = new THREE.Vector3(0.95, 1.10, 0.72);

const heightShader = `
    uniform sampler2D heights;
    uniform vec2 powerRange;
    uniform float heightScale;
    ivec2 gridPoint() {
        int columns = textureSize(heights, 0).x;
        return ivec2(gl_VertexID % columns, gl_VertexID / columns);
    }
    float powerFraction(ivec2 point) {
        float power = texelFetch(heights, point, 0).r;
        return (clamp(power, powerRange.x, powerRange.y) - powerRange.x) /
            (powerRange.y - powerRange.x);
    }
    vec4 clipPosition(float fraction) {
        return projectionMatrix * modelViewMatrix *
            vec4(position.xy, (fraction - 0.5) * heightScale, 1.0);
    }
`;

const surfaceVertex = `
    ${heightShader}
    in vec2 inverseSpan;
    out float fraction;
    out vec3 surfaceNormal;
    void main() {
        ivec2 point = gridPoint();
        ivec2 last = textureSize(heights, 0) - 1;
        ivec2 alongFrequency = ivec2(1, 0);
        ivec2 alongRange = ivec2(0, 1);
        float dx = powerFraction(min(point + alongFrequency, last)) -
            powerFraction(max(point - alongFrequency, ivec2(0)));
        float dy = powerFraction(min(point + alongRange, last)) -
            powerFraction(max(point - alongRange, ivec2(0)));
        vec2 slope = vec2(dx, dy) * inverseSpan * heightScale;
        surfaceNormal = normalize(normalMatrix * vec3(-slope, 1.0));
        fraction = powerFraction(point);
        gl_Position = clipPosition(fraction);
    }
`;

const surfaceFragment = `
    uniform sampler2D palette;
    in float fraction;
    in vec3 surfaceNormal;
    out vec4 color;
    void main() {
        float stops = float(textureSize(palette, 0).x);
        vec3 base = texture(palette, vec2((0.5 + fraction * (stops - 1.0)) / stops, 0.5)).rgb;
        vec3 normal = normalize(surfaceNormal) * (gl_FrontFacing ? 1.0 : -1.0);
        float light = max(0.0, dot(normal, normalize(vec3(-0.4, 0.65, 1.0))));
        color = linearToOutputTexel(vec4(base * (0.76 + 0.24 * light), 1.0));
    }
`;

const pickVertex = `
    ${heightShader}
    out vec2 samplePoint;
    void main() {
        ivec2 point = gridPoint();
        samplePoint = vec2(point);
        gl_Position = clipPosition(powerFraction(point));
    }
`;

const pickFragment = `
    uniform sampler2D heights;
    in vec2 samplePoint;
    out vec4 color;
    void main() {
        ivec2 size = textureSize(heights, 0);
        ivec2 point = clamp(ivec2(floor(samplePoint + 0.5)), ivec2(0), size - 1);
        int id = 1 + point.y * size.x + point.x;
        color = vec4(float(id & 255), float((id >> 8) & 255), float(id >> 16), 255.0) / 255.0;
    }
`;

function axisPositions(axis, size) {
    const low = axis[0];
    const span = axis.at(-1) - low;
    return axis.map((value) => ((value - low) / span - 0.5) * size);
}

function gridGeometry(ranges, frequencies) {
    const rows = ranges.length, columns = frequencies.length;
    const x = axisPositions(frequencies, plotSize.x);
    const y = axisPositions(ranges, plotSize.y);
    const positions = new Float32Array(rows * columns * 3);
    const spans = new Float32Array(rows * columns * 2);
    for (let row = 0; row < rows; ++row) {
        const dy = y[Math.min(row + 1, rows - 1)] - y[Math.max(row - 1, 0)];
        for (let column = 0; column < columns; ++column) {
            const index = row * columns + column;
            const dx = x[Math.min(column + 1, columns - 1)] - x[Math.max(column - 1, 0)];
            positions[3 * index] = x[column];
            positions[3 * index + 1] = y[row];
            spans[2 * index] = 1 / dx;
            spans[2 * index + 1] = 1 / dy;
        }
    }
    const indices = new Uint32Array((rows - 1) * (columns - 1) * 6);
    let next = 0;
    for (let row = 0; row + 1 < rows; ++row) {
        for (let column = 0; column + 1 < columns; ++column) {
            const a = row * columns + column;
            const b = a + 1, c = a + columns, d = c + 1;
            indices[next++] = a;
            indices[next++] = b;
            indices[next++] = c;
            indices[next++] = c;
            indices[next++] = b;
            indices[next++] = d;
        }
    }
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute("position", new THREE.BufferAttribute(positions, 3));
    geometry.setAttribute("inverseSpan", new THREE.BufferAttribute(spans, 2));
    geometry.setIndex(new THREE.BufferAttribute(indices, 1));
    // The shader moves vertices over the entire height of the axes.
    geometry.boundingSphere = new THREE.Sphere(new THREE.Vector3(), plotSize.length() / 2);
    return geometry;
}

function viridis() {
    const colors = new Uint8Array([
        68, 1, 84, 255,       72, 40, 120, 255,    62, 73, 137, 255,
        49, 104, 142, 255,   38, 130, 142, 255,   31, 158, 137, 255,
        53, 183, 121, 255,   110, 206, 88, 255,   181, 222, 43, 255,
        253, 231, 37, 255,
    ]);
    const texture = new THREE.DataTexture(colors, colors.length / 4, 1);
    texture.colorSpace = THREE.SRGBColorSpace;
    texture.minFilter = texture.magFilter = THREE.LinearFilter;
    texture.needsUpdate = true;
    return texture;
}

function automaticRange(values) {
    let low = values[0], high = low;
    for (const value of values) {
        low = Math.min(low, value);
        high = Math.max(high, value);
    }
    if (low === high) {
        low = Math.min(0, low);
        high = Math.max(0, high);
        if (low === high) high = 1;
    }
    return [low, high];
}

function tickStep(low, high) {
    const interval = (high - low) / 5;
    const decade = 10 ** Math.floor(Math.log10(interval));
    const ratio = interval / decade;
    return decade * (ratio <= 1 ? 1 : ratio <= 2 ? 2 : ratio <= 5 ? 5 : 10);
}

function formatTick(value, power) {
    if (power && value !== 0 && (Math.abs(value) >= 1e5 || Math.abs(value) < 0.01))
        return value.toExponential(1).replace(".0e", "e");
    return String(Number(value.toPrecision(5)));
}

export class SpectrumPlot {
    constructor(element, ranges, frequencies, spectra) {
        this.element = element;
        this.ranges = ranges;
        this.frequencies = frequencies;
        this.spectra = spectra;
        this.values = spectra[0];
        this.requestedRange = [0, 0];
        this.renderRequest = 0;
        this.pickRequest = 0;
        this.viewRevision = 0;
        this.pointer = null;

        const geometry = gridGeometry(ranges, frequencies);
        this.heights = new THREE.DataTexture(this.values, frequencies.length, ranges.length,
            THREE.RedFormat, THREE.FloatType);
        this.powerRange = new THREE.Vector2();
        const uniforms = {
            heights: { value: this.heights },
            powerRange: { value: this.powerRange },
            heightScale: { value: plotSize.z },
        };
        this.mesh = new THREE.Mesh(geometry, new THREE.ShaderMaterial({
            glslVersion: THREE.GLSL3,
            vertexShader: surfaceVertex,
            fragmentShader: surfaceFragment,
            uniforms: { ...uniforms, palette: { value: viridis() } },
            side: THREE.DoubleSide,
            toneMapped: false,
        }));
        this.scene = new THREE.Scene();
        this.scene.add(this.mesh);
        const box = new THREE.EdgesGeometry(new THREE.BoxGeometry(...plotSize.toArray()));
        this.scene.add(new THREE.LineSegments(box, new THREE.LineBasicMaterial({ color: 0x41505d })));

        this.renderer = new THREE.WebGLRenderer({ antialias: true, powerPreference: "high-performance" });
        this.renderer.setClearColor(0x171d23);
        const canvas = this.renderer.domElement;
        canvas.className = "spectrum-canvas";
        this.axes = document.createElement("canvas");
        this.axes.className = "axes";
        this.axes.setAttribute("aria-hidden", "true");
        this.tip = document.createElement("div");
        this.tip.className = "spectrum-tip";
        this.tip.hidden = true;
        element.append(canvas, this.axes, this.tip);
        this.viewport = new THREE.Vector2();
        this.drawingBuffer = new THREE.Vector2();

        this.camera = new THREE.PerspectiveCamera(45, 1, 0.01, 80);
        this.camera.up.set(0, 0, 1);
        this.camera.position.set(1.48, -1.85, 1.12);
        this.controls = new OrbitControls(this.camera, canvas);
        this.controls.enablePan = false;
        this.controls.minDistance = 0.32;
        this.controls.maxDistance = 12;
        this.controls.addEventListener("change", () => this.requestDraw());

        this.pickScene = new THREE.Scene();
        this.pickScene.add(new THREE.Mesh(geometry, new THREE.ShaderMaterial({
            glslVersion: THREE.GLSL3,
            vertexShader: pickVertex,
            fragmentShader: pickFragment,
            uniforms,
            side: THREE.DoubleSide,
            blending: THREE.NoBlending,
            toneMapped: false,
        })));
        this.pickScene.background = new THREE.Color(0);
        this.pickCamera = this.camera.clone();
        this.pickTarget = new THREE.WebGLRenderTarget(1, 1, {
            minFilter: THREE.NearestFilter, magFilter: THREE.NearestFilter,
        });

        const hover = (event) => {
            if (event.buttons) {
                this.clearPointer();
                return;
            }
            this.pointer = { x: event.clientX, y: event.clientY };
            this.requestPick();
        };
        canvas.addEventListener("pointermove", hover);
        canvas.addEventListener("pointerup", hover);
        for (const type of ["pointerdown", "pointerleave", "pointercancel"])
            canvas.addEventListener(type, () => this.clearPointer());
        this.resize();
        new ResizeObserver(() => this.resize()).observe(element);
    }

    refresh(source) {
        this.setSpectrum(this.spectra[source]);
    }

    setSpectrum(values) {
        this.values = values;
        this.updateRange();
        this.heights.image.data = this.values;
        this.heights.needsUpdate = true;
        this.requestDraw();
    }

    setRange(low, high) {
        const from = Math.fround(low), to = Math.fround(high);
        if (!Number.isFinite(from) || !Number.isFinite(to) || high < low ||
            (low !== high && (!(from < to) || !Number.isFinite(Math.fround(to - from)))))
            return false;
        this.requestedRange = [low, high];
        this.updateRange();
        this.requestDraw();
        return true;
    }

    updateRange() {
        const [low, high] = this.requestedRange;
        this.powerRange.set(...(low === high ? automaticRange(this.values) : [low, high]));
    }

    reset() {
        this.controls.reset();
    }

    resize() {
        const width = Math.max(1, this.element.clientWidth);
        const height = Math.max(1, this.element.clientHeight);
        const pixelRatio = Math.min(window.devicePixelRatio, 2);
        if (this.viewport.x === width && this.viewport.y === height &&
            this.renderer.getPixelRatio() === pixelRatio) return;
        this.viewport.set(width, height);
        this.renderer.setPixelRatio(pixelRatio);
        this.renderer.setSize(width, height, false);
        this.renderer.getDrawingBufferSize(this.drawingBuffer);
        this.axes.width = this.drawingBuffer.x;
        this.axes.height = this.drawingBuffer.y;
        this.camera.aspect = width / height;
        this.camera.updateProjectionMatrix();
        this.requestDraw();
    }

    requestDraw() {
        ++this.viewRevision;
        if (this.renderRequest) return;
        this.renderRequest = requestAnimationFrame(() => {
            this.renderRequest = 0;
            this.renderer.render(this.scene, this.camera);
            this.drawAxes();
            this.requestPick();
        });
    }

    drawAxes() {
        const ctx = this.axes.getContext("2d");
        const { x: width, y: height } = this.viewport;
        ctx.setTransform(this.axes.width / width, 0, 0, this.axes.height / height, 0, 0);
        ctx.clearRect(0, 0, width, height);
        ctx.strokeStyle = "#758593";
        ctx.fillStyle = "#c1ccd8";
        ctx.textAlign = "center";
        ctx.textBaseline = "middle";
        const camera = this.camera;
        const project = (point) => {
            const v = point.clone().project(camera);
            return new THREE.Vector2((1 + v.x) * width / 2, (1 - v.y) * height / 2);
        };
        const half = plotSize.clone().multiplyScalar(0.5);
        const sx = Math.sign(camera.position.x) || 1;
        const sy = Math.sign(camera.position.y) || 1;
        const origin = new THREE.Vector3(sx * half.x, sy * half.y, -half.z);
        const bottomCorners = [origin, origin.clone().setX(-origin.x), origin.clone().setY(-origin.y)];
        const [left] = bottomCorners.sort((a, b) => project(a).x - project(b).x);
        const center = project(new THREE.Vector3());
        const axes = [
            ["x", this.frequencies[0], this.frequencies.at(-1), "频率 (MHz)", -sx * half.x],
            ["y", this.ranges[0], this.ranges.at(-1), "斜距 (m)", -sy * half.y],
            ["z", this.powerRange.x, this.powerRange.y, "功率值", half.z],
        ];
        for (const [axis, low, high, name, end] of axes) {
            const start = axis === "z" ? left : origin;
            const from = project(start);
            const tip = start.clone();
            tip[axis] = end;
            const to = project(tip);
            const edge = to.clone().sub(from);
            if (edge.lengthSq() < 36 ** 2) continue;
            const midpoint = from.clone().addScaledVector(edge, 0.5);
            const outward = new THREE.Vector2(-edge.y, edge.x).normalize();
            if (outward.dot(midpoint.clone().sub(center)) < 0) outward.negate();
            ctx.font = "11px system-ui";
            const step = tickStep(low, high);
            for (let value = Math.ceil(low / step) * step; value <= high; value += step) {
                const point = start.clone();
                point[axis] = ((value - low) / (high - low) - 0.5) * plotSize[axis];
                const pixel = project(point);
                ctx.beginPath();
                ctx.moveTo(pixel.x, pixel.y);
                ctx.lineTo(pixel.x + outward.x * 4, pixel.y + outward.y * 4);
                ctx.stroke();
                ctx.fillText(formatTick(value, axis === "z"),
                    pixel.x + outward.x * 15, pixel.y + outward.y * 15);
            }
            ctx.font = "13px system-ui";
            ctx.fillText(name, midpoint.x + outward.x * 49, midpoint.y + outward.y * 49);
        }
    }

    clearPointer() {
        this.pointer = null;
        this.tip.hidden = true;
    }

    requestPick() {
        if (!this.pointer || this.pickRequest) return;
        this.pickRequest = requestAnimationFrame(() => this.pick());
    }

    async pick() {
        const pointer = this.pointer;
        const revision = this.viewRevision;
        try {
            if (!pointer || this.renderRequest) return;
            const rect = this.renderer.domElement.getBoundingClientRect();
            const x = pointer.x - rect.left, y = pointer.y - rect.top;
            if (x < 0 || y < 0 || x >= rect.width || y >= rect.height) {
                this.clearPointer();
                return;
            }
            const { x: width, y: height } = this.drawingBuffer;
            this.pickCamera.copy(this.camera);
            this.pickCamera.setViewOffset(width, height,
                Math.floor(x * width / rect.width), Math.floor(y * height / rect.height), 1, 1);
            this.renderer.setRenderTarget(this.pickTarget);
            try {
                this.renderer.render(this.pickScene, this.pickCamera);
            } finally {
                this.renderer.setRenderTarget(null);
            }
            const pixel = await this.renderer.readRenderTargetPixelsAsync(this.pickTarget, 0, 0, 1, 1,
                new Uint8Array(4));
            if (pointer !== this.pointer || revision !== this.viewRevision) return;
            const index = (pixel[0] | (pixel[1] << 8) | (pixel[2] << 16)) - 1;
            this.tip.hidden = index < 0;
            if (index < 0) return;
            const column = index % this.frequencies.length;
            const row = Math.floor(index / this.frequencies.length);
            this.tip.textContent = `${this.ranges[row].toFixed(0)} m\n${this.frequencies[column].toFixed(2)} MHz\n${this.values[index].toPrecision(4)}`;
            this.tip.style.left = `${Math.min(x + 12, Math.max(0, rect.width - this.tip.offsetWidth - 4))}px`;
            this.tip.style.top = `${Math.min(y + 12, Math.max(0, rect.height - this.tip.offsetHeight - 4))}px`;
        } catch (error) {
            this.tip.hidden = true;
            console.error(error);
        } finally {
            this.pickRequest = 0;
            if (pointer !== this.pointer || revision !== this.viewRevision) this.requestPick();
        }
    }
}
