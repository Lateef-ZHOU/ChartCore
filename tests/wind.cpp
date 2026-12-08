#include "Array1D.h"
#include "DAQChartSpecification.h"
#include "DataArrays.h"
#include <array>
#include <concepts>
#include <cstddef>
#include <span>
#include <utility>
#include <optional>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <vector>
#include <QEventLoop>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>
#include <QWheelEvent>
#include <QtQml/QQmlExtensionPlugin>
#ifdef _WIN32
// 实物设备可先引入 Windows 头；绘图公开头也必须能在 near/far 宏存在时使用。
#include <Windows.h>
#endif
#include "Wind2DItem.h"
#include "WindBarbItem.h"
#include "RadialWindHeatmapItem.h"

Q_IMPORT_QML_PLUGIN(LidarUIPlugin)
Q_IMPORT_QML_PLUGIN(LidarChartsPlugin)

static int checks = 0;
static void check(bool ok, const char *reason)
{
    ++checks;
    if (!ok) qFatal("Check failed: %s", reason);
}
static void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

class Wind2DProbe : public Wind2DItem
{
public:
    explicit Wind2DProbe(const QVariantMap &config) {
        classBegin(); setConfiguration(config); componentComplete();
    }
    using Wind2DItem::boundsY;
    using Wind2DItem::fullSpanY;
    using Wind2DItem::thin;
};
// 测试绘图的最小帧契约，刻意允许运行时非法网格；真实静态帧另有排队测试。
struct ChartFrameFixture : public RxTime {
    const double first, spacing;
    const std::vector<std::optional<LinAlg::ColumnVector<3>>> winds;
    ChartFrameFixture(std::chrono::system_clock::time_point time, double firstValue, double spacingValue,
        std::vector<std::optional<LinAlg::ColumnVector<3>>> data)
        : RxTime(time), first(firstValue), spacing(spacingValue), winds(std::move(data)) {}
    DISABLE_COPY_MOVE(ChartFrameFixture)
    auto values() const & noexcept { return std::span<const std::optional<LinAlg::ColumnVector<3>>>(winds); }
    auto values() const && = delete;
    double start() const noexcept { return first; }
    double step() const noexcept { return spacing; }
};
using TestWindFrame = std::shared_ptr<const ChartFrameFixture>;
class TestWindBarb : public WindBarbItem<ChartFrameFixture>
{
    Q_OBJECT
public:
    explicit TestWindBarb(QQuickItem *parent = nullptr) : WindBarbItem(parent) {}
    Q_INVOKABLE void appendFrame(TestWindFrame frame) { appendColumn(std::move(frame)); }
};
class BarbProbe : public WindBarbItem<ChartFrameFixture>
{
public:
    using WindBarbItem::WindBarbItem;
    using WindBarbItem::columnCount;
    using WindBarbItem::columnValues;
    using WindBarbItem::columnStart;
    using WindBarbItem::columnStep;
    std::vector<QSGGeometry::ColoredPoint2D> geometry(const std::optional<LinAlg::ColumnVector<3>> &wind)
    {
        const RxTime at(std::chrono::seconds(1000));
        appendColumn(std::make_shared<const ChartFrameFixture>(at, 50, 60, std::vector<std::optional<LinAlg::ColumnVector<3>>>{wind}));
        xAxis_.lo = 990; xAxis_.hi = 1010;
        yAxis_.lo = 0; yAxis_.hi = 100;
        QSGNode root;
        drawMarks(&root, 0, plotRect());
        const auto *data = static_cast<QSGGeometryNode *>(root.firstChild())->geometry();
        const auto *vertices = data->vertexDataAsColoredPoint2D();
        return {vertices, vertices + data->vertexCount()};
    }
};
using FixedRange = LinearMapping<10.0, 15.0, 3>;
struct SingleTableCoordinates final
{
    static constexpr std::size_t size = 1;
    [[nodiscard]] static consteval std::array<double, size> makeCoordinates() noexcept { return {10.0}; }
};
static_assert(ValueObject<SingleTableCoordinates>);
using SingleTableRange = MonotonicTableMapping<SingleTableCoordinates>;
template<int Last>
struct ProfileTableCoordinates final
{
    static constexpr std::size_t size = 4;
    [[nodiscard]] static consteval std::array<double, size> makeCoordinates() noexcept
    { return {10.0, 25.0, 40.0, static_cast<double>(Last)}; }
};
static_assert(ValueObject<ProfileTableCoordinates<65>>);

