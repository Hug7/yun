# DSL用户手册

`DSL`(domain specific language) 是项目面向求解策略提供的 `Lua` 编排接口。

配置中的枚举字符串（如算子 `code`、`improvement`）只按 ASCII 大小写不敏感匹配规范名，不做首尾空格容忍、别名或模糊匹配；下文列出的写法为规范写法。

## 方法-基本

### log

将日志功能封装供策略灵活打印执行`DSL`脚本过程中关键信息。包含四个日志等级：

#### log
`log(string msg)`: 打印`info`级别的msg日志.

`log(string msg, int log_level)`: 打印指定级别的msg日志：
* `log_level=1`: 打印`debug`级别的msg日志;
* `log_level=2`: 打印`warning`级别的msg日志;
* `log_level=3`: 打印`error`级别的msg日志;
* 其它: 打印`info`级别的msg日志;

## 方法-约束

## 方法-车次

## 方法-优化

### construct_knn

K-Nearest Neighbor(`knn`)启发式构造算法。
该方法基于当前`workspace`中的已指派订单和未指派订单构造有向`knn-graph`，再按订单之间的近邻`rank`尝试将未指派订单插入已有车次；
如果没有可插入位置，则选择最小的最晚卸货时间的订单构造新的车次。执行结果直接覆盖当前`workspace`，方法无返回值。

#### 调用方式

```lua
-- 使用默认近邻数 8
construct_knn()

-- 指定近邻数
construct_knn({ neighbor_count = 12 })
```

`construct_knn`的参数必须是`table`；不传参数、传入`nil`或空表时使用默认参数。

#### 参数

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `neighbor_count` | int | `8` | 每个订单构造近邻关系时保留的最佳复合`rank`数量。应传入正整数；当前实现未对其取值范围做额外校验。 |

#### knn-graph

`knn-graph`包含当前车次中的订单和未指派订单，并为每个订单记录其可单向连接的近邻订单及`rank`值。两个订单之间存在候选关系时，按以下方式计算：

1. 取两个订单可用车型的交集；如果没有公共可用车型，则不建立候选关系。
2. 分别在公共可用车型的订单提货点、卸货点距离矩阵上计算平均距离。
3. 将提货距离和卸货距离分别升序排名，两个排名相加得到订单对的复合`rank`，数值越小表示越近。
4. 保留复合`rank`最小的`neighbor_count`组不同值。具有相同复合`rank`的订单会同时保留，因此每个订单的近邻数可能超过`neighbor_count`。

当`LoadUnloadPolicyType`为`FILO`时，提货距离按“候选订单提货点 -> 当前订单提货点”的方向计算；其它策略按“当前订单提货点 -> 候选订单提货点”的方向计算。

#### 构造流程

1. 从`workspace`生成解，并将已有车次作为候选车次。
2. 在所有“未指派订单可以追加到候选车次末尾”的可行组合中，优先选择复合`rank`最小的组合；插入后重新评估车次约束并选择最佳车辆。
3. 如果未指派订单无法插入任何候选车次，则从有卸货时间窗的订单中选择最晚卸货时间最小者作为种子订单，构造新的候选车次；种子订单无法成车时保留为未指派订单。
4. 对已确认无法接收任何未指派订单的候选车次提前归档，减少重复约束计算。
5. 所有候选车次处理完成后，将结果覆盖回`workspace`。无法构造或插入的订单保留在未指派订单中。

### alns

ALNS（Adaptive Large Neighborhood Search，自适应大邻域搜索）是项目提供的元启发式优化接口。`alns(cfg)` 读取当前`workspace`中的车次与未指派订单作为初始解，在 DSL 配置的算法参数与 ruin/repair 算子组合下搜索更优解，搜索结束后用最优解**覆盖当前`workspace`**，方法无返回值。配置表的 `load_pool` 字段可填 `load_pool` 创建的车次池：传入时把每个子迭代在 SA 判定前的候选解归档进池，供后续 `spp` 复用；不传时只搜索、不归档。

`alns` 应在脚本的`solve()`内调用，通常放在`construct_knn`等构造启发式之后作为提升阶段。

#### 调用方式

```lua
-- 使用全部默认参数运行一次 ALNS
alns({})

-- 自定义迭代次数与线程数
alns({
  max_iter = 500,
  worker_count = 4,
})

-- 完整配置：算法参数 + ruin/repair 算子
alns({
  max_iter = 500,
  max_unimproved_iter = 200,
  worker_count = 4,
  ruin_operator_params = {
    { code = "RuinRandomRemovalLoad", params = { min_rate = 0.1, max_rate = 0.3 } },
    { code = "RuinRandomRemovalLoad", params = { min_rate = 0.4, max_rate = 0.6 } },
  },
  repair_operator_params = {
    { code = "RepairGreedy", params = { top_rate = 0.2 } },
  },
})

-- 可选：开启内嵌 local search
alns({
  max_iter = 500,
  local_search = { },  -- 使用 ALNS profile 默认值
})

-- 可选：归档进车次池，供 spp 复用
local pool = load_pool({ max_size = 3000 })
alns({ max_iter = 500, load_pool = pool })
spp({ time_limit = 60, load_pool = pool })
```

`alns` 的入参必须是`table`（对应 C++ 的`AlnsStrategyConfig`）；不传任何字段（如`alns({})`）时使用全部默认值。

