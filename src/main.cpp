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
#include "app/pet_runtime.h"
#include "app/power_fsm.h"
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

NvaAnimKey pickWorkInterlude(const NovaState& st, uint8_t& cursor, NvaAnimKey lastKey,
                             uint64_t& lastWorkTokens, uint64_t todayTokens,
                             uint8_t petKind, const char** outBubble) {
  struct InterludeOpt { NvaAnimKey key; const char* say; };
  InterludeOpt opts[9];
  uint8_t nOpts = 0;
  // 台词分两套，Nova 软萌、Clawd 极客。不说话的角色（quotes == nullptr）拿到空串，
  // 调用方据此不弹气泡 —— 这就是「Clawd 先不加台词」的开关。
  const bool clawd = (petKind == (uint8_t)PetKind::CLAWD) && pet::canSpeak(petKind);

  if (todayTokens > lastWorkTokens || st.ctxPct >= 35) {
    opts[nOpts++] = { NvaAnimKey::EAT_TOKEN, clawd ? "Token 栈要溢出啦!" : "补充 Token 能量~" };
  }
  opts[nOpts++] = { NvaAnimKey::STRETCH, clawd ? "18:00 到了吗? 活动下~" : "敲久了伸个懒腰~" };
  opts[nOpts++] = { NvaAnimKey::HUM, clawd ? "端杯咖啡继续 Debug~" : "边哼歌边等你~" };
  opts[nOpts++] = { NvaAnimKey::HAPPY_RUN, clawd ? "横跑两步清清缓存~" : "跑两圈提提神~" };
  opts[nOpts++] = { NvaAnimKey::BUBBLE, clawd ? "写码也要有点松弛感~" : "呼噜噜吐个泡泡~" };
  if (hasQuotaWorry(st)) {
    opts[nOpts++] = { NvaAnimKey::QUOTA_WORRY, clawd ? "倒计时嘀嗒响, 省点烧..." : "额度有点紧张..." };
  } else {
    opts[nOpts++] = { NvaAnimKey::QUOTA, clawd ? "LGTM, 额度管够冲!" : "元气满满继续干!" };
  }
  opts[nOpts++] = { NvaAnimKey::CRAB_WALK, clawd ? "横着巡检一遍分支~" : "横着溜达一圈~" };
  if (todayTokens >= 500000ULL && todayTokens <= lastWorkTokens && st.ctxPct < 35) {
    opts[nOpts++] = { NvaAnimKey::EAT_TOKEN, clawd ? "炫一口 Token 继续编!" : "炫口 Token 继续!" };
  }
  if (st.timeValid && aod::isNight(st.hour)) {
    opts[nOpts++] = { NvaAnimKey::YAWN, clawd ? "02:00 还在加班吗..." : "夜深了打个哈欠..." };
  }
  // Clawd 不说话：把插曲台词汇总成空，避免气泡。
  if (!pet::canSpeak(petKind)) {
    for (uint8_t i = 0; i < nOpts; i++) opts[i].say = nullptr;
  }

  cursor = (uint8_t)((cursor + 1) % nOpts);
  if (nOpts > 1 && opts[cursor].key == lastKey) {
    cursor = (uint8_t)((cursor + 1) % nOpts);
  }
  const InterludeOpt& pick = opts[cursor];
  if (pick.key == NvaAnimKey::EAT_TOKEN) {
    lastWorkTokens = todayTokens;
  }
  if (outBubble) *outBubble = pick.say;
  return pick.key;
}