class HeatmapProbe final : public RadialWindHeatmapItem
{
public:
    explicit HeatmapProbe(const QVariantMap &config) : RadialWindHeatmapItem(config) {}
    using RadialWindHeatmapItem::drawMarks;
    void setTimeView(double lo, double hi) { xAxis_.lo = lo; xAxis_.hi = hi; }
};
static_assert(StationaryObject<HeatmapProbe>);
using FixedFrame = TimedArray1D<FixedRange>;
using FixedFramePtr = std::shared_ptr<const FixedFrame>;
class FixedBarbProbe : public WindBarbItem<FixedFrame>
{
public:
    using WindBarbItem::WindBarbItem;
    using WindBarbItem::boundsY;
    using WindBarbItem::fullSpanY;
    using WindBarbItem::lowest;
    using WindBarbItem::highest;
    using WindBarbItem::columnValues;
    using WindBarbItem::columnTime;
    using WindBarbItem::columnStart;
    using WindBarbItem::columnStep;
};
template<int Count, int Start, int Step>
using RadialRange = LinearMapping<static_cast<double>(Start), static_cast<double>(Step), Count>;
using QmlRange = RadialRange<8, 0, 15>;
using QmlWind = std::shared_ptr<const Array1D<QmlRange>>;
using QmlCnr = std::shared_ptr<const Array1D<QmlRange>>;
class TestRadialPlot : public Wind2DItem {
    Q_OBJECT
public:
    explicit TestRadialPlot(QQuickItem *parent = nullptr) : Wind2DItem(parent) {}
    Q_INVOKABLE void setData(QmlWind value) { setRadialWind(value); }
};
class TestCnrPlot : public Wind2DItem {
    Q_OBJECT
public:
    explicit TestCnrPlot(QQuickItem *parent = nullptr) : Wind2DItem(parent) {}
    Q_INVOKABLE void setData(QmlCnr value) { setCNR(value); }
};
template<class Frame> auto filled(double value) {
    auto frame = std::make_shared<Frame>();
    std::fill(frame->begin(), frame->end(), value);
    return frame;
}