#### 算法参数（cfg 顶层字段）

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `worker_count` | int | `-1` | 开启执行器的并行数。`-1` 表示自动使用默认硬件并发，其余取值必须为正整数，`0` 与其他负数会抛异常。 |
| `max_iter` | int | `200` | 最大迭代次数（外层 ALNS 主循环），取值范围[1,10000]。 |
| `max_sub_iter` | int | `10` | 最大子迭代次数，取值范围[1,40]。 |
| `max_unimproved_iter` | int | `100` | 连续无改进次数达到该值时提前终止搜索，取值范围>=0；为 `0` 时不做该提前终止。 |
| `max_stagnate_iter` | int | `20` | 最优解超过`最大停滞迭代次数`没有更新，则触发重置当前解，取值范围>=1。 |
| `print_log_interval_iter` | int | `10` | 打印日志的间隔迭代次数，取值范围>=1。 |
| `max_running_time_sec` | int | `600` | 最大运行时长（秒），到时终止搜索，取值范围>=1。 |
| `operator_learning_factor` | double | `0.35` | 算子权重的反应因子 ρ（Ropke-Pisinger）。每个 segment 结束时按 `w ← (1-ρ)·w + ρ·π/θ` 更新一次。必须满足 `0 < x < 1`，否则抛异常。 |
| `operator_initial_weight` | double | `1.0` | 算子初始权重。ruin 与 repair 两组权重都从该值起步，与 σ 分数同量级。必须 `> 0`，否则抛异常。 |
| `operator_min_weight` | double | `0.05` | 算子权重下限。权重更新后取 `max(weight, operator_min_weight)`，避免算子被永久淘汰。必须 `> 0` 且小于 `operator_initial_weight`，否则抛异常。 |
| `operator_weight_update_interval_iter` | int | `5` | 算子权重的更新间隔（外层迭代数）。每个 segment 内累计各算子的得分与使用次数，段末统一更新；必须 `0 < x <= 20`，否则抛异常。 |
| `initial_temperature` | double | `2.0e-2` | 初始**相对**温度 τ₀（无量纲）。接受概率为 `exp(-Δf / (τ·f0))`，`f0` 是初始解的总目标值，故该值不随算例目标值量级变化；建议 `1e-3 ~ 2e-1`，大于 `1` 会告警。`initial_temperature`必须大于 `min_temperature`否则抛异常。 |
| `min_temperature` | double | `2.0e-5` | 最小相对温度 τ_end（无量纲），温度取到该值后不再下降。 |
| `annealing_factor` | double | `0.0` | 冷却系数 α，需满足 `0 < α < 1`；置为 `<= 0` 时由 `α = (τ_end / τ₀) ^ (1 / max_iter)` 自动推导，保证最后一轮恰好降到 τ_end。 |
| `seed` | int | `37` | ALNS 随机种子，实际值 = 该值 + `global_seed`（未配置时按 `0` 计）。 |
| `print_operator_statistics` | bool | `false` | 运行结束后是否打印 ruin×repair 二维算子统计。 |
| `load_pool` | `LoadPool` | 无 | 由 `load_pool({...})` 创建的车次池；传入时把每个子迭代在 SA 判定前的候选解归档进池，供 `spp` 复用。 |
| `ruin_operator_params` | table | 无 | ruin 算子配置数组，详见下文。 |
| `repair_operator_params` | table | 无 | repair 算子配置数组，详见下文。 |
| `local_search` | table | 无 | 内嵌邻域搜索配置，**默认关闭**；写出该子表即开启，详见「alns 内嵌 local search」。 |

终止条件：满足`max_iter`、`max_running_time_sec`，或`max_unimproved_iter`大于`0`且连续无改进次数达到该值时停止。

`seed` 可在全局参数中显式配置，缺省为 `37`。`Parameter.yaml` 设置了 `global_seed` 时，
实际 ALNS 种子 = `seed` + `global_seed`（未设置 `global_seed` 时即 `seed`）。各 ruin 算子的
`seed` 与 repair 算子的 `random_seed` 缺省为 `37`，实际算子种子 = 该值 + 实际 ALNS 种子，
三层种子依次相加、不再互相覆盖。

#### ruin / repair 算子

`ruin`（破坏）与`repair`（修复）算子各以数组形式配置。算法分别为两组算子维护一维权重（都由`operator_initial_weight`初始化），
每轮迭代先按 ruin 权重、再按 repair 权重各转一次轮盘，抽出一个组合执行；某个组合被抽中的概率是该 ruin 与 repair 权重之积。
每个 segment（`operator_weight_update_interval_iter` 轮）内按算子累计得分与使用次数求均值，段末按反应因子
`operator_learning_factor` 更新到对应的 ruin 与 repair 权重上，并限制在`operator_min_weight`以上，避免算子被永久淘汰。

算子得分采用 Ropke-Pisinger 的 σ 分数：

| 判定结果 | 分数 |
| --- | --- |
| 得到新的全局最优解 | `33` |
| 优于当前解 | `9` |
| 被概率接受但劣于当前解 | `13` |
| 被拒绝 | `0` |

其中「被概率接受」的奖励高于「优于当前解」是刻意设计，用于鼓励多样化；绝对尺度与权重初值 `1.0`、反应因子 `0.1` 配套。

