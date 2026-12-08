#pragma once
#include "SurfaceState.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

// 绘制层的数值入口。行主序：行 = 距离门，列 = 频点。行列数和坐标都来自创建配置。
// 短帧（含空帧）补零，长帧只取前 rows*columns 项，绝不续用上一帧的尾部（用户定）。
inline std::optional<PreparedSurface> prepareSurface(std::span<const double> values, const std::shared_ptr<const SurfaceGrid> &axes,
                                                     double low, double high, std::span<const double> tail = {})
{
    if (!axes || axes->rows < 2 || axes->columns < 2
        || !axes->hasValidAxes() || !std::isfinite(low) || !std::isfinite(high) || high < low)
        return std::nullopt;
    const qsizetype count = axes->pointCount();
    const auto valueAt = [&](qsizetype i) {
        const auto index = static_cast<std::size_t>(i);
        if (index < values.size()) return values[index];
        const auto offset = index - values.size();
        return offset < tail.size() ? tail[offset] : 0.0;
    };
    const bool automatic = low == high;
    if (automatic) {
        low = high = valueAt(0);
        for (qsizetype i = 0; i < count; ++i) {
            const double value = valueAt(i);
            if (!std::isfinite(value)) return std::nullopt;
            low = std::min(low, value);
            high = std::max(high, value);
        }
        // 常量帧仍是一张平面；用零作另一端，全零帧采用 [0,1]，避免坐标与归一化退化。
        if (low == high) {
            low = std::min(0.0, low);
            high = std::max(0.0, high);
            if (low == high) high = 1;
        }
    }
    const double span = high - low;
    if (!std::isfinite(span) || span <= 0) return std::nullopt;
    PreparedSurface result{.heights = {}, .axes = axes,
        .zMin = low, .zMax = high};
    result.heights.resize(count);
    for (qsizetype i = 0; i < count; ++i) {
        double value = valueAt(i);
        if (!automatic) {
            if (!std::isfinite(value)) return std::nullopt;
            value = std::clamp(value, low, high);
        }
        result.heights[i] = static_cast<float>((value - low) / span);
    }
    return result;
}
