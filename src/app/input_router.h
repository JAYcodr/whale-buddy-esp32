#pragma once

#include <stdint.h>

#include "hw/bus.h"
#include "ui/canvas.h"

namespace app {

struct ActionCtx;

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

  void poll(ActionCtx& ctx, Arduino_Canvas* canvas, const BusSnapshot& snap,
            uint32_t& lastInteractMs);
};

}  // namespace app
