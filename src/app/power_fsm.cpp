#include "app/power_fsm.h"

#include <math.h>

#include "app/serial_cmd.h"
#include "hw/hw.h"
#include "ui/easing.h"

namespace app {

void PowerFsm::applyBrightRaw(uint8_t raw, uint8_t effPct) {
  if (raw != bright.appliedRaw) {
    bright.appliedRaw = raw;
    hwDisplayBrightnessRaw(raw);
  }
  bright.applied = effPct;
}

uint8_t PowerFsm::currentBrightRaw(const NovaSettings& cfg) const {
  return (bright.appliedRaw <= 255u) ? (uint8_t)bright.appliedRaw
                                     : hwDisplayPctToRaw(cfg.brightPct);
}

void PowerFsm::beginAodEnter(uint32_t nowMs, const NovaSettings& cfg, bool& needFull) {
  if (screenOff || dimmedForNap) {
    aodActive = true;
    aodEnterMs = nowMs;
    aodFade = AodFade::NONE;
    bright.invalidate();
    needFull = true;
  } else if (!aodActive && aodFade != AodFade::ENTER_DIM) {
    aodFade = AodFade::ENTER_DIM;
    aodFadeStartMs = nowMs;
    aodFadeFromRaw = currentBrightRaw(cfg);
  }
}

void PowerFsm::beginAodExit(uint32_t nowMs, const NovaSettings& cfg, bool clearForced,
                            bool urgent, bool& needFull) {
  if (clearForced) aodForced = false;
  if (aodActive) {
    if (urgent || screenOff || dimmedForNap) {
      aodActive = false;
      aodPoseApplied = NvaAnimKey::COUNT;
      needFull = true;
      aodFade = (screenOff || dimmedForNap) ? AodFade::NONE : AodFade::EXIT_RISE;
      aodFadeStartMs = nowMs;
      aodFadeFromRaw = currentBrightRaw(cfg);
      if (aodFade == AodFade::NONE) bright.invalidate();
    } else if (aodFade != AodFade::EXIT_DIM) {
      aodFade = AodFade::EXIT_DIM;
      aodFadeStartMs = nowMs;
      aodFadeFromRaw = currentBrightRaw(cfg);
    }
  } else if (aodFade == AodFade::ENTER_DIM) {
    aodFade = (screenOff || dimmedForNap) ? AodFade::NONE : AodFade::EXIT_RISE;
    aodFadeStartMs = nowMs;
    aodFadeFromRaw = currentBrightRaw(cfg);
  }
}

AodStepOut PowerFsm::stepAod(const AodStepIn& in, uint32_t& lastInteractMs, bool& needFull) {
  AodStepOut out{};
  const NovaSettings& cfg = *in.cfg;
  const NovaState& st = *in.st;
  const uint32_t aodThresholdMs = aod::idleMsFor(cfg.batSleepSec);

  if (g_aodForceReq >= 0) {
    aodForced = (g_aodForceReq == 1);
    g_aodForceReq = -1;
    if (aodForced) {
      beginAodEnter(in.nowMs, cfg, needFull);
    } else {
      lastInteractMs = in.nowMs;
      beginAodExit(in.nowMs, cfg, true, false, needFull);
    }
  }

  if (aodActive) {
    retire.reset();
    retireRes = aod::RetireStepResult{};
    const bool exitNow = !aodForced &&
        aod::shouldExit(cfg.aodMode, in.usbPresent, st.approval.active,
                        st.net.wifiApMode, screenOff, st.tel.battPct);
    if (exitNow) {
      const bool urgent = st.approval.active || st.net.wifiApMode || screenOff;
      beginAodExit(in.nowMs, cfg, false, urgent, needFull);
    }
  } else if (!aodForced) {
    const uint32_t idleSinceInput = aod::idleSince(in.nowMs, in.lastInteractMs);
    const bool aodEligible = aod::shouldEnter(
        cfg.aodMode, in.usbPresent, st.approval.active, st.net.wifiApMode,
        screenOff, dimmedForNap, st.tel.battPct, idleSinceInput, aodThresholdMs);
    const bool offUsbIdleEligible =
        (cfg.aodMode == aod::OFF && in.usbPresent && !st.approval.active &&
         !st.net.wifiApMode && !screenOff && !dimmedForNap && idleSinceInput >= 300000u);

    aod::RetireInput ri{};
    ri.nowMs = in.nowMs;
    ri.canRetire = aodEligible || offUsbIdleEligible;
    ri.retireToAod = aodEligible;
    ri.onHomePage = in.onHomePage;
    ri.nvaReady = in.nvaReady;
    ri.busyTask = (st.live.run > 0 || st.live.wait > 0 || st.approval.active);
    ri.walking = in.walking;
    ri.animKey = (uint8_t)in.frontKey;
    ri.isYawnPose = (in.frontKey == NvaAnimKey::YAWN);
    ri.isSleepPose = (in.frontKey == NvaAnimKey::SLEEP);
    ri.isCalmPose = !in.nvaSwitching &&
                    (in.frontKey == NvaAnimKey::IDLE || in.frontKey == NvaAnimKey::SLEEP);
    ri.oneShotActive = in.oneShotActive;
    ri.oneShotEnded = in.oneShotEnded;
    ri.loopCycles = in.loopCycles;

    retireRes = retire.step(ri);
    out.bookmarkAdvance = retireRes.bookmarkAdvance;
    out.enterYawnNow = retireRes.enterYawnNow;
    if (retireRes.enterAodNow) {
      beginAodEnter(in.nowMs, cfg, needFull);
    }
  }

  if (aodFade == AodFade::ENTER_DIM && (st.approval.active || st.net.wifiApMode)) {
    beginAodExit(in.nowMs, cfg, false, true, needFull);
  }
  if (aodFade == AodFade::ENTER_DIM || aodFade == AodFade::EXIT_DIM) {
    if (screenOff || dimmedForNap) {
      if (aodFade == AodFade::ENTER_DIM) {
        aodActive = true;
        aodEnterMs = in.nowMs;
        needFull = true;
      } else {
        aodActive = false;
        aodPoseApplied = NvaAnimKey::COUNT;
        needFull = true;
      }
      aodFade = AodFade::NONE;
      bright.invalidate();
    } else if ((uint32_t)(in.nowMs - aodFadeStartMs) >= kAodDimMs) {
      applyBrightRaw(0, 0);
      if (aodFade == AodFade::ENTER_DIM) {
        aodActive = true;
        aodEnterMs = in.nowMs;
        aodFade = AodFade::ENTER_RISE;
      } else {
        aodActive = false;
        aodPoseApplied = NvaAnimKey::COUNT;
        aodFade = AodFade::EXIT_RISE;
      }
      aodFadeStartMs = in.nowMs;
      aodFadeFromRaw = 0;
      needFull = true;
    }
  }

  if (aodActive) {
    const NvaAnimKey want = NvaAnimKey::SLEEP;
    if (want != aodPoseApplied) {
      aodPoseApplied = want;
      aodEnterMs = in.nowMs;
      out.applySleepPose = true;
      needFull = true;
    }
  }
  if (prevAodActive && !aodActive) {
    if (!screenOff && !dimmedForNap && !st.approval.active && st.live.run == 0 && st.live.wait == 0 &&
        in.onHomePage && in.nvaReady) {
      const uint32_t napMs = (in.nowMs >= aodEnterMs) ? (in.nowMs - aodEnterMs) : 0u;
      out.wokeFromAod = true;
      out.wakeKey = (napMs >= 300000u) ? NvaAnimKey::STRETCH : NvaAnimKey::WAKE_UP;
    }
  }
  prevAodActive = aodActive;
  return out;
}

void PowerFsm::stepBacklightAndSleep(uint32_t nowMs, const NovaSettings& cfg, const NovaState& st,
                                     bool usbPresent, bool faceDown, uint32_t lastInteractMs,
                                     bool& needFull) {
  if (!st.approval.active && !screenOff) {
    if (faceDown && !dimmedForNap) {
      dimmedForNap = true;
      bright.invalidate();
    } else if (!faceDown && dimmedForNap) {
      dimmedForNap = false;
      bright.invalidate();
      needFull = true;
    }
  }

  if (!screenOff) {
    uint8_t wantPct = cfg.brightPct;
    if (dimmedForNap) {
      wantPct = 20;
      aodFade = AodFade::NONE;
    } else if (aodActive) {
      wantPct = aod::brightnessPct(cfg.brightPct, cfg.aodNightCap, aod::isNight(st.tel.hour));
    }
    const uint8_t targetRaw = hwDisplayPctToRaw(wantPct);
    if (aodFade == AodFade::ENTER_DIM || aodFade == AodFade::EXIT_DIM) {
      const float p = ease::outCubic(ease::progress(nowMs, aodFadeStartMs, kAodDimMs));
      const uint8_t raw = (uint8_t)lroundf(ease::lerp((float)aodFadeFromRaw, 0.0f, p));
      applyBrightRaw(raw, (uint8_t)((uint16_t)raw * 100u / 255u));
    } else if (aodFade == AodFade::ENTER_RISE || aodFade == AodFade::EXIT_RISE) {
      const uint32_t dur = (aodFade == AodFade::ENTER_RISE) ? kAodEnterRiseMs : kAodExitRiseMs;
      const uint32_t el = (uint32_t)(nowMs - aodFadeStartMs);
      if (el >= dur) {
        aodFade = AodFade::NONE;
        applyBrightRaw(targetRaw, wantPct);
      } else {
        const float p = ease::outCubic((float)el / (float)dur);
        const uint8_t raw = (uint8_t)lroundf(ease::lerp((float)aodFadeFromRaw, (float)targetRaw, p));
        applyBrightRaw(raw, (uint8_t)((uint16_t)raw * 100u / 255u));
      }
    } else {
      applyBrightRaw(targetRaw, wantPct);
    }
  }

  // 统一亮屏时间：未插电且 AOD 不接管（关 / 仅插电 / 低电自救）时熄屏；
  // 插电且 AOD=关 时保持常亮（桌面摆件用法）。
  if (!screenOff && !aodActive &&
      aod::shouldScreenOff(cfg.aodMode, usbPresent, st.approval.active,
                           st.net.wifiApMode, st.tel.battPct,
                           aod::idleSince(nowMs, lastInteractMs),
                           aod::idleMsFor(cfg.batSleepSec))) {
    hwDisplaySleep(true);
    screenOff = true;
    aodFade = AodFade::NONE;
  }

  hwPowerSetScreenOn(!(screenOff || dimmedForNap));
}

}  // namespace app
