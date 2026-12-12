function assets(names) {
    return Object.fromEntries(names.map((name) => ["/" + name, new URL(name, import.meta.url)]));
}

export const trendFiles = assets(["trend.css", "trend.js", "vendor/echarts.common.min.js"]);
export const spectrumFiles = assets([
    "radial-profile.js", "spectrum.js", "time-plot.js", "wind-barbs.js", "wind-mesh.js",
    "vendor/echarts.common.min.js", "vendor/three.module.js", "vendor/three.core.js", "vendor/OrbitControls.js",
]);
