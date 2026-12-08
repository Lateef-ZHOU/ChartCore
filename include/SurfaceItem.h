#pragma once
#include <QVariantMap>
#include <QtQml/qqmlinfo.h>
#include <QtQml/qqml.h>
#include <QtQml/qqmlregistration.h>

#include "SurfaceState.h"
#include "SurfaceAxes.h"
#include "SurfaceData.h"
#include "DAQChartSpecification.h"
#include "Grid2D.h"
#include <QColor>
#include <QFile>
#include <QMouseEvent>
#include <QQuickRhiItem>
#include <QQuickWindow>
#include <QVariant>
#include <QWheelEvent>
#include <rhi/qrhi.h>
#include <array>
#include <functional>
#include <memory>
#include <limits>
#include <ranges>
#include <span>

namespace SurfaceRenderDetail {
// 固定超采样策略：同时过滤曲面轮廓与片元网线，不提供运行时模式选择。
inline constexpr int kSupersampleScale = 2;

inline QShader loadShader(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader: %s", qPrintable(path));
    const QShader shader = QShader::fromSerialized(file.readAll());
    if (!shader.isValid())
        qFatal("Invalid shader: %s", qPrintable(path));
    return shader;
}

// 渲染线程同步时从所属曲面取的一份显示快照（GUI 线程此刻阻塞，回调可直接读曲面状态）。
struct SurfaceFrame
{
    PreparedSurface surface;
    SurfaceCamera camera;
    QColor background, foreground;
    QSizeF outputSize; // 设备像素
};

class SurfaceRenderer final : public QQuickRhiItemRenderer
{
public:
    SurfaceRenderer(std::shared_ptr<SurfaceRenderStats> stats, std::function<SurfaceFrame()> snapshot)
        : stats_(std::move(stats)), snapshot_(std::move(snapshot))
    { ++stats_->created; }
    ~SurfaceRenderer() override { ++stats_->destroyed; }

protected:
    void initialize(QRhiCommandBuffer *) override
    {
        if (rhi_ != rhi()) {
            pipeline_.reset();
            pass_.reset();
            bindings_.reset();
            uniform_.reset();
            heights_.reset();
            positions_.reset();
            indices_.reset();
            rhi_ = rhi();
            uploaded_ = 0;
            meshAxes_.reset();
            stats_->backend = static_cast<int>(rhi_->backend());
            stats_->timestampsSupported = rhi_->isFeatureSupported(QRhi::Timestamps);

        }
        if (!uniform_) {
            uniform_.reset(rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 112));
            if (!uniform_->create())
                qFatal("Surface buffer creation failed");
            bindings_.reset(rhi_->newShaderResourceBindings());
            bindings_->setBindings({QRhiShaderResourceBinding::uniformBuffer(0,
                QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, uniform_.get())});
            if (!bindings_->create())
                qFatal("Surface bindings creation failed");
        }
        const auto *targetPass = renderTarget()->renderPassDescriptor();
        if (pipeline_ && (!pass_->isCompatible(targetPass) || samples_ != renderTarget()->sampleCount()))
            pipeline_.reset();
        if (!pipeline_) {
            pass_.reset(targetPass->newCompatibleRenderPassDescriptor());
            samples_ = renderTarget()->sampleCount();
            pipeline_.reset(rhi_->newGraphicsPipeline());
            pipeline_->setShaderStages({
                {QRhiShaderStage::Vertex, loadShader(QStringLiteral(":/shaders/surface.vert.qsb"))},
                {QRhiShaderStage::Fragment, loadShader(QStringLiteral(":/shaders/surface.frag.qsb"))}
            });
            QRhiVertexInputLayout layout;
            layout.setBindings({{sizeof(float)}, {2 * sizeof(float)}});
            layout.setAttributes({{0, 0, QRhiVertexInputAttribute::Float, 0}, {1, 1, QRhiVertexInputAttribute::Float2, 0}});
            pipeline_->setVertexInputLayout(layout);
            pipeline_->setTopology(QRhiGraphicsPipeline::Triangles);
            pipeline_->setCullMode(QRhiGraphicsPipeline::None);
            pipeline_->setDepthTest(true);
            pipeline_->setDepthWrite(true);
            pipeline_->setSampleCount(samples_);
            pipeline_->setShaderResourceBindings(bindings_.get());
            pipeline_->setRenderPassDescriptor(pass_.get());
            if (!pipeline_->create())
                qFatal("Surface pipeline creation failed");
        }
    }

