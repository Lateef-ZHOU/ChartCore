## 2026-12-08 时间图采样和风廓线历史（用户定）

角度图可在创建配置中用 `sampleIntervalMs` 指定最小入图间隔，取样沿用回报携带的时间戳。风廓线图可配置 `historySeconds`，新帧入图后释放早于保留时段的共享帧，时间窗的终点为该帧时刻。`capacity` 仍给出历史条数上限。

Windows Release、公开头编译和 ChartCore CTest 4/4 通过。回归用合成时刻核对 100 Hz 输入的 100 ms 取样、容量覆盖、风廓线 24 小时边界及过期帧释放。

## 时间图的横轴范围（2026-12-01 用户定）

时间图按 `capacity` 保留点数。空图使用进入空态时刻作为右端，单点使用该样本时刻作为右端，两者都向前显示一个名义采样间隔。多点直接显示最早和最新保留时刻之间的跨度。停采后的间隔保留在横轴上，早期样本出环后全幅随之收窄。

角度图、风羽图和遥测图各自持有 `TimeAxis`，提供本图保留样本的首末时刻。`TimeAxis` 管理名义采样间隔、空图时间锚和时间范围，`QuickChartItem` 通过横轴范围接口处理通用视口、缩放、平移和动画。

激光和温控组合图只转发横轴的绝对目标和跟随设置。滚轮发布新目标，拖动在松手时发布目标，各图执行自己的动画。接收目标时不会覆盖本图的样本时间，也不会回发目标信号。

时间轴整理已通过 Windows MSVC Release 构建、公开头独立编译和 CTest 4/4。QML 类型声明仅有源码行号变化，`qmllint` 的三条提示与 3.2.1 基线一致。

## 2026-12-07：运行期调整可见距离门（用户定）

图窗用通道规格创建，控制器可通过 `setDistanceRange()` 更新可见斜距和遮蔽。功率谱用当前选择的谱重画，径向风和 CNR 从保活的完整帧重新取可见值。热图和风羽图沿用完整帧历史，按新遮蔽重绘已有列。曲面继续在图页呈现时准备显示数据。

Windows Release、公开头编译及 ChartCore CTest 4/4 通过。热图回归核对解除遮蔽后现有历史重新显示近端门。首次并行运行的遥测拖动用例未通过，独立复跑和随后的串行全套均通过。QML 检查退出 0，提示涉及具体型号才提供的 `setData` 接口。

## 2026-12-07：径向风热度图（用户定）

`RadialWindHeatmapItem` 复用 `QuickChartItem` 的两轴映射和裁剪，以 `TimeAxis` 和 `WallClockHistory` 管理时间范围和帧历史。调用 `appendColumn(begin, end, frame)` 提交采集起止时刻与只读 `Array1D<Range>`。采集区间按顺序接收，允许首尾相接和断档，重叠区间拒收。

热图使用功率谱、径向风和 CNR 共用的通道规格。图窗创建时接收初始 `rangeMask`、可见门数和坐标，遮蔽后以首个可见门为 0 m。`rangeStop` 给出最后一门起点，`lastGateEnd` 给出该门的实际终点在图上的坐标。均匀轴可用固定门宽算出终点，表轴由通道向 `DAQChartSpecification::make()` 提供实际末门终点，规格会应用同一原点偏移。

风羽和热图共用缩放档位与每桶首值的抽稀函数。两轴按绘图区大小分别选 4 的幂档位。热图的桶边长下限为 4 个逻辑像素，风羽采用约 32.6 个逻辑像素的下限。帧的估算采集起点落在以 epoch 对齐的时间桶，斜距门起点落在以 0 m 对齐的斜距桶。两轴都取各自桶的首个样本。热图用该样本的径向风速绝对值沿两轴铺满矩形桶，无边线与内边距。首值缺测和空桶留白，视口边缘由画布裁剪。

色标上限 `maximumSpeed` 默认 24 m/s，`capacity` 控制保留帧数，`intervalSeconds` 给出空图时间跨度。Qt 调用入口和帧类型登记由具体通道提供。

2026-12-08：热图着色节点使用 `QSGMaterial::NoBatching` 直接绘制无索引顶点。Qt 6.11.2 在 D3D11 的合批路径会用 16 位索引，单节点顶点超过范围时后段色块会截断。离屏 D3D11 验证覆盖 40 列及 300 列、每列 388 门，检查全幅、平移、缩放及断档留白。

Windows MSVC Release 构建、公开头独立编译和 CTest 4/4 通过。合成用例检查均匀轴和表轴的静态遮蔽、归零与末门终点，以及不等门宽、不等时宽、相邻边界、缺测留白、正负同色和历史覆盖后的帧释放。

2026-12-08 双轴抽稀验证（用户定）：Windows MSVC Release、公开头编译和 CTest 4/4 通过。回归覆盖两轴取首值、缺测留白、裁剪和放大后恢复分桶。40 帧、每帧 388 门的用例在 804×1000 像素的绘图区抽稀到 10 列 × 23 行。

2026-12-08 四像素试验（用户定）。Windows MSVC Release、公开头编译和 CTest 4/4 通过。40 帧、每帧 388 门在 640×1000 像素绘图区显示为 40 列 × 91 行，时间桶实测宽 4 个逻辑像素。

## 2026-12-07：角度图历史（用户定）

