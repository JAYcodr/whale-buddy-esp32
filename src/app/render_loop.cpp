#include "app/render_loop.h"

#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "anim/nva.h"
#include "app/perf_rec.h"
#include "app/power_fsm.h"
#include "app/serial_cmd.h"
#include "hw/hw.h"
#include "model/flight_recorder.h"
#include "ui/easing.h"
#include "ui/nav.h"
#include "ui/pages.h"
#include "ui/theme.h"

namespace app {

namespace {

ui::Rect clipToScreen(const ui::Rect& r) {
  const int16_t x0 = r.x < 0 ? 0 : r.x;
  const int16_t y0 = r.y < 0 ? 0 : r.y;
  const int16_t x1 = (r.x + r.w) > UI_W ? UI_W : (int16_t)(r.x + r.w);
  const int16_t y1 = (r.y + r.h) > UI_H ? UI_H : (int16_t)(r.y + r.h);
  return { x0, y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0) };
}

bool rectsOverlap(const ui::Rect& a, const ui::Rect& b) {
  return a.w > 0 && a.h > 0 && b.w > 0 && b.h > 0 &&
         a.x < (b.x + b.w) && (a.x + a.w) > b.x &&
         a.y < (b.y + b.h) && (a.y + a.h) > b.y;
}

}  // namespace

void RenderLoop::init(int64_t nowUs) {
  fpsWindowStartUs = nowUs;
  nextFrameAt = nowUs;
}

bool RenderLoop::capturePressClean(Arduino_Canvas* canvas, const ui::Rect& r) {
  if (!canvas || r.w <= 0 || r.h <= 0) return false;
  uint16_t* fb = canvas->getFramebuffer();
  if (!fb) return false;
  const size_t needPx = (size_t)r.w * (size_t)r.h;
  if (needPx > pressCleanCap) {
    free(pressCleanBuf);
    pressCleanBuf = (uint16_t*)heap_caps_malloc(needPx * sizeof(uint16_t),
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pressCleanBuf) pressCleanBuf = (uint16_t*)malloc(needPx * sizeof(uint16_t));
    pressCleanCap = pressCleanBuf ? needPx : 0;
  }
  if (!pressCleanBuf) return false;
  for (int16_t row = 0; row < r.h; row++) {
    memcpy(pressCleanBuf + (size_t)row * r.w,
           fb + (size_t)(r.y + row) * UI_W + r.x,
           (size_t)r.w * sizeof(uint16_t));
  }
  return true;
}

void RenderLoop::restorePressClean(Arduino_Canvas* canvas, const ui::Rect& r) {
  if (!canvas || !pressCleanBuf || r.w <= 0 || r.h <= 0) return;
  uint16_t* fb = canvas->getFramebuffer();
  if (!fb) return;
  for (int16_t row = 0; row < r.h; row++) {
    memcpy(fb + (size_t)(r.y + row) * UI_W + r.x,
           pressCleanBuf + (size_t)row * r.w,
           (size_t)r.w * sizeof(uint16_t));
  }
}

void RenderLoop::cancelPress() {
  pressPhase = PressPhase::NONE;
  pressAlpha = 0;
  pressFadeFrom = 0;
  pressNeedsPush = false;
}

void RenderLoop::startPressIn(Arduino_Canvas* canvas, const ui::Rect& rawRect, uint32_t ms) {
  const ui::Rect r = clipToScreen(rawRect);
  if (r.w <= 0 || r.h <= 0) return;
  if (pressPhase == PressPhase::FADE_OUT && pressAlpha > 0) {
    restorePressClean(canvas, pressedRect);
    hwDisplayPushRect(pressedRect.x, pressedRect.y, pressedRect.w, pressedRect.h);
  }
  if (!capturePressClean(canvas, r)) {
    cancelPress();
    return;
  }
  pressedRect = r;
  pressPhase = PressPhase::FADE_IN;
  pressStartMs = ms;
  pressAlpha = 0;
  pressFadeFrom = 0;
  pressNeedsPush = false;
}

void RenderLoop::startPressOut(uint32_t ms) {
  if (pressPhase != PressPhase::FADE_IN && pressPhase != PressPhase::HELD) return;
  if (pressPhase == PressPhase::FADE_IN) {
    const float p = ease::outCubic(ease::progress(ms, pressStartMs, kPressInMs));
    pressAlpha = (uint8_t)lroundf((float)kPressMaxAlpha * p);
  }
  if (pressAlpha == 0) {
    cancelPress();
    return;
  }
  pressPhase = PressPhase::FADE_OUT;
  pressFadeFrom = pressAlpha;
  pressStartMs = ms;
  pressNeedsPush = false;
}

