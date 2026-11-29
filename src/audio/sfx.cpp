#include "audio/sfx.h"
#include "anim/nva.h"
#include "hw/audio.h"
#include "model/aod_policy.h"
#include <LittleFS.h>
#include <string.h>

// 音效参数表（由 tools/assets/gen_sfx_cues.py 从 sfx_table.json 生成）。
// 改音色只改那个 JSON，本地试听与固件行为自动一致。
#include "audio/sfx_table.inc"

static bool isQuietTime(uint8_t hour, bool timeValid, bool respectQuiet) {
  return respectQuiet && timeValid && aod::isQuietHour(hour);
}

// 把一条 cue 的所有音段依次送进音频队列。
static void playCue(const SfxCueDef& cue, uint8_t volPct) {
  for (uint8_t i = 0; i < cue.n && i < 4; i++) {
    const SfxToneDef& t = cue.tones[i];
    hwTone(t.f0, t.f1, t.durMs, volPct);
  }
}

void sfxPlay(SfxKind kind, uint8_t volPct) {
  if (volPct == 0) return;
  const uint8_t idx = (uint8_t)kind;
  if (idx >= sizeof(kSfxNova) / sizeof(kSfxNova[0])) return;
  playCue(kSfxNova[idx], volPct);
}

void sfxPlayPet(SfxKind kind, uint8_t volPct, uint8_t petKind) {
  if (volPct == 0) return;
  if (petKind == 0) {
    sfxPlay(kind, volPct);
    return;
  }
  // Clawd：8-bit 电子游戏风格短音（纯 hwTone 合成，不走女生人声）
  const uint8_t idx = (uint8_t)kind;
  if (idx >= sizeof(kSfxClawd) / sizeof(kSfxClawd[0])) return;
  playCue(kSfxClawd[idx], volPct);
}

void sfxPlayClawdReaction(uint8_t animKey, uint8_t volPct, uint8_t hour, bool timeValid, bool respectQuiet) {
  if (volPct == 0 || isQuietTime(hour, timeValid, respectQuiet)) return;
  // 按枚举值查表（表是生成的），没配的动作落回 CLICK —— 加动作只改 JSON。
  const SfxCueDef* fallback = nullptr;
  for (const SfxReactionDef& r : kSfxClawdReactions) {
    if (r.anim == animKey) { playCue(r.cue, volPct); return; }
    if (r.anim == (uint8_t)NvaAnimKey::CLICK) fallback = &r.cue;
  }
  if (fallback) playCue(*fallback, volPct);
}

void sfxPlayClawdEvent(const char* evt, uint8_t volPct, uint8_t hour, bool timeValid, bool respectQuiet) {
  if (volPct == 0 || isQuietTime(hour, timeValid, respectQuiet) || !evt) return;
  if (strcmp(evt, "boot") == 0 || strcmp(evt, "done") == 0) {
    sfxPlayPet(SfxKind::ACCEPT, volPct, 1);
  } else if (strcmp(evt, "error") == 0) {
    sfxPlayPet(SfxKind::DENY, volPct, 1);
  } else if (strcmp(evt, "wake") == 0) {
    sfxPlayClawdReaction((uint8_t)NvaAnimKey::WAKE_UP, volPct, hour, timeValid, respectQuiet);
  } else {
    sfxPlayPet(SfxKind::NEW_EVENT, volPct, 1);
  }
}

bool sfxSpeakFile(const char* path, uint8_t volPct, uint8_t hour, bool timeValid, bool respectQuiet) {
  if (volPct == 0 || isQuietTime(hour, timeValid, respectQuiet) || !path || !path[0]) return false;
  if (!LittleFS.exists(path)) return false;
  hwPlayAdpcmFile(path, volPct);
  return true;
}