角度图的 `WallClockHistory` 每条样本保存原始 `RxTime` 和四个角度。绘图按下标取点，悬停直接读同一条样本。重复和倒退的时刻由历史拒收，满环时整条淘汰最旧样本。仿真仍通过 `worldHistory()` 读取按原窗口规则生成的只读快照。

Windows MSVC Release 构建、公开头独立编译和 CTest 4/4 通过。临时绘制探针核对了历史覆盖后的四条折线、缺测断点和悬停读数。`qmllint` 的三条提示与基线一致。

## 通用映射与二维网格的归属

绘图直接使用 Algorithm 的 `AxisMapping.h`、`Array1D.h` 和 `Grid2D.h`。`DataArrays.h` 提供带墙钟时间的风廓线帧。

## 2026-11-26：风廓线帧（用户定）

`TimedArray1D<Range>` 直接公开继承定长风矢量数组和 `std::chrono::system_clock::time_point`。数组长度由距离映射确定，每层为 `std::optional<LinAlg::ColumnVector<3>>`。构建时按层填写，缺测用 `std::nullopt`，静风用零向量。风羽图入环时将测量时刻和原帧的只读共享指针组成 `WallClockElement`，高度按各帧的距离映射乘以缩放系数计算。

## 2026-11-25：共享一维数组的只读存储

`Array1D::shareValues(frame)` 返回底层定长数组的只读共享指针。它和原帧使用同一控制块，最后一个持有者释放时才销毁数组。空帧返回空指针。

## 2026-11-22：单调 Mapping 支持逆映射（用户定）

`LinearMapping` 与 `NonLinearMapping` 新增 `indexAt(coordinate)`，返回坐标对应的分数下标；非单调 `TableMapping` 不提供反查。线性映射将小步长视为常数映射并返回 0，否则按公式反算并钳到 `[0,N]`；非均匀映射先判域外，按首尾距离取端点，域内按单调方向二分。`MonotonicMappingLike` 单独表达该能力。

验证：ChartCore Release 构建通过，CTest 4/4。

## 2026-11-22：Mapping 自带分数下标插值（用户定）

`LinearMapping`、`NonLinearMapping`、`TableMapping` 统一提供 `interpolate(double)`，在相邻点间线性插值，越界取端点，非有限输入返回 NaN；`MappingLike` 同步纳入该接口。各算法不再重复实现分数下标插值。

验证：ChartCore Release 构建通过，CTest 4/4。

## 2026-11-22：二维谱可携带附加列值映射（用户定）

`Grid2D` 增加可省略的第三映射类型，DAQ 使用 `Grid2D<Range, Frequency, Wind>` 将频率轴与对应的下标到风速映射绑定。容器只保存类型，不增加实例数据；普通二维绘图继续使用两参数形式，`SurfaceItem` 对三种形式使用同一接收入口。

验证：ChartCore Release 构建通过，CTest 4/4。

## 2026-11-22：世界指向历史归绘图类型（用户定）

`WorldPoseHistory` 与 `WorldPoseHistoryPtr` 从 FamilyCore 的 `GimbalModel.h` 原样迁入 `ChartTypes.h`。角度图仍是历史生产者，QML 登记和仿真采样链继续使用同一类型；容器策略后续随绘图库框架统一整理，本轮只调整归属。

验证：ChartCore Release 构建通过，CTest 4/4；主程序整编、CTest 8/8 与设备生命周期 8/8 通过。

## 2026-11-20：非均匀距离门图表（用户定）

非均匀径向风和 CNR 共用型号的静态距离门边界，按实际斜距定位、抽稀和拾取。风羽按每列的仰角投影同一距离表，并按投影高度抽稀。功率谱曲面同样按斜距（m）标注，非均匀网格复用静态门边界，使曲面行间距与实际距离成比例。Windows Release CTest 4/4 通过。

2026-12-07：径向风、CNR 和功率谱曲面接收非均匀帧时，直接逐项比较图窗距离坐标与型号静态轴。比较时沿用遮蔽后的坐标偏移，有任何差异就保留上一帧显示。

曲面使用固定 Z 量程时，在一遍内检查输入值、钳位并生成归一化高度。自动量程先扫描极值，再生成高度。短帧补零，超出网格的尾部不读取，网格内有非有限点时保留上一张曲面。

曲面准备和渲染从共享的 `SurfaceGrid` 读取行列数和坐标。渲染器缓存已建 GPU 缓冲对应的网格，按轴变化重建缓冲。

`SurfaceGrid` 直接拥有非均匀行坐标。连续帧共用同一份只读网格，旧快照在图窗重配或销毁后仍保有原坐标。渲染器持有当前网格缓冲对应的只读份额。

## 2026-11-20：轴配置迁入 SurfaceGrid（用户定）

`SurfaceGrid` 从仅含行列数扩充为同时持有两条物理轴的起点与步长，并提供 `hasValidAxes`/`sameAxes`/`rowPosition`/`columnPosition`。功率谱创建配置、显示快照与坐标标注不再引用 Algorithm 的 `LinearArray2D`；`LinearSpectrumPtr` 替换为 `std::shared_ptr<const SurfaceGrid>`。数值仍通过 `std::span<const double>` 传入，轴对象只描述网格。渲染、抽稀、四束历史与取消链不变。

验证：ChartCore build-current Release 零警告、CTest 4/4；主程序 Release 零警告、CTest 8/8、8 秒冒烟与基线一致。

