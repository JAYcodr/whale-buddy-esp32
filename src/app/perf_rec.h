#pragma once
// 性能记录模式（设备侧）：自己按 perf_plan 的跑单遍历「主题 × 页面 × 场景 × 电源档」，
// 每格把窗口统计写成一行 JSON 落到 TF 卡，跑完一次性取走分析。
//
// 为什么放设备侧而不是宿主逐格驱动：
//   1. 测量窗口里零串口、零网络往返，帧率不被探针本身污染；
//   2. 电池那趟不需要串口（拔线也照跑），只看落卡结果；
//   3. 一轮 150 多格只需 ~10 分钟，比宿主一格一格等快一个量级。
//
// 归 task_ui：所有绘制相关的切换（主题/页面/手势注入）都必须与 canvas 同任务。

#include <stdint.h>

#include "model/perf_plan.h"
#include "model/perf_win.h"
#include "model/settings.h"
#include "model/state.h"

class UiNav;

namespace app {
namespace perfrec {

enum class Mode : uint8_t { OFF = 0, AUTO, LIVE };

// render_loop 每轮调一次：drew=true 表示这一轮真的「绘制 + 推屏」了一帧。
void onLoop(uint32_t nowUs, bool drew, uint16_t pushUs, uint8_t branch, uint8_t targetFps,
            uint8_t page, uint8_t nva, uint8_t anim);

// 转场同步推帧结束后调一次：按批把「帧数 + 总耗时」记进当前窗口。
void onTransRun(uint32_t frames, uint32_t totalUs);

// main 主循环每轮调一次：状态机推进、整套场景切换、开窗关窗、落卡。
void step(uint32_t nowMs, UiNav& nav, const NovaState& st, const NovaSettings& cfg,
          bool& needFull);

bool active();
Mode mode();

// 最近一次 onLoop 看到的 targetFps（串口 stat 里回显，便于核对「目标 vs 实际」）
uint8_t lastTargetFps();

// ── 串口入口（实现见本文件；串口命令解析在 serial_cmd.cpp）──
bool startAuto(uint16_t cellMs, uint32_t delayMs);
bool startQuick(uint16_t cellMs, uint32_t delayMs);
bool startTail(uint16_t cellMs);
bool startTrans(uint16_t cellMs);
bool startLive(uint16_t cellMs);
void stop(uint32_t nowMs);
void printStatus(uint32_t nowMs);
void listFiles();
void clearFiles(bool yes);
bool dumpFile(const char* file);
void mark(const char* note);

}  // namespace perfrec
}  // namespace app
