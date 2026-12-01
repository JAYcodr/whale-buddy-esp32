#pragma once
// 性能记录：把跑单里的一格「摆到设备上」——切主题/页面、注入手势、强制 AOD、拉起审批浮层。
//
// 与 perf_rec 的分工：这里只管「怎么把场景造出来」，perf_rec 管「怎么计时、怎么落卡」。
// 所有动作都是本地合成（不点真屏、不发 MQTT、不写 NVS），只用于测量同一套渲染路径。

#include <stdint.h>

#include "model/perf_plan.h"

class UiNav;

namespace app {
namespace perfscene {

// 应用一格：主题/浅色/电源档进内存设置，切页面，按场景触发动画或手势。
void apply(const perf::Step& p, uint32_t nowMs, UiNav& nav, bool& needFull);

// 窗口内的持续动作：手势/扫光按节奏重放，否则 4 秒里只有 1 秒在动。
void keepAlive(const perf::Step& p, uint32_t nowMs);

// 收尾：撤审批、清 demo 覆盖、退 AOD，回到主屏。
void resetOverrides(uint32_t nowMs, UiNav& nav, bool& needFull);

}  // namespace perfscene
}  // namespace app