开启`print_operator_statistics`时，整个 alns 运行结束后会打印一张 `[ruin][repair]` 二维统计表（每个组合的分数累计、使用次数、平均分）以及 ruin和repair 的单独汇总。
统计只用于观测，不参与权重计算。

ruin 或 repair 算子数组为空时，`alns` 会使用默认算子（
ruin 为 `RuinRandomRemovalLoad`、`RuinRandomRemovalOrder`、`RuinWorstRemovalOrder`、`RuinRandomSegmentRemoval`，
repair 为 `RepairGreedy`、`RepairRegretK`、`RepairNoiseGreedy`，参数取各自默认值）。
每次执行算法前，`alns` 都会打印实际使用的算子及其参数，便于确认默认兜底是否生效。

数组中每个元素为`table`，必含字段`code`（算子编码字符串），可选字段`params`（`table`，算子私有参数，缺省时用算子内部默认值）。
同一`code`可配置多组不同`params`，视为不同算子实例。

```lua
ruin_operator_params = {
  { code = "RuinRandomRemovalLoad", params = { min_rate = 0.1, max_rate = 0.3 } },
  { code = "RuinRandomRemovalLoad" },  -- params 缺省，使用算子默认值
}
```

#### 支持的算子

下文每个 ruin 算子都支持 Shaw 补选，`shaw_*` 参数的语义与默认值一致，各算子小节只说明自己的移除对象。

`shaw_max_rate > 0` 时启用 Shaw 补选：以本次移除的订单为种子，再按空间/时间加权的 Shaw
相近度从本次未被移除的已指派订单中挑订单，补齐当前已分配订单数的
`[shaw_min_rate, shaw_max_rate]` 比例，逐个移入待指派订单池。未指派订单只作锚点参与相近度
计算（作为每个候选最小距离的比较对象），本身不会被移除，也不占用补选数。

| `shaw_*` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `shaw_min_rate` | double | `0.0` | Shaw 补选订单数占当前已分配订单数的最小比例，区间 `[0, 1]`。 |
| `shaw_max_rate` | double | `0.0` | Shaw 补选订单数的最大比例，区间 `[0, 1]`；必须 `>= shaw_min_rate`，为 `0` 时不启用 Shaw 补选。 |
| `shaw_noise_exponent` | double | `3.0` | Shaw 补选的贪心指数 `p`，必须 `>= 1`；越大越偏向与已选集合最相近的订单。 |
| `shaw_spatial_weight` | double | `0.5` | Shaw 补选的空间项权重，必须 `>= 0`。 |
| `shaw_time_weight` | double | `0.5` | Shaw 补选的时间项权重，必须 `>= 0`；启用补选时与空间项权重不可同时为 `0`。 |

**RuinRandomRemovalLoad（ruin）** — 随机移除整车，可附带 Shaw 补选。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `min_rate` | double | `0.1` | 被移除车次数占当前车次数的最小比例，区间 `[0, 1]`。 |
| `max_rate` | double | `0.4` | 被移除车次数的最大比例，区间 `[0, 1]`；必须 `>= min_rate`。 |
| `seed` | int | `37` | 选择车次的随机种子。 |

**RuinRandomRemovalOrder（ruin）** — 随机移除订单。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `min_rate` | double | `0.1` | 被移除订单数占当前已分配订单数的最小比例，区间 `[0, 1]`。 |
| `max_rate` | double | `0.4` | 被移除订单数的最大比例，区间 `[0, 1]`；必须 `>= min_rate`。 |
| `seed` | int | `37` | 选择订单的随机种子。 |

**RuinWorstRemovalOrder（ruin）** — 移除最差订单。

按「把该订单从所属车次摘掉后，该车次目标值的下降量」排序，优先移除收益最大的订单。目标值口径与 repair 一致，
包含硬约束罚分、软约束罚分与计费成本，因此看重的不只是距离，也包括时间窗、可用车辆与计费项的影响。

排序后按 `pos = ⌊n · y^p⌋`（`y ~ U(0,1)`）随机取位：`p` 越大越集中在收益最高者，`p = 1` 等价于在候选池上均匀随机。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `min_rate` | double | `0.1` | 被移除订单数占当前已分配订单数的最小比例，区间 `[0, 1]`。 |
| `max_rate` | double | `0.3` | 被移除订单数的最大比例，区间 `[0, 1]`；必须 `>= min_rate`。 |
| `seed` | int | `37` | 选择订单的随机种子。 |
| `noise_exponent` | double | `3.0` | 贪心指数 `p`，必须 `>= 1`；越大越偏向收益最高的订单。 |

**RuinRandomSegmentRemoval（ruin）** — 随机连续片段移除。

按随机顺序逐条遍历车次，每条车次至多破坏一次：比较该车次的提货 node 数与卸货 node 数，取 node 数多的一侧，
在整链过滤出的该侧 pick / drop node 列表（按链序排列）中随机取连续区间，起点 `[0, n-1]` 与长度
`[1, n-start]`，把片段内 node 上的订单整段移入待指派订单池。片段跨过目标移除量时仍整段移除，该车次处理完即停。

