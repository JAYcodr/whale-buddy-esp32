#include "app/swipe_ctrl.h"

#include <esp_timer.h>
#include <string.h>

#include "app/action_dispatch.h"
#include "app/pet_runtime.h"
#include "app/render_loop.h"
#include "audio/sfx.h"
#include "hw/display.h"
#include "model/flight_recorder.h"
#include "model/state.h"
#include "ui/nav.h"
#include "ui/theme.h"
#include "ui/transition.h"

namespace app {

namespace {

void makePillOpts(UiPage fromP, UiPage toP, uint8_t burnInStep, TransPillOpts* out) {
  const int ringCount = uiPageRingCount();
  const int fromDot = uiPageRingIndex(fromP);
  const int toDot   = uiPageRingIndex(toP);
  if (fromDot < 0 || fromDot >= ringCount || toDot < 0 || toDot >= ringCount || fromDot == toDot) {
    *out = {};
    return;
  }
  *out = { (int8_t)fromDot, (int8_t)toDot, (int8_t)ringCount,
           ui::burnOffsetX(burnInStep), ui::burnOffsetY(burnInStep) };
}

}  // namespace

bool SwipeCtrl::canStart(UiPage curPage, const NovaState& st) {
  if (st.approval.active) return false;
  if (curPage == UiPage::SETTINGS) return false;
  if ((curPage == UiPage::CHAT || curPage == UiPage::DICTATE) && st.rec.state == 1) return false;
  const int idx = uiPageRingIndex(curPage);
  return idx >= 0 && idx < uiPageRingCount();
}

bool SwipeCtrl::onTouchDown(int16_t x, uint64_t nowUs) {
  if (pager.onDown(x, nowUs)) {
    needRender = true;
    return true;
  }
  return false;
}

bool SwipeCtrl::ensureSnapshots(ActionCtx& ctx, Arduino_Canvas* canvas, int8_t dir) {
  if (!canvas || dir == 0) return false;
  uint16_t* fb = canvas->getFramebuffer();
  uint16_t* from = nullptr;
  uint16_t* to   = nullptr;
  if (!fb || !transBuffers(&from, &to)) return false;

  const size_t fbBytes = (size_t)UI_W * UI_H * sizeof(uint16_t);
  if (!fromCaptured) {
    originPage = ctx.nav.currentPage();
    memcpy(from, fb, fbBytes);
    fromCaptured = true;
    preparedDir = 0;
  }

  if (preparedDir != dir) {
    const int ringCount = uiPageRingCount();
    const int originIdx = uiPageRingIndex(originPage);
    const int targetIdx = (dir < 0) ? ((originIdx + 1) % ringCount)
                                    : ((originIdx + ringCount - 1) % ringCount);
    targetPage = uiPageFromRingIndex(targetIdx);

    // 临时切换页面号绘制目标页快照，不触发 switchPage() 的 onExit/onEnter 生命周期。
    ctx.nav.setPage(targetPage);
    ctx.nav.draw(*canvas, ctx.st, ctx.cfg, ctx.rl.frame, ctx.nowMs);
    memcpy(to, fb, fbBytes);
    ctx.nav.setPage(originPage);
    preparedDir = dir;
  }
  return true;
}

bool SwipeCtrl::onTouchMove(ActionCtx& ctx, Arduino_Canvas* canvas,
                            int16_t x, int16_t y, int16_t startX, int16_t startY, uint64_t nowUs) {
  if (!pager.isActive() && !canStart(ctx.nav.currentPage(), ctx.st)) {
    return false;
  }
  const UiPage cur = pager.isActive() ? originPage : ctx.nav.currentPage();
  const int8_t originIdx = (int8_t)uiPageRingIndex(cur);
  const swipe_pager::Config cfg = config();

  if (!pager.onMove(x, y, startX, startY, originIdx, nowUs, cfg)) {
    return false;
  }

  ctx.rl.cancelPress();
  const int8_t dir = pager.targetDir();
  if (dir != 0 && !ensureSnapshots(ctx, canvas, dir)) {
    // 缓冲不可用时安全退回，避免半路卡住
    cancel(ctx.rl);
    return false;
  }
  needRender = true;
  return true;
}

bool SwipeCtrl::onTouchUp(uint64_t nowUs) {
  if (!pager.isDragging()) return false;
  pager.onUp(nowUs, config());
  needRender = true;
  return true;
}

void SwipeCtrl::cancel(RenderLoop& rl) {
  if (!pager.isActive() && !fromCaptured) return;
  pager.reset();
  fromCaptured = false;
  preparedDir = 0;
  needRender = false;
  rl.needFull = true;
}

bool SwipeCtrl::tickAndRender(ActionCtx& ctx, Arduino_Canvas* canvas, uint64_t nowUs) {
  if (!pager.isActive() || !canvas) return false;

  uint16_t* from = nullptr;
  uint16_t* to   = nullptr;
  uint16_t* fb   = canvas->getFramebuffer();
  if (!fb || !transBuffers(&from, &to) || !fromCaptured || preparedDir == 0) {
    cancel(ctx.rl);
    return false;
  }

  const swipe_pager::Config cfg = config();
  swipe_pager::SettleResult settleRes = swipe_pager::SettleResult::NONE;
  if (pager.isSettling()) {
    settleRes = pager.stepSettle(nowUs, cfg);
    needRender = true;
  }

  if (!needRender) return false;
  needRender = false;

  const TransKind kind = (preparedDir < 0) ? TransKind::SLIDE_LEFT : TransKind::SLIDE_RIGHT;
  TransPillOpts pillOpts{};
  makePillOpts(originPage, targetPage, ctx.st.tel.burnInStep, &pillOpts);
  const TransPillOpts* pillsPtr = (pillOpts.fromDot >= 0 && pillOpts.toDot >= 0) ? &pillOpts : nullptr;
  const int16_t pushY = transSlidePushY(kind, pillsPtr);

  if (settleRes == swipe_pager::SettleResult::COMMIT_TARGET) {
    const size_t fbBytes = (size_t)UI_W * UI_H * sizeof(uint16_t);
    memcpy(fb, to, fbBytes);
    hwDisplayPushRect(0, pushY, UI_W, (int16_t)(UI_H - pushY));

    ctx.nav.switchPage(targetPage, ctx.nowMs);
    if (originPage == UiPage::HOME && targetPage != UiPage::HOME) {
      ctx.st.ui.dockExpanded = false;
    }
    sfxPlayPet(SfxKind::NAV_TICK, ctx.cfg.soundPct, activeAudioPet());
    fromCaptured = false;
    preparedDir = 0;
    ctx.rl.needFull = true;
    ctx.rl.frame++;
    ctx.rl.fpsFrames++;
    return true;
  }

  if (settleRes == swipe_pager::SettleResult::REVERT_ORIGIN) {
    const size_t fbBytes = (size_t)UI_W * UI_H * sizeof(uint16_t);
    memcpy(fb, from, fbBytes);
    hwDisplayPushRect(0, pushY, UI_W, (int16_t)(UI_H - pushY));

    fromCaptured = false;
    preparedDir = 0;
    ctx.rl.needFull = true;
    ctx.rl.frame++;
    ctx.rl.fpsFrames++;
    return true;
  }

  const float u = pager.progress01(cfg);
  transComposeFrame(*canvas, from, to, kind, u, pillsPtr, true, true);
  hwDisplayPushRect(0, pushY, UI_W, (int16_t)(UI_H - pushY));
  ctx.rl.frame++;
  ctx.rl.fpsFrames++;
  return true;
}

}  // namespace app
