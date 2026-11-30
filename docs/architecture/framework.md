# 项目框架简介

## 关联关系

箭头方向表示依赖或使用关系，即 `A --> B` 表示 `A` 依赖或使用 `B`。实线表示当前代码可验证的生命周期关系或主调用链，虚线表示尚未实现的设计目标。

```mermaid
flowchart LR
    solver[Solver]
    precheck[SolverPrecheck]
    context[SolverContext]
    workspace[Workspace]
    solution[Solution]
    orders[Order]
    dsl["DSL<br/>StrategyManager"]
    funcs["Registered Functions<br/>C++ callbacks"]
    algorithm["Algorithm"]
    function["Function"]
    scenario[Scenario]
    parameter[Parameter]
    problem[Problem]
    editor[LoadEditor]
    constraints["Constraint Managers<br/>Hc / Sc / Cc"]
    visual[VisualManager]

    solver -->|构造并调用| precheck
    solver -->|构造| context
    solver -->|构造| workspace
    solver -->|构造并执行| dsl

    workspace -->|持有| orders
    workspace -->|引用| context
    workspace -->|创建 / 应用| solution

    dsl -->|使用| workspace
    dsl -->|注册并回调| funcs
    funcs -->|使用| function
    funcs -->|使用| algorithm
    function -->|使用| workspace
    algorithm -->|使用| workspace

    context -->|持有| scenario
    context -->|持有| parameter
    context -->|持有| problem
    context -->|持有| editor
    context -->|持有| visual

    problem -->|使用| scenario
    problem -->|使用| parameter
    problem -->|管理| constraints

    editor -->|使用| problem

    classDef planned stroke-dasharray: 5 5
```

## 分层约定：Lua 只到策略层

- **策略层 `solver/`**：唯一读取 Lua 配置的地方。`stra_alns_config` 负责把 `alns { ... }`
  配置转换成结构化参数（`AlnsStrategyConfig`、各算子的 `*Param`），包括键名、类型读取、
  算子 `code` 分发与缺省字段补齐；`stra_construct_config` 负责把 `construct_knn` 的参数表
  转换成 `KnnParameter`；`stra_lc_config` 负责把 `local_search(cfg)` 与 `alns.local_search`
  子表转换成算法层 `LsSearchConfig`（策略层别名为 `LcStrategyConfig`，含 `LsParameter` 与
  `LsOperatorParam` 数组）。`stra_strategy` 注册 `local_search` 策略方法，并在构造
  `AlnsModel` 时把可选的内嵌邻域搜索配置一并传入。
- **算法层 `algorithm/`**：只接收 POD 参数，不依赖 `sol2` / `lua`；参数之间的语义校验
  （如比例区间、`min <= max`、`noise_exponent >= 1`）留在算子构造函数里。初始解构造
  （如 KNN）与邻域搜索（`algo_ls*`）同样属于算法层，策略层只负责 Lua→POD 转换与调用。

新增算子参数时：在算子头文件定义 `*Param`，加入 `AlnsRuinOperatorParam` /
`AlnsRepairOperatorParam` variant，并在 `solver/src/stra_alns_config.cpp` 补上对应的
Lua 字段名与解析分支。Lua 配置面（键名、算子 code、默认值）以
[dsl_user_guide.md](../guides/dsl_user_guide.md) 为准。