static void radialWindHeatmap()
{
    using Range = MonotonicTableMapping<ProfileTableCoordinates<65>>;
    using Frame = Array1D<Range>;
    const auto withHeatmapOptions = [](QVariantMap specification) {
        specification.insert("capacity", 3);
        specification.insert("intervalSeconds", 1.0);
        specification.insert("maximumSpeed", 24.0);
        return specification;
    };
    const auto sharedSpec = DAQChartSpecification::make<Range, FixedRange>(-30, 30, 100.0, 1, 125.0);
    check(sharedSpec.value("rangeMask").toInt() == 1 && sharedSpec.value("rows").toInt() == 3
        && sharedSpec.value("rangeEdges").value<StaticRangeEdges>().values == std::vector{0.0, 15.0, 40.0}
        && sharedSpec.value("rangeStop").toDouble() == 40.0 && sharedSpec.value("lastGateEnd").toDouble() == 100.0,
        "shared specification rebases gate starts and preserves the distinct last gate end");
    check(!DAQChartSpecification::make<Range, FixedRange>(-30, 30, 100.0, 1).contains("lastGateEnd"),
        "a table axis does not infer the physical end from its previous spacing");
    HeatmapProbe chart(withHeatmapOptions(sharedSpec));
    check(chart.configuration().value("rangeMask").toInt() == 1
        && chart.configuration().value("lastGateEnd").toDouble() == 100.0, "heatmap preserves shared visibility and end");
    chart.setSize({151, 183}); // 绘图区 75×125 px，时间桶 1 s，斜距桶 4 m。
    const QRectF plot(0, 0, 75, 125);
    QSGNode clip;
    check(chart.drawMarks(&clip, 0, plot) == 1 && clip.childCount() == 1, "empty heatmap keeps one geometry node");
    const auto *geometry = static_cast<const QSGGeometryNode *>(clip.firstChild())->geometry();
    check(geometry->vertexCount() == 3 && geometry->vertexDataAsColoredPoint2D()[0].a == 0,
        "empty heatmap draws only a transparent degenerate triangle");

    const auto at = [](int time) { return RxTime{} + std::chrono::seconds(time); };
    const auto makeFrame = [](double a, double b, double c) {
        auto frame = filled<Frame>(99.0); // 被遮蔽的第一门不用。
        (*frame)[1] = a;
        (*frame)[2] = b;
        (*frame)[3] = c;
        return std::shared_ptr<const Frame>(std::move(frame));
    };
    const double missing = std::numeric_limits<double>::quiet_NaN();
    auto first = makeFrame(-6.0, missing, 0.0);
    const std::weak_ptr<const Frame> firstLifetime = first;
    check(chart.appendColumn(at(0), at(1), first), "first acquisition interval accepted");
    first.reset();
    check(!firstLifetime.expired(), "heatmap shares the original wind frame");
    const auto next = makeFrame(6.0, 12.0, 0.0);
    check(chart.appendColumn(at(1), at(3), next), "adjacent variable-width interval accepted");
    check(!chart.appendColumn(at(2), at(4), next), "overlapping acquisition rejected");
    check(chart.appendColumn(at(5), at(6), makeFrame(2.0, std::numeric_limits<double>::infinity(), 1.0)),
        "acquisition after a time gap accepted");
    check(chart.xAxis().lo == 0.0 && chart.xAxis().hi == 6.0
        && chart.yAxis().lo == 0.0 && chart.yAxis().hi == 100.0, "heatmap spans the rebased first gate through the actual end");

    check(chart.drawMarks(&clip, 0, plot) == 1 && geometry->vertexCount() == 42,
        "only seven finite cells contribute geometry");
    const auto rect = [](const QSGGeometry &mesh, int cell) {
        const auto *v = mesh.vertexDataAsColoredPoint2D() + cell * 6;
        return QRectF(QPointF(v[2].x, v[2].y), QPointF(v[1].x, v[1].y));
    };
    const auto color = [](const QSGGeometry &mesh, int cell) {
        const auto &v = mesh.vertexDataAsColoredPoint2D()[cell * 6];
        return std::array{v.r, v.g, v.b, v.a};
    };
    check(rect(*geometry, 0) == QRectF(0, 120, 12.5, 5) && rect(*geometry, 1) == QRectF(0, 70, 12.5, 5),
        "non-uniform gate starts select complete range buckets and missing values leave a bucket empty");
    check(rect(*geometry, 2) == QRectF(12.5, 120, 12.5, 5) && rect(*geometry, 3) == QRectF(12.5, 105, 12.5, 5)
        && rect(*geometry, 4) == QRectF(12.5, 70, 12.5, 5), "occupied time buckets meet at the shared border");
    check(rect(*geometry, 5) == QRectF(62.5, 120, 12.5, 5) && rect(*geometry, 6) == QRectF(62.5, 70, 12.5, 5),
        "empty time buckets stay blank and infinite samples are skipped");
    check(color(*geometry, 0) == color(*geometry, 2) && color(*geometry, 0) != color(*geometry, 1)
        && color(*geometry, 1)[3] == 255,
        "positive and negative speeds share a color and measured zero remains visible");

    const auto unmasked = DAQChartSpecification::make<Range, FixedRange>(-30, 30, 100.0, 0, 125.0);
    check(chart.setDistanceRange(unmasked) && chart.xAxis().lo == 0.0 && chart.xAxis().hi == 6.0
        && chart.yAxis().hi == 125.0, "changing the mask reuses the retained time history");
    check(chart.drawMarks(&clip, 0, plot) == 1 && geometry->vertexCount() == 60,
        "removing the mask exposes the first gate of each historical frame");
    check(chart.setDistanceRange(sharedSpec), "restoring the mask keeps the same history");

    using WrongRange = MonotonicTableMapping<ProfileTableCoordinates<66>>;
    check(!chart.appendColumn<WrongRange>(at(6), at(7), filled<Array1D<WrongRange>>(6.0)),
        "a radial-wind frame on different gate coordinates is rejected");
    check(chart.appendColumn(at(6), at(7), next) && firstLifetime.expired() && chart.xAxis().lo == 1.0,
        "overwriting the oldest acquisition releases its frame and advances the time bounds");

    HeatmapProbe binned(withHeatmapOptions(sharedSpec));
    binned.setSize({94, 108}); // 绘图区 18×50 px，时间桶 4 s，斜距桶 16 m。
    const QRectF binPlot(0, 0, 18, 50);
    const auto atMs = [](int ms) { return RxTime{} + std::chrono::milliseconds(ms); };
    check(binned.appendColumn(at(0), atMs(3200), makeFrame(missing, 13.0, 0.0))
        && binned.appendColumn(atMs(3600), at(4), makeFrame(18.0, 12.0, 16.0))
        && binned.appendColumn(at(8), at(9), makeFrame(2.0, 18.0, 0.0)),
        "heatmap accepts long and irregularly spaced frames");
    QSGNode binClip;
    check(binned.drawMarks(&binClip, 0, binPlot) == 1, "pixel buckets are drawn");
    const auto *binnedGeometry = static_cast<const QSGGeometryNode *>(binClip.firstChild())->geometry();
    check(binnedGeometry->vertexCount() == 18 && rect(*binnedGeometry, 0) == QRectF(0, 26, 8, 8)
        && rect(*binnedGeometry, 1) == QRectF(16, 42, 8, 8) && rect(*binnedGeometry, 2) == QRectF(16, 26, 8, 8),
        "each axis takes the first sample per bucket, stretches cells on both axes, and leaves empty buckets blank");
    const auto firstColor = color(*binnedGeometry, 0);
    check(firstColor == color(*binnedGeometry, 2) && firstColor != color(*binnedGeometry, 1),
        "the first frame supplies the color and its missing first range bucket stays blank");
    binned.setTimeView(3.25, 9.0);
    check(binned.drawMarks(&binClip, 0, binPlot) == 1 && binnedGeometry->vertexCount() == 18
        && rect(*binnedGeometry, 0).left() < 0 && rect(*binnedGeometry, 0).right() > 0
        && color(*binnedGeometry, 0) == firstColor, "clipping the first sample of a bucket preserves its color");
    binned.setTimeView(3.5, 4.0); // 时间桶细化到 0.25 s，3.6 s 的帧单独落桶。
    check(binned.drawMarks(&binClip, 0, binPlot) == 1 && binnedGeometry->vertexCount() == 12
        && rect(*binnedGeometry, 0) == QRectF(0, 42, 9, 8) && color(*binnedGeometry, 1) != firstColor,
        "zooming in exposes the later frame in a separate time bucket");

    const auto linearSpec = DAQChartSpecification::make<FixedRange, FixedRange>(-30, 30, 100.0, 1);
    HeatmapProbe linear(withHeatmapOptions(linearSpec));
    linear.setSize({800, 500});
    check(linear.appendColumn<FixedRange>(at(0), at(1), filled<Array1D<FixedRange>>(8.0))
        && linear.yAxis().lo == 0.0 && linear.yAxis().hi == 30.0
        && linear.configuration().value("gateSpacing").toDouble() == 15.0,
        "a masked uniform frame uses shared spacing and includes the full last gate");

    using LargeRange = LinearMapping<0.0, 15.0, 388>;
    constexpr int columns = 40;
    auto largeSpec = withHeatmapOptions(DAQChartSpecification::make<LargeRange, FixedRange>(-30, 30, 100.0));
    largeSpec.insert("capacity", columns);
    HeatmapProbe large(largeSpec);
    large.setSize({880, 6058});
    const auto largeFrame = filled<Array1D<LargeRange>>(12.0);
    for (int column = 0; column < columns; ++column)
        check(large.appendColumn<LargeRange>(at(column), at(column + 1), largeFrame), "large heatmap accepts each column");
    QSGNode largeClip;
    check(large.drawMarks(&largeClip, 0, large.plotRect()) == 1, "full history stays in a single geometry node");
    const auto *largeNode = static_cast<const QSGGeometryNode *>(largeClip.firstChild());
    check(largeNode->geometry()->vertexCount() == columns * 388 * 6 && largeNode->geometry()->indexCount() == 0
        && largeNode->material()->flags().testFlag(QSGMaterial::NoBatching),
        "heatmap above 65535 vertices draws directly without generated 16-bit batch indices");
    large.setSize({716, 1058}); // 640×1000 px 内每桶 0.25 s × 64 m。
    check(large.drawMarks(&largeClip, 0, large.plotRect()) == 1
        && largeNode->geometry()->vertexCount() == 40 * 91 * 6
        && rect(*largeNode->geometry(), 0).width() == 4.0,
        "dense heatmap uses four-pixel buckets and the original fourfold zoom steps");
}
class Source : public QObject
{
    Q_OBJECT
Q_SIGNALS:
    void profile(QmlWind values);
    void cnr(QmlCnr values);
    void column(TestWindFrame frame);
    void fixedColumn(FixedFramePtr frame);
};

