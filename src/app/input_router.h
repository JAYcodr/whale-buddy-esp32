#pragma once

#include <stdint.h>

#include "app/swipe_ctrl.h"
#include "hw/bus.h"
#include "ui/canvas.h"

namespace app {

struct ActionCtx;

// 真人输入计数（只统计硬件来的事件，不含串口/手势注入）。
// 性能记录模式用它标记「这一格被人碰过」，避免把人手打断的帧算成设备能力。
extern volatile uint32_t g_realTouchCount;

// 触控、按键、串口注入与虚拟手势路由。
struct InputRouter {
  static constexpr uint32_t kKey1LongMs = 800u;

  int16_t  tpStartX       = 0;
  int16_t  tpStartY       = 0;
  int16_t  tpLastY        = 0;
  bool     tpActive       = false;
  bool     tpDraggedV     = false;
  bool     settingsGrab   = false;
  bool     chatHoldActive = false;
  uint32_t key1DownAt     = 0;
  bool     key1LongFired  = false;
  SwipeCtrl swipe{};

  void poll(ActionCtx& ctx, Arduino_Canvas* canvas, const BusSnapshot& snap,
            uint32_t& lastInteractMs);
};

}  // namespace app
