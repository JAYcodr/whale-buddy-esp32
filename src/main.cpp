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
  for (uint8_t i = 0; i < st.nCards && i < 3; i++) {
    const QuotaCard& card = st.cards[i];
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
  uint32_t lastBoardGen = 0;
  uint32_t lastRecMeterDrawMs = 0;
  uint32_t lastChatSecDrawMs = 0;
  uint8_t  lastRecLiveLevel = 255;
  uint32_t lastRecLiveDurBucket = 0;
  uint16_t lastRunCount = 0;

  novaStateWithLock([](NovaState& s) {
    s.recGainDb = settingsGet().micGainDb;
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
      s.fps        = rl.curFps;
      s.pushUs     = rl.lastPushUs;
      s.freeHeap   = esp_get_free_heap_size();
      s.freePsram  = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
      s.battMv     = snap.battery.mV;
      s.battPct    = snap.battery.pct;
      s.usbPresent = snap.battery.usbPresent;
      s.charging   = snap.battery.charging;
      s.battStage        = snap.battery.stage;
      s.battTempC        = (int8_t)snap.battery.tempC;
      s.chgMa            = snap.battery.chgMa;
      s.chargeLimited    = snap.battery.chargeLimited;
      s.chargeTempCapped = snap.battery.chargeTempCapped;
      s.gaugePct         = snap.battery.gaugePct;
      s.faceDown   = snap.faceDown;
      s.hour       = snap.time.H;
      s.minute     = snap.time.M;
      s.second     = snap.time.S;
      s.timeValid  = snap.timeValid;
      s.nowMs      = nowMs;
      s.cpuMhz     = (uint16_t)curCpuMhz;
      s.burnInStep = burnStep;

      // Auto-expire approval on device side after TTL.
      if (s.approvalActive && s.apTtlMs > 0 && (nowMs - s.apArrivedMs >= s.apTtlMs)) {
        s.approvalActive = false;
        s.apGen++;
      }
    });

    static NovaState st;
    novaStateRead(&st);

    const HwRecSnapshot recSnap = hwAudioRecSnapshot();
    if (recSnap.recording) {
      lastInteractMs = nowMs;
      novaStateWithLock([&](NovaState& s) {
        s.recState = 1;
        s.recLevel = recSnap.liveLevel;
        s.recDurMs = recSnap.durMs;
        s.recPeakDb = recSnap.peakDb;
        s.recRmsDb = recSnap.rmsDb;
        s.recClipPermille = recSnap.clipPermille;
      });
      st.recState = 1;
      st.recLevel = recSnap.liveLevel;
      st.recDurMs = recSnap.durMs;
      st.recPeakDb = recSnap.peakDb;
      st.recRmsDb = recSnap.rmsDb;
      st.recClipPermille = recSnap.clipPermille;
      const uint32_t durBucket = recSnap.durMs / 100u;
      if (!pwr.aodActive && !pwr.screenOff && !pwr.dimmedForNap && !st.approvalActive &&
          nav.currentPage() == UiPage::CHAT &&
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
        s.recHasClip = true;
        s.recClipId = recSnap.clipId;
        s.recDurMs = recSnap.durMs;
        s.recPeakDb = recSnap.peakDb;
        s.recRmsDb = recSnap.rmsDb;
        s.recClipPermille = recSnap.clipPermille;
        s.recState = 2;  // UPLOADING
        s.recUploadPct = 0;
        s.recWaitStartMs = 0;
        s.recErr[0] = '\0';
        s.recGen++;
      });
      novaStateRead(&st);
      if (!netStartMicUpload(recSnap.pcmData, recSnap.sampleCount, recSnap.clipId,
                             recSnap.gainDb, recSnap.durMs, recSnap.peakDb,
                             recSnap.rmsDb, recSnap.clipPermille)) {
        novaStateRead(&st);
      }
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      rl.needFull = true;
    }

    const bool chatBusy = (st.recState == 1) || (st.recState == 2) ||
                          (st.recState == 3) || (st.recState == 4) ||
                          st.chatDraftActive || st.chatWaitingReply;
    if (chatBusy) {
      lastInteractMs = nowMs;
    }
    if (st.recState == 3 || st.recState == 4) {
      bool timedOut = false;
      novaStateWithLock([&](NovaState& s) {
        timedOut = novaRecCheckWaitTimeout(s, nowMs);
      });
      if (timedOut) {
        novaStateRead(&st);
        rl.needFull = true;
      }
    }
    if (st.chatWaitingReply) {
      bool delivTimedOut = false;
      novaStateWithLock([&](NovaState& s) {
        delivTimedOut = novaChatCheckDelivTimeout(s, nowMs);
      });
      if (delivTimedOut) {
        novaStateRead(&st);
        rl.needFull = true;
      }
    }
    if (st.boardToast[0] && nowMs >= st.boardToastStartMs &&
        (uint32_t)(nowMs - st.boardToastStartMs) >= 1500u) {
      novaStateWithLock([](NovaState& s) {
        s.boardToast[0] = '\0';
        s.boardGen++;
      });
      novaStateRead(&st);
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
        if (st.nTokenDays > 0) {
          choreo.lastWakeTokenTotal = st.tokenDays[st.nTokenDays - 1].tokens;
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
      s.month = snap.time.Mo;
      s.day = snap.time.D;
      s.dow = snap.time.dow;
      s.aodActive = pwr.aodActive;
      s.pwrProfile = (uint8_t)cfg.powerProfile;
      s.effBright = pwr.effBrightPct(cfg);
      s.lcdOff = (pwr.screenOff || pwr.dimmedForNap);
      s.uiBusyPct = rl.uiBusyPct;
      s.decBusyPct = rl.decBusyPct;
      s.drawFps = rl.drawFps;
      s.lastDrawMs = rl.lastDrawMs;
      s.drawCount = rl.drawCount;
      s.txPower = netTxPowerApplied();
    });

    hwPowerSetAodActive(pwr.aodActive);
    if (st.mqttConnected) {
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
    bool activeDemand = st.approvalActive || st.run > 0 || st.wait > 0 ||
                        chatBusy || ((nowMs - lastInteractMs) < 10000u);
    frame_policy::DfsInput dfsIn{};
    dfsIn.aodActive      = pwr.aodActive;
    dfsIn.screenOff      = pwr.screenOff;
    dfsIn.dimmedForNap   = pwr.dimmedForNap;
    dfsIn.approvalActive = st.approvalActive;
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
    if (st.apGen != lastApGen) {
      lastApGen = st.apGen;
      rl.cancelPress();
      input.swipe.cancel(rl);
      if (input.settingsGrab) {
        input.settingsGrab = false;
        pageSettingsCancelDrag();
      }
      if (st.approvalActive) {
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
    bool needLowLatencyNet = st.approvalActive || st.wifiApMode ||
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
    if (lastRunCount > 0 && st.run == 0 && !st.approvalActive && !pwr.aodActive) {
      if (st.turnError) {
        choreo.oneShotKey = NvaAnimKey::ERROR;
        choreo.oneShotSafetyEndMs = nowMs + 8500u;
      } else {
        choreo.oneShotKey = NvaAnimKey::SUCCESS;
        choreo.oneShotSafetyEndMs = nowMs + 13500u;
      }
      choreo.oneShotActive = true;
      nvaSetState(choreo.oneShotKey, true, true);
      if (app::activeAudioPet() == 1) {
        sfxPlayClawdEvent(st.turnError ? "error" : "done", cfg.soundPct, st.hour, st.timeValid, cfg.quietHours);
      }
    }
    lastRunCount = st.run;

    bool isStale = (st.wifiConnected && st.mqttConnected && st.lastMqttRxMs > 0 &&
                    nowMs > st.lastMqttRxMs && (nowMs - st.lastMqttRxMs) > 45000);
    uint32_t staleBucket = isStale ? ((nowMs - st.lastMqttRxMs) / 5000) : 0;
    uint32_t quotaBucket = (nav.currentPage() == UiPage::QUOTA && st.quotaRxMs > 0 && nowMs > st.quotaRxMs)
                             ? ((nowMs - st.quotaRxMs) / 15000u)
                             : 0u;
    const NvaAnimKey curAnim = nvaActiveState();
    const uint8_t curRestPose = (curAnim == NvaAnimKey::SLEEP) ? 2u
                              : ((curAnim == NvaAnimKey::YAWN) ? 1u : 0u);

    // Battery percentage is smoothed and slewed by the estimator, so 1% moves
    // take >=10-25s; keep a 10s rate limit unless crossing color thresholds or
    // 5% buckets, and redraw immediately when USB/stage changes so icons never lag.
    const bool powerStateChanged = (st.usbPresent != lastUsbPresent) ||
                                   (st.battStage != lastBattStage);
    const bool battColorCrossed = ((st.battPct <= 10) != (lastBattPct <= 10)) ||
                                  ((st.battPct <= 20) != (lastBattPct <= 20));
    const bool battChanged = (st.battPct != lastBattPct) &&
                             (battColorCrossed ||
                              (st.battPct / 5u) != (lastBattPct / 5u) ||
                              (nowMs - lastBattDrawMs) >= 10000u);
    const int mvDelta = (st.battMv > lastDetailMv) ? (int)(st.battMv - lastDetailMv)
                                                   : (int)(lastDetailMv - st.battMv);
    const bool detailPowerChanged = (!pwr.aodActive && nav.currentPage() == UiPage::DETAIL) &&
                                    ((nowMs - lastDetailDrawMs) >= 2000u) &&
                                    (mvDelta >= 15 || st.chgMa != lastDetailChgMa ||
                                     st.chargeTempCapped != lastDetailTempCap);

    // Detect state / heartbeat / burn-in pixel shift changes requiring a full redraw.
    if (st.stateGen != lastStateGen || st.quotaGen != lastQuotaGen || st.rankGen != lastRankGen ||
        st.choreoGen != lastChoreoGen || st.tokenGen != lastTokenGen ||
        (nav.currentPage() == UiPage::CHAT &&
         (st.recGen != lastRecGen || st.chatGen != lastChatGen || st.boardGen != lastBoardGen)) ||
        st.wifiConnected != lastWifiUp || st.wifiApMode != lastApMode ||
        st.mqttConnected != lastMqttUp || st.minute != lastMinute ||
        battChanged || powerStateChanged || detailPowerChanged ||
        (!pwr.aodActive && st.lastMqttRxMs != lastMqttRxSeen) || isStale != lastStaleFlag ||
        staleBucket != lastStaleShownSec || quotaBucket != lastQuotaBucket ||
        burnStep != lastBurnStep || curRestPose != lastRestPose ||
        pageHomeTakeDecisionExpired(nowMs)) {
      lastStateGen      = st.stateGen;
      lastQuotaGen      = st.quotaGen;
      lastRankGen       = st.rankGen;
      lastChoreoGen     = st.choreoGen;
      lastTokenGen      = st.tokenGen;
      lastRecGen        = st.recGen;
      lastChatGen       = st.chatGen;
      lastBoardGen      = st.boardGen;
      lastWifiUp        = st.wifiConnected;
      lastApMode        = st.wifiApMode;
      lastMqttUp        = st.mqttConnected;
      lastMqttRxSeen    = st.lastMqttRxMs;
      lastStaleFlag     = isStale;
      lastStaleShownSec = staleBucket;
      lastQuotaBucket   = quotaBucket;
      lastMinute        = st.minute;
      lastBattPct       = st.battPct;
      lastBattDrawMs    = nowMs;
      lastUsbPresent    = st.usbPresent;
      lastBattStage     = st.battStage;
      lastDetailMv      = st.battMv;
      lastDetailChgMa   = st.chgMa;
      lastDetailTempCap = st.chargeTempCapped;
      lastDetailDrawMs  = nowMs;
      lastBurnStep      = burnStep;
      lastRestPose      = curRestPose;
      rl.needFull          = true;
    }
    if (!pwr.aodActive && !pwr.screenOff && !pwr.dimmedForNap && !st.approvalActive &&
        nav.currentPage() == UiPage::CHAT && st.recState != 1 && !st.chatDraftActive) {
      bool hasRunning = (st.chatDelivery.kind == ChatDelivKind::RUN);
      for (uint8_t i = 0; !hasRunning && i < st.nBoardSessions && i < MAX_BOARD_SESSIONS; i++) {
        if (st.boardSessions[i].state == BoardSessState::RUN) hasRunning = true;
      }
      if (hasRunning && (uint32_t)(nowMs - lastChatSecDrawMs) >= 1000u) {
        lastChatSecDrawMs = nowMs;
        rl.needFull = true;
      }
    }
    if (st.approvalActive && !pwr.screenOff && !pwr.dimmedForNap) {
      if (st.second != lastSecond) {
        lastSecond = st.second;
        rl.needFull = true;
      }
      uint32_t apElapsed = (nowMs >= st.apArrivedMs) ? (nowMs - st.apArrivedMs) : 0;
      uint32_t apTtl = st.apTtlMs ? st.apTtlMs : 15000u;
      uint32_t apRem = (apElapsed >= apTtl) ? 0 : (apTtl - apElapsed);
      // Sample 4 phases of the 2Hz breathing border cleanly without AA border accumulation.
      if (apRem <= 3000u && (nowMs - lastUrgentBreathMs) >= 125u) {
        lastUrgentBreathMs = nowMs;
        rl.needFull = true;
      }
    }
    if (st.dockExpanded && st.turnError && st.errMsg[0] && !pwr.screenOff) {
      rl.needFull = true;  // 浮层期间锁全量重绘，压住宠物动画
    }
    if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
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

    if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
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

    if (!st.approvalActive && nav.currentPage() == UiPage::CHAT) {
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
      st.pwrOnSrc  = bootBat.pwrOnSrc;
      st.pwrOffSrc = bootBat.pwrOffSrc;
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