## 2026-11-14：删除无用户的均匀抽稀重载（用户定）

删除接收 LinearArray 的 thinUniform 薄转发及 ChartThinning.h 对 LinearArray.h 的包含。均匀抽稀统一接收起点、步进和数量；现有径向风、风羽及测试已经使用此入口，计算实现不变。曲面轴配置、谱页保活范围、四束历史、保存格式和取消链保持。本轮不推送，验证见主程序维护操作。

## 2026-11-14：径向风抽稀去除空载荷（用户定）

Wind2DItem 不再分配仅用于轴描述的 gateCells_ 字符数组，直接以格心起点 0.5、步进 1.0 和 rowCount_ 调用均匀抽稀。初始零点、悬停、缩放和缺测段保留；绘图点列仍只存最新剖面。SurfaceItem 注释同步为创建时固定坐标轴、接收时核对 Spec，显示与历史算法不变。不推送；验证见主程序维护操作。

## 2026-11-14：静态功率谱、径向风与 CNR（用户定）

功率谱和径向风/CNR 入口接收具体静态帧的只读份额，直到实际绘图才借用数值 span；不生成 LinearArray 传输副本。具体 Qt 绘图类型由型号注册，公共 QML 接收这些图实例。隐藏功率谱页只保留最新的共享通道元组，显示或量程改变时才准备 GPU 数据。

功率谱创建轴配置只分配一次，显示快照共享它，不再逐帧重建轴。首帧前仍为零平面；径向风/CNR 仍有全部默认零点。QML 创建配置的规格核对保留，防止不同规格数组误接到图窗。LinearArray2D 目前仅作为功率谱创建坐标配置留用，不再承载采集帧；风羽历史与渲染算法保持。

本轮仅本地联调，不推送；与配套 FamilyCore、ChartCore 及官邸源码一起使用。

验证：Windows/MSVC Release 构建、公开头独立编译及 CTest 4/4 通过；覆盖具体静态帧的 QML 传递、隐藏页保活与替换释放、错误轴配置拒绝和径向风/CNR 初始读数。主程序原生 Windows/D3D11 八秒装配截图显示曲面正常；离屏平台不作为图形渲染结论。证据：build-current/static-frames*.log；主程序 build/static-frames-native*。

## 2026-11-14：只引用族模型目标（用户定）

绘图使用的 DAQChannelSpec 与 GimbalModel 改从 FamilyCore 的 DAQFamily/GMBFamily 读取，链接 `Lidar::FamilyModels`。该 INTERFACE 目标传递 Algorithm，不引入 DeviceCore、完整 FamilyCore 或 OpenMP；UICore 原有 ResourcePhase 对 HandleCore 的依赖保持。

独立配置时通过 `lidar_familymodels` + `SOURCE_SUBDIR models` 加载 FamilyCore 的模型入口；主程序若已创建同名目标则复用。未发布联调必须设置 `FETCHCONTENT_SOURCE_DIR_LIDAR_FAMILYMODELS=/path/to/FamilyCore`，并覆盖配套 Algorithm/UICore。若同时加载完整 FamilyCore，两入口须固定同一提交。无额外数据包装、复制或 Qt 类型登记迁移，绘图仍接原只读共享帧。

Windows/MSVC Release、公开头构建与 CTest 4/4 通过；独立配置检查禁止意外加载 DeviceCore、完整 FamilyCore 和 OpenMP。未验证远端拉取，不推送。

## 2026-11-14：新真值帧接入验证

Windows/MSVC Release 与公开头编译通过，CTest 4/4。

仿真真值改用 VerticalWindProfileUnit<SimCardChannelSpec>，沿既有 WindBarbItem 模板直接接入，无生产绘图接口改动。测试删除 WindField.h 依赖；仅非法动态网格的绘图契约用例保留本地测试夹具，静态原帧的排队保活、数组同址与环覆盖释放仍独立验证。不推送。

## 2026-11-14 风羽图直接依赖整理（用户定）

WindBarbItem.h 删除无用的 QDateTime、QVector，直接包含 QList、chrono、cstddef、optional。整帧历史和只读共享份额传递不变。

Windows/MSVC Release 增量构建及公开头独立编译通过，CTest 4/4；主程序增量构建和 8 秒离屏冒烟通过。本轮不推送。

## 2026-11-14 风羽历史初始化整理（用户定）

WindBarbItem 构造时直接由 configure → resetHistory 按配置容量分配历史，删除随即被替换的容量 1 环。默认构造、显式配置及 QML 创建期配置仍走原校验路径；原帧份额、覆盖释放和绘制语义不变。

Windows/MSVC Release 增量构建、公开头独立编译及 CTest 4/4 通过，覆盖默认/配置构造与历史覆盖释放。 本轮不推送。

## 2026-11-14 风廓线原帧直接传输（用户定）

WindBarbItem<Frame> 的环形历史直接持有具体原帧的只读共享份额。WindBarbChart 仅负责绘制，按列借用时间、高度轴和风矢量 span；借用仅用于当前绘制/悬停计算，不跨历史修改或对象销毁保存。具体类型的 Qt 登记和可调用入口由官邸提供，ChartTypes 不再登记旧风廓线视图。显示算法、抽稀与缺测行为保持。Windows/MSVC Release 构建及公开头编译通过，CTest 4/4；新增固定帧排队保活、同一数组地址、高度轴、缺测/静风、历史覆盖和最后份额释放验证。 本轮不推送。

