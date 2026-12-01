#pragma once
// 交互式跟手滑屏控制器（连接 model::SwipePager、PSRAM 双缓冲与硬件推屏）。

#include <stdint.h>

#include "model/swipe_pager.h"
#include "ui/canvas.h"
#include "ui/pages.h"

namespace app {

struct ActionCtx;
struct RenderLoop;

struct SwipeCtrl {
  swipe_pager::Pager  pager{};
  UiPage              originPage   = UiPage::HOME;
  UiPage              targetPage   = UiPage::HOME;
  int8_t              preparedDir  = 0;     // 0=未准备，-1=左滑看右页，+1=右滑看左页
  bool                fromCaptured = false;
  bool                needRender   = false;

  static swipe_pager::Config config() {
    swipe_pager::Config c{};
    c.pageW = UI_W;
    return c;
  }

  bool isActive() const { return pager.isActive(); }
  bool isDragging() const { return pager.isDragging(); }
  bool isSettling() const { return pager.isSettling(); }

  static bool canStart(UiPage curPage, const NovaState& st);

  // 尝试在 SETTLING 期间“接住”页面；返回 true 表示接住并接管本轮触摸。
  bool onTouchDown(int16_t x, uint64_t nowUs);

  // 触摸移动：判定横向启动或更新跟手位移，并按需捕获首帧双页快照。
  bool onTouchMove(ActionCtx& ctx, Arduino_Canvas* canvas,
                   int16_t x, int16_t y, int16_t startX, int16_t startY, uint64_t nowUs);

  // 触摸抬起：进入临界阻尼弹簧收尾。返回 true 表示由滑屏控制器接管，不再走 onSwipe/onTap。
  bool onTouchUp(uint64_t nowUs);

  // 外部事件（审批、Key1、串口切页等）打断当前滑屏。
  void cancel(RenderLoop& rl);

  // 驱动 DRAGGING 渲染与 SETTLING 物理步进，返回本帧是否已向屏幕推送画面。
  bool tickAndRender(ActionCtx& ctx, Arduino_Canvas* canvas, uint64_t nowUs);

 private:
  bool ensureSnapshots(ActionCtx& ctx, Arduino_Canvas* canvas, int8_t dir);
};

}  // namespace app
