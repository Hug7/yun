# 更新日志

记录对外可见的变更；版本号格式与发布流程见
[docs/engineering/versioning.md](docs/engineering/versioning.md)。

## [Unreleased]

### Added

- `Parameter.yaml` 新增 `time_window_mode` 时间窗作业口径：缺省 `START_BY_LATE`（开始作业不晚于 `late`），
  配置 `FINISH_BY_LATE` 后要求完成作业不晚于 `late`，最晚到达时刻为 `late - work_time`，窗长小于作业时长的
  窗口不可用。时间窗推导、节点时间窗包络与槽位预检按同一口径处理。 (#128)

### Changed

- 修复 Linux GCC 14 编译告警：`TimeParse` 格式常量改为 `inline constexpr const char*`，ALNS 测试补齐指定初始化器的
  `shaw` 字段，测试范围循环改用非引用 `const std::string`，不改变运行行为。
- CI 在 PR 场景仅自动运行 Linux 校验（`lint`、两个 Linux `Build & Test`、两个 ASan）；macOS 与 Windows 的
  `Build & Test` 改为通过 `workflow_dispatch` 手动触发，并支持按 `platform` 参数选择平台组。
- `spp` 集合划分模型为每辆被列引用的车增加容量约束：选中该车的列数不超过候选解可用的车辆数量
  （当前车辆资源扣除既有占用、释放当前解车次后的剩余数）。选列阶段即避开车辆不足的组合，
  不再在写回阶段因选中列争用同一辆车而放弃整次结果。 (#129)
- 配置中的枚举取值改为 ASCII 大小写不敏感解析：`Parameter.yaml` 的 `pick_drop_pattern`、
  `load_unload_policy`、`time_window_mode`，约束的 `code` / `entity` / `side`，以及 local search / ALNS 的
  算子 `code`、`improvement` 均支持全大写、全小写或混合大小写；非法取值报错保留原始输入并列出合法取值的规范写法。 (#127)

## [0.7.0] - 2026-12-30

### Added

- 支持 PDP / MPSD / MPMD 装卸模式：新增 PDP pick-drop pattern 与链式载荷统计，local search 通过统一的
  `NodeMoveAdapter` 覆盖四种模式（含跨车搬块、结构预检、preview 剪枝与双侧 KNN 剪枝），站点明细导出按
  `load_unload_policy` 重排节点内 activity。 (#119)

### Changed

- CI 不再于合并到 `main` 时自动触发，仅保留 PR 与手动 `workflow_dispatch` 触发；SDK 打包仍仅在 `v*` tag 或手动触发时运行。
- `LoadPool` / `LoadRouteOrders` 改为按节点链保存车次快照，`LoadEditor::build` 按节点链复现 Load，
  `spp` 支持 PDP 模式并改用 `coverage_orders()` 生成列；`LoadPool` 去重与裁剪同步调整。 (#119)
- SPMD / MPSD 模式跳过 `load_unload_policy` 硬约束校验（提货或卸货站点唯一，规划阶段无需校验装卸顺序）。 (#123)
- macOS 的 CI 与预编译 SDK 构建改用 `macos-26` runner（Xcode 26，macOS 26 SDK），
  最低 Xcode 26：旧 SDK 15.5 的 libc++ 在 `std::atomic::wait` 的 backoff 区间调用 `sched_yield`，
  ALNS 的并行等待因此频繁让出 CPU，基于旧 SDK 构建的 yunpyopt 比本地源码构建慢约 15%。 (#116)
- 优化`satisfies_load_unload_policy`：以按需扩容的线程私有数组与世代戳替换每次 eval 重建的
  `unordered_map<int, int>`，消除哈希探测与逐节点堆分配；下标整体 +1 兼容 `ind = -1` 的临时订单。 (#123)
- 随机种子改为分层相加：`Parameter.yaml` 的 `global_seed` 累加到 ALNS 的 `seed`（缺省 `37`），
  算子的 `seed` / `random_seed`（缺省 `37`）累加到 ALNS 的 `seed`，不再互相覆盖。
  设计见 [docs/adr/06_random_seed_design.md](docs/adr/06_random_seed_design.md)。 (#98)
- style: 常量(枚举值)命名统一使用 k 前缀。 (#106)

### Fixed

- 修正 `scenario_schema_reference.md` 中 `LocationLabelValue`、`VehicleModelLabelValue`、
  `CarrierLabelValue`、`CargoSubOrderLabelValue` 四张表的主键，补上 `LabelValue`。 (#110)
- 修正 `scenario_schema_reference.md` 中距离矩阵耗时上限、`DistMatrixCode` 类型、`WorkEffect`
  主键、`ActivityType` 取值、标签应用对象和时间窗默认说明；场景加载现在会拒绝不支持的
  `ActivityType`，以及重复的 `WorkEffect`、日历、车辆和标签值。 (#111)
- 补充 `scenario_schema_reference.md` 中 `LocationAvailableVehicle` 未配置站点默认全部车辆可用、
  车辆起终点回退内置 `default` 站点、`CargoOrder` 的跨字段时间约束、`ChargeRule.csv` 存在但无规则
  时关闭计费，以及超出 4 位小数按四舍五入处理的说明。 (#112)
- 修复 `WorkCalendarDaily`、`CarrierLabelValue` 从已清空的 CSV 读取列导致加载失败，以及
  `WorkCalendarWeekly` 星期索引整体错位的问题。 (#113)
- 修复 CSV 日期时间字段被 Excel 改写为 `2026/1/1 0:00` 等斜杠或非补零格式后解析失败：
  日期解析现在兼容 `-`/`/` 分隔符以及 1~2 位的月、日、时、分。 (#122)

## [0.6.1] - 2026-12-16

### Fixed

- 修复 SDK 打包清单遗漏 HiGHS 与 zlib 静态库：根作用域的 `find_package` 遗漏了
  `highs`，导致 `highs::highs` 与 `ZLIB::ZLIB` 未并入 `libyun_sdk.a`，消费方出现
  `Highs::Highs()`、`vtable for PresolveComponent` 等未定义符号。 (#114)

## [0.6.0] - 2026-12-13

### Added

- `Parameter.yaml` 新增 `solution_constraints.unassigned_order_penalty`：未指派订单的惩罚系数，默认 `10000`，
  每个 cargo order 计一次，取值范围 `[0, 1000000000]`。 (#66)
- 新增 `load_pool` DSL 步骤：由脚本创建车次池对象（`local pool = load_pool({...})`），作为 `alns`/`spp`
  的输入；池的生命周期由脚本变量持有，提供 `pool:size()`。配置见
  [dsl_user_guide.md](docs/guides/dsl_user_guide.md)。 (#80)
- 新增 `spp` 求解步骤：在 `workspace` 当前解上求解集合划分，列取自 `load_pool` 创建的车次池与当前解的车次，
  有未指派订单时先最小化未指派订单数、再最小化所选车次的 `total_obj_val()` 之和，只在严格改进时写回；
  池覆盖不完整时订单保持未指派。基于 HiGHS MIP，配置见 [dsl_user_guide.md](docs/guides/dsl_user_guide.md)。 (#80)
- 新增 `route_elimination` 策略步骤：逐条尝试删除车次，把订单按 LIFO 弹入池插回其它车次，单次插入用有界
  多弹出束搜索，插不回的订单退回未指派；。配置见 [dsl_user_guide.md](docs/guides/dsl_user_guide.md)。 (#91)

### Changed

- ASan 构建矩阵移除 macOS arm64。GitHub Actions 的 macOS 资源有限，因此 ASan 只保留 Linux x86_64 和 arm64 两个构建。
- 场景、问题、算法、求解器各层对象及其管理器的所有权由裸指针与手动释放改用 `std::unique_ptr`，
  覆盖 Scenario 对象与读取器、站点、CargoOrder、Vehicle/VehicleModel/Carrier、Dimension、
  Label/LabelValue、DistMatrixCode/DistMatrix、问题模型与工作空间、Order 与 Order 工作空间、
  约束对象与约束管理器、LoadUnloadPolicy、CacheStoreBuffer/Cache、Load、ALNS 算子与解、
  SPP/路线消除/构造算法、求解器上下文与工作空间。 (#104)
- `LoadPool` 不再持有 `Load`，仅保存订单列表、车辆与 `obj_val` 快照，需要时通过 `LoadEditor`
  按订单列表与车辆复现车次；`LoadSPMD` 的订单收集新增 Standard/Fast 两种模式：Standard
  按 DROP 节点访问顺序收集全部订单，保证路线可复现；Fast 保留从首个 PICK 节点快速收集订单的路径，
  订单顺序无关的汇总、集合与索引场景显式使用 Fast。 (#104)
- Windows 支持收紧为仅 x86_64 + MinGW-w64 GCC：移除 clang-cl、Windows arm64、Cygwin/MSYS 与 32 位构建的支持。
  Conan 依赖按实际标准库设置 `compiler.libcxx`，不再设置 `compiler.runtime`。 (#105)
- Windows x86_64 预编译 SDK 改用 MinGW-w64 GCC 构建，库文件从 `yun_sdk.lib` 改为 `libyun_sdk.a`；SDK 消费方
  需使用 MinGW-w64 工具链。 (#105)
- 消除LsDistPrune的小vector分配。 (#103)
- `max_unimproved_iter` 允许取 `0`：取 `0` 时关闭「连续无改进」提前终止。 (#93)
- Shaw 补选纳入未指派订单作为锚点：补选时把未指派订单的距离并入已选集合的最小空间/时间距离，
  锚点本身不会被移除，也不占用补选数，未指派订单会影响四个 ruin 算子的补选结果。 (#64)
- 归并ruin算子的提卸动作追加与 Shaw 补选尾段，并将 Shaw 补选的参数、随机数等上提为 `AlnsRuinOperator` 基类成员。
- 抽出ruin算子的公共参数校验、格式化与随机取数辅助函数（`algo_alns_ruin_common`），参数越界统一抛 `std::invalid_argument`。
- 简化ruin算子的代码，减少冗余的`pick_activities`代码。
- 优化槽位预检：`HcTimeWindow::precheck_slot`跨车型最短行驶时间改为首次预检时构建一次、之后查表。 (#90)
- 优化深拷贝：用扁平映射替换两张哈希表，`deep_copy_chain`。 (#89)
- 优化时间窗推导：前推遇不可行即停、每节点原地写入，`HcTimeWindow` 去掉重复的反向扫描。 (#85)
- 优化`work_time`，缓存在NodeCache减少重复计算。 (#88)
- 优化`tw_pattern_ids`，缓存在Node dirty cache减少重复计算。 (#87)
- InfeasibleReason和HardConstrScore去堆分配。 (#84)
- 减少LoadEditor::snapshot_vehicles的冗余计算。 (#83)

### Fixed

- `spp` 候选解改为基于当前解构造，继承当前解的车辆资源与订单视图；释放当前车次后再按选中列占用车辆。

## [0.5.0] - 2026-12-03

### Added

- 车辆资源最优分配，引入`lapjv`解决最优车型分配的指派问题。 (#77)
- 为 `RuinRandomRemovalLoad`、`RuinRandomRemovalOrder`、`RuinWorstRemovalOrder`、`RuinRandomSegmentRemoval`
  增加 Shaw 补选：算子自身选出的订单作为种子，再按空间/时间加权的 Shaw 相近度从其余订单补选，补选数由
  `shaw_min_rate` / `shaw_max_rate` 比例控制；默认比例 `0` 时不启用。 (#76)
- 新增 repair 算子 `RepairNoiseGreedy`（相对噪声贪心修复）：对 repair matrix 的全部可行插入位置
  施加与自身代价成比例的随机噪声（`噪声成本 = 代价增量 + 噪声值 × max(|代价增量|, min_noise_scale)`），
  每轮落实噪声成本最小者，使重复 repair 不再总是得到相同的插入顺序。该算子加入默认 repair 算子列表。 (#75)
- `Parameter.yaml` 新增 `global_seed` 全局随机种子：未配置时保持原有行为；配置后用于 ALNS 的
  `seed`，算子未单独配置种子时统一使用 `seed`。 (#71)
- 在`AGENTS.md`中添加"代码注释"相关规范。 (#69)
- 新增 "预校验剪枝原则" (`05_precheck_pruning.md`) adr。 (#67)
- 新增 ruin 算子 `RuinRandomSegmentRemoval`（随机连续片段移除）：按随机顺序遍历车次，取提货/卸货
  node 数较多的一侧，在该侧连续 node 中随机取起点与长度并整段移除片段内的订单，直到达到订单比例
  目标或车次数上限。该算子加入默认 ruin 算子列表。
- 新增槽位级时间窗预检：插入片段落到车次上后，`HcTimeWindow` 用被改动节点及其前后节点的窗口包络，
  叠加作业时长与场景内全部车型距离矩阵上的最短站间行驶时间（静态数据，不参考车辆占用），判定服务顺序是否相容，判为不可行时直接回滚
  该槽位。该预检受 `hard_constr_precheck` 控制，默认关闭。 (#73)

### Changed

- 所有`ruin`参数名长度简化，e.g. `select_order_min_rate` -> `min_rate`。 (#76)
- 订单构造按 `label value` 分组改为逐轮拼装：同一提卸站点的 cargo order 先按 `label value` 取值集合
  分桶、桶内按顺序贪心合并成可配送的基础分组（加入后没有车辆能配送就封存当前组另起一组，单条 cargo
  order 自身不可配送时保留为单独一组），再按 `label_value_group` 列表顺序逐轮把命中的基础分组拼装成
  order，拼不上的基础分组流向下一轮，最后剩下的不再做标签过滤再拼一轮；同一个 `label value` 可以
  出现在多个分组中，未配置规则时整个桶按顺序合并。同时修正分组缺陷：不同提卸站点不再进入同一个
  order、没有 `label value` 的订单不再被重复归组、子集判定改用升序索引。 (#42)
- ALNS 策略参数 `default_random_seed` 改名为 `seed`。 (#71)
- repair 改为一次性代价矩阵：行 = 待指派 segment、列 = 现有 load，每格只存 32 B 元数据，
  取消逐候选深拷贝车次与全表重扫；候选按行维护有序视图，同种子下提交序列与目标值逐位不变。 (#63)
- 车型占满即刷新受影响格，车型释放时按 watched_vehicles 位图定点重评估。 (#63)
- 硬约束预检不再按车辆占用剪枝：`VehicleCapacity` 只判定静态容量，占用交由候选评估与
  提交时的资源不变式处理。 (#63)
- alns 当`repair`算子执行后判断 `temp solution`优于 best solution 时执行`local search`。 (#54)
- 对`docs`文件夹下文件归类，归类新增文件项`architecture` `domain` `engineering` `guides` `reference`。

## [0.4.0] - 2026-11-23

### Added

- 新增硬约束预检开关 `hard_constr_precheck`（默认关闭）：插入订单片段前，先用与插入位置无关的
  硬约束（`VehicleCapacity`、`AvailableVehicle`、`MaxPickNodeCount`、`MaxDropNodeCount`、
  `LabelValueExclusive`、`LabelValueCompatible`、`LabelValueMaxCount`）做保守判定，能确定
  "插入后必然违背"时直接剪掉该（车次, 订单片段）组合，省去枚举插入位置与逐槽求值。预检只剪
  确定违背的组合、无法判定时回退完整求值，因此不改变可行性判定结果与目标值。 (#32)

- 新增邻域搜索（local search）：独立策略步 `local_search(cfg)`，支持 relocate / or-opt /
  exchange 三类邻域，且每类都按作用域拆成路线内部（intra-route）与跨路线（inter-route）两个
  独立算子（`LsIntraRouteRelocate`、`LsInterRouteRelocate`、`LsIntraRouteExchange`、
  `LsInterRouteExchange`），另有同车 2-opt（`LsTwoOpt`），默认 7 个算子实例；v1 仅支持
  SPMD 装卸模式。当前为全量搜索：每个 pass 枚举并评估全部候选、只提交本 pass 最优的改进
  move，不设时间预算、move 数上限或候选上限，直到一整轮没有改进为止。候选在评估前有两层
  剪枝：订单 K 近邻图剪枝（新建相邻停车点对至少一对是 K 近邻边才保留）与里程增量剪枝
  （move 生效后受影响车次里程增加即丢弃，阈值为 0），日志新增 `pruned`、`dist_pruned` 计数。
  支持 `improvement = "best" | "first"` 选择改进策略（默认 `best`：扫完一轮取最优；`first`：
  遇到第一个改进候选立即提交），每个 pass 的起点算子按 pass 序号轮转，日志新增
  `improvement` 字段；新增 `max_evaluated` 评估次数上限（`0` 表示不限，按所有 report 的
  汇总 `evaluated` 数计量，达到上限时提交本 pass 已找到的最优 move 后以 `max_evaluated`
  终止）。KNN 剪枝的近邻数可用 `knn_neighbor_count` 配置（默认 10，`0` 表示不做 KNN 剪枝），图由 `LsSearch` 持有：
  首次搜索时构建一次，ALNS 内嵌搜索整个求解复用，不再每次局部搜索重建。 (#10)
- `alns` 支持可选内嵌 local search：`alns { local_search = { ... } }`。 (#10)
- 新增两个常规硬约束 `LabelValueExclusive`（标签值互斥）与 `LabelValueCompatible`（标签值可拼），
  支持 `Order` 标签与 `Location` 标签；Location 可用 `side` 选择 `Pick` / `Drop` / `Both`。
  互斥按组内两两不可同车判定，不做跨组传递合并；可拼按“不同生效组不可同车”判定，
  未列出的取值自动归入默认组。约束在构造时预计算每个取值的不可拼位图，判定时与车次
  标签位图求交；新增不可行原因 1011–1016。参数说明见
  [docs/reference/parameter_reference.md](docs/reference/parameter_reference.md)。(#47)
- 新增常规硬约束 `LabelValueMaxCount`（标签值种类数上限），支持 `Order` 与 `Location` 标签；
  Location 可用 `side` 选择 `Pick` / `Drop` / `Both`，`Both`（默认）按提货侧与卸货侧合并去重统计。
  新增不可行原因 1017–1020；同时移除未使用的 1007，原 1008–1017 前移一位为 1007–1016，保持编码连续。
  参数说明见 [docs/reference/parameter_reference.md](docs/reference/parameter_reference.md)。 (#48)

### Changed

- 更新距离矩阵行驶距离和行驶时间的最大值。行驶距离6000000->60000000，行驶时间360000->3600000；
- 不可解原因码重排：移除未使用的 1007 `DISTINCT_LABEL_VALUE_MAX_COUNT`，原 1008–1017 前移一位；
  对外输出的 `ReasonCode` 数值随之变化。 (#48)
- alns repair 公用插入方法改为 delta insert，用于缓解全量的无效插入动作。 (#31)
- Problem 职责简化，将 insert 和 check order 功能移出。 (#33)
- alns 参数改由策略层转换为 POD，算法层脱离 Lua。 (#28)
- 构造方法 knn 从 solver 层移动到 algorithm 层。 (#27)
- imeWindow和TimeWindowPlan从“堆对象 + 裸指针”改成值类型。 (#39)
- `Bitset` 从“堆对象 + `unique_ptr`”改为带小对象优化（SBO）的值类型：位宽 ≤64 时零堆分配，
  超过 64 时退化为单块动态数组，无硬上限；移除 `Bitset::UPtr` 及指针接口，`BitsetUtils`
  改为按值返回。`AvailableVehicle`、`Order::available_vehicle_bitset`、`LoadRouteProfile`
  的位图字段同步改为值语义；`LabelsetValueBitset` 改为按 labelset 共享的扁平 arena，每个
  标签占一段连续 word，位图分配从“每标签两个堆块”降为“每个 labelset 一块”。
  `Order::labelset_value_bitset` 保留 `unique_ptr`，用于表达“无标签位图”。相关公开头文件接口
  有变更，消费方需重新构建。 (#43)
- 优化 DistMatrix 的尺寸与边界。 (#45)

### Fixed

- alns 最大停滞迭代次数没有生效。 (#34)
- 统一时间窗交集的处理逻辑。(#40)
- 时间窗冻结表内存无上限增长优化。(#38)
- 修正Load::change_vehicle 的缓存失效不完整。(#44)

## [0.3.1] - 2026-11-09

### Changed

- 新增版本信息的全局管理，解决项目中多文件维护版本信息容易出现的不一致问题 (#29)。

### Fixed

- 修复 knn 构造解不满足幂等性设计的问题 (#25)。

## [0.3.0] - 2026-11-08

### Added

- 新增 ruin 算子 `RuinWorstRemovalOrder` (#16)。
- alns 不设置算子时使用默认算子，并打印参数 (#15)。
- alns 算子权重改用 Ropke-Pisinger σ 分数并改为分段 EWMA (#19)。

### Changed

- ruin 与 repair 算子的笛卡尔积解耦 (#14)。
- **ABI 不兼容**：消费方需重新构建，并把 `find_package(yun ...)` 的请求版本改到 `0.3`。

### Fixed

- 修复 SA 概率接受逻辑漏洞，并引入最大迭代停滞代数 `max_stagnate_iter` 重置当前解 (#17)。
- 修复默认 `work_count` 分片数计算 bug (#18)。
- 修复 knn 车辆资源不足时未指派的订单丢失 (#9)。
- 修正与实际不符的漂移文档 (#12)。

## [0.2.0] - 2026-11-02

### Added

- 多平台预编译 SDK：macOS arm64、Linux x86_64/arm64、Windows x86_64。
- Python 扩展打包流程。

### Changed

- `build_sdk.py` 改为平台通用，SDK 产物由 release workflow 构建。
- 兼容 Windows clang-cl：移除 `__int128`、`strncasecmp` 等 GNU 专有用法，`long` 改为 `std::int64_t`。

### Fixed

- 构建脚本强制 UTF-8 stdio，避免 Windows 控制台编码错误。

## [0.1.0] - 2026-10-28

### Added

- 初始版本：场景、问题、算法与求解器的 C++ 实现，以及 Lua DSL 与计费框架。
