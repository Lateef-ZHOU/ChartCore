#pragma once
#include <QVariantMap>
#include <optional>
#include <vector>
#include "AxisMapping.h"

// 转交创建期的静态斜距坐标，每个可见门对应一项。
struct StaticRangeEdges
{
    std::vector<double> values;
};
Q_DECLARE_METATYPE(StaticRangeEdges)

// 绘图按递增轴定位与抽稀；映射本身允许单调递减，但图页只收递增轴。
template<class T>
concept IncreasingAxis = MappingLike<T>
    && (LinearMappingLike<T> || T::count == 1 || T{}.at(1) > T{}.at(0));

// 型号交入尺寸与数据范围；公共绘图默认值不属于设备族能力。
struct DAQChartSpecification
{
    // ── 绘图显示范围里**与型号无关**的几条：绘图默认值 ────────
    // 风羽图按列数保留历史。名义列距只用于空图和单列的横轴。
    static constexpr int kPlt2dCnrMin = -25;
    static constexpr int kPlt2dCnrMax = 25;
    static constexpr int kBarbCapacity = 4753;
    static constexpr double kBarbColumnSec = 20.0;


    // 小规格表交 QML 装配。静态网格的行是斜距（m），列是频率（MHz）。
    // lastGateEnd 传实际斜距，写入规格时按可见门使用的原点换算。
    template<class Range, class Frequency> requires IncreasingAxis<Range> && IncreasingAxis<Frequency>
    static QVariantMap make(int windMin, int windMax, double powerMax, int rangeMask = 0,
                            std::optional<double> lastGateEnd = std::nullopt)
    {
        static_assert(LinearMappingLike<Frequency>, "绘图列轴暂只支持均匀频率");
        if (rangeMask < 0) return {};
        const auto mask = static_cast<std::size_t>(rangeMask);
        if (mask >= Range::count) return {};

        const Range axis{};
        const auto rows = Range::count - mask;
        const double first = axis.at(mask);
        const double origin = mask == 0 ? 0.0 : first; // 遮蔽后，第一个可见门当图上的 0 m
        QVariantMap result{{"rows", static_cast<int>(rows)}, {"columns", static_cast<int>(Frequency::count)},
                {"freqStart", Frequency::start}, {"freqStep", Frequency::step},
                {"windMin", windMin}, {"windMax", windMax}, {"powerMax", powerMax},
                {"cnrMin", kPlt2dCnrMin}, {"cnrMax", kPlt2dCnrMax},
                {"barbCapacity", kBarbCapacity}, {"barbColumn", kBarbColumnSec},
                {"rangeMask", rangeMask}};
        const double rangeStart = first - origin;
        result.insert("rangeStart", rangeStart);
        result.insert("rangeStop", axis.at(Range::count - 1) - origin);
        if (lastGateEnd)
            result.insert("lastGateEnd", *lastGateEnd - origin);
        if constexpr (LinearMappingLike<Range>)
        {
            result.insert("gateSpacing", Range::step);
            if (!lastGateEnd)
                result.insert("lastGateEnd", rangeStart + static_cast<double>(rows) * Range::step);
        }
        else
        {
            std::vector<double> edges;
            edges.reserve(rows);
            for (auto i = mask; i < Range::count; ++i) edges.push_back(Range::edges[i] - origin);
            result.insert("rangeEdges", QVariant::fromValue(StaticRangeEdges{std::move(edges)}));
        }
        return result;
    }

};