## 2026-11-13 角度历史共享传输（用户定）

AngleChartItem::worldHistory 返回 WorldPoseHistoryPtr。一次构建采样窗口，跨 QML 排队及 QVariant 取回只复制共享份额；原图窗销毁不影响已交出的快照。无交集/无效姿态返回空份额。时间窗口、合并相同朝向和完整覆盖由消费者判断的语义不变。

prepareSurface 直接构造实际轴配置，跳过默认空轴分配后立即替换的步骤；保留默认空曲面行为及 double 到 float 的显示转换。module_smoke 验证排队保活、源图窗销毁、QML 取回同一数组地址及释放；angle_history 继续验证窗口边界。

# ChartCore

## 共享墙钟历史（2026-11-13 用户定）

风羽整帧环和转台角度时间环改用 Algorithm 的 `WallClockHistory`，删除风廓线专用环。角度取数复用 `extract`，保持原始时间精度、前值保持、闭区间终点、连续相同朝向合并及无效姿态拒绝。窗口与历史首末时间相交即可返回部分历史；完整起点覆盖由虚拟采样的合成器判断，不由图表提前拒收。时间环只接收严格递增时间，拒绝重复/倒退时间时四条曲线也不追加，防止时间与值错位；风羽环拒收时也不推进显示锚点。已有历史保持可读，超过末条时间后恢复追加。风廓线类型从 `WindProfile.h` 引入，Qt 登记留在 ChartTypes。

严格递增准入验证：使用本地 Algorithm，MSVC Release 增量构建通过；角度历史、风羽、模块冒烟 3/3 通过。覆盖重复/倒退样本不替换或挤出旧值，以及恢复接收后的时间/数值对应。Algorithm 同轮公开头编译及 CTest 4/4 通过。本轮未做 Linux 实测，未推送。

窗口交集整理验证：MSVC Release 增量构建及角度历史、风羽、模块冒烟 3/3 通过；角度测试改为验证部分覆盖时返回实际可用的首条姿态，以及两侧无交集时返回空。完整起点覆盖仍由虚拟合成器判断。本轮未做 Linux 实测，未推送。


2026-11-12：QML 世界角转换适配 Algorithm 的 `SO3::inverseRotation()`，坐标换算和页面接口不变。

本轮改名验证：使用本地配套依赖，MSVC Release 增量构建及 CTest 3/3 通过。

2026-11-12：适配 Algorithm 的 optional<Vec3> 风层。风羽只在层值存在时读取 ENU 分量，缺测层跳过，有效静风仍绘制静风符号；整帧历史、抽稀和 QML 接口不变。

本轮验证：本地 Algorithm/UICore 源码覆盖，MSVC Release 构建、公开头编译与 CTest 3/3 通过，包含缺测风层无图元、有效静风保留图元的专项断言。

2026-11-10 用户定（二维线性数组）：功率谱曲面改收 `LinearArray2D<double>`（登记为 QML 不透明值），刻度按数据自带的轴标为“频率 (MHz)”“斜距 (m)”，取代 `d698067` 的距离门下标口径。`SurfaceItem`/`SurfaceChart` 创建配置新增必填的行、列起点与步长作为首帧前的初始轴，`blankFrame()` 给出空帧；`SurfaceView` 从规格表的 rangeStart/gateSpacing/freqStart/freqStep 取轴，`DAQChartSpecification::make` 改收网格。

2026-11-10 用户定（波长与抽稀）：`ChartThinning::thinUniform` 改收 `LinearArray<T>`，个数取数组长度；径向风图常驻门格轴 `LinearArray<char>(0.5, 1, 门数)`（元素不用），风羽直接传风廓线的 `winds`。删除 20 亿隐式点检查（无法再以隐式网格表达），保留 600 组随机对照。

2026-11-10 用户定（线性数组）：径向风图 `Wind2DItem.setData` 接收 Algorithm 的 `LinearArray<double>`（经 `LinearSeriesQml` 登记为 QML 不透明值，页面原样转交），门数、起点或门距与创建配置不符整帧拒收；风羽图历史直接借出 `VerticalWindProfileUnit`，层高度取 `winds.positionAt`，删除中间 `Column` 视图；刻度与悬停就地按 起点 + k·门距。`ChartThinning::thinUniform` 仍收起点、步长与个数，因为它也用于不持有数组的隐式网格（门格、20 亿点检查）。验证：build-current Release 零警告，CTest 3/3（含错网格拒收、QML 转交）。

2026-11-10 用户定：所有采集卡的斜距等间隔，删除 `NonuniformWind2DView`/`NonuniformWind2DItem`、`NonuniformWindBarbItem` 及其 QML 外部类型登记，风羽 `Column` 不再带高度数组。`Wind2DItem`/`Wind2DView` 的创建配置新增必填 `rangeStart`（第 0 门斜距），刻度与悬停按 `RangeGate::rangeOf(k, rangeStart, gateSpacing)`；`DAQChartSpecification::make` 同步增加 `rangeStart`。`nonuniform` 专项改为 `wind`（均匀剖面、风羽、QML 装配与类型警告检查）。下文非均匀相关条目只作追溯。验证：build-current（相邻 Algorithm/UICore 源码覆盖）Release 零警告、CTest 3/3；缺少 `rangeStart` 的配置会被拒绝（smoke 先失败、补上后通过）。

