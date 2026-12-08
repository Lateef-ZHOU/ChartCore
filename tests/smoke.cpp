#include "Grid2D.h"
#include "ObjectPolicy.h"
#include "SurfaceItem.h"
#include "Wind2DItem.h"
#include <QEvent>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QDebug>
#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <vector>
#include "AngleChartItem.h"
#include <QtQml/QQmlExtensionPlugin>
Q_IMPORT_QML_PLUGIN(LidarUIPlugin)
Q_IMPORT_QML_PLUGIN(LidarChartsPlugin)
using TestRange = LinearMapping<0.0, 60.0, 4>;
using TestFrequency = LinearMapping<0.0, 1.0, 3>;
namespace
{
template<MappingLike Range>
class TestGrid final : public Grid2D<Range, TestFrequency>
{
public:
    constexpr TestGrid() noexcept = default;
};

template<int Last>
struct SurfaceRowCoordinates final
{
    static constexpr std::size_t size = 4;
    [[nodiscard]] static consteval std::array<double, size> makeCoordinates() noexcept
    { return {10.0, 25.0, 40.0, static_cast<double>(Last)}; }
};
}
using TestSurfaceGrid = TestGrid<TestRange>;
using TestSpectrum = std::shared_ptr<const TestSurfaceGrid>;
using WrongRange = LinearMapping<0.0, 15.0, 4>;
using WrongSurface = TestGrid<WrongRange>;
class TestSurface : public SurfaceItem {
    Q_OBJECT
public:
    explicit TestSurface(QQuickItem *parent = nullptr) : SurfaceItem(parent) {}
    using SurfaceItem::classBegin;
    using SurfaceItem::componentComplete;
    Q_INVOKABLE bool setData(TestSpectrum frame, double low, double high) { return setSpectrum(frame, low, high); }
};
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    qmlRegisterType<TestSurface>("ChartTest", 1, 0, "TestSurface");
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"QML(import QtQuick
import Lidar.Charts
import ChartTest
Item {
    width: 800; height: 600
    SurfaceChart { id: surface; plot: TestSurface { configuration: surface.plotConfiguration } rows: 4; columns: 3; rowStart: 0; rowStep: 60; columnStart: 0; columnStep: 1; maxPower: 100; anchors.fill: parent }
    property var retainedHistory
    function sampleHistory(begin, end) { return angle.worldHistory(begin, end) }
    function receiveHistory(value) { retainedHistory = value }
    function receive(values) { surface.updateSpectrum(values) }
    AngleChartItem {
        id: angle
        anchors.fill: parent
        configuration: ({ capacity: 13200, intervalSeconds: 0.01 })
    }
    Wind2DView {
        id: radial
        windPlot: Wind2DItem { configuration: radial.windConfiguration }
        cnrPlot: Wind2DItem { configuration: radial.cnrConfiguration }
        anchors.fill: parent
        specification: ({ rows: 4, rangeStart: 0, gateSpacing: 60, windMin: -20, windMax: 20, cnrMin: -30, cnrMax: 40 })
    }
})QML", QUrl());
    std::unique_ptr<QObject> object(component.create());
    if (!object) { qCritical() << component.errors(); return 1; }
    auto *plot = object->findChild<TestSurface *>();
    if (!plot || !plot->setData(std::make_shared<const TestSurfaceGrid>(), 0, 100)) return 16;
    const auto revision = plot->surface().revision;
    if (plot->setSpectrum(std::make_shared<const WrongSurface>(), 0, 100)
        || plot->surface().revision != revision) return 17;
    {
        const auto &axes = plot->surface().axes;
        constexpr auto pointCount = static_cast<qsizetype>(TestRange::count * TestFrequency::count);
        const std::array shortFrame{-150.0, -50.0, 150.0};
        const auto fixed = prepareSurface(shortFrame, axes, -100.0, 100.0);
        QVector<float> padded(pointCount, 0.5f);
        padded[0] = 0.0f;
        padded[1] = 0.25f;
        padded[2] = 1.0f;
        if (!fixed || fixed->axes != axes || fixed->zMin != -100.0 || fixed->zMax != 100.0 || fixed->heights != padded) return 20;

        std::array<double, pointCount + 1> longFrame{};
        longFrame.fill(50.0);
        longFrame.back() = std::numeric_limits<double>::infinity();
        const auto truncated = prepareSurface(longFrame, axes, 0.0, 100.0);
        if (!truncated || truncated->heights != QVector<float>(pointCount, 0.5f)) return 21;

        const auto automatic = prepareSurface(shortFrame, axes, 9.0, 9.0);
        if (!automatic || automatic->zMin != -150.0 || automatic->zMax != 150.0
            || automatic->heights.front() != 0.0f || automatic->heights[2] != 1.0f
            || automatic->heights.back() != 0.5f) return 22;
        const auto samples = std::span<const double>{shortFrame};
        const auto segmented = prepareSurface(samples.first(1), axes, 9.0, 9.0, samples.subspan(1));
        if (!segmented || segmented->zMin != automatic->zMin || segmented->zMax != automatic->zMax
            || segmented->heights != automatic->heights) return 30;
    }
    const std::vector originalEdges{0.0, 15.0, 40.0};
    std::optional<PreparedSurface> retainedSurface;
    {
        using MaskedGrid = TestGrid<MonotonicTableMapping<SurfaceRowCoordinates<65>>>;
        using MismatchedGrid = TestGrid<MonotonicTableMapping<SurfaceRowCoordinates<66>>>;
        TestSurface masked;
        masked.classBegin();
        QVariantMap configuration{{"rows", 3}, {"columns", 3}, {"rowStart", 0.0},
            {"columnStart", TestFrequency::start}, {"columnStep", TestFrequency::step},
            {"rowEdges", QVariant::fromValue(StaticRangeEdges{originalEdges})}};
        masked.setConfiguration(configuration);

        auto spectrum = std::make_shared<MaskedGrid>();
        auto next = spectrum->begin();
        for (double value : {100.0, 25.0, 50.0, 75.0})
            next = std::fill_n(next, TestFrequency::count, value);
        const QVector<float> expected{0.25f, 0.25f, 0.25f, 0.5f, 0.5f, 0.5f, 0.75f, 0.75f, 0.75f};
        if (!masked.setSpectrum<MaskedGrid>(spectrum, 0, 100) || masked.surface().heights != expected) return 18;
        retainedSurface.emplace(masked.surface());
        if (!masked.setSpectrum<MaskedGrid>(spectrum, 0, 100)
            || masked.surface().axes != retainedSurface->axes) return 24;

        const auto maskedRevision = masked.surface().revision;
        auto mismatch = std::make_shared<MismatchedGrid>();
        std::fill(mismatch->begin(), mismatch->end(), 90.0);
        if (masked.setSpectrum<MismatchedGrid>(mismatch, 0, 100) || masked.surface().revision != maskedRevision
            || masked.surface().heights != expected) return 19;

        auto invalid = std::make_shared<MaskedGrid>();
        std::fill(invalid->begin(), invalid->end(), 90.0);
        for (double sample : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
            (*invalid)[invalid->size() - 1] = sample;
            if (masked.setSpectrum<MaskedGrid>(invalid, 0, 100) || masked.surface().revision != maskedRevision
                || masked.surface().heights != expected) return 23;
        }

        configuration.insert("rowEdges", QVariant::fromValue(StaticRangeEdges{{0.0, 15.0, 41.0}}));
        masked.setConfiguration(configuration);
        masked.componentComplete();
        if (!masked.setSpectrum<MismatchedGrid>(mismatch, 0, 100)
            || masked.surface().axes == retainedSurface->axes || masked.surface().axes->rowPosition(2) != 41.0
            || retainedSurface->axes->rowEdges != originalEdges) return 25;
    }
    if (retainedSurface->axes->rowEdges != originalEdges) return 26;
    auto frame = std::make_shared<TestSurfaceGrid>();
    std::fill(frame->begin(), frame->end(), 7.0);
    const double *address = &(*frame)[0];
    std::weak_ptr<const TestSurfaceGrid> weak = frame;
    {
        // 排队消息先保活，QML 隐藏页随后接管同一只读份额。
        const QVariant value = QVariant::fromValue(TestSpectrum(std::move(frame)));
        if (!QMetaObject::invokeMethod(object.get(), "receive", Qt::QueuedConnection, Q_ARG(QVariant, value))) return 2;
    }
    if (frame || weak.expired()) return 3;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    auto *state = object->findChild<QObject *>("surfaceState");
    if (!state) return 4;
    {
        const auto retained = state->property("raw").value<TestSpectrum>();
        if (!retained || &(*retained)[0] != address || (*retained)[5] != 7) return 5;
    }
    // 替换时旧份额由 QML/JS 释放；不留下按值帧或第二份大数组。
    const QVariant empty = QVariant::fromValue(TestSpectrum{});
    if (!QMetaObject::invokeMethod(object.get(), "receive", Q_ARG(QVariant, empty))) return 6;
    engine.collectGarbage();
    if (!weak.expired()) return 7;
    auto *angle = object->findChild<AngleChartItem *>();
    if (!angle) return 8;
    const RxTime at = std::chrono::system_clock::now();
    angle->append(at, 0, 0, 40, 20);
    QVariant sampled;
    if (!QMetaObject::invokeMethod(object.get(), "sampleHistory", Q_RETURN_ARG(QVariant, sampled),
            Q_ARG(QVariant, QVariant::fromValue(at)), Q_ARG(QVariant, QVariant::fromValue(at)))) return 15;
    auto history = sampled.value<WorldPoseHistoryPtr>();
    sampled.clear();
    if (!history || history->size() != 1) return 9;
    const auto *poseAddress = history->data();
    std::weak_ptr<const WorldPoseHistory> poseWeak = history;
    {
        const QVariant value = QVariant::fromValue(std::move(history));
        if (!QMetaObject::invokeMethod(object.get(), "receiveHistory", Qt::QueuedConnection, Q_ARG(QVariant, value))) return 10;
    }
    // 排队份额脱离源图窗仍保活，QML 取回也必须是同一窗口数组。
    delete angle;
    if (poseWeak.expired()) return 11;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    {
        const auto retained = object->property("retainedHistory").value<WorldPoseHistoryPtr>();
        if (!retained || retained->data() != poseAddress || retained->front().second.azimuth() != 40) return 12;
    }
    const QVariant noHistory = QVariant::fromValue(WorldPoseHistoryPtr{});
    if (!QMetaObject::invokeMethod(object.get(), "receiveHistory", Q_ARG(QVariant, noHistory))) return 13;
    engine.collectGarbage();
    if (!poseWeak.expired()) return 14;
    return 0;
}

static_assert(StationaryObject<TestSurfaceGrid>);
static_assert(ValueObject<SurfaceRowCoordinates<65>>);

#include "smoke.moc"
