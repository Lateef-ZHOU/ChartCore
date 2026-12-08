#pragma once

#include "Array1D.h"
#include "ChartTicks.h"
#include "ChartTypes.h"
#include "DAQChartSpecification.h"
#include "ObjectPolicy.h"
#include "QuickChartItem.h"
#include "TimeAxis.h"
#include "WallClockHistory.h"
#include <QLinearGradient>
#include <QPainter>
#include <QSGVertexColorMaterial>
#include <QVariantMap>
#include <QtQml/qqmlinfo.h>
#include <QtQml/qqmlregistration.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// 按视口像素划分时间桶，每行为通道给出的斜距门。Qt 数据入口由具体通道提供。
class RadialWindHeatmapItem : public QuickChartItem
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("由具体通道图窗实现")
    Q_PROPERTY(QVariantMap configuration READ configuration WRITE setConfiguration REQUIRED)

public:
    explicit RadialWindHeatmapItem(QQuickItem *parent = nullptr) : QuickChartItem(16.0, 1, parent)
    {
        xAxis_.title = QStringLiteral("时间");
        yAxis_.title = QStringLiteral("斜距 (m)");
        timeAxis_.initialize(xAxis_, 1.0, std::nullopt);
    }

    DISABLE_COPY_MOVE(RadialWindHeatmapItem)

    [[nodiscard]] QVariantMap configuration() const
    {
        QVariantMap result{{"capacity", capacity_}, {"intervalSeconds", timeAxis_.intervalSeconds()},
                           {"maximumSpeed", maximumSpeed_}, {"rangeMask", rangeMask_}};
        if (gateEdges_.empty())
            return result;
        const auto gateEnd = gateEdges_.end() - 1;
        result.insert("rows", static_cast<int>(gateEdges_.size() - 1));
        result.insert("rangeStart", gateEdges_.front());
        result.insert("rangeStop", *(gateEnd - 1));
        result.insert("lastGateEnd", *gateEnd);
        if (gateSpacing_ > 0.0)
            result.insert("gateSpacing", gateSpacing_);
        else
            result.insert("rangeEdges", QVariant::fromValue(StaticRangeEdges{
                std::vector<double>(gateEdges_.begin(), gateEnd)}));
        return result;
    }

    void setConfiguration(const QVariantMap &value)
    {
        if (isComponentComplete()) {
            qmlWarning(this) << "Chart configuration is creation-only.";
            return;
        }
        configure(value);
    }

    Q_INVOKABLE bool setDistanceRange(const QVariantMap &range)
    {
        const auto rows = range.value("rows").toInt();
        const auto mask = range.value("rangeMask").toInt();
        if (!history_ || qint64(rows) + mask != qint64(gateEdges_.size() - 1) + rangeMask_
            || !configureDistanceRange(range, capacity_))
            return false;
        clearHover();
        dataChanged();
        return true;
    }

    // 历史共享完整原帧，绘制时按当前遮蔽取可见后缀。
    template<MappingLike Range>
    [[nodiscard]] bool appendColumn(RxTime begin, RxTime end, const std::shared_ptr<const Array1D<Range>> &frame)
    {
        if (!history_ || !frame || begin >= end
            || (!history_->empty() && begin < static_cast<const RxTime &>(history_->back())))
            return false;
        const auto gates = gateEdges_.size() - 1;
        const auto mask = static_cast<std::size_t>(rangeMask_);
        if (mask >= Range::count || gates != Range::count - mask)
            return false;
        if constexpr (LinearMappingLike<Range>) {
            if (!(gateSpacing_ > 0.0) || gateSpacing_ != Range::step
                || gateEdges_.front() != (mask == 0 ? Range::start : 0.0))
                return false;
        } else {
            if (gateSpacing_ > 0.0)
                return false;
            const double origin = mask == 0 ? 0.0 : Array1D<Range>::axis.at(mask);
            for (std::size_t gate = 0; gate < gates; ++gate)
                if (Array1D<Range>::axis.at(mask + gate) - origin != gateEdges_[gate]) return false;
        }

        std::shared_ptr<const double[]> values(frame, std::addressof((*frame)[0]));
        if (!history_->append({end, {begin, std::move(values)}}))
            return false;
        dataChanged();
        return true;
    }

