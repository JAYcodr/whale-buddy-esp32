#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "anim/nva.h"
#include "app/action_dispatch.h"
#include "app/choreo_runner.h"
#include "app/input_router.h"
#include "app/perf_rec.h"
#include "app/pet_runtime.h"
#include "app/power_fsm.h"
#include "app/render_loop.h"
#include "app/serial_cmd.h"
#include "audio/sfx.h"
#include "hw/audio.h"
#include "hw/bus.h"
#include "hw/hw.h"
#include "hw/sdcard.h"
#include "model/anim_arbiter.h"
#include "model/frame_policy.h"
#include "model/pet_profile.h"
#include "model/settings.h"
#include "model/state.h"
#include "net/net.h"
#include "ui/canvas.h"
#include "ui/easing.h"
#include "ui/nav.h"
#include "ui/pages.h"
#include "ui/theme.h"
#include "ui/transition.h"

namespace {

constexpr uint32_t KEY1_LONG_MS = 800;
RTC_DATA_ATTR uint8_t s_rtcBgPoolCursor = 0;

bool hasQuotaWorry(const NovaState& st) {
  for (uint8_t i = 0; i < st.quota.nCards && i < 3; i++) {
    const QuotaCard& card = st.quota.cards[i];
    if (strcmp(card.kind, "bal") == 0 && card.val < 15.0) return true;
    if (strcmp(card.kind, "win") == 0) {
      for (uint8_t b = 0; b < card.nBars && b < 2; b++) {
        if (card.bars[b].pct >= 80) return true;
      }
    }
  }
  return false;
}

inline void playPetSfx(SfxKind kind, uint8_t volPct) {
  sfxPlayPet(kind, volPct, app::activeAudioPet());
}

void uiTaskFn(void*) {
  esp_task_wdt_add(nullptr);
  Arduino_Canvas* canvas = hwCanvas();
  UiNav nav;
  nav.init(settingsGet().homePage, millis());

  app::PowerFsm     pwr;
  app::ChoreoRunner choreo;
  app::RenderLoop   rl;
  choreo.init(s_rtcBgPoolCursor);
  rl.init(esp_timer_get_time());

  bool uiAnimating = false;
  bool wasRankFlinging = false;
  bool wasSettingsAnim = false;
  bool wasApprovalActive = false;

  app::InputRouter  input;
  uint32_t lastInteractMs = millis();

  uint32_t lastApGen = 0;
  uint32_t lastStateGen = 0;
  uint32_t lastQuotaGen = 0;
  uint32_t lastRankGen = 0;
  uint32_t lastChoreoGen = 0;
  uint32_t lastTokenGen = 0;
  uint32_t lastRecGen = 0;
  uint32_t lastChatGen = 0;
  uint32_t lastDictateGen = 0;
  uint32_t lastBoardGen = 0;
  uint32_t lastRecMeterDrawMs = 0;
  uint32_t lastChatSecDrawMs = 0;
  uint8_t  lastRecLiveLevel = 255;
  uint32_t lastRecLiveDurBucket = 0;
  uint16_t lastRunCount = 0;

  novaStateWithLock([](NovaState& s) {
    s.rec.gainDb = settingsGet().micGainDb;
  });
  hwBusRequestMicGain(settingsGet().micGainDb);
  bool     lastWifiUp = false;
  bool     lastApMode = false;
  bool     lastMqttUp = false;
  uint32_t lastMqttRxSeen = 0;
  bool     lastStaleFlag = false;
  uint32_t lastStaleShownSec = 0;
  uint32_t lastQuotaBucket = 0;
  uint8_t  lastMinute = 255;
  uint8_t  lastSecond = 255;
  uint32_t lastUrgentBreathMs = 0;
  uint8_t  lastBattPct = 255;
  uint32_t lastBattDrawMs = 0;
  bool     lastUsbPresent = false;
  uint8_t  lastBattStage = 255;
  uint16_t lastDetailMv = 0;
  uint16_t lastDetailChgMa = 0;
  bool     lastDetailTempCap = false;
  uint32_t lastDetailDrawMs = 0;
  uint8_t  lastBurnStep = 0;
  uint8_t  lastRestPose = 0;
  uint32_t curCpuMhz = getCpuFrequencyMhz();

  auto applyCpuMhz = [&](uint32_t targetMhz) {
    if (targetMhz != curCpuMhz) {
      if (setCpuFrequencyMhz(targetMhz)) curCpuMhz = targetMhz;
    }
  };
  for (;;) {
    esp_task_wdt_reset();
    uint32_t nowMs = millis();
    app::pollSerialCommands(nav, rl.needFull, rl.fpsFrames, rl.fpsWindowStartUs, rl.nextFrameAt);

    const NovaSettings& cfg = settingsGet();
    BusSnapshot snap = hwBusSnapshot();
    netSetPowerState(snap.battery.usbPresent);
    uint8_t burnStep = (uint8_t)((nowMs / 30000u) % 25u);

    // Update shared NovaState hardware fields.
    novaStateWithLock([&](NovaState& s) {
      // rl.curFps 才是当前页的真实帧率；lastHomeFps 是主屏残留，
      // 在别的页读 stat 会被它骗（曾把 40ms/帧 报成 60fps）。
      s.tel.fps        = rl.curFps;
      s.tel.pushUs     = rl.lastPushUs;
      s.tel.freeHeap   = esp_get_free_heap_size();
      s.tel.freePsram  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
      s.tel.battMv     = snap.battery.mV;
      s.tel.battPct    = snap.battery.pct;
      s.tel.usbPresent = snap.battery.usbPresent;
      s.tel.charging   = snap.battery.charging;
      s.tel.battStage        = snap.battery.stage;
      s.tel.battTempC        = (int8_t)snap.battery.tempC;
      s.tel.chgMa            = snap.battery.chgMa;
      s.tel.chargeLimited    = snap.battery.chargeLimited;
      s.tel.chargeTempCapped = snap.battery.chargeTempCapped;
      s.tel.gaugePct         = snap.battery.gaugePct;
      s.tel.faceDown   = snap.faceDown;
      s.tel.hour       = snap.time.H;
      s.tel.minute     = snap.time.M;
      s.tel.second     = snap.time.S;
      s.tel.timeValid  = snap.timeValid;
      s.tel.nowMs      = nowMs;
      s.tel.cpuMhz     = (uint16_t)curCpuMhz;
      s.tel.burnInStep = burnStep;

      // Auto-expire approval on device side after TTL.
      if (s.approval.active && s.approval.ttlMs > 0 && (nowMs - s.approval.arrivedMs >= s.approval.ttlMs)) {
        s.approval.active = false;
        s.approval.gen++;
      }
    });

    static NovaState st;
    novaStateSync(&st);
    if (nav.currentPage() != UiPage::HOME) st.ui.dockExpanded = false;

    const HwRecSnapshot recSnap = hwAudioRecSnapshot();
    if (recSnap.recording) {
      lastInteractMs = nowMs;
      novaStateWithLock([&](NovaState& s) {
        s.rec.state = 1;
        s.rec.level = recSnap.liveLevel;
        s.rec.durMs = recSnap.durMs;
        s.rec.peakDb = recSnap.peakDb;
        s.rec.rmsDb = recSnap.rmsDb;
        s.rec.clipPermille = recSnap.clipPermille;
      });
      st.rec.state = 1;
      st.rec.level = recSnap.liveLevel;
      st.rec.durMs = recSnap.durMs;
      st.rec.peakDb = recSnap.peakDb;
      st.rec.rmsDb = recSnap.rmsDb;
      st.rec.clipPermille = recSnap.clipPermille;
      const uint32_t durBucket = recSnap.durMs / 100u;
      if (!pwr.aodActive && !pwr.screenOff && !pwr.dimmedForNap && !st.approval.active &&
          (nav.currentPage() == UiPage::CHAT || nav.currentPage() == UiPage::DICTATE) &&
          (uint32_t)(nowMs - lastRecMeterDrawMs) >= 83u &&
          (recSnap.liveLevel != lastRecLiveLevel || durBucket != lastRecLiveDurBucket)) {
        lastRecMeterDrawMs = nowMs;
        lastRecLiveLevel = recSnap.liveLevel;
        lastRecLiveDurBucket = durBucket;
        rl.needFull = true;
      }
    } else if (recSnap.clipReady) {
      hwAudioRecConsumeReady();
      lastInteractMs = nowMs;
      novaStateWithLock([&](NovaState& s) {
        s.rec.hasClip = true;
        s.rec.clipId = recSnap.clipId;
        s.rec.durMs = recSnap.durMs;
        s.rec.peakDb = recSnap.peakDb;
        s.rec.rmsDb = recSnap.rmsDb;
        s.rec.clipPermille = recSnap.clipPermille;
        s.rec.state = 2;  // UPLOADING
        s.rec.uploadPct = 0;
        s.rec.waitStartMs = 0;
        s.rec.err[0] = '\0';
        s.rec.gen++;
      });
      novaStateSync(&st);
      const char* recMode = (st.rec.mode == 1) ? "inject" : nullptr;
      if (!netStartMicUpload(recSnap.pcmData, recSnap.sampleCount, recSnap.clipId,
                             recSnap.gainDb, recSnap.durMs, recSnap.peakDb,
                             recSnap.rmsDb, recSnap.clipPermille, recMode)) {
        novaStateSync(&st);
      }
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      rl.needFull = true;
    }

    const bool chatBusy = (st.rec.state == 1) || (st.rec.state == 2) ||
                          (st.rec.state == 3) || (st.rec.state == 4) ||
                          st.chat.draftActive || st.chat.waitingReply;
    if (chatBusy) {
      lastInteractMs = nowMs;
    }
    if (st.rec.state == 3 || st.rec.state == 4) {
      bool timedOut = false;
      novaStateWithLock([&](NovaState& s) {
        timedOut = novaRecCheckWaitTimeout(s, nowMs);
      });
      if (timedOut) {
        novaStateSync(&st);
        rl.needFull = true;
      }
    }
    if (st.chat.waitingReply) {
      bool delivTimedOut = false;
      novaStateWithLock([&](NovaState& s) {
        delivTimedOut = novaChatCheckDelivTimeout(s, nowMs);
      });
      if (delivTimedOut) {
        novaStateSync(&st);
        rl.needFull = true;
      }
    }
    if (st.ui.toast[0] && nowMs >= st.ui.toastStartMs &&
        (uint32_t)(nowMs - st.ui.toastStartMs) >= 1500u) {
      st.ui.toast[0] = '\0';
    }

    // ── AOD / 亮屏时间状态机 ────────────────────────────────────────
    {
      const NvaAnimKey frontKey = nvaActiveState();
      app::AodStepIn ai{};
      ai.nowMs = nowMs;
      ai.lastInteractMs = lastInteractMs;
      ai.cfg = &cfg;
      ai.st = &st;
      ai.usbPresent = snap.battery.usbPresent;
      ai.onHomePage = (nav.currentPage() == UiPage::HOME);
      ai.nvaReady = nvaAvailable();
      ai.walking = pageHomeIsWalking();
      ai.frontKey = frontKey;
      ai.nvaSwitching = nvaIsSwitching();
      ai.oneShotActive = choreo.clickAnimActive || choreo.oneShotActive;
      ai.oneShotEnded = nvaIsEnded();
      ai.loopCycles = nvaLoopCycles();

      const app::AodStepOut ao = pwr.stepAod(ai, lastInteractMs, rl.needFull);
      if (ao.bookmarkAdvance) {
        pageHomeBookmarkAdvance(st, true);
        if (choreo.bgAutoKey != NvaAnimKey::IDLE) choreo.bgResumePending = true;
        s_rtcBgPoolCursor = choreo.bgPoolCursor;
      }
      if (ao.enterYawnNow) {
        choreo.clickAnimActive = false;
        choreo.oneShotActive = false;
        nvaSetState(NvaAnimKey::YAWN, true, true);
      }
      if (ao.applySleepPose) {
        nvaSetState(NvaAnimKey::SLEEP, false);
      }
      if (!pwr.prevAodActive && pwr.aodActive) {
        if (st.tokens.nDays > 0) {
          choreo.lastWakeTokenTotal = st.tokens.days[st.tokens.nDays - 1].tokens;
        }
      }
      if (ao.wokeFromAod) {
        choreo.oneShotKey = ao.wakeKey;
        choreo.oneShotActive = true;
        choreo.oneShotSafetyEndMs = nowMs + 11500u;
        nvaSetState(choreo.oneShotKey, true, true);
        pageHomeShowBubble((choreo.oneShotKey == NvaAnimKey::STRETCH) ? "睡饱伸个懒腰~" : "唔...醒啦主人!",
                           4500u, nowMs);
        choreo.bgResumePending = true;
      }
    }

    // 观测字段：探针从 stat 读这些，别让它们跟主状态错过一整轮。
    novaStateWithLock([&](NovaState& s) {
      s.tel.month = snap.time.Mo;
      s.tel.day = snap.time.D;
      s.tel.dow = snap.time.dow;
      s.tel.aodActive = pwr.aodActive;
      s.tel.pwrProfile = (uint8_t)cfg.powerProfile;
      s.tel.effBright = pwr.effBrightPct(cfg);
      s.tel.lcdOff = (pwr.screenOff || pwr.dimmedForNap);
      s.tel.uiBusyPct = rl.uiBusyPct;
      s.tel.decBusyPct = rl.decBusyPct;
      s.tel.drawFps = rl.drawFps;
      s.tel.lastDrawMs = rl.lastDrawMs;
      s.tel.drawCount = rl.drawCount;
      s.tel.txPower = netTxPowerApplied();
    });

    hwPowerSetAodActive(pwr.aodActive);
    if (st.net.mqttConnected) {
      static uint32_t lastPwrDrainMs = 0;
      if ((uint32_t)(nowMs - lastPwrDrainMs) >= 100u) {
        PowerEvent pe;
        if (hwPowerPeekEvent(&pe) && netPublishPowerEvent(pe)) {
          hwPowerAckEvent();
          lastPwrDrainMs = nowMs;
          Serial.printf("[pwr] evt=%s seq=%lu pct=%u mv=%u vb=%u vs=%u mohm=%u\n",
                        battPwrEvtReasonStr(pe.reason), (unsigned long)pe.seq,
                        (unsigned)pe.pct, (unsigned)pe.mv,
                        (unsigned)pe.vbusMv, (unsigned)pe.vsysMv,
                        (unsigned)pe.chgMohm);
        }
      }
    }

    // CPU Dynamic Frequency Scaling (DFS via PLL 240/160/80 MHz, keeping APB >= 80 MHz).
    bool activeDemand = st.approval.active || st.live.run > 0 || st.live.wait > 0 ||
                        chatBusy || ((nowMs - lastInteractMs) < 10000u);
    frame_policy::DfsInput dfsIn{};
    dfsIn.aodActive      = pwr.aodActive;
    dfsIn.screenOff      = pwr.screenOff;
    dfsIn.dimmedForNap   = pwr.dimmedForNap;
    dfsIn.approvalActive = st.approval.active;
    dfsIn.usbPresent     = snap.battery.usbPresent;
    dfsIn.activeDemand   = activeDemand;
    dfsIn.powerProfile   = (uint8_t)cfg.powerProfile;
    applyCpuMhz(frame_policy::decideCpuMhz(dfsIn));

    auto playTransition = [&](TransKind kind, uint32_t ms,
                              const TransPillOpts* pills = nullptr) {
      uint16_t* from = nullptr;
      uint16_t* to   = nullptr;
      uint16_t* fb   = canvas ? canvas->getFramebuffer() : nullptr;
      if (pwr.screenOff || pwr.dimmedForNap || !canvas || !fb || !transBuffers(&from, &to)) {
        if (canvas && !pwr.screenOff && !pwr.dimmedForNap) {
          nav.draw(*canvas, st, cfg, rl.frame, nowMs);
        }
        rl.needFull = true;
        return;
      }
      const size_t fbBytes = (size_t)UI_W * UI_H * sizeof(uint16_t);
      memcpy(from, fb, fbBytes);
      rl.cancelPress();
      applyCpuMhz(240);
      nav.draw(*canvas, st, cfg, rl.frame, nowMs);
      memcpy(to, fb, fbBytes);
      const int64_t transT0Us = esp_timer_get_time();
      uiAnimating = true;
      const uint32_t transFrames = transRun(*canvas, from, to, kind, ms, pills);
      uiAnimating = false;
      // 转场期间是同步批量推帧，逐帧钩子看不到；把「帧数 + 总耗时」按批记进窗口。
      app::perfrec::onTransRun(transFrames,
                               (uint32_t)(esp_timer_get_time() - transT0Us));
      if (app::g_flightRec.isRecording()) {
        const int64_t transEndUs = esp_timer_get_time();
        diag::FlightSample ts{};
        ts.drawPushUs = (uint32_t)(transEndUs - transT0Us);
        ts.dmgW       = UI_W;
        ts.dmgH       = UI_H;
        ts.branch     = (uint8_t)diag::FrameBranch::TRANSITION;
        ts.targetFps  = 60u;
        ts.dmgCnt     = 1u;
        ts.page       = (uint8_t)nav.currentPage();
        ts.nvaState   = (uint8_t)nvaActiveState();
        ts.cpuMhz     = (uint8_t)curCpuMhz;
        ts.brtRaw     = pwr.currentBrightRaw(cfg);
        ts.flags      = diag::FLIGHT_TRANS | diag::FLIGHT_ANIM;
        app::g_flightRec.record((uint64_t)transEndUs, ts);
      }
      rl.needFull = false;
      rl.frame++;
      rl.fpsFrames++;
    };

    // Handle approval arrival / dismissal transitions (placed after playTransition).
    if (st.approval.gen != lastApGen) {
      lastApGen = st.approval.gen;
      rl.cancelPress();
      input.swipe.cancel(rl);
      if (input.settingsGrab) {
        input.settingsGrab = false;
        pageSettingsCancelDrag();
      }
      if (st.approval.active) {
        if (!snap.faceDown && pwr.screenOff) {
          hwDisplaySleep(false);
          pwr.screenOff = false;
          pwr.bright.invalidate();
        }
        if (!snap.faceDown) {
          playPetSfx(SfxKind::APPROVAL_ARRIVE, cfg.soundPct);
          lastInteractMs = nowMs;
        }
        if (!wasApprovalActive) {
          wasApprovalActive = true;
          if (!pwr.screenOff && !pwr.dimmedForNap && !snap.faceDown) {
            playTransition(TransKind::POP_IN, 200);
          } else {
            rl.needFull = true;
          }
        } else {
          rl.needFull = true;
        }
      } else if (wasApprovalActive) {
        wasApprovalActive = false;
        playTransition(TransKind::POP_OUT, 170);
      } else {
        rl.needFull = true;
      }
    }

    // Raise WiFi power mode during approval, mic recording/upload/chat, or active interaction.
    bool needLowLatencyNet = st.approval.active || st.net.wifiApMode ||
                             chatBusy || ((nowMs - lastInteractMs) < 5000);
    netSetPowerSave(needLowLatencyNet ? NetPsMode::PERFORMANCE : NetPsMode::LOW_POWER);

    app::ActionCtx actCtx{
      nav, st, cfg, pwr, choreo, rl, input.settingsGrab,
      lastApGen, wasApprovalActive, nowMs, nullptr, nullptr
    };
    auto playTransThunk = [&](TransKind kind, uint32_t ms, const TransPillOpts* pills = nullptr) {
      playTransition(kind, ms, pills);
    };
    struct TransBridge { decltype(playTransThunk)* fn; } tb{ &playTransThunk };
    actCtx.transCtx = &tb;
    actCtx.playTransition = [](void* c, TransKind k, uint32_t ms, const TransPillOpts* pills) {
      (*static_cast<TransBridge*>(c)->fn)(k, ms, pills);
    };
    input.poll(actCtx, canvas, snap, lastInteractMs);

    pwr.stepBacklightAndSleep(nowMs, cfg, st, snap.battery.usbPresent, snap.faceDown,
                              lastInteractMs, rl.needFull);
    if (pwr.screenOff || pwr.dimmedForNap || pwr.aodActive) {
      input.swipe.cancel(rl);
    }
    if (input.swipe.isActive()) {
      applyCpuMhz(240);
      input.swipe.tickAndRender(actCtx, canvas, (uint64_t)esp_timer_get_time());
    }

    // Detect task completion to celebrate cleanly or show error expression.
    if (lastRunCount > 0 && st.live.run == 0 && !st.approval.active && !pwr.aodActive) {
      if (st.live.turnError) {
        choreo.oneShotKey = NvaAnimKey::ERROR;
        choreo.oneShotSafetyEndMs = nowMs + 8500u;
      } else {
        choreo.oneShotKey = NvaAnimKey::SUCCESS;
        choreo.oneShotSafetyEndMs = nowMs + 13500u;
      }
      choreo.oneShotActive = true;
      nvaSetState(choreo.oneShotKey, true, true);
      if (app::activeAudioPet() == 1) {
        sfxPlayClawdEvent(st.live.turnError ? "error" : "done", cfg.soundPct, st.tel.hour, st.tel.timeValid, cfg.quietHours);
      }
    }
    lastRunCount = st.live.run;

    bool isStale = (st.net.wifiConnected && st.net.mqttConnected && st.net.lastMqttRxMs > 0 &&
                    nowMs > st.net.lastMqttRxMs && (nowMs - st.net.lastMqttRxMs) > 45000);
    uint32_t staleBucket = isStale ? ((nowMs - st.net.lastMqttRxMs) / 5000) : 0;
    uint32_t quotaBucket = (nav.currentPage() == UiPage::QUOTA && st.quota.rxMs > 0 && nowMs > st.quota.rxMs)
                             ? ((nowMs - st.quota.rxMs) / 15000u)
                             : 0u;
    const NvaAnimKey curAnim = nvaActiveState();
    const uint8_t curRestPose = (curAnim == NvaAnimKey::SLEEP) ? 2u
                              : ((curAnim == NvaAnimKey::YAWN) ? 1u : 0u);

    // Battery percentage is smoothed and slewed by the estimator, so 1% moves
    // take >=10-25s; keep a 10s rate limit unless crossing color thresholds or
    // 5% buckets, and redraw immediately when USB/stage changes so icons never lag.
    const bool powerStateChanged = (st.tel.usbPresent != lastUsbPresent) ||
                                   (st.tel.battStage != lastBattStage);
    const bool battColorCrossed = ((st.tel.battPct <= 10) != (lastBattPct <= 10)) ||
                                  ((st.tel.battPct <= 20) != (lastBattPct <= 20));
    const bool battChanged = (st.tel.battPct != lastBattPct) &&
                             (battColorCrossed ||
                              (st.tel.battPct / 5u) != (lastBattPct / 5u) ||
                              (nowMs - lastBattDrawMs) >= 10000u);
    const int mvDelta = (st.tel.battMv > lastDetailMv) ? (int)(st.tel.battMv - lastDetailMv)
                                                   : (int)(lastDetailMv - st.tel.battMv);
    const bool detailPowerChanged = (!pwr.aodActive && nav.currentPage() == UiPage::DETAIL) &&
                                    ((nowMs - lastDetailDrawMs) >= 2000u) &&
                                    (mvDelta >= 15 || st.tel.chgMa != lastDetailChgMa ||
                                     st.tel.chargeTempCapped != lastDetailTempCap);

    // Detect state / heartbeat / burn-in pixel shift changes requiring a full redraw.
    if (st.live.gen != lastStateGen || st.quota.gen != lastQuotaGen || st.rank.gen != lastRankGen ||
        st.choreo.gen != lastChoreoGen || st.tokens.gen != lastTokenGen ||
        (nav.currentPage() == UiPage::CHAT &&
         (st.rec.gen != lastRecGen || st.chat.gen != lastChatGen || st.board.gen != lastBoardGen)) ||
        (nav.currentPage() == UiPage::DICTATE &&
         (st.rec.gen != lastRecGen || st.dictate.gen != lastDictateGen)) ||
        st.net.wifiConnected != lastWifiUp || st.net.wifiApMode != lastApMode ||
        st.net.mqttConnected != lastMqttUp || st.tel.minute != lastMinute ||
        battChanged || powerStateChanged || detailPowerChanged ||
        (!pwr.aodActive && st.net.lastMqttRxMs != lastMqttRxSeen) || isStale != lastStaleFlag ||
        staleBucket != lastStaleShownSec || quotaBucket != lastQuotaBucket ||
        burnStep != lastBurnStep || curRestPose != lastRestPose ||
        pageHomeTakeDecisionExpired(nowMs)) {
      lastStateGen      = st.live.gen;
      lastQuotaGen      = st.quota.gen;
      lastRankGen       = st.rank.gen;
      lastChoreoGen     = st.choreo.gen;
      lastTokenGen      = st.tokens.gen;
      lastRecGen        = st.rec.gen;
      lastChatGen       = st.chat.gen;
      lastDictateGen    = st.dictate.gen;
      lastBoardGen      = st.board.gen;
      lastWifiUp        = st.net.wifiConnected;
      lastApMode        = st.net.wifiApMode;
      lastMqttUp        = st.net.mqttConnected;
      lastMqttRxSeen    = st.net.lastMqttRxMs;
      lastStaleFlag     = isStale;
      lastStaleShownSec = staleBucket;
      lastQuotaBucket   = quotaBucket;
      lastMinute        = st.tel.minute;
      lastBattPct       = st.tel.battPct;
      lastBattDrawMs    = nowMs;
      lastUsbPresent    = st.tel.usbPresent;
      lastBattStage     = st.tel.battStage;
      lastDetailMv      = st.tel.battMv;
      lastDetailChgMa   = st.tel.chgMa;
      lastDetailTempCap = st.tel.chargeTempCapped;
      lastDetailDrawMs  = nowMs;
      lastBurnStep      = burnStep;
      lastRestPose      = curRestPose;
      rl.needFull          = true;
    }
    if (!pwr.aodActive && !pwr.screenOff && !pwr.dimmedForNap && !st.approval.active &&
        nav.currentPage() == UiPage::CHAT && st.rec.state != 1 && !st.chat.draftActive) {
      bool hasRunning = (st.chat.delivery.kind == ChatDelivKind::RUN);
      for (uint8_t i = 0; !hasRunning && i < st.board.nSessions && i < MAX_BOARD_SESSIONS; i++) {
        if (st.board.sessions[i].state == BoardSessState::RUN) hasRunning = true;
      }
      if (hasRunning && (uint32_t)(nowMs - lastChatSecDrawMs) >= 1000u) {
        lastChatSecDrawMs = nowMs;
        rl.needFull = true;
      }
    }
    if (st.approval.active && !pwr.screenOff && !pwr.dimmedForNap) {
      if (st.tel.second != lastSecond) {
        lastSecond = st.tel.second;
        rl.needFull = true;
      }
      uint32_t apElapsed = (nowMs >= st.approval.arrivedMs) ? (nowMs - st.approval.arrivedMs) : 0;
      uint32_t apTtl = st.approval.ttlMs ? st.approval.ttlMs : 15000u;
      uint32_t apRem = (apElapsed >= apTtl) ? 0 : (apTtl - apElapsed);
      // Sample 4 phases of the 2Hz breathing border cleanly without AA border accumulation.
      if (apRem <= 3000u && (nowMs - lastUrgentBreathMs) >= 125u) {
        lastUrgentBreathMs = nowMs;
        rl.needFull = true;
      }
    }
    if (st.ui.dockExpanded && st.live.turnError && st.live.errMsg[0] && !pwr.screenOff) {
      rl.needFull = true;  // 浮层期间锁全量重绘，压住宠物动画
    }
    if (!st.approval.active && nav.currentPage() == UiPage::SETTINGS) {
      if (pageSettingsTick(nowMs)) {
        rl.needSettingsList = true;
      }
      bool curSettingsAnim = pageSettingsIsAnimating();
      if (wasSettingsAnim && !curSettingsAnim) {
        rl.needSettingsList = true;
      }
      wasSettingsAnim = curSettingsAnim;
    } else {
      if (pageSettingsIsAnimating()) pageSettingsTick(nowMs);
      wasSettingsAnim = false;
    }
    if (pageQuotaTick(nowMs) && nav.currentPage() == UiPage::QUOTA) {
      rl.needFull = true;
    }

    // Drive all 24 Nova animation states cleanly: let current cycle drain before YAWN -> AOD,
    // keep choreo/pool bookmarks across AOD & sleep, and interleave work interludes during long runs.
    const bool aodAnimate = choreo.step(nowMs, st, cfg, pwr, snap.battery.usbPresent,
                                        rl.frame, s_rtcBgPoolCursor);

    if (!st.approval.active && nav.currentPage() == UiPage::RANK) {
      const bool allowRankNudge = !pwr.aodActive &&
                                  ((uint8_t)cfg.powerProfile != frame_policy::PWR_LONG_BATT);
      if (pageRankTick(nowMs, allowRankNudge)) {
        rl.needRankList = true;
      }
      bool curFlinging = pageRankIsFlinging();
      if (wasRankFlinging && !curFlinging) {
        rl.needFull = true;
      }
      wasRankFlinging = curFlinging;
    } else {
      if (pageRankIsFlinging()) pageRankTick(nowMs);
      wasRankFlinging = false;
    }

    if (!st.approval.active && nav.currentPage() == UiPage::CHAT) {
      if (pageChatTick(nowMs, st)) {
        rl.needFull = true;
      }
    } else if (pageChatIsFlinging()) {
      pageChatScrollCancel();
    }

    rl.tickPress(nowMs, pwr);
    if (input.swipe.isActive()) {
      vTaskDelay(pdMS_TO_TICKS(1));
    } else {
      const bool interactive = input.tpActive || app::g_gestureInj.active() || pageRankIsFlinging() ||
                               pageSettingsIsAnimating() || pageChatIsFlinging() ||
                               rl.pressAnimating() || pwr.isFading() || uiAnimating;
      rl.stepAndYield(canvas, nav, st, cfg, pwr, aodAnimate, interactive,
                      snap.battery.usbPresent, nowMs, curCpuMhz,
                      choreo.lastAnimReason, choreo.decBusyUs);
    }
    // 性能记录模式：推进跑单 / 开窗关窗 / 落卡。未启用时是一次 mode 判断。
    app::perfrec::step(nowMs, nav, st, cfg, rl.needFull);
  }
}

}  // namespace

