#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>

#include "AxisMapping.h"
#include "Matrix.h"
#include "ObjectPolicy.h"

// ============================================================
// DataArrays.h —— 绘图库提供的抽象数据容器：一维、二维、带墙钟时间的一维。
//
// 维度由映射类型确定。一维、二维数组可定制元素类型；风廓线帧固定使用可缺测的 ENU 风矢量。
// 数组尺寸在类型上固定，帧不占实例空间存规格；一律禁止复制与移动。
// ============================================================

// 一维数组：每个轴点一个元素。
template<MappingLike Axis, class T = double>
class Array1D final : private std::array<T, static_cast<std::size_t>(Axis::count)>
{
    using Base = std::array<T, static_cast<std::size_t>(Axis::count)>;
public:
    using AxisType = Axis;
    constexpr Array1D() noexcept : Base{} {}
    DISABLE_COPY_MOVE(Array1D)

    using Base::operator[];
    using Base::size;
    using Base::begin;
    using Base::end;

    // 数组子对象与原帧共用控制块，最后一份只读引用释放时才销毁原帧。
    [[nodiscard]] static std::shared_ptr<const Base> shareValues(const std::shared_ptr<const Array1D> &frame) noexcept
    { return {frame, frame.get()}; }

    static constexpr Axis axis{};
};

// 二维数组：行轴逐行、列轴逐列，行主序；行视图只从左值借用，不保活原数组。
// 第三类型可携带列方向的附加静态值映射（如频点到风速），容器只保存类型、不解释或实例化它。
template<MappingLike RowAxis, MappingLike ColumnAxis, class Wind = void, class T = double>
class Grid2D final : private std::array<T, static_cast<std::size_t>(RowAxis::count) * static_cast<std::size_t>(ColumnAxis::count)>
{
    using Base = std::array<T, static_cast<std::size_t>(RowAxis::count) * static_cast<std::size_t>(ColumnAxis::count)>;
public:
    using RowAxisType = RowAxis;
    using ColumnAxisType = ColumnAxis;
    using WindType = Wind;
    constexpr Grid2D() noexcept : Base{} {}
    DISABLE_COPY_MOVE(Grid2D)

    using Base::operator[];
    using Base::size;
    using Base::begin;
    using Base::end;

    [[nodiscard]] constexpr std::span<const T> row(const std::size_t index) const & noexcept
    {
        if (index >= static_cast<std::size_t>(RowAxis::count))
            return {};
        return {this->data() + index * static_cast<std::size_t>(ColumnAxis::count),
                static_cast<std::size_t>(ColumnAxis::count)};
    }
    auto row(std::size_t) const && = delete;

    static constexpr RowAxis rowAxis{};
    static constexpr ColumnAxis columnAxis{};
};

// 每个距离点对应一份可缺测的风矢量，高度为距离坐标乘以本帧的缩放系数。
template<MappingLike Range>
class TimedArray1D final : public std::array<std::optional<LinAlg::Vec3>, static_cast<std::size_t>(Range::count)>,
                     public std::chrono::system_clock::time_point
{
    using Winds = std::array<std::optional<LinAlg::Vec3>, static_cast<std::size_t>(Range::count)>;
public:
    using AxisType = Range;
    using TimePoint = std::chrono::system_clock::time_point;
    const double scale;

    constexpr TimedArray1D(TimePoint time, double scaleValue) noexcept
        : Winds{}, TimePoint(time), scale(scaleValue) {}
    DISABLE_COPY_MOVE(TimedArray1D)

    [[nodiscard]] double position(const std::size_t index) const noexcept { return Range::at(index) * scale; }
    [[nodiscard]] double start() const noexcept { return Range::at(0) * scale; }
    [[nodiscard]] double step() const noexcept requires (Range::uniform) { return Range::step * scale; }

    [[nodiscard]] std::span<const std::optional<LinAlg::Vec3>, static_cast<std::size_t>(Range::count)> values() const & noexcept
    { return static_cast<const Winds &>(*this); }
    auto values() const && = delete;

    static constexpr Range axis{};
};
