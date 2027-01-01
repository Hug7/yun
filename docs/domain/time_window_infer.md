# 时间窗

## 术语

### 时间窗定义

时间窗是指一个闭合的时间区间，包含最早时间(`early`)和最晚时间(`late`)，形如`[early,late]`，可以赋予订单的提\卸货时间段、仓库和门店等节点的作业时间段的业务属性。

### 多段时间窗

节点的时间窗是可以有多段的来应对午休和高峰期没有提卸货能力的问题。

### 作业口径

时间窗对作业的约束有开始作业口径和完成作业口径两种，由 `Parameter.yaml` 的 `time_window_mode` 选择，缺省为开始作业口径：

* `START_BY_LATE`（缺省）：在窗口内**开始**作业即可，到达（开工）不晚于 `late` 视为可行，离开时间允许超过 `late`。
* `FINISH_BY_LATE`：要在窗口内**完成**作业，离开时间不晚于 `late`。此时到达（开工）的最晚时刻为 `late - work_time`，且窗长 `late - early` 小于 `work_time` 的窗口不可用，不参与推导。

### 超时

开始作业口径下，到达节点的时间超过了规定窗口的 `late` 计为超时；完成作业口径下，完成作业的时刻 `到达 + work_time` 超过 `late`（等价于到达晚于 `late - work_time`）计为超时。超时时间为超出的秒数。

### 等待

到达节点的时间小于最近时间窗的`early`则视为等待，要等到`early`时间才能开始作业，期间耗费的时间定义为等待时间。

### 工作时间

节点的持续作业时间，常要求在时间窗内完成。

### 行驶时间

两个节点之间的行驶时长。

## 时间窗推导

时间窗推导是指在路由中基于每个节点的作业能力和路网信息考虑时间窗需求，以不超时少等待为标准推演各个节点的预计到达时间、开始作业时间、离开时间的范围。  

记节点作业时间为 `work_time`、从上一节点驶来的耗时为 `cost_time`、可达到达区间为 `[early_arr, late_arr] = 上一节点离开区间 + cost_time`、最晚到达时刻为 `latest = late - work_time`（完成作业口径）或 `late`（开始作业口径）：

* 正常：可达到达区间与 `[early, latest]` 相交，到达区间取交集，离开区间为到达区间加 `work_time`。
* 等待：最晚到达早于 `early`，等到 `early` 开始作业，等待时间为 `early - 最晚到达`。
* 超时：最早到达晚于 `latest`，超时时间为 `最早到达 - latest`。

多段窗口时先剔除完成作业口径下不可用的窗口，再对每个可用窗口试算：与可达到达区间相交的窗口都生成计划；都不相交时，在等待计划与超时计划里取等待时间或超时时间最短的一个。

时间窗推导的python伪代码如下：

```python
class TimeWindow:
    """
    时间窗
    """
    early: int # 时间窗开始时间
    late: int # 时间窗结束时间

class TimeWindowPlan:
    """
    计划时间
    """
    early_arr: int # 最早到达时间
    late_arr: int # 最晚到达时间
    early_depart: int # 最早离开时间
    late_depart: int # 最晚离开时间
    wait_time: int # 等待时间
    over_time: int # 超时时间

def latest_arrival(cur_node_tw: TimeWindow, cur_node_work_time: int, mode: str) -> int:
    """最晚到达(开始作业)时刻"""
    if mode == "FINISH_BY_LATE":
        return cur_node_tw.late - cur_node_work_time
    return cur_node_tw.late

def is_window_usable(cur_node_tw: TimeWindow, cur_node_work_time: int, mode: str) -> bool:
    """窗口内能否放下本次作业; 开始作业口径下窗口总是可用"""
    if mode == "FINISH_BY_LATE":
        return cur_node_work_time <= cur_node_tw.late - cur_node_tw.early
    return True

def infer(pre_node_tw_plan: TimeWindowPlan,
          cur_node_tw: TimeWindow,
          cur_node_work_time: int,
          pre2cur_cost_time: int,
          mode: str) -> TimeWindowPlan:
    # 前提: 调用方已剔除不可用的窗口, 单窗口推导不会遇到不可用窗口
    res_tw_plan: TimeWindowPlan = TimeWindowPlan()

    early_arr = pre_node_tw_plan.early_depart + pre2cur_cost_time
    late_arr = pre_node_tw_plan.late_depart + pre2cur_cost_time
    latest = latest_arrival(cur_node_tw, cur_node_work_time, mode)

    if early_arr <= latest:
        if late_arr >= cur_node_tw.early:
            # normal
            res_tw_plan.early_arr = max(early_arr, cur_node_tw.early)
            res_tw_plan.late_arr = min(late_arr, latest)
            res_tw_plan.early_depart = res_tw_plan.early_arr + cur_node_work_time
            res_tw_plan.late_depart = res_tw_plan.late_arr + cur_node_work_time
        else:
            # case of wait time
            res_tw_plan.early_arr = late_arr
            res_tw_plan.late_arr = late_arr
            res_tw_plan.early_depart = cur_node_tw.early + cur_node_work_time
            res_tw_plan.late_depart = cur_node_tw.early + cur_node_work_time
            res_tw_plan.wait_time = cur_node_tw.early - late_arr
    else:
        # case of over time
        res_tw_plan.early_arr = early_arr
        res_tw_plan.late_arr = early_arr
        res_tw_plan.early_depart = early_arr + cur_node_work_time
        res_tw_plan.late_depart = early_arr + cur_node_work_time
        res_tw_plan.over_time = early_arr - latest

    return res_tw_plan
```

说明：实现里只有 `FINISH_BY_LATE` 会检查窗口可用性。开始作业口径下窗长小于 `work_time` 的窗口仍然可用：可以在 `late` 开始作业，离开时间超过 `late` 也不会判超时。
