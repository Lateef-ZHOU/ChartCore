#pragma once
#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <functional>
#include <limits>

// ============================================================
// AxisMapping.h —— 绘图库提供的抽象轴：线性与非线性两种映射。
//
// 映射描述「下标 → 坐标」，帧与图的维度只认映射，不看物理含义。
// 线性映射由起点、步长、点数确定；非线性映射由逐点坐标表确定，表由 constexpr 函数生成、
// 映射内部静态持有。非线性表只要求有限且单调（非降或非增，允许相等）。
//
// 禁止前置声明：类型先定义后使用，概念写在定义之后。
// ============================================================

namespace MappingDetail
{
[[nodiscard]] constexpr bool finite(double value) noexcept
{ return value >= std::numeric_limits<double>::lowest() && value <= std::numeric_limits<double>::max(); }
[[nodiscard]] constexpr double abs(const double value) noexcept { return value < 0.0 ? -value : value; }

// 逐点有限且单调：要么整条非降，要么整条非增；相等允许。
template<std::size_t N>
[[nodiscard]] constexpr bool monotonic(const std::array<double, N> &values) noexcept
{
    if (N < 2) return false;
    bool nonDecreasing = true;
    bool nonIncreasing = true;
    for (std::size_t i = 1; i < N; ++i)
    {
        if (!finite(values[i - 1]) || !finite(values[i])) return false;
        nonDecreasing = nonDecreasing && values[i] >= values[i - 1];
        nonIncreasing = nonIncreasing && values[i] <= values[i - 1];
    }
    return nonDecreasing || nonIncreasing;
}

// 分数下标在相邻点间线性插值；越界取端点，非有限输入返回 NaN。
template<class Mapping>
[[nodiscard]] constexpr double interpolate(const double index) noexcept
{
    if (!finite(index)) return std::numeric_limits<double>::quiet_NaN();
    const auto last = static_cast<std::size_t>(Mapping::count);
    const double clamped = std::clamp(index, 0.0, static_cast<double>(last));
    const auto low = static_cast<std::size_t>(clamped);
    const auto high = std::min(low + 1, last);
    const double fraction = clamped - static_cast<double>(low);
    const double lower = Mapping::at(low);
    const double upper = Mapping::at(high);
    return lower + (upper - lower) * fraction;
}

// 坐标表反查：域外按首尾距离取端点，域内按单调方向二分并返回分数下标。
template<std::size_t N>
[[nodiscard]] constexpr double indexAtEdges(const std::array<double, N> &edges, const double coordinate) noexcept
{
    if (!finite(coordinate)) return std::numeric_limits<double>::quiet_NaN();
    const double first = edges.front(), last = edges.back();
    const double low = std::min(first, last), high = std::max(first, last);
    if (coordinate < low || coordinate > high)
        return MappingDetail::abs(coordinate - first) <= MappingDetail::abs(coordinate - last) ? 0.0 : static_cast<double>(N - 1);
    const bool ascending = first <= last;
    const auto it = ascending ? std::lower_bound(edges.begin(), edges.end(), coordinate)
                              : std::lower_bound(edges.begin(), edges.end(), coordinate, std::greater<double>{});
    const auto highIndex = static_cast<std::size_t>(it - edges.begin());
    if (*it == coordinate) return static_cast<double>(highIndex);
    const auto lowIndex = highIndex - 1;
    const double lower = edges[lowIndex], upper = edges[highIndex];
    return lowIndex + (coordinate - lower) / (upper - lower);
}
} // namespace MappingDetail

// 映射的公共接口：坐标轴种类 uniform、点数 count、覆盖终点 stop、整数坐标 at、分数下标插值 interpolate；
// 非线性映射还须带逐点边界 edges。
template<class T>
concept MappingLike = requires(std::size_t index, double fraction) {
    { T::uniform } -> std::convertible_to<bool>;
    { T::count } -> std::convertible_to<int>;
    { T::stop } -> std::convertible_to<double>;
    { T::at(index) } -> std::same_as<double>;
    { T::interpolate(fraction) } -> std::same_as<double>;
} && (T::uniform || requires { T::edges; });