SPMD 下提货侧恒为 1 个 node，因此几乎总在卸货侧取片段；提货侧与卸货侧 node 数相等时取卸货侧，
该场景下片段即整条车次。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `min_rate` | double | `0.1` | 目标移除订单数占当前已分配订单数的最小比例，区间 `[0, 1]`。 |
| `max_rate` | double | `0.3` | 目标移除订单数的最大比例，区间 `[0, 1]`；必须 `>= min_rate`。 |
| `max_ruin_load_count` | int | `5` | 本次最多破坏的车次数，必须 `>= 1`；达到上限即停。 |
| `seed` | int | `37` | 抽取车次顺序、片段起点与长度的随机种子。 |

**RepairGreedy（repair）** — 贪心修复。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `random_seed` | int | `37` | 随机选择候选方案的随机种子。 |
| `top_rate` | double | `0.2` | 从修复矩阵中按代价排序取前 `top_rate` 比例的候选方案，再随机选一个落实；区间 `[0, 1]`。 |

**RepairRegretK（repair）** — Regret-K 后悔式修复。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `regret_k` | int | `2` | 后悔值阶数 K，必须 `>= 2`。 |

每轮对每个未指派 segment 取最多 K 个最优插入方案，按以下三级优先级选择：

1. 只有 1 个可行方案：最高优先级；同层内按最优 `delta` 最小者优先。
2. 有 2 ~ K-1 个可行方案：先按实际候选计算基础 regret `Σ(c_i - c_1)`，再加稀缺奖励 `(K-n) × (c_n - c_1 + 1)`。
3. 有至少 K 个可行方案：计算标准 Regret-K `Σ_{i=2..K}(c_i - c_1)`。

其中 `n` 为该 segment 的可行方案数，`c_1 ≤ ... ≤ c_n` 为按 `delta` 升序排列的候选方案。同层内选择 regret 最大的 segment，并落实其最优插入方案；当所有未指派 segment 都没有可行方案时，新建车次兜底。

**RepairNoiseGreedy（repair）** — 相对噪声贪心修复。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `random_seed` | int | `37` | 抽取噪声值的随机种子。 |
| `noise_strength` | double | `0.1` | 噪声强度，取值 `(0, 1]`；每个可行插入位置抽取 `[-noise_strength, noise_strength]` 内的噪声值。 |
| `min_noise_scale` | double | `1.0` | 噪声幅度的绝对下限，与插入代价增量同量纲；`delta` 接近 0 时由它决定噪声幅度。 |

每轮按 `噪声成本 = 代价增量 + 噪声值 × max(|代价增量|, min_noise_scale)` 为全部可行插入位置计算噪声成本，
落实噪声成本最小者；噪声值每轮重新抽取，因此同样的修复矩阵在不同轮次（以及不同种子）下可能选择不同的插入顺序。
当没有任何可行插入位置时，新建车次兜底。

#### 错误处理

- `ruin_operator_params` / `repair_operator_params` 中元素缺少`code`字段、或`code`不是已注册算子时，抛异常并中断脚本加载。
- 算子参数取值非法（如比例越界、`min_rate > max_rate`、学习因子不在`(0,1)`）时抛异常。
- `params`存在但不是`table`时抛异常。
- `local_search`子表解析失败（子表不是`table`、出现未知算子`code`、字段类型错误）时，只打印`warn`并禁用内嵌 local search，不中断`alns`。

#### alns 内嵌 local search

`alns` 支持在内层子迭代中可选地执行一次邻域搜索，用于在 repair 之后、SA 判定之前对候选解做局部改进。
默认关闭：`alns({})` 不会执行邻域搜索，行为与未引入该功能时一致。

其中，`local_search` 键缺失视为关闭，键存在即开启。

```lua
alns({
  max_iter = 500,
  local_search = { },
})

alns({
  local_search = {
    epsilon = 1e-6,
    operators = { { code = "LsIntraRouteExchange" } },
  },
})
```

