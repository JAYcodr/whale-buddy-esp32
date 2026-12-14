#include "app/input_router.h"

#include <esp_timer.h>

#include "app/action_dispatch.h"
#include "app/pet_runtime.h"
#include "app/power_fsm.h"
#include "app/render_loop.h"
#include "app/serial_cmd.h"
#include "audio/sfx.h"
#include "hw/audio.h"
#include "hw/hw.h"
#include "model/gesture_injector.h"
#include "model/settings.h"
#include "model/state.h"
#include "ui/nav.h"
#include "ui/pages.h"

namespace app {

volatile uint32_t g_realTouchCount = 0;

namespace {

inline void playPetSfx(SfxKind kind, uint8_t volPct) {
  sfxPlayPet(kind, volPct, activeAudioPet());
}

void wakeScreen(PowerFsm& pwr, RenderLoop& rl, uint32_t nowMs, uint32_t& lastInteractMs) {
  lastInteractMs = nowMs;
  if (pwr.screenOff) {
    hwDisplaySleep(false);
    pwr.screenOff = false;
    pwr.bright.invalidate();
    rl.needFull = true;
  }
  if (pwr.dimmedForNap) {
    pwr.dimmedForNap = false;
    pwr.bright.invalidate();
    rl.needFull = true;
  }
}

bool pollNextInput(uint32_t nowMs, InputEvent* out) {
  if (hwBusPollInput(out)) {
    g_realTouchCount++;   // 真人碰屏/按键；注入的手势不计数
    return true;
  }
  diag::InjTouchEvent inj{};
  if (g_gestureInj.poll(nowMs, &inj)) {
    out->type = (inj.type == diag::InjEvtType::TOUCH_DOWN)
                  ? InputEvtType::TOUCH_DOWN
                  : (inj.type == diag::InjEvtType::TOUCH_MOVE ? InputEvtType::TOUCH_MOVE
                                                              : InputEvtType::TOUCH_UP);
    out->x = inj.x;
    out->y = inj.y;
    out->tsMs = inj.tsMs;
    return true;
  }
  return false;
}

}  // namespace

void InputRouter::poll(ActionCtx& ctx, Arduino_Canvas* canvas, const BusSnapshot& snap,
                       uint32_t& lastInteractMs) {
  const uint32_t nowMs = ctx.nowMs;
  NovaState& st = ctx.st;
  const NovaSettings& cfg = ctx.cfg;
  PowerFsm& pwr = ctx.pwr;
  RenderLoop& rl = ctx.rl;
  UiNav& nav = ctx.nav;

  if (g_pendingInteract) {
    g_pendingInteract = false;
    lastInteractMs = nowMs;
  }

  if (g_pendingTap) {
    swipe.cancel(rl);
    const int16_t tx = g_pendingTapX;
    const int16_t ty = g_pendingTapY;
    g_pendingTap = false;
    lastInteractMs = nowMs;
    if (pwr.aodActive || pwr.aodFade == AodFade::ENTER_DIM) {
      pwr.beginAodExit(nowMs, cfg, true, false, rl.needFull);
    } else {
      const UiAction act = nav.onTap(tx, ty, st, cfg);
      if (act.kind != UiAction::NONE) handleAction(ctx, act);
      else rl.needFull = true;
    }
  }

  if (g_pendingTransPage >= 0) {
    swipe.cancel(rl);
    const UiPage targetP = (UiPage)g_pendingTransPage;
    const int slideDir = (int)g_pendingTransDir;
    g_pendingTransPage = -1;
    g_pendingTransDir = 0;
    lastInteractMs = nowMs;
    if (pwr.aodActive || pwr.aodFade == AodFade::ENTER_DIM) {
      pwr.beginAodExit(nowMs, cfg, true, true, rl.needFull);
    }
    wakeScreen(pwr, rl, nowMs, lastInteractMs);
    handleAction(ctx, UiAction{ UiAction::GO_PAGE, (int)targetP }, slideDir);
  }

  InputEvent ev;
  while (pollNextInput(nowMs, &ev)) {
    if (ev.type == InputEvtType::TOUCH_DOWN) {
      if (pwr.screenOff) {
        wakeScreen(pwr, rl, nowMs, lastInteractMs);
        tpActive = false;
        continue;
      }
      hwAudioPaPrime();
      if (pwr.aodActive || pwr.aodFade == AodFade::ENTER_DIM) {
        pwr.beginAodExit(nowMs, cfg, true, false, rl.needFull);
        pwr.swallowTap = true;
      }
      wakeScreen(pwr, rl, nowMs, lastInteractMs);
      if (!st.approval.active && swipe.onTouchDown(ev.x, (uint64_t)esp_timer_get_time())) {
        tpActive = true;
        tpDraggedV = false;
        settingsGrab = false;
        tpStartX = ev.x;
        tpStartY = ev.y;
        tpLastY = ev.y;
        rl.cancelPress();
        continue;
      }
      tpActive = true;
      tpDraggedV = false;
      settingsGrab = false;
      tpStartX = ev.x;
      tpStartY = ev.y;
      tpLastY  = ev.y;
      if (!st.approval.active && nav.currentPage() == UiPage::RANK) {
        pageRankTouchDown(ev.y, ev.tsMs);
      }
      if (!st.approval.active && nav.currentPage() == UiPage::SETTINGS) {
        settingsGrab = pageSettingsTouchDown(ev.x, ev.y, ev.tsMs);
        if (settingsGrab) rl.needSettingsList = true;
      }
      const UiPage curPage = nav.currentPage();
      const bool isHoldBtn = (curPage == UiPage::CHAT && pageChatIsHoldBtn(ev.x, ev.y, st)) ||
                             (curPage == UiPage::DICTATE && pageDictateIsHoldBtn(ev.x, ev.y, st));
      if (!st.approval.active && !pwr.swallowTap && isHoldBtn) {
        rl.cancelPress();
        const bool canStart = (curPage == UiPage::DICTATE) ? pageDictateCanStartHold(st)
                                                           : pageChatCanStartHold(st);
        if (canStart) {
          const uint8_t g = settingsGet().micGainDb ? settingsGet().micGainDb : 24;
          if (hwAudioRecStart(g)) {
            chatHoldActive = true;
            const HwRecSnapshot startedRec = hwAudioRecSnapshot();
            novaStateWithLock([&](NovaState& s) {
              s.rec.state = 1;
              s.rec.mode = (curPage == UiPage::DICTATE) ? 1 : 0;
              s.rec.clipId = startedRec.clipId;
              s.rec.waitStartMs = 0;
              s.rec.level = 0;
              s.rec.durMs = 0;
              s.rec.gainDb = g;
              s.rec.err[0] = '\0';
              if (curPage == UiPage::DICTATE) {
                if (s.dictate.status == 2) s.dictate.status = 0;
                s.dictate.err[0] = '\0';
                s.dictate.gen++;
              } else {
                s.chat.draftActive = false;
                s.chat.draftText[0] = '\0';
                s.chat.draftTruncated = false;
                s.chat.gen++;
              }
              s.rec.gen++;
            });
            st.ui.holdCancel = false;
            novaStateSync(&st);
            rl.needFull = true;
          }
        }
        continue;
      }
      ui::Rect hitRect{ 0, 0, 0, 0 };
      if (!pwr.swallowTap && !pwr.dimmedForNap && canvas &&
          nav.pressedRect(ev.x, ev.y, st, cfg, &hitRect)) {
        rl.startPressIn(canvas, hitRect, nowMs);
      } else if (rl.pressPhase == PressPhase::FADE_IN || rl.pressPhase == PressPhase::HELD) {
        rl.cancelPress();
      }
    } else if (ev.type == InputEvtType::TOUCH_MOVE && tpActive) {
      wakeScreen(pwr, rl, nowMs, lastInteractMs);
      if (chatHoldActive) {
        const bool wantCancel = (tpStartY - ev.y) > 55;
        if (wantCancel != st.ui.holdCancel) {
          st.ui.holdCancel = wantCancel;
          rl.needFull = true;
        }
        tpLastY = ev.y;
        continue;
      }
      const int16_t adx = ev.x > tpStartX ? (ev.x - tpStartX) : (tpStartX - ev.x);
      const int16_t ady = ev.y > tpStartY ? (ev.y - tpStartY) : (tpStartY - ev.y);
      if ((rl.pressPhase == PressPhase::FADE_IN || rl.pressPhase == PressPhase::HELD) &&
          (adx >= 12 || ady >= 12)) {
        rl.startPressOut(nowMs);
      }
      if (!tpDraggedV && !settingsGrab &&
          swipe.onTouchMove(ctx, canvas, ev.x, ev.y, tpStartX, tpStartY,
                            (uint64_t)esp_timer_get_time())) {
        tpLastY = ev.y;
        continue;
      }
      if (!st.approval.active && nav.currentPage() == UiPage::RANK) {
        if (!tpDraggedV && ady >= 12 && ady > adx) {
          tpDraggedV = true;
          if (rl.pressPhase != PressPhase::NONE) {
            rl.cancelPress();
            rl.needRankList = true;
          }
        }
        if (tpDraggedV && pageRankTouchMove(ev.y, ev.tsMs, st.rank.nRows)) rl.needRankList = true;
      }
      if (!st.approval.active && nav.currentPage() == UiPage::SETTINGS) {
        if (settingsGrab) {
          if (pageSettingsTouchMove(ev.x, ev.y, ev.tsMs)) rl.needSettingsList = true;
        } else {
          if (!tpDraggedV && ady >= 8 && ady > adx) {
            tpDraggedV = true;
            if (rl.pressPhase != PressPhase::NONE) {
              rl.cancelPress();
              rl.needSettingsList = true;
            }
          }
          if (tpDraggedV && pageSettingsScrollTouchMove(ev.y, ev.tsMs)) rl.needSettingsList = true;
        }
      }
      if (!st.approval.active && nav.currentPage() == UiPage::CHAT &&
          tpStartY >= 90 && tpStartY < (st.chat.draftActive ? 200 : 332)) {
        if (!tpDraggedV && ady >= 10 && ady > adx) {
          tpDraggedV = true;
          rl.cancelPress();
        }
        if (tpDraggedV && pageChatScrollTouchMove(ev.y, ev.tsMs, st)) rl.needFull = true;
      }
      tpLastY = ev.y;
    } else if (ev.type == InputEvtType::TOUCH_UP && tpActive) {
      tpActive = false;
      wakeScreen(pwr, rl, nowMs, lastInteractMs);
      if (pwr.swallowTap) {
        pwr.swallowTap = false;
        rl.cancelPress();
        continue;
      }
      if (chatHoldActive) {
        chatHoldActive = false;
        const HwRecSnapshot curRec = hwAudioRecSnapshot();
        const bool cancelled = st.ui.holdCancel;
        st.ui.holdCancel = false;
        if (curRec.recording) {
          if (cancelled) {
            hwAudioRecCancel();
            novaStateWithLock([&](NovaState& s) {
              s.rec.state = 0;
              s.rec.gen++;
            });
            novaSafeUtf8Copy(st.ui.toast, sizeof(st.ui.toast), "已取消");
            st.ui.toastStartMs = nowMs;
          } else if (curRec.durMs < 350u) {
            hwAudioRecCancel();
            novaStateWithLock([&](NovaState& s) {
              s.rec.state = 0;
              s.rec.gen++;
            });
            novaSafeUtf8Copy(st.ui.toast, sizeof(st.ui.toast), "说得太短了");
            st.ui.toastStartMs = nowMs;
            playPetSfx(SfxKind::DENY, cfg.soundPct);
          } else {
            hwAudioRecStop();
          }
        }
        novaStateSync(&st);
        rl.needFull = true;
        continue;
      }
      if (settingsGrab) {
        rl.cancelPress();
        settingsGrab = false;
        if (!st.approval.active && nav.currentPage() == UiPage::SETTINGS) {
          const UiAction up = pageSettingsTouchUp(ev.tsMs);
          if (up.kind != UiAction::NONE) handleAction(ctx, up);
        } else {
          pageSettingsCancelDrag();
        }
        rl.needSettingsList = true;
        continue;
      }
      if (tpDraggedV) {
        tpDraggedV = false;
        if (!st.approval.active && nav.currentPage() == UiPage::SETTINGS) {
          rl.cancelPress();
          pageSettingsScrollTouchUp(ev.tsMs);
          if (!pageSettingsIsAnimating()) rl.needSettingsList = true;
        } else {
          rl.startPressOut(nowMs);
        }
        if (!st.approval.active && nav.currentPage() == UiPage::RANK) {
          pageRankTouchUp(ev.tsMs, st.rank.nRows);
          if (!pageRankIsFlinging()) rl.needFull = true;
        }
        if (!st.approval.active && nav.currentPage() == UiPage::CHAT) {
          pageChatScrollTouchUp(ev.tsMs, st);
          if (!pageChatIsFlinging()) rl.needFull = true;
        }
        continue;
      }
      if (!st.approval.active && nav.currentPage() == UiPage::RANK) pageRankTouchUp(ev.tsMs, st.rank.nRows);
      if (!st.approval.active && nav.currentPage() == UiPage::SETTINGS) pageSettingsScrollCancel();
      if (!st.approval.active && nav.currentPage() == UiPage::CHAT) pageChatScrollCancel();

      if (swipe.onTouchUp((uint64_t)esp_timer_get_time())) {
        continue;
      }

      const int16_t dx = ev.x - tpStartX;
      const int16_t dy = ev.y - tpStartY;
      const int16_t adx = dx < 0 ? -dx : dx;
      const int16_t ady = dy < 0 ? -dy : dy;
      const UiPage prevPage = nav.currentPage();
      const bool blockSwipe =
          st.approval.active ||
          ((prevPage == UiPage::CHAT || prevPage == UiPage::DICTATE) && st.rec.state == 1);
      UiAction act = blockSwipe ? UiAction{} : nav.onSwipe(dx, dy);
      if (act.kind != UiAction::NONE) {
        const int slideDir = (prevPage == UiPage::SETTINGS && dy >= 60 && dy > adx)
                                 ? 0
                                 : (dx < 0 ? 1 : -1);
        handleAction(ctx, act, slideDir, (int)prevPage);
        if (rl.needFull) rl.cancelPress();
      } else if (!(prevPage == UiPage::SETTINGS && (adx >= 16 || ady >= 16))) {
        act = nav.onTap(ev.x, ev.y, st, cfg);
        handleAction(ctx, act);
        if (rl.needFull || (nav.currentPage() == UiPage::SETTINGS && pageSettingsIsScrolling())) {
          rl.cancelPress();
        } else {
          rl.startPressOut(nowMs);
        }
      } else {
        rl.startPressOut(nowMs);
      }
    } else if (ev.type == InputEvtType::KEY1_DOWN) {
      hwAudioPaPrime();
      if (pwr.aodActive || pwr.aodFade == AodFade::ENTER_DIM) {
        pwr.beginAodExit(nowMs, cfg, true, false, rl.needFull);
      }
      wakeScreen(pwr, rl, nowMs, lastInteractMs);
      key1DownAt = nowMs;
      key1LongFired = false;
    } else if (ev.type == InputEvtType::KEY1_UP) {
      if (!key1LongFired && key1DownAt != 0) {
        swipe.cancel(rl);
        const UiPage prev = nav.currentPage();
        nav.goHome(cfg.homePage, nowMs);
        const UiPage next = nav.currentPage();
        if (prev == UiPage::SETTINGS && next != UiPage::SETTINGS) settingsGrab = false;
        if (prev == UiPage::HOME && next != UiPage::HOME) {
          st.ui.dockExpanded = false;
        }
        playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
        if (next != prev && ctx.playTransition) {
          const TransKind kind = (uiPageRingIndex(next) > uiPageRingIndex(prev))
                                   ? TransKind::SLIDE_LEFT
                                   : TransKind::SLIDE_RIGHT;
          TransPillOpts pillOpts;
          ctx.playTransition(ctx.transCtx, kind, 180,
                             makeSlidePillOpts(prev, next, st.tel.burnInStep, &pillOpts));
        }
      }
      key1DownAt = 0;
    } else if (ev.type == InputEvtType::AXP_SHORT) {
      if (pwr.aodActive || pwr.aodFade == AodFade::ENTER_DIM) {
        pwr.beginAodExit(nowMs, cfg, true, false, rl.needFull);
      } else if (pwr.screenOff) {
        wakeScreen(pwr, rl, nowMs, lastInteractMs);
      } else {
        hwDisplaySleep(true);
        pwr.screenOff = true;
        pwr.aodFade = AodFade::NONE;
      }
    }
  }

  if (snap.key1Down && key1DownAt != 0 && !key1LongFired && (nowMs - key1DownAt >= kKey1LongMs)) {
    key1LongFired = true;
    swipe.cancel(rl);
    if (nav.currentPage() != UiPage::SETTINGS) {
      const UiPage prev = nav.currentPage();
      nav.switchPage(UiPage::SETTINGS, nowMs);
      if (prev == UiPage::HOME) {
        st.ui.dockExpanded = false;
      }
      playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
      if (ctx.playTransition) ctx.playTransition(ctx.transCtx, TransKind::SHEET_UP, 220, nullptr);
    } else {
      playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
    }
  }
}

}  // namespace app