void setup() {
  hwInit();
  settingsLoad();
  ui::setActiveTheme((ui::UiTheme)settingsGet().uiTheme);
  hwPowerTick(millis());
  hwDisplayBrightness(settingsGet().brightPct);

  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char devId[16];
  snprintf(devId, sizeof(devId), "%02X%02X%02X", mac[3], mac[4], mac[5]);
  novaStateInit(devId, NOVA_FW_VER);
  {
    const HwBattery bootBat = hwBattery();
    novaStateWithLock([&](NovaState& st) {
      st.tel.pwrOnSrc  = bootBat.pwrOnSrc;
      st.tel.pwrOffSrc = bootBat.pwrOffSrc;
    });
  }
  Serial.printf("nova: deviceId=%s\n", devId);

  char petRoot[64];
  bool missingClawd = false;
  app::resolveActivePetRoot(settingsGet().petKind, petRoot, sizeof(petRoot), &missingClawd);
  if (!nvaInit(petRoot)) {
    Serial.println("nvaInit: no .nva assets found, using fallback orb");
  }
  if (!hwBusStart()) {
    Serial.println("hwBusStart failed");
    while (1) delay(1000);
  }
  if (!netStart()) {
    Serial.println("netStart failed");
    while (1) delay(1000);
  }

  BusSnapshot initSnap = hwBusSnapshot();
  if (app::activeAudioPet() == 1) {
    sfxPlayClawdEvent("boot", settingsGet().soundPct, initSnap.time.H,
                      initSnap.timeValid, settingsGet().quietHours);
  } else if (!sfxSpeakFile("/audio/boot.adp", settingsGet().soundPct, initSnap.time.H,
                           initSnap.timeValid, settingsGet().quietHours)) {
    playPetSfx(SfxKind::NEW_EVENT, settingsGet().soundPct);
  }
  if (missingClawd) {
    pageHomeShowBubble("请先插含 /pets/clawd 的 TF 卡", 5500u, millis());
  }
  xTaskCreatePinnedToCore(uiTaskFn, "task_ui", 10240, nullptr, 5, nullptr, 1);
}

void loop() {
  vTaskDelay(portMAX_DELAY);
}