2026-10-30：激光器电流组追加 SD，电压组追加 PZT 偏移量，完整快照扩展为八值。缺任一字段仍整次拒绝，未知值仍用 NaN 占位，行对齐、历史和三图联动保持；不增加数据缓存或协议知识。Windows Release、公开头编译、qmllint 及 CTest 2/2 通过（94 项趋势检查），新增通道的单位、缺项拒绝、悬停和容量对齐均有覆盖。Direct3D11 演示截图确认四条电流、两条电压及图例，演示使用合成数据，没有连接实物。证据 build/{build,test,lint}-sd-pzt.log 与 build/sd-pzt-d3d11.png；仅本地提交，未推送，本轮未重跑 Linux。

2026-10-29：单曲线也显示图例；独立接入固定 UICore `5d4ccc1`，包含统一上下展开及空列表处理的下拉控件。Windows Release 构建、公开头检查及 CTest 2/2 通过，已取消 UICore 本地覆盖并核对远端完整提交。

Qt Quick 二维图表与 QRhi 三维高度面，以及配套 QML 图窗。Windows / Linux，C++20，CMake ≥ 3.28。

验证：MSVC Release 增量构建、公开头编译与 CTest 4/4 通过，包含 8 秒离屏绘图冒烟及新增 angle_history；覆盖环绕下标对齐、时间精度、去重、缺测、回拨和创建期容量重配。使用本地 Algorithm，未推送。

## 边界与依赖

