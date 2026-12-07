#pragma once
#include <optional>
#include <utility>
#include <QDateTime>
#include <QtGlobal>

#include "ObjectPolicy.h"
#include "QuickChartItem.h"

// 时间图各自持有横轴的范围规则和空态时间锚。
class TimeAxis final
{
public:
    using SampleRange = std::optional<std::pair<double, double>>;

    [[nodiscard]] double intervalSeconds() const { return intervalSeconds_; }

    void initialize(ChartAxis &axis, double interval, const SampleRange &samples)
    {
        intervalSeconds_ = interval;
        const auto [lo, hi] = bounds(samples);
        axis.lo = lo;
        axis.hi = hi;
    }

    void resetEmptyAnchor()
    {
        emptyAnchor_ = QDateTime::currentMSecsSinceEpoch() / 1000.0;
    }

    [[nodiscard]] std::pair<double, double> bounds(const SampleRange &samples) const
    {
        Q_ASSERT(intervalSeconds_ > 0.0);
        if (samples && samples->second > samples->first)
            return *samples;
        const double hi = samples ? samples->second : emptyAnchor_;
        return {hi - intervalSeconds_, hi};
    }

    [[nodiscard]] double fullSpan(const SampleRange &samples) const
    {
        const auto [lo, hi] = bounds(samples);
        return hi - lo;
    }

private:
    double intervalSeconds_ = 0.0;
    double emptyAnchor_ = QDateTime::currentMSecsSinceEpoch() / 1000.0;
};

static_assert(ValueObject<TimeAxis>);