    void synchronize(QQuickRhiItem *) override
    {
        const qint64 start = stats_->measuring.load() ? surfaceNowNs() : 0;
        auto frame = snapshot_();
        surface_ = std::move(frame.surface);
        camera_ = frame.camera;
        background_ = frame.background;
        foreground_ = frame.foreground;
        outputSize_ = frame.outputSize;
        syncNs_ = start ? surfaceNowNs() - start : 0;
    }

    void render(QRhiCommandBuffer *commands) override
    {
        const bool measuring = stats_->measuring.load();
        const qint64 start = measuring ? surfaceNowNs() : 0;
        SurfaceTiming timing;
        timing.syncNs = syncNs_;
        // QRhi 返回延迟的整窗 GPU 时间，不能当作本曲面独占时间或当前帧耗时。
        if (measuring && stats_->timestampsSupported.load())
            timing.delayedWindowGpuMs = commands->lastCompletedGpuTime() * 1000.0;
        auto *updates = rhi_->nextResourceUpdateBatch();
        const auto &axes = *surface_.axes;
        const bool hasSurface = !surface_.heights.isEmpty() && surface_.heights.size() == axes.pointCount();
        if (hasSurface && (!meshAxes_ || *meshAxes_ != axes)) {
            meshAxes_ = surface_.axes;
            indexCount_ = (axes.rows - 1) * (axes.columns - 1) * 6;
            heights_.reset(rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, axes.pointCount() * sizeof(float)));
            positions_.reset(rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, axes.pointCount() * 2 * sizeof(float)));
            indices_.reset(rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, indexCount_ * sizeof(quint32)));
            if (!heights_->create() || !positions_->create() || !indices_->create())
                qFatal("Surface grid buffer creation failed");
            QVector<float> xy;
            QVector<quint32> indices;
            xy.reserve(axes.pointCount() * 2);
            indices.reserve(indexCount_);
            for (int row = 0; row < axes.rows; ++row) {
                const float y = static_cast<float>(2 * axes.rowFraction(row) - 1);
                for (int col = 0; col < axes.columns; ++col) {
                    xy.append(2.0f * col / (axes.columns - 1) - 1.0f);
                    xy.append(y);
                    if (row + 1 < axes.rows && col + 1 < axes.columns) {
                        const auto a = static_cast<quint32>(row * axes.columns + col);
                        const auto b = a + axes.columns;
                        indices.append({a, a + 1, b, a + 1, b + 1, b});
                    }
                }
            }
            updates->uploadStaticBuffer(positions_.get(), xy.constData());
            updates->uploadStaticBuffer(indices_.get(), indices.constData());
            uploaded_ = 0;
        }
        if (hasSurface && uploaded_ != surface_.revision) {
            const qint64 uploadStart = measuring ? surfaceNowNs() : 0;
            const int bytes = axes.pointCount() * sizeof(float);
            updates->updateDynamicBuffer(heights_.get(), 0, bytes, surface_.heights.constData());
            timing.uploadEnqueueNs = measuring ? surfaceNowNs() - uploadStart : 0;
            uploaded_ = surface_.revision;
            ++stats_->uploads;
            stats_->uploadedBytes += bytes;
        }
        const QSize size = renderTarget()->pixelSize();
        const QMatrix4x4 matrix = rhi_->clipSpaceCorrMatrix()
            * camera_.projection(static_cast<float>(outputSize_.width() / outputSize_.height())) * camera_.view();
        std::array<float, 28> uniforms{};
        std::copy_n(matrix.constData(), 16, uniforms.begin());
        uniforms[16] = kSurfaceSize.x();
        uniforms[17] = kSurfaceSize.y();
        uniforms[18] = kSurfaceSize.z();
        if (hasSurface) {
            const auto step = surfaceMeshStep(axes, kSurfaceSize);
            uniforms[20] = (axes.columns - 1) / step.x();
            uniforms[21] = (axes.rows - 1) / step.y();
        }
        // 导数来自高分辨率目标，换回最终物理像素后再决定线宽和过密淡出。
        // 使用实际附件尺寸，包含 Qt 的最小纹理尺寸与像素取整。
        uniforms[22] = static_cast<float>(size.width() / outputSize_.width());
        uniforms[23] = static_cast<float>(size.height() / outputSize_.height());
        uniforms[24] = foreground_.redF();
        uniforms[25] = foreground_.greenF();
        uniforms[26] = foreground_.blueF();
        uniforms[27] = foreground_.alphaF();
        updates->updateDynamicBuffer(uniform_.get(), 0, sizeof(uniforms), uniforms.data());
        commands->beginPass(renderTarget(), background_, {1.0f, 0}, updates);
        if (hasSurface) {
            commands->setGraphicsPipeline(pipeline_.get());
            commands->setViewport({0.0f, 0.0f, static_cast<float>(size.width()), static_cast<float>(size.height())});
            commands->setShaderResources(bindings_.get());
            const std::array<QRhiCommandBuffer::VertexInput, 2> input{{{heights_.get(), 0}, {positions_.get(), 0}}};
            commands->setVertexInput(0, static_cast<int>(input.size()), input.data(), indices_.get(), 0, QRhiCommandBuffer::IndexUInt32);
            commands->drawIndexed(indexCount_);
            stats_->revision = surface_.revision;
        }
        commands->endPass();
        ++stats_->draws;
        if (measuring) {
            timing.recordNs = surfaceNowNs() - start;
            stats_->recordTiming(timing);
        }
        // 不自激连续绘制；新数据、相机、尺寸或场景恢复由 Item/Qt 请求下一帧。
    }