`local_search` 的字段与独立策略步 [local_search](#local_search) 完全一致；未显式配置时使用 `LsParameter{}` 与算子参数结构体的默认值。

内嵌搜索与独立策略步一样跑完整全量搜索（直到一整个 pass 都没有改进），并且会在 ALNS 每个子迭代触发一次，代价可能很高。调试时建议先用较小的问题规模，或只在 `operators` 中保留少量算子。内嵌搜索复用 ALNS 外层构建的订单 K 近邻图做候选剪枝（见 [local_search](#local_search) 的语义与保证）。

运行期前置条件不满足（`workspace` 中存在空车次或不可行车次、无法按当前装卸模式创建 move 适配器）或配置的参数非法时，首次执行会打印一次`warn`并禁用内嵌 local search，不中断`alns`。

成功执行时，每次邻域搜索的报告以`debug`级别输出（需要日志级别允许`debug`才能看到）。

### local_search

邻域搜索（local search）在保持订单指派关系不变的前提下，对当前解做局部重排以降低目标值：只搬动、交换或反转已指派订单在车次内的顺序或所属车次，**不插入未指派订单、不改派车型、不增删车次**（v1 禁止把车次搬空）。搜索结束后用改进后的解**覆盖当前`workspace`**，方法无返回值。

「可移动单元」是车次链上的停靠节点，可动哪一侧由装卸模式决定：SPMD（单提多卸）只有卸货（drop）节点可动，MPSD（多提单卸）只有提货（pick）节点可动，MPMD（多提多卸）与 PDP（提货卸货可交错）两侧都可动，单元按「先提货节点、再卸货节点」编号，一次 move 的块只能由同一类节点组成。一个节点携带该站点上全部订单的 activity，搬动节点时块内订单的另一侧 activity 一起迁到目标车次：优先并入目标车次同站点的对侧节点，没有则 drop 放进卸货区末尾、pick 放进提货区开头（PDP 即链尾与链首）。SPMD / MPSD 下目标车次只有唯一的对侧节点，并要求与源车次同站点。因此 relocate/or-opt 可理解为搬运一段连续停靠点，2-opt 为反转同一车次内一段连续节点，exchange 为交换两个块（同车或跨车），2-opt* 为两条车次的尾部节点段互换（新 A = A 前缀 + B 尾部，新 B = B 前缀 + A 尾部）。

#### 调用方式

```lua
-- 默认：7 个邻域实例（同车/跨车的 relocate、or-opt、exchange，加跨车 2-opt*），跑到局部最优
local_search({})

-- 调整改进阈值、只启用部分邻域（同 code 不同 params 视为不同实例）
local_search({
  epsilon = 1e-6,
  operators = {
    { code = "LsIntraRouteRelocate" },                                                    -- 同车 relocate
    { code = "LsIntraRouteRelocate", params = { min_chain_len = 2, max_chain_len = 3 } }, -- 同车 or-opt
    { code = "LsInterRouteRelocate" },                                                    -- 跨车 relocate
    { code = "LsInterRouteRelocate", params = { min_chain_len = 2, max_chain_len = 3 } }, -- 跨车 or-opt
    { code = "LsIntraRouteExchange" },                                                    -- 同车 exchange
    { code = "LsInterRouteExchange" },                                                    -- 跨车 exchange
    { code = "LsTwoOpt" },                                                                -- 2-opt
    { code = "LsTwoOptStar" },                                                            -- 跨车 2-opt*
  },
})
```

`local_search` 的参数必须是`table`；不传参数、传入`nil`或空表时使用默认参数。该方法应在已有初始解之后调用（例如`construct_knn`之后），
并且要求`workspace`中每个车次非空且可行，否则抛异常并中断脚本。

#### 参数（cfg 顶层字段）

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `epsilon` | double | `1e-9` | 严格改进阈值：目标值下降超过该值才提交，取值范围>=0。 |
| `improvement` | string | `"best"` | 改进策略：`"best"` 扫完本 pass 全部候选后只提交最优的一个；`"first"` 一旦遇到可行且改进的候选就立即提交并进入下一 pass。只接受这两个值。 |
| `max_evaluated` | int | `0` | 评估次数上限，`0` 表示不限；统计口径是**所有 local search report 的 `evaluated` 之和**。达到上限后不再评估新候选，本 pass 已找到的最优 move 照常提交，然后终止（`reason=max_evaluated`）；预算已用尽后的内嵌调用会直接跳过（`passes=0`）。 |
| `knn_neighbor_count` | int | `10` | KNN 结构剪枝用的近邻数，必须>=0；`0` 表示不做 KNN 剪枝，只保留里程增量剪枝。k 越小剪枝越狠（评估次数更少、解质量取舍更明显）。 |
| `operators` | table | 无 | 邻域算子实例数组，详见下文。缺省或空数组时使用默认 7 个邻域实例。 |

**当前版本没有时间预算、move 数上限、候选数上限**：不配 `max_evaluated` 时搜索一直跑到一整轮（pass）再也找不到改进 move 为止；提前退出只有两种——`improvement = "first"` 找到改进 move 时结束本 pass，或评估次数达到 `max_evaluated`。

#### 算子配置

`operators` 为数组，每个元素是`table`：必含`code`（算子编码字符串），可选`params`（`table`，算子私有参数，缺省时用算子内部默认值）。同一`code`可配置多组不同`params`，视为不同算子实例。`operators`缺省或为空数组时使用默认 7 个邻域实例：同车 relocate、同车 or-opt、同车 exchange、跨车 relocate、跨车 or-opt、跨车 exchange、跨车 2-opt*。

路线内部（intra-route）与跨路线（inter-route）是各自独立的`code`：前者只在同一车次内搬动，后者只在不同车次之间搬动，因此可以按需只启用其中一侧。

```lua
operators = {
  { code = "LsIntraRouteRelocate" },  -- params 缺省，使用算子默认值
}
```

**LsIntraRouteRelocate / LsInterRouteRelocate（relocate / or-opt）** — 把一段连续可移动单元搬到同一车次的其它位置（intra）或另一个车次（inter）。默认实例中 `min_chain_len = max_chain_len = 1` 为 relocate，`min_chain_len = 2, max_chain_len = 3` 为 or-opt。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `min_chain_len` | int | `1` | 最短搬运链长，必须>=1。 |
| `max_chain_len` | int | `1` | 最长搬运链长，必须>=`min_chain_len`；`1`即 relocate，`2~3`即 or-opt。 |

**LsIntraRouteExchange / LsInterRouteExchange（exchange）** 
— 交换两个可移动单元：同一条车次内的两个单元（intra）或不同车次的两个单元（inter）。
没有可配置参数。

**LsTwoOpt（2-opt）** — 反转同一车次内一段连续可移动单元（SPMD 下为 drop 子序列，MPSD 下为 pick 子序列，MPMD/PDP 下为同侧子序列，且 PDP 要求反转区间内不同时含某个订单的 pick 与 drop）。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `min_span_len` | int | `2` | 最短反转长度，必须>=2。 |
| `max_span_len` | int | `0` | 最长反转长度，`0`表示不限；非 0 时必须>=`min_span_len`。 |

**LsTwoOptStar（2-opt\*，跨车尾部交换）** — 
两条可互换目标车次各取一段尾部连续可移动单元互换（新 A = A 的前缀 + B 的尾部，新 B = B 的前缀 + A 的尾部），
SPMD 下要求两条车次共享同一 PICK 站点，MPSD 下要求共享同一 DROP 站点，MPMD/PDP 下不限制车次对。默认 `min_tail_len = 2`，与只交换单单元的 `LsInterRouteExchange` 拉开候选空间。

| `params` 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `min_tail_len` | int | `2` | 最短尾部段长，必须>=1；默认 2 避免与 exchange 的单单元交换同质。 |
| `max_tail_len` | int | `0` | 最长尾部段长，`0`表示不限；非 0 时必须>=`min_tail_len`。 |

#### 语义与保证

- 只搬动已指派订单：已指派订单集合、车次数、各车次车型、未指派订单在搜索前后不变；会导致空车次的候选直接丢弃。
- 每个候选在受影响车次的副本上执行 move，并调用`Problem::eval_load`全量重评；不可行候选丢弃，可行且目标值下降超过`epsilon`才提交。
- 搜索过程中当前解的目标值不会上升（只接受改进 move）。
- 每个 pass 的起点算子按 pass 序号轮转（第 1 个 pass 从实例 0 开始，第 2 个从实例 1 开始，依次循环），避免总是同一个算子先拿到改进。
- `improvement = "best"`：每个 pass 枚举**所有**算子实例的全部候选，评估完后只提交其中目标值最优的一个（同值取先生成者，保证确定性），然后进入下一个 pass。
- `improvement = "first"`：按轮转顺序逐个算子、逐个候选评估，遇到第一个可行且目标值下降超过`epsilon`的候选就提交，本 pass 立即结束并进入下一 pass；本 pass 剩余候选不再枚举。因此 `first` 通常评估次数更少、单步更贪心，最终解质量可能不如 `best`，`passes` 与 `applied` 也会更多。
- 终止原因有三种：`no_improvement`（本 pass 产出了候选但没有改进 move）、`no_candidate`（所有算子都不再产候选）、`max_evaluated`（评估次数达到 `max_evaluated`）。
- 候选在评估前依次经过四层检查：
  1. **结构预检**：结构上必然非法的候选直接丢弃（块越界、同车挪回原位、跨车把源车次搬空、SPMD/MPSD 跨车站点不一致、PDP 同车搬块后 pick 晚于 drop、2-opt 反转区间含完整订单对、exchange 两块重叠），计入 `pruned`。
  2. **重复候选去重**：同一 pass 内按 move 生效后涉事车次的站点序列哈希去重，落到同一序列的候选只评估第一个，计入 `pruned`。
  3. **里程增量剪枝**：按受影响车次的停车点序列算出 move 生效后的里程变化，里程增加（增量 > 0）的候选直接丢弃；涉事车次当前不可行、或里程无法判定时保留候选交给评估阶段。
  4. **KNN 结构剪枝**：move 执行后**新建的相邻停车点对**里，至少要有一对的订单构成 K 近邻边，否则直接丢弃，计入 `pruned`。
  relocate 看（目标槽位前驱, 块首）与（块尾, 目标槽位后继），
  exchange 看两个块互换后各自的左右邻居（2-opt* 两段都在尾部，右侧没有邻居，只看左侧），
  2-opt 看（段前, 段尾）与（段首, 段后）；一对相邻点都取不到时（例如只有单个停车点的车次）保留候选。
  
- 里程剪枝阈值是 0，没有可调参数。它假设「里程增加不会带来目标值下降」，因此当硬约束惩罚或计费成本可能因里程增加而下降时，被剪掉的候选里可能含有真实改进；遇到这种情况可以关掉该层剪枝再对比。
- 近邻图由搜索器持有：近邻数取 `knn_neighbor_count`，配成 `0` 时跳过 KNN 剪枝（只跑里程增量剪枝）。`local_search` 在调用时按当前解建图，同一次搜索的所有 pass 复用；`alns` 内嵌搜索在首次使用时建一次图，整个求解过程复用，不会每次局部搜索都重建（不同调用的 `knn_neighbor_count` 以首次建图时为准）。剪枝是启发式：它假设改进只来自相邻停靠点之间的行程缩短，因此被剪掉的候选可能含有非相邻方向的改进，k 越小剪得越狠、解质量换速度的取舍越明显。
- 剪枝后候选规模仍随车次数、单车间停靠点数与链长/跨度组合增长，规模大时单次调用可能很慢。
- 运行结束后通过策略方法日志打印报告摘要，例如（数字为示例，随算例与算子配置变化；`generated = pruned + dist_pruned + evaluated`）：

```text
local_search: obj 3402554.00 -> 3396398.00 (delta -6156.00), passes=3, generated=385, pruned=5, dist_pruned=355, evaluated=25, feasible=14, applied=2, elapsed=0ms, improvement=best, reason=no_improvement
  op[0]=LsIntraRouteRelocate generated=... pruned=... dist_pruned=... evaluated=... feasible=... applied=... delta=...
  op[3]=LsInterRouteExchange generated=... pruned=... dist_pruned=... evaluated=... feasible=... applied=... delta=...
  ...
```

#### 错误处理

- 参数不是`table`、`operators`不是数组、`params`不是`table`、字段类型错误、或`code`不是已注册算子时，抛异常并中断脚本。
- 算子参数取值非法（如`min_chain_len < 1`、`max_chain_len < min_chain_len`、`min_span_len < 2`、`min_tail_len < 1`、`max_tail_len` 非 0 且小于 `min_tail_len`）、`epsilon`为负/非有限数、或`improvement`不是`"first"`/`"best"`时抛异常。
- `workspace`中存在空车次或不可行车次时抛异常并中断脚本（应先跑`construct_knn`等构造/修复方法）。

### route_elimination

在 `workspace` 当前解上搜索「删除一条车次，把它的订单（连同当前未指派订单）插回其它车次；普通插入不可行时，允许累计抽出少量客户后再插入」，按严格字典序比较候选，只有严格改进时才写回。

```lua
construct_knn()
route_elimination()                 -- 默认参数
route_elimination({ max_eject_per_insert = 2, beam_width = 8 })
```

比较键是 `(未指派 Order 单元数, 车次数, total_obj_val())`，逐项比较：未指派订单数不增是硬前提（可减少：删车次时当前未指派订单也会被一并插回），其次才比车次数与目标值。

#### 参数

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `max_eject_per_insert` | int | `3` | 单次插入尝试内最多累计抽出的客户数，取值 `1..3` |
| `beam_width` | int | `12` | 束搜索每层保留的候选状态数，`>= 1` |
| `gls_alpha` | double | `1` | 束评分中弹出客户数的权重，`>= 0` |
| `gls_beta` | double | `1` | 束评分中被弹出客户惩罚和的权重，`>= 0`；`0` 关闭 GLS 惩罚项 |
| `max_delete_routes` | int | `0` | 最多尝试删除的车次数，`0` 表示不限制（多起点时每个起点独立计数） |
| `starts` | int | `1` | 独立随机化搜索次数，`>= 1`；`1` 为确定性单趟 |
| `max_pool_retries` | int | `2` | 池订单插回失败后放回池底重试的次数上限，`>= 0` |
| `eps` | double | `1e-9` | 目标值比较的绝对阈值，必须为正 |

#### 语义与保证

- 只在字典序严格改进时写回 `workspace`；未改进时 `workspace` 保持原状。
- 写回后每条车次都通过 `Problem::eval_load`；不会用「增加未指派订单」换取更少车次。
- 抽出客户最终都会插回其它车次，插不回的一律退回未指派，因此未改进的候选会被拒绝。
- 插回失败的池订单会放回池底重试，同一订单重试不超过 `max_pool_retries` 次；用尽仍插不回才退回未指派。
- 束搜索评分 = `gls_alpha × 本次弹出客户数 + gls_beta × Σ惩罚`，同分再比目标值；惩罚 `p[v]` 每次删除尝试重置为 `1`，订单走弹出路径插入成功时 `p[v] += 1`，只影响束内候选排序，不参与可行性与写回判定。
- 单次删除车次的累计抽出客户数不超过池初始订单数（被删车次订单 + 当前未指派订单），搜索必然终止。
- `starts > 1` 时从同一输入独立跑 `starts` 趟：起点 0 为标准单趟（与 `starts = 1` 一致），其余起点随机打乱车次尝试顺序，按比较键取各起点最优，因此结果不会比单趟差。随机种子 = `global_seed`（`Parameter.yaml` 配置时）+ 起点下标，未配置时只用起点下标，同输入结果可复现。每轮仍对候选取字典序最优，所以随机起点只有配合 `max_delete_routes` 截断时才会探索出不同组合。

#### 报告与错误

成功执行后日志输出一行报告，例如：

```
route_elimination: loads 12 -> 10, unassigned 0 -> 0, obj 5230.10 -> 5102.75, rounds=2, deleted_routes=2, elapsed=35ms, improvement=true
```

参数类型错误、取值越界或出现未知字段时抛 `std::invalid_argument` 并中断脚本，错误消息带 `route_elimination:` / `route_elimination.<field>` 前缀。

### load_pool

创建车次池对象，池的生命周期由脚本变量持有：脚本结束或变量被覆盖后释放。池保存历史车次的深拷贝，供 `alns` 归档、`spp` 读取；`spp` 只读池，不写池。

```lua
local pool = load_pool({ max_size = 3000 })
alns({ max_iter = 500, load_pool = pool })
log(string.format("pool size = %d", pool:size()))
spp({ time_limit = 60, load_pool = pool })
```

`load_pool` 的入参必须是 `table`（字段可全部省略），返回的池对象提供 `pool:size()` 读取当前条目数。

#### 参数

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `max_size` | int | `3000` | 池条目上限，必须为正整数。达到阈值后按「订单覆盖」保护规则裁剪，实际规模可能略高于上限。 |
| `prune_threshold_ratio` | int | `80` | 触发裁剪的规模阈值，取 `max_size` 的百分比，范围 `[0, 100]`。 |
| `prune_check_period` | int | `20` | 每多少次 `add_batch` 检查一次是否触发裁剪，`0` 表示不触发。 |
| `prune_fraction` | double | `0.2` | 每次裁剪淘汰的目标比例，范围 `(0, 1]`。 |
| `jaccard_threshold` | double | `0.8` | 近似重复列合并的 Jaccard 阈值，范围 `[0, 1]`。 |
| `value_used_bonus` | double | `1.0` | 价值评分中「被 SPP 选中过」的奖励系数，`>= 0`。 |
| `value_recent_bonus` | double | `0.5` | 价值评分中「近期被选中」的奖励系数，`>= 0`。 |
| `value_recent_window` | int | `50` | 「近期」的窗口（epoch 数），`>= 0`。 |

裁剪保证：只要池中曾有某个订单被覆盖，裁剪后该订单至少保留一条候选车次；因此池规模可能略高于 `max_size`，所有条目都不可省略时提前停止。

参数类型错误、取值越界或出现未知字段时抛 `std::invalid_argument`，错误消息带 `load_pool:` / `load_pool.<field>` 前缀。池只能在创建它的 `solve()` 脚本内使用：`workspace` 与 `Problem` 释放后池即失效，不要跨 `solve()` 复用。

### spp

在 `workspace` 当前解上求解集合划分：行是输入解的 `orders_view`（已指派与未指派订单），列是订单全部落在该范围内的历史车次，再加当前解的车次（临时借用，不写入池）；每个订单要么被恰好一列覆盖，要么保持未指派（每行带一个松弛列），因此池覆盖不完整时仍可求解。每辆被列引用的车另有一行容量约束：选中该车的列数不超过候选解可用的车辆数量，选列阶段就避开车辆不足的组合。输入解存在未指派订单时求解两阶段：先最小化未指派 Order 单元数，再固定该值最小化所选车次的 `total_obj_val()` 之和；输入解没有未指派订单时所有行都能被当前车次覆盖，跳过第一阶段直接最小化目标值。写回仍按 `(未指派 Order 单元数, 车次数, total_obj_val())` 严格比较。配置表的 `load_pool` 字段必须是 `load_pool` 创建的车次池，缺失时抛 `std::invalid_argument`。

```lua
local pool = load_pool({ max_size = 3000 })
alns({ max_iter = 100, load_pool = pool })
spp({ time_limit = 10, presolve = true, load_pool = pool })
```

池内车次按「订单覆盖集合」去重，保留目标值更低的一条；规模超限时按价值（目标值 × (1 + 使用次数奖励 + 近期使用奖励)）排序，先合并 Jaccard 相似度超过 0.8 的近似重复列，再淘汰低价值列。因此池里的车次可能来自同一个解的片段，多条列可能占用同一辆车；车辆容量约束保证选中的列合计不超过各车可用数量。

#### 参数

| 字段 | 类型 | 默认值 | 说明 |
| --- | --- | --- | --- |
| `time_limit` | double | `60.0` | HiGHS 求解时间上限（秒），`> 0` |
| `presolve` | bool | `true` | 是否开启 HiGHS presolve |
| `log` | bool | `false` | 是否把 HiGHS 求解日志写入本次运行的 logger（控制台与日志文件，带 logger 格式） |
| `mip_rel_gap` | double | `0.0` | MIP 相对 gap 终止阈值，`0.0` 表示求到最优；必须 `>= 0` |
| `load_pool` | `LoadPool` | 无 | 必填，由 `load_pool({...})` 创建的车次池；缺失时抛 `std::invalid_argument`。 |

#### 语义与保证

- 行覆盖 `workspace` 的全部订单（含当前未指派订单），每行约束为 `选中列 + 松弛列 = 1`；未被任何池列覆盖的订单保持未指派，不会导致问题不可行。
- 两阶段字典序求解：先最小化未指派订单数，再固定该值最小化所选车次的 `obj_val` 之和；得到的组合再按 `total_obj_val()` 做严格判定，只有严格更小才写回，未改进时 `workspace` 保持原状。
- 车辆容量约束：每辆被列引用的车一行，上界为候选解可用的车辆数量（当前解的车辆资源扣除既有占用、释放当前解车次后的剩余数）；写回前仍按顺序占用选中车次的车辆并复核可用数量，任一车辆不可用则放弃本次结果。
- 当前解的车次作为临时列参与求解，保证模型至少能复现当前解，池列可与当前车次互相替换；只有选中的池列会记录使用次数与最近选择时间，影响后续裁剪时的价值评分。
- 池内没有可用的池列时跳过本次求解，`workspace` 保持原状。

#### 报告与错误

成功或失败都会输出一行报告；`improved=true` 时在这行之后追加三行变化，例如：

```
spp: rows=57, columns=100, selected=43, obj=5102.75, solved=true, status=Optimal, gap=0.0000%, improved=true, elapsed=35ms
spp: unassigned orders 6 -> 0
spp: loads 43 -> 41
spp: cost 11102.75 -> 5102.75
```

`status` 是 HiGHS 最后一次 run 的模型状态（`Optimal`、`Time limit reached` 等），`gap` 是该次 run 的 MIP 相对 gap；关闭 `log` 时据此判断是否求得最优解、time limit 停下时还差多少（无可行解时 gap 为 `inf`）。

失败原因出现在 `message` 字段（`empty pool`、HiGHS 求解失败、`selected columns exceed vehicle availability` 等）。

参数类型错误、取值越界或出现未知字段时抛 `std::invalid_argument` 并中断脚本，错误消息带 `spp:` / `spp.<field>` 前缀。
