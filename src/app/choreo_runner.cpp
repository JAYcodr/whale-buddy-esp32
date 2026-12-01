#include "app/choreo_runner.h"

#include <stdio.h>
#include <string.h>

#include "app/pet_runtime.h"
#include "app/power_fsm.h"
#include "model/anim_arbiter.h"
#include "model/aod_policy.h"
#include "model/pet_profile.h"
#include "ui/pages.h"

namespace app {

namespace {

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

NvaAnimKey pickWorkInterlude(const NovaState& st, uint8_t& cursor, NvaAnimKey lastKey,
                             uint64_t& lastWorkTokens, uint64_t todayTokens,
                             uint8_t petKind, const char** outBubble) {
  struct InterludeOpt { NvaAnimKey key; const char* say; };
  InterludeOpt opts[9];
  uint8_t nOpts = 0;
  const bool clawd = (petKind == (uint8_t)PetKind::CLAWD) && pet::canSpeak(petKind);

  if (todayTokens > lastWorkTokens || st.live.ctxPct >= 35) {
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
  if (todayTokens >= 500000ULL && todayTokens <= lastWorkTokens && st.live.ctxPct < 35) {
    opts[nOpts++] = { NvaAnimKey::EAT_TOKEN, clawd ? "炫一口 Token 继续编!" : "炫口 Token 继续!" };
  }
  if (st.tel.timeValid && aod::isNight(st.tel.hour)) {
    opts[nOpts++] = { NvaAnimKey::YAWN, clawd ? "02:00 还在加班吗..." : "夜深了打个哈欠..." };
  }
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

}  // namespace

bool ChoreoRunner::step(uint32_t nowMs, const NovaState& st, const NovaSettings& cfg,
                        const PowerFsm& pwr, bool usbPresent, uint32_t frame,
                        uint8_t& rtcPoolCursor) {
  const int demoIdx = pageHomeDemoOverride();
  const uint64_t todayTokens =
      (st.tokens.nDays > 0) ? st.tokens.days[st.tokens.nDays - 1].tokens : 0ULL;
  const bool drainHold = (!pwr.aodActive && pwr.retireRes.phase == aod::RetirePhase::DRAINING);
  const bool idleResting = (!pwr.aodActive && !st.approval.active && st.live.wait == 0 &&
                            st.live.run == 0 && demoIdx < 0 &&
                            !clickAnimActive && !oneShotActive &&
                            (pwr.retireRes.phase == aod::RetirePhase::YAWN ||
                             pwr.retireRes.phase == aod::RetirePhase::SLEEPING));
  if (st.live.run == 0) {
    lastWorkSwitchMs = 0;
    toolFreshUntilMs = 0;
    lastSeenTool[0] = '\0';
    lastWorkStateGen = st.live.gen;
    workInterludeActive = false;
    nextInterludeMs = 0;
  } else {
    if (nextInterludeMs == 0) {
      nextInterludeMs = nowMs + 35000u;
      lastWorkTokenTotal = todayTokens;
    }
    if (st.live.gen != lastWorkStateGen || strcmp(st.live.lastTool, lastSeenTool) != 0) {
      lastWorkStateGen = st.live.gen;
      snprintf(lastSeenTool, sizeof(lastSeenTool), "%s", st.live.lastTool);
      const bool wrappingResult =
          (strncmp(st.live.msg, "整理 ", 7) == 0 || strcmp(st.live.msg, "思考中...") == 0);
      if (wrappingResult) toolFreshUntilMs = nowMs + 2500u;
      else if (st.live.lastTool[0]) toolFreshUntilMs = nowMs + 12000u;
      else toolFreshUntilMs = 0;
    }
    if (!pwr.aodActive && !st.approval.active && st.live.wait == 0 && demoIdx < 0 &&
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
                                             activeAudioPet(), &bubbleTxt);
        workInterludeActive = true;
        workInterludeStartCycle = nvaLoopCycles();
        workInterludeEndMs = nowMs + 10500u;
        if (bubbleTxt) pageHomeShowBubble(bubbleTxt, 4000u, nowMs);
      }
    } else if (pwr.aodActive || st.approval.active || st.live.wait > 0 || clickAnimActive || oneShotActive) {
      workInterludeActive = false;
    }
  }

  uint8_t contMove = 0;
  if (demoIdx == (int)NvaAnimKey::CRAB_WALK) contMove = 1;
  else if (demoIdx == (int)NvaAnimKey::HAPPY_RUN) contMove = 2;
  else if (st.live.run > 0 && workInterludeActive) {
    if (workInterludeKey == NvaAnimKey::CRAB_WALK) contMove = 1;
    else if (workInterludeKey == NvaAnimKey::HAPPY_RUN) contMove = 2;
  }
  pageHomeSetContinuousMove(contMove);
  pageHomeSetDrainHold(drainHold);
  if (!pwr.aodActive && !pwr.screenOff && !pwr.dimmedForNap) {
    pageHomeTick(st, cfg, frame, idleResting);
  }
  const int choreoAnim = pageHomeChoreoAnim();

  if (!pwr.aodActive && !st.approval.active && st.live.wait == 0 &&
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
    if (!clickAnimActive && !oneShotActive && st.live.run > 0 && !workInterludeActive) {
      const char* activeTool = ((int32_t)(toolFreshUntilMs - nowMs) > 0) ? st.live.lastTool : "";
      const NvaAnimKey wantWork = pageHomeWorkAnimForTool(activeTool);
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
  ai.approvalActive      = st.approval.active;
  ai.waitCount           = st.live.wait;
  ai.runCount            = st.live.run;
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
  lastAnimReason = (uint8_t)animDec.reason;
  if (animDec.clearClick) clickAnimActive = false;
  if (animDec.clearOneShot) oneShotActive = false;

  const bool inBgPool = animDec.enteredBgPool;
  if (inBgPool) {
    const uint32_t cyc = nvaLoopCycles();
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
        if (st.live.sess > 0) {
          pool[nPool++] = NvaAnimKey::THINKING;
        }
        bgPoolCursor = (uint8_t)((bgPoolCursor + 1) % nPool);
        if (nPool > 1 && pool[bgPoolCursor] == bgLastNonIdle) {
          bgPoolCursor = (uint8_t)((bgPoolCursor + 1) % nPool);
        }
        const NvaAnimKey next = pool[bgPoolCursor];
        bgAutoKey = next;
        bgLastNonIdle = next;
        rtcPoolCursor = bgPoolCursor;
        if (next == NvaAnimKey::EAT_TOKEN) lastWakeTokenTotal = todayTokens;
        bgNextSwitchCycle = cyc + 1;
      } else {
        bgAutoKey = NvaAnimKey::IDLE;
        bgNextSwitchCycle = cyc + 1;
      }
    }
    nvaSetState(bgAutoKey, false);
  } else if (animDec.apply) {
    nvaSetState(animDec.key, animDec.once);
  }
  wasInBgPool = inBgPool;

  const bool aodAnimate =
      pwr.aodActive && nvaAvailable() &&
      (usbPresent || st.tel.battPct > 20u || (uint32_t)(nowMs - pwr.aodEnterMs) < 900u);
  if (!pwr.screenOff && (!pwr.aodActive || aodAnimate)) {
    nvaTick(nowMs);
  }
  const uint32_t decTotal = nvaDecodeBusyUs();
  decBusyUs += decTotal - lastDecBusyUs;
  lastDecBusyUs = decTotal;
  return aodAnimate;
}

}  // namespace app