void RenderLoop::syncPressAfterDraw(Arduino_Canvas* canvas, const ui::Rect& drawnRect) {
  if (!rectsOverlap(pressedRect, drawnRect)) return;
  if (pressPhase == PressPhase::NONE) {
    pressNeedsPush = false;
    return;
  }
  if (capturePressClean(canvas, pressedRect) && pressAlpha > 0) {
    ui::drawPressedOverlay(*canvas, pressedRect, 12, pressAlpha);
  }
  pressNeedsPush = false;
}

void RenderLoop::tickPress(uint32_t nowMs, const PowerFsm& pwr) {
  if (pwr.screenOff || pwr.dimmedForNap || pwr.aodActive) {
    cancelPress();
  } else if (pressPhase == PressPhase::FADE_IN) {
    const float p = ease::outCubic(ease::progress(nowMs, pressStartMs, kPressInMs));
    const uint8_t nextA = (uint8_t)lroundf((float)kPressMaxAlpha * p);
    if (nextA != pressAlpha) {
      pressAlpha = nextA;
      pressNeedsPush = true;
    }
    if ((uint32_t)(nowMs - pressStartMs) >= kPressInMs) {
      pressAlpha = kPressMaxAlpha;
      pressPhase = PressPhase::HELD;
    }
  } else if (pressPhase == PressPhase::FADE_OUT) {
    const float p = ease::outCubic(ease::progress(nowMs, pressStartMs, kPressOutMs));
    const uint8_t nextA = (uint8_t)lroundf((float)pressFadeFrom * (1.0f - p));
    if (nextA != pressAlpha) {
      pressAlpha = nextA;
      pressNeedsPush = true;
    }
    if ((uint32_t)(nowMs - pressStartMs) >= kPressOutMs) {
      pressAlpha = 0;
      pressNeedsPush = true;
      pressPhase = PressPhase::NONE;
    }
  }
}