static void sharedArrayStorage()
{
    using Frame = Array1D<QmlRange>;
    auto frame = filled<Frame>(7.5);
    const std::weak_ptr<const Frame> lifetime = frame;
    auto values = Frame::shareValues(frame);
    static_assert(std::same_as<decltype(values), std::shared_ptr<const std::array<double, QmlRange::count>>>);
    check(values && values->data() == &(*frame)[0], "shared values must point to the original array");
    check(!frame.owner_before(values) && !values.owner_before(frame), "array and frame must share ownership");
    frame.reset();
    check(!lifetime.expired() && values->back() == 7.5, "shared array must keep the frame alive");
    values.reset();
    check(lifetime.expired(), "last array share must release the frame");
    check(!Frame::shareValues({}), "missing frame must yield an empty array share");
}

static void thinning()
{
    std::mt19937 rng(8317);
    for (int trial = 0; trial < 600; ++trial) {
        const int count = int(rng() % 301);
        const double start = (int(rng() % 400) - 200) * 0.1;
        const double step = (1 + rng() % 50) * 0.1 * (rng() % 2 == 0 ? 1.0 : -1.0);
        const double width = std::pow(2.0, int(rng() % 12) - 5);
        const double lo = (int(rng() % 1000) - 400) * 0.1, hi = lo + width * (1 + rng() % 60);
        std::vector<double> positions;
        for (int i = 0; i < count; ++i) positions.push_back(start + i * step);
        for (int perBin : {1, 2}) {
            // 独立逐点参考：按实际桶号分段，每段取首末；两向都适用。
            std::vector<int> reference, uniform, irregular;
            for (int first = 0; first < count; ) {
                const auto bin = [&](int i) {
                    return std::clamp(std::floor(positions[i] / width),
                        std::floor(lo / width) - 1, std::floor(hi / width) + 1);
                };
                int next = first + 1;
                while (next < count && bin(next) == bin(first)) ++next;
                reference.push_back(first);
                if (perBin == 2 && next - 1 != first) reference.push_back(next - 1);
                first = next;
            }
            ChartThinning::thinUniform(start, step, count, lo, hi, width, perBin, uniform);
            ChartThinning::thinIrregular(positions, lo, hi, width, perBin, irregular);
            check(uniform == reference, "uniform direct indices match physical buckets including negative/fractional edges");
            check(irregular == reference, "position-only irregular selection matches physical buckets");
        }
    }
    std::vector<int> picks;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const std::vector<double> positions{0, 0.1, nan, nan, 0.2, 0.3, 100};
    ChartThinning::thinIrregular(positions, 0, 101, 1, 2, picks);
    check(picks == std::vector<int>({0, 1, 2, 4, 5, 6}), "irregular position breaks survive bucket merging");
    const std::vector<double> sparse{0, 15, 30, 3000, 3060, 12000, 12150};
    ChartThinning::thinIrregular(sparse, 0, 13000, 1000, 1, picks);
    check(picks == std::vector<int>({0, 3, 5}), "irregular samples use metres rather than array stride");
    const std::vector<double> descending{12150, 12000, 3060, 3000, 30, 15, 0};
    ChartThinning::thinIrregular(descending, 0, 13000, 1000, 1, picks);
    check(picks == std::vector<int>({0, 2, 4}), "decreasing axis thins by position");
    ChartThinning::thinUniform(12150, -2025, 7, 0, 13000, 1000, 1, picks);
    check(picks == std::vector<int>({0, 1, 2, 3, 4, 5, 6}), "decreasing uniform axis scans forward");
}