void uiTaskFn(void*) {
  esp_task_wdt_add(nullptr);
  Arduino_Canvas* canvas = hwCanvas();
  UiNav nav;
  nav.init(settingsGet().homePage, millis());

  app::PowerFsm pwr;
  bool needFull = true;
  bool uiAnimating = false;
  bool needRankList = false;
  bool wasRankFlinging = false;
  bool needSettingsList = false;
  bool wasSettingsAnim = false;
  bool wasApprovalActive = false;
  bool wasTokensAnim = false;
  bool needTokensSettle = false;
  bool needTokensHud = false;
  uint32_t uiBusyUs = 0;
  uint32_t decBusyUs = 0;
  uint32_t lastDecBusyUs = 0;
  uint8_t  uiBusyPct = 0;
  uint8_t  decBusyPct = 0;
  uint32_t drawCount = 0;
  uint32_t lastDrawMs = 0;
  float    drawFps = 0.0f;

  int16_t tpStartX = 0, tpStartY = 0, tpLastY = 0;
  bool    tpActive = false, tpDraggedV = false;
  bool    settingsGrab = false;   // 设置页里按下的那个滑块
  bool    chatHoldActive = false; // 命令方块页按住说话手势锁
  enum class PressPhase : uint8_t { NONE, FADE_IN, HELD, FADE_OUT };
  constexpr uint32_t kPressInMs     = 60u;
  constexpr uint32_t kPressOutMs    = 120u;
  constexpr uint8_t  kPressMaxAlpha = 46u;  // +18% 亮度反馈
  PressPhase pressPhase     = PressPhase::NONE;
  uint32_t   pressStartMs   = 0;
  uint8_t    pressAlpha     = 0;
  uint8_t    pressFadeFrom  = 0;
  bool       pressNeedsPush = false;
  ui::Rect   pressedRect{ 0, 0, 0, 0 };
  uint16_t*  pressCleanBuf  = nullptr;
  size_t     pressCleanCap  = 0;
  uint32_t key1DownAt = 0;
  bool     key1LongFired = false;
  uint32_t lastInteractMs = millis();
  bool     clickAnimActive = false;
  NvaAnimKey clickAnimKey = NvaAnimKey::CLICK;
  uint32_t clickSafetyEndMs = 0;
  uint32_t lastTapVoiceMs = 0;
  bool     oneShotActive = false;
  uint32_t oneShotSafetyEndMs = 0;
  NvaAnimKey oneShotKey = NvaAnimKey::SUCCESS;
  NvaAnimKey bgAutoKey = NvaAnimKey::IDLE;
  NvaAnimKey bgLastNonIdle = NvaAnimKey::QUOTA;
  uint8_t    bgPoolCursor = s_rtcBgPoolCursor;
  uint32_t   bgNextSwitchCycle = 1;
  bool       wasInBgPool = false;
  bool       bgResumePending = false;
  uint64_t   lastWakeTokenTotal = 0;
  NvaAnimKey heldWorkKey = NvaAnimKey::THINKING;
  uint32_t   lastWorkSwitchMs = 0;
  uint32_t   toolFreshUntilMs = 0;
  char       lastSeenTool[24] = "";
  uint32_t   lastWorkStateGen = 0;
  uint32_t   nextInterludeMs = 0;
  bool       workInterludeActive = false;
  NvaAnimKey workInterludeKey = NvaAnimKey::STRETCH;
  NvaAnimKey lastInterludeKey = NvaAnimKey::COUNT;
  uint32_t   workInterludeStartCycle = 0;
  uint32_t   workInterludeEndMs = 0;
  uint8_t    workInterludeCursor = 0;
  uint64_t   lastWorkTokenTotal = 0;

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
  uint8_t  tapVoiceIdx = 0;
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

  uint32_t frame = 0;
  uint32_t fpsFrames = 0;
  int64_t  fpsWindowStartUs = esp_timer_get_time();
  float    curFps = 0.0f;
  float    lastHomeFps = 60.0f;
  uint32_t lastPushUs = 0;
  int64_t  nextFrameAt = esp_timer_get_time();

  auto applyCpuMhz = [&](uint32_t targetMhz) {
    if (targetMhz != curCpuMhz) {
      if (setCpuFrequencyMhz(targetMhz)) curCpuMhz = targetMhz;
    }
  };

  auto clipToScreen = [](const ui::Rect& r) -> ui::Rect {
    int16_t x0 = r.x < 0 ? 0 : r.x;
    int16_t y0 = r.y < 0 ? 0 : r.y;
    int16_t x1 = (r.x + r.w) > UI_W ? UI_W : (int16_t)(r.x + r.w);
    int16_t y1 = (r.y + r.h) > UI_H ? UI_H : (int16_t)(r.y + r.h);
    return { x0, y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0) };
  };

  auto rectsOverlap = [](const ui::Rect& a, const ui::Rect& b) -> bool {
    return a.w > 0 && a.h > 0 && b.w > 0 && b.h > 0 &&
           a.x < (b.x + b.w) && (a.x + a.w) > b.x &&
           a.y < (b.y + b.h) && (a.y + a.h) > b.y;
  };

  auto capturePressClean = [&](const ui::Rect& r) -> bool {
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
  };

  auto restorePressClean = [&](const ui::Rect& r) {
    if (!canvas || !pressCleanBuf || r.w <= 0 || r.h <= 0) return;
    uint16_t* fb = canvas->getFramebuffer();
    if (!fb) return;
    for (int16_t row = 0; row < r.h; row++) {
      memcpy(fb + (size_t)(r.y + row) * UI_W + r.x,
             pressCleanBuf + (size_t)row * r.w,
             (size_t)r.w * sizeof(uint16_t));
    }
  };

  auto cancelPress = [&]() {
    pressPhase = PressPhase::NONE;
    pressAlpha = 0;
    pressFadeFrom = 0;
    pressNeedsPush = false;
  };

  auto startPressIn = [&](const ui::Rect& rawRect, uint32_t ms) {
    ui::Rect r = clipToScreen(rawRect);
    if (r.w <= 0 || r.h <= 0) return;
    // 若上一块按下高亮还在回落，先恢复其干净区域并推屏，避免残影被新快照吃进底色。
    if (pressPhase == PressPhase::FADE_OUT && pressAlpha > 0) {
      restorePressClean(pressedRect);
      hwDisplayPushRect(pressedRect.x, pressedRect.y, pressedRect.w, pressedRect.h);
    }
    if (!capturePressClean(r)) {
      cancelPress();
      return;
    }
    pressedRect = r;
    pressPhase = PressPhase::FADE_IN;
    pressStartMs = ms;
    pressAlpha = 0;
    pressFadeFrom = 0;
    pressNeedsPush = false;
  };

  auto startPressOut = [&](uint32_t ms) {
    if (pressPhase != PressPhase::FADE_IN && pressPhase != PressPhase::HELD) return;
    if (pressPhase == PressPhase::FADE_IN) {
      float p = ease::outCubic(ease::progress(ms, pressStartMs, kPressInMs));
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
  };

  auto syncPressAfterDraw = [&](const ui::Rect& drawnRect) {
    if (!rectsOverlap(pressedRect, drawnRect)) return;
    if (pressPhase == PressPhase::NONE) {
      pressNeedsPush = false;
      return;
    }
    if (capturePressClean(pressedRect) && pressAlpha > 0) {
      ui::drawPressedOverlay(*canvas, pressedRect, 12, pressAlpha);
    }
    pressNeedsPush = false;
  };

  for (;;) {
    esp_task_wdt_reset();
    uint32_t nowMs = millis();
    app::pollSerialCommands(nav, needFull, fpsFrames, fpsWindowStartUs, nextFrameAt);

    const NovaSettings& cfg = settingsGet();
    BusSnapshot snap = hwBusSnapshot();
    netSetPowerState(snap.battery.usbPresent);
    uint8_t burnStep = (uint8_t)((nowMs / 30000u) % 25u);

    // Update shared NovaState hardware fields.
    novaStateWithLock([&](NovaState& s) {
      // curFps 才是当前页的真实帧率；lastHomeFps 是主屏残留，
      // 在别的页读 stat 会被它骗（曾把 40ms/帧 报成 60fps）。
      s.fps        = curFps;
      s.pushUs     = lastPushUs;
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
        needFull = true;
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
      needFull = true;
    }

    auto setChatToast = [&](const char* msg) {
      novaStateWithLock([&](NovaState& s) {
        novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), msg);
        s.boardToastStartMs = nowMs;
        s.boardGen++;
      });
    };

    auto confirmAndSendChatDraft = [&](const char* mode) {
      uint16_t did = 0;
      char dtext[NOVA_CHAT_TEXT_MAX + 1] = {};
      char targetId[48] = {};
      bool sent = false;
      bool tooLong = false;
      novaStateWithLock([&](NovaState& s) {
        if (!s.chatDraftActive) return;
        // 草稿在 ASR 阶段被截过就整条拒发：宁可让主人重说一句，也不把半句话送进会话。
        if (s.chatDraftTruncated) {
          tooLong = true;
          novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), "超过 100 字，请重说");
          s.boardToastStartMs = nowMs;
          s.boardGen++;
          return;
        }
        const BoardSession* target = novaBoardFind(s, s.boardTargetId);
        if (!target || target->state == BoardSessState::WAIT) {
          target = novaBoardDefaultTarget(s);
        }
        if (!target) {
          novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), "请先选可用会话");
          s.boardToastStartMs = nowMs;
          s.boardGen++;
          return;
        }
        did = s.chatDraftId;
        novaSafeUtf8Copy(dtext, sizeof(dtext), s.chatDraftText);
        novaSafeUtf8Copy(targetId, sizeof(targetId), target->id);
        novaSafeUtf8Copy(s.boardTargetId, sizeof(s.boardTargetId), target->id);
        if (dtext[0]) {
          s.chatWaitingReply = true;
          s.recErr[0] = '\0';
          if (s.recState == 5) s.recState = 0;
          s.chatDelivery.kind = ChatDelivKind::SENT;
          s.chatDelivery.id = did;
          s.chatDelivery.queuePos = 1;
          s.chatDelivery.secs = 0;
          s.chatDelivery.updatedMs = nowMs;
          novaSafeUtf8Copy(s.chatDelivery.targetId, sizeof(s.chatDelivery.targetId), target->id);
          novaSafeUtf8Copy(s.chatDelivery.targetName, sizeof(s.chatDelivery.targetName), target->name);
          s.chatDelivery.text[0] = '\0';
          s.boardExpandedId[0] = '\0';
          sent = true;
        }
        s.chatDraftActive = false;
        s.chatDraftText[0] = '\0';
        s.chatDraftTruncated = false;
        s.chatGen++;
        s.boardGen++;
      });
      if (tooLong) {
        playPetSfx(SfxKind::DENY, cfg.soundPct);
        novaStateRead(&st);
        needFull = true;
        return;
      }
      if (sent && dtext[0]) {
        netPublishChatSend(did, dtext, targetId, mode ? mode : "queue");
        playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      } else {
        playPetSfx(SfxKind::DENY, cfg.soundPct);
      }
      novaStateRead(&st);
      needFull = true;
    };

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
        needFull = true;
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
      ai.oneShotActive = clickAnimActive || oneShotActive;
      ai.oneShotEnded = nvaIsEnded();
      ai.loopCycles = nvaLoopCycles();

      const app::AodStepOut ao = pwr.stepAod(ai, lastInteractMs, needFull);
      if (ao.bookmarkAdvance) {
        pageHomeBookmarkAdvance(st, true);
        if (bgAutoKey != NvaAnimKey::IDLE) bgResumePending = true;
        s_rtcBgPoolCursor = bgPoolCursor;
      }
      if (ao.enterYawnNow) {
        clickAnimActive = false;
        oneShotActive = false;
        nvaSetState(NvaAnimKey::YAWN, true, true);
      }
      if (ao.applySleepPose) {
        nvaSetState(NvaAnimKey::SLEEP, false);
      }
      if (!pwr.prevAodActive && pwr.aodActive) {
        if (st.nTokenDays > 0) {
          lastWakeTokenTotal = st.tokenDays[st.nTokenDays - 1].tokens;
        }
      }
      if (ao.wokeFromAod) {
        oneShotKey = ao.wakeKey;
        oneShotActive = true;
        oneShotSafetyEndMs = nowMs + 11500u;
        nvaSetState(oneShotKey, true, true);
        pageHomeShowBubble((oneShotKey == NvaAnimKey::STRETCH) ? "睡饱伸个懒腰~" : "唔...醒啦主人!",
                           4500u, nowMs);
        bgResumePending = true;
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
      s.uiBusyPct = uiBusyPct;
      s.decBusyPct = decBusyPct;
      s.drawFps = drawFps;
      s.lastDrawMs = lastDrawMs;
      s.drawCount = drawCount;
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

    // Process discrete input events from task_bus.
    auto wakeScreen = [&]() {
      lastInteractMs = nowMs;
      if (pwr.screenOff) {
        hwDisplaySleep(false);
        pwr.screenOff = false;
        pwr.bright.invalidate();   // 面板重开后必须重刷一次
        needFull = true;
      }
      if (pwr.dimmedForNap) {
        pwr.dimmedForNap = false;
        pwr.bright.invalidate();
        needFull = true;
      }
    };

    auto makeSlidePillOpts = [&](UiPage fromP, UiPage toP, TransPillOpts* out) -> const TransPillOpts* {
      const int fromDot = uiPageRingIndex(fromP);
      const int toDot   = uiPageRingIndex(toP);
      if (fromDot < 0 || fromDot >= 6 || toDot < 0 || toDot >= 6 || fromDot == toDot) {
        return nullptr;
      }
      *out = { (int8_t)fromDot, (int8_t)toDot, 6,
               ui::burnOffsetX(st.burnInStep), ui::burnOffsetY(st.burnInStep) };
      return out;
    };

    auto playTransition = [&](TransKind kind, uint32_t ms,
                              const TransPillOpts* pills = nullptr) {
      uint16_t* from = nullptr;
      uint16_t* to   = nullptr;
      uint16_t* fb   = canvas ? canvas->getFramebuffer() : nullptr;
      if (pwr.screenOff || pwr.dimmedForNap || !canvas || !fb || !transBuffers(&from, &to)) {
        if (canvas && !pwr.screenOff && !pwr.dimmedForNap) {
          nav.draw(*canvas, st, cfg, frame, nowMs);
        }
        needFull = true;
        return;
      }
      const size_t fbBytes = (size_t)UI_W * UI_H * sizeof(uint16_t);
      memcpy(from, fb, fbBytes);
      cancelPress();
      applyCpuMhz(240);
      nav.draw(*canvas, st, cfg, frame, nowMs);
      memcpy(to, fb, fbBytes);
      const int64_t transT0Us = esp_timer_get_time();
      uiAnimating = true;
      transRun(*canvas, from, to, kind, ms, pills);
      uiAnimating = false;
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
      needFull = false;
      frame++;
      fpsFrames++;
    };

    // Handle approval arrival / dismissal transitions (placed after playTransition).
    if (st.apGen != lastApGen) {
      lastApGen = st.apGen;
      cancelPress();
      if (settingsGrab) {
        settingsGrab = false;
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
            needFull = true;
          }
        } else {
          needFull = true;
        }
      } else if (wasApprovalActive) {
        wasApprovalActive = false;
        playTransition(TransKind::POP_OUT, 170);
      } else {
        needFull = true;
      }
    }

    // Raise WiFi power mode during approval, mic recording/upload/chat, or active interaction.
    bool needLowLatencyNet = st.approvalActive || st.wifiApMode ||
                             chatBusy || ((nowMs - lastInteractMs) < 5000);
    netSetPowerSave(needLowLatencyNet ? NetPsMode::PERFORMANCE : NetPsMode::LOW_POWER);

    auto handleAction = [&](const UiAction& act, int slideDir = 0, int swipeOrigin = -1) {
      if (act.kind == UiAction::NONE) return;
      if (act.kind != UiAction::PET_TAP || act.value == 2) needFull = true;
      switch (act.kind) {
        case UiAction::GO_PAGE: {
          UiPage prevPage = (swipeOrigin >= 0) ? (UiPage)swipeOrigin : nav.currentPage();
          UiPage newPage  = (UiPage)act.value;
          nav.switchPage(newPage, nowMs);
          if (prevPage == UiPage::SETTINGS && newPage != UiPage::SETTINGS) {
            settingsGrab = false;
          }
          if (prevPage == UiPage::HOME && newPage != UiPage::HOME && st.dockExpanded) {
            novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
            st.dockExpanded = false;
          }
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          if (prevPage != UiPage::SETTINGS && newPage == UiPage::SETTINGS) {
            playTransition(TransKind::SHEET_UP, 220);
          } else if (prevPage == UiPage::SETTINGS && newPage != UiPage::SETTINGS) {
            playTransition(TransKind::SHEET_DOWN, 220);
          } else if (slideDir != 0) {
            TransPillOpts pillOpts;
            playTransition(slideDir > 0 ? TransKind::SLIDE_LEFT : TransKind::SLIDE_RIGHT,
                           kSlideTransMs, makeSlidePillOpts(prevPage, newPage, &pillOpts));
          }
          break;
        }
        case UiAction::TEST_SOUND:
          needFull = false;
          if (app::activeAudioPet() == 1) {
            sfxPlayClawdEvent("done", cfg.soundPct, st.hour, st.timeValid, cfg.quietHours);
          } else if (!sfxSpeakFile("/audio/tap0.adp", cfg.soundPct, st.hour, st.timeValid, cfg.quietHours)) {
            playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
          }
          break;
        case UiAction::SYNC_HOST:
          netPublishSync();
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          break;
        case UiAction::REPROVISION:
          settingsGrab = false;
          netRequestReprovision();
          nav.switchPage(UiPage::HOME, nowMs);
          playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
          break;
        case UiAction::CANCEL_PORTAL:
          netRequestCancelPortal();
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          break;
        case UiAction::PET_TAP:
          if (act.value == 0) {
            // 老固件 LittleFS 里只有 tap0-2，换了 assets 但没重刷文件系统时回退到旧三条。
            static constexpr const char* kLegacyTapVoices[3] = {
              "/audio/tap0.adp", "/audio/tap1.adp", "/audio/tap2.adp"
            };
            const NvaAnimKey tapKey =
                (act.extra >= 0 && act.extra < (int)NvaAnimKey::COUNT)
                    ? (NvaAnimKey)act.extra
                    : NvaAnimKey::CLICK;
            clickAnimKey = tapKey;
            clickAnimActive = true;
            oneShotActive = false;
            clickSafetyEndMs = nowMs + 13500u;
            if (!pwr.aodActive) nvaSetState(clickAnimKey, true, true);
            // 闸门跟着「实际音效长度」走：
            //   Clawd 的点击回应是 100~140ms 电子音 → 上一声播完就能再响，连点跟手；
            //   Nova 是 3~4.6 秒语音条 → 语音条播完才放行，也不再自己打断自己。
            // 老的写死 (nowMs - lastTapVoiceMs) >= 800u 是给语音条设的，
            // 套在 Clawd 上就变成 1~2 秒才出一声。
            if (!hwAudioBusy()) {
              lastTapVoiceMs = nowMs;
              if (app::activeAudioPet() == 1) {
                sfxPlayClawdReaction((uint8_t)tapKey, cfg.soundPct, st.hour, st.timeValid, cfg.quietHours);
              } else {
                // 每条语音条与气泡台词同源：<variant>_<0|1>.adp（aux 来自 page_homeTap）。
                const char* voiceBase = "click_wave";
                switch (tapKey) {
                  case NvaAnimKey::CLICK_HAPPY:  voiceBase = "click_happy";  break;
                  case NvaAnimKey::CLICK_SHY:    voiceBase = "click_shy";    break;
                  case NvaAnimKey::CLICK_GIGGLE: voiceBase = "click_giggle"; break;
                  case NvaAnimKey::CLICK_ANGRY:  voiceBase = "click_angry";  break;
                  case NvaAnimKey::WAKE_UP:      voiceBase = "wake";         break;
                  default: break;
                }
                char voicePath[40];
                snprintf(voicePath, sizeof(voicePath), "/audio/%s_%d.adp", voiceBase, act.aux & 1);
                bool spoke = sfxSpeakFile(voicePath, cfg.soundPct, st.hour, st.timeValid, cfg.quietHours);
                if (!spoke) {
                  spoke = sfxSpeakFile(kLegacyTapVoices[tapVoiceIdx % 3], cfg.soundPct,
                                       st.hour, st.timeValid, cfg.quietHours);
                }
                if (!spoke) playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
                tapVoiceIdx++;
              }
            }
          } else if (act.value == 1) {
            clickAnimActive = false;
            oneShotActive = false;
            if (!hwAudioBusy()) {   // 同上：按实际音效长度放行，别写死 800ms
              lastTapVoiceMs = nowMs;
              if (app::activeAudioPet() == 1) {
                sfxPlayPet(SfxKind::NAV_TICK, cfg.soundPct, 1);
              } else if (!sfxSpeakFile("/audio/run.adp", cfg.soundPct, st.hour, st.timeValid, cfg.quietHours)) {
                playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
              }
            }
          } else {
            playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          }
          break;
        case UiAction::APPROVE:
          netPublishDecision(st.apId, true, false);
          novaStateWithLock([](NovaState& s) { s.approvalActive = false; s.apGen++; });
          novaStateRead(&st);
          lastApGen = st.apGen;
          wasApprovalActive = false;
          oneShotKey = NvaAnimKey::SUCCESS;
          oneShotActive = true;
          oneShotSafetyEndMs = nowMs + 13500u;
          nvaSetState(oneShotKey, true, true);
          pageHomeSetDecision("已批准执行 · 继续运行", 0, nowMs);
          playPetSfx(SfxKind::ACCEPT, cfg.soundPct);
          playTransition(TransKind::POP_OUT, 170);
          break;
        case UiAction::DENY:
          netPublishDecision(st.apId, false, false);
          novaStateWithLock([](NovaState& s) { s.approvalActive = false; s.apGen++; });
          novaStateRead(&st);
          lastApGen = st.apGen;
          wasApprovalActive = false;
          oneShotKey = NvaAnimKey::ERROR;
          oneShotActive = true;
          oneShotSafetyEndMs = nowMs + 8500u;
          nvaSetState(oneShotKey, true, true);
          pageHomeSetDecision("已拒绝拦截 · 已回报宿主", 1, nowMs);
          playPetSfx(SfxKind::DENY, cfg.soundPct);
          playTransition(TransKind::POP_OUT, 170);
          break;
        case UiAction::TO_PC:
          netPublishDecision(st.apId, false, true);
          novaStateWithLock([](NovaState& s) { s.approvalActive = false; s.apGen++; });
          novaStateRead(&st);
          lastApGen = st.apGen;
          wasApprovalActive = false;
          oneShotKey = NvaAnimKey::THINKING;
          oneShotActive = true;
          oneShotSafetyEndMs = nowMs + 13500u;
          nvaSetState(oneShotKey, true, true);
          pageHomeSetDecision("已转交电脑端确认", 2, nowMs);
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          playTransition(TransKind::POP_OUT, 170);
          break;
        case UiAction::RANK_REDRAW:
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          playTransition(TransKind::FADE, 150);
          break;
        case UiAction::RESTORE_DEFAULTS:
          settingsRestoreDefaults();
          nav.applyTheme((ui::UiTheme)settingsGet().uiTheme, nowMs);
          {
            char nextRoot[64];
            app::resolveActivePetRoot(settingsGet().petKind, nextRoot, sizeof(nextRoot));
            nvaSwitchRoot(nextRoot);
            clickAnimActive = false;
            oneShotActive = false;
            workInterludeActive = false;
          }
          if (st.dockExpanded) {
            novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
            st.dockExpanded = false;
          }
          pwr.bright.invalidate();
          netPublishPrefs();
          needFull = true;
          playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
          break;
        case UiAction::SETTINGS_REDRAW:
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          if (act.value == 0 || act.value == 1) {
            playTransition(TransKind::FADE, 150);
          } else {
            needFull = false;
            needSettingsList = true;
          }
          break;
        case UiAction::TOKENS_REDRAW:
          needFull = false;
          needTokensHud = true;
          needTokensSettle = true;
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          break;
        case UiAction::DOCK_TOGGLE:
          novaStateWithLock([](NovaState& s) { s.dockExpanded = !s.dockExpanded; });
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          needFull = true;
          break;
        case UiAction::CHAT_REC_TOGGLE:
          if (st.recState == 2) {
            needFull = false;
          } else if (st.recState == 1) {
            hwAudioRecStop();
          } else {
            uint8_t g = st.recGainDb ? st.recGainDb : 24;
            if (hwAudioRecStart(g)) {
              const HwRecSnapshot startedRec = hwAudioRecSnapshot();
              novaStateWithLock([&](NovaState& s) {
                s.recState = 1;
                s.recClipId = startedRec.clipId;
                s.recWaitStartMs = 0;
                s.recLevel = 0;
                s.recDurMs = 0;
                s.recErr[0] = '\0';
                s.chatDraftActive = false;
                s.chatDraftText[0] = '\0';
                s.chatDraftTruncated = false;
                s.recGen++;
                s.chatGen++;
              });
              novaStateRead(&st);
            }
          }
          break;
        case UiAction::CHAT_GAIN_CYCLE:
          if (st.recState != 1) {
            static constexpr uint8_t kGains[5] = { 18, 24, 30, 36, 42 };
            uint8_t cur = st.recGainDb ? st.recGainDb : 24;
            uint8_t next = 24;
            for (int i = 0; i < 5; i++) {
              if (kGains[i] == cur) { next = kGains[(i + 1) % 5]; break; }
            }
            novaStateWithLock([&](NovaState& s) {
              s.recGainDb = next;
              s.recGen++;
            });
            hwBusRequestMicGain(next);
            playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
          }
          break;
        case UiAction::CHAT_DRAFT_CANCEL:
          novaStateWithLock([](NovaState& s) {
            s.chatDraftActive = false;
            s.chatDraftText[0] = '\0';
            s.chatDraftTruncated = false;
            s.chatGen++;
            s.boardGen++;
          });
          novaStateRead(&st);
          playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
          needFull = true;
          break;
        case UiAction::CHAT_DRAFT_SEND:
          confirmAndSendChatDraft("queue");
          break;
        case UiAction::CHAT_DRAFT_SEND_MODE:
          confirmAndSendChatDraft(act.value == 1 ? "steer" : "queue");
          break;
        case UiAction::CHAT_DRAFT_CYCLE_TARGET:
          novaStateWithLock([](NovaState& s) {
            const BoardSession* next = novaBoardCycleTarget(s, s.boardTargetId);
            if (next) {
              novaSafeUtf8Copy(s.boardTargetId, sizeof(s.boardTargetId), next->id);
              s.boardGen++;
            }
          });
          novaStateRead(&st);
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          needFull = true;
          break;
        case UiAction::CHAT_SELECT_SESS: {
          bool waitClicked = false;
          novaStateWithLock([&](NovaState& s) {
            if (act.value < 0 || act.value >= (int)s.nBoardSessions || act.value >= MAX_BOARD_SESSIONS) {
              return;
            }
            const BoardSession& bs = s.boardSessions[act.value];
            if (bs.state == BoardSessState::WAIT) {
              waitClicked = true;
              novaSafeUtf8Copy(s.boardExpandedId, sizeof(s.boardExpandedId), bs.id);
              s.boardGen++;
              return;
            }
            if (strcmp(s.boardTargetId, bs.id) == 0 && strcmp(s.boardExpandedId, bs.id) == 0) {
              s.boardTargetId[0] = '\0';
              s.boardExpandedId[0] = '\0';
            } else {
              novaSafeUtf8Copy(s.boardTargetId, sizeof(s.boardTargetId), bs.id);
              novaSafeUtf8Copy(s.boardExpandedId, sizeof(s.boardExpandedId), bs.id);
              s.chatDelivery.kind = ChatDelivKind::NONE;
            }
            s.boardGen++;
          });
          if (waitClicked && !st.approvalActive) {
            setChatToast("请回电脑端确认此审批");
          }
          novaStateRead(&st);
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          needFull = true;
          break;
        }
        case UiAction::CHAT_DELIVERY_DISMISS:
          novaStateWithLock([](NovaState& s) {
            s.chatDelivery.kind = ChatDelivKind::NONE;
            s.boardGen++;
          });
          novaStateRead(&st);
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          needFull = true;
          break;
        case UiAction::CHAT_REPLAY_LAST:
          needFull = false;
          if (act.value == 0 && st.chatDelivery.kind == ChatDelivKind::REPLY && st.chatDelivery.text[0]) {
            netPublishChatTts(st.chatDelivery.text);
            setChatToast("播报中...");
            playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
            needFull = true;
          } else if (st.lastSayText[0]) {
            netPublishChatTts(st.lastSayText);
            setChatToast("播报中...");
            playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
            needFull = true;
          }
          break;
        case UiAction::CHAT_OPEN_APPROVAL:
          if (!st.approvalActive) {
            setChatToast("等待审批同步中...");
            needFull = true;
          }
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          break;
        case UiAction::CHAT_QUICK_SEND:
          break;
        default:
          if (settingsApplyAction(act.kind, act.value)) {
            switch (act.kind) {
              case UiAction::SET_SOUND:
                needFull = false;
                needSettingsList = true;
                netPublishPrefs();
                if (settingsGet().soundPct > 0) {
                  playPetSfx(SfxKind::SETTING_OK, settingsGet().soundPct);
                }
                break;
              case UiAction::SET_TTS:
              case UiAction::SET_QUIET:
              case UiAction::SET_CHOREO:
                needFull = false;
                needSettingsList = true;
                netPublishPrefs();
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              case UiAction::SET_BRIGHT:
                needFull = false;
                needSettingsList = true;
                pwr.bright.invalidate();   // 交给统一亮度逻辑落地
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              case UiAction::SET_THEME:
                // 换主题等于整屏换绘制，必须走整屏重绘并触发所有页面的主题钩子（清空旧缓存/旧动画覆盖）。
                nav.applyTheme((ui::UiTheme)settingsGet().uiTheme, nowMs);
                if (st.dockExpanded) {
                  novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
                  st.dockExpanded = false;
                }
                needFull = true;
                pwr.bright.invalidate();
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              case UiAction::SET_PET: {
                char nextRoot[64];
                bool missingClawd = false;
                app::resolveActivePetRoot(settingsGet().petKind, nextRoot, sizeof(nextRoot), &missingClawd);
                nvaSwitchRoot(nextRoot);
                clickAnimActive = false;
                oneShotActive = false;
                workInterludeActive = false;
                netPublishPrefs();
                needFull = true;
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                if (missingClawd) {
                  pageHomeShowBubble("请先插含 /pets/clawd 的 TF 卡", 5500u, nowMs);
                }
                break;
              }
              case UiAction::SET_AOD_MODE:
              case UiAction::SET_AOD_NIGHT:
                pwr.bright.invalidate();
                needFull = true;
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              case UiAction::SET_MIC_GAIN:
                needFull = false;
                needSettingsList = true;
                novaStateWithLock([](NovaState& s) {
                  s.recGainDb = settingsGet().micGainDb;
                  s.recGen++;
                });
                hwBusRequestMicGain(settingsGet().micGainDb);
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
              default:
                playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
                break;
            }
          }
          break;
      }
    };

    // 串口注入的点击：复用 handleAction，与真实触屏同一条路径。
    if (app::g_pendingInteract) {
      app::g_pendingInteract = false;
      lastInteractMs = nowMs;   // 串口调试不该被 AOD 打断
    }

    if (app::g_pendingTap) {
      const int16_t tx = app::g_pendingTapX;
      const int16_t ty = app::g_pendingTapY;
      app::g_pendingTap = false;
      // 注入的点击也算一次交互：不刷新的话退出 AOD 后下一轮就立刻又判进去，
      // 串口调页面时屏幕会一直停在表盘上。
      lastInteractMs = nowMs;
      if (pwr.aodActive || pwr.aodFade == app::AodFade::ENTER_DIM) {
        pwr.beginAodExit(nowMs, cfg, true, false, needFull);
      } else {
        UiAction act = nav.onTap(tx, ty, st, cfg);
        if (act.kind != UiAction::NONE) {
          handleAction(act);
        } else {
          needFull = true;  // 至少重绘一次，方便截图对比
        }
      }
    }

    if (app::g_pendingTransPage >= 0) {
      const UiPage targetP = (UiPage)app::g_pendingTransPage;
      const int slideDir = (int)app::g_pendingTransDir;
      app::g_pendingTransPage = -1;
      app::g_pendingTransDir = 0;
      lastInteractMs = nowMs;
      if (pwr.aodActive || pwr.aodFade == app::AodFade::ENTER_DIM) {
        pwr.beginAodExit(nowMs, cfg, true, true, needFull);
      }
      wakeScreen();
      handleAction(UiAction{ UiAction::GO_PAGE, (int)targetP }, slideDir);
    }

    auto pollNextInput = [&](InputEvent* out) -> bool {
      if (hwBusPollInput(out)) return true;
      diag::InjTouchEvent inj{};
      if (app::g_gestureInj.poll(nowMs, &inj)) {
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
    };

    InputEvent ev;
    while (pollNextInput(&ev)) {
      if (ev.type == InputEvtType::TOUCH_DOWN) {
        if (pwr.screenOff) {
          wakeScreen();
          tpActive = false;
          continue;
        }
        // 手指按下就预热功放：NS4150B 上电到出声约 150ms，这一下把建立时间
        // 藏进「按下→抬起」的间隙里，松手时音效才能零延迟出第一声。
        hwAudioPaPrime();
        if (pwr.aodActive || pwr.aodFade == app::AodFade::ENTER_DIM) {
          pwr.beginAodExit(nowMs, cfg, true, false, needFull);
          pwr.swallowTap = true;
        }
        wakeScreen();
        tpActive = true;
        tpDraggedV = false;
        settingsGrab = false;
        tpStartX = ev.x;
        tpStartY = ev.y;
        tpLastY  = ev.y;
        if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
          pageRankTouchDown(ev.y, ev.tsMs);
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
          settingsGrab = pageSettingsTouchDown(ev.x, ev.y, ev.tsMs);
          if (settingsGrab) needSettingsList = true;
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::CHAT &&
            !pwr.swallowTap && pageChatIsHoldBtn(ev.x, ev.y, st)) {
          cancelPress();
          if (pageChatCanStartHold(st)) {
            uint8_t g = settingsGet().micGainDb ? settingsGet().micGainDb : 24;
            if (hwAudioRecStart(g)) {
              chatHoldActive = true;
              const HwRecSnapshot startedRec = hwAudioRecSnapshot();
              novaStateWithLock([&](NovaState& s) {
                s.recState = 1;
                s.recClipId = startedRec.clipId;
                s.recWaitStartMs = 0;
                s.recLevel = 0;
                s.recDurMs = 0;
                s.recGainDb = g;
                s.recErr[0] = '\0';
                s.boardHoldCancel = false;
                s.chatDraftActive = false;
                s.chatDraftText[0] = '\0';
                s.chatDraftTruncated = false;
                s.recGen++;
                s.chatGen++;
              });
              novaStateRead(&st);
              needFull = true;
            }
          }
          continue;
        }
        ui::Rect hitRect{ 0, 0, 0, 0 };
        if (!pwr.swallowTap && !pwr.dimmedForNap && canvas &&
            nav.pressedRect(ev.x, ev.y, st, cfg, &hitRect)) {
          startPressIn(hitRect, nowMs);
        } else if (pressPhase == PressPhase::FADE_IN || pressPhase == PressPhase::HELD) {
          cancelPress();
        }
      } else if (ev.type == InputEvtType::TOUCH_MOVE && tpActive) {
        wakeScreen();
        if (chatHoldActive) {
          const bool wantCancel = (tpStartY - ev.y) > 55;
          if (wantCancel != st.boardHoldCancel) {
            novaStateWithLock([&](NovaState& s) { s.boardHoldCancel = wantCancel; });
            st.boardHoldCancel = wantCancel;
            needFull = true;
          }
          tpLastY = ev.y;
          continue;
        }
        int16_t adx = ev.x > tpStartX ? (ev.x - tpStartX) : (tpStartX - ev.x);
        int16_t ady = ev.y > tpStartY ? (ev.y - tpStartY) : (tpStartY - ev.y);
        if ((pressPhase == PressPhase::FADE_IN || pressPhase == PressPhase::HELD) &&
            (adx >= 12 || ady >= 12)) {
          startPressOut(nowMs);
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
          if (!tpDraggedV && ady >= 12 && ady > adx) {
            tpDraggedV = true;
          }
          if (tpDraggedV) {
            if (pageRankTouchMove(ev.y, ev.tsMs, st.nRows)) {
              needRankList = true;
            }
          }
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
          if (settingsGrab) {
            if (pageSettingsTouchMove(ev.x, ev.y, ev.tsMs)) needSettingsList = true;
          } else {
            if (!tpDraggedV && ady >= 8 && ady > adx) {
              tpDraggedV = true;
              if (pressPhase != PressPhase::NONE) {
                cancelPress();
                needSettingsList = true;
              }
            }
            if (tpDraggedV && pageSettingsScrollTouchMove(ev.y, ev.tsMs)) needSettingsList = true;
          }
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::CHAT &&
            tpStartY >= 90 && tpStartY < (st.chatDraftActive ? 200 : 332)) {
          if (!tpDraggedV && ady >= 10 && ady > adx) {
            tpDraggedV = true;
            cancelPress();
          }
          if (tpDraggedV && pageChatScrollTouchMove(ev.y, ev.tsMs, st)) {
            needFull = true;
          }
        }
        tpLastY = ev.y;
      } else if (ev.type == InputEvtType::TOUCH_UP && tpActive) {
        tpActive = false;
        wakeScreen();
        if (pwr.swallowTap) {
          pwr.swallowTap = false;
          cancelPress();
          continue;
        }
        if (chatHoldActive) {
          chatHoldActive = false;
          const HwRecSnapshot curRec = hwAudioRecSnapshot();
          const bool cancelled = st.boardHoldCancel;
          novaStateWithLock([](NovaState& s) { s.boardHoldCancel = false; });
          if (curRec.recording) {
            if (cancelled) {
              hwAudioRecCancel();
              novaStateWithLock([&](NovaState& s) {
                s.recState = 0;
                novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), "已取消");
                s.boardToastStartMs = nowMs;
                s.recGen++;
                s.boardGen++;
              });
            } else if (curRec.durMs < 350u) {
              hwAudioRecCancel();
              novaStateWithLock([&](NovaState& s) {
                s.recState = 0;
                novaSafeUtf8Copy(s.boardToast, sizeof(s.boardToast), "说得太短了");
                s.boardToastStartMs = nowMs;
                s.recGen++;
                s.boardGen++;
              });
              playPetSfx(SfxKind::DENY, cfg.soundPct);
            } else {
              hwAudioRecStop();
            }
          }
          novaStateRead(&st);
          needFull = true;
          continue;
        }
        if (settingsGrab) {
          cancelPress();
          settingsGrab = false;
          if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
            UiAction up = pageSettingsTouchUp(ev.tsMs);
            if (up.kind != UiAction::NONE) handleAction(up);
          } else {
            pageSettingsCancelDrag();
          }
          needSettingsList = true;
          continue;
        }
        if (tpDraggedV) {
          tpDraggedV = false;
          if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
            cancelPress();
            pageSettingsScrollTouchUp(ev.tsMs);
            if (!pageSettingsIsAnimating()) {
              needSettingsList = true;
            }
          } else {
            startPressOut(nowMs);
          }
          if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
            pageRankTouchUp(ev.tsMs, st.nRows);
            if (!pageRankIsFlinging()) {
              needFull = true;
            }
          }
          if (!st.approvalActive && nav.currentPage() == UiPage::CHAT) {
            pageChatScrollTouchUp(ev.tsMs, st);
            if (!pageChatIsFlinging()) {
              needFull = true;
            }
          }
          continue;
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
          pageRankTouchUp(ev.tsMs, st.nRows);
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
          pageSettingsScrollCancel();
        }
        if (!st.approvalActive && nav.currentPage() == UiPage::CHAT) {
          pageChatScrollCancel();
        }
        int16_t dx = ev.x - tpStartX;
        int16_t dy = ev.y - tpStartY;
        int16_t adx = dx < 0 ? -dx : dx;
        int16_t ady = dy < 0 ? -dy : dy;
        UiPage prevPage = nav.currentPage();
        const bool blockSwipe = st.approvalActive ||
                                (prevPage == UiPage::CHAT && st.recState == 1);
        UiAction act = blockSwipe ? UiAction{} : nav.onSwipe(dx, dy);
        if (act.kind != UiAction::NONE) {
          int slideDir = (prevPage == UiPage::SETTINGS && dy >= 60 && dy > adx)
                           ? 0
                           : (dx < 0 ? 1 : -1);
          handleAction(act, slideDir, (int)prevPage);
          if (needFull) cancelPress();
        } else if (!(prevPage == UiPage::SETTINGS && (adx >= 16 || ady >= 16))) {
          act = nav.onTap(ev.x, ev.y, st, cfg);
          handleAction(act);
          if (needFull || (nav.currentPage() == UiPage::SETTINGS && pageSettingsIsScrolling())) {
            cancelPress();
          } else {
            startPressOut(nowMs);
          }
        } else {
          startPressOut(nowMs);
        }
      } else if (ev.type == InputEvtType::KEY1_DOWN) {
        hwAudioPaPrime();
        if (pwr.aodActive || pwr.aodFade == app::AodFade::ENTER_DIM) {
          pwr.beginAodExit(nowMs, cfg, true, false, needFull);
        }
        wakeScreen();
        key1DownAt = nowMs;
        key1LongFired = false;
      } else if (ev.type == InputEvtType::KEY1_UP) {
        if (!key1LongFired && key1DownAt != 0) {
          UiPage prev = nav.currentPage();
          nav.goHome(cfg.homePage, nowMs);
          UiPage next = nav.currentPage();
          if (prev == UiPage::SETTINGS && next != UiPage::SETTINGS) {
            settingsGrab = false;
          }
          if (prev == UiPage::HOME && next != UiPage::HOME && st.dockExpanded) {
            novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
            st.dockExpanded = false;
          }
          playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
          if (next != prev) {
            TransKind kind = (uiPageRingIndex(next) > uiPageRingIndex(prev))
                               ? TransKind::SLIDE_LEFT
                               : TransKind::SLIDE_RIGHT;
            TransPillOpts pillOpts;
            playTransition(kind, kSlideTransMs, makeSlidePillOpts(prev, next, &pillOpts));
          }
        }
        key1DownAt = 0;
      } else if (ev.type == InputEvtType::AXP_SHORT) {
        if (pwr.aodActive || pwr.aodFade == app::AodFade::ENTER_DIM) {
          pwr.beginAodExit(nowMs, cfg, true, false, needFull);
        } else if (pwr.screenOff) {
          wakeScreen();
        } else {
          hwDisplaySleep(true);
          pwr.screenOff = true;
          pwr.aodFade = app::AodFade::NONE;
        }
      }
    }

    if (snap.key1Down && key1DownAt != 0 && !key1LongFired && (nowMs - key1DownAt >= KEY1_LONG_MS)) {
      key1LongFired = true;
      if (nav.currentPage() != UiPage::SETTINGS) {
        const UiPage prev = nav.currentPage();
        nav.switchPage(UiPage::SETTINGS, nowMs);
        if (prev == UiPage::HOME && st.dockExpanded) {
          novaStateWithLock([](NovaState& s) { s.dockExpanded = false; });
          st.dockExpanded = false;
        }
        playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
        playTransition(TransKind::SHEET_UP, 220);
      } else {
        playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
      }
    }

    pwr.stepBacklightAndSleep(nowMs, cfg, st, snap.battery.usbPresent, snap.faceDown,
                              lastInteractMs, needFull);

    // Detect task completion to celebrate cleanly or show error expression.
    if (lastRunCount > 0 && st.run == 0 && !st.approvalActive && !pwr.aodActive) {
      if (st.turnError) {
        oneShotKey = NvaAnimKey::ERROR;
        oneShotSafetyEndMs = nowMs + 8500u;
      } else {
        oneShotKey = NvaAnimKey::SUCCESS;
        oneShotSafetyEndMs = nowMs + 13500u;
      }
      oneShotActive = true;
      nvaSetState(oneShotKey, true, true);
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
      needFull          = true;
    }
    if (!pwr.aodActive && !pwr.screenOff && !pwr.dimmedForNap && !st.approvalActive &&
        nav.currentPage() == UiPage::CHAT && st.recState != 1 && !st.chatDraftActive) {
      bool hasRunning = (st.chatDelivery.kind == ChatDelivKind::RUN);
      for (uint8_t i = 0; !hasRunning && i < st.nBoardSessions && i < MAX_BOARD_SESSIONS; i++) {
        if (st.boardSessions[i].state == BoardSessState::RUN) hasRunning = true;
      }
      if (hasRunning && (uint32_t)(nowMs - lastChatSecDrawMs) >= 1000u) {
        lastChatSecDrawMs = nowMs;
        needFull = true;
      }
    }
    if (st.approvalActive && !pwr.screenOff && !pwr.dimmedForNap) {
      if (st.second != lastSecond) {
        lastSecond = st.second;
        needFull = true;
      }
      uint32_t apElapsed = (nowMs >= st.apArrivedMs) ? (nowMs - st.apArrivedMs) : 0;
      uint32_t apTtl = st.apTtlMs ? st.apTtlMs : 15000u;
      uint32_t apRem = (apElapsed >= apTtl) ? 0 : (apTtl - apElapsed);
      // Sample 4 phases of the 2Hz breathing border cleanly without AA border accumulation.
      if (apRem <= 3000u && (nowMs - lastUrgentBreathMs) >= 125u) {
        lastUrgentBreathMs = nowMs;
        needFull = true;
      }
    }
    if (st.dockExpanded && st.turnError && st.errMsg[0] && !pwr.screenOff) {
      needFull = true;  // 浮层期间锁全量重绘，压住宠物动画
    }
    if (!st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
      if (pageSettingsTick(nowMs)) {
        needSettingsList = true;
      }
      bool curSettingsAnim = pageSettingsIsAnimating();
      if (wasSettingsAnim && !curSettingsAnim) {
        needSettingsList = true;
      }
      wasSettingsAnim = curSettingsAnim;
    } else {
      if (pageSettingsIsAnimating()) pageSettingsTick(nowMs);
      wasSettingsAnim = false;
    }
    if (pageQuotaTick(nowMs) && nav.currentPage() == UiPage::QUOTA) {
      needFull = true;
    }

    // Drive all 24 Nova animation states cleanly: let current cycle drain before YAWN -> AOD,
    // keep choreo/pool bookmarks across AOD & sleep, and interleave work interludes during long runs.
    int demoIdx = pageHomeDemoOverride();
    const uint64_t todayTokens =
        (st.nTokenDays > 0) ? st.tokenDays[st.nTokenDays - 1].tokens : 0ULL;
    const bool drainHold = (!pwr.aodActive && pwr.retireRes.phase == aod::RetirePhase::DRAINING);
    const bool idleResting = (!pwr.aodActive && !st.approvalActive && st.wait == 0 &&
                              st.run == 0 && demoIdx < 0 &&
                              !clickAnimActive && !oneShotActive &&
                              (pwr.retireRes.phase == aod::RetirePhase::YAWN ||
                               pwr.retireRes.phase == aod::RetirePhase::SLEEPING));
    if (st.run == 0) {
      lastWorkSwitchMs = 0;
      toolFreshUntilMs = 0;
      lastSeenTool[0] = '\0';
      lastWorkStateGen = st.stateGen;
      workInterludeActive = false;
      nextInterludeMs = 0;
    } else {
      if (nextInterludeMs == 0) {
        nextInterludeMs = nowMs + 35000u;
        lastWorkTokenTotal = todayTokens;
      }
      if (st.stateGen != lastWorkStateGen || strcmp(st.lastTool, lastSeenTool) != 0) {
        lastWorkStateGen = st.stateGen;
        snprintf(lastSeenTool, sizeof(lastSeenTool), "%s", st.lastTool);
        const bool wrappingResult =
            (strncmp(st.msg, "整理 ", 7) == 0 || strcmp(st.msg, "思考中...") == 0);
        if (wrappingResult) toolFreshUntilMs = nowMs + 2500u;
        else if (st.lastTool[0]) toolFreshUntilMs = nowMs + 12000u;
        else toolFreshUntilMs = 0;
      }
      if (!pwr.aodActive && !st.approvalActive && st.wait == 0 && demoIdx < 0 &&
          !clickAnimActive && !oneShotActive && !drainHold) {
        if (workInterludeActive) {
          const bool cycleDone = (nvaActiveState() == workInterludeKey &&
                                  nvaLoopCycles() > workInterludeStartCycle);
          const bool timeUp = (int32_t)(nowMs - workInterludeEndMs) >= 0;
          if (cycleDone || timeUp) {
            workInterludeActive = false;
            lastInterludeKey = workInterludeKey;
            nextInterludeMs = nowMs + 42000u;
          }
        } else if (!pageHomeIsWalking() && (int32_t)(nowMs - nextInterludeMs) >= 0) {
          const char* bubbleTxt = nullptr;
          workInterludeKey = pickWorkInterlude(st, workInterludeCursor, lastInterludeKey,
                                               lastWorkTokenTotal, todayTokens,
                                               app::activeAudioPet(), &bubbleTxt);
          workInterludeActive = true;
          workInterludeStartCycle = nvaLoopCycles();
          workInterludeEndMs = nowMs + 10500u;
          if (bubbleTxt) pageHomeShowBubble(bubbleTxt, 4000u, nowMs);
        }
      } else if (pwr.aodActive || st.approvalActive || st.wait > 0 || clickAnimActive || oneShotActive) {
        workInterludeActive = false;
      }
    }

    uint8_t contMove = 0;
    if (demoIdx == (int)NvaAnimKey::CRAB_WALK) contMove = 1;
    else if (demoIdx == (int)NvaAnimKey::HAPPY_RUN) contMove = 2;
    else if (st.run > 0 && workInterludeActive) {
      if (workInterludeKey == NvaAnimKey::CRAB_WALK) contMove = 1;
      else if (workInterludeKey == NvaAnimKey::HAPPY_RUN) contMove = 2;
    }
    pageHomeSetContinuousMove(contMove);
    pageHomeSetDrainHold(drainHold);
    if (!pwr.aodActive && !pwr.screenOff && !pwr.dimmedForNap) {
      pageHomeTick(st, cfg, frame, idleResting);
    }
    int choreoAnim = pageHomeChoreoAnim();
    // 先处理点击/一次性动画的到期与工作态工具防抖，再交由纯逻辑仲裁器统一裁定。
    if (!pwr.aodActive && !st.approvalActive && st.wait == 0 &&
        !(demoIdx >= 0 && demoIdx < (int)NvaAnimKey::COUNT)) {
      if (clickAnimActive &&
          ((nvaActiveState() == clickAnimKey && nvaIsEnded()) ||
           (int32_t)(nowMs - clickSafetyEndMs) >= 0)) {
        clickAnimActive = false;
      }
      if (!clickAnimActive && oneShotActive &&
          ((nvaActiveState() == oneShotKey && nvaIsEnded()) ||
           (int32_t)(nowMs - oneShotSafetyEndMs) >= 0)) {
        oneShotActive = false;
      }
      if (!clickAnimActive && !oneShotActive && st.run > 0 && !workInterludeActive) {
        const char* activeTool = ((int32_t)(toolFreshUntilMs - nowMs) > 0) ? st.lastTool : "";
        NvaAnimKey wantWork = pageHomeWorkAnimForTool(activeTool);
        if (lastWorkSwitchMs == 0 || wantWork == heldWorkKey ||
            (heldWorkKey == NvaAnimKey::THINKING && wantWork != NvaAnimKey::THINKING) ||
            (uint32_t)(nowMs - lastWorkSwitchMs) >= 2500u) {
          if (wantWork != heldWorkKey || lastWorkSwitchMs == 0) {
            heldWorkKey = wantWork;
            lastWorkSwitchMs = nowMs;
          }
        }
      }
    }

    anim_arbiter::ArbiterInput ai{};
    ai.aodActive           = pwr.aodActive;
    ai.approvalActive      = st.approvalActive;
    ai.waitCount           = st.wait;
    ai.runCount            = st.run;
    ai.demoIdx             = demoIdx;
    ai.clickAnimActive     = clickAnimActive;
    ai.clickAnimKey        = clickAnimKey;
    ai.oneShotActive       = oneShotActive;
    ai.oneShotKey          = oneShotKey;
    ai.workInterludeActive = workInterludeActive;
    ai.workInterludeKey    = workInterludeKey;
    ai.heldWorkKey         = heldWorkKey;
    ai.isWalking           = pageHomeIsWalking();
    ai.isRunning           = pageHomeIsRunning();
    ai.retireYawn          = (pwr.retireRes.phase == aod::RetirePhase::YAWN);
    ai.retireSleep         = (pwr.retireRes.phase == aod::RetirePhase::SLEEPING);
    ai.choreoAnim          = choreoAnim;
    ai.bgAutoKey           = bgAutoKey;

    const anim_arbiter::ArbiterDecision animDec = anim_arbiter::decidePetAnim(ai);
    const uint8_t lastAnimReason = (uint8_t)animDec.reason;
    if (animDec.clearClick) clickAnimActive = false;
    if (animDec.clearOneShot) oneShotActive = false;

    const bool inBgPool = animDec.enteredBgPool;
    if (inBgPool) {
      uint32_t cyc = nvaLoopCycles();
      if (!wasInBgPool) {
        bgAutoKey = NvaAnimKey::IDLE;
        if (bgResumePending) {
          bgNextSwitchCycle = cyc;
          bgResumePending = false;
        } else {
          bgNextSwitchCycle = cyc + 1;
        }
      } else if (!drainHold && cyc >= bgNextSwitchCycle) {
        if (bgAutoKey == NvaAnimKey::IDLE) {
          NvaAnimKey pool[8];
          uint8_t nPool = 0;
          const bool quotaWorry = hasQuotaWorry(st);
          pool[nPool++] = NvaAnimKey::HUM;
          pool[nPool++] = NvaAnimKey::BUBBLE;
          pool[nPool++] = NvaAnimKey::STRETCH;
          pool[nPool++] = quotaWorry ? NvaAnimKey::QUOTA_WORRY : NvaAnimKey::QUOTA;
          if (todayTokens >= 1000000ULL ||
              (lastWakeTokenTotal > 0 && todayTokens > lastWakeTokenTotal)) {
            pool[nPool++] = NvaAnimKey::EAT_TOKEN;
          }
          if (st.sess > 0) {
            pool[nPool++] = NvaAnimKey::THINKING;
          }
          bgPoolCursor = (uint8_t)((bgPoolCursor + 1) % nPool);
          if (nPool > 1 && pool[bgPoolCursor] == bgLastNonIdle) {
            bgPoolCursor = (uint8_t)((bgPoolCursor + 1) % nPool);
          }
          NvaAnimKey next = pool[bgPoolCursor];
          bgAutoKey = next;
          bgLastNonIdle = next;
          s_rtcBgPoolCursor = bgPoolCursor;
          if (next == NvaAnimKey::EAT_TOKEN) lastWakeTokenTotal = todayTokens;
          bgNextSwitchCycle = cyc + 1;  // play 1 full ~10s cycle before switching back
        } else {
          bgAutoKey = NvaAnimKey::IDLE;
          bgNextSwitchCycle = cyc + 1;  // 1 cycle (~10s) breath before next pool action
        }
      }
      nvaSetState(bgAutoKey, false);
    } else if (animDec.apply) {
      nvaSetState(animDec.key, animDec.once);
    }
    wasInBgPool = inBgPool;
    // 屏幕不亮就不解码；AOD 期间插电走 5fps、电池>20% 走 2fps 局部呼吸，熄屏/低电冻结省电。
    const bool aodAnimate =
        pwr.aodActive && nvaAvailable() &&
        (snap.battery.usbPresent || st.battPct > 20u || (uint32_t)(nowMs - pwr.aodEnterMs) < 900u);
    const bool animNeeded = !pwr.screenOff && (!pwr.aodActive || aodAnimate);
    if (animNeeded) {
      nvaTick(nowMs);
    }
    {
      const uint32_t decTotal = nvaDecodeBusyUs();
      decBusyUs += decTotal - lastDecBusyUs;
      lastDecBusyUs = decTotal;
    }

    if (!st.approvalActive && nav.currentPage() == UiPage::RANK) {
      if (pageRankTick(nowMs)) {
        needRankList = true;
      }
      bool curFlinging = pageRankIsFlinging();
      if (wasRankFlinging && !curFlinging) {
        needFull = true;
      }
      wasRankFlinging = curFlinging;
    } else {
      if (pageRankIsFlinging()) pageRankTick(nowMs);
      wasRankFlinging = false;
    }

    if (!st.approvalActive && nav.currentPage() == UiPage::CHAT) {
      if (pageChatTick(nowMs, st)) {
        needFull = true;
      }
    } else if (pageChatIsFlinging()) {
      pageChatScrollCancel();
    }

    if (pwr.screenOff || pwr.dimmedForNap || pwr.aodActive) {
      cancelPress();
    } else if (pressPhase == PressPhase::FADE_IN) {
      float p = ease::outCubic(ease::progress(nowMs, pressStartMs, kPressInMs));
      uint8_t nextA = (uint8_t)lroundf((float)kPressMaxAlpha * p);
      if (nextA != pressAlpha) {
        pressAlpha = nextA;
        pressNeedsPush = true;
      }
      if ((uint32_t)(nowMs - pressStartMs) >= kPressInMs) {
        pressAlpha = kPressMaxAlpha;
        pressPhase = PressPhase::HELD;
      }
    } else if (pressPhase == PressPhase::FADE_OUT) {
      float p = ease::outCubic(ease::progress(nowMs, pressStartMs, kPressOutMs));
      uint8_t nextA = (uint8_t)lroundf((float)pressFadeFrom * (1.0f - p));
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

    const UiPage p4PageNow = nav.currentPage();
    bool p4WantAnim = false;
    if (ui::isClaudeTheme()) {
      if (p4PageNow == UiPage::QUOTA) p4WantAnim = pageQuotaIsAnimating(st);
      else if (p4PageNow == UiPage::DETAIL) p4WantAnim = pageDetailIsAnimating(st);
      else if (p4PageNow == UiPage::CHAT) p4WantAnim = pageChatIsAnimating(st);
    }

    bool pressAnimating = (pressPhase == PressPhase::FADE_IN || pressPhase == PressPhase::FADE_OUT);
    bool interactive = tpActive || app::g_gestureInj.active() || pageRankIsFlinging() ||
                       pageSettingsIsAnimating() || pageChatIsFlinging() || pressAnimating ||
                       (pwr.aodFade != app::AodFade::NONE) || uiAnimating;

    frame_policy::FramePolicyInput fpIn{};
    fpIn.page               = (uint8_t)p4PageNow;
    fpIn.isClaudeTheme      = ui::isClaudeTheme();
    fpIn.aodActive          = pwr.aodActive;
    fpIn.aodFading          = (pwr.aodFade != app::AodFade::NONE);
    fpIn.aodAnimate         = aodAnimate;
    fpIn.approvalActive     = st.approvalActive;
    fpIn.wifiApMode         = st.wifiApMode;
    fpIn.screenOff          = pwr.screenOff;
    fpIn.dimmedForNap       = pwr.dimmedForNap;
    fpIn.homeDockErrOverlay = (st.dockExpanded && st.turnError && st.errMsg[0] != '\0');
    fpIn.tokensWantAnim     = (p4PageNow == UiPage::TOKENS) && pageTokensIsAnimating(st, cfg, nowMs);
    fpIn.p4WantAnim         = p4WantAnim;
    fpIn.interactive        = interactive;
    fpIn.usbPresent         = snap.battery.usbPresent;
    fpIn.nvaSwitching       = nvaIsSwitching();
    fpIn.baseFps            = settingsEffectiveFps(snap.battery.usbPresent);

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
    int64_t frameUs = 1000000LL / targetFps;

    const int64_t drawStartUs = esp_timer_get_time();
    const uint32_t framesBefore = fpsFrames;
    diag::FrameBranch frameBranch = diag::FrameBranch::NONE;
    int16_t frameDmgW = 0, frameDmgH = 0;
    uint8_t frameDmgCnt = 0;
    uint32_t frameDrawPushUs = 0;

    if (!pwr.screenOff && !pwr.dimmedForNap && canvas) {
      if (needFull) {
        int64_t t0 = esp_timer_get_time();
        if (pwr.aodActive) {
          pageHomeDrawAod(*canvas, st, nowMs);
          cancelPress();
        } else {
          nav.draw(*canvas, st, cfg, frame, nowMs);
          if (pressPhase == PressPhase::FADE_OUT || pressPhase == PressPhase::NONE) {
            cancelPress();
          } else {
            syncPressAfterDraw({ 0, 0, UI_W, UI_H });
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
      } else if (needSettingsList && !pwr.aodActive && !st.approvalActive && nav.currentPage() == UiPage::SETTINGS) {
        int64_t t0 = esp_timer_get_time();
        pageSettingsDrawList(*canvas, st, cfg);
        const ui::Rect sr = pageSettingsListRect();
        if (pageSettingsIsScrolling()) cancelPress();
        else syncPressAfterDraw(sr);
        hwDisplayPushRect(sr.x, sr.y, sr.w, sr.h);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::SETTINGS_LIST;
        frameDmgW = sr.w; frameDmgH = sr.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        needSettingsList = false;
        frame++;
        fpsFrames++;
      } else if (needRankList && !pwr.aodActive && !st.approvalActive && nav.currentPage() == UiPage::RANK) {
        int64_t t0 = esp_timer_get_time();
        pageRankDrawList(*canvas, st);
        const ui::Rect rr = pageRankListRect();
        syncPressAfterDraw(rr);
        hwDisplayPushRect(rr.x, rr.y, rr.w, rr.h);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::RANK_LIST;
        frameDmgW = rr.w; frameDmgH = rr.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        needRankList = false;
        frame++;
        fpsFrames++;
      } else if (animPage) {
        int16_t dx = 0, dy = 0, dw = 0, dh = 0;
        int64_t t0 = esp_timer_get_time();
        pageHomeDrawStage(*canvas, st, cfg, frame, &dx, &dy, &dw, &dh);
        syncPressAfterDraw({ dx, dy, dw, dh });
        hwDisplayPushRect(dx, dy, dw, dh);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::HOME_STAGE;
        frameDmgW = dw; frameDmgH = dh; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        frame++;
        fpsFrames++;
      } else if (pwr.aodActive && pwr.aodFade == app::AodFade::NONE && aodAnimate) {
        int16_t dx = 0, dy = 0, dw = 0, dh = 0;
        int64_t t0 = esp_timer_get_time();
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
        int64_t t0 = esp_timer_get_time();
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
        // 值班簿有舞台增量表：逐块推真正变过的像素（整屏一次 25–40ms，30fps 撑不住）。
        ui::Rect dmg[8];
        const int nd = pageTokensStageDamage(st, dmg, 8);
        // 按下高亮按整块舞台补画（它只作用于 pressedRect，重叠才动），
        // 推屏仍按增量块走。
        syncPressAfterDraw(tr);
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
        int64_t t0 = esp_timer_get_time();
        nav.draw(*canvas, st, cfg, frame, nowMs);
        ui::Rect dmg[8];
        int nd = -1;
        if (p4PageNow == UiPage::QUOTA) nd = pageQuotaDamage(st, dmg, 8);
        else if (p4PageNow == UiPage::DETAIL) nd = pageDetailDamage(st, dmg, 8);
        else if (p4PageNow == UiPage::CHAT) nd = pageChatDamage(st, dmg, 8);
        if (nd > 0) {
          for (int i = 0; i < nd; i++) {
            hwDisplayPushRect(dmg[i].x, dmg[i].y, dmg[i].w, dmg[i].h);
            if (dmg[i].w > frameDmgW) frameDmgW = dmg[i].w;
            if (dmg[i].h > frameDmgH) frameDmgH = dmg[i].h;
          }
          frameDmgCnt = (uint8_t)nd;
        } else if (nd < 0) {
          hwDisplayPush();   // 没有增量表的主题照旧整帧推（保险，不指望走到）
          frameDmgW = UI_W; frameDmgH = UI_H; frameDmgCnt = 1;
        }
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::P4_DAMAGE;
        frameDrawPushUs = lastPushUs;
        if (nd != 0) {
          frame++;
          fpsFrames++;
        }
      } else if (st.approvalActive) {
        int64_t t0 = esp_timer_get_time();
        pageApprovalDrawBar(*canvas, st, nowMs);
        const ui::Rect ar = pageApprovalBarRect();
        syncPressAfterDraw(ar);
        hwDisplayPushRect(ar.x, ar.y, ar.w, ar.h);
        lastPushUs = (uint32_t)(esp_timer_get_time() - t0);
        frameBranch = diag::FrameBranch::APPROVAL_BAR;
        frameDmgW = ar.w; frameDmgH = ar.h; frameDmgCnt = 1; frameDrawPushUs = lastPushUs;
        frame++;
        fpsFrames++;
      }
      if (pressNeedsPush) {
        int64_t t0 = esp_timer_get_time();
        restorePressClean(pressedRect);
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

    int64_t nowUs = esp_timer_get_time();
    if (app::g_flightRec.isRecording()) {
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
                      (st.approvalActive ? diag::FLIGHT_APPROVAL : 0u) |
                      (pressAnimating ? diag::FLIGHT_PRESS : 0u) |
                      ((animPage || tokensAnim || p4Anim || pwr.aodFade != app::AodFade::NONE) ? diag::FLIGHT_ANIM : 0u);
      app::g_flightRec.record((uint64_t)nowUs, fs);
    }
    if (app::g_flightRec.pollDone((uint64_t)nowUs)) {
      app::dumpFlightTrace();
    }
    int64_t elapsedUs = nowUs - fpsWindowStartUs;
    if (elapsedUs >= 1000000) {
      curFps = (float)fpsFrames * 1000000.0f / (float)elapsedUs;
      // 只有"真在动"的窗口才更新 drawFps；静帧保留上次值，别再显示 0fps。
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
    int64_t waitUs = nextFrameAt - nowUs;
    // 同核低优先级 task_decode 需要空闲时间片读取 LittleFS .nva 与做 zlib 解压：
    // 切换新动作期间至少让出 6ms 加速首帧落盘；动画页帧预算吃紧时至少让出 3ms 防饿死。
    const uint32_t minYieldMs = fp.minYieldMs;
    uint32_t delayMs = (waitUs > 1000) ? (uint32_t)(waitUs / 1000) : 1u;
    if (delayMs < minYieldMs) delayMs = minYieldMs;
    vTaskDelay(pdMS_TO_TICKS(delayMs));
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
