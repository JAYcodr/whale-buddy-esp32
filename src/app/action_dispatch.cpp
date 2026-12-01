#include "app/action_dispatch.h"

#include <stdio.h>
#include <string.h>

#include "anim/nva.h"
#include "app/choreo_runner.h"
#include "app/pet_runtime.h"
#include "app/power_fsm.h"
#include "app/render_loop.h"
#include "audio/sfx.h"
#include "hw/audio.h"
#include "hw/bus.h"
#include "model/settings.h"
#include "net/net.h"
#include "ui/nav.h"
#include "ui/theme.h"

namespace app {

namespace {

inline void playPetSfx(SfxKind kind, uint8_t volPct) {
  sfxPlayPet(kind, volPct, activeAudioPet());
}

void setChatToast(NovaState& st, uint32_t nowMs, const char* msg) {
  novaStateWithLock([&](NovaState& s) {
    novaSafeUtf8Copy(s.board.toast, sizeof(s.board.toast), msg);
    s.board.toastStartMs = nowMs;
    s.board.gen++;
  });
  st.board.toastStartMs = nowMs;
}

void triggerTransition(ActionCtx& ctx, TransKind kind, uint32_t ms,
                       const TransPillOpts* pills = nullptr) {
  if (ctx.playTransition) ctx.playTransition(ctx.transCtx, kind, ms, pills);
}

void handlePetTap(ActionCtx& ctx, const UiAction& act) {
  const NovaState& st = ctx.st;
  const NovaSettings& cfg = ctx.cfg;
  if (act.value == 0) {
    static constexpr const char* kLegacyTapVoices[3] = {
      "/audio/tap0.adp", "/audio/tap1.adp", "/audio/tap2.adp"
    };
    const NvaAnimKey tapKey =
        (act.extra >= 0 && act.extra < (int)NvaAnimKey::COUNT)
            ? (NvaAnimKey)act.extra
            : NvaAnimKey::CLICK;
    ctx.choreo.clickAnimKey = tapKey;
    ctx.choreo.clickAnimActive = true;
    ctx.choreo.oneShotActive = false;
    ctx.choreo.clickSafetyEndMs = ctx.nowMs + 13500u;
    if (!ctx.pwr.aodActive) nvaSetState(ctx.choreo.clickAnimKey, true, true);
    if (!hwAudioBusy()) {
      ctx.choreo.lastTapVoiceMs = ctx.nowMs;
      if (activeAudioPet() == 1) {
        sfxPlayClawdReaction((uint8_t)tapKey, cfg.soundPct, st.tel.hour, st.tel.timeValid, cfg.quietHours);
      } else {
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
        bool spoke = sfxSpeakFile(voicePath, cfg.soundPct, st.tel.hour, st.tel.timeValid, cfg.quietHours);
        if (!spoke) {
          spoke = sfxSpeakFile(kLegacyTapVoices[ctx.choreo.tapVoiceIdx % 3], cfg.soundPct,
                               st.tel.hour, st.tel.timeValid, cfg.quietHours);
        }
        if (!spoke) playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
        ctx.choreo.tapVoiceIdx++;
      }
    }
  } else if (act.value == 1) {
    ctx.choreo.clickAnimActive = false;
    ctx.choreo.oneShotActive = false;
    if (!hwAudioBusy()) {
      ctx.choreo.lastTapVoiceMs = ctx.nowMs;
      if (activeAudioPet() == 1) {
        sfxPlayPet(SfxKind::NAV_TICK, cfg.soundPct, 1);
      } else if (!sfxSpeakFile("/audio/run.adp", cfg.soundPct, st.tel.hour, st.tel.timeValid, cfg.quietHours)) {
        playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
      }
    }
  } else {
    playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
  }
}

void handleSettingApplied(ActionCtx& ctx, const UiAction& act) {
  switch (act.kind) {
    case UiAction::SET_SOUND:
      ctx.rl.needFull = false;
      ctx.rl.needSettingsList = true;
      netPublishPrefs();
      if (settingsGet().soundPct > 0) {
        playPetSfx(SfxKind::SETTING_OK, settingsGet().soundPct);
      }
      break;
    case UiAction::SET_TTS:
    case UiAction::SET_QUIET:
    case UiAction::SET_CHOREO:
      ctx.rl.needFull = false;
      ctx.rl.needSettingsList = true;
      netPublishPrefs();
      playPetSfx(SfxKind::SETTING_OK, ctx.cfg.soundPct);
      break;
    case UiAction::SET_BRIGHT:
      ctx.rl.needFull = false;
      ctx.rl.needSettingsList = true;
      ctx.pwr.bright.invalidate();
      playPetSfx(SfxKind::SETTING_OK, ctx.cfg.soundPct);
      break;
    case UiAction::SET_THEME:
    case UiAction::SET_CLAUDE_LIGHT:
      ctx.nav.applyTheme((ui::UiTheme)settingsGet().uiTheme, ctx.nowMs);
      if (ctx.st.live.dockExpanded) {
        novaStateWithLock([](NovaState& s) { s.live.dockExpanded = false; });
        ctx.st.live.dockExpanded = false;
      }
      ctx.rl.needFull = true;
      ctx.pwr.bright.invalidate();
      playPetSfx(SfxKind::SETTING_OK, ctx.cfg.soundPct);
      break;
    case UiAction::SET_PET: {
      char nextRoot[64];
      bool missingClawd = false;
      resolveActivePetRoot(settingsGet().petKind, nextRoot, sizeof(nextRoot), &missingClawd);
      nvaSwitchRoot(nextRoot);
      ctx.choreo.clearTransient();
      netPublishPrefs();
      ctx.rl.needFull = true;
      playPetSfx(SfxKind::SETTING_OK, ctx.cfg.soundPct);
      if (missingClawd) {
        pageHomeShowBubble("请先插含 /pets/clawd 的 TF 卡", 5500u, ctx.nowMs);
      }
      break;
    }
    case UiAction::SET_AOD_MODE:
    case UiAction::SET_AOD_NIGHT:
      ctx.pwr.bright.invalidate();
      ctx.rl.needFull = true;
      playPetSfx(SfxKind::SETTING_OK, ctx.cfg.soundPct);
      break;
    case UiAction::SET_MIC_GAIN:
      ctx.rl.needFull = false;
      ctx.rl.needSettingsList = true;
      novaStateWithLock([](NovaState& s) {
        s.rec.gainDb = settingsGet().micGainDb;
        s.rec.gen++;
      });
      hwBusRequestMicGain(settingsGet().micGainDb);
      playPetSfx(SfxKind::SETTING_OK, ctx.cfg.soundPct);
      break;
    default:
      playPetSfx(SfxKind::SETTING_OK, ctx.cfg.soundPct);
      break;
  }
}

}  // namespace

const TransPillOpts* makeSlidePillOpts(UiPage fromP, UiPage toP, uint8_t burnInStep,
                                       TransPillOpts* out) {
  const int fromDot = uiPageRingIndex(fromP);
  const int toDot   = uiPageRingIndex(toP);
  if (fromDot < 0 || fromDot >= 6 || toDot < 0 || toDot >= 6 || fromDot == toDot) {
    return nullptr;
  }
  *out = { (int8_t)fromDot, (int8_t)toDot, 6,
           ui::burnOffsetX(burnInStep), ui::burnOffsetY(burnInStep) };
  return out;
}

void confirmAndSendChatDraft(ActionCtx& ctx, const char* mode) {
  uint16_t did = 0;
  char dtext[NOVA_CHAT_TEXT_MAX + 1] = {};
  char targetId[48] = {};
  bool sent = false;
  bool tooLong = false;
  novaStateWithLock([&](NovaState& s) {
    if (!s.chat.draftActive) return;
    if (s.chat.draftTruncated) {
      tooLong = true;
      novaSafeUtf8Copy(s.board.toast, sizeof(s.board.toast), "超过 100 字，请重说");
      s.board.toastStartMs = ctx.nowMs;
      s.board.gen++;
      return;
    }
    const BoardSession* target = novaBoardFind(s, s.board.targetId);
    if (!target || target->state == BoardSessState::WAIT) {
      target = novaBoardDefaultTarget(s);
    }
    if (!target) {
      novaSafeUtf8Copy(s.board.toast, sizeof(s.board.toast), "请先选可用会话");
      s.board.toastStartMs = ctx.nowMs;
      s.board.gen++;
      return;
    }
    did = s.chat.draftId;
    novaSafeUtf8Copy(dtext, sizeof(dtext), s.chat.draftText);
    novaSafeUtf8Copy(targetId, sizeof(targetId), target->id);
    novaSafeUtf8Copy(s.board.targetId, sizeof(s.board.targetId), target->id);
    if (dtext[0]) {
      s.chat.waitingReply = true;
      s.chat.pendingClipId = did;
      s.rec.err[0] = '\0';
      if (s.rec.state == 5) s.rec.state = 0;
      s.chat.delivery.kind = ChatDelivKind::SENT;
      s.chat.delivery.id = did;
      s.chat.delivery.secs = 0;
      s.chat.delivery.updatedMs = ctx.nowMs;
      novaSafeUtf8Copy(s.chat.delivery.targetId, sizeof(s.chat.delivery.targetId), target->id);
      novaSafeUtf8Copy(s.chat.delivery.targetName, sizeof(s.chat.delivery.targetName), target->name);
      s.chat.delivery.text[0] = '\0';
      s.board.expandedId[0] = '\0';
      sent = true;
    }
    s.chat.draftActive = false;
    s.chat.draftText[0] = '\0';
    s.chat.draftTruncated = false;
    s.chat.gen++;
    s.board.gen++;
  });
  if (tooLong) {
    playPetSfx(SfxKind::DENY, ctx.cfg.soundPct);
    novaStateRead(&ctx.st);
    ctx.rl.needFull = true;
    return;
  }
  if (sent && dtext[0]) {
    netPublishChatSend(did, dtext, targetId, mode ? mode : "queue");
    playPetSfx(SfxKind::NAV_CONFIRM, ctx.cfg.soundPct);
  } else {
    playPetSfx(SfxKind::DENY, ctx.cfg.soundPct);
  }
  novaStateRead(&ctx.st);
  ctx.rl.needFull = true;
}

void handleAction(ActionCtx& ctx, const UiAction& act, int slideDir, int swipeOrigin) {
  if (act.kind == UiAction::NONE) return;
  if (act.kind != UiAction::PET_TAP || act.value == 2) ctx.rl.needFull = true;

  NovaState& st = ctx.st;
  const NovaSettings& cfg = ctx.cfg;
  switch (act.kind) {
    case UiAction::GO_PAGE: {
      const UiPage prevPage = (swipeOrigin >= 0) ? (UiPage)swipeOrigin : ctx.nav.currentPage();
      const UiPage newPage  = (UiPage)act.value;
      ctx.nav.switchPage(newPage, ctx.nowMs);
      if (prevPage == UiPage::SETTINGS && newPage != UiPage::SETTINGS) ctx.settingsGrab = false;
      if (prevPage == UiPage::HOME && newPage != UiPage::HOME && st.live.dockExpanded) {
        novaStateWithLock([](NovaState& s) { s.live.dockExpanded = false; });
        st.live.dockExpanded = false;
      }
      playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
      if (prevPage != UiPage::SETTINGS && newPage == UiPage::SETTINGS) {
        triggerTransition(ctx, TransKind::SHEET_UP, 220);
      } else if (prevPage == UiPage::SETTINGS && newPage != UiPage::SETTINGS) {
        triggerTransition(ctx, TransKind::SHEET_DOWN, 220);
      } else if (slideDir != 0) {
        TransPillOpts pillOpts;
        triggerTransition(ctx, slideDir > 0 ? TransKind::SLIDE_LEFT : TransKind::SLIDE_RIGHT,
                          180, makeSlidePillOpts(prevPage, newPage, st.tel.burnInStep, &pillOpts));
      }
      break;
    }
    case UiAction::TEST_SOUND:
      ctx.rl.needFull = false;
      if (activeAudioPet() == 1) {
        sfxPlayClawdEvent("done", cfg.soundPct, st.tel.hour, st.tel.timeValid, cfg.quietHours);
      } else if (!sfxSpeakFile("/audio/tap0.adp", cfg.soundPct, st.tel.hour, st.tel.timeValid, cfg.quietHours)) {
        playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
      }
      break;
    case UiAction::SYNC_HOST:
      netPublishSync();
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      break;
    case UiAction::REPROVISION:
      ctx.settingsGrab = false;
      netRequestReprovision();
      ctx.nav.switchPage(UiPage::HOME, ctx.nowMs);
      playPetSfx(SfxKind::NEW_EVENT, cfg.soundPct);
      break;
    case UiAction::CANCEL_PORTAL:
      netRequestCancelPortal();
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      break;
    case UiAction::PET_TAP:
      handlePetTap(ctx, act);
      break;
    case UiAction::APPROVE:
    case UiAction::DENY:
    case UiAction::TO_PC: {
      const bool allow = (act.kind == UiAction::APPROVE);
      const bool toPc  = (act.kind == UiAction::TO_PC);
      netPublishDecision(st.approval.id, allow, toPc);
      novaStateWithLock([](NovaState& s) { s.approval.active = false; s.approval.gen++; });
      novaStateRead(&st);
      ctx.lastApGen = st.approval.gen;
      ctx.wasApprovalActive = false;
      ctx.choreo.oneShotKey = toPc ? NvaAnimKey::THINKING
                                   : (allow ? NvaAnimKey::SUCCESS : NvaAnimKey::ERROR);
      ctx.choreo.oneShotActive = true;
      ctx.choreo.oneShotSafetyEndMs = ctx.nowMs + (allow || toPc ? 13500u : 8500u);
      nvaSetState(ctx.choreo.oneShotKey, true, true);
      pageHomeSetDecision(toPc ? "已转交电脑端确认" : (allow ? "已批准执行 · 继续运行" : "已拒绝拦截 · 已回报宿主"),
                          toPc ? 2 : (allow ? 0 : 1), ctx.nowMs);
      playPetSfx(toPc ? SfxKind::NAV_CONFIRM : (allow ? SfxKind::ACCEPT : SfxKind::DENY), cfg.soundPct);
      triggerTransition(ctx, TransKind::POP_OUT, 170);
      break;
    }
    case UiAction::RANK_REDRAW:
      playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
      triggerTransition(ctx, TransKind::FADE, 150);
      break;
    case UiAction::RESTORE_DEFAULTS: {
      settingsRestoreDefaults();
      ctx.nav.applyTheme((ui::UiTheme)settingsGet().uiTheme, ctx.nowMs);
      char nextRoot[64];
      resolveActivePetRoot(settingsGet().petKind, nextRoot, sizeof(nextRoot));
      nvaSwitchRoot(nextRoot);
      ctx.choreo.clearTransient();
      if (st.live.dockExpanded) {
        novaStateWithLock([](NovaState& s) { s.live.dockExpanded = false; });
        st.live.dockExpanded = false;
      }
      ctx.pwr.bright.invalidate();
      netPublishPrefs();
      ctx.rl.needFull = true;
      playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
      break;
    }
    case UiAction::SETTINGS_REDRAW:
      playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
      if (act.value == 0 || act.value == 1) triggerTransition(ctx, TransKind::FADE, 150);
      else { ctx.rl.needFull = false; ctx.rl.needSettingsList = true; }
      break;
    case UiAction::TOKENS_REDRAW:
      ctx.rl.needFull = false;
      ctx.rl.needTokensHud = (act.value != -2);
      ctx.rl.needTokensSettle = true;
      if (act.value == -2 && cfg.petKind == (uint8_t)PetKind::CLAWD)
        sfxPlayClawdReaction((uint8_t)NvaAnimKey::CLICK_HAPPY, cfg.soundPct,
                             st.tel.hour, st.tel.timeValid, cfg.quietHours);
      else playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
      break;
    case UiAction::DOCK_TOGGLE:
      novaStateWithLock([](NovaState& s) { s.live.dockExpanded = !s.live.dockExpanded; });
      playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
      ctx.rl.needFull = true;
      break;
    case UiAction::CHAT_REC_TOGGLE:
      if (st.rec.state == 2) {
        ctx.rl.needFull = false;
      } else if (st.rec.state == 1) {
        hwAudioRecStop();
      } else {
        const uint8_t g = st.rec.gainDb ? st.rec.gainDb : 24;
        if (hwAudioRecStart(g)) {
          const HwRecSnapshot startedRec = hwAudioRecSnapshot();
          novaStateWithLock([&](NovaState& s) {
            s.rec.state = 1;
            s.rec.clipId = startedRec.clipId;
            s.rec.waitStartMs = 0;
            s.rec.level = 0;
            s.rec.durMs = 0;
            s.rec.err[0] = '\0';
            s.chat.draftActive = false;
            s.chat.draftText[0] = '\0';
            s.chat.draftTruncated = false;
            s.rec.gen++;
            s.chat.gen++;
          });
          novaStateRead(&st);
        }
      }
      break;
    case UiAction::CHAT_GAIN_CYCLE:
      if (st.rec.state != 1) {
        static constexpr uint8_t kGains[5] = { 18, 24, 30, 36, 42 };
        const uint8_t cur = st.rec.gainDb ? st.rec.gainDb : 24;
        uint8_t next = 24;
        for (int i = 0; i < 5; i++) {
          if (kGains[i] == cur) { next = kGains[(i + 1) % 5]; break; }
        }
        novaStateWithLock([&](NovaState& s) { s.rec.gainDb = next; s.rec.gen++; });
        hwBusRequestMicGain(next);
        playPetSfx(SfxKind::SETTING_OK, cfg.soundPct);
      }
      break;
    case UiAction::CHAT_DRAFT_CANCEL:
      novaStateWithLock([](NovaState& s) {
        s.chat.draftActive = false;
        s.chat.draftText[0] = '\0';
        s.chat.draftTruncated = false;
        s.chat.gen++;
        s.board.gen++;
      });
      novaStateRead(&st);
      playPetSfx(SfxKind::NAV_TICK, cfg.soundPct);
      ctx.rl.needFull = true;
      break;
    case UiAction::CHAT_DRAFT_SEND:
      confirmAndSendChatDraft(ctx, "queue");
      break;
    case UiAction::CHAT_DRAFT_SEND_MODE:
      confirmAndSendChatDraft(ctx, act.value == 1 ? "steer" : "queue");
      break;
    case UiAction::CHAT_DRAFT_CYCLE_TARGET:
      novaStateWithLock([](NovaState& s) {
        const BoardSession* next = novaBoardCycleTarget(s, s.board.targetId);
        if (next) {
          novaSafeUtf8Copy(s.board.targetId, sizeof(s.board.targetId), next->id);
          s.board.gen++;
        }
      });
      novaStateRead(&st);
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      ctx.rl.needFull = true;
      break;
    case UiAction::CHAT_SELECT_SESS: {
      bool waitClicked = false;
      novaStateWithLock([&](NovaState& s) {
        if (act.value < 0 || act.value >= (int)s.board.nSessions || act.value >= MAX_BOARD_SESSIONS) {
          return;
        }
        const BoardSession& bs = s.board.sessions[act.value];
        if (bs.state == BoardSessState::WAIT) {
          waitClicked = true;
          novaSafeUtf8Copy(s.board.expandedId, sizeof(s.board.expandedId), bs.id);
          s.board.gen++;
          return;
        }
        if (strcmp(s.board.targetId, bs.id) == 0 && strcmp(s.board.expandedId, bs.id) == 0) {
          s.board.targetId[0] = '\0';
          s.board.expandedId[0] = '\0';
        } else {
          novaSafeUtf8Copy(s.board.targetId, sizeof(s.board.targetId), bs.id);
          novaSafeUtf8Copy(s.board.expandedId, sizeof(s.board.expandedId), bs.id);
          s.chat.delivery.kind = ChatDelivKind::NONE;
        }
        s.board.gen++;
      });
      if (waitClicked && !st.approval.active) setChatToast(st, ctx.nowMs, "请回电脑端确认此审批");
      novaStateRead(&st);
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      ctx.rl.needFull = true;
      break;
    }
    case UiAction::CHAT_DELIVERY_DISMISS:
      novaStateWithLock([](NovaState& s) { s.chat.delivery.kind = ChatDelivKind::NONE; s.board.gen++; });
      novaStateRead(&st);
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      ctx.rl.needFull = true;
      break;
    case UiAction::CHAT_REPLAY_LAST:
      ctx.rl.needFull = false;
      if (act.value == 0 && st.chat.delivery.kind == ChatDelivKind::REPLY && st.chat.delivery.text[0]) {
        netPublishChatTts(st.chat.delivery.text);
        setChatToast(st, ctx.nowMs, "播报中...");
        playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
        ctx.rl.needFull = true;
      } else if (st.chat.lastSayText[0]) {
        netPublishChatTts(st.chat.lastSayText);
        setChatToast(st, ctx.nowMs, "播报中...");
        playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
        ctx.rl.needFull = true;
      }
      break;
    case UiAction::CHAT_OPEN_APPROVAL:
      if (!st.approval.active) {
        setChatToast(st, ctx.nowMs, "等待审批同步中...");
        ctx.rl.needFull = true;
      }
      playPetSfx(SfxKind::NAV_CONFIRM, cfg.soundPct);
      break;
    case UiAction::CHAT_QUICK_SEND:
      break;
    default:
      if (settingsApplyAction(act.kind, act.value)) {
        handleSettingApplied(ctx, act);
      }
      break;
  }
}

}  // namespace app