private:
    std::shared_ptr<const SurfaceGrid> meshAxes_;
    int indexCount_ = 0;
    qint64 syncNs_ = 0;
    const std::shared_ptr<SurfaceRenderStats> stats_;
    QRhi *rhi_ = nullptr;
    std::unique_ptr<QRhiBuffer> positions_, heights_, indices_, uniform_;
    std::unique_ptr<QRhiShaderResourceBindings> bindings_;
    std::unique_ptr<QRhiRenderPassDescriptor> pass_;
    std::unique_ptr<QRhiGraphicsPipeline> pipeline_;
    PreparedSurface surface_;
    SurfaceCamera camera_;
    QColor background_, foreground_;
    QSizeF outputSize_;
    const std::function<SurfaceFrame()> snapshot_;
    quint64 uploaded_ = 0;
    int samples_ = 0;
};
}

// 专用高度面：接收二维线性数组（带斜距与频率两条轴）和 Z 范围，按固定行列补零、钳值并生成显示快照。
// 相机、坐标与 GPU 资源属于显示层；窗口是否可见由 QML 控制层决定，不在此监听业务源。
class SurfaceItem : public QQuickRhiItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantMap configuration READ configuration WRITE setConfiguration REQUIRED)
public:
    explicit SurfaceItem(QQuickItem *parent = nullptr)
        : QQuickRhiItem(parent), axisItem_(new SurfaceAxesItem(this))
    {
        connect(this, &QQuickItem::widthChanged, this, &SurfaceItem::syncAxes);
        connect(this, &QQuickItem::heightChanged, this, &SurfaceItem::syncAxes);
        setAcceptedMouseButtons(Qt::LeftButton);
        setSmooth(true); // Qt 合成时线性缩小超采样纹理。
        syncTargetSize();
        connect(this, &QQuickItem::paletteChanged, this, &SurfaceItem::syncPalette);
        syncPalette();
    }
    // 完整配置在创建期交入，运行期可单独调整斜距轴。
    QVariantMap configuration() const
    {
        QVariantMap result{{"rows", axes_->rows}, {"columns", axes_->columns}, {"rowStart", axes_->rowStart}, {"rowStep", axes_->rowStep},
                           {"columnStart", axes_->columnStart}, {"columnStep", axes_->columnStep}};
        if (!axes_->rowEdges.empty()) result.insert("rowEdges", QVariant::fromValue(StaticRangeEdges{axes_->rowEdges}));
        return result;
    }
    void setConfiguration(const QVariantMap &value)
    {
        if (isComponentComplete())
        {
            qmlWarning(this) << "Chart configuration is creation-only.";
            return;
        }
        if (!configureGrid(value)) qFatal("Invalid surface grid.");
    }

    // 控制器更新斜距轴后用最新谱重新准备显示快照。
    Q_INVOKABLE bool setDistanceRange(const QVariantMap &range)
    {
        auto grid = configuration();
        grid["rows"] = range.value("rows");
        grid["rowStart"] = range.value("rangeStart");
        grid["rowStep"] = range.value("gateSpacing", 1.0);
        grid["rowEdges"] = range.value("rangeEdges");
        return configureGrid(grid);
    }

    // 首帧前只生成显示零平面，不分配虚构的业务功率谱。
    Q_INVOKABLE bool setEmptyData(double low, double high) { return setValues({}, low, high); }

    template<Grid2DLike Grid>
    bool setSpectrum(const std::shared_ptr<const Grid> &values, double low, double high)
    {
        return values && setSpectrum<Grid>({values->begin(), values->size()}, {}, low, high);
    }

    // 两段已有数据在绘图数值入口顺次借读，共用同一份静态行列规格。
    template<Grid2DLike Grid>
    bool setSpectrum(std::span<const double> first, std::span<const double> second, double low, double high)
    {
        using Range = typename Grid::RowAxisType;
        using Frequency = typename Grid::ColumnAxisType;
        static_assert(LinearMappingLike<Frequency>, "绘图列轴暂只支持均匀频率");
        constexpr std::size_t points = Range::count * Frequency::count;
        if (first.size() > points || second.size() != points - first.size()) return false;
        constexpr int rangeCount = static_cast<int>(Range::count);
        if (axes_->rows > rangeCount) return false;
        const auto mask = static_cast<std::size_t>(rangeCount - axes_->rows); // 遮蔽是绘图配置：图上 0 m 对应模型第 mask 门
        // QML 创建配置仍是运行期边界，不能将另一规格的数组按本图尺寸重排。
        if (axes_->columns != static_cast<int>(Frequency::count)
            || axes_->columnStart != Frequency::start || axes_->columnStep != Frequency::step)
            return false;
        if constexpr (LinearMappingLike<Range>)
        {
            if (!axes_->rowEdges.empty() || axes_->rowStart != (mask == 0 ? Range::start : 0.0)
                || axes_->rowStep != Range::step)
                return false;
        }
        else
        {
            const double origin = mask == 0 ? 0.0 : Grid::rowAxis.at(mask);
            const auto expected = std::span{Range::edges}.subspan(mask)
                | std::views::transform([origin](double coordinate) { return coordinate - origin; });
            if (!std::ranges::equal(axes_->rowEdges, expected)) return false;
        }
        const auto skip = mask * Frequency::count;
        const auto firstSkip = std::min(skip, first.size());
        return setValues(first.subspan(firstSkip), low, high, second.subspan(skip - firstSkip));
    }
