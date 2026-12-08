#pragma once
#include <memory>
#include <QVariantMap>
#include <QtQml/qqmlinfo.h>
#include <QtQml/qqml.h>
#include <QtQml/qqmlregistration.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <utility>
#include <QDateTime>
#include <QObject>
#include <QQuickItem>
#include <QString>

#include "ChartTicks.h"
#include "SeriesChart.h"
#include "TimeAxis.h"
#include "ChartTypes.h"
#include "GMBFamily/GimbalModel.h"
#include "WallClockHistory.h"

// ============================================================
// AngleChartItem.h —— 云台角度图（横轴时间 / 纵轴角度）
//
// 四条曲线共用一组时间戳：云台系水平（pan）、俯仰（tilt），世界系方位（azimuth）、高度（elevation）。
// 时刻和四个角保存在同一条样本里。世界角缺席（反解够不着）传 NaN，曲线在该处断开。
//
// · 纵轴固定 0～360°；横轴使用保留样本的首末时刻。没有控件条。
// · 投喂：append(到料时刻, 四个角)。配置采样间隔时，按原始时刻从回显中取点。
//   SeriesChart 按下标读取定长环中的样本并抽稀。
// · 悬停：吸附到最近的采样点，竖线 + 读数框同时显示该时刻的四个值。
// · QML 直接创建绘制器、接入采样；本类独持曲线历史与手势状态。
// ============================================================

// ------------------------------------------------------------
// AngleChartItem —— 图本体（自绘 item）
// ------------------------------------------------------------
class AngleChartItem : public SeriesChart
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantMap configuration READ configuration WRITE setConfiguration REQUIRED)
public:
    explicit AngleChartItem(QQuickItem *parent = nullptr)
        : AngleChartItem(QVariantMap{{"capacity", 2}, {"intervalSeconds", 1.0}}, parent) {}

    // C++ 与 QML 使用同一份创建配置、同一套校验和容量计算。
    explicit AngleChartItem(const QVariantMap &configuration, QQuickItem *parent = nullptr)
        : SeriesChart(parent)
    {
        xAxis_.title = QStringLiteral("时间");
        yAxis_.title = QStringLiteral("角度 (°)");
        yAxis_.lo = kAngleLo;
        yAxis_.hi = kAngleHi;
        xAxis_.minSpan = kMinTimeSpan;
        yAxis_.minSpan = kMinAngleSpan;
        configure(configuration);
    }
    QVariantMap configuration() const
    {
        return {{"capacity", capacity_}, {"intervalSeconds", timeAxis_.intervalSeconds()},
                {"sampleIntervalMs", static_cast<int>(sampleInterval_.count())}};
    }
    void setConfiguration(const QVariantMap &value)
    {
        if (isComponentComplete()) {
            qmlWarning(this) << "Chart configuration is creation-only.";
            return;
        }
        configure(value);
    }

    // [主] 写入一个采样（°）；横轴使用 double 秒属于本绘图器的内部表示。
    Q_INVOKABLE void append(const RxTime at, const double pan, const double tilt, const double azimuth, const double elevation)
    {
        if (sampleInterval_.count() > 0 && !history_->empty()
            && at - static_cast<const RxTime &>(history_->back()) < sampleInterval_)
            return;
        if (history_->append({at, {pan, tilt, azimuth, elevation}}))
            dataChanged();
    }

    // [主] 复制与历史相交的世界指向窗口；有 begin 前值则保留，end 之后的回报不参与。
    // 无交集/反向窗口/无效姿态返回空；完整覆盖由采样业务判断，相同指向合并。
    Q_INVOKABLE [[nodiscard]] WorldPoseHistoryPtr worldHistory(const RxTime begin, const RxTime end) const
    {
        auto result = std::make_shared<WorldPoseHistory>();
        for (const auto &sample : history_->extract(begin, end)) {
            const double azimuth = sample[2];
            const double elevation = sample[3];
            if (!std::isfinite(azimuth) || !std::isfinite(elevation)) return {};
            if (!result->empty() && result->back().second.azimuth() == azimuth
                && result->back().second.elevation() == elevation) continue;
            result->emplace_back(sample, WorldModel(azimuth, elevation));
        }
        return result->empty() ? nullptr : result;
    }