- Qt ≥ 6.11.2；Qt 由使用环境提供，不在仓库中打包。
- 上游：FamilyCore 的 FamilyModels（传递 Algorithm）、[UICore](https://github.com/Lateef-ZHOU/UICore)。已有同名 CMake 目标时复用；否则 FetchContent 拉取固定完整提交。
- 本仓库不依赖 LiDAR_DataACQ 源码、应用目录或设备型号；不包含第三方二进制。
- 使用 Qt Quick/QML、GuiPrivate/QRhi 和 ShaderTools；必须使用同一套 Qt 开发包/运行库，升级 Qt 后重新构建和验证。
- Surface 固定宽高各 2 倍 SSAA，完整 XY 域、Z 钳值、无 Roll 旋转及滚轮缩放。QML 持原谱，绘制器仅持显示快照；二维图自行保留历史。
- 图形后端由应用选择；Windows 可使用 Direct3D11，Linux 可使用 Qt RHI 支持的后端。离屏测试验证装配，不代表硬件 GPU 画质验证。
- SeriesChart 对所有非空曲线组显示图例，单条曲线也显示名称和颜色；没有曲线时不显示图例。

## 独立构建和验证

安装对应 Qt 开发包，然后执行（将路径替换为本机 Qt 前缀）：

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/6.11.2/platform -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 2
ctest --test-dir build -C Release --output-on-failure
```

Windows 在安装 MSVC 的环境运行以上命令，Qt 选择对应 MSVC 构建；Linux 使用 GCC 与 OpenMP 开发环境。
Linux 还需 Qt Quick 运行依赖；ChartCore 需 GuiPrivate 头和 ShaderTools/qsb。GitHub Actions 使用 Qt 6.11.2，执行构建、QML 检查和无窗口组件装配。

## 接入应用

```cmake
include(FetchContent)
FetchContent_Declare(lidar_chartcore
    GIT_REPOSITORY https://github.com/Lateef-ZHOU/ChartCore.git
    GIT_TAG <经过验证的完整提交号>)
FetchContent_MakeAvailable(lidar_chartcore)
target_link_libraries(my_app PRIVATE Lidar::ChartCore)
```

从仓库提交列表选择固定版本；示例占位值必须替换，不使用浮动分支保证可复现。多个模块共用已有上游目标，应用若需覆盖上游版本应先统一声明并创建它们。标准 `FETCHCONTENT_SOURCE_DIR_LIDAR_模块名`（模块名大写无分隔）可用于本地开发，发布验证应取消覆盖并实际拉取远端。

界面是静态 QML 插件；应用还须链接 `LidarUICoreplugin LidarChartCoreplugin`，并在一个 C++ 源文件包含 `<QtQml/QQmlExtensionPlugin>`，分别写 `Q_IMPORT_QML_PLUGIN(LidarUIPlugin)`、`Q_IMPORT_QML_PLUGIN(LidarChartsPlugin)`。QML 使用 `import Lidar.UI` 和 `import Lidar.Charts`。完整最小示例见 tests/smoke.cpp。

构建工具/部署工具的 QML 导入根目录，由目标的 `QT_QML_MODULE_OUTPUT_DIRECTORY` 向上两级取得；不要假定上游仓库与本仓库相邻。

## 均匀与非均匀剖面（2026-11-01 用户定）

现有 `Wind2DView` / `Wind2DItem` 和 `WindBarbItem` 的数据入口保留。均匀风速/CNR 的纵向抽稀改为直接计算下标；均匀风羽的高度方向也不再逐层生成位置供非均匀抽稀使用。风羽图元、绝对桶对齐、交互和历史容量规则保持。

### 抽稀接口

`ChartThinning.h` 提供两种入口，均清空并填入 `out` 下标列表，不读取风速、CNR 或风向量：

```cpp
thinUniform(start, step, count, lo, hi, binWidth, perBin, out);
thinIrregular(positions, lo, hi, binWidth, perBin, out);
```

- 均匀版只接收起点、正步进和数量，反算非空显示桶的首末下标；按输出桶跳转，不扫描完整采样数组。浮点边界只校正相邻下标。
- 非均匀版只遍历位置数组，也接受只读随机访问位置视图，因此时间环无需再复制一份秒数列表。它不接收数据对象或提取载荷的回调。
- 两者以绝对零点分桶，`perBin=1` 留首值（风羽），`2` 留首末（折线）。视口外保留边界邻接点供裁剪。输入位置、视口与步进的有效性由创建/推送入口保证；时间序列的 NaN 断点支持保持。折线缺测段的索引在推送时建立，抽稀后仍保留断线。

### 非均匀风速/CNR

```qml
NonuniformWind2DView {
    id: profile
    specification: ({ windMin: -30, windMax: 30, cnrMin: -30, cnrMax: 30,
                      rangeMinimum: 0, rangeMaximum: 27000 })
}
// 每次完整替换某一剖面，返回是否接收成功：
// profile.updateWS(ranges, speeds)
// profile.updateCNR(ranges, cnrValues)
```

底层 `NonuniformWind2DItem.setData(QVector<double> ranges, QVector<double> values)` 接收分开的斜距数组与值数组，仅保留最新剖面，不存时间环或另一份 QPointF 数据。斜距以米为单位，风速为 m/s，CNR 为 dB；QML 原样转交，不展开或加工大数组。`QVector` 按值接收，利用隐式共享隔离生产者后续修改。

**只在推送入口检查等长**，同时检查位置有限且严格递增；失败返回 false、保留上一完整剖面，不截短或拼接。后续绘制、悬停和抽稀信任两数组对应。两个空数组表示清空；单点允许，显示范围保持非零；值为 NaN/Inf 表示缺测断线。创建配置的斜距范围是无数据时的初始范围，有数据后按实际斜距确定边界。悬停按最近实际斜距吸附，两图的纵轴缩放、平移、复位及悬停联动。

### 非均匀风羽

`NonuniformWindBarbItem` 与旧 `WindBarbItem` 一样可直接在 QML 创建，沿用创建期 `configuration`：`heightBins`（最低层数）、`windowSeconds`、`columnSeconds`、`maxHeight`。`appendColumn(NonuniformVerticalWindProfilePtr)` 返回是否接收成功。

帧类型位于 Algorithm 的 `VerticalWindProfile.h`：一次时刻 `system_clock::time_point`、连续高度数组 `vector<double> heights`（米）、连续 ENU 风向量数组 `vector<LinAlg::Vec3> winds`（米/秒）。生产者填好后发布 `shared_ptr<const ...>`，不得再经可写别名修改；Qt/QML 类型登记仅由 ChartCore 提供。

推送时一次检查非空、两数组等长、最低层数及高度有限且严格递增，失败不改历史。接收后以整帧只读份额进入定长环：容量内填充，满后覆盖最旧整帧，高度与风值一同保活和释放，不拆成多份历史、不复制整帧数据。容量沿用 `ceil(1.1 × windowSeconds / columnSeconds)`，隐藏仍收数据。均匀/非均匀图共用风羽绘制实现，只在高度选点时分别用均匀公式或位置数组。

本次只提供数据类型和绘图库能力，不改变现有设备的反演、径向风换算或文件格式；CDL5 的物理参数和三通道风速/风廓线接入仍待后续落实。

独立验证入口是 `tests/nonuniform.cpp`。Windows 运行 `build/tests/Release/nonuniform.exe --snapshot` 可生成 `nonuniform.png`；需要 Qt bin 在 PATH，实际图元检查使用 Windows 平台和 Direct3D11，离屏 Null/软件后端不能用于确认 GPU 图元。测试数据均为合成数据，不连接设备。

2026-11-01 验证：Windows / MSVC / Qt 6.11.2，Release /W4 构建、严格公开头编译和 CTest 3/3 通过；新增专项 2437 项检查，包括 600 组均匀/非均匀选点对照、20 亿隐式均匀点、入口拒收与旧帧保留、共享份额和环形覆盖、QML 数据转交、联动、隐藏恢复与 8 秒运行。Direct3D11 合成数据截图已检查曲线、风羽、物理坐标和图例。

qmllint 通过，新组件无诊断；保留既有两处 unused-import 提示，离屏字体扫描仍有 FT_New_Face 提示。证据为 `build/nonuniform-{build,test,lint,render}.log`、`build/nonuniform.png` 和 `build/Testing/Temporary/LastTest.log`。ArchHFNL 当前缺 Qt 开发环境，本轮未执行 Linux 构建，也未进行实物验证。

Algorithm 固定提交 `224c784117b775177a52d69fe0d61858b39ee867` 已发布。2026-11-01 发布验证取消本地源码覆盖，从 GitHub HTTPS 拉取该提交，Windows Release 与公开头构建、CTest 3/3、QML lint 均通过；保留原两处 unused-import 提示。证据 `build/publish-{configure,build,test,lint}.log`。LiDAR_DataACQ 的固定依赖接入与发布验证见其维护操作。

同日 Windows 集成发现实物设备头先引入 Windows 宏时，非均匀图表配置的 near/far 局部变量会冲突。已改为 rangeLow/rangeHigh，不修改系统宏或依赖包含顺序；nonuniform 专项在 Windows 上先包含 Windows.h 再包含绘图头。Release 与公开头严格编译、CTest 3/3 再次通过，证据 `build/windows-integration-{build,test}.log`。

## 激光器三组趋势图（2026-10-28 用户定）

三联趋势图 `LaserTelemetryChart` 纵向排列温度、电流、电压三个面板，共用时间轴。各面板可在创建配置中传入 `channels: [{key, name}, ...]` 指定快照字段和图例。省略时沿用激光器的 2/4/2 通道。三个面板收到完整快照后一起追加，单曲线也显示图例。

```qml
import Lidar.Charts
LaserTelemetryChart {
    id: trends
    anchors.fill: parent
    configuration: ({ windowSeconds: 120, capacity: 132,
        temperature: { minimum: 0, maximum: 80 },
        current:     { minimum: 0, maximum: 5 },
        voltage:     { minimum: 0, maximum: 30 } })
}
```

配置仅在创建时交入：时间窗单位秒，capacity 是**每条曲线**最多保留的点数；三个纵轴范围分别为 °C、A、V。示例范围只是演示值，不代表设备额定范围、限值或报警条件，接入官邸时应按使用需求给定。曲线保存原数值，超出显示范围的部分裁剪显示；不钳制或改写测量值。

官邸将回复解析为本次测量值后调用 `trends.append(at, values)`：

| values 字段 | 曲线 | 单位 |
| --- | --- | --- |
| laserTemperature / mcuTemperature | 激光器 / MCU 温度 | °C |
| pa1Current / pa2Current / pa3Current | PA1 / PA2 / PA3 电流 | A |
| sdCurrent | SD 电流 | A |
| voltage | 系统电压 | V |
| pztOffset | PZT 偏移量 | V |

`at` 原样转交 C++ 的 RxTime，只有绘图器转为横轴秒数。沿用全量更新契约，2026-10-30 增加 SD/PZT 后，values **必须包含全部八个数值字段**，八条曲线在同一时刻同时追加，容量裁剪也保持行对齐。官邸按协议包更新自己的最新值缓存，未回报项沿用缓存、从未回报项传 NaN；图表既不凑值也不维护第二份最新值。缺字段的输入在分发任何面板之前整次拒绝，NaN 仍占据本行并显示为断点，不伪造零值。悬停显示统一的快照时间和各组数值；它表示当时缓存状态，不声明八项都在该包重新测量。容量按点数裁剪，不因墙钟跳变成批清空。

官邸在一包解析结束后最多推送一次：一包八项是一次通知，八个独立包则是八次全量通知/64 个曲线点；不新增跨包等待、节流或更新掩码。设备轮询在一次读取请求中查询八项，减少实际分包机会。普通状态/确认不驱动图表。

三图同步时间轴的跟随、平移、缩放、复位与悬停；纵轴分别调整。裸滚轮缩放当前图两轴，Shift+滚轮只缩放公共时间轴，Ctrl+滚轮只缩放当前纵轴，拖动平移，双击复位当前纵轴并恢复公共时间轴跟随。隐藏期间继续接收历史，恢复后直接绘制。

一个图窗只表示一个观察对象；官邸按回复所属模块路由数据，不按当前单选按钮错误归类。切换对象可明确调用 `clear()` 清空历史/悬停（保留视口），或分别装配种子/放大模块图窗。图表不持设备、不认识寄存器、不做轮询，也不会因空白、旧值或收到数据而发出任何查询。模块路由、响应式查询及激光器 QML 官邸接线仍由设备仓库后续实现。

独立演示：构建后运行 `build/tests/laser_telemetry --preview`（Windows 为 `build/tests/Release/laser_telemetry.exe --preview`，需 Qt bin 在 PATH）。演示源只在测试程序中，每秒生成八项数据，不连接设备；`--capture image.png` 保存实际渲染画面。常规 CTest 使用离屏模式，检查缺项整次拒绝、NaN 占位、完整快照的八曲线行对齐、容量、单位分组、QML 转交 RxTime、横轴手势联动、独立纵轴、隐藏恢复及 8 秒运行；原 Surface 冒烟继续执行。

2026-10-28 全量更新验证：Windows / MSVC 19.51 / Qt 6.11.2 与 Linux / GCC 16.2.1 / Qt 6.12.0，Release 构建和 public_headers 独立单头编译通过，编译器零警告；CTest 各 2/2，通过 77 项趋势图检查及原角度图、风速/CNR、Surface 装配。两端 CMake qmllint 目标通过，新图无诊断；既有文件仍有 unused-import 提示，Qt 6.12 还提示 Surface 的 state 命名遮蔽。测试故意提交缺项输入时的拒绝诊断符合预期，Windows 离屏字体扫描仍有既有 FreeType 提示。首版曾检查独立 D3D11 / 4× MSAA 实际渲染布局；本次检查数据对齐与交互，没有重做 GPU 画质比较。未连接激光器，未作硬件测量验证；本轮未更新应用固定依赖或推送仓库。

本轮证据：Windows build/build-full-snapshot.log、build/test-full-snapshot.log、build/lint-full-snapshot.log；Linux ~/.cache/chart-telemetry-20261028/ 下 build-full-snapshot-final.log、test-full-snapshot-final.log、lint-full-snapshot-final.log。

## 2026-10-29：单曲线图例（用户定）

SeriesChart 不再跳过单条曲线的图例，激光器电压图显示“系统电压”及其线色；所有使用此基类的单曲线图一致处理。没有新增图例开关、接口或状态。

Windows Qt 6.11.2 / MSVC Release 增量构建通过，无编译警告；现有 CTest 2/2 通过（77 项趋势图检查及组件装配）。离屏截图已核对三组图例，电压图例可见；截图用于文字和布局验证，不作为完整 GPU 曲线画质验证。证据：build/build-single-legend.log、build/test-single-legend.log、build/single-legend.png。未连接硬件，未重跑 Linux，未推送。

## 待办：子图共用时间序列（2026-10-28 用户定）

目前温度、电流、电压子图各存点列，重复保存同一次全量快照的时间。后续将历史数据上提到完整图窗，合并为一份时间序列和多通道值，子图只选择通道绘制。RxTime 加完整快照的外部契约保持（现为八值），改造限制在绘图库，必要时调整函数签名；设备只保留最新值，不承担图表历史。暂不改存储。

## 来源与许可

从 [LiDAR_DataACQ](https://github.com/Lateef-ZHOU/LiDAR_DataACQ) 的模块分离提交 `94ad6f8` 提取；初始分仓保持运行逻辑，独立整理构建、验证与发布入口。

自有代码采用 [MIT](LICENSE)，Copyright (c) 2026 周涛 (ZHOU TAO)。第三方依赖不随本仓库改为 MIT，参见 [依赖说明](THIRD_PARTY_NOTICES.md)。

## 源码目录（2026-11-03）

公开文件直接放在 `include/`，引用时使用文件名，不再携带原单仓库的业务目录前缀。CMake 目标名称、C++ 类型和 QML 模块名保持不变；使用方须同步更新头文件路径及固定依赖版本。
图窗、绘图头和着色器均在 `include/`；着色器资源地址仍为 `:/shaders/surface.vert.qsb` 与 `:/shaders/surface.frag.qsb`。

目录整理验证（2026-11-03）：Windows Qt 6.11.2 / MSVC：公开头独立编译、CTest 3/3 通过，主程序构建与八秒冒烟通过。本轮通过本地源码覆盖验证，固定依赖同步更新到本地提交；尚未推送，不代表已验证远端拉取。


## 控制区与转台文案（2026-11-05）

SurfaceView 的双输入范围列使用 UICore FieldStrip.Col.weight=2；两段操作说明复用 HintText，按可用宽度换行。三个分区、复位行为、范围校验和图窗与控制区之间的4像素间距保持。AngleChartItem 图例统一为“转台水平”“转台俯仰”，世界方位/高度及曲线配置不变。
验证：主程序 Windows Release 增量构建、桌面八秒冒烟和 D3D11 四窗口装配检查通过；截图核对功率谱底部控制与转台图例。既有 CDL5/Qt C4702 警告保持。未连接硬件，未推送。
## 非均匀径向风初始显示（2026-11-05）

NonuniformWind2DItem 创建时在配置斜距范围的两端初始化零值线，与均匀径向风/CNR 初始显示一致；不构造假定的均匀距离门，不向业务或落盘输出这些显示值。收到位置/数值数组后整帧替换，显式空数组仍清空；CDL5 三个规格的各 ADC 自动使用此行为。风廓线配置与历史不变。
验证：nonuniform 专项通过，覆盖初始范围两端零值、真实数据替换、无效帧拒收和显式清空；主程序 Windows Release 增量构建、八秒桌面冒烟及四窗装配检查通过。仅本地提交，未推送。
## 初始径向风逐门悬停修正（2026-11-05）

撤销仅两端点的初始零值线。NonuniformWind2DView 接收 specification.ranges，在创建时按完整位置列表初始化风速和 CNR 零值数组，沿用 setData 的入口校验。未提供位置时保持空数据，不自行推断门位；首次真实回报整帧替换。悬停、抽稀均使用实际存储的位置数组。

验证：2026-11-05 Windows Qt 6.11.2 / MSVC 增量构建通过；UICore CTest 3/3、ChartCore nonuniform 1/1、主程序八秒桌面冒烟及四窗装配通过。装配检查覆盖三规格、三通道的18张初始风速/CNR图的内部及分段门位悬停。未连接硬件、未推送。


## 2026-11-13：不可变墙钟风廓线（用户定）

风羽图接收保活原帧的只读 WindProfileView，继续按完整帧份额写入历史环。均匀高度抽稀增加起点、步长、数量入口，原 LinearArray 入口复用同一实现；不扫描或复制风矢量以生成下标。原位置、插值和绘图行为保持。

本轮使用本地源码覆盖验证，尚未推送；具体集成验证见主程序维护操作。

## 2026-11-13：大数组固定对象与只读传输

SurfaceChart 的原谱 var、SurfaceItem 和 Wind2DItem 接口改收只读共享数组份额，Qt 登记留在 ChartTypes。隐藏页保活最新原谱，替换后释放旧份额；绘制准备和数值转换不变。角度时间环和风羽历史通过 unique_ptr 持有固定对象，扩容/重置新建历史再换所有者；悬停、抽稀和历史窗口语义保持。新增排队到真实 QML、原数组地址不变及替换后释放的验证。

本轮使用本地源码依赖验证；上游及本库暂不推送，远端固定版本未更新。

2026-11-13 本轮验证：Windows/MSVC Release 构建及公开头独立编译通过；build-current 中 CTest 4/4 通过。使用本地源码依赖，未验证 Linux 或远端拉取；暂不推送。