// 单调映射额外支持坐标到分数下标的反查；非单调 TableMapping 不提供该能力。
template<class T>
concept MonotonicMappingLike = MappingLike<T> && requires(double coordinate) {
    { T::indexAt(coordinate) } -> std::same_as<double>;
};

// 线性映射：起点、步长、点数是静态模板值。步长是权威值——用覆盖终点反推步长要做除法，
// 既有舍入也说不清末点边界归谁；覆盖终点由乘加导出，是末点的右边界（不含在点内）。
template<double Start, double Step, int Count>
struct LinearMapping
{
    static_assert(Count > 0, "点数须为正");
    static_assert(MappingDetail::finite(Start) && MappingDetail::finite(Step),
                  "轴起点与步长须有限");
    static constexpr bool uniform = true;
    static constexpr double start = Start;
    static constexpr double step = Step;
    static constexpr int count = Count;

    static constexpr double stop = Start + Step * static_cast<double>(Count);
    static_assert(MappingDetail::finite(stop), "轴的覆盖终点须有限");

    [[nodiscard]] static constexpr double at(std::size_t index) noexcept
    { return Start + Step * static_cast<double>(index); }
    [[nodiscard]] static constexpr double interpolate(const double index) noexcept
    { return MappingDetail::interpolate<LinearMapping>(index); }
    [[nodiscard]] static constexpr double indexAt(const double coordinate) noexcept
    {
        if (!MappingDetail::finite(coordinate)) return std::numeric_limits<double>::quiet_NaN();
        const double magnitude = std::max({1.0, MappingDetail::abs(Start), MappingDetail::abs(stop)});
        if (MappingDetail::abs(Step) <= std::numeric_limits<double>::epsilon() * magnitude) return 0.0;
        return std::clamp((coordinate - Start) / Step, 0.0, static_cast<double>(Count));
    }
};

// 非线性映射：逐点坐标由模板实参的 constexpr 函数在编译期生成，映射自己静态持有
// std::array<double, N>（N = 点数 + 1，末项是覆盖终点）；坐标不进类型名，大表也不会撑爆 QML 元类型签名。
template<auto Edges>
struct NonLinearMapping
{
    static constexpr bool uniform = false;
    static constexpr auto edges = Edges();
    static_assert(edges.size() > 1, "非线性映射至少需要首点坐标和覆盖终点");
    static_assert(MappingDetail::monotonic(edges), "非线性映射的坐标须有限且单调（递增或递减）");
    static constexpr int count = static_cast<int>(edges.size()) - 1;
    static constexpr double stop = edges.back();

    [[nodiscard]] static constexpr double at(std::size_t index) noexcept { return edges[index]; }
    [[nodiscard]] static constexpr double interpolate(const double index) noexcept
    { return MappingDetail::interpolate<NonLinearMapping>(index); }
    [[nodiscard]] static constexpr double indexAt(const double coordinate) noexcept
    { return MappingDetail::indexAtEdges(edges, coordinate); }
};

// 非单调表映射：逐点值任意，供风速等「值映射」使用；轴仍用 NonLinearMapping 保证单调。
template<auto Table>
struct TableMapping
{
    static constexpr bool uniform = false;
    static constexpr auto edges = Table();
    static_assert(edges.size() > 1, "表映射至少需要两个点");
    static constexpr int count = static_cast<int>(edges.size()) - 1;
    static constexpr double stop = edges.back();

    [[nodiscard]] static constexpr double at(std::size_t index) noexcept { return edges[index]; }
    [[nodiscard]] static constexpr double interpolate(const double index) noexcept
    { return MappingDetail::interpolate<TableMapping>(index); }
};