protected:
    int drawMarks(QSGNode *clip, const int firstIndex, const QRectF &r) override
    {
        const auto &styles = series();
        const auto first = history_->begin();
        const auto count = static_cast<int>(history_->size());
        for (int curve = 0; curve < kCurveCount; ++curve)
            drawMonotonePolyline(clip, firstIndex + curve, r, styles[curve].color, count,
                [first, curve](int index) {
                    const auto &sample = first[index];
                    return QPointF(plotSeconds(sample), sample[curve]);
                });
        return kCurveCount;
    }

    [[nodiscard]] TimeAxis::SampleRange sampleTimeRange() const
    {
        if (history_->empty())
            return std::nullopt;
        return std::pair{plotSeconds(history_->at(0)), plotSeconds(history_->back())};
    }

    [[nodiscard]] std::pair<double, double> boundsX(double, double) const override
    { return timeAxis_.bounds(sampleTimeRange()); }
    [[nodiscard]] double fullSpanX() const override { return timeAxis_.fullSpan(sampleTimeRange()); }

    // 纵轴恒是 0～360°：水平 / 方位占满 0～360；俯仰与高度角只落在其中一小段，负值（铭辰俯仰可到
    // −2°）画出界、被裁掉，可接受。
    // 对照基类 `bucketed` 上方那张表，本轴是「范围恒定 + bin 恒定」那一格：范围是值域、不随实测角
    // 变；连续曲线不按桶摆图元 ⇒ bin ≡ 最小单位 ⇒ 外扩恒定 ⇒ 界恒定，交个常量就完了。
    // ⚠ 别把范围改成"随数据变"：云台停在 50° 时纵轴会缩到 50 附近。
    [[nodiscard]] std::pair<double, double> boundsY(double, double) const override
    {
        return {kAngleLo, kAngleHi};
    }
    [[nodiscard]] double fullSpanY() const override { return kAngleHi - kAngleLo; }

    // 刻度：两根轴的视口单位就是要显示的量——横轴 epoch 秒走钟表阶梯，纵轴度走十进制阶梯。
    [[nodiscard]] QList<AxisText> ticksX(const double lo, const double hi, const int target) const override
    {
        return ChartTicks::clock(lo, hi, target);
    }
    [[nodiscard]] QList<AxisText> ticksY(const double lo, const double hi, const int target) const override
    {
        return ChartTicks::decimal(lo, hi, target);
    }

    // 吸附到最近的采样点，给出该时刻的四个值
    [[nodiscard]] std::optional<AxisText> hoverProbe(const double dataX) const override
    {
        if (history_->empty())
            return std::nullopt;
        const auto first = history_->begin(), last = history_->end();
        auto it = std::lower_bound(first, last, dataX,
            [](const AngleSample &sample, double seconds) { return plotSeconds(sample) < seconds; });
        if (it == last)
            --it;
        else if (it != first && dataX - plotSeconds(*(it - 1)) < plotSeconds(*it) - dataX)
            --it;
        const auto &sample = *it;
        const double key = plotSeconds(sample);

        QString text = QDateTime::fromMSecsSinceEpoch(qRound64(key * 1000.0)).toString(QStringLiteral("HH:mm:ss.zzz"));
        const auto &styles = series();
        for (int curve = 0; curve < kCurveCount; ++curve)
        {
            const double v = sample[curve];
            text += QStringLiteral("\n%1  %2").arg(
                styles[curve].name, std::isnan(v) ? QStringLiteral("—") : QString::number(v, 'f', 2) + QStringLiteral("°"));
        }
        return AxisText{key, text};
    }

private:
    static constexpr int kCurveCount = 4;
    using AngleSample = WallClockElement<std::array<double, kCurveCount>>;
    using AngleHistory = WallClockHistory<AngleSample>;

    [[nodiscard]] static double plotSeconds(RxTime at)
    { return std::chrono::duration<double>(at.time_since_epoch()).count(); }

    void configure(const QVariantMap &value)
    {
        const double interval = value.value("intervalSeconds").toDouble();
        const int capacity = value.value("capacity").toInt();
        const int sampleInterval = value.value("sampleIntervalMs").toInt();
        if (!std::isfinite(interval) || interval <= 0 || capacity < 1 || sampleInterval < 0)
            qFatal("Invalid angle chart configuration.");
        // 创建期再次配置时保留容量允许的最近样本。
        auto resized = std::make_unique<AngleHistory>(static_cast<std::size_t>(capacity));
        for (const auto &sample : *history_) resized->append(sample);
        history_ = std::move(resized);
        capacity_ = capacity;
        sampleInterval_ = std::chrono::milliseconds{sampleInterval};
        timeAxis_.initialize(xAxis_, interval, sampleTimeRange());
    }
    const QList<Series> &series() const override
    {
        static const QList<Series> styles{
            {QStringLiteral("转台水平"), QColor(30, 144, 255), {}},
            {QStringLiteral("转台俯仰"), QColor(255, 100, 50), {}},
            {QStringLiteral("世界方位"), QColor(46, 160, 67), {}},
            {QStringLiteral("世界高度"), QColor(148, 103, 189), {}},
        };
        return styles;
    }

    TimeAxis timeAxis_;
    std::unique_ptr<AngleHistory> history_ = std::make_unique<AngleHistory>(1);
    int capacity_ = 0;
    std::chrono::milliseconds sampleInterval_{};

    static constexpr double kAngleLo = 0.0;
    static constexpr double kAngleHi = 360.0;
    // 缩放下限：纵向 1° 已远细于云台角度精度（协议分辨率 0.01°，但读数抖动远大于此），再放大只是放大噪声。
    static constexpr double kMinAngleSpan = 1.0;
    static constexpr double kMinTimeSpan = 5.0;
};
