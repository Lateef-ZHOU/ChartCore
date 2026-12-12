import "./vendor/echarts.common.min.js";

const clock = new Intl.DateTimeFormat("zh-CN", {
    hour: "2-digit", minute: "2-digit", second: "2-digit", hourCycle: "h23",
});
const axisNumber = new Intl.NumberFormat("zh-CN", { maximumFractionDigits: 2 });
const axisStyle = {
    type: "value", axisLabel: { color: "#a6b2bf", hideOverlap: true }, axisTick: { show: false },
    axisLine: { show: true, onZero: false, lineStyle: { color: "#596876" } },
    splitLine: { show: true, lineStyle: { color: "#303b45" } },
    nameTextStyle: { color: "#a6b2bf" },
};
function profileOptions(ranges, { wind: [windMin, windMax], cnr: [cnrMin, cnrMax] }) {
    const rangeAxis = {
        ...axisStyle, min: ranges[0], max: ranges.at(-1), splitNumber: 8,
        axisPointer: { label: { formatter: ({ value }) => `${value} m` } },
    };
    const xAxis = {
        ...axisStyle, nameLocation: "middle", nameGap: 32,
        axisLabel: { ...axisStyle.axisLabel, showMinLabel: true, showMaxLabel: true, formatter: axisNumber.format },
    };
    const grid = [
        { left: 78, right: "52%", top: 18, bottom: 58, outerBoundsMode: "none" },
        { left: "52%", right: 24, top: 18, bottom: 58, outerBoundsMode: "none" },
    ];
    return {
        animation: false,
        textStyle: { fontFamily: "Segoe UI, Microsoft YaHei UI, sans-serif" },
        color: ["#70dbcc", "#ffaf83"],
        grid,
        media: [
            { query: { maxWidth: 520 }, option: { grid: [{ left: 61, right: "53%" }, { left: "53%", right: 18 }] } },
            { option: { grid } },
        ],
        xAxis: [
            { ...xAxis, gridIndex: 0, name: "径向风 (m/s)", min: windMin, max: windMax },
            { ...xAxis, gridIndex: 1, name: "CNR (dB)", min: cnrMin, max: cnrMax },
        ],
        yAxis: [
            { ...rangeAxis, gridIndex: 0, name: "斜距 (m)", nameLocation: "middle", nameGap: 45 },
            { ...rangeAxis, gridIndex: 1, axisLabel: { show: false } },
        ],
        axisPointer: { link: [{ yAxisIndex: [0, 1] }] },
        tooltip: {
            className: "chart-tooltip", trigger: "axis", confine: true, transitionDuration: 0,
            backgroundColor: "#0d1724", borderColor: "#27364b", textStyle: { color: "#e8eff7", fontSize: 12 },
            axisPointer: { type: "line", axis: "y", snap: true, lineStyle: { color: "#9aabc0" } },
        },
        series: [{ name: "径向风", unit: "m/s" }, { name: "CNR", unit: "dB" }].map(({ name, unit }, index) => ({
            name, type: "line", xAxisIndex: index, yAxisIndex: index, encode: { x: 0, y: 1, tooltip: [0] },
            showSymbol: false, connectNulls: false, data: [], lineStyle: { width: 1.5 }, emphasis: { disabled: true },
            tooltip: { valueFormatter: (value) => Number.isFinite(value) ? `${value.toFixed(2)} ${unit}` : "—" },
            markLine: { silent: true, symbol: "none", label: { show: false },
                lineStyle: { color: "#596876", type: "solid" }, data: [{ xAxis: 0 }] },
        })),
    };
}

export class RadialProfile {
    constructor(element, ranges, domain) {
        this.element = element;
        this.ranges = ranges;
        this.status = element.querySelector(".radial-frame");
        const plot = element.querySelector(".radial-plot");
        new ResizeObserver(() => {
            if (!plot.clientWidth || !plot.clientHeight) return;
            if (this.chart) {
                this.chart.resize();
            } else {
                this.chart = globalThis.echarts.init(plot, null, { renderer: "canvas", devicePixelRatio: Math.min(devicePixelRatio, 2) });
                this.chart.setOption(profileOptions(ranges, domain));
            }
            this.draw();
        }).observe(plot);
    }

    setFrame(frame) {
        this.frame = frame;
        this.draw();
    }

    draw() {
        if (!this.chart || !this.frame || this.element.hidden) return;
        const { header: { frameSeq, frameTimeMs }, wind, cnr } = this.frame;
        this.chart.setOption({
            series: [wind, cnr].map((values) => ({
                data: Array.from(this.ranges, (range, index) => [Number.isFinite(values[index]) ? values[index] : null, range]),
            })),
        }, { lazyUpdate: true });
        this.status.textContent = `${clock.format(Number(frameTimeMs))} · 帧序 ${frameSeq}`;
    }
}