private:
    bool configureGrid(const QVariantMap &value)
    {
        const auto rowEdges = value.value("rowEdges");
        auto axes = std::make_shared<const SurfaceGrid>(
            value.value("rows").toInt(), value.value("columns").toInt(),
            value.value("rowStart").toDouble(), value.value("rowStep").toDouble(),
            value.value("columnStart").toDouble(), value.value("columnStep").toDouble(),
            rowEdges.value<StaticRangeEdges>().values);
        if (axes->rows < 2 || axes->columns < 2 || qint64(axes->rows) * axes->columns > std::numeric_limits<int>::max() / 6
            || !value.value("rowStart").isValid() || !value.value("columnStart").isValid() || !axes->hasValidAxes()
            || (rowEdges.isValid() && axes->rowEdges.empty()))
            return false;
        axes_ = std::move(axes);
        return true;
    }

    // 已到数值绘制边界，借用仅持续到本次调用结束；原帧由调用方保活。
    bool setValues(std::span<const double> values, double low, double high, std::span<const double> tail = {})
    {
        auto next = prepareSurface(values, axes_, low, high, tail);
        if (!next) return false; // 非有限值不进入 GPU，也不破坏上次有效显示。
        next->revision = surface_.revision + 1;
        surface_ = std::move(*next);
        syncAxes();
        update();
        return true;
    }
