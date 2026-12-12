function tickStep(span, intervals) {
    const target = span / intervals;
    const decade = 10 ** Math.floor(Math.log10(target));
    const normalized = target / decade;
    return (normalized > 5 ? 10 : normalized > 2 ? 5 : normalized > 1 ? 2 : 1) * decade;
}

function ticks(min, span, intervals) {
    const step = tickStep(span, intervals);
    const first = Math.ceil(min / step);
    const last = Math.floor((min + span) / step);
    const decimals = Math.max(0, -Math.floor(Math.log10(step)));
    const result = [];
    for (let i = first; i <= last; ++i) {
        const value = i * step;
        result.push({ value, decimals, fraction: (value - min) / span, label: value.toFixed(decimals) });
    }
    return result;
}

export class TimePlot {
    constructor(element, formatTime, verticalTitle) {
        this.element = element;
        this.viewport = element.querySelector(".viewport");
        this.axes = element.querySelector("canvas.axes");
        this.formatTime = formatTime;
        this.verticalTitle = verticalTitle;
        this.following = true;
        this.frame = 0;
    }

    reset() {
        this.following = true;
        this.view = this.fullView();
        this.requestDraw();
    }

    listen() {
        let lastPointer = null;
        this.viewport.addEventListener("pointerdown", (event) => {
            if (event.button !== 0) return;
            this.viewport.setPointerCapture(event.pointerId);
            lastPointer = { x: event.clientX, y: event.clientY };
        });
        this.viewport.addEventListener("pointermove", (event) => {
            if (!lastPointer) return;
            const { clientWidth, clientHeight } = this.viewport;
            const dx = event.clientX - lastPointer.x;
            const dy = event.clientY - lastPointer.y;
            this.following = false;
            this.view.x -= dx * this.view.width / clientWidth;
            this.view.y += dy * this.view.height / clientHeight;
            lastPointer = { x: event.clientX, y: event.clientY };
            this.requestDraw();
        });
        this.viewport.addEventListener("lostpointercapture", () => { lastPointer = null; });
        this.viewport.addEventListener("wheel", (event) => {
            event.preventDefault();
            const bounds = this.viewport.getBoundingClientRect();
            const x = (event.clientX - bounds.left) / bounds.width;
            const y = 1 - (event.clientY - bounds.top) / bounds.height;
            const scale = Math.exp(0.0018 * Math.max(-500, Math.min(500, event.deltaY)));
            const full = this.fullView();
            const width = Math.min(full.width * 5, Math.max(0.25, this.view.width * scale));
            const height = Math.min(full.height * 5, Math.max(6, this.view.height * scale));
            this.following = false;
            this.view.x += x * (this.view.width - width);
            this.view.y += y * (this.view.height - height);
            this.view.width = width;
            this.view.height = height;
            this.requestDraw();
        }, { passive: false });
    }

    resizeAxes(pixelRatio) {
        this.axes.width = Math.round(this.element.clientWidth * pixelRatio);
        this.axes.height = Math.round(this.element.clientHeight * pixelRatio);
        this.axes.getContext("2d").setTransform(pixelRatio, 0, 0, pixelRatio, 0, 0);
    }

    drawAxes(showTicks = true) {
        const ctx = this.axes.getContext("2d");
        const { offsetLeft: left, offsetTop: top, clientWidth: width, clientHeight: height } = this.viewport;
        const { x, width: spanX, y, height: spanY } = this.view;
        const canvasWidth = this.element.clientWidth;
        ctx.clearRect(0, 0, canvasWidth, this.element.clientHeight);
        ctx.strokeStyle = "rgba(199,215,231,0.22)";
        ctx.fillStyle = "#c1ccd8";
        ctx.font = "12px Microsoft YaHei UI, sans-serif";
        ctx.lineWidth = 1;
        ctx.textAlign = "center";
        ctx.textBaseline = "top";
        ctx.beginPath();
        const timeTicks = showTicks ? ticks(x, spanX, Math.max(2, Math.floor(width / 85))) : [];
        for (const tick of timeTicks) {
            const pixel = left + tick.fraction * width;
            ctx.moveTo(pixel, top);
            ctx.lineTo(pixel, top + height + 4);
            const label = this.formatTime ? this.formatTime(tick.value, tick.decimals) : tick.label;
            const margin = this.formatTime ? ctx.measureText(label).width / 2 + 2 : 0;
            const labelX = Math.max(margin, Math.min(pixel, canvasWidth - margin));
            ctx.fillText(label, labelX, top + height + 7);
        }
        ctx.fillText(this.formatTime ? "帧时刻" : "回放时间 (s)", left + width / 2, top + height + 29);
        ctx.textAlign = "right";
        ctx.textBaseline = "middle";
        const heightTicks = showTicks ? ticks(y, spanY, Math.max(2, Math.floor(height / 75))) : [];
        for (const tick of heightTicks) {
            const pixel = top + (1 - tick.fraction) * height;
            ctx.moveTo(left - 4, pixel);
            ctx.lineTo(left + width, pixel);
            ctx.fillText(tick.label, left - 6, pixel);
        }
        ctx.stroke();
        ctx.strokeStyle = "#687686";
        ctx.strokeRect(left, top, width, height);
        ctx.save();
        ctx.translate(15, top + height / 2);
        ctx.rotate(-Math.PI / 2);
        ctx.textAlign = "center";
        ctx.fillText(this.verticalTitle, 0, 0);
        ctx.restore();
    }
}
