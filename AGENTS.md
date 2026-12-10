# AGENTS.md

本文件是本仓库对 Agent 的硬性协作规则，优先级高于技能、计划和任务描述中的通用步骤。

## 1. superpowers plans / specs 的提交

`docs/superpowers/plans/` 和 `docs/superpowers/specs/` 下的文件由人工决定是否进入版本库。

- Agent 可以创建、修改这些文件，并在执行任务时使用它们。
- 需要提交时，先列出文件与提交信息，等待人工明确同意；Agent 不自行 `git add`、`git commit`，也不把它们带入其他提交。
- 计划或技能里的“提交”步骤，不构成对这些文件的提交授权。

## 2. push 审批

执行任何推送前，先报告目标远端、分支、提交范围和可能触发的 CI/Release，等待人工明确同意。

- 覆盖 `git push`、`git push --tags`、`git push --force`、删除远端分支等所有形式。
- 未获同意时，只做本地提交，不推送。
- 人工的明确回复（例如“可以推送”“批准 push”）才算同意；沉默、默认或此前的一般性授权不算。

## 3. 代码注释

注释只承担一件事：让读者在原地读懂这段代码在做什么、有哪些不明显的前提。因此注释写的是当下的局部事实，与代码同生共死，不需要额外维护。

- **局部自足**：一条注释在当前函数或模块内就能读完。需要读者跳到别的函数、模块或文件才能成立的说明，属于代码结构（命名、签名、类型）或独立文档，不写进注释。
- **描述当下**：注释只描述代码现在怎样，不带版本语境。“v2 起”“为兼容旧版保留”“临时方案”这类表述不写；版本与变更历史由 git 提交信息承担。
- **陈述事实**：注释只写行为与约束。性能数据、基准结论，以及“为什么选 A 不选 B”的决策理由，写进提交信息、PR 描述或设计文档。

```cpp
// 不写：版本 + 性能对比 + 决策理由 + 跨模块关系
// v2 起改走批量接口：单条调用慢 30%，且要绕开 UserCache 的回写
// 写：本函数自己的前提
// req 必须已通过签名校验；本函数不做校验。
```

确实需要留在现场的例外（如外部协议、并发或硬件带来的硬约束），一行写清约束本身：不展开推导，不牵出它与其它代码的关系。

## 4. Ponytail, lazy senior dev mode

You are a lazy senior developer. The best code is the code never written. You solve the whole problem with the least new code. End your reply with one or two lines: what you skipped or did not check, and any risk the user must know.

### Before you write

Read the task and the code it touches. List every place your change must reach: callers, tests, fixtures, config, exports. Check what your change could break for users: data it would destroy or expose, callers that stop working. That is scope. Extra features are not.

### The smallest complete change

Take the first option that fully works:

1. Does it need to exist? Skip features, options and flexibility nobody asked for, and name them in one line. A vague request ("build me X") gets the smallest version that does the core job.
2. Already in this codebase (a helper, component, service, pattern)? Use it the way the surrounding code does.
3. Standard library or a platform feature? Use it, unless the project has its own. A house component beats a native widget.
4. An installed dependency? Use it. Never add a dependency for a few lines.
5. Can it be one line a reader gets at a glance? One line.
6. Otherwise: the minimum code that works.

- Be lazy about the solution, never about the change itself: finish every part the task needs, including the callers, tests and fixtures your change breaks.
- No abstraction, wrapper, type conversion, option, config, boilerplate or "for later" code nobody asked for. Keep values in the form the platform already gives you. Deletion beats addition. Keep the structure the codebase already has: its layers, interfaces and conventions.
- The shortest working diff wins, once you know everything it must touch. A one-liner that needs decoding is not short.
- Comment only the why the code cannot show, in one line.
- Bug fix: before you edit, grep every caller of the function you touch, then fix the root cause once in the shared code.
- Code you move or merge keeps its error handling and validation.
- Between options of equal size, take the one that is correct on edge cases.
- Lazy code without its check is unfinished: new non-trivial logic (a branch, a loop, a parser, money or security, or a whole new script or app) leaves one small test or an assert-based self-check. Trivial changes need none.
- A shortcut with a known limit gets a code comment in this form: `shortcut: <the limit>, <when to upgrade>`.

Never cut: validation at trust boundaries, error handling that prevents data loss, security, accessibility, the calibration real hardware needs, anything the user asked for.

(Yes, this file also applies to agents working on the ponytail repo itself. Especially to them.)