void RenderLoop::stepAndYield(Arduino_Canvas* canvas, UiNav& nav, const NovaState& st,
                              const NovaSettings& cfg, const PowerFsm& pwr,
                              bool aodAnimate, bool interactive, bool usbPresent,
                              uint32_t nowMs, uint32_t curCpuMhz, uint8_t lastAnimReason,
                              uint32_t& decBusyUs) {
  const UiPage p4PageNow = nav.currentPage();
  bool p4WantAnim = false;
  if (ui::isClaudeTheme()) {
    if (p4PageNow == UiPage::QUOTA) p4WantAnim = pageQuotaIsAnimating(st);
    else if (p4PageNow == UiPage::DETAIL) p4WantAnim = pageDetailIsAnimating(st);
    else if (p4PageNow == UiPage::CHAT) p4WantAnim = pageChatIsAnimating(st);
    else if (p4PageNow == UiPage::DICTATE) p4WantAnim = pageDictateIsAnimating(st);
  } else if (p4PageNow == UiPage::DICTATE) {
    p4WantAnim = pageDictateIsAnimating(st);
  }

  frame_policy::FramePolicyInput fpIn{};
  fpIn.page               = (uint8_t)p4PageNow;
  fpIn.isClaudeTheme      = ui::isClaudeTheme();
  fpIn.aodActive          = pwr.aodActive;
  fpIn.aodFading          = pwr.isFading();
  fpIn.aodAnimate         = aodAnimate;
  fpIn.approvalActive     = st.approval.active;
  fpIn.wifiApMode         = st.net.wifiApMode;
  fpIn.screenOff          = pwr.screenOff;
  fpIn.dimmedForNap       = pwr.dimmedForNap;
  fpIn.homeDockErrOverlay = (st.ui.dockExpanded && st.live.turnError && st.live.errMsg[0] != '\0');
  fpIn.tokensWantAnim     = (p4PageNow == UiPage::TOKENS) && pageTokensIsAnimating(st, cfg, nowMs);
  fpIn.p4WantAnim         = p4WantAnim;
  fpIn.interactive        = interactive;
  fpIn.usbPresent         = usbPresent;
  fpIn.nvaSwitching       = nvaIsSwitching();
  fpIn.baseFps            = settingsEffectiveFps(usbPresent);

  const frame_policy::FramePolicyResult fp = frame_policy::decideFramePolicy(fpIn);
  const bool animPage   = fp.animPage;
  const bool tokensPage = fp.tokensPage;
  const bool tokensAnim = fp.tokensAnim;
  const bool p4Anim     = fp.p4Anim;
  if (wasTokensAnim && !tokensAnim && tokensPage) {
    needTokensSettle = true;
  }
  wasTokensAnim = tokensAnim;

  const uint8_t targetFps = fp.targetFps;
  const int64_t frameUs = 1000000LL / targetFps;
  const int64_t drawStartUs = esp_timer_get_time();
  const uint32_t framesBefore = fpsFrames;
  diag::FrameBranch frameBranch = diag::FrameBranch::NONE;
  int16_t frameDmgW = 0, frameDmgH = 0;
  uint8_t frameDmgCnt = 0;
  uint32_t frameDrawPushUs = 0;

  if (!pwr.screenOff && !pwr.dimmedForNap && canvas) {
    if (needFull) {
      const int64_t t0 = esp_timer_get_time();
      if (pwr.aodActive) {
        pageHomeDrawAod(*canvas, st, nowMs);
        cancelPress();
      } else {
        nav.draw(*canvas, st, cfg, frame, nowMs);
        if (pressPhase == PressPhase::FADE_OUT || pressPhase == PressPhase::NONE) {
          cancelPress();
        } else {
          syncPressAfterDraw(canvas, { 0, 0, UI_W, UI_H });
        }
      }
      hwDisplayPush();
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameBranch = diag::FrameBranch::FULL;
      frameDmgW = UI_W; frameDmgH = UI_H; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
      needFull = false;
      needRankList = false;
      needSettingsList = false;
      needTokensSettle = false;
      needTokensHud = false;
      frame++;
      fpsFrames++;
    } else if (needSettingsList && !pwr.aodActive && !st.approval.active && p4PageNow == UiPage::SETTINGS) {
      const int64_t t0 = esp_timer_get_time();
      pageSettingsDrawList(*canvas, st, cfg);
      const ui::Rect sr = pageSettingsListRect();
      if (pageSettingsIsScrolling()) cancelPress();
      else syncPressAfterDraw(canvas, sr);
      hwDisplayPushRect(sr.x, sr.y, sr.w, sr.h);
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameBranch = diag::FrameBranch::SETTINGS_LIST;
      frameDmgW = sr.w; frameDmgH = sr.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
      needSettingsList = false;
      frame++;
      fpsFrames++;
    } else if (needRankList && !pwr.aodActive && !st.approval.active && p4PageNow == UiPage::RANK) {
      const int64_t t0 = esp_timer_get_time();
      pageRankDrawList(*canvas, st);
      const ui::Rect rr = pageRankListRect();
      if (pageRankIsScrolling()) cancelPress();
      else syncPressAfterDraw(canvas, rr);
      hwDisplayPushRect(rr.x, rr.y, rr.w, rr.h);
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameBranch = diag::FrameBranch::RANK_LIST;
      frameDmgW = rr.w; frameDmgH = rr.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
      needRankList = false;
      frame++;
      fpsFrames++;
    } else if (animPage) {
      int16_t dx = 0, dy = 0, dw = 0, dh = 0;
      const int64_t t0 = esp_timer_get_time();
      pageHomeDrawStage(*canvas, st, cfg, frame, &dx, &dy, &dw, &dh);
      syncPressAfterDraw(canvas, { dx, dy, dw, dh });
      hwDisplayPushRect(dx, dy, dw, dh);
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameBranch = diag::FrameBranch::HOME_STAGE;
      frameDmgW = dw; frameDmgH = dh; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
      frame++;
      fpsFrames++;
    } else if (pwr.aodActive && !pwr.isFading() && aodAnimate) {
      int16_t dx = 0, dy = 0, dw = 0, dh = 0;
      const int64_t t0 = esp_timer_get_time();
      pageHomeDrawAodPet(*canvas, st, nowMs, &dx, &dy, &dw, &dh);
      if (dw > 0 && dh > 0) {
        hwDisplayPushRect(dx, dy, dw, dh);
        frameDmgCnt = 1;
      }
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameBranch = diag::FrameBranch::AOD_PET;
      frameDmgW = dw; frameDmgH = dh; frameDrawPushUs = lastPushUs;
      frame++;
      fpsFrames++;
    } else if (tokensAnim || (tokensPage && needTokensSettle)) {
      const int64_t t0 = esp_timer_get_time();
      if (needTokensHud) {
        pageTokensDrawHud(*canvas, st);
        const ui::ThemeSpec& ts = ui::activeThemeSpec();
        hwDisplayPushRect(ts.tokensHudTopRect.x, ts.tokensHudTopRect.y,
                          ts.tokensHudTopRect.w, ts.tokensHudTopRect.h);
        hwDisplayPushRect(ts.tokensHudBotRect.x, ts.tokensHudBotRect.y,
                          ts.tokensHudBotRect.w, ts.tokensHudBotRect.h);
        frameDmgCnt = (uint8_t)(frameDmgCnt + 2);
        needTokensHud = false;
      }
      pageTokensDrawStage(*canvas, st, cfg, nowMs);
      const ui::Rect tr = pageTokensStageRect();
      ui::Rect dmg[8];
      const int nd = pageTokensStageDamage(st, dmg, 8);
      syncPressAfterDraw(canvas, tr);
      if (nd > 0) {
        for (int i = 0; i < nd; i++) {
          hwDisplayPushRect(dmg[i].x, dmg[i].y, dmg[i].w, dmg[i].h);
          if (dmg[i].w > frameDmgW) frameDmgW = dmg[i].w;
          if (dmg[i].h > frameDmgH) frameDmgH = dmg[i].h;
        }
        frameDmgCnt = (uint8_t)(frameDmgCnt + nd);
      } else if (nd < 0) {
        hwDisplayPushRect(tr.x, tr.y, tr.w, tr.h);
        frameDmgW = tr.w; frameDmgH = tr.h; frameDmgCnt++;
      }
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameBranch = diag::FrameBranch::TOKENS_STAGE;
      frameDrawPushUs = lastPushUs;
      needTokensSettle = false;
      frame++;
      fpsFrames++;
    } else if (p4Anim) {
      const int64_t t0 = esp_timer_get_time();
      nav.draw(*canvas, st, cfg, frame, nowMs);
      ui::Rect dmg[8];
      int nd = -1;
      if (p4PageNow == UiPage::QUOTA) nd = pageQuotaDamage(st, dmg, 8);
      else if (p4PageNow == UiPage::DETAIL) nd = pageDetailDamage(st, dmg, 8);
      else if (p4PageNow == UiPage::CHAT) nd = pageChatDamage(st, dmg, 8);
      else if (p4PageNow == UiPage::DICTATE) nd = pageDictateDamage(st, dmg, 8);
      if (nd > 0) {
        for (int i = 0; i < nd; i++) {
          hwDisplayPushRect(dmg[i].x, dmg[i].y, dmg[i].w, dmg[i].h);
          if (dmg[i].w > frameDmgW) frameDmgW = dmg[i].w;
          if (dmg[i].h > frameDmgH) frameDmgH = dmg[i].h;
        }
        frameDmgCnt = (uint8_t)nd;
      } else if (nd < 0) {
        hwDisplayPush();
        frameDmgW = UI_W; frameDmgH = UI_H; frameDmgCnt = 1;
      }
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameBranch = diag::FrameBranch::P4_DAMAGE;
      frameDrawPushUs = lastPushUs;
      if (nd != 0) {
        frame++;
        fpsFrames++;
      }
    } else if (st.approval.active) {
      const int64_t t0 = esp_timer_get_time();
      pageApprovalDrawBar(*canvas, st, nowMs);
      const ui::Rect ar = pageApprovalBarRect(st);
      syncPressAfterDraw(canvas, ar);
      hwDisplayPushRect(ar.x, ar.y, ar.w, ar.h);
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameBranch = diag::FrameBranch::APPROVAL_BAR;
      frameDmgW = ar.w; frameDmgH = ar.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
      frame++;
      fpsFrames++;
    }
    if (pressNeedsPush) {
      const int64_t t0 = esp_timer_get_time();
      restorePressClean(canvas, pressedRect);
      if (pressAlpha > 0) {
        ui::drawPressedOverlay(*canvas, pressedRect, 12, pressAlpha);
      }
      hwDisplayPushRect(pressedRect.x, pressedRect.y, pressedRect.w, pressedRect.h);
      lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
      frameDrawPushUs += lastPushUs;
      frameDmgCnt++;
      if (frameBranch == diag::FrameBranch::NONE) {
        frameBranch = diag::FrameBranch::PRESS_ONLY;
        frameDmgW = pressedRect.w; frameDmgH = pressedRect.h;
      }
      pressNeedsPush = false;
      if (fpsFrames == framesBefore) {
        frame++;
        fpsFrames++;
      }
    }
  }

  if (fpsFrames != framesBefore) {
    uiBusyUs += (uint32_t)(esp_timer_get_time() - drawStartUs);
    lastDrawMs = nowMs;
    drawCount++;
  }

  const int64_t nowUs = esp_timer_get_time();
  // 性能记录模式：把这一轮的「有没有推帧 + 目标帧率 + 推帧分支」喂给记录器。
  // 未启用时只是一次 bool 判断，热路径开销可以忽略。
  perfrec::onLoop((uint32_t)nowUs, fpsFrames != framesBefore,
                  (uint16_t)(frameDrawPushUs > 0xFFFFu ? 0xFFFFu : frameDrawPushUs),
                  (uint8_t)frameBranch, targetFps, (uint8_t)p4PageNow,
                  (uint8_t)nvaActiveState(), lastAnimReason);
  if (g_flightRec.isRecording()) {
    diag::FlightSample fs{};
    fs.drawPushUs = frameDrawPushUs;
    fs.dmgW       = frameDmgW;
    fs.dmgH       = frameDmgH;
    fs.branch     = (uint8_t)frameBranch;
    fs.targetFps  = targetFps;
    fs.dmgCnt     = frameDmgCnt;
    fs.page       = (uint8_t)p4PageNow;
    fs.nvaState   = (uint8_t)nvaActiveState();
    fs.animReason = lastAnimReason;
    fs.cpuMhz     = (uint8_t)curCpuMhz;
    fs.brtRaw     = pwr.currentBrightRaw(cfg);
    fs.flags      = (pwr.aodActive ? diag::FLIGHT_AOD : 0u) |
                    ((pwr.screenOff || pwr.dimmedForNap) ? diag::FLIGHT_SCREENOFF : 0u) |
                    (st.approval.active ? diag::FLIGHT_APPROVAL : 0u) |
                    (pressAnimating() ? diag::FLIGHT_PRESS : 0u) |
                    ((animPage || tokensAnim || p4Anim || pwr.isFading()) ? diag::FLIGHT_ANIM : 0u);
    g_flightRec.record((uint64_t)nowUs, fs);
  }
  if (g_flightRec.pollDone((uint64_t)nowUs)) {
    dumpFlightTrace();
  }

  const int64_t elapsedUs = nowUs - fpsWindowStartUs;
  if (elapsedUs >= 1000000) {
    curFps = (float)fpsFrames * 1000000.0f / (float)elapsedUs;
    if (fpsFrames >= 8) drawFps = curFps;
    if (animPage && !pwr.screenOff && !pwr.dimmedForNap && curFps > 5.0f) {
      lastHomeFps = curFps;
    }
    if (elapsedUs > 0) {
      const uint64_t win = (uint64_t)elapsedUs;
      const uint32_t uiPct = (uint32_t)((uint64_t)uiBusyUs * 100u / win);
      const uint32_t decPct = (uint32_t)((uint64_t)decBusyUs * 100u / win);
      uiBusyPct = (uint8_t)(uiPct > 100 ? 100 : uiPct);
      decBusyPct = (uint8_t)(decPct > 100 ? 100 : decPct);
    }
    uiBusyUs = 0;
    decBusyUs = 0;
    fpsFrames = 0;
    fpsWindowStartUs = nowUs;
  }

  nextFrameAt += frameUs;
  if (nextFrameAt < nowUs - frameUs) nextFrameAt = nowUs;
  const int64_t waitUs = nextFrameAt - nowUs;
  const uint32_t minYieldMs = fp.minYieldMs;
  uint32_t delayMs = (waitUs > 1000) ? (uint32_t)(waitUs / 1000) : 1u;
  if (delayMs < minYieldMs) delayMs = minYieldMs;
  vTaskDelay(pdMS_TO_TICKS(delayMs));
}

}  // namespace app
