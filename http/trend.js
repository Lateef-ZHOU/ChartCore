import "./vendor/echarts.common.min.js";

export const clock = new Intl.DateTimeFormat("zh-CN", { hour: "2-digit", minute: "2-digit", second: "2-digit", hour12: false });
const sampleClock = new Intl.DateTimeFormat("zh-CN", {
    hour: "2-digit", minute: "2-digit", second: "2-digit", fractionalSecondDigits: 3, hour12: false,
});
const axisStyle = {
    axisLabel: { color: "#9aabc0", hideOverlap: true },
    axisTick: { show: false },
    axisLine: { show: true, onZero: false, lineStyle: { color: "#405169" } },
    splitLine: { show: true, lineStyle: { color: "#27364b" } },
};

function samplesFor({ field, wraps }, history, gap) {
    const data = [];
    let previous;
    for (const { time, values } of history) {
        const value = Number.isFinite(values[field]) ? values[field] : null;
        if (value !== null && previous && (time - previous[0] > gap || (wraps && Math.abs(value - previous[1]) >= 180))) {
            // A missing coordinate breaks the path and stays out of the time-axis cursor search.
            data.push([null, null]);
        }
        data.push([time, value]);
        previous = value === null ? undefined : data.at(-1);
    }
    return data;
}

export function createTrend({ plot, series, unit, range, minInterval, gap = 1800, digits = 2 }) {
    const [min, max] = range ?? [];
    const chart = globalThis.echarts.init(plot, null, { renderer: "canvas" });
    const format = (value, precision) => `${value.toFixed(precision)}${unit === "°" ? "" : " "}${unit}`;
    chart.setOption({
        animation: false,
        textStyle: { fontFamily: "Segoe UI, Microsoft YaHei UI, sans-serif" },
        color: series.map(({ color }) => color),
        title: {
            text: "暂无数据", left: "center", top: "middle",
            textStyle: { color: "#9aabc0", fontSize: 12, fontWeight: "normal" },
        },
        grid: { left: 58, right: 14, top: 14, bottom: 25 },
        xAxis: {
            ...axisStyle, type: "time", splitNumber: 5,
            axisLabel: { ...axisStyle.axisLabel, show: false, formatter: (value) => clock.format(value) },
            axisPointer: { label: { formatter: ({ value }) => sampleClock.format(value) } },
        },
        yAxis: {
            ...axisStyle, type: "value", scale: true, splitNumber: 4, min, max, minInterval,
            axisLabel: { ...axisStyle.axisLabel, formatter: (value) => `${Number(value.toFixed(2))} ${unit}` },
        },
        tooltip: {
            className: "chart-tooltip", trigger: "axis", confine: true, transitionDuration: 0,
            backgroundColor: "#0d1724", borderColor: "#27364b", textStyle: { color: "#e8eff7", fontSize: 12 },
            axisPointer: { type: "line", snap: true, lineStyle: { color: "#9aabc0" } },
            valueFormatter: (value) => Number.isFinite(value) ? format(value, digits) : "—",
        },
        series: series.map(({ label }) => ({
            type: "line", name: label, data: [], encode: { x: 0, y: 1, tooltip: [1] },
            showSymbol: false, connectNulls: false, lineStyle: { width: 1.7 }, emphasis: { disabled: true },
        })),
    });
    new ResizeObserver(() => chart.resize()).observe(plot);

    let hoverPoint;
    let refreshHover = false;
    plot.addEventListener("pointermove", ({ clientX, clientY }) => { hoverPoint = [clientX, clientY]; });
    plot.addEventListener("pointerleave", () => { hoverPoint = undefined; });
    chart.on("rendered", () => {
        if (!refreshHover) return;
        refreshHover = false;
        if (!hoverPoint) return;
        // Reevaluate the same screen position on the newly rendered time axis.
        const { left, top } = plot.getBoundingClientRect();
        chart.dispatchAction({ type: "showTip", x: hoverPoint[0] - left, y: hoverPoint[1] - top });
    });

    return (history) => {
        const traces = series.map((trace) => samplesFor(trace, history, gap));
        const latest = history.at(-1)?.time ?? Date.now();
        refreshHover = Boolean(hoverPoint);
        chart.setOption({
            title: { show: !traces.some((data) => data.some(([, value]) => value !== null)) },
            xAxis: { min: Math.min(history[0]?.time ?? latest, latest - 1000), max: latest, axisLabel: { show: history.length > 0 } },
            series: traces.map((data) => ({ data })),
        }, { lazyUpdate: true });
    };
}
