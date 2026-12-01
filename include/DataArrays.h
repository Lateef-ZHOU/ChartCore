#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <optional>
#include <span>

#include "AxisMapping.h"
#include "Matrix.h"
#include "ObjectPolicy.h"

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

    [[nodiscard]] double position(const std::size_t index) const noexcept { return axis.at(index) * scale; }
    [[nodiscard]] double start() const noexcept { return axis.at(0) * scale; }
    [[nodiscard]] double step() const noexcept requires LinearMappingLike<Range> { return Range::step * scale; }

    [[nodiscard]] std::span<const std::optional<LinAlg::Vec3>, static_cast<std::size_t>(Range::count)> values() const & noexcept
    { return static_cast<const Winds &>(*this); }
    auto values() const && = delete;

    static constexpr Range axis{};
};