protected:
    explicit RadialWindHeatmapItem(const QVariantMap &configuration, QQuickItem *parent = nullptr)
        : RadialWindHeatmapItem(parent)
    { configure(configuration); }

    ~RadialWindHeatmapItem() override = default;

    int drawMarks(QSGNode *clip, int firstIndex, const QRectF &plot) override
    {
        while (clip->childCount() <= firstIndex) {
            auto *node = new QSGGeometryNode;
            auto *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 3);
            geometry->setDrawingMode(QSGGeometry::DrawTriangles);
            node->setGeometry(geometry);
            node->setFlag(QSGNode::OwnsGeometry);
            auto *material = new QSGVertexColorMaterial;
            // Qt 合批会为整张热图生成 16 位索引，超过 65535 个顶点后索引会回绕。
            material->setFlag(QSGMaterial::NoBatching);
            node->setMaterial(material);
            node->setFlag(QSGNode::OwnsMaterial);
            clip->appendChildNode(node);
        }
        auto *node = static_cast<QSGGeometryNode *>(clip->childAtIndex(firstIndex));
        auto &geometry = *node->geometry();
        const int written = fillVisibleCells(geometry, plot);
        if (written == 0) {
            // 保留着色节点的位置，避免和父类的悬停线节点混用。
            auto *vertices = geometry.vertexDataAsColoredPoint2D();
            for (int i = 0; i < 3; ++i)
                vertices[i].set(-1.0f, -1.0f, 0, 0, 0, 0);
        }
        geometry.setVertexCount(std::max(3, written));
        node->markDirty(QSGNode::DirtyGeometry);
        return 1;
    }

    void paintMarkLabels(QPainter *painter, const QRectF &plot) const override
    {
        if (plot.width() < 130 || plot.height() < 44)
            return;
        const QRectF key(plot.right() - 118.0, plot.top() + 6.0, 112.0, 32.0);
        const QRectF bar(key.left() + 4.0, key.top() + 4.0, key.width() - 8.0, 8.0);
        painter->fillRect(key, background());
        QLinearGradient gradient(bar.topLeft(), bar.topRight());
        for (int stop = 0; stop <= 4; ++stop) {
            const double fraction = stop / 4.0;
            gradient.setColorAt(fraction, colorAt(fraction));
        }
        painter->fillRect(bar, gradient);
        painter->setPen(foreground());
        const QRectF labels(bar.left(), bar.bottom(), bar.width(), 16.0);
        painter->drawText(labels, Qt::AlignLeft, QStringLiteral("0"));
        painter->drawText(labels, Qt::AlignRight, QStringLiteral("%1 m/s").arg(maximumSpeed_));
    }