public:
    const PreparedSurface &surface() const { return surface_; }
    const SurfaceCamera &camera() const { return camera_; }
    QColor background() const { return background_; }
    QColor foreground() const { return foreground_; }
    std::shared_ptr<SurfaceRenderStats> stats() const { return stats_; }
    Q_INVOKABLE void resetCamera() { camera_ = {}; updateView(); }

protected:
    QQuickRhiItemRenderer *createRenderer() override
    {
        return new SurfaceRenderDetail::SurfaceRenderer(stats_, [this] {
            return SurfaceRenderDetail::SurfaceFrame{surface_, camera_, background_, foreground_,
                                                     size() * window()->effectiveDevicePixelRatio()};
        });
    }
    void geometryChange(const QRectF &geometry, const QRectF &oldGeometry) override
    {
        QQuickRhiItem::geometryChange(geometry, oldGeometry);
        if (geometry.size() != oldGeometry.size())
            syncTargetSize();
    }
    void itemChange(ItemChange change, const ItemChangeData &data) override
    {
        QQuickRhiItem::itemChange(change, data);
        if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged)
            syncTargetSize();
    }
    void mousePressEvent(QMouseEvent *event) override { lastMouse_ = event->position(); event->accept(); }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!(event->buttons() & Qt::LeftButton))
            return;
        const QPointF delta = event->position() - lastMouse_;
        lastMouse_ = event->position();
        camera_.rotate(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
        updateView();
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *event) override { event->accept(); }
    void wheelEvent(QWheelEvent *event) override
    {
        camera_.scale(static_cast<float>(event->angleDelta().y()) / 120.0f);
        updateView();
        event->accept();
    }

private:
    void syncAxes() { axisItem_->setView(camera_, surface_, size()); }
    void updateView() { syncAxes(); update(); }
    void syncTargetSize()
    {
        // 固定缓冲尺寸使用物理像素；尺寸、宿主窗口或屏幕 DPR 改变时由 Qt 通知重算。
        const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
        setFixedColorBufferWidth(SurfaceRenderDetail::kSupersampleScale * std::max(1, qRound(width() * dpr)));
        setFixedColorBufferHeight(SurfaceRenderDetail::kSupersampleScale * std::max(1, qRound(height() * dpr)));
    }
    void syncPalette()
    {
        auto *palette = qvariant_cast<QObject *>(property("palette"));
        background_ = palette->property("base").value<QColor>();
        foreground_ = palette->property("text").value<QColor>();
        update();
    }
    std::shared_ptr<const SurfaceGrid> axes_ = std::make_shared<const SurfaceGrid>();
    SurfaceAxesItem *const axisItem_;
    PreparedSurface surface_;
    SurfaceCamera camera_;
    QColor background_, foreground_;
    QPointF lastMouse_;
    const std::shared_ptr<SurfaceRenderStats> stats_ = std::make_shared<SurfaceRenderStats>();
};