static QVariantMap profileConfig(double rangeStart)
{
    return {{"rows", 1000}, {"rangeStart", rangeStart}, {"gateSpacing", 60}, {"minimum", -30}, {"maximum", 30},
            {"name", "wind"}, {"title", "wind"}, {"color", QColor(Qt::blue)}};
}
static QVariantMap barbConfig()
{
    return {{"heightBins", 1}, {"capacity", 3}, {"columnSeconds", 1}, {"maxHeight", 1500}};
}
static TestWindFrame frame(RxTime at, double startHeight)
{
    return std::make_shared<const ChartFrameFixture>(at, startHeight, 15.0, std::vector<std::optional<LinAlg::ColumnVector<3>>>{LinAlg::ColumnVector<3>{2, 1, 0}, LinAlg::ColumnVector<3>{3, 2, 0}, LinAlg::ColumnVector<3>{4, 3, 0}});
}

int main(int argc, char **argv)
{
    QSurfaceFormat format;
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    sharedArrayStorage();
    thinning();
    radialWindHeatmap();
    const auto now = std::chrono::system_clock::now();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    {
        Wind2DProbe item(profileConfig(0));
        item.setSize({600, 200});
        auto values = filled<Array1D<RadialRange<1000, 0, 60>>>(1);
        (*values)[100] = nan; (*values)[101] = nan;
        item.setRadialWind<RadialRange<1000, 0, 30>>(filled<Array1D<RadialRange<1000, 0, 30>>>(1));
        item.applyHover(100.5);
        check(item.hover()->text.contains("0.000"), "data on another grid rejected");
        item.setRadialWind<RadialRange<1000, 0, 60>>(values);
        QList<int> selected;
        item.thin({}, QRectF(0, 0, 600, 200), selected);
        check(selected.size() < 1000, "uniform profile thins along distance Y");
        check(selected.contains(100), "uniform thinning retains missing-data separator");
        item.applyHover(2.5);
        check(item.hover()->text.contains("120 m"), "gate 2 at start + 2 x spacing");
        check(item.configuration().value("rangeStart").toDouble() == 0, "range start is part of the creation configuration");
        Wind2DProbe shifted(profileConfig(30));
        shifted.setSize({600, 200});
        shifted.setRadialWind<RadialRange<1000, 30, 60>>(filled<Array1D<RadialRange<1000, 30, 60>>>(1));
        shifted.applyHover(2.5);
        check(shifted.hover()->text.contains("150 m"), "explicit range start shifts every gate");
    }
    {
        using Range = MonotonicTableMapping<ProfileTableCoordinates<65>>;
        using WrongRange = MonotonicTableMapping<ProfileTableCoordinates<66>>;
        auto config = DAQChartSpecification::make<Range, FixedRange>(-30, 30, 100, 1);
        config.insert("minimum", -30);
        config.insert("maximum", 30);
        Wind2DProbe plot(config);
        plot.setSize({600, 200});

        auto radial = filled<Array1D<Range>>(99.0);
        (*radial)[1] = 3.5;
        plot.setRadialWind<Range>(radial);
        plot.applyHover(0.0);
        check(plot.hover() && plot.hover()->at == 0.0 && plot.hover()->text.endsWith("3.500"),
              "masked table accepts the radial frame and starts at its first visible gate");

        auto cnr = filled<Array1D<Range>>(4.0);
        (*cnr)[3] = 7.25;
        plot.setCNR<Range>(cnr);
        plot.applyHover(40.0);
        check(plot.hover() && plot.hover()->at == 40.0 && plot.hover()->text.endsWith("7.250"),
              "masked table accepts matching CNR at the shifted last gate");

        plot.setCNR<WrongRange>(filled<Array1D<WrongRange>>(12.0));
        plot.applyHover(0.0);
        check(plot.hover() && plot.hover()->text.endsWith("4.000"),
              "a mismatch at the last table coordinate must leave the first gate intact");
        plot.applyHover(40.0);
        check(plot.hover() && plot.hover()->text.endsWith("7.250"),
              "a mismatched table frame must leave the last gate intact");
    }
    {
        BarbProbe item(barbConfig());
        item.setSize({800, 600});
        auto first = frame(now, 10);
        std::weak_ptr<const ChartFrameFixture> weak = first;
        item.appendColumn(first);
        check(item.columnCount() == 1 && item.columnValues(0).data() == first->winds.data(),
              "history shares whole immutable frame, no array copies");
        first.reset();
        item.appendColumn(std::make_shared<const ChartFrameFixture>(now, 0.0, 0.0, std::vector<std::optional<LinAlg::ColumnVector<3>>>{LinAlg::ColumnVector<3>{1, 2, 3}}));
        check(item.columnCount() == 1, "invalid height grid rejected before ring changes");
        for (int i = 1; i <= 4; ++i)
            item.appendColumn(frame(now + std::chrono::seconds(i), i * 100));
        check(item.columnCount() == 3 && weak.expired(), "ring capacity enforced and oldest whole frame released");
        check((item.columnStart(0) + 0 * item.columnStep(0)) == 200 && (item.columnStart(2) + 2 * item.columnStep(2)) == 430,
              "wrapped ring preserves start and step heights");
        item.appendColumn(frame(now + std::chrono::seconds(4), 900));
        item.appendColumn(frame(now + std::chrono::seconds(3), 800));
        check(item.columnCount() == 3 && (item.columnStart(0) + 0 * item.columnStep(0)) == 200
              && (item.columnStart(2) + 0 * item.columnStep(2)) == 400,
              "duplicate and older wind frames do not replace or evict accepted history");
        item.appendColumn(frame(now + std::chrono::seconds(5), 500));
        check((item.columnStart(0) + 0 * item.columnStep(0)) == 300 && (item.columnStart(2) + 0 * item.columnStep(2)) == 500,
              "wind history resumes above last accepted timestamp");
    }
    {
        auto config = barbConfig();
        config.insert("historySeconds", 24 * 60 * 60);
        BarbProbe item(config);
        auto first = frame(now, 10);
        std::weak_ptr<const ChartFrameFixture> expired = first;
        item.appendColumn(first);
        first.reset();
        item.appendColumn(frame(now + std::chrono::seconds(1), 20));
        item.appendColumn(frame(now + std::chrono::hours(24) + std::chrono::seconds(1), 30));
        check(item.columnCount() == 2 && item.columnStart(0) == 20 && expired.expired(),
              "wind history releases frames older than 24 hours and keeps the exact boundary");
    }
    {
        const auto geometry = [](const std::optional<LinAlg::ColumnVector<3>> &wind) {
            BarbProbe item(QVariantMap{{"heightBins", 1}, {"capacity", 22},
                {"columnSeconds", 1}, {"maxHeight", 100}});
            item.setSize({400, 400});
            return item.geometry(wind);
        };
        const auto missing = geometry(std::nullopt), calm = geometry(LinAlg::ColumnVector<3>{});
        check(missing.size() == 3 && missing[0].a == 0, "missing optional layer draws no wind glyph");
        check(calm.size() == 12 && std::all_of(calm.begin(), calm.end(), [](const auto &v) {
            return std::isfinite(v.x) && std::isfinite(v.y);
        }), "present zero wind retains finite calm glyph");
    }
    {
        qRegisterMetaType<FixedFramePtr>();
        Source queuedSource;
        std::weak_ptr<const FixedFrame> weak;
        {
            const auto spec = DAQChartSpecification::make<FixedRange, FixedRange>(-30, 30, 100);
            auto config = barbConfig();
            config.insert("minHeight", spec.value("rangeStart"));
            config.insert("maxHeight", spec.value("rangeStop"));
            FixedBarbProbe item(config);
            check(item.boundsY(0.0, 1.0) == std::pair{10.0, 40.0} && item.fullSpanY() == 30.0,
                  "empty barb takes both limits from the axis");
            QObject::connect(&queuedSource, &Source::fixedColumn, &item,
                [&](const FixedFramePtr &frame) { item.appendColumn(frame); }, Qt::QueuedConnection);
            auto filling = std::make_shared<FixedFrame>(now, 0.5);
            (*filling)[0] = LinAlg::ColumnVector<3>{0, 0, 0};
            (*filling)[2] = LinAlg::ColumnVector<3>{3, 4, -1};
            const auto *data = filling->data();
            FixedFramePtr frozen = std::move(filling);
            weak = frozen;
            Q_EMIT queuedSource.fixedColumn(frozen);
            frozen.reset();
            check(!weak.expired(), "queued message keeps original static frame alive");
            QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
            check(item.columnValues(0).data() == data && item.columnTime(0) == now
                && LinAlg::norm2(*item.columnValues(0)[0]) == 0 && !item.columnValues(0)[1]
                && (*item.columnValues(0)[2])(2, 0) == -1
                && std::abs(item.columnStart(0) - 5) < 1e-9
                && std::abs(item.columnStep(0) - 7.5) < 1e-9,
                "queued static frame retains identity, missing values, timestamp and projected grid");
            check(item.lowest() == 5.0 && item.highest() == 20.0,
                  "unmasked barb uses both projected height limits");
            for (int i = 1; i <= 3; ++i)
                item.appendColumn(std::make_shared<const FixedFrame>(now + std::chrono::seconds(i), 0.5));
            check(weak.expired(), "static frame released after history overwrites its last owner");
            auto last = std::make_shared<const FixedFrame>(now + std::chrono::seconds(4), 0.5);
            weak = last;
            item.appendColumn(last);
        }
        check(weak.expired(), "destroying typed chart releases final frame");
    }
    {
        const auto spec = DAQChartSpecification::make<FixedRange, FixedRange>(-30, 30, 100, 1);
        auto config = barbConfig();
        config.insert("minHeight", spec.value("rangeStart"));
        config.insert("maxHeight", spec.value("rangeStop"));
        config.insert("rangeMask", spec.value("rangeMask"));
        FixedBarbProbe item(config);
        check(item.boundsY(0.0, 1.0) == std::pair{0.0, 15.0},
              "empty masked barb shifts both endpoints to the first visible gate");
        item.appendColumn(std::make_shared<const FixedFrame>(now, 0.5));
        check(item.lowest() == 0.0 && item.highest() == 7.5,
              "loaded masked barb shifts both projected height limits");
    }
    {
        const auto spec = DAQChartSpecification::make<SingleTableRange, FixedRange>(-30, 30, 100);
        check(spec.value("rows").toInt() == 1 && spec.value("rangeStart").toDouble() == 10.0
            && spec.value("rangeStop").toDouble() == 10.0
            && spec.value("rangeEdges").value<StaticRangeEdges>().values == std::vector{10.0},
            "one table sample has one coordinate and equal endpoints");
        auto radialConfig = spec;
        radialConfig.insert("minimum", -30);
        radialConfig.insert("maximum", 30);
        Wind2DProbe radial(radialConfig);
        check(radial.boundsY(0.0, 1.0) == std::pair{10.0, 11.0} && radial.fullSpanY() == 1.0,
              "one table sample keeps a drawable profile view");
        auto config = barbConfig();
        config.insert("minHeight", spec.value("rangeStart"));
        config.insert("maxHeight", spec.value("rangeStop"));
        FixedBarbProbe barb(config);
        check(barb.boundsY(0.0, 1.0) == std::pair{10.0, 11.0},
              "equal sample endpoints keep a drawable empty barb view");
    }
    Source source;
    qRegisterMetaType<TestWindFrame>();
    qmlRegisterType<TestWindBarb>("WindTest", 1, 0, "TestWindBarb");
    qmlRegisterType<TestRadialPlot>("WindTest", 1, 0, "TestRadialPlot");
    qmlRegisterType<TestCnrPlot>("WindTest", 1, 0, "TestCnrPlot");
    QQmlEngine engine;
    int warnings = 0; // 类型不符的 QML 调用（如把别的帧类型交给 appendColumn）只会出警告
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&](const auto &list) { warnings += int(list.size()); });
    engine.rootContext()->setContextProperty("source", &source);
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick
import QtQuick.Window
import QtQuick.Layouts
import Lidar.Charts
import WindTest
Window {
    width: 1200; height: 800; visible: true
    color: "#202020"
    ColumnLayout {
        anchors.fill: parent
        Wind2DView {
            id: profile; objectName: "profiles"
            windPlot: TestRadialPlot { objectName: "windSpeed"; configuration: profile.windConfiguration }
            cnrPlot: TestCnrPlot { objectName: "cnr"; configuration: profile.cnrConfiguration }
            Layout.fillWidth: true; Layout.fillHeight: true
            specification: ({rows: 8, rangeStart: 0, gateSpacing: 15, windMin: -30, windMax: 30, cnrMin: -30, cnrMax: 30})
        }
        TestWindBarb {
            id: barbs; objectName: "barbs"
            Layout.fillWidth: true; Layout.fillHeight: true
            configuration: ({heightBins: 1, capacity: 132, columnSeconds: 1, maxHeight: 1500})
        }
    }
    Connections {
        target: source
        function onProfile(values) { profile.updateWS(values) }
        function onCnr(values) { profile.updateCNR(values) }
        function onColumn(frame) { barbs.appendFrame(frame) }
    }
})QML", QUrl());
    std::unique_ptr<QObject> root(component.create());
    if (!root) qFatal("%s", qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    auto *wind = root->findChild<Wind2DItem *>("windSpeed");
    auto *cnr = root->findChild<Wind2DItem *>("cnr");
    auto *barbs = root->findChild<TestWindBarb *>("barbs");
    check(window && wind && cnr && barbs, "QML registered types assemble");
    auto windValues = filled<Array1D<QmlRange>>(0);
    auto cnrValues = filled<Array1D<QmlRange>>(0);
    const std::array values{1., 3., 5., -2., 6., 12., 8., 4.};
    std::copy(values.begin(), values.end(), windValues->begin());
    std::copy(values.begin(), values.end(), cnrValues->begin());
    Q_EMIT source.profile(std::move(windValues));
    Q_EMIT source.cnr(std::move(cnrValues));
    wind->applyHover(3.5);
    check(wind->hover() && wind->hover()->text.contains("45 m") && wind->hover()->text.contains("-2.000"),
          "QML forwards values onto start + k x spacing gates");
    for (int i = 0; i < 90; i += 5) {
        std::vector<std::optional<LinAlg::ColumnVector<3>>> winds;
        for (int k = 0; k < 8; ++k) winds.emplace_back(LinAlg::ColumnVector<3>(3 + k / 5.0, 2 + i / 10.0, 0));
        Q_EMIT source.column(std::make_shared<const ChartFrameFixture>(now - std::chrono::seconds(90 - i), 0.0, 7.5, std::move(winds)));
    }
    check(warnings == 0, "QML forwards typed immutable whole frame without type warnings");
    wait(200);
    Q_EMIT wind->hoverMoved(2.5);
    check(cnr->hover() && cnr->hover()->text.contains("30 m"), "hover links across the pair");
    Q_EMIT wind->hoverEnded();
    check(!cnr->hover(), "hover end links");
    const double fullSpan = wind->yAxis().span();
    const QPointF pos(wind->width() / 2, wind->height() / 2);
    QWheelEvent event(pos, wind->mapToGlobal(pos), {}, QPoint(0, 120), Qt::NoButton,
                      Qt::ControlModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(wind, &event);
    wait(240);
    check(wind->yAxis().span() < fullSpan && wind->yAxis().lo == cnr->yAxis().lo
          && wind->yAxis().hi == cnr->yAxis().hi, "vertical zoom remains linked");
    window->resize(1300, 900);
    wait(80);
    if (app.arguments().contains("--snapshot")) {
        const auto image = window->grabWindow();
        check(!image.isNull() && image.save("wind.png"), "rendered snapshot saved");
    }
    qInfo() << checks << "wind chart checks passed";
    return 0;
}
#include "wind.moc"