private:
    struct ColumnData
    {
        RxTime begin;
        std::shared_ptr<const double[]> values;
    };
    static_assert(ValueObject<ColumnData>);
    using Column = WallClockElement<ColumnData>;
    using History = WallClockHistory<Column>;
    static constexpr int kVerticesPerCell = 6;
    // 每帧至多形成一段独占桶，每个共用桶里至少结束一帧。
    static constexpr int kTimeCellsPerFrame = 2;

    void configure(const QVariantMap &value)
    {
        const int capacity = value.value("capacity").toInt();
        const double interval = value.value("intervalSeconds").toDouble();
        const double maximumSpeed = value.value("maximumSpeed", 24.0).toDouble();
        if (capacity < 1 || !std::isfinite(interval) || !(interval > 0.0)
            || !std::isfinite(maximumSpeed) || !(maximumSpeed > 0.0) || !configureDistanceRange(value, capacity))
            qFatal("Invalid radial wind heatmap configuration.");
        history_ = std::make_unique<History>(static_cast<std::size_t>(capacity));
        capacity_ = capacity;
        maximumSpeed_ = maximumSpeed;
        timeAxis_.resetEmptyAnchor();
        timeAxis_.initialize(xAxis_, interval, std::nullopt);
    }

    bool configureDistanceRange(const QVariantMap &value, int capacity)
    {
        const int rows = value.value("rows").toInt();
        const int rangeMask = value.value("rangeMask").toInt();
        bool validEnd = false;
        const double lastGateEnd = value.value("lastGateEnd").toDouble(&validEnd);
        bool validStart = false;
        const double start = value.value("rangeStart").toDouble(&validStart);
        if (rows < 1 || rangeMask < 0
            || rows > std::numeric_limits<int>::max() / kVerticesPerCell / kTimeCellsPerFrame / capacity
            || !validStart || !validEnd || (rangeMask > 0 && start != 0.0))
            return false;

        const auto rangeEdges = value.value("rangeEdges");
        auto edges = rangeEdges.value<StaticRangeEdges>().values;
        double spacing = 0.0;
        if (!rangeEdges.isValid()) {
            spacing = value.value("gateSpacing").toDouble();
            if (!std::isfinite(spacing) || !(spacing > 0.0))
                return false;
            edges.reserve(static_cast<std::size_t>(rows) + 1);
            for (int gate = 0; gate < rows; ++gate)
                edges.push_back(start + static_cast<double>(gate) * spacing);
        }
        if (edges.size() != static_cast<std::size_t>(rows) || edges.front() != start)
            return false;
        edges.push_back(lastGateEnd);
        if (!std::ranges::all_of(edges, [](double v) { return std::isfinite(v); })
            || std::ranges::adjacent_find(edges, std::greater_equal<double>{}) != edges.end()
            || !std::isfinite(edges.back() - edges.front()))
            return false;

        rangeMask_ = rangeMask;
        gateSpacing_ = spacing;
        gateEdges_ = std::move(edges);
        yAxis_.lo = gateEdges_.front();
        yAxis_.hi = gateEdges_.back();
        return true;
    }

    [[nodiscard]] static double seconds(RxTime time)
    { return std::chrono::duration<double>(time.time_since_epoch()).count(); }

    [[nodiscard]] TimeAxis::SampleRange sampleTimeRange() const
    {
        if (!history_ || history_->empty())
            return std::nullopt;
        return std::pair{seconds(history_->at(0).begin), seconds(history_->back())};
    }

    [[nodiscard]] std::pair<double, double> boundsX(double, double) const override
    { return timeAxis_.bounds(sampleTimeRange()); }
    [[nodiscard]] double fullSpanX() const override { return timeAxis_.fullSpan(sampleTimeRange()); }

    [[nodiscard]] std::pair<double, double> boundsY(double, double) const override
    { return gateEdges_.empty() ? std::pair{0.0, 1.0} : std::pair{gateEdges_.front(), gateEdges_.back()}; }
    [[nodiscard]] double fullSpanY() const override
    {
        const auto [lo, hi] = boundsY(0.0, 0.0);
        return hi - lo;
    }

    [[nodiscard]] QList<AxisText> ticksX(double lo, double hi, int target) const override
    { return ChartTicks::clock(lo, hi, target); }
    [[nodiscard]] QList<AxisText> ticksY(double lo, double hi, int target) const override
    { return ChartTicks::decimal(lo, hi, target); }

    [[nodiscard]] static QColor colorAt(double fraction)
    { return QColor::fromHsvF(static_cast<float>((240.0 / 360.0) * (1.0 - fraction)), 0.85f, 0.95f); }

    [[nodiscard]] int fillVisibleCells(QSGGeometry &geometry, const QRectF &plot) const
    {
        if (!history_ || history_->empty() || plot.isEmpty() || !(xAxis_.span() > 0.0) || !(yAxis_.span() > 0.0))
            return 0;

        // 极近的视口中，桶长至少为 epoch 秒在该处的浮点间距，保证桶号能递增。
        const double maxTime = std::max(std::abs(xAxis_.lo), std::abs(xAxis_.hi));
        const double timeStep = std::nextafter(maxTime, std::numeric_limits<double>::infinity()) - maxTime;
        const double binWidth = std::max(binX(xAxis_.span()), timeStep);
        const auto binOf = [binWidth](double time) { return std::floor(time / binWidth); };
        const double firstBin = binOf(xAxis_.lo);
        const double lastBin = std::ceil(xAxis_.hi / binWidth);

        // 边缘一桶也按完整区间取数据，平移时交给父类裁剪。
        const auto firstColumn = std::upper_bound(history_->begin(), history_->end(), firstBin * binWidth,
            [](double left, const Column &column) { return left < seconds(column); });
        const auto lastColumn = std::lower_bound(firstColumn, history_->end(), lastBin * binWidth,
            [](const Column &column, double right) { return seconds(column.begin) < right; });
        const auto firstGate = std::max<std::ptrdiff_t>(0,
            std::upper_bound(gateEdges_.begin(), gateEdges_.end(), yAxis_.lo) - gateEdges_.begin() - 1);
        const auto lastGate = std::min(static_cast<std::ptrdiff_t>(gateEdges_.size() - 1),
            std::lower_bound(gateEdges_.begin(), gateEdges_.end(), yAxis_.hi) - gateEdges_.begin());
        if (firstColumn == lastColumn || firstGate >= lastGate)
            return 0;

        const double timeCells = std::min(lastBin - firstBin,
            kTimeCellsPerFrame * static_cast<double>(lastColumn - firstColumn));
        const auto vertexLimit = static_cast<int>(timeCells) * static_cast<int>(lastGate - firstGate) * kVerticesPerCell;
        if (vertexLimit > geometry.vertexCount())
            geometry.allocate(vertexLimit);
        auto *vertices = geometry.vertexDataAsColoredPoint2D();

        std::vector<float> gatePixels;
        gatePixels.reserve(static_cast<std::size_t>(lastGate - firstGate + 1));
        for (auto gate = firstGate; gate <= lastGate; ++gate)
            gatePixels.push_back(static_cast<float>(yAxis_.toPixel(gateEdges_[gate], plot.bottom(), plot.top())));
        const auto firstValue = static_cast<std::size_t>(rangeMask_ + firstGate);

        int written = 0;
        const auto paint = [&](double from, double to, const auto &speedAt) {
            const auto left = static_cast<float>(xAxis_.toPixel(from, plot.left(), plot.right()));
            const auto right = static_cast<float>(xAxis_.toPixel(to, plot.left(), plot.right()));
            if (!(right > left)) return;
            for (std::size_t i = 1; i < gatePixels.size(); ++i) {
                const float bottom = gatePixels[i - 1], top = gatePixels[i];
                const double speed = speedAt(firstValue + i - 1);
                if (std::isfinite(speed) && bottom > top) {
                    const auto color = colorAt(std::min(speed / maximumSpeed_, 1.0));
                    writeCell(vertices + written, left, right, top, bottom, color);
                    written += kVerticesPerCell;
                }
            }
        };

        std::vector<std::pair<const double *, double>> overlaps;
        auto column = firstColumn;
        for (double bin = firstBin; bin < lastBin && column != lastColumn;) {
            bin = std::max(bin, binOf(seconds(column->begin)));
            const auto next = column + 1;
            const double nextBin = next == lastColumn ? lastBin : binOf(seconds(next->begin));
            const double singleEnd = std::min(std::ceil(seconds(*column) / binWidth), nextBin);
            if (bin < singleEnd) {
                // 朝同一帧取值的连续桶合并成一列，放大长帧时也只画一份门。
                paint(bin * binWidth, singleEnd * binWidth,
                      [&](std::size_t gate) { return std::abs(column->values[gate]); });
                bin = singleEnd;
            } else {
                const double from = bin * binWidth;
                const double to = (bin + 1.0) * binWidth;
                overlaps.clear();
                for (auto part = column; part != lastColumn && seconds(part->begin) < to; ++part)
                    overlaps.emplace_back(part->values.get(),
                        std::min(to, seconds(*part)) - std::max(from, seconds(part->begin)));
                paint(from, to, [&](std::size_t gate) {
                    double observed = 0.0, mean = 0.0;
                    for (const auto &[values, duration] : overlaps) {
                        if (const double speed = std::abs(values[gate]); std::isfinite(speed)) {
                            observed += duration;
                            mean = std::lerp(mean, speed, duration / observed);
                        }
                    }
                    return observed > 0.0 ? mean : std::numeric_limits<double>::quiet_NaN();
                });
                ++bin;
            }
            while (column != lastColumn && seconds(*column) <= bin * binWidth)
                ++column;
        }
        return written;
    }

    static void writeCell(QSGGeometry::ColoredPoint2D *vertices, float left, float right,
                          float top, float bottom, const QColor &color)
    {
        const auto r = static_cast<unsigned char>(color.red());
        const auto g = static_cast<unsigned char>(color.green());
        const auto b = static_cast<unsigned char>(color.blue());
        vertices[0].set(left, bottom, r, g, b, 255);
        vertices[1].set(right, bottom, r, g, b, 255);
        vertices[2].set(left, top, r, g, b, 255);
        vertices[3].set(left, top, r, g, b, 255);
        vertices[4].set(right, bottom, r, g, b, 255);
        vertices[5].set(right, top, r, g, b, 255);
    }

    TimeAxis timeAxis_;
    std::vector<double> gateEdges_;
    std::unique_ptr<History> history_;
    int capacity_ = 0;
    int rangeMask_ = 0;
    double gateSpacing_ = 0.0;
    double maximumSpeed_ = 24.0;
};

static_assert(StationaryObject<RadialWindHeatmapItem>);
